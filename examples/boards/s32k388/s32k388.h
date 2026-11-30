/*
 * Minimal CMSIS device header for the NXP S32K388 (Cortex-M7 r1p2, 4 cores).
 *
 * Only what MOS and this board use: core exceptions, the MSCM inter-core
 * interrupts and the LPUART vectors. NXP's full header (RTD) can replace it.
 */

#ifndef S32K388_H
#define S32K388_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum
{
	// Cortex-M7 exceptions
	NonMaskableInt_IRQn   = -14,
	HardFault_IRQn        = -13,
	MemoryManagement_IRQn = -12,
	BusFault_IRQn         = -11,
	UsageFault_IRQn       = -10,
	SVCall_IRQn           = -5,
	DebugMonitor_IRQn     = -4,
	PendSV_IRQn           = -2,
	SysTick_IRQn          = -1,

	// Interrupts routed by MSCM (IRSPRCn selects the target cores)
	MSCM_INT0_IRQn = 0, // Inter-core interrupt channels 0-3
	MSCM_INT1_IRQn = 1,
	MSCM_INT2_IRQn = 2,
	MSCM_INT3_IRQn = 3,
	LPUART0_IRQn   = 141,
	LPUART1_IRQn   = 142,
	LPUART2_IRQn   = 143,
	LPUART3_IRQn   = 144,
	LPUART4_IRQn   = 145,
	LPUART5_IRQn   = 146,
	LPUART6_IRQn   = 147,
} IRQn_Type;

#define S32K388_IRQ_COUNT 240

#define __CM7_REV              0x0102U
#define __MPU_PRESENT          1U
#define __NVIC_PRIO_BITS       4U
#define __Vendor_SysTickConfig 0U
#define __FPU_PRESENT          1U
#define __FPU_DP               1U
#define __ICACHE_PRESENT       1U
#define __DCACHE_PRESENT       1U
#define __DTCM_PRESENT         1U
#define __VTOR_PRESENT         1U

#include "core_cm7.h"

extern uint32_t SystemCoreClock;

#ifdef __cplusplus
}
#endif

#endif
