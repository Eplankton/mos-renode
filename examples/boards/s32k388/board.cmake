# NXP S32K388-EVB in Renode (4x Cortex-M7, partitioned SMP).
# See examples/README.md.

set(MOS_TOOLCHAIN     arm-none-eabi)
set(MOS_MCU           "S32K388")
set(MOS_DEVICE_HEADER "s32k388.h")    # Minimal CMSIS header in this directory
set(MOS_ARCH_DEF      MOS_ARCH_CORTEX_M7)
set(MOS_FAMILY_DEF    MOS_FAMILY_S32K3)
set(MOS_BOARD_NS      "S32K388Evb")
set(MOS_BOARD_BENCHMARKS OFF)         # Benchmark timer ports are STM32 only
set(MOS_BOARD_NCPU     4)             # Cores running MOS (override: -DMOS_NCPU=1..4)
set(MOS_BOARD_MAX_NCPU 4)

set(MOS_BOARD_DEFS
    MOS_SOC_PERCPU_SECTION=".dtcm"   # Per-core variables: DTCM, private to each core
    MOS_CONF_TASK_MAX=24             # Room for one idle task per core
    MOS_CONF_POOL_SIZE=24
)

set(MCU_FLAGS -mcpu=cortex-m7 -mthumb -mfpu=fpv5-d16 -mfloat-abi=hard)

set(BOARD_INCLUDES "${STM32_DIR}/cmsis-core/CMSIS/Core/Include") # core_cm7.h
set(BOARD_SOURCES  "${BOARD_DIR}/startup.c" "${BOARD_DIR}/smp.c")
set(LINKER_SCRIPT  "${BOARD_DIR}/s32k388.ld")
