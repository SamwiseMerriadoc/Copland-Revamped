| cst15_fault_helper.s -- "CST Fault Helper" (APPL/CSTF), CST-15 (revised 2026-12-01) sub-probe (ii).
|
| Installed in Startup Items next to CST Runner, so the Finder launches it at startup and is its launcher,
| exactly as for BusErrProbe and any application a user opens. (A Finder 'odoc' Apple event sent by CST
| Runner was tried first: the D11E4 Finder replies errn 0 but does not launch the application.)
| The helper initializes the Toolbox and idles in _WaitNextEvent (30 ticks), checking once per wake-up
| for the file "Copland HD:Mac OS Folder:Startup Items:CST Go", which CST Runner creates at CST-15.
| It then performs ONE unhandled 68K bus error with the system's own vector 0x8 in place, as an ordinary
| 7.5.5 program with a bad pointer would. Native 7.5.5 ends the program and the Finder says it "has
| unexpectedly quit, because an error of type 1 occurred". _ExitToShell is reached only if the access
| does not fault.
        .text
        .globl  _start
_start:
        pea     -4(a5)
        .short  0xA86E                  | _InitGraf(@thePort)
        .short  0xA8FE                  | _InitFonts
        .short  0xA912                  | _InitWindows
        .short  0xA930                  | _InitMenus
        .short  0xA9CC                  | _TEInit
        clr.l   -(sp)
        .short  0xA97B                  | _InitDialogs(nil)
        .short  0xA850                  | _InitCursor
        lea     -96(sp),sp
        movea.l sp,a3                   | a3: EventRecord (16 bytes), then File Manager PB (80 bytes)
idle:   clr.w   -(sp)                   | WaitNextEvent result
        clr.w   -(sp)                   | eventMask = 0 (null events only)
        move.l  a3,-(sp)                | &event
        moveq   #30,d0
        move.l  d0,-(sp)                | sleep = 30 ticks
        clr.l   -(sp)                   | mouseRgn = nil
        .short  0xA860                  | _WaitNextEvent
        addq.l  #2,sp
        lea     16(a3),a0               | PB
        movea.l a0,a1
        moveq   #19,d0
1:      clr.l   (a1)+                   | clear 80 bytes
        dbra    d0,1b
        lea     goname(pc),a1
        move.l  a1,18(a0)               | ioNamePtr (full path); ioVRefNum 0, ioFDirIndex 0
        .short  0xA00C                  | _GetFileInfo
        tst.w   d0
        bne.s   idle                    | not there yet
        movea.l #0xFC000000,a0
        move.l  (a0),d0                 | <-- unhandled bus error
        .short  0xA9F4                  | _ExitToShell
goname: .byte   45
        .ascii  "Copland HD:Mac OS Folder:Startup Items:CST Go"
        .even
