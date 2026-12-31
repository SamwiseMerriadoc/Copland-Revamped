#!/bin/sh
# builds and runs the host tests of the MACE frame path (after `cmake --build obj` of this tree). No emulator, no network.
#   mace_test       the chip class alone (registers, filter, loop-back, status bytes, AF_UNIX link)
#   mace_init_test  the chip built with NO TimerManager time callback (as in the emulator); poll timer starts at first reset, once
#   mace_dbdma_test the chip through the real DBDMA code and memory map, with the driver's Tx and Rx lists placed in RAM as the driver builds them
cd "$(dirname "$0")/../src" || exit 1
OBJS=$(find ../obj -name '*.o' ! -name 'main.cpp.o' ! -name 'main_sdl*' ! -name 'mace.cpp.o' ! -name 'framelink.cpp.o')
LIBS="$(sdl2-config --libs 2>/dev/null) -lpthread -ldl -lz"
rc=0
g++ -std=c++17 -O1 -g -I. -Ithirdparty/loguru ../test/mace_test.cpp devices/ethernet/mace.cpp devices/ethernet/framelink.cpp $OBJS -o ../test/mace_test $LIBS 2>&1 | grep -v warning
../test/mace_test 2>&1 | grep -E "FAIL|PASS|checks" || rc=1
g++ -std=c++17 -O1 -g -I. -Ithirdparty/loguru ../test/mace_dbdma_test.cpp devices/ethernet/mace.cpp devices/ethernet/framelink.cpp $OBJS -o ../test/mace_dbdma_test $LIBS 2>&1 | grep -v warning
../test/mace_dbdma_test 2>&1 | grep -E "FAIL|PASS|checks" || rc=1
g++ -std=c++17 -O1 -g -I. -Ithirdparty/loguru ../test/mace_init_test.cpp devices/ethernet/mace.cpp devices/ethernet/framelink.cpp $OBJS -o ../test/mace_init_test $LIBS 2>&1 | grep -v warning
../test/mace_init_test 2>&1 | grep -E "FAIL|PASS|checks" || rc=1
exit $rc
