# Canonical PEF build inputs

These are **project-built** PowerPC PEF libraries (not Apple code). They are kept in git because the
golden-image fingerprints depend on their exact bytes, and different GCC versions compile the same C
source to different bytes. Owner decision, 2026-12-01.

| File | Source | SHA-256 | Built with |
| --- | --- | --- | --- |
| `68kExceptionVectors.pef` (1,840 B) | `source/copland/system/blue_box_68k_exception_vectors.c` + `config/pef/blue_box_68k_exception_vectors.json` | `00148f22632e6f74877f95c8fc66273b73a40f6f6b34b34eb7277663b5d73b4a` | `powerpc64-linux-gnu-gcc` 16.2.1 (Fedora cross) `-m32`, `elf2pef.py` v3.3 |

Measured difference (2026-12-01): Ubuntu 24.04 `powerpc-linux-gnu-gcc` 13.3.0 builds the same source to
`8ca9eff7b7125e89…`. That build works the same way, but the disk images built with it do not match
the project fingerprints.

**Use:** build the B3 golden images with
`--blue-box-68k-vectors config/pef/canonical/68kExceptionVectors.pef`. The patcher prints a warning if
you pass any other file.

**Updating:** if the C source changes, run `make pef` and copy `build/pef/68kExceptionVectors.pef`
here. Then update the SHA-256 in this table, `CANONICAL_68K_VECTORS_SHA256` in
`tools/image-analysis/b2s_golden_patcher.py`, and the image fingerprints in the documentation.
