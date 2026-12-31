/*
 * net_port.h -- the seam between lwIP (third_party/lwip/2.2.1) and the platform.
 *
 * Standalone: includes only <stddef.h> and <stdint.h>, so lwipopts.h can include it before any
 * lwIP type exists. Freestanding C99; header-only compatible with MSVC.
 *
 * Who implements what
 *   net_port_millis(), net_port_micros()   one per target: port_host_time.c (host tests, virtual
 *                                          clock the tests advance) or port_copland_time.c (PowerPC)
 *   net_port_diag(), net_port_assert()     one per target; port_host_diag.c prints / aborts (host)
 *   net_port_rand.c                        shared: entropy pool, keyed hash, ISN, random numbers
 *   net_port_siphash.c                     shared: SipHash-2-4 (written for this project, C99)
 */
#ifndef NET_PORT_H
#define NET_PORT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ---- time -------------------------------------------------------------------------------- */
/* Milliseconds since the stack started. Wraps after 2^32 ms (49.7 days); lwIP copes with that. */
uint32_t net_port_millis(void);
/* Microseconds since the stack started, 64 bit, so the ISN clock (RFC 6528: 4 us ticks) never jumps. */
uint64_t net_port_micros64(void);
/* Low 32 bits of net_port_micros64(), for jitter samples. */
uint32_t net_port_micros(void);

/* ---- diagnostics (LWIP_PLATFORM_DIAG / LWIP_PLATFORM_ASSERT are routed here) ----------------- */
void net_port_diag(const char *fmt, ...);
void net_port_assert(const char *message, const char *file, int line); /* does not return */

/* ---- randomness --------------------------------------------------------------------------------
 * What a Mac has at start (see net_port_rand.c for the full statement): no hardware RNG. A 32-bit
 * counter is not entropy. The pool is only as unpredictable as what the platform feeds it.
 */
#define NET_PORT_ENTROPY_READY_BITS 64u  /* credited bits before net_port_entropy_ready() is true */
#define NET_PORT_RX_CAP_BITS        8u   /* received frames of every kind together can credit this many bits (round 35e, design decision): a neighbour on the network chooses and observes their times */
#define NET_PORT_ENTROPY_MAX_BITS   256u /* credit saturates here */

/* Forget everything (pool, ISN key, credit, counters). Tests call it; the platform calls it once. */
void net_port_rand_reset(void);

/* Stir bytes into the pool. No entropy credit: use for data of unknown quality. */
void net_port_entropy_mix(const void *data, size_t len);
/* Same, and credit `bits` of entropy the caller is willing to vouch for (a CONSERVATIVE estimate;
 * it is an estimate, not a measurement). */
void net_port_entropy_mix_credit(const void *data, size_t len, unsigned bits);
/* Called by the driver for every received frame: stirs in the arrival time (net_port_micros()),
 * the frame length and the first 14 bytes; credits 1 bit if the microsecond clock moved since the
 * previous frame, else 0. */
void net_port_entropy_rx_frame(const void *frame, size_t len);

/* Timing events reported by the system's servers (design: ENTROPY_SEED_DESIGN section 7). `kind` NET_PORT_EV_INPUT (a physical key or
 * mouse event taken from a driver; never one posted by a program) or NET_PORT_EV_DISK (a completed request of a rotating or optical
 * device; flash and image files are not reported). `t_ns` is UpTime in nanoseconds at the moment the server took the event (input) or
 * for disk the DURATION of the request (round 35e, not a time of day); `detail` is mouse dx/dy packed as (dx & 0xFFFF) << 16 | (dy & 0xFFFF) for input, the request length in blocks for disk;
 * never a key code, never a block number, never data. Every event is stirred in. It is credited 1 bit (disk: when the smallest of |first|, |second|, |third| difference of the DURATIONS reaches NET_PORT_EV_DISK_MIN_DIFF_NS; input: when the smallest of |first|, |second|, |third| difference of the times reaches NET_PORT_EV_INPUT_MIN_DIFF_NS), and at least 20 ms (NET_PORT_EV_MIN_GAP_NS) have
 * passed since the last credited event of that kind; a kind stops being credited at its cap (input 32 bits, disk 24 bits). */
enum { NET_PORT_EV_INPUT = 0, NET_PORT_EV_DISK = 1, NET_PORT_EV_KINDS = 2 };
#define NET_PORT_EV_MIN_GAP_NS 20000000ull
/* INPUT only (round 35d, design decision 2026-12-26): credit needs min(|d1|,|d2|,|d3|) of the event times >= this (8 ms). ASSUMPTION for the value: no recorded per-event times exist;
 * it is above the delivery granularity of the keyboard path (ADB polling about 11 ms, 60 Hz tick 16.7 ms) divided by two and below the spread of human typing gaps (see ns_tests test 18). Mixed-in data is never limited. */
#define NET_PORT_EV_INPUT_MIN_DIFF_NS 8000000ull
/* DISK (round 35e): the event value is the DURATION of one read; credit needs min(|d1|,|d2|,|d3|) of the durations >= 0.5 ms. ASSUMPTION: the resolution of UpTime on our machines was never measured
 * (the emulator's timebase and a real 601/604 timebase are not read anywhere in the project); 0.5 ms is far above any timebase tick of 1 us or finer and below the rotational spread of a real disk
 * (8.3 ms per turn at 7200 rpm, 11.1 ms at 5400). A disk image on the emulator has no mechanics: its durations are (nearly) constant and earn (nearly) nothing. */
#define NET_PORT_EV_DISK_MIN_DIFF_NS 500000ull
void net_port_entropy_event(unsigned kind, uint64_t t_ns, uint32_t detail);
/* Per kind: events seen, bits credited, events refused (not credited). Unknown kind: all zero. */
void net_port_entropy_event_stats(unsigned kind, uint32_t *events, uint32_t *credited, uint32_t *refused);

unsigned net_port_entropy_credit(void);      /* bits credited so far (<= NET_PORT_ENTROPY_MAX_BITS) */
int      net_port_entropy_ready(void);       /* credit >= NET_PORT_ENTROPY_READY_BITS */
/* Number of random values handed out while not ready. The platform wrapper should wait for
 * net_port_entropy_ready() before the first DHCP/DNS/TCP; tests assert this stays 0. */
uint32_t net_port_rand_unready_draws(void);

/* ---- seed file (design: design note ENTROPY_SEED_DESIGN section 3) ------------------------------------------
 * The file `Preferences:Network Seed` holds 32 bytes. This module only makes and takes the 32 bytes; reading and writing
 * the file is done by the program that owns the file system (a kernel-side stack does not touch files).
 * export: 32 bytes drawn from the pool (never its key); the pool ratchets, so exporting twice gives two different values.
 *         It is not counted as a value handed out while not ready.
 * import: the bytes are always stirred in. They are CREDITED (32 bits) only when the caller says that (a) the file was
 *         rewritten with a new export straight afterwards (`rewritten`), so a restored image does not replay one seed twice,
 *         and (b) its modification time is not in the future (`time_ok`). Returns the bits credited: at most 32 and at most what the file says
 *         the pool held when it was written. Round 36: ONCE PER POOL (= per boot): the first import decides, every later one is stirred in and earns 0;
 *         and a seed this pool exported itself earns 0 (the pool remembers the last 8 exports), so off/on rounds in one boot add nothing.
 * Weakness (stated in the design): whoever reads the file or the disk has the seed; it adds to the live sources, never replaces them. */
#define NET_PORT_SEED_BYTES 32u
void     net_port_seed_export(uint8_t out[32]);
unsigned net_port_seed_import(const uint8_t in[32], int rewritten, int time_ok);

uint32_t net_port_rand32(void);              /* LWIP_RAND() */
void     net_port_rand_bytes(void *out, size_t len);

/* RFC 6528 initial sequence number. Declared with void* so lwipopts.h need not know ip_addr_t;
 * the arguments are `const ip_addr_t *` (lwIP, host byte order ports). */
uint32_t net_port_tcp_isn(const void *local_ip, uint16_t local_port,
                          const void *remote_ip, uint16_t remote_port);

/* Self-tests of the primitives (SipHash vectors, determinism). Returns 0 when all pass, else the
 * number of the failing check. */
int net_port_rand_selftest(void);

/* ---- host-only seed hook (port_host_seed.c) ---------------------------------------------------- */
/* Reset the pool and seed it from a fixed value, crediting NET_PORT_ENTROPY_MAX_BITS, so tests are
 * reproducible and not "unready". NOT for the target. */
void net_port_host_seed_fixed(uint32_t value);

/* ---- host-only virtual clock (port_host_time.c) ------------------------------------------------ */
void net_port_host_time_set_us(uint64_t us);
void net_port_host_time_advance_ms(uint32_t ms);
void net_port_host_time_advance_us(uint32_t us);

/* ---- PowerPC-only (port_copland_time.c) -------------------------------------------------------- */
/* Seed from what the platform can see at start. The caller passes values it already has (the
 * Ethernet MAC address, the real-time-clock seconds); this adds UpTime() and the addresses of its
 * own objects. Credits 8 bits in total, deliberately little. */
/* The machine's own Ethernet address: the seed file is bound to it (round 35e). Without a call (host tests) the tag uses no address. */
void net_port_set_machine_id(const uint8_t mac[6]);
void net_port_copland_seed(const uint8_t mac[6], uint32_t rtc_seconds);

#ifdef __cplusplus
}
#endif
#endif /* NET_PORT_H */
