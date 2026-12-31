/* nct.h -- internal declarations of the netconf runner (not part of the plug-in interface). */
#ifndef NCT_H
#define NCT_H

#include <stddef.h>
#include <stdint.h>
#include "netstack_ops.h"

#define NCT_FRAME_MAX 4096
#define NCT_MAXKV 40
#define NCT_MAXPOS 8
#define NCT_ERRLEN 512

/* ------------------------------------------------------------ packets */
typedef struct frame {
    uint8_t b[NCT_FRAME_MAX];
    size_t len;
} frame;

typedef struct pkt {
    const uint8_t *raw;
    size_t len;
    uint8_t eth_dst[6], eth_src[6];
    unsigned eth_type;
    /* ARP */
    int is_arp;
    unsigned a_hw, a_pro, a_hlen, a_plen, a_op;
    uint8_t a_sha[6], a_tha[6];
    uint32_t a_spa, a_tpa;
    /* IPv4 */
    int is_ip;
    unsigned ip_ver, ip_ihl, ip_tos, ip_totlen, ip_id, ip_df, ip_mf, ip_frag, ip_ttl, ip_proto;
    uint32_t ip_src, ip_dst;
    const uint8_t *l4;
    size_t l4len;      /* bytes of IP payload present (bounded by total length and frame) */
    int bad_ip;        /* header checksum wrong or header inconsistent */
    /* ICMP */
    int is_icmp;
    unsigned ic_type, ic_code;
    uint32_t ic_rest;
    unsigned ic_id, ic_seq;
    const uint8_t *ic_data;
    size_t ic_dlen;
    int ic_has_orig;
    uint32_t o_src, o_dst;
    unsigned o_proto, o_sport, o_dport;
    /* UDP */
    int is_udp;
    unsigned u_sport, u_dport, u_len, u_sum;
    const uint8_t *u_data;
    size_t u_dlen;
    /* TCP */
    int is_tcp;
    unsigned t_sport, t_dport, t_doff, t_flags, t_win, t_urg;
    uint32_t t_seq, t_ack;
    int t_mss, t_wscale, t_sackok;
    const uint8_t *t_data;
    size_t t_dlen;
    /* DNS (UDP port 53 on either side) */
    int is_dns;
    unsigned d_id, d_flags, d_qd, d_an, d_ns, d_ar;
    char d_qname[256];
    unsigned d_qtype, d_qclass;
    /* DHCP (UDP 67/68) */
    int is_dhcp;
    unsigned h_op, h_htype, h_hlen, h_secs, h_flags;
    uint32_t h_xid, h_ciaddr, h_yiaddr, h_siaddr, h_giaddr;
    uint8_t h_chaddr[6];
    int h_msgtype;
    uint32_t h_reqip, h_server, h_lease;
    int h_has_reqip, h_has_server, h_has_lease;
    char h_hostname[64];
    uint8_t h_optseen[256];
    int h_cookie_ok;
    int bad_l4;        /* L4 checksum wrong or header impossible */
} pkt;

uint16_t nct_csum(const uint8_t *p, size_t n, uint32_t init);
uint16_t nct_l4csum(uint32_t src, uint32_t dst, unsigned proto, const uint8_t *seg, size_t n);
void nct_decode(const uint8_t *f, size_t len, pkt *p);
/* DNS name helpers */
int nct_dns_name_read(const uint8_t *msg, size_t mlen, size_t off, char *out, size_t outcap, size_t *next);
size_t nct_dns_name_write(uint8_t *out, size_t cap, const char *name);

/* ------------------------------------------------------------ script */
typedef struct kv {
    char key[32];
    int op;            /* 0 '=', 1 '!=', 2 '>=', 3 '<=' */
    const char *val;   /* NUL-terminated, escapes decoded */
    size_t vlen;       /* length in bytes (strings may contain NUL) */
    int quoted;
    int used;          /* consumed by a builder/matcher (unknown-key detection) */
} kv;

typedef struct cmd {
    const char *file;
    int line;
    char name[24];
    const char *pos[NCT_MAXPOS];
    size_t poslen[NCT_MAXPOS];
    int npos;
    kv a[NCT_MAXKV];
    int nkv;
    char *pool;        /* owns pos/val memory */
    int jump;          /* repeat/endrepeat partner index */
    struct cmd *alt;   /* next alternative of an "either" line */
} cmd;

typedef struct qframe {
    uint32_t ts;
    size_t len;
    uint8_t *data;
    int consumed;
} qframe;

typedef struct qevent {
    ns_event ev;
    uint32_t ts;
    int consumed;
} qevent;

#define NCT_MAXVARS 64
typedef struct var {
    char name[32];
    uint64_t num;
    char *str;         /* NULL = numeric */
    size_t slen;
} var;

typedef struct hname {
    char name[32];
    int handle;
    int kind;          /* 1 udp, 2 tcp, 3 dns */
} hname;

typedef struct ctx {
    const ns_ops *ops;
    void *stack;
    int started;
    ns_config cfg;
    uint8_t peer_mac[6];
    uint32_t peer_ip;
    uint32_t dhcp_server;
    int arp_auto;
    uint8_t arp_auto_mac[6];
    uint32_t arp_also;   /* one more address the peer answers ARP for (arp_auto on also=IP) */
    uint32_t now;      /* virtual ms */
    uint32_t step;     /* tick granularity */
    uint32_t ref;      /* reference time for delta= */
    int64_t prev_delta;
    qframe *q;
    size_t nq, capq;
    qevent *evq;
    size_t nev, capev;
    var vars[NCT_MAXVARS];
    int nvars;
    hname names[48];
    int nnames;
    int dry;           /* --check: parse and validate only */
    int verbose;
    int discard_tx;
    unsigned ipid;
    /* results */
    int nfail, nskip;
    int stop_on_fail;
    int optional;
    int informational;   /* script outcome is INFO, never PASS/FAIL (observation, no RFC rule) */
    char info_held[96], info_broke[96];
    int info_failed;     /* an expectation of an informational script did not hold */
    char info_msg[NCT_ERRLEN];
    int ninfo_notes;
    char optional_reason[128];
    char failmsg[NCT_ERRLEN];  /* first failure */
    int failline;
    char skipmsg[320];
    char softskip[128]; /* checks not performed because an optional op is missing; result becomes SKIP if nothing failed */
    int script_error;
    int bad_out;       /* frames emitted by the stack with invalid checksums/headers */
    char bad_out_msg[160];
    uint64_t auto_arp;
    uint64_t dropped_q;
    uint64_t frames_out, frames_in;
    int noadvance;     /* inside 'either' */
    size_t mem_base;
    int have_mem_base;
    char lasterr[NCT_ERRLEN];
    int curline;
    const char *curfile;
    uint64_t sent_total;
    uint64_t chg;      /* bumped when a frame or event is queued */
    int64_t last_sent; /* result of the last tcp_send/udp_sendto */
} ctx;

/* build.c */
int nct_build(ctx *c, cmd *k, const char *proto, frame *f);
const char *nct_kv(cmd *k, const char *key, size_t *len);
int nct_has(cmd *k, const char *key);
void nct_seterr(ctx *c, const char *fmt, ...);
int nct_num(ctx *c, const char *s, uint64_t *out);        /* evaluates expressions */
int nct_kvnum(ctx *c, cmd *k, const char *key, uint64_t def, uint64_t *out); /* 0 ok, -1 error */
int nct_hex(const char *s, size_t n, uint8_t *out, size_t cap, size_t *outlen);
void nct_fix_checksums(uint8_t *f, size_t len);
uint64_t nct_rng(uint64_t *state);

/* run.c */
int nct_run_script(ctx *c, const char *path, int dry);
int nct_selftest(void);
void nct_ctx_init(ctx *c, const ns_ops *ops);
void nct_ctx_free(ctx *c);

#endif
