/*
 * Host test of the record file (record_file.h), the "InternetConfig" library (internet_config.c, with a File
 * Manager of its own here: files in memory, one folder) and the "Internet" panel's logic.
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../../source/copland/system/internet_config.c"
#include "../../source/copland/system/internet_panel_logic.h"

static int failures;
#define CHECK(x, what) \
    do { \
        if (!(x)) { \
            printf("FAIL %s:%d %s\n", __FILE__, __LINE__, what); \
            failures++; \
        } \
    } while (0)

/* ---- files in memory ---- */
enum { kFiles = 6, kRefs = 8 };
static struct {
    int used;
    char name[64];
    uint8_t data[8192];
    int32_t len;
    /* What the last panel run on a disk showed (live/run_panels, 20261224): after FSpExchangeFiles a
     * read by name still got the bytes from before the exchange (inferred from the saved file's seed and
     * record order; the cause inside the File Manager is not known). Modelled: until the file is written
     * again, reads get the old bytes. */
    int stale;
    uint8_t old[8192];
    int32_t old_len;
} files[kFiles];
static struct {
    int file, write, open;
    int32_t pos;
} refs[kRefs];
static int disk_full, launched, ptrs, exchanged;

static int find_file(const char *name)
{
    for (int i = 0; i < kFiles; i++)
        if (files[i].used && strcmp(files[i].name, name) == 0)
            return i;
    return -1;
}

static void cname(const uint8_t *p, char *out)
{
    memcpy(out, p + 1, p[0]);
    out[p[0]] = 0;
}

static char spec_name[16][64];
static int spec_count;

static int spec_file(const IcSpec *s)
{
    return find_file(spec_name[s->rest[0]]);
}

OSErr FindFolder(int16_t vRefNum, uint32_t type, uint8_t create, int16_t *v, int32_t *dir)
{
    (void)vRefNum;
    (void)type;
    (void)create;
    *v = -1;
    *dir = 7;
    return noErr;
}

OSErr FSMakeFSSpec(int16_t vRefNum, int32_t dirID, const uint8_t *name, IcSpec *spec)
{
    char text[64];
    int i;
    (void)dirID;
    cname(name, text);
    for (i = 0; i < spec_count && strcmp(spec_name[i], text) != 0; i++)
        ;
    if (i == spec_count) {
        memcpy(spec_name[spec_count++], text, sizeof text);
    }
    memset(spec, 0, sizeof *spec);
    spec->vRefNum = vRefNum;
    spec->rest[0] = (uint8_t)i;
    return find_file(text) >= 0 ? noErr : fnfErr;
}

OSErr FSpCreate(const IcSpec *spec, uint32_t creator, uint32_t type, int16_t script)
{
    (void)creator;
    (void)type;
    (void)script;
    if (spec_file(spec) >= 0)
        return dupFNErr;
    for (int i = 0; i < kFiles; i++)
        if (!files[i].used) {
            files[i].used = 1;
            files[i].len = 0;
            files[i].stale = 0;
            memcpy(files[i].name, spec_name[spec->rest[0]], sizeof files[i].name);
            return noErr;
        }
    return -34;
}

OSErr FSpOpenDF(const IcSpec *spec, int8_t permission, int16_t *refNum)
{
    int f = spec_file(spec);
    if (f < 0)
        return fnfErr;
    for (int i = 0; i < kRefs; i++)
        if (refs[i].open && refs[i].file == f && refs[i].write && permission == fsRdWrPerm)
            return opWrErr;
    for (int i = 0; i < kRefs; i++)
        if (!refs[i].open) {
            refs[i].open = 1;
            refs[i].file = f;
            refs[i].write = permission == fsRdWrPerm;
            refs[i].pos = 0;
            *refNum = (int16_t)(i + 1);
            return noErr;
        }
    return -42;
}

OSErr FSClose(int16_t ref)
{
    refs[ref - 1].open = 0;
    return noErr;
}

static int32_t seen_len(int f)
{
    return files[f].stale ? files[f].old_len : files[f].len;
}

OSErr FSRead(int16_t ref, int32_t *count, void *buffer)
{
    int f = refs[ref - 1].file;
    const uint8_t *from = files[f].stale ? files[f].old : files[f].data;
    int32_t n = *count;
    OSErr err = noErr;
    if (refs[ref - 1].pos + n > seen_len(f)) {
        n = seen_len(f) - refs[ref - 1].pos;
        if (n < 0)
            n = 0;
        err = eofErr;
    }
    memcpy(buffer, from + refs[ref - 1].pos, (size_t)n);
    refs[ref - 1].pos += n;
    *count = n;
    return err;
}

OSErr FSWrite(int16_t ref, int32_t *count, const void *buffer)
{
    int f = refs[ref - 1].file;
    if (disk_full)
        return -34;
    files[f].stale = 0;
    memcpy(files[f].data + refs[ref - 1].pos, buffer, (size_t)*count);
    refs[ref - 1].pos += *count;
    if (refs[ref - 1].pos > files[f].len)
        files[f].len = refs[ref - 1].pos;
    return noErr;
}

OSErr GetEOF(int16_t ref, int32_t *eof)
{
    *eof = seen_len(refs[ref - 1].file);
    return noErr;
}

OSErr SetEOF(int16_t ref, int32_t eof)
{
    files[refs[ref - 1].file].stale = 0;
    files[refs[ref - 1].file].len = eof;
    return noErr;
}

OSErr FlushVol(const uint8_t *name, int16_t vref)
{
    (void)name;
    (void)vref;
    return noErr;
}

OSErr FSpDelete(const IcSpec *spec)
{
    int f = spec_file(spec);
    if (f < 0)
        return fnfErr;
    for (int i = 0; i < kRefs; i++)
        if (refs[i].open && refs[i].file == f)
            return -47; /* fBsyErr */
    files[f].used = 0;
    return noErr;
}

OSErr FSpRename(const IcSpec *spec, const uint8_t *newName)
{
    int f = spec_file(spec);
    if (f < 0)
        return fnfErr;
    cname(newName, files[f].name);
    return noErr;
}

OSErr FSpExchangeFiles(const IcSpec *a, const IcSpec *b)
{
    static uint8_t tmp[8192];
    int x = spec_file(a), y = spec_file(b);
    int32_t n;
    if (x < 0 || y < 0)
        return fnfErr;
    exchanged++;
    for (int i = 0; i < 2; i++) {
        int f = i ? y : x;
        memcpy(files[f].old, files[f].data, sizeof tmp);
        files[f].old_len = files[f].len;
        files[f].stale = 1;
    }
    memcpy(tmp, files[x].data, sizeof tmp);
    memcpy(files[x].data, files[y].data, sizeof tmp);
    memcpy(files[y].data, tmp, sizeof tmp);
    n = files[x].len;
    files[x].len = files[y].len;
    files[y].len = n;
    return noErr;
}

void *NewPtrClear(int32_t n)
{
    ptrs++;
    return calloc(1, (size_t)n + 1);
}

void DisposePtr(void *p)
{
    ptrs--;
    free(p);
}

Handle NewHandle(int32_t n)
{
    Handle h = malloc(sizeof *h + sizeof(int32_t));
    if (h) {
        *h = calloc(1, (size_t)n + 4);
        memcpy(*h, &n, 4);
        *h += 4;
    }
    return h;
}

int32_t GetHandleSize(Handle h)
{
    int32_t n;
    memcpy(&n, *h - 4, 4);
    return n;
}

static void drop_handle(Handle h)
{
    free(*h - 4);
    free(h);
}

OSErr LaunchApplication(void *params)
{
    const uint8_t *b = params;
    CHECK(b[6] == 0x4C && b[7] == 0x43 && b[11] == 32 && b[14] == 0x48, "launch block");
    launched++;
    return noErr;
}

/* ---- record file ---- */
static void records(void)
{
    static uint8_t buf[128];
    static const uint8_t big[200] = {0};
    RfRecord r;
    int len = rf_init(buf, sizeof buf, "TEST", 5);
    CHECK(len == kRfHeaderBytes && rf_seed(buf) == 5 && rf_count(buf) == 0, "empty");
    CHECK(rf_check(buf, len, "TEST") == kRfOk, "empty checks");
    CHECK(rf_check(buf, len, "TESS") == kRfNotOurs, "magic");
    CHECK(rf_set(buf, &len, sizeof buf, (const uint8_t *)"Name", 4, 0, (const uint8_t *)"abc", 3), "set");
    CHECK(rf_set(buf, &len, sizeof buf, (const uint8_t *)"Two", 3, 1, (const uint8_t *)"z", 1), "set 2");
    CHECK(rf_set(buf, &len, sizeof buf, (const uint8_t *)"NAME", 4, 0, (const uint8_t *)"abcdef", 6), "replace");
    CHECK(rf_count(buf) == 2 && rf_check(buf, len, "TEST") == kRfOk, "two records");
    CHECK(rf_find(buf, len, (const uint8_t *)"name", 4, &r) >= 0 && r.data_len == 6, "found without case");
    CHECK(!rf_set(buf, &len, sizeof buf, (const uint8_t *)"Big", 3, 0, big, 200), "no room, nothing changes");
    CHECK(rf_count(buf) == 2, "unchanged");
    CHECK(rf_remove(buf, &len, 0) && rf_count(buf) == 1 && rf_check(buf, len, "TEST") == kRfOk, "removed");
    CHECK(rf_check(buf, len - 1, "TEST") == kRfDamaged, "cut file");
    CHECK(rf_check(buf, len + 1, "TEST") == kRfDamaged, "long file");
    buf[5] = 2;
    CHECK(rf_check(buf, len, "TEST") == kRfNewerVersion, "newer");
}

/* ---- the library ---- */
#define P(s) ((const uint8_t *)(s))
static void library(void)
{
    ICInstance a = 0, b = 0;
    char out[64];
    int32_t size, attr, seed = -1, count;
    uint8_t key[64];
    char **h;
    static char big[1200];

    CHECK(ICStart(&a, 1) == noErr && ICStart(&b, 2) == noErr, "start");
    CHECK(ICGetSeed(a, &seed) == noErr && seed == 0, "no file: seed 0");
    size = sizeof out;
    CHECK(ICGetPref(a, P("\x08" "RealName"), &attr, out, &size) == icPrefNotFoundErr && size == 0, "missing");
    CHECK(find_file("Internet Preferences") < 0, "a read makes no file");
    CHECK(ICSetPref(a, P("\x08" "RealName"), 0, "\x03" "Ann", 4) == noErr, "set");
    CHECK(find_file("Internet Preferences") >= 0 && find_file("Internet Preferences.new") < 0, "saved");
    CHECK(ICGetSeed(a, &seed) == noErr && seed == 1, "seed 1");
    size = sizeof out;
    CHECK(ICGetPref(b, P("\x08" "realname"), &attr, out, &size) == noErr && size == 4 && memcmp(out, "\x03" "Ann", 4) == 0,
          "the other instance reads it");
    size = 2;
    CHECK(ICGetPref(b, P("\x08" "RealName"), &attr, out, &size) == icTruncatedErr && size == 4, "truncated");
    size = 0;
    CHECK(ICGetPref(b, P("\x08" "RealName"), &attr, 0, &size) == noErr && size == 4, "size alone");
    CHECK(ICSetPref(a, P("\x0C" "MailPassword"), 0, "x", 1) == icPermErr, "password refused");
    CHECK(ICSetPref(a, P("\x0D" "FTPPassWordXY"), 0, "x", 1) == icPermErr, "password in any case");
    memset(big, 'a', sizeof big);
    CHECK(ICSetPref(a, P("\x03" "Big"), 0, big, 1025) == icPrefDataErr, "value too big");
    CHECK(ICSetPref(a, P("\x02" "B1"), 0, big, 1024) == noErr && ICSetPref(a, P("\x02" "B2"), 0, big, 1024) == noErr &&
              ICSetPref(a, P("\x02" "B3"), 0, big, 1024) == noErr,
          "three big values");
    CHECK(ICSetPref(a, P("\x02" "B4"), 0, big, 1024) == icPrefDataErr, "the set is full");
    CHECK(ICCountPref(a, &count) == noErr && count == 4, "count");
    CHECK(ICGetIndPref(a, 1, key) == noErr && key[0] == 8, "first key");
    CHECK(ICGetIndPref(a, 5, key) == icPrefNotFoundErr, "past the end");
    CHECK(ICDeletePref(a, P("\x02" "B1")) == noErr && ICDeletePref(a, P("\x02" "B1")) == icPrefNotFoundErr, "delete");

    /* each save is read back by the next call: what the panel needs across two runs */
    CHECK(ICSetPref(a, P("\x05" "Email"), 0, "\x05" "a@b.c", 6) == noErr &&
              ICSetPref(a, P("\x05" "Other"), 0, "o", 1) == noErr,
          "two saves");
    size = sizeof out;
    CHECK(ICGetPref(b, P("\x05" "Email"), &attr, out, &size) == noErr && size == 6, "the first is still there");
    CHECK(ICDeletePref(a, P("\x05" "Email")) == noErr && ICDeletePref(a, P("\x05" "Other")) == noErr, "tidy");

    /* one writer */
    CHECK(ICBegin(a, icReadWritePerm) == noErr, "begin");
    CHECK(ICBegin(b, icReadWritePerm) == opWrErr, "second writer refused");
    CHECK(ICSetPref(b, P("\x01" "k"), 0, "v", 1) == opWrErr, "and its write");
    size = sizeof out;
    CHECK(ICGetPref(b, P("\x08" "RealName"), &attr, out, &size) == noErr, "a reader still reads");
    CHECK(ICEnd(a) == noErr, "end");
    CHECK(ICGetSeed(a, &seed) == noErr && seed == 9, "no change, no new seed");

    CHECK(ICBegin(b, icReadOnlyPerm) == noErr && ICSetPref(b, P("\x01" "k"), 0, "v", 1) == icPermErr &&
              ICEnd(b) == noErr,
          "read only");

    /* locked */
    CHECK(ICSetPref(a, P("\x04" "Lock"), kICAttrLockedMask, "v", 1) == noErr, "locked");
    CHECK(ICSetPref(a, P("\x04" "Lock"), kICAttrNoChange, "w", 1) == icPermErr, "locked stays");
    CHECK(ICDeletePref(a, P("\x04" "Lock")) == icPermErr, "locked is not deleted");
    CHECK(ICSetPref(a, P("\x04" "Lock"), 0, 0, 0) == noErr, "unlocked by its attributes");
    size = sizeof out;
    CHECK(ICGetPref(a, P("\x04" "Lock"), &attr, out, &size) == noErr && size == 1 && out[0] == 'v' && attr == 0,
          "value kept");

    /* handles */
    CHECK(ICGetPrefHandle(a, P("\x04" "Lock"), &attr, &h) == noErr && GetHandleSize(h) == 1, "handle out");
    CHECK(ICSetPrefHandle(a, P("\x04" "Copy"), 0, h) == noErr, "handle in");
    drop_handle(h);

    /* a full disk keeps the old settings */
    CHECK(ICGetSeed(a, &seed) == noErr, "seed");
    {
        int32_t before = seed;
        disk_full = 1;
        CHECK(ICSetPref(a, P("\x04" "Full"), 0, "v", 1) != noErr, "disk full");
        disk_full = 0;
        CHECK(ICGetSeed(a, &seed) == noErr && seed == before, "old settings kept");
        CHECK(find_file("Internet Preferences.new") < 0, "no temporary file left");
    }

    /* a reader holds the file open, so it cannot be deleted: written in place */
    {
        IcSpec spec;
        int16_t ref = 0;
        CHECK(FSMakeFSSpec(-1, 7, P("\x14" "Internet Preferences"), &spec) == noErr &&
                  FSpOpenDF(&spec, fsRdPerm, &ref) == noErr,
              "a reader opens");
        CHECK(ICSetPref(a, P("\x04" "Slow"), 0, "s", 1) == noErr && find_file("Internet Preferences.new") < 0,
              "in place");
        CHECK(FSClose(ref) == noErr, "reader closes");
    }
    size = sizeof out;
    CHECK(ICGetPref(a, P("\x04" "Slow"), &attr, out, &size) == noErr, "read after in place");

    /* a save cut off between the delete and the rename: the new file is taken */
    {
        int f = find_file("Internet Preferences");
        CHECK(f >= 0, "there is a file");
        if (f < 0)
            return;
        strcpy(files[f].name, "Internet Preferences.new");
        size = sizeof out;
        CHECK(ICGetPref(a, P("\x04" "Slow"), &attr, out, &size) == noErr, "recovered");
        CHECK(find_file("Internet Preferences") >= 0 && find_file("Internet Preferences.new") < 0, "renamed");
        CHECK(exchanged == 0, "no exchange of files is used");
    }

    /* damaged and newer files */
    {
        int f = find_file("Internet Preferences");
        CHECK(f >= 0, "there is a file");
        if (f < 0)
            return;
        files[f].len -= 1;
        size = sizeof out;
        CHECK(ICGetPref(a, P("\x04" "Slow"), &attr, out, &size) == icPrefNotFoundErr, "damaged: defaults");
        CHECK(ICSetPref(a, P("\x04" "Anew"), 0, "v", 1) == noErr, "damaged: written anew");
        f = find_file("Internet Preferences");
        files[f].data[5] = 2;
        CHECK(ICSetPref(a, P("\x04" "Anew"), 0, "w", 1) == icPrefDataErr, "newer version refused");
        size = sizeof out;
        CHECK(ICGetPref(a, P("\x04" "Anew"), &attr, out, &size) == icPrefDataErr, "newer version not read");
    }
    CHECK(ICEditPreferences(a, P("\x00")) == fnfErr && launched == 0, "no panel: no launch");
    CHECK(ICStop(a) == noErr && ICStop(b) == noErr, "stop");
    CHECK(ptrs == 0, "memory returned");
}

/* ---- the panel's logic ---- */
static int ip_measure(const uint8_t *text, int n)
{
    (void)text;
    return 6 * n;
}

/* A stored account whose parts are longer than the fields: the part not edited is kept whole. */
static void long_account(int user_len, int host_len, int edit)
{
    static IpFields all;
    static uint8_t set[kIpStore];
    uint8_t stored[256], want[256];
    RfRecord r;
    int len = rf_init(set, sizeof set, "ICfg", 0), n = user_len + 1 + host_len, m;

    memset(stored + 1, 'u', (size_t)user_len);
    stored[1 + user_len] = '@';
    memset(stored + 2 + user_len, 'h', (size_t)host_len);
    stored[0] = (uint8_t)n;
    CHECK(ip_put(set, &len, "MailAccount", stored, n + 1) == 1, "long account stored");
    ip_load_fields(set, len, &all);
    ip_delete_at(&all.f[edit], 0);
    ip_insert(&all.f[edit], 'X');
    CHECK(ip_store_fields(&all, set, &len) == 1, "one part edited");
    m = edit == kIpUser ? all.f[kIpUser].len : user_len;
    if (edit == kIpUser)
        memcpy(want, all.f[kIpUser].text, (size_t)m);
    else
        memset(want, 'u', (size_t)m);
    want[m++] = '@';
    if (edit == kIpIncoming) {
        memcpy(want + m, all.f[kIpIncoming].text, (size_t)all.f[kIpIncoming].len);
        m += all.f[kIpIncoming].len;
    } else {
        memset(want + m, 'h', (size_t)host_len);
        m += host_len;
    }
    CHECK(rf_find(set, len, P("MailAccount"), 11, &r) >= 0 && r.data_len == m + 1 && r.data[0] == m &&
              memcmp(r.data + 1, want, (size_t)m) == 0,
          "the other part is whole");
}

static void panel(void)
{
    long_account(40, 12, kIpIncoming);
    long_account(90, 12, kIpIncoming);
    long_account(5, 90, kIpUser);
    static IpFields all, back;
    static uint8_t set[kIpStore];
    static uint16_t starts[kIpLinesMax];
    uint8_t name[32];
    RfRecord r;
    IpField *f;
    int len = rf_init(set, sizeof set, "ICfg", 0), n;

    ip_reset(&all);
    f = &all.f[kIpName];
    CHECK(ip_key(f, 'A') && ip_key(f, 'n') && f->len == 2 && f->edited, "typing");
    CHECK(ip_key(f, kIpKeyLeft) && ip_key(f, 'x') && memcmp(f->text, "Axn", 3) == 0, "insert");
    CHECK(ip_key(f, kIpKeyBackspace) && ip_key(f, kIpKeyForwardDelete) && f->len == 1, "delete");
    CHECK(!ip_key(f, kIpKeyTab) && !ip_key(f, kIpKeyReturn), "moves on");
    CHECK(ip_next_field(kIpName, 1) == kIpEmail && ip_next_field(kIpName, -1) == kIpSignature, "field order");
    CHECK(ip_next_field(kIpNews, 1) == kIpNews, "a tab with one field");
    f = &all.f[kIpUser];
    for (n = 0; n < 40; n++)
        ip_insert(f, 'u');
    CHECK(f->len == 40, "a 40 byte user name fits");
    for (n = 0; n < 40; n++)
        ip_insert(f, 'u');
    CHECK(f->len == 63, "the limit");

    f = &all.f[kIpSignature];
    ip_field_set(f, P("one two\rthree"), 13);
    f->multiline = 1;
    n = ip_wrap(f, 6 * 5, starts, kIpLinesMax);
    CHECK(n == 3 && starts[1] == 4 && starts[2] == 8, "wrapped at the space and the return");
    CHECK(ip_caret_line(starts, n, 9) == 2, "caret line");
    f->caret = 1;
    CHECK(ip_key(f, kIpKeyDown) && f->caret == 9, "down");
    CHECK(ip_key(f, kIpKeyUp) && f->caret == 1, "up");
    CHECK(ip_click_at(f->text, 8, f->len, 100) == 13 && ip_click_at(f->text, 8, f->len, 8) == 9, "click");
    CHECK(ip_scroll(f, 60) == 0, "no scroll needed");

    ip_reset(&all);
    ip_field_set(&all.f[kIpName], P("Ann"), 3);
    ip_field_set(&all.f[kIpUser], P("ann"), 3);
    ip_field_set(&all.f[kIpIncoming], P("mail.example"), 12);
    all.f[kIpName].edited = all.f[kIpUser].edited = 1;
    CHECK(ip_store_fields(&all, set, &len) == 1 && rf_count(set) == 2, "stored");
    CHECK(ip_store_fields(&all, set, &len) == 0, "the same again changes nothing");
    CHECK(rf_find(set, len, P("MailAccount"), 11, &r) >= 0 && r.data_len == 17 && r.data[0] == 16 &&
              memcmp(r.data + 1, "ann@mail.example", 16) == 0,
          "account");
    ip_load_fields(set, len, &back);
    CHECK(back.f[kIpName].len == 3 && back.f[kIpUser].len == 3 && back.f[kIpIncoming].len == 12, "loaded");
    back.f[kIpName].len = 0;
    back.f[kIpName].edited = 1;
    CHECK(ip_store_fields(&back, set, &len) == 1 && rf_count(set) == 1, "an empty value removes the key");
    ip_new_name(name, 12);
    CHECK(name[0] == 14 && memcmp(name + 1, "My Settings 12", 14) == 0, "set name");
    CHECK(ip_hit_tab(13, 113) == 0 && ip_hit_tab(411, 131) == 4 && ip_hit_tab(412, 113) == -1, "tabs");
    CHECK(ip_hit_popup(171, 60) == 0 && ip_hit_popup(171, 84) == 1 && ip_hit_popup(160, 60) == -1, "pop-ups");
    CHECK(ip_hit_field(kIpTabPersonal, 200, 150) == kIpName && ip_hit_field(kIpTabMail, 200, 210) == kIpOutgoing,
          "fields");
}

int main(void)
{
    records();
    library();
    panel();
    printf(failures ? "%d failures\n" : "InternetConfig: all checks passed\n", failures);
    return failures != 0;
}
