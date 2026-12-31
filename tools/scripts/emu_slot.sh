#!/bin/sh
# emu_slot.sh - give one command an emulator "slot": its own X display, a memory cap and the memory gate.
#
#   emu_slot.sh [--slots N] [--wait SECONDS] [--mem-mb M] -- command [args...]
#   emu_slot.sh [--slots N] --status
#
# Several emulators (one per machine) can run at once only if each has its own Xvfb display, its own
# screenshot file (the harness handles that from COPLAND_EMU_DISPLAY / COPLAND_FRAME_BMP) and a memory cap.
# This wrapper takes the lowest free slot K (1..N, default N = 8), exports
#     COPLAND_EMU_SLOT=K   COPLAND_EMU_DISPLAY=:5K        (:51 to :58; :45..:48 belong to other sessions)
# and runs the command as
#     systemd-run --user --scope -q -p MemoryMax=<cap>M -p MemorySwapMax=0 -- command...
# Options:  --slots N     number of slots, 1..9 (default 8)
#           --wait S      wait up to S seconds for a free slot and for the memory gate (default 0: fail at once)
#           --mem-mb M    memory cap of the command in MB (default 2048)
#
# Slot directory (shared by every checkout and worktree of the repository for the same user, because the
# displays :51..:58 and the memory are per machine, not per checkout):
#     $XDG_RUNTIME_DIR/copland-emu-slots           when XDG_RUNTIME_DIR is a writable directory
#     ${TMPDIR:-/tmp}/copland-emu-slots-<uid>      otherwise
# created with mode 700. A directory that exists but is a symbolic link or is not owned by the current user
# is refused (exit 6). EMU_SLOT_DIR overrides it (tests).
#
# Slots: lock files <slot directory>/slot<K>.lock. The lowest free slot is taken with flock -n on file
# descriptor 9, which the command inherits (the wrapper exec()s into it, same PID), so the slot stays held for
# the life of the command and a crashed or killed run frees it automatically. The file's text (pid, cap, time,
# command) is only for --status: the lock, not the text, is the truth.
#
# A slot is free only when its lock is free AND its scope unit <prefix><K>.scope is gone. The lock is released
# when the run ends, but the scope stays loaded while its last processes end (or while a process that closed
# fd 9 lives on), and systemd-run refuses a unit name that is still loaded. Such a slot is "ENDING": not taken,
# --wait waits for it or takes another; while it has processes it counts once, as a held slot, against --slots
# and the memory gate (its processes are inside the slot's cgroup, so they are never "unmanaged" as well).
# A unit of ours left in state "failed" is cleared with `systemctl --user reset-failed <that unit>`, else the
# slot would be lost for good. If systemctl cannot be asked, the lock alone decides.
# Left-over Xvfb: a run that dies before its shutdown code leaves its Xvfb in the scope, which then never ends.
# When an attempt finds a slot's lock free, its scope active and nothing but Xvfb processes in its cgroup, it
# notes the time in <slot directory>/slot<K>.idle; an attempt at least 20 s later that finds the same scope
# (same InvocationID) still like that stops that one unit, holding the slot lock, and says so. Anything else
# in the scope (emulator, python, unreadable, nothing) is never touched; --status names it.
#
# Memory gate (rule that cannot over-commit). The project rule is: available RAM >= 3072 MB and free swap >=
# 1024 MB before an emulator boots, each emulator capped (2048 MB by default). With several emulators the available figure
# alone is not enough: a running emulator may still grow up to its cap. So, under the short lock
# <slot directory>/gate.lock (which also covers slot acquisition and the write of the slot's text, so two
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
# Unmanaged emulators. Older scripts start an emulator directly, outside any slot. An "unmanaged emulator" is a
# running process whose name (/proc/<pid>/comm) is exactly dingusppc or starts with qemu-system- and whose
# cgroup (/proc/<pid>/cgroup) does not contain the slot unit prefix (a process inside a slot scope is managed
# and is already counted through its slot). Under the gate lock the number of held slots (including the one
# being taken) plus the unmanaged emulators must not exceed --slots N, otherwise exit 3 with a message naming
# the unmanaged PIDs; and each unmanaged emulator adds a full cap to the headroom term (we do not cap it, so it
# may still grow by that much). --status lists them.
#
# Exit codes (the wrapper's own; once the command runs its exit status is passed through unchanged, because
# the wrapper exec()s into it, so a command that itself exits 2..6 is not distinguishable by number alone):
#   0  command succeeded (or --status printed)       2  usage error
#   3  no free slot (incl. unmanaged ones)          4  memory gate refused (RAM or swap)
#   5  systemd-run missing or cannot create a user scope (never runs the command uncapped)
#   6  environment error (flock missing, directory not writable or not yours, /proc/meminfo unreadable)
#
# Test knobs (tests/unit/test_emu_slot.sh only; unset in real use): EMU_SLOT_DIR (lock directory),
# EMU_SLOT_PROC (directory scanned for unmanaged emulators, default /proc; <dir>/<pid>/comm and /cgroup),
# EMU_SLOT_MEMINFO (a file in /proc/meminfo format), EMU_SLOT_RESERVE_MB (default 1536), EMU_SLOT_MIN_SWAP_MB
# (default 1024), EMU_SLOT_SYSTEMD_RUN (command used instead of systemd-run; the cgroup headroom reading is
# then skipped), EMU_SLOT_UNIT_PREFIX (default copland-emu-slot; the scope unit is <prefix><K>.scope),
# EMU_SLOT_SYSTEMCTL (command used instead of systemctl for the scope state; with EMU_SLOT_SYSTEMD_RUN set
# and this unset the scope state is not asked at all), EMU_SLOT_CGROOT (default /sys/fs/cgroup),
# EMU_SLOT_CGPROC (where the comm of a scope's processes is read, default /proc), EMU_SLOT_XVFB_GRACE
# (seconds a scope must have held only Xvfb before it is stopped, default 20).

set -u

PROG=emu_slot.sh
PROC=${EMU_SLOT_PROC:-/proc}
MEMINFO=${EMU_SLOT_MEMINFO:-/proc/meminfo}
RESERVE=${EMU_SLOT_RESERVE_MB:-1536}
MINSWAP=${EMU_SLOT_MIN_SWAP_MB:-1024}
SYSTEMD_RUN=${EMU_SLOT_SYSTEMD_RUN:-systemd-run}
UNIT_PREFIX=${EMU_SLOT_UNIT_PREFIX:-copland-emu-slot}
SYSTEMCTL=${EMU_SLOT_SYSTEMCTL:-}
[ -n "$SYSTEMCTL" ] || [ -n "${EMU_SLOT_SYSTEMD_RUN:-}" ] || SYSTEMCTL=systemctl
CGROOT=${EMU_SLOT_CGROOT:-/sys/fs/cgroup}
CGPROC=${EMU_SLOT_CGPROC:-/proc}
XVFB_GRACE=${EMU_SLOT_XVFB_GRACE:-20}
DISPLAY_BASE=50

SLOTS=8
WAIT=0
CAP=2048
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
is_uint "$XVFB_GRACE" || die 2 "EMU_SLOT_XVFB_GRACE must be a number"
is_uint "$RESERVE" && is_uint "$MINSWAP" || die 2 "EMU_SLOT_RESERVE_MB / EMU_SLOT_MIN_SWAP_MB must be numbers"
if [ "$STATUS" -eq 0 ] && [ $# -eq 0 ]; then
    usage
    exit 2
fi

command -v flock >/dev/null 2>&1 || die 6 "flock (util-linux) not found"

# Slot directory: see the header. The ownership check comes after mkdir so that a directory somebody else
# prepared is caught whether it existed before or appeared in between.
if [ -n "${EMU_SLOT_DIR:-}" ]; then
    DIR=$EMU_SLOT_DIR
    mkdir -p "$DIR" 2>/dev/null || die 6 "cannot create $DIR"
else
    if [ -n "${XDG_RUNTIME_DIR:-}" ] && [ -d "$XDG_RUNTIME_DIR" ] && [ -w "$XDG_RUNTIME_DIR" ]; then
        DIR=$XDG_RUNTIME_DIR/copland-emu-slots
    else
        DIR=${TMPDIR:-/tmp}/copland-emu-slots-$(id -u)
    fi
    (umask 077 && mkdir -p "$DIR") 2>/dev/null || die 6 "cannot create $DIR"
    if [ -L "$DIR" ] || [ ! -d "$DIR" ] || [ ! -O "$DIR" ]; then
        die 6 "$DIR is not a directory owned by you; refusing to use it"
    fi
    chmod 700 "$DIR" 2>/dev/null
fi
: >>"$DIR/gate.lock" 2>/dev/null || die 6 "cannot write to $DIR"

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

# State of the scope units (see the header), one systemctl call for all of them. Sets three lists of slot
# numbers, each " 1 4 " style: U_TAKEN (unit name not usable yet), U_LIVE (may still have processes),
# U_ACTIVE (state exactly "active") and U_FAILED. All empty when systemctl cannot be asked.
U_TAKEN=' '
U_LIVE=' '
U_FAILED=' '
U_ACTIVE=' '
scan_units() {
    U_TAKEN=' '
    U_LIVE=' '
    U_FAILED=' '
    U_ACTIVE=' '
    [ -n "$SYSTEMCTL" ] || return 0
    units=
    for n in $(all_slot_numbers); do units="$units $UNIT_PREFIX$n.scope"; done
    # $units is split on purpose. Output: one block of Key=Value lines per unit, blocks separated by a blank line.
    # shellcheck disable=SC2086
    lists=$("$SYSTEMCTL" --user show -p Id -p LoadState -p ActiveState $units 2>/dev/null | awk -v pre="$UNIT_PREFIX" '
        function end_block(    n) {
            if (index(id, pre) == 1) {
                n = substr(id, length(pre) + 1)
                sub(/\.scope$/, "", n)
                if (active == "failed") { taken = taken n " "; failed = failed n " " }
                else if (active != "" && active != "inactive") {
                    taken = taken n " "; live = live n " "
                    if (active == "active") act = act n " "
                }
                else if (load != "" && load != "not-found") taken = taken n " "
            }
            id = load = active = ""
        }
        /^Id=/ { id = substr($0, 4) }
        /^LoadState=/ { load = substr($0, 11) }
        /^ActiveState=/ { active = substr($0, 13) }
        /^$/ { end_block() }
        END { end_block(); printf "%s|%s|%s|%s", taken, live, act, failed }')
    [ -n "$lists" ] || return 0
    U_TAKEN=" ${lists%%|*}"
    lists=${lists#*|}
    U_LIVE=" ${lists%%|*}"
    lists=${lists#*|}
    U_ACTIVE=" ${lists%%|*}"
    U_FAILED=" ${lists#*|}"
}

# Processes of slot $1's scope (see the header). Sets SC_LIST ("123:Xvfb 124:python3", "?" for an unreadable
# name), SC_INV (InvocationID) and SC_XVFB_ONLY (1 when there is at least one process and all are Xvfb).
scope_procs() {
    SC_LIST=
    SC_INV=
    SC_XVFB_ONLY=0
    info=$("$SYSTEMCTL" --user show -p ControlGroup -p InvocationID "$UNIT_PREFIX$1.scope" 2>/dev/null)
    SC_INV=$(printf '%s\n' "$info" | sed -n 's/^InvocationID=//p')
    cg=$(printf '%s\n' "$info" | sed -n 's/^ControlGroup=//p')
    case $cg in */"$UNIT_PREFIX$1.scope") ;; *) return 0 ;; esac
    [ -d "$CGROOT$cg" ] || return 0
    only=1
    for p in $(find "$CGROOT$cg" -name cgroup.procs -exec cat {} + 2>/dev/null); do
        name=
        { IFS= read -r name || [ -n "$name" ]; } 2>/dev/null <"$CGPROC/$p/comm" || name='?'
        [ "$name" = Xvfb ] || only=0
        SC_LIST="${SC_LIST:+$SC_LIST }$p:$(printf '%s' "$name" | tr ' ' '_')"
    done
    [ -z "$SC_LIST" ] || SC_XVFB_ONLY=$only
}

# Stop slot $1's scope if only Xvfb has been in it for XVFB_GRACE seconds. The caller holds the gate lock and
# slot $1's lock. Returns 0 when a stop was issued.
reap_scope() {
    idle=$DIR/slot$1.idle
    scope_procs "$1"
    if [ "$SC_XVFB_ONLY" -ne 1 ]; then
        [ ! -e "$idle" ] || : >"$idle"
        return 1
    fi
    was_inv=
    was=
    { read -r was_inv was; } 2>/dev/null <"$idle"
    now=$(date +%s)
    if [ "$was_inv" != "${SC_INV:-none}" ] || ! is_uint "$was"; then
        echo "${SC_INV:-none} $now" >"$idle"
        was=$now
    fi
    [ $((now - was)) -ge "$XVFB_GRACE" ] || return 1
    # --no-block: the gate lock is held; the name stays ENDING until systemd has finished
    "$SYSTEMCTL" --user --no-block stop "$UNIT_PREFIX$1.scope" >/dev/null 2>&1 || return 1
    echo "$PROG: stopped $UNIT_PREFIX$1.scope: its run had ended and only Xvfb was left for $((now - was)) s ($SC_LIST)" >&2
    : >"$idle"
    return 0
}

reap_idle_scopes() { # every active scope whose slot lock is free, under that lock; rescans after a stop
    stopped=0
    for r in $(all_slot_numbers); do
        in_list "$r" "$U_ACTIVE" || continue
        if (flock -n 9 && reap_scope "$r") 9>>"$(slot_file "$r")"; then stopped=1; fi
    done
    [ "$stopped" -eq 0 ] || scan_units
}

in_list() { # in_list K LIST
    case $2 in *" $1 "*) return 0 ;; esac
    return 1
}

# True when slot $1's unit name can be given to systemd-run. A failed unit of this slot is cleared first.
# Uses the result of scan_units.
scope_gone() {
    if in_list "$1" "$U_FAILED"; then
        "$SYSTEMCTL" --user reset-failed "$UNIT_PREFIX$1.scope" >/dev/null 2>&1
        scan_units
    fi
    ! in_list "$1" "$U_TAKEN"
}

# Unmanaged emulators (see the header). Sets UNM_COUNT, UNM_PIDS ("123 456") and UNM_LIST ("123:dingusppc ...").
# One pass over the numeric entries of $PROC, two reads each at most; a process that vanishes mid-scan is skipped.
UNM_COUNT=0
UNM_PIDS=
UNM_LIST=
scan_unmanaged() {
    UNM_COUNT=0
    UNM_PIDS=
    UNM_LIST=
    for d in "$PROC"/[0-9]*; do
        p=${d##*/}
        is_uint "$p" || continue
        name=
        { IFS= read -r name || [ -n "$name" ]; } 2>/dev/null <"$d/comm" || continue
        case $name in dingusppc | qemu-system-*) ;; *) continue ;; esac
        managed=0
        if ! { while IFS= read -r line || [ -n "$line" ]; do
            case $line in *"$UNIT_PREFIX"*) managed=1 ;; esac
            line=
        done; } 2>/dev/null <"$d/cgroup"; then
            # cgroup unreadable: skip if the process is gone (comm unreadable too), else count it
            { IFS= read -r name || [ -n "$name" ]; } 2>/dev/null <"$d/comm" || continue
        fi
        [ "$managed" -eq 0 ] || continue
        UNM_COUNT=$((UNM_COUNT + 1))
        UNM_PIDS="${UNM_PIDS:+$UNM_PIDS }$p"
        UNM_LIST="${UNM_LIST:+$UNM_LIST }$p:$name"
    done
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
    scan_units
    for k in $(all_slot_numbers); do
        if slot_is_free "$k" && in_list "$k" "$U_TAKEN"; then
            scope_procs "$k"
            printf 'slot %s  %s  ENDING  scope %s still loaded; processes: %s\n' "$k" ":$((DISPLAY_BASE + k))" \
                "$UNIT_PREFIX$k.scope" "${SC_LIST:-none seen}"
        elif slot_is_free "$k"; then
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
    scan_unmanaged
    if [ "$UNM_COUNT" -eq 0 ]; then
        echo "unmanaged emulators (outside any slot): none"
    else
        echo "unmanaged emulators (outside any slot; each counts against --slots $SLOTS):"
        for e in $UNM_LIST; do
            epid=${e%%:*}
            ename=${e#*:}
            et=$(ps -o etime= -p "$epid" 2>/dev/null | tr -d ' ')
            printf 'pid %s  %s  running %s\n' "$epid" "$ename" "${et:-?}"
        done
    fi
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
    scanned=0
    # a free lock is what makes the scope states worth asking; waiters with all slots held stay cheap
    for k in $(all_slot_numbers); do
        if slot_is_free "$k"; then scan_units; reap_idle_scopes; scanned=1; break; fi
    done
    k=1
    while [ "$k" -le "$SLOTS" ]; do
        exec 9>>"$(slot_file "$k")"
        if flock -n 9; then
            # a lock can be freed between the look above and here
            [ "$scanned" -eq 1 ] || { scan_units; scanned=1; }
            if scope_gone "$k"; then SLOT=$k; break; fi
        fi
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
    scan_unmanaged
    headroom=0
    held=1
    for j in $(all_slot_numbers); do
        [ "$j" = "$SLOT" ] && continue
        slot_is_free "$j" && ! in_list "$j" "$U_LIVE" && continue
        held=$((held + 1))
        hcap=$(slot_field cap_mb "$j")
        is_uint "$hcap" || hcap=$CAP
        used=$(slot_used_mb "$j")
        h=$hcap
        if is_uint "$used"; then h=$((hcap - used)); fi
        [ "$h" -lt 0 ] && h=0
        headroom=$((headroom + h))
    done
    if [ $((held + UNM_COUNT)) -gt "$SLOTS" ]; then
        MSG="no free slot: $((held - 1)) slot(s) held + $UNM_COUNT unmanaged emulator(s) (PID $UNM_PIDS) + this one > --slots $SLOTS"
        exec 9>&- 8>&-
        SLOT=
        return 3
    fi
    headroom=$((headroom + UNM_COUNT * CAP))
    need=$((CAP + RESERVE + headroom))
    if [ "$avail" -lt "$need" ]; then
        MSG="memory gate: $avail MB available < $need MB needed (cap $CAP + reserve $RESERVE + $headroom MB still growable by running emulators, $UNM_COUNT unmanaged counted at a full cap each)"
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
