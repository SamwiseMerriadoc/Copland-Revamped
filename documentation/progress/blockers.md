# Outstanding Blockers

1. **Beige G3 (`pmg3dt`) `MeshHeathrow` SCSI Abort (`mesh.cpp:178` / `scsiphysdevice.cpp:202`):** Open Firmware `2.0f1` triggers `ABORT: ScsiHD2,0: unhandled phase 2 in xfer_data()` during `RESETing SCSI bus`.
2. **Gossamer Open Firmware `ofpt_4177.txt` Incompatibility:** `ofpt_4177.txt` patches hardcoded OF `1.0.5` Forth tokens (`89B`/`8CB`/`8C9`/`8CD`) and `/chaos/control` rather than OF `2.0f1`/`2.4` and `ATY,mach64_3DU`.
3. **Phase 3 `TCopy::ResolveDiskSpace()` (`Copy.cp:1463`):** Stress duplication (`111.7 MB` onto `8.2 MB` free space) deterministically halts at `82.49s–82.86s` in Phase 3.
4. **Cross-Platform Validation Pending:** Fedora Linux and Windows 11 host builds have CMake/CI definitions but have not yet been executed on native Fedora/Windows 11 runners.
