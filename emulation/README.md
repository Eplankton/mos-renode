# Renode Emulation

This directory contains the generic emulation scripts. Everything specific
to a board (platform additions, machine setup, debug and multi-machine
scripts) lives in `examples/boards/<board>/renode/`, see [examples/README.md](../examples/README.md).

## Layout

```text
emulation/
├── run.sh            # build + emulation launcher (demo / debug, one or two machines)
├── self_test.sh       # headless kernel self-test (every board x policy)
├── renode.sh         # shared helpers (board discovery, headless Renode runs)
├── riscv-gdb.sh      # riscv-none-elf-gdb from PATH or ~/.local/xpacks
└── uart_console.py   # telnet UART client / multi-machine multiplexer

examples/boards/<board>/renode/
├── board.resc        # machine setup, included by everything below
├── debug.resc        # GDB + UART socket (single machine)
├── multi_mach.resc   # M1/M2 UART hub (VS Code tasks)
├── m1.resc           # makes the current machine M1 (id strap / button)
└── *.repl            # board-specific platform additions
```

The benchmark runners (`benchmarks/<suite>/run.sh`, `benchmarks/compare.sh`)
use `renode.sh` as well; see [benchmarks/README.md](../benchmarks/README.md).

## Requirements

- Renode in `PATH`
- `python3`
- For debugging only: `arm-none-eabi-gdb` (Cortex-M) or `riscv-none-elf-gdb`
  (RISC-V, from the xPack toolchain; found under `~/.local/xpacks/` if not in
  `PATH`). Demo mode does not need GDB

## Quick start

Run from the repository root:

```bash
./emulation/run.sh
```

The menu asks for a mode first:

- **Demo**: single machine (pick a board) or two machines (pick the board of
  M1, then of M2; they may differ, e.g. an STM32F4 talking to a PolarFire).
  Builds each board, starts the emulation and attaches the UART console; with
  two machines both consoles are multiplexed with `[M1]` / `[M2]` prefixes
  and typing goes to M1.
- **Debug**: pick a board; starts Renode with a GDB server and waits. The
  emulation starts when GDB connects.

Firmware artifacts live under `build/<board>/<board>.elf`.

Non-interactive form:

```bash
./emulation/run.sh demo stm32f4-disco                 # single machine
./emulation/run.sh demo stm32f4-disco mpfs-icicle     # M1 = F4, M2 = PolarFire
./emulation/run.sh demo riscv32-virt riscv32-virt     # two of the same board
./emulation/run.sh debug s32k388                      # GDB server on 1234
./emulation/run.sh debug stm32h7-disco stm32h7-disco  # GDB servers on 1234 / 1235
./emulation/run.sh demo mpfs-icicle --no-build        # skip the build step
```

The older form `./emulation/run.sh <board> demo|debug|multi|multi-debug` still
works (`multi` = two machines of that board).

The session script is generated from each board's `renode/board.resc`, its
`renode/m1.resc` (makes a machine M1: the id strap or button) and the UART
names in its `board.env` (`BOARD_SHELL_UART`, `BOARD_HUB_UART`). The UART hub
only forwards bytes, so any two boards can be paired. Demo needs no GDB: GDB
can still attach to `1234` / `1235` at any time.

## Self-test

`emulation/self_test.sh` builds the board example once per scheduling policy,
runs it headless in Renode and collects the `[TEST] ... PASS/FAIL` lines from
`examples/common/kernel_tests.hpp`. It exits non-zero on any failure or timeout, so it
can gate CI:

```bash
./emulation/self_test.sh                           # every board, all six policies
./emulation/self_test.sh stm32h7-disco --policies PP,COOP
./emulation/self_test.sh riscv32-virt --ncpu 2     # SMP core count
./emulation/self_test.sh --no-build                # reuse build/self_test/...
```

Without `--ncpu`, each board runs the core counts listed in its
`BOARD_SELFTEST_NCPU` (`board.env`). SMP builds add the SMP tests from
`examples/common/smp_tests.hpp`.

Builds and UART logs go to `build/self_test/<board>/<policy>[-<n>cpu]/`.

## Ports

| Board | Single UART | Single GDB | Multi UART | Multi GDB |
|---|---|---|---|---|
| STM32F4 | `3333` | `1234` | `3333` (M1), `3334` (M2) | `1234`, `1235` |
| STM32H747 | `3333` | `1234` | `3333` (M1), `3334` (M2) | `1234`, `1235` |
| RISC-V32 Virtual | `3333` | `1234` | `3333` (M1), `3334` (M2) | `1234`, `1235` |
| S32K388 | `3333` | `1234` | `3333` (M1), `3334` (M2) | `1234`, `1235` |
| PolarFire SoC | `3333` | `1234` | `3333` (M1), `3334` (M2) | `1234`, `1235` |

## RISC-V32 Virtual model notes

`examples/boards/riscv32-virt/renode/riscv32-virt.repl` builds on Renode's
`platforms/cpus/riscv_virt.repl` (QEMU-virt-like: CLINT, PLIC, NS16550,
RAM at `0x80000000`):

- The CPU type gains `_zicsr_zifencei`; the stock `rv32imac` makes Renode
  warn on every CSR access.
- A second NS16550 (`0x10001000`, PLIC source 4) carries the M1/M2 hub.
- A SiFive GPIO model (`0x10012000`) adds the LED (GPIO0) and the
  machine-id strap (GPIO1). It only latches an external level on a pin
  whose `input_en` and `output_en` bits are both set, so `multi_mach.resc`
  sets them before pressing the strap on M1.
- `clint` runs at 10 MHz (`MOS_RISCV_MTIME_HZ` in `board.cmake`).

## PolarFire SoC model notes

`examples/boards/mpfs-icicle` uses Renode's `platforms/boards/mpfs-icicle-kit.repl`
unchanged:

- Five harts: `e51` (hart 0, rv64imac) and `u54_1`–`u54_4` (harts 1–4,
  rv64gc). `board.resc` points all of them at `_start`; the E51 parks there.
- PLIC context of U54_n in machine mode is `2n - 1`; the model has no
  priorities (`prioritiesEnabled: false`).
- `clint` runs at 1 MHz. MMUARTs are NS16550 with 32-bit registers on a
  4-byte stride (`wideRegisters: true`).
- GPIO2 (`MPFS_GPIO`): a pin reads back in GPIN only with its input-enable
  bit set, and GPOUT drives only output-enabled pins.
- The GDB server needs a CPU cluster (the cores differ in ISA):
  `machine StartGdbServer 1234 true "rv64gc_zicsr_zifencei"` serves the U54s.

The UART sockets speak telnet. `uart_console.py` handles the negotiation and
can prefix output from multiple machines with `[M1]` / `[M2]`.

## VS Code + GDB

The debug scripts are intentionally independent of the launcher:

```bash
renode --console examples/boards/stm32f4-disco/renode/debug.resc
renode --console examples/boards/stm32h7-disco/renode/debug.resc
```

Then press `F5` and choose `Cortex Debug (F4)`, `Cortex Debug (H7)`,
`Cortex Debug (S32K388)`, `RISC-V Debug (RISC-V32 Virtual)` or
`RISC-V Debug (PolarFire SoC)` (both use `emulation/riscv-gdb.sh`). The
matching VS Code tasks are `Run Renode (F4)` / `(H7)` / `(S32K388)` /
`(RISC-V32 Virtual)` / `(PolarFire SoC)`.

For multi-machine debugging, use the `Run Renode (<board> multi-machine)`
task and attach GDB to `1234` / `1235`.

Every `.resc` ends with:

```text
echo "MOS_RENODE_READY"
```

The launcher and VS Code background-task matcher wait for this marker, so GDB
does not connect while the Renode script is still creating machines.

## Adding a board

See [examples/README.md](../examples/README.md#add-a-board): a new
`examples/boards/<board>/` directory with `board.cmake`, `board.env` and `renode/` is
picked up by every script automatically. Keep `echo "MOS_RENODE_READY"` at
the end of `debug.resc` and `multi_mach.resc`.
