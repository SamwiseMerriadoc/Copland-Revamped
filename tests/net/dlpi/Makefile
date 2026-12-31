# tests/net/dlpi/Makefile -- host tests of the DLPI client state machine (source/copland/net/dlpi). No OS, no network.
#   make            plain          make SAN=1   ASan+UBSan        make be-check   big endian PowerPC under qemu-ppc-static
CC      ?= cc
SAN     ?= 0
ROOT    := ../../..
SRC     := $(ROOT)/source/copland/net/dlpi
CFLAGS  := -std=c99 -O1 -g -Wall -Wextra -Werror -pedantic -I$(SRC)
ifeq ($(SAN),1)
  CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  BUILD  := build/san
else
  BUILD  := build/plain
endif
all: $(BUILD)/dlpi_tests
	$(BUILD)/dlpi_tests
$(BUILD)/dlpi_tests: dlpi_tests.c $(SRC)/dlpi.c $(SRC)/dlpi.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) dlpi_tests.c $(SRC)/dlpi.c -o $@
check:
	$(MAKE) all
	sh ../san_run.sh $(CC) $(MAKE) all SAN=1
PPC_CC   ?= powerpc64-linux-gnu-gcc
BE_QEMU  ?= qemu-ppc-static
BE_FLAGS := -m32 -mbig-endian -mcpu=750 -msoft-float -msdata=none -ffreestanding -fno-builtin -fno-tree-loop-distribute-patterns -O1 -g -std=c99 -Wall -Wextra -Werror -DDLPI_BE -I$(SRC) -I../lwip_host/be -I$(ROOT)/source/copland/net/port
be-check:
	@mkdir -p build/be
	$(PPC_CC) $(BE_FLAGS) -c dlpi_tests.c -o build/be/t.o
	$(PPC_CC) $(BE_FLAGS) -c $(SRC)/dlpi.c -o build/be/d.o
	$(PPC_CC) $(BE_FLAGS) -c ../lwip_host/be/be_libc.c -o build/be/l.o
	$(PPC_CC) -m32 -mbig-endian -static -nostdlib -nostartfiles build/be/t.o build/be/d.o build/be/l.o -lgcc -o build/be/dlpi_be
	$(BE_QEMU) build/be/dlpi_be
clean:
	rm -rf build
.PHONY: all check be-check clean
