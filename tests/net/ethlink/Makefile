# tests/net/ethlink/Makefile -- host tests of the ethlink control plane (I_LINK / I_UNLINK). make | make SAN=1 | make check
CC ?= cc
SAN ?= 0
ROOT := ../../..
DL := $(ROOT)/source/copland/net/dlpi
CFLAGS := -std=c99 -O1 -g -Wall -Wextra -Werror -pedantic -I$(DL) -I$(ROOT)/source/copland/net/stack
ifeq ($(SAN),1)
  CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=undefined
  BUILD := build/san
else
  BUILD := build/plain
endif
all: $(BUILD)/ethlink_tests
	$(BUILD)/ethlink_tests
$(BUILD)/ethlink_tests: ethlink_tests.c $(DL)/ethlink.c $(DL)/ethlink.h $(DL)/dlpi.c $(DL)/dlpi.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) ethlink_tests.c $(DL)/ethlink.c $(DL)/dlpi.c -o $@
check:
	$(MAKE) all
	sh ../san_run.sh $(CC) $(MAKE) all SAN=1
