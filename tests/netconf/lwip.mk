# lwip.mk -- netconf plug-in for lwIP 2.2.1 + our port files.  Included by Makefile when PLUGIN=lwip.
#
#   make PLUGIN=lwip [SAN=1] run                      pristine upstream tree (third_party/lwip/2.2.1)
#   make PLUGIN=lwip LWIPDIR=<tree> LWIPTAG=_patched run   another tree with the same layout (src/core, src/include)
#
# Flags: -std=c99 -Wall -Wextra -Werror everywhere; -pedantic only on our own files (plug-in, port files),
# as tests/net/lwip_host/Makefile does.  -DNET_LWIP_STATS turns the lwIP counters on (memory_in_use()).
LWIPROOT ?= ../../third_party/lwip/2.2.1
LWIPDIR  ?= $(LWIPROOT)
LWIPTAG  ?=
# LWEXTRAINC: extra -I searched first, e.g. a directory with an experimental lwipopts.h (experiments only, see EXPECTED_RESULTS_lwip.txt)
LWEXTRAINC ?=
PORTDIR  := ../../source/copland/net/port
LWBUILD  := build/lwip$(LWIPTAG)$(SUFFIX)
LWSRC := \
  core/def core/dns core/inet_chksum core/init core/ip core/mem core/memp core/netif core/pbuf \
  core/stats core/sys core/tcp core/tcp_in core/tcp_out core/timeouts core/udp \
  core/ipv4/acd core/ipv4/dhcp core/ipv4/etharp core/ipv4/icmp core/ipv4/ip4 core/ipv4/ip4_addr \
  core/ipv4/ip4_frag netif/ethernet
LWPORT := net_siphash net_port_rand port_sys port_host_time port_host_seed port_host_diag
LWOBJS := $(addprefix $(LWBUILD)/lwip/,$(addsuffix .o,$(LWSRC))) $(addprefix $(LWBUILD)/port/,$(addsuffix .o,$(LWPORT)))
LWHDR  := $(wildcard $(PORTDIR)/*.h $(PORTDIR)/arch/*.h)
LWINC  := $(LWEXTRAINC) -I$(PORTDIR) -I$(LWIPDIR)/src/include
LWFLAGS := -std=c99 -O1 -g -Wall -Wextra -Werror -DNET_LWIP_STATS $(SANFLAGS)

override PLUGIN := plugins/lwip_stack.c $(LWOBJS)
BIN    := build/nct_lwip$(LWIPTAG)$(SUFFIX)
CFLAGS += -DNET_LWIP_STATS $(LWINC)

$(LWBUILD)/lwip/%.o: $(LWIPDIR)/src/%.c $(LWHDR)
	@mkdir -p $(dir $@)
	$(CC) $(LWFLAGS) $(LWINC) -c $< -o $@
$(LWBUILD)/port/%.o: $(PORTDIR)/%.c $(LWHDR)
	@mkdir -p $(dir $@)
	$(CC) $(LWFLAGS) -pedantic $(LWINC) -c $< -o $@
