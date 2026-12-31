# tests/net/lwip_host/Makefile -- host build of the lwIP 2.2.1 subset + our port files.
#
#   make                 build and run the smoke test (plain)
#   make SAN=1           same with AddressSanitizer + UBSan (separate build directory)
#   make check           plain and sanitized, both run
#   make libc-list       generate libc_needed.txt (undefined symbols of the -fno-builtin objects)
#   make mem-be          memtest.c (memory in use: at rest, 1 and N TCP connections) as a PowerPC program under qemu
#   python3 size_report.py   code and static data sizes of the PowerPC objects (see SIZE_AND_MEMORY.md)
#   make check-ppc       ppc-check + be-check (needs powerpc64-linux-gnu-gcc, qemu-ppc-static)
#   make be-check        build the byte-order check for PowerPC and run it under qemu-ppc-static
#   make ppc-check       compile the shared port files + lwIP for PowerPC (-ffreestanding), list libgcc/libc needs
#   make opt-check       option tests (patch_tests/o*.c: keep-alive defaults, listen backlog) with SAN=1: pristine tree, patched tree, TCP_LISTEN_BACKLOG 0
#   make clean
#
# Flags: -std=c99 -Wall -Wextra -Werror (-pedantic on our own files). Upstream files get their own
# relaxed flags in UPFLAGS_<file> below; upstream files are never edited.
# Other agents add test programs next to smoke.c: list them in TESTS.

CC      ?= cc
SAN     ?= 0
ROOT    := ../../..
LWIP    := $(ROOT)/third_party/lwip/2.2.1
PORT    := $(ROOT)/source/copland/net/port
PATCHES := $(ROOT)/third_party/lwip/patches

ifeq ($(SAN),1)
  SANFLAGS := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  BUILD    := build/san
else
  SANFLAGS :=
  BUILD    := build/plain
endif

# patches.mk: PATCHED=1 (build against build/lwip_patched, the patched copy), PATCH_SKIP, TS=1 (timestamps on);
# sets LWIP, LWIP_STAMP, BSUF (build-dir suffix) and OPT_INC. Does nothing unless one of the switches is used.
.DEFAULT_GOAL := all
include patches.mk
BUILD    := $(BUILD)$(BSUF)

INCS     := $(OPT_INC) -I$(PORT) -I$(LWIP)/src/include
CFLAGS_C := -std=c99 -O1 -g -Wall -Wextra -Werror $(SANFLAGS)
CFLAGS_O := $(CFLAGS_C) -pedantic            # our own files
CFLAGS_U := $(CFLAGS_C)                      # upstream files (+ UPFLAGS_<name>)
LDFLAGS  += $(SANFLAGS)
ASAN_ENV := ASAN_OPTIONS=exitcode=77:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1

# --- per-upstream-file warning relaxations (none needed so far; example: UPFLAGS_dns = -Wno-...) ---

LWIP_SRC := \
  core/def core/dns core/inet_chksum core/init core/ip core/mem core/memp core/netif core/pbuf \
  core/stats core/sys core/tcp core/tcp_in core/tcp_out core/timeouts core/udp \
  core/ipv4/acd core/ipv4/dhcp core/ipv4/etharp core/ipv4/icmp core/ipv4/ip4 core/ipv4/ip4_addr \
  core/ipv4/ip4_frag netif/ethernet
LWIP_OBJ := $(addprefix $(BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC)))

PORT_SRC := net_siphash net_port_rand port_sys port_host_time port_host_seed port_host_diag
PORT_OBJ := $(addprefix $(BUILD)/port/,$(addsuffix .o,$(PORT_SRC)))
PORT_HDR := $(wildcard $(PORT)/*.h $(PORT)/arch/*.h)

TESTS    := smoke
TEST_BIN := $(addprefix $(BUILD)/,$(TESTS))

all: run

$(BUILD)/lwip/%.o: $(LWIP)/src/%.c $(PORT_HDR) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_U) $(UPFLAGS_$(notdir $*)) $(INCS) -c $< -o $@

$(BUILD)/port/%.o: $(PORT)/%.c $(PORT_HDR) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@

$(BUILD)/%.o: %.c $(PORT_HDR) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@

$(BUILD)/%: $(BUILD)/%.o $(LWIP_OBJ) $(PORT_OBJ)
	$(CC) $^ -o $@ $(LDFLAGS)

run: $(TEST_BIN)
	@for t in $(TEST_BIN); do echo "== $$t"; env $(ASAN_ENV) $$t || exit 1; done

check:
	$(MAKE) SAN=0 run
	$(MAKE) SAN=1 run

check-ppc: ppc-check be-check

# ---- libc needs: objects built without compiler built-ins, so nothing hides behind inlining ----
LIBC_OBJS = $(addprefix build/nobuiltin/lwip/,$(addsuffix .o,$(LWIP_SRC))) $(addprefix build/nobuiltin/port/,$(addsuffix .o,net_siphash net_port_rand port_sys))
libc-list:
	$(MAKE) SAN=0 BUILD=build/nobuiltin CFLAGS_C="-std=c99 -O0 -ffreestanding -fno-builtin -Wall -Wextra" $(LIBC_OBJS)
	nm -u $(LIBC_OBJS) | awk '/^ +U /{print $$2}' | sort -u > build/nobuiltin/u.txt
	nm --defined-only $(LIBC_OBJS) | awk 'NF==3{print $$3}' | sort -u > build/nobuiltin/d.txt
	comm -23 build/nobuiltin/u.txt build/nobuiltin/d.txt > libc_needed.txt
	@echo "symbols used but defined in none of the objects (libc, and our own functions from port_host_*):"; cat libc_needed.txt

# ---- PowerPC compile check (same flags as the project's PPC_CFLAGS; no link, nothing is run) ----
PPC_CC    ?= powerpc64-linux-gnu-gcc
PPC_ARCH  ?= -m32
PPC_FLAGS := $(PPC_ARCH) -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
             -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror $(OPT_INC) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
PPC_BUILD := build/ppc$(BSUF)
PPC_OBJ   := $(addprefix $(PPC_BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC))) \
             $(addprefix $(PPC_BUILD)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_copland_time))
PPC_ALLOWED := atoi|memcmp|memcpy|memmove|memset|strlen|strncmp|net_port_assert|net_port_micros|net_port_micros64|net_port_millis|UpTime|AddDurationToAbsolute

$(PPC_BUILD)/lwip/%.o: $(LWIP)/src/%.c $(PORT_HDR) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_FLAGS) -c $< -o $@
$(PPC_BUILD)/port/%.o: $(PORT)/%.c $(PORT_HDR) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_FLAGS) -c $< -o $@

# Fails if a PowerPC object needs anything beyond the libc list and our own net_port_* hooks
# (in particular a libgcc helper such as __udivdi3 / __umoddi3).
ppc-check: $(PPC_OBJ)
	nm -u $(PPC_OBJ) | awk '/^ +U /{print $$2}' | sort -u > $(PPC_BUILD)/u.txt
	nm --defined-only $(PPC_OBJ) | awk 'NF==3{print $$3}' | sort -u > $(PPC_BUILD)/d.txt
	comm -23 $(PPC_BUILD)/u.txt $(PPC_BUILD)/d.txt > $(PPC_BUILD)/needed.txt
	@echo "PowerPC objects need (not defined in any of them):"; cat $(PPC_BUILD)/needed.txt
	@if grep -v -x -E '$(PPC_ALLOWED)' $(PPC_BUILD)/needed.txt; then echo "ppc-check: UNEXPECTED symbols above"; exit 1; else echo "ppc-check: ok"; fi

# ---- big-endian check: the whole smoke test as a static freestanding PowerPC program under qemu-ppc-static.
# Tests byte order (checksums, packed headers, ports in headers, SipHash) with real big-endian code.
# Not the 601 instruction set (qemu runs -cpu 750); that is only compile-checked by ppc-check.
BE_QEMU   ?= qemu-ppc-static
BE_BUILD  := build/be$(BSUF)
BE_FLAGS  := $(PPC_ARCH) -mbig-endian -mcpu=750 -msoft-float -msdata=none -ffreestanding -fno-builtin \
             -fno-tree-loop-distribute-patterns -O1 -g -std=c99 -Wall -Wextra -Werror \
             -Ibe $(OPT_INC) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
BE_OBJ    := $(addprefix $(BE_BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC))) \
             $(addprefix $(BE_BUILD)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_host_time port_host_seed)) \
             $(BE_BUILD)/smoke.o $(BE_BUILD)/be_libc.o

$(BE_BUILD)/lwip/%.o: $(LWIP)/src/%.c $(PORT_HDR) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/port/%.o: $(PORT)/%.c $(PORT_HDR) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/smoke.o: smoke.c $(PORT_HDR) be/stdio.h | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/be_libc.o: be/be_libc.c $(PORT_HDR) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@

be-check: $(BE_OBJ)
	$(PPC_CC) $(PPC_ARCH) -mbig-endian -static -nostdlib -nostartfiles $(BE_OBJ) -lgcc -o $(BE_BUILD)/smoke_be
	file $(BE_BUILD)/smoke_be
	$(BE_QEMU) $(BE_BUILD)/smoke_be

# ---- patch tests (see patches.mk, patch_tests/): one program per patch, ASan+UBSan builds, results in $(PT_OUT) ----
PT_ALL     := $(sort $(basename $(notdir $(wildcard patch_tests/t[0-9]*.c))))
PT_TS_ONLY := t0009_tcp_timestamp_byteorder
PT_LIST    ?= $(if $(filter 1,$(TS)),$(PT_TS_ONLY),$(filter-out $(PT_TS_ONLY),$(PT_ALL)))
PT_OUT     ?= build/ptres/default
PT_BIN     := $(addprefix $(BUILD)/pt/,$(PT_LIST))
PT_WARN    := -Wno-unused-function -Wno-unused-variable

$(BUILD)/pt/%.o: patch_tests/%.c patch_tests/ptest.h $(PORT_HDR) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(PT_WARN) $(INCS) -c $< -o $@
$(BUILD)/pt/%: $(BUILD)/pt/%.o $(LWIP_OBJ) $(PORT_OBJ)
	$(CC) $^ -o $@ $(LDFLAGS)

# option tests (o*.c in patch_tests/): behaviour of OUR options (keep-alive defaults, listen backlog), not of a patch.
#   make opt-run [PATCHED=1] [SAN=1] [NOBL=1]     run them (nonzero exit = a check failed)
#   make opt-check                                SAN=1 on the pristine tree, the patched tree and with TCP_LISTEN_BACKLOG=0
OPT_ALL := $(sort $(basename $(notdir $(wildcard patch_tests/o[0-9]*.c))))
OPT_BIN := $(addprefix $(BUILD)/pt/,$(OPT_ALL))
opt-run: $(OPT_BIN)
	@for t in $(OPT_ALL); do echo "== $$t"; env $(ASAN_ENV) $(BUILD)/pt/$$t || exit 1; done
opt-check:
	$(MAKE) --no-print-directory SAN=1 opt-run
	$(MAKE) --no-print-directory SAN=1 PATCHED=1 opt-run
	$(MAKE) --no-print-directory SAN=1 NOBL=1 opt-run

# run every test of PT_LIST; the exit code of each goes to $(PT_OUT)/<name>.rc, its output to .log; make itself never fails here
pt-run: $(PT_BIN)
	@mkdir -p $(PT_OUT)
	@for t in $(PT_LIST); do env $(ASAN_ENV) $(BUILD)/pt/$$t > $(PT_OUT)/$$t.log 2>&1; echo $$? > $(PT_OUT)/$$t.rc; done

# the timestamp test as a big-endian PowerPC program under qemu (TS=1 is implied by the script)
BE_LIB_OBJ := $(filter-out $(BE_BUILD)/smoke.o,$(BE_OBJ))
$(BE_BUILD)/pt/%.o: patch_tests/%.c patch_tests/ptest.h $(PORT_HDR) be/stdio.h | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) $(PT_WARN) -c $< -o $@
be-pt: $(BE_BUILD)/pt/$(PT_TS_ONLY).o $(BE_LIB_OBJ)
	@mkdir -p $(PT_OUT)
	$(PPC_CC) $(PPC_ARCH) -mbig-endian -static -nostdlib -nostartfiles $^ -lgcc -o $(BE_BUILD)/pt/$(PT_TS_ONLY)
	@$(BE_QEMU) $(BE_BUILD)/pt/$(PT_TS_ONLY) > $(PT_OUT)/$(PT_TS_ONLY).log 2>&1; echo $$? > $(PT_OUT)/$(PT_TS_ONLY).rc

# ---- memory measurement: memtest.c as a big-endian PowerPC program under qemu-ppc-static, with lwIP's counters on
#   make mem-be [PATCHED=1] [MEM_OPT=-Os] [MEM_DEFS=...] [MEM_TAG=name]   (MEM_DEFS selects a profile, see SIZE_AND_MEMORY.md)
MEM_OPT   ?= -O1
MEM_DEFS  ?=
MEM_TAG   ?=
BEM_BUILD := build/bemem$(BSUF)$(MEM_TAG)
BEM_FLAGS := $(PPC_ARCH) -mbig-endian -mcpu=750 -msoft-float -msdata=none -ffreestanding -fno-builtin \
             -fno-tree-loop-distribute-patterns $(MEM_OPT) -g -std=c99 -Wall -Wextra -Werror -DNET_LWIP_STATS $(MEM_DEFS) \
             -Ibe -I. $(OPT_INC) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
BEM_OBJ   := $(addprefix $(BEM_BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC))) \
             $(addprefix $(BEM_BUILD)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_host_time port_host_seed)) \
             $(BEM_BUILD)/memtest.o $(BEM_BUILD)/be_libc.o
$(BEM_BUILD)/lwip/%.o: $(LWIP)/src/%.c $(PORT_HDR) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BEM_FLAGS) -c $< -o $@
$(BEM_BUILD)/port/%.o: $(PORT)/%.c $(PORT_HDR) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BEM_FLAGS) -c $< -o $@
$(BEM_BUILD)/memtest.o: memtest.c patch_tests/ptest.h $(PORT_HDR) be/stdio.h | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BEM_FLAGS) -Ipatch_tests -Wno-unused-function -Wno-unused-variable -c $< -o $@
$(BEM_BUILD)/be_libc.o: be/be_libc.c $(PORT_HDR) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BEM_FLAGS) -c $< -o $@
mem-be: $(BEM_OBJ)
	$(PPC_CC) $(PPC_ARCH) -mbig-endian -static -nostdlib -nostartfiles $(BEM_OBJ) -lgcc -o $(BEM_BUILD)/memtest
	$(BE_QEMU) $(BEM_BUILD)/memtest

patch-check:
	bash patch_tests/run_check.sh

# ---- upstream's own unit tests (test/unit of the lwIP 2.2.1 release; read-only copy in the working tree) ----
upstream-unit:
	bash patch_tests/upstream_unit.sh

.PHONY: opt-run opt-check all run check libc-list clean be-check ppc-check check-ppc pt-run be-pt patch-check upstream-unit mem-be
clean:
	rm -rf build
