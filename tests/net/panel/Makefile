# tests/net/panel/Makefile -- host tests of the TCP/IP panel logic (source/copland/system/tcpip_settings.h). No OS, no network.
#   make   plain     make SAN=1   ASan+UBSan     make check   both
CC      ?= cc
SAN     ?= 0
ROOT    := ../../..
CFLAGS  := -std=c99 -O1 -g -Wall -Wextra -Werror -pedantic -I$(ROOT)/source/copland/system -I$(ROOT)/source/copland/net/stack -I$(ROOT)/source/copland/net/otmod
ifeq ($(SAN),1)
  CFLAGS += -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  BUILD  := build/san
else
  BUILD  := build/plain
endif
all: $(BUILD)/tcpip_settings_tests $(BUILD)/tcpip_holder_tests $(BUILD)/tcpip_backend_tests $(BUILD)/tcpip_entropy_tests
	$(BUILD)/tcpip_settings_tests
	$(BUILD)/tcpip_holder_tests
	$(BUILD)/tcpip_backend_tests
	$(BUILD)/tcpip_entropy_tests
$(BUILD)/tcpip_settings_tests: tcpip_settings_tests.c $(ROOT)/source/copland/system/tcpip_settings.h $(ROOT)/source/copland/net/stack/ns_abi.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) tcpip_settings_tests.c -o $@
check:
	$(MAKE) all
	sh ../san_run.sh $(CC) $(MAKE) all SAN=1
clean:
	rm -rf build
$(BUILD)/tcpip_holder_tests: tcpip_holder_tests.c $(ROOT)/source/copland/system/tcpip_holder_logic.h $(ROOT)/source/copland/system/tcpip_settings.h $(ROOT)/source/copland/net/stack/ns_abi.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) tcpip_holder_tests.c -o $@
$(BUILD)/tcpip_backend_tests: tcpip_backend_tests.c $(ROOT)/source/copland/system/tcpip_backend.h $(ROOT)/source/copland/system/tcpip_holder_logic.h $(ROOT)/source/copland/system/tcpip_settings.h $(ROOT)/source/copland/net/stack/ns_abi.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) -I$(ROOT)/source/copland/net/otmod tcpip_backend_tests.c -o $@
$(BUILD)/tcpip_entropy_tests: tcpip_entropy_tests.c $(ROOT)/source/copland/system/tcpip_entropy_logic.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS) tcpip_entropy_tests.c -o $@
