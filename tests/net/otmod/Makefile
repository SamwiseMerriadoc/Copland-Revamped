# tests/net/otmod/Makefile -- host tests of the Open Transport glue (source/copland/net/otmod) through the mock OS, against the host
# NetStack + TPI layer + lwIP.  Same style as ../tpi/Makefile.
#
#   make                  build and run (plain, pristine lwIP)
#   make SAN=1            AddressSanitizer + UBSan
#   make PATCHED=1        against the patched lwIP copy
#   make check            plain, SAN=1, PATCHED=1 SAN=1
#   make ppc-check        compile the glue for PowerPC (-ffreestanding): libc needs, imports, code size
#   make be-check         the glue's mblk wrapping as a big-endian PowerPC program under qemu-ppc-static
#   make clean
CC      ?= cc
SAN     ?= 0
PATCHED ?= 0
ROOT    := ../../..
LWIP    := $(ROOT)/third_party/lwip/2.2.1
PORT    := $(ROOT)/source/copland/net/port
STACK   := $(ROOT)/source/copland/net/stack
TPI     := $(ROOT)/source/copland/net/tpi
OTM     := $(ROOT)/source/copland/net/otmod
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
ASAN_ENV := ASAN_OPTIONS=exitcode=77:detect_leaks=1 UBSAN_OPTIONS=halt_on_error=1:print_stacktrace=1

INCS     := -I. -I$(ROOT)/source/copland/net/dlpi -I$(OTM) -I$(TPI) -I$(STACK) -I$(PORT) -I$(LWIP)/src/include -I$(ST)
DEFS     := -DNET_LWIP_STATS -DNS_OWNER_QUOTA_TCP=12 -DNS_OWNER_QUOTA_UDP=8 -DMEMP_NUM_TCP_PCB=12 -DNS_RX_SLABS=12
CFLAGS_C := -std=c99 -O1 -g -Wall -Wextra -Werror $(SANFLAGS) $(DEFS)
CFLAGS_O := $(CFLAGS_C) -pedantic

LWIP_SRC := \
  core/def core/dns core/inet_chksum core/init core/ip core/mem core/memp core/netif core/pbuf \
  core/stats core/sys core/tcp core/tcp_in core/tcp_out core/timeouts core/udp \
  core/ipv4/acd core/ipv4/dhcp core/ipv4/etharp core/ipv4/icmp core/ipv4/ip4 core/ipv4/ip4_addr \
  core/ipv4/ip4_frag netif/ethernet
LWIP_OBJ := $(addprefix $(BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC)))
PORT_SRC := net_siphash net_port_rand port_sys port_host_time port_host_diag
PORT_OBJ := $(addprefix $(BUILD)/port/,$(addsuffix .o,$(PORT_SRC)))
NS_SRC   := ns_core ns_handles ns_tcp ns_udp ns_eth ns_dhcp ns_dns ns_ping
NS_OBJ   := $(addprefix $(BUILD)/stack/,$(addsuffix .o,$(NS_SRC)))
TPI_SRC  := tpi_msg tpi_opt tpi
TPI_OBJ  := $(addprefix $(BUILD)/tpi/,$(addsuffix .o,$(TPI_SRC)))
DLPI     := $(ROOT)/source/copland/net/dlpi
DLPI_OBJ := $(BUILD)/dlpi/dlpi.o $(BUILD)/dlpi/ethlink.o
OTM_OBJ  := $(BUILD)/otm/otmod_core.o $(BUILD)/os_mock.o $(DLPI_OBJ)
HDRS     := $(wildcard $(DLPI)/*.h $(PORT)/*.h $(PORT)/arch/*.h $(STACK)/*.h $(TPI)/*.h $(OTM)/*.h) otmod_mock.h

.DEFAULT_GOAL := all
all: run

$(BUILD)/lwip/%.o: $(LWIP)/src/%.c $(HDRS) $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_C) $(INCS) -c $< -o $@
$(BUILD)/port/%.o: $(PORT)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/stack/%.o: $(STACK)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/tpi/%.o: $(TPI)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/dlpi/%.o: $(DLPI)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/otm/%.o: $(OTM)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) $(INCS) -c $< -o $@
$(BUILD)/%.o: %.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(CC) $(CFLAGS_O) -Wno-unused-function $(INCS) -c $< -o $@
$(BUILD)/otmod_tests: $(BUILD)/otmod_tests.o $(OTM_OBJ) $(TPI_OBJ) $(NS_OBJ) $(LWIP_OBJ) $(PORT_OBJ) $(BUILD)/port/port_host_seed.o
	$(CC) $^ -o $@ $(LDFLAGS)

run: $(BUILD)/otmod_tests
	@echo "== $(BUILD)/otmod_tests"; env $(ASAN_ENV) $(BUILD)/otmod_tests

# the tick credit rule (header only, no lwIP): its own test program
$(BUILD)/ent_tick_tests: ent_tick_tests.c ent_tick_fixtures.h $(OTM)/ent_tick_rule.h
	@mkdir -p $(BUILD)
	$(CC) $(CFLAGS_O) -I$(OTM) -I. ent_tick_tests.c -o $@ $(LDFLAGS)
ent-tick: $(BUILD)/ent_tick_tests
	@echo "== $(BUILD)/ent_tick_tests"; env $(ASAN_ENV) $(BUILD)/ent_tick_tests

check:
	$(MAKE) --no-print-directory SAN=0 ent-tick
	sh ../san_run.sh $(CC) $(MAKE) --no-print-directory SAN=1 ent-tick
	$(MAKE) --no-print-directory SAN=0 run
	sh ../san_run.sh $(CC) $(MAKE) --no-print-directory SAN=1 run
	sh ../san_run.sh $(CC) $(MAKE) --no-print-directory SAN=1 PATCHED=1 run

.PHONY: all run check clean ent-tick
clean:
	rm -rf build

# ---- PowerPC compile check: the real glue (otmod.mk builds all three fragments' objects with the freestanding flags): libc/helper needs and the
# import list of OTModl$tcp must be exactly the expected set; code size is reported ----
PPC_BUILD := build/ppc$(if $(filter 1,$(PATCHED)),_p)
PPC_ALLOWED_IMPORTS := AddDurationToAbsolute UpTime allocb canputnext CurrentExecutionLevel CurrentTaskID dprintf flushq freeb freemsg getq mi_bufcall \
  mi_close_comm mi_open_comm mi_timer mi_timer_alloc mi_timer_cancel mi_timer_free mi_timer_valid OTAllocMem OTCreateDeferredTask OTDestroyDeferredTask \
  OTFreeMem OTGetClockTimeInSecs OTGetRandomSeed OTHERQ OTScheduleDeferredTask putbq putnext putq qenable qreply qsize RemainingStackSpace GetTaskInformation
ppc-check:
	$(MAKE) -C $(ROOT) -f source/copland/net/otmod/otmod.mk OUT_DIR=build/pcc -j8 all >/dev/null
	$(MAKE) -C $(ROOT) -f source/copland/net/otmod/otmod.mk OUT_DIR=build/pcc check-lwip   # fails if the product's lwIP objects do not come from the PATCHED copy
	@mkdir -p $(PPC_BUILD)
	powerpc64-linux-gnu-nm -u $(ROOT)/build/pcc/otmod/otmod_lib.ppc.o | awk '/^ +U /{print $$2}' | sort -u > $(PPC_BUILD)/imports.txt
	@echo $(PPC_ALLOWED_IMPORTS) | tr ' ' '\n' | sort -u > $(PPC_BUILD)/allowed.txt
	@echo "OTModl\$$tcp imports:"; cat $(PPC_BUILD)/imports.txt | tr '\n' ' '; echo
	@if comm -23 $(PPC_BUILD)/imports.txt $(PPC_BUILD)/allowed.txt | grep . ; then echo "ppc-check: UNEXPECTED undefined symbols above (libc/libgcc helpers or new imports)"; exit 1; else echo "ppc-check: ok (no libc or libgcc helper is needed, all imports are on the expected list)"; fi
	@# callbacks: a function that OT calls (its name is in "tvect_pointers" of the fragment's json) must never have its address taken by CODE (lis/addi = a PLAIN code
	@# address in code_pointers mode: loop1 crashed on dt_proc that way); only data cells (streamtab, otmod_core.c dt_entry) become transition vectors
	@for m in tcp udp rawip dnr lib; do o=$(ROOT)/build/pcc/otmod/otmod_$$m.ppc.o; j=$(ROOT)/source/copland/net/otmod/otmod_$$m.json; \
	   for f in $$(grep tvect_pointers $$j | tr -d '"[],' | sed 's/tvect_pointers://'); do \
	     off=$$(powerpc64-linux-gnu-nm $$o | awk -v n=$$f '$$3==n{print $$1}' | sed 's/^0*//'); [ -z "$$off" ] && continue; \
	     if powerpc64-linux-gnu-readelf -r -W $$o | awk -v o=$$off '/R_PPC_ADDR16_(HA|LO)/ && $$5==".text" && $$6=="+" {a=$$7; sub(/^0*/,"",a); if (a==o) f=1} END{exit f?0:1}'; then \
	       echo "ppc-check: FAIL $$m: code takes the address of OT-called function $$f (plain code address; OT would call it as a transition vector)"; exit 1; fi; done; done; \
	   echo "ppc-check: ok (no OT-called function has its address taken by code)"
	@echo "OTModl objects (code+rodata = text, data, bss; bytes):"; powerpc64-linux-gnu-size $(ROOT)/build/pcc/otmod/otmod_lib.ppc.o $(ROOT)/build/pcc/otmod/otmod_tcp.ppc.o $(ROOT)/build/pcc/otmod/otmod_udp.ppc.o $(ROOT)/build/pcc/otmod/otmod_rawip.ppc.o $(ROOT)/build/pcc/otmod/otmod_dnr.ppc.o
	@echo "PEF files:"; ls -l $(ROOT)/build/pcc/otmod/*.pef
	@# NetNames and OTInetClientLib: every import is in the json, nothing stale, NetNames only imports what OTInetClientLib exports, D11E4 libraries export what is imported
	sh check_imports.sh $(ROOT) $(ROOT)/build/pcc

# ---- big-endian check: the same tests (smaller transfer, no test 5) as a static freestanding PowerPC program under qemu ----
PPC_CC    ?= powerpc64-linux-gnu-gcc
PPC_ARCH  ?= -m32
BE_QEMU   ?= qemu-ppc-static
BE_BUILD  := build/be$(if $(filter 1,$(PATCHED)),_p)
BE_FLAGS  := $(PPC_ARCH) -mbig-endian -mcpu=750 -msoft-float -msdata=none -ffreestanding -fno-builtin \
             -fno-tree-loop-distribute-patterns -O1 -g -std=c99 -Wall -Wextra -Werror -DNET_LWIP_STATS -DNS_OWNER_QUOTA_TCP=12 -DNS_OWNER_QUOTA_UDP=8 -DMEMP_NUM_TCP_PCB=12 -DNS_RX_SLABS=12 -DOTMOD_BE \
             -include be/be_extra.h -I$(LH)/be -I. -I$(ST) -I$(DLPI) -I$(OTM) -I$(TPI) -I$(STACK) -I$(PORT)/freestanding -I$(PORT) -I$(LWIP)/src/include
BE_OBJ    := $(addprefix $(BE_BUILD)/lwip/,$(addsuffix .o,$(LWIP_SRC))) \
             $(addprefix $(BE_BUILD)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_host_time port_host_seed net_libc)) \
             $(addprefix $(BE_BUILD)/stack/,$(addsuffix .o,$(NS_SRC))) $(addprefix $(BE_BUILD)/tpi/,$(addsuffix .o,$(TPI_SRC))) \
             $(BE_BUILD)/otm/otmod_core.o $(BE_BUILD)/dlpi/dlpi.o $(BE_BUILD)/dlpi/ethlink.o $(BE_BUILD)/os_mock.o $(BE_BUILD)/otmod_tests.o $(BE_BUILD)/be_shims.o $(BE_BUILD)/be_libc.o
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
$(BE_BUILD)/dlpi/%.o: $(DLPI)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/otm/%.o: $(OTM)/%.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/%.o: %.c $(HDRS) | $(LWIP_STAMP)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -Wno-unused-function -c $< -o $@
$(BE_BUILD)/be_shims.o: be/be_shims.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
$(BE_BUILD)/be_libc.o: $(LH)/be/be_libc.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(BE_FLAGS) -c $< -o $@
be-check: $(BE_OBJ)
	$(PPC_CC) $(PPC_ARCH) -mbig-endian -static -nostdlib -nostartfiles $(BE_OBJ) -lgcc -o $(BE_BUILD)/be_otmod
	file $(BE_BUILD)/be_otmod
	$(BE_QEMU) $(BE_BUILD)/be_otmod

check-ppc: ppc-check be-check
.PHONY: ppc-check be-check check-ppc
