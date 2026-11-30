<h1 align="center">
<img src="pic/mos_ascii.png" width="30%">
</h1>

<h3 align="center">

<a href="https://github.com/Eplankton/mos-stm32/stargazers"><img src="https://img.shields.io/github/stars/Eplankton/mos-stm32?colorA=363a4f&colorB=b7bdf8&style=for-the-badge"></a>
<a href="https://github.com/Eplankton/mos-stm32/network/members"><img src="https://img.shields.io/github/forks/Eplankton/mos-stm32?colorA=363a4f&colorB=c6a0f6&style=for-the-badge"></a>
<a href="https://github.com/Eplankton/mos-stm32/contributors"><img src="https://img.shields.io/github/contributors/Eplankton/mos-stm32?colorA=363a4f&colorB=a6da95&style=for-the-badge"></a>
<a href="https://github.com/Eplankton/mos-renode/commits"><img src="https://img.shields.io/github/last-commit/Eplankton/mos-renode?colorA=363a4f&colorB=f5a97f&style=for-the-badge"></a>

**[中文](https://gitee.com/Eplankton/mos-renode) | [English](https://github.com/Eplankton/mos-renode)**

</h3>

> [!NOTE]  
> This project is currently under actively developing and improving, some APIs and interfaces may change as the design continues to mature.

## About 🚀

- **MOS** is a Real-Time Operating System (RTOS) project built in C++/Rust, which consists of a preemptive kernel and a command-line shell with other applications (e.g., **GuiLite** and **FatFS**).

- [**Renode**](https://renode.io/) is a virtual development tool created by [**Antmicro**](https://antmicro.com/) for multi-node embedded networks (both wired and wireless) and is intended to enable a scalable workflow for creating effective, tested and secure IoT systems.

## Repository 🌏

- `mos-core` - The kernel and the shell, check **[here](https://github.com/Eplankton/mos-core)**.
- `mos-stm32` - Running on STM32 series, check **[here](https://github.com/Eplankton/mos-stm32)**.
- `mos-renode` - Test on Renode emulation, check **[here](https://github.com/Eplankton/mos-renode)**.
- `mos-rust` - A "Vibe Coding" Chimera, check **[here](https://github.com/Eplankton/mos-rust)**.

## Start 📦

- ### Dependencies
  - Run `git submodule update --init --recursive`
  - Benchmark submodules are skipped and fetched when a benchmark runs

- ### Toolchain
  - Install **CMake** and the `Arm GNU Toolchain`
  - RISC-V needs the **[xPack RISC-V GCC](https://github.com/xpack-dev-tools/riscv-none-elf-gcc-xpack/releases)**, unpacked under `~/.local/xpacks/`

- ### Build
  ```bash
  ./build.sh                  # board menu
  ./build.sh stm32f4-disco    # stm32h7-disco / riscv32-virt / s32k388 / mpfs-icicle / all / clean
  ```
  - Artifacts in `build/<board>`

- ### Renode emulation
  - Install **[Renode](https://github.com/renode/renode?tab=readme-ov-file#installation)**
  - **Quick demo**: `./emulation/run.sh`, pick Demo or Debug; Demo runs one machine or two, and M1/M2 may be different boards
  - **Self-test**: `./emulation/self_test.sh` (4 boards x 6 policies)
  - **Single machine**: `renode --console examples/boards/<board>/renode/debug.resc`
    - Shell: `TCP localhost:3333`
    - GDB: `localhost:1234`
  - **Multi-machine M2M**: `examples/boards/<board>/renode/multi_mach.resc`
  - Press `F5` in VS Code to debug
  - Details in [emulation/README.md](emulation/README.md)

- ### EIDE
  - Open the repository root to build the F4 example
  - Keep `.eide/eide.yml` in sync with the sources in `board.cmake`

## Performance 📊

- Against **FreeRTOS V11.3.3**: same Renode machine (Cortex-M4F, 100 MIPS, 1 kHz tick, 100 ns timer resolution), same compiler flags and test sources
- Speedup above 1 means MOS performs better

**Thread-Metric**: throughput, operations per second, higher is better

| Test | MOS | FreeRTOS | Speedup |
|---|---:|---:|---:|
| Cooperative scheduling | 1,255,357 | 1,513,615 | 0.83 |
| Preemptive scheduling | 527,038 | 380,932 | 1.38 ✅|
| Interrupt processing | 1,784,401 | 1,218,988 | 1.46 ✅|
| Interrupt preemption | 406,205 | 301,985 | 1.35 ✅|
| Message processing | 861,439 | 707,410 | 1.22 ✅|
| Synchronization (semaphore) | 2,039,315 | 1,218,996 | 1.67 ✅|

**RTOS-Benchmark**: latency of one operation, ns, lower is better

| Operation | MOS | FreeRTOS | Speedup |
|---|---:|---:|---:|
| Semaphore take (context switch) | 900 | 4,100 | 4.56 ✅|
| Semaphore give (context switch) | 1,400 | 2,300 | 1.64 ✅|
| Mutex lock (no owner) | 300 | 800 | 2.67 ✅|
| Mutex pend (priority inheritance) | 1,900 | 5,100 | 2.68 ✅|
| Mutex unlock to a waiter (context switch) | 3,000 | 3,200 | 1.07 ✅|
| Mutex unlock to a waiter (no context switch) | 1,900 | 1,000 | 0.53 |
| Message queue send (context switch) | 2,500 | 2,900 | 1.16 ✅|
| Message queue receive (context switch) | 2,400 | 2,900 | 1.21 ✅|
| Yield (context switch) | 800 | 700 | 0.88 |

- MOS is faster at blocking and waking; FreeRTOS is faster at plain task switching
- Renode is not cycle-accurate; the numbers only compare code path lengths
- Reproduce: `./benchmarks/compare.sh`, full results in [benchmarks/README.md](benchmarks/README.md)

## Manual 📚

- **[用户手册(中文)](manual_zh.pdf) | [Manual(English) from **DeepWiki**](https://deepwiki.com/Eplankton/mos-renode)**

## Architecture 🔍
<img src="pic/mos_arch.svg">

```
.
├── 📁 core               // Kernel (submodule)
├── 📁 examples           // Examples and board support, see examples/README.md
│   ├── common/           // Shared tests and demos
│   └── boards/           // One directory per board
├── 📁 emulation          // Renode scripts
├── 📁 benchmarks         // Benchmarks and FreeRTOS comparison
├── 📁 vendor/stm32       // CMSIS + HAL/LL
├── build.sh
└── CMakeLists.txt
```

```
core
├── 📁 arch               // Architecture ports
│   ├── cpu.hpp           // Port contract
│   ├── cpu_isr.hpp       // Exception entry
│   ├── cortex_m/         // Cortex-M4/M7
│   └── riscv/            // RV32 / RV64
│
├── 📁 kernel             // Kernel layer
│   ├── macro.hpp         // Constants
│   ├── type.hpp          // Basic types
│   ├── concepts.hpp      // Type constraints
│   ├── data_type/        // Basic data structures
│   ├── alloc.hpp         // Memory management
│   ├── global.hpp/.cpp   // Global variables
│   ├── task.hpp          // Task management
│   ├── policy.hpp        // Scheduling policies
│   ├── scheduler.hpp     // Scheduler
│   ├── smp.hpp           // Multi-core, kernel lock
│   ├── sync.hpp          // Synchronization primitives
│   ├── ipc.hpp           // Inter-process communication
│   ├── async.hpp         // Async coroutines
│   └── utils.hpp         // Other utilities
│
├── 📁 libc               // printf, newlib stubs
├── 📁 external           // ETL
├── config.h              // System configuration
├── kernel.hpp            // Kernel modules
└── shell.hpp             // Command line
```

## Example 🍎

One example per board, `examples/boards/<board>/main.cpp`:
- Shell + LED + M2M + kernel tests, the same on F4, H7, RISC-V32 Virtual, S32K388 and PolarFire SoC

```cpp
// examples/boards/stm32f4-disco/main.cpp
#include "board.hpp"
#include "kernel.hpp"
#include "shell.hpp"
#include "common/kernel_tests.hpp"

using namespace MOS;
using namespace Kernel;
namespace Board = Boards::STM32F4Disco;

static void led_task()
{
	while (true) {
		Board::led_toggle();
		Task::delay(500_ms);
	}
}

// Parameters and locals live in the coroutine frame
static Async::Future_t<> m2m_tx(char id)
{
	char msg[]           = "Hej! I'm Mx";
	msg[sizeof(msg) - 2] = id;

	while (true) {
		Board::hub().send_line(msg);
		co_await Async::delay(500_ms);
	}
}

// The hub's RX interrupt hands each line over through a channel
static Async::Future_t<> m2m_rx()
{
	while (true) {
		const auto line = co_await Board::hub().recv();
		LOG("rx -> \"%s\"", line.as_str());
	}
}

int main()
{
	Board::init(); // clocks, GPIO, USART, SysTick

	Task::create(Shell::launch<Board::Stdio::max_size()>, &Board::stdio().buf, 0, "shell");
	Task::create(led_task, 1, "led");
	Async::spawn(m2m_tx(Board::machine_id()));
	Async::spawn(m2m_rx());

	/* Test examples */
	Task::create(Test::MsgQueueTest<3>, 2, "msgq/test");
	Task::create(Test::SchedPolicyTest, 2, "sched/test");

	Scheduler::launch(); // never returns
}
```

Board interface, `board.hpp` (header-only):

```cpp
namespace MOS::Boards::STM32F4Disco
{
	void init();       // clocks, GPIO, USART, SysTick
	auto& stdio();     // shell UART, read line by line by a task
	auto& hub();       // machine link, coroutines co_await recv()
	void led_toggle();
	char machine_id(); // '1' or '2', for the two-machine demo
}
```

Boot output:

```plain
 A_A       _   [name]  @ x.x.x(Version)
o'' )_____//   Build   @ TIME, DATE
 `_/  MOS  )   Chip    @ MCU, ARCH
 (_(_/--(_/    2023-2026 Copyright by Eplankton

<Tid> <Name> <Priority> <Status> <Mem%>
---------------------------------------
 #0   shell        0     RUNNING     7%
 #1   led          1     READY       7%
 #2   msgq/test    2     READY       7%
 #3   sched/test   2     READY       7%
 #4   async/exec   63    READY       7%
 #5   idle         127   READY      15%
---------------------------------------
```

- `Shell Test`
![shell_demo](pic/shell.gif)

- `Mutex Test(Priority Inheritance Protocol)`
![mutex_test](pic/mutex.gif)

- `LCD Driver & GUI Demo`<br>
<p align="center">
<img src="pic/cat.gif" width="21%"> <img src="pic/mac.gif" width="20.35%"> <img src="pic/face.gif" width="20.35%">
<img src="pic/board.gif" width="39.1%"> <img src="pic/guilite.gif" width="34.5%">
</p>

- `Concurrent Task Period & Time Sequence`<br>
<p align="center">
<img src="pic/stmviewer.png" width="80%">
<img src="pic/T0-T1.png" width="80%">
<img src="pic/tids.png" width="65%">
</p>

## Scheduling Policies 🧭

Chosen at compile time; all share the same context-switch code:

| Policy | Full name | Ordering key | Preemptive | Notes |
|---|---|---|---|---|
| `RR` | Round-Robin | Arrival order | Time slice | FIFO rotation, priorities ignored |
| `PP` | Preemptive Priority | Priority | Yes | Equal priorities rotate by time slice (default) |
| `RM` | Rate-Monotonic | Period `T` | Yes | Shorter period, higher priority |
| `DM` | Deadline-Monotonic | Relative deadline `D` | Yes | For `D <= T` |
| `EDF` | Earliest-Deadline-First | Absolute deadline | Yes | Schedulable when `ΣC/T <= 1` |
| `COOP` | Cooperative | Priority | No | Switches only on block or `yield()` |

- Set `MOS_CONF_SCHED_POLICY` in `core/config.h`, or `cmake -DMOS_SCHED_POLICY=EDF`

### Periodic tasks

```cpp
static void control_job()
{
	while (true) {
		/* work */
		Kernel::Task::periodic_wait(); // block until the next activation
	}
}

Kernel::Task::create_periodic(
    control_job, nullptr,
    0,      // base priority (RM/DM override it from T/D)
    20_ms,  // period T
    20_ms,  // relative deadline D (0 means D = T)
    "ctrl",
    3_ms    // optional WCET for admission control
);
```

- With a WCET, admission control runs (RM: Liu & Layland, DM: density test, EDF: `ΣC/T <= 1`); on failure it returns `nullptr`
- Missed deadlines: `Task::missed_deadlines()`; demo in `examples/common/sched_demo.hpp`

### Behavioral tests

`examples/common/kernel_tests.hpp`, one `[TEST] ... PASS/FAIL` line per case:

| Case | Policies | Checks |
|---|---|---|
| RR fairness | all | Equal-priority tasks rotate fairly |
| Preemption | PP/RM/DM | Higher priority preempts lower |
| COOP | COOP | A busy task is not preempted |
| Deadline order | RM/DM/EDF | Runs in T/D/deadline order |
| Periodic timing | PP/RM/DM/EDF | Activation interval equals the period |
| Nested PIP | PP/RM/DM | Nested boosts unwind level by level |
| PIP multi-waiter | PP/RM/DM | Several waiters boost the owner in turn |
| PIP unrelated unlock | PP/RM/DM | An unrelated unlock keeps the boost |
| PIP transitive | PP/RM/DM | H waits on M, M on L: L inherits H |
| MsgQueue recheck | all | Re-waits when the slot is taken, no lost message |
| Page reuse | all | A finished task returns its page when switched out, without waiting for idle |
| Stack overflow check | all | A clobbered stack sentinel is caught at the next switch; the task is killed |
| Async idle | all | An idle executor blocks; lower-priority tasks keep running |
| Async when_all | all | Children run concurrently; the wait is the longest child |
| Async sema | all | Timeout, task wakes a coroutine, token goes to the waiter |
| Async channel | all | FIFO across executors; a full channel suspends the sender |
| Async switch_to | all | Coroutines move between executors; a parent resumes on its own |
| Async sleepers | all | 100 coroutines sleep at once |
| Async when_any | all | First wins, losers withdrawn: no lost value, no stray timer |
| Async cancel | all | One `Event_t` stops every coroutine; all frames freed |

### Notes

- RM/DM map periods/deadlines onto priorities `[0, 31]`; use `>= 32` for ordinary tasks
- Under EDF, tasks without a deadline run after periodic ones, round-robin
- `COOP` has no tick preemption; CPU-bound tasks must call `Task::yield()`
- `-DMOS_SCHED_DEMO=ON` builds the policy demo
- Stack overflow check `MOS_CONF_STACK_CHECK` (on by default): a sentinel word at the bottom of each task stack, checked when the task is switched out. If it was overwritten, the weak hook `mos_stack_overflow(tcb)` is called and the task is killed when it returns; without a hook the task name is printed and the core stops

### Multi-core

Partitioned SMP: every task belongs to one core and only runs there; each core schedules its own ready list. All kernel state is guarded by one big kernel lock (`IrqGuard_t` masks the local interrupts and takes it); cross-core wake-ups, preemption and kills are signalled with inter-core interrupts.

| Board | Cores | Inter-core interrupt | Per-core variables |
|---|---|---|---|
| `s32k388` | 4x Cortex-M7, 4 by default | MSCM `IRCPnIGR` | DTCM (private, same address on every core) |
| `riscv32-virt` | 2x RV32, 1 by default | CLINT `msip` | Arrays indexed by `mhartid` |
| `mpfs-icicle` | 4x U54 (RV64), 4 by default | CLINT `msip` | Arrays indexed by core number (the E51 stays out) |

- Core count: `MOS_NCPU=2 ./build.sh riscv32-virt` or `cmake -DMOS_NCPU=N`
- `Task::create_on(cpu, fn, argv, pri, name)` creates a task on a given core, `Task::migrate(tcb, cpu)` moves one that is not running
- RM/DM/EDF admission control is per core
- Cost: one lock per switch; on s32k388 a yield round trip grows from 88 to 112 instructions
- Self-test: `./emulation/self_test.sh s32k388`, `./emulation/self_test.sh mpfs-icicle`, `./emulation/self_test.sh riscv32-virt --ncpu 2`

### Coroutines

`core/kernel/async.hpp`, built on C++20 stackless coroutines. An executor `Executor_t` is an ordinary task that blocks while no coroutine is ready; several executors spread coroutines over tasks of different priority.

A request with timeout and retries and a stoppable poller are plain loops:

```cpp
using namespace Kernel;

Async::Channel_t<uint32_t, 4> answers; // try_send() from the UART interrupt
Async::Event_t stop;

Async::Future_t<bool> request(uint32_t seq)
{
	for (int tries = 0; tries < 3; tries++) {
		send_ping(seq);
		auto r = co_await answers.recv_for(100_ms); // wait at most 100 ms
		if (r && r.value == seq) co_return true;
	}
	co_return false;
}

Async::Future_t<> poller(Task::Tick_t period)
{
	while (true) {
		auto r = co_await Async::when_any(Async::delay(period), stop.wait());
		if (r.index() == 1) co_return; // asked to stop
		co_await request(next_seq());
	}
}

// In another coroutine: concurrent reads, results as a tuple
auto [imu, baro] = co_await Async::when_all(read_imu(), read_baro());
```

| API | Meaning |
|---|---|
| `spawn(fut, ex)` | Run on an executor in the background |
| `block_on(fut, ex)` | Block a plain task until the result is ready |
| `co_await fut` | Await a child coroutine |
| `when_all(f1, f2, ...)` | Run coroutines concurrently, results as `std::tuple` |
| `when_any(e1, e2, ...)` | First of several primitive events, as `std::variant` |
| `delay(t)` / `yield()` | Sleep / give way |
| `switch_to(ex)` | Move to another executor |
| `Sema_t` / `Event_t` / `Channel_t<T, N>` | Semaphore / event / bounded channel, `_for` variants time out |
| `frame_stats()` | Number and bytes of coroutine frames |

- `Future_t` is lazy: `spawn`, `co_await`, `when_all` or `block_on` starts it
- Waiter nodes live in the coroutine frame, so there is no fixed-size queue; the only allocation is the frame (heap, or the `MOS_CONF_ASYNC_USE_POOL` pool)
- `signal()`, `set()` and `try_send()` work in an ISR
- `when_any` takes `delay`, `wait`, `recv`, `send`; the losers are withdrawn in the same critical section, so no token or value is lost
- Cancellation is cooperative: a stoppable coroutine also waits on an `Event_t` in its `when_any`
- Coroutines on one executor never preempt each other; across executors they do, so share data through `Channel_t` / `Sema_t`
- A blocking kernel call (`Task::delay`, ...) inside a coroutine trips an assertion
- `-DMOS_ASYNC_DEMO=ON` builds the demo (`examples/common/async_demo.hpp`): request/response between machines, 32 sensor coroutines and cooperative cancellation; two machines: `MOS_ASYNC_DEMO=ON ./emulation/run.sh <board> multi`

## Porting 🔌

The kernel reaches the CPU only through `MOS::Arch`, defined in [core/arch/cpu.hpp](core/arch/cpu.hpp); a port missing any of it fails to compile:

| Function | Cortex-M | RISC-V (RV32 / RV64) |
|---|---|---|
| `irq_save/irq_restore/irq_enabled` | PRIMASK | `mstatus.MIE` |
| `request_switch()` | pend PendSV | write CLINT `msip` (software interrupt) |
| `start_first()` | `svc 0` | `mret` from the task frame |
| `init_stack()` | hardware frame + R4–R11 (+EXC_RETURN) | frame of 32 XLEN words: `mepc`/`ra`/`a0`/`mstatus` |
| System tick | SysTick → `Scheduler::tick()` | CLINT `mtimecmp` (rate set by the board, remainder carried for an exact 1 kHz average) |
| `idle_wait()` | `wfi` | `wfi` |

- Each port provides `port.hpp` (primitives) and `port_isr.hpp` (exception entry, context switch)
- New architecture: implement `core/arch/<arch>/`, add a branch to `cpu.hpp`/`cpu_isr.hpp`, then add a board per [examples/README.md](examples/README.md)
- RISC-V: one entry for all traps; external interrupts go through the PLIC to `mos_external_irq()`. The register width follows the compiler (`__riscv_xlen`); a board can set `MOS_RISCV_HART_BASE` (the hart of core 0) and the PLIC context mapping (`MOS_RISCV_PLIC_CTX_STRIDE/BASE`). On PolarFire MOS runs on the U54s and the E51 stays parked

## Milestone 🧾

📦 `v0.5`

> ✅ Done:
> - Added `RM` / `DM` / `EDF` / `COOP` policies, completed `RR`
> - Added periodic tasks `Task::create_periodic` / `Task::periodic_wait` with admission control
> - Shorter scheduler switch path, yield from 101 to 86 instructions
> - Fixed the PendSV-over-SysTick stall and tick-wrap comparisons
> - Priority inheritance tracked per mutex: nested, multiple waiters, transitive
> - Fixed `MsgQueue_t` lost messages and semaphore counts; atomic `CondVar_t::wait`
> - Architecture layer refactored into the `MOS::Arch` contract
> - Added `STM32H747I-DISCO (Cortex-M7)`
> - Ported to RISC-V: Renode's `RISC-V32 Virtual (RV32IMAC)`
> - RV64: `PolarFire SoC Icicle Kit` (U54)
> - Multi-core (partitioned SMP): `NXP S32K388 (4x Cortex-M7)`, `PolarFire SoC (4x U54)`, `RISC-V32 Virtual` with two harts
> - Stack overflow check (sentinel at the stack bottom)
> - Board directories `examples/boards/<board>/`, discovered by the scripts
> - Added the `emulation/self_test.sh` self-test
> - Added Thread-Metric, RTOS-Benchmark and the FreeRTOS comparison
> - Rewrote async coroutines: multiple executors, blocking when idle, `switch_to` / `when_all` / `when_any` / `Sema_t` / `Event_t` / `Channel_t`, timeouts, cooperative cancellation
> - **[Experimental]** Port to `ESP32-C6(RISC-V)`
> - **[Experimental]** Rewrite it in Rust

📦 `v0.4`

> ✅ Done：
>
> - Add Hardware `FPU` support
> - **CMake Tools** are now available for compiling the project
> - Add external library [**ETL**](https://www.etlcpp.com/), a C++ template library for embedded applications
> - Add `Renode` emulation platform, add stable support for `Cortex-M` series
> - **[Experimental]** Add scheduler lock `Scheduler::suspend()`
> - **[Experimental]** Add Asynchronous stackless coroutines `Async::{Executor, Future_t, co_await/yield/return}`
>
> 📌 Planned: 
>
> - Shift from `FatFS` to `LittleFS`

📦 `v0.3`

> ✅ Done:
>
> - Mapping `Tids` to `BitMap_t`
> - Message queue `IPC::MsgQueue_t`
> - `Task::create` allows generic function signatures as `void fn(auto argv)` with type checker
> - Add `ESP32-C3` as a `WiFi` component
> - Add `Driver::Device::SD_t`, `SD` card driver, porting `FatFs` file system
> - Add `Shell::usr_cmds` for user-registered commands
> - **[Experimental]** Atomic types `<stdatomic.h>`
> - **[Experimental]** `Utils::IrqGuard_t`, nested interrupt critical sections
> - **[Experimental]** Simple formal verification of `Scheduler + Mutex`
>
> 📌 Planned: 
>
> - Inter-Process Communication: pipes/channels
> - `FPU` hardware float support
> - Performance benchmarking
> - Error handling with `Result<T, E>`, `Option<T>`
> - `DMA_t` DMA Driver
> - Software/hardware timers `Timer`
> - **[Experimental]** Adding `POSIX` support
> - **[Experimental]** More real-time scheduling algorithms


📦 `v0.2`

> ✅ Done:
> 
> - Synchronization primitives `Sync::{Sema_t, Lock_t, Mutex_t<T>, CondVar_t, Barrier_t}`
> - `Scheduler::Policy::PreemptPri` with `RoundRobin` scheduling for same priority levels
> - `Task::terminate` implicitly called upon task exit to reclaim resources
> - Simple command-line interaction `Shell::{Command, CmdCall, launch}`
> - `HAL::STM32F4xx::SPI_t` and `Driver::Device::ST7735S_t`, porting the `GuiLite` graphics library
> - Blocking delay with `Kernel::Global::os_ticks` and `Task::delay`
> - Refactored project organization into `{kernel, arch, drivers}`
> - Support for `GCC` compilation, compatible with `STM32Cube HAL`
> - Real-time calendar `HAL::STM32F4xx::RTC_t`, `CmdCall::date_cmd`, `App::Calendar`
> - `idle` uses `Kernel::Global::zombie_list` to reclaim inactive pages
> - Three basic page allocation policies `Page_t::Policy::{POOL, DYNAMIC, STATIC}`


📦 `v0.1`

> ✅ Done:
> 
> - Basic data structures, scheduler, and task control, memory management
>
> 📌 Planned: 
> 
> - Timers, round-robin scheduling
> - Inter-Process Communication (IPC), pipes, message queues
> - Process synchronization (Sync), semaphores, mutexes
> - Design a simple Shell
> - Variable page sizes, memory allocator
> - SPI driver, porting GuiLite/LVGL graphics libraries
> - Porting to other boards/arch, e.g., ESP32-C3 (RISC-V)



## References 🛸
- [How to build a Real-Time Operating System(RTOS)](https://medium.com/@dheeptuck/building-a-real-time-operating-system-rtos-ground-up-a70640c64e93)
- [PeriodicScheduler_Semaphore](https://github.com/Dungyichao/PeriodicScheduler_Semaphore)
- [STM32F4-LCD_ST7735s](https://github.com/Dungyichao/STM32F4-LCD_ST7735s)
- [A printf/sprintf Implementation for Embedded Systems](https://github.com/mpaland/printf)
- [GuiLite](https://github.com/idea4good/GuiLite)
- [STMViewer](https://github.com/klonyyy/STMViewer)
- [FatFs](http://elm-chan.org/fsw/ff)
- [The Zephyr Project](https://www.zephyrproject.org/)
- [Eclipse ThreadX](https://github.com/eclipse-threadx/threadx)
- [Embassy](https://embassy.dev/)
- [Renode](https://renode.io/)
- [Embedded Template Library (ETL)](https://www.etlcpp.com)
---

<p align="center">
<img src="pic/osh-long-grey.svg">
<img src="pic/osh-en.svg" width="75%">
</p>

```plain
I hope the Pacific is as blue as it has been in my dreams. 
I hope.

-- Stephen King's "Rita Hayworth and the Shawshank Redemption", 1982
```