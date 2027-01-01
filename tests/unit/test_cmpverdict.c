/* test_cmpverdict.c — CTest: the comparison harness's scenario parser and verdict rules (cmpscen.c,
 * cmpverdict.c). Asset-free. */
#include <coplandhost/cmpscen.h>
#include <coplandhost/cmpverdict.h>

#include <stdio.h>
#include <string.h>

static int failures;

static void check(int ok, const char *what, int line)
{
    if (!ok) {
        fprintf(stderr, "FAIL line %d: %s\n", line, what);
        failures++;
    }
}
#define CHECK(x) check((x) != 0, #x, __LINE__)

/* a shot's answer is written in its name: alert_* has the Stop alert, gone_* is missing, bad_* unreadable */
static int shot(void *user, const char *file)
{
    (void)user;
    return strncmp(file, "alert", 5) == 0 ? 1 : strncmp(file, "gone", 4) == 0 ? -1
                                             : strncmp(file, "bad", 3) == 0   ? -2
                                                                              : 0;
}

/* a stored file: "has..." holds the text, "lost..." does not */
static int find(void *user, const char *macbinary, const char *text)
{
    (void)user;
    (void)text;
    return strncmp(macbinary, "has", 3) == 0 ? 1 : strncmp(macbinary, "lost", 4) == 0 ? 0 : -1;
}

static const char *contains_text; /* the recipe's, for the entries below */

static void verdict(const char *key, const char *machine, const char *entry, ch_cmp_result want,
                    const char *reasons, int line)
{
    char err[128];
    cj_value *v = cj_parse(entry, strlen(entry), err, sizeof err);
    ch_cmp_verdict got;
    ch_buf why;
    check(v != NULL, "the entry parses", line);
    ch_buf_init(&why);
    check(ch_cmp_program_verdict(key, v, contains_text, machine, shot, find, NULL, &got) == 0, "no unreadable shot", line);
    ch_cmp_reasons(&got, &why);
    ch_buf_u8(&why, 0);
    check(got.result == want, ch_cmp_result_names[got.result], line);
    check(strcmp((const char *)why.p, reasons) == 0, (const char *)why.p, line);
    ch_cmp_verdict_free(&got);
    ch_buf_free(&why);
    cj_free(v);
}

#define BOOT "{\"step\":\"boot\",\"booted\":true}"
#define ENTRY(steps) "{\"completed\":true,\"steps\":[" steps "]}"

static void test_verdict(void)
{
    char err[128];
    ch_cmp_verdict got;
    cj_value *v;
    verdict("cw", "copland_pm7500", ENTRY(BOOT ",{\"step\":\"cw:shot:a\"}"), CH_CMP_PASS, "", __LINE__);
    verdict("cw", "refppc", ENTRY("{\"step\":\"boot\"}"), CH_CMP_PASS, "", __LINE__);
    verdict("cw", "copland_pm7500", ENTRY("{\"step\":\"boot\",\"booted\":false}"), CH_CMP_INVALID,
            "no successful boot recorded", __LINE__);
    verdict("cw", "ref68k", "{\"completed\":false,\"steps\":[],\"error\":\"x\"}", CH_CMP_INVALID,
            "did not complete: x", __LINE__);
    verdict("cw", "ref68k", "{}", CH_CMP_INVALID, "did not complete: no error recorded", __LINE__);
    verdict("cw", "copland_pm7500",
            ENTRY(BOOT ",{\"step\":\"cw:key:a\",\"task_halts\":2,\"notable\":[{\"msg\":\"Unhandled x\","
                       "\"count\":3},{\"msg\":\"Assert\",\"count\":9}]},{\"step\":\"alert:shot:a\"},"
                       "{\"step\":\"gone:shot:b\"}"),
            CH_CMP_FAIL,
            "2 task halts; 3 unhandled-exception nub messages; Stop alert on ['alert_a.png']; "
            "screenshots missing: ['gone_b.png']",
            __LINE__);
    /* files a recipe asks for: an error, or none found, and the test did not happen */
    verdict("cw", "ref68k", "{\"completed\":true,\"steps\":[],\"extract_error\":\"x\"}", CH_CMP_INVALID,
            "files not read back: x", __LINE__);
    verdict("cw", "ref68k", "{\"completed\":true,\"steps\":[],\"files\":[]}", CH_CMP_INVALID,
            "none of the files asked for is on the disk", __LINE__);
    verdict("cw", "ref68k", "{\"completed\":true,\"steps\":[],\"files\":[{}]}", CH_CMP_PASS, "", __LINE__);
    /* a 'contains' text: a file that lacks it fails, and records that never looked for it do not count */
    contains_text = "round trip";
#define FILES(marks) "{\"completed\":true,\"steps\":[],\"files\":[{\"markers\":{}}," marks "]}"
    verdict("hc", "ref68k", FILES("{\"markers\":{\"round trip\":false}}"), CH_CMP_FAIL,
            "no extracted file holds 'round trip'", __LINE__);
    verdict("hc", "ref68k", FILES("{\"markers\":{\"round trip\":true}}"), CH_CMP_PASS, "", __LINE__);
    verdict("hc", "ref68k", FILES("{}"), CH_CMP_INVALID, "the files were not searched for 'round trip'", __LINE__);
    verdict("hc", "ref68k", "{\"completed\":true,\"steps\":[],\"files\":[]}", CH_CMP_INVALID,
            "none of the files asked for is on the disk", __LINE__);
    /* "^text": every file begins with it; without "^" one file is enough */
    contains_text = "^Log 1.";
    verdict("gp", "ref68k", FILES("{\"markers\":{\"^Log 1.\":true}},{\"markers\":{\"^Log 1.\":false}}"), CH_CMP_FAIL,
            "not every extracted file begins with 'Log 1.'", __LINE__);
    /* a stored run: a record without an answer is searched now */
    verdict("gp", "ref68k", FILES("{\"macbinary\":\"has\"},{\"macbinary\":\"has2\"}"), CH_CMP_PASS, "", __LINE__);
    verdict("gp", "ref68k", FILES("{\"macbinary\":\"has\"},{\"macbinary\":\"lost\"}"), CH_CMP_FAIL,
            "not every extracted file begins with 'Log 1.'", __LINE__);
    verdict("gp", "ref68k", FILES("{\"macbinary\":\"gone\"}"), CH_CMP_INVALID,
            "the files were not searched for 'Log 1.'", __LINE__);
    contains_text = NULL;
    /* BusErrProbe is meant to crash */
    /* a Stop alert the recipe expects: it passes with the alert and fails without it */
    verdict("find", "copland_pm7500", ENTRY(BOOT ",{\"step\":\"alert:shot:expected_stop\"}"), CH_CMP_PASS, "", __LINE__);
    verdict("find", "copland_pm7500", ENTRY(BOOT ",{\"step\":\"ok:shot:expected_stop\"}"), CH_CMP_FAIL,
            "expected Stop alert missing on ok_expected_stop.png", __LINE__);
    verdict("bep", "refppc", ENTRY("{\"step\":\"alert:shot:a\",\"task_halts\":1}"), CH_CMP_PASS, "",
            __LINE__);
    verdict("bep_cw", "refppc", ENTRY("{\"step\":\"ok:shot:a\"}"), CH_CMP_FAIL,
            "expected crash alert never appeared", __LINE__);
    verdict("bep", "refppc", ENTRY("{\"step\":\"gone:shot:a\"}"), CH_CMP_INVALID,
            "screenshots missing: ['gone_a.png']", __LINE__);

    v = cj_parse(ENTRY("{\"step\":\"bad:shot:a\"}"), strlen(ENTRY("{\"step\":\"bad:shot:a\"}")), err,
                 sizeof err);
    CHECK(ch_cmp_program_verdict("cw", v, NULL, "refppc", shot, NULL, NULL, &got) == -1);
    ch_cmp_verdict_free(&got);
    cj_free(v);
}

static int parse(ch_cmp_scen *s, const char *text)
{
    char err[128];
    return ch_cmp_scen_parse(s, text, strlen(text), err, sizeof err);
}

static void test_scenarios(void)
{
    static const char *const bad[] = {
        "scenario A\nboot b\n  clik 1 2\n", "scenario A\nboot b\n  click 1\n", "boot b\n",
        "scenario A\nboot b\n  use NONE\n", "program p T\nfirst\n  wait 1\n", "  wait 1\n",
        "scenario A\nboot b\n  click 640 2\n", "scenario A\nboot b\n  click 1 -1\n", "scenario A\nboot b\n  drag 1 2 3 480\n",
        "scenario A\nboot b\n  changed a 5\n", "scenario A\nboot b\n  changed a b\n", "scenario A\nboot b\n  changed a b 0\n",
        "scenario A\nboot b\n  changed a b 5 6\n",
    };
    ch_cmp_scen s;
    size_t i;
    CHECK(parse(&s, "# c\r\ndefine D\n  wait 3\nend\nprogram p The Program\npath <HD> | A B | p\nfirst\n"
                    "  use D\n  text \"x \"\nscenario A-05\nboot b\n  install asset | :F: | N\n"
                    "  extract :x y\n  contains two words\n  click 1 2 arrow@3,4\n  drag 1 2 3 4\n  settle 9 2\n  changed one two 7\n") == 0);
    CHECK(s.nprog == 1 && s.nboot == 1);
    if (s.nprog == 1 && s.nboot == 1) {
        const ch_cmp_program *p = ch_cmp_program_find(&s, "p");
        const ch_cmp_boot *b = &s.boot[0];
        CHECK(p && strcmp(p->title, "The Program") == 0 && p->open.nparts == 3);
        CHECK(p && strcmp(p->open.part[1], "A B") == 0);
        CHECK(p && p->first.n == 2 && p->again.n == 2 && p->first.s[0].n[0] == 3);
        CHECK(p && strcmp(p->first.s[1].part[0], "x ") == 0);
        CHECK(b->ninstall == 1 && strcmp(b->install[0].new_name, "N") == 0 && b->nextract == 1);
        CHECK(b->contains && strcmp(b->contains, "two words") == 0);
        CHECK(b->steps.n == 4 && b->steps.s[3].op == CH_CMP_CHANGED && b->steps.s[3].n[0] == 7 &&
              strcmp(b->steps.s[3].part[0], "one") == 0 && strcmp(b->steps.s[3].part[1], "two") == 0);
        CHECK(b->steps.n > 2 && strcmp(b->steps.s[0].part[0], "arrow@3,4") == 0 && b->steps.s[1].n[3] == 4);
    }
    CHECK(ch_cmp_has_scenario(&s, "A-05"));
    CHECK(!ch_cmp_has_scenario(&s, "A-04"));
    CHECK(!ch_cmp_program_find(&s, "q"));
    ch_cmp_scen_free(&s);
    for (i = 0; i < sizeof bad / sizeof bad[0]; i++) {
        check(parse(&s, bad[i]) == -1, bad[i], __LINE__);
        ch_cmp_scen_free(&s);
    }
}

int main(void)
{
    test_verdict();
    test_scenarios();
    printf("%s\n", failures ? "FAILED" : "OK");
    return failures != 0;
}
