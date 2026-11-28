#include "board.hpp"
#include "kernel.hpp"
#include "shell.hpp"
#include "common/kernel_tests.hpp"
#if defined(MOS_SCHED_DEMO)
#include "common/sched_demo.hpp"
#endif
#if defined(MOS_ASYNC_DEMO)
#include "common/async_demo.hpp"
#endif

using namespace MOS;
using namespace Kernel;

namespace Board = Boards::STM32H747Disco;

static void led_task()
{
	while (true) {
		Board::led_toggle();
		Task::delay(500_ms);
	}
}

// The machine link, both directions as coroutines on the default executor.
// The hub's RX interrupt hands each line to `m2m_rx` through a channel, so no
// task is parked on the UART. Parameters are copied into the coroutine frame,
// and so is `msg`: nothing points into another task's stack.
static Async::Future_t<> m2m_tx(char id)
{
	char msg[]           = "Hej! I'm Mx";
	msg[sizeof(msg) - 2] = id;

	while (true) {
		LOG("tx -> \"%s\"", msg);
		Board::hub().send_line(msg);
		co_await Async::delay(500_ms);
	}
}

static Async::Future_t<> m2m_rx()
{
	while (true) {
		const auto line = co_await Board::hub().recv();
		LOG("rx -> \"%s\"", line.as_str());
	}
}

int main()
{
	Board::init();

	Task::create(Shell::launch<Board::Stdio::max_size()>, &Board::stdio().buf, 0, "shell");
	Task::create(led_task, 1, "led");

	// A demo replaces the stress tests: it needs the task slots and pages
	// they would otherwise occupy, and its output would drown in theirs.
	// The async demo also takes over the machine link.
#if defined(MOS_ASYNC_DEMO)
	Test::AsyncDemo::launch(Board::hub(), Board::machine_id());
#else
	Async::spawn(m2m_tx(Board::machine_id()));
	Async::spawn(m2m_rx());
#endif

#if defined(MOS_SCHED_DEMO)
	Task::create(Test::SchedDemo, 0, "sched/demo");
#elif !defined(MOS_ASYNC_DEMO)
	Task::create(Test::MsgQueueTest<3>, 2, "msgq/test");

	// Test battery: scheduling policies, then async (self-terminating, one
	// verdict line per test)
	Task::create(Test::SchedPolicyTest, 2, "sched/test");
#endif

	Scheduler::launch();
}
