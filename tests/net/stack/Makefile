# tests/net/stack/Makefile -- host build and tests of the NetStack (source/copland/net/stack): lwIP behind ns_submit/ns_poll.
# Same style as ../lwip_host/Makefile (flags, SAN=1, PATCHED=1, ppc-check, be-check).
#
#   make                  build and run the tests (plain, pristine lwIP): ns_tests, ns_many, fuzz seeds
#   make SAN=1            same with AddressSanitizer + UBSan (separate build directory)
#   make PATCHED=1        against the patched lwIP copy (../lwip_host/build/lwip_patched, made by `make -C ../lwip_host patched-tree`)
#   make PROFILE=lowmem   the low-memory lwIP profile (lwipopts_lowmem.h) for ns_tests / fuzz (ns_many is always its own big profile)
#   make check            plain, SAN=1, PATCHED=1 SAN=1, lowmem SAN=1 (what the report quotes)
#   make efuzz EFUZZ_ITERS=200000 EFUZZ_SEEDS="1 2 3 4 5 6 7 8"   only the Ethernet frame fuzzer
#   make fuzz FUZZ_ITERS=200000 FUZZ_SEEDS ?= 1 2 3 4 5 6 7 8   only the message fuzzer
#   make ppc-check        compile NetStack + lwIP + port files for PowerPC (-ffreestanding): libgcc/libc needs and code size
#   make be-check         the NetStack echo/half-close test as a big-endian PowerPC program under qemu-ppc-static
#   make check-ppc        ppc-check + be-check
#   make clean
#
# Flags: -std=c99 -Wall -Wextra -Werror (-pedantic on our own files). Upstream lwIP files are never edited; nothing in
# ../lwip_host or source/copland/net/port is changed. The NetStack sources are kept MSVC-clean: C99 without GNU
# extensions, no VLAs, no zero-length arrays, no statement expressions; the tests use POSIX (fork/exec, getenv) and are Linux only.

CC      ?= cc
SAN     ?= 0
PATCHED ?= 0
PROFILE ?=
ROOT    := ../../..
LWIP    := $(ROOT)/third_party/lwip/2.2.1
PORT    := $(ROOT)/source/copland/net/port
STACK   := $(ROOT)/source/copland/net/stack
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
# the patched copy is made by the lwip_host Makefile (patches 0001-0013, 0101-0109)
$(LWIP_STAMP):
	$(MAKE) -C $(LH) patched-tree
$(LWIP)/src/%: $(LWIP_STAMP) ;
.SECONDARY:
endif
ifneq ($(PROFILE),)
  PROFDEF := -DNET_LWIPOPTS_PROFILE='"lwipopts_$(PROFILE).h"' $(if $(filter lowmem,$(PROFILE)),-DNS_RX_RING=2920 -DNS_RX_SLABS=4)
  BUILD   := $(BUILD)_$(PROFILE)
endif

# VARIANT: "" = default lwIP profile; "big" = the pool sizes of ns_many (test 5); set by the run-big recursion
VARIANT ?=
VDEFS   :=
ifeq ($(VARIANT),big)
  # 8 non-reading connections + 1 need 2 x 9 pcbs (loopback: both ends are in this process); see ns_many.c
  VDEFS := -DMEMP_NUM_TCP_PCB=24 -DMEMP_NUM_TCP_PCB_LISTEN=4 -DMEMP_NUM_TCP_SEG=96 -DMEM_SIZE=131072 -DPBUF_POOL_SIZE=48 \
           -DNS_RX_SLABS=24 -DNS_MAX_HANDLES=64
  BUILD := $(BUILD)_big
endif

ASAN_ENV := ASAN_OPTIONS=exitcode=77:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1

INCS     := -I$(STACK) -I$(PORT) -I$(LWIP)/src/include
DEFS     := -DNET_LWIP_STATS $(PROFDEF) $(VDEFS) $(if $(filter 1,$(PATCHED)),-DNS_TEST_LWIP_PATCHED=1)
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
HDRS     := $(wildcard $(PORT)/*.h $(PORT)/arch/*.h $(STACK)/*.h) tdrv.h ethdrv.h netpeer.h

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
$(BUILD)/%.o: %.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) -Wno-unused-function -Wno-unused-variable $(INCS) -c $< -o $@
$(BUILD)/%: $(BUILD)/%.o $(BUILD)/ns_posix.o $(NS_OBJ) $(LWIP_OBJ) $(PORT_OBJ)
	$(CC) $^ -o $@ $(LDFLAGS)

FUZZ_ITERS ?= 200000
FUZZ_SEEDS ?= 1 2 3 4 5 6 7 8
EFUZZ_ITERS ?= 200000
EFUZZ_SEEDS ?= 1 2 3 4 5 6 7 8

ifeq ($(VARIANT),big)
run: $(BUILD)/ns_many
	@echo "== $(BUILD)/ns_many"; env $(ASAN_ENV) $(BUILD)/ns_many
else
TWO_SEEDS ?= 1 2 3
run: $(BUILD)/ns_tests $(BUILD)/ns_eth_tests $(BUILD)/ns_two $(BUILD)/ns_efuzz $(BUILD)/ns_fuzz
	@echo "== $(BUILD)/ns_tests"; env $(ASAN_ENV) $(BUILD)/ns_tests $(if $(PROFILE),--lowmem)
	@echo "== $(BUILD)/ns_eth_tests"; env $(ASAN_ENV) $(BUILD)/ns_eth_tests $(if $(PROFILE),--lowmem)
	@for s in $(TWO_SEEDS); do echo "== $(BUILD)/ns_two seed $$s"; env $(ASAN_ENV) $(BUILD)/ns_two $$s $(if $(PROFILE),--lowmem) || exit 1; done
	@$(MAKE) --no-print-directory VARIANT=big PROFILE= run
	@$(MAKE) --no-print-directory efuzz
	@$(MAKE) --no-print-directory fuzz
endif

fuzz: $(BUILD)/ns_fuzz
	@for s in $(FUZZ_SEEDS); do echo "== fuzz seed $$s"; env $(ASAN_ENV) $(BUILD)/ns_fuzz $$s $(FUZZ_ITERS) || exit 1; done

efuzz: $(BUILD)/ns_efuzz
	@for s in $(EFUZZ_SEEDS); do echo "== efuzz seed $$s"; env $(ASAN_ENV) $(BUILD)/ns_efuzz $$s $(EFUZZ_ITERS) $(if $(PROFILE),--lowmem) || exit 1; done

check:
	$(MAKE) --no-print-directory SAN=0 run
	$(MAKE) --no-print-directory SAN=1 run
	$(MAKE) --no-print-directory SAN=1 PATCHED=1 run
	$(MAKE) --no-print-directory SAN=1 PROFILE=lowmem run

# ---- PowerPC compile check (same flags as ../lwip_host ppc-check; no link, nothing is run) ----
PPC_CC    ?= powerpc64-linux-gnu-gcc
PPC_ARCH  ?= -m32
PPC_FLAGS := $(PPC_ARCH) -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 \
             -fno-pic -ffreestanding -O2 -std=c99 -Wall -Wextra -Werror -pedantic $(PROFDEF) -I$(STACK) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
PPC_BUILD := build/ppc$(if $(filter 1,$(PATCHED)),_p)$(if $(PROFILE),_$(PROFILE))
PPC_OBJ   := $(addprefix $(PPC_BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC))) \
             $(addprefix $(PPC_BUILD)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_copland_time net_libc)) \
             $(addprefix $(PPC_BUILD)/stack/,$(addsuffix .o,$(NS_SRC)))
PPC_ALLOWED := atoi|memcmp|memcpy|memmove|memset|strlen|strncmp|net_port_assert|net_port_micros|net_port_micros64|net_port_millis|UpTime|AddDurationToAbsolute

$(PPC_BUILD)/lwip/%.o: $(LWIP)/src/%.c $(HDRS) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_FLAGS) -Wno-pedantic -c $< -o $@
$(PPC_BUILD)/port/%.o: $(PORT)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_FLAGS) -Wno-pedantic -c $< -o $@
$(PPC_BUILD)/stack/%.o: $(STACK)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_FLAGS) -c $< -o $@

ppc-check: $(PPC_OBJ)
	nm -u $(PPC_OBJ) | awk '/^ +U /{print $$2}' | sort -u > $(PPC_BUILD)/u.txt
	nm --defined-only $(PPC_OBJ) | awk 'NF==3{print $$3}' | sort -u > $(PPC_BUILD)/d.txt
	comm -23 $(PPC_BUILD)/u.txt $(PPC_BUILD)/d.txt > $(PPC_BUILD)/needed.txt
	@echo "PowerPC objects need (not defined in any of them):"; cat $(PPC_BUILD)/needed.txt
	@if grep -v -x -E '$(PPC_ALLOWED)' $(PPC_BUILD)/needed.txt; then echo "ppc-check: UNEXPECTED symbols above"; exit 1; else echo "ppc-check: ok"; fi
	@echo "NetStack objects (code+rodata = text, data, bss; bytes):"; powerpc64-linux-gnu-size $(addprefix $(PPC_BUILD)/stack/,$(addsuffix .o,$(NS_SRC)))
	@echo "lwIP + port objects:"; powerpc64-linux-gnu-size -t $(filter-out $(addprefix $(PPC_BUILD)/stack/,$(addsuffix .o,$(NS_SRC))),$(PPC_OBJ)) | tail -1
	@echo "all:"; powerpc64-linux-gnu-size -t $(PPC_OBJ) | tail -1

# ---- big-endian check: be_ns.c (echo, half-close, UDP, ordering) as a static freestanding PowerPC program under qemu ----
BE_QEMU   ?= qemu-ppc-static
BE_BUILD  := build/be$(if $(filter 1,$(PATCHED)),_p)
BE_FLAGS  := $(PPC_ARCH) -mbig-endian -mcpu=750 -msoft-float -msdata=none -ffreestanding -fno-builtin \
             -fno-tree-loop-distribute-patterns -O1 -g -std=c99 -Wall -Wextra -Werror -DNET_LWIP_STATS \
             -I$(LH)/be -I$(STACK) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
BE_OBJ    := $(addprefix $(BE_BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC))) \
             $(addprefix $(BE_BUILD)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_host_time port_host_seed net_libc)) \
             $(addprefix $(BE_BUILD)/stack/,$(addsuffix .o,$(NS_SRC))) $(BE_BUILD)/be_ns.o $(BE_BUILD)/be_libc.o
$(BE_BUILD)/lwip/%.o: $(LWIP)/src/%.c $(HDRS) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/port/%.o: $(PORT)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/stack/%.o: $(STACK)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/be_ns.o: be_ns.c tdrv.h $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/be_libc.o: $(LH)/be/be_libc.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
be-check: $(BE_OBJ)
	$(PPC_CC) $(PPC_ARCH) -mbig-endian -static -nostdlib -nostartfiles $(BE_OBJ) -lgcc -o $(BE_BUILD)/be_ns
	file $(BE_BUILD)/be_ns
	$(BE_QEMU) $(BE_BUILD)/be_ns

check-ppc: ppc-check be-check

.PHONY: all run check fuzz efuzz ppc-check be-check check-ppc clean
clean:
	rm -rf build

# (partner and join: a fresh short directory per run, so two checkouts do not share sockets; AF_UNIX paths hold 108 bytes)
# ---- round 8: the TCP/UDP partner of the closed test network (source in ../wire; AF_UNIX only) ----
$(BUILD)/partner_io.o: ../wire/partner_io.c ../wire/partner_io.h
	@mkdir -p $(dir $@)
	$(CC) -std=gnu99 -O1 -g -Wall -Wextra -Werror $(SANFLAGS) -c $< -o $@
$(BUILD)/tcp_partner.o: ../wire/tcp_partner.c ../wire/partner_io.h ../wire/dhcp_scan.h $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) -Wno-unused-function -Wno-unused-variable $(INCS) -I. -c $< -o $@
$(BUILD)/tcp_partner: $(BUILD)/tcp_partner.o $(BUILD)/partner_io.o $(NS_OBJ) $(LWIP_OBJ) $(PORT_OBJ)
	$(CC) $^ -o $@ $(LDFLAGS)
partner: $(BUILD)/tcp_partner
	@d=$$(mktemp -d /tmp/netp.XXXXXX) || exit 1; echo "== tcp_partner self-test (inside unshare -rn)"; unshare -rn env $(ASAN_ENV) $(BUILD)/tcp_partner --selftest $$d; rc=$$?; rm -rf $$d; exit $$rc
.PHONY: partner

# ---- round 8: the join on the host (ethlink + DLPI + driver model + AF_UNIX link + tcp_partner) ----
DLPI_DIR := ../../../source/copland/net/dlpi
$(BUILD)/join_tests: ../join/join_tests.c $(DLPI_DIR)/dlpi.c $(DLPI_DIR)/ethlink.c ../wire/partner_io.h ../wire/dhcp_scan.h $(BUILD)/partner_io.o $(NS_OBJ) $(LWIP_OBJ) $(PORT_OBJ) $(HDRS)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) -Wno-unused-function -Wno-unused-variable $(INCS) -I. -I$(DLPI_DIR) ../join/join_tests.c $(DLPI_DIR)/dlpi.c $(DLPI_DIR)/ethlink.c $(BUILD)/partner_io.o $(NS_OBJ) $(LWIP_OBJ) $(PORT_OBJ) -o $@ $(LDFLAGS)
join: $(BUILD)/join_tests $(BUILD)/tcp_partner
	@d=$$(mktemp -d /tmp/netj.XXXXXX) || exit 1; echo "== the join (inside unshare -rn)"; unshare -rn sh -c '$(BUILD)/tcp_partner --peer "$$0/peer.sock" --emu "$$0/own.sock" --seconds 90 > "$$0/partner.log" 2>&1 & pp=$$!; sleep 1; env $(ASAN_ENV) $(BUILD)/join_tests "$$0/peer.sock" "$$0/own.sock"; rc=$$?; kill $$pp; exit $$rc' $$d; rc=$$?; [ $$rc -eq 0 ] || tail -n 40 $$d/partner.log; rm -rf $$d; exit $$rc
.PHONY: join
