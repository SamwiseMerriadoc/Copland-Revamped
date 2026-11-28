# Development Log

- **2026-11-28:** Dissected and cleared Beige G3 (`pmg3dt`) Failure F-19 live via `ATI_DAC_CNTL` (`0x00C4`) monitor-sense handling in DingusPPC (`atirage.cpp`) and pre-`open-dev` `"AAPL,boot-display"` + `"AAPL,frame-buffer-address"` properties in `tools/boot/gossamer_of20f1_powersurge_shim.fs`; verified `/platinum` `reg` requirement and isolated Failure F-20 (`:PreemptiveSPI.c:540`).
- **2026-11-22:** Completed Beta Master Document `v2.5 WIP` visual audit and fixed code-block contrast, TOC pagination, and live-synced Cover/Section 0 metadata.
- **2026-11-22:** Executed full repository audit and restructured `copland-os/` with `CMakeLists.txt`, `CMakePresets.json`, root `Makefile`, `ADR-0001`–`0005`, CI workflows, and comprehensive documentation. Fixed `NDEBUG`-sensitive `assert()` calls in `tests/unit/test_local_diag_host.c` so `Release` builds pass `-Wall -Wextra -Werror` and `ctest`.
