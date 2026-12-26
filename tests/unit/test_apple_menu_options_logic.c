/* What "AppleMenuOptions" and its control panel decide apart from the Toolbox: preferences text, counts, names
 * of the recent entries, "the item is gone", and the typed number of a count field. Asset-free. */
#include <stdio.h>
#include <string.h>

#include "apple_menu_options_panel_logic.h"

static int failures;

#define CHECK(c)                                                  \
    do {                                                          \
        if (!(c)) {                                               \
            fprintf(stderr, "FAIL line %d: %s\n", __LINE__, #c); \
            failures++;                                           \
        }                                                         \
    } while (0)

static void pascal_of(uint8_t *out, const char *s)
{
    size_t n = strlen(s);
    out[0] = (uint8_t)n;
    memcpy(out + 1, s, n);
}

static void test_prefs(void)
{
    static const char some[] = "remember=0\rapps=250\rdocs=3\rsubmenus=7\r";
    AMOOptions o, back;
    char buf[kAmoPrefsMax];
    int n;

    amo_prefs_parse("", 0, &o);
    CHECK(o.submenus == 1 && o.remember == 1);
    CHECK(o.n_documents == 10 && o.n_applications == 10 && o.n_servers == 10);
    amo_prefs_parse(some, (int)(sizeof some - 1), &o);
    CHECK(o.remember == 0 && o.n_applications == kAmoMaxCount && o.n_documents == 3 && o.submenus == 1);
    o.submenus = 0;
    o.n_servers = 0;
    o.n_documents = o.n_applications = 99;
    n = amo_prefs_format(buf, &o);
    CHECK(n > 0 && n <= kAmoPrefsMax);
    amo_prefs_parse(buf, n, &back);
    CHECK(am_state(&back) == am_state(&o));
    CHECK(amo_clamp(-4) == 0 && amo_clamp(100) == 99);
}

static void test_names(void)
{
    static const uint8_t prefs[] = AMO_PREFS_NAME;
    uint8_t base[64], out[64], other[64];

    CHECK(prefs[0] == sizeof prefs - 2 && prefs[0] <= kAmoNameBytes);
    pascal_of(base, "Read Me");
    amo_entry_name(out, base, 1);
    CHECK(amo_same_name(out, base));
    amo_entry_name(out, base, 2);
    pascal_of(other, "read me 2");
    CHECK(amo_same_name(out, other));
    pascal_of(base, "A name of exactly thirty-one ch");
    CHECK(base[0] == 31);
    amo_entry_name(out, base, 12);
    CHECK(out[0] == 31 && memcmp(out + 29, " 12", 3) == 0 && memcmp(out + 1, base + 1, 28) == 0);
    CHECK(!amo_same_name(out, base));
    CHECK(amo_is_program(0x4150504Cu) && !amo_is_program(0x54455854u));
    CHECK(amo_is_gone(-43) && amo_is_gone(-35) && amo_is_gone(-120) && amo_is_gone(-128));
    CHECK(!amo_is_gone(0) && !amo_is_gone(-108) && !amo_is_gone(-47));
}

static void test_edit(void)
{
    AmEdit e;

    e.field = -1;
    CHECK(!am_edit_key(&e, '5') && am_edit_result(&e) == -1);
    am_edit_start(&e, kAmFieldDocs, 10);
    CHECK(am_edit_result(&e) == 10);
    CHECK(am_edit_key(&e, '4') && am_edit_result(&e) == 4);
    CHECK(am_edit_key(&e, '2') && am_edit_result(&e) == 42);
    CHECK(!am_edit_key(&e, '7') && am_edit_result(&e) == 42);
    CHECK(am_edit_key(&e, 8) && am_edit_result(&e) == 4);
    CHECK(am_edit_key(&e, 8) && am_edit_result(&e) == -1);
    CHECK(!am_edit_key(&e, 'x'));
    CHECK(am_field_at(kAmFieldLeft, kAmFieldTop[0]) == kAmFieldDocs);
    CHECK(am_field_at(kAmFieldLeft, kAmFieldTop[1]) == kAmFieldApps);
    CHECK(am_field_at(kAmFieldLeft, kAmFieldTop[2]) == -1); /* servers: greyed */
}

int main(void)
{
    test_prefs();
    test_names();
    test_edit();
    if (failures != 0)
        return 1;
    printf("apple menu options logic: OK\n");
    return 0;
}
