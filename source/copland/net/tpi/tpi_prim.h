/*
 * tpi_prim.h -- Transport Provider Interface primitives, structure layouts, states, errors and the Open Transport option numbers
 * used by the TPI mapping layer.
 *
 *  *** DRAFT ***  Where each number comes from (AGENTS.md rule 2).  Full table with the evidence per row:
 *  design note OT_TPI_CONTRACT (round 6, 2026-12-24); summary in README.md of this directory.
 *   VERIFIED (read in the project's d11e4_headers/OpenTransport.h, OpenTptModule.h or the Open Transport reference text, or
 *   read in D11E4's own code):
 *     * the PRIMITIVE NUMBERS below (Open Transport numbers its TPI primitives 101..112 for requests and 122..135 for acks and
 *       indications, NOT the SVR4 0..23): found as compare chains / dispatch tables in OTNativeClientLib (TNativeEndpoint::
 *       HandleMessageEvent, its error strings name the primitive), in OTKernelLib (TTPIModule::ProcessUpperMessage / ProcessLowerMessage
 *       dispatch to named Do* methods; mi_tpi_* helpers) and in Apple's modules OTModl$tpi8022x / OTModl$ddp;
 *     * which message type carries which primitive where the code shows it (acks are built M_PCPROTO by mi_tpi_ack_alloc, indications
 *       and requests of the data path are M_PROTO);
 *     * the layouts of T_BIND_ACK, T_INFO_ACK, T_ERROR_ACK, T_OK_ACK, T_OPTMGMT_ACK, T_UNITDATA_IND, T_UDERROR_IND, T_DISCON_IND,
 *       T_BIND_REQ, T_CONN_REQ, T_DATA_REQ, T_DISCON_REQ (field order and sizes as written by / read by Apple's code);
 *     * the fields OT reads from T_INFO_ACK and the TLI -> OT error mapping (-3149 - TLI_error, TSYSERR: -3199 - UNIX_error);
 *     * XTI error numbers TBADADDR..TCANCELED, XTI states T_UNINIT..T_INREL (OT-facing naming only), option management flags
 *       T_NEGOTIATE/T_CHECK/T_DEFAULT/T_CURRENT and result flags, TOption layout (len, level, name, status, value), T_ALIGN (4),
 *       T_ALLOPT = 0, XTI_GENERIC 0xffff and the XTI_* / OPT_KEEPALIVE names, INET_IP 0 / INET_TCP 6 / INET_UDP 0x11, TCP_NODELAY,
 *       TCP_MAXSEG, IP_OPTIONS..IP_BROADCAST, UDP_CHECKSUM, UDP_RX_ICMP, AF_INET 2, InetAddress (16 bytes: type, port, host, 8 unused),
 *       the OT errno values (BSD numbering), TEndpointInfo/T_COTS_ORD/T_CLTS/T_INFINITE/T_INVALID, the mi_tpi_* helper names.
 *   STRONGLY SUPPORTED: T_ADDR_REQ/T_ADDR_ACK field order (only the field NAMES are in OTNativeClientLib's strings), T_RESOLVEADDR_REQ/ACK
 *     names (taken from TTPIModule::DoResolveAddr), layouts of T_CONN_RES, T_CONN_IND, T_CONN_CON, T_UNITDATA_REQ, T_OPTMGMT_REQ,
 *     T_ORDREL_REQ/IND, T_DATA_IND, T_EXDATA_* (same field order as SVR4, sizes consistent with the code that builds them), the
 *     TS_* numbers 1, 2, 4, 6, 7, 8, 10, 11, 12 (all seen as state values in OTNativeClientLib / TTPIModule).
 *   HYPOTHESIS: the TS_* numbers 3, 5, 9, 13..17 (never seen), M_ERROR/M_FLUSH numbers and FLUSH bits (only M_PROTO 1 and M_PCPROTO 0x83
 *     are seen in Apple's code), the exact content of every field value (error_type, reasons), OT-private numbers 113..121, 136..141, 160.
 *  All int32 fields are in native byte order (both ends of a STREAMS queue are on one machine).  The ADDRESS bytes inside the control
 *  part (InetAddress) are big-endian (network order) as on the PowerPC target, so they are the same bytes on a little-endian host.
 */
#ifndef TPI_PRIM_H
#define TPI_PRIM_H

#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef int32_t tpi_scalar_t;   /* t_scalar_t */

/* ---- primitive numbers: Open Transport's own (VERIFIED, see the header comment; NOT the SVR4 0..23) ---- */
/* private primitives of OpenTptModule.h (VERIFIED header lines 260..262) */
#define T_TIMER_REQ        80
#define T_MIB_REQ          81
#define T_MIB_ACK          82
#define T_PRIVATE_REQ      90
/* requests, user -> provider (down the stream) */
#define T_BIND_REQ        101
#define T_CONN_REQ        102
#define T_CONN_RES        103
#define T_DATA_REQ        104
#define T_DISCON_REQ      105
#define T_EXDATA_REQ      106
#define T_INFO_REQ        107
#define T_OPTMGMT_REQ     108
#define T_ORDREL_REQ      109
#define T_UNBIND_REQ      110
#define T_UNITDATA_REQ    111
#define T_ADDR_REQ        112
#define T_RESOLVEADDR_REQ 142       /* name STRONGLY SUPPORTED (TTPIModule::DoResolveAddr) */
/* acknowledgements and indications, provider -> user (up the stream) */
#define T_BIND_ACK        122
#define T_CONN_CON        123
#define T_CONN_IND        124
#define T_DATA_IND        125
#define T_DISCON_IND      126
#define T_ERROR_ACK       127
#define T_EXDATA_IND      128
#define T_INFO_ACK        129
#define T_OK_ACK          130
#define T_OPTMGMT_ACK     131
#define T_ORDREL_IND      132
#define T_UNITDATA_IND    133
#define T_UDERROR_IND     134
#define T_ADDR_ACK        135
#define T_RESOLVEADDR_ACK 143       /* name STRONGLY SUPPORTED */
/* first and last number of the requests the library answers by itself (T_RESOLVEADDR_REQ is answered T_ERROR_ACK(TNOTSUPPORT)) */
#define T_FIRST_REQ       T_BIND_REQ
#define T_LAST_REQ        T_ADDR_REQ

/* ---- TPI states (TS_*; 1,2,4,6,7,8,10,11,12 seen in D11E4 code, the others HYPOTHESIS; T_INFO_ACK.CURRENT_state carries these) ---- */
#define TS_UNBND        1
#define TS_WACK_BREQ    2
#define TS_WACK_UREQ    3
#define TS_IDLE         4
#define TS_WACK_OPTREQ  5
#define TS_WACK_CREQ    6
#define TS_WCON_CREQ    7      /* = OT T_OUTCON */
#define TS_WRES_CIND    8      /* = OT T_INCON */
#define TS_WACK_CRES    9
#define TS_DATA_XFER    10     /* = OT T_DATAXFER */
#define TS_WIND_ORDREL  11     /* = OT T_OUTREL */
#define TS_WREQ_ORDREL  12     /* = OT T_INREL */
#define TS_WACK_DREQ6   13
#define TS_WACK_DREQ7   14
#define TS_WACK_DREQ9   15
#define TS_WACK_DREQ10  16
#define TS_WACK_DREQ11  17
#define TS_NOSTATES     18

/* ---- XTI/TLI error numbers (VERIFIED, OpenTransport.h) ---- */
#define TPI_TBADADDR     1
#define TPI_TBADOPT      2
#define TPI_TACCES       3
#define TPI_TBADF        4
#define TPI_TNOADDR      5
#define TPI_TOUTSTATE    6
#define TPI_TBADSEQ      7
#define TPI_TSYSERR      8
#define TPI_TLOOK        9
#define TPI_TBADDATA     10
#define TPI_TBUFOVFLW    11
#define TPI_TFLOW        12
#define TPI_TNODATA      13
#define TPI_TNOTSUPPORT  18
#define TPI_TBADFLAG     16
#define TPI_TBADQLEN     22
#define TPI_TADDRBUSY    23
#define TPI_TINDOUT      24
#define TPI_TPROVMISMATCH 25
#define TPI_TRESQLEN     26
#define TPI_TPROTO       29

/* ---- OT errno values (VERIFIED, OpenTransport.h; BSD numbering) ---- */
#define TPI_EBADF         9
#define TPI_EAGAIN        11
#define TPI_ENOMEM        12
#define TPI_EACCES        13
#define TPI_EINVAL        22
#define TPI_EMSGSIZE      40
#define TPI_EOPNOTSUPP    45
#define TPI_EADDRINUSE    48
#define TPI_ENETDOWN      50
#define TPI_ENETUNREACH   51
#define TPI_ECONNABORTED  53
#define TPI_ECONNRESET    54
#define TPI_ENOBUFS       55
#define TPI_ENOTCONN      57
#define TPI_ETIMEDOUT     60
#define TPI_ECONNREFUSED  61
#define TPI_EPROTO        70
#define TPI_ENOSYS_OT     79   /* OT has no ENOSYS: ELASTERRNO; used only for "NetStack said NOSYS" */

/* ---- the structures: PRIM_type first, then int32 fields in this order (VERIFIED or STRONGLY SUPPORTED per structure, see the header comment) ---- */
typedef struct { tpi_scalar_t PRIM_type; } tpi_addr_req;
typedef struct { tpi_scalar_t PRIM_type, LOCADDR_length, LOCADDR_offset, REMADDR_length, REMADDR_offset; } tpi_addr_ack;   /* field order STRONGLY SUPPORTED */
typedef struct { tpi_scalar_t PRIM_type, DEST_length, DEST_offset, OPT_length, OPT_offset; } tpi_conn_req;
typedef struct { tpi_scalar_t PRIM_type, ACCEPTOR_id, OPT_length, OPT_offset, SEQ_number; } tpi_conn_res;
typedef struct { tpi_scalar_t PRIM_type, SEQ_number; } tpi_discon_req;
typedef struct { tpi_scalar_t PRIM_type, MORE_flag; } tpi_data_req;
typedef struct { tpi_scalar_t PRIM_type, MORE_flag; } tpi_exdata_req;
typedef struct { tpi_scalar_t PRIM_type; } tpi_info_req;
typedef struct { tpi_scalar_t PRIM_type, ADDR_length, ADDR_offset, CONIND_number; } tpi_bind_req;
typedef struct { tpi_scalar_t PRIM_type; } tpi_unbind_req;
typedef struct { tpi_scalar_t PRIM_type, DEST_length, DEST_offset, OPT_length, OPT_offset; } tpi_unitdata_req;
typedef struct { tpi_scalar_t PRIM_type, OPT_length, OPT_offset, MGMT_flags; } tpi_optmgmt_req;
typedef struct { tpi_scalar_t PRIM_type; } tpi_ordrel_req;
typedef struct { tpi_scalar_t PRIM_type, SRC_length, SRC_offset, OPT_length, OPT_offset, SEQ_number; } tpi_conn_ind;
typedef struct { tpi_scalar_t PRIM_type, RES_length, RES_offset, OPT_length, OPT_offset; } tpi_conn_con;
typedef struct { tpi_scalar_t PRIM_type, DISCON_reason, SEQ_number; } tpi_discon_ind;
typedef struct { tpi_scalar_t PRIM_type, MORE_flag; } tpi_data_ind;
typedef struct { tpi_scalar_t PRIM_type, MORE_flag; } tpi_exdata_ind;
typedef struct { tpi_scalar_t PRIM_type, TSDU_size, ETSDU_size, CDATA_size, DDATA_size, ADDR_size, OPT_size, TIDU_size, SERV_type,
                 CURRENT_state, PROVIDER_flag; } tpi_info_ack;
typedef struct { tpi_scalar_t PRIM_type, ADDR_length, ADDR_offset, CONIND_number; } tpi_bind_ack;
typedef struct { tpi_scalar_t PRIM_type, ERROR_prim, TLI_error, UNIX_error; } tpi_error_ack;
typedef struct { tpi_scalar_t PRIM_type, CORRECT_prim; } tpi_ok_ack;
typedef struct { tpi_scalar_t PRIM_type, SRC_length, SRC_offset, OPT_length, OPT_offset; } tpi_unitdata_ind;
typedef struct { tpi_scalar_t PRIM_type, DEST_length, DEST_offset, OPT_length, OPT_offset, ERROR_type; } tpi_uderror_ind;
typedef struct { tpi_scalar_t PRIM_type, OPT_length, OPT_offset, MGMT_flags; } tpi_optmgmt_ack;
typedef struct { tpi_scalar_t PRIM_type; } tpi_ordrel_ind;

#define TPI_STATIC_ASSERT(name, cond) typedef char tpi_static_assert_##name[(cond) ? 1 : -1]
TPI_STATIC_ASSERT(i32, sizeof(tpi_scalar_t) == 4);
TPI_STATIC_ASSERT(conn_req, sizeof(tpi_conn_req) == 20);
TPI_STATIC_ASSERT(conn_res, sizeof(tpi_conn_res) == 20);
TPI_STATIC_ASSERT(bind_req, sizeof(tpi_bind_req) == 16);
TPI_STATIC_ASSERT(info_ack, sizeof(tpi_info_ack) == 44);
TPI_STATIC_ASSERT(error_ack, sizeof(tpi_error_ack) == 16);
TPI_STATIC_ASSERT(conn_ind, sizeof(tpi_conn_ind) == 24);
TPI_STATIC_ASSERT(uderror, sizeof(tpi_uderror_ind) == 24);

/* ---- addresses: OT InetAddress, 16 bytes (VERIFIED layout; byte order of the fields: big endian, see above) ---- */
#define TPI_AF_INET        2
#define TPI_INETADDR_BYTES 16u

/* ---- option management (VERIFIED values, OpenTransport.h) ---- */
#define TPI_T_NEGOTIATE   0x004u
#define TPI_T_CHECK       0x008u
#define TPI_T_DEFAULT     0x010u
#define TPI_T_CURRENT     0x080u
#define TPI_T_SUCCESS     0x020u
#define TPI_T_FAILURE     0x040u
#define TPI_T_PARTSUCCESS 0x100u
#define TPI_T_READONLY    0x200u
#define TPI_T_NOTSUPPORT  0x400u
#define TPI_T_YES         1u
#define TPI_T_NO          0u
#define TPI_T_UNSPEC      0xFFFFFFFDu        /* (~0 - 2) */
#define TPI_T_ALLOPT      0u
#define TPI_OPT_HDR       16u                /* sizeof(TOption) without the value: len, level, name, status */
#define TPI_T_ALIGN(n)    (((uint32_t)(n) + 3u) & ~3u)

#define TPI_INET_IP       0x00u
#define TPI_INET_TCP      0x06u
#define TPI_INET_UDP      0x11u
#define TPI_XTI_GENERIC   0xFFFFu

#define TPI_XTI_DEBUG     0x0001u
#define TPI_XTI_LINGER    0x0080u
#define TPI_XTI_SNDBUF    0x1001u
#define TPI_XTI_RCVBUF    0x1002u
#define TPI_XTI_SNDLOWAT  0x1003u
#define TPI_XTI_RCVLOWAT  0x1004u
#define TPI_OPT_CHECKSUM  0x0600u
#define TPI_OPT_KEEPALIVE 0x0008u

#define TPI_IP_OPTIONS    0x01u
#define TPI_IP_TOS        0x02u
#define TPI_IP_TTL        0x03u
#define TPI_IP_REUSEADDR  0x04u
#define TPI_IP_DONTROUTE  0x10u
#define TPI_IP_BROADCAST  0x20u
#define TPI_TCP_NODELAY   0x01u
#define TPI_TCP_MAXSEG    0x02u
#define TPI_TCP_KEEPALIVE TPI_OPT_KEEPALIVE
#define TPI_UDP_CHECKSUM  TPI_OPT_CHECKSUM
#define TPI_UDP_RX_ICMP   0x02u

/* T_INFO_ACK values (VERIFIED names/values in OpenTransport.h) */
#define TPI_T_COTS_ORD    2
#define TPI_T_CLTS        3
#define TPI_T_INFINITE    (-1)
#define TPI_T_INVALID     (-2)

#ifdef __cplusplus
}
#endif
#endif /* TPI_PRIM_H */
