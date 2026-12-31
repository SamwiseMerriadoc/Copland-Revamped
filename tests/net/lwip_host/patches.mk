# patches.mk -- apply third_party/lwip/patches/*.patch to a COPY of the pristine lwIP tree, and build / test against it.
#
# Included by the Makefile (works standalone too:  make -f patches.mk patched-tree).
#
#   make patched-tree                  copy third_party/lwip/2.2.1 to build/lwip_patched/ and apply every patch there
#                                      (patch -p1 -F0: any fuzz or reject is an error); the pristine tree is never touched
#   make PATCHED=1 [SAN=1] ...         any existing target (smoke, check, be-check, ...) against the patched copy
#   make verify-manifest               sha256sum -c MANIFEST.sha256 on the pristine tree (and nothing else)
#   make patch-check                   one host test per patch, built against the pristine and the patched tree
#                                      (and, for each patch, the patched tree WITHOUT that patch); prints a table
#   make upstream-unit                 upstream's own unit tests (needs libcheck; skipped, with a message, if absent)
#
# Switches (all are variables, composable):
#   PATCHED=1          use the patched copy; object files go to build/<kind>_p
#   PATCH_SKIP="0011"  leave these patches out (copy build/lwip_patched_no0011); for leave-one-out tests
#   TS=1               build with LWIP_TCP_TIMESTAMPS=1 (patch_tests/ts_opts/lwipopts.h wraps the real options)
#   NOBL=1             build with TCP_LISTEN_BACKLOG=0 (patch_tests/nobl_opts/lwipopts.h wraps the real options)

PM_ROOT      ?= ../../..
PM_LWIP      ?= $(PM_ROOT)/third_party/lwip/2.2.1
PM_PATCHDIR  ?= $(PM_ROOT)/third_party/lwip/patches
PATCHED      ?= 0
PATCH_SKIP   ?=
TS           ?= 0
NOBL         ?= 0

PM_PATCHES := $(sort $(wildcard $(PM_PATCHDIR)/[0-9][0-9][0-9][0-9]-*.patch))
PM_NUM     = $(word 1,$(subst -, ,$(notdir $(1))))
PM_USE     := $(foreach p,$(PM_PATCHES),$(if $(filter $(call PM_NUM,$(p)),$(PATCH_SKIP)),,$(p)))
PM_SKIPSUF := $(if $(strip $(PATCH_SKIP)),_no$(firstword $(PATCH_SKIP)))
PM_TREE    := build/lwip_patched$(PM_SKIPSUF)
PM_STAMP   := $(PM_TREE)/.applied

# build-directory suffix (kept apart so plain / patched / timestamps builds never mix)
BSUF := $(if $(filter 1,$(PATCHED)),_p$(PM_SKIPSUF))$(if $(filter 1,$(TS)),_ts)$(if $(filter 1,$(NOBL)),_nobl)
OPT_INC := $(if $(filter 1,$(TS)),-Ipatch_tests/ts_opts)$(if $(filter 1,$(NOBL)),-Ipatch_tests/nobl_opts)

ifeq ($(PATCHED),1)
LWIP       := $(PM_TREE)
LWIP_STAMP := $(PM_STAMP)
# tells make that the files of the copy come from the stamp (they do not exist before the patches are applied)
$(PM_TREE)/src/%: $(PM_STAMP) ;
# These files are "made" by the empty rule above, so GNU make would treat them as intermediate files and DELETE every
# .c of the patched copy at the end of a run that rebuilt an object (the next run then fails: "No such file").
.SECONDARY:
endif

$(PM_STAMP): $(PM_PATCHES) $(PM_LWIP)/MANIFEST.sha256
	rm -rf $(PM_TREE)
	mkdir -p $(PM_TREE)
	cp -a $(PM_LWIP)/. $(PM_TREE)/
	@set -e; for p in $(PM_USE); do \
	  echo "  apply $$(basename $$p)"; \
	  patch -p1 -F0 --no-backup-if-mismatch -s -d $(PM_TREE) < $$p; \
	done; \
	if find $(PM_TREE) -name '*.rej' -o -name '*.orig' | grep -q .; then echo "patches.mk: reject files found"; exit 1; fi
	touch $@

patched-tree: $(PM_STAMP)
	@echo "patched copy: $(PM_TREE)  ($(words $(PM_USE)) patches)"

verify-manifest:
	cd $(PM_LWIP) && sha256sum -c MANIFEST.sha256 | awk 'BEGIN{n=0;bad=0} /: OK$$/{n++; next} {bad++; print} END{print n " files OK, " bad " not OK"; exit bad?1:0}'

.PHONY: patched-tree verify-manifest
