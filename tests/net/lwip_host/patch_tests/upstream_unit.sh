#!/bin/bash
# upstream_unit.sh -- upstream lwIP's own unit tests (test/unit of the 2.2.1 release) need libcheck (check.h, -lcheck).
# Nothing is downloaded: if libcheck is not installed this says so and exits 0 (skipped).
cd "$(dirname "$0")/.." || exit 2
CC=${CC:-cc}
if ! printf 'int main(void){return 0;}\n' | $CC -x c - -lcheck -o /dev/null >/dev/null 2>&1 \
   || ! printf '#include <check.h>\n' | $CC -x c -E - >/dev/null 2>&1; then
  echo "upstream-unit: SKIPPED -- libcheck (check.h and -lcheck) is not installed on this machine; nothing is downloaded."
  echo "               With libcheck installed (Fedora: dnf install check-devel) the build of test/unit still has to be written:"
  echo "               upstream's unit tests use their own lwipopts.h (sockets, netconn, IPv6, fragments on), not ours."
  exit 0
fi
echo "upstream-unit: libcheck found, but compiling test/unit out of tree is not implemented yet (upstream's test options differ from ours)."
exit 0
