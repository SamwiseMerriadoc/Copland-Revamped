/*
 * test_sound_family_interface.c - the messages the "SoundFPI" library sends and the settings it keeps.
 * SendMessageSync and the registry calls are stand-ins here; no sound family and no emulator needed.
 */
#include <stdio.h>
#include <string.h>

#include "sound_family.h"
#include "sound_input_driver.h"

typedef struct { uint32_t w[4]; } RegEntryID;

static struct { uint32_t object, type, size, m[7]; } g_sent[16];
static int g_count, g_debugger, g_bad;
static int32_t g_send_result;
static struct { char name[24]; uint32_t value; int used; } g_prop[4];

void DebugStr(const uint8_t *message) { (void)message; g_debugger++; }

int32_t SendMessageSync(uint32_t object, uint32_t type, const void *message, uint32_t size, void *reply,
                        uint32_t *replySize, uint32_t options, int32_t timeout)
{
    (void)replySize;
    (void)options;
    (void)timeout;
    if (g_count < 16) {
        g_sent[g_count].object = object;
        g_sent[g_count].type = type;
        g_sent[g_count].size = size;
        memcpy(g_sent[g_count].m, message, sizeof g_sent[g_count].m);
        g_count++;
    }
    if (reply) {
        *(uint32_t *)reply = 0x5151u;
    }
    return g_send_result;
}

int32_t RegLookupEntry(const void *r, const RegEntryID *start, const char *path, RegEntryID *entry)
{
    (void)r;
    (void)start;
    memset(entry, 0, sizeof *entry);
    return strcmp(path, ":Families:family-tree:sound-family") == 0 ? 0 : -1;
}

int32_t RegGetProperty(const void *r, const RegEntryID *e, const char *name, uint32_t options, void *value,
                       uint32_t *size)
{
    (void)r;
    (void)e;
    (void)options;
    (void)size;
    *(uint32_t *)value = 0x1001Fu;
    return strcmp(name, "SoundOutObjectID") == 0 ? 0 : -1;
}

static int find(const char *name)
{
    int i;
    for (i = 0; i < 4; i++) {
        if (g_prop[i].used && strcmp(g_prop[i].name, name) == 0) {
            return i;
        }
    }
    return -1;
}

int32_t RegistryPropertyGet(const RegEntryID *e, const char *name, void *value, uint32_t *size)
{
    int i = find(name);
    (void)e;
    if (i < 0) {
        return -2539;
    }
    memcpy(value, &g_prop[i].value, 4);
    *size = 4;
    return 0;
}

int32_t RegistryPropertySet(const RegEntryID *e, const char *name, const void *value, uint32_t size)
{
    int i = find(name);
    (void)e;
    if (i < 0 || size != 4) {
        return -2539;
    }
    memcpy(&g_prop[i].value, value, 4);
    return 0;
}

int32_t RegistryPropertyCreate(const RegEntryID *e, const char *name, const void *value, uint32_t size)
{
    int i;
    (void)e;
    if (find(name) >= 0 || size != 4) {
        return -2553;
    }
    for (i = 0; i < 4; i++) {
        if (!g_prop[i].used) {
            g_prop[i].used = 1;
            snprintf(g_prop[i].name, sizeof g_prop[i].name, "%s", name);
            memcpy(&g_prop[i].value, value, 4);
            return 0;
        }
    }
    return -1;
}

#define CHECK(cond) do { if (!(cond)) { fprintf(stderr, "line %d: %s\n", __LINE__, #cond); g_bad = 1; } } while (0)

static void sent(int k, uint32_t object, uint32_t type, uint32_t w0, uint32_t w1, uint32_t w2, int line)
{
    if (k >= g_count || g_sent[k].object != object || g_sent[k].type != type || g_sent[k].size != 28 ||
        g_sent[k].m[0] != w0 || g_sent[k].m[1] != w1 || g_sent[k].m[2] != w2) {
        fprintf(stderr, "line %d: message %d is not the expected one\n", line, k);
        g_bad = 1;
    }
}
#define SENT(k, o, t, a, b, c) sent(k, o, t, a, b, c, __LINE__)

#define SET SOUND_SEL_VOLUME
#define MUT SOUND_SEL_MUTE
#define OBJ 0x1001Fu

int main(void)
{
    uint32_t p[6] = { 11, 12, 13, 14, 15, 16 }, out = 0, v = 0;

    /* the five calls */
    CHECK(SoundFamilyOpenOutput(p, 0) == -50);
    CHECK(SoundFamilyOpenOutput(p, &out) == 0 && out == 0x5151u);
    SENT(0, OBJ, 256, 0, 11, 12);
    CHECK(g_sent[0].m[6] == 16);
    CHECK(SoundFamilyCloseOutput(7) == 0 && SoundFamilyStartOutput(7) == 0 && SoundFamilyStopOutput(7) == 0);
    CHECK(SoundFamilyWriteOutput(7, 0xAAu, 0xBBu) == 0);
    SENT(1, 7, 1, 3, 0, 0);
    SENT(2, 7, 1, 4, 0, 0);
    SENT(3, 7, 1, 5, 0, 0);
    SENT(4, 7, 1, 6, 0xAAu, 0xBBu);

    /* nothing kept yet */
    CHECK(SoundFamilyGetOutputInfo(SET, &v) == 0 && v == 0x01000100u);
    CHECK(SoundFamilyGetOutputInfo(MUT, &v) == 0 && v == 0);
    CHECK(SoundFamilyGetOutputInfo(SOUND_SEL_CHANNELS, &v) == -231);
    CHECK(SoundFamilyGetOutputInfo(SET, 0) == -50);

    /* volume: kept, and unmuted */
    g_count = 0;
    CHECK(SoundFamilySetOutputInfo(SET, 0x00800080u) == 0 && g_count == 2);
    SENT(0, OBJ, 256, 1, SET, 0x00800080u);
    SENT(1, OBJ, 256, 1, MUT, 0);
    CHECK(SoundFamilyGetOutputInfo(SET, &v) == 0 && v == 0x00800080u);

    /* zero mutes; the user's mute stays off */
    g_count = 0;
    CHECK(SoundFamilySetOutputInfo(SET, 0) == 0);
    SENT(1, OBJ, 256, 1, MUT, 0x01000000u);
    CHECK(SoundFamilyGetOutputInfo(MUT, &v) == 0 && v == 0);

    /* mute while at zero, then back up: still muted */
    g_count = 0;
    CHECK(SoundFamilySetOutputInfo(MUT, 1) == 0);
    SENT(0, OBJ, 256, 1, MUT, 0x01000000u);
    g_count = 0;
    CHECK(SoundFamilySetOutputInfo(SET, 0x01000100u) == 0);
    SENT(1, OBJ, 256, 1, MUT, 0x01000000u);
    CHECK(SoundFamilyGetOutputInfo(MUT, &v) == 0 && v == 1);

    /* unmute at zero volume keeps the output muted */
    CHECK(SoundFamilySetOutputInfo(SET, 0) == 0);
    g_count = 0;
    CHECK(SoundFamilySetOutputInfo(MUT, 0) == 0);
    SENT(0, OBJ, 256, 1, MUT, 0x01000000u);
    CHECK(SoundFamilyGetOutputInfo(MUT, &v) == 0 && v == 0);

    /* alignment of the byte and halfword settings */
    g_count = 0;
    CHECK(SoundFamilySetOutputInfo(SOUND_SEL_CHANNELS, 2) == 0);
    CHECK(SoundFamilySetOutputInfo(SOUND_SEL_SAMPLE_SIZE, 16) == 0);
    CHECK(SoundFamilySetOutputInfo(SOUND_SEL_SPEAKER_MUTE, 1) == 0);
    SENT(0, OBJ, 256, 1, SOUND_SEL_CHANNELS, 0x00020000u);
    SENT(1, OBJ, 256, 1, SOUND_SEL_SAMPLE_SIZE, 0x00100000u);
    SENT(2, OBJ, 256, 1, SOUND_SEL_SPEAKER_MUTE, 0x01000000u);
    CHECK(g_debugger == 0);

    /* a refused setting is returned, not kept, and is no debugger stop */
    g_send_result = -231;
    CHECK(SoundFamilySetOutputInfo(SET, 0x00400040u) == -231);
    CHECK(SoundFamilyGetOutputInfo(SET, &v) == 0 && v == 0);
    CHECK(g_debugger == 0);
    CHECK(SoundFamilyStopOutput(7) == -231 && g_debugger == 1);
    /* sound input: word 0 = 7, the request, its five words; the sender's reply room is passed on */
    {
        static const uint32_t words[5] = { 21, 22, 23, 24, 25 };
        uint32_t room = 4096;

        g_count = 0;
        g_send_result = 0;
        CHECK(SoundFamilyRecord(SOUND_RECORD_START, words, 0, 0) == 0);
        SENT(0, OBJ, 256, 7, SOUND_RECORD_START, 21);
        CHECK(g_sent[0].m[3] == 22 && g_sent[0].m[6] == 25);
        CHECK(SoundFamilyRecord(SOUND_RECORD_PROBE, 0, 0, 0) == 0);
        SENT(1, OBJ, 256, 7, SOUND_RECORD_PROBE, 0);
        CHECK(g_sent[1].m[6] == 0);
        g_send_result = 38; /* a plug-in that does not know the request */
        CHECK(SoundFamilyRecord(SOUND_RECORD_OPEN, 0, &v, &room) == 38);
        CHECK(v == 0x5151u);
    }
    return g_bad;
}
