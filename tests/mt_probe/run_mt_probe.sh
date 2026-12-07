#!/usr/bin/env bash
# Run the multitasking probe (MTP-01..05) on one machine: build it, put it in place of the CST
# runner for one run_cst.py session, and always restore the real runner afterwards.
# Usage: tests/mt_probe/run_mt_probe.sh <pm7500|pmg3dt|pm7100> [extra run_cst.py args]
# run_cst.py ends "VERDICT FAIL" because the CST IDs are absent; read the "[CST] MT-0n" lines.
set -euo pipefail
cd "$(dirname "$0")/../.."
machine="${1:?usage: $0 <machine> [run_cst.py args]}"; shift
bash tests/mt_probe/build_mt_probe.sh
runner=build/cst/CSTRunner.bin
[ -f "$runner" ] || bash tests/b3_stress_suite/build_guest.sh
backup="$(mktemp "${TMPDIR:-/tmp}/CSTRunner.real.XXXXXX")"
cp -p "$runner" "$backup"
restore() { cp -p "$backup" "$runner"; cmp -s "$backup" "$runner" && rm -f "$backup"; echo "real CST runner restored"; }
trap restore EXIT
cp -p build/mt_probe/MTProbe.bin "$runner"
python3 tests/b3_stress_suite/run_cst.py --machine "$machine" --no-build --no-firmware --timeout 300 "$@" || true
