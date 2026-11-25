\ Gossamer (Beige Power Mac G3 / pmg3dt) Open Firmware 2.0f1 Boot Shim
\ Replaces OF 1.0.5 (pm7500) ofpt_4177.txt for Beta B2-S bring-up.

\ 1. Patch OF 2.0f1 MESH do-cmd so DATA_IN (1 of) dispatches to DMA DataOut/DataIn
4BFD5205 FF836294 code!

\ 2. Open scsi/sd@0 and export bootIH expected by Apple_MacOSPrep (Partition 2)
" scsi/sd@0" open-dev constant bootIH

\ 3. Open Gossamer ATI Rage GT (/pci/ATY,mach64_3DU) to initialize frame-buffer-adr (0x82000000)
\    and expose /AAPL,boot-display proxy node so Mac OS Loader's FindBestDisplay() resolves
\    gScreenIH directly via CIfinddevice("/AAPL,boot-display") without hitting Apple's 1996
\    3-level OF tree-walk bug on /cpus@0/PowerPC,750@0/l2-cache@0,0 (resolves Failure F-08).
" /pci/ATY,mach64_3DU" open-dev constant screenIH
" devalias screen /pci/ATY,mach64_3DU" eval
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
finish-device
device-end

\ 4. Shadow /cpus/PowerPC,750 (mmu) and /memory `claim` with separated
\    virtual (0x10000000) and physical (0x02000000) bump allocators for align != 0.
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
2000000 value mem-bump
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

\ 5. Boot Copland Apple_MacOSPrep Partition 2
boot scsi/sd@0:2
