/* ---------------------------------------------------------------------------------------------------
 * nettest_module.c - OTModl$nettest, the "do-nothing test" Open Transport STREAMS module. Freestanding C99.
 * v2 (round 5): a minimal VALID STREAMS driver; v1 (rounds 1-4) returned NULL from GetOTInstallInfo, which
 * made the kernel's loader answer -3205 (kENXIOErr) for OTStreamOpen("nettest").
 *
 * Contract: design note MODULE_CONTRACT (read from OTKernelLib's loader and from Apple's own
 * OTModl$log / OTModl$sc, which are drivers opened by name exactly like this one).
 *   GetOTInstallInfo()  -> &gInfo = install_info { streamtab*, flags = kOTModIsDriver (1), sqlvl = SQLVL_MODULE (3),
 *                          buddy = NULL, ref_load = 0, ref_count = 0 }  (the kernel writes ref_load and bumps ref_count,
 *                          so gInfo is writable data and ref_count MUST start at 0)
 *   streamtab           -> read side { put = rput, srv = NULL, open, close, minfo }, write side { put = wput, srv = NULL, minfo }
 *   open/close          -> Mentat mi_open_comm / mi_close_comm (OTKernelLib exports), same as Apple's log driver
 *   wput                -> logs every message ("NETTEST: mod wput ..." type, length, first 16 bytes per block) and
 *                          M_DATA: echoed back up the read side with qreply (loopback)
 *                          M_PROTO/M_PCPROTO (TPI, round 6: Open Transport's OWN numbers, see OT_TPI_CONTRACT.md; every primitive is logged
 *                          with its NAME and number, an unknown number as "UNKNOWN primitive N"): T_DATA_REQ(104) / T_EXDATA_REQ(106) /
 *                          T_UNITDATA_REQ(111) become T_DATA_IND(125) / T_EXDATA_IND(128) / T_UNITDATA_IND(133) and are echoed;
 *                          T_INFO_REQ(107) -> T_INFO_ACK(129) (connectionless provider T_CLTS, state TS_UNBND/TS_IDLE);
 *                          T_BIND_REQ(101) -> T_BIND_ACK(122) echoing the requested address; T_UNBIND_REQ(110) -> T_OK_ACK(130);
 *                          T_OPTMGMT_REQ(108) -> T_OPTMGMT_ACK(131) echoing the options; anything else -> T_ERROR_ACK(127) carrying
 *                          the number received and TNOTSUPPORT (18)
 *                          M_IOCTL: answered with M_IOCNAK (ioc_error = EINVAL, ioc_count = 0), the command is logged
 *                          M_FLUSH: standard (flush write queue on FLUSHW; reflect upstream when FLUSHR is set)
 *                          everything else: logged and freed
 * rsrv/wsrv are NULL (nothing is ever queued: every procedure answers at once); Apple's log driver has no service procedures either.
 *
 * Both export names are kept (the kernel asks for GetOTInstallInfo first and only then for GetOT<name>InstallInfo; VERIFIED in
 * OTKernelLib 0xef4): GetOTInstallInfo, GetOTnettestInstallInfo, plus the optional InitStreamModule / TerminateStreamModule.
 * ------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

#pragma GCC optimize("no-jump-tables", "no-tree-loop-distribute-patterns")   /* no R_PPC_REL32 jump tables (elf2pef) and no memcpy calls made out of copy loops (no libc) */

extern void dprintf(unsigned int unused, const char *format, ...);   /* Debugger, as OTFamilyServerDbg */

#ifdef NT_PLAIN
#define NT_PREFIX "NETTEST: (plain-name copy) "   /* the copy whose fragment is named exactly "nettest" */
#else
#define NT_PREFIX "NETTEST: "                      /* the copy whose fragment is named "OTModl$nettest" */
#endif

/* ---- STREAMS types (layouts read from OTKernelLib and Apple's OTModl$log: b_rptr 12, b_wptr 16, b_datap 20, db_type 13) ---- */
struct datab {
    void *db_frtnp;
    uint8_t *db_base;
    uint8_t *db_lim;
    uint8_t db_ref;
    uint8_t db_type;
};
typedef struct msgb {
    struct msgb *b_next, *b_prev, *b_cont;
    uint8_t *b_rptr, *b_wptr;
    struct datab *b_datap;
} mblk_t;
typedef struct queue queue_t;       /* opaque: we never look inside */

typedef struct module_info {
    uint16_t mi_idnum;
    const char *mi_idname;
    int32_t mi_minpsz, mi_maxpsz;
    uint32_t mi_hiwat, mi_lowat;
} module_info_t;

typedef struct qinit {
    int (*qi_putp)(queue_t *, mblk_t *);
    int (*qi_srvp)(queue_t *);
    int (*qi_qopen)(queue_t *, uint32_t *, int, int, void *);
    int (*qi_qclose)(queue_t *, int, void *);
    void *qi_qadmin;
    module_info_t *qi_minfo;
    void *qi_mstat;
} qinit_t;

typedef struct streamtab {
    qinit_t *st_rdinit, *st_wrinit, *st_muxrinit, *st_muxwinit;
} streamtab_t;

typedef struct install_info {
    streamtab_t *install_str;
    uint32_t install_flags;
    uint32_t install_sqlvl;
    char *install_buddy;
    long ref_load;
    uint32_t ref_count;
} install_info_t;

enum {
    M_DATA = 0x00, M_PROTO = 0x01, M_IOCTL = 0x0e, M_PCPROTO = 0x83, M_IOCACK = 0x81, M_IOCNAK = 0x82, M_FLUSH = 0x86,
    FLUSHR = 1, FLUSHW = 2, FLUSHALL = 1,
    kOTModIsDriver = 1, SQLVL_MODULE = 3,
    /* Open Transport's TPI numbers: VERIFIED in D11E4 code (OT_TPI_CONTRACT.md); NOT the SVR4 0..23 of rounds 1-5 */
    T_BIND_REQ = 101, T_CONN_REQ = 102, T_CONN_RES = 103, T_DATA_REQ = 104, T_DISCON_REQ = 105, T_EXDATA_REQ = 106, T_INFO_REQ = 107,
    T_OPTMGMT_REQ = 108, T_ORDREL_REQ = 109, T_UNBIND_REQ = 110, T_UNITDATA_REQ = 111, T_ADDR_REQ = 112,
    T_BIND_ACK = 122, T_CONN_CON = 123, T_CONN_IND = 124, T_DATA_IND = 125, T_DISCON_IND = 126, T_ERROR_ACK = 127, T_EXDATA_IND = 128,
    T_INFO_ACK = 129, T_OK_ACK = 130, T_OPTMGMT_ACK = 131, T_ORDREL_IND = 132, T_UNITDATA_IND = 133, T_UDERROR_IND = 134, T_ADDR_ACK = 135,
    T_RESOLVEADDR_REQ = 142, T_RESOLVEADDR_ACK = 143,
    TS_UNBND = 1, TS_IDLE = 4,                       /* VERIFIED state values (TTPIModule constructor: 1; after bind: 4) */
    T_CLTS = 3, T_INVALID_SIZE = -2, T_SUCCESS_FLAG = 0x20,
    TNOTSUPPORT = 18, TOUTSTATE = 6, TBADADDR = 1, kEINVAL = 22, BPRI_HI = 3
};

/* the primitive's name for the log; NULL = not one of Open Transport's known numbers (a table, not a switch: a switch makes a jump table,
 * and elf2pef does not support the relative relocation of a jump table in .rodata) */
typedef struct { uint32_t number; const char *name; } PrimName;
static const PrimName gPrimNames[] = {
    { T_BIND_REQ, "T_BIND_REQ" },
    { T_CONN_REQ, "T_CONN_REQ" },
    { T_CONN_RES, "T_CONN_RES" },
    { T_DATA_REQ, "T_DATA_REQ" },
    { T_DISCON_REQ, "T_DISCON_REQ" },
    { T_EXDATA_REQ, "T_EXDATA_REQ" },
    { T_INFO_REQ, "T_INFO_REQ" },
    { T_OPTMGMT_REQ, "T_OPTMGMT_REQ" },
    { T_ORDREL_REQ, "T_ORDREL_REQ" },
    { T_UNBIND_REQ, "T_UNBIND_REQ" },
    { T_UNITDATA_REQ, "T_UNITDATA_REQ" },
    { T_ADDR_REQ, "T_ADDR_REQ" },
    { T_RESOLVEADDR_REQ, "T_RESOLVEADDR_REQ" },
    { T_BIND_ACK, "T_BIND_ACK" },
    { T_CONN_CON, "T_CONN_CON" },
    { T_CONN_IND, "T_CONN_IND" },
    { T_DATA_IND, "T_DATA_IND" },
    { T_DISCON_IND, "T_DISCON_IND" },
    { T_ERROR_ACK, "T_ERROR_ACK" },
    { T_EXDATA_IND, "T_EXDATA_IND" },
    { T_INFO_ACK, "T_INFO_ACK" },
    { T_OK_ACK, "T_OK_ACK" },
    { T_OPTMGMT_ACK, "T_OPTMGMT_ACK" },
    { T_ORDREL_IND, "T_ORDREL_IND" },
    { T_UNITDATA_IND, "T_UNITDATA_IND" },
    { T_UDERROR_IND, "T_UDERROR_IND" },
    { T_ADDR_ACK, "T_ADDR_ACK" },
    { T_RESOLVEADDR_ACK, "T_RESOLVEADDR_ACK" }
};

static const char *prim_name(uint32_t p)
{
    unsigned i;
    for (i = 0; i < sizeof gPrimNames / sizeof gPrimNames[0]; i++)
        if (gPrimNames[i].number == p)
            return gPrimNames[i].name;
    return NULL;
}

/* ---- imports: OTKernelLib exports (VERIFIED, pef_dump of the golden's OTKernelLib) ------------------- */
extern int mi_open_comm(char **mi_opp_orig, size_t size, queue_t *q, uint32_t *devp, int flag, int sflag, void *credp);
extern int mi_close_comm(char **mi_opp_orig, queue_t *q);
extern int putnext(queue_t *q, mblk_t *mp);
extern int qreply(queue_t *q, mblk_t *mp);
extern mblk_t *allocb(size_t size, unsigned int pri);
extern void freemsg(mblk_t *mp);
extern int flushq(queue_t *q, int flag);

/* ---- state (one copy per loaded fragment; &gCount identifies this copy) ------------------------------ */
static long gCount;                 /* call counter, for the "n=" field */
static char *gHead;                 /* Mentat per-open list head for mi_open_comm / mi_close_comm */
static long gNOpen, gNWput, gNRput, gNClose;
static int32_t gState = TS_UNBND;     /* TPI state reported in T_INFO_ACK (one open stream is expected; HYPOTHESIS for several) */

/* ---- tiny formatter (no '%': the text is passed to dprintf as the format) ---------------------------- */
typedef struct { char b[300]; int n; } Line;

static void l_str(Line *l, const char *s)
{
    while (*s && l->n < (int)sizeof l->b - 1)
        l->b[l->n++] = *s++;
}

static void l_hex(Line *l, uint32_t v)
{
    int i;
    l_str(l, "0x");
    for (i = 28; i >= 0 && l->n < (int)sizeof l->b - 1; i -= 4)
        l->b[l->n++] = "0123456789abcdef"[(v >> i) & 15u];
}

static void l_dec(Line *l, long v)
{
    char d[12];
    int n = 0;
    unsigned long u;
    if (v < 0) {
        l_str(l, "-");
        u = 0ul - (unsigned long)v;
    } else {
        u = (unsigned long)v;
    }
    do {
        d[n++] = (char)('0' + u % 10ul);
        u /= 10ul;
    } while (u && n < 11);
    while (n && l->n < (int)sizeof l->b - 1)
        l->b[l->n++] = d[--n];
}

static void l_bytes(Line *l, const uint8_t *p, long len, long max)
{
    long i;
    for (i = 0; i < len && i < max && l->n < (int)sizeof l->b - 3; i++) {
        l->b[l->n++] = "0123456789abcdef"[p[i] >> 4];
        l->b[l->n++] = "0123456789abcdef"[p[i] & 15u];
    }
}

static void l_begin(Line *l, const char *what)
{
    l->n = 0;
    l_str(l, NT_PREFIX);
    l_str(l, what);
}

static void l_emit(Line *l)
{
    l->b[l->n] = '\0';
    dprintf(0, l->b);
}

static void say(const char *what, uint32_t ra)
{
    Line l;
    l_begin(&l, what);
    l_str(&l, " called n=");
    l_dec(&l, ++gCount);
    l_str(&l, " copy=");
    l_hex(&l, (uint32_t)(uintptr_t)&gCount);
    l_str(&l, " ra=");
    l_hex(&l, ra);
    l_emit(&l);
}

/* every block of a message: type, length of the block, first 16 bytes */
static void log_msg(const char *who, long n, queue_t *q, mblk_t *mp)
{
    Line l;
    mblk_t *b;
    int i = 0;
    long tot = 0;

    for (b = mp; b != NULL; b = b->b_cont)
        tot += b->b_wptr - b->b_rptr;
    l_begin(&l, "mod ");
    l_str(&l, who);
    l_str(&l, " n=");
    l_dec(&l, n);
    l_str(&l, " q=");
    l_hex(&l, (uint32_t)(uintptr_t)q);
    l_str(&l, " mp=");
    l_hex(&l, (uint32_t)(uintptr_t)mp);
    l_str(&l, " total=");
    l_dec(&l, tot);
    l_emit(&l);
    for (b = mp; b != NULL && i < 4; b = b->b_cont, i++) {
        long len = b->b_wptr - b->b_rptr;
        l_begin(&l, "mod ");
        l_str(&l, who);
        l_str(&l, " n=");
        l_dec(&l, n);
        l_str(&l, " blk");
        l_dec(&l, i);
        l_str(&l, " type=");
        l_hex(&l, b->b_datap->db_type);
        l_str(&l, " len=");
        l_dec(&l, len);
        l_str(&l, " first16=");
        l_bytes(&l, b->b_rptr, len, 16);
        l_emit(&l);
    }
}

static void log_note(const char *who, long n, const char *text, long v)
{
    Line l;
    l_begin(&l, "mod ");
    l_str(&l, who);
    l_str(&l, " n=");
    l_dec(&l, n);
    l_str(&l, " ");
    l_str(&l, text);
    l_dec(&l, v);
    l_emit(&l);
}

static uint32_t rd32(const uint8_t *p)
{
    return ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | (uint32_t)p[3];
}

static void wr32(uint8_t *p, uint32_t v)
{
    p[0] = (uint8_t)(v >> 24); p[1] = (uint8_t)(v >> 16); p[2] = (uint8_t)(v >> 8); p[3] = (uint8_t)v;
}

/* answer with a fresh TPI message made of 'n' 32-bit words (M_PCPROTO), freeing the request */
static void reply_words(queue_t *q, mblk_t *mp, const int32_t *w, int n)
{
    mblk_t *nm = allocb((size_t)n * 4u, BPRI_HI);
    int i;

    freemsg(mp);
    if (nm == NULL)
        return;
    nm->b_datap->db_type = M_PCPROTO;
    for (i = 0; i < n; i++)
        ((int32_t *)(void *)nm->b_wptr)[i] = w[i];
    nm->b_wptr += (size_t)n * 4u;
    qreply(q, nm);
}

/* ---- the STREAMS procedures ------------------------------------------------------------------------ */
static int nt_open(queue_t *q, uint32_t *devp, int oflag, int sflag, void *credp)
{
    Line l;
    int r;
    long n = ++gNOpen;

    l_begin(&l, "mod open n=");
    l_dec(&l, n);
    l_str(&l, " q=");
    l_hex(&l, (uint32_t)(uintptr_t)q);
    l_str(&l, " devp=");
    l_hex(&l, (uint32_t)(uintptr_t)devp);
    l_str(&l, " dev=");
    l_hex(&l, devp != NULL ? *devp : 0u);
    l_str(&l, " oflag=");
    l_hex(&l, (uint32_t)oflag);
    l_str(&l, " sflag=");
    l_dec(&l, sflag);
    l_str(&l, " cred=");
    l_hex(&l, (uint32_t)(uintptr_t)credp);
    l_emit(&l);
    r = mi_open_comm(&gHead, 8u, q, devp, oflag, sflag, credp);
    l_begin(&l, "mod open n=");
    l_dec(&l, n);
    l_str(&l, " mi_open_comm result=");
    l_dec(&l, r);
    l_str(&l, " dev=");
    l_hex(&l, devp != NULL ? *devp : 0u);
    l_emit(&l);
    return r;
}

static int nt_close(queue_t *q, int flag, void *credp)
{
    Line l;
    int r = mi_close_comm(&gHead, q);

    l_begin(&l, "mod close n=");
    l_dec(&l, ++gNClose);
    l_str(&l, " q=");
    l_hex(&l, (uint32_t)(uintptr_t)q);
    l_str(&l, " flag=");
    l_hex(&l, (uint32_t)flag);
    l_str(&l, " cred=");
    l_hex(&l, (uint32_t)(uintptr_t)credp);
    l_str(&l, " mi_close_comm result=");
    l_dec(&l, r);
    l_emit(&l);
    return r;
}

/* read side put: nothing comes from below a driver; pass whatever arrives upstream */
static int nt_rput(queue_t *q, mblk_t *mp)
{
    long n = ++gNRput;
    log_msg("rput", n, q, mp);
    putnext(q, mp);
    return 0;
}

static int nt_wput(queue_t *q, mblk_t *mp)
{
    long n = ++gNWput;
    unsigned type = mp->b_datap->db_type;
    long len = mp->b_wptr - mp->b_rptr;

    log_msg("wput", n, q, mp);
    switch (type) {
    case M_DATA:
        log_note("wput", n, "M_DATA echoed with qreply, first block len=", len);
        qreply(q, mp);
        break;
    case M_PROTO:
    case M_PCPROTO: {
        uint32_t prim = len >= 4 ? rd32(mp->b_rptr) : 0xffffffffu;
        const char *nm = prim_name(prim);
        Line l;

        /* every primitive: name + number, then the whole control block (up to 64 bytes) so the next run shows every field OT wrote */
        l_begin(&l, "mod wput n=");
        l_dec(&l, n);
        l_str(&l, nm != NULL ? " TPI " : " UNKNOWN primitive ");
        if (nm != NULL) {
            l_str(&l, nm);
            l_str(&l, " number=");
        }
        l_dec(&l, (long)prim);
        l_str(&l, type == M_PCPROTO ? " (M_PCPROTO) ctl=" : " (M_PROTO) ctl=");
        l_bytes(&l, mp->b_rptr, len, 64);
        l_emit(&l);
        if (prim == T_DATA_REQ || prim == T_EXDATA_REQ || prim == T_UNITDATA_REQ) {
            /* same layouts: {prim, MORE_flag} / {prim, DEST|SRC_length, _offset, OPT_length, OPT_offset}; only the number changes */
            uint32_t ind = prim == T_DATA_REQ ? T_DATA_IND : (prim == T_EXDATA_REQ ? T_EXDATA_IND : T_UNITDATA_IND);
            uint8_t *p = mp->b_rptr;
            p[0] = (uint8_t)(ind >> 24); p[1] = (uint8_t)(ind >> 16); p[2] = (uint8_t)(ind >> 8); p[3] = (uint8_t)ind;
            log_note("wput", n, "request turned into indication, primitive=", (long)ind);
            qreply(q, mp);
        } else if (prim == T_INFO_REQ) {
            /* the 11 words OT reads (OTNativeClientLib 0x107d4 / 0x10d4c): TSDU ETSDU CDATA DDATA ADDR OPT TIDU SERV_type, PROVIDER_flag;
             * CURRENT_state is not read by OT.  Values: a connectionless provider like Apple's tpi8022x (ETSDU/CDATA/DDATA invalid = -2,
             * OPT_size 0, T_CLTS); TSDU = TIDU = 1024 (HYPOTHESIS, any sensible size); ADDR_size 16 (HYPOTHESIS); no T_XPG4_1 => no T_ADDR_REQ */
            int32_t ack[11];
            ack[0] = T_INFO_ACK; ack[1] = 1024; ack[2] = T_INVALID_SIZE; ack[3] = T_INVALID_SIZE; ack[4] = T_INVALID_SIZE;
            ack[5] = 16; ack[6] = 0; ack[7] = 1024; ack[8] = T_CLTS; ack[9] = gState; ack[10] = 0;
            log_note("wput", n, "T_INFO_REQ answered with T_INFO_ACK(129), words=", 11);
            reply_words(q, mp, ack, 11);
        } else if (prim == T_BIND_REQ && len >= 16) {
            /* {101, ADDR_length, ADDR_offset, CONIND_number} -> {122, ADDR_length, ADDR_offset = 16, CONIND_number} + the address (OT reads these
             * three fields: OTNativeClientLib 0xc078, offset must be 0 or >= 16) */
            const uint8_t *r = mp->b_rptr;
            uint32_t alen = rd32(r + 4), aoff = rd32(r + 8), conind = rd32(r + 12);
            uint32_t k;
            mblk_t *nm2;
            if (alen > 64u || (alen != 0u && (aoff < 16u || aoff + alen > (uint32_t)len))) {
                int32_t err[4];
                err[0] = T_ERROR_ACK; err[1] = (int32_t)prim; err[2] = TBADADDR; err[3] = 0;
                log_note("wput", n, "T_BIND_REQ with a bad address: T_ERROR_ACK(TBADADDR), ADDR_length=", (long)alen);
                reply_words(q, mp, err, 4);
            } else {
                nm2 = allocb(16u + alen, BPRI_HI);
                if (nm2 != NULL) {
                    uint8_t *w = nm2->b_wptr;
                    nm2->b_datap->db_type = M_PCPROTO;
                    wr32(w, T_BIND_ACK); wr32(w + 4, alen); wr32(w + 8, alen != 0u ? 16u : 0u); wr32(w + 12, conind);
                    for (k = 0; k < alen; k++)
                        w[16u + k] = r[aoff + k];
                    nm2->b_wptr += 16u + alen;
                    gState = TS_IDLE;
                    log_note("wput", n, "T_BIND_REQ answered with T_BIND_ACK(122), ADDR_length=", (long)alen);
                    freemsg(mp);
                    qreply(q, nm2);
                } else {
                    freemsg(mp);
                }
            }
        } else if (prim == T_UNBIND_REQ) {
            int32_t ok[2];
            ok[0] = T_OK_ACK; ok[1] = (int32_t)prim;
            gState = TS_UNBND;
            log_note("wput", n, "T_UNBIND_REQ answered with T_OK_ACK(130)", 0);
            reply_words(q, mp, ok, 2);
        } else if (prim == T_OPTMGMT_REQ && len >= 16) {
            /* {108, OPT_length, OPT_offset, MGMT_flags} -> {131, OPT_length, OPT_offset = 16, MGMT_flags = T_SUCCESS (0x20)} + the options unchanged
             * (HYPOTHESIS: Apple's tpi8022x builds exactly this shape, OTModl_tpi8022x 0x11a8; whether OT accepts unchanged statuses is UNKNOWN) */
            const uint8_t *r = mp->b_rptr;
            uint32_t olen = rd32(r + 4), ooff = rd32(r + 8);
            uint32_t k;
            mblk_t *nm2;
            if (olen > 256u || (olen != 0u && (ooff < 16u || ooff + olen > (uint32_t)len)))
                olen = 0u;
            nm2 = allocb(16u + olen, BPRI_HI);
            if (nm2 != NULL) {
                uint8_t *w = nm2->b_wptr;
                nm2->b_datap->db_type = M_PCPROTO;
                wr32(w, T_OPTMGMT_ACK); wr32(w + 4, olen); wr32(w + 8, olen != 0u ? 16u : 0u); wr32(w + 12, T_SUCCESS_FLAG);
                for (k = 0; k < olen; k++)
                    w[16u + k] = r[ooff + k];
                nm2->b_wptr += 16u + olen;
                log_note("wput", n, "T_OPTMGMT_REQ answered with T_OPTMGMT_ACK(131), OPT_length=", (long)olen);
                freemsg(mp);
                qreply(q, nm2);
            } else {
                freemsg(mp);
            }
        } else {
            int32_t err[4];
            err[0] = T_ERROR_ACK; err[1] = (int32_t)prim; err[2] = TNOTSUPPORT; err[3] = 0;
            log_note("wput", n, nm != NULL ? "known but unsupported primitive answered with T_ERROR_ACK(127, TNOTSUPPORT), prim="
                                           : "UNKNOWN primitive answered with T_ERROR_ACK(127, TNOTSUPPORT), prim=", (long)prim);
            reply_words(q, mp, err, 4);
        }
        break;
    }
    case M_IOCTL: {
        uint8_t *p = mp->b_rptr;
        if (len >= 20) {
            log_note("wput", n, "M_IOCTL ioc_cmd=", (long)rd32(p));
            log_note("wput", n, "M_IOCTL ioc_count=", (long)rd32(p + 12));
            *(uint32_t *)(void *)(p + 12) = 0u;             /* ioc_count */
            *(uint32_t *)(void *)(p + 16) = kEINVAL;        /* ioc_error */
        }
        mp->b_datap->db_type = M_IOCNAK;
        log_note("wput", n, "M_IOCTL answered with M_IOCNAK, ioc_error=", kEINVAL);
        qreply(q, mp);
        break;
    }
    case M_FLUSH: {
        uint8_t fl = len >= 1 ? mp->b_rptr[0] : 0;
        log_note("wput", n, "M_FLUSH flag byte=", (long)fl);
        if (fl & FLUSHW)
            flushq(q, FLUSHALL);
        if (fl & FLUSHR) {
            mp->b_rptr[0] = (uint8_t)(fl & ~FLUSHW);
            qreply(q, mp);
        } else {
            freemsg(mp);
        }
        break;
    }
    default:
        log_note("wput", n, "message type freed, type=", (long)type);
        freemsg(mp);
        break;
    }
    return 0;
}

/* ---- the tables (all static data; the kernel writes install_info.ref_load / ref_count, so it is writable) ---- */
static module_info_t gMinfo = { 0x6e74u, "nettest", 0, -1, 0x800u, 0x80u };
static qinit_t gRinit = { nt_rput, NULL, nt_open, nt_close, NULL, &gMinfo, NULL };
static qinit_t gWinit = { nt_wput, NULL, NULL, NULL, NULL, &gMinfo, NULL };
static streamtab_t gStreamtab = { &gRinit, &gWinit, NULL, NULL };
static install_info_t gInfo = { &gStreamtab, kOTModIsDriver, SQLVL_MODULE, NULL, 0, 0 };

static install_info_t *report(const char *name, uint32_t ra)
{
    Line l;

    say(name, ra);
    l_begin(&l, "install_info=");
    l_hex(&l, (uint32_t)(uintptr_t)&gInfo);
    l_str(&l, " streamtab=");
    l_hex(&l, (uint32_t)(uintptr_t)gInfo.install_str);
    l_str(&l, " flags=");
    l_hex(&l, gInfo.install_flags);
    l_str(&l, " sqlvl=");
    l_dec(&l, (long)gInfo.install_sqlvl);
    l_str(&l, " ref_load=");
    l_hex(&l, (uint32_t)gInfo.ref_load);
    l_str(&l, " ref_count=");
    l_dec(&l, (long)gInfo.ref_count);
    l_emit(&l);
    return &gInfo;
}

void *GetOTnettestInstallInfo(void);
void *GetOTnettestInstallInfo(void)
{
    return report("GetOTnettestInstallInfo", (uint32_t)(uintptr_t)__builtin_return_address(0));
}

void *GetOTInstallInfo(void);
void *GetOTInstallInfo(void)
{
    return report("GetOTInstallInfo", (uint32_t)(uintptr_t)__builtin_return_address(0));
}

/* optional entry points, looked up by the kernel as "InitStreamModule" / "TerminateStreamModule" */
int InitStreamModule(void *cookie);
int InitStreamModule(void *cookie)
{
    Line l;
    say("InitStreamModule", (uint32_t)(uintptr_t)__builtin_return_address(0));
    l_begin(&l, "InitStreamModule cookie=");
    l_hex(&l, (uint32_t)(uintptr_t)cookie);
    l_str(&l, " -> returning 1 (load)");
    l_emit(&l);
    return 1;
}

void TerminateStreamModule(void *cookie);
void TerminateStreamModule(void *cookie)
{
    Line l;
    say("TerminateStreamModule", (uint32_t)(uintptr_t)__builtin_return_address(0));
    l_begin(&l, "TerminateStreamModule cookie=");
    l_hex(&l, (uint32_t)(uintptr_t)cookie);
    l_emit(&l);
}
