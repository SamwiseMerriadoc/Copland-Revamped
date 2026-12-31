#!/bin/sh
# check_nolog.sh -- owner decision 2026-12-25: no connection log.  The product keeps NO connection log:
# no file that records addresses, names or connections, no queue of connection notices, no run marker file, no call that hands such records out.
# Checks the SHIPPED sources (source/copland/net/{stack,otmod,...} and source/copland/system/tcpip_*); test programs and tests are not shipped.
# 1. none of the forbidden names (the log file, the old half, the marker file, the log calls and record types) appears in shipped sources;
# 2. the holder program (tcpip_holder.c) and the logic header call no File Manager write/create/delete: it only READS its settings file;
# 3. the debugger sinks (otmod_os_ot.c os_log + ASSERT, net_configurator.c log_line, tcpip_holder.c emit) are compiled only with OTMOD_DEBUG_LINES (test builds).
# Run from the repository root (or give the root as $1).
root=${1:-.}
cd "$root" || exit 1
fail=0
ship="source/copland/net source/copland/system/tcpip_settings.h source/copland/system/tcpip_holder_logic.h"
test_only="netup.c netquit.c netdlpic.c netports.c netpriv.c netloop.c netdlpi.c netnames.c netcoldread.c netecho.c netptest.c"
files=$(find $ship -type f \( -name '*.c' -o -name '*.h' -o -name '*.json' -o -name '*.mk' \) 2>/dev/null | grep -v '/build/')
for t in $test_only; do files=$(echo "$files" | grep -v "/$t\$"); done
bad=$(echo "$files" | xargs grep -nE 'Connection Log|Holder Active|CONNLOG|ConnLog|connlog|ns_cl_note|NS_CL_|ns_connrec|tc_log_line|TcLogRec|log_append|log_rotate|run_marker' 2>/dev/null)
if [ -n "$bad" ]; then echo "FAIL  a shipped source still has the connection log / marker file:"; echo "$bad" | head -20; fail=1; fi
# 2. the holder program (tcpip_holder.c) and the logic header call no File Manager write/create/delete; the ONLY file it writes is the 32-byte seed file, and only the include holder_seedfile.h does it
#    (round 35f): exactly one FSpCreate and one FSWrite there, both on "Network Seed", and no delete, rename, resource-file or parameter-block write call anywhere.
bad=$(grep -nE '\b(FSWrite|FSpCreate|SetEOF|FSpDelete|FSpRename|PBWriteSync|PBCreateSync|PBDeleteSync|FSpCreateResFile)\b' source/copland/net/otmod/tcpip_holder.c source/copland/system/tcpip_holder_logic.h 2>/dev/null | grep -v '^source/copland/net/otmod/tcpip_holder.c:[0-9]*: \*')
if [ -n "$bad" ]; then echo "FAIL  the holder writes or creates a file outside holder_seedfile.h: $bad"; fail=1; fi
sf=source/copland/net/otmod/holder_seedfile.h
bad=$(grep -nE '\b(FSpDelete|FSpRename|PBWriteSync|PBCreateSync|PBDeleteSync|FSpCreateResFile|PBHDelete|PBDeleteAsync)\b' $sf | grep -v '^[0-9]*: \*')
if [ -n "$bad" ]; then echo "FAIL  holder_seedfile.h deletes or renames: $bad"; fail=1; fi
[ "$(grep -E '^[^*]*\bFSpCreate\(' $sf | grep -vc '^extern')" = 1 ] && [ "$(grep -E '^[^*]*\bFSWrite\(' $sf | grep -vc '^extern')" = 1 ] && grep -q '"\\x0C" "Network Seed"' $sf || { echo "FAIL  holder_seedfile.h does not write exactly one file called Network Seed"; fail=1; }
for f in source/copland/net/otmod/otmod_os_ot.c source/copland/net/otmod/net_configurator.c source/copland/net/otmod/tcpip_holder.c; do
    grep -q 'OTMOD_DEBUG_LINES' "$f" || { echo "FAIL  $f has no OTMOD_DEBUG_LINES guard on its debugger output"; fail=1; }
done
if [ $fail -eq 0 ]; then # round 32d: the shipped Shut Down Helper prints nothing: no dprintf import, and its debugger lines exist only under OTMOD_DEBUG_LINES
if grep -q '"dprintf"' "$root/config/pef/shutdown_helper.json"; then echo "FAIL  config/pef/shutdown_helper.json imports dprintf (the shipped helper must print nothing)"; exit 1; fi
if awk '/#ifdef OTMOD_DEBUG_LINES/{d++} /#endif/{if(d)d--} /dprintf\(/{ if(!d) bad=1 } END{exit bad?0:1}' "$root/source/copland/system/shutdown_helper.c"; then echo "FAIL  shutdown_helper.c calls dprintf outside OTMOD_DEBUG_LINES"; exit 1; fi
echo "PASS  no connection log, no marker file, debugger output only in test builds (OTMOD_DEBUG_LINES)"; fi
exit $fail
