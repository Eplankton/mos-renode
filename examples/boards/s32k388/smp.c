/*
 * S32K388 per-core setup and the SoC side of MOS's SMP support.
 *
 *   s32k388_core_init()  tick and IPI interrupt of the calling core
 *   mos_soc_cpu_id()     MSCM CPXNUM
 *   mos_soc_send_ipi()   MSCM inter-core interrupt channel 0
 *   mos_soc_start_cpu()  MC_ME core release (the core resets into
 *                        Reset_Handler, which calls mos_secondary_entry)
 */

#include <stdint.h>

#include "config.h"
#include "s32k388.h"

#define REG32(a) (*(volatile uint32_t*) (uintptr_t) (a))

#define MSCM_BASE      0x40260000U
#define MSCM_CPXNUM    (MSCM_BASE + 0x4)
#define IRCP_ISR(n, k) (MSCM_BASE + 0x200 + 0x20 * (n) + 8 * (k)) // Status of channel k on core n (W1C)
#define IRCP_IGR(n, k) (IRCP_ISR(n, k) + 4)                       // Write: raise it

#define MC_ME_BASE    0x402DC000U
#define CORE_PCONF(k) (MC_ME_BASE + 0x140 + 0x20 * (k)) // CCE: clock enable
#define CORE_PUPD(k)  (CORE_PCONF(k) + 0x4)             // CCUPD: apply
#define CORE_STAT(k)  (CORE_PCONF(k) + 0x8)             // CCS: running
#define CORE_ADDR(k)  (CORE_PCONF(k) + 0xC)             // Vector table of the core

#define IPI_CHANNEL 0 // MSCM_INT0_IRQn on the target core

extern const void* const __isr_vector[];

void
s32k388_core_init(void)
{
	NVIC_SetPriorityGrouping(0x03U); // 4 bits pre-emption, 0 bits sub-priority
	SysTick_Config(SystemCoreClock / MOS_CONF_SYSTICK);

#if (MOS_CONF_NCPU > 1)
	// Lowest priority: it only requests PendSV
	NVIC_SetPriority(MSCM_INT0_IRQn, (1U << __NVIC_PRIO_BITS) - 1);
	NVIC_EnableIRQ(MSCM_INT0_IRQn);
#endif
}

uint32_t
mos_soc_cpu_id(void)
{
	return REG32(MSCM_CPXNUM) & 0x3;
}

#if (MOS_CONF_NCPU > 1)
void
mos_soc_send_ipi(uint32_t cpu)
{
	REG32(IRCP_IGR(cpu, IPI_CHANNEL)) = 1;
}

void
MSCM_INT0_IRQHandler(void)
{
	const uint32_t me = mos_soc_cpu_id();
	REG32(IRCP_ISR(me, IPI_CHANNEL)) = REG32(IRCP_ISR(me, IPI_CHANNEL));
	SCB->ICSR = SCB_ICSR_PENDSVSET_Msk; // MOS::Arch::request_switch()
}

void
mos_soc_start_cpu(uint32_t cpu)
{
	// MC_ME core numbers of cpu0-3 (nxp-s32k388.repl: cores: [cpu0, cpu1, -, cpu3, cpu2])
	static const uint8_t mc_me_core[] = {0, 1, 4, 3};
	const uint32_t k = mc_me_core[cpu];

	REG32(CORE_ADDR(k))  = (uint32_t) __isr_vector;
	REG32(CORE_PCONF(k)) = 1;
	REG32(CORE_PUPD(k))  = 1;
	while ((REG32(CORE_STAT(k)) & 1) == 0) {}
}

// Kernel hook, on each secondary core before it schedules
void
mos_board_cpu_init(uint32_t cpu)
{
	(void) cpu;
	s32k388_core_init();
}
#endif
