# TPI mapping layer (DRAFT)

A plain-C module-side library that translates between **Open Transport STREAMS messages** (TPI primitives in `M_PROTO` / `M_PCPROTO`
plus `M_DATA`) and the **NetStack ABI** (`../stack/ns_abi.h`, `ns.h`; design: `SHIM_DESIGN.md` sections 2, 3, 5, 7, 10, 12).
It has no operating-system dependence and allocates nothing itself: the module supplies the allocator, the way to submit a request
to the NetStack and the way to put a message upstream (`tpi_env`). Nothing here has run inside Copland or Open Transport; all
evidence is from host tests against the real NetStack (`tests/net/tpi`, see below).

Files: `tpi_msg.[ch]` (minimal message block + helpers), `tpi_prim.h` (primitive numbers and structures), `tpi_opt.[ch]` (option tables),
`tpi.[ch]` (hub, endpoints, plan engine, handlers). C99, `-pedantic -Werror`, no VLAs, freestanding PowerPC.

## What it maps

| TPI | NetStack |
|---|---|
| open / `T_INFO_REQ` / `T_INFO_ACK` | `OPEN`, answered locally (TCP: TSDU 0, TIDU 1460, `T_COTS_ORD`; UDP: TSDU 1460, `T_CLTS`) |
| `T_BIND_REQ` / `T_BIND_ACK` (+ listen when `CONIND_number > 0`) | `BIND` (+ `LISTEN`); `CONIND_number` is clamped to 2 (`NS_MAX_PENDING`) |
| `T_UNBIND_REQ` | `CLOSE` + `OPEN` (the NetStack has no unbind) |
| `T_CONN_REQ` / `T_CONN_CON` | `CONNECT` / `CONNECTED` |
| `T_CONN_IND` / `T_CONN_RES` / `T_DISCON_REQ` (reject) | `CONN_IND` / `ACCEPT` (other handle, or the listener itself: new handle, `ACCEPT`, old closed) / `REJECT` |
| `T_DISCON_REQ` / `T_DISCON_IND` | `DISCONNECT` / `DISCONNECTED`, `CONN_CANCEL`, errors |
| `T_DATA_REQ` / `T_DATA_IND` | `SEND` in pieces against cumulative TX credit / `DATA_IND` + `CONSUME` after delivery |
| `T_ORDREL_REQ` / `T_ORDREL_IND` | `SHUTDOWN_TX` / `ORDREL` (never before the data that preceded it) |
| `T_UNITDATA_REQ` / `T_UNITDATA_IND` / `T_UDERROR_IND` | `SEND_TO` / `DATA_FROM` / argument errors |
| `T_OPTMGMT_REQ` / `T_OPTMGMT_ACK` | local table (see "not done") |
| `T_OK_ACK` / `T_ERROR_ACK` | the answer to every ack-type request; `TOUTSTATE` for an illegal state **without** calling the NetStack |
| `M_FLUSH` | `FLUSHR` drops queued data (and `CONSUME`s it), keeps control indications; `FLUSHW` calls `env->flush_write` |
| `T_EXDATA_REQ` | refused (fatal `M_ERROR`), `ETSDU_size = T_INVALID` |
| NetStack restart | `tpi_hub_ns_restart()`: connected endpoints get `T_DISCON_IND(ECONNRESET)`, the others `M_ERROR(ENETDOWN)`; nothing is sent to the new NetStack for old handles |

Options (`TCP_NODELAY`, keep-alive per connection (off by default), `IP_REUSEADDR`, `XTI_RCVBUF`/`XTI_SNDBUF`, `IP_TTL`, `IP_TOS`,
`TCP_MAXSEG`, `UDP_CHECKSUM`, `UDP_RX_ICMP`) with `T_NEGOTIATE / T_CHECK / T_DEFAULT / T_CURRENT`, `T_ALLOPT`, per-option status,
read-only rules per state.

## Classification of the claims

| Claim | Class |
|---|---|
| XTI error numbers (`TBADADDR`..`TPROTO`), OT `errno` numbers, XTI states, option flags/result flags, `TOption` layout, `T_ALIGN` 4, `InetAddress` 16 bytes, `TEndpointInfo` fields, `MakeTPIEError` | VERIFIED (`OpenTransport.h`, `OpenTptModule.h` in `d11e4_headers`) |
| Level/option numbers `INET_IP 0`, `INET_TCP 6`, `INET_UDP 0x11`, `IP_TOS 2`, `IP_TTL 3`, `IP_REUSEADDR 4`, `TCP_NODELAY 1`, `TCP_MAXSEG 2`, keep-alive structure, "read-only in `T_UNBND`" | STRONGLY SUPPORTED (Open Transport reference text; `OpenTptInternet.h` is **not** in `d11e4_headers`) |
| **TPI primitive numbers** (101..112 requests, 122..135 acks/indications, 142/143 resolve; round 6) | **VERIFIED** (D11E4 code: OTNativeClientLib send/handle chains, OTKernelLib TTPIModule dispatch tables, Apple's OTModl$tpi8022x / OTModl$ddp builders) |
| Layouts: T_info_ack (11 words), T_bind_ack/req, T_error_ack, T_ok_ack, T_optmgmt_ack/req, T_unitdata_ind, T_uderror_ind, T_discon_ind, T_conn_req, T_data_req; ack = `M_PCPROTO`, indications/requests mostly `M_PROTO`; TLI error to OT error rule (-3149 - TLI, TSYSERR: -3199 - errno); TS_ numbers 1, 2, 4, 6, 7, 8, 10, 11, 12 | **VERIFIED** (see `design note OT_TPI_CONTRACT` for each fragment and offset) |
| T_addr_ack field order, T_resolveaddr_*, names of 142/143, `TS_` numbers 3, 5, 9, 13..17, `M_FLUSH`/`M_ERROR` numbers, the T_conn_ind / T_conn_con / T_conn_res layouts not built by any Apple module | STRONGLY SUPPORTED or **HYPOTHESIS** (SVR4 order, field names from OT strings); marked per field in the contract |
| 113..121, 136..141, 160 (OT-private: request/reply family, event notification): meaning and layouts | UNKNOWN in detail; unsupported by this layer (T_ERROR_ACK TNOTSUPPORT carrying the number) |
| The `T_OPTMGMT_ACK` overall `MGMT_flags` rule, `T_UDERROR_IND.ERROR_type` values, `DISCON_reason` values (BSD `errno`) | HYPOTHESIS |
| Width of `IP_TTL` / `IP_TOS` values (accepted as 1 or 4 bytes on input, answered with 4) | HYPOTHESIS |
| Whether Open Transport sends non-`T_INFO` acks as `M_PCPROTO` | VERIFIED for acks built by D11E4 modules (mi_tpi_ack_alloc family = `M_PCPROTO`); OT accepts both for requests |
| Behaviour towards the NetStack (legal states, credit, `CONSUME`, ordering, restart) | VERIFIED by the host tests against the real NetStack |
| Behaviour inside Open Transport / the Copland kernel | UNKNOWN (never run there) |

## What is DRAFT / deviates / is not done

* **Options are only stored.** `NS_REQ_OPTION_SET` returns `NOSYS`, so `TCP_NODELAY`, keep-alive, `IP_REUSEADDR`, `IP_TTL`, `IP_TOS` have **no
  effect** in the stack yet (`env->ns_applies_options` exists and is unused). `XTI_RCVBUF/SNDBUF` report the stack's fixed 5840 bytes
  (`T_PARTSUCCESS` when asked for something else); `UDP_CHECKSUM` off is `T_FAILURE`.
* **`T_CONN_CON` arrives before `T_CONN_RES`.** lwIP completes the handshake before the program accepts, so the client sees `T_CONN_CON`
  while the server is still in `TS_WRES_CIND`. TPI order (`T_CONN_RES` first) is not reproducible without a NetStack change.
* **Listening endpoints and a restart:** `SHIM_DESIGN.md` says `T_DISCON_IND`; the library sends one `T_DISCON_IND` per pending connection
  **and** an `M_ERROR(ENETDOWN)` (the listener cannot continue on a new epoch). Decide in review.
* **A write after a provider disconnect** (crossing) is dropped and counted (`crossing_drops`), not fatal. HYPOTHESIS about what Open Transport does.
* `M_FLUSH` keeping control indications (`T_ORDREL_IND`, `T_DISCON_IND`, `T_CONN_IND`) is a design choice, not a verified OT rule.
* A connection that ends goes back to `TS_IDLE` by `CLOSE` + `OPEN` + re-`BIND` of the same address (fallback: port 0 once).
* Not done: expedited data, `T_OPTMGMT` options inside `T_CONN_REQ/RES/UNITDATA` beyond framing checks, multicast, ICMP errors to UDP
  (`UDP_RX_ICMP` reads `T_NO`), `TCP_KEEPALIVE` timers, Ethernet/DHCP/DNS/ping (not TPI-visible here), the OT module glue itself
  (`SHIM_DESIGN.md` section 1: `Open`/`Close`/`wput`/`rsrv` registration).
* Limits: 64 endpoints per hub (`TPI_MAX_EPS`), 16 queued indications per endpoint, 2 pending connections per listener, 256 control
  bytes examined per primitive, a NetStack owner has at most half the lwIP PCB pool per protocol (a default-profile limit: 4 handles per protocol).

## Tests (`tests/net/tpi`)

`make -C tests/net/tpi run` (plain), `SAN=1`, `PATCHED=1`, `ppc-check`, `be-check`, `check`. `tpi_tests`: 1920 checks (info, bind/unbind, 300000-byte
loopback echo through `CONN_REQ/IND/RES` and accept on the listener itself, listener errors / reject / timeout, ordering and `CONSUME`,
UDP, options, a 110-cell state matrix against an independently written table, 10585 malformed primitives, restart, flush, allocation
failure at every allocation, disconnect paths). `tpi_fuzz seed iters`: random and state-aware primitives, flow control, clock, allocation
failures, restarts with and without telling the hub; after **every** iteration `tpi_hub_check`, `ns_check`, no illegal request counted by the
NetStack. `be_tpi`: the same layer as a big-endian PowerPC program under `qemu-ppc-static`.

PowerPC size (`-O2 -mcpu=601`, `make ppc-check`): `tpi_msg` 1804, `tpi_opt` 5188, `tpi` 31209 = **38201 bytes** text, no data/bss; needs only
`memcpy` and `memset`.
