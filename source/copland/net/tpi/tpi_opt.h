/*
 * tpi_opt.h -- option management of the TPI mapping layer (T_OPTMGMT_REQ / T_OPTMGMT_ACK, options in T_CONN_REQ etc.).
 *
 *  *** DRAFT ***  The option names, levels, value sizes, defaults and the per-state read-only rules are taken from the Open
 *  Transport reference text (TCP/IP Services Reference, "Options": VERIFIED as text) and OpenTransport.h (TOption, flags).
 *  What the text does NOT say is marked in tpi_opt.c (HYPOTHESIS): value width of IP_TTL/IP_TOS on the wire (1 or 4 bytes), the
 *  overall flag of a mixed result, what T_ALLOPT returns.
 */
#ifndef TPI_OPT_H
#define TPI_OPT_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct tpi_optvals {
    uint32_t nodelay;       /* TCP_NODELAY, T_NO = default */
    uint32_t reuseaddr;     /* IP_REUSEADDR, T_NO */
    uint32_t rcvbuf, sndbuf;/* XTI_RCVBUF / XTI_SNDBUF: what the stack really has */
    uint32_t ka_onoff;      /* TCP_KEEPALIVE kp_onoff, T_NO (off by default) */
    uint32_t ka_timeout;    /* kp_timeout in minutes: T_UNSPEC = default (the OT text: 120 minutes minimum) */
    uint32_t checksum;      /* UDP_CHECKSUM, T_YES */
    uint32_t ttl, tos;      /* IP_TTL (255), IP_TOS (0) */
} tpi_optvals;

#define TPI_OPT_MAX_OUT 448u   /* largest answer built (T_ALLOPT of every level) */

void tpi_opt_defaults(tpi_optvals *v, uint8_t kind);

/* Process one option buffer.
 *   v        current values (changed only for T_NEGOTIATE and only for options that succeed)
 *   kind     NS_KIND_TCP / NS_KIND_UDP
 *   state    TS_* of the endpoint (read-only rules depend on it)
 *   flags    exactly one of TPI_T_NEGOTIATE / T_CHECK / T_DEFAULT / T_CURRENT
 *   in,inlen the request's options (copied by the caller, so this function never reads message memory)
 *   out      answer buffer (>= TPI_OPT_MAX_OUT), *outlen = bytes written (each option padded to 4)
 *   *overall the MGMT_flags result of the whole request (T_SUCCESS / T_PARTSUCCESS / T_FAILURE / T_READONLY / T_NOTSUPPORT)
 * Returns 0, or -1 when the buffer is malformed (TBADOPT): nothing was changed then. */
int tpi_opt_process(tpi_optvals *v, uint8_t kind, uint8_t state, uint32_t flags,
                    const uint8_t *in, size_t inlen, uint8_t *out, size_t *outlen, uint32_t *overall);

/* the options of T_CONN_REQ / T_CONN_RES: negotiate them if every one is acceptable (returns 0), else change nothing (-1 = TBADOPT) */
int tpi_opt_apply_strict(tpi_optvals *v, uint8_t kind, uint8_t state, const uint8_t *in, size_t inlen);
/* per-datagram options of T_UNITDATA_REQ: check only, 0 = all acceptable, -1 = TBADOPT */
int tpi_opt_check_strict(const tpi_optvals *v, uint8_t kind, uint8_t state, const uint8_t *in, size_t inlen);

#ifdef __cplusplus
}
#endif
#endif /* TPI_OPT_H */
