#!/bin/sh
# san_run.sh CC CMD...: run CMD (the sanitizer pass of a `make check`) only where CC can link with AddressSanitizer and
# UBSan. Some systems ship their libraries apart from the compiler (Fedora: libasan, libubsan); there it says so and
# succeeds, the plain pass of the same tests having run.
cc=$1
shift
if echo 'int main(void) { return 0; }' | $cc -x c - -fsanitize=address,undefined -o /dev/null 2>/dev/null; then
    exec "$@"
fi
echo "SKIP (LOUD)  $cc cannot link with -fsanitize=address,undefined (libasan / libubsan missing?): NOT run: $*"
