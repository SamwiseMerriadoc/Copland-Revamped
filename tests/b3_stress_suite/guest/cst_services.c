/*
 * cst_services.c — Mac OS 8 service-layer tests CST-12 (memory) and CST-13 (file system).
 * Main (cooperative) task only: these call the Toolbox.
 */
#include "cst.h"

#define KB 1024u
#define MB (1024u * 1024u)

static uint32_t pat(uint32_t seed, uint32_t i) { return (seed * 2654435761u) ^ (i * 0x9E3779B9u) ^ i; }

static void fill_words(volatile uint32_t *p, uint32_t words, uint32_t seed) {
    for (uint32_t i = 0; i < words; i++) p[i] = pat(seed, i);
}
static uint32_t check_words(const volatile uint32_t *p, uint32_t words, uint32_t seed) {
    uint32_t bad = 0;
    for (uint32_t i = 0; i < words; i++) bad += p[i] != pat(seed, i);
    return bad;
}

/* ------------------------------------------------------------------ CST-12 */
static Ptr s_ptrs[2048];
static uint32_t s_sizes[2048];
static Handle s_handles[64];
static LogicalAddress s_pool[2000];

cst_result cst12_memory_manager(void) {
    int ok = 1;
    uint32_t seed = 0x12121212u;
    (void)CompactMem(0x7FFFFFFF);
    int32_t free0 = FreeMem();
    Size max0 = MaxBlock();

    uint32_t n = 0, bytes = 0;
    OSErr stop = noErr;
    while (n < 2048) {
        uint32_t sz = (4u + cst_rand(&seed) % (32u * KB)) & ~3u;
        Ptr p = NewPtr((Size)sz);
        if (!p) { stop = MemError(); break; }
        s_ptrs[n] = p; s_sizes[n] = sz; bytes += sz;
        fill_words((volatile uint32_t *)p, sz / 4u, n);
        n++;
    }
    uint32_t bad = 0;
    for (uint32_t i = 0; i < n; i++) bad += check_words((volatile uint32_t *)s_ptrs[i], s_sizes[i] / 4u, i);
    for (uint32_t i = 1; i < n; i += 2) DisposePtr(s_ptrs[i]);       /* fragment the heap first */
    for (uint32_t i = 0; i < n; i += 2) DisposePtr(s_ptrs[i]);
    (void)CompactMem(0x7FFFFFFF);
    int32_t free1 = FreeMem();
    Size max1 = MaxBlock();
    cst_log("  NewPtr exhaustion: %u blocks, %u KiB, stop MemError=%d, corrupt words=%u; FreeMem %d -> %d, MaxBlock %d -> %d",
            n, bytes / KB, stop, bad, free0, free1, max0, max1);
    ok &= n > 16 && bad == 0 && stop == memFullErr && free1 + 4096 >= free0;

    /* relocatable blocks: grow handles while their neighbours are locked, forcing relocation */
    uint32_t hn = 0, hbad = 0, moved = 0, grow_fail = 0;
    for (; hn < 64; hn++) {
        s_handles[hn] = NewHandle(1024);
        if (!s_handles[hn]) break;
        fill_words((volatile uint32_t *)*s_handles[hn], 256, 0x4000u + hn);
    }
    for (uint32_t step = 2; step <= 16; step += 2) {
        for (uint32_t i = 0; i < hn; i++) {
            if (i & 1u) HLock(s_handles[i]);
        }
        for (uint32_t i = 0; i < hn; i += 2) {
            Ptr before = *s_handles[i];
            SetHandleSize(s_handles[i], (Size)(step * KB));
            if (MemError() != noErr || GetHandleSize(s_handles[i]) != (Size)(step * KB)) { grow_fail++; continue; }
            moved += *s_handles[i] != before;
        }
        for (uint32_t i = 0; i < hn; i++) {
            if (i & 1u) HUnlock(s_handles[i]);
            hbad += check_words((volatile uint32_t *)*s_handles[i], 256, 0x4000u + i);
        }
    }
    for (uint32_t i = 0; i < hn; i++) DisposeHandle(s_handles[i]);
    cst_log("  handles: %u x NewHandle(1 KiB) grown to 16 KiB in 8 steps: relocations=%u grow failures=%u content errors=%u",
            hn, moved, grow_fail, hbad);
    ok &= hn == 64 && hbad == 0;

    /* temporary (system-wide) memory */
    uint32_t tn = 0, tbad = 0;
    OSErr terr = noErr;
    Handle th[8];
    for (; tn < 8; tn++) {
        th[tn] = TempNewHandle((Size)MB, &terr);
        if (!th[tn] || terr != noErr) break;
        HLock(th[tn]);
        fill_words((volatile uint32_t *)*th[tn], MB / 4u, 0x7000u + tn);
    }
    for (uint32_t i = 0; i < tn; i++) { tbad += check_words((volatile uint32_t *)*th[i], MB / 4u, 0x7000u + i); DisposeHandle(th[i]); }
    cst_log("  TempNewHandle: %u x 1 MiB (last err %d), corrupt words=%u", tn, terr, tbad);
    ok &= tn >= 1 && tbad == 0;

    /* kernel pool (PoolAllocateDefault, clear) */
    uint32_t pn = 0, pnotzero = 0, pbad = 0, misaligned = 0, ptotal = 0;
    seed = 0x9A9A9A9Au;
    for (; pn < 2000 && ptotal < 4u * MB; pn++) {
        uint32_t sz = 16u + (cst_rand(&seed) % 4081u & ~3u);
        LogicalAddress p = PoolAllocateDefault(sz, 1);
        if (!p) break;
        s_sizes[pn] = sz; s_pool[pn] = p; ptotal += sz;
        misaligned += ((uint32_t)p & 3u) != 0;
        volatile uint32_t *w = p;
        pnotzero += w[0] != 0 || w[sz / 4u - 1] != 0;
        fill_words(w, sz / 4u, 0x8000u + pn);
    }
    for (uint32_t i = 0; i < pn; i++) pbad += check_words((volatile uint32_t *)s_pool[i], s_sizes[i] / 4u, 0x8000u + i);
    uint32_t pderr = 0;
    for (uint32_t i = 0; i < pn; i++) pderr += PoolDeallocate(s_pool[i]) != noErr;
    cst_log("  PoolAllocateDefault: %u blocks %u KiB, not-cleared=%u misaligned=%u corrupt words=%u dealloc errors=%u",
            pn, ptotal / KB, pnotzero, misaligned, pbad, pderr);
    ok &= pn >= 100 && pnotzero == 0 && misaligned == 0 && pbad == 0 && pderr == 0;
    return ok ? CST_PASS : CST_FAIL;
}

/* ------------------------------------------------------------------ CST-13 */
static void pname(uint8_t *out, const char *s, int suffix) {
    int n = 0;
    while (s[n]) { out[1 + n] = (uint8_t)s[n]; n++; }
    if (suffix >= 0) { out[1 + n++] = (uint8_t)('0' + suffix / 10); out[1 + n++] = (uint8_t)('0' + suffix % 10); }
    out[0] = (uint8_t)n;
}

cst_result cst13_file_system(void) {
    enum { FILE_SIZE = 1024 * 1024, CHUNK = 4096 };
    int ok = 1;
    uint8_t name[40];
    FSSpec spec;
    int16_t ref = 0;
    pname(name, "CST Scratch", -1);
    OSErr err = FSMakeFSSpec(0, 0, name, &spec);
    if (err == noErr) (void)FSpDelete(&spec);
    err = FSMakeFSSpec(0, 0, name, &spec);
    CST_CHECK(err == fnfErr, "  FSMakeFSSpec(new) -> %d", err);
    err = FSpCreate(&spec, CST_OSTYPE('C', 'S', 'T', 'S'), CST_OSTYPE('B', 'I', 'N', 'A'), 0);
    CST_CHECK(err == noErr, "  FSpCreate -> %d", err);
    err = FSpOpenDF(&spec, fsRdWrPerm, &ref);
    CST_CHECK(err == noErr, "  FSpOpenDF -> %d", err);

    Ptr shadow = NewPtr(FILE_SIZE);
    Ptr buf = NewPtr(CHUNK);
    CST_CHECK(shadow && buf, "  NewPtr(shadow) failed: %d", MemError());
    fill_words((volatile uint32_t *)shadow, FILE_SIZE / 4, 0x13131313u);
    AbsoluteTime t0 = UpTime();
    uint32_t werr = 0;
    for (int32_t off = 0; off < FILE_SIZE; off += CHUNK) {
        int32_t cnt = CHUNK;
        if (FSWrite(ref, &cnt, shadow + off) != noErr || cnt != CHUNK) werr++;
    }
    uint32_t wms = cst_elapsed_us(t0) / 1000u;
    (void)FSClose(ref);
    err = FSpOpenDF(&spec, fsRdWrPerm, &ref);
    CST_CHECK(err == noErr, "  reopen -> %d", err);
    int32_t eof = 0;
    (void)GetEOF(ref, &eof);

    uint32_t seed = 0xF11E5000u, rerr = 0;
    for (int i = 0; i < 200; i++) {
        int32_t off = (int32_t)(cst_rand(&seed) % (FILE_SIZE / 512)) * 512, cnt = 512;
        fill_words((volatile uint32_t *)(shadow + off), 128, 0x20000u + (uint32_t)i);
        if (SetFPos(ref, fsFromStart, off) != noErr || FSWrite(ref, &cnt, shadow + off) != noErr || cnt != 512) rerr++;
    }
    t0 = UpTime();
    uint32_t mism = 0, rdfail = 0;
    (void)SetFPos(ref, fsFromStart, 0);
    for (int32_t off = 0; off < FILE_SIZE; off += CHUNK) {
        int32_t cnt = CHUNK;
        if (FSRead(ref, &cnt, buf) != noErr || cnt != CHUNK) { rdfail++; continue; }
        for (int k = 0; k < CHUNK; k++) mism += buf[k] != shadow[off + k];
    }
    uint32_t rms = cst_elapsed_us(t0) / 1000u;
    cst_log("  1 MiB file: write errors=%u (%u ms), EOF=%d, 200 random 512 B rewrites errors=%u, read-back failures=%u mismatched bytes=%u (%u ms)",
            werr, wms, eof, rerr, rdfail, mism, rms);
    ok &= werr == 0 && eof == FILE_SIZE && rerr == 0 && rdfail == 0 && mism == 0;

    err = SetEOF(ref, 300000);
    (void)GetEOF(ref, &eof);
    int32_t cnt = CHUNK;
    (void)SetFPos(ref, fsFromStart, 299000);
    OSErr past = FSRead(ref, &cnt, buf);
    cst_log("  SetEOF(300000) -> %d, EOF=%d, read across EOF -> %d count=%d (expect %d, 1000)", err, eof, past, cnt, eofErr);
    ok &= err == noErr && eof == 300000 && past == eofErr && cnt == 1000;
    (void)FSClose(ref);
    ok &= FSpDelete(&spec) == noErr;
    DisposePtr(shadow);

    uint32_t cerr = 0, derr = 0;
    for (int i = 0; i < 100; i++) {
        FSSpec s;
        int16_t r;
        pname(name, "CST f", i);
        (void)FSMakeFSSpec(0, 0, name, &s);
        if (FSpCreate(&s, CST_OSTYPE('C', 'S', 'T', 'S'), CST_OSTYPE('B', 'I', 'N', 'A'), 0) != noErr) { cerr++; continue; }
        if (FSpOpenDF(&s, fsRdWrPerm, &r) == noErr) {
            int32_t c = 1024;
            fill_words((volatile uint32_t *)buf, 256, (uint32_t)i);
            if (FSWrite(r, &c, buf) != noErr || c != 1024) cerr++;
            (void)FSClose(r);
        } else cerr++;
    }
    for (int i = 0; i < 100; i++) {
        FSSpec s;
        pname(name, "CST f", i);
        if (FSMakeFSSpec(0, 0, name, &s) != noErr || FSpDelete(&s) != noErr) derr++;
    }
    err = FlushVol(0, spec.vRefNum);
    cst_log("  file churn: 100 x create/write 1 KiB/close then delete: create errors=%u delete errors=%u, FlushVol -> %d",
            cerr, derr, err);
    ok &= cerr == 0 && derr == 0 && err == noErr;
    DisposePtr(buf);
    return ok ? CST_PASS : CST_FAIL;
}
