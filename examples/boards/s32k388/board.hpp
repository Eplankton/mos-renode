#ifndef _MOS_BOARD_S32K388_EVB_
#define _MOS_BOARD_S32K388_EVB_

#include <cstdint>

#include "uart.hpp"
#include "lpuart.hpp"

extern "C" void s32k388_core_init(); // smp.c: tick + IPI of the calling core

// NXP S32K388-EVB in Renode (platforms/boards/nxp-s32k388evb.repl). The board
// I/O belongs to cpu0; with SMP the other cores run tasks only.
//   LPUART2 -> shell, LPUART3 -> machine hub,
//   LED1 green on pad 183 (PTF23), SW10 on pad 1 (PTA1) selects the machine id.
namespace MOS::Boards::S32K388Evb
{
	using Stdio = Drivers::SyncUart<Drivers::NxpLpuart, MOS_CONF_SHELL_BUF_SIZE>;
	using Hub   = Drivers::AsyncUart<Drivers::NxpLpuart, 32>;

	namespace Detail
	{
		constexpr uintptr_t LPUART2_BASE = 0x4033'0000;
		constexpr uintptr_t LPUART3_BASE = 0x4033'4000;
		constexpr uintptr_t SIUL2_BASE   = 0x4029'0000;
		constexpr uintptr_t MSCM_BASE    = 0x4026'0000;

		// LPUART functional clock in Renode's model
		constexpr uint32_t UART_CLOCK_HZ = 24'000'000;
		constexpr uint32_t BAUD          = 115200;

		constexpr uint32_t PAD_LED = 183;
		constexpr uint32_t PAD_ID  = 1;

		constexpr uint32_t MSCR_IBE = 1U << 19; // Input buffer enable
		constexpr uint32_t MSCR_OBE = 1U << 21; // Output buffer enable

		template <typename T = uint32_t>
		inline volatile T& reg(uintptr_t addr)
		{
			return *reinterpret_cast<volatile T*>(addr);
		}

		// SIUL2: pad configuration and byte-wide pad data. The byte order is
		// reversed within each 32-bit word, hence `pad ^ 3`.
		inline volatile uint32_t& mscr(uint32_t pad) { return reg(SIUL2_BASE + 0x240 + 4 * pad); }
		inline volatile uint8_t& gpdo(uint32_t pad) { return reg<uint8_t>(SIUL2_BASE + 0x1300 + (pad ^ 3)); }
		inline volatile uint8_t& gpdi(uint32_t pad) { return reg<uint8_t>(SIUL2_BASE + 0x1500 + (pad ^ 3)); }

		// MSCM: deliver a shared interrupt to the given cores only (bit n = cpu n)
		inline void irq_route(IRQn_Type irq, uint16_t cores)
		{
			reg<uint16_t>(MSCM_BASE + 0x880 + 2 * irq) = cores;
		}

		inline char machine_id = '2';
		inline uint8_t led_state = 0;

		inline void gpio_init()
		{
			// Sample the id strap first and keep it: it is a power-on setting.
			mscr(PAD_ID) |= MSCR_IBE;
			machine_id = (gpdi(PAD_ID) & 1) ? '1' : '2';

			gpdo(PAD_LED) = led_state;
			mscr(PAD_LED) |= MSCR_OBE;
		}

		inline void irq_enable(IRQn_Type irq, uint32_t priority)
		{
			irq_route(irq, 1U << 0); // cpu0
			NVIC_SetPriority(irq, NVIC_EncodePriority(NVIC_GetPriorityGrouping(), priority, 0));
			NVIC_EnableIRQ(irq);
		}

		inline Stdio stdio_instance {Drivers::NxpLpuart {LPUART2_BASE}};
		inline Hub hub_instance {Drivers::NxpLpuart {LPUART3_BASE}};
	}

	inline Stdio& stdio() { return Detail::stdio_instance; }
	inline Hub& hub() { return Detail::hub_instance; }

	inline void init()
	{
		s32k388_core_init();

		Detail::gpio_init();
		stdio().port.init(Detail::UART_CLOCK_HZ, Detail::BAUD);
		hub().port.init(Detail::UART_CLOCK_HZ, Detail::BAUD);
		Detail::irq_enable(LPUART2_IRQn, 0);
		Detail::irq_enable(LPUART3_IRQn, 1);
	}

	// GPDO reads back the pad level, not the written value: keep the state.
	inline void led_toggle()
	{
		Detail::led_state ^= 1;
		Detail::gpdo(Detail::PAD_LED) = Detail::led_state;
	}

	inline char machine_id() { return Detail::machine_id; }
}

extern "C" MOS_USED inline void MOS_PUTCHAR(char ch)
{
	MOS::Boards::S32K388Evb::stdio().port.write(ch);
}

extern "C" MOS_USED inline void LPUART2_IRQHandler()
{
	MOS::Boards::S32K388Evb::stdio().read_line(
	    [] { LOG("Oops! Command too long!"); }
	);
}

extern "C" MOS_USED inline void LPUART3_IRQHandler()
{
	MOS::Boards::S32K388Evb::hub().read_line(
	    [] { LOG("Oops! Buffer Overflow!"); }
	);
}

#endif
