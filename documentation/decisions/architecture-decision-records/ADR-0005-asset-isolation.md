# ADR-0005: Copyrighted ROM & OS Image Isolation

## Status
Accepted

## Context
Testing Copland D11E4 requires proprietary 1995–2004 Apple Macintosh ROMs/BootROMs and the 1996 `Copland D11E4.sit` disk image, whose redistribution rights are restricted.

## Decision
Exclude all `*.rom`, `*.ROM`, `*.img`, `*.dsk`, `*.sit`, `*.dmg`, and proprietary PDFs via `.gitignore`, storing them locally under `assets/` (never committed to Git).

## Alternatives
- **Git LFS**: Still risks redistributing copyrighted Apple binaries in public/shared remotes.

## Rationale
Protects contributors legally while preserving full reproducibility via SHA-256 checksums and binary patch scripts (`tools/reverse-engineering/`).

## Consequences
- **Advantages:** Clean, lightweight, legally safe Git repository.
- **Trade-offs:** Contributors must supply their own matching ROM/Copland images in `assets/` to run live integration/regression tests.
