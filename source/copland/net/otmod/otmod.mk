# otmod.mk - build the Open Transport glue modules OTModl$tcp, OTModl$udp, OTModl$rawip, OTModl$dnr (run from the repository root):
#   make -f source/copland/net/otmod/otmod.mk                  # PEFs + MacBinary packages in build/otmod/
#   make -f source/copland/net/otmod/otmod.mk PROFILE=lowmem   # low-memory lwIP profile (build/otmod_lowmem/)
#   make -f source/copland/net/otmod/otmod.mk report           # sizes and imports
# Needs the host tools (cmake --build build/Release --target elf2pef mkcfmapp) and the PowerPC cross compiler. Same flags as nettest.mk
# plus -fno-jump-tables (elf2pef lays out no relative jump-table relocations) and -fno-builtin (our own memcpy/memset are in otmod_libc.c).
# Not part of `make pef` / `make check`.
BUILD_DIR  ?= build
BUILD_TYPE ?= Release
PROFILE    ?=
ifneq ($(shell command -v powerpc-linux-gnu-gcc 2>/dev/null),)
PPC_CC     ?= powerpc-linux-gnu-gcc
PPC_LD     ?= powerpc-linux-gnu-ld
PPC_SIZE   ?= powerpc-linux-gnu-size
PPC_ARCH   ?=
else
PPC_CC     ?= powerpc64-linux-gnu-gcc
PPC_LD     ?= powerpc64-linux-gnu-ld
PPC_SIZE   ?= powerpc64-linux-gnu-size
PPC_ARCH   ?= -m32
endif
OUT_DIR    ?= $(BUILD_DIR)
OUT        := $(OUT_DIR)/otmod$(if $(PROFILE),_$(PROFILE))
# The product is built from the PATCHED copy of lwIP (fixes found after 2.2.1: third_party/lwip/patches/*.patch, applied in number order to a copy
# in the build output; third_party/lwip/2.2.1 itself stays byte-identical and is checked against its MANIFEST first). A patch that does not apply
# stops the build. `make -f source/copland/net/otmod/otmod.mk OUT_DIR=<dir> check-lwip` fails if the copy lacks a patch or an object is stale.
LWIP_PRISTINE := third_party/lwip/2.2.1
LWIP_PATCHDIR := third_party/lwip/patches
LWIP_PATCHES  := $(sort $(wildcard $(LWIP_PATCHDIR)/[0-9][0-9][0-9][0-9]-*.patch))
LWIP       := $(OUT)/lwip_patched
LWIP_STAMP := $(LWIP)/.applied
PORT       := source/copland/net/port
STACK      := source/copland/net/stack
TPI        := source/copland/net/tpi
DLPI       := source/copland/net/dlpi
SRC        := source/copland/net/otmod
PROFDEF    := $(if $(PROFILE),-DNET_LWIPOPTS_PROFILE='"lwipopts_$(PROFILE).h"' $(if $(filter lowmem,$(PROFILE)),-DNS_RX_RING=2920 -DNS_RX_SLABS=4))
# default profile: 12 TCP pcbs / 12 receive rings (was 8): four loopback connection pairs need 8 pcbs plus the TIME_WAIT ones of earlier connections (+23 KB bss)
# every stream of the module has ONE owner: the NetStack quota (half a pool) would limit the whole machine to 4 TCP endpoints; the lwIP pools are the real bound
# ROUND 5 probes: TCP_QUOTA=<n> overrides the per-owner TCP handle quota (default 12; the lwIP pcb pool stays 12, so more handles only cost idle handles),
#   LOG_ALL=1 prints EVERY up/down/ns line of the module (no budget; for the short round-5 runs only)
TCP_QUOTA  ?= 12
LOGALLDEF  := $(if $(filter 1,$(LOG_ALL)),-DOTM_LOG_ALL)
QUOTADEF   := $(if $(filter lowmem,$(PROFILE)),-DNS_OWNER_QUOTA_TCP=6 -DNS_OWNER_QUOTA_UDP=5,-DNS_OWNER_QUOTA_TCP=$(TCP_QUOTA) -DNS_OWNER_QUOTA_UDP=8 -DMEMP_NUM_TCP_PCB=12 -DNS_RX_SLABS=12)
# STATS=1: lwIP statistics on (heap and pool use in the module's "mem" report lines); off by default (code size)
# NetLoop: NETLOOP_PHASES=<mask> (1 p1, 2 p2, 4 bulk, 8 pairs, 16 refused, 32 abort, 64 pending, 128 sync, 256 async, 512 cycles, 1024 udp, 2048 close lab; default 0xF7FF = all but the lab),
#   NETLOOP_FINAL_WAIT=<s>, NETLOOP_CLOSELAB_VARIANTS=<mask: bit k-1 = Vk, default 0x7F>, NETLOOP_CLOSELAB_ROUNDS=<n, default 3>
# TCP/IP Holder (round 25): the background-only program that keeps TCP/IP on.  HOLDER_KB = the partition (default 96; net29 tries a ladder 48/64/96 to MEASURE the need).  Its logic is in source/copland/system/tcpip_holder_logic.h.
HOLDER_KB ?= 96
# The program's SIZE flags. 0x14C0 (the default since 2026-12-26; before it 0x58E0 = an ordinary program) = background only + high-level-event aware, as the Shut Down Helper: ONLY then does the shut down helper leave it to quit_holder (asked LAST, after every program agreed); an ordinary-flagged holder is asked in the front-to-back order, i.e. possibly before the user can still press Cancel.
HOLDER_FLAGS ?= 0x14C0
$(OUT)/tcpip_holder.ppc.o: $(SRC)/tcpip_holder.c $(CURDIR)/source/copland/system/tcpip_holder_logic.h $(CURDIR)/source/copland/system/tcpip_settings.h $(SRC)/dnrcalls.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(HOLDER_DEFS) -fstack-usage -c $(CURDIR)/$< -o $(CURDIR)/$@
# HOLDER_JSON: the import list; TEST probe builds (HOLDER_QUIT_PROBE) name their own list with three more imports; the default is the shipping list
HOLDER_JSON ?= $(SRC)/tcpip_holder.json
$(OUT)/TCPIPHolder.pef: $(OUT)/tcpip_holder.ppc.o $(HOLDER_JSON)
	sed 's#build/otmod/#$(OUT)/#g' $(HOLDER_JSON) > $(OUT)/tcpip_holder.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/tcpip_holder.json
$(OUT)/TCPIPHolder.bin: $(OUT)/TCPIPHolder.pef
	$(MKCFMAPP) $< --name TCPIPHolder --creator TCPh --size-kb $(HOLDER_KB) --size-flags $(HOLDER_FLAGS) --out $@
# NetPriv (round 25, net29): the five private calls + HOLDER_STATE against a peer on the closed network.
$(OUT)/netpriv.ppc.o: $(SRC)/netpriv.c $(SRC)/dnrcalls.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetPriv.pef: $(OUT)/netpriv.ppc.o $(SRC)/netpriv.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netpriv.json > $(OUT)/netpriv.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netpriv.json
$(OUT)/NetPriv.bin: $(OUT)/NetPriv.pef
	$(MKCFMAPP) $< --name NetCalls --creator NPrv --size-kb 192 --out $@
NETLOOP_DEFS := $(if $(NETLOOP_PHASES),-DNETLOOP_PHASES=$(NETLOOP_PHASES)) $(if $(NETLOOP_FINAL_WAIT),-DNETLOOP_FINAL_WAIT=$(NETLOOP_FINAL_WAIT)u) $(if $(NETLOOP_BULK),-DNETLOOP_BULK=$(NETLOOP_BULK)u) $(if $(NETLOOP_CLOSELAB_VARIANTS),-DNETLOOP_CLOSELAB_VARIANTS=$(NETLOOP_CLOSELAB_VARIANTS)) $(if $(NETLOOP_CLOSELAB_ROUNDS),-DNETLOOP_CLOSELAB_ROUNDS=$(NETLOOP_CLOSELAB_ROUNDS))
STATSDEF   := $(if $(filter 1,$(STATS)),-DNET_LWIP_STATS)
# DEBUG_LINES=1 (the default of this test makefile) compiles the debugger output (OTMOD_DEBUG_LINES) into the module, the holder and the configurator; the SHIPPED build uses DEBUG_LINES=0 and prints nothing (owner decision 2026-12-25: no address or name leaves the machine in any form).
DEBUG_LINES ?= 1
DEBUGDEF   := $(if $(filter 1,$(DEBUG_LINES)),-DOTMOD_DEBUG_LINES,-fno-reorder-functions)
PPC_CFLAGS := $(PPC_ARCH) -mbig-endian -mcpu=601 -msoft-float -maix-struct-return -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic \
              -ffreestanding -fno-builtin -fno-jump-tables -fno-asynchronous-unwind-tables -fno-unwind-tables -O2 -std=c99 -Wall -Wextra -Werror $(PROFDEF) $(QUOTADEF) $(STATSDEF) $(LOGALLDEF) $(DEBUGDEF) \
              -I$(CURDIR)/$(SRC) -I$(CURDIR)/$(STACK) -I$(CURDIR)/$(PORT)/freestanding -I$(CURDIR)/$(PORT) -I$(CURDIR)/$(TPI) -I$(CURDIR)/$(DLPI) -I$(abspath $(LWIP))/src/include
ELF2PEF    := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/elf2pef
MKCFMAPP   := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/mkcfmapp

LWIP_SRC := \
  core/def core/dns core/inet_chksum core/init core/ip core/mem core/memp core/netif core/pbuf \
  core/stats core/sys core/tcp core/tcp_in core/tcp_out core/timeouts core/udp \
  core/ipv4/acd core/ipv4/dhcp core/ipv4/etharp core/ipv4/icmp core/ipv4/ip4 core/ipv4/ip4_addr \
  core/ipv4/ip4_frag netif/ethernet
LWIP_OBJ := $(addprefix $(OUT)/lwip/,$(addsuffix .o,$(LWIP_SRC)))
PORT_OBJ := $(addprefix $(OUT)/port/,$(addsuffix .o,net_siphash net_port_rand port_sys port_copland_time net_libc))
NS_OBJ   := $(addprefix $(OUT)/stack/,$(addsuffix .o,ns_core ns_handles ns_tcp ns_udp ns_eth ns_dhcp ns_dns ns_ping))
TPI_OBJ  := $(addprefix $(OUT)/tpi/,$(addsuffix .o,tpi_msg tpi_opt tpi))
DLPI_OBJ := $(addprefix $(OUT)/dlpi/,$(addsuffix .o,dlpi ethlink))
GLUE_OBJ := $(addprefix $(OUT)/glue/,$(addsuffix .o,otmod_core otmod_os_ot otmod_libc)) $(DLPI_OBJ)
COMMON   := $(LWIP_OBJ) $(PORT_OBJ) $(NS_OBJ) $(TPI_OBJ) $(GLUE_OBJ)
HDRS     := $(wildcard $(SRC)/*.h $(STACK)/*.h $(TPI)/*.h $(PORT)/*.h $(DLPI)/*.h) $(LWIP_STAMP)

all: $(OUT)/OTModl_tcp.bin $(OUT)/OTModl_udp.bin $(OUT)/OTModl_rawip.bin $(OUT)/OTModl_dnr.bin $(OUT)/OTNetStackLib.bin $(OUT)/OTNetConfiguratorLib.bin $(OUT)/NetLoop.bin $(OUT)/NetQuit.bin $(OUT)/NetPorts.bin $(OUT)/NetDlpi.bin $(OUT)/NetDlpiC.bin $(OUT)/NetEcho.bin $(OUT)/NetUp.bin $(OUT)/NetNames.bin $(OUT)/OTInetClientLib.bin $(OUT)/NetColdRead.bin $(OUT)/TCPIPHolder.bin $(OUT)/NetPriv.bin $(OUT)/NetChk.bin $(OUT)/NetBye.bin

$(LWIP)/src/%: $(LWIP_STAMP) ;
.SECONDARY:
$(LWIP_STAMP): $(LWIP_PATCHES) $(LWIP_PRISTINE)/MANIFEST.sha256
	cd $(LWIP_PRISTINE) && sha256sum -c --quiet MANIFEST.sha256
	$(RM) -r $(LWIP)
	mkdir -p $(LWIP)
	cp -a $(LWIP_PRISTINE)/. $(LWIP)/
	@set -e; for p in $(LWIP_PATCHES); do \
	  echo "  apply $$(basename $$p)"; \
	  patch -p1 -F0 --no-backup-if-mismatch -s -d $(LWIP) < $$p; \
	done; \
	if find $(LWIP) -name '*.rej' -o -name '*.orig' | grep -q .; then echo "otmod.mk: reject files found"; exit 1; fi
	@for p in $(LWIP_PATCHES); do basename $$p; done > $@
	@(cd $(LWIP)/src && find . -type f | LC_ALL=C sort | xargs sha256sum | sha256sum) > $(LWIP)/.treehash

# fails if the copy is not the pristine tree plus ALL the patches, or if a lwIP object is missing or older than its patched source
check-lwip: $(addprefix $(OUT)/lwip/,$(addsuffix .o,$(LWIP_SRC)))
	@set -e; \
	[ "$$(cat $(LWIP_STAMP))" = "$$(for p in $(LWIP_PATCHES); do basename $$p; done)" ] || { echo "check-lwip: the copy does not carry every patch"; exit 1; }; \
	[ "$$(cd $(LWIP)/src && find . -type f | LC_ALL=C sort | xargs sha256sum | sha256sum)" = "$$(cat $(LWIP)/.treehash)" ] || { echo "check-lwip: the patched copy was changed after the patches were applied"; exit 1; }; \
	[ "$$(cd $(LWIP_PRISTINE)/src && find . -type f | LC_ALL=C sort | xargs sha256sum | sha256sum)" != "$$(cat $(LWIP)/.treehash)" ] || { echo "check-lwip: the copy equals the pristine tree"; exit 1; }; \
	if cmp -s $(LWIP_PRISTINE)/src/core/dns.c $(LWIP)/src/core/dns.c; then echo "check-lwip: dns.c is pristine"; exit 1; fi; \
	for s in $(LWIP_SRC); do f=$(LWIP)/src/$$s.c; o=$(OUT)/lwip/$$s.o; \
	  [ -f $$o ] || { echo "check-lwip: $$o missing"; exit 1; }; \
	  if [ $$f -nt $$o ]; then echo "check-lwip: $$s.o is older than its patched source"; exit 1; fi; done; \
	echo "check-lwip: OK, $(words $(LWIP_SRC)) lwIP objects built from $(LWIP) ($(words $(LWIP_PATCHES)) patches)"
.PHONY: check-lwip

$(OUT)/lwip/%.o: $(LWIP)/src/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $< -o $@
$(OUT)/port/%.o: $(PORT)/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $< -o $@
$(OUT)/stack/%.o: $(STACK)/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $< -o $@
$(OUT)/tpi/%.o: $(TPI)/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $< -o $@
$(OUT)/dlpi/%.o: $(DLPI)/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $< -o $@
$(OUT)/glue/%.o: $(SRC)/%.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $< -o $@

# one module = the common objects + otmod_mod.c compiled for that name, merged into ONE relocatable (elf2pef takes one ELF)
$(OUT)/otmod_mod_%.o: $(SRC)/otmod_mod.c $(HDRS)
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -DOTMOD_IS_$(shell echo $* | tr a-z A-Z) -c $< -o $@
# ROUND 11 (shared core, design decision R1, see design note ETHERNET_PLAN): the stack, lwIP, TPI, DLPI and the glue are ONE library fragment, OTNetStackLib; the three module fragments are thin
# (streamtab + the calls into the library), the way Apple's AppleTalk modules (OTModl$ddp ...) import their shared OTATalkFamilyLib / OTGlobalLib.
$(OUT)/otmod_lib.ppc.o: $(COMMON)
	$(PPC_LD) -m elf32ppc -r -o $@ $^
$(OUT)/OTNetStackLib.pef: $(OUT)/otmod_lib.ppc.o $(SRC)/otmod_lib.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/otmod_lib.json > $(OUT)/otmod_lib.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/otmod_lib.json
$(OUT)/OTNetStackLib.bin: $(OUT)/OTNetStackLib.pef
	$(MKCFMAPP) $< --name OTNetStackLib --library --out $@
$(OUT)/otmod_%.ppc.o: $(OUT)/otmod_mod_%.o
	cp $< $@
$(OUT)/OTModl_%.pef: $(OUT)/otmod_%.ppc.o $(SRC)/otmod_%.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/otmod_$*.json > $(OUT)/otmod_$*.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/otmod_$*.json
$(OUT)/OTModl_%.bin: $(OUT)/OTModl_%.pef
	$(MKCFMAPP) $< --name 'OTModl$$$*' --library --out $@

# the configurator library (claims tcp/udp/rawip/dnr/nettest; see net_configurator.c) and the test program NetLoop (netloop.c)
$(OUT)/net_configurator.ppc.o: $(SRC)/net_configurator.c $(SRC)/net_cfg_names.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/OTNetConfiguratorLib.pef: $(OUT)/net_configurator.ppc.o $(SRC)/net_configurator.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/net_configurator.json > $(OUT)/net_configurator.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/net_configurator.json
$(OUT)/OTNetConfiguratorLib.bin: $(OUT)/OTNetConfiguratorLib.pef
	$(MKCFMAPP) $< --name OTNetConfiguratorLib --library --out $@
$(OUT)/netloop.ppc.o: $(SRC)/netloop.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NETLOOP_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetLoop.pef: $(OUT)/netloop.ppc.o $(SRC)/netloop.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netloop.json > $(OUT)/netloop.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netloop.json
$(OUT)/NetLoop.bin: $(OUT)/NetLoop.pef
	$(MKCFMAPP) $< --name NetLoop --creator NLop --size-kb 256 --out $@

$(OUT)/netquit.ppc.o: $(SRC)/netquit.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetQuit.pef: $(OUT)/netquit.ppc.o $(SRC)/netquit.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netquit.json > $(OUT)/netquit.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netquit.json
$(OUT)/NetQuit.bin: $(OUT)/NetQuit.pef
	$(MKCFMAPP) $< --name NetQuit --creator NQut --size-kb 128 --out $@

$(OUT)/netports.ppc.o: $(SRC)/netports.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetPorts.pef: $(OUT)/netports.ppc.o $(SRC)/netports.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netports.json > $(OUT)/netports.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netports.json
$(OUT)/NetPorts.bin: $(OUT)/NetPorts.pef
	$(MKCFMAPP) $< --name NetPorts --creator NPrt --size-kb 128 --out $@

$(OUT)/netdlpi.ppc.o: $(SRC)/netdlpi.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetDlpi.pef: $(OUT)/netdlpi.ppc.o $(SRC)/netdlpi.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netdlpi.json > $(OUT)/netdlpi.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netdlpi.json
$(OUT)/NetDlpi.bin: $(OUT)/NetDlpi.pef
	$(MKCFMAPP) $< --name NetDlpi --creator NDlp --size-kb 128 --out $@

$(OUT)/netdlpic.ppc.o: $(SRC)/netdlpic.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetDlpiC.pef: $(OUT)/netdlpic.ppc.o $(SRC)/netdlpic.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netdlpic.json > $(OUT)/netdlpic.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netdlpic.json
$(OUT)/NetDlpiC.bin: $(OUT)/NetDlpiC.pef
	$(MKCFMAPP) $< --name NetDlpiC --creator NDlC --size-kb 128 --out $@

# Test-program result reporting (netresult.h / nr_report; TEST PROGRAMS ONLY, never in a shipping PEF): NR_ALL=1 builds NetEcho, NetR2/R3/R5 and NetNames with -DNR_REPORT=1 and
# adds the imports nr_report needs to their manifests (nr_imports.sh); without NR_ALL every rule below is exactly what it was.  NetEchoP (NE_PANEL) and NetEchoS (NE_SLOW) are
# always report builds.  The out dir for these is build/net_work/otmod61 (OUT_DIR=../net_work/otmod61/obj).
NR_DEFS   := $(if $(NR_ALL),-DNR_REPORT=1,)
NR_FILTER := $(if $(NR_ALL),| sh $(SRC)/nr_imports.sh,)
$(OUT)/netecho.ppc.o: $(SRC)/netecho.c $(SRC)/netresult.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NE_DEFS) $(NR_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetEcho.pef: $(OUT)/netecho.ppc.o $(SRC)/netecho.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netecho.json $(NR_FILTER) > $(OUT)/netecho.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netecho.json
$(OUT)/NetEcho.bin: $(OUT)/NetEcho.pef
	$(MKCFMAPP) $< --name NetEcho --creator NEch --size-kb 128 --out $@
# NetEchoP = NE_PANEL (connection held open after the echoes, result reported first), NetEchoS = NE_SLOW (slow-peer send), both with nr_report
define NE_VARIANT
$$(OUT)/netecho$(1).ppc.o: $$(SRC)/netecho.c $$(SRC)/netresult.h
	@mkdir -p $$(dir $$@)
	$$(PPC_CC) $$(PPC_CFLAGS) $(2) -DNR_REPORT=1 -c $$(CURDIR)/$$< -o $$(CURDIR)/$$@
$$(OUT)/NetEcho$(1).pef: $$(OUT)/netecho$(1).ppc.o $$(SRC)/netecho.json $$(SRC)/nr_imports.sh
	sed 's#build/otmod/netecho.ppc.o#$$(OUT)/netecho$(1).ppc.o#; s#build/otmod/NetEcho.pef#$$(OUT)/NetEcho$(1).pef#' $$(SRC)/netecho.json | sh $$(SRC)/nr_imports.sh > $$(OUT)/netecho$(1).json
	cd $$(CURDIR) && $$(ELF2PEF) $$(OUT)/netecho$(1).json
$$(OUT)/NetEcho$(1).bin: $$(OUT)/NetEcho$(1).pef
	$$(MKCFMAPP) $$< --name NetEcho$(1) --creator NEc$(1) --size-kb 128 --out $$@
endef
$(eval $(call NE_VARIANT,P,-DNE_PANEL=1))
$(eval $(call NE_VARIANT,S,-DNE_SLOW=1))

$(OUT)/nettr2.ppc.o: $(SRC)/nettr.c $(SRC)/netresult.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -DNT_SCEN=2 $(NR_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetR2.pef: $(OUT)/nettr2.ppc.o $(SRC)/nettr.json.in
	sed 's#build/otmod/#$(OUT)/#g; s#@N@#2#g' $(SRC)/nettr.json.in $(NR_FILTER) > $(OUT)/nettr2.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/nettr2.json
$(OUT)/NetR2.bin: $(OUT)/NetR2.pef
	$(MKCFMAPP) $< --name NetR2 --creator NTR2 --size-kb 128 --out $@
$(OUT)/nettr3.ppc.o: $(SRC)/nettr.c $(SRC)/netresult.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -DNT_SCEN=3 $(NR_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetR3.pef: $(OUT)/nettr3.ppc.o $(SRC)/nettr.json.in
	sed 's#build/otmod/#$(OUT)/#g; s#@N@#3#g' $(SRC)/nettr.json.in $(NR_FILTER) > $(OUT)/nettr3.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/nettr3.json
$(OUT)/NetR3.bin: $(OUT)/NetR3.pef
	$(MKCFMAPP) $< --name NetR3 --creator NTR3 --size-kb 128 --out $@
$(OUT)/nettr5.ppc.o: $(SRC)/nettr.c $(SRC)/netresult.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -DNT_SCEN=5 $(NR_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetR5.pef: $(OUT)/nettr5.ppc.o $(SRC)/nettr.json.in
	sed 's#build/otmod/#$(OUT)/#g; s#@N@#5#g' $(SRC)/nettr.json.in $(NR_FILTER) > $(OUT)/nettr5.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/nettr5.json
$(OUT)/NetR5.bin: $(OUT)/NetR5.pef
	$(MKCFMAPP) $< --name NetR5 --creator NTR5 --size-kb 128 --out $@
$(OUT)/nettpK.ppc.o: $(SRC)/nettp.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -DNT_KEEP=1 -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetPanelK.pef: $(OUT)/nettpK.ppc.o $(SRC)/nettp.json.in
	sed 's#build/otmod/#$(OUT)/#g; s#@N@#K#g' $(SRC)/nettp.json.in > $(OUT)/nettpK.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/nettpK.json
$(OUT)/NetPanelK.bin: $(OUT)/NetPanelK.pef
	$(MKCFMAPP) $< --name NetPanelK --creator NPnK --size-kb 128 --out $@
$(OUT)/nettpR.ppc.o: $(SRC)/nettp.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -DNT_KEEP=0 -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetPanelR.pef: $(OUT)/nettpR.ppc.o $(SRC)/nettp.json.in
	sed 's#build/otmod/#$(OUT)/#g; s#@N@#R#g' $(SRC)/nettp.json.in > $(OUT)/nettpR.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/nettpR.json
$(OUT)/NetPanelR.bin: $(OUT)/NetPanelR.pef
	$(MKCFMAPP) $< --name NetPanelR --creator NPnR --size-kb 128 --out $@
nettp: $(OUT)/NetPanelK.bin $(OUT)/NetPanelR.bin
.PHONY: nettp

$(OUT)/nettb.ppc.o: $(SRC)/nettb.c $(CURDIR)/source/copland/system/tcpip_backend.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NETBK_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetBackend.pef: $(OUT)/nettb.ppc.o $(SRC)/nettb.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/nettb.json > $(OUT)/nettb.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/nettb.json
$(OUT)/NetBackend.bin: $(OUT)/NetBackend.pef
	$(MKCFMAPP) $< --name NetBackend --creator NBkd --size-kb 128 --out $@

# NetEntropyProbe (round 35, test program): the holder driven through the real glue while the host harness types (NETEP_DEFS=-DNETEP_KILLED=1 for the killed-holder variant)
$(OUT)/nettep.ppc.o: $(SRC)/nettep.c $(CURDIR)/source/copland/system/tcpip_backend.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NETEP_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetEntropyProbe.pef: $(OUT)/nettep.ppc.o $(SRC)/nettep.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/nettep.json > $(OUT)/nettep.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/nettep.json
$(OUT)/NetEntropyProbe.bin: $(OUT)/NetEntropyProbe.pef
	$(MKCFMAPP) $< --name NetEntropyProbe --creator NEPb --size-kb 128 --out $@

nettr: $(OUT)/NetR2.bin $(OUT)/NetR3.bin $(OUT)/NetR5.bin
.PHONY: nettr

$(OUT)/netup.ppc.o: $(SRC)/netup.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NETUP_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetUp.pef: $(OUT)/netup.ppc.o $(SRC)/netup.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netup.json > $(OUT)/netup.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netup.json
$(OUT)/NetUp.bin: $(OUT)/NetUp.pef
	$(MKCFMAPP) $< --name NetUp --creator NUp_ --size-kb 128 --out $@

# NetUp10: the same program as NetUp, built for ten on/off cycles with 8 s off between them (own name + creator, so it does not clash with NetUp on one volume).
# NOT part of `all`: make -f source/copland/net/otmod/otmod.mk OUT_DIR=<dir> <dir>/NetUp10.bin (from the repository root). NETUP10_DEFS can override the cycle count / gap.
NETUP10_DEFS ?= -DNETUP_CYCLES=10 -DNETUP_GAP_S=8
$(OUT)/netup10.ppc.o: $(SRC)/netup.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NETUP_DEFS) $(NETUP10_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetUp10.pef: $(OUT)/netup10.ppc.o $(SRC)/netup.json
	sed 's#build/otmod/netup.ppc.o#$(OUT)/netup10.ppc.o#; s#build/otmod/NetUp.pef#$(OUT)/NetUp10.pef#' $(SRC)/netup.json > $(OUT)/netup10.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netup10.json
$(OUT)/NetUp10.bin: $(OUT)/NetUp10.pef
	$(MKCFMAPP) $< --name NetUp10 --creator NU10 --size-kb 128 --out $@

# OTInetClientLib (design decision, design note INET_DESIGN): two objects merged with ld -r (pure logic inetclient.c + glue otinetclient.c).
# -fno-tree-loop-distribute-patterns: the logic uses its own byte loops and the library has no libc (no memset/memcpy calls may appear: `nm -u` must list none).
INET_CFLAGS := $(PPC_CFLAGS) -fno-tree-loop-distribute-patterns
$(OUT)/inet/%.o: $(SRC)/%.c $(SRC)/inetclient.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(INET_CFLAGS) -c $< -o $@
$(OUT)/otinetclient.ppc.o: $(OUT)/inet/inetclient.o $(OUT)/inet/otinetclient.o
	$(PPC_LD) -m elf32ppc -r -o $@ $^
$(OUT)/OTInetClientLib.pef: $(OUT)/otinetclient.ppc.o $(SRC)/otinetclient.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/otinetclient.json > $(OUT)/otinetclient.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/otinetclient.json
$(OUT)/OTInetClientLib.bin: $(OUT)/OTInetClientLib.pef
	$(MKCFMAPP) $< --name OTInetClientLib --library --out $@

# NetNames: the live test of OTInetClientLib (name lookups); imports OTInetClientLib (see netnames.json). NN_DEFS e.g. "-DNN_SILENT=1"
$(OUT)/netnames.ppc.o: $(SRC)/netnames.c $(SRC)/inetclient.h $(SRC)/netresult.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NN_DEFS) $(NR_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetNames.pef: $(OUT)/netnames.ppc.o $(SRC)/netnames.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netnames.json $(NR_FILTER) > $(OUT)/netnames.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netnames.json
$(OUT)/NetNames.bin: $(OUT)/NetNames.pef
	$(MKCFMAPP) $< --name NetNames --creator NNms --size-kb 128 --out $@

# net54 test programs (2026-12-26; never shipped, not in SHIP_NAMES, not installed by any goldenpatch operation):
#   NetChk = "does the network still work?" (TCP echo of 100 bytes over the network the TCP/IP Holder switched on)
#   NetBye = sends data while it quits (netbye_logic.h has the state machine and a host test: tests/unit/test_netbye_host.c). NB_DEFS e.g. "-DNB_TOTAL=65536u -DNB_DELAY_TICKS=10u"
$(OUT)/netchk.ppc.o: $(SRC)/netchk.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetChk.pef: $(OUT)/netchk.ppc.o $(SRC)/netchk.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netchk.json > $(OUT)/netchk.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netchk.json
$(OUT)/NetChk.bin: $(OUT)/NetChk.pef
	$(MKCFMAPP) $< --name NetChk --creator NChk --size-kb 128 --out $@
$(OUT)/netbye.ppc.o: $(SRC)/netbye.c $(SRC)/netbye_logic.h
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(NB_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetBye.pef: $(OUT)/netbye.ppc.o $(SRC)/netbye.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netbye.json > $(OUT)/netbye.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netbye.json
$(OUT)/NetBye.bin: $(OUT)/NetBye.pef
	$(MKCFMAPP) $< --name NetBye --creator NBye --size-kb 128 --out $@

report: all
	$(PPC_SIZE) -t $(OUT)/otmod_tcp.ppc.o
	ls -l $(OUT)/*.pef $(OUT)/*.bin
	nm -u $(OUT)/otmod_tcp.ppc.o

# The SHIPPED set: the eight files the network install of goldenpatch (network_libraries_install) puts on a disk. Only with
# DEBUG_LINES=0 and in a build folder of its own (an object is not rebuilt when only the flag changes): the main Makefile's
# net-ship target runs `$(MAKE) -f source/copland/net/otmod/otmod.mk OUT_DIR=build/net_ship DEBUG_LINES=0 ship` and copies the
# eight .pef files to build/pef. SOURCE_DATE_EPOCH (set there) makes the PEF time stamp, so the bytes can be pinned.
SHIP_NAMES := OTNetConfiguratorLib OTNetStackLib OTInetClientLib OTModl_tcp OTModl_udp OTModl_rawip OTModl_dnr TCPIPHolder
ship: $(addprefix $(OUT)/,$(addsuffix .pef,$(SHIP_NAMES)))
	@[ "$(DEBUG_LINES)" = "0" ] || { echo "otmod.mk ship: DEBUG_LINES=0 is required (this would be a test build)"; exit 1; }
.PHONY: all report ship
.SECONDARY:

# NetColdRead (round 22, net28): measurement of cold 512-byte reads with and without the no-cache bit, READ ONLY (no write call is imported). CR_DEFS e.g. "-DCR_PATH=..."
$(OUT)/netcoldread.ppc.o: $(SRC)/netcoldread.c
	@mkdir -p $(dir $@)
	$(PPC_CC) $(PPC_CFLAGS) $(CR_DEFS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(OUT)/NetColdRead.pef: $(OUT)/netcoldread.ppc.o $(SRC)/netcoldread.json
	sed 's#build/otmod/#$(OUT)/#g' $(SRC)/netcoldread.json > $(OUT)/netcoldread.json
	cd $(CURDIR) && $(ELF2PEF) $(OUT)/netcoldread.json
$(OUT)/NetColdRead.bin: $(OUT)/NetColdRead.pef
	$(MKCFMAPP) $< --name NetColdRead --creator CRrd --size-kb 128 --out $@
