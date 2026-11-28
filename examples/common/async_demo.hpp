#ifndef _MOS_TESTS_ASYNC_DEMO_
#define _MOS_TESTS_ASYNC_DEMO_

#include "kernel.hpp"

// Async demo (MOS_ASYNC_DEMO=ON): jobs that plain tasks do badly.
//
//  boot   probes three devices concurrently with when_all().
//  link   request/response with the other machine over the hub UART. Each
//         request waits 100 ms for its answer and is retried up to 3 times,
//         written as an ordinary loop. The UART's RX interrupt feeds the
//         coroutines through a Channel_t. Alone, the peer never answers;
//         with `MOS_ASYNC_DEMO=ON ./emulation/run.sh <board> multi`, M1 and
//         M2 ping each other and each ignores every 4th request (a retry).
//  fleet  32 sensors, one coroutine each with its own period, sharing one
//         table without a lock (they all run on one executor). Every 10 s
//         an Event_t stops the whole fleet (cooperative cancellation) and a
//         new one starts with new periods. Prints what it costs in RAM.
//
// Executors: async/io (pri 3) runs boot and the link, async/work (pri 40)
// the fleet.
namespace MOS::Test::AsyncDemo
{
	using namespace Kernel;
	using Async::Future_t;
	using Tick_t = Task::Tick_t;

	inline Async::Executor_t io {"async/io", 3};
	inline Async::Executor_t worker {"async/work", 40};

	MOS_INLINE inline const char*
	here() { return Task::current()->get_name(); }

	// ==========================================================
	// link: request/response with timeout and retries
	// ==========================================================
	constexpr Tick_t PING_PERIOD   = 2000_ms;
	constexpr Tick_t REPLY_TIMEOUT = 100_ms;
	constexpr uint32_t TRIES       = 3;
	constexpr uint32_t DROP_EVERY  = 4; // Requests ignored on purpose

	inline Async::Channel_t<uint32_t, 4> answers; // Sequence numbers

	// "PING <id> <seq>" / "PONG <id> <seq>"
	struct Msg_t
	{
		bool ping;
		char from;
		uint32_t seq;
	};

	inline bool parse(const char* s, Msg_t& msg)
	{
		const bool ping = s[0] == 'P' && s[1] == 'I' && s[2] == 'N' && s[3] == 'G';
		const bool pong = s[0] == 'P' && s[1] == 'O' && s[2] == 'N' && s[3] == 'G';
		if (!(ping || pong) || s[4] != ' ' || s[5] == '\0' || s[6] != ' ') return false;

		msg = {ping, s[5], 0};
		for (const char* p = s + 7; *p >= '0' && *p <= '9'; p++) {
			msg.seq = msg.seq * 10 + (uint32_t) (*p - '0');
		}
		return true;
	}

	template <typename Hub>
	inline void send(Hub& hub, const char* kind, char me, uint32_t seq)
	{
		char line[24];
		snprintf_(line, sizeof(line), "%s %c %u", kind, me, (unsigned) seq);
		hub.send_line(line);
	}

	// Answers the peer's requests and hands its answers to `request()`.
	// `hub` is a reference into the frame; fine here, the hub is a global.
	template <typename Hub>
	inline Future_t<> link_rx(Hub& hub, char me)
	{
		uint32_t pings = 0;
		while (true) {
			const auto line = co_await hub.recv(); // From the RX interrupt
			Msg_t msg;
			if (!parse(line.as_str(), msg) || msg.from == me) continue;

			if (msg.ping) {
				if (++pings % DROP_EVERY == 0) continue; // "Lost"
				send(hub, "PONG", me, msg.seq);
			}
			else {
				answers.try_send(msg.seq);
			}
		}
	}

	struct Reply_t
	{
		bool ok;
		uint32_t tries;
		Tick_t rtt; // Of the answered try
	};

	// One request, the way it reads in a protocol spec: send, wait up to
	// 100 ms for the matching answer, try again, give up after 3 tries.
	template <typename Hub>
	inline Future_t<Reply_t> request(Hub& hub, char me, uint32_t seq)
	{
		for (uint32_t t = 1; t <= TRIES; t++) {
			const auto t0 = Async::now();
			send(hub, "PING", me, seq);

			while (true) { // Skip late answers to earlier requests
				const Tick_t spent = Async::now() - t0;
				if (spent >= REPLY_TIMEOUT) break;

				auto r = co_await answers.recv_for(REPLY_TIMEOUT - spent);
				if (!r) break; // Timed out: next try
				if (r.value == seq) co_return Reply_t {true, t, Async::now() - t0};
			}
		}
		co_return Reply_t {false, TRIES, 0};
	}

	template <typename Hub>
	inline Future_t<> link_client(Hub& hub, char me)
	{
		bool online = true; // Report the first failure
		for (uint32_t seq = 1;; seq++) {
			co_await Async::delay(PING_PERIOD);
			const auto rep = co_await request(hub, me, seq);

			if (rep.ok && rep.tries == 1) {
				LOG("[%s] PING #%u: answered in %u ms", here(), seq, rep.rtt);
			}
			else if (rep.ok) {
				LOG("[%s] PING #%u: no answer, answered on try %u in %u ms", here(), seq, rep.tries, rep.rtt);
			}
			else if (online) {
				LOG("[%s] PING #%u: no answer after %u tries of %u ms, peer offline", here(), seq, TRIES, REPLY_TIMEOUT);
			}
			online = rep.ok;
		}
	}

	// ==========================================================
	// fleet: many concurrent sensors, cooperative cancellation
	// ==========================================================
	constexpr uint32_t SENSORS = 32;
	constexpr Tick_t FLEET_RUN = 10000_ms;

	struct Sensor_t
	{
		Tick_t period;
		uint32_t reads;
		int32_t value;
	};

	// Only touched by coroutines on async/work, which never preempt each
	// other: no lock needed.
	inline Sensor_t table[SENSORS];
	inline Async::Event_t reconfigure;
	inline Async::Sema_t sensor_stopped;

	MOS_INLINE inline Tick_t
	period_of(uint32_t id, uint32_t gen) { return 10_ms + (id * 37 + gen * 11) % 91; }

	MOS_INLINE inline int32_t
	read_adc(uint32_t id, uint32_t n)
	{
		uint32_t h = (id * 131 + n) * 2654435761u;
		return (int32_t) ((h ^ (h >> 15)) & 0xFFF);
	}

	inline Future_t<> sensor(uint32_t id)
	{
		auto& s = table[id];
		while (true) {
			auto r = co_await Async::when_any(Async::delay(s.period), reconfigure.wait());
			if (r.index() == 1) break; // Asked to stop: leave at this wait
			s.value = read_adc(id, s.reads);
			s.reads += 1;
		}
		sensor_stopped.signal();
	}

	inline Future_t<> fleet()
	{
		for (uint32_t gen = 1;; gen++) {
			Tick_t lo = TICK_INV, hi = 0;
			uint32_t expected = 0;
			for (uint32_t i = 0; i < SENSORS; i++) {
				table[i] = {period_of(i, gen), 0, 0};
				lo       = table[i].period < lo ? table[i].period : lo;
				hi       = table[i].period > hi ? table[i].period : hi;
				expected += FLEET_RUN / table[i].period;
			}

			reconfigure.reset();
			const auto base = Async::frame_stats().live_bytes;
			for (uint32_t i = 0; i < SENSORS; i++) {
				Async::spawn(sensor(i), worker);
			}
			const uint32_t bytes = Async::frame_stats().live_bytes - base;

			LOG("[%s] fleet #%u: %u sensors, periods %u..%u ms", here(), gen, SENSORS, lo, hi);
			LOG(
			    "[%s]   RAM: %u B of coroutine frames (%u B each); as tasks: %u B of stacks, and at most %u tasks",
			    here(), bytes, bytes / SENSORS, SENSORS * MOS_CONF_PAGE_SIZE, Macro::TASK_MAX
			);

			co_await Async::delay(FLEET_RUN);

			uint32_t reads = 0;
			for (const auto& s: table) reads += s.reads;
			LOG("[%s] fleet #%u: %u reads in %u s (expected %u), reconfiguring", here(), gen, reads, FLEET_RUN / 1000_ms, expected);

			const auto t0 = Async::now();
			reconfigure.set(); // Every sensor leaves at its next wait
			for (uint32_t i = 0; i < SENSORS; i++) {
				co_await sensor_stopped.wait();
			}
			LOG(
			    "[%s] fleet #%u: stopped in %u ms, %u B of frames left",
			    here(), gen, Async::now() - t0, Async::frame_stats().live_bytes - base
			);
		}
	}

	// ==========================================================
	// boot
	// ==========================================================
	inline Future_t<Tick_t> probe(Tick_t latency)
	{
		co_await Async::delay(latency); // Stands for a bus transaction
		co_return latency;
	}

	template <typename Hub>
	inline Future_t<> boot(Hub& hub, char me)
	{
		LOG("[%s] === async demo on M%c ===", here(), me);

		const auto t0 = Async::now();
		auto [imu, baro, flash] =
		    co_await Async::when_all(probe(30_ms), probe(50_ms), probe(80_ms));
		LOG(
		    "[%s] boot: imu, baro, flash ready in %u ms (one by one: %u ms)",
		    here(), Async::now() - t0, imu + baro + flash
		);

		Async::spawn(link_rx(hub, me), io);
		Async::spawn(link_client(hub, me), io);
		Async::spawn(fleet(), worker);
	}

	template <typename Hub>
	inline void launch(Hub& hub, char me) { Async::spawn(boot(hub, me), io); }
}

#endif
