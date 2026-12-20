/*
 * test_shotarchive.c — CTest for libcoplandhost shotarchive (ADR-0009 Phase 4, second `cstd` slice;
 * Claude, 2026-12-19). Asset-free (Rule 17), POSIX: works in a temporary folder it removes afterwards.
 *
 * Cases 1-5 are tests/unit/test_screenshot_archive.py's five tests with the same inputs and expectations.
 * Case 6 checks the index row text (CSV quoting, "source" relative to the workspace); case 7 the copy's
 * bytes and modification time.
 */
#define _XOPEN_SOURCE 700 /* nftw, mkdtemp */
#define _DEFAULT_SOURCE 1
#define _DARWIN_C_SOURCE 1
#include <coplandhost/shotarchive.h>

#include <ftw.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static int failures;
static const char *g_case = "";
#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d (%s): %s\n", __FILE__, __LINE__, g_case, #cond);             \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

static char g_tmp[512], g_root[600], g_run[700];
static const unsigned char PNG[40] = {0x89, 'P', 'N', 'G', '\r', '\n', 0x1a, '\n'};

static int rm_one(const char *p, const struct stat *sb, int flag, struct FTW *ftw)
{
    (void)sb, (void)flag, (void)ftw;
    return remove(p);
}

static void write_file(const char *path, const void *data, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (f) {
        fwrite(data, 1, n, f);
        fclose(f);
    }
}

static void shot(char *out, size_t cap, const char *name, const void *data, size_t n)
{
    snprintf(out, cap, "%s/screenshots/%s", g_run, name);
    write_file(out, data, n);
}

/* Number of data rows in index.csv (lines minus the header), or -1 when there is no index. */
static int rows(void)
{
    char p[700];
    snprintf(p, sizeof p, "%s/index.csv", g_root);
    FILE *f = fopen(p, "r");
    if (!f)
        return -1;
    int n = 0, c;
    while ((c = fgetc(f)) != EOF)
        n += c == '\n';
    fclose(f);
    return n - 1;
}

static void read_line(int k, char *out, size_t cap)
{
    char p[700];
    snprintf(p, sizeof p, "%s/index.csv", g_root);
    FILE *f = fopen(p, "r");
    out[0] = 0;
    if (!f)
        return;
    for (int i = 0; i <= k && fgets(out, (int)cap, f); i++)
        ;
    fclose(f);
}

static void setup(void)
{
    char d[1024];
    nftw(g_tmp, rm_one, 16, FTW_DEPTH | FTW_PHYS);
    mkdir(g_tmp, 0700);
    snprintf(g_root, sizeof g_root, "%s/screenshots", g_tmp);
    setenv("COPLAND_SCREENSHOT_ROOT", g_root, 1);
    unsetenv("COPLAND_NO_SCREENSHOT_ARCHIVE");
    snprintf(d, sizeof d, "%s/runs", g_tmp);
    mkdir(d, 0700);
    snprintf(g_run, sizeof g_run, "%s/runs/20261130_171500_STRESS_07_display_depth_torture", g_tmp);
    mkdir(g_run, 0700);
    snprintf(d, sizeof d, "%s/screenshots", g_run);
    mkdir(d, 0700);
}

int main(void)
{
    const char *t = getenv("TMPDIR");
    snprintf(g_tmp, sizeof g_tmp, "%s/shotarchiveXXXXXX", t && *t ? t : "/tmp");
    if (!mkdtemp(g_tmp)) {
        perror("mkdtemp");
        return 1;
    }
    char p[1200], dest[1024], want[1024], line[2048];

    g_case = "1 layout and index";
    setup();
    {
        ch_shot_meta m = {"601", "128", NULL};
        shot(p, sizeof p, "00_desktop.png", PNG, sizeof PNG);
        CHECK(ch_shot_archive(p, NULL, "pm7500", &m, NULL, NULL, dest, sizeof dest) == 1);
        snprintf(want, sizeof want, "%s/2026-11-30/20261130_171500_STRESS_07_display_depth_torture_pm7500/00_desktop.png",
                 g_root);
        CHECK(strcmp(dest, want) == 0);
        CHECK(rows() == 1);
        read_line(1, line, sizeof line);
        const char *row = "2026-11-30,20261130_171500_STRESS_07_display_depth_torture_pm7500,pm7500,601,128,,";
        CHECK(strncmp(line, row, strlen(row)) == 0);
    }

    g_case = "2 identical copy not duplicated";
    setup();
    shot(p, sizeof p, "01.png", PNG, sizeof PNG);
    CHECK(ch_shot_archive(p, NULL, "pmg3dt", NULL, NULL, NULL, dest, sizeof dest) == 1);
    CHECK(ch_shot_archive(p, NULL, "pmg3dt", NULL, NULL, NULL, dest, sizeof dest) == 1);
    CHECK(rows() == 1);

    g_case = "3 changed content gets a new name";
    setup();
    {
        unsigned char more[sizeof PNG + 1];
        memcpy(more, PNG, sizeof PNG);
        more[sizeof PNG] = 'x';
        shot(p, sizeof p, "_seek_grab.png", PNG, sizeof PNG);
        CHECK(ch_shot_archive(p, NULL, "pm7500", NULL, NULL, NULL, dest, sizeof dest) == 1);
        write_file(p, more, sizeof more);
        CHECK(ch_shot_archive(p, NULL, "pm7500", NULL, NULL, NULL, dest, sizeof dest) == 1);
        CHECK(strcmp(strrchr(dest, '/') + 1, "_seek_grab_2.png") == 0);
        CHECK(rows() == 2);
    }

    g_case = "4 machine from the run name, run without a time stamp";
    setup();
    {
        char d[1024];
        snprintf(d, sizeof d, "%s/out_pmg3dt_probe", g_tmp);
        mkdir(d, 0700);
        snprintf(p, sizeof p, "%s/a.png", d);
        write_file(p, PNG, sizeof PNG);
        CHECK(ch_shot_archive(p, NULL, NULL, NULL, NULL, NULL, dest, sizeof dest) == 1);
        *strrchr(dest, '/') = 0;
        const char *folder = strrchr(dest, '/') + 1;
        CHECK(strstr(folder, "pmg3dt") != NULL);
        int stamp_ok = strlen(folder) == 15 + strlen("_out_pmg3dt_probe") && folder[8] == '_';
        for (int i = 0; i < 15 && stamp_ok; i++)
            stamp_ok = i == 8 || (folder[i] >= '0' && folder[i] <= '9');
        CHECK(stamp_ok && strcmp(folder + 15, "_out_pmg3dt_probe") == 0);
    }

    g_case = "5 disabled, and a missing file";
    setup();
    shot(p, sizeof p, "x.png", PNG, sizeof PNG);
    setenv("COPLAND_NO_SCREENSHOT_ARCHIVE", "1", 1);
    CHECK(ch_shot_archive(p, NULL, NULL, NULL, NULL, NULL, dest, sizeof dest) == 0);
    unsetenv("COPLAND_NO_SCREENSHOT_ARCHIVE");
    snprintf(p, sizeof p, "%s/nope.png", g_run);
    CHECK(ch_shot_archive(p, NULL, NULL, NULL, NULL, NULL, dest, sizeof dest) == 0);
    CHECK(rows() == -1);

    g_case = "6 CSV quoting and source path";
    setup();
    {
        ch_shot_meta m = {"604", "1024", "FAIL, \"halt\""};
        shot(p, sizeof p, "q.png", PNG, sizeof PNG);
        CHECK(ch_shot_archive(p, "20261219_120000_x", "pm7500", &m, NULL, g_tmp, dest, sizeof dest) == 1);
        read_line(0, line, sizeof line);
        CHECK(strcmp(line, "date,run,machine,cpu,ram_mb,verdict,file,source,sha256\n") == 0);
        read_line(1, line, sizeof line);
        const char *exp = "2026-12-19,20261219_120000_x_pm7500,pm7500,604,1024,\"FAIL, \"\"halt\"\"\","
                          "2026-12-19/20261219_120000_x_pm7500/q.png,"
                          "runs/20261130_171500_STRESS_07_display_depth_torture/screenshots/q.png,";
        CHECK(strncmp(line, exp, strlen(exp)) == 0);
        CHECK(strlen(line) == strlen(exp) + 64 + 1);
    }

    g_case = "7 copy keeps the bytes and the time";
    setup();
    {
        struct stat a, b;
        shot(p, sizeof p, "t.png", PNG, sizeof PNG);
        CHECK(ch_shot_archive(p, NULL, "pm7500", NULL, NULL, NULL, dest, sizeof dest) == 1);
        CHECK(stat(p, &a) == 0 && stat(dest, &b) == 0);
        CHECK(a.st_size == b.st_size && a.st_mtime == b.st_mtime);
    }

    nftw(g_tmp, rm_one, 16, FTW_DEPTH | FTW_PHYS);
    unsetenv("COPLAND_SCREENSHOT_ROOT");
    if (failures) {
        fprintf(stderr, "test_shotarchive: %d failure(s)\n", failures);
        return 1;
    }
    printf("test_shotarchive: all checks passed\n");
    return 0;
}
