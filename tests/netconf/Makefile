# netconf -- level-0 TCP/IP conformance suite.   Usage:
#   make PLUGIN=plugins/toy_stack.c           build the runner with that stack plugged in
#   make PLUGIN=plugins/toy_stack.c run       ... and run every script in scripts/
#   make PLUGIN=plugins/toy_stack.c SAN=1 run same, with AddressSanitizer + UBSan (plug-in and runner)
#   make PLUGIN=lwip [SAN=1] [LWIPDIR=tree] [run]  real lwIP 2.2.1 (see lwip.mk)
#   make check                                runner self-test + syntax check of all scripts
#   make report                               both reference plug-ins, plain and sanitized
CC      ?= cc
PLUGIN  ?= plugins/null_stack.c
SAN     ?= 0
NAME    := $(basename $(notdir $(PLUGIN)))
ifeq ($(SAN),1)
  SANFLAGS := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  SUFFIX   := _san
else
  SANFLAGS :=
  SUFFIX   :=
endif
BIN     := build/nct_$(NAME)$(SUFFIX)
ifeq ($(PLUGIN),lwip)
  include lwip.mk
endif
CFLAGS  += -std=c99 -pedantic -Wall -Wextra -Werror -O1 -g -Iinclude -Isrc $(SANFLAGS)
LDFLAGS += $(SANFLAGS)
SRCS    := src/nct_main.c src/nct_run.c src/nct_build.c src/nct_pkt.c
ASAN_ENV := ASAN_OPTIONS=exitcode=77:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1

all: $(BIN)

$(BIN): $(SRCS) src/nct.h include/netstack_ops.h $(PLUGIN)
	@mkdir -p build
	$(CC) $(CFLAGS) $(SRCS) $(PLUGIN) -o $@ $(LDFLAGS)

run: $(BIN)
	$(ASAN_ENV) $(BIN) -d scripts

check:
	$(MAKE) --no-print-directory PLUGIN=plugins/null_stack.c build/nct_null_stack
	build/nct_null_stack --selftest
	build/nct_null_stack --check -d scripts | grep -v '^ok ' ; test "$$(build/nct_null_stack --check -d scripts | grep -c '^not ok')" = 0

report:
	@mkdir -p build
	@for p in null_stack toy_stack; do \
	  for s in 0 1; do \
	    $(MAKE) --no-print-directory PLUGIN=plugins/$$p.c SAN=$$s build/nct_$$p$$( [ $$s = 1 ] && echo _san ) >/dev/null || exit 1; \
	    $(ASAN_ENV) build/nct_$$p$$( [ $$s = 1 ] && echo _san ) -d scripts > build/result_$$p$$( [ $$s = 1 ] && echo _san ).txt; \
	    echo "$$p san=$$s exit=$$?"; \
	  done; \
	done

clean:
	rm -rf build

.PHONY: all run check report clean
