/*
 * Host test of what "Numbers" decides, writes and draws (source/copland/system/numbers_logic.h and
 * numbers_intl.h): the formats, the preferences file (missing, damaged, cut, round trip), the writing of
 * 'itl0' and 'itl4' against a fake Resource Manager (every call failing, unknown and short resources, the
 * bytes that must stay), the keys, hit testing and the window. The resources are made here; no Apple data.
 *
 * Not run by ctest:
 *   test_numbers_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include <stdlib.h>

#include "small_panel_preview.h"
#include "../../source/copland/system/numbers_logic.h"

/* ---- the Toolbox, as the writer sees it: one file, the system's read-only copy of it and our own ----
 *
 * "Disk" is what the file holds. Each call that can fail has a number, in the order it is made: call number
 * gFailAt fails, and with gFailOn all calls after it too. Closing flushes a resource marked changed, as the
 * Resource Manager does. After every change of the disk the two resources are kept, as a power cut there
 * would leave them. */
typedef char **Handle;
typedef int16_t OSErr;
typedef struct { uint8_t bytes[70]; } FSSpec;

enum { kPartsAt = 80, kItl4Bytes = 200, kShared = 5, kOwn = 10, kBefore = 2, kCuts = 16 };

static uint8_t gDisk0[64], gDisk4[kItl4Bytes];
static uint8_t gMem0[64], gMem4[kItl4Bytes], gSys0[64];
static char *gPtr0, *gPtr4, *gSysPtr;
static int32_t gSize0, gSize4, gDiskSize0, gDiskSize4;
static int gDirty0, gDirty4, gPinned, gNoResource0, gNoResource4, gNoShared, gSameRefnum, gWrongHome;
static int gOpen, gCurrent, gResErr, gCall, gFailAt, gFailOn, gWrites, gCutCount;
static uint8_t gCut0[kCuts][32], gCut4[kCuts][kItl4Bytes];

static int fails(void)
{
    gCall++;
    return gFailAt && (gFailOn ? gCall >= gFailAt : gCall == gFailAt);
}

static void cut(void)
{
    if (gCutCount < kCuts) {
        memcpy(gCut0[gCutCount], gDisk0, 32);
        memcpy(gCut4[gCutCount], gDisk4, kItl4Bytes);
        gCutCount++;
    }
}

static OSErr FindFolder(int16_t vol, uint32_t type, int create, int16_t *vref, int32_t *dir)
{
    CHECK(vol == (int16_t)-32768 && type == 0x6D616373u && !create);
    *vref = -1;
    *dir = 100;
    return fails() ? -43 : 0;
}

static OSErr FSMakeFSSpec(int16_t vref, int32_t dir, const uint8_t *name, FSSpec *spec)
{
    CHECK(vref == -1 && dir == 100 && name[0] == 32 && !memcmp(name + 1, ":Locales:International Resources", 32));
    (void)spec;
    return fails() ? -43 : 0;
}

static int32_t FSSpecGetFSObjectRef(const FSSpec *spec, void **object)
{
    static int the_file;
    (void)spec;
    if (fails())
        return -43;
    *object = &the_file;
    return 0;
}

static Handle GetIntlResource(int16_t id)
{
    CHECK(id == 0);
    return gNoShared ? 0 : &gSysPtr;
}

static int16_t CurResFile(void) { return (int16_t)gCurrent; }
static void UseResFile(int16_t ref) { gCurrent = ref; }

static int32_t RMOpenResFile(void *object, uint32_t permission, uint8_t load, int16_t *ref)
{
    CHECK(object && permission == 101 && load && !gOpen);
    if (fails())
        return -49;
    if (gSameRefnum) {
        *ref = kShared;
    } else {
        *ref = kOwn;
        gOpen = 1;
        gDirty0 = gDirty4 = 0;
    }
    gCurrent = *ref;
    return 0;
}

static void load0(void)
{
    memcpy(gMem0, gDisk0, sizeof gMem0);
    gPtr0 = (char *)gMem0;
    gSize0 = gDiskSize0;
}

static void load4(void)
{
    memcpy(gMem4, gDisk4, sizeof gMem4);
    gPtr4 = (char *)gMem4;
    gSize4 = gDiskSize4;
}

static Handle Get1Resource(uint32_t type, int16_t id)
{
    CHECK(gOpen && gCurrent == kOwn && id == 0);
    if (type == 0x69746C30u) {
        if (fails() || gNoResource0)
            return 0;
        load0();
        return &gPtr0;
    }
    CHECK(type == 0x69746C34u);
    if (fails() || gNoResource4)
        return 0;
    load4();
    return &gPtr4;
}

static void HNoPurge(Handle h)
{
    (void)h;
    gPinned++;
}

static int16_t HomeResFile(Handle h) { return h == &gSysPtr ? kShared : gWrongHome ? kShared : kOwn; }
static int32_t GetHandleSize(Handle h) { return h == &gPtr0 ? gSize0 : gSize4; }
static int32_t GetResourceSizeOnDisk(Handle h) { return h == &gPtr0 ? gDiskSize0 : gDiskSize4; }
static int16_t ResError(void) { return (int16_t)gResErr; }

static void ChangedResource(Handle h)
{
    CHECK(gOpen && (h == &gPtr0 || h == &gPtr4));
    gResErr = fails() ? -194 : 0;
    if (!gResErr)
        *(h == &gPtr0 ? &gDirty0 : &gDirty4) = 1;
}

static void flush(Handle h)
{
    if (h == &gPtr0 && gDirty0) {
        memcpy(gDisk0, gMem0, sizeof gDisk0);
        gDirty0 = 0;
        cut();
    } else if (h == &gPtr4 && gDirty4) {
        memcpy(gDisk4, gMem4, sizeof gDisk4);
        gDirty4 = 0;
        cut();
    }
}

static void WriteResource(Handle h)
{
    CHECK(gOpen);
    gResErr = fails() ? -34 : 0;
    if (!gResErr) {
        gWrites++;
        flush(h);
    }
}

static void UpdateResFile(int16_t ref)
{
    CHECK(gOpen && ref == kOwn); /* never the system's refnum */
    gResErr = fails() ? -34 : 0;
}

static void ReleaseResource(Handle h)
{
    CHECK(gOpen);
    if (h == &gPtr0)
        gDirty0 = 0, gPtr0 = 0;
    else
        gDirty4 = 0, gPtr4 = 0;
}

static void CloseResFile(int16_t ref)
{
    CHECK(gOpen && ref == kOwn);
    if (gPtr0)
        flush(&gPtr0);
    if (gPtr4)
        flush(&gPtr4);
    gOpen = 0;
}

static OSErr FlushVol(const uint8_t *name, int16_t vref)
{
    CHECK(!name && vref == -1);
    return 0;
}

#include "../../source/copland/system/numbers_intl.h"

/* A U.S. 'itl0' and a number parts table inside an 'itl4', written out by hand. */
static void make_resources(void)
{
    static const uint8_t us[32] = {'.', ',', ';', '$', 0, 0, 0xD0, 0, 0, '/', 0xFF, 0x60, ' ', 'A', 'M', 0,
                                   ' ', 'P', 'M', 0, ':', 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1};
    memset(gDisk0, 0, sizeof gDisk0);
    memcpy(gDisk0, us, sizeof us);
    memset(gDisk4, 0, sizeof gDisk4);
    gDisk4[kNfItl4PartsOffsetAt + 3] = kPartsAt;
    gDisk4[kPartsAt + 1] = 1;                          /* version */
    gDisk4[kPartsAt + 2 + 2 * 9 + 1] = ',';            /* tokThousands */
    gDisk4[kPartsAt + 2 + 2 * 13 + 1] = '.';           /* tokDecPoint */
    memcpy(gSys0, gDisk0, sizeof gSys0);
    gSysPtr = (char *)gSys0;
    gDiskSize0 = 32;
    gDiskSize4 = kItl4Bytes;
    gPinned = gNoResource0 = gNoResource4 = gNoShared = gSameRefnum = gWrongHome = 0;
    gOpen = gResErr = gCall = gFailAt = gFailOn = gWrites = gCutCount = 0;
    gCurrent = kBefore;
    gNfObject = 0;
}

static NfFormat us(void)
{
    NfFormat f;
    nf_copy(&f, &kNfPresetFormats[0]);
    return f;
}

static void test_formats(void)
{
    NfFormat f = us();
    for (int i = 0; i < kNfPresets; i++) {
        CHECK(nf_valid(&kNfPresetFormats[i]));
        CHECK(nf_choice(&kNfPresetFormats[i], i) == i);
    }
    /* French, German, Italian and Spanish: the euro (Mac Roman 0xDB) after the number, behind a space */
    for (int i = 2; i <= 5; i++) {
        const NfFormat *e = &kNfPresetFormats[i];
        CHECK(e->decimal == ',' && e->thousands == (i == 2 ? ' ' : '.') && e->after == 1);
        CHECK(e->symbol[0] == ' ' && e->symbol[1] == 0xDB && e->symbol[2] == 0);
    }
    CHECK(kNfPresetFormats[0].symbol[0] == '$' && kNfPresetFormats[1].symbol[0] == 0xA3);
    CHECK(kNfPresetFormats[6].symbol[0] == 'F' && kNfPresetFormats[7].symbol[0] == 0xB4);
    /* German, Italian and Spanish write numbers alike: the chosen one is named, not the first */
    CHECK(nf_preset(&kNfPresetFormats[5]) == 3 && nf_choice(&kNfPresetFormats[5], -1) == 3);
    CHECK(nf_choice(&kNfPresetFormats[3], 4) == 4 && nf_choice(&kNfPresetFormats[3], 5) == 5);
    CHECK(nf_choice(&kNfPresetFormats[0], 5) == 0 && nf_choice(&kNfPresetFormats[3], 8) == 3);
    f.decimal = '!';
    CHECK(nf_preset(&f) == -1 && nf_valid(&f));
    f.decimal = '5';
    CHECK(!nf_valid(&f));
    f.decimal = ',';
    CHECK(!nf_valid(&f)); /* the same as the thousands separator */
    f = us();
    f.thousands = 0;
    CHECK(nf_valid(&f));
    f.symbol[0] = 0;
    CHECK(nf_valid(&f));
    f.symbol[1] = 'x'; /* a gap */
    CHECK(!nf_valid(&f));
}

static void test_prefs(void)
{
    char buf[kSpPrefsBytes];
    NfFormat f, g;
    for (int i = 0; i < kNfPresets; i++) { /* round trip */
        int n = nf_prefs(buf, &kNfPresetFormats[i]);
        CHECK(n < kSpPrefsBytes);
        CHECK(nf_prefs_parse(buf, n, &g) && nf_same(&g, &kNfPresetFormats[i]));
    }
    f = us();
    f.decimal = 255, f.thousands = 254, f.symbol[0] = 253, f.symbol[1] = 252, f.symbol[2] = 251, f.after = 1;
    int n = nf_prefs(buf, &f);
    CHECK(n < kSpPrefsBytes && nf_prefs_parse(buf, n, &g) && nf_same(&g, &f)); /* the longest file */
    g = us();
    CHECK(nf_prefs_parse(buf, n - 1, &g) && nf_same(&g, &f)); /* only the last line end is missing */
    g = us();
    for (int cut = 0; cut < n - 1; cut++) /* every shorter file is refused and changes nothing */
        CHECK(!nf_prefs_parse(buf, cut, &g) && nf_preset(&g) == 0);
    CHECK(!nf_prefs_parse("", 0, &g));
    CHECK(!nf_prefs_parse("garbage\n\x00\xff", 10, &g));
    /* an older or foreign file: another panel's keys, or only some of ours */
    CHECK(!nf_prefs_parse("bw=1\n", 5, &g));
    static const char some[] = "decimal=44\nthousands=46\n";
    CHECK(!nf_prefs_parse(some, (int)strlen(some), &g));
    static const char *const bad[] = {
        "decimal=48\nthousands=44\nsymbol1=36\nsymbol2=0\nsymbol3=0\nafter=0\n",    /* a digit */
        "decimal=44\nthousands=44\nsymbol1=36\nsymbol2=0\nsymbol3=0\nafter=0\n",    /* both the same */
        "decimal=46\nthousands=44\nsymbol1=36\nsymbol2=0\nsymbol3=0\nafter=2\n",    /* no such place */
        "decimal=300\nthousands=44\nsymbol1=36\nsymbol2=0\nsymbol3=0\nafter=0\n",   /* no such character */
        "decimal=46\nthousands=44\nsymbol1=0\nsymbol2=36\nsymbol3=0\nafter=0\n",    /* a gap */
        "decimal=46\nthousands=44\nsymbol1=36\nsymbol2=0\nsymbol3=0\nafter=x\n",
    };
    for (size_t i = 0; i < sizeof bad / sizeof bad[0]; i++)
        CHECK(!nf_prefs_parse(bad[i], (int)strlen(bad[i]), &g) && nf_preset(&g) == 0);
}

/* What the disk holds is exactly `f` written over the original, every other byte untouched. */
static int disk_is(const NfFormat *f, const uint8_t *o0, const uint8_t *o4, int itl0, int itl4)
{
    uint8_t want0[32], want4[kItl4Bytes];
    memcpy(want0, o0, sizeof want0);
    memcpy(want4, o4, sizeof want4);
    if (itl0) {
        want0[0] = f->decimal;
        want0[1] = f->thousands;
        memcpy(want0 + 3, f->symbol, 3);
        want0[6] = (uint8_t)((want0[6] & ~0x10) | (f->after ? 0 : 0x10));
    }
    if (itl4) {
        want4[kPartsAt + 2 + 2 * 13 + 1] = f->decimal;
        if (f->thousands)
            want4[kPartsAt + 2 + 2 * 9 + 1] = f->thousands;
    }
    return !memcmp(gDisk0, want0, sizeof want0) && !memcmp(gDisk4, want4, sizeof want4);
}

static void test_resources(void)
{
    NfFormat f;
    uint8_t o0[32], o4[kItl4Bytes];
    const NfFormat *german = &kNfPresetFormats[3];

    make_resources();
    memcpy(o0, gDisk0, 32);
    memcpy(o4, gDisk4, kItl4Bytes);
    CHECK(nf_file_read(&f) == kNfOk && nf_preset(&f) == 0 && !gOpen && gCurrent == kBefore && gWrites == 0);
    CHECK(nf_file_write(german) == kNfOk && !gOpen && gCurrent == kBefore && gWrites == 2);
    CHECK(gPinned >= 2); /* both resources made unpurgeable */
    CHECK(disk_is(german, o0, o4, 1, 1));
    CHECK(gDisk0[6] == 0xC0); /* only "symbol leads" is cleared */
    CHECK(!memcmp(gSys0, o0, 32)); /* the system's own copy is not touched */
    CHECK(nf_file_read(&f) == kNfOk && nf_preset(&f) == 3);
    /* itl0 first: a cut between the two leaves the new 'itl0' with the old 'itl4' */
    CHECK(gCutCount == 2 && gCut0[0][0] == ',' && !memcmp(gCut4[0], o4, kItl4Bytes));
    CHECK(gCut0[1][0] == ',' && gCut4[1][kPartsAt + 2 + 2 * 13 + 1] == ',');
    CHECK(nf_file_write(&kNfPresetFormats[0]) == kNfOk && disk_is(&kNfPresetFormats[0], o0, o4, 0, 0));

    /* the same format again writes nothing; after a cut only the missing half is written */
    gWrites = 0;
    CHECK(nf_file_write(&kNfPresetFormats[0]) == kNfOk && gWrites == 0);
    CHECK(nf_file_write(german) == kNfOk);
    memcpy(gDisk4, o4, kItl4Bytes);
    gWrites = 0;
    CHECK(nf_file_write(german) == kNfOk && gWrites == 1 && disk_is(german, o0, o4, 1, 1));

    /* no thousands separator: 'itl4' keeps its own, but never the same as the decimal one */
    make_resources();
    f = us();
    f.thousands = 0;
    CHECK(nf_file_write(&f) == kNfOk && gDisk0[1] == 0 && gDisk4[kPartsAt + 2 + 2 * 9 + 1] == ',');
    f.decimal = ',';
    CHECK(nf_file_write(&f) == kNfOk && gDisk4[kPartsAt + 2 + 2 * 13 + 1] == ',' &&
          gDisk4[kPartsAt + 2 + 2 * 9 + 1] == '.');

    make_resources();
    f = us();
    f.decimal = '1';
    CHECK(nf_file_write(&f) == kNfKept && gCall == 0 && gWrites == 0);
}

/* Every resource form this code does not know, and every way of not getting our own refnum. */
static void test_not_expected(void)
{
    static const struct { int what, at, value; } odd[] = {
        {0, 0, 31}, {0, 0, 33}, {1, 0, 0}, {1, 0, 20}, {1, 0, kNfItl4Most + 1}, /* sizes */
        {2, 31, 0}, {2, 31, 2}, {2, 0, '7'}, {2, 1, '.'},                      /* 'itl0' */
        {3, kPartsAt + 1, 2}, {3, kNfItl4PartsOffsetAt, 0xFF}, {3, kNfItl4PartsOffsetAt + 3, 190},
        {3, kNfItl4PartsOffsetAt + 3, 4}, {3, kPartsAt + 2 + 2 * 13, 1}, {3, kPartsAt + 2 + 2 * 9 + 1, 0},
        {4, 0, 0}, {5, 0, 0}, {6, 0, 0}, {7, 31, 0}, {8, 0, 0},
    };
    NfFormat f;
    uint8_t o0[32], o4[kItl4Bytes];
    for (size_t i = 0; i < sizeof odd / sizeof odd[0]; i++) {
        make_resources();
        switch (odd[i].what) {
        case 0: gDiskSize0 = odd[i].value; break;
        case 1: gDiskSize4 = odd[i].value; break;
        case 2: gDisk0[odd[i].at] = (uint8_t)odd[i].value; break;
        case 3: gDisk4[odd[i].at] = (uint8_t)odd[i].value; break;
        case 4: gNoResource0 = 1; break;
        case 5: gNoResource4 = 1; break;
        case 6: gWrongHome = 1; break;
        case 7: gDisk0[31] = 0; gDiskSize0 = 16; break; /* damaged and short */
        default: gDisk4[kNfItl4PartsOffsetAt + 2] = 0xFF; break;
        }
        memcpy(o0, gDisk0, 32);
        memcpy(o4, gDisk4, kItl4Bytes);
        CHECK(nf_file_read(&f) == kNfNotExpected && !gOpen && gCurrent == kBefore);
        CHECK(nf_file_write(&kNfPresetFormats[3]) == kNfNotExpected && !gOpen && gCurrent == kBefore);
        CHECK(gWrites == 0 && gCutCount == 0 && !memcmp(gDisk0, o0, 32) && !memcmp(gDisk4, o4, kItl4Bytes));
    }
    make_resources();
    gSameRefnum = 1; /* the system's read-only refnum: nothing is loaded, written or closed through it */
    CHECK(nf_file_write(&kNfPresetFormats[3]) == kNfNoFile && gWrites == 0 && gCurrent == kBefore);
    make_resources();
    gNoShared = 1;
    CHECK(nf_file_write(&kNfPresetFormats[3]) == kNfOk);
}

/* Each call of a write fails in turn, alone and with all that follow. */
static void test_every_failure(void)
{
    const NfFormat *german = &kNfPresetFormats[3];
    uint8_t o0[32], o4[kItl4Bytes];
    int seen[5] = {0};

    make_resources();
    memcpy(o0, gDisk0, 32);
    memcpy(o4, gDisk4, kItl4Bytes);
    CHECK(nf_file_write(german) == kNfOk);
    int calls = gCall;
    CHECK(calls >= 14);
    for (int on = 0; on < 2; on++) {
        for (int at = 1; at <= calls; at++) {
            make_resources();
            gFailAt = at;
            gFailOn = on;
            int result = nf_file_write(german);
            CHECK(result >= kNfOk && result <= kNfInPart && !gOpen && gCurrent == kBefore);
            seen[result]++;
            if (result == kNfOk)
                CHECK(disk_is(german, o0, o4, 1, 1));
            else if (result != kNfInPart)
                CHECK(disk_is(german, o0, o4, 0, 0));
            if (!on) /* one failure alone never leaves half a change */
                CHECK(result != kNfInPart);
            for (int i = 0; i < gCutCount; i++) { /* each state on the way: each resource old or new */
                CHECK(!memcmp(gCut0[i], o0, 32) || (gCut0[i][0] == ',' && gCut0[i][1] == '.' && gCut0[i][3] == ' ' && gCut0[i][4] == 0xDB));
                CHECK(!memcmp(gCut4[i], o4, kItl4Bytes) || (gCut4[i][kPartsAt + 2 + 2 * 13 + 1] == ',' &&
                                                            gCut4[i][kPartsAt + 2 + 2 * 9 + 1] == '.'));
            }
        }
    }
    CHECK(seen[kNfNoFile] && seen[kNfKept] && seen[kNfInPart] && seen[kNfNotExpected]);
}

static void test_keys(void)
{
    NfFormat f = us();
    int fresh = 1;
    CHECK(nf_key(&f, kNfDecimal, ',', &fresh) == 1 && f.decimal == ',' && f.thousands == '.'); /* swapped */
    CHECK(nf_key(&f, kNfDecimal, ',', &fresh) == 0);
    CHECK(nf_key(&f, kNfThousands, ' ', &fresh) == 1 && f.thousands == ' ');
    CHECK(nf_key(&f, kNfThousands, 8, &fresh) == 1 && f.thousands == 0);
    CHECK(nf_key(&f, kNfThousands, ',', &fresh) == -1 && f.thousands == 0); /* the decimal one, nothing to swap */
    CHECK(nf_key(&f, kNfDecimal, 8, &fresh) == 0);
    CHECK(nf_key(&f, kNfDecimal, '7', &fresh) == -1);
    CHECK(nf_key(&f, kNfDecimal, 9, &fresh) == 0 && nf_key(&f, kNfDecimal, 0x1C, &fresh) == 0);
    CHECK(f.decimal == ',' && nf_valid(&f));
    fresh = 1;
    CHECK(nf_key(&f, kNfSymbol, 'k', &fresh) == 1 && f.symbol[0] == 'k' && f.symbol[1] == 0 && !fresh);
    CHECK(nf_key(&f, kNfSymbol, 'r', &fresh) == 1 && nf_symbol_length(&f) == 2);
    CHECK(nf_key(&f, kNfSymbol, '.', &fresh) == 1 && nf_symbol_length(&f) == 3);
    CHECK(nf_key(&f, kNfSymbol, 'x', &fresh) == -1 && nf_symbol_length(&f) == 3);
    CHECK(nf_key(&f, kNfSymbol, 8, &fresh) == 1 && nf_symbol_length(&f) == 2);
    fresh = 1;
    CHECK(nf_key(&f, kNfSymbol, 8, &fresh) == 1 && nf_symbol_length(&f) == 0 && nf_valid(&f));
    CHECK(nf_key(&f, kNfSymbol, 8, &fresh) == 0);
}

static void test_sample_hits_window(void)
{
    char s[16];
    NfFormat f = us();
    nf_sample(s, &f);
    CHECK(strcmp(s, "$1,234.56") == 0);
    nf_sample(s, &kNfPresetFormats[3]);
    CHECK(strcmp(s, "1.234,56 \xDB") == 0);
    f.thousands = 0;
    f.symbol[0] = 0;
    nf_sample(s, &f);
    CHECK(strcmp(s, "1234.56") == 0);

    CHECK(nf_hit(kNfPopLeft, kNfPopTop) == kNfRegion && nf_hit(kNfPopRight, kNfPopTop) == -1);
    for (int i = 0; i < kNfFields; i++)
        CHECK(nf_hit(kNfFieldLeft, kNfFieldTop[i]) == i &&
              nf_hit(kNfFieldRight - 1, kNfFieldTop[i] + kNfFieldHigh - 1) == i);
    CHECK(nf_hit(30, 184) == kNfBefore && nf_hit(180, 184) == kNfAfter && nf_hit(300, 250) == -1);

    f = us();
    reset_drawn(kNfHeight);
    nf_draw_window(&f, kNfDecimal, kNfNoteNewPrograms);
    CHECK(gOutside == 0);
    CHECK(strcmp(gWords, "Numbers\nNumber Format:\nSeparators\nDecimal:\nThousands:\nCurrency\nSymbol:\nSample\n"
                         "U.S.\n.\n,\n$\nBefore number\nAfter number\n$1,234.56\n"
                         "A new format is used by programs you open from now on.\n\n") == 0);
    CHECK(gDots == 1 && gDotLeft == kNfBeforeRadio.left);
    nf_copy(&f, &kNfPresetFormats[4]);
    nf_chosen = 4; /* the pop-up names what was chosen */
    reset_drawn(kNfHeight);
    nf_draw_window(&f, kNfSymbol, kNfNoteNewPrograms);
    CHECK(gOutside == 0 && strstr(gWords, "\nItalian\n"));
    nf_chosen = -1;
    f = us();
    f.decimal = '!';
    f.after = 1;
    reset_drawn(kNfHeight);
    nf_draw_window(&f, kNfSymbol, kNfNoteNewPrograms);
    CHECK(gOutside == 0 && strstr(gWords, "\nCustom\n") && strstr(gWords, "\n1,234!56$\n"));
    CHECK(gDots == 1 && gDotLeft == kNfAfterRadio.left);
    reset_drawn(kNfHeight); /* without the system's resource: greyed, no choice, no sample */
    nf_draw_window(0, kNfDecimal, kNfNoteNotExpected);
    CHECK(gOutside == 0 && gDots == 0 && !strstr(gWords, "234"));
    CHECK(strstr(gWords, "is not in the expected form.\nNothing can be changed.\n"));
    for (int i = 0; i < kNfNotes; i++) {
        reset_drawn(kNfHeight);
        nf_draw_note(i);
        CHECK(gOutside == 0);
    }
}

int main(int argc, char **argv)
{
    if (argc >= 4 && strcmp(argv[1], "--mvg") == 0) {
        NfFormat f = us();
        if (!preview_open(argv[2], argv[3], kNfHeight))
            return 1;
        nf_draw_window(&f, kNfDecimal, kNfNoteNewPrograms);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_formats();
    test_prefs();
    test_resources();
    test_not_expected();
    test_every_failure();
    test_keys();
    test_sample_hits_window();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
