/* netseed_prog.h -- the seed file work of the programs NetUp and NetEcho (design: design note ENTROPY_SEED_DESIGN section 3).  Included AFTER the program's own
 * put/put_signed/put_hex/begin/emit/say, TickCount, WaitNextEvent and EventRecord.  Freestanding C99 for PowerPC; the logic is netseed.c (host-tested, tests/net/stack test 15),
 * the stack side is the message pair SEED_GET 0x4F10 / SEED_PUT 0x4F11 on the control stream (otmod_core.c, tests/net/otmod test 27).
 * File: "Network Seed" in the Preferences folder of the startup disk, exactly 32 bytes.  The seed itself is NEVER written to the log: only sizes, results and credits.
 * UNKNOWN until the live run net22: whether FindFolder('pref') exists on the startup disk when Copland starts alone, and how OTStreamGetMessage hands back the M_PROTO answer. */
#ifndef NETSEED_PROG_H
#define NETSEED_PROG_H
#include "netseed.c"

typedef int16_t NPErr;
#define NP_PACK __attribute__((packed, aligned(2)))
typedef struct NP_PACK { int16_t vRefNum; int32_t parID; uint8_t name[64]; } NPFSSpec;
typedef struct NP_PACK {
    void *qLink; int16_t qType, ioTrap; void *ioCmdAddr, *ioCompletion; int16_t ioResult; uint8_t *ioNamePtr; int16_t ioVRefNum, ioFRefNum;
    int8_t ioFVersNum, filler1; int16_t ioFDirIndex; int8_t ioFlAttrib, ioACUser; uint32_t fdType, fdCreator; uint8_t fdRest[8]; int32_t ioDirID;
    uint16_t ioFlStBlk; int32_t ioFlLgLen, ioFlPyLen; uint16_t ioFlRStBlk; int32_t ioFlRLgLen, ioFlRPyLen; uint32_t ioFlCrDat, ioFlMdDat, ioFlBkDat;
    uint8_t ioFlXFndrInfo[16]; int32_t ioFlParID, ioFlClpSiz;
} NPCInfo;
_Static_assert(sizeof(NPCInfo) == 108, "CInfoPBRec");
typedef struct { int32_t maxlen, len; uint8_t *buf; } NPStrBuf;

extern NPErr FindFolder(int16_t vRefNum, uint32_t folderType, uint8_t createFolder, int16_t *foundVRefNum, int32_t *foundDirID);
extern NPErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, NPFSSpec *spec);
extern NPErr FSpCreate(const NPFSSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern NPErr FSpOpenDF(const NPFSSpec *spec, int8_t permission, int16_t *refNum);
extern NPErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern NPErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern NPErr SetEOF(int16_t refNum, int32_t logEOF);
extern NPErr FSClose(int16_t refNum);
extern NPErr FlushVol(const uint8_t *volName, int16_t vRefNum);
extern NPErr PBGetCatInfoSync(NPCInfo *pb);
extern void GetDateTime(uint32_t *secs);
extern int32_t OTStreamGetMessage(void *s, NPStrBuf *ctl, NPStrBuf *data, uint32_t *flags);
extern int32_t OTStreamPutMessage(void *s, const NPStrBuf *ctl, const NPStrBuf *data, uint32_t flags);

#define NP_SEED_NAME "\x0C" "Network Seed"
static void *gSeedCtl;

static void np_be(uint8_t *b, uint32_t i, uint32_t v) { b[4 * i] = (uint8_t)(v >> 24); b[4 * i + 1] = (uint8_t)(v >> 16); b[4 * i + 2] = (uint8_t)(v >> 8); b[4 * i + 3] = (uint8_t)v; }
static uint32_t np_rd(const uint8_t *b, uint32_t i) { return ((uint32_t)b[4 * i] << 24) | ((uint32_t)b[4 * i + 1] << 16) | ((uint32_t)b[4 * i + 2] << 8) | b[4 * i + 3]; }

static int np_spec(NPFSSpec *spec, uint8_t create)
{
    int16_t vref = 0; int32_t dir = 0;
    NPErr e = FindFolder(-32768, 0x70726566u /* 'pref' */, create, &vref, &dir);
    if (e != 0) { begin("seed: no Preferences folder, FindFolder -> "); put_signed(e); emit(); return (int)e; }
    e = FSMakeFSSpec(vref, dir, (const uint8_t *)NP_SEED_NAME, spec);
    return (e == 0 || e == -43) ? 0 : (int)e;
}
static int np_read_file(void *ctx, uint8_t *buf, size_t cap, size_t *got, uint32_t *mtime)
{
    NPFSSpec spec; NPCInfo pb; int16_t ref = 0; int32_t n = (int32_t)cap; NPErr e; uint8_t *p = (uint8_t *)&pb; size_t i;
    (void)ctx;
    if (np_spec(&spec, 0) != 0) return -1;
    for (i = 0; i < sizeof pb; i++) p[i] = 0;
    pb.ioNamePtr = spec.name; pb.ioVRefNum = spec.vRefNum; pb.ioDirID = spec.parID;
    e = PBGetCatInfoSync(&pb);
    if (e != 0) return (int)e;                                       /* fnfErr = no file */
    *mtime = pb.ioFlMdDat;
    e = FSpOpenDF(&spec, 1, &ref);
    if (e != 0) return (int)e;
    e = FSRead(ref, &n, buf);
    (void)FSClose(ref);
    if (e != 0 && e != -39) return (int)e;                            /* eofErr is how a short file ends */
    *got = (size_t)n;
    return 0;
}
static int np_write_file(void *ctx, const uint8_t *seed)
{
    NPFSSpec spec; int16_t ref = 0; int32_t n = 32; NPErr e;
    (void)ctx;
    if (np_spec(&spec, 1) != 0) return -1;
    e = FSpCreate(&spec, 0x74747874u /* ttxt */, 0x64617461u /* data */, 0);
    if (e != 0 && e != -48) return (int)e;
    e = FSpOpenDF(&spec, 3, &ref);
    if (e != 0) return (int)e;
    (void)SetEOF(ref, 0);
    e = FSWrite(ref, &n, seed);
    (void)FSClose(ref);
    (void)FlushVol(0, spec.vRefNum);
    return (e == 0 && n == 32) ? 0 : (e != 0 ? (int)e : -1);
}
static uint32_t np_now(void *ctx) { uint32_t s = 0; (void)ctx; GetDateTime(&s); return s; }

/* send one message on the control stream and wait up to 5 s for the M_PROTO answer with the same primitive; 0 = got it (answer bytes in out, length in *olen) */
static int np_ctl_call(const uint8_t *req, uint32_t rlen, uint8_t *out, uint32_t cap, uint32_t *olen)
{
    NPStrBuf c; uint32_t t0, flags; EventRecord ev; int32_t r;
    c.maxlen = (int32_t)rlen; c.len = (int32_t)rlen; c.buf = (uint8_t *)req;
    r = OTStreamPutMessage(gSeedCtl, &c, 0, 0);
    if (r != 0) { begin("seed: put on the control stream -> "); put_signed(r); emit(); return -1; }
    t0 = TickCount();
    while (TickCount() - t0 < 300u) {
        NPStrBuf in, dd; uint8_t scratch[8]; uint32_t k;
        for (k = 0; k < cap; k++) out[k] = 0;
        in.maxlen = (int32_t)cap; in.len = 0; in.buf = out;
        dd.maxlen = 8; dd.len = 0; dd.buf = scratch;
        flags = 0;
        r = OTStreamGetMessage(gSeedCtl, &in, &dd, &flags);
        if (r >= 0 || in.len > 0) { if (in.len >= 8 && np_rd(out, 0) == np_rd(req, 0)) { *olen = (uint32_t)in.len; return 0; } }
        else if (r != -3162 && r != -3210) { begin("seed: get from the control stream -> "); put_signed(r); emit(); return -2; }
        (void)WaitNextEvent(0, &ev, 1, 0);
    }
    begin("seed: no answer from the stack in 5 s"); emit();
    return -3;
}
static int np_get(void *ctx, uint8_t *outseed)
{
    uint8_t req[4], ans[48]; uint32_t n = 0, i;
    (void)ctx;
    np_be(req, 0, 0x4F10u);
    if (np_ctl_call(req, 4, ans, sizeof ans, &n) != 0) return -1;
    if (n != 40u || np_rd(ans, 1) != 0u) return -2;
    for (i = 0; i < 32u; i++) outseed[i] = ans[8 + i];
    return 0;
}
static int np_put(void *ctx, const uint8_t *seed, int rewritten, int time_ok, unsigned *credited)
{
    uint8_t req[44], ans[16]; uint32_t n = 0, i;
    (void)ctx;
    np_be(req, 0, 0x4F11u); np_be(req, 1, rewritten ? 1u : 0u); np_be(req, 2, time_ok ? 1u : 0u);
    for (i = 0; i < 32u; i++) req[12 + i] = seed[i];
    if (np_ctl_call(req, 44, ans, sizeof ans, &n) != 0) return -1;
    if (n != 8u) return -2;
    *credited = np_rd(ans, 1);
    return 0;
}
static netseed_io np_io(void)
{
    netseed_io io;
    io.ctx = 0; io.read_file = np_read_file; io.write_file = np_write_file; io.get = np_get; io.put = np_put; io.now = np_now;
    return io;
}
/* after TCP/IP is on (control stream open): the start sequence.  Logs "NETSEED: ..." lines; never fails the program. */
static void np_seed_start(void *ctl)
{
    netseed_io io = np_io(); unsigned cr = 0; netseed_result r;
    gSeedCtl = ctl;
    r = netseed_start(&io, &cr);
    begin("SEED start: "); put(netseed_result_name(r)); put(", credited "); put_signed((long)cr); put(" bits"); emit();
}
/* at a clean off (before the control stream is closed) and every 10 minutes while on */
static void np_seed_refresh(void *ctl)
{
    netseed_io io = np_io(); int r;
    gSeedCtl = ctl;
    r = netseed_refresh(&io);
    begin("SEED refresh: "); put(r == 0 ? "file rewritten" : (r == 1 ? "stack gave no new seed" : "file could not be written")); emit();
}
#endif
