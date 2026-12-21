#!/bin/sh
# emu_slot.sh - give one command an emulator "slot": its own X display, a memory cap and the memory gate.
#
#   emu_slot.sh [--slots N] [--wait SECONDS] [--mem-mb M] -- command [args...]
#   emu_slot.sh [--slots N] --status
#
# Several emulators (one per machine) can run at once only if each has its own Xvfb display, its own
# screenshot file (the harness handles that from COPLAND_EMU_DISPLAY / COPLAND_FRAME_BMP) and a memory cap.
# This wrapper takes the lowest free slot K (1..N, default N = 3), exports
#     COPLAND_EMU_SLOT=K   COPLAND_EMU_DISPLAY=:5K        (:51, :52, :53; :45..:48 belong to other sessions)
# and runs the command as
#     systemd-run --user --scope -q -p MemoryMax=<cap>M -p MemorySwapMax=0 -- command...
# Options:  --slots N     number of slots, 1..9 (default 3)
#           --wait S      wait up to S seconds for a free slot and for the memory gate (default 0: fail at once)
#           --mem-mb M    memory cap of the command in MB (default 3072)
#
# Slots: lock files <repo>/build/emu_slots/slot<K>.lock. The lowest free slot is taken with flock -n on file
# descriptor 9, which the command inherits (the wrapper exec()s into it, same PID), so the slot stays held for
# the life of the command and a crashed or killed run frees it automatically. The file's text (pid, cap, time,
# command) is only for --status: the lock, not the text, is the truth.
#
# Memory gate (rule that cannot over-commit). The project rule is: available RAM >= 3072 MB and free swap >=
# 1024 MB before an emulator boots, each emulator capped at 3 GB. With several emulators the available figure
# alone is not enough: a running emulator may still grow up to its cap. So, under the short lock
# build/emu_slots/gate.lock (which also covers slot acquisition and the write of the slot's text, so two
# wrappers starting in the same instant are serialized), a new emulator is admitted only if
#     MemAvailable >= cap + reserve + SUM over the other held slots j of headroom(j)
#     headroom(j) = cap(j) - (anon + shmem of slot j's cgroup)      (0 at the least)
# with reserve = 1536 MB. MemAvailable already has the memory that the running emulators use today taken
# out; headroom(j) is what they may still take before their MemoryMax stops them, and is the full cap(j)
# whenever the cgroup cannot be read (a scope just started, or no accounting): the unknown case is the
# pessimistic one. So, once every admitted emulator has grown to its cap, at least `reserve` MB are still
# available; nothing is double-counted in the optimistic direction (anon is rounded down). Free swap must be
# >= 1024 MB. Both checks are repeated by every attempt of --wait.
#
# Exit codes (the wrapper's own; once the command runs its exit status is passed through unchanged, because
# the wrapper exec()s into it, so a command that itself exits 2..6 is not distinguishable by number alone):
#   0  command succeeded (or --status printed)       2  usage error
#   3  no free slot                                  4  memory gate refused (RAM or swap)
#   5  systemd-run missing or cannot create a user scope (never runs the command uncapped)
#   6  environment error (flock missing, directory not writable, /proc/meminfo unreadable)
#
# Test knobs (tests/unit/test_emu_slot.sh only; unset in real use): EMU_SLOT_DIR (lock directory),
# EMU_SLOT_MEMINFO (a file in /proc/meminfo format), EMU_SLOT_RESERVE_MB (default 1536), EMU_SLOT_MIN_SWAP_MB
# (default 1024), EMU_SLOT_SYSTEMD_RUN (command used instead of systemd-run; the cgroup headroom reading is
# then skipped), EMU_SLOT_UNIT_PREFIX (default copland-emu-slot; the scope unit is <prefix><K>.scope).

set -u

PROG=emu_slot.sh
ROOT=$(cd "$(dirname "$0")/../.." && pwd) || exit 6
DIR=${EMU_SLOT_DIR:-$ROOT/build/emu_slots}
MEMINFO=${EMU_SLOT_MEMINFO:-/proc/meminfo}
RESERVE=${EMU_SLOT_RESERVE_MB:-1536}
MINSWAP=${EMU_SLOT_MIN_SWAP_MB:-1024}
SYSTEMD_RUN=${EMU_SLOT_SYSTEMD_RUN:-systemd-run}
UNIT_PREFIX=${EMU_SLOT_UNIT_PREFIX:-copland-emu-slot}
DISPLAY_BASE=50

SLOTS=3
WAIT=0
CAP=3072
STATUS=0

usage() {
    cat >&2 <<EOF
usage: $PROG [--slots N] [--wait SECONDS] [--mem-mb M] -- command [args...]
       $PROG [--slots N] --status
exit codes: 2 usage, 3 no free slot, 4 memory gate, 5 systemd-run, 6 environment; else the command's own
EOF
}

die() { # die CODE MESSAGE
    code=$1
    shift
    echo "$PROG: $*" >&2
    exit "$code"
}

is_uint() {
    case $1 in '' | *[!0-9]*) return 1 ;; esac
    return 0
}

while [ $# -gt 0 ]; do
    case $1 in
    --slots) [ $# -ge 2 ] || { usage; exit 2; }; SLOTS=$2; shift 2 ;;
    --wait) [ $# -ge 2 ] || { usage; exit 2; }; WAIT=$2; shift 2 ;;
    --mem-mb) [ $# -ge 2 ] || { usage; exit 2; }; CAP=$2; shift 2 ;;
    --status) STATUS=1; shift ;;
    --) shift; break ;;
    -h | --help) usage; exit 0 ;;
    *) echo "$PROG: unknown argument: $1" >&2; usage; exit 2 ;;
    esac
done
is_uint "$SLOTS" && [ "$SLOTS" -ge 1 ] && [ "$SLOTS" -le 9 ] || { echo "$PROG: --slots must be 1..9" >&2; exit 2; }
is_uint "$WAIT" || { echo "$PROG: --wait must be a whole number of seconds" >&2; exit 2; }
is_uint "$CAP" && [ "$CAP" -ge 256 ] || { echo "$PROG: --mem-mb must be a number >= 256" >&2; exit 2; }
is_uint "$RESERVE" && is_uint "$MINSWAP" || die 2 "EMU_SLOT_RESERVE_MB / EMU_SLOT_MIN_SWAP_MB must be numbers"
if [ "$STATUS" -eq 0 ] && [ $# -eq 0 ]; then
    usage
    exit 2
fi

command -v flock >/dev/null 2>&1 || die 6 "flock (util-linux) not found"
mkdir -p "$DIR" 2>/dev/null && : >>"$DIR/gate.lock" 2>/dev/null || die 6 "cannot write to $DIR"

meminfo_kb() { # meminfo_kb KEY -> kB, empty if missing
    awk -v k="$1:" '$1 == k { print $2; exit }' "$MEMINFO" 2>/dev/null
}

slot_file() { echo "$DIR/slot$1.lock"; }

slot_is_free() { # true when nobody holds slot $1 (probe on a private descriptor, released at once)
    (flock -n 9) 9>>"$(slot_file "$1")" 2>/dev/null
}

slot_field() { # slot_field KEY K -> value from the slot's text, empty if absent
    tr ' ' '\n' <"$(slot_file "$2")" 2>/dev/null | sed -n "s/^$1=//p" | head -n 1
}

# anon + shmem (MB, rounded down) of the cgroup of slot $1's scope; empty when it cannot be read
slot_used_mb() {
    [ -z "${EMU_SLOT_SYSTEMD_RUN:-}" ] || return 0
    cg=$(systemctl --user show -p ControlGroup --value "$UNIT_PREFIX$1.scope" 2>/dev/null)
    [ -n "$cg" ] && [ -r "/sys/fs/cgroup$cg/memory.stat" ] || return 0
    awk '$1 == "anon" || $1 == "shmem" { s += $2 } END { if (NR) printf "%d", s / 1048576 }' "/sys/fs/cgroup$cg/memory.stat"
}

all_slot_numbers() { # every slot number that has a lock file, plus 1..SLOTS, ascending
    {
        k=1
        while [ "$k" -le "$SLOTS" ]; do echo "$k"; k=$((k + 1)); done
        for f in "$DIR"/slot*.lock; do
            [ -e "$f" ] || continue
            n=${f##*/slot}
            n=${n%.lock}
            is_uint "$n" && echo "$n"
        done
    } | sort -n | uniq
}

if [ "$STATUS" -eq 1 ]; then
    echo "emulator slots (locks in $DIR):"
    for k in $(all_slot_numbers); do
        if slot_is_free "$k"; then
            printf 'slot %s  %s  free\n' "$k" ":$((DISPLAY_BASE + k))"
        else
            pid=$(slot_field pid "$k")
            cap=$(slot_field cap_mb "$k")
            since=$(slot_field start "$k")
            cmd=$(slot_field cmd "$k")
            when=$since
            if is_uint "$since"; then when=$(date -d "@$since" +%T 2>/dev/null || echo "$since"); fi
            printf 'slot %s  %s  HELD  pid %s  cap %s MB  since %s  cmd %s\n' "$k" ":$((DISPLAY_BASE + k))" \
                "${pid:-?}" "${cap:-?}" "${when:-?}" "${cmd:-?}"
        fi
    done
    a=$(meminfo_kb MemAvailable)
    s=$(meminfo_kb SwapFree)
    if is_uint "$a" && is_uint "$s"; then
        echo "memory: available $((a / 1024)) MB, swap free $((s / 1024)) MB"
    fi
    exit 0
fi

# systemd-run is mandatory: never run an emulator uncapped. Check that a user scope can really be created.
command -v "$SYSTEMD_RUN" >/dev/null 2>&1 || die 5 "$SYSTEMD_RUN not found; refusing to run without a memory cap"
"$SYSTEMD_RUN" --user --scope -q -- true >/dev/null 2>&1 ||
    die 5 "$SYSTEMD_RUN --user --scope does not work here; refusing to run without a memory cap"

# One attempt: gate lock -> lowest free slot -> memory gate -> write the slot text -> release the gate lock.
# Returns 0 (slot held on fd 9, SLOT set), 3 (no free slot), 4 (memory gate; MSG says why) or 6.
MSG=
SLOT=
attempt() {
    exec 8>>"$DIR/gate.lock"
    flock -w 60 8 || { MSG="timed out waiting for $DIR/gate.lock"; exec 8>&-; return 6; }
    SLOT=
    k=1
    while [ "$k" -le "$SLOTS" ]; do
        exec 9>>"$(slot_file "$k")"
        if flock -n 9; then SLOT=$k; break; fi
        exec 9>&-
        k=$((k + 1))
    done
    if [ -z "$SLOT" ]; then
        MSG="no free slot (all $SLOTS held; see --status)"
        exec 8>&-
        return 3
    fi

    avail_kb=$(meminfo_kb MemAvailable)
    swap_kb=$(meminfo_kb SwapFree)
    if ! is_uint "$avail_kb" || ! is_uint "$swap_kb"; then
        MSG="cannot read MemAvailable/SwapFree from $MEMINFO"
        exec 9>&- 8>&-
        SLOT=
        return 6
    fi
    avail=$((avail_kb / 1024))
    swap=$((swap_kb / 1024))
    headroom=0
    for j in $(all_slot_numbers); do
        [ "$j" = "$SLOT" ] && continue
        slot_is_free "$j" && continue
        hcap=$(slot_field cap_mb "$j")
        is_uint "$hcap" || hcap=$CAP
        used=$(slot_used_mb "$j")
        h=$hcap
        if is_uint "$used"; then h=$((hcap - used)); fi
        [ "$h" -lt 0 ] && h=0
        headroom=$((headroom + h))
    done
    need=$((CAP + RESERVE + headroom))
    if [ "$avail" -lt "$need" ]; then
        MSG="memory gate: $avail MB available < $need MB needed (cap $CAP + reserve $RESERVE + $headroom MB still growable by running emulators)"
        exec 9>&- 8>&-
        SLOT=
        return 4
    fi
    if [ "$swap" -lt "$MINSWAP" ]; then
        MSG="memory gate: $swap MB free swap < $MINSWAP MB"
        exec 9>&- 8>&-
        SLOT=
        return 4
    fi

    printf 'pid=%s cap_mb=%s start=%s cmd=%s\n' "$$" "$CAP" "$(date +%s)" "$(basename "$1")" >"$(slot_file "$SLOT")"
    exec 8>&-
    return 0
}

deadline=$(($(date +%s) + WAIT))
while :; do
    attempt "$@"
    rc=$?
    [ "$rc" -eq 0 ] && break
    if [ "$rc" -eq 6 ] || [ "$(date +%s)" -ge "$deadline" ]; then
        echo "$PROG: $MSG" >&2
        exit "$rc"
    fi
    sleep 1
done

COPLAND_EMU_SLOT=$SLOT
COPLAND_EMU_DISPLAY=:$((DISPLAY_BASE + SLOT))
export COPLAND_EMU_SLOT COPLAND_EMU_DISPLAY
echo "$PROG: slot $SLOT, display $COPLAND_EMU_DISPLAY, memory cap $CAP MB" >&2
exec "$SYSTEMD_RUN" --user --scope -q --unit="$UNIT_PREFIX$SLOT" -p "MemoryMax=${CAP}M" -p MemorySwapMax=0 -- "$@"
