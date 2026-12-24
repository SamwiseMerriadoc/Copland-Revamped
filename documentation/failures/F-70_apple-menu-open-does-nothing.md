# Copland D11E4 Beta B4 "Appalachia" — All-Machine Failure F-70 Comprehensive Technical Report

**Document ID:** `COPLAND-B4-F70-REPORT`  
**Date:** 2026-12-24  
**Target Platform:** all current builds: Power Mac 7500 (`pm7500`), Beige G3 (`pmg3dt`) and Power Mac 7100/80 (`pm7100`) under DingusPPC. Seen on the 7500; the repair was run on all three.  
**Operating System:** Apple Mac OS Copland D11E4 (Beta B4 "Appalachia"), candidate disks built from batch 16 plus the three ops below: `pm7500` `fd136a70…`, Beige G3 `0b5ae23a…`, `pm7100` `6a9ba4d5…` (SHA-256 prefixes). The repaired files are the Finder and the Apple Event library (`AEDataModel`).  
**Status:** **FAILURE F-70 DISSECTED & CLEARED LIVE (`VERIFIED`)** — three independent faults, three ops; promoted 2026-12-24 05:17 (B4 batch 16).  

**Failure-series note:** number F-70 confirmed by the owner on 2026-12-23.

---

## 1. Executive Summary

- **Symptom (`VERIFIED`).** Choosing some items in the Apple menu does nothing: no window, no program, no alert. Seen with control panels, aliases of folders, a folder never opened before and documents. Programs (APPL) launched from the menu work.
- **Cause: three independent faults (`VERIFIED`).** (1) The Apple Event library's `('****','list')` coercion rejected an item that is not already a list (an alias, text, a number). (2) The Finder's `TDescriptor::Resolve` (turn an event's object into a Finder object) is an unfinished stub that returns a null token, so the Finder answers `odoc` with success and acts on nothing. (3) The menu's own code looks up a document's owning program itself and, when it finds none, returns without a word.
- **Fix (`VERIFIED` live).** Three goldenpatch ops: `aedatamodel_list_coercion`, `finder_resolve_alias_tokens`, `finder_apple_menu_doc_to_finder`. All 12 folder/control-panel runs and the 6 document runs of the verification matrix pass on all three machines.
- **Still UNKNOWN:** why the menu's owner lookup finds no owner when the Finder's own lookup finds SimpleText (section 2.6). Also open: errn 0 in the reply, `'obj '` specifiers, and 7.5.5 control panels as `cdev` files (section 5).

## 2. Diagnostic Investigation & Reverse Engineering Findings

### 2.1 Disproven and misleading leads

- **A 7.5.5 `cdev` as a test item (`DISPROVEN` as a test).** The first control-panel items were 7.5.5 `cdev` files. The menu sends them to the Finder as it does aliases, but Copland's Finder does not open that file type from an event at all, so these items failed for a reason that has nothing to do with F-70. The test items became Copland's own panels (type APPL) and aliases to them.
- **Async or guard suspects (`DISPROVEN`).** A timing race and a guard on the Apple event handler were suspected. The trace disks showed the event reaching `TCoreSuite::DoOpen` every time and failing inside it, in the same place on every run (`menu_*` logs below).
- **Missing `T!FAIL` lines (`DISPROVEN` as evidence).** The first traces showed no failure line. The cause was the tracer's own bug (an empty message prefix, so the harness filter dropped the line); fixed in the tracer, not in the Finder. Do not read the earlier absence as "no error".

### 2.2 Menu path (`VERIFIED`, code read and traced)

`TsmItem::Open` (Finder code+0x14C380) first resolves the item. An alias or a `cdev` goes to `FindFinder` and `LaunchWithDocuments(finder, item)`: an `aevt/odoc` event with an alias list, sent to the Finder. APPL, APPC and APPD items are launched directly; `dfil` runs as a desk accessory. Everything else (documents) goes through `FindApplication`, then `LaunchWithDocuments(owner, item)`.

### 2.3 Fault 1, list coercion (`VERIFIED`)

`AEDataModel`'s coercion to a list treated any data as an 8-byte descriptor and failed with -1700. A record gave an empty list; a `null` source gave -1739. The op (commit e9aee3b, batch 16 as 05b4312) makes a one-item list from any data, a one-item list from a record, and -1700 from `null`, as 7.5.5 does. Probe runs on all three machines passed (`X-X1` runs in section 4).

### 2.4 Fault 2, `Resolve` is a stub (`VERIFIED`)

`TDescriptor::Resolve(const TAETransaction&, short, TDescriptor*)` is at Finder code+0x10E38 and is 27 words long: it returns a null token. The caller `TokenObject` fails with -1728 on a null token, and `TCoreSuite::DoOpen` (0x11C728) catches the failure; `ProcessError` (0x11A780) discards it. The sender sees success. A trace on the entry of `DoOpen` and a hex print at the Fail routine showed the failure on every folder run. The `FFFFFF92` line seen in the document job belongs to the six start-up lines that are the same in every run, passing or failing, and is unrelated (`VERIFIED`).

The repair is an 88-word body in place of the stub. For each item of the list it coerces `'fss '` to `'alis'`, follows the alias with the Finder's own `FollowFinderAlias`, finds the Finder's object for the target with `TDesktop::FromName`, and adopts it as the token. Items of type `'obj '` are skipped and still give -1728 (section 5).

### 2.5 Fault 3, documents (`VERIFIED`)

For a document, `FindApplication` first checks the running processes for the creator, then asks the desktop database: `OpenDesktopDB` and `LookupApplication` on the file's own volume, then on all volumes. When all fail it returns 0 and `TsmItem::Open` returns without sending anything. The trace on `pm7500`, on a disk that already has the third op (`x1n_doctrace`, run `20261224_023153_X-MENU_copland_pm7500_slot1`) shows `T!0 tsmOpen`, `T!1 tsmFindApp`, `OpenDB` and `Lookup` three times, then `T!6 FindFinder` and `T!4 LaunchDocs` with the repaired branch. The Finder's double-click on the same file works (`DocHC` → `FindApp` → `TAppl::HandleCommand` → launch; runs `20261224_021618_X-MENU_copland_pm7500_slot2` and `_slot5`), so the item, SimpleText and the Finder's database are sound.

### 2.6 Why the menu's lookup finds no owner (`UNKNOWN`)

The lookup is `PBDTGetAPPLSync` with the creator on each volume. It returns an error on all three tries; the error code was not printed (the trace hooks function entries only, not returns). Not established: whether the database lacks the entry, the call fails for another reason, or the call is unfinished in the Toolbox. The Finder finds the owner through its own database code, so the data exist. Next step: a trace of the return value of `LookupApplication` and the error of `PBDTGetAPPLSync`.

### 2.7 errn 0 in the reply (`STRONGLY SUPPORTED`)

`ProcessError` writes `errn` only for a non-null reply and a non-zero code. The sender still reads 0, so the Apple Event manager's reply handling overwrites or does not forward it. Not a Finder fault.

## 3. Code, Shim, or Patch Changes

No new C99 shim; three goldenpatch ops, each with a pinned input hash and context words, refusal tests and a host test (`tools/host/goldenpatch/stage4b.c`, `tests/unit/test_goldenpatch_rsrc_guard.c`).

| Op | File | Change | Pin |
|---|---|---|---|
| `aedatamodel_list_coercion` | `AEDataModel` | list coercion as 7.5.5 | batch 16 pin of the input |
| `finder_resolve_alias_tokens` | Finder code+0x10E38 | stub replaced: entry becomes `b cave`; 88-word cave appended | output `6f478119…` (Finder data fork 1,715,645 B) |
| `finder_apple_menu_doc_to_finder` | Finder code+0x14C4C0 | one word `41820058` → `41820024`: `beq` to the return now goes to the send-to-Finder code at 0x14C4E4 | input = output of the Resolve op; context words 0x14C4B8 and 0x14C4E4 |

Two sets of numbers, not to be mixed:

- **The tested F-70 candidate** (the dissection's disks, the runs below): images `pm7500` `fd136a70feb2…`, gossamer `0b5ae23ab2f5…`, `pm7100` `6a9ba4d560d6…`; 122 / 136 `OP` lines; moved-file counts 121 / 135.
- **B4 batch 16**, which holds these three ops with plug and play slice 3 and sound recording: images `pm7500` `dbe81e10e2ad…`, gossamer `4a6fc61804be…`, `pm7100` `1c8acde431c6…`; 127 (`pm7500`) and 141 (gossamer) `OP` lines; moved-file counts 126 / 140. The tests pin these.

Cases: `fres_*` (six) and `apmenu_*` (four).

## 4. Verification Matrix

Logs are in the scratch folder of the dissection (`x1r_work/logs`); run directories are under `build/compare/runs`. "Before" = disks without the Resolve repair.

| Run ID | Machine | Item | Disk | Verdict |
|---|---|---|---|---|
| `20261223_220952_X-MENU_copland_pm7500_slot4` | `pm7500` | control panel (menu_cp) | before | nothing opens (bug reproduced) |
| `20261223_221352_X-MENU_copland_pm7500_slot3` | `pm7500` | folder alias | before | nothing opens |
| `20261223_221425_X-MENU_copland_pm7500_slot2` | `pm7500` | never-opened folder | before | nothing opens |
| `20261223_220950_X-MENU_copland_pm7500_slot1` | `pm7500` | program (APPL) | before | opens (control) |
| `20261224_011347_X-MENU_copland_pm7500_slot2` | `pm7500` | document | before | nothing opens |
| `20261224_021926_X-MENU_copland_pm7500_slot2` | `pm7500` | cp folder alias | merged | **PASS** |
| `20261224_021618_X-MENU_copland_pmg3dt_slot4` | `pmg3dt` | cp folder alias | merged | **PASS** |
| `20261224_021837_X-MENU_copland_pm7100_slot1` | `pm7100` | cp folder alias | merged | **PASS** |
| `20261224_022051_X-MENU_copland_pm7500_slot3` | `pm7500` | energy alias | merged | **PASS** |
| `20261224_021618_X-MENU_copland_pmg3dt_slot6` | `pmg3dt` | energy alias | merged | **PASS** |
| `20261224_021837_X-MENU_copland_pm7100_slot3` | `pm7100` | energy alias | merged | **PASS** |
| `20261224_022049_X-MENU_copland_pm7500_slot1` | `pm7500` | R5 folder alias | merged | **PASS** |
| `20261224_021618_X-MENU_copland_pmg3dt_slot3` | `pmg3dt` | R5 folder alias | merged | **PASS** |
| `20261224_021837_X-MENU_copland_pm7100_slot6` | `pm7100` | R5 folder alias | merged | **PASS** |
| `20261224_022051_X-MENU_copland_pm7500_slot6` | `pm7500` | R5 folder pick | merged | **PASS** |
| `20261224_021834_X-MENU_copland_pmg3dt_slot4` | `pmg3dt` | R5 folder pick | merged | **PASS** |
| `20261224_021911_X-MENU_copland_pm7100_slot5` | `pm7100` | R5 folder pick | merged | **PASS** |
| `20261224_023153_X-MENU_copland_pm7500_slot6` | `pm7500` | document | +doc op | **PASS** (SimpleText opens R5 Doc) |
| `20261224_023153_X-MENU_copland_pmg3dt_slot2` | `pmg3dt` | document | +doc op | **PASS** |
| `20261224_023153_X-MENU_copland_pm7100_slot4` | `pm7100` | document | +doc op | **PASS** |
| `20261224_023153_X-MENU_copland_pm7500_slot5` | `pm7500` | document alias | +doc op | **PASS** |
| `20261224_023153_X-MENU_copland_pmg3dt_slot3` | `pmg3dt` | document alias | +doc op | **PASS** |
| `20261224_023405_X-MENU_copland_pm7100_slot4` | `pm7100` | document alias | +doc op | **PASS** |
| `20261224_023153_X-MENU_copland_pm7500_slot1` | `pm7500` | document, trace | +doc op | trace `T!0 T!1`, 3× OpenDB + Lookup, `T!6`, `T!4` |

The "merged" disks hold the Resolve repair and the list coercion (12 of 12 pass). The document runs were driven by the coordinator on the disks and run lines of the dissection; screenshots are in each run directory. Host tests: 585 other tests pass, plus the ten `fres_*` and `apmenu_*` cases.

**Batch 16 gate (2026-12-24, the images that became the goldens):** every Apple menu job passed on all three machines.

| Item (job `am-…`) | `pm7500` | `pmg3dt` | `pm7100` |
|---|---|---|---|
| folder (`r5folderpick`) | `20261224_031149` | `20261224_031419` | `20261224_031644` |
| folder alias (`r5folderalias`) | `20261224_030928` | `20261224_032121` | `20261224_031814` |
| Control Panels folder alias (`cpfolderalias`) | `20261224_030710` | `20261224_030717` | `20261224_030811` |
| control panel alias (`energyalias`) | `20261224_031905` | `20261224_032028` | `20261224_032125` |
| document (`doc`) | `20261224_032247` | `20261224_032338` | `20261224_032340` |
| document alias (`docalias`) | `20261224_032509` | `20261224_032553` | `20261224_032555` |

## 5. Synchronized Documentation & Next Failure Isolation

- **Known differences (`VERIFIED` unless marked).** The reply to `odoc` still carries errn 0 when the Finder refuses (section 2.7). Object specifiers (`'obj '` items) still give -1728: the repair handles aliases and file specs only. 7.5.5 control panels as `cdev` files do not open in Copland's Finder (not an F-70 effect). Why the menu's owner lookup finds no owner is `UNKNOWN` (section 2.6); the repair hands such documents to the Finder, which also shows its own alert when it finds no program.
- **Known limit (`STRONGLY SUPPORTED`, read in the code, not measured):** the two error exits of `finder_resolve_alias_tokens` (`RS_ERRA`, `RS_ERRB`) do not dispose of the item at `0x50(r1)`, so each pick that fails there leaves a small handle allocated in the Finder. Not changed.
- Ledger row, CHANGELOG lines, documentation index row and development log added; the current status names the repair among batch 16's contents. Current status and chronology updated at promotion.
- Next failure: none isolated; the open items above are noted, not numbered.
