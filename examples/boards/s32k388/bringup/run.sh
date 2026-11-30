#!/usr/bin/env bash
# S32K388 multi-core bring-up (stage 0 of plan.md): build the bare-metal
# checks, run them headless in Renode and print the LPUART2 output.
#
#   ./examples/boards/s32k388/bringup/run.sh                 default quantum
#   ./examples/boards/s32k388/bringup/run.sh --quantum 0.000001
#   CFLAGS_EXTRA="-DT3_ITER=1000 -DT3_PLAIN=0" ./examples/boards/s32k388/bringup/run.sh
#
# Output: build/bringup/s32k388/{bringup.elf,uart.log,renode.log}

set -euo pipefail

HERE="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
source "$HERE/../../../../emulation/renode.sh"

QUANTUM=""
TIMEOUT=120
while (($#)); do
    case "$1" in
        --quantum) QUANTUM="${2:?missing seconds}"; shift ;;
        --timeout) TIMEOUT="${2:?missing seconds}"; shift ;;
        *) echo "Unknown argument: $1" >&2; exit 1 ;;
    esac
    shift
done

OUT="$MOS_ROOT/build/bringup/s32k388"
mkdir -p "$OUT"
ELF="$OUT/bringup.elf" LOG="$OUT/uart.log"

arm-none-eabi-gcc -mcpu=cortex-m7 -mthumb -mfloat-abi=soft -O2 -g -std=c11 \
    -Wall -Wextra -ffreestanding -nostdlib -T "$HERE/bringup.ld" \
    -Wl,--gc-sections -Wl,-Map="$OUT/bringup.map" \
    ${CFLAGS_EXTRA:-} "$HERE/bringup.c" -lgcc -o "$ELF"

QUANTUM_CMD=""
[[ -n "$QUANTUM" ]] && QUANTUM_CMD="emulation SetGlobalQuantum \"$QUANTUM\""

cat >"$OUT/run.resc" <<RESC
mach create "s32k388"
machine LoadPlatformDescription @platforms/cpus/nxp-s32k388.repl
$QUANTUM_CMD
sysbus LoadELF @$ELF
sysbus.cpu0 VectorTableOffset \`sysbus GetSymbolAddress "__vectors"\`
sysbus.lpuart2 CreateFileBackend @$LOG true
start
RESC

rm -f "$LOG"
ok=0
mos_renode_headless "$OUT/run.resc" "$LOG" "BRINGUP DONE" "$TIMEOUT" "$OUT/renode.log" && ok=1
cat "$LOG" 2>/dev/null || true
((ok)) || { echo "TIMEOUT (renode log: $OUT/renode.log)"; exit 1; }
! grep -aq "FAIL" "$LOG"
