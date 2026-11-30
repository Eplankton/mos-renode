/*
 * S32K388 startup: vector table, .data/.bss setup, FPU, main() on cpu0.
 * The other cores (released by MC_ME with SMP) enter the scheduler through
 * mos_secondary_entry().
 *
 * Renode loads the ELF and sets cpu0's VTOR (renode/board.resc). Real
 * hardware additionally needs the boot header (IVT) at the start of flash
 * and an SRAM ECC initialisation; neither is provided here.
 */

#include <stdint.h>

#include "s32k388.h"

// Core clock in Renode's model (NVIC systickFrequency)
uint32_t SystemCoreClock = 320000000U;

extern uint32_t __stack_top;
extern uint32_t _sidata, _sdata, _edata, _sbss, _ebss, _sdtcm, _edtcm;

extern void     __libc_init_array(void);
extern int      main(void);
extern uint32_t mos_soc_cpu_id(void);
#if (MOS_CONF_NCPU > 1)
extern void mos_secondary_entry(void);
#endif

void Reset_Handler(void);

void
Default_Handler(void)
{
	while (1) {}
}

#define WEAK_ALIAS __attribute__((weak, alias("Default_Handler")))

void NMI_Handler(void) WEAK_ALIAS;
void HardFault_Handler(void) WEAK_ALIAS;
void MemManage_Handler(void) WEAK_ALIAS;
void BusFault_Handler(void) WEAK_ALIAS;
void UsageFault_Handler(void) WEAK_ALIAS;
void SVC_Handler(void) WEAK_ALIAS;
void DebugMon_Handler(void) WEAK_ALIAS;
void PendSV_Handler(void) WEAK_ALIAS;
void SysTick_Handler(void) WEAK_ALIAS;

void MSCM_INT0_IRQHandler(void) WEAK_ALIAS;
void MSCM_INT1_IRQHandler(void) WEAK_ALIAS;
void MSCM_INT2_IRQHandler(void) WEAK_ALIAS;
void MSCM_INT3_IRQHandler(void) WEAK_ALIAS;
void LPUART0_IRQHandler(void) WEAK_ALIAS;
void LPUART1_IRQHandler(void) WEAK_ALIAS;
void LPUART2_IRQHandler(void) WEAK_ALIAS;
void LPUART3_IRQHandler(void) WEAK_ALIAS;
void LPUART4_IRQHandler(void) WEAK_ALIAS;
void LPUART5_IRQHandler(void) WEAK_ALIAS;
void LPUART6_IRQHandler(void) WEAK_ALIAS;

typedef void (*Vector_t)(void);

#define IRQ(n) (16 + (n))

__attribute__((section(".isr_vector"), used)) const Vector_t __isr_vector[16 + S32K388_IRQ_COUNT] = {
    [0]  = (Vector_t) &__stack_top,
    [1]  = Reset_Handler,
    [2]  = NMI_Handler,
    [3]  = HardFault_Handler,
    [4]  = MemManage_Handler,
    [5]  = BusFault_Handler,
    [6]  = UsageFault_Handler,
    [7 ... 10] = Default_Handler,
    [11] = SVC_Handler,
    [12] = DebugMon_Handler,
    [13] = Default_Handler,
    [14] = PendSV_Handler,
    [15] = SysTick_Handler,

    [IRQ(0) ... IRQ(S32K388_IRQ_COUNT - 1)] = Default_Handler,

    [IRQ(MSCM_INT0_IRQn)] = MSCM_INT0_IRQHandler,
    [IRQ(MSCM_INT1_IRQn)] = MSCM_INT1_IRQHandler,
    [IRQ(MSCM_INT2_IRQn)] = MSCM_INT2_IRQHandler,
    [IRQ(MSCM_INT3_IRQn)] = MSCM_INT3_IRQHandler,
    [IRQ(LPUART0_IRQn)]   = LPUART0_IRQHandler,
    [IRQ(LPUART1_IRQn)]   = LPUART1_IRQHandler,
    [IRQ(LPUART2_IRQn)]   = LPUART2_IRQHandler,
    [IRQ(LPUART3_IRQn)]   = LPUART3_IRQHandler,
    [IRQ(LPUART4_IRQn)]   = LPUART4_IRQHandler,
    [IRQ(LPUART5_IRQn)]   = LPUART5_IRQHandler,
    [IRQ(LPUART6_IRQn)]   = LPUART6_IRQHandler,
};

void
Reset_Handler(void)
{
	SCB->VTOR = (uint32_t) __isr_vector;

	// Full access to CP10/CP11 (FPU) before any floating-point code runs
	SCB->CPACR |= (3UL << 20) | (3UL << 22);
	__DSB();
	__ISB();

	// Per-core data (DTCM, private to this core) starts zeroed on every core
	for (uint32_t* dst = &_sdtcm; dst < &_edtcm;) *dst++ = 0;

	if (mos_soc_cpu_id() != 0) {
#if (MOS_CONF_NCPU > 1)
		mos_secondary_entry();
#endif
		while (1) __WFI();
	}

	for (uint32_t *src = &_sidata, *dst = &_sdata; dst < &_edata;) *dst++ = *src++;
	for (uint32_t* dst = &_sbss; dst < &_ebss;) *dst++ = 0;

	__libc_init_array();
	main();

	while (1) {}
}
