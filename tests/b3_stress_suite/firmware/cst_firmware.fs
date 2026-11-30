\ cst_firmware.fs -- Copland Stress Suite (CST) firmware layer, IEEE 1275 Forth.
\ Beta B3 "Piedmont". Runs at the Open Firmware "0 >" prompt BEFORE Copland boots
\ (OF 1.0.5 on pm7500, OF 2.0f1 on pmg3dt), over the ttya serial console.
\
\ Protocol: the host runner first defines  <expected-RAM-bytes> value cst-ram
\ then sends this file line by line, then invokes  cst01  and  cst02 .
\ Every marker line is printed after a  cr  and starts with "[CST] ", so it can
\ never be confused with the line editor's echo of this source.
\ Rules for editing: keep lines short (< 72 chars) and never start a source
\ line with a quote word; definitions only, no top-level side effects.

decimal

\ ---------------------------------------------------------------- output
\ NOTE: never use "0 u.r" -- on OF 1.0.5 (pm7500) "0 0 u.r" hangs the firmware
\ (VERIFIED 2026-11-30); u. prints the number plus one trailing space.
: cst.   ( u -- )   base @ >r decimal u. r> base ! ;
: cst.x  ( u -- )   base @ >r hex u. r> base ! ;
: cst[   ( -- )     cr ." [CST] " ;
: cst-result ( ok? -- )  if ." PASS" else ." FAIL" then ;

\ ---------------------------------------------------------------- CST-01
\ Firmware RAM integrity and allocator churn / exhaustion.
\ NOTE: OF 1.0.5 alloc-mem THROWS -13 (not "returns 0") for requests of
\ 128 KiB or more and when the heap is exhausted (VERIFIED 2026-11-30), so
\ every allocation goes through catch and uses 64 KiB blocks.
\ 1) 256 alloc/free cycles of 64 KiB: each must succeed and return the
\    same block (no leak, no drift).
\ 2) Exhaust the firmware heap in 64 KiB blocks (cap 64), test every block
\    with five patterns (0, all-ones, A5.., 5A.., address-in-address).
\ 3) Free everything and exhaust again: the heap must yield the same
\    number of blocks (full recovery, no fragmentation).
0 value c1-buf      0 value c1-errs     0 value c1-first
0 value c1-drift    0 value c1-fail     0 value c1-n1
0 value c1-n2
65536 constant c1-len
create c1-tab 64 cells allot

: c1-alloc ( -- addr true | false )
  c1-len ['] alloc-mem catch if drop false else true then ;

: c1-churn ( -- )
  0 to c1-drift  0 to c1-fail  0 to c1-first
  256 0 do
    c1-alloc if
      c1-first 0= if dup to c1-first then
      dup c1-first <> if c1-drift 1+ to c1-drift then
      c1-len free-mem
    else c1-fail 1+ to c1-fail then
  loop ;

: c1-grab ( -- n )
  0 begin dup 64 < while
    c1-alloc 0= if exit then
    over cells c1-tab + ! 1+
  repeat ;
: c1-release ( n -- )
  begin dup while 1- dup cells c1-tab + @ c1-len free-mem repeat drop ;

: c1-fill ( pat -- )
  c1-buf c1-len bounds do dup i l! 4 +loop drop ;
: c1-check ( pat -- )
  c1-buf c1-len bounds do
    dup i l@ <> if c1-errs 1+ to c1-errs then
  4 +loop drop ;
: c1-addr-fill  ( -- )  c1-buf c1-len bounds do i i l! 4 +loop ;
: c1-addr-check ( -- )
  c1-buf c1-len bounds do
    i i l@ <> if c1-errs 1+ to c1-errs then
  4 +loop ;
: c1-pat ( pat -- )  dup c1-fill c1-check ;
: c1-block ( addr -- )
  to c1-buf  0 c1-pat  -1 c1-pat
  1515870810 dup invert c1-pat c1-pat
  c1-addr-fill c1-addr-check ;

: cst01 ( -- )
  cst[ ." CST-01 BEGIN Firmware RAM integrity and allocator churn"
  get-msecs
  c1-churn
  cst[ ."   alloc churn: 256 x 64KiB fail=" c1-fail cst.
  ."  drift=" c1-drift cst.  ."  block=0x" c1-first cst.x
  0 to c1-errs
  c1-grab to c1-n1
  c1-n1 0 ?do i cells c1-tab + @ c1-block loop
  c1-n1 c1-release
  c1-grab to c1-n2  c1-n2 c1-release
  cst[ ."   heap exhaustion: blocks=" c1-n1 cst.
  ."  (x64KiB) refill=" c1-n2 cst.
  ."  pattern-mismatches=" c1-errs cst.
  get-msecs swap -
  cst[ ." CST-01 RESULT "
  c1-errs 0= c1-fail 0= and c1-drift 0= and
  c1-n1 0> and c1-n1 c1-n2 = and cst-result
  ."  ms=" cst. ;

\ ---------------------------------------------------------------- CST-02
\ Device-tree integrity sweep: walk every node (child/peer), count nodes and
\ properties, repeat the walk 16 times and require identical totals; require a
\ device_type "cpu" node, /memory, /chosen, /options, /openprom, /aliases, and
\ that /memory "reg" sizes sum to the RAM the host booted.
0 value c2-nodes    0 value c2-props    0 value c2-bad
0 value c2-n0       0 value c2-p0       0 value c2-ram
0 value c2-cpus

\ NOTE: OF 1.0.5 next-property never returns false: after the last property
\ it returns a zero-length name (flag true) and then wraps to the first one
\ (VERIFIED 2026-11-30). A zero-length name ends the list; loops are capped.
: c2-nprops ( ph -- n )
  >r 0 0 0 begin
    r@ next-property if dup 0<> else 0 0 false then
    3 pick 256 < and
  while rot 1+ -rot repeat 2drop r> drop ;

\ Old World OF 1.0.5 puts the CPU at the root (/PowerPC,60x), New World
\ firmware under /cpus, so CPUs are found by device_type instead of path.
: c2-cpu? ( ph -- flag )
  " device_type" rot get-package-property if false exit then
  \ accept exactly "cpu" or "cpu"+NUL (not "cpus")
  dup 4 = if over 3 + c@ if 2drop false exit then 1- then
  3 <> if drop false exit then
  dup c@ 99 = over 1+ c@ 112 = and swap 2+ c@ 117 = and ;

: c2-walk ( ph -- )
  begin dup 0<> c2-nodes 2048 < and while
    c2-nodes 1+ to c2-nodes
    dup c2-cpu? if c2-cpus 1+ to c2-cpus then
    dup c2-nprops c2-props + to c2-props
    dup child recurse
    peer
  repeat drop ;

: c2-sweep ( -- nodes props )
  0 to c2-nodes  0 to c2-props  0 to c2-cpus
  " /" find-package if c2-walk then
  c2-nodes c2-props ;

: c2-need ( str len -- )
  2dup find-package if drop 2drop exit then
  cst[ ."   missing node " type  c2-bad 1+ to c2-bad ;

: c2-memsum ( -- bytes )
  0 " reg" " /memory" find-package if
    get-package-property if exit then
    ( sum addr len ) begin dup 8 >= while
      decode-int drop decode-int >r rot r> + -rot
    repeat 2drop
  else 2drop then ;

: cst02 ( -- )
  cst[ ." CST-02 BEGIN Device tree integrity sweep"
  get-msecs
  0 to c2-bad
  c2-sweep to c2-p0 to c2-n0
  15 0 do
    c2-sweep c2-p0 <> swap c2-n0 <> or if c2-bad 1+ to c2-bad then
  loop
  cst[ ."   sweep x16: nodes=" c2-n0 cst. ."  props=" c2-p0 cst.
  ."  unstable=" c2-bad cst.
  " /memory" c2-need  " /chosen" c2-need
  " /options" c2-need  " /openprom" c2-need  " /aliases" c2-need
  c2-memsum to c2-ram
  cst[ ."   cpu nodes=" c2-cpus cst.
  c2-cpus 0= if c2-bad 1+ to c2-bad then
  cst[ ."   /memory reg total=0x" c2-ram cst.x
  ."  expected=0x" cst-ram cst.x
  c2-ram cst-ram <> if c2-bad 1+ to c2-bad then
  c2-n0 8 < if c2-bad 1+ to c2-bad then
  get-msecs swap -
  cst[ ." CST-02 RESULT " c2-bad 0= cst-result ."  ms=" cst. ;

\ Leave the firmware in its default base: later boot words (e.g. the Gossamer shim) are hex.
hex
