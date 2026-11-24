# Testing & Quality Assurance Strategy

1. **Unit Tests (`tests/unit/`):** Host-native C99 tests compiled with `-Wall -Wextra -Werror` and executed via `ctest` (`make test-unit`). Currently covers `test_local_diag_host.c` (ring-buffer wrap and exception capture).
2. **Integration Tests (`tests/integration/`):** Headless DingusPPC + Open Firmware + `TLLNub` live boot tests (`copland_a2_harness.py`, `run_b2_cpu_matrix.py`, `run_b2_gossamer_boot_test.py`). Requires local DingusPPC binary, ROMs, and Copland disk image in `assets/`.
3. **Regression & Stress Suites (`tests/regression/`):** `run_alpha_regression.py` and `run_b2_5x_stress*.py` (5x escalating Platinum Desktop + HFS stress).
4. **Static / Syntax Checks (`make lint`, `make docs`):** `py_compile` across all Python tools/tests and automated Markdown relative-link verification.
