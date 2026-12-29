#!/bin/sh
# Assembles synchronization_waiter_leave.S at code offset 0x2520 and prints the words and the stub offsets (scratch helper, not part of the build).
set -e
T=${1:-/tmp}
powerpc64-linux-gnu-as -a32 -mppc -mbig -o $T/syn.o "$(dirname "$0")/synchronization_waiter_leave.S"
powerpc64-linux-gnu-ld -m elf32ppc -Ttext=0x2520 --defsym W_TIMEOUT=0xA14 --defsym D_SKIP=0x9B0 --defsym D_CALL=0x970 --defsym R_CHAIN_RET=0xF98 --defsym W_WAIT_RET=0x9E8 --defsym ENTER_CS=0x420 --defsym EXIT_CS=0x588 --defsym SETEV=0x23D0 --defsym DIS_SW=0x2358 --defsym DIS_CO=0x23A0 --defsym EN_SW=0x2388 --defsym EN_CO=0x23B8 --defsym W_GATE=0x91C --defsym W_TAIL=0xA6C --defsym W_RET=0xAB0 --defsym R_INIT_RET=0xE78 --defsym R_GATE_TAKE=0xEBC --defsym R_GATE_WAIT=0xED0 --defsym R_WAIT_RET=0xF2C --defsym R_TAIL=0xF58 --defsym R_DEC_RET=0xF8C --defsym R_RET=0xF98 -e _start -o $T/syn.elf $T/syn.o
powerpc64-linux-gnu-objcopy -O binary -j .text $T/syn.elf $T/syn.bin
powerpc64-linux-gnu-nm $T/syn.elf | grep -E " t | T " | sort
python3 -I -c "
import struct,sys
d=open('$T/syn.bin','rb').read()
n=len(d)//4
print('words',n,'bytes',len(d))
"
