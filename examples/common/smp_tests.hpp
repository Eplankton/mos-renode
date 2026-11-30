#ifndef _MOS_TESTS_SMP_
#define _MOS_TESTS_SMP_

// Partitioned SMP tests (MOS_CONF_NCPU > 1). Driven from cpu0 by
// `SchedPolicyTest`; every test prints one `[TEST] ... PASS/FAIL` line and
// cleans up after itself. They hold under every scheduling policy except
// the wake-up latency test, which needs priority preemption.

#include "kernel.hpp"

namespace MOS::Test::SmpTests
{
	using namespace Kernel;
	using Tick_t = Task::Tick_t;

	// One verdict line, printed at once so other output cannot split it
	// (self_test.sh looks for "[TEST] ... FAIL" on a single line).
	// The buffer is static: a task page is only 1 KB and the tests run one
	// at a time from a single task.
	struct Line_t
	{
		static inline char buf[160];
		size_t len = 0;

		Line_t() { buf[0] = '\0'; }

		Line_t& add(const char* fmt, auto... args)
		{
			if (len < sizeof(buf)) len += snprintf_(buf + len, sizeof(buf) - len, fmt, args...);
			return *this;
		}

		void verdict(bool ok) { kprintf("[TEST] %s -> %s\n", buf, ok ? "PASS" : "FAIL"); }
	};

	// Ticks to milliseconds, for output
	MOS_INLINE inline uint32_t
	to_ms(Tick_t ticks) { return ticks * 1000 / MOS_CONF_SYSTICK; }

	// Sleep until `cond()` holds or `ticks` elapse; returns cond().
	inline bool wait_until(auto&& cond, Tick_t ticks)
	{
		const auto end = Global::os_ticks + ticks;
		while (!cond() && (int32_t) (Global::os_ticks - end) < 0) {
			Task::delay(5_ms);
		}
		return cond();
	}

	// 1. A CPU-bound task on every other core makes progress while cpu0 sleeps.
	inline void progress_test()
	{
		static volatile uint32_t count[NCPU], done[NCPU];
		static volatile bool stop;
		stop = false;

		auto spinner = [](uint32_t cpu) {
			while (!stop) count[cpu] = count[cpu] + 1;
			done[cpu] = Task::this_cpu() == cpu; // Ran where it was created
		};

		for (uint32_t c = 1; c < NCPU; ++c) {
			count[c] = 0;
			done[c]  = 0;
			Task::create_on(c, spinner, c, 3, "smp/spin");
		}
		Task::delay(100_ms);
		stop = true;

		bool ok = wait_until([] {
			for (uint32_t c = 1; c < NCPU; ++c)
				if (!done[c]) return false;
			return true;
		}, 100_ms);

		Line_t line;
		line.add("SMP progress:");
		for (uint32_t c = 1; c < NCPU; ++c) {
			line.add(" cpu%u=%u", c, count[c]);
			ok = ok && count[c] > 0;
		}
		line.verdict(ok);
	}

	// 2. Semaphore ping-pong between cpu0 and every other core.
	inline void sema_pingpong_test()
	{
		constexpr uint32_t ROUNDS = 200;
		static Sync::Sema_t ping {0}, pong {0};
		static volatile uint32_t served;

		auto echo = [] {
			for (uint32_t i = 0; i < ROUNDS; ++i) {
				ping.down();
				served = served + 1;
				pong.up();
			}
		};

		bool ok = true;
		Line_t line;
		line.add("SMP sema ping-pong:");
		for (uint32_t c = 1; c < NCPU; ++c) {
			served = 0;
			Task::create_on(c, echo, nullptr, 3, "smp/echo");
			const auto t0 = Global::os_ticks;
			for (uint32_t i = 0; i < ROUNDS; ++i) {
				ping.up();
				pong.down();
			}
			const auto dt = Global::os_ticks - t0;
			line.add(" cpu%u %u in %ums", c, served, to_ms(dt));
			ok = ok && served == ROUNDS;
		}
		line.verdict(ok);
	}

	// 3. One task per core increments a shared counter under a mutex.
	inline void mutex_counter_test()
	{
		constexpr uint32_t ITERS = 300;
		static Sync::Mutex_t<> mtx;
		static volatile uint32_t counter, finished;
		counter  = 0;
		finished = 0;

		auto worker = [] {
			for (uint32_t i = 0; i < ITERS; ++i) {
				auto guard = mtx.lock();
				const auto v = counter;
				for (int k = 0; k < 20; ++k) MOS_NOP(); // Widen the race window
				counter = v + 1;
			}
			Utils::IrqGuard_t guard;
			finished = finished + 1;
		};

		for (uint32_t c = 0; c < NCPU; ++c) {
			Task::create_on(c, worker, nullptr, 3, "smp/mutex");
		}
		const bool done = wait_until([] { return finished == NCPU; }, 2000_ms);

		Line_t {}.add("SMP mutex counter: %u / %u", counter, ITERS * NCPU).verdict(done && counter == ITERS * NCPU);
	}

	// 4. Task::delay on another core wakes on time (its own tick wakes it).
	inline void remote_delay_test()
	{
		static volatile Tick_t dt[NCPU];

		auto sleeper = [] {
			const auto t0 = Global::os_ticks;
			Task::delay(50_ms);
			dt[Task::this_cpu()] = Global::os_ticks - t0;
		};

		for (uint32_t c = 1; c < NCPU; ++c) {
			dt[c] = 0;
			Task::create_on(c, sleeper, nullptr, 3, "smp/sleep");
		}
		bool ok = wait_until([] {
			for (uint32_t c = 1; c < NCPU; ++c)
				if (!dt[c]) return false;
			return true;
		}, 200_ms);

		Line_t line;
		line.add("SMP remote delay 50ms:");
		for (uint32_t c = 1; c < NCPU; ++c) {
			line.add(" cpu%u=%ums", c, to_ms(dt[c]));
			ok = ok && dt[c] >= 50_ms && dt[c] <= 52_ms;
		}
		line.verdict(ok);
	}

	// 5. Kill a task while it runs on another core, then reuse its page.
	inline void remote_kill_test()
	{
		static volatile uint32_t spins, reborn;
		spins  = 0;
		reborn = 0;

		auto victim = [] {
			while (true) spins = spins + 1;
		};
		auto phoenix = [] { reborn = 1; };

		auto tcb = Task::create_on(1, victim, nullptr, 3, "smp/victim");
		const bool running = wait_until([] { return spins > 1000; }, 100_ms);

		Task::terminate(tcb); // Running on cpu1 right now
		const auto at_kill = spins;
		Task::delay(10_ms);
		const bool stopped = spins == at_kill || spins - at_kill < 1000; // At most the IPI latency
		const bool off_cpu = !Task::on_cpu(tcb);

		// The zombie is recycled by an idle task; new tasks reuse the pages
		for (int i = 0; i < 3; ++i) {
			Task::create_on(1, phoenix, nullptr, 3, "smp/phoenix");
			Task::delay(5_ms);
		}

		Line_t {}
		    .add("SMP remote kill: ran=%d stopped=%d off-cpu=%d reborn=%u", running, stopped, off_cpu, reborn)
		    .verdict(running && stopped && off_cpu && reborn);
	}

	// 6. Waking a high-priority task on a busy core preempts it at once.
	inline void wakeup_latency_test()
	{
		static Sync::Sema_t go {0};
		static volatile Tick_t woke;
		static volatile bool stop;
		woke = 0;
		stop = false;

		auto busy = [] {
			while (!stop) MOS_NOP();
		};
		auto waiter = [] {
			go.down();
			woke = Global::os_ticks;
		};

		Task::create_on(1, busy, nullptr, 20, "smp/busy");
		Task::create_on(1, waiter, nullptr, 1, "smp/waiter");
		Task::delay(10_ms); // waiter is blocked, busy owns cpu1

		const auto t0 = Global::os_ticks;
		go.up();
		wait_until([] { return woke != 0; }, 50_ms);
		stop = true;
		Task::delay(5_ms);

		Line_t {}
		    .add("SMP wake-up latency: %d ticks", woke ? (int) (woke - t0) : -1)
		    .verdict(woke != 0 && woke - t0 <= 1);
	}

	// 7. A sleeping task migrated to another core wakes up there. A task that
	//    is running cannot be moved.
	inline void migrate_test()
	{
		static volatile uint32_t where, laps;
		static volatile bool stop;
		where = NCPU;
		laps  = 0;
		stop  = false;

		auto rover = [] {
			while (!stop) {
				where = Task::this_cpu();
				laps  = laps + 1;
				Task::delay(2_ms);
			}
		};

		auto tcb = Task::create_on(1, rover, nullptr, 3, "smp/rover");
		const bool started = wait_until([] { return where == 1; }, 50_ms);

		// It is asleep almost all the time; retry if it happens to be current
		bool moved = false;
		for (int i = 0; i < 20 && !moved; ++i) {
			moved = Task::migrate(tcb, 0);
			if (!moved) Task::delay(1_ms);
		}
		const auto laps0 = laps;
		const bool there = wait_until([laps0] { return where == 0 && laps > laps0 + 2; }, 50_ms);
		stop = true;
		Task::delay(5_ms);

		// A busy task on cpu1 that never gives the core away (preemptive
		// priority policies only: otherwise idle shares cpu1 with it)
		bool refused = true;
		if constexpr (DEFAULT_POLICY == Policy::PP ||
		              DEFAULT_POLICY == Policy::RM ||
		              DEFAULT_POLICY == Policy::DM) {
			static volatile bool halt;
			halt      = false;
			auto busy = Task::create_on(1, [] { while (!halt) MOS_NOP(); }, nullptr, 3, "smp/busy");
			Task::delay(5_ms);
			refused = !Task::migrate(busy, 0);
			halt    = true;
			Task::delay(5_ms);
		}

		Line_t {}
		    .add("SMP migrate: started=%d moved=%d resumed-on-cpu0=%d running-refused=%d", started, moved, there, refused)
		    .verdict(started && moved && there && refused);
	}

	inline void run()
	{
		kprintf("=== SMP tests [%u cores] ===\n", NCPU);
		progress_test();
		sema_pingpong_test();
		mutex_counter_test();
		remote_delay_test();
		remote_kill_test();
		migrate_test();
		if constexpr (DEFAULT_POLICY == Policy::PP ||
		              DEFAULT_POLICY == Policy::RM ||
		              DEFAULT_POLICY == Policy::DM) {
			wakeup_latency_test();
		}
	}
}

#endif
