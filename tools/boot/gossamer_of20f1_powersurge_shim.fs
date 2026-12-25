\ Gossamer (Beige Power Mac G3 / pmg3dt) Open Firmware 2.0f1 PowerSurge Compatibility Shim
\ Clears Failure F-10 (DFM- "IO System startup failure" on AAPL,Gossamer/grackle/heathrow)
\ by exposing a PowerSurge (AAPL,7200 / box=4) Open Firmware device tree to Copland D11E4's
\ PSMotherboard family and setting pre-open-dev ATI boot-display properties for F-19.
\ Requires PSMotherboard --patch-f21 so /platinum is treated as optional (matching sixty6),
\ preventing FBufPlatinumPlugin from claiming MainScreen at unmapped 0xF1800000 on Beige G3.

\ Helper word to append a 32-bit integer to an encoded property buffer
: +i encode-int encode+ ;
0 value pci-reg

\ 1. Root "compatible". D11E4's PSMotherboard compares only the first string of the root "compatible" with
\    AAPL,9500/8500/7500/7300/7200 (box 1/2/3/4/4); "AAPL,7200" (box 4) skips chaos & the 2nd bandit.
\    Images built with b2s_golden_patcher --gossamer since 2026-12-08 (G3 identity option B) patch
\    PSMotherboard to accept the board's own "AAPL,Gossamer" as box 4, so the root keeps its native
\    "compatible". The harness (copland_stress_env.py) leaves out the LEGACY-ROOT-7200 block for those
\    images; older images (B2-S, B2 tester) need the block and get it, as do scripts that send this file whole.
\    No synthetic /platinum node is exposed (pmg3dt has no Platinum hardware; F-21 skips it).
\ BEGIN LEGACY-ROOT-7200
dev /
" compatible" delete-property
" AAPL,7200" encode-string " compatible" property
\ END LEGACY-ROOT-7200

\ 2. Rename /pci/mac-io (Heathrow @ 0xF3000000) to "gc", delete pre-existing AAPL,address
\    so PSMotherboard::updateDeviceTree RegCreateProperty("AAPL,address") succeeds, and
\    add stub PowerSurge children (53c94, mace, awacs) with AAPL,interrupts.
dev /pci/mac-io
" gc" device-name
" compatible" delete-property
" gc" encode-string " compatible" property
" AAPL,address" delete-property
new-device
  " 53c94" device-name
  " disabled" device-type
  10000 encode-int 100 +i 8000 +i 200 +i " reg" property
  0C encode-int 0 +i " AAPL,interrupts" property
finish-device
new-device
  " mace" device-name
  " network" device-type
  11000 encode-int 1000 +i 8200 +i 100 +i 8300 +i 100 +i
  " reg" property
  0E encode-int 2 +i 3 +i " AAPL,interrupts" property
finish-device
\ Neutralize native /pci/gc/davbus/sound (compatible="awacs", lacks reg/AAPL,address, F-14)
\ and rename /pci/gc/davbus (which already carries reg 14000/8800/8900 + AAPL,interrupts) to awacs.
dev /pci/gc/davbus/sound
" compatible" delete-property
" device_type" delete-property
dev /pci/gc/davbus
" awacs" device-name
" sound" device-type

\ 3. Rename /pci (Grackle) to "bandit" and save RAM pointer to its reg property so it can
\    be shrunk from 0x80000000/0x7F000000 (2 GB) to 0xF2000000/0x02000000 (32 MB, covering
\    Heathrow at 0xF3000000 = bandit_phys + 0x01000000) after load.
dev /pci
" bandit" device-name
" compatible" delete-property
" bandit" encode-string " compatible" property
" reg" active-package get-package-property drop drop to pci-reg
device-end

\ 4. Patch OF 2.0f1 MESH do-cmd, add ATY,mach64 compatibility + AAPL,boot-display and
\    AAPL,frame-buffer-address on /bandit/ATY,mach64_3DU before open-dev (F-19 fix),
\    open bootIH & screenIH, and expose /AAPL,boot-display (F-08 fix).
4BFD5205 FF836294 code!
dev /bandit/ATY,mach64_3DU
" ATY,mach64" encode-string " compatible" property
" AAPL,address" delete-property
0 encode-int " AAPL,boot-display" property
82000000 encode-int " AAPL,frame-buffer-address" property
device-end
" /bandit/gc/mesh/sd@0" open-dev constant bootIH
" /bandit/ATY,mach64_3DU" open-dev constant screenIH
" devalias screen /bandit/ATY,mach64_3DU" eval
\    The firmware's ATI driver sets the mode of the attached monitor when it opens and publishes it on
\    its own node. The boot display takes its "width", "height" and "linebytes" from there; the
\    640 x 480 values below stay only if the node has no such property.
: aty-prop 2dup screenIH ihandle>phandle get-package-property if 2drop else 2swap property then ;
dev /
new-device
  " AAPL,boot-display" device-name
  " display" device-type
  280 encode-int " width" property
  1E0 encode-int " height" property
  280 encode-int " linebytes" property
  8 encode-int " depth" property
  frame-buffer-adr encode-int " address" property
  : open true ;
  : close ;
  : set-colors " set-colors" screenIH $call-method ;
  " width" aty-prop
  " height" aty-prop
  " linebytes" aty-prop
finish-device
device-end

\ 5. Load Copland Apple_MacOSPrep Partition 2 with vanilla OF claim, then set /bandit
\    reg in-place to 0xF2000000 0x0D000000 (208 MB: 0xF2000000..0xFEFFFFFF) so NuKernel
\    maps both Heathrow (0xF3000000) and Grackle PCI Config (0xFEC00000/0xFEE00000, F-13B).
load /bandit/gc/mesh/sd@0:2
F2000000 pci-reg !
0D000000 pci-reg 4 + !

\ 6. Install aligned /cpus/PowerPC,750 (mmu) and /memory claim shadows (F-09 fix) and go.
dev /cpus/PowerPC,750
10000000 value mmu-bump
: claim
  dup if
    1- dup mmu-bump + swap invert and to mmu-bump
    dup mmu-bump swap 0 [ ' claim ] literal execute
    swap mmu-bump + to mmu-bump
  else
    [ ' claim ] literal execute
  then
;
device-end

dev /memory
" reg" active-package get-package-property drop drop 4 + l@ 1 rshift
dup 2000000 > if drop 2000000 then
value mem-bump
: claim
  dup if
    1- dup mem-bump + swap invert and to mem-bump
    dup mem-bump swap 0 [ ' claim ] literal execute
    swap mem-bump + to mem-bump
  else
    [ ' claim ] literal execute
  then
;
device-end

go
