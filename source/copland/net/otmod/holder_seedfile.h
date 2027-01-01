/* holder_seedfile.h -- the seed file of the TCP/IP Holder (round 35f; design: design note ENTROPY_SEED_DESIGN section 3).  Included by tcpip_holder.c AFTER its own HSpec, kOnSystemDisk,
 * H_FOUR, begin/put/emit, gDnr and dnr_lock/dnr_unlock.  The logic (order of the steps, what is credited) is netseed.c (host-tested, tests/net/stack test 15 and 12); this file is only the File Manager and the two private
 * calls.  THE ONLY FILE THIS PROGRAM EVER WRITES: "Network Seed" in the Preferences folder of the startup disk, exactly 32 bytes: 24 random bytes, one byte "credit when written" (at most 32),
 * three zero bytes and a 4-byte tag keyed with this Mac's Ethernet address.  It holds nothing about the user, no address, no name, no time (the modification date is the file system's own).
 * START: read the file (a copy of its 32 bytes in memory) -> SEED_GET (a NEW export) -> overwrite the file and FLUSH THE VOLUME -> only then SEED_PUT with the OLD bytes (rewritten = 1).  So no start can
 * use the same seed twice, also not after a power cut: a cut before the overwrite leaves the old file and the old bytes were never credited; a cut after it leaves the new file.
 * If the overwrite or the flush fails (locked file, locked or full disk) the old bytes are still handed over, mixed in, credited 0.
 * CLEAN OFF: SEED_GET + overwrite.  NO TIMER: power_server.c (pm_usage_reply) rests a disk only when its usage count stood still for the disk time and wakes it when the count moved, so a write every 10 minutes
 * would keep a disk from resting (Energy: disk 30 minutes).
 * A damaged, short, long, blank, missing, locked or future-dated file, a full or locked disk: the program goes on without it, prints nothing in the shipped build and waits for nothing (File Manager calls only).
 * Freestanding C99 for PowerPC. */
#ifndef HOLDER_SEEDFILE_H
#define HOLDER_SEEDFILE_H
#include "netseed.c"

#pragma pack(push, 2)
typedef struct {
    void *qLink; int16_t qType, ioTrap; void *ioCmdAddr, *ioCompletion; int16_t ioResult; uint8_t *ioNamePtr; int16_t ioVRefNum, ioFRefNum;
    int8_t ioFVersNum, filler1; int16_t ioFDirIndex; int8_t ioFlAttrib, ioACUser; uint32_t fdType, fdCreator; uint8_t fdRest[8]; int32_t ioDirID;
    uint16_t ioFlStBlk; int32_t ioFlLgLen, ioFlPyLen; uint16_t ioFlRStBlk; int32_t ioFlRLgLen, ioFlRPyLen; uint32_t ioFlCrDat, ioFlMdDat, ioFlBkDat;
    uint8_t ioFlXFndrInfo[16]; int32_t ioFlParID, ioFlClpSiz;
} HSeedCInfo;
#pragma pack(pop)
_Static_assert(sizeof(HSeedCInfo) == 108, "CInfoPBRec");

extern OSErr FSpCreate(const void *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr SetEOF(int16_t refNum, int32_t logEOF);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);
extern OSErr PBGetCatInfoSync(void *paramBlock);
extern OSStatus CNetSeedGet(void *h, uint8_t *seed, uint32_t *status);
extern OSStatus CNetSeedPut(void *h, const uint8_t *seed, uint32_t rewritten, uint32_t time_ok, uint32_t *status, uint32_t *credited);

#define HS_SEED_NAME "\x0C" "Network Seed"
static int hs_seed_spec(HSpec *spec, uint8_t create)
{
    int16_t vref = 0; int32_t dir = 0; OSErr e;
    if (FindFolder(kOnSystemDisk, H_FOUR('p', 'r', 'e', 'f'), create, &vref, &dir) != 0) return -1;
    e = FSMakeFSSpec(vref, dir, (const uint8_t *)HS_SEED_NAME, spec);
    return (e == 0 || e == -43) ? 0 : -1;
}
static int hs_seed_read(void *ctx, uint8_t *buf, size_t cap, size_t *got, uint32_t *mtime)
{
    HSpec spec; HSeedCInfo pb; uint8_t *q = (uint8_t *)&pb; int16_t ref = 0; int32_t n = (int32_t)cap; OSErr e; size_t i;
    (void)ctx;
    if (hs_seed_spec(&spec, 0) != 0) return -1;
    for (i = 0; i < sizeof pb; i++) q[i] = 0;
    pb.ioNamePtr = spec.name; pb.ioVRefNum = spec.vRefNum; pb.ioDirID = spec.parID;
    if (PBGetCatInfoSync(&pb) != 0) return -2;                      /* no file */
    *mtime = pb.ioFlMdDat;
    if (FSpOpenDF(&spec, 1 /* fsRdPerm: a locked file can be read */, &ref) != 0) return -3;
    e = FSRead(ref, &n, buf);
    (void)FSClose(ref);
    if (e != 0 && e != -39 /* eofErr: how a short file ends */) return -4;
    *got = (size_t)n;
    return 0;
}
/* the new 32 bytes go over the old ones IN PLACE (a file that is already 32 bytes needs no new block, so a full disk does not stop it, and there is no moment with an empty file); then the length is made 32 and the volume is flushed */
static int hs_seed_write(void *ctx, const uint8_t *seed)
{
    HSpec spec; int16_t ref = 0; int32_t n = 32; OSErr e, f;
    (void)ctx;
    if (hs_seed_spec(&spec, 1) != 0) return -1;
    e = FSpCreate(&spec, H_FOUR('t', 't', 'x', 't'), H_FOUR('d', 'a', 't', 'a'), 0);
    if (e != 0 && e != -48 /* dupFNErr: it exists */) return -2;
    if (FSpOpenDF(&spec, 3 /* fsRdWrPerm: a locked file or a locked disk says no here */, &ref) != 0) return -3;
    e = FSWrite(ref, &n, seed);
    if (e == 0 && n == 32) e = SetEOF(ref, 32); else e = e != 0 ? e : -1;
    (void)FSClose(ref);
    if (e != 0) return -4;
    f = FlushVol(0, spec.vRefNum);                                   /* the overwrite must be on the disk BEFORE the old bytes are credited */
    return f == 0 ? 0 : -5;
}
static uint32_t hs_seed_now(void *ctx) { uint32_t s = 0; (void)ctx; GetDateTime(&s); return s; }
static int hs_seed_get(void *ctx, uint8_t *out)
{
    uint32_t st = 0; OSStatus r; (void)ctx;
    dnr_lock(); r = CNetSeedGet(gDnr, out, &st); dnr_unlock();
    return r != 0 || st != 0u ? -1 : 0;
}
static int hs_seed_put(void *ctx, const uint8_t *in, int rewritten, int time_ok, unsigned *credited)
{
    uint32_t st = 0, cr = 0; OSStatus r; (void)ctx;
    dnr_lock(); r = CNetSeedPut(gDnr, in, rewritten ? 1u : 0u, time_ok ? 1u : 0u, &st, &cr); dnr_unlock();
    if (r != 0 || st != 0u) return -1;
    *credited = (unsigned)cr;
    return 0;
}
static netseed_io hs_seed_io(void)
{
    netseed_io io;
    io.ctx = 0; io.read_file = hs_seed_read; io.write_file = hs_seed_write; io.get = hs_seed_get; io.put = hs_seed_put; io.now = hs_seed_now;
    return io;
}
static int io_seed_start(void *ctx)
{
    netseed_io io = hs_seed_io(); unsigned cr = 0; netseed_result r; (void)ctx;
    r = netseed_start(&io, &cr);
    begin("seed file: "); put(netseed_result_name(r)); put(", credited "); put_u((uint32_t)cr); put(" bits"); emit();      /* test builds only (emit prints nothing in the shipped program); no bytes, no times */
    return (int)r;
}
static int io_seed_refresh(void *ctx)
{
    netseed_io io = hs_seed_io(); int r; (void)ctx;
    r = netseed_refresh(&io);
    begin("seed file refresh: "); put(r == 0 ? "written" : (r == 1 ? "no new seed" : "not written")); emit();
    return r;
}
#endif
