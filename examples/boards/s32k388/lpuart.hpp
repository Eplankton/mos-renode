#ifndef _MOS_DRIVERS_NXP_LPUART_
#define _MOS_DRIVERS_NXP_LPUART_

#include <cstdint>

namespace MOS::Drivers
{
	// NXP LPUART backend for `SyncUart` (S32K3 / i.MX RT layout, with the
	// VERID/PARAM/GLOBAL/PINCFG block). Control registers take 32-bit
	// accesses only. TIE stays off: its IRQ line is shared with RX.
	struct NxpLpuart
	{
		uintptr_t base;

		enum Reg : uint32_t
		{
			BAUD = 0x10,
			STAT = 0x14,
			CTRL = 0x18,
			DATA = 0x1C,
		};

		static constexpr uint32_t CTRL_RE   = 1U << 18;
		static constexpr uint32_t CTRL_TE   = 1U << 19;
		static constexpr uint32_t CTRL_RIE  = 1U << 21;
		static constexpr uint32_t STAT_OR   = 1U << 19; // W1C
		static constexpr uint32_t STAT_RDRF = 1U << 21;
		static constexpr uint32_t STAT_TDRE = 1U << 23;

		static constexpr uint32_t OSR = 16;

		volatile uint32_t& reg(Reg r) const
		{
			return *reinterpret_cast<volatile uint32_t*>(base + r);
		}

		// 8N1, interrupt when a byte is received.
		void init(uint32_t clock_hz, uint32_t baud) const
		{
			reg(CTRL) = 0;
			reg(BAUD) = ((OSR - 1) << 24) | ((clock_hz / (OSR * baud)) & 0x1FFF);
			reg(CTRL) = CTRL_RE | CTRL_TE | CTRL_RIE;
		}

		bool try_read(char& data) const
		{
			const uint32_t stat = reg(STAT);
			if (stat & STAT_OR) reg(STAT) = STAT_OR; // An overrun stalls RX until cleared
			if ((stat & STAT_RDRF) == 0) return false;
			data = (char) reg(DATA);
			return true;
		}

		void write(char data) const
		{
			while ((reg(STAT) & STAT_TDRE) == 0);
			reg(DATA) = (uint8_t) data;
		}
	};
}

#endif
