# Microchip PolarFire SoC Icicle Kit in Renode (E51 + 4x U54, RV64).
# MOS runs on the U54s (hart 1 = core 0); the E51 (hart 0) stays parked.
# See examples/README.md.

set(MOS_TOOLCHAIN     riscv-none-elf) # xPack GNU RISC-V Embedded GCC
set(MOS_MCU           "MPFS250T")
set(MOS_ARCH_DEF      MOS_ARCH_RISCV64)
set(MOS_FAMILY_DEF    MOS_FAMILY_POLARFIRE_SOC)
set(MOS_BOARD_NS      "MpfsIcicle")
set(MOS_BOARD_BENCHMARKS OFF)         # Benchmark ports are Cortex-M only
set(MOS_BOARD_NCPU     4)             # Cores running MOS (override: -DMOS_NCPU=1..4)
set(MOS_BOARD_MAX_NCPU 4)

set(MOS_BOARD_DEFS
    MOS_CONF_USE_HARD_FPU=false      # Built as RV64IMAC: the kernel saves no FPU state
    MOS_CONF_PAGE_SIZE=2048          # 64-bit frames and TCBs need more stack per task
    MOS_CONF_TASK_MAX=24             # Room for one idle task per core
    MOS_CONF_POOL_SIZE=24
    MOS_RISCV_MTIME_HZ=1000000       # CLINT mtime: 1 MHz
    MOS_RISCV_HART_BASE=1            # Core 0 = U54_1
    MOS_RISCV_PLIC_CTX_STRIDE=2      # U54_n machine-mode context = 2n - 1
    MOS_RISCV_PLIC_CTX_BASE=-1
)

set(MCU_FLAGS -march=rv64imac_zicsr_zifencei -mabi=lp64 -mcmodel=medany)
set(MCU_LINK_FLAGS -nostartfiles)

set(BOARD_SOURCES "${BOARD_DIR}/startup.S")
set(LINKER_SCRIPT "${BOARD_DIR}/mpfs-icicle.ld")
