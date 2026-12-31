# tests/net/drvpatch/Makefile -- host tests of the two binary patches (drvpatch.c). No OS, no network, no emulator.
#   make            plain          make SAN=1   ASan+UBSan          make check   both
# The tests that need the real files read COPLAND_ETH_DRV / COPLAND_OTLIB (SKIP when unset).
CC      ?= cc
SAN     ?= 0
CFLAGS  := -std=c99 -O1 -g -Wall -Wextra -Werror
ifeq ($(SAN),1)
  CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  BUILD  := build/san
else
  BUILD  := build/plain
endif
all: $(BUILD)/drvpatch_tests $(BUILD)/drvpatch_tool
	$(BUILD)/drvpatch_tests
$(BUILD)/drvpatch_tests: drvpatch_tests.c drvpatch.c drvpatch.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) drvpatch_tests.c drvpatch.c -o $@
$(BUILD)/drvpatch_tool: drvpatch_tool.c drvpatch.c drvpatch.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) drvpatch_tool.c drvpatch.c -o $@
check:
	$(MAKE) all
	sh ../san_run.sh $(CC) $(MAKE) all SAN=1
clean:
	rm -rf build
.PHONY: all check clean
