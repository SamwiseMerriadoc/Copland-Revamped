| LaunchProbe.s -- Beta B3 dissection probe for comparison defects D2 (ClarisWorks "locked or disk full"),
| D3 (HyperCard UnloadScrap FSWriteFail) and D6 (Lemmings "missing resources").  (Copland Reconstruction
| Project, B3 "Piedmont", plan B3-NATIVE-CMP-01.)
|
| An ordinary 68K APPL (CODE 0 / CODE 1, A5 world), installed next to the program under test. It records what
| a classic application sees at launch, writes it to a window and to "LaunchProbe Log" in the default
| directory, and quits after 10 s (or a click):
|
|   L1  SysVersion; GetCurrentProcess + GetProcessInformation: processMode, type, signature, size
|   L2  _GetVol / _HGetVol: default volume, working directory, directory ID
|   L3  low memory: CurApRefNum, CurDirStore, SFSaveDisk, CurApName
|   L4  PBGetFCBInfo on CurApRefNum: FCB flags (write permission), volume, parent directory
|   L5  PBHGetVInfo on the default volume: attributes (lock bits), block counts, signature, FSID
|   L6  PBHGetVolParms: vMAttrib
|   L7  PBGetCatInfo on the application file (default directory): attributes, Finder flags, parent ID
|   L8  _OpenRF / _Open of the application file with fsRdWrPerm (what a program that personalizes itself does)
|   L9  create / open / write / close / delete "LP Temp" in the default directory
|   L10 for each sibling name: data-fork open + EOF; OpenResFile + ResErr + Count1Types + first 8 types
|   L12 own resource file: FSWrite at EOF (EOF restored); AddResource+UpdateResFile (undone); attrs
|   L13 _Pack7 selectors 0-4 with fixed inputs: NumToString, StringToNum, PStr2Dec, Dec2Str (float, fixed),
|       CStr2Dec (FBB-1: on D11E4 selectors 2-4 were missing)
|   L14 SndSoundManagerVersion; MACEVersion (skipped on SysVersion >= 0x0800: FBB-2 would be fatal)
|   L11 ZeroScrap / PutScrap('TEXT') / UnloadScrap results (last: on Copland it may assert)
|
| Build: tests/b3_native_reference/launchprobe/build.sh   (GNU as for m68k + tools/mac68k/mk68kapp.c)

        .equ    logbuf,   -8192         | 6000-byte text buffer (A5-relative; BELOW_A5 = 8192)
        .equ    loglen,   -2048         | word
        .equ    wptr,     -2044         | long
        .equ    pb,       -2040         | 128-byte parameter block (to -1912)
        .equ    buf,      -1904         | 64-byte buffer
        .equ    nbuf,     -1832         | 64-byte Pascal name buffer
        .equ    savedRes, -1764         | word
        .equ    drefn,    -1762         | word
        .equ    ttype,    -1756         | long
        .equ    psn,      -1748         | 8-byte ProcessSerialNumber
        .equ    pinfo,    -1740         | 60-byte ProcessInfoRec (to -1680)
        .equ    dec68,    -1672         | 26-byte SANE decimal (68K layout, SIGDIGLEN 20)
        .equ    p7idx,    -1644         | word: PStr2Dec / CStr2Dec index
        .equ    p7vp,     -1642         | byte: validPrefix
        .equ    p7str,    -1640         | 256-byte string buffer (to -1384)
        .equ    p7form,   -1380         | 4-byte decform passed by address to Dec2Str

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
        clr.w   loglen(a5)

        clr.l   -(sp)                   | NewWindow result
        clr.l   -(sp)                   | wStorage = nil
        pea     wrect(pc)
        pea     wtitle(pc)
        move.b  #1,-(sp)                | visible
        clr.w   -(sp)                   | procID = documentProc
        moveq   #-1,d0
        move.l  d0,-(sp)                | behind = (WindowPtr)-1
        clr.b   -(sp)                   | goAwayFlag = false
        clr.l   -(sp)                   | refCon
        .short  0xA913                  | _NewWindow
        movea.l (sp)+,a0
        move.l  a0,wptr(a5)
        move.l  a0,-(sp)
        .short  0xA873                  | _SetPort
        move.w  #4,-(sp)
        .short  0xA887                  | _TextFont(monaco)
        move.w  #9,-(sp)
        .short  0xA88A                  | _TextSize(9)

| ---- L1 ------------------------------------------------------------------------------------------------
        lea     s_head(pc),a0
        bsr     appstr
        lea     s_sys(pc),a0
        bsr     appstr
        movea.w #0x15A,a1               | SysVersion
        move.w  (a1),d0
        bsr     apphex4
        clr.w   -(sp)
        pea     psn(a5)
        move.w  #0x37,-(sp)
        .short  0xA88F                  | _OSDispatch: GetCurrentProcess
        move.w  (sp)+,d5
        lea     pinfo(a5),a1
        moveq   #14,d0
1:      clr.l   (a1)+
        dbra    d0,1b
        lea     pinfo(a5),a1
        moveq   #60,d0
        move.l  d0,(a1)                 | processInfoLength
        clr.w   -(sp)
        pea     psn(a5)
        pea     pinfo(a5)
        move.w  #0x3A,-(sp)
        .short  0xA88F                  | _OSDispatch: GetProcessInformation
        move.w  (sp)+,d6
        lea     pinfo(a5),a3
        lea     s_pi(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        moveq   #47,d1                  | '/'
        bsr     appch
        move.w  d6,d0
        bsr     apphex4
        lea     s_mode(pc),a0
        bsr     appstr
        move.l  24(a3),d0
        bsr     apphex
        lea     s_type(pc),a0
        bsr     appstr
        move.l  16(a3),d0
        bsr     app4cc
        move.l  20(a3),d0
        bsr     app4cc
        lea     s_psize(pc),a0
        bsr     appstr
        move.l  32(a3),d0
        bsr     apphex
        bsr     appcr

| ---- L2 ------------------------------------------------------------------------------------------------
        bsr     clrpb
        .short  0xA014                  | _GetVol
        move.w  d0,d5
        lea     pb(a5),a3
        move.w  22(a3),d6
        lea     s_getvol(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_vref(pc),a0
        bsr     appstr
        move.w  d6,d0
        bsr     apphex4
        bsr     clrpb
        .short  0xA214                  | _HGetVol
        move.w  d0,d5
        lea     pb(a5),a3
        lea     s_hgetvol(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_vref(pc),a0
        bsr     appstr
        move.w  22(a3),d0
        bsr     apphex4
        lea     s_wdvref(pc),a0
        bsr     appstr
        move.w  32(a3),d0
        bsr     apphex4
        lea     s_dirid(pc),a0
        bsr     appstr
        move.l  48(a3),d0
        bsr     apphex
        bsr     appcr

| ---- L3 ------------------------------------------------------------------------------------------------
        lea     s_curap(pc),a0
        bsr     appstr
        movea.w #0x900,a1               | CurApRefNum
        move.w  (a1),d0
        bsr     apphex4
        lea     s_curdir(pc),a0
        bsr     appstr
        movea.w #0x398,a1               | CurDirStore
        move.l  (a1),d0
        bsr     apphex
        lea     s_sfsave(pc),a0
        bsr     appstr
        movea.w #0x214,a1               | SFSaveDisk
        move.w  (a1),d0
        bsr     apphex4
        lea     s_apname(pc),a0
        bsr     appstr
        movea.w #0x910,a0               | CurApName
        bsr     apppstr
        bsr     appcr

| ---- L4 ------------------------------------------------------------------------------------------------
        bsr     clrpb
        lea     buf(a5),a1
        move.l  a1,18(a0)               | ioNamePtr (returned name)
        movea.w #0x900,a1
        move.w  (a1),24(a0)             | ioRefNum = CurApRefNum
        moveq   #8,d0                   | PBGetFCBInfo
        .short  0xA260
        move.w  d0,d5
        lea     pb(a5),a3
        lea     s_fcb(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_flags(pc),a0
        bsr     appstr
        move.w  36(a3),d0
        bsr     apphex4
        lea     s_vref(pc),a0
        bsr     appstr
        move.w  52(a3),d0
        bsr     apphex4
        lea     s_parid(pc),a0
        bsr     appstr
        move.l  58(a3),d0
        bsr     apphex
        lea     s_flnum(pc),a0
        bsr     appstr
        move.l  32(a3),d0
        bsr     apphex
        lea     s_name(pc),a0
        bsr     appstr
        lea     buf(a5),a0
        bsr     apppstr
        bsr     appcr

| ---- L5 ------------------------------------------------------------------------------------------------
        bsr     clrpb
        .short  0xA207                  | _HGetVInfo (ioVolIndex 0, ioVRefNum 0 = default volume)
        move.w  d0,d5
        lea     pb(a5),a3
        lea     s_vinfo(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_atrb(pc),a0
        bsr     appstr
        move.w  38(a3),d0
        bsr     apphex4
        lea     s_nmal(pc),a0
        bsr     appstr
        move.w  46(a3),d0
        bsr     apphex4
        lea     s_alsiz(pc),a0
        bsr     appstr
        move.l  48(a3),d0
        bsr     apphex
        lea     s_frblk(pc),a0
        bsr     appstr
        move.w  62(a3),d0
        bsr     apphex4
        lea     s_sig(pc),a0
        bsr     appstr
        move.w  64(a3),d0
        bsr     apphex4
        lea     s_fsid(pc),a0
        bsr     appstr
        move.w  70(a3),d0
        bsr     apphex4
        lea     s_vref(pc),a0
        bsr     appstr
        move.w  22(a3),d0
        bsr     apphex4
        bsr     appcr

| ---- L6 ------------------------------------------------------------------------------------------------
        bsr     clrpb
        lea     buf(a5),a1
        clr.l   (a1)
        clr.l   4(a1)
        move.l  a1,32(a0)               | ioBuffer
        move.l  #32,36(a0)              | ioReqCount
        moveq   #0x30,d0                | PBHGetVolParms
        .short  0xA260
        move.w  d0,d5
        lea     buf(a5),a3
        lea     s_vparms(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_ver(pc),a0
        bsr     appstr
        move.w  (a3),d0
        bsr     apphex4
        lea     s_vmattr(pc),a0
        bsr     appstr
        move.l  2(a3),d0
        bsr     apphex
        bsr     appcr

| ---- L7 ------------------------------------------------------------------------------------------------
        movea.w #0x910,a1               | copy CurApName (Str31) to nbuf
        lea     nbuf(a5),a2
        moveq   #31,d1
1:      move.b  (a1)+,(a2)+
        dbra    d1,1b
        bsr     clrpb
        lea     nbuf(a5),a1
        move.l  a1,18(a0)
        moveq   #9,d0                   | PBGetCatInfo (ioFDirIndex 0, ioDirID 0 = default directory)
        .short  0xA260
        move.w  d0,d5
        lea     pb(a5),a3
        lea     s_appcat(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_attr(pc),a0
        bsr     appstr
        moveq   #0,d0
        move.b  30(a3),d0
        bsr     apphex2
        lea     s_fdfl(pc),a0
        bsr     appstr
        move.w  40(a3),d0
        bsr     apphex4
        lea     s_type(pc),a0
        bsr     appstr
        move.l  32(a3),d0
        bsr     app4cc
        move.l  36(a3),d0
        bsr     app4cc
        lea     s_parid(pc),a0
        bsr     appstr
        move.l  100(a3),d0
        bsr     apphex
        lea     s_rlen(pc),a0
        bsr     appstr
        move.l  64(a3),d0
        bsr     apphex
        bsr     appcr

| ---- L8 ------------------------------------------------------------------------------------------------
        lea     s_openrf(pc),a4
        move.w  #0xA00A,d4              | _OpenRF
        bsr     openself
        lea     s_opendf(pc),a4
        move.w  #0xA000,d4              | _Open
        bsr     openself

| ---- L9 ------------------------------------------------------------------------------------------------
        bsr     clrpb
        lea     tname(pc),a1
        move.l  a1,18(a0)
        .short  0xA008                  | _Create
        move.w  d0,d5
        bsr     clrpb
        lea     tname(pc),a1
        move.l  a1,18(a0)
        move.b  #3,27(a0)
        .short  0xA000                  | _Open (fsRdWrPerm)
        move.w  d0,d6
        move.w  #0xFFFF,d7
        tst.w   d6
        bne.s   2f
        move.w  24(a0),drefn(a5)
        bsr     clrpb
        move.w  drefn(a5),24(a0)
        lea     s_head(pc),a1
        move.l  a1,32(a0)
        moveq   #16,d0
        move.l  d0,36(a0)
        move.w  #1,44(a0)
        .short  0xA003                  | _Write
        move.w  d0,d7
        bsr     clrpb
        move.w  drefn(a5),24(a0)
        .short  0xA001                  | _Close
2:      bsr     clrpb
        lea     tname(pc),a1
        move.l  a1,18(a0)
        .short  0xA009                  | _Delete
        move.w  d0,d4
        lea     s_temp(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_open(pc),a0
        bsr     appstr
        move.w  d6,d0
        bsr     apphex4
        lea     s_write(pc),a0
        bsr     appstr
        move.w  d7,d0
        bsr     apphex4
        lea     s_delete(pc),a0
        bsr     appstr
        move.w  d4,d0
        bsr     apphex4
        bsr     appcr

| ---- L10 -----------------------------------------------------------------------------------------------
        lea     names(pc),a4
nloop:  tst.b   (a4)
        beq     ndone
        bsr     onefile
        moveq   #0,d0
        move.b  (a4),d0
        lea     1(a4,d0.w),a4           | next Pascal string
        bra.s   nloop
ndone:

| ---- L12: write to the application's own resource file (CurApRefNum) ------------------------------------
        movea.w #0x900,a1
        move.w  (a1),d6                 | d6 = CurApRefNum
        bsr     clrpb
        move.w  d6,24(a0)
        .short  0xA011                  | _GetEOF
        move.w  d0,d5
        move.l  28(a0),d7               | d7 = EOF
        bsr     clrpb
        move.w  d6,24(a0)
        lea     s_scrap(pc),a1
        move.l  a1,32(a0)
        moveq   #4,d0
        move.l  d0,36(a0)
        move.w  #2,44(a0)               | fsFromLEOF, offset 0: append 4 bytes
        .short  0xA003                  | _Write
        move.w  d0,d4
        tst.w   d4
        bne.s   1f
        bsr     clrpb
        move.w  d6,24(a0)
        move.l  d7,28(a0)
        .short  0xA012                  | _SetEOF: restore the original length
1:      lea     s_l12(pc),a0
        bsr     appstr
        move.w  d6,d0
        bsr     apphex4
        lea     s_geteof(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_eof(pc),a0
        bsr     appstr
        move.l  d7,d0
        bsr     apphex
        lea     s_write(pc),a0
        bsr     appstr
        move.w  d4,d0
        bsr     apphex4
        clr.w   -(sp)
        .short  0xA994                  | _CurResFile
        move.w  (sp)+,savedRes(a5)
        moveq   #4,d0
        .short  0xA122                  | _NewHandle(4)
        move.l  a0,d3
        move.w  d6,-(sp)
        .short  0xA998                  | _UseResFile(CurApRefNum)
        move.l  d3,-(sp)
        move.l  #0x4C507262,-(sp)       | 'LPrb'
        move.w  #128,-(sp)
        pea     s_empty(pc)
        .short  0xA9AB                  | _AddResource
        clr.w   -(sp)
        .short  0xA9AF                  | _ResError
        move.w  (sp)+,d5
        move.w  d6,-(sp)
        .short  0xA999                  | _UpdateResFile
        clr.w   -(sp)
        .short  0xA9AF
        move.w  (sp)+,d7
        move.l  d3,-(sp)
        .short  0xA9AD                  | _RmveResource (undo)
        move.w  d6,-(sp)
        .short  0xA999                  | _UpdateResFile (the file shrinks again)
        clr.w   -(sp)
        .short  0xA9AF                  | _ResError
        move.w  (sp)+,d3                | d3.w = ResErr of the shrinking update
        clr.w   -(sp)
        move.w  d6,-(sp)
        .short  0xA9F6                  | _GetResFileAttrs
        move.w  (sp)+,d4
        move.w  savedRes(a5),-(sp)
        .short  0xA998                  | _UseResFile (restore)
        lea     s_addres(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_updres(pc),a0
        bsr     appstr
        move.w  d7,d0
        bsr     apphex4
        lea     s_rfattr(pc),a0
        bsr     appstr
        move.w  d4,d0
        bsr     apphex4
        lea     s_shrink(pc),a0
        bsr     appstr
        move.w  d3,d0
        bsr     apphex4
        bsr     appcr

| ---- L13: _Pack7 (FBB-1) -------------------------------------------------------------------------------
        bsr     drawlog                 | save what we have, in case a _Pack7 selector is fatal
        bsr     writelog
        lea     s_p7a(pc),a0            | selector 0: NumToString(-12345)
        bsr     appstr
        move.l  #-12345,d0
        lea     p7str(a5),a0
        move.w  #0,-(sp)
        .short  0xA9EE
        lea     p7str(a5),a0
        bsr     apppstr
        lea     s_p7b(pc),a0            | selector 1: StringToNum("6789")
        bsr     appstr
        lea     p7num(pc),a0
        move.w  #1,-(sp)
        .short  0xA9EE
        bsr     apphex
        bsr     appcr
        lea     s_p7c(pc),a0            | selector 2: PStr2Dec("  3.14159xyz", index 1)
        bsr     appstr
        lea     p7pi(pc),a1
        bsr     p7pstr2dec
        lea     s_p7d(pc),a0            | selector 3: Dec2Str(FLOATDECIMAL, 10 digits, d)
        bsr     appstr
        move.l  #0x0000000A,d1
        bsr     p7dec2str
        lea     s_p7e(pc),a0            | selector 3: Dec2Str(FIXEDDECIMAL, 2 digits, d)
        bsr     appstr
        move.l  #0x01000002,d1
        bsr     p7dec2str
        lea     s_p7f(pc),a0            | selector 2: 25 significant digits (20-digit record)
        bsr     appstr
        lea     p7long(pc),a1
        bsr     p7pstr2dec
        lea     s_p7g(pc),a0            | selector 4: CStr2Dec("-2.5e3", index 0)
        bsr     appstr
        clr.w   p7idx(a5)
        clr.b   p7vp(a5)
        pea     p7cs(pc)
        pea     p7idx(a5)
        pea     dec68(a5)
        pea     p7vp(a5)
        move.w  #4,-(sp)
        .short  0xA9EE
        bsr     p7show
        lea     s_p7h(pc),a0            | selector 3 on 25e2 (from CStr2Dec): float 10, fixed 2
        bsr     appstr
        move.l  #0x0000000A,d1
        bsr     p7dec2str
        lea     s_p7i(pc),a0
        bsr     appstr
        move.l  #0x01000002,d1
        bsr     p7dec2str
        lea     s_p7j(pc),a0            | selector 2: 20 and 21 significant digits, "0.1"
        bsr     appstr
        lea     p7d20(pc),a1
        bsr     p7pstr2dec
        lea     s_p7k(pc),a0
        bsr     appstr
        lea     p7d21(pc),a1
        bsr     p7pstr2dec
        lea     s_p7l(pc),a0
        bsr     appstr
        lea     p7tenth(pc),a1
        bsr     p7pstr2dec
        lea     s_p7m(pc),a0            | selector 3 on 0.1: fixed 3
        bsr     appstr
        move.l  #0x01000003,d1
        bsr     p7dec2str
        bsr     drawlog
        bsr     writelog
| ---- L14: Sound Manager versions (FBB-2): SndSoundManagerVersion; MACEVersion only below System 8 --------
        lea     s_smv(pc),a0
        bsr     appstr
        clr.l   -(sp)
        move.l  #0x000C0008,d0          | SndSoundManagerVersion
        .short  0xA800                  | _SoundDispatch
        move.l  (sp)+,d0
        bsr     apphex
        lea     s_mace(pc),a0
        bsr     appstr
        movea.w #0x15A,a1
        cmpi.w  #0x0800,(a1)            | below System 8: always call it
        bcs.s   3f
        move.w  #0xA800,d0              | Copland: only if the FBB-2 stub is installed (first word cmpi.l 0C80)
        .short  0xA746                  | _GetToolBoxTrapAddress -> a0
        cmpi.w  #0x0C80,(a0)
        bne.s   1f
3:      clr.l   -(sp)
        moveq   #0x10,d0                | MACEVersion
        .short  0xA800
        move.l  (sp)+,d0
        bsr     apphex
        bra.s   2f
1:      lea     s_skip(pc),a0
        bsr     appstr
2:      bsr     appcr
        bsr     drawlog
        bsr     writelog

| ---- L11 -----------------------------------------------------------------------------------------------
        bsr     drawlog                 | save what we have, in case the scrap calls fault
        bsr     writelog
        clr.l   -(sp)
        .short  0xA9FC                  | _ZeroScrap
        move.l  (sp)+,d5
        clr.l   -(sp)
        moveq   #12,d0
        move.l  d0,-(sp)                | length
        move.l  #0x54455854,-(sp)       | 'TEXT'
        pea     s_scrap(pc)
        .short  0xA9FE                  | _PutScrap
        move.l  (sp)+,d6
        clr.l   -(sp)
        .short  0xA9FA                  | _UnloadScrap
        move.l  (sp)+,d7
        lea     s_scr(pc),a0
        bsr     appstr
        move.l  d5,d0
        bsr     apphex
        lea     s_put(pc),a0
        bsr     appstr
        move.l  d6,d0
        bsr     apphex
        lea     s_unload(pc),a0
        bsr     appstr
        move.l  d7,d0
        bsr     apphex
        bsr     appcr

        lea     s_end(pc),a0
        bsr     appstr
        bsr     appcr
        bsr     drawlog
        bsr     writelog
        move.l  #600,d3
        bsr     waitclick
        .short  0xA9F4                  | _ExitToShell

| ---- L8 helper: open the application file (nbuf) with fsRdWrPerm using trap word d4; label a4 ----------
openself:
        bsr     clrpb
        lea     nbuf(a5),a1
        move.l  a1,18(a0)
        move.b  #3,27(a0)               | fsRdWrPerm
        cmpi.w  #0xA00A,d4
        bne.s   5f
        .short  0xA00A                  | _OpenRF
        bra.s   6f
5:      .short  0xA000                  | _Open
6:      move.w  d0,d5
        move.w  24(a0),d6
        movea.l a4,a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_ref(pc),a0
        bsr     appstr
        move.w  d6,d0
        bsr     apphex4
        tst.w   d5
        bne.s   1f
        movea.w #0x900,a1
        cmp.w   (a1),d6
        beq.s   1f
        bsr     clrpb
        move.w  d6,24(a0)
        .short  0xA001                  | _Close (only a new path we opened)
1:      bsr     appcr
        rts

| ---- L10 helper: one sibling file, Pascal name at a4 ---------------------------------------------------
onefile:
        movem.l d3-d7/a2-a4,-(sp)
        lea     s_file(pc),a0
        bsr     appstr
        movea.l a4,a0
        bsr     apppstr
        bsr     clrpb
        move.l  a4,18(a0)
        move.b  #1,27(a0)               | fsRdPerm
        .short  0xA000                  | _Open (data fork)
        move.w  d0,d5
        moveq   #-1,d7
        tst.w   d5
        bne.s   1f
        move.w  24(a0),d6
        bsr     clrpb
        move.w  d6,24(a0)
        .short  0xA011                  | _GetEOF
        move.l  28(a0),d7
        bsr     clrpb
        move.w  d6,24(a0)
        .short  0xA001                  | _Close
1:      lea     s_data(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        lea     s_eof(pc),a0
        bsr     appstr
        move.l  d7,d0
        bsr     apphex
        clr.w   -(sp)
        .short  0xA994                  | _CurResFile
        move.w  (sp)+,savedRes(a5)
        clr.w   -(sp)
        move.l  a4,-(sp)
        .short  0xA997                  | _OpenResFile
        move.w  (sp)+,d6
        movea.w #0xA60,a1               | ResErr
        move.w  (a1),d5
        lea     s_rref(pc),a0
        bsr     appstr
        move.w  d6,d0
        bsr     apphex4
        lea     s_reserr(pc),a0
        bsr     appstr
        move.w  d5,d0
        bsr     apphex4
        cmpi.w  #-1,d6
        beq     9f
        clr.w   -(sp)
        .short  0xA81C                  | _Count1Types
        move.w  (sp)+,d7
        lea     s_types(pc),a0
        bsr     appstr
        move.w  d7,d0
        bsr     apphex4
        moveq   #1,d3
2:      cmp.w   d7,d3
        bgt.s   3f
        cmpi.w  #3,d3                   | (3 types: keep room in the 2 KB log for L13/L14)
        bgt.s   3f
        pea     ttype(a5)
        move.w  d3,-(sp)
        .short  0xA80F                  | _Get1IndType
        moveq   #32,d1
        bsr     appch
        move.l  ttype(a5),d0
        bsr     app4cc
        moveq   #58,d1                  | ':'
        bsr     appch
        clr.w   -(sp)
        move.l  ttype(a5),-(sp)
        .short  0xA80D                  | _Count1Resources
        move.w  (sp)+,d0
        bsr     apphex4
        addq.w  #1,d3
        bra.s   2b
3:      movea.w #0x900,a1
        cmp.w   (a1),d6                 | never close the application's own resource file
        beq.s   4f
        cmp.w   savedRes(a5),d6
        beq.s   4f
        move.w  d6,-(sp)
        .short  0xA99A                  | _CloseResFile
4:      move.w  savedRes(a5),-(sp)
        .short  0xA998                  | _UseResFile
9:      bsr     appcr
        movem.l (sp)+,d3-d7/a2-a4
        rts

| ---- L13 helpers ---------------------------------------------------------------------------------------
| PStr2Dec(a1 = Pascal string, index 1) into dec68, then log the result
p7pstr2dec:
        move.w  #1,p7idx(a5)
        clr.b   p7vp(a5)
        move.l  a1,-(sp)
        pea     p7idx(a5)
        pea     dec68(a5)
        pea     p7vp(a5)
        move.w  #2,-(sp)
        .short  0xA9EE
        bra.s   p7show
| Dec2Str(f = d1, dec68) into p7str, then log it
p7dec2str:
        move.l  d1,p7form(a5)           | decform record, passed by address like every SANE record parameter
        pea     p7form(a5)
        pea     dec68(a5)
        pea     p7str(a5)
        move.w  #3,-(sp)
        .short  0xA9EE
        lea     p7str(a5),a0
        bsr     apppstr
        bra     appcr
| log " ix=.... vp=.. sgn=.. exp=.... sig=<digits>" for dec68
p7show: lea     s_ix(pc),a0
        bsr     appstr
        move.w  p7idx(a5),d0
        bsr     apphex4
        lea     s_vp(pc),a0
        bsr     appstr
        moveq   #0,d0
        move.b  p7vp(a5),d0
        bsr     apphex2
        lea     s_sgn(pc),a0
        bsr     appstr
        moveq   #0,d0
        move.b  dec68(a5),d0
        bsr     apphex2
        lea     s_exp(pc),a0
        bsr     appstr
        move.w  dec68+2(a5),d0
        bsr     apphex4
        lea     s_dsig(pc),a0
        bsr     appstr
        lea     dec68+4(a5),a0
        bsr     apppstr
        bra     appcr

| ---- parameter block -----------------------------------------------------------------------------------
clrpb:  lea     pb(a5),a0
        moveq   #31,d0
1:      clr.l   (a0)+
        dbra    d0,1b
        lea     pb(a5),a0
        rts

| ---- text buffer --------------------------------------------------------------------------------------
appch:  movem.l d0/a0,-(sp)             | d1.b = character
        move.w  loglen(a5),d0
        cmpi.w  #6000,d0
        bge.s   1f
        lea     logbuf(a5),a0
        move.b  d1,0(a0,d0.w)
        addq.w  #1,loglen(a5)
1:      movem.l (sp)+,d0/a0
        rts
appstr: move.l  d1,-(sp)                | a0 = C string
1:      move.b  (a0)+,d1
        beq.s   2f
        bsr     appch
        bra.s   1b
2:      move.l  (sp)+,d1
        rts
apppstr:
        movem.l d1-d2/a0,-(sp)          | a0 = Pascal string
        moveq   #0,d2
        move.b  (a0)+,d2
        bra.s   2f
1:      move.b  (a0)+,d1
        bsr     appch
2:      dbra    d2,1b
        movem.l (sp)+,d1-d2/a0
        rts
app4cc: movem.l d0-d2,-(sp)             | d0 = OSType
        moveq   #3,d2
1:      rol.l   #8,d0
        move.b  d0,d1
        bsr     appch
        dbra    d2,1b
        movem.l (sp)+,d0-d2
        rts
appcr:  move.l  d1,-(sp)
        moveq   #13,d1
        bsr     appch
        move.l  (sp)+,d1
        rts
apphex: move.l  d2,-(sp)                | d0 = value, 8 digits
        moveq   #7,d2
        bra.s   hexn
apphex4:
        move.l  d2,-(sp)
        swap    d0                      | low word, 4 digits
        moveq   #3,d2
        bra.s   hexn
apphex2:
        move.l  d2,-(sp)
        ror.l   #8,d0                   | low byte, 2 digits
        moveq   #1,d2
hexn:   movem.l d1/a0,-(sp)
1:      rol.l   #4,d0
        moveq   #0xF,d1
        and.w   d0,d1
        lea     hexd(pc),a0
        move.b  0(a0,d1.w),d1
        bsr     appch
        dbra    d2,1b
        movem.l (sp)+,d1/a0
        move.l  (sp)+,d2
        rts

| ---- window output ----------------------------------------------------------------------------------
drawlog:
        movem.l d3-d7/a2,-(sp)
        movea.l wptr(a5),a0
        pea     16(a0)                  | portRect
        .short  0xA8A3                  | _EraseRect
        lea     logbuf(a5),a2
        moveq   #0,d5                   | index
        moveq   #0,d6                   | start of current line
        moveq   #12,d7                  | baseline
1:      cmp.w   loglen(a5),d5
        bge.s   3f
        cmpi.b  #13,0(a2,d5.w)
        bne.s   2f
        bsr.s   dline
        move.w  d5,d6
        addq.w  #1,d6
        addi.w  #11,d7
2:      addq.w  #1,d5
        bra.s   1b
3:      bsr.s   dline
        movem.l (sp)+,d3-d7/a2
        rts
dline:  move.w  #4,-(sp)                | MoveTo(4, d7); DrawText(logbuf, d6, d5-d6)
        move.w  d7,-(sp)
        .short  0xA893                  | _MoveTo
        pea     logbuf(a5)
        move.w  d6,-(sp)
        move.w  d5,d0
        sub.w   d6,d0
        move.w  d0,-(sp)
        .short  0xA885                  | _DrawText
        rts

| ---- log file ("LaunchProbe Log", TEXT/ttxt, default directory) ------------------------------------------
clrpbf: bsr     clrpb
        lea     fname(pc),a1
        move.l  a1,18(a0)               | ioNamePtr
        rts
writelog:
        movem.l d3/a2,-(sp)
        bsr     clrpbf
        .short  0xA008                  | _Create (dupFNErr is fine)
        bsr     clrpbf
        .short  0xA00C                  | _GetFileInfo
        tst.w   d0
        bne.s   1f
        lea     pb(a5),a0
        move.l  #0x54455854,32(a0)      | 'TEXT'
        move.l  #0x74747874,36(a0)      | 'ttxt'
        clr.w   28(a0)
        .short  0xA00D                  | _SetFileInfo
1:      bsr     clrpbf
        move.b  #3,27(a0)               | ioPermssn = fsRdWrPerm
        .short  0xA000                  | _Open
        tst.w   d0
        bne.s   9f
        move.w  24(a0),d3               | ioRefNum
        clr.l   28(a0)                  | ioMisc = 0 -> SetEOF(0)
        .short  0xA012                  | _SetEOF
        lea     pb(a5),a0
        move.w  d3,24(a0)
        lea     logbuf(a5),a1
        move.l  a1,32(a0)               | ioBuffer
        moveq   #0,d0
        move.w  loglen(a5),d0
        move.l  d0,36(a0)               | ioReqCount
        move.w  #1,44(a0)               | ioPosMode = fsFromStart
        clr.l   46(a0)
        .short  0xA003                  | _Write
        lea     pb(a5),a0
        move.w  d3,24(a0)
        .short  0xA001                  | _Close
        lea     pb(a5),a0
        clr.l   18(a0)
        clr.w   22(a0)
        .short  0xA013                  | _FlushVol
9:      movem.l (sp)+,d3/a2
        rts

| ---- wait for a mouse click or d3 ticks --------------------------------------------------------------
waitclick:
        clr.l   -(sp)
        .short  0xA975                  | _TickCount
        move.l  (sp)+,d4
        add.l   d3,d4
1:      .short  0xA9B4                  | _SystemTask
        clr.w   -(sp)
        .short  0xA974                  | _Button
        move.b  (sp)+,d0
        bne.s   2f
        clr.l   -(sp)
        .short  0xA975
        move.l  (sp)+,d0
        cmp.l   d4,d0
        blt.s   1b
2:      rts

| ---- constants ----------------------------------------------------------------------------------------
        .even
wrect:  .short  42, 6, 474, 634         | top, left, bottom, right
wtitle: .byte   11
        .ascii  "LaunchProbe"
fname:  .byte   15
        .ascii  "LaunchProbe Log"
tname:  .byte   7
        .ascii  "LP Temp"
names:  .byte   6
        .ascii  "Levels"
        .byte   5
        .ascii  "Music"
        .byte   8
        .ascii  "Graphics"
        .byte   8
        .ascii  "Lemmings"
        .byte   4
        .ascii  "Home"
        .byte   9
        .ascii  "HyperCard"
        .byte   11
        .ascii  "ClarisWorks"
        .byte   11
        .ascii  "MacDraw Pro"
        .byte   0
hexd:   .ascii  "0123456789ABCDEF"
s_head: .asciz  "LaunchProbe 1.8 - B3 D2/D3/D6/FBB-1/FBB-2"
s_sys:  .asciz  " SysVersion="
s_pi:   .asciz  " PSN/PI err="
s_mode: .asciz  " processMode="
s_psize: .asciz " size="
s_getvol: .asciz "L2 GetVol err="
s_hgetvol: .asciz " HGetVol err="
s_vref: .asciz  " vref="
s_wdvref: .asciz " wdVRef="
s_dirid: .asciz " dirID="
s_curap: .asciz "L3 CurApRefNum="
s_curdir: .asciz " CurDirStore="
s_sfsave: .asciz " SFSaveDisk="
s_apname: .asciz " CurApName="
s_fcb:  .asciz  "L4 FCB err="
s_flags: .asciz " flags="
s_parid: .asciz " parID="
s_flnum: .asciz " flNum="
s_name: .asciz  " name="
s_vinfo: .asciz "L5 VInfo err="
s_atrb: .asciz  " atrb="
s_nmal: .asciz  " nmAlBlks="
s_alsiz: .asciz " alBlkSiz="
s_frblk: .asciz " frBlk="
s_sig:  .asciz  " sig="
s_fsid: .asciz  " fsid="
s_vparms: .asciz "L6 VolParms err="
s_ver:  .asciz  " ver="
s_vmattr: .asciz " vMAttrib="
s_appcat: .asciz "L7 AppCat err="
s_attr: .asciz  " attrib="
s_fdfl: .asciz  " fdFlags="
s_type: .asciz  " type/creator="
s_rlen: .asciz  " rsrcLen="
s_openrf: .asciz "L8 OpenRF(app,rdwr) err="
s_opendf: .asciz "L8 Open(app data,rdwr) err="
s_ref:  .asciz  " ref="
s_temp: .asciz  "L9 Temp create="
s_open: .asciz  " open="
s_write: .asciz " write="
s_delete: .asciz " delete="
s_file: .asciz  "L10 "
s_data: .asciz  ": data err="
s_eof:  .asciz  " eof="
s_rref: .asciz  " res ref="
s_reserr: .asciz " ResErr="
s_types: .asciz " types="
s_l12:  .asciz  "L12 own rsrc ref="
s_geteof: .asciz " GetEOF err="
s_addres: .asciz " AddResource ResErr="
s_updres: .asciz " UpdateResFile ResErr="
s_rfattr: .asciz " attrs="
s_shrink: .asciz " shrink UpdateResFile ResErr="
s_empty: .byte  0
        .even
s_scr:  .asciz  "L11 ZeroScrap="
s_put:  .asciz  " PutScrap="
s_unload: .asciz " UnloadScrap="
s_scrap: .ascii "LaunchProbe!"
s_smv:  .asciz  "L14 SndSoundManagerVersion="
s_mace: .asciz  " MACEVersion="
s_skip: .asciz  "skipped (Copland without the FBB-2 stub)"
s_p7a:  .asciz  "L13 NumToString(-12345)="
s_p7b:  .asciz  " StringToNum(6789)="
s_p7c:  .asciz  "L13 PStr2Dec(  3.14159xyz)"
s_p7d:  .asciz  "L13 Dec2Str(float,10)="
s_p7e:  .asciz  "L13 Dec2Str(fixed,2)="
s_p7f:  .asciz  "L13 PStr2Dec(25 digits)"
s_p7g:  .asciz  "L13 CStr2Dec(-2.5e3)"
s_p7h:  .asciz  "L13 Dec2Str(25e2,float,10)="
s_p7i:  .asciz  "L13 Dec2Str(25e2,fixed,2)="
s_p7j:  .asciz  "L13 PStr2Dec(20 digits)"
s_p7k:  .asciz  "L13 PStr2Dec(21 digits)"
s_p7l:  .asciz  "L13 PStr2Dec(0.1)"
s_p7m:  .asciz  "L13 Dec2Str(0.1,fixed,3)="
s_ix:   .asciz  " ix="
s_vp:   .asciz  " vp="
s_sgn:  .asciz  " sgn="
s_exp:  .asciz  " exp="
s_dsig: .asciz  " sig="
p7cs:   .asciz  "-2.5e3"
        .even
p7num:  .byte   4
        .ascii  "6789"
p7pi:   .byte   12
        .ascii  "  3.14159xyz"
p7d20:  .byte   20
        .ascii  "98765432109876543210"
p7d21:  .byte   21
        .ascii  "123456789012345678909"
p7tenth: .byte  3
        .ascii  "0.1"
p7long: .byte   25
        .ascii  "1234567890123456789012345"
        .even
s_end:  .asciz  "END (window closes in 10 s or on click)"
        .even
