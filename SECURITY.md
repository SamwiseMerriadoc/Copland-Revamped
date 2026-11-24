# Security & Provenance Policy

1. **Copyrighted Artifacts:** Apple Macintosh ROMs, BootROM firmware updaters, and Mac OS Copland D11E4 disk images are proprietary historical artifacts and must never be committed to version control or redistributed in public releases.
2. **Untrusted Binaries:** Recovered 68k/PowerPC binaries from 1996 archives must only be executed inside an isolated emulator (DingusPPC), never directly on the host OS.
3. **Artifact Integrity:** Maintain SHA-256 manifests for all test images and firmware dumps in `assets/` locally.
