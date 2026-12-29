/* ---------------------------------------------------------------------------------------------------
 * numbers_intl.h: reading and writing the system's number formats in their file, for "Numbers".
 *
 * The file is "Mac OS Folder:Locales:International Resources". Every program holds it open read only
 * (permission 100), with its own copy of what it loaded, so a change reaches the programs opened after
 * it, not those that run. The route, as tried on the emulated 7500 (2026-12-25): open the file a second
 * time, read/write and alone (permission 101); change only the bytes that hold the format; ChangedResource,
 * WriteResource, UpdateResFile; close. A write through the refnum the system already has is refused
 * (-199), so that refnum is never written through, and never closed here.
 *
 * Nothing is written unless 'itl0' 0 and 'itl4' 0 have the form this code knows. 'itl0' is written and
 * flushed before 'itl4': between the two the file is readable and holds the new 'itl0' and the old
 * 'itl4', and choosing the format again completes it. Each resource is read anew after its write and
 * compared; after a failure the old bytes are written back.
 *
 * The includer declares Handle, FSSpec and the calls first (the Toolbox's, and FSSpecGetFSObjectRef of
 * "FileManager" and RMOpenResFile of "Resources").
 * --------------------------------------------------------------------------------------------------- */
#ifndef COPLAND_NUMBERS_INTL_H
#define COPLAND_NUMBERS_INTL_H

#include "numbers_logic.h"

#define NF_FILE_NAME "\x20" ":Locales:International Resources"

enum {
    kNfItl4Most = 4096,       /* D11E4's is 1012 bytes */
    kNfVersionAt = 31,        /* the low byte of intl0Vers */
    kNfPermAlone = 101        /* kResFileReadWriteExclusivePermission */
};

/* What a read or a write came to. */
enum {
    kNfOk,
    kNfNoFile,      /* the file cannot be opened for writing; nothing was changed */
    kNfNotExpected, /* a resource is missing or not in the known form; nothing was changed */
    kNfKept,        /* the write failed; the file holds the old values */
    kNfInPart       /* the write failed and so did writing the old values back */
};

typedef struct {
    Handle h0, h4;
    int32_t size4;
    int16_t file, before, vref;
} NfFile;

static void *gNfObject; /* the file, for RMOpenResFile; made once */
static uint8_t gNfOld0[kNfItl0Bytes], gNfNew0[kNfItl0Bytes], gNfOld4[kNfItl4Most], gNfNew4[kNfItl4Most];

/* A loop the compiler does not turn into a memcpy, which a panel does not import. */
static inline void nf_bytes(uint8_t *to, const uint8_t *from, int32_t n)
{
    volatile uint8_t *t = (volatile uint8_t *)to;
    for (int32_t i = 0; i < n; i++)
        t[i] = from[i];
}

static inline int nf_differs(const uint8_t *a, const uint8_t *b, int32_t n)
{
    for (int32_t i = 0; i < n; i++)
        if (a[i] != b[i])
            return 1;
    return 0;
}

static inline void nf_file_close(NfFile *o)
{
    CloseResFile(o->file);
    UseResFile(o->before);
}

/* Opens the file to write and loads both resources; on any other result than kNfOk nothing stays open. */
static inline int nf_file_open(NfFile *o)
{
    static FSSpec spec;
    int32_t dir;
    Handle shared;
    int16_t shared_file;

    if (FindFolder((int16_t)-32768 /* kOnSystemDisk */, 0x6D616373u /* 'macs' */, 0, &o->vref, &dir) ||
        FSMakeFSSpec(o->vref, dir, (const uint8_t *)NF_FILE_NAME, &spec))
        return kNfNoFile;
    if (!gNfObject && FSSpecGetFSObjectRef(&spec, &gNfObject)) {
        gNfObject = 0;
        return kNfNoFile;
    }
    shared = GetIntlResource(0);
    shared_file = shared ? HomeResFile(shared) : -1;
    o->before = CurResFile();
    o->file = -1;
    if (RMOpenResFile(gNfObject, kNfPermAlone, 1, &o->file) || o->file == -1) {
        gNfObject = 0; /* made anew at the next try: the file may have been rebuilt */
        UseResFile(o->before);
        return kNfNoFile;
    }
    if (o->file == shared_file) { /* the system's read-only refnum again: not ours to write or close */
        UseResFile(o->before);
        return kNfNoFile;
    }
    UseResFile(o->file);
    o->h0 = Get1Resource(0x69746C30u /* 'itl0' */, 0);
    if (o->h0)
        HNoPurge(o->h0); /* before the next load can purge it */
    o->h4 = Get1Resource(0x69746C34u /* 'itl4' */, 0);
    if (o->h4)
        HNoPurge(o->h4);
    if (o->h0 && *o->h0 && o->h4 && *o->h4 && HomeResFile(o->h0) == o->file && HomeResFile(o->h4) == o->file &&
        GetHandleSize(o->h0) == kNfItl0Bytes && GetResourceSizeOnDisk(o->h0) == kNfItl0Bytes) {
        NfFormat now;
        o->size4 = GetHandleSize(o->h4);
        if (o->size4 > 0 && o->size4 <= kNfItl4Most && GetResourceSizeOnDisk(o->h4) == o->size4 &&
            (uint8_t)(*o->h0)[kNfVersionAt] == 1 &&
            nf_read_itl0((const uint8_t *)*o->h0, kNfItl0Bytes, &now)) {
            nf_bytes(gNfNew4, (const uint8_t *)*o->h4, o->size4);
            if (nf_write_itl4(gNfNew4, o->size4, &now)) /* a parts table this code knows */
                return kNfOk;
        }
    }
    nf_file_close(o);
    return kNfNotExpected;
}

/* Writes `n` bytes as the resource of that type, flushes, reads it anew and compares. 1: it is there. */
static inline int nf_file_put(NfFile *o, Handle *h, uint32_t type, const uint8_t *image, int32_t n)
{
    if (!*h) { /* a read back that failed: load again, so that the old bytes can still be written */
        *h = Get1Resource(type, 0);
        if (*h)
            HNoPurge(*h);
    }
    if (!*h || !**h || GetHandleSize(*h) != n)
        return 0;
    nf_bytes((uint8_t *)**h, image, n);
    ChangedResource(*h);
    if (ResError())
        return 0;
    WriteResource(*h);
    if (ResError())
        return 0;
    UpdateResFile(o->file);
    if (ResError())
        return 0;
    ReleaseResource(*h);
    *h = Get1Resource(type, 0);
    if (!*h)
        return 0;
    HNoPurge(*h);
    return **h && GetHandleSize(*h) == n && !nf_differs((const uint8_t *)**h, image, n);
}

/* The format the file holds. */
static inline int nf_file_read(NfFormat *f)
{
    NfFile o;
    int result = nf_file_open(&o);
    if (result != kNfOk)
        return result;
    (void)nf_read_itl0((const uint8_t *)*o.h0, kNfItl0Bytes, f);
    nf_file_close(&o);
    return kNfOk;
}

/* Gives the file the format. A resource that has it already is left alone. */
static inline int nf_file_write(const NfFormat *f)
{
    NfFile o;
    int result, put0, put4;

    if (!nf_valid(f))
        return kNfKept;
    result = nf_file_open(&o);
    if (result != kNfOk)
        return result;
    nf_bytes(gNfOld0, (const uint8_t *)*o.h0, kNfItl0Bytes);
    nf_bytes(gNfNew0, gNfOld0, kNfItl0Bytes);
    (void)nf_write_itl0(gNfNew0, kNfItl0Bytes, f);
    nf_bytes(gNfOld4, (const uint8_t *)*o.h4, o.size4);
    nf_bytes(gNfNew4, gNfOld4, o.size4);
    (void)nf_write_itl4(gNfNew4, o.size4, f);

    put0 = nf_differs(gNfOld0, gNfNew0, kNfItl0Bytes);
    put4 = nf_differs(gNfOld4, gNfNew4, o.size4);
    if (put0 && !nf_file_put(&o, &o.h0, 0x69746C30u, gNfNew0, kNfItl0Bytes)) {
        result = nf_file_put(&o, &o.h0, 0x69746C30u, gNfOld0, kNfItl0Bytes) ? kNfKept : kNfInPart;
    } else if (put4 && !nf_file_put(&o, &o.h4, 0x69746C34u, gNfNew4, o.size4)) {
        int back4 = nf_file_put(&o, &o.h4, 0x69746C34u, gNfOld4, o.size4);
        int back0 = !put0 || nf_file_put(&o, &o.h0, 0x69746C30u, gNfOld0, kNfItl0Bytes);
        result = back4 && back0 ? kNfKept : kNfInPart;
    }
    nf_file_close(&o);
    (void)FlushVol(0, o.vref);
    return result;
}

#endif /* COPLAND_NUMBERS_INTL_H */
