# tests/net/inet/Makefile -- host tests of OTInetClientLib's pure logic (source/copland/net/otmod/inetclient.c). No OS, no network, no emulator.
#   make            plain          make SAN=1   ASan+UBSan          make check   both
CC      ?= cc
SAN     ?= 0
ROOT    := ../../..
SRC     := $(ROOT)/source/copland/net/otmod
CFLAGS  := -std=c99 -O1 -g -Wall -Wextra -Werror -I$(SRC)
ifeq ($(SAN),1)
  CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  BUILD  := build/san
else
  BUILD  := build/plain
endif
all: $(BUILD)/inet_tests $(BUILD)/priv_tests
	$(BUILD)/inet_tests
	$(BUILD)/priv_tests
$(BUILD)/inet_tests: inet_tests.c $(SRC)/inetclient.c $(SRC)/inetclient.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) inet_tests.c $(SRC)/inetclient.c -o $@
$(BUILD)/priv_tests: priv_tests.c $(SRC)/inetclient.c $(SRC)/inetclient.h $(SRC)/dnrcalls.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) priv_tests.c $(SRC)/inetclient.c -o $@
check:
	$(MAKE) all
	sh ../san_run.sh $(CC) $(MAKE) all SAN=1
clean:
	rm -rf build
.PHONY: all check clean
