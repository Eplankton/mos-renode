#ifndef _MOS_TESTS_ASYNC_
#define _MOS_TESTS_ASYNC_

#include "kernel.hpp"

// Async (coroutine) tests, run at the end of the policy test battery. Each
// prints one `[TEST] Async ...` verdict line. The plain task that drives them
// enters async code through `Async::block_on()`.
namespace MOS::Test::AsyncTests
{
	using namespace Kernel;
	using Async::Future_t;
	using Tick_t = Task::Tick_t;

	// Tick wrap: a wake tick just past the wrap still sorts after one before it.
	static_assert(Async::tick_before(0xFFFF'FFF0u, 0x10u));
	static_assert(!Async::tick_before(0x10u, 0xFFFF'FFF0u));

	// A second executor with a higher priority than the default one (63).
	inline Async::Executor_t exec_b {"async/b", 30};

	MOS_INLINE inline bool
	in_range(uint32_t v, uint32_t lo, uint32_t hi) { return v >= lo && v <= hi; }

	// Milliseconds since `t0` (an `Async::now()` reading). Checks and output
	// are in ms so they hold for any MOS_CONF_SYSTICK.
	MOS_INLINE inline uint32_t
	elapsed_ms(Tick_t t0) { return (Async::now() - t0) * 1000 / MOS_CONF_SYSTICK; }

	MOS_INLINE inline bool
	on(Async::Executor_t& ex) { return Task::current() == ex.task(); }

	MOS_INLINE inline const char*
	verdict(bool ok) { return ok ? "PASS" : "FAIL"; }

	inline Future_t<uint32_t> nap(Tick_t ticks)
	{
		co_await Async::delay(ticks);
		co_return ticks;
	}

	// An idle executor must block. While a coroutine sleeps, a task below
	// every executor's priority keeps running (a spinning executor starves it).
	inline void idle_test()
	{
		static volatile uint32_t spins = 0;
		static volatile bool stop      = false;

		auto low = [] {
			while (!stop) {
				spins += 1;
				Task::yield(); // Lets COOP switch, harmless elsewhere
			}
		};

		auto body = []() -> Future_t<uint32_t> {
			const auto t0 = Async::now();
			co_await Async::delay(100_ms);
			co_return elapsed_ms(t0);
		};

		Task::create(low, Macro::PRI_MIN - 1, "as/low");
		const uint32_t before = spins;
		const uint32_t dt     = Async::block_on(body());
		const uint32_t ran    = spins - before;
		stop                  = true;
		Task::delay(5_ms); // `low` returns and exits

		const bool ok = in_range(dt, 100, 110) && ran > 0;
		kprintf("[TEST] Async idle: delay=%ums low-pri spins=%u -> %s\n", dt, ran, verdict(ok));
	}

	// when_all: children run concurrently, so the wait is the longest child.
	inline void when_all_test()
	{
		struct Res_t
		{
			uint32_t dt, sum;
		};

		auto body = []() -> Future_t<Res_t> {
			const auto t0     = Async::now();
			auto [a, b, c]    = co_await Async::when_all(nap(30_ms), nap(50_ms), nap(80_ms));
			co_return Res_t {elapsed_ms(t0), a + b + c};
		};

		const auto res = Async::block_on(body());
		const bool ok  = res.sum == 160_ms && in_range(res.dt, 80, 90);
		kprintf("[TEST] Async when_all: 30+50+80ms in %ums -> %s\n", res.dt, verdict(ok));
	}

	// Sema_t: timeout, wake-up from a plain task (same call an ISR would
	// make), token hand-off and the cancelled timer of a woken waiter.
	inline void sema_test()
	{
		static Async::Sema_t sema;

		struct Res_t
		{
			bool r1, r2, r3, r4;
			uint32_t dt1, dt2;
		};

		auto signaller = [] {
			Task::delay(70_ms);
			sema.signal();
		};

		auto body = []() -> Future_t<Res_t> {
			Res_t res {};
			auto t0 = Async::now();
			res.r1  = co_await sema.wait_for(50_ms); // Nobody signals: times out
			res.dt1 = elapsed_ms(t0);

			t0      = Async::now();
			res.r2  = co_await sema.wait_for(500_ms); // Signalled at ~70 ms
			res.dt2 = elapsed_ms(t0);
			res.r3  = sema.try_wait(); // The token went to the waiter

			sema.signal();
			res.r4 = co_await sema.wait_for(0); // Token available: no wait
			co_return res;
		};

		Task::create(signaller, 1, "as/sig");
		const auto r = Async::block_on(body());
		const bool ok = !r.r1 && in_range(r.dt1, 50, 55) &&
		                r.r2 && in_range(r.dt2, 15, 30) &&
		                !r.r3 && r.r4;
		kprintf(
		    "[TEST] Async sema: timeout@%ums signal@%ums -> %s\n",
		    r.dt1, r.dt2, verdict(ok)
		);
	}

	// Channel_t across executors: FIFO order, a full channel suspends the
	// sender, try_send()/try_recv() from a plain task.
	inline void channel_test()
	{
		constexpr uint32_t COUNT = 20;
		static Async::Channel_t<uint32_t, 2> ch;
		static volatile uint32_t max_len = 0;

		auto producer = []() -> Future_t<> {
			for (uint32_t i = 0; i < COUNT; i++) {
				co_await ch.send(i);
				if (ch.size() > max_len) max_len = ch.size();
			}
		};

		auto consumer = []() -> Future_t<uint32_t> {
			uint32_t in_order = 0;
			for (uint32_t i = 0; i < COUNT; i++) {
				const uint32_t v = co_await ch.recv();
				in_order += (v == i);
				if (i % 5 == 0) co_await Async::delay(5_ms); // Producer fills up
			}
			co_return in_order;
		};

		Async::spawn(producer(), exec_b);
		const uint32_t in_order = Async::block_on(consumer());

		const bool s1 = ch.try_send(100), s2 = ch.try_send(101), s3 = ch.try_send(102);
		uint32_t v1 = 0, v2 = 0, v3 = 0;
		const bool g1 = ch.try_recv(v1), g2 = ch.try_recv(v2), g3 = ch.try_recv(v3);

		const bool ok = in_order == COUNT && max_len == 2 &&
		                s1 && s2 && !s3 && g1 && g2 && !g3 &&
		                v1 == 100 && v2 == 101;
		kprintf(
		    "[TEST] Async channel: in-order=%u/%u max-len=%u -> %s\n",
		    in_order, COUNT, max_len, verdict(ok)
		);
	}

	// Moves to exec_b and ends there.
	inline Future_t<bool> hop()
	{
		co_await Async::switch_to(exec_b);
		bool ok = on(exec_b);
		co_await Async::delay(5_ms); // A timer on exec_b
		co_return ok && on(exec_b);
	}

	// switch_to() moves a coroutine between executors (tasks). A child that
	// ends on another executor resumes its parent on the parent's executor.
	inline void switch_test()
	{
		auto body = []() -> Future_t<uint32_t> {
			auto& home   = Async::executor();
			uint32_t pass = on(home);

			co_await Async::switch_to(exec_b);
			pass += on(exec_b);
			co_await Async::switch_to(home);
			pass += on(home);

			pass += co_await hop(); // Child ends on exec_b ...
			pass += on(home);       // ... we continue at home

			auto [x, y] = co_await Async::when_all(hop(), nap(10_ms)); // Last may end on exec_b
			pass += on(home) + (x && y == 10_ms);
			co_return pass;
		};

		const uint32_t pass = Async::block_on(body());
		kprintf("[TEST] Async switch_to: checks=%u/7 -> %s\n", pass, verdict(pass == 7));
	}

	inline Async::Sema_t sleepers_done;

	inline Future_t<> sleeper(uint32_t i)
	{
		co_await Async::delay(1 + i % 37);
		sleepers_done.signal();
	}

	// No fixed queue: many coroutines sleep at once.
	inline void many_test()
	{
		constexpr uint32_t N = 100;

		auto body = []() -> Future_t<uint32_t> {
			uint32_t started = 0;
			for (uint32_t i = 0; i < N; i++) {
				started += Async::spawn(sleeper(i));
			}
			for (uint32_t i = 0; i < started; i++) {
				co_await sleepers_done.wait();
			}
			co_return started;
		};

		const auto t0      = Async::now();
		const uint32_t n   = Async::block_on(body());
		const uint32_t dt  = elapsed_ms(t0);
		const bool ok      = n == N && dt < 60;
		kprintf("[TEST] Async %u sleepers: all done in %ums -> %s\n", n, dt, verdict(ok));
	}

	inline Async::Channel_t<uint32_t, 2> any_ch;
	inline Async::Sema_t any_sema;

	inline void any_feeder()
	{
		Task::delay(10_ms);
		any_ch.try_send(42); // What an ISR would do
	}

	// when_any: the first event wins and the others are withdrawn, so no
	// value or token is lost and no withdrawn timer fires later.
	inline void when_any_test()
	{
		struct Res_t
		{
			uint32_t idx1, dt1, idx2, val2, dt2, idx3, dt4;
			bool kept;
		};

		auto body = []() -> Future_t<Res_t> {
			Res_t r {};

			// 1. Nothing arrives: the delay wins
			auto t0 = Async::now();
			auto a  = co_await Async::when_any(any_ch.recv(), Async::delay(30_ms));
			r.idx1  = a.index();
			r.dt1   = elapsed_ms(t0);

			// 2. A task sends after 10 ms: the channel wins, its 100 ms timer
			//    is withdrawn
			Task::create(any_feeder, 1, "as/feed");
			t0     = Async::now();
			auto b = co_await Async::when_any(any_ch.recv(), Async::delay(100_ms));
			r.idx2 = b.index();
			r.val2 = b.index() == 0 ? std::get<0>(b) : 0;
			r.dt2  = elapsed_ms(t0);

			// 3. Both ready: the first listed wins, the other keeps its value
			any_sema.signal();
			any_ch.try_send(7);
			auto c     = co_await Async::when_any(any_sema.wait(), any_ch.recv());
			r.idx3     = c.index();
			uint32_t v = 0;
			r.kept     = any_ch.try_recv(v) && v == 7;

			// 4. Spans the withdrawn deadline of step 2: must not end early
			t0 = Async::now();
			co_await Async::delay(120_ms);
			r.dt4 = elapsed_ms(t0);
			co_return r;
		};

		const auto r  = Async::block_on(body());
		const bool ok = r.idx1 == 1 && in_range(r.dt1, 30, 32) &&
		                r.idx2 == 0 && r.val2 == 42 && in_range(r.dt2, 10, 14) &&
		                r.idx3 == 0 && r.kept && in_range(r.dt4, 120, 122);
		kprintf(
		    "[TEST] Async when_any: timeout@%ums value@%ums first-listed=%u kept=%d -> %s\n",
		    r.dt1, r.dt2, r.idx3, r.kept, verdict(ok)
		);
	}

	inline Async::Event_t stop_ev;
	inline Async::Sema_t workers_stopped;
	inline volatile uint32_t worker_runs = 0;

	// A stoppable worker: besides its timer it waits on `stop_ev`.
	inline Future_t<> worker(Tick_t period)
	{
		while (true) {
			auto r = co_await Async::when_any(Async::delay(period), stop_ev.wait());
			if (r.index() == 1) break; // Asked to stop
			worker_runs += 1;
		}
		workers_stopped.signal();
	}

	// Cooperative cancellation: one Event_t stops every worker at its next
	// wait and their frames are freed. Also checks the frame accounting and
	// the flag behind the blocking-call guard.
	inline void cancel_test()
	{
		constexpr uint32_t N = 10;

		struct Res_t
		{
			uint32_t spawned, frames, runs, stop_dt, left;
			bool in_coro;
		};

		auto body = []() -> Future_t<Res_t> {
			Res_t r {};
			r.in_coro       = Task::current()->in_coro;
			const auto base = Async::frame_stats().live_frames;

			stop_ev.reset();
			for (uint32_t i = 0; i < N; i++) {
				r.spawned += Async::spawn(worker(3 + i));
			}
			r.frames = Async::frame_stats().live_frames - base;

			co_await Async::delay(50_ms);
			const auto t0 = Async::now();
			stop_ev.set();
			for (uint32_t i = 0; i < r.spawned; i++) {
				co_await workers_stopped.wait();
			}
			r.stop_dt = elapsed_ms(t0);
			r.runs    = worker_runs;
			r.left    = Async::frame_stats().live_frames - base;
			co_return r;
		};

		const auto r  = Async::block_on(body());
		const bool ok = r.spawned == N && r.frames == N && r.runs > 0 &&
		                r.stop_dt <= 1 && r.left == 0 && // Within 1 ms (one tick at 1 kHz)
		                r.in_coro && !Task::current()->in_coro;
		kprintf(
		    "[TEST] Async cancel: %u workers stopped in %ums, frames %u -> %u -> %s\n",
		    r.spawned, r.stop_dt, r.frames, r.left, verdict(ok)
		);
	}

	inline void run()
	{
		idle_test();
		when_all_test();
		sema_test();
		channel_test();
		switch_test();
		many_test();
		when_any_test();
		cancel_test();
	}
}

#endif
