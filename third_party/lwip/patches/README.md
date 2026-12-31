# lwIP patches

Our changes to upstream lwIP 2.2.1 live here, never in `../2.2.1/`.

- One file per change, named `NNNN-short-name.patch` (four digits, applied in numeric order at build time).
- Every patch starts with a header: what it repairs or changes, the upstream bug number (savannah / GitHub issue),
  the upstream commit hash it is taken from or based on (or "ours" with the reason), the files it touches, and
  whether it is security relevant.
- A patch is made against the unmodified files of `../2.2.1/` (check with `../2.2.1/MANIFEST.sha256`).
- The patches contain CRLF lines (the upstream files do); `../.gitattributes` marks them `-text`. Do not re-wrap them in an editor.
- Applied in number order with `patch -p1 -F0` inside a copy of `../2.2.1` (`make patched-tree` in `tests/net/lwip_host`; the
  pristine tree is never touched). Each patch has a test in `tests/net/lwip_host/patch_tests/` (`make patch-check`).
- Numbers 0001-0099 are upstream fixes after 2.2.1; 0101 and up are OUR OWN project patches (0108 = DNS NXDOMAIN, 0109 = DNS cache flush) (written from the RFC and the lwIP code; the header says which RFC sentence each rests on and says "OURS"). 0102 needs lwipopts.h LWIP_DNS_SECURE=7; 0106 needs IP_OPTIONS_ALLOWED=1 (both are set in source/copland/net/port/lwipopts.h).
- Number 0014 is deliberately empty (gap between 0013 and 0101): the patch was dropped after review and kept in `unused/` (header says why). Only files directly in this directory are applied; `unused/` is never read by the build.
- 0011 must stay before 0012 (0012 keeps the flags across a memset and needs the flags of a fresh block to be 0).
- All patches were written from the descriptions in working notes (not part of the
  repository), not copied from upstream; where the description left a choice, the header says what was chosen.

| No. | Name | Upstream | What |
|---|---|---|---|
| 0001 | arp-input-length | dc08cf7 | ARP frame shorter than the ARP header is dropped (was an out-of-bounds read) |
| 0002 | ip4-udp-nonetif-length | 102f8ff | UDP port of a too-short packet is not read |
| 0003 | ip4-input-version-length | d5523bb | first pbuf shorter than an IP header is dropped before any field is read |
| 0004 | dhcp-options-3-pbufs | 73b45e2 (#68779) | DHCP options spanning 3+ pbufs |
| 0005 | tcp-synrcvd-window | 6a3a944 (#68927) | SYN_RCVD needs an acceptable sequence number |
| 0006 | tcp-ooseq-trim | 3b94c1a (#68925, #68900) | out-of-order segment trimmed to the window |
| 0007 | tcp-fin-window | 777e6d4 (#68416) | queued FIN not copied into a segment that fills the window |
| 0008 | tcp-options-past-end | 3d896ba | TCP option bytes never read past the options |
| 0009 | tcp-timestamp-byteorder | 41a3609 | timestamp option byte order (no effect with LWIP_TCP_TIMESTAMPS=0) |
| 0010 | dhcp-renew-address-check | 01e9026 (#68960) | renewed lease with a new address goes through ACD |
| 0011 | dhcp-start-clear-flags | 4599f55 | dhcp->flags = 0 after mem_malloc |
| 0012 | dhcp-start-keep-extmem | 31d8988 | dhcp_start keeps DHCP_FLAG_EXTERNAL_MEM |
| 0013 | netif-find-short-name | e83337d (#68661) | no read past a short name |
| 0014 | (unused) | 13d7ac3 | NOT applied: file is in `unused/`. IP ID 0 for TCP packets up to 576 bytes; RFC 6864 s4 allows a constant ID only with DF set, and DF is unsafe without path-MTU discovery. Cost of leaving it out: only the ID field keeps its normal counter value |
| 0101 | ephemeral-port-random | ours (RFC 6056) | TCP and UDP local ports drawn at random per allocation from 49152-65535, ports in use skipped |
| 0102 | dns-source-port | ours (RFC 5452) | DNS answer must come from port 53 and arrive on its own request's source port (server address, ID and random port are already handled by LWIP_DNS_SECURE=7) |
| 0103 | udp-length-field | ours (RFC 768) | UDP length field < 8 or > IP payload: dropped; shorter than the IP payload: data and checksum cut to it |
| 0104 | tcp-rst-closed-port | ours (RFC 793 / 9293) | reset to a segment of no connection: ACK segment gets <SEQ=SEG.ACK><RST>, other gets <SEQ=0><ACK=SEG.SEQ+LEN><RST,ACK> |
| 0105 | syn-backoff | ours (RFC 6298 5.5, RFC 1122) | SYN retransmission timeout doubles (measured: 2.2.1 resent every 3 s, gave up after 18 s) |
| 0106 | ip-options-source-route | ours (RFC 7126) | with IP_OPTIONS_ALLOWED=1: LSRR/SSRR and malformed option lists dropped, other options skipped |
| 0107 | tcp-rst-bad-ack-states | ours (RFC 793 / 9293 3.10.7.3) | SYN_SENT / SYN_RCVD segment with an unacceptable ACK number: reset is <SEQ=SEG.ACK><RST> without ACK flag (needs 0104) |
| 0108 | dns-nxdomain-final | ours (RFC 1035 4.1.1, RFC 2308 2.1) | RCODE 3 (name does not exist) is the answer and is not repeated at the backup DNS server; SERVFAIL, REFUSED and the others still go on to it |
| 0109 | dns-flush-cache | ours (project rule) | new dns_flush_cache() (+ macro LWIP_DNS_FLUSH_CACHE): empties the static answer cache (TTL up to 7 days) and ends every lookup in flight, each callback once with a NULL address; the NetStack calls it when the interface goes down and when the address or the DNS servers change

Not taken (with reason): fac4718 (UDP-Lite is not built), 8e92e11 and 56b29f8 (IP_FRAG / IP_REASSEMBLY are 0, the code is
not compiled), e7ab7e0 (autoip.c is not part of our subset), 9c8f71d (no effect here), 0f8331d (assertion only).
