#ifndef _MOS_BOARD_MPFS_ICICLE_
#define _MOS_BOARD_MPFS_ICICLE_

#include <cstdint>

#include "uart.hpp"
#include "ns16550_uart.hpp"

// PolarFire SoC Icicle Kit in Renode (platforms/boards/mpfs-icicle-kit.repl),
// MOS on U54_1 (core 0):
//   MMUART1 -> shell, MMUART2 -> machine hub,
//   LED0 on GPIO2 pin 16, button 1 (GPIO2 pin 30) selects the machine id.
namespace MOS::Boards::MpfsIcicle
{
	using Stdio = Drivers::SyncUart<Drivers::Ns16550WideUart, MOS_CONF_SHELL_BUF_SIZE>;
	using Hub   = Drivers::AsyncUart<Drivers::Ns16550WideUart, 32>;

	namespace Detail
	{
		constexpr uintptr_t MMUART1_BASE = 0x2010'0000;
		constexpr uintptr_t MMUART2_BASE = 0x2010'2000;
		constexpr uintptr_t GPIO2_BASE   = 0x2012'2000; // MPFS_GPIO model
		constexpr uintptr_t PLIC_BASE    = 0x0C00'0000;

		// The divisor is ignored by Renode; the MSS APB clock on the kit.
		constexpr uint32_t UART_CLOCK_HZ = 150'000'000;
		constexpr uint32_t BAUD          = 115200;

		constexpr uint32_t IRQ_MMUART1 = 91; // PLIC sources
		constexpr uint32_t IRQ_MMUART2 = 92;

		constexpr uint32_t PIN_LED = 16;
		constexpr uint32_t PIN_ID  = 30;

		inline volatile uint32_t& reg(uintptr_t addr)
		{
			return *reinterpret_cast<volatile uint32_t*>(addr);
		}

		// MPFS GPIO: one config register per pin, then input/output words
		constexpr uint32_t GPIO_CFG_OUT = 1U << 0; // Output register enable
		constexpr uint32_t GPIO_CFG_IN  = 1U << 1; // Input register enable
		constexpr uint32_t GPIO_CFG_BUF = 1U << 2; // Output buffer enable

		inline volatile uint32_t& gpio_cfg(uint32_t pin) { return reg(GPIO2_BASE + 4 * pin); }
		inline volatile uint32_t& gpio_in  = reg(GPIO2_BASE + 0x84);
		inline volatile uint32_t& gpio_out = reg(GPIO2_BASE + 0x88);

		inline char machine_id = '2';
		inline bool led_on     = false;

		inline void gpio_init()
		{
			// Sample the id button first and keep it: it is a power-on setting.
			// The button is active low (pressed = 0).
			gpio_cfg(PIN_ID) = GPIO_CFG_IN;
			machine_id       = (gpio_in & (1U << PIN_ID)) ? '2' : '1';

			gpio_cfg(PIN_LED) = GPIO_CFG_OUT | GPIO_CFG_BUF;
			gpio_out &= ~(1U << PIN_LED); // LED off
		}

		// Route a PLIC source to this hart's machine-mode context. The model
		// has no priorities (prioritiesEnabled: false); they are set anyway.
		inline void plic_enable(uint32_t source)
		{
			const uint32_t ctx = Arch::plic_context(Arch::hart());
			reg(PLIC_BASE + 4 * source) = 1;
			reg(PLIC_BASE + 0x2000 + 0x80 * ctx + 4 * (source / 32)) |= 1U << (source % 32);
		}

		inline void irq_init()
		{
			const uint32_t ctx = Arch::plic_context(Arch::hart());
			reg(PLIC_BASE + 0x20'0000 + 0x1000 * ctx) = 0; // Threshold: accept every priority
			plic_enable(IRQ_MMUART1);
			plic_enable(IRQ_MMUART2);
		}

		inline Stdio stdio_instance {Drivers::Ns16550WideUart {MMUART1_BASE}};
		inline Hub hub_instance {Drivers::Ns16550WideUart {MMUART2_BASE}};
	}

	inline Stdio& stdio() { return Detail::stdio_instance; }
	inline Hub& hub() { return Detail::hub_instance; }

	// The system tick (CLINT) is started by the scheduler.
	inline void init()
	{
		Detail::gpio_init();
		stdio().port.init(Detail::UART_CLOCK_HZ, Detail::BAUD);
		hub().port.init(Detail::UART_CLOCK_HZ, Detail::BAUD);
		Detail::irq_init();
	}

	// The output word reads back only enabled outputs; keep the state here.
	inline void led_toggle()
	{
		Detail::led_on = !Detail::led_on;
		if (Detail::led_on) Detail::gpio_out |= 1U << Detail::PIN_LED;
		else Detail::gpio_out &= ~(1U << Detail::PIN_LED);
	}

	inline char machine_id() { return Detail::machine_id; }
}

extern "C" MOS_USED inline void MOS_PUTCHAR(char ch)
{
	MOS::Boards::MpfsIcicle::stdio().port.write(ch);
}

extern "C" MOS_USED inline void mos_external_irq(uint32_t source)
{
	using namespace MOS::Boards::MpfsIcicle;

	if (source == Detail::IRQ_MMUART1) {
		stdio().read_line([] { LOG("Oops! Command too long!"); });
	}
	else if (source == Detail::IRQ_MMUART2) {
		hub().read_line([] { LOG("Oops! Buffer Overflow!"); });
	}
}

#endif
