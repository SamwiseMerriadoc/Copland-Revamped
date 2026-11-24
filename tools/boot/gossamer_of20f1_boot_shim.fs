\ Gossamer (Beige Power Mac G3 / pmg3dt) Open Firmware 2.0f1 Boot Shim
\ Replaces OF 1.0.5 (pm7500) ofpt_4177.txt for Beta B2-S bring-up.

\ 1. Patch OF 2.0f1 MESH do-cmd so DATA_IN (1 of) dispatches to DMA DataOut/DataIn
4BFD5205 FF836294 code!

\ 2. Open scsi/sd@0 and export bootIH expected by Apple_MacOSPrep (Partition 2)
" scsi/sd@0" open-dev constant bootIH

\ 3. Ensure screen alias points to Gossamer ATI Rage GT (/pci/ATY,mach64_3DU)
" devalias screen /pci/ATY,mach64_3DU" eval

\ 4. Shadow /cpus/PowerPC,750 (mmu) and /memory `claim` with separated
\    virtual (0x10000000) and physical (0x02000000) bump allocators for align != 0.
dev /cpus/PowerPC,750
10000000 value mmu-bump
: claim
  dup if
    drop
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
    drop
    dup mem-bump swap 0 [ ' claim ] literal execute
    swap mem-bump + to mem-bump
  else
    [ ' claim ] literal execute
  then
;
device-end

\ 5. Boot Copland Apple_MacOSPrep Partition 2
boot scsi/sd@0:2
