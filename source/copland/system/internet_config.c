/* ---------------------------------------------------------------------------------------------------
 * internet_config.c: the "InternetConfig" library (include/copland/internet_config.h).
 *
 * No server: the settings are one small file, "Internet Preferences" (type 'pref', creator 'CpIN') in
 * the Preferences folder. A call outside ICBegin and ICEnd reads it (and writes it) by itself. ICBegin
 * with write permission keeps the file open for writing until ICEnd, so a second writer is refused by
 * the File Manager (opWrErr). A change is written to "Internet Preferences.new"; then the old file is
 * deleted and the new one takes its name, so that a failed write leaves the old settings. The seed in the
 * header counts the changes.
 *
 * FSpExchangeFiles is not used: in the panel's live run (20261224) a read after an exchange still got the
 * bytes from before it (inferred from the seed and record order of the saved file; why the File Manager
 * does that is not known).
 *
 * The host test includes this file and gives it its own File Manager.
 * --------------------------------------------------------------------------------------------------- */
#include <stddef.h>
#include <stdint.h>

#include "../../../include/copland/internet_config.h"
#include "record_file.h"

typedef int16_t OSErr;
typedef char **Handle;
/* FSSpec as the File Manager lays it out (vRefNum, parID, name): 70 bytes, not looked into here but for
 * the volume. */
typedef struct {
    int16_t vRefNum;
    uint8_t rest[68];
} IcSpec;

enum { noErr = 0, eofErr = -39, fnfErr = -43, opWrErr = -49, paramErr = -50, dupFNErr = -48, memFullErr = -108 };
enum { fsRdPerm = 1, fsRdWrPerm = 3, kOnSystemDisk = -32768 };

extern OSErr FindFolder(int16_t vRefNum, uint32_t folderType, uint8_t createFolder, int16_t *foundVRefNum,
                        int32_t *foundDirID);
extern OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *fileName, IcSpec *spec);
extern OSErr FSpCreate(const IcSpec *spec, uint32_t creator, uint32_t fileType, int16_t scriptTag);
extern OSErr FSpOpenDF(const IcSpec *spec, int8_t permission, int16_t *refNum);
extern OSErr FSpDelete(const IcSpec *spec);
extern OSErr FSpRename(const IcSpec *spec, const uint8_t *newName);
extern OSErr FSRead(int16_t refNum, int32_t *count, void *buffer);
extern OSErr FSWrite(int16_t refNum, int32_t *count, const void *buffer);
extern OSErr GetEOF(int16_t refNum, int32_t *logEOF);
extern OSErr SetEOF(int16_t refNum, int32_t logEOF);
extern OSErr FSClose(int16_t refNum);
extern OSErr FlushVol(const uint8_t *volName, int16_t vRefNum);
extern void *NewPtrClear(int32_t byteCount);
extern void DisposePtr(void *p);
extern Handle NewHandle(int32_t byteCount);
extern int32_t GetHandleSize(Handle h);

/* LaunchParamBlockRec (Processes.h), 68K layout, as words: the fields after the 16-bit ones are not on
 * 4-byte lines there, so it is written byte by byte. */
extern OSErr LaunchApplication(void *launchParams);

static const uint8_t kIcName[] = "\x14" "Internet Preferences";
static const uint8_t kIcTempName[] = "\x18" "Internet Preferences.new";
static const char kIcMagic[] = "ICfg";

struct ICOpaqueInstance {
    uint32_t creator;
    int32_t perm; /* 0: not between ICBegin and ICEnd */
    int16_t ref;  /* the file held open for writing, else 0 */
    int16_t dirty;
    uint8_t *buf; /* kICMaxFile bytes, between ICBegin and ICEnd */
    int len;
};

static int ic_has_password(const uint8_t *key, int n)
{
    static const char word[] = "password";
    for (int i = 0; i + 8 <= n; i++) {
        int k = 0;
        while (k < 8 && rf_lower(key[i + k]) == word[k])
            k++;
        if (k == 8)
            return 1;
    }
    return 0;
}

static int ic_key_ok(const uint8_t *key)
{
    return key && key[0] >= 1 && key[0] <= kICMaxKey;
}

/* The specification of a file of that name in the Preferences folder; fnfErr when there is none yet. */
static OSErr ic_spec(const uint8_t *name, IcSpec *spec)
{
    int16_t vref;
    int32_t dir;
    OSErr err = FindFolder(kOnSystemDisk, 0x70726566u /* 'pref' */, 1, &vref, &dir);
    if (err != noErr)
        return err;
    return FSMakeFSSpec(vref, dir, name, spec);
}

/* The specification of the settings file. A save cut off between the delete and the rename left only the
 * new file: it gets the name first. */
static OSErr ic_current(IcSpec *spec)
{
    IcSpec temp;
    OSErr err = ic_spec(kIcName, spec);
    if (err == fnfErr && ic_spec(kIcTempName, &temp) == noErr && FSpRename(&temp, kIcName) == noErr)
        err = ic_spec(kIcName, spec);
    return err;
}

/* Reads the set into buf. A missing, foreign or damaged file is an empty set; one from a newer version
 * is refused. */
static ICError ic_load(uint8_t *buf, int *len)
{
    IcSpec spec;
    int16_t ref;
    int32_t size = 0;
    OSErr err = ic_current(&spec);
    *len = rf_init(buf, kICMaxFile, kIcMagic, 0);
    if (err == fnfErr)
        return noErr;
    if (err != noErr)
        return err;
    err = FSpOpenDF(&spec, fsRdPerm, &ref);
    if (err != noErr)
        return err;
    err = GetEOF(ref, &size);
    if (err == noErr && size > kICMaxFile)
        err = (OSErr)icPrefDataErr;
    if (err == noErr && size >= kRfHeaderBytes) {
        int32_t count = size;
        err = FSRead(ref, &count, buf);
        if (err == noErr) {
            int check = rf_check(buf, (int)count, kIcMagic);
            if (check == kRfOk)
                *len = (int)count;
            else
                *len = rf_init(buf, kICMaxFile, kIcMagic, 0);
            if (check == kRfNewerVersion)
                err = (OSErr)icPrefDataErr;
        }
    }
    (void)FSClose(ref);
    return err;
}

static OSErr ic_write_whole(const IcSpec *spec, const uint8_t *buf, int len)
{
    int16_t ref;
    int32_t count = len;
    OSErr err = FSpOpenDF(spec, fsRdWrPerm, &ref), shut;
    if (err != noErr)
        return err;
    err = SetEOF(ref, 0);
    if (err == noErr)
        err = FSWrite(ref, &count, buf);
    if (err == noErr && count != len)
        err = (OSErr)icInternalErr;
    shut = FSClose(ref);
    return err != noErr ? err : shut;
}

/* Writes the set through the temporary file. */
static ICError ic_save(const uint8_t *buf, int len)
{
    IcSpec spec, temp;
    OSErr err, target = ic_current(&spec);
    if (target != noErr && target != fnfErr)
        return target;
    err = ic_spec(kIcTempName, &temp);
    if (err == noErr)
        (void)FSpDelete(&temp); /* left by a save that did not finish */
    else if (err != fnfErr)
        return err;
    err = FSpCreate(&temp, kICCreator, 0x70726566u /* 'pref' */, 0);
    if (err != noErr)
        return err;
    err = ic_write_whole(&temp, buf, len);
    if (err != noErr) { /* a full disk: the old settings stay */
        (void)FSpDelete(&temp);
        return err;
    }
    (void)FlushVol(0, temp.vRefNum);
    if (target == fnfErr) {
        err = FSpRename(&temp, kIcName);
    } else if (FSpDelete(&spec) == noErr) {
        err = FSpRename(&temp, kIcName); /* if this fails, ic_current does it at the next call */
    } else { /* held open by a reader: write in place */
        err = ic_write_whole(&spec, buf, len);
        if (err == noErr)
            (void)FSpDelete(&temp);
    }
    (void)FlushVol(0, temp.vRefNum);
    return err;
}

ICError ICStart(ICInstance *inst, uint32_t creator)
{
    if (!inst)
        return paramErr;
    *inst = NewPtrClear((int32_t)sizeof **inst);
    if (!*inst)
        return memFullErr;
    (*inst)->creator = creator;
    return noErr;
}

ICError ICStop(ICInstance inst)
{
    ICError err = noErr;
    if (!inst)
        return paramErr;
    if (inst->perm)
        err = ICEnd(inst);
    DisposePtr(inst);
    return err;
}

ICError ICGetVersion(ICInstance inst, int32_t which, uint32_t *version)
{
    (void)which;
    if (!inst || !version)
        return paramErr;
    *version = 0x01000000u;
    return noErr;
}

/* There is one file and it needs no search. */
ICError ICFindConfigFile(ICInstance inst, int16_t count, const void *folders)
{
    (void)count;
    (void)folders;
    return inst ? noErr : paramErr;
}

ICError ICGetConfigName(ICInstance inst, uint8_t longName, uint8_t *name)
{
    (void)longName;
    if (!inst || !name)
        return paramErr;
    rf_copy(name, kIcName, kIcName[0] + 1);
    return noErr;
}

ICError ICGetSeed(ICInstance inst, int32_t *seed)
{
    uint8_t head[kRfHeaderBytes];
    IcSpec spec;
    int16_t ref;
    int32_t count = kRfHeaderBytes;
    OSErr err;
    if (!inst || !seed)
        return paramErr;
    *seed = 0;
    err = ic_current(&spec);
    if (err == fnfErr)
        return noErr;
    if (err != noErr)
        return err;
    err = FSpOpenDF(&spec, fsRdPerm, &ref);
    if (err != noErr)
        return err;
    err = FSRead(ref, &count, head);
    (void)FSClose(ref);
    if (err == noErr && count == kRfHeaderBytes && head[0] == 'I' && head[1] == 'C' && head[2] == 'f' &&
        head[3] == 'g')
        *seed = (int32_t)rf_seed(head);
    return err == eofErr ? noErr : err;
}

ICError ICBegin(ICInstance inst, int32_t perm)
{
    ICError err = noErr;
    if (!inst || (perm != icReadOnlyPerm && perm != icReadWritePerm) || inst->perm)
        return paramErr;
    inst->buf = NewPtrClear(kICMaxFile);
    if (!inst->buf)
        return memFullErr;
    inst->ref = 0;
    inst->dirty = 0;
    if (perm == icReadWritePerm) {
        IcSpec spec;
        OSErr made = ic_current(&spec);
        if (made == fnfErr) { /* an empty set, so that there is a file to hold */
            inst->len = rf_init(inst->buf, kICMaxFile, kIcMagic, 0);
            err = ic_save(inst->buf, inst->len);
            if (err == noErr)
                made = ic_spec(kIcName, &spec);
        }
        if (err == noErr)
            err = made != noErr ? made : FSpOpenDF(&spec, fsRdWrPerm, &inst->ref);
        if (err != noErr)
            inst->ref = 0;
    }
    if (err == noErr)
        err = ic_load(inst->buf, &inst->len);
    if (err != noErr) {
        if (inst->ref)
            (void)FSClose(inst->ref);
        inst->ref = 0;
        DisposePtr(inst->buf);
        inst->buf = 0;
        return err;
    }
    inst->perm = perm;
    return noErr;
}

ICError ICEnd(ICInstance inst)
{
    ICError err = noErr;
    if (!inst || !inst->perm)
        return paramErr;
    if (inst->ref) /* closed before the exchange: no event is handled in between */
        (void)FSClose(inst->ref);
    inst->ref = 0;
    if (inst->dirty) {
        rf_set_seed(inst->buf, rf_seed(inst->buf) + 1u);
        err = ic_save(inst->buf, inst->len);
    }
    DisposePtr(inst->buf);
    inst->buf = 0;
    inst->perm = 0;
    inst->dirty = 0;
    return err;
}

/* For a call that reads: the set between ICBegin and ICEnd, or one read for this call. */
static ICError ic_open_read(ICInstance inst, int *own)
{
    *own = !inst->perm;
    return *own ? ICBegin(inst, icReadOnlyPerm) : noErr;
}

static ICError ic_open_write(ICInstance inst, int *own)
{
    *own = !inst->perm;
    if (!*own)
        return inst->perm == icReadWritePerm ? (uint32_t)noErr : (uint32_t)icPermErr;
    return ICBegin(inst, icReadWritePerm);
}

static ICError ic_done(ICInstance inst, int own, ICError err)
{
    ICError shut = own ? ICEnd(inst) : noErr;
    return err != noErr ? err : shut;
}

static ICError ic_find(ICInstance inst, const uint8_t *key, RfRecord *r)
{
    return rf_find(inst->buf, inst->len, key + 1, key[0], r) < 0 ? (uint32_t)icPrefNotFoundErr : (uint32_t)noErr;
}

ICError ICGetPref(ICInstance inst, const uint8_t *key, int32_t *attr, void *buf, int32_t *size)
{
    RfRecord r;
    ICError err;
    int own;
    if (!inst || !ic_key_ok(key) || !size || (buf && *size < 0))
        return paramErr;
    err = ic_open_read(inst, &own);
    if (err != noErr)
        return err;
    err = ic_find(inst, key, &r);
    if (err == noErr) {
        if (attr)
            *attr = r.attr;
        if (buf) {
            if (*size < r.data_len) {
                rf_copy(buf, r.data, *size);
                err = icTruncatedErr;
            } else {
                rf_copy(buf, r.data, r.data_len);
            }
        }
        *size = r.data_len;
    } else {
        *size = 0;
    }
    return ic_done(inst, own, err);
}

ICError ICSetPref(ICInstance inst, const uint8_t *key, int32_t attr, const void *buf, int32_t size)
{
    RfRecord old;
    ICError err;
    int own, have;
    if (!inst || !ic_key_ok(key) || size < 0 || (attr != kICAttrNoChange && (attr < 0 || attr > 0xFFFF)))
        return paramErr;
    if (ic_has_password(key + 1, key[0]))
        return icPermErr; /* no passwords in a plain file */
    if (buf && size > kICMaxValue)
        return icPrefDataErr;
    err = ic_open_write(inst, &own);
    if (err != noErr)
        return err;
    have = rf_find(inst->buf, inst->len, key + 1, key[0], &old) >= 0;
    if (have && (old.attr & kICAttrLockedMask) && (attr == kICAttrNoChange || (attr & kICAttrLockedMask))) {
        err = icPermErr;
    } else if (!buf && !have) {
        err = icPrefNotFoundErr;
    } else {
        uint16_t a = (uint16_t)(attr != kICAttrNoChange ? attr : have ? old.attr : 0);
        uint8_t *keep = 0;
        const uint8_t *data = buf;
        int n = (int)size;
        if (!buf) { /* the attributes alone: the value stays */
            keep = NewPtrClear(old.data_len ? old.data_len : 1);
            if (keep) {
                rf_copy(keep, old.data, old.data_len);
                data = keep;
                n = old.data_len;
            } else {
                err = memFullErr;
            }
        }
        if (err == noErr) {
            if (rf_set(inst->buf, &inst->len, kICMaxFile, key + 1, key[0], a, data, n))
                inst->dirty = 1;
            else
                err = icPrefDataErr;
        }
        if (keep)
            DisposePtr(keep);
    }
    return ic_done(inst, own, err);
}

ICError ICDeletePref(ICInstance inst, const uint8_t *key)
{
    RfRecord r;
    ICError err;
    int own, index;
    if (!inst || !ic_key_ok(key))
        return paramErr;
    err = ic_open_write(inst, &own);
    if (err != noErr)
        return err;
    index = rf_find(inst->buf, inst->len, key + 1, key[0], &r);
    if (index < 0)
        err = icPrefNotFoundErr;
    else if (r.attr & kICAttrLockedMask)
        err = icPermErr;
    else if (rf_remove(inst->buf, &inst->len, index))
        inst->dirty = 1;
    return ic_done(inst, own, err);
}

ICError ICCountPref(ICInstance inst, int32_t *count)
{
    ICError err;
    int own;
    if (!inst || !count)
        return paramErr;
    err = ic_open_read(inst, &own);
    if (err != noErr)
        return err;
    *count = rf_count(inst->buf);
    return ic_done(inst, own, noErr);
}

/* index from 1 */
ICError ICGetIndPref(ICInstance inst, int32_t index, uint8_t *key)
{
    RfRecord r;
    ICError err;
    int own;
    if (!inst || !key || index < 1)
        return paramErr;
    err = ic_open_read(inst, &own);
    if (err != noErr)
        return err;
    if (rf_get(inst->buf, inst->len, (int)index - 1, &r, 0)) {
        key[0] = (uint8_t)r.key_len;
        rf_copy(key + 1, r.key, r.key_len);
    } else {
        err = icPrefNotFoundErr;
    }
    return ic_done(inst, own, err);
}

ICError ICGetPrefHandle(ICInstance inst, const uint8_t *key, int32_t *attr, char ***handle)
{
    RfRecord r;
    ICError err;
    int own;
    if (!inst || !ic_key_ok(key) || !handle)
        return paramErr;
    *handle = 0;
    err = ic_open_read(inst, &own);
    if (err != noErr)
        return err;
    err = ic_find(inst, key, &r);
    if (err == noErr) {
        *handle = NewHandle(r.data_len);
        if (*handle) {
            rf_copy((uint8_t *)**handle, r.data, r.data_len);
            if (attr)
                *attr = r.attr;
        } else {
            err = memFullErr;
        }
    }
    return ic_done(inst, own, err);
}

ICError ICSetPrefHandle(ICInstance inst, const uint8_t *key, int32_t attr, char **handle)
{
    int32_t size;
    uint8_t *copy;
    ICError err;
    if (!handle)
        return ICSetPref(inst, key, attr, 0, 0);
    size = GetHandleSize(handle);
    if (size < 0 || size > kICMaxValue)
        return icPrefDataErr;
    copy = NewPtrClear(size ? size : 1); /* the handle's block may move while files are read */
    if (!copy)
        return memFullErr;
    rf_copy(copy, (const uint8_t *)*handle, (int)size);
    err = ICSetPref(inst, key, attr, copy, size);
    DisposePtr(copy);
    return err;
}

/* Opens the Internet panel, which is a program of its own. */
ICError ICEditPreferences(ICInstance inst, const uint8_t *key)
{
    static const uint8_t path[] = "\x18" ":Control Panels:Internet";
    static uint8_t block[44];
    static IcSpec spec;
    int16_t vref;
    int32_t dir;
    uint32_t at;
    OSErr err;
    (void)key;
    if (!inst)
        return paramErr;
    err = FindFolder(kOnSystemDisk, 0x6D616373u /* 'macs' */, 0, &vref, &dir);
    if (err == noErr)
        err = FSMakeFSSpec(vref, dir, path, &spec);
    if (err != noErr)
        return err;
    for (int i = 0; i < 44; i++)
        block[i] = 0;
    rf_put16(block + 6, 0x4C43u);  /* launchBlockID: extendedBlock */
    rf_put32(block + 8, 32u);      /* launchEPBLength */
    rf_put16(block + 14, 0x4800u); /* launchControlFlags: continue, no file flags */
    at = (uint32_t)(uintptr_t)&spec;
    rf_put32(block + 16, at);
    return LaunchApplication(block);
}
