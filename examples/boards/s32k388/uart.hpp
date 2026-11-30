#ifndef _MOS_DRIVERS_UART_
#define _MOS_DRIVERS_UART_

#include "kernel/ipc.hpp"
#include "kernel/async.hpp"

namespace MOS::Drivers
{
	// Line-oriented UART shared by all boards. The RX interrupt collects a
	// line into `buf` and signals it on '\n'; `send_line()` writes polled.
	//
	// `Port` is the hardware backend and only needs:
	//   bool try_read(char&)  read one byte if available
	//   void write(char)      blocking write of one byte
	template <typename Port, size_t N>
	struct SyncUart
	{
		using Buf_t = Kernel::IPC::SyncRxBuf_t<N>;

		Port port;
		Buf_t buf;

		MOS_INLINE SyncUart(Port _port): port(_port) {}

		[[nodiscard]] static constexpr size_t max_size() { return N; }

		// Call from the RX interrupt
		void read_line(auto&& oops)
		{
			char data;
			while (port.try_read(data)) {
				if (data == '\r') continue;
				Utils::IrqGuard_t guard;

				if (data == '\n') {
					buf.signal_from_isr();
				}
				else if (buf.len < (int32_t) N - 1) { // Keep room for '\0'
					buf.push(data);
				}
				else {
					oops();
				}
			}
		}

		void send_line(const char* msg)
		{
			if (!msg) return;
			while (*msg) {
				port.write(*msg++);
			}
			port.write('\n');
		}
	};

	// Line-oriented UART for coroutines. The RX interrupt assembles a line
	// and hands it over with `Channel_t::try_send()` (ISR-safe); a coroutine
	// gets it with `co_await recv()`. Up to DEPTH lines wait unread.
	template <typename Port, size_t N, uint32_t DEPTH = 4>
	struct AsyncUart
	{
		struct Line_t
		{
			char str[N];

			const char* as_str() const { return str; }
		};

		Port port;

		MOS_INLINE AsyncUart(Port _port): port(_port) {}

		[[nodiscard]] static constexpr size_t max_size() { return N; }

		// co_await recv() -> Line_t; co_await recv_for(t) -> {ok, value}
		auto recv() { return lines.recv(); }
		auto recv_for(Kernel::Async::Tick_t timeout) { return lines.recv_for(timeout); }

		// Call from the RX interrupt
		void read_line(auto&& oops)
		{
			char data;
			while (port.try_read(data)) {
				if (data == '\r') continue;

				if (data == '\n') {
					cur.str[len] = '\0';
					len          = 0;
					if (!lines.try_send(cur)) oops(); // DEPTH lines unread
				}
				else if (len < N - 1) { // Keep room for '\0'
					cur.str[len++] = data;
				}
				else {
					oops();
				}
			}
		}

		void send_line(const char* msg)
		{
			if (!msg) return;
			while (*msg) {
				port.write(*msg++);
			}
			port.write('\n');
		}

	private:
		Kernel::Async::Channel_t<Line_t, DEPTH> lines;
		Line_t cur {};
		size_t len = 0;
	};
}

#endif
