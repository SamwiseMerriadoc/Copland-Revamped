# Copland OS — Reverse Engineering, Emulation & Restoration Root Makefile
# Supports Debian, Fedora, and Windows (GNU Make / CMake) workflows.

SHELL        := /bin/bash
BUILD_DIR    ?= build
BUILD_TYPE   ?= Release
JOBS         ?= $(shell nproc 2>/dev/null || echo 4)

CMAKE        := cmake
# Every cmake call that touches the build tree takes this lock (where flock exists): with make -j the host-tool rule, `build`,
# `configure` and the other targets would otherwise run cmake in the same tree at once, and one of them then failed with
# "No rule to make target tools/host/libcoplandhost.a" (cst-guest) or without elf2pef (toolchain-eq).
CMAKE_LOCK   = $(if $(shell command -v flock 2>/dev/null),flock $(CURDIR)/$(BUILD_DIR)/.cmake.lock )
CTEST        := ctest
PYTHON       := python3
ifneq ($(shell command -v powerpc-linux-gnu-gcc 2>/dev/null),)
PPC_CC       ?= powerpc-linux-gnu-gcc
PPC_ARCH     ?=
else ifneq ($(shell command -v powerpc64-linux-gnu-gcc 2>/dev/null),)
PPC_CC       ?= powerpc64-linux-gnu-gcc
PPC_ARCH     ?= -m32
else
PPC_CC       ?= powerpc-linux-gnu-gcc
PPC_ARCH     ?=
endif
# elf2pef: the C99 port on libcoplandhost (ADR-0009 Phase 2), built by CMake. The Python original
# (tools/binary-analysis/elf2pef.py) stays as the reference for `make toolchain-eq` until Phase 5.
ELF2PEF      := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/elf2pef
MKCFMAPP     := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/mkcfmapp
PEFDUMP      := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/pefdump
# m68k tools (68K toolchain Phase 1, B4): GNU binutils from the host's cross package
# (binutils-m68k-linux-gnu); empty when it is not installed. Scripts fall back to the Podman image.
M68K_PREFIX  ?= m68k-linux-gnu-
M68K_AS      ?= $(shell command -v $(M68K_PREFIX)as 2>/dev/null)
M68K_LD      ?= $(shell command -v $(M68K_PREFIX)ld 2>/dev/null)
M68K_OBJCOPY ?= $(shell command -v $(M68K_PREFIX)objcopy 2>/dev/null)
M68K_NM      ?= $(shell command -v $(M68K_PREFIX)nm 2>/dev/null)
M68K_OBJDUMP ?= $(shell command -v $(M68K_PREFIX)objdump 2>/dev/null)
# Generated 68K stub headers (68K toolchain Phase 2; owner decision 2026-12-19, option (a)): each
# source/copland/system/m68k/*.s is assembled with the m68k binutils above and turned into a C
# header by stub2h under $(M68K_GEN_DIR), never committed. 68kExceptionVectors.pef includes them, so
# it is built only when as, objcopy and nm are all present; otherwise `make pef` prints a loud SKIP.
M68K_GEN_DIR := $(BUILD_DIR)/gen/m68k
M68K_ASFLAGS := -m68020 --register-prefix-optional
M68K_TOOLS   := $(and $(M68K_AS),$(M68K_OBJCOPY),$(M68K_NM))
# tests/m68k_toolchain/build.sh (make m68k-rt) links and checks the program too.
M68K_RT_TOOLS := $(and $(M68K_TOOLS),$(M68K_LD),$(M68K_OBJDUMP))
STUB2H       := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/stub2h
M68K_STUB_HEADERS := $(addprefix $(M68K_GEN_DIR)/,pack7_stub.h sound_dispatch_stub.h fixmath_stubs.h \
                     resfork_stubs.h layer_dispatch_stub.h)
PPC_CFLAGS   := $(PPC_ARCH) -mbig-endian -mcpu=601 -msoft-float -maix-struct-return \
                -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding \
                -O2 -std=c99 -Wall -Wextra -Werror -I$(CURDIR)/include/copland

PEF_DIR      := $(BUILD_DIR)/pef
PEF_TARGETS  := \
	$(PEF_DIR)/PageAllocator.pef \
	$(PEF_DIR)/PoolAllocator.pef \
	$(PEF_DIR)/ServerMgr.pef \
	$(PEF_DIR)/ProcessServer.pef \
	$(PEF_DIR)/BlockStorageServer_D11E4.pef \
	$(PEF_DIR)/FrameBufferServer.pef \
	$(PEF_DIR)/DeviceManagerServer.pef \
	$(PEF_DIR)/LocalDiagnostics.pef \
	$(PEF_DIR)/B2S_Drivers.pef \
	$(PEF_DIR)/BSUSBMassStorage.pef \
	$(PEF_DIR)/BSDiskRest.pef \
	$(PEF_DIR)/BSRAMDisk.pef \
	$(PEF_DIR)/BSPCPar.pef \
	$(PEF_DIR)/BSPCSubStore.pef \
	$(PEF_DIR)/BSPCVolPar.pef \
	$(PEF_DIR)/BSPCVolStore.pef \
	$(PEF_DIR)/RAMDisk.pef \
	$(PEF_DIR)/RAMDiskServer.pef \
	$(PEF_DIR)/NameRegistryServer.pef \
	$(PEF_DIR)/HFSFileSystem.pef \
	$(PEF_DIR)/CodeFragmentServer.pef \
	$(PEF_DIR)/GestaltHardware.pef \
	$(PEF_DIR)/DebuggerSwitch.pef \
	$(PEF_DIR)/AwacsGCPlugIn.pef \
	$(PEF_DIR)/SoundFPI.pef \
	$(PEF_DIR)/SoundInput.pef \
	$(PEF_DIR)/PowerDebugger.pef \
	$(PEF_DIR)/InputDevices.pef \
	$(PEF_DIR)/CursorDevices.pef \
	$(PEF_DIR)/Power.pef \
	$(PEF_DIR)/Start.pef \
	$(PEF_DIR)/PowerServer.pef \
	$(PEF_DIR)/SoundsMonitors.pef \
	$(PEF_DIR)/Energy.pef \
	$(PEF_DIR)/PlaceholderPanels.pef \
	$(PEF_DIR)/ExtensionsManager.pef \
	$(PEF_DIR)/ControlPanelsStartup.pef \
	$(PEF_DIR)/ShutdownHelper.pef \
	$(PEF_DIR)/SleepHelper.pef \
	$(PEF_DIR)/OpenCarbon.pef \
	$(PEF_DIR)/OpenCarbonNetworking.pef \
	$(PEF_DIR)/templates/ExamplePanel.pef \
	$(PEF_DIR)/templates/ExampleHelper.pef \
	$(PEF_DIR)/ResourceDecompressLimits.bin
ifneq ($(M68K_TOOLS),)
PEF_TARGETS  += $(PEF_DIR)/68kExceptionVectors.pef
endif
PEF_TARGETS  += $(PEF_DIR)/MousePanel.pef $(PEF_DIR)/GeneralControls.pef
PEF_TARGETS  += $(PEF_DIR)/ShutdownWarning.pef
PEF_TARGETS  += $(PEF_DIR)/StartupDiskPanel.pef
PEF_TARGETS  += $(PEF_DIR)/NumbersPanel.pef
PEF_TARGETS  += $(PEF_DIR)/TCPIPPanel.pef
PEF_TARGETS  += $(PEF_DIR)/LauncherPanel.pef $(PEF_DIR)/ColorSyncPanel.pef
PEF_TARGETS  += $(PEF_DIR)/ControlStrip.pef $(PEF_DIR)/ControlStripHelper.pef $(PEF_DIR)/ControlStripPanel.pef
PEF_TARGETS  += $(PEF_DIR)/ControlStripSound.pef $(PEF_DIR)/ControlStripDisplay.pef
PEF_TARGETS  += $(PEF_DIR)/DateTimePanel.pef $(PEF_DIR)/KeyboardPanel.pef $(PEF_DIR)/MemoryPanel.pef
PEF_TARGETS  += $(PEF_DIR)/FileSyncPanel.pef
PEF_TARGETS  += $(PEF_DIR)/AppearancePanel.pef
PEF_TARGETS  += $(PEF_DIR)/MapPanel.pef
PEF_TARGETS  += $(PEF_DIR)/EasyAccessPanel.pef
PEF_TARGETS  += $(PEF_DIR)/InternetConfig.pef $(PEF_DIR)/InternetPanel.pef
PEF_TARGETS  += $(PEF_DIR)/FontSyncPanel.pef $(PEF_DIR)/QuickTimePanel.pef
PEF_TARGETS  += $(PEF_DIR)/AppleMenuOptions.pef $(PEF_DIR)/AppleMenuOptionsPanel.pef
PEF_TARGETS  += $(PEF_DIR)/ThemingStudio.pef
PEF_TARGETS  += $(PEF_DIR)/Viewer.pef

.PHONY: help configure build release debug pef clean test test-unit cst-guest \
        test-integration test-regression format lint check check-min run docs info toolchain-eq elf2pef-eq pack-runs templates \
        wss-corpus wss-links wss-r m68k-guest-headers check68k m68k-rt

help:
	@echo "Copland OS Build & Verification Targets:"
	@echo "  make configure         Configure CMake host build ($(BUILD_DIR)/$(BUILD_TYPE))"
	@echo "  make build             Build host libraries/tests and PPC601 PEF modules (if cross-GCC installed)"
	@echo "  make release           Configure & build host Release target"
	@echo "  make debug             Configure & build host Debug target"
	@echo "  make pef               Cross-compile all $(words $(PEF_TARGETS)) Copland PowerPC 601 CFM PEF binaries"
	@echo "  make test              Run available automated tests (unit)"
	@echo "  make test-unit         Run host C99 unit tests via CTest"
	@echo "  make test-integration  Syntax-check integration harness scripts (py_compile)"
	@echo "  make test-regression   Verify Alpha/Beta regression suite prerequisites"
	@echo "  make format            Check formatting tool availability (clang-format)"
	@echo "  make lint              Python syntax check (py_compile); MSVC C4310, C4005, C4389, C4702 in C (check_msvc_casts.sh)"
	@echo "  make toolchain-eq      ADR-0009 gate: C99 elf2pef/mkcfmapp/pefdump vs the Python, identical"
	@echo "  make elf2pef-eq        elf2pef old (OLD_REF) vs current: every built PEF byte-identical (needs make pef first)"
	@echo "  make check             Run configure, build, test-unit, enduser-check, lint, check68k, cst-guest, m68k-rt,"
	@echo "                         toolchain-eq, sdk-templates, docs"
	@echo "  make enduser-check     End-user disks by the Power Patcher's own route (loud SKIP without local files)"
	@echo "  make check-min         Reduced gate for non-reference hosts: build, test-unit, lint, check68k, docs"
	@echo "                         (cst-guest and toolchain-eq are reported as a loud SKIP, not run)"
	@echo "  make pack-runs         Pack disk images + big logs of runs >= PACK_DAYS (3) days old, verified, lossless"
	@echo "  make run               Show DingusPPC Copland boot invocation instructions"
	@echo "  make docs              Check every Markdown link and #anchor (C99 mdlinkcheck)"
	@echo "  make wss-corpus        WSS corpus: check the local program copies (assets/corpus/) and the"
	@echo "                         bundled programs on WSS_GOLDEN against tests/wss/corpus/manifest.tsv"
	@echo "  make wss-links         WS-L link closure: each program's imports against every current golden"
	@echo "                         (WSS_GOLDENS); the predicted loader result must match the manifest"
	@echo "  make wss-r             WS-R resource fuzzing on file open: emulator, each machine in"
	@echo "                         WSR_MACHINES in turn (about 10 minutes each; memory gate is yours)"
	@echo "  make clean             Remove generated build/ artifacts (preserves source & research)"
	@echo "  make info              Display detected toolchain versions"

info:
	@echo "CMake:   $$($(CMAKE) --version 2>/dev/null | head -n1 || echo MISSING)"
	@echo "GCC:     $$(gcc --version 2>/dev/null | head -n1 || echo MISSING)"
	@echo "PPC GCC: $$($(PPC_CC) --version 2>/dev/null | head -n1 || echo MISSING)"
	@echo "Python:  $$($(PYTHON) --version 2>/dev/null || echo MISSING)"
	@echo "m68k as: $(if $(M68K_AS),$$($(M68K_AS) --version 2>/dev/null | head -n1),MISSING (Podman fallback))"
	@echo "m68k ld/objcopy/nm: $(if $(M68K_LD),found,MISSING) / $(if $(M68K_OBJCOPY),found,MISSING) / $(if $(M68K_NM),found,MISSING)"

configure:
	@command -v $(CMAKE) >/dev/null 2>&1 || { echo "ERROR: cmake not found"; exit 1; }
	@mkdir -p $(CURDIR)/$(BUILD_DIR)
	$(CMAKE_LOCK)$(CMAKE) -S $(CURDIR) -B $(CURDIR)/$(BUILD_DIR)/$(BUILD_TYPE) -DCMAKE_BUILD_TYPE=$(BUILD_TYPE)

build: configure
	$(CMAKE_LOCK)$(CMAKE) --build $(CURDIR)/$(BUILD_DIR)/$(BUILD_TYPE) -j$(JOBS)
	@if command -v $(PPC_CC) >/dev/null 2>&1; then \
		$(MAKE) -C $(CURDIR) pef; \
	else \
		echo "NOTE: $(PPC_CC) not found; skipping PowerPC 601 PEF cross-build."; \
	fi

release:
	$(MAKE) -C $(CURDIR) BUILD_TYPE=Release build

debug:
	$(MAKE) -C $(CURDIR) BUILD_TYPE=Debug build

# USB family: the OpenHCI plug-in, the server and USBLib, plus the test program. Three fragments; each is
# one relocatable object linked from its sources. -fno-schedule-insns: elf2pef needs the "lis" of a function
# address to stay next to its "addi" ("code_addresses").
USB_DIR  := source/copland/drivers/usb
USB_HDRS := $(wildcard include/copland/usb*.h $(USB_DIR)/*.h)
USB_PLUGIN_OBJS := $(addprefix $(PEF_DIR)/,ohci_core.ppc.o usb_ohci_table.ppc.o usb_ohci_d11e4.ppc.o usb_tvector.ppc.o)
USB_SERVER_OBJS := $(addprefix $(PEF_DIR)/,usb_core.ppc.o usb_proxy.ppc.o usb_server.ppc.o usb_server_d11e4.ppc.o usb_tvector.ppc.o)
USB_LIB_OBJS    := $(addprefix $(PEF_DIR)/,usb_lib.ppc.o usb_lib_d11e4.ppc.o)
USB_PRINTER_OBJS := $(PEF_DIR)/usb_printer.ppc.o
USB_STORAGE_OBJS := $(addprefix $(PEF_DIR)/,usb_msc.ppc.o usb_msc_d11e4.ppc.o)
USB_OBJS := $(sort $(USB_PLUGIN_OBJS) $(USB_SERVER_OBJS) $(USB_LIB_OBJS) $(USB_PRINTER_OBJS) $(USB_STORAGE_OBJS) $(PEF_DIR)/usb_hid.ppc.o $(PEF_DIR)/usb_hid_d11e4.ppc.o)
PPC_LD ?= $(subst gcc,ld,$(PPC_CC))
PEF_TARGETS += $(PEF_DIR)/USBOHCIPlugIn.pef $(PEF_DIR)/USBServer.pef $(PEF_DIR)/USBLib.pef $(PEF_DIR)/USBPrinterLib.pef $(PEF_DIR)/USBTest.pef $(PEF_DIR)/USBPrinterTest.pef $(PEF_DIR)/USBStorage.pef $(PEF_DIR)/USBKeyboard.pef $(PEF_DIR)/USBMouse.pef

# The network files (shipping build): OTNetConfiguratorLib, OTNetStackLib, OTInetClientLib, OTModl_tcp/udp/rawip/dnr and
# TCPIPHolder, built by source/copland/net/otmod/otmod.mk with DEBUG_LINES=0 (no debugger text; the test build is
# DEBUG_LINES=1) in $(BUILD_DIR)/net_ship, then copied to $(PEF_DIR). SOURCE_DATE_EPOCH fixes the PEF time stamp, so
# the same compiler gives the same bytes: the stored copies in config/pef/canonical are these files, and their
# SHA-256 pins in tools/host/goldenpatch/stage4b.c (network_libraries_install) change with every source change; to
# refresh them: make net-ship, copy the eight files over config/pef/canonical, take the new hashes from
# `sha256sum config/pef/canonical/OT*.pef config/pef/canonical/TCPIPHolder.pef`, put them into NET_FILES.
NET_SHIP_NAMES := OTNetConfiguratorLib OTNetStackLib OTInetClientLib OTModl_tcp OTModl_udp OTModl_rawip OTModl_dnr TCPIPHolder
NET_SHIP_OUT   := $(BUILD_DIR)/net_ship
NET_SHIP_EPOCH ?= 1798000000
NET_PEF_TARGETS := $(addprefix $(PEF_DIR)/,$(addsuffix .pef,$(NET_SHIP_NAMES)))
PEF_TARGETS    += $(NET_PEF_TARGETS)
.PHONY: net-ship
# -MMD leaves a .d file beside every object: tests/net/wire/check_lwip_notice.sh --built reads the lwIP files that really go into the build from them
net-ship: $(ELF2PEF)
	SOURCE_DATE_EPOCH=$(NET_SHIP_EPOCH) $(MAKE) -f $(CURDIR)/source/copland/net/otmod/otmod.mk \
	    OUT_DIR=$(NET_SHIP_OUT) BUILD_DIR=$(BUILD_DIR) BUILD_TYPE=$(BUILD_TYPE) DEBUG_LINES=0 \
	    PPC_CC=$(PPC_CC) PPC_LD=$(PPC_LD) PPC_ARCH='$(PPC_ARCH) -MMD' ship
$(NET_PEF_TARGETS): $(PEF_DIR)/%.pef: net-ship | $(PEF_DIR)
	@cmp -s $(NET_SHIP_OUT)/otmod/$*.pef $@ || cp $(NET_SHIP_OUT)/otmod/$*.pef $@

pef: $(PEF_TARGETS)
	@echo "All $(words $(PEF_TARGETS)) PowerPC 601 CFM PEF binaries built in $(PEF_DIR)/."
ifeq ($(M68K_TOOLS),)
	@echo "=============================================================================="; \
	echo "SKIP (loud): 68kExceptionVectors.pef was NOT built. Its 68K stubs are assembled"; \
	echo "  at build time and need the m68k binutils (m68k-linux-gnu-as, -objcopy, -nm):"; \
	echo "  Fedora: binutils-m68k-linux-gnu; Debian/Ubuntu: binutils-m68k-linux-gnu."; \
	echo "=============================================================================="
endif

$(PEF_DIR):
	mkdir -p $(CURDIR)/$(PEF_DIR)

$(PEF_DIR)/usb_msc_d11e4.ppc.o: include/copland/block_storage_server_d11e4.h
$(USB_OBJS): $(PEF_DIR)/%.ppc.o: $(USB_DIR)/%.c $(USB_HDRS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables -fno-schedule-insns -fno-merge-constants -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/usb_ohci_plugin.ppc.o: $(USB_PLUGIN_OBJS)
	$(PPC_LD) -r -m elf32ppc $^ -o $@
$(PEF_DIR)/usb_server_link.ppc.o: $(USB_SERVER_OBJS)
	$(PPC_LD) -r -m elf32ppc $^ -o $@
$(PEF_DIR)/usb_lib_link.ppc.o: $(USB_LIB_OBJS)
	$(PPC_LD) -r -m elf32ppc $^ -o $@
# the Input Devices plug-in is one source built twice
$(PEF_DIR)/usb_hid_mouse.ppc.o: $(USB_DIR)/usb_hid_d11e4.c $(USB_HDRS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -DUSB_HID_MOUSE -fno-jump-tables -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables -fno-schedule-insns -fno-merge-constants -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/usb_keyboard_link.ppc.o: $(PEF_DIR)/usb_hid.ppc.o $(PEF_DIR)/usb_hid_d11e4.ppc.o
	$(PPC_LD) -r -m elf32ppc $^ -o $@
$(PEF_DIR)/usb_mouse_link.ppc.o: $(PEF_DIR)/usb_hid.ppc.o $(PEF_DIR)/usb_hid_mouse.ppc.o
	$(PPC_LD) -r -m elf32ppc $^ -o $@
$(PEF_DIR)/USBKeyboard.pef: $(PEF_DIR)/usb_keyboard_link.ppc.o config/pef/usb_keyboard.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_keyboard.json
$(PEF_DIR)/USBMouse.pef: $(PEF_DIR)/usb_mouse_link.ppc.o config/pef/usb_mouse.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_mouse.json
$(PEF_DIR)/usb_storage_link.ppc.o: $(USB_STORAGE_OBJS)
	$(PPC_LD) -r -m elf32ppc $^ -o $@
$(PEF_DIR)/usbtest.ppc.o $(PEF_DIR)/usb_printer_test.ppc.o: $(PEF_DIR)/%.ppc.o: $(USB_DIR)/%_program.c $(USB_HDRS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-builtin -fno-jump-tables -fno-tree-loop-distribute-patterns -fno-asynchronous-unwind-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/USBOHCIPlugIn.pef: $(PEF_DIR)/usb_ohci_plugin.ppc.o config/pef/usb_ohci_plugin.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_ohci_plugin.json
$(PEF_DIR)/USBServer.pef: $(PEF_DIR)/usb_server_link.ppc.o config/pef/usb_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_server.json
$(PEF_DIR)/USBLib.pef: $(PEF_DIR)/usb_lib_link.ppc.o config/pef/usb_lib.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_lib.json
$(PEF_DIR)/USBPrinterLib.pef: $(USB_PRINTER_OBJS) config/pef/usb_printer.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_printer.json
$(PEF_DIR)/USBPrinterTest.pef: $(PEF_DIR)/usb_printer_test.ppc.o config/pef/usb_printer_test.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_printer_test.json
$(PEF_DIR)/USBStorage.pef: $(PEF_DIR)/usb_storage_link.ppc.o config/pef/usb_storage.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usb_storage.json
$(PEF_DIR)/USBTest.pef: $(PEF_DIR)/usbtest.ppc.o config/pef/usbtest.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/usbtest.json
$(PEF_DIR)/page_allocator.ppc.o: source/copland/kernel/page_allocator.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/PageAllocator.pef: $(PEF_DIR)/page_allocator.ppc.o config/pef/page_allocator.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/page_allocator.json

$(M68K_GEN_DIR):
	mkdir -p $(CURDIR)/$(M68K_GEN_DIR)

# $(call m68k_stub,ARRAY,BASE[,stub2h options]): assemble the target's first prerequisite (BASE.s),
# take its .text and symbols, and write $@ (ARRAY's header) with stub2h.
define m68k_stub
	$(M68K_AS) $(M68K_ASFLAGS) -o $(CURDIR)/$(M68K_GEN_DIR)/$(2).o $(CURDIR)/$<
	$(M68K_OBJCOPY) -O binary -j .text $(CURDIR)/$(M68K_GEN_DIR)/$(2).o $(CURDIR)/$(M68K_GEN_DIR)/$(2).code
	$(M68K_NM) $(CURDIR)/$(M68K_GEN_DIR)/$(2).o > $(CURDIR)/$(M68K_GEN_DIR)/$(2).nm
	$(CURDIR)/$(STUB2H) $(1) $(CURDIR)/$(M68K_GEN_DIR)/$(2).code $(CURDIR)/$(M68K_GEN_DIR)/$(2).nm $(3) --out $(CURDIR)/$@
endef

$(M68K_GEN_DIR)/pack7_stub.h: source/copland/system/m68k/pack7_stub.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,gPack7Stub,pack7_stub)
$(M68K_GEN_DIR)/sound_dispatch_stub.h: source/copland/system/m68k/sound_dispatch_stub.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,gSoundDispatchStub,sound_dispatch_stub)
$(M68K_GEN_DIR)/fixmath_stubs.h: source/copland/system/m68k/fixmath_stubs.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,gFixMathStubs,fixmath_stubs,--rows 4)
$(M68K_GEN_DIR)/resfork_stubs.h: source/copland/system/m68k/resfork_stubs.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,gResForkStubs,resfork_stubs,--rows 4)
$(M68K_GEN_DIR)/layer_dispatch_stub.h: source/copland/system/m68k/layer_dispatch_stub.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,gLayerDispatchStub,layer_dispatch_stub)

# The CST guest's 68K test routines (const arrays; tests/b3_stress_suite/guest68k/). The guest build scripts
# (CST runner, WS-R, hw and mt probes) ask for them with `make m68k-guest-headers`.
M68K_GUEST := cst14_lin cst14_sum cst14_call cst14_ticks cst15_guarded
M68K_GUEST_HEADERS := $(M68K_GUEST:%=$(M68K_GEN_DIR)/%.h) $(M68K_GEN_DIR)/qt_open68.h
$(M68K_GEN_DIR)/cst14_%.h: tests/b3_stress_suite/guest68k/cst14_%.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,k68_$*,cst14_$*,--const)
$(M68K_GEN_DIR)/cst15_guarded.h: tests/b3_stress_suite/guest68k/cst15_guarded.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,k68_guarded,cst15_guarded,--const)
$(M68K_GEN_DIR)/qt_open68.h: tests/wss/qt/guest68k/qt_open68.s $(STUB2H) | $(M68K_GEN_DIR)
	$(call m68k_stub,k68_qt_open,qt_open68,--const)
m68k-guest-headers:
ifeq ($(M68K_TOOLS),)
	@echo "ERROR: the CST guest code needs the m68k binutils (m68k-linux-gnu-as, -objcopy, -nm;"; \
	echo "  package binutils-m68k-linux-gnu)."; exit 1
else
m68k-guest-headers: $(M68K_GUEST_HEADERS)
endif

$(PEF_DIR)/blue_box_68k_exception_vectors.ppc.o: source/copland/system/blue_box_68k_exception_vectors.c $(M68K_STUB_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -I$(CURDIR)/$(M68K_GEN_DIR) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/68kExceptionVectors.pef: $(PEF_DIR)/blue_box_68k_exception_vectors.ppc.o config/pef/blue_box_68k_exception_vectors.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/blue_box_68k_exception_vectors.json

$(PEF_DIR)/gestalt_hardware.ppc.o: source/copland/system/gestalt_hardware.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/GestaltHardware.pef: $(PEF_DIR)/gestalt_hardware.ppc.o config/pef/gestalt_hardware.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/gestalt_hardware.json

# F-38: not a PEF but a piece of code that goldenpatch writes into D11E4's Resources library, linked at its
# offsets there. It may not use r2, a data section, a jump table or any library routine.
RDL_CFLAGS   := -fno-jump-tables -mno-multiple -fno-builtin -fno-tree-loop-distribute-patterns \
                -fno-strict-aliasing -fno-stack-protector -fno-asynchronous-unwind-tables
$(PEF_DIR)/resource_decompress_limits.ppc.o: source/copland/system/resource_decompress_limits.c include/copland/resource_decompress_limits.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(RDL_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ResourceDecompressLimits.bin: $(PEF_DIR)/resource_decompress_limits.ppc.o config/pef/resource_decompress_limits.ld
	$(PPC_CC) $(PPC_ARCH) -nostdlib -static -Wl,-T,$(CURDIR)/config/pef/resource_decompress_limits.ld \
		-Wl,--build-id=none -Wl,--orphan-handling=error $(CURDIR)/$< -o $(CURDIR)/$(PEF_DIR)/resource_decompress_limits.elf
	$(PPC_CC:gcc=objcopy) -O binary $(CURDIR)/$(PEF_DIR)/resource_decompress_limits.elf $(CURDIR)/$@

# SoundInput: the sound input library (Sound Input Manager) that SoundBundle's calls reach, with the window of
# SndRecord and SndRecordToFile.
SOUND_INPUT_OBJECTS := $(PEF_DIR)/sound_input_core.ppc.o $(PEF_DIR)/sound_input_copland.ppc.o \
	$(PEF_DIR)/sound_recorder.ppc.o $(PEF_DIR)/sound_recorder_mac.ppc.o $(PEF_DIR)/sound_ima.ppc.o
$(SOUND_INPUT_OBJECTS): $(PEF_DIR)/%.ppc.o: source/copland/system/%.c include/copland/sound_input.h \
		include/copland/sound_input_core.h include/copland/sound_input_driver.h \
		include/copland/sound_recorder.h include/copland/sound_ima.h include/copland/sound_family.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -fno-tree-loop-distribute-patterns -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/sound_input.ppc.o: $(SOUND_INPUT_OBJECTS)
	$(PPC_CC) -m32 -mbig-endian -nostdlib -r -o $(CURDIR)/$@ $(addprefix $(CURDIR)/,$^)
$(PEF_DIR)/SoundInput.pef: $(PEF_DIR)/sound_input.ppc.o config/pef/sound_input.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/sound_input.json

# AwacsGCPlugIn: our own sound output plug-in (AWACS/Screamer volume and mute; Power Mac 7500, Beige G3).
$(PEF_DIR)/awacs_plugin.ppc.o: source/copland/drivers/awacs_plugin.c include/copland/awacs_codec.h \
		include/copland/awacs_record.h include/copland/awacs_record_message.h include/copland/sound_input_driver.h \
		include/copland/awacs_record_task.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/AwacsGCPlugIn.pef: $(PEF_DIR)/awacs_plugin.ppc.o config/pef/awacs_plugin.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/awacs_plugin.json

# AwacsPDMInput: sound input for the Power Mac 7100, called by D11E4's AwacsPlugIn (pdm_input_patch).
$(PEF_DIR)/awacs_pdm_input.ppc.o: source/copland/drivers/awacs_pdm_input.c include/copland/amic_input.h \
		include/copland/awacs_codec.h include/copland/awacs_record.h include/copland/awacs_record_message.h \
		include/copland/awacs_record_task.h \
		include/copland/sound_input_driver.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/AwacsPDMInput.pef: $(PEF_DIR)/awacs_pdm_input.ppc.o config/pef/awacs_pdm_input.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/awacs_pdm_input.json

# SoundFPI: our own sound family interface library (D11E4's five output calls plus the output settings).
$(PEF_DIR)/sound_family_interface.ppc.o: source/copland/system/sound_family_interface.c include/copland/sound_family.h \
		include/copland/sound_input_driver.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/SoundFPI.pef: $(PEF_DIR)/sound_family_interface.ppc.o config/pef/sound_family_interface.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/sound_family_interface.json

# DebuggerSwitch: faceless end-user 'appe' (owner decision 2026-12-18; Study C addendum).
$(PEF_DIR)/debugger_switch.ppc.o: source/copland/system/debugger_switch.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/DebuggerSwitch.pef: $(PEF_DIR)/debugger_switch.ppc.o config/pef/debugger_switch.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/debugger_switch.json

# Developer templates (B4, owner decision 2026-12-02): a control-panel program and a background helper,
# built with every `make pef` so they keep compiling. See templates/README.md.
templates: $(PEF_DIR)/templates/ExamplePanel.pef $(PEF_DIR)/templates/ExampleHelper.pef
$(PEF_DIR)/templates:
	mkdir -p $(CURDIR)/$(PEF_DIR)/templates
$(PEF_DIR)/templates/example_panel.ppc.o: templates/control-panel-program/example_panel.c | $(PEF_DIR)/templates
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/templates/ExamplePanel.pef: $(PEF_DIR)/templates/example_panel.ppc.o templates/control-panel-program/example_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) templates/control-panel-program/example_panel.json
$(PEF_DIR)/templates/example_helper.ppc.o: templates/background-helper/example_helper.c | $(PEF_DIR)/templates
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/templates/ExampleHelper.pef: $(PEF_DIR)/templates/example_helper.ppc.o templates/background-helper/example_helper.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) templates/background-helper/example_helper.json

# PowerDebugger: the "Power Debugger" control panel (owner decisions 2026-12-18): low-level debugger and
# crash log settings, read by the DebuggerSwitch at start-up.
$(PEF_DIR)/power_debugger.ppc.o: source/copland/system/power_debugger.c source/copland/system/required_events.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/PowerDebugger.pef: $(PEF_DIR)/power_debugger.ppc.o config/pef/power_debugger.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/power_debugger.json

# SoundsMonitors: the "Sounds & Monitors" control panel. No automatic inlining or block copying, for size
# (-Os would call register save routines); it provides no memcpy and needs no jump table.
PANEL_CFLAGS = -fno-inline-functions -fno-inline-small-functions -fno-reorder-blocks -fno-jump-tables -fno-tree-loop-distribute-patterns
SM_HEADERS   = source/copland/system/display_bw.h source/copland/system/panel_kit.h source/copland/system/sounds_monitors_shared.h \
               source/copland/system/monitor_arrange.h source/copland/system/sm_extras.h source/copland/system/sm_monitors.h \
               source/copland/system/sm_input.h source/copland/system/sm_options.h source/copland/system/required_events.h
EN_HEADERS   = source/copland/system/display_bw.h source/copland/system/panel_kit.h source/copland/system/energy_settings.h source/copland/system/required_events.h
$(PEF_DIR)/sounds_monitors.ppc.o: source/copland/system/sounds_monitors.c $(SM_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(PANEL_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/SoundsMonitors.pef: $(PEF_DIR)/sounds_monitors.ppc.o config/pef/sounds_monitors.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/sounds_monitors.json

# Energy: the "Energy" control panel (sleep, display and hard disk times), of the same family.
$(PEF_DIR)/energy.ppc.o: source/copland/system/energy.c $(EN_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(PANEL_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/Energy.pef: $(PEF_DIR)/energy.ppc.o config/pef/energy.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/energy.json

# Placeholder control panels: one program for every control panel whose system services are not built yet.
PP_HEADERS   = source/copland/system/display_bw.h source/copland/system/panel_kit.h source/copland/system/placeholder_panels_desc.h source/copland/system/required_events.h
$(PEF_DIR)/placeholder_panels.ppc.o: source/copland/system/placeholder_panels.c $(PP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(PANEL_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/PlaceholderPanels.pef: $(PEF_DIR)/placeholder_panels.ppc.o config/pef/placeholder_panels.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/placeholder_panels.json

# Extensions Manager: the control panel that switches the items of the Extensions folder on and off.
EM_HEADERS   = source/copland/system/display_bw.h source/copland/system/panel_kit.h source/copland/system/extensions_manager_logic.h
# (panel_kit.h's text() and group() are not used by this panel.)
# No switch tables of constants: gcc puts them in .rodata.cst*, which elf2pef does not lay out.
$(PEF_DIR)/extensions_manager.ppc.o: source/copland/system/extensions_manager.c $(EM_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(PANEL_CFLAGS) -Wno-unused-function -fno-tree-switch-conversion -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ExtensionsManager.pef: $(PEF_DIR)/extensions_manager.ppc.o config/pef/extensions_manager.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/extensions_manager.json

STATE_HEADERS = source/copland/system/shutdown_state.h source/copland/system/settings_files.h \
                source/copland/system/small_panel_rules.h
# Mouse and General Controls: two small control panels of the same family; they share their rules and program side.
SP_HEADERS   = source/copland/system/display_bw.h source/copland/system/panel_kit.h \
               source/copland/system/small_panel_rules.h source/copland/system/small_panel_program.h source/copland/system/required_events.h
SP_CFLAGS    = $(PANEL_CFLAGS) -Wno-unused-function -fno-tree-switch-conversion
$(PEF_DIR)/mouse_panel.ppc.o: source/copland/system/mouse_panel.c source/copland/system/mouse_panel_logic.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/MousePanel.pef: $(PEF_DIR)/mouse_panel.ppc.o config/pef/mouse_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/mouse_panel.json
$(PEF_DIR)/general_controls.ppc.o: source/copland/system/general_controls.c source/copland/system/general_controls_logic.h source/copland/system/documents_folder.h source/copland/system/folder_protection.h $(STATE_HEADERS) $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
# Startup Disk: the Start library's disks and choice.
$(PEF_DIR)/startup_disk_panel.ppc.o: source/copland/system/startup_disk_panel.c source/copland/system/startup_disk_panel_logic.h include/copland/start_manager.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/StartupDiskPanel.pef: $(PEF_DIR)/startup_disk_panel.ppc.o config/pef/startup_disk_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/startup_disk_panel.json
# Numbers: the number format in "International Resources"..
$(PEF_DIR)/numbers_panel.ppc.o: source/copland/system/numbers_panel.c source/copland/system/numbers_logic.h source/copland/system/numbers_intl.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/NumbersPanel.pef: $(PEF_DIR)/numbers_panel.ppc.o config/pef/numbers_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/numbers_panel.json
# TCP/IP: the panel of the network (not on the disks until the network ships).
TCPIP_HEADERS = source/copland/system/tcpip_panel_logic.h source/copland/system/internet_panel_logic.h source/copland/system/record_file.h source/copland/system/tcpip_backend.h source/copland/system/tcpip_holder_logic.h source/copland/system/tcpip_settings.h source/copland/system/settings_files.h source/copland/net/otmod/dnrcalls.h
$(PEF_DIR)/tcpip_panel.ppc.o: source/copland/system/tcpip_panel.c $(TCPIP_HEADERS) $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -I$(CURDIR)/source/copland/net/otmod -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/TCPIPPanel.pef: $(PEF_DIR)/tcpip_panel.ppc.o config/pef/tcpip_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/tcpip_panel.json
$(PEF_DIR)/shutdown_warning.ppc.o: source/copland/system/shutdown_warning.c $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ShutdownWarning.pef: $(PEF_DIR)/shutdown_warning.ppc.o config/pef/shutdown_warning.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/shutdown_warning.json
$(PEF_DIR)/control_panels_startup.ppc.o $(PEF_DIR)/shutdown_helper.ppc.o: $(STATE_HEADERS)
$(PEF_DIR)/GeneralControls.pef: $(PEF_DIR)/general_controls.ppc.o config/pef/general_controls.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/general_controls.json
# Easy Access: the same family, over the input settings.
$(PEF_DIR)/easy_access_panel.ppc.o: source/copland/system/easy_access_panel.c \
    source/copland/system/easy_access_panel_logic.h source/copland/system/input_prefs.h \
    include/copland/input_settings.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/EasyAccessPanel.pef: $(PEF_DIR)/easy_access_panel.ppc.o config/pef/easy_access_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/easy_access_panel.json

# Control Panels Startup reads both panels' preferences with their own parsers.
$(PEF_DIR)/control_panels_startup.ppc.o: source/copland/system/tcpip_backend.h source/copland/system/tcpip_holder_logic.h source/copland/system/tcpip_settings.h source/copland/system/mouse_panel_logic.h \
    source/copland/system/input_prefs.h include/copland/input_settings.h \
    source/copland/system/general_controls_logic.h source/copland/system/small_panel_rules.h \
    source/copland/system/small_panel_names.h source/copland/system/appearance_theme.h \
    source/copland/system/appearance_theme_files.h

# Launcher and ColorSync: the two that list files.
LS_HEADERS   = $(SP_HEADERS) source/copland/system/small_panel_names.h source/copland/system/small_panel_files.h
$(PEF_DIR)/launcher_panel.ppc.o: source/copland/system/launcher_panel.c source/copland/system/launcher_panel_logic.h $(LS_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/LauncherPanel.pef: $(PEF_DIR)/launcher_panel.ppc.o config/pef/launcher_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/launcher_panel.json
$(PEF_DIR)/colorsync_panel.ppc.o: source/copland/system/colorsync_panel.c source/copland/system/colorsync_panel_logic.h $(LS_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ColorSyncPanel.pef: $(PEF_DIR)/colorsync_panel.ppc.o config/pef/colorsync_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/colorsync_panel.json

# Appearance: the themes in a list.
AT_HEADERS   = source/copland/system/appearance_theme.h source/copland/system/appearance_theme_files.h
$(PEF_DIR)/appearance_panel.ppc.o: source/copland/system/appearance_panel.c source/copland/system/appearance_panel_logic.h source/copland/system/appearance_panel_store.h source/copland/system/theme_check.h source/copland/system/theme_recolor.h $(AT_HEADERS) $(LS_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/AppearancePanel.pef: $(PEF_DIR)/appearance_panel.ppc.o config/pef/appearance_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/appearance_panel.json

# Map: the coastlines (map_coast_data.h, made by tools/host/shp2coast) and the machine's location.
$(PEF_DIR)/map_panel.ppc.o: source/copland/system/map_panel.c source/copland/system/map_panel_logic.h source/copland/system/map_coast_data.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/MapPanel.pef: $(PEF_DIR)/map_panel.ppc.o config/pef/map_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/map_panel.json

# InternetConfig (a system library) and the "Internet" panel that uses it; "FontSync"; "QuickTime Settings".
$(PEF_DIR)/internet_config.ppc.o: source/copland/system/internet_config.c include/copland/internet_config.h source/copland/system/record_file.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/InternetConfig.pef: $(PEF_DIR)/internet_config.ppc.o config/pef/internet_config.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/internet_config.json
$(PEF_DIR)/internet_panel.ppc.o: source/copland/system/internet_panel.c source/copland/system/internet_panel_logic.h source/copland/system/record_file.h include/copland/internet_config.h $(LS_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/InternetPanel.pef: $(PEF_DIR)/internet_panel.ppc.o config/pef/internet_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/internet_panel.json
$(PEF_DIR)/fontsync_panel.ppc.o: source/copland/system/fontsync_panel.c source/copland/system/fontsync_logic.h source/copland/system/record_file.h $(LS_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/FontSyncPanel.pef: $(PEF_DIR)/fontsync_panel.ppc.o config/pef/fontsync_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/fontsync_panel.json
$(PEF_DIR)/quicktime_panel.ppc.o: source/copland/system/quicktime_panel.c source/copland/system/quicktime_panel_logic.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/QuickTimePanel.pef: $(PEF_DIR)/quicktime_panel.ppc.o config/pef/quicktime_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/quicktime_panel.json

# Apple Menu Options: the library behind recent items and the submenu switch, and its control panel.
AM_HEADERS   = include/copland/apple_menu_options.h source/copland/system/apple_menu_options_logic.h $(SP_HEADERS)
$(PEF_DIR)/apple_menu_options.ppc.o: source/copland/system/apple_menu_options.c source/copland/system/small_panel_files.h $(AM_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/AppleMenuOptions.pef: $(PEF_DIR)/apple_menu_options.ppc.o config/pef/apple_menu_options.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/apple_menu_options.json
$(PEF_DIR)/apple_menu_options_panel.ppc.o: source/copland/system/apple_menu_options_panel.c source/copland/system/apple_menu_options_panel_logic.h $(AM_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/AppleMenuOptionsPanel.pef: $(PEF_DIR)/apple_menu_options_panel.ppc.o config/pef/apple_menu_options_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/apple_menu_options_panel.json

# Date & Time, Keyboard and Memory, of the same family; Memory reads a folder.
$(PEF_DIR)/date_time_panel.ppc.o: source/copland/system/date_time_panel.c source/copland/system/date_time_panel_logic.h source/copland/system/time_zone.h source/copland/system/menu_clock.h source/copland/system/control_strip_logic.h source/copland/system/settings_files.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/DateTimePanel.pef: $(PEF_DIR)/date_time_panel.ppc.o config/pef/date_time_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/date_time_panel.json
$(PEF_DIR)/keyboard_panel.ppc.o: source/copland/system/keyboard_panel.c source/copland/system/keyboard_panel_logic.h source/copland/system/key_repeat.h source/copland/system/input_prefs.h include/copland/input_settings.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/KeyboardPanel.pef: $(PEF_DIR)/keyboard_panel.ppc.o config/pef/keyboard_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/keyboard_panel.json
# Control Strip and menu bar clock: the library of D11E4's 22 calls, the one resident program, the panel
# and the project's two modules.
CS_HEADERS   = source/copland/system/control_strip_logic.h source/copland/system/control_strip_mac.h \
               source/copland/system/control_strip_module.h source/copland/system/control_strip_clock.h source/copland/system/panel_kit.h \
               source/copland/system/small_panel_files.h
CS_PARTS    := control_strip_library control_strip_helper control_strip_module_sound control_strip_module_display
$(CS_PARTS:%=$(PEF_DIR)/%.ppc.o): $(PEF_DIR)/%.ppc.o: source/copland/system/%.c $(CS_HEADERS) \
		source/copland/system/control_strip_module_common.h source/copland/system/control_strip_open_panel.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/control_strip_panel.ppc.o: source/copland/system/control_strip_panel.c source/copland/system/control_strip_panel_logic.h $(SP_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ControlStrip.pef: $(PEF_DIR)/control_strip_library.ppc.o config/pef/control_strip_library.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/control_strip_library.json
$(PEF_DIR)/ControlStripHelper.pef: $(PEF_DIR)/control_strip_helper.ppc.o config/pef/control_strip_helper.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/control_strip_helper.json
$(PEF_DIR)/ControlStripPanel.pef: $(PEF_DIR)/control_strip_panel.ppc.o config/pef/control_strip_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/control_strip_panel.json
$(PEF_DIR)/ControlStripSound.pef: $(PEF_DIR)/control_strip_module_sound.ppc.o config/pef/control_strip_module_sound.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/control_strip_module_sound.json
$(PEF_DIR)/ControlStripDisplay.pef: $(PEF_DIR)/control_strip_module_display.ppc.o config/pef/control_strip_module_display.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/control_strip_module_display.json

$(PEF_DIR)/memory_panel.ppc.o: source/copland/system/memory_panel.c source/copland/system/memory_panel_logic.h $(SP_HEADERS) source/copland/system/small_panel_files.h source/copland/system/paging_limit.h source/copland/system/folder_protection.h source/copland/system/settings_files.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/MemoryPanel.pef: $(PEF_DIR)/memory_panel.ppc.o config/pef/memory_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/memory_panel.json

# File Synchronization: its own logic and engine headers; it reads folders.
$(PEF_DIR)/file_sync_panel.ppc.o: source/copland/system/file_sync_panel.c source/copland/system/file_sync_logic.h source/copland/system/file_sync_engine.h $(LS_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/FileSyncPanel.pef: $(PEF_DIR)/file_sync_panel.ppc.o config/pef/file_sync_panel.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/file_sync_panel.json

# Each panel's description, the data of its 'CpPD' 128 resource, from the host-only table: $(PP_DIR)/<creator>.cppd.
# A copy of the panel: mkcfmapp PlaceholderPanels.pef --name ... --creator ... --resource CpPD 128 <creator>.cppd
PP_DIR       = $(PEF_DIR)/pp
.PHONY: placeholder-cppd
placeholder-cppd: configure
	$(CMAKE_LOCK)$(CMAKE) --build $(CURDIR)/$(BUILD_DIR)/$(BUILD_TYPE) --target test_placeholder_panels_host
	mkdir -p $(CURDIR)/$(PP_DIR)
	$(CURDIR)/$(BUILD_DIR)/$(BUILD_TYPE)/test_placeholder_panels_host --emit $(CURDIR)/$(PP_DIR)

# Theming Studio: a program that writes a recoloured copy of a theme (theme_recolor.h, shared with tools/host/themingstudio).
$(PEF_DIR)/theming_studio.ppc.o: source/copland/system/theming_studio.c source/copland/system/theming_studio_logic.h source/copland/system/theme_recolor.h source/copland/system/theme_check.h source/copland/system/theme_recipe.h $(LS_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ThemingStudio.pef: $(PEF_DIR)/theming_studio.ppc.o config/pef/theming_studio.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/theming_studio.json

# Viewer: shows texts and pictures, plays sounds and movies; reads only.
VW_HEADERS   = source/copland/system/viewer_text.h source/copland/system/viewer_formats.h source/copland/system/viewer_pict.h \
               source/copland/system/viewer_gif.h source/copland/system/panel_kit.h source/copland/system/required_events.h
$(PEF_DIR)/viewer.ppc.o: source/copland/system/viewer.c $(VW_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(SP_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/Viewer.pef: $(PEF_DIR)/viewer.ppc.o config/pef/viewer.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/viewer.json

# Control Panels Startup (type 'appe'): sets again what the two panels keep over a restart.
$(PEF_DIR)/control_panels_startup.ppc.o: source/copland/system/control_panels_startup.c $(SM_HEADERS) $(EN_HEADERS) | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) $(PANEL_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ControlPanelsStartup.pef: $(PEF_DIR)/control_panels_startup.ppc.o config/pef/control_panels_startup.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/control_panels_startup.json

# Shut Down Helper (F-58): one program, installed as "Shut Down Helper" and as "Restart Helper"; the patched Finder
# starts it, and it asks every open program to quit.
$(PEF_DIR)/control_panels_startup.ppc.o: source/copland/system/finder_ping.h source/copland/system/finder_watch.h
$(PEF_DIR)/shutdown_helper.ppc.o: source/copland/system/shutdown_helper.c $(AT_HEADERS) source/copland/system/small_panel_names.h source/copland/system/finder_ping.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -fno-tree-loop-distribute-patterns -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ShutdownHelper.pef: $(PEF_DIR)/shutdown_helper.ppc.o config/pef/shutdown_helper.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/shutdown_helper.json

# Sleep Helper: started by the patched Finder's "Sleep" item; puts the Mac into light sleep and ends. Its one call
# leaves the program, so it must not be a tail branch: the TOC register would not be restored.
$(PEF_DIR)/sleep_helper.ppc.o: source/copland/system/sleep_helper.c include/copland/power_management.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-optimize-sibling-calls -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/SleepHelper.pef: $(PEF_DIR)/sleep_helper.ppc.o config/pef/sleep_helper.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/sleep_helper.json

# OpenCarbon: the project's Carbon compatibility library, a proof of concept (owner decision 2026-12-18:
# long-term item, PoC now). Its fragment name stays "CarbonLib", which Carbon programs import. Most Carbon
# names are re-exports of D11E4 libraries ("reexports", a C99-only elf2pef key).
$(PEF_DIR)/opencarbon.ppc.o: source/copland/system/opencarbon.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/OpenCarbon.pef: $(PEF_DIR)/opencarbon.ppc.o config/pef/opencarbon.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/opencarbon.json
# Apple;Carbon;Networking: the Open Transport fragment Carbon programs import (same proof of concept).
$(PEF_DIR)/opencarbon_networking.ppc.o: source/copland/system/opencarbon_networking.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/OpenCarbonNetworking.pef: $(PEF_DIR)/opencarbon_networking.ppc.o config/pef/opencarbon_networking.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/opencarbon_networking.json

# Power management: the Power library and PowerServer, D11E4's two fragments rewritten. Each file's
# data fork is replaced by the new PEF; the resource fork ('cfrg': whole data fork) stays.
$(PEF_DIR)/power_library.ppc.o: source/copland/system/power_library.c include/copland/power_management.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/Power.pef: $(PEF_DIR)/power_library.ppc.o config/pef/power_library.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/power_library.json
$(PEF_DIR)/power_server.ppc.o: source/copland/system/power_server.c include/copland/power_management.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/PowerServer.pef: $(PEF_DIR)/power_server.ppc.o config/pef/power_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/power_server.json

# Start: D11E4's Start Manager library completed (parameter RAM, Open Firmware's boot-device). The data fork of
# the file is replaced by the new PEF, as for Power.
$(PEF_DIR)/start_library.ppc.o: source/copland/system/start_library.c include/copland/start_manager.h include/copland/start_disk_info.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-tree-loop-distribute-patterns -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/Start.pef: $(PEF_DIR)/start_library.ppc.o config/pef/start_library.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/start_library.json

# InputDevices, D11E4's library rewritten, plus the user activity notice to the power server.
# (-fno-reorder-blocks: smallest code without the out-of-line register routines -Os would need)
$(PEF_DIR)/input_devices_library.ppc.o: source/copland/system/input_devices_library.c \
    source/copland/system/input_filter_logic.h include/copland/input_settings.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-reorder-blocks -fno-jump-tables -fno-tree-switch-conversion \
	    -fno-tree-loop-distribute-patterns -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/InputDevices.pef: $(PEF_DIR)/input_devices_library.ppc.o config/pef/input_devices_library.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/input_devices_library.json

# CursorDevices, D11E4's placeholders replaced.
$(PEF_DIR)/cursor_devices_library.ppc.o: source/copland/system/cursor_devices_library.c \
    source/copland/system/cursor_devices_logic.h include/copland/input_settings.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-reorder-blocks -fno-jump-tables -fno-tree-switch-conversion \
	    -fno-tree-loop-distribute-patterns -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/CursorDevices.pef: $(PEF_DIR)/cursor_devices_library.ppc.o config/pef/cursor_devices_library.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/cursor_devices_library.json

$(PEF_DIR)/pool_allocator.ppc.o: source/copland/kernel/pool_allocator.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/PoolAllocator.pef: $(PEF_DIR)/pool_allocator.ppc.o config/pef/pool_allocator.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/pool_allocator.json

$(PEF_DIR)/server_mgr.ppc.o: source/copland/system/server_mgr.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ServerMgr.pef: $(PEF_DIR)/server_mgr.ppc.o config/pef/server_mgr.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/server_mgr.json

$(PEF_DIR)/process_server.ppc.o: source/copland/system/process_server.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/ProcessServer.pef: $(PEF_DIR)/process_server.ppc.o config/pef/process_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/process_server.json

$(PEF_DIR)/block_storage_server_d11e4.ppc.o: source/copland/drivers/block_storage_server_d11e4.c include/copland/block_storage_server_d11e4.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/BlockStorageServer_D11E4.pef: $(PEF_DIR)/block_storage_server_d11e4.ppc.o config/pef/block_storage_server_d11e4.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/block_storage_server_d11e4.json

$(PEF_DIR)/framebuffer_server.ppc.o: source/copland/drivers/framebuffer_server.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/FrameBufferServer.pef: $(PEF_DIR)/framebuffer_server.ppc.o config/pef/framebuffer_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/framebuffer_server.json

$(PEF_DIR)/device_manager_server.ppc.o: source/copland/drivers/device_manager_server.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/DeviceManagerServer.pef: $(PEF_DIR)/device_manager_server.ppc.o config/pef/device_manager_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/device_manager_server.json

$(PEF_DIR)/copland_local_diag.ppc.o: source/copland/kernel/copland_local_diag.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/LocalDiagnostics.pef: $(PEF_DIR)/copland_local_diag.ppc.o config/pef/local_diagnostics.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/local_diagnostics.json

$(PEF_DIR)/b2s_drivers.ppc.o: source/copland/drivers/b2s_drivers.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/B2S_Drivers.pef: $(PEF_DIR)/b2s_drivers.ppc.o config/pef/b2s_drivers.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/b2s_drivers.json

$(PEF_DIR)/bs_usb_mass_storage.ppc.o: source/copland/drivers/bs_usb_mass_storage.c include/copland/block_storage_server_d11e4.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/BSUSBMassStorage.pef: $(PEF_DIR)/bs_usb_mass_storage.ppc.o config/pef/bs_usb_mass_storage.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/bs_usb_mass_storage.json

$(PEF_DIR)/bs_disk_rest.ppc.o: source/copland/drivers/bs_disk_rest.c include/copland/start_disk_info.h include/copland/block_storage_server_d11e4.h include/copland/power_management.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/BSDiskRest.pef: $(PEF_DIR)/bs_disk_rest.ppc.o config/pef/bs_disk_rest.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/bs_disk_rest.json

$(PEF_DIR)/bs_ram_disk.ppc.o: source/copland/drivers/bs_ram_disk.c include/copland/block_storage_server_d11e4.h include/copland/ramdisk.h include/copland/ramdisk_format.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/BSRAMDisk.pef: $(PEF_DIR)/bs_ram_disk.ppc.o config/pef/bs_ram_disk.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/bs_ram_disk.json

$(PEF_DIR)/bs_pc_par.ppc.o: source/copland/drivers/bs_pc_par.c include/copland/block_storage_server_d11e4.h include/copland/bs_pc.h include/copland/bs_pcvol.h include/copland/pc_partition.h include/copland/pc_volume_probe.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/BSPCPar.pef: $(PEF_DIR)/bs_pc_par.ppc.o config/pef/bs_pc_par.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/bs_pc_par.json

$(PEF_DIR)/bs_pc_substore.ppc.o: source/copland/drivers/bs_pc_substore.c include/copland/block_storage_server_d11e4.h include/copland/bs_pc.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/BSPCSubStore.pef: $(PEF_DIR)/bs_pc_substore.ppc.o config/pef/bs_pc_substore.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/bs_pc_substore.json

# Reading PC disks and CDs (B4): the partitioning plug-in of disks and CDs without a partition table, and the
# mapping plug-in that shows a volume as a Mac one (the plug-in and the reader core, linked into one object).
PCV_SOURCES := pcv_fat pcv_hfs pcv_icons pcv_iso pcv_mem pcv_names pcv_tree pcv_volume
PCV_OBJECTS := $(PCV_SOURCES:%=$(PEF_DIR)/%.ppc.o)
$(PCV_OBJECTS): $(PEF_DIR)/%.ppc.o: source/copland/pcdisk/%.c $(wildcard source/copland/pcdisk/*.h) \
		include/copland/pc_volume.h include/copland/pc_volume_probe.h include/copland/hfs_name_order.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -fno-tree-loop-distribute-patterns -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/bs_pcvol.ppc.o: source/copland/drivers/bs_pcvol.c include/copland/block_storage_server_d11e4.h include/copland/bs_pc.h include/copland/bs_pcvol.h include/copland/pc_volume.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/bs_pcvol_link.ppc.o: $(PEF_DIR)/bs_pcvol.ppc.o $(PCV_OBJECTS)
	$(PPC_CC) -m32 -mbig-endian -nostdlib -r -o $(CURDIR)/$@ $(addprefix $(CURDIR)/,$^)
$(PEF_DIR)/BSPCVolStore.pef: $(PEF_DIR)/bs_pcvol_link.ppc.o config/pef/bs_pcvol.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/bs_pcvol.json

$(PEF_DIR)/bs_pcvol_par.ppc.o: source/copland/drivers/bs_pcvol_par.c include/copland/block_storage_server_d11e4.h include/copland/bs_pc.h include/copland/bs_pcvol.h include/copland/pc_volume_probe.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/BSPCVolPar.pef: $(PEF_DIR)/bs_pcvol_par.ppc.o config/pef/bs_pcvol_par.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/bs_pcvol_par.json

$(PEF_DIR)/ramdisk_library.ppc.o: source/copland/system/ramdisk_library.c include/copland/ramdisk.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/RAMDisk.pef: $(PEF_DIR)/ramdisk_library.ppc.o config/pef/ramdisk_library.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/ramdisk_library.json

$(PEF_DIR)/ramdisk_server.ppc.o: source/copland/system/ramdisk_server.c include/copland/ramdisk.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -fno-jump-tables -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/RAMDiskServer.pef: $(PEF_DIR)/ramdisk_server.ppc.o config/pef/ramdisk_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/ramdisk_server.json

# Built but not shipped (review item B7 / A1-06, owner decision 2026-12-19): reconstructed skeletons of
# three D11E4 System Libraries. They are compiled with the same flags and manifests as the others, but
# no image builder or goldenpatch installs them.
$(PEF_DIR)/name_registry_server.ppc.o: source/copland/system/name_registry_server.c include/copland/name_registry_server.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/NameRegistryServer.pef: $(PEF_DIR)/name_registry_server.ppc.o config/pef/name_registry_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/name_registry_server.json

$(PEF_DIR)/hfs_filesystem.ppc.o: source/copland/system/hfs_filesystem.c include/copland/hfs_filesystem.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/HFSFileSystem.pef: $(PEF_DIR)/hfs_filesystem.ppc.o config/pef/hfs_filesystem.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/hfs_filesystem.json

$(PEF_DIR)/code_fragment_server.ppc.o: source/copland/system/code_fragment_server.c include/copland/code_fragment_server.h | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/CodeFragmentServer.pef: $(PEF_DIR)/code_fragment_server.ppc.o config/pef/code_fragment_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) config/pef/code_fragment_server.json

# The C99 host tools. Built with CMake directly, not through `build`: `build` runs `pef`, which needs these,
# so going through it recursed without end under `make -B`.
$(ELF2PEF) $(MKCFMAPP) $(PEFDUMP) $(STUB2H): $(wildcard tools/host/libcoplandhost/src/*.c tools/host/libcoplandhost/include/coplandhost/*.h tools/host/*/*.c) tools/host/CMakeLists.txt
	$(MAKE) configure
	$(CMAKE_LOCK)$(CMAKE) --build $(CURDIR)/$(BUILD_DIR)/$(BUILD_TYPE) -j$(JOBS) --target elf2pef mkcfmapp pefdump stub2h

# ADR-0009 Phase 2 gate: the C99 elf2pef/mkcfmapp/pefdump and elf2pef.py/make_cfm_app.py/pef_dump.py must give
# byte-identical output for every manifest whose ELF is built (PEF timestamp bytes 16..19 masked).
# Run retention (2026-12-11): pack the disk images and >20 MB logs of old test runs into verified
# runs_archive/<day>_<kind>.tar.zst files (see tools/scripts/pack_old_runs.sh). Do not run it during a test run.
PACK_DAYS ?= 3
pack-runs:
	@if pgrep -x dingusppc >/dev/null 2>&1; then echo "ERROR: an emulator is running; run pack-runs when no test is running"; exit 1; fi
	sh $(CURDIR)/tools/scripts/pack_old_runs.sh --days $(PACK_DAYS) $(CURDIR)/build/b2s_stress_env/runs $(CURDIR)/build/b2s_stress_env/runs_archive
	@if [ -d $(CURDIR)/build/compare/runs ]; then \
		sh $(CURDIR)/tools/scripts/pack_old_runs.sh --days $(PACK_DAYS) $(CURDIR)/build/compare/runs $(CURDIR)/build/compare/runs_archive; \
	fi

toolchain-eq: build $(ELF2PEF) $(MKCFMAPP) $(PEFDUMP)
	cd $(CURDIR) && sh tools/host/check_toolchain_equivalence.sh $(ELF2PEF) $(MKCFMAPP) $(PEFDUMP)

# "Default mode unchanged" gate for elf2pef changes: reference = elf2pef.c at OLD_REF (default: before the
# code_pointers mode), built here; compares every manifest whose ELF object exists. Not part of `check`.
elf2pef-eq: $(ELF2PEF)
	cd $(CURDIR) && sh tools/host/check_elf2pef_old_new.sh $(ELF2PEF) $(BUILD_DIR)/$(BUILD_TYPE)

test: test-unit

# Whole-System Suite corpus (ADR-0012, step 0b): hash both forks of every program in the manifest,
# from the owner's local MacBinary copies (assets/corpus/, git-ignored) and, for programs bundled with
# D11E4, from the golden image (read-only). Missing copies are a loud SKIP; a mismatch fails.
WSSCORPUS  := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/wsscorpus
WSS_GOLDEN ?= assets/disk-images/copland_b3_piedmont_256mb_pm7500.img
wss-corpus: build
	@cd $(CURDIR) && if [ -f "$(WSS_GOLDEN)" ]; then \
		$(WSSCORPUS) check tests/wss/corpus/manifest.tsv --golden "$(WSS_GOLDEN)"; \
	else \
		$(WSSCORPUS) check tests/wss/corpus/manifest.tsv; \
	fi

# WS-L link closure (ADR-0012, step 0c): no emulator, under a second per image. Runs on every current
# build's golden (AGENTS.md rule 7) that is present; a missing golden is a loud SKIP, a difference fails.
WSS_GOLDENS ?= assets/disk-images/copland_b3_piedmont_256mb_pm7500.img \
               assets/disk-images/copland_b3_piedmont_256mb_gossamer.img \
               assets/disk-images/copland_b3_piedmont_256mb_pm7100.img
wss-links: build
	@cd $(CURDIR) && rc=0; for g in $(WSS_GOLDENS); do \
		if [ -f "$$g" ]; then \
			echo "== WS-L on $$g"; \
			$(WSSCORPUS) links tests/wss/corpus/manifest.tsv --golden "$$g" || rc=1; \
		else \
			echo "*** WS-L SKIPPED: $$g is missing ***"; \
		fi; \
	done; exit $$rc

# WS-R resource fuzzing on file open (ADR-0012, design 4.2): an emulator run per machine, one at a
# time (AGENTS.md rule 7: all current builds). Not part of `make check`. A missing golden fails.
WSR_MACHINES ?= pm7500 pmg3dt pm7100
wss-r: build
	@cd $(CURDIR) && rc=0; for m in $(WSR_MACHINES); do \
		echo "== WS-R on $$m"; \
		bash tests/wss/wsr/run_wsr.sh "$$m" || rc=1; \
	done; exit $$rc

test-unit: build
	$(CTEST) --test-dir $(CURDIR)/$(BUILD_DIR)/$(BUILD_TYPE) --output-on-failure
	cd $(CURDIR) && $(PYTHON) tests/unit/test_binary_tools_fixture.py
	cd $(CURDIR) && $(PYTHON) tests/unit/test_b2s_golden_patcher.py
	cd $(CURDIR) && $(PYTHON) tests/unit/test_pef_weak_import.py
	cd $(CURDIR) && $(PYTHON) tests/unit/test_elf2pef_cfm_abi.py
	cd $(CURDIR) && $(PYTHON) tests/unit/test_finder_menu_title.py
	cd $(CURDIR) && $(PYTHON) tests/unit/test_cst_host.py
	cd $(CURDIR) && $(PYTHON) tests/unit/test_llnub_inspect.py
	cd $(CURDIR) && $(PYTHON) tests/unit/test_screenshot_archive.py

test-integration:
	@echo "Checking integration harness syntax..."
	cd $(CURDIR) && $(PYTHON) -m py_compile tests/integration/*.py
	@echo "NOTE: Full live boot requires DingusPPC binary + Apple ROM + Copland disk image in assets/."

test-regression:
	@echo "Checking regression harness syntax..."
	cd $(CURDIR) && $(PYTHON) -m py_compile tests/regression/*.py
	@echo "NOTE: Full 5x stress regression requires DingusPPC binary + Apple ROM + Copland disk image in assets/."

format:
	@if command -v clang-format >/dev/null 2>&1; then \
		clang-format --dry-run --Werror include/copland/*.h source/copland/*/*.c tests/unit/*.c; \
	else \
		echo "ERROR: clang-format is not installed in this environment."; exit 1; \
	fi

lint:
	cd $(CURDIR) && $(PYTHON) -m py_compile tools/*/*.py tests/unit/*.py tests/integration/*.py tests/regression/*.py \
		tests/b2s_stress_env/*.py tests/b3_stress_suite/*.py
	@echo "Python syntax lint PASS."
	cd $(CURDIR) && sh tools/scripts/check_msvc_casts.sh --self-test
	cd $(CURDIR) && sh tools/scripts/check_msvc_casts.sh include source tests/unit tools/host
	cd $(CURDIR) && sh tests/net/wire/check_source.sh .
	cd $(CURDIR) && sh tests/net/wire/check_holder_tvect.sh .
	cd $(CURDIR) && sh tests/net/wire/check_pascal_lengths.sh .
	cd $(CURDIR) && sh tests/net/wire/check_input_lines.sh .
	cd $(CURDIR) && sh tests/net/wire/check_path_colon.sh --self-test
	cd $(CURDIR) && sh tests/net/wire/check_path_colon.sh .
	cd $(CURDIR) && sh tests/net/wire/check_shipping_pefs.sh --stored . && sh tests/net/wire/check_shipping_pefs.sh --notices .
	cd $(CURDIR) && sh tests/net/wire/check_shutdown_helper_holder.sh .
	cd $(CURDIR) && sh tests/net/wire/check_no_nr_report_in_shipping.sh --self-test && sh tests/net/wire/check_no_nr_report_in_shipping.sh .
	@cd $(CURDIR) && sh tests/net/wire/check_shipping_pefs.sh --built . || [ $$? -eq 77 ] || exit 1
	cd $(CURDIR) && sh tests/net/wire/check_lwip_notice.sh --stored .
	@cd $(CURDIR) && sh tests/net/wire/check_lwip_notice.sh --built . || [ $$? -eq 77 ] || exit 1

# B3 CST in-guest runner (C99/PPC -> PEF -> CFM app). Needs a PowerPC cross GCC; skipped otherwise.
cst-guest:
	@if command -v powerpc-linux-gnu-gcc >/dev/null 2>&1 || command -v powerpc64-linux-gnu-gcc >/dev/null 2>&1; then \
		if [ -z "$(M68K_TOOLS)" ]; then \
			echo "SKIP (loud) cst-guest: the guest's 68K code needs m68k-linux-gnu-as, -objcopy and -nm"; \
		else \
		cd $(CURDIR) && bash tests/b3_stress_suite/build_guest.sh && bash tests/wss/wsr/build_wsr.sh && bash tests/iso_suite/build_guest.sh; \
		fi; \
	else \
		echo "SKIP cst-guest: no powerpc(64)-linux-gnu-gcc cross compiler found"; \
	fi

# The Power Patcher's own route to an end-user disk, for every machine; a loud SKIP without the local
# D11E4 release, libhfs or gio-2.0 (no network, no emulator).
.PHONY: enduser-check
enduser-check: build
	@sh tests/integration/enduser_build.sh $(BUILD_DIR)/$(BUILD_TYPE)

check: build test-unit enduser-check lint check68k cst-guest m68k-rt toolchain-eq sdk-templates docs

# The 68K run-time pieces (tools/mac68k/rt: crt0, Pascal thunks, A-trap words) and the assembler-only probe
# that uses them (68K toolchain Phase 3 preparation). Skipped loudly without the m68k binutils.
m68k-rt:
ifeq ($(M68K_RT_TOOLS),)
	@echo "SKIP (loud) m68k-rt: needs m68k-linux-gnu-as, -ld, -objcopy and -objdump"
else
	@sh $(CURDIR)/tests/m68k_toolchain/build.sh >/dev/null && echo "m68k-rt: build/m68k_rt/RTProbe.bin built"
endif

# Fails on a new hand-encoded 68K code template in C (68K toolchain, B4): such code belongs in a .s file.
check68k:
	@sh $(CURDIR)/tools/scripts/check_68k_templates.sh $(CURDIR)

# B2 / RV-01 (2026-12-15 repository review): the reduced contributor gate for
# machines that are not the reference Fedora host. It runs only what works
# everywhere: build, the unit gate (CTest plus the Python unit tests, none of
# which need assets/), lint and docs. The two cross-dependent gates are not
# part of it and are reported as a loud SKIP, so nobody mistakes their absence
# for a pass. Both skips share one root cause - the cross toolchain:
#   cst-guest    builds the guest probes with powerpc(64)-linux-gnu-gcc
#   toolchain-eq compares the cross-built ELF objects (build/pef/*.ppc.o)
#                that make build produces only when that toolchain is
#                present. On a host without it, make build exits 0 (skipping
#                the PEF cross-build), every toolchain-eq manifest self-skips
#                ("0 identical, 0 different, 16 skipped") and the gate FAILS
#                by design - zero comparisons prove nothing (script exit 1,
#                make exit 2; measured 2026-12-16 on a PATH without the cross
#                gcc: build/logs/toolchain_eq_nocross_20261216.log). It does
#                NOT need assets/: its optional pefdump --image sub-check
#                needs the golden image there and skips loudly without it (CI
#                fresh checkout, no assets/, with the toolchain: 15 identical
#                + 1 self-skip pre-fix, run 49854539610; 16 identical
#                post-fix, build/logs/fresh_tree_toolchain_eq_20261216.log).
# On the reference Fedora host, run the full gate: make check.
check-min: build test-unit lint check68k docs
	@echo "=============================================================================="; \
	echo "check-min: SKIP (loud) - cst-guest and toolchain-eq did NOT run here."; \
	echo "  Both need the cross toolchain (powerpc(64)-linux-gnu-gcc); without it every"; \
	echo "  toolchain-eq manifest self-skips and the gate FAILS (0 identical of 16, exit 2)."; \
	echo "  assets/ is NOT needed. Full gate on the reference Fedora host: make check"; \
	echo "=============================================================================="

run:
	@echo "Emulation Run Instructions:"
	@echo "  1. Place the machine's Old World ROM in assets/rom/ and the Copland B3 image in assets/disk-images/"
	@echo "  2. Build patched DingusPPC (see documentation/development/build-instructions.md)"
	@echo "  3. Execute: python3 tests/b3_stress_suite/run_cst.py --machine pm7500   (pm7500, pmg3dt or pm7100;"
	@echo "     --model \"<name>\" for the B4 model rows; see documentation/testing/CST_Suite_Specification.md)"

# Markdown link and anchor check (C99, ADR-0011 P6 / ADR-0009): every relative link target and
# every #anchor (GitHub heading slugs) in the repository's Markdown, after a self-test on
# tests/fixtures/mdlinkcheck/. Built with the host C compiler alone, so it needs no CMake.
MDLINKCHECK  := $(BUILD_DIR)/tools/mdlinkcheck

$(MDLINKCHECK): tools/host/mdlinkcheck/mdlinkcheck.c
	@mkdir -p $(dir $@)
	$(CC) -std=c99 -D_POSIX_C_SOURCE=200809L -O2 -Wall -Wextra -o $@ $<

docs: $(MDLINKCHECK)
	@cd $(CURDIR) && sh tools/host/mdlinkcheck/check_docs.sh $(MDLINKCHECK)

clean:
	rm -rf $(BUILD_DIR)/Release $(BUILD_DIR)/Debug $(BUILD_DIR)/pef $(BUILD_DIR)/debug $(BUILD_DIR)/release
	rm -f $(MDLINKCHECK)
	@echo "Cleaned build artifacts (source, tools, tests, assets, and documentation untouched)."

# Developer kit, step 0: three short tests on the machine (tests/sdk_probes): a server of our own with
# its client program, and one HIControls push button called from C. Not part of `make pef`.
SDK_PROBES := $(PEF_DIR)/sdk_probes
# The developer kit's helper for calls through Apple's pointers, run on a PowerPC user-mode emulator.
.PHONY: sdk-call-test
sdk-call-test: | $(SDK_PROBES)
	$(PPC_CC) $(PPC_CFLAGS) -Isdk/lib -nostdlib -static tests/sdk_probes/call_test.c sdk/lib/sdk_call.c \
		-o $(SDK_PROBES)/call_test
	qemu-ppc-static $(SDK_PROBES)/call_test
	@echo "sdk-call-test: passed"

# The developer kit's samples (sdk/samples), built against Apple's headers with the kit check. They need the
# headers (sdk/apple/README.md), the kit lists (make_kits.sh) and the generated rules (make_rules.sh).
SDK_SAMPLES := echo/server echo/program worker/worker button/button
# The kit lists: Apple's names, made locally (tools/sdk/make_kits.sh), never committed.
SDK_KITS  ?= $(BUILD_DIR)/sdk_kits
.PHONY: sdk-samples sdk-echo-lib-test
sdk-samples: build
ifeq ($(and $(wildcard sdk/apple/copland/ConditionalMacros.h),$(wildcard $(SDK_KITS)/headers.rules)),)
	@echo "sdk-samples: SKIPPED, needs Apple's headers and the kit lists with headers.rules (sdk/README.md)"
else
	set -e; for s in $(SDK_SAMPLES); do \
		$(SDKBUILD) --kits "$(SDK_KITS)" --sdk sdk --build $(BUILD_DIR)/sdk/samples/$$s sdk/samples/$$s.sdk.json; \
	done
endif

# The echo client library's error handling, run on a PowerPC user-mode emulator with a made-up server.
sdk-echo-lib-test: | $(SDK_PROBES)
ifeq ($(wildcard sdk/apple/copland/Kernel.h),)
	@echo "sdk-echo-lib-test: SKIPPED, Apple's headers are not installed (sdk/apple/README.md)"
else
	$(PPC_CC) $(PPC_CFLAGS) -include sdk/compat.h -isystem sdk/include -isystem sdk/apple/copland \
		-isystem sdk/apple/som -Wno-multichar -Isdk/samples/echo -nostdlib -static \
		tests/sdk_probes/echo_lib_test.c sdk/samples/echo/echo_lib.c -o $(SDK_PROBES)/echo_lib_test
	qemu-ppc-static $(SDK_PROBES)/echo_lib_test
	@echo "sdk-echo-lib-test: passed"
endif

# Structure layouts of Apple's headers as GCC reads them (compile only). The headers are not in the
# repository (sdk/apple/README.md); without them this says so and does nothing.
.PHONY: sdk-layout-check
sdk-layout-check:
ifeq ($(wildcard sdk/apple/copland/ConditionalMacros.h),)
	@echo "sdk-layout-check: SKIPPED, Apple's headers are not installed (sdk/apple/README.md)"
else
	$(PPC_CC) $(PPC_CFLAGS) -include sdk/compat.h -isystem sdk/include -isystem sdk/apple/copland \
		-isystem sdk/apple/som -Wno-multichar -fsyntax-only tests/sdk_probes/layout_check.c
	@echo "sdk-layout-check: passed"
endif

.PHONY: sdk-probes
sdk-probes: $(SDK_PROBES)/EchoServer.bin $(SDK_PROBES)/EchoServerMinimal.bin $(SDK_PROBES)/EchoClient.bin
$(SDK_PROBES):
	mkdir -p $(CURDIR)/$(SDK_PROBES)
$(SDK_PROBES)/%.ppc.o: tests/sdk_probes/%.c tests/sdk_probes/sdk_probe.h tests/sdk_probes/sdk_probe_program.h \
		tests/sdk_probes/echo_protocol.h | $(SDK_PROBES)
	$(PPC_CC) $(PPC_CFLAGS) -c $< -o $@
$(SDK_PROBES)/EchoServer.pef: $(SDK_PROBES)/echo_server.ppc.o tests/sdk_probes/echo_server.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) tests/sdk_probes/echo_server.json
$(SDK_PROBES)/echo_server_minimal.ppc.o: tests/sdk_probes/echo_server.c tests/sdk_probes/sdk_probe.h \
		tests/sdk_probes/echo_protocol.h | $(SDK_PROBES)
	$(PPC_CC) $(PPC_CFLAGS) -DECHO_MINIMAL -c $< -o $@
$(SDK_PROBES)/EchoServerMinimal.pef: $(SDK_PROBES)/echo_server_minimal.ppc.o tests/sdk_probes/echo_server_minimal.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) tests/sdk_probes/echo_server_minimal.json
$(SDK_PROBES)/EchoClient.pef: $(SDK_PROBES)/echo_client.ppc.o tests/sdk_probes/echo_client.json $(ELF2PEF)
	cd $(CURDIR) && $(ELF2PEF) tests/sdk_probes/echo_client.json
$(SDK_PROBES)/EchoServer.bin: $(SDK_PROBES)/EchoServer.pef $(MKCFMAPP)
	$(MKCFMAPP) $< --name "SDK Echo Server" --server "SDK Echo Server" --task-name SDKe --stack-size 0x10000 --out $@
$(SDK_PROBES)/EchoServerMinimal.bin: $(SDK_PROBES)/EchoServerMinimal.pef $(MKCFMAPP)
	$(MKCFMAPP) $< --name "SDK Echo Server" --server "SDK Echo Server" --task-name SDKe --stack-size 0x10000 --out $@
$(SDK_PROBES)/EchoClient.bin: $(SDK_PROBES)/EchoClient.pef $(MKCFMAPP)
	$(MKCFMAPP) $< --name "SDK Echo Client" --creator SDKc --size-kb 512 --out $@

# Developer kit, step 1: the two templates through the kit's build command (tools/host/sdkbuild). The
# results must be the same bytes as `make templates` plus mkcfmapp. The kit lists hold Apple's names and
# stay local (tools/sdk/make_kits.sh); without them in SDK_KITS the kit check is skipped, and says so.
SDKBUILD  := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/sdkbuild
SDK_OUT   := $(BUILD_DIR)/sdk_templates
SDK_MODE   = $(if $(wildcard $(SDK_KITS)/application.kit),--kits "$(SDK_KITS)",--no-check)
SDK_BUILD  = SOURCE_DATE_EPOCH=0 $(SDKBUILD) $(SDK_MODE) --build $(SDK_OUT)/kit --cc "$(PPC_CC)" --cflags "$(PPC_CFLAGS)"
.PHONY: sdk-templates
sdk-templates: build
	rm -rf $(SDK_OUT)
	mkdir -p $(SDK_OUT)/plain
	$(SDK_BUILD) templates/control-panel-program/example_panel.sdk.json
	$(SDK_BUILD) templates/background-helper/example_helper.sdk.json
	rm -f $(PEF_DIR)/templates/ExamplePanel.pef $(PEF_DIR)/templates/ExampleHelper.pef
	SOURCE_DATE_EPOCH=0 $(MAKE) --no-print-directory templates
	$(MKCFMAPP) $(PEF_DIR)/templates/ExamplePanel.pef --name "Example Panel" --creator XPnl \
		--out $(SDK_OUT)/plain/panel.bin
	$(MKCFMAPP) $(PEF_DIR)/templates/ExampleHelper.pef --name "Example Helper" --type appe --creator XHlp \
		--size-kb 256 --size-flags 0x1480 --out $(SDK_OUT)/plain/helper.bin
	cmp "$(SDK_OUT)/kit/Example Panel.bin" $(SDK_OUT)/plain/panel.bin
	cmp "$(SDK_OUT)/kit/Example Helper.bin" $(SDK_OUT)/plain/helper.bin
	@echo "sdk-templates: both templates are identical through sdkbuild ($(if $(wildcard $(SDK_KITS)/application.kit),kit check run,KIT CHECK SKIPPED: no lists in $(SDK_KITS)))"
