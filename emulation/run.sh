#!/usr/bin/env bash
# ==============================================================================
# MOS Renode launcher
#
# Interactive:
#   ./emulation/run.sh
#     Demo  -> single machine (pick a board)
#           -> two machines (pick the board of M1, then of M2; they may differ)
#     Debug -> pick a board
#
# Non-interactive:
#   ./emulation/run.sh demo stm32f4-disco                 single machine + UART console
#   ./emulation/run.sh demo stm32f4-disco mpfs-icicle     M1 + M2 linked by a UART hub
#   ./emulation/run.sh debug s32k388                      single machine + GDB server
#   ./emulation/run.sh debug riscv32-virt riscv32-virt    M1 + M2 with GDB servers
#   ... --no-build                                        skip the build step
#
# Older form, still accepted: ./emulation/run.sh <board> demo|debug|multi|multi-debug
#
# Ports: M1 (or the single machine) GDB 1234, UART 3333; M2 GDB 1235, UART 3334.
# The session script is generated from each board's renode/board.resc and
# renode/m1.resc plus the facts in its board.env (shell/hub UART names).
# ==============================================================================

set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
cd "$ROOT"
source "$ROOT/emulation/renode.sh"

MODE=""        # demo | debug
MACHINES=()    # one board (single) or two (M1, M2)
NO_BUILD=0
mapfile -t ALL_BOARDS < <(mos_boards)

usage() {
    cat <<'EOF'
Usage:
  ./emulation/run.sh                                 interactive menu
  ./emulation/run.sh demo <board>                    single machine + UART console
  ./emulation/run.sh demo <board-M1> <board-M2>      two machines (hub-linked) + UART multiplexer
  ./emulation/run.sh debug <board>                   single machine + GDB server (1234)
  ./emulation/run.sh debug <board-M1> <board-M2>     two machines + GDB servers (1234/1235)
  ./emulation/run.sh ... --no-build                  skip the build step
  ./emulation/run.sh <board> demo|debug|multi|multi-debug   older form

Boards:
EOF
    local b
    for b in "${ALL_BOARDS[@]}"; do
        mos_load_board "$b"
        printf '  %-16s %s\n' "$b" "$BOARD_TITLE"
    done
}

OLD_MODE=""
while (($#)); do
    case "$1" in
        demo|debug) MODE="$1" ;;
        multi|multi-debug) OLD_MODE="$1" ;;
        --no-build) NO_BUILD=1 ;;
        -h|--help) usage; exit 0 ;;
        *)
            if mos_is_board "$1"; then
                MACHINES+=("$1")
            else
                echo "Unknown argument: $1" >&2
                usage >&2
                exit 1
            fi
            ;;
    esac
    shift
done

# Older form: <board> multi / multi-debug = the same board twice
if [[ -n "$OLD_MODE" ]]; then
    if ((${#MACHINES[@]} != 1)); then
        echo "[error] '$OLD_MODE' takes one board" >&2
        exit 1
    fi
    MACHINES+=("${MACHINES[0]}")
    [[ "$OLD_MODE" == multi ]] && MODE=demo || MODE=debug
fi

if ((${#MACHINES[@]} > 2)); then
    echo "[error] at most two machines" >&2
    exit 1
fi

# pick <prompt> <value>... : numbered menu showing each value's label
# (from LABELS[value]), prints the chosen value
declare -A LABELS=()
pick() {
    local prompt="$1"; shift
    local opts=("$@") i choice
    echo "$prompt" >&2
    while true; do
        for i in "${!opts[@]}"; do
            printf '  %d) %s\n' $((i + 1)) "${LABELS[${opts[$i]}]}" >&2
        done
        read -r -p "> " choice || exit 1
        if [[ "$choice" =~ ^[0-9]+$ ]] && ((choice >= 1 && choice <= ${#opts[@]})); then
            echo "${opts[$((choice - 1))]}"
            return
        fi
        echo "Invalid selection" >&2
    done
}

need_tty() {
    if [[ ! -t 0 ]]; then
        echo "[error] $1 (see --help)" >&2
        exit 1
    fi
}

pick_board() {
    local b
    for b in "${ALL_BOARDS[@]}"; do
        mos_load_board "$b"
        LABELS[$b]="$(printf '%-14s %s' "$b" "$BOARD_TITLE")"
    done
    pick "$1" "${ALL_BOARDS[@]}"
}

if [[ -z "$MODE" ]]; then
    need_tty "no mode selected"
    LABELS=([demo]="Demo: run and attach the UART console" [debug]="Debug: start the GDB server")
    MODE="$(pick "Select mode:" demo debug)"
    echo >&2
fi

if ((${#MACHINES[@]} == 0)); then
    need_tty "no board selected"
    if [[ "$MODE" == debug ]]; then
        MACHINES=("$(pick_board "Select board:")")
    else
        LABELS=([single]="Single machine" [dual]="Two machines, M1 <-> M2 over a UART hub (boards may differ)")
        if [[ "$(pick "Select setup:" single dual)" == single ]]; then
            echo >&2
            MACHINES=("$(pick_board "Select board:")")
        else
            echo >&2
            MACHINES=("$(pick_board "Select board of M1:")")
            echo >&2
            MACHINES+=("$(pick_board "Select board of M2:")")
        fi
    fi
    echo >&2
fi

DUAL=0
((${#MACHINES[@]} == 2)) && DUAL=1

elf_of() { echo "$ROOT/build/$1/$1.elf"; }

# Build every distinct board once
if [[ "$NO_BUILD" -eq 0 ]]; then
    declare -A BUILT=()
    for b in "${MACHINES[@]}"; do
        [[ -n "${BUILT[$b]:-}" ]] && continue
        mos_load_board "$b"
        echo "[build] $BOARD_TITLE"
        "$ROOT/build.sh" "$b"
        BUILT[$b]=1
    done
else
    echo "[build] skipped (--no-build)"
fi

for b in "${MACHINES[@]}"; do
    if [[ ! -f "$(elf_of "$b")" ]]; then
        echo "[error] not found: $(elf_of "$b")" >&2
        exit 1
    fi
done

if ! command -v renode >/dev/null 2>&1; then
    echo "[error] renode not found in PATH" >&2
    exit 1
fi

SETSID=""
if command -v setsid >/dev/null 2>&1; then
    SETSID=setsid
fi

LOG="$(mktemp "${TMPDIR:-/tmp}/mos-renode-log.XXXXXX")"
RESC="${LOG}.resc"
FIFO="$(mktemp -u "${TMPDIR:-/tmp}/mos-renode-fifo.XXXXXX")"
mkfifo "$FIFO"

# The session script: one or two machines, ports as in the header
{
    if ((DUAL)); then
        echo 'emulation CreateUARTHub "uart_hub"'
        mos_load_board "${MACHINES[0]}"
        mos_machine_session M1 "$(elf_of "${MACHINES[0]}")" 1234 3333 M1
        mos_load_board "${MACHINES[1]}"
        mos_machine_session M2 "$(elf_of "${MACHINES[1]}")" 1235 3334 M2
    else
        mos_load_board "${MACHINES[0]}"
        mos_machine_session "$(echo "${MACHINES[0]}" | tr '[:lower:]' '[:upper:]')" \
            "$(elf_of "${MACHINES[0]}")" 1234 3333
    fi
    echo 'echo "MOS_RENODE_READY"'
} >"$RESC"

# Keep a read/write descriptor on the FIFO. Renode reads monitor commands from
# it, while this script can send "start" and inject "quit" during cleanup.
exec 3<>"$FIFO"

RENODE_PID=""
CONSOLE_PID=""

kill_tree() {
    local pid="$1"
    [[ -z "$pid" ]] && return 0
    # Renode is started with setsid when available, so the negative PID
    # targets its process group and also reaps helpers such as mono.
    kill -TERM -- "-$pid" 2>/dev/null || kill -TERM "$pid" 2>/dev/null || true
}

cleanup() {
    trap - EXIT INT TERM

    if [[ -n "$CONSOLE_PID" ]]; then
        kill -TERM "$CONSOLE_PID" 2>/dev/null || true
    fi

    if [[ -n "$RENODE_PID" ]] && kill -0 "$RENODE_PID" 2>/dev/null; then
        echo "quit" >&3 2>/dev/null || true
        exec 3>&-
        for _ in {1..20}; do
            kill -0 "$RENODE_PID" 2>/dev/null || break
            sleep 0.1
        done
        kill_tree "$RENODE_PID"
        wait "$RENODE_PID" 2>/dev/null || true
    else
        exec 3>&- 2>/dev/null || true
    fi

    rm -f "$FIFO"
    echo "[renode] stopped (log: $LOG, script: $RESC)"
}
trap cleanup EXIT INT TERM

wait_for_log() {
    local pattern="$1"
    local timeout="${2:-15}"
    local deadline=$((SECONDS + timeout))

    while ((SECONDS < deadline)); do
        if grep -q "$pattern" "$LOG" 2>/dev/null; then
            return 0
        fi
        if ! kill -0 "$RENODE_PID" 2>/dev/null; then
            return 1
        fi
        sleep 0.1
    done
    return 1
}

if ((DUAL)); then
    echo "[renode] $MODE: M1 = ${MACHINES[0]}, M2 = ${MACHINES[1]}"
else
    echo "[renode] $MODE: ${MACHINES[0]}"
fi
$SETSID renode --console "$RESC" <"$FIFO" >"$LOG" 2>&1 &
RENODE_PID=$!

if ! wait_for_log "MOS_RENODE_READY" 25; then
    echo "[error] Renode did not finish its startup script" >&2
    tail -30 "$LOG" >&2 || true
    exit 1
fi

run_console() {
    # Keep the console in the background while waiting so SIGINT/SIGTERM can
    # run cleanup immediately instead of being deferred until the child exits.
    python3 "$ROOT/emulation/uart_console.py" "$@" <&0 &
    CONSOLE_PID=$!
    wait "$CONSOLE_PID" || true
    CONSOLE_PID=""
}

# gdb_hint <board> <port>
gdb_hint() {
    mos_load_board "$1"
    echo "$BOARD_GDB $(elf_of "$1") -ex 'target remote :$2'"
}

case "$MODE" in
    debug)
        echo "Renode is running; the emulation starts when GDB connects."
        if ((DUAL)); then
            echo "  M1 (${MACHINES[0]}): GDB localhost:1234, UART localhost:3333 (telnet)"
            echo "      $(gdb_hint "${MACHINES[0]}" 1234)"
            echo "  M2 (${MACHINES[1]}): GDB localhost:1235, UART localhost:3334 (telnet)"
            echo "      $(gdb_hint "${MACHINES[1]}" 1235)"
        else
            echo "  GDB : localhost:1234"
            echo "  UART: localhost:3333 (telnet)"
            echo "Use VS Code F5, or: $(gdb_hint "${MACHINES[0]}" 1234)"
        fi
        echo "Press Ctrl-C to stop."
        wait "$RENODE_PID"
        ;;
    demo)
        echo "start" >&3
        if ((DUAL)); then
            echo "[uart] M1@3333 and M2@3334 (typing goes to M1; GDB can attach to 1234/1235)"
            run_console --port 3333:M1 --port 3334:M2 --send-port 3333
        else
            echo "[uart] connecting to localhost:3333 (GDB can attach to 1234)"
            run_console --port 3333
        fi
        ;;
esac
