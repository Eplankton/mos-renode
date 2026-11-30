# MOS 多核移植计划

> 工作记录。每完成一步就更新"状态"和"日志"。新会话先读这里。

## 目标与决策

- 把 MOS 移植到多核：**先 NXP S32K388（4× Cortex-M7），再 PolarFire SoC（E51 + 4× U54，RV64）**
- 中间加一个可选板：**riscv32-virt 双 hart**，用来在 RV32 上先调通每核数据的汇编，之后留作回归测试
- SMP 先做**分区调度**（每个任务绑定一个核，每核一套 ready/sleeping 列表），加**大内核锁**；全局调度以后再说
- 每核相关操作一律走架构接口（`cpu_id / this_cpu / send_ipi / start_secondary`），内核不能依赖 S32K388 的"DTCM 按核同址"特性
- 内核代码在 `core/` 子模块（mos-core 仓库），改动要在子模块里提交

## 阶段

| # | 平台 | 内容 | 完成标准 | 状态 |
|---|---|---|---|---|
| 0 | S32K388 | 裸机验证 Renode 模型（见下） | 5 项全部通过 | ✅ 完成 |
| 1 | S32K388 | 单核 MOS（只用 cpu0）：startup、链接脚本、LPUART 驱动、板级 repl/resc/env | `self_test.sh s32k388` 六种策略通过 | ✅ 完成 |
| 2 | S32K388 | SMP：架构接口、`PerCpu`、大内核锁、IPI、每核 idle、分区调度 | 现有测试 + SMP 测试在 2 核和 4 核上通过 | ✅ 完成 |
| 2.5 | riscv32-virt | 可选：双 hart 配置，RV32 上的 SMP port | SMP 测试通过，加入 `self_test.sh` | ✅ 完成 |
| 3 | PolarFire | `arch/riscv32` 泛化为 32/64 位；单个 U54 上跑单核 MOS，复用 NS16550 驱动 | `self_test.sh` 通过 | ✅ 完成 |
| 4 | PolarFire | 4× U54 跑同一套 SMP 内核；E51 暂停（以后可做 AMP 监控核） | 和阶段 2 同一套 SMP 测试通过 | ✅ 完成 |

### 阶段 0 验证项

位置：`examples/boards/s32k388/bringup/`（独立裸机程序，不依赖内核）

运行：`./examples/boards/s32k388/bringup/run.sh [--quantum 0.000001]`，可用 `CFLAGS_EXTRA="-DT3_ITER=… -DT3_PLAIN=0"`

- [x] T1 cpu0 通过 MC_ME 依次放行 cpu1–3，各自读到 CPXNUM = 1/2/3
- [x] T2 cpu0 与 cpu1–3 互发 IPI（100/10/10 轮），ISR 的发送者位正确（bit = 发送核号）
- [x] T3 4 核各 10 万次 `__atomic_fetch_add`，总数精确；非原子自增丢失 7–12 万次（说明确实并行交错）
- [x] T4 SEMA42：别的核抢不走、也释放不了已锁的门；4 核 × 2000 次加锁保护的计数精确
- [x] T5 4 核在 `0x20000000` 读到各自的值，全局别名地址与之一致

发现：

- MC_ME 放行时 Renode **会从向量表装载 SP/PC**（renode.log：`cpu1: Setting initial values`）
- XRDC 的 MDAC 在 GVLD = 0 时可写，按核设置 DID 后 SEMA42 的属主检查生效。**不设 DID 时所有核都是 DID 0，SEMA42 不能当锁用**
- Renode 的各个 CPU 跑在不同的宿主线程上，是真并行；`emulation SetGlobalQuantum "0.000001"`（必须带引号）能让交错更细，耗时几乎不变
- ⚠️ 未解决：最初两次运行在 T3 卡死，Renode 收到 `quit` 后也退不出来，之后约 80 次都没能复现。已让 `mos_renode_headless` 在 `quit` 和 SIGTERM 都无效时补 `kill -9`。如果 SMP 阶段再遇到，用 `renode -P <port>` 加 telnet 导出各核 PC 来查

失败预案：T1–T3 卡住且短时间修不好模型 → 顺序反过来，先做 PolarFire

### 阶段 1 结果

板子 `examples/boards/s32k388/`（`./build.sh s32k388`，`./emulation/self_test.sh s32k388`）：

- `s32k388.h`：自写的最小 CMSIS 设备头（异常、MSCM_INT0–3、LPUART0–6 的中断号），引用 `vendor/stm32/cmsis-core` 的 `core_cm7.h`
- `startup.c`：向量表（240 个外部中断）、开 FPU、拷贝 .data、清 .bss。`SystemCoreClock = 320 MHz`（Renode 中 NVIC SysTick 的频率）
- `s32k388.ld`：代码放 flash `0x400000`，数据放 SRAM，MSP 栈在 DTCM 顶部（每核私有），预留 `.dtcm` 段给每核数据
- `lpuart.hpp`：LPUART2 = shell，LPUART3 = hub；控制寄存器只做 32 位访问，不开 TIE
- `board.hpp`：MSCM IRSPRC 把 LPUART 中断只路由给 cpu0；LED = pad 183（led1_green），机器 ID = pad 1（userButton0）
- Renode 用 `platforms/boards/nxp-s32k388evb.repl`，没有额外 repl。debug/multi_mach.resc 端口和其他板一致
- 结果：六种策略 self-test 全部通过；shell 输入、M1/M2 互发、机器 ID 都手动验证过
- 已同步：README（中/英）、`examples/README.md`、`emulation/README.md`、VS Code launch/tasks、CMake 注释
- 模型细节：SIUL2 的 GPDO 读回的是引脚电平（默认反相），所以 LED 状态由软件自己记；OBE 位只是占位（会有一条 warning），真实硬件上需要

### 阶段 2 设计（分区 SMP）

原则：`MOS_CONF_NCPU`（默认 1）为 1 时生成的代码和现在完全一样；大于 1 时才启用下面这些。

**架构接口**（`core/arch/cpu.hpp` 的约定新增，仅 NCPU > 1 时要求）

- `uint32_t cpu_id()`、`void send_ipi(uint32_t cpu)`、`void start_cpu(uint32_t cpu)`
- Cortex-M 没有架构层的多核机制 → port 转发给 SoC 钩子 `extern "C" mos_soc_cpu_id / mos_soc_send_ipi / mos_soc_start_cpu`（由板子实现：S32K388 = MSCM CPXNUM / IRCPnIGR0 / MC_ME）
- RISC-V（阶段 2.5/4）由 port 直接实现：`mhartid`、CLINT `msip[hart]`、msip 唤醒停在 wfi 的 hart
- **每核变量** `MOS_PERCPU`：port 提供的存储属性。S32K388 = `section(".dtcm")`（按核同址）；RISC-V 计划用 `__thread` + 每 hart 的 `tp`。`cur_tcb` 定义为每核变量，所以 Cortex-M 的 PendSV 汇编不用改

**内核数据**

- 每核（`MOS_PERCPU`）：`cur_tcb`、`cpu_no`（启动时缓存的核号）、大内核锁的嵌套深度
- 共享（SRAM，按核号下标）：`ready_lists[NCPU]`、`sleeping_lists[NCPU]`、`running[NCPU]`（各核当前任务，给远程 terminate 和 shell 用）
- 共享（不分核）：`blocked_list`、`zombie_list`、`debug_tcbs`、`tids`、`page_pool`、`os_ticks`（只由 cpu0 递增）
- TCB 新增 `cpu` 字段（亲和核）。任务只在自己的核上运行，永不跨核执行 → 不存在一个任务同时在两个核上跑的问题

**临界区**

- `IrqGuard_t` 在 NCPU > 1 时 = 关本核中断 + 获取大内核锁（`std::atomic` 自旋锁，按核可重入）
- PendSV 里的 `next_tcb()` 和 SysTick 里的 `tick()` 都持锁运行
- idle 的 `sleep_if_idle()`：持锁检查 → **释放锁但保持关中断** → WFI（核间中断挂起时 WFI 会立即返回）

**跨核操作**

- 就绪、唤醒、优先级提升（PIP）的目标任务在别的核上 → 插入那个核的 ready list，再给它发 IPI；对方在 IPI 中断里 `request_switch()`
- terminate 或 block 一个正在别的核上运行的任务 → 改状态、从链表摘下、发 IPI；对方的 `next_tcb` 看到 TERMINATED/BLOCKED 就切走。**页面释放推迟**：先进 zombie_list，等 `running[]` 里已经没有它了，再由 idle 回收
- 新 API：`Task::create_on(cpu, …)`；`Task::migrate(tcb, cpu)`（只对不在任何核上的任务，判断用 `on_cpu()`）

**启动**

- cpu0 的 `Scheduler::launch()` 为每个核建一个 idle（静态页），然后 `Arch::start_cpu(c)`
- 从核：板子 startup 设置 VTOR、开 FPU → `mos_secondary_main()`（内核）→ 弱钩子 `mos_board_cpu_init(cpu)`（板子配置本核 SysTick、使能 IPI 中断）→ 进入本核调度
- 每核各有一个 SysTick：都递减本核的时间片、请求切换；只有 cpu0 递增 `os_ticks`

**输出**：NCPU > 1 时 `kprintf` 持锁输出，避免多核交错

### 阶段 2.5 结果（riscv32-virt 双 hart）

- `renode/riscv32-virt.repl` 固定 2 个 hart（cpu1，CLINT target 2/3，PLIC context 1）；`board.resc` 两个 CPU 都设 PC
- `startup.S`：每个 hart 的栈 = `__stack_top - hartid * __stack_size`，同时写进 `mscratch`；非 0 号 hart 停在 `wfi`，等 `mos_hart_release` 里自己的位被置上、`msip` 被拉起，然后进 `mos_secondary_entry()`（弱符号；单核固件没有这个符号，hart 就一直停着）
- RV32 port：`Clint::msip(hart)`、每 hart 的 `mtimecmp`、`Plic::claim()` 按 context = hart 取地址；SMP 下 trap 入口用 `csrr sp, mscratch` 切中断栈；`send_ipi` = 写对方的 msip，`start_cpu` = 置位 + msip
- 结果：PP 2 核下现有测试 + 6 项 SMP 测试全部通过

**测试**（`examples/common/smp_tests.hpp`，NCPU > 1 时在 self-test 的结束标记前运行）

1. 各核的计算型任务都有进展
2. 跨核信号量来回传 N 轮
3. 各核任务用 `Mutex_t` 保护共享计数，结果精确
4. 别的核上的 `delay` 按时唤醒
5. 远程 terminate 一个正在运行的任务，再复用它的页面，不崩溃
6. 跨核唤醒高优先级任务：1 个 tick 内开始运行
7. `migrate`：睡眠中的任务迁到 cpu0 后在 cpu0 上醒来；正在运行的任务拒绝迁移

**实现时的修正**（与上面设计的差异）

- **每核变量**：`MOS_PERCPU_VAR(type, name)` 定义/声明，`MOS_THIS_CPU(name)` 访问（`core/arch/cpu.hpp`）。两种实现：
  - port 定义了 `MOS_ARCH_PERCPU`（按核同址的私有内存，S32K388 = `.dtcm` 段）→ 普通变量，Cortex-M 汇编不变
  - 没定义 → `name[NCPU]` 数组，用 `Arch::cpu_id()` 下标（RISC-V：`csrr mhartid`，trap 汇编 `cur_tcb[mhartid]`）
  - 原计划 RISC-V 用 `__thread` + `tp`：**行不通**，xPack riscv-none-elf 是 `--disable-tls` 编的，`__thread` 会变成 emutls 函数调用
  - 每核变量有：`cur_tcb`、`Smp::cpu_no`、`Smp::lock_depth`、malloc 锁状态；RISC-V port 的 `tick_next/tick_frac/isr_depth` 直接用 `[MOS_CONF_NCPU]` 数组
  - `cur_tcb` 加了 `[[gnu::used, gnu::externally_visible]]`，防止 LTO 把只在汇编里引用的符号内部化
- 启动时序：`enter_first()` 从关中断开始，一直关到第一个任务运行；cpu0 的 `launch()` 在设置 `sched_status` 之前就关中断。Cortex-M 上带 PRIMASK 不能执行 `svc`，所以 `Arch::start_first()` 改用 BASEPRI 只放行优先级 0 的中断，SVC 启动汇编里再 `msr basepri, 0`（单核时旧代码也有这个窗口，这次一并修了）
- `IrqGuard_t` 移到 `kernel/smp.hpp`；`kprintf` 在 SMP 下持锁输出；newlib 的 `__malloc_lock/__malloc_unlock` 接上内核锁
- 页池：SMP 下 `palloc` 找到空闲页立即写 `raw[0] = 1` 预留，`Page_t::recycle()` 把 POOL 页写回 0。⚠️ 单核上 ISR 里调 `create_from_isr` 也有同样的窗口，**还没修**（为保持单核代码不变）
- CMake：通用选项 `-DMOS_NCPU=N`；板子用 `MOS_BOARD_NCPU`（默认）和 `MOS_BOARD_MAX_NCPU`（上限）。`self_test.sh --ncpu N`；不加时按 board.env 的 `BOARD_SELFTEST_NCPU` 跑（riscv32-virt = "1 2"，s32k388 = "4"）
- ⚠️ 测试里的大缓冲区不要放栈上：任务页只有 1 KB，`Line_t` 的 192 字节栈缓冲在 EDF 下把 sched/test 的 TCB 写坏了（GDB 查出来的）。现在改成静态缓冲。MOS 没有栈溢出检测，可以考虑加栈底哨兵
- 板子 s32k388：`smp.c` 实现 SoC 钩子、IPI 中断（MSCM 通道 0，最低优先级，只 pend PendSV）、`mos_board_cpu_init`；`startup.c` 每核清零自己的 `.dtcm`，非 0 号核走 `mos_secondary_entry()`
- SMP 测试的结论行必须一次 `kprintf` 输出（`Line_t`），否则会被别的核的日志拆开，self-test 就漏掉 FAIL

**步骤**

- 2a：配置项、架构接口、`MOS_PERCPU`、Cortex-M 转发；NCPU = 1 时所有板子回归通过
- 2b：每核链表、大内核锁、从核启动、IPI；s32k388 在 NCPU = 2 时现有测试通过
- 2c：SMP 测试；NCPU = 2 和 4 都通过；s32k388 的 self-test 默认用多核

### 阶段 3 结果（PolarFire RV64 单核）

- **port 改名** `core/arch/riscv32` → `core/arch/riscv`（`MOS_ARCH_RISCV32` / `MOS_ARCH_RISCV64` 都选它），宽度跟随 `__riscv_xlen`：
  - `Word_t = IrqState_t = uintptr_t`；trap 汇编用 `MOS_RV_S/MOS_RV_L`（sw/lw 或 sd/ld），偏移写成 `n*MOS_RB`（汇编符号 `.set MOS_RB, XLEN/8`）；帧仍是 32 个字
  - RV64 的 mtime/mtimecmp 直接 64 位读写；`mcause` 用 `(intptr_t) < 0` 判断中断
  - `MOS_RISCV_HART_BASE`：核号 = mhartid − BASE（`cpu_index()`），`hart_of(cpu)` 给 CLINT 用；汇编 `cur_tcb[mhartid − BASE]`
  - PLIC context = `MOS_RISCV_PLIC_CTX_BASE + STRIDE * hart`（没用函数式宏：CMake 的 COMPILE_DEFINITIONS 不保证支持），`Arch::plic_context()`
- **内核的 64 位问题**：`PAGE_SIZE` 改为按 `sizeof(uintptr_t)` 计字（page.hpp 加了 static_assert）；DYNAMIC 页 `new Word_t[]`；`operator""_ms/_s` 参数必须是 `unsigned long long`（LP64 上 `uint64_t` 是 `unsigned long`，会报 invalid argument list）；整数 argv 经 `intptr_t` 转成指针
- **板子** `examples/boards/mpfs-icicle/`：直接用 Renode 的 `mpfs-icicle-kit.repl`
  - 工具链 `-march=rv64imac_zicsr_zifencei -mabi=lp64 -mcmodel=medany`，自动匹配 xPack 的 `rv64imac_zaamo_zalrsc/lp64` multilib
  - `startup.S`：hart 0（E51）停机；hart 1 = 核 0 启动；hart 2–4 等 `mos_hart_release`。`__stack_size` 是绝对符号，要用 `lui/addi %hi/%lo` 取，不能 `la`（medany 下 PC 相对会溢出）
  - 页 2 KB（RV64 的帧 256 字节、TCB 更大），DDR `0x80000000` 用 1 MB
  - `ns16550_uart.hpp`：32 位寄存器、4 字节间隔；MMUART1 = shell（PLIC 91），MMUART2 = hub（92）
  - GPIO2：LED0 = 16 脚（配置寄存器 bit0 输出使能），button1 = 30 脚（bit1 输入使能后 GPIN 才有值，低电平 = 按下 = M1）
  - GDB：异构核要指定 cluster，`machine StartGdbServer 1234 true "rv64gc_zicsr_zifencei"`（4 个 U54 是 4 个线程）
- 结果：六种策略 self-test 全部通过；M1/M2 互发、机器 ID、GDB 停在 main 都验证过；riscv32-virt 回归通过
- 已同步：README（中/英）、core/README、examples/README、emulation/README（模型说明）、VS Code launch/tasks

### 阶段 4 结果（PolarFire 4× U54 SMP）

- 不需要改内核或 port：阶段 3 的 `startup.S`（每核 `mscratch` 栈、`mos_hart_release` 放行）和 `MOS_RISCV_HART_BASE` 已经覆盖
- `board.cmake`：默认 4 核（`MOS_BOARD_NCPU 4`，上限 4），`TASK_MAX`/`POOL_SIZE` = 24；`board.env`：`BOARD_SELFTEST_NCPU="1 4"`
- 结果：1 核 × 6 + 4 核 × 6 策略全部通过（含 7 项 SMP 测试）；4 核构建的 M1/M2 互发正常
- 以后可做：E51 当 AMP 监控核（例如看门狗、日志转发），用 mailbox 或共享内存和 U54 通信

## 关键事实（Renode 1.17.1，本地 `~/renode_portable`）

### S32K388（`platforms/cpus/nxp-s32k388.repl`）

- **核**：cpu0–3 均为 cortex-m7，cpu1–3 上电 `IsHalted true`。每核 NVIC 在 `0xE000E000`（按核注册），SysTick 320 MHz
- **内存**：
  - program_flash `0x00400000` 8 MB；sram0–2 `0x20400000` 起共 768 KB（各 256 KB，连续）
  - ITCM 32 KB @ `0x0`、DTCM 64 KB @ `0x20000000`，**按核注册**（同址各核不同）；全局别名 DTCM n = `0x21000000 + 0x400000*n`
- **LPUART**：`NXP_LPUART`（与 i.MX RT 同款），lpuart0 `0x40328000`…lpuart6 `0x40340000`，24 MHz；IRQ 经 MSCM：lpuart0 = 141 … lpuart6 = 147。Zephyr 示例用 lpuart2
- **MSCM** `0x40260000`（类 `S32K3XX_MiscellaneousSystemControlModule`；博客链接的 `IRQControllers/MSCM.cs` 是 Vybrid 的，别搞混）
  - CPXNUM `+0x4`：返回访问者核号
  - IPI：IRCPnISRk `0x200 + 0x20*n + 8*k`，IRCPnIGRk = ISR + 4（n = 目标核 0–3，k = 通道 0–3）。写 IGR 任意值触发 → 目标核 NVIC IRQ k；ISR 写 1 清除（不校验位）。每 (目标, 通道) 只记最后一个发送者
  - 路由 IRSPRCn `0x880 + 2*n`（16 位，n < 240）：bit0–3 = 投递到 cpu0–3，复位 0xF，bit15 Lock
  - 通道 k 与共享中断 0–3 共用电平；IRSPRC0–3 也会屏蔽 IPI
- **MC_ME** `0x402DC000`，`cores: [cpu0, cpu1, empty, cpu3, cpu2]` → CORE 编号：cpu1 = CORE1，**cpu3 = CORE3，cpu2 = CORE4**，CORE2 不能启动
  - 每核寄存器 base = `0x140 + 0x20*k`：PCONF +0（CCE bit0）、PUPD +4（CCUPD bit0）、STAT +8（CCS bit0，WFI bit31）、ADDR +0xC
  - 放行步骤：写 ADDR（向量表地址，4 字节对齐）→ PCONF = 1 → PUPD = 1 → 轮询 STAT.CCS
  - 模型只设置 VTOR 并清 IsHalted；**是否从向量表装载 SP/PC 待 T1 验证**。CTL_KEY 0x5AF0/0xA50F 在模型里无实际作用
- **SEMA42** `0x40460000`：16 个门，字节寄存器，门 n 偏移 `(n/4)*4 + 3 - n%4`（门 0 = `+3`）。加锁写 DID+1（门为 0 时），解锁写 0（仅属主）。RSTGT `+0x42`
- **XRDC** `0x40278000`：复位时 GVLD = 0，所有访问放行。`busInitiators: [cpu0, dma, -, -, cpu1, gmac0, cpu2, gmac1, cpu3, -]`，默认所有核 DID = 0。改 DID：MDAC `0x800 + 0x20*i`（i = 上面数组下标），DID bit0–2，VLD bit31
- Zephyr 的 resc 用 `sysbus.cpu0 VectorTableOffset <_vector_table>` 设置 cpu0 的 VTOR

### PolarFire SoC（`platforms/cpus/polarfire-soc.repl`，板 `mpfs-icicle-kit`）

- e51 hart0（rv64imac），u54_1–4 hart1–4（rv64gc），`CyclesPerInstruction: 8`
- CLINT `0x2000000`，**mtime 1 MHz**；PLIC `0xc000000`，`prioritiesEnabled: false`
- **PLIC context ≠ hart**：ctx0 = E51 M；U54_n：M = 2n−1，S = 2n → port 要能配置 context 映射
- **hart 起始号**：MOS 跑在 U54 上，内核 cpu0 = hart 1 → port 要有 `MOS_RISCV_HART_BASE`（cpu = mhartid − base），E51 停在 startup
- 内存：DDR `0x80000000` 1 GB（还有 `0xC0000000` 等别名），`mem_bootloader` `0x0` 1 MB
- mmuart0–4（NS16550，`wideRegisters: true` → 寄存器 4 字节间隔，现有驱动是字节间隔，要加 stride）：mmuart0 `0x20000000` IRQ plic@90，mmuart1 `0x20100000` plic@91，mmuart2 `0x20102000`…
- 板子 `mpfs-icicle-kit.repl`：LED0–3 = gpio2 16–19，button1/2 = gpio2 30/31（`MPFS_GPIO` 模型）
- 工具链：xPack 有 `rv64imac/lp64` multilib（还有 `rv64imafdc/lp64d`）

### MOS 中的单核假设（阶段 2 要改）

- `cur_tcb` 全局单个，port 汇编直接引用
- 中断栈共用；`isr_depth`、`tick_next` 全局（RISC-V port）
- `IrqGuard_t`（`core/kernel/utils.hpp`）只关本核中断 → 所有临界区不安全
- `next_tcb` 没考虑别的核正在运行的任务；`request_switch` 只作用于本核
- `os_ticks`、`sched_status`、`SuspendGuard_t::cnt` 全局；`launch()` 只建一个 idle
- `kprintf` 共用 UART；RM/DM/EDF 的可调度性检查是单核公式
- RV64 额外问题：`(int32_t) mcause < 0`、`sw/lw`、帧大小、`macro.hpp` 的 `PAGE_SIZE` 用了 `sizeof(uint32_t)`

## 待办 / 已知问题

- 尚未提交任何 git commit（`core/` 子模块和外层仓库都没提交）
- ✅ SMP 切换开销（2026-11-29 处理）：
  - 用 Renode 执行跟踪（`CreateExecutionTracing`）逐条数指令：s32k388 RR 每次切换单核 88 条、SMP 136 条。和仿真无关（不启动从核也一样），原子指令本身只占一小部分
  - 来源：每次 `Smp::lock` 约 20 条，每次切换平均拿 1.5 次锁（cpu0 的 idle 也在 RR 轮转里，`recycle()` 和 `sleep_if_idle()` 各拿一次）
  - 改动：锁的可重入改成看属主（`klock == 本核 + 1`），去掉每核嵌套计数，`lock()` 返回是否由本次拿到、`unlock(taken)`；idle 的两处先无锁预检（加 `atomic_signal_fence` 防止编译器复用旧值）；PendSV 的 `next_tcb` 用不检查属主的 `Smp::acquire()`
  - 结果：136 → 112 条（单核 88）。剩下的是每次切换一次原子加锁、`running[]` 写入和按核寻址，要再降只能换成每核锁或无锁的跨核请求队列，暂不做
  - 测量脚本在会话 scratchpad（`exp.sh` / `icount.sh` / `trace.sh` / `perswitch.sh`），方法：`sysbus.cpu0 ExecutedInstructions`、`CreateExecutionTracing "tr" @file PC`，用 `PendSV_Handler` 地址出现的次数算切换数
- ✅ 页池竞态：`palloc` 的预留（`raw[0] = 1`）和 `Page_t::recycle()` 写回 0 改为单核也生效，`create_from_isr` 不会再和任务抢到同一页
- ✅ 栈溢出检测：`MOS_CONF_STACK_CHECK`（默认开）。TCB 之后的第一个字放 `STACK_MAGIC`，`next_tcb` 检查要切出的任务；弱钩子 `mos_stack_overflow(tcb)`，钩子返回就 `terminate_raw` 该任务，没有钩子就打印并停机。自测用例 `Stack overflow check`（测试固件里定义了钩子）
- ✅ `migrate` 竞态：原来只拒绝 `RUNNING`，"刚阻塞/刚被唤醒但所在核还没切走"的任务会被挪走（另一个核可能用未保存的上下文运行它，或两核同时运行）。改为 `on_cpu()` 判断，新增 SMP 用例 7
- 阶段 0 里两次无法复现的 Renode 卡死：已有 `kill -9` 兜底；之后的所有回归（数百次运行）都没再出现。再遇到时用 `renode -P <port>` + telnet 导出各核 PC
- ✅ 终止"当前任务"时的页面释放：
  - 旧问题：单核下终止当前任务（POOL 页）会立即释放页面，而切换要等 PendSV，期间 ISR 的 `create_from_isr` 会拿到正在用的栈；SMP 下用 `status == RUNNING` 判断"还在核上"，漏了"刚阻塞、还没切走"的任务（别的核这时终止它会释放正在用的栈）
  - 现在：`terminate_raw` 用 `on_cpu(tcb)`（SMP：`running[tcb->cpu] == tcb`；单核：`tcb == current()`）判断，是就放进 zombie_list；`next_tcb` 看到当前任务 TERMINATED 时调 `Task::reap()` 立即归还 POOL/STATIC 页（上下文已保存，栈不再使用），DYNAMIC 页仍由 idle 释放（不在中断里调堆）
  - 自测用例 `Page reuse`：低优先级忙任务挡住 idle，2 × POOL_SIZE 个短任务先后创建、退出，必须全部成功（去掉 `reap()` 时 32 个里 27 个创建失败）

## 日志

- 2026-11-29：确定路线和阶段划分；读完 S32K3 的 MSCM、MC_ME、SEMA42、XRDC 模型源码（renode-infrastructure master）。开始阶段 0
- 2026-11-29：阶段 0 完成，T1–T5 全部通过（`examples/boards/s32k388/bringup/`）。`emulation/renode.sh` 补了 `kill -9` 兜底。开始阶段 1
- 2026-11-29：阶段 1 完成：s32k388 板子六种策略全部通过。开始设计阶段 2（尚未提交任何 git commit）
- 2026-11-29：**全矩阵回归 30 组全部通过**（F4 / H7 × 6；riscv32-virt 1 核 + 2 核 × 6；s32k388 4 核 × 6）。文档已同步。下一步：阶段 3（PolarFire RV64 单核）
- 2026-11-29：2c 完成：`examples/common/smp_tests.hpp`（6 项）。s32k388 2/4 核 × 6 策略：除 EDF 外全部通过；EDF 是测试本身栈溢出，修复后通过。阶段 2.5 完成。开始全矩阵回归
- 2026-11-29：2a/2b 完成：内核 SMP 改动 + s32k388 板级接入。单核回归 riscv32-virt / f4 / h7 × 6 策略全部通过；s32k388 2 核 PP 下现有测试 + 6 项 SMP 测试通过，4 核 PP 通过。⚠️ 观察到 2 核时 RR 公平性计数从约 26.6 万降到 18.3 万，原因待查
- 2026-11-29：处理已知问题：SMP 切换开销 136 → 112 条（单核 88）；页池预留单核也生效；新增栈溢出检测和 `Page reuse` 用例；终止当前任务的页面改由调度器在切走时归还；修 `migrate` 竞态并加 SMP 用例 7。**全矩阵 30 组通过**（s32k388 4 核 RR 计数 11.7 万 → 13.2 万）；之后 SMP 两板 12 组（含用例 7）通过。下一步：阶段 3
- 2026-11-29：阶段 3 完成：RISC-V port 泛化为 RV32/RV64（`core/arch/riscv`），新板 `mpfs-icicle` 单核六种策略通过。开始阶段 4
- 2026-11-29：阶段 4 完成：mpfs-icicle 4 核六种策略通过，内核/port 无需改动。文档已同步。**全矩阵回归 42 组全部通过**（F4 / H7 × 6；riscv32-virt 1+2 核 × 6；s32k388 4 核 × 6；mpfs-icicle 1+4 核 × 6）。计划内阶段全部完成；尚未提交
- 2026-11-29：清理编译 warning：smp_tests 的 volatile 连续赋值和 `++`（C++20 -Wvolatile）、kernel_tests 未使用的 `stamp`；链接用 `-flto=auto`（消除 lto-wrapper 串行编译提示）。各板默认构建与 riscv32-virt DM/RR 1+2 核自测通过，零 warning
- 2026-11-30：`emulation/run.sh` 改成先选 Demo / Debug；Demo 可单机或双机，双机 M1/M2 可以是不同板子（会话脚本由各板 `board.resc` + 新的 `renode/m1.resc` + `board.env` 的 `BOARD_HUB_UART` / `BOARD_GDB_SERVER_ARGS` 现场生成）；Demo 不再需要 GDB（直接发 `start`）；旧命令行写法保留。验证：F4+PolarFire、riscv32-virt+S32K388 混合双机互通，单机 shell 输入，`multi-debug` 的 GDB 连接。同时修正 s32k388 的 BOARD_TITLE（4 核）
- 2026-11-30：整理 `core/config.h`：按主题分节（标识 / 内核 / 调度 / 调试输出 / Shell / 协程 / 固定值），每项注释在上、空行分隔；除固定值（SYSTICK、优先级范围）外全部可用 -D 覆盖。宏名和默认值不变，五块板编译无 warning
- 2026-11-30：config.h 再调整：删掉没人用的 `MOS_CONF_PRI_INV`（原是旧 PIP 字段 `sub_pri` 的"无备份"标记，commit f044c64 改成 base_pri/inh_pri 后就不用了）和 `Macro::PRI_INV`；`MOS_CONF_SYSTICK` 改为可覆盖；最后一节改为"优先级范围（不可配置）"
  - 用 `-DMOS_CONF_SYSTICK=10000` 跑自测，发现的都是**测试**的问题，内核和协程模块本身按 tick 换算是对的：async_tests 把 tick 差当毫秒比较/打印（加 `elapsed_ms()`）；smp_tests / Periodic 的输出把 tick 当 ms（加换算）；`Async cancel` 的"1 个 tick 内停止"改为"1 ms 内"
  - 顺带发现**内核 bug**：`create_periodic_raw` 和 `create_from_isr` 调 `create_raw` 时没拿 `IrqGuard`（单核会和中断并发改 ready list，SMP 下没拿内核锁）。两处都补上；`EDF order` 测试把三次创建放进同一个 guard，避免 tick 插在中间（10 kHz 下才明显）
  - 10 kHz：F4/H7/riscv32-virt/s32k388/mpfs-icicle 多种策略与核数通过；默认 1 kHz 全矩阵 42 组（782 项测试）全部通过
