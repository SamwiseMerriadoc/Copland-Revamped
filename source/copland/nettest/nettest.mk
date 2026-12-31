# nettest.mk - build the Open Transport "do-nothing test" files (run from the repository root):
#   make -f source/copland/nettest/nettest.mk            # PEFs + MacBinary packages in build/nettest/
# Needs the host tools (make build/Release/tools/host/elf2pef build/Release/tools/host/mkcfmapp) and the
# PowerPC cross compiler. Same compiler flags as the main Makefile. Not part of `make pef`/`make check`.
BUILD_DIR  ?= build
BUILD_TYPE ?= Release
ifneq ($(shell command -v powerpc-linux-gnu-gcc 2>/dev/null),)
PPC_CC     ?= powerpc-linux-gnu-gcc
PPC_ARCH   ?=
else
PPC_CC     ?= powerpc64-linux-gnu-gcc
PPC_ARCH   ?= -m32
endif
PPC_CFLAGS := $(PPC_ARCH) -mbig-endian -mcpu=601 -msoft-float -maix-struct-return \
              -msdata=none -ffixed-r2 -ffixed-r13 -fno-pic -ffreestanding \
              -O2 -std=c99 -Wall -Wextra -Werror -I$(CURDIR)/include/copland
ELF2PEF    := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/elf2pef
MKCFMAPP   := $(BUILD_DIR)/$(BUILD_TYPE)/tools/host/mkcfmapp
PEF_DIR    := $(BUILD_DIR)/pef
OUT        := $(BUILD_DIR)/nettest
SRC        := source/copland/nettest

all: $(OUT)/OTNetConfiguratorLib.bin $(OUT)/OTModl_nettest.bin $(OUT)/nettest_plain.bin $(OUT)/NetProbe.bin

$(PEF_DIR) $(OUT):
	mkdir -p $@

$(PEF_DIR)/nettest_configurator.ppc.o: $(SRC)/nettest_configurator.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@
$(PEF_DIR)/nettest_module.ppc.o: $(SRC)/nettest_module.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@

# same source, plain-name copy (fragment named exactly "nettest", log tag "(plain-name copy)")
$(PEF_DIR)/nettest_module_plain.ppc.o: $(SRC)/nettest_module.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -DNT_PLAIN -c $(CURDIR)/$< -o $(CURDIR)/$@

$(PEF_DIR)/nettest_client.ppc.o: $(SRC)/nettest_client.c | $(PEF_DIR)
	$(PPC_CC) $(PPC_CFLAGS) -c $(CURDIR)/$< -o $(CURDIR)/$@

$(PEF_DIR)/NetProbe.pef: $(PEF_DIR)/nettest_client.ppc.o $(SRC)/nettest_client.json
	cd $(CURDIR) && $(ELF2PEF) $(SRC)/nettest_client.json

$(PEF_DIR)/OTNetConfiguratorLib.pef: $(PEF_DIR)/nettest_configurator.ppc.o $(SRC)/nettest_configurator.json
	cd $(CURDIR) && $(ELF2PEF) $(SRC)/nettest_configurator.json
$(PEF_DIR)/OTModl_nettest.pef: $(PEF_DIR)/nettest_module.ppc.o $(SRC)/nettest_module.json
	cd $(CURDIR) && $(ELF2PEF) $(SRC)/nettest_module.json

# MacBinary II files for `hcopy -m`: a shared library ('shlb') whose cfrg names the fragment
$(OUT)/OTNetConfiguratorLib.bin: $(PEF_DIR)/OTNetConfiguratorLib.pef | $(OUT)
	$(MKCFMAPP) $< --name OTNetConfiguratorLib --library --out $@
$(OUT)/OTModl_nettest.bin: $(PEF_DIR)/OTModl_nettest.pef | $(OUT)
	$(MKCFMAPP) $< --name 'OTModl$$nettest' --library --out $@

$(PEF_DIR)/nettest_plain.pef: $(PEF_DIR)/nettest_module_plain.ppc.o $(SRC)/nettest_module_plain.json
	cd $(CURDIR) && $(ELF2PEF) $(SRC)/nettest_module_plain.json
$(OUT)/nettest_plain.bin: $(PEF_DIR)/nettest_plain.pef | $(OUT)
	$(MKCFMAPP) $< --name nettest --library --out $@

# an ordinary application (APPL, default SIZE flags 0x58E0) started by the Finder (the first build used 'appe' + 0x1480:
# the Finder refuses to launch it, "System extension" alert)
$(OUT)/NetProbe.bin: $(PEF_DIR)/NetProbe.pef | $(OUT)
	$(MKCFMAPP) $< --name NetProbe --creator NPrb --size-kb 256 --out $@

.PHONY: all
