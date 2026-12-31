/* netdlpic.c - "NetDlpiC" (round 12, probe step c; derived from netdlpi.c): one stream to the Ethernet port, DL_INFO_REQ, DL_BIND_REQ 0x0800 (every field of the
 * DL_BIND_ACK printed); a second stream to the same port bound to 0x0806 (or, if that is refused, the same stream rebound); one ARP request (who has 10.0.0.1,
 * from 10.0.0.50) sent with DL_UNITDATA_REQ, and the answer waited for. Every step prints "NETDLPIC: FAIL step ..." when it does not work. Closed network only. */
#include <stddef.h>
#include <stdint.h>

typedef int32_t OSStatus;
typedef struct {
    uint16_t what;
    uint32_t message;
    uint32_t when;
    int16_t v, h;
    uint16_t modifiers;
} EventRecord;

extern void dprintf(uint32_t unused, const char *format, ...);          /* Debugger */
extern uint8_t WaitNextEvent(uint16_t mask, void *event, uint32_t sleep, void *mouseRgn);   /* InterfaceLib */
extern uint32_t TickCount(void);
extern void InitGraf(void *thePortField);
extern void InitFonts(void);
extern void InitWindows(void);
extern void InitMenus(void);
extern void TEInit(void);
extern void InitDialogs(void *resumeProc);
extern void InitCursor(void);
extern void FlushEvents(uint16_t whichMask, uint16_t stopMask);
extern OSStatus InitOpenTransport(void);                                 /* OTClientLib */
extern void *OTOpenEndpoint(void *config, uint32_t oflag, void *info, OSStatus *err);
extern OSStatus OTCloseProvider(void *provider);
extern OSStatus OTGetEndpointInfo(void *ep, void *info);
extern int32_t OTGetEndpointState(void *ep);
extern OSStatus OTBind(void *ep, void *reqAddr, void *retAddr);
extern OSStatus OTUnbind(void *ep);
extern int32_t OTLook(void *ep);
extern OSStatus OTListen(void *ep, void *call);
extern OSStatus OTAccept(void *listener, void *worker, void *call);
extern OSStatus OTConnect(void *ep, void *sndCall, void *rcvCall);
extern OSStatus OTRcvConnect(void *ep, void *call);
extern int32_t OTSnd(void *ep, void *buf, uint32_t nbytes, uint32_t flags);
extern int32_t OTRcv(void *ep, void *buf, uint32_t nbytes, uint32_t *flags);
extern OSStatus OTSndOrderlyDisconnect(void *ep);
extern OSStatus OTRcvOrderlyDisconnect(void *ep);
extern OSStatus OTSndDisconnect(void *ep, void *call);
extern OSStatus OTRcvDisconnect(void *ep, void *call);
extern uint8_t OTIsSynchronous(void *ref);
extern uint8_t OTIsBlocking(void *ref);
extern void *OTCreateConfiguration(const char *path);                    /* OTClientUtilLib */
extern void OTDestroyConfiguration(void *config);
extern uint32_t OTGetIndexedPort(void *record, uint32_t index);          /* OTClientUtilLib: Boolean in the low byte */
extern uint32_t OTFindPort(void *record, const char *portName);
extern uint32_t OTFindPortByRef(void *record, uint32_t ref);

static uint32_t gQD[52];
static char gLine[200];
static uint32_t gLen;

static void put(const char *s)
{
    while (*s && gLen < sizeof gLine - 1)
        gLine[gLen++] = *s++;
}
static void put_signed(long v)
{
    char d[12];
    int n = 0;
    unsigned long u;
    if (v < 0) { put("-"); u = 0ul - (unsigned long)v; } else { u = (unsigned long)v; }
    do { d[n++] = (char)('0' + u % 10ul); u /= 10ul; } while (u && n < 11);
    while (n && gLen < sizeof gLine - 1)
        gLine[gLen++] = d[--n];
    gLine[gLen] = '\0';
}
static void put_hex(uint32_t v)
{
    int i;
    put("0x");
    for (i = 28; i >= 0; i -= 4) {
        char c[2];
        c[0] = "0123456789abcdef"[(v >> i) & 15u];
        c[1] = '\0';
        put(c);
    }
}
static void begin(const char *s) { gLen = 0; put("NETDLPIC: "); put(s); }
static void emit(void) { gLine[gLen] = '\0'; dprintf(0, gLine); }
static void say(const char *s) { begin(s); emit(); }


typedef struct { int32_t maxlen, len; uint8_t *buf; } StrBuf;
extern void *OTStreamOpen(const char *name, uint32_t flags, OSStatus *err);                     /* OTNativeClientLib */
extern OSStatus OTStreamClose(void *s);
extern void OTStreamSetNonBlocking(void *s);
extern int32_t OTStreamGetMessage(void *s, StrBuf *ctl, StrBuf *data, uint32_t *flags);
extern OSStatus OTStreamPutMessage(void *s, const StrBuf *ctl, const StrBuf *data, uint32_t flags);


static uint32_t w(const uint8_t *b, uint32_t i) { return ((uint32_t)b[4 * i] << 24) | ((uint32_t)b[4 * i + 1] << 16) | ((uint32_t)b[4 * i + 2] << 8) | b[4 * i + 3]; }
static void wr(uint8_t *b, uint32_t i, uint32_t v) { b[4 * i] = (uint8_t)(v >> 24); b[4 * i + 1] = (uint8_t)(v >> 16); b[4 * i + 2] = (uint8_t)(v >> 8); b[4 * i + 3] = (uint8_t)v; }
static void dumpf(const char *name, uint32_t v) { begin("FIELD "); put(name); put(" = "); put_signed((long)(int32_t)v); put(" ("); put_hex(v); put(")"); emit(); }
static void put_byte(uint32_t v) { char c[3]; c[0] = "0123456789abcdef"[(v >> 4) & 15u]; c[1] = "0123456789abcdef"[v & 15u]; c[2] = '\0'; put(c); }
static void dump_bytes(const char *label, const uint8_t *p, uint32_t n)
{
    uint32_t i = 0;
    while (i < n) {
        uint32_t k;
        begin(label); put(" @"); put_signed((long)i); put(":");
        for (k = 0; k < 32u && i < n; k++, i++) { put(" "); put_byte(p[i]); }
        emit();
    }
}
static void fail(const char *step, long v) { begin("FAIL step "); put(step); put(" result="); put_signed(v); emit(); }

static uint8_t gCtl[512], gDat[2048];
static uint8_t gMac[6];
static int gHaveMac;
static const char *gMacSrc = "none";

static int sput(void *s, const uint8_t *ctl, uint32_t clen, const uint8_t *dat, uint32_t dlen, uint32_t flags)
{
    StrBuf c, d;
    c.maxlen = (int32_t)clen; c.len = (int32_t)clen; c.buf = (uint8_t *)ctl;
    d.maxlen = (int32_t)dlen; d.len = (int32_t)dlen; d.buf = (uint8_t *)dat;
    return (int)OTStreamPutMessage(s, &c, dlen ? &d : 0, flags);
}
/* wait up to `ticks` for one message on s; returns 1 and fills gCtl/gDat (lengths in *cl, *dl); 0 none */
static int sget(void *s, uint32_t ticks, int32_t *cl, int32_t *dl)
{
    uint32_t t0 = TickCount(), flags, k;
    EventRecord ev;
    while (TickCount() - t0 < ticks) {
        StrBuf c, d;
        int32_t r;
        for (k = 0; k < sizeof gCtl; k++) gCtl[k] = 0;
        c.maxlen = (int32_t)sizeof gCtl; c.len = 0; c.buf = gCtl;
        d.maxlen = (int32_t)sizeof gDat; d.len = 0; d.buf = gDat;
        flags = 0;
        r = OTStreamGetMessage(s, &c, &d, &flags);
        if (r >= 0 || c.len > 0 || d.len > 0) { *cl = c.len; *dl = d.len; return 1; }
        if (r != -3162 && r != -3210) { begin("GET result="); put_signed(r); emit(); return 0; }
        (void)WaitNextEvent(0, &ev, 1, 0);
    }
    return 0;
}

static void *open_enet(const char *tag)
{
    OSStatus err = 0;
    void *s = OTStreamOpen("enet0", 0, &err);
    begin("OPEN enet0 ("); put(tag); put(") -> stream="); put_hex((uint32_t)(uintptr_t)s); put(" err="); put_signed(err); emit();
    if (s == 0 || err != 0) return 0;
    OTStreamSetNonBlocking(s);
    return s;
}

/* DL_INFO_REQ; prints the whole ack. returns 1 if answered */
static int do_info(void *s, const char *tag)
{
    uint8_t req[4];
    int32_t cl, dl;
    uint32_t k;
    wr(req, 0, 0);
    if (sput(s, req, 4, 0, 0, 1u) != 0) { fail("INFO put", -1); return 0; }
    if (!sget(s, 60u * 5u, &cl, &dl)) { begin("FAIL step INFO no answer ("); put(tag); put(")"); emit(); return 0; }
    begin("INFO ("); put(tag); put(") ctl_len="); put_signed(cl); put(" primitive="); put_signed((long)w(gCtl, 0)); emit();
    if (cl < 76 || w(gCtl, 0) != 3) { fail("INFO ack shape", cl); return 0; }
    { static const char *const nm[] = { "dl_primitive", "dl_max_sdu", "dl_min_sdu", "dl_addr_length", "dl_mac_type", "dl_reserved", "dl_current_state",
        "dl_sap_length", "dl_service_mode", "dl_qos_length", "dl_qos_offset", "dl_qos_range_length", "dl_qos_range_offset", "dl_provider_style",
        "dl_addr_offset", "dl_version", "dl_brdcst_addr_length", "dl_brdcst_addr_offset", "dl_growth" };
      for (k = 0; k < 19; k++) dumpf(nm[k], w(gCtl, k)); }
    if (w(gCtl, 3) == 6 && w(gCtl, 14) + 6 <= (uint32_t)cl && (gCtl[w(gCtl, 14)] | gCtl[w(gCtl, 14) + 1] | gCtl[w(gCtl, 14) + 2] | gCtl[w(gCtl, 14) + 3] | gCtl[w(gCtl, 14) + 4] | gCtl[w(gCtl, 14) + 5]) != 0) { for (k = 0; k < 6; k++) gMac[k] = gCtl[w(gCtl, 14) + k]; gHaveMac = 1; gMacSrc = "info-ack"; }
    else say("MAC: the INFO_ACK carries no usable address (all zero or none): it must come from the BIND_ACK or DL_PHYS_ADDR_ACK");
    return 1;
}

/* DL_BIND_REQ(sap), connectionless; prints every field + raw bytes. returns 1 on DL_BIND_ACK.
 * variant 0 = Apple's 20-byte dl_bind_req_t (ushort service_mode @12, ushort conn_mgmt @14, ulong xidtest @16): VERIFIED by drv_gc BindTheStream
 * variant 1 = the old 24-byte SVR4 layout with 32-bit fields: kept only as a diagnostic second reading (c1 showed the driver answers it with DL_UNSUPPORTED)
 * variant 2 = SAP 0xAA (SNAP class; drv_gc SubsBindTheStream 0x82f4 class 2 requires the stream bound to 0xAA) then DL_SUBS_BIND_REQ (27: sub_sap_offset 16, len 5, class 2, 5-byte SNAP at 16): STRONGLY SUPPORTED by SubsBindTheStream and adev802x 0x6af0-6b3c */
static int bind_try(void *s, uint32_t sap, const char *tag, int variant, int32_t *cl, int32_t *dl);
static int do_bind(void *s, uint32_t sap, const char *tag)
{
    int v;
    for (v = 0; v < 3; v++) {
        int32_t cl, dl;
        int r = bind_try(s, sap, tag, v, &cl, &dl);
        if (r == 1) { begin("BIND ACCEPTED sap="); put_hex(sap); put(" with reading "); put_signed(v); put(v == 0 ? " (20-byte Apple layout)" : v == 1 ? " (24-byte SVR4 layout)" : " (SAP 0xAA + SUBS_BIND SNAP)"); emit(); return 1; }
        begin("BIND reading "); put_signed(v); put(" refused or unanswered for sap="); put_hex(sap); put(r == 0 ? " (error ack)" : " (no answer)"); emit();
        if (r < 0) break;
    }
    return 0;
}
/* returns 1 accepted, 0 refused by DL_ERROR_ACK, -1 no answer or malformed */
static int bind_try(void *s, uint32_t sap, const char *tag, int variant, int32_t *clp, int32_t *dlp)
{
    uint8_t req[24];
    int32_t cl, dl;
    uint32_t k, p, rl = 20;
    for (k = 0; k < 24; k++) req[k] = 0;
    if (variant == 0) { wr(req, 0, 1); wr(req, 1, sap); wr(req, 2, 0); req[12] = 0; req[13] = 2; req[14] = 0; req[15] = 0; wr(req, 4, 0); rl = 20; }
    else if (variant == 1) { wr(req, 0, 1); wr(req, 1, sap); wr(req, 2, 0); wr(req, 3, 2); wr(req, 4, 0); wr(req, 5, 0); rl = 24; }
    else { wr(req, 0, 1); wr(req, 1, 0xAA); wr(req, 2, 0); req[12] = 0; req[13] = 2; wr(req, 4, 3); rl = 20; }
    begin("BIND "); put(tag); put(" sap="); put_hex(sap); put(" reading="); put_signed(variant); emit();
    if (sput(s, req, (int32_t)rl, 0, 0, 0) != 0) { fail("BIND put", -1); return -1; }
    if (!sget(s, 60u * 5u, &cl, &dl)) { begin("FAIL step BIND no answer sap="); put_hex(sap); emit(); return -1; }
    *clp = cl; *dlp = dl;
    if (variant == 2) {
        p = w(gCtl, 0);
        dump_bytes("BINDRAW", gCtl, (uint32_t)cl);
        if (p != 4) { begin("DLSAP 0 bind answer primitive="); put_signed((long)p); emit(); return p == 5 ? 0 : -1; }
        /* DL_SUBS_BIND_REQ: prim 27, sub_sap_offset 16, sub_sap_len 5, class 2 (SUBS_BIND), SNAP: 00 00 00 + ethertype */
        for (k = 0; k < 24; k++) req[k] = 0;
        wr(req, 0, 27); wr(req, 1, 16); wr(req, 2, 5); wr(req, 3, 2);
        req[16] = 0; req[17] = 0; req[18] = 0; req[19] = (uint8_t)(sap >> 8); req[20] = (uint8_t)sap;
        if (sput(s, req, 24, 0, 0, 0) != 0) { fail("SUBS_BIND put", -1); return -1; }
        if (!sget(s, 60u * 5u, &cl, &dl)) { say("FAIL step SUBS_BIND no answer"); return -1; }
        dump_bytes("SUBSBINDRAW", gCtl, (uint32_t)cl);
        p = w(gCtl, 0);
        if (p == 5) { dumpf("dl_error_primitive", w(gCtl, 1)); dumpf("dl_errno", w(gCtl, 2)); return 0; }
        begin("SUBS_BIND answer primitive="); put_signed((long)p); emit();
        return (p == 28 || p == 6) ? 1 : -1;     /* DL_SUBS_BIND_ACK 28 or DL_OK_ACK 6 */
    }
    p = w(gCtl, 0);
    begin("BIND answer ctl_len="); put_signed(cl); put(" primitive="); put_signed((long)p); emit();
    dump_bytes("BINDRAW", gCtl, (uint32_t)cl);
    if (p == 5) {          /* DL_ERROR_ACK */
        dumpf("dl_error_primitive", w(gCtl, 1)); dumpf("dl_errno", w(gCtl, 2)); dumpf("dl_unix_errno", w(gCtl, 3));
        return 0;
    }
    if (p != 4) { fail("BIND answer is not DL_BIND_ACK", (long)p); return -1; }
    { static const char *const nm[] = { "dl_primitive", "dl_sap", "dl_addr_length", "dl_addr_offset", "dl_max_conind", "dl_xidtest_flg" };
      for (k = 0; k < 6 && 4u * (k + 1) <= (uint32_t)cl; k++) dumpf(nm[k], w(gCtl, k)); }
    if (cl > 24 && w(gCtl, 2) > 0 && w(gCtl, 3) + w(gCtl, 2) <= (uint32_t)cl) dump_bytes("BINDADDR", gCtl + w(gCtl, 3), w(gCtl, 2));
    if (w(gCtl, 2) >= 6 && w(gCtl, 3) + 6 <= (uint32_t)cl && !gHaveMac) { for (k = 0; k < 6; k++) gMac[k] = gCtl[w(gCtl, 3) + k]; gHaveMac = 1; gMacSrc = "bind-ack"; }
    return 1;
}

static int do_unbind(void *s)
{
    uint8_t req[4];
    int32_t cl, dl;
    wr(req, 0, 2);
    if (sput(s, req, 4, 0, 0, 0) != 0) { fail("UNBIND put", -1); return 0; }
    if (!sget(s, 60u * 3u, &cl, &dl)) { fail("UNBIND no answer", 0); return 0; }
    begin("UNBIND answer primitive="); put_signed((long)w(gCtl, 0)); put(" ctl_len="); put_signed(cl); emit();
    return w(gCtl, 0) == 6;
}

/* DL_PHYS_ADDR_REQ (0x31, current address) -> DL_PHYS_ADDR_ACK (0x32: primitive, addr_length, addr_offset): the second reading for the station address */
static int do_phys(void *s)
{
    uint8_t req[8];
    int32_t cl, dl;
    uint32_t k;
    wr(req, 0, 0x31); wr(req, 1, 1);
    begin("PHYS_ADDR_REQ (current)"); emit();
    if (sput(s, req, 8, 0, 0, 0) != 0) { fail("PHYS_ADDR put", -1); return 0; }
    if (!sget(s, 60u * 5u, &cl, &dl)) { fail("PHYS_ADDR no answer", 0); return 0; }
    begin("PHYS_ADDR answer ctl_len="); put_signed(cl); put(" primitive="); put_hex(w(gCtl, 0)); emit();
    dump_bytes("PHYSRAW", gCtl, (uint32_t)cl);
    if (w(gCtl, 0) == 5) { dumpf("dl_errno", w(gCtl, 2)); fail("PHYS_ADDR refused", (long)w(gCtl, 2)); return 0; }
    if (w(gCtl, 0) != 0x32 || cl < 12) { fail("PHYS_ADDR answer shape", cl); return 0; }
    dumpf("dl_addr_length", w(gCtl, 1)); dumpf("dl_addr_offset", w(gCtl, 2));
    if (w(gCtl, 1) == 6 && w(gCtl, 2) + 6 <= (uint32_t)cl) { for (k = 0; k < 6; k++) gMac[k] = gCtl[w(gCtl, 2) + k]; gHaveMac = 1; gMacSrc = "phys-addr-ack"; return 1; }
    fail("PHYS_ADDR bad address", (long)w(gCtl, 1));
    return 0;
}

static const uint8_t kBcast[6] = { 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF };

static int send_arp(void *s)
{
    uint8_t ctl[28], arp[28];
    uint32_t k;
    for (k = 0; k < 28; k++) { ctl[k] = 0; arp[k] = 0; }
    wr(ctl, 0, 7); wr(ctl, 1, 8); wr(ctl, 2, 20); wr(ctl, 3, 0); wr(ctl, 4, 0);
    for (k = 0; k < 6; k++) ctl[20 + k] = kBcast[k];
    ctl[26] = 0x08; ctl[27] = 0x06;
    arp[0] = 0; arp[1] = 1; arp[2] = 8; arp[3] = 0; arp[4] = 6; arp[5] = 4; arp[6] = 0; arp[7] = 1;
    for (k = 0; k < 6; k++) arp[8 + k] = gMac[k];
    arp[14] = 10; arp[15] = 0; arp[16] = 0; arp[17] = 50;
    arp[24] = 10; arp[25] = 0; arp[26] = 0; arp[27] = 1;
    begin("SEND ARP who-has 10.0.0.1 from 10.0.0.50, UNITDATA_REQ dest ff:ff:ff:ff:ff:ff sap 0x0806"); emit();
    return sput(s, ctl, 28, arp, 28, 0);
}

void NetDlpiCMain(void);
void NetDlpiCMain(void)
{
    EventRecord ev;
    uint32_t t0 = TickCount(), k;
    OSStatus r;
    void *a, *b = 0, *arp_s;
    int ok_a = 0, ok_b = 0, one_stream = 0, got = 0, fails = 0;
    int32_t cl, dl;
    InitGraf((uint8_t *)gQD + 202);
    InitFonts(); InitWindows(); InitMenus(); TEInit(); InitDialogs(0); InitCursor(); FlushEvents(0xFFFFu, 0);
    say("DLPI step c started (bind 0x0800 + 0x0806, one ARP request)");
    while (TickCount() - t0 < 60u * 5u) (void)WaitNextEvent(0, &ev, 60, 0);
    r = InitOpenTransport();
    begin("InitOpenTransport result="); put_signed(r); emit();
    a = open_enet("A");
    if (!a) { fail("open A", 0); say("NETDLPIC RESULT FAIL"); return; }
    if (!do_info(a, "A")) fails++;
    ok_a = do_bind(a, 0x0800, "A");
    if (!ok_a) fails++;
    /* the second stream for the ARP SAP */
    b = open_enet("B");
    if (b) {
        if (do_info(b, "B")) ok_b = do_bind(b, 0x0806, "B");
        if (!ok_b) { fails++; say("second stream opened but its bind was refused (all readings): trying the rebind fallback on stream A"); }
    } else { fails++; say("second open of enet0 refused: trying the rebind fallback on stream A"); }
    if (ok_b) arp_s = b;
    else {
        if (ok_a && do_unbind(a) && do_bind(a, 0x0806, "A-rebind")) { arp_s = a; one_stream = 1; say("ONE-STREAM fallback in use: A rebound to 0x0806 (so only one SAP at a time)"); }
        else { fail("rebind fallback", 0); arp_s = 0; fails++; }
    }
    if (!gHaveMac && a) { say("MAC not given by INFO_ACK or BIND_ACK: asking DL_PHYS_ADDR_REQ on stream A"); (void)do_phys(a); }
    begin("MAC SOURCE = "); put(gMacSrc); put(gHaveMac ? " mac" : " (none)"); if (gHaveMac) { for (k = 0; k < 6; k++) { put(" "); put_byte(gMac[k]); } } emit();
    if (!gHaveMac) { fail("no station address known", 0); arp_s = 0; fails++; }
    if (arp_s) {
        if (send_arp(arp_s) != 0) { fail("ARP put", 0); fails++; }
        else {
            uint32_t t1 = TickCount();
            while (TickCount() - t1 < 60u * 10u && !got) {
                void *src = arp_s;
                if (sget(src, 30, &cl, &dl)) {
                    uint32_t p = w(gCtl, 0);
                    begin("GOT on ARP stream ctl_len="); put_signed(cl); put(" data_len="); put_signed(dl); put(" primitive="); put_signed((long)p); emit();
                    dump_bytes("GOTCTL", gCtl, (uint32_t)cl);
                    if (dl > 0) dump_bytes("GOTDATA", gDat, (uint32_t)dl);
                    if (p == 8) {
                        for (k = 1; k < 6 && 4u * (k + 1) <= (uint32_t)cl; k++) dumpf("unitdata_ind word", w(gCtl, k));
                        if (dl >= 28 && gDat[6] == 0 && gDat[7] == 2) {
                            begin("ARP reply from "); for (k = 0; k < 6; k++) { put_byte(gDat[8 + k]); put(k < 5 ? ":" : " "); }
                            put("ip "); put_signed(gDat[14]); put("."); put_signed(gDat[15]); put("."); put_signed(gDat[16]); put("."); put_signed(gDat[17]); emit();
                            got = 1;
                        }
                    } else if (p == 9) { dumpf("uderror word1", w(gCtl, 1)); fail("UDERROR_IND", (long)w(gCtl, 3)); fails++; break; }
                }
            }
            if (!got) { say("FAIL step ARP no reply within 10 s"); fails++; }
        }
    }
    /* anything waiting on stream A (bound to IP): the peer sends no IP, so only note it */
    if (a && !one_stream && sget(a, 10, &cl, &dl)) { begin("A (0x0800) received ctl_len="); put_signed(cl); put(" primitive="); put_signed((long)w(gCtl, 0)); emit(); }
    if (b) { r = OTStreamClose(b); begin("CLOSE B -> "); put_signed(r); emit(); }
    r = OTStreamClose(a); begin("CLOSE A -> "); put_signed(r); emit();
    begin(fails == 0 ? "NETDLPIC RESULT DONE" : "NETDLPIC RESULT FAIL"); put(" fails="); put_signed(fails); put(" one_stream="); put_signed(one_stream); put(" arp_reply="); put_signed(got); emit();
}
