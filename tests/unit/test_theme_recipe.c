/* Host test of theme_recipe.h: the shared theme file. Writing and reading back, the three line ends, every
 * refusal, truncation and damage in exactly sized heap buffers. Asset-free (rule 17). */
#include "../../source/copland/system/theme_recipe.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static long g_checks, g_failures;

#define CHECK(x) \
    do { \
        g_checks++; \
        if (!(x)) { \
            g_failures++; \
            if (g_failures < 30) \
                fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #x); \
        } \
    } while (0)

static const char kGood[] = "Theming Studio Theme 1\rname=My Theme \xD2x\xD3\rbase=Default Theme\r"
                            "basesum=0123ABcd\rwindows=CC7712340001\rhighlights=original\r"
                            "text=00000000FFFF\rstrength=55\r";

/* Parses n bytes from a buffer of exactly n. */
static int parse(const char *s, long n, TpRecipe *r)
{
    char *p = calloc(n > 0 ? (size_t)n : 1, 1);
    if (n > 0)
        memcpy(p, s, (size_t)n);
    int ok = tp_parse(p, n, r);
    free(p);
    return ok;
}

static int accepts(const char *s)
{
    TpRecipe r;
    return parse(s, (long)strlen(s), &r);
}

/* kGood with its first `from` replaced by `to`. */
static int with(const char *from, const char *to)
{
    char out[2048];
    const char *at = strstr(kGood, from);
    CHECK(at != NULL);
    if (!at)
        return -1;
    snprintf(out, sizeof out, "%.*s%s%s", (int)(at - kGood), kGood, to, at + strlen(from));
    return accepts(out);
}

static int same(const TpRecipe *a, const TpRecipe *b)
{
    if (strcmp(a->name, b->name) || strcmp(a->base, b->base) || a->name_len != b->name_len ||
        a->base_len != b->base_len || a->basesum != b->basesum || a->strength != b->strength)
        return 0;
    for (int i = 0; i < kTpParts; i++)
        if (a->set[i] != b->set[i] || a->color[i].r != b->color[i].r || a->color[i].g != b->color[i].g ||
            a->color[i].b != b->color[i].b)
            return 0;
    return 1;
}

static void test_read(void)
{
    TpRecipe r, again;
    CHECK(parse(kGood, (long)strlen(kGood), &r));
    CHECK(strcmp(r.name, "My Theme \xD2x\xD3") == 0 && r.name_len == 12);
    CHECK(strcmp(r.base, "Default Theme") == 0 && r.basesum == 0x0123ABCDu && r.strength == 55);
    CHECK(r.set[0] && !r.set[1] && r.set[2]);
    CHECK(r.color[0].r == 0xCC77 && r.color[0].g == 0x1234 && r.color[0].b == 1);
    CHECK(r.color[2].r == 0 && r.color[2].g == 0 && r.color[2].b == 0xFFFF);
    TrScheme s = tp_scheme(&r);
    CHECK(s.parts == (kTrWindows | kTrText) && s.strength == 55 && s.windows.g == 0x1234 && s.text.b == 0xFFFF);

    /* what is written is read back the same, and written the same */
    char out[kTpMax], twice[kTpMax];
    int n = tp_write(&r, out);
    CHECK(n > 0 && n < kTpMax && out[n - 1] == '\r' && !memchr(out, '\n', (size_t)n));
    CHECK(parse(out, n, &again) && same(&r, &again));
    CHECK(tp_write(&again, twice) == n && memcmp(out, twice, (size_t)n) == 0);
    for (int strength = 0; strength <= 100; strength++) {
        r.strength = strength;
        n = tp_write(&r, out);
        CHECK(n > 0 && parse(out, n, &again) && again.strength == strength);
    }
    r.strength = 101;
    CHECK(tp_write(&r, out) == -1);
    r.strength = 100;
    r.name_len = 0;
    CHECK(tp_write(&r, out) == -1);
    r.name_len = 3;
    memcpy(r.name, "a:b", 4);
    CHECK(tp_write(&r, out) == -1);

    /* LF, CRLF, and no end after the last line */
    char other[1024];
    int m = 0;
    for (const char *p = kGood; *p; p++)
        other[m++] = *p == '\r' ? '\n' : *p;
    CHECK(parse(other, m, &again) && again.strength == 55);
    m = 0;
    for (const char *p = kGood; *p; p++) {
        other[m++] = *p;
        if (*p == '\r')
            other[m++] = '\n';
    }
    CHECK(parse(other, m, &again) && again.strength == 55);
    CHECK(parse(kGood, (long)strlen(kGood) - 1, &again));
}

static void test_refusals(void)
{
    CHECK(accepts(kGood));
    CHECK(!accepts(""));
    CHECK(!accepts(TP_FIRST_LINE));
    CHECK(with("Theme 1", "Theme 2") == 0);
    CHECK(with("Theming", " Theming") == 0);
    CHECK(with("Theme 1\r", "Theme 1 \r") == 0);
    CHECK(with("name=My Theme \xD2x\xD3\r", "") == 0);             /* missing */
    CHECK(with("strength=55\r", "") == 0);
    CHECK(with("strength=55\r", "strength=55\rstrength=55\r") == 0); /* repeated */
    CHECK(with("strength=55\r", "strength=55\rsize=1\r") == 0);      /* unknown */
    CHECK(with("strength=55\r", "strength=55\r\r") == 0);            /* an empty line */
    CHECK(with("base=", "base ") == 0);
    CHECK(with("base=", "Base=") == 0);
    CHECK(with("base=", "bas=") == 0);
    CHECK(with("base=", "bases=") == 0);
    CHECK(with("base=Default Theme", "base=") == 0);
    CHECK(with("base=Default Theme", "base=:Default") == 0);
    CHECK(with("base=Default Theme", "base=a\tb") == 0);
    CHECK(with("base=Default Theme", "base=a\x7F") == 0);
    CHECK(with("base=Default Theme", "base=1234567890123456789012345678901") == 1);
    CHECK(with("base=Default Theme", "base=12345678901234567890123456789012") == 0);
    CHECK(with("0123ABcd", "123ABcd") == 0);
    CHECK(with("0123ABcd", "0123ABcde") == 0);
    CHECK(with("0123ABcd", "0123ABcg") == 0);
    CHECK(with("CC7712340001", "CC771234000") == 0);
    CHECK(with("CC7712340001", "CC77123400011") == 0);
    CHECK(with("CC7712340001", "CC771234000G") == 0);
    CHECK(with("CC7712340001", "Original") == 0);
    CHECK(with("=original", "=originals") == 0);
    CHECK(with("strength=55", "strength=101") == 0);
    CHECK(with("strength=55", "strength=-1") == 0);
    CHECK(with("strength=55", "strength= 5") == 0);
    CHECK(with("strength=55", "strength=") == 0);
    CHECK(with("strength=55", "strength=0055") == 0);
    CHECK(with("strength=55", "strength=100") == 1);
    /* a byte 0 is a control character, and the length decides, not a 0 */
    TpRecipe r;
    char copy[sizeof kGood];
    memcpy(copy, kGood, sizeof kGood);
    CHECK(!parse(copy, (long)sizeof kGood, &r));
    /* more than 1 KB */
    static char big[2000];
    memset(big, 0, sizeof big);
    memcpy(big, kGood, sizeof kGood - 1);
    CHECK(!parse(big, kTpMax + 1, &r));
}

static void test_damage(void)
{
    long n = (long)strlen(kGood), accepted = 0;
    TpRecipe r;
    for (long len = 0; len < n - 1; len++)
        CHECK(!parse(kGood, len, &r) || len > n - 12); /* only a cut within the last value can still read */
    static char copy[sizeof kGood];
    for (long i = 0; i < n; i++)
        for (int v = 0; v < 256; v++) {
            memcpy(copy, kGood, sizeof kGood);
            copy[i] = (char)v;
            if (parse(copy, n, &r)) {
                accepted++;
                CHECK(tp_name_ok(r.name, r.name_len) && tp_name_ok(r.base, r.base_len) && r.strength <= 100);
            }
        }
    printf("damaged: %ld accepted as another theme\n", accepted);
}

int main(void)
{
    CHECK(tp_crc32((const uint8_t *)"123456789", 9) == 0xCBF43926u);
    CHECK(tp_crc32((const uint8_t *)"", 0) == 0);
    test_read();
    test_refusals();
    test_damage();
    printf("theme_recipe: %ld checks, %ld failures\n", g_checks, g_failures);
    return g_failures ? 1 : 0;
}
