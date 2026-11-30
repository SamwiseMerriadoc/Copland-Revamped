# ADR-0007: CFM Entry Thunks Replace the SysV Saved-LR Rewriter (`elf2pef.py v3.1`)

## Status
Accepted (2026-11-29). Amends [ADR-0002](ADR-0002-cross-compilation-cfm-abi.md).

## Context
`elf2pef.py v3.0` (ADR-0002) bridged GCC's SysV PPC32 code to Apple's CFM (AIX-style) PowerPC ABI in two ways:

1. **Saved-LR rewriter:** every non-leaf function's `stw/lwz r0,(N+4)(r1)` was rewritten to `(N+8)(r1)`, the CFM saved-LR slot.
2. **Import trampoline:** a 56-byte stub with a 32-byte frame that saved LR at `24(r1)`.

The B2-S closure audit (2026-11-29) found both to be unsafe (`STRONGLY SUPPORTED` by byte-level evidence):

- **Rewriter clobbers SysV callers.** For intra-module SysV → SysV calls, `caller_SP+8` is the caller's first local word, not a linkage slot. In the v3.0 `PageAllocator.pef`, `SerialLog` (`code+0x28C`: `90010148`, `stw r0,328(r1)`) overwrote the inlined `Grow()` `areaID` that `PageAllocator_NewFixed` stores at `8(r1)` and reloads at `code+0x620` after `bl SerialLog`, so `hdr->backingAreaID` received a return address.
- **Trampoline frame below the ABI minimum.** The Apple PowerPC minimum frame is 64 B (24 B linkage area + 32 B parameter area). `24..55(r1)` is the parameter area, which a CFM callee may legally home `r3..r10` into (MrC varargs callees such as `printf` do). That would overwrite the stub's saved LR and the SysV caller's frame.
- **Silent fallbacks.** Unmapped undefined symbols defaulted to the `Kernel` library (`__umoddi3` in `BlockStorageServer`, `memcpy` in `LocalDiagnostics`), and unhandled relocation types and allocated sections were ignored.

No live evidence ever showed the rewriter was needed. The Beta B1 live proof only showed the trampoline being entered ("clean cross-fragment return pending").

## Decision
`elf2pef.py v3.1`:

1. **No rewriting of SysV function bodies.**
2. **CFM entry thunk per TVect.** Every exported function and every `main`/`init`/`term` entry point gets a 32-byte thunk, and its TVect code pointer targets the thunk instead of the SysV body:
   `mflr r0; stw r0,8(r1); stwu r1,-64(r1); bl body; addi r1,r1,64; lwz r0,8(r1); mtlr r0; blr`.
   The thunk is a well-formed CFM callee (it saves LR at `caller_SP+8` and has a 64-byte frame), and the SysV body's own LR save at its `caller_SP+4` lands inside the thunk's frame. Intra-module calls still go directly to the bodies.
3. **Import trampoline frame raised to 64 B:** LR saved at private `56(r1)`, caller TOC at the CFM slot `20(r1)`, still 14 instructions (56 B).
4. **Strict build errors** for unmapped imports, unsupported relocation types (`.text` and data), relocations against unsupported sections, unknown allocated sections, and CFM-entry functions that touch their caller's frame at `≥ N+8` (stack-passed arguments or varargs), plus dynamic frames (`stwux`).
5. **Self-checks:** `verify_pef` confirms that every exported and entry-point TVect lands on a well-formed thunk whose `bl` stays inside the code section.

Source changes made under the same audit:
- `block_storage_server.c` now uses `BSUInt64ModUInt32()` instead of the 64-bit `%`, which needs `__umoddi3`.
- `local_diagnostics.json` maps the compiler-generated `memcpy` to `BootUtilities` (ADR-0006 ground truth).
- `page_allocator.c` `SerialLog()` passes `BootUtilities` `vsprintf` an Apple-style `va_list` (a pointer to contiguous argument words) instead of the SysV `__va_list_tag`.

## Known Limits (not bridged by the thunk)
- **64-bit scalar arguments:** SysV PPC32 aligns them to odd/even GPR pairs, Apple PowerPC does not. `BSStoreRW(BSStoreRecord *, uint64_t, …)` is exported with this mismatch (`VERIFIED` by ABI rules; no CFM caller exercised yet).
- **More than 8 argument words, or varargs, at a CFM entry:** rejected at build time when the body reads its caller's frame.
- **Taking a function's address in code** (`ADDR16` against `.text`): rejected. A CFM-callable function pointer must be a TVect, i.e. an exported function referenced through a data table.

## Verification
- **Asset-free tests:** `tests/unit/test_elf2pef_cfm_abi.py` (6 tests; all 6 fail against v3.0 and pass against v3.1) plus `make check` / `make debug`.
- **Live `pmg3dt` (VERIFIED, 2026-11-29):**
  - `run_b2s_pef_ohci_live.py`: PASS for both v3.0 and v3.1 `B2S_Drivers.pef`.
  - `run_b2s_ndrv_autoload.py`: Copland's own CFM loader prepared a v3.1 `B2S_Drivers.pef` with `NameRegistryLib` and `Debugger` imports and called `B2S_NdrvInit` through its entry thunk. The function returned from two imported NameRegistry calls and logged `B2S_NdrvInit lookup err=FFFFF60A` through `LLDebugStr`.
  - An injected v3.1 `PageAllocator.pef` still stops at `DefaultAllocator.c:168`, exactly as v3.0 does. The saved-LR clobber is therefore `DISPROVEN` as that blocker's cause.

## References
- `tools/binary-analysis/elf2pef.py`
- `tests/unit/test_elf2pef_cfm_abi.py`
- [ADR-0002](ADR-0002-cross-compilation-cfm-abi.md), [ADR-0006](ADR-0006-cfm-import-table-ground-truth.md)
