#!/usr/bin/env bash
# Run the program launch probe (LPR-01..05) on one machine: build it and let cstd install it in place of
# the CST runner on the run's own copy of the image (--runner).
# Usage: tests/launch_probe/run_launch_probe.sh <pm7500|pmg3dt|pm7100> [extra cstd args]
# cstd judges the run against the LPR tests that ran; see the "[CST] LPR-0n" lines, and cst_report.json
# for task exceptions and asserts.
set -euo pipefail
cd "$(dirname "$0")/../.."
machine="${1:?usage: $0 <machine> [cstd args]}"; shift
bash tests/launch_probe/build_launch_probe.sh
cstd=${CSTD:-build/Release/tools/host/cstd}
[ -x "$cstd" ] || { echo "$0: $cstd not built (run make build)" >&2; exit 1; }
"$cstd" --machine "$machine" --runner build/launch_probe/LaunchProbe.bin --no-firmware --timeout 300 "$@"
