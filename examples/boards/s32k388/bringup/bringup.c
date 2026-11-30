/*
 * S32K388 multi-core bring-up for Renode (no kernel).
 *
 * Checks the parts of the Renode model that an SMP port depends on:
 *   T1  MC_ME releases the secondary cores; each reads its own MSCM CPXNUM
 *   T5  DTCM at 0x20000000 is private per core (and visible via aliases)
 *   T2  MSCM inter-core interrupts (IRCPnIGR -> NVIC IRQ k of core n)
 *   T3  LDREX/STREX atomics across cores
 *   T4  SEMA42 gates: ownership and mutual exclusion
 *
 * One image for all cores. cpu0 drives the tests and prints to LPUART2;
 * secondaries follow the `phase` variable and report through shared SRAM.
 */

#include <stdbool.h>
#include <stdint.h>

#define REG32(a) (*(volatile uint32_t*) (uintptr_t) (a))
#define REG8(a)  (*(volatile uint8_t*) (uintptr_t) (a))

// LPUART2 (Zephyr's console on this platform)
#define LPUART      0x40330000u
#define LPUART_STAT (LPUART + 0x14)
#define LPUART_CTRL (LPUART + 0x18)
#define LPUART_DATA (LPUART + 0x1C)
#define STAT_TDRE   (1u << 23)
#define CTRL_TE     (1u << 19)

// MSCM
#define MSCM          0x40260000u
#define MSCM_CPXNUM   (MSCM + 0x4)
#define IRCP_ISR(n, k) (MSCM + 0x200 + 0x20 * (n) + 8 * (k))
#define IRCP_IGR(n, k) (IRCP_ISR(n, k) + 4)

// MC_ME, partition 0 core registers
#define MC_ME         0x402DC000u
#define CORE_PCONF(k) (MC_ME + 0x140 + 0x20 * (k))
#define CORE_PUPD(k)  (CORE_PCONF(k) + 0x4)
#define CORE_STAT(k)  (CORE_PCONF(k) + 0x8)
#define CORE_ADDR(k)  (CORE_PCONF(k) + 0xC)

// SEMA42: gate n is a byte register, big-endian within each word
#define SEMA42  0x40460000u
#define GATE(n) REG8(SEMA42 + ((n) / 4) * 4 + 3 - (n) % 4)

// XRDC master domain assignment
#define XRDC_MDAC(i) (0x40278000u + 0x800 + 0x20 * (i))

// NVIC (each core sees its own at the same address)
#define NVIC_ISER0 0xE000E100u

#define NCPU 4

// Platform wiring (nxp-s32k388.repl)
static const uint32_t mcme_core[NCPU] = {0, 1, 4, 3};  // cores: [cpu0, cpu1, -, cpu3, cpu2]
static const uint32_t xrdc_index[NCPU] = {0, 4, 6, 8}; // busInitiators: [cpu0, dma, -, -, cpu1, gmac0, cpu2, gmac1, cpu3, -]

#define DTCM_BASE       0x20000000u
#define DTCM_ALIAS(cpu) (0x21000000u + 0x400000u * (cpu))

#ifndef T3_ITER
#define T3_ITER 100000u
#endif
#ifndef T3_PLAIN
#define T3_PLAIN 1 // also do racy plain increments next to the atomic ones
#endif
#define T4_ITER 2000u

extern uint32_t __stack_top, __bss_start, __bss_end, __vectors;

// ---------------------------------------------------------------- shared state
static volatile uint32_t phase;          // set by cpu0
static volatile uint32_t done[NCPU];     // last phase finished by each core
static volatile uint32_t last_alive;     // 0xA000 | CPXNUM of the latest started core
static volatile uint32_t dtcm_seen[NCPU];
static volatile uint32_t ipi_rx[NCPU];
static volatile uint32_t ipi_bits[NCPU]; // ISR value seen by the last IPI handler
static volatile uint32_t sema_probe[2];
static volatile uint32_t plain_cnt, sema_cnt;
static volatile uint32_t progress[NCPU];
static uint32_t atomic_cnt;

// Private per core: same address, different memory
__attribute__((section(".dtcm"))) static volatile uint32_t dtcm_tag;

// ---------------------------------------------------------------- helpers
static inline uint32_t cpu_id(void) { return REG32(MSCM_CPXNUM) & 0x7; }
static inline void dmb(void) { __asm volatile("dmb" ::: "memory"); }
static inline void irq_on(void) { __asm volatile("cpsie i" ::: "memory"); }

static bool
wait_eq(volatile uint32_t* p, uint32_t value)
{
	for (uint32_t i = 0; i < 20000000u; ++i) {
		if (*p == value) return true;
	}
	return false;
}

static void
putc_(char c)
{
	while (!(REG32(LPUART_STAT) & STAT_TDRE)) {}
	REG32(LPUART_DATA) = (uint8_t) c;
}

static void
puts_(const char* s)
{
	while (*s) {
		if (*s == '\n') putc_('\r');
		putc_(*s++);
	}
}

static void
putu(uint32_t v)
{
	char buf[11];
	int  i = 10;
	buf[i] = 0;
	do {
		buf[--i] = (char) ('0' + v % 10);
		v /= 10;
	} while (v);
	puts_(&buf[i]);
}

static void
puthex(uint32_t v)
{
	puts_("0x");
	for (int s = 28; s >= 0; s -= 4) putc_("0123456789abcdef"[(v >> s) & 0xF]);
}

static int failures;

static void
result(const char* name, bool ok)
{
	puts_(name);
	puts_(ok ? " PASS\n" : " FAIL\n");
	if (!ok) failures++;
}

// ---------------------------------------------------------------- phases
enum
{
	PH_DTCM = 1,
	PH_IPI,
	PH_ATOMIC,
	PH_SEMA_PROBE,
	PH_SEMA_STRESS,
};

static void
work_atomic(void)
{
	const uint32_t id = cpu_id();
	for (uint32_t i = 0; i < T3_ITER; ++i) {
		__atomic_fetch_add(&atomic_cnt, 1, __ATOMIC_RELAXED);
		if (T3_PLAIN) plain_cnt = plain_cnt + 1; // racy on purpose: shows real interleaving
		progress[id] = i + 1;
	}
}

static void
work_sema(uint32_t id)
{
	const uint8_t key = (uint8_t) (id + 1); // DID + 1, DID = core id (set by cpu0)
	for (uint32_t i = 0; i < T4_ITER; ++i) {
		do {
			GATE(1) = key;
		} while (GATE(1) != key);
		dmb();
		sema_cnt = sema_cnt + 1;
		dmb();
		GATE(1) = 0;
	}
}

static void
finish(uint32_t id, uint32_t ph)
{
	dmb();
	done[id] = ph;
}

// IPI channel 0: cpu0 -> secondary. Reply on channel 1 to cpu0.
void
ipi0_handler(void)
{
	const uint32_t id   = cpu_id();
	const uint32_t bits = REG32(IRCP_ISR(id, 0));
	REG32(IRCP_ISR(id, 0)) = bits; // W1C
	ipi_bits[id]           = bits;
	ipi_rx[id]             = ipi_rx[id] + 1;
	REG32(IRCP_IGR(0, 1))  = 1;
}

// IPI channel 1: reply to cpu0
void
ipi1_handler(void)
{
	const uint32_t bits = REG32(IRCP_ISR(0, 1));
	REG32(IRCP_ISR(0, 1)) = bits;
	ipi_bits[0]           = bits;
	ipi_rx[0]             = ipi_rx[0] + 1;
}

static void
secondary_main(uint32_t id)
{
	dtcm_tag   = 0xD7C00000u | id;
	last_alive = 0xA000u | id;

	REG32(NVIC_ISER0) = 1u << 0; // IPI channel 0
	irq_on();

	for (uint32_t ph = PH_DTCM; ph <= PH_SEMA_STRESS; ++ph) {
		while (phase < ph) {}
		switch (ph) {
			case PH_DTCM: dtcm_seen[id] = dtcm_tag; break;
			case PH_IPI: break; // handled in ipi0_handler
			case PH_ATOMIC: work_atomic(); break;
			case PH_SEMA_PROBE:
				if (id == 1) {
					GATE(0)       = (uint8_t) (id + 1); // try to take cpu0's gate
					sema_probe[0] = GATE(0);
					GATE(0)       = 0;                  // try to release it
					sema_probe[1] = GATE(0);
				}
				break;
			case PH_SEMA_STRESS: work_sema(id); break;
		}
		finish(id, ph);
	}
	while (true) __asm volatile("wfi");
}

static bool
all_done(uint32_t ncpu, uint32_t ph)
{
	for (uint32_t c = 1; c < ncpu; ++c) {
		if (!wait_eq(&done[c], ph)) return false;
	}
	return true;
}

static void
run_phase(uint32_t ncpu, uint32_t ph)
{
	dmb();
	phase = ph;
	if (ph == PH_ATOMIC) work_atomic();
	if (ph == PH_SEMA_STRESS) work_sema(0);
}

static void
primary_main(void)
{
	REG32(LPUART_CTRL) |= CTRL_TE;
	puts_("\n== S32K388 bring-up ==\n");
	puts_("cpu0 CPXNUM = ");
	putu(cpu_id());
	puts_("\n");

	dtcm_tag = 0xD7C00000u;

	// ---- T1: release secondaries one by one
	uint32_t ncpu = 1;
	bool     t1   = cpu_id() == 0;
	for (uint32_t c = 1; c < NCPU; ++c) {
		const uint32_t k = mcme_core[c];
		last_alive       = 0;
		REG32(CORE_ADDR(k))  = (uint32_t) &__vectors;
		REG32(CORE_PCONF(k)) = 1;
		REG32(CORE_PUPD(k))  = 1;

		const bool ok = wait_eq(&last_alive, 0xA000u | c);
		puts_("  cpu");
		putu(c);
		puts_(": STAT=");
		puthex(REG32(CORE_STAT(k)));
		puts_(" alive=");
		puthex(last_alive);
		puts_(ok ? "\n" : "  <- expected CPXNUM match\n");
		if (!ok) {
			t1 = false;
			break;
		}
		ncpu++;
	}
	result("[T1] MC_ME start + CPXNUM", t1 && ncpu == NCPU);
	if (ncpu < 2) {
		puts_("No secondary core running, stopping.\nBRINGUP DONE\n");
		return;
	}

	// ---- T5: private DTCM
	run_phase(ncpu, PH_DTCM);
	bool t5 = all_done(ncpu, PH_DTCM) && dtcm_tag == 0xD7C00000u;
	const uint32_t ofs = (uint32_t) &dtcm_tag - DTCM_BASE;
	for (uint32_t c = 0; c < ncpu; ++c) {
		const uint32_t alias = REG32(DTCM_ALIAS(c) + ofs);
		const uint32_t seen  = c == 0 ? dtcm_tag : dtcm_seen[c];
		puts_("  cpu");
		putu(c);
		puts_(": own=");
		puthex(seen);
		puts_(" alias=");
		puthex(alias);
		puts_("\n");
		t5 = t5 && seen == (0xD7C00000u | c) && alias == seen;
	}
	result("[T5] per-core DTCM", t5);

	// ---- T2: inter-core interrupts
	REG32(NVIC_ISER0) = 1u << 1; // IPI channel 1 (replies)
	irq_on();
	run_phase(ncpu, PH_IPI);

	bool t2 = true;
	for (uint32_t c = 1; c < ncpu; ++c) {
		const uint32_t rounds = c == 1 ? 100 : 10;
		for (uint32_t i = 0; i < rounds && t2; ++i) {
			const uint32_t want = ipi_rx[0] + 1;
			REG32(IRCP_IGR(c, 0)) = 1;
			t2 = wait_eq(&ipi_rx[0], want);
		}
		puts_("  cpu0<->cpu");
		putu(c);
		puts_(": rx=");
		putu(ipi_rx[c]);
		puts_(" isr_bits=");
		puthex(ipi_bits[c]);
		puts_(" reply_bits=");
		puthex(ipi_bits[0]);
		puts_("\n");
		t2 = t2 && ipi_rx[c] == rounds && ipi_bits[c] == (1u << 0) && ipi_bits[0] == (1u << c);
	}
	result("[T2] MSCM IPI", t2 && all_done(ncpu, PH_IPI));

	// ---- T3: atomics
	run_phase(ncpu, PH_ATOMIC);
	bool           t3  = all_done(ncpu, PH_ATOMIC);
	const uint32_t exp = T3_ITER * ncpu;
	puts_("  atomic=");
	putu(atomic_cnt);
	puts_(" / ");
	putu(exp);
	puts_(", plain=");
	putu(plain_cnt);
	puts_(" (lost ");
	putu(exp - plain_cnt);
	puts_(" racy updates)\n");
	if (!t3) {
		for (uint32_t c = 0; c < ncpu; ++c) {
			puts_("  cpu");
			putu(c);
			puts_(" progress=");
			putu(progress[c]);
			puts_("\n");
		}
	}
	result("[T3] LDREX/STREX across cores", t3 && atomic_cnt == exp);

	// ---- T4: SEMA42
	for (uint32_t c = 0; c < NCPU; ++c) REG32(XRDC_MDAC(xrdc_index[c])) = (1u << 31) | c;
	GATE(0)              = 1; // cpu0 = DID 0 -> key 1
	const uint8_t locked = GATE(0);
	run_phase(ncpu, PH_SEMA_PROBE);
	bool t4 = all_done(ncpu, PH_SEMA_PROBE);
	GATE(0) = 0;
	const uint8_t freed = GATE(0);
	puts_("  cpu0 lock=");
	putu(locked);
	puts_(" cpu1 steal=");
	putu(sema_probe[0]);
	puts_(" cpu1 release=");
	putu(sema_probe[1]);
	puts_(" cpu0 unlock=");
	putu(freed);
	puts_("\n");
	t4 = t4 && locked == 1 && sema_probe[0] == 1 && sema_probe[1] == 1 && freed == 0;

	run_phase(ncpu, PH_SEMA_STRESS);
	t4 = all_done(ncpu, PH_SEMA_STRESS) && t4;
	puts_("  guarded counter=");
	putu(sema_cnt);
	puts_(" / ");
	putu(T4_ITER * ncpu);
	puts_("\n");
	result("[T4] SEMA42", t4 && sema_cnt == T4_ITER * ncpu);

	puts_(failures ? "Some checks FAILED\n" : "All checks passed\n");
	puts_("BRINGUP DONE\n");
}

// ---------------------------------------------------------------- startup
void
reset_c(void)
{
	const uint32_t id = cpu_id();
	if (id == 0) {
		for (uint32_t* p = &__bss_start; p < &__bss_end; ++p) *p = 0;
		primary_main();
	}
	else {
		secondary_main(id);
	}
	while (true) __asm volatile("wfi");
}

// Set SP explicitly: do not depend on the model loading it from the vector table
__attribute__((naked)) void
reset_handler(void)
{
	__asm volatile("ldr sp, =__stack_top\n"
	               "b   reset_c\n");
}

void
default_handler(void)
{
	puts_("\n*** unexpected exception on cpu");
	putu(cpu_id());
	puts_(" ***\n");
	while (true) {}
}

typedef void (*Vector_t)(void);

__attribute__((section(".vectors"), used)) const Vector_t vectors[16 + 240] = {
    [0]             = (Vector_t) &__stack_top,
    [1]             = reset_handler,
    [2 ... 15]      = default_handler,
    [16 + 0]        = ipi0_handler,
    [16 + 1]        = ipi1_handler,
    [16 + 2 ... 255] = default_handler,
};
