#!/bin/sh
# check_holder_tvect.sh [ROOT] -- the holder's 'quit' handler is called by the OS through a routine descriptor, so it must be a TRANSITION VECTOR. In "code_pointers" mode elf2pef stores a function
# pointer in data as the PLAIN code address; the mixed-mode manager then takes the FIRST CODE WORD as the entry address: net40, round 32e: 'Unhandled task exception at 0x60490000, task TCPh'
# (0x60490000 = ori r9,r2,0 = the first instruction of quit_handler after elf2pef's rewrite). The manifest must therefore name it in "tvect_pointers". (The binary check over the built PEF is
# a local checker: scratch, not committed.)
set -eu
root=${1:-.}
j=$root/source/copland/net/otmod/tcpip_holder.json
if grep -q '"code_pointers"[[:space:]]*:[[:space:]]*true' "$j" && grep -q 'NewRoutineDescriptor' "$j"; then
    if ! tr -d '\n' < "$j" | grep -q '"tvect_pointers"[[:space:]]*:[[:space:]]*\[[^]]*"quit_handler"'; then
        echo "FAIL  tcpip_holder.json: code_pointers is on and the program hands quit_handler to the OS, but quit_handler is not in tvect_pointers"; exit 1
    fi
fi
# the reader task of the better random data is given to CreateTask: its entry must be a transition vector as well (round 35)
if grep -q 'CreateTask' "$j" && grep -q 'gEntTaskEntry' "$root/source/copland/net/otmod/tcpip_holder.c"; then
    if ! tr -d '\n' < "$j" | grep -q '"tvect_pointers"[[:space:]]*:[[:space:]]*\[[^]]*"entropy_task"'; then
        echo "FAIL  tcpip_holder.json: entropy_task is given to CreateTask but is not in tvect_pointers"; exit 1
    fi
fi
echo "PASS  tcpip_holder.json: quit_handler and entropy_task are transition vectors (tvect_pointers)"
