\ SPDX-License-Identifier: GPL-2.0-or-later
\ gossamer_selfstart.fs -- the boot command Power Patcher stores on a beige Power Macintosh G3
\ (Open Firmware 2.0f1), so that the Copland disk starts by itself.  Our own text.  It is built
\ into the program (tools/power-patcher/Makefile); the lines that begin with a backslash and a
\ space are comments and are not stored.  It has to fit Open Firmware's settings memory.
0 to my-self
: +i encode-int encode+ ;
: zc " compatible" delete-property ;
: zs encode-string " compatible" property ;
: zn device-name ;
: zt device-type ;
: za " AAPL,address" delete-property ;
: zr " reg" active-package get-package-property drop drop ;
: ze encode-int ;
: zy property ;
0 value zp
dev /pci/mac-io
" gc" zn
zc
" gc" zs
za
new-device
" 53c94" zn
" disabled" zt
10000 ze 100 +i 8000 +i 200 +i " reg" zy
0C ze 0 +i " AAPL,interrupts" zy
finish-device
new-device
" mace" zn
" network" zt
11000 ze 1000 +i 8200 +i 100 +i 8300 +i 100 +i
" reg" zy
0E ze 2 +i 3 +i " AAPL,interrupts" zy
finish-device
dev /pci/gc/davbus/sound
zc
" device_type" delete-property
dev /pci/gc/davbus
" awacs" zn
" sound" zt
dev /pci
" bandit" zn
zc
" bandit" zs
zr to zp
device-end
" /bandit/gc/mesh" find-package drop F9C + dup @ 20 - swap code!
dev /bandit/ATY,mach64_3DU
" ATY,mach64" zs
za
0 ze " AAPL,boot-display" zy
82000000 ze " AAPL,frame-buffer-address" zy
device-end
" /bandit/gc/mesh/sd@0" open-dev constant bootIH
" /bandit/ATY,mach64_3DU" open-dev constant screenIH
" devalias screen /bandit/ATY,mach64_3DU" eval
: q 2dup screenIH ihandle>phandle get-package-property drop 2swap zy ;
dev /
new-device
" AAPL,boot-display" zn
" display" zt
" width" q
" height" q
" linebytes" q
8 ze " depth" zy
frame-buffer-adr ze " address" zy
: open true ;
: close ;
: set-colors " set-colors" screenIH $call-method ;
finish-device
device-end
load /bandit/gc/mesh/sd@0:2
F2000000 zp !
0D000000 zp 4 + !
dev /cpus/PowerPC,750
10000000 value zm
: claim
dup if
1- dup zm + swap invert and to zm
dup zm swap 0 [ ' claim ] literal execute
swap zm + to zm
else
[ ' claim ] literal execute
then
;
device-end
dev /memory
zr 4 + l@ 1 rshift
dup 2000000 > if drop 2000000 then
value zb
: claim
dup if
1- dup zb + swap invert and to zb
dup zb swap 0 [ ' claim ] literal execute
swap zb + to zb
else
[ ' claim ] literal execute
then
;
device-end
go
