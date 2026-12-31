/*
 * otmod.h -- the module glue's entry points (otmod_core.c).  One module fragment per name (tcp, udp, rawip) calls these from its
 * streamtab (otmod_mod.c).  See SHIM_DESIGN.md section 16.
 */
#ifndef OTMOD_H
#define OTMOD_H

#include "otmod_os.h"
#include "dnrcalls.h"   /* the five private panel calls: ONE definition of numbers and sizes (module, client library and tests all read it) */

#ifdef __cplusplus
extern "C" {
#endif

#define OTM_KIND_TCP    1u
#define OTM_KIND_UDP    2u
#define OTM_KIND_RAWIP  3u
#define OTM_KIND_DNR    4u   /* "dnr" stream (E5): private M_PROTO messages, no TPI endpoint; see the block below */

/* ---- the `dnr` stream (E5; design decision, see design note INET_DESIGN section 10, which overrides sections 2-8) -------------------------------------
 * M_PROTO (M_PCPROTO is accepted too) messages made of int32 words in the NATIVE byte order (rd32n/wr32n, like SEED and TPI).  Only the first block is read, b_cont is freed.
 *   OTM_DNR_IFACE_GET  request  12 B [prim, cookie, index]            (index is ignored by the module; the library validates it)
 *                      answer   44 B [prim, cookie, status, ip, mask, gateway, dns0, mtu, flags (bit 0 = up),
 *                                     mac0..3 as ONE number (mac0 in bits 31..24), mac4 in bits 31..24 and mac5 in bits 23..16 of the next number, bits 15..0 = 0]
 *   OTM_DNR_A_LOOKUP   request  12 + namelen B [prim, cookie, namelen] + name bytes (1..255)    rule: len >= 12 && namelen <= 255 && len - 12 == namelen
 *                      answer   32 B [prim, cookie, status, n (0..4), addr0..addr3]  (addresses as numbers, first octet in the top byte), sent when the stack answers
 *   any other primitive, or a known one with a wrong length: 12 B [prim, cookie, OTM_DNS_NOTSUPPORTED] when the message is at least 8 bytes long, else dropped.
 * An answer other than NOTSUPPORTED carries the full size of its kind (the unused words are 0). */
#define OTM_DNR_IFACE_GET     0x4F20u
#define OTM_DNR_A_LOOKUP      0x4F21u
/* ---- private calls of the TCP/IP panel and its holder program (network plan step 3; design decision, see the network plan).  Same rules as above:
 * int32 words in native order, exact lengths (a known primitive with another length is NOTSUPPORTED), only the first block is read, an answer always has its full size.
 *   OTM_DNR_SET_ADDR   request 32 B [prim, cookie, mode, ip, mask, gateway, dns0, dns1]   mode 0 = automatic (DHCP), the other numbers must be 0;
 *                      mode 1 = typed: the numbers must pass the stack's own rule (ns_addr_valid); anything else BADARG.  Only when TCP/IP is OFF (no control stream): the choice is
 *                      kept and used by the NEXT switch-on (typed: the interface comes up without DHCP, so no DHCP frame is ever sent; then the address is set).  While it is on: BADSTATE.
 *                      answer 12 B [prim, cookie, status]
 *   OTM_DNR_IFACE_DOWN request 12 B [prim, cookie, release (0 or 1)]   the clean start of a switch-off: the lease is released NOW (release 1), while the lower streams are still linked;
 *                      answered when the release frame has been passed to the driver.  The holder then closes its control stream.  Off already: NETDOWN.  Twice: OK, nothing more is sent.
 *                      answer 12 B [prim, cookie, status]
 *   OTM_DNR_STATUS_GET request 12 B [prim, cookie, 0]   what the panel shows, also while TCP/IP is not up yet
 *                      answer 60 B [prim, cookie, status, on (a control stream is open), flags (NS_IFF_x), dhcp_state (NS_DHCP_x, 0 none), lease_s, ip, mask, gateway, dns0, dns1, mtu, mac_hi, mac_lo]
 *                      status OK (the numbers are 0 while off or before the first report). */
/*   OTM_DNR_DISK_TIMES  request 12 + 12*n B [prim, cookie, n (1..24), then n x (UpTime ns high word, UpTime ns low word, blocks read)] in the order they completed.  The holder program reads
 *                      blocks of a file from its MAIN task with the no-cache bit, notes UpTime at each completion and passes only these numbers (never block numbers or data).  The FIRST call of a
 *                      switch-on period (until the control stream closes) goes to net_port_entropy_event(DISK, ...): 1 bit at most per triple, gaps of 20 ms, the pool's cap for disk = 24 of the
 *                      64 bits that make it ready, so this source can never make it ready alone.  Every later call is mixed into the pool and credited NOTHING.  Works while TCP/IP is off.  Any program that opens a dnr
 *                      stream can send it: a program that invents times can only make the pool BELIEVE it holds more than it does (ASSUMPTION: accepted, like the seed file).
 *                      answer 16 B [prim, cookie, status, disk bits credited so far] */
#define OTM_DNR_DISK_TIMES    ((uint32_t)DNRC_DISK_TIMES)
#define OTM_DNR_DISK_MAX      ((uint32_t)DNRC_DISK_MAX)
#define OTM_DNR_SET_ADDR      ((uint32_t)DNRC_SET_ADDR)
#define OTM_DNR_IFACE_DOWN    ((uint32_t)DNRC_IFACE_DOWN)
#define OTM_DNR_STATUS_GET    ((uint32_t)DNRC_STATUS_GET)
#define OTM_DNS_BADARG        ((uint32_t)DNRC_ST_BADARG)
#define OTM_DNS_BADSTATE      ((uint32_t)DNRC_ST_BADSTATE)
#define OTM_DNS_OK            0u
#define OTM_DNS_NOSERVER      1u
#define OTM_DNS_NETDOWN       2u
#define OTM_DNS_FAILED        3u
#define OTM_DNS_NOMEM         4u
#define OTM_DNS_BADNAME       5u
#define OTM_DNS_BUSY          6u
#define OTM_DNS_NOTSUPPORTED  7u
#define OTM_DNR_MAX_STREAMS   8u          /* open dnr streams; the ninth open is refused (error 12) */
#define OTM_DNR_PER_STREAM    2u          /* lookups in flight per stream; the third is answered BUSY */
#define OTM_DNR_ORPHANS       4u          /* lookups of closed streams that are still tracked (their answer is dropped); older ones are forgotten */
#define OTM_DNR_SEQ_BASE      0x40000000u /* module-assigned request numbers (never the library's cookie) live in 0x40000000..0x7FFFFFFF */

int  otm_open(unsigned kind, queue_t *q, uint32_t *devp, int oflag, int sflag, void *cred);
int  otm_close(queue_t *q, int flag, void *cred);
int  otm_wput(queue_t *q, mblk_t *mp);
int  otm_wsrv(queue_t *q);
int  otm_rput(queue_t *q, mblk_t *mp);
int  otm_rsrv(queue_t *q);
/* LOWER side of a multiplexing stream (STREAMS mux): the queues of a lower stream that the control stream linked with I_LINK.  streamtab st_muxrinit / st_muxwinit
 * (ASSUMPTION: Open Transport honours them for a module; nothing has answered yet).  lrput: a message from the driver below; lrsrv: back-enable after flow control. */
int  otm_lrput(queue_t *q, mblk_t *mp);
int  otm_lrsrv(queue_t *q);
int  otm_lwsrv(queue_t *q);
/* InitStreamModule / TerminateStreamModule; `name` is the module's name for the log */
int  otm_init_module(const char *name);
void otm_term_module(const char *name);
/* GetOTInstallInfo: logs the data layout of this fragment */
void otm_note_load(const char *name);
#define OTM_ENT_PER_SECOND 64u   /* ENTROPY_TIMES events taken per second; more are counted and skipped */
void otm_input_event(uint32_t hi, uint32_t lo);   /* the time of a physical input event (3b); see otmod_core.c */

/* statistics for tests and the log */
typedef struct otm_stats {
    uint32_t opens, closes, wputs, wsrvs, rputs, rsrvs, ticks, pumps, ev_in, retries, bufcalls, held_events, alloc_fail;
    uint32_t stack_min_remaining, stack_max_used, stack_window;
    uint32_t streams_now, streams_peak, conres_unresolved;
    uint32_t ns_submits, ns_submit_err, ioctl_nak, raw_refused, timer_mode;
    uint32_t mem_allocs, mem_frees, blk_allocs, mem_reports;
    uint32_t ns_creates, ns_destroys, lower_rx, lower_tx, lower_blocked, lower_hangups, lower_dropped_down, lowers_linked, off_errors, off_refused;
    uint32_t close_nostream, stack_unknown, idle_dumps, ticks_stray, ticks_at_last_close, entropy_samples, entropy_bits_tick, flush_up;
    uint32_t dnr_iface, dnr_lookups, dnr_answers, dnr_dropped_full, dnr_orphaned, dnr_orphan_dropped, dnr_orphan_evicted, dnr_unknown_ev, dnr_busy, dnr_refused_open, dnr_notsupp, dnr_short, dnr_down_answers, dnr_submit_err, dnr_cfg, dnr_ifdown, dnr_status, dnr_cfg_refused, dnr_disk_events, dnr_disk_uncredited, seed_get, seed_put, seed_refused, input_events, input_dropped, input_flooded, holder_forced_off, times_refused;
} otm_stats;
const otm_stats *otm_get_stats(void);
/* test hooks (host only; harmless on the target) */
void otm_test_reset(void);
void otm_test_set_require_on(int on);   /* 1 = the module default since the shared core: opening a TCP/UDP endpoint fails at once (6) unless a control stream holds TCP/IP on; 0 = legacy (host tests, fresh()) */
int  otm_is_on(void);                   /* a control stream is open and has linked at least one lower stream */
/* The ONLY function pointer that OT is allowed to call besides the streamtab ones: it comes from a data cell, so elf2pef makes it a transition vector
 * (a plain code address handed to OT crashed the first live run: PC = first word of dt_proc).  See otmod_core.c and tools check_otm_callbacks. */
void (*otm_ot_dt_entry(void))(void *);
int  otm_test_check(void);              /* 0 = consistent */
/* log one line per stream that is still open (serial, kind, TPI state, queue depths) and the timer; why = a short tag.  Used by the idle watchdog and by tests. */
void otm_dump_streams(const char *why);
/* one line: OT allocation counters, NetStack handle counts, lwIP heap/pools (with -DNET_LWIP_STATS) */
void otm_mem_report(const char *tag);

#ifdef __cplusplus
}
#endif
#endif /* OTMOD_H */
