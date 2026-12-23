# Architecture Decision Records (ADRs)

| ID | Title | Status |
| --- | --- | --- |
| [ADR-0001](ADR-0001-emulator-selection.md) | Emulator Selection (DingusPPC over QEMU / SheepShaver) | Accepted; confirmed by evidence 2026-12-17 |
| [ADR-0002](ADR-0002-cross-compilation-cfm-abi.md) | Cross-Compilation & Apple CFM ABI (`elf2pef.py v3.0`) | Accepted |
| [ADR-0003](ADR-0003-build-system.md) | Build System Architecture (CMake + Root Makefile) | Accepted |
| [ADR-0004](ADR-0004-host-portability.md) | Host Portability & Platform Isolation | Accepted |
| [ADR-0005](ADR-0005-asset-isolation.md) | Copyrighted ROM & OS Image Isolation | Accepted |
| [ADR-0006](ADR-0006-cfm-import-table-ground-truth.md) | Ground-Truth Copland D11E4 CFM Import Tables & Manifest Reconciliation | Accepted |
| [ADR-0007](ADR-0007-cfm-entry-thunks.md) | CFM Entry Thunks Replace the SysV Saved-LR Rewriter (`elf2pef.py v3.1`) | Accepted (amends ADR-0002) |
| [ADR-0008](ADR-0008-b2s-closure-and-b3-deferrals.md) | Beta B2-S Closure and Deferrals to Beta B3 "Piedmont" | Accepted (2026-11-30) |
| [ADR-0009](ADR-0009-python-deprecation-and-native-tooling.md) | Deprecate Python; In-Guest Tests and C99 Host Tooling | Accepted (2026-11-30); completion is a Beta B4 exit gate (2026-12-02) |
| [ADR-0010](ADR-0010-b3-closure-and-b4-carry-forward.md) | Beta B3 "Piedmont" Closure and B4 Carry-Forward | Accepted (2026-12-08) |
| [ADR-0011](ADR-0011-documentation-structure.md) | Documentation Structure — One Home per Fact | Accepted (2026-12-17); all seven phases done (2026-12-17) |
| [ADR-0012](ADR-0012-whole-system-test-suite.md) | Adopt the Whole-System Test Suite (WSS) | Accepted (2026-12-19); nothing built yet |
| [ADR-0013](ADR-0013-author-chosen-materials.md) | Exception to Rule 3 for Author-Chosen Materials | Accepted (2026-12-22); three materials listed (amends ADR-0005) |
| [ADR-0014](ADR-0014-abandonware-exemption.md) | Rule 3 Does Not Apply to Software Without an Update Since 1999 | Accepted (2026-12-22); Copland itself is exempt (amends ADR-0005 and ADR-0013) |
