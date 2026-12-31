# tests/net/tpi/Makefile -- host build and tests of the TPI mapping layer (source/copland/net/tpi) against the host NetStack
# (source/copland/net/stack) and lwIP.  Same style as ../stack/Makefile (flags, SAN=1, PATCHED=1, ppc-check, be-check).
#
#   make                  build and run the tests (plain, pristine lwIP): tpi_tests, tpi_fuzz seeds
#   make SAN=1            same with AddressSanitizer + UBSan (separate build directory)
#   make PATCHED=1        against the patched lwIP copy (made by `make -C ../lwip_host patched-tree`)
#   make PROFILE=lowmem   the low-memory lwIP profile
#   make check            plain, SAN=1, PATCHED=1 SAN=1, and the fuzzer alone with the lowmem profile (tpi_tests assume the default profile:
#                         the lowmem owner quota is 2 handles per protocol, test 4 needs more)
#   make fuzz FUZZ_ITERS=200000 FUZZ_SEEDS="1 2 3 4 5 6 7 8"      only the TPI fuzzer
#   make ppc-check        compile the TPI module for PowerPC (-ffreestanding): libc needs and code size (and the NetStack + lwIP as in ../stack)
#   make be-check         the TPI echo test as a big-endian PowerPC program under qemu-ppc-static
#   make check-ppc        ppc-check + be-check
#   make clean
#
# Flags: -std=c99 -Wall -Wextra -Werror (-pedantic on our own files).  The TPI sources are kept MSVC-clean: C99 without GNU extensions,
# no VLAs, no zero-length arrays, no statement expressions; the tests use POSIX malloc and printf (host only).

CC      ?= cc
SAN     ?= 0
PATCHED ?= 0
PROFILE ?=
ROOT    := ../../..
LWIP    := $(ROOT)/third_party/lwip/2.2.1
PORT    := $(ROOT)/source/copland/net/port
STACK   := $(ROOT)/source/copland/net/stack
TPI     := $(ROOT)/source/copland/net/tpi
ST      := ../stack
LH      := ../lwip_host

ifeq ($(SAN),1)
  SANFLAGS := -fsanitize=address,undefined -fno-sanitize-recover=undefined -fno-omit-frame-pointer
  BUILD    := build/san
else
  SANFLAGS :=
  BUILD    := build/plain
endif
LDFLAGS += $(SANFLAGS)

ifeq ($(PATCHED),1)
  LWIP       := $(LH)/build/lwip_patched
  LWIP_STAMP := $(LWIP)/.applied
  BUILD      := $(BUILD)_p
$(LWIP_STAMP):
	$(MAKE) -C $(LH) patched-tree
$(LWIP)/src/%: $(LWIP_STAMP) ;
.SECONDARY:
endif
ifneq ($(PROFILE),)
  PROFDEF := -DNET_LWIPOPTS_PROFILE='"lwipopts_$(PROFILE).h"' $(if $(filter lowmem,$(PROFILE)),-DNS_RX_RING=2920 -DNS_RX_SLABS=4)
  BUILD   := $(BUILD)_$(PROFILE)
endif

ASAN_ENV := ASAN_OPTIONS=exitcode=77:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1

INCS     := -I$(TPI) -I$(STACK) -I$(PORT) -I$(LWIP)/src/include -I$(ST)
DEFS     := -DNET_LWIP_STATS $(PROFDEF)
CFLAGS_C := -std=c99 -O1 -g -Wall -Wextra -Werror $(SANFLAGS) $(DEFS)
CFLAGS_O := $(CFLAGS_C) -pedantic
CFLAGS_U := $(CFLAGS_C)

LWIP_SRC := \
  core/def core/dns core/inet_chksum core/init core/ip core/mem core/memp core/netif core/pbuf \
  core/stats core/sys core/tcp core/tcp_in core/tcp_out core/timeouts core/udp \
  core/ipv4/acd core/ipv4/dhcp core/ipv4/etharp core/ipv4/icmp core/ipv4/ip4 core/ipv4/ip4_addr \
  core/ipv4/ip4_frag netif/ethernet
LWIP_OBJ := $(addprefix $(BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC)))
PORT_SRC := net_siphash net_port_rand port_sys port_host_time port_host_seed port_host_diag
PORT_OBJ := $(addprefix $(BUILD)/port/,$(addsuffix .o,$(PORT_SRC)))
NS_SRC   := ns_core ns_handles ns_tcp ns_udp ns_eth ns_dhcp ns_dns ns_ping
NS_OBJ   := $(addprefix $(BUILD)/stack/,$(addsuffix .o,$(NS_SRC)))
TPI_SRC  := tpi_msg tpi_opt tpi
TPI_OBJ  := $(addprefix $(BUILD)/tpi/,$(addsuffix .o,$(TPI_SRC)))
HDRS     := $(wildcard $(PORT)/*.h $(PORT)/arch/*.h $(STACK)/*.h $(TPI)/*.h) tpi_harness.h $(ST)/tdrv.h

.DEFAULT_GOAL := all
all: run

$(BUILD)/lwip/%.o: $(LWIP)/src/%.c $(HDRS) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_U) $(INCS) -c $< -o $@
$(BUILD)/port/%.o: $(PORT)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/stack/%.o: $(STACK)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/tpi/%.o: $(TPI)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/%.o: %.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) -Wno-unused-function -Wno-unused-variable $(INCS) -c $< -o $@
$(BUILD)/%: $(BUILD)/%.o $(TPI_OBJ) $(NS_OBJ) $(LWIP_OBJ) $(PORT_OBJ)
	$(CC) $^ -o $@ $(LDFLAGS)

FUZZ_ITERS ?= 200000
FUZZ_SEEDS ?= 1 2 3 4 5 6 7 8

run: $(BUILD)/tpi_tests $(BUILD)/tpi_fuzz
	@echo "== $(BUILD)/tpi_tests"; env $(ASAN_ENV) $(BUILD)/tpi_tests
	@$(MAKE) --no-print-directory fuzz

fuzz: $(BUILD)/tpi_fuzz
	@for s in $(FUZZ_SEEDS); do echo "== tpi fuzz seed $$s"; env $(ASAN_ENV) $(BUILD)/tpi_fuzz $$s $(FUZZ_ITERS) || exit 1; done

check:
	$(MAKE) --no-print-directory SAN=0 run
	$(MAKE) --no-print-directory SAN=1 run
	$(MAKE) --no-print-directory SAN=1 PATCHED=1 run
	$(MAKE) --no-print-directory SAN=1 PROFILE=lowmem fuzz FUZZ_SEEDS="1 2 3 4"

.PHONY: all run fuzz check clean
clean:
	rm -rf build

# ---- PowerPC compile check: the TPI module only (tpi_msg, tpi_opt, tpi) with the freestanding PowerPC flags of ../stack; no link, nothing is run ----
# The module needs libc only for memcpy / memset / memcmp (and, from the NetStack, nothing).  The code size is reported.
PPC_CC    ?= powerpc64-linux-gnu-gcc
PPC_ARCH  ?= -m32
PPC_FLAGS := $(PPC_ARCH) -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
             -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror -pedantic -I$(TPI) -I$(STACK) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
PPC_BUILD := build/ppc$(if $(filter 1,$(PATCHED)),_p)
PPC_TPI   := $(addprefix $(PPC_BUILD)/tpi/,$(addsuffix .o,$(TPI_SRC)))
PPC_ALLOWED := memcmp|memcpy|memmove|memset
$(PPC_BUILD)/tpi/%.o: $(TPI)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_FLAGS) -c $< -o $@
ppc-check: $(PPC_TPI)
	nm -u $(PPC_TPI) | awk '/^ +U /{print $$2}' | sort -u > $(PPC_BUILD)/u.txt
	nm --defined-only $(PPC_TPI) | awk 'NF==3{print $$3}' | sort -u > $(PPC_BUILD)/d.txt
	comm -23 $(PPC_BUILD)/u.txt $(PPC_BUILD)/d.txt > $(PPC_BUILD)/needed.txt
	@echo "PowerPC TPI objects need (not defined in any of them):"; cat $(PPC_BUILD)/needed.txt
	@if grep -v -x -E '$(PPC_ALLOWED)' $(PPC_BUILD)/needed.txt; then echo "ppc-check: UNEXPECTED symbols above"; exit 1; else echo "ppc-check: ok"; fi
	@echo "TPI objects (code+rodata = text, data, bss; bytes):"; powerpc64-linux-gnu-size $(PPC_TPI); powerpc64-linux-gnu-size -t $(PPC_TPI) | tail -1

# ---- big-endian check: be_tpi.c (bind, accept, echo with orderly release, UDP, options, restart) as a static freestanding PowerPC program under qemu ----
BE_QEMU   ?= qemu-ppc-static
BE_BUILD  := build/be$(if $(filter 1,$(PATCHED)),_p)
BE_FLAGS  := $(PPC_ARCH) -mbig-endian -mcpu=750 -msoft-float -msdata=none -ffreestanding -fno-builtin \
             -fno-tree-loop-distribute-patterns -O1 -g -std=c99 -Wall -Wextra -Werror -DNET_LWIP_STATS \
             -I$(LH)/be -I$(TPI) -I$(STACK) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
BE_OBJ    := $(addprefix $(BE_BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC))) \
             $(addprefix $(BE_BUILD)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_host_time port_host_seed net_libc)) \
             $(addprefix $(BE_BUILD)/stack/,$(addsuffix .o,$(NS_SRC))) $(addprefix $(BE_BUILD)/tpi/,$(addsuffix .o,$(TPI_SRC))) \
             $(BE_BUILD)/be_tpi.o $(BE_BUILD)/be_libc.o
$(BE_BUILD)/lwip/%.o: $(LWIP)/src/%.c $(HDRS) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/port/%.o: $(PORT)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/stack/%.o: $(STACK)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/tpi/%.o: $(TPI)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/be_tpi.o: be_tpi.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/be_libc.o: $(LH)/be/be_libc.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
be-check: $(BE_OBJ)
	$(PPC_CC) $(PPC_ARCH) -mbig-endian -static -nostdlib -nostartfiles $(BE_OBJ) -lgcc -o $(BE_BUILD)/be_tpi
	file $(BE_BUILD)/be_tpi
	$(BE_QEMU) $(BE_BUILD)/be_tpi

check-ppc: ppc-check be-check
.PHONY: ppc-check be-check check-ppc
