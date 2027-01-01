/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gp_core.c — Power Patcher PROTOTYPE (proof of concept; not the shipped tool).
 *
 * Links GNU libhfs (hfsutils 3.2.6, GPL-2.0-or-later), so this prototype is GPL. The shipped
 * patcher will use the project's own MIT disk writer instead (owner decision, 2026-12-02).
 *
 * One build makes one disk image, for the machine, the memory and the target (an emulator, or
 * real hardware with a BlueSCSI adapter) the user chose (owner, 2026-12-18):
 *   1. the release: the owner's "Copland D11E4.sit" (SHA-256 checked, then read in memory by the
 *      patcher's own StuffIt reader, gp_sit.c, since 2026-12-19) or a folder unpacked with
 *      unar -k visible; "Mac OS 8 D11E4 (Debug)" minus Installer / Install Mac OS /
 *      Optional Pieces / PowerSurge NVRAM Fixer
 *   2. Alpha P1 (HFSFileSystem) + P3 (Finder); B2 "Outer Banks" Finder rename; beige G3 only:
 *      F-11..F-22 pre-patches applied to the file contents (file-relative, before-checked)
 *   3. fresh 120 MiB HFS volume through libhfs; APM disk (DDM, partition map, MacOSPrep '2ldr' 1,
 *      HFS with Mac OS Loader 'boot' 1 boot blocks), P4 blessing of "Mac OS Folder"
 *   4. B3: the C99 goldenpatch in its end-user mode (--end-user, since 2026-12-19; before, the
 *      Python b2s_golden_patcher.py) with the full B3 set: --finder-menu-title Appalachia
 *      --classic-compat --blue-box-68k-vectors --gestalt-hardware --block-storage-server --system-files,
 *      --quicktime-library (the release's own "Optional Pieces/QuickTimeLib"), and
 *      --ram-ceiling-mb for the user's memory (F-28); beige G3: --gossamer-identity
 *   5. end-user stage: enduserpatch --no-debugger-traps (owner decision 2026-12-15, Study C
 *      option (b)); "Debugger Switch" in Extensions and the "Power Debugger" control panel
 *      (config/pef/canonical, packaged by the C99 mkcfmapp; owner decisions 2026-12-18)
 *   6. machine stage, so that the disk starts by itself (Copland only, no key held, nothing typed):
 *      every machine gets 'itlc' 0 and 'KCHR' 0 in its System file, our own SCSI loader and the
 *      release's SCSI Manager 4.3 driver ('MDVR' 48 of "Drive Setup") in two driver partitions, and a
 *      boot block change; Open Firmware machines also get our 'boot' 2, which stores the start
 *      settings once; NuBus machines (6100, 7100, 8100) get the loader's own boot settings instead
 *   7. the image under the name its target wants: Copland_B4_EndUser_<machine>.img, or
 *      HD<id>0_512.hda for a BlueSCSI adapter
 *   8. copy the documentation ZIP (if given) and write a build report
 */
#define _XOPEN_SOURCE 700
#define _DEFAULT_SOURCE
#ifdef __APPLE__
#define _DARWIN_C_SOURCE /* Mac OS X: keep the BSD names beside the POSIX ones */
#endif

#include "gp_core.h"
#include "gp_sit.h"
#include "gp_gossamer_fs.h" /* made from tools/boot/gossamer_selfstart.fs by the Makefile */
#include "gp_selfstart.h"
#include "sha256.h"
#include "stage_info.h" /* CH_STAGE_NAME / _VERSION / _BATCH: one place, shared with goldenpatch (Rule 23) */

#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#ifndef _WIN32
#include <ftw.h>
#endif
#include <libgen.h>
#include <limits.h>
#ifndef _WIN32
#include <pwd.h>
#include <spawn.h>
#endif
#include <stdarg.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>
#ifndef _WIN32
#include <sys/wait.h>
#endif
#include <time.h>
#include <unistd.h>
#ifdef __APPLE__
#include <mach-o/dyld.h> /* _NSGetExecutablePath */
#endif

#include "hfs.h" /* libhfs public API */

#ifdef _WIN32
#include <direct.h> /* _mkdir */

#include "gp_win.h"
/* the POSIX names the code below uses, in their Windows form (gp_win.c) */
#define realpath(p, r) gp_win_realpath((p), (r), PATH_MAX)
#define mkdtemp(t) gp_win_mkdtemp(t)
#define mkdir(p, mode) _mkdir(p)
#define rename(a, b) gp_win_rename((a), (b))
#undef X_OK
#define X_OK 0 /* Windows has no execute permission: ask only whether the file is there */
#define GP_EXE ".exe"
#define GP_HOME_SHOWN "%USERPROFILE%"
#else
extern char **environ;
#define GP_EXE ""
#define GP_HOME_SHOWN "~"
#endif
#ifndef O_BINARY
#define O_BINARY 0 /* only Windows tells text files from binary ones */
#endif
#ifndef NAME_MAX
#define NAME_MAX 767 /* Windows: 255 UTF-16 units, each at most three bytes of UTF-8 */
#endif
time_t d_ltime(unsigned long); /* libhfs data.c (Mac time -> local time), used as hcopy does */

#define GP_VERSION "0.4-proto"
const char *gp_version(void) { return GP_VERSION; }

static const char SIT_SHA256[] = "db93f9bbdf4c68ca870244076cdb51f03d0d246545b7b5022dda4b5d35587ce3";
/* the Debugger Switch (with the crash log) and Power Debugger builds that passed the tests on pm7500,
 * pmg3dt and pm7100 (2026-12-18, Crash_Log_and_Power_Debugger_2026-12-18.md §5); the Debugger Switch was
 * rebuilt on 2026-12-22 (it waits for the Finder before it ends) and passed start-up tests (development log).
 * The Power Debugger was rebuilt on 2026-12-25 (it answers the quit event at Shut Down): host tests only,
 * that build has not run on a machine yet */
static const char DEBUGGER_SWITCH_SHA256[] = "692de5594d3804eeb7f19323511b4577e42d18ae9145e15bbe2ff5903f000b04";
static const char POWER_DEBUGGER_SHA256[] = "fc3af8f5b39e95de09cc533b685e2db58ac8f6b72f55c6947d442418b8befae7";
/* the self-start parts: our two 68K programs (config/boot/selfstart), and two resources of the release
 * that go on the disk as code, checked before anything is built */
static const char LOADER_SHA256[] = "7e64e0ec90947ce302bb9d7f886066d25ae23ca323dde076c6e95e29a22d6b04";
static const char BOOT2_CODE_SHA256[] = "50c7499e8920f07f904fbc57ffac722814638622610a5fe17bdecb00b0e77a03";
static const char OFPT_4177_SHA256[] = "1367d9b9689d62d9ec0e9ecaad23b0d9f954320f530e23ae67882235cbe61edd";
static const char MDVR_48_SHA256[] = "7e18868bf668c490f014784b8d6b3ba82c598be62c7443a4a6ba01747f24111e";
static const char DRIVE_SETUP[] = "Drive Setup"; /* at the release's top level, outside DEBUG_REL */
/* D11E4's complete QuickTimeLib, below DEBUG_REL; goldenpatch installs it over the placeholder */
static const char QUICKTIME_LIB[] = "Optional Pieces/QuickTimeLib";
/* its two forks, as goldenpatch pins them (tools/host/goldenpatch/stage4b.c) */
static const char QUICKTIME_DATA_SHA256[] = "04904fa5495d0a31c152a1c849b7407b228d0918557ac530e33633ed278a41a5";
static const char QUICKTIME_RSRC_SHA256[] = "620c96392a6f6f464d7f376facef4a02f9fad162f3519f41ca8fdfe328705d39";
static const char DEBUG_REL[] =
    "Copland D11E4/MacOS8_D11E4_ Folder/Mac OS 8 Runtime SW/Mac OS 8 D11E4 (Debug)";
static const char *const EXCLUDE_TOP[] = {"Installer", "Install Mac OS", "Optional Pieces",
                                          "PowerSurge NVRAM Fixer"};

enum { HFS_START = 128, HFS_SECS = 245760, PREP_START = 64, PREP_SECS = 64 };
#define TOTAL_SECS (HFS_START + HFS_SECS)

typedef struct {
    const char *id, *file;
    unsigned long off;
    const char *before, *after; /* hex */
} patch_spec;

/* Alpha patches (pristine D11E4 vs Alpha v3), data-fork relative. */
static const patch_spec ALPHA[] = {
    {"P1", "Mac OS Folder/System Libraries/HFSFileSystem", 71496, "4082", "4800"},
    {"P3", "Mac OS Folder/Finder", 318760, "7f83e37838800d904bfb9abd", "386000004800030060000000"},
};

/* Beige G3 F-11..F-22 pre-patches ("winref" table of tools/boot/gossamer_f11_f12_llnub_probe.py),
 * expressed per file instead of as raw B2 image offsets. Mapping recovered through the reference
 * B2 catalog by build/enduser_spike/golden_patch_relocated.py (all before-bytes matched). */
static const patch_spec GOSSAMER[] = {
    {"F-11", "Mac OS Folder/Mac OS Loader", 0x63b8, "39000004", "39000000"},
    {"F-12", "Mac OS Folder/Hardware Support/SCSIMeshPlugin", 0x28f8, "48000008", "48000078"},
    {"F-13A", "Mac OS Folder/Hardware Support/SCSIServer", 0x5f08, "40810024", "48000024"},
    {"F-13B", "Mac OS Folder/Hardware Support/PCIBanditPlugin", 0x1420, "80a1003c", "480006f4"},
    {"F-13B", "Mac OS Folder/Hardware Support/PCIBanditPlugin", 0x1b38, "60a50001", "64a58000"},
    {"F-13B", "Mac OS Folder/Hardware Support/PCIBanditPlugin", 0x1b88, "65290080", "3d290cc0"},
    {"F-13B", "Mac OS Folder/Hardware Support/PCIBanditPlugin", 0x1ba4, "658c00c0", "3d8c0ce0"},
    {"F-15A", "Mac OS Folder/Hardware Support/PSMotherboard", 0x47dc, "38810068", "38810050"},
    {"F-20", "Mac OS Folder/System Libraries/68kEnvironment/Emulator", 0x43c, "38c60010", "38c60028"},
    {"F-21", "Mac OS Folder/Hardware Support/PSMotherboard", 0x6698, "38600001", "48000030"},
    /* F-22 (the DBAT3 gGrandCentralBase pinning trampoline), added 2026-12-18 from the reference
     * table (tools/host/goldenpatch/golden_prepatches.c; image offsets 0x224f184 and 0x2250a9c are
     * PSMotherboard +0x4D84 and +0x669C, the same base as F-15A and F-21). With it PSMotherboard
     * is byte-identical to the project's beige G3 form, which the identity step requires. */
    {"F-22", "Mac OS Folder/Hardware Support/PSMotherboard", 0x4d84, "38600000", "48001918"},
    {"F-22", "Mac OS Folder/Hardware Support/PSMotherboard", 0x669c,
     "480006143861006c8081007c80a100804bffef1d90610084808100842c0400004182000c80610084",
     "3c60f3006063002a7c7f83a68062ffd880630008606300077c7e83a64c00012c386000004bffe6c8"},
};

/* ------------------------------------------------------------------------------------------- */
/* small utilities                                                                              */

typedef struct {
    gp_log_fn fn;
    void *ud;
} logger;

/* ---- privacy: never show the host's user name, machine name or home path ---- */
static char R_home[4][PATH_MAX], R_user[256], R_host[2][256];
static int R_nhome, R_ready;

static void redact_add_home(const char *h)
{
    char real[PATH_MAX];
    int i, k;
    const char *c[2];
    if (!h || !h[0] || strcmp(h, "/") == 0)
        return;
    c[0] = h;
    c[1] = realpath(h, real) ? real : NULL;
    for (k = 0; k < 2; k++) {
        size_t n;
        if (!c[k])
            continue;
        n = strlen(c[k]);
        while (n > 1 && (c[k][n - 1] == '/' || c[k][n - 1] == '\\'))
            n--;
        for (i = 0; i < R_nhome; i++)
            if (strlen(R_home[i]) == n && strncmp(R_home[i], c[k], n) == 0)
                break;
        if (i == R_nhome && R_nhome < 4 && n < PATH_MAX) {
            memcpy(R_home[R_nhome], c[k], n);
            R_home[R_nhome++][n] = 0;
        }
    }
}

static void redact_init(void)
{
    int i, j;
    if (R_ready)
        return;
    R_ready = 1;
#ifdef _WIN32
    {
        char home[PATH_MAX], alt[PATH_MAX], *c;
        gp_win_names(R_user, sizeof R_user, R_host[0], sizeof R_host[0], home, sizeof home);
        redact_add_home(home);
        snprintf(alt, sizeof alt, "%s", home); /* the same folder written with forward slashes */
        for (c = alt; *c; c++)
            if (*c == '\\')
                *c = '/';
        redact_add_home(alt);
    }
#else
    {
        struct passwd *pw = getpwuid(getuid());
        redact_add_home(getenv("HOME"));
        if (pw) {
            redact_add_home(pw->pw_dir);
            snprintf(R_user, sizeof R_user, "%s", pw->pw_name);
        } else if (getenv("USER")) {
            snprintf(R_user, sizeof R_user, "%s", getenv("USER"));
        }
        if (gethostname(R_host[0], sizeof R_host[0] - 1) != 0)
            R_host[0][0] = 0;
    }
#endif
    {
        char *dot = strchr(R_host[0], '.');
        if (dot) { /* also the short name of a fully qualified host name */
            snprintf(R_host[1], sizeof R_host[1], "%.*s", (int)(dot - R_host[0]), R_host[0]);
        }
    }
    for (i = 0; i < R_nhome; i++) /* longest home path first */
        for (j = i + 1; j < R_nhome; j++)
            if (strlen(R_home[j]) > strlen(R_home[i])) {
                char t[PATH_MAX];
                strcpy(t, R_home[i]);
                strcpy(R_home[i], R_home[j]);
                strcpy(R_home[j], t);
            }
}

/* '-' and '.' separate words, so "prefix-<name>" and "<name>." are redacted too (over-redacting
 * is preferred to leaking). */
static int name_char(int c) { return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_'; }

/* strstr(); on Windows without regard to the case of letters, as its file and user names are */
static char *find_text(char *s, const char *needle)
{
#ifdef _WIN32
    size_t n = strlen(needle);
    for (; *s; s++)
        if (strncasecmp(s, needle, n) == 0)
            return s;
    return NULL;
#else
    return strstr(s, needle);
#endif
}

/* Replace whole-word occurrences of `needle` in `s` (in place, bounded by n). A home path must
 * start a path (not sit inside another one, e.g. /var/home/...); a name must be a whole word. */
static void replace_word(char *s, size_t n, const char *needle, const char *repl, int is_path)
{
    size_t ln = strlen(needle), lr = strlen(repl);
    char *p = s;
    if (!ln)
        return;
    while ((p = find_text(p, needle)) != NULL) {
        int prev = p == s ? 0 : (unsigned char)p[-1];
        int lb = p == s ||
                 (is_path ? !(name_char(prev) || prev == '/' || prev == '\\' || prev == '.') : !name_char(prev));
        int rb = !name_char((unsigned char)p[ln]); /* "name." still redacts (e.g. end of a sentence) */
        if (!lb || !rb) {
            p += 1;
            continue;
        }
        if (strlen(s) - ln + lr + 1 > n)
            return;
        memmove(p + lr, p + ln, strlen(p + ln) + 1);
        memcpy(p, repl, lr);
        p += lr;
    }
}

void gp_redact(const char *in, char *out, size_t outn)
{
    int i;
    if (!outn)
        return;
    redact_init();
    snprintf(out, outn, "%s", in);
    for (i = 0; i < R_nhome; i++)
        replace_word(out, outn, R_home[i], GP_HOME_SHOWN, 1);
    replace_word(out, outn, R_host[0], "<host>", 0);
    replace_word(out, outn, R_host[1], "<host>", 0);
    replace_word(out, outn, R_user, "<user>", 0);
}

static void say(const logger *L, const char *fmt, ...)
{
    char line[2048], safe[2048];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof line, fmt, ap);
    va_end(ap);
    gp_redact(line, safe, sizeof safe);
    if (L->fn)
        L->fn(L->ud, safe);
}

typedef struct {
    unsigned char *p;
    size_t n;
} buf_t;

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}
static uint16_t be16(const unsigned char *p) { return (uint16_t)(p[0] << 8 | p[1]); }
static void put32(unsigned char *p, uint32_t v)
{
    p[0] = (unsigned char)(v >> 24); p[1] = (unsigned char)(v >> 16);
    p[2] = (unsigned char)(v >> 8);  p[3] = (unsigned char)v;
}
static void put16(unsigned char *p, uint16_t v) { p[0] = (unsigned char)(v >> 8); p[1] = (unsigned char)v; }

static char *xstrdup(const char *s)
{
    char *d = malloc(strlen(s) + 1);
    if (d)
        strcpy(d, s);
    return d;
}

static char *join(const char *a, const char *b)
{
    size_t la = strlen(a), lb = strlen(b);
    char *r = malloc(la + lb + 2);
    if (!r)
        return NULL;
    memcpy(r, a, la);
    r[la] = '/';
    memcpy(r + la + 1, b, lb + 1);
    return r;
}

static int read_file(const char *path, buf_t *out)
{
    FILE *f = fopen(path, "rb");
    long n;
    if (!f)
        return -1;
    if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0 || fseek(f, 0, SEEK_SET) != 0) {
        fclose(f);
        return -1;
    }
    out->n = (size_t)n;
    out->p = malloc(out->n ? out->n : 1);
    if (!out->p || fread(out->p, 1, out->n, f) != out->n) {
        free(out->p);
        fclose(f);
        return -1;
    }
    fclose(f);
    return 0;
}

static int write_file(const char *path, const void *p, size_t n)
{
    FILE *f = fopen(path, "wb");
    if (!f)
        return -1;
    if (fwrite(p, 1, n, f) != n) {
        fclose(f);
        return -1;
    }
    return fclose(f);
}

static int sha256_file(const char *path, char hex[65])
{
    unsigned char chunk[1 << 16], d[32];
    sha256_ctx c;
    size_t k;
    int i;
    FILE *f = fopen(path, "rb");
    if (!f)
        return -1;
    sha256_init(&c);
    while ((k = fread(chunk, 1, sizeof chunk, f)) > 0)
        sha256_update(&c, chunk, k);
    fclose(f);
    sha256_final(&c, d);
    for (i = 0; i < 32; i++)
        sprintf(hex + 2 * i, "%02x", d[i]);
    hex[64] = 0;
    return 0;
}

static size_t unhex(const char *h, unsigned char *out)
{
    size_t n = 0;
    while (h[0] && h[1]) {
        unsigned v;
        sscanf(h, "%2x", &v);
        out[n++] = (unsigned char)v;
        h += 2;
    }
    return n;
}

/* Run a program, streaming its output into the log; with cap != NULL capture stdout instead. */
#ifdef _WIN32
typedef struct {
    const logger *L;
    char *cap, line[2048];
    size_t capn, cn, ln;
} run_state;

static void run_sink(void *ud, const char *buf, size_t k)
{
    run_state *r = ud;
    size_t i;
    for (i = 0; i < k; i++) {
        if (r->cap) {
            if (r->cn + 1 < r->capn)
                r->cap[r->cn++] = buf[i];
            continue;
        }
        if (buf[i] == '\r')
            continue;
        if (buf[i] == '\n' || r->ln + 1 >= sizeof r->line) {
            r->line[r->ln] = 0;
            say(r->L, "    %s", r->line);
            r->ln = 0;
        } else {
            r->line[r->ln++] = buf[i];
        }
    }
}

static int run(const logger *L, char *const argv[], char *cap, size_t capn)
{
    run_state r;
    char why[256];
    int rc;
    memset(&r, 0, sizeof r);
    r.L = L;
    r.cap = cap;
    r.capn = capn;
    rc = gp_win_run(argv, cap == NULL, run_sink, &r, why, sizeof why);
    if (rc == -2) {
        say(L, "ERROR: cannot start %s: %s", argv[0], why);
        return -1;
    }
    if (r.ln) {
        r.line[r.ln] = 0;
        say(L, "    %s", r.line);
    }
    if (cap)
        cap[r.cn] = 0;
    return rc;
}
#else
static int run(const logger *L, char *const argv[], char *cap, size_t capn)
{
    int pfd[2], status = 0;
    pid_t pid;
    posix_spawn_file_actions_t fa;
    char buf[4096], line[2048];
    size_t ln = 0, cn = 0;
    ssize_t k;

    if (pipe(pfd) != 0)
        return -1;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, pfd[1], 1);
    if (!cap)
        posix_spawn_file_actions_adddup2(&fa, pfd[1], 2);
    posix_spawn_file_actions_addclose(&fa, pfd[0]);
    if (posix_spawnp(&pid, argv[0], &fa, NULL, argv, environ) != 0) {
        posix_spawn_file_actions_destroy(&fa);
        close(pfd[0]);
        close(pfd[1]);
        say(L, "ERROR: cannot start %s: %s", argv[0], strerror(errno));
        return -1;
    }
    posix_spawn_file_actions_destroy(&fa);
    close(pfd[1]);
    while ((k = read(pfd[0], buf, sizeof buf)) > 0) {
        ssize_t i;
        for (i = 0; i < k; i++) {
            if (cap) {
                if (cn + 1 < capn)
                    cap[cn++] = buf[i];
                continue;
            }
            if (buf[i] == '\n' || ln + 1 >= sizeof line) {
                line[ln] = 0;
                say(L, "    %s", line);
                ln = 0;
            } else {
                line[ln++] = buf[i];
            }
        }
    }
    if (ln) {
        line[ln] = 0;
        say(L, "    %s", line);
    }
    if (cap)
        cap[cn] = 0;
    close(pfd[0]);
    if (waitpid(pid, &status, 0) < 0)
        return -1;
    return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
}

static int rm_cb(const char *p, const struct stat *s, int flag, struct FTW *f)
{
    (void)s; (void)flag; (void)f;
    return remove(p);
}
#endif

/* ------------------------------------------------------------------------------------------- */
/* release tree                                                                                 */

typedef struct {
    char *rel; /* UTF-8, '/'-separated, relative to the Debug folder */
    buf_t data, rsrc;
    unsigned char finfo[16];
} gp_file;

typedef struct {
    gp_file *f;
    size_t nf, cf;
    char **d;
    size_t nd, cd;
    buf_t drive_setup; /* the resource fork of "Drive Setup" (not put on the volume) */
    buf_t qt_data, qt_rsrc; /* archive only: "Optional Pieces/QuickTimeLib", for goldenpatch */
} tree_t;

static int excluded_top(const char *name)
{
    size_t i;
    for (i = 0; i < sizeof EXCLUDE_TOP / sizeof *EXCLUDE_TOP; i++)
        if (strcmp(name, EXCLUDE_TOP[i]) == 0)
            return 1;
    return 0;
}

static gp_file *tree_file(tree_t *t, const char *rel)
{
    size_t i;
    for (i = 0; i < t->nf; i++)
        if (strcmp(t->f[i].rel, rel) == 0)
            return &t->f[i];
    if (t->nf == t->cf) {
        size_t nc = t->cf ? t->cf * 2 : 512;
        gp_file *nf = realloc(t->f, nc * sizeof *nf);
        if (!nf)
            return NULL;
        t->f = nf;
        t->cf = nc;
    }
    memset(&t->f[t->nf], 0, sizeof *t->f);
    t->f[t->nf].rel = xstrdup(rel);
    return &t->f[t->nf++];
}

static int tree_dir(tree_t *t, const char *rel)
{
    if (t->nd == t->cd) {
        size_t nc = t->cd ? t->cd * 2 : 64;
        char **nd = realloc(t->d, nc * sizeof *nd);
        if (!nd)
            return -1;
        t->d = nd;
        t->cd = nc;
    }
    t->d[t->nd++] = xstrdup(rel);
    return 0;
}

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

/* Python pathlib ordering: compare path components, i.e. '/' sorts before every other byte. */
static int cmp_parts(const char *a, const char *b)
{
    for (;; a++, b++) {
        int ca = *a ? (*a == '/' ? 0 : (unsigned char)*a + 1) : -1;
        int cb = *b ? (*b == '/' ? 0 : (unsigned char)*b + 1) : -1;
        if (ca != cb)
            return ca < cb ? -1 : 1;
        if (ca == -1)
            return 0;
    }
}
static int cmp_file(const void *a, const void *b)
{
    return cmp_parts(((const gp_file *)a)->rel, ((const gp_file *)b)->rel);
}

/* AppleDouble: entry 2 = resource fork, entry 9 = Finder info. Returns 0 if valid. */
static int appledouble(const buf_t *b, buf_t *rsrc, unsigned char finfo[16])
{
    unsigned n, i;
    if (b->n < 26 || be32(b->p) != 0x00051607)
        return -1;
    n = be16(b->p + 24);
    memset(finfo, 0, 16);
    rsrc->p = NULL;
    rsrc->n = 0;
    for (i = 0; i < n; i++) {
        const unsigned char *e = b->p + 26 + 12 * i;
        uint32_t id, off, len;
        if (26 + 12 * (size_t)(i + 1) > b->n)
            return -1;
        id = be32(e); off = be32(e + 4); len = be32(e + 8);
        if ((size_t)off + len > b->n)
            return -1;
        if (id == 2) {
            rsrc->p = malloc(len ? len : 1);
            if (!rsrc->p)
                return -1;
            memcpy(rsrc->p, b->p + off, len);
            rsrc->n = len;
        } else if (id == 9) {
            memcpy(finfo, b->p + off, len < 16 ? len : 16);
        }
    }
    return 0;
}

/* One fork of QuickTimeLib (name: the file it is in the unpacked release) against its hash. */
static int quicktime_fork_ok(const logger *L, const buf_t *fork, const char *sha, const char *name,
                             const char *from)
{
    char hex[65] = "";
    if (fork->n)
        sha256_hex(fork->p, fork->n, hex);
    if (strcmp(hex, sha) == 0)
        return 1;
    say(L, "ERROR: \"%s\" %s in %s. It belongs in \"Mac OS 8 D11E4 (Debug)/Optional Pieces\" of the "
           "release, as it comes out of Copland D11E4.sit: choose the archive itself, or the whole release "
           "unpacked with `unar -k visible`", name, fork->n ? "is not the release's own file" : "is missing", from);
    return 0;
}

/* Both forks of D11E4's QuickTimeLib, checked before anything is built, so that goldenpatch does not stop
 * half way. rsrc is the resource fork raw or as the AppleDouble file `unar -k visible` writes. */
static int quicktime_check(const logger *L, const buf_t *data, const buf_t *rsrc, const char *from)
{
    buf_t raw = {0};
    unsigned char finfo[16];
    int ok;
    if (!quicktime_fork_ok(L, data, QUICKTIME_DATA_SHA256, "QuickTimeLib", from))
        return -1;
    if (rsrc->n >= 4 && be32(rsrc->p) == 0x00051607) {
        if (appledouble(rsrc, &raw, finfo) != 0) {
            free(raw.p);
            raw.p = NULL;
            raw.n = 0;
        }
        ok = quicktime_fork_ok(L, raw.n ? &raw : rsrc, QUICKTIME_RSRC_SHA256, "QuickTimeLib.rsrc", from);
        free(raw.p);
    } else {
        ok = quicktime_fork_ok(L, rsrc, QUICKTIME_RSRC_SHA256, "QuickTimeLib.rsrc", from);
    }
    return ok ? 0 : -1;
}

/* The two files of the unpacked release below debug_dir. */
static int quicktime_check_folder(const logger *L, const char *debug_dir)
{
    char path[PATH_MAX + 64];
    buf_t data = {0}, rsrc = {0};
    int rc;
    snprintf(path, sizeof path, "%s/%s", debug_dir, QUICKTIME_LIB);
    if (read_file(path, &data) != 0)
        data.n = 0;
    snprintf(path, sizeof path, "%s/%s.rsrc", debug_dir, QUICKTIME_LIB);
    if (read_file(path, &rsrc) != 0)
        rsrc.n = 0;
    rc = quicktime_check(L, &data, &rsrc, debug_dir);
    free(data.p);
    free(rsrc.p);
    return rc;
}

/* os.walk(topdown) order: the directory, its files (sorted), then its subdirectories (sorted). */
static int walk(const logger *L, tree_t *t, const char *root, const char *rel)
{
    char *abs = rel[0] ? join(root, rel) : xstrdup(root);
    DIR *dh;
    struct dirent *de;
    char **names = NULL;
    size_t nn = 0, cn = 0, i;
    int rc = 0, pass;

    if (!abs)
        return -1;
    if (rel[0]) {
        char first[NAME_MAX + 1];
        size_t k = strcspn(rel, "/");
        memcpy(first, rel, k);
        first[k] = 0;
        if (excluded_top(first)) {
            free(abs);
            return 0;
        }
        if (tree_dir(t, rel) != 0) {
            free(abs);
            return -1;
        }
    }
    dh = opendir(abs);
    if (!dh) {
        say(L, "ERROR: cannot open %s", abs);
        free(abs);
        return -1;
    }
    while ((de = readdir(dh)) != NULL) {
        if (!strcmp(de->d_name, ".") || !strcmp(de->d_name, ".."))
            continue;
        if (nn == cn) {
            cn = cn ? cn * 2 : 64;
            names = realloc(names, cn * sizeof *names);
        }
        names[nn++] = xstrdup(de->d_name);
    }
    closedir(dh);
    qsort(names, nn, sizeof *names, cmp_str);

    for (pass = 0; pass < 2 && rc == 0; pass++) { /* pass 0: files, pass 1: directories */
        for (i = 0; i < nn && rc == 0; i++) {
            char *p = join(abs, names[i]);
            char *r = rel[0] ? join(rel, names[i]) : xstrdup(names[i]);
            struct stat st;
            if (!p || !r || stat(p, &st) != 0) {
                rc = -1;
            } else if (S_ISDIR(st.st_mode)) {
                if (pass == 1)
                    rc = walk(L, t, root, r);
            } else if (pass == 0) {
                size_t len = strlen(names[i]);
                int top = rel[0] == 0;
                int is_rsrc = len > 5 && strcmp(names[i] + len - 5, ".rsrc") == 0;
                char stem[NAME_MAX + 1] = "";
                char first[NAME_MAX + 1];
                size_t k = strcspn(r, "/");
                memcpy(first, r, k);
                first[k] = 0;
                if (is_rsrc) {
                    memcpy(stem, names[i], len - 5);
                    stem[len - 5] = 0;
                }
                if (excluded_top(first) || (top && is_rsrc && excluded_top(stem))) {
                    /* skipped */
                } else {
                    buf_t b, rs;
                    unsigned char fi[16];
                    if (read_file(p, &b) != 0) {
                        say(L, "ERROR: cannot read %s", p);
                        rc = -1;
                    } else if (is_rsrc && appledouble(&b, &rs, fi) == 0) {
                        gp_file *f;
                        r[strlen(r) - 5] = 0;
                        f = tree_file(t, r);
                        if (!f) {
                            rc = -1;
                        } else {
                            free(f->rsrc.p);
                            f->rsrc = rs;
                            memcpy(f->finfo, fi, 16);
                        }
                        free(b.p);
                    } else {
                        gp_file *f = tree_file(t, r);
                        if (!f) {
                            rc = -1;
                        } else {
                            free(f->data.p);
                            f->data = b;
                        }
                    }
                }
            }
            free(p);
            free(r);
        }
    }
    for (i = 0; i < nn; i++)
        free(names[i]);
    free(names);
    free(abs);
    return rc;
}

/* The release straight from the archive (gp_sit.c): what lies below "Mac OS 8 D11E4 (Debug)",
 * minus the top-level items walk() leaves out. The archive's paths start one level below the
 * "Copland D11E4" folder unar makes, so DEBUG_REL is matched without its first folder. */
typedef struct {
    const logger *L;
    tree_t *t;
    const char *prefix;
    size_t plen;
    int found;
} sit_state;

static int sit_entry(void *ud, gp_sit_entry *e)
{
    sit_state *u = ud;
    char path[PATH_MAX], part[64 * 3 + 1], first[NAME_MAX + 1];
    const char *rel;
    size_t o = 0, k;
    int i;
    for (i = 0; i < e->depth; i++) {
        if (strchr(e->name[i], '/')) {
            say(u->L, "ERROR: the archive holds a name with a '/' in it; it is not the original release");
            return -1;
        }
        k = gp_macroman_to_utf8(e->name[i], part, sizeof part);
        if (o + k + 2 > sizeof path) {
            say(u->L, "ERROR: a path in the archive is too long");
            return -1;
        }
        if (i)
            path[o++] = '/';
        memcpy(path + o, part, k + 1);
        o += k;
    }
    if (e->depth == 1 && !e->is_dir && strcmp(path, DRIVE_SETUP) == 0) {
        free(u->t->drive_setup.p);
        u->t->drive_setup.p = e->rsrc;
        u->t->drive_setup.n = e->rsrc_len;
        e->rsrc = NULL;
        return 0;
    }
    if (strcmp(path, u->prefix) == 0) {
        u->found = 1;
        return 0;
    }
    if (strncmp(path, u->prefix, u->plen) != 0 || path[u->plen] != '/')
        return 0;
    rel = path + u->plen + 1;
    k = strcspn(rel, "/");
    memcpy(first, rel, k);
    first[k] = 0;
    if (!e->is_dir && strcmp(rel, QUICKTIME_LIB) == 0) {
        free(u->t->qt_data.p);
        free(u->t->qt_rsrc.p);
        u->t->qt_data.p = e->data;
        u->t->qt_data.n = e->data_len;
        e->data = NULL;
        u->t->qt_rsrc.p = e->rsrc;
        u->t->qt_rsrc.n = e->rsrc_len;
        e->rsrc = NULL;
        return 0;
    }
    if (excluded_top(first))
        return 0;
    if (e->is_dir)
        return tree_dir(u->t, rel);
    {
        gp_file *f = tree_file(u->t, rel);
        if (!f)
            return -1;
        free(f->data.p);
        free(f->rsrc.p);
        f->data.p = e->data;
        f->data.n = e->data_len;
        e->data = NULL;
        f->rsrc.p = e->rsrc;
        f->rsrc.n = e->rsrc_len;
        e->rsrc = NULL;
        memcpy(f->finfo, e->finfo, 16);
    }
    return 0;
}

static int cmp_dir(const void *a, const void *b) { return cmp_parts(*(char *const *)a, *(char *const *)b); }

static int tree_from_sit(const logger *L, tree_t *t, const buf_t *sit)
{
    sit_state u;
    char why[256] = "";
    memset(&u, 0, sizeof u);
    u.L = L;
    u.t = t;
    u.prefix = strchr(DEBUG_REL, '/') + 1;
    u.plen = strlen(u.prefix);
    if (gp_sit_read(sit->p, sit->n, sit_entry, &u, why, sizeof why) != 0) {
        if (why[0])
            say(L, "ERROR: the archive cannot be read: %s", why);
        return -1;
    }
    if (!u.found) {
        say(L, "ERROR: the archive holds no \"Mac OS 8 D11E4 (Debug)\" folder");
        return -1;
    }
    /* folders in the order walk() gives them: each before what it holds, names sorted */
    qsort(t->d, t->nd, sizeof *t->d, cmp_dir);
    return 0;
}

static gp_file *find_file(tree_t *t, const char *rel)
{
    size_t i;
    for (i = 0; i < t->nf; i++)
        if (strcmp(t->f[i].rel, rel) == 0)
            return &t->f[i];
    return NULL;
}

static void tree_free(tree_t *t)
{
    size_t i;
    for (i = 0; i < t->nf; i++) {
        free(t->f[i].rel);
        free(t->f[i].data.p);
        free(t->f[i].rsrc.p);
    }
    for (i = 0; i < t->nd; i++)
        free(t->d[i]);
    free(t->f);
    free(t->d);
    free(t->drive_setup.p);
    free(t->qt_data.p);
    free(t->qt_rsrc.p);
    memset(t, 0, sizeof *t);
}

static int apply_patches(const logger *L, tree_t *t, const patch_spec *ps, size_t n)
{
    size_t i;
    for (i = 0; i < n; i++) {
        unsigned char before[64], after[64];
        size_t nb = unhex(ps[i].before, before), na = unhex(ps[i].after, after);
        gp_file *f = find_file(t, ps[i].file);
        if (!f || nb != na || ps[i].off + nb > f->data.n) {
            say(L, "ERROR: %s: %s not found or too short", ps[i].id, ps[i].file);
            return -1;
        }
        if (memcmp(f->data.p + ps[i].off, before, nb) != 0) {
            say(L, "ERROR: %s: unexpected bytes in %s at 0x%lx (wrong or already-patched source?)",
                ps[i].id, ps[i].file, ps[i].off);
            return -1;
        }
        memcpy(f->data.p + ps[i].off, after, na);
        say(L, "  applied %-5s %s +0x%lx", ps[i].id, ps[i].file, ps[i].off);
    }
    return 0;
}

/* ------------------------------------------------------------------------------------------- */
/* resource forks                                                                               */

static int find_resource(const buf_t *r, const char *type, int id, buf_t *out)
{
    uint32_t doff, moff, mlen;
    const unsigned char *m;
    unsigned tl, nt, k;
    if (r->n < 16)
        return -1;
    doff = be32(r->p); moff = be32(r->p + 4); mlen = be32(r->p + 12);
    if ((size_t)moff + mlen > r->n)
        return -1;
    m = r->p + moff;
    tl = be16(m + 24);
    nt = be16(m + tl) + 1u;
    for (k = 0; k < nt; k++) {
        const unsigned char *te = m + tl + 2 + 8 * k;
        unsigned cnt = be16(te + 4) + 1u, rf = be16(te + 6), j;
        if (memcmp(te, type, 4) != 0)
            continue;
        for (j = 0; j < cnt; j++) {
            const unsigned char *e = m + tl + rf + 12 * j;
            uint32_t ao = be32(e + 4) & 0xFFFFFF;
            if ((int16_t)be16(e) != id)
                continue;
            out->n = be32(r->p + doff + ao);
            out->p = (unsigned char *)r->p + doff + ao + 4;
            return 0;
        }
    }
    return -1;
}

typedef struct {
    size_t ro, idx;
    unsigned char type[4], attr;
    uint32_t rel, rsz, newrel;
} rref;

static int cmp_rref(const void *a, const void *b)
{
    const rref *x = a, *y = b;
    if (x->rel != y->rel)
        return x->rel < y->rel ? -1 : 1;
    return x->idx < y->idx ? -1 : (x->idx > y->idx); /* stable, like Python's sorted() */
}

/* Port of tools/reverse-engineering/patch_spaz_to_outer_banks.py:patch_finder_rsrc():
 * fmnu 512/518 "\x04Spaz\x00" -> "\x0bOuter Banks", rebuilt inside the same fork length. */
static int finder_outer_banks(const logger *L, buf_t *rs)
{
    static const unsigned char spaz[6] = {0x04, 'S', 'p', 'a', 'z', 0x00};
    static const unsigned char ob[12] = {0x0b, 'O', 'u', 't', 'e', 'r', ' ', 'B', 'a', 'n', 'k', 's'};
    uint32_t doff = be32(rs->p), moff = be32(rs->p + 4), dlen = be32(rs->p + 8), mlen = be32(rs->p + 12);
    unsigned char *map = malloc(mlen), *nd = malloc(dlen + 64), *out;
    const unsigned char *data = rs->p + doff;
    rref *refs = NULL, *sorted = NULL;
    size_t nr = 0, cr = 0, i, ndl = 0, patched = 0, pos;
    unsigned tl, nt, k;

    if (!map || !nd)
        return -1;
    memcpy(map, rs->p + moff, mlen);
    tl = be16(map + 24);
    nt = be16(map + tl) + 1u;
    for (k = 0; k < nt; k++) {
        const unsigned char *te = map + tl + 2 + 8 * k;
        unsigned cnt = be16(te + 4) + 1u, rf = be16(te + 6), j;
        for (j = 0; j < cnt; j++) {
            size_t ro = tl + rf + 12 * j;
            uint32_t ao = be32(map + ro + 4);
            if (nr == cr) {
                cr = cr ? cr * 2 : 256;
                refs = realloc(refs, cr * sizeof *refs);
            }
            refs[nr].ro = ro;
            refs[nr].idx = nr;
            memcpy(refs[nr].type, te, 4);
            refs[nr].attr = (unsigned char)(ao >> 24);
            refs[nr].rel = ao & 0xFFFFFF;
            refs[nr].rsz = be32(data + refs[nr].rel);
            nr++;
        }
    }
    sorted = malloc(nr * sizeof *sorted);
    memcpy(sorted, refs, nr * sizeof *sorted);
    qsort(sorted, nr, sizeof *sorted, cmp_rref);
    for (i = 0; i < nr; i++) {
        const unsigned char *pl = data + sorted[i].rel + 4;
        uint32_t len = sorted[i].rsz;
        size_t at = (size_t)-1, s;
        sorted[i].newrel = (uint32_t)ndl;
        if (memcmp(sorted[i].type, "fmnu", 4) == 0)
            for (s = 0; s + 6 <= len; s++)
                if (memcmp(pl + s, spaz, 6) == 0) {
                    at = s;
                    break;
                }
        if (at != (size_t)-1) {
            put32(nd + ndl, len + 6);
            memcpy(nd + ndl + 4, pl, at);
            memcpy(nd + ndl + 4 + at, ob, 12);
            memcpy(nd + ndl + 4 + at + 12, pl + at + 6, len - at - 6);
            ndl += 4 + len + 6;
            patched++;
        } else {
            put32(nd + ndl, len);
            memcpy(nd + ndl + 4, pl, len);
            ndl += 4 + len;
        }
    }
    if (patched != 2) {
        say(L, "ERROR: Outer Banks rename: expected 2 fmnu resources, patched %zu", patched);
        return -1;
    }
    for (i = 0; i < nr; i++) {
        uint32_t nrel = 0;
        size_t j;
        for (j = 0; j < nr; j++) /* last occurrence wins, as with the Python dict */
            if (sorted[j].rel == refs[i].rel)
                nrel = sorted[j].newrel;
        put32(map + refs[i].ro + 4, (uint32_t)refs[i].attr << 24 | (nrel & 0xFFFFFF));
    }
    put32(map, doff);
    put32(map + 4, doff + (uint32_t)ndl);
    put32(map + 8, (uint32_t)ndl);
    put32(map + 12, mlen);
    if (16 + (doff - 16) + ndl + mlen > rs->n) {
        say(L, "ERROR: Outer Banks rename does not fit in the Finder resource fork allocation");
        return -1;
    }
    out = calloc(1, rs->n);
    memcpy(out, map, 16);
    memcpy(out + 16, rs->p + 16, doff - 16);
    pos = doff;
    memcpy(out + pos, nd, ndl);
    pos += ndl;
    memcpy(out + pos, map, mlen);
    say(L, "  applied B2    Finder fmnu 512/518 \"Spaz\" -> \"Outer Banks\" (data 0x%x -> 0x%zx, slack %zu B)",
        dlen, ndl, rs->n - pos - mlen);
    free(rs->p);
    rs->p = out;
    free(map);
    free(nd);
    free(refs);
    free(sorted);
    return 0;
}

/* ------------------------------------------------------------------------------------------- */
/* HFS volume + APM disk                                                                        */

static int utf8_to_macroman(const char *s, char *out, size_t outn)
{
    size_t n = 0;
    const unsigned char *p = (const unsigned char *)s;
    while (*p) {
        uint32_t cp;
        int i, extra = *p < 0x80 ? 0 : (*p >> 5) == 6 ? 1 : (*p >> 4) == 14 ? 2 : (*p >> 3) == 30 ? 3 : -1;
        if (extra < 0)
            return -1;
        cp = extra == 0 ? *p : extra == 1 ? (*p & 0x1F) : extra == 2 ? (*p & 0x0F) : (*p & 0x07);
        for (i = 1; i <= extra; i++) {
            if ((p[i] & 0xC0) != 0x80)
                return -1;
            cp = cp << 6 | (p[i] & 0x3F);
        }
        p += extra + 1;
        if (n + 1 >= outn)
            return -1;
        if (cp < 0x80) {
            out[n++] = (char)cp;
        } else {
            for (i = 0; i < 128 && gp_macroman_hi[i] != cp; i++)
                ;
            if (i == 128)
                return -1;
            out[n++] = (char)(0x80 + i);
        }
    }
    out[n] = 0;
    return 0;
}

/* "a/b/c" (UTF-8) -> ":a:b:c" (Mac Roman), relative to the volume root. */
static int hfs_path(const char *rel, char *out, size_t outn)
{
    char tmp[1024];
    size_t i;
    if (strlen(rel) + 2 > sizeof tmp)
        return -1;
    tmp[0] = ':';
    strcpy(tmp + 1, rel);
    for (i = 1; tmp[i]; i++)
        if (tmp[i] == '/')
            tmp[i] = ':';
    return utf8_to_macroman(tmp, out, outn);
}

static int build_hfs(const logger *L, const tree_t *t, const char *path, unsigned long *blessed)
{
    hfsvol *vol;
    hfsdirent ent;
    char hp[1024];
    size_t i;
    int fd = open(path, O_RDWR | O_CREAT | O_TRUNC | O_BINARY, 0644);
    if (fd < 0 || ftruncate(fd, (off_t)HFS_SECS * 512) != 0) {
        say(L, "ERROR: cannot create %s", path);
        if (fd >= 0)
            close(fd);
        return -1;
    }
    close(fd);
    if (hfs_format(path, 0, 0, "Copland HD", 0, NULL) != 0 || !(vol = hfs_mount(path, 0, HFS_MODE_RDWR))) {
        say(L, "ERROR: libhfs format/mount: %s", hfs_error ? hfs_error : "?");
        return -1;
    }
    for (i = 0; i < t->nd; i++) {
        if (hfs_path(t->d[i], hp, sizeof hp) != 0 || hfs_mkdir(vol, hp) != 0) {
            say(L, "ERROR: mkdir %s: %s", t->d[i], hfs_error ? hfs_error : "name not Mac Roman");
            hfs_umount(vol);
            return -1;
        }
    }
    for (i = 0; i < t->nf; i++) {
        const gp_file *f = &t->f[i];
        hfsfile *hf;
        char type[5], creator[5];
        memcpy(type, f->finfo, 4);
        memcpy(creator, f->finfo + 4, 4);
        type[4] = creator[4] = 0;
        if (hfs_path(f->rel, hp, sizeof hp) != 0 || !(hf = hfs_create(vol, hp, type, creator))) {
            say(L, "ERROR: create %s: %s", f->rel, hfs_error ? hfs_error : "name not Mac Roman");
            hfs_umount(vol);
            return -1;
        }
        if ((f->data.n && hfs_write(hf, f->data.p, f->data.n) != f->data.n) || hfs_setfork(hf, 1) != 0 ||
            (f->rsrc.n && hfs_write(hf, f->rsrc.p, f->rsrc.n) != f->rsrc.n) || hfs_fstat(hf, &ent) != 0) {
            say(L, "ERROR: write %s: %s", f->rel, hfs_error ? hfs_error : "?");
            hfs_close(hf);
            hfs_umount(vol);
            return -1;
        }
        /* exactly what hcopy -m does with a MacBinary II header (zero dates) */
        ent.fdflags = (short)(be16(f->finfo + 8) & ~(HFS_FNDR_ISONDESK | HFS_FNDR_HASBEENINITED | HFS_FNDR_RESERVED));
        ent.crdate = d_ltime(0);
        ent.mddate = d_ltime(0);
        if (hfs_fsetattr(hf, &ent) != 0 || hfs_close(hf) != 0) {
            say(L, "ERROR: set attributes %s: %s", f->rel, hfs_error ? hfs_error : "?");
            hfs_umount(vol);
            return -1;
        }
    }
    if (hfs_stat(vol, ":Mac OS Folder", &ent) != 0 || !(ent.flags & HFS_ISDIR)) {
        say(L, "ERROR: Mac OS Folder missing from the new volume");
        hfs_umount(vol);
        return -1;
    }
    *blessed = ent.cnid;
    if (hfs_umount(vol) != 0) {
        say(L, "ERROR: libhfs unmount: %s", hfs_error ? hfs_error : "?");
        return -1;
    }
    say(L, "  HFS volume: %zu folders, %zu files", t->nd, t->nf);
    return 0;
}

/* 7c/7d: add a MacBinary II file (the packaged Debugger Switch or Power Debugger) to a folder inside
 * "Mac OS Folder" of a finished disk image, through libhfs, with the same attributes hcopy -m gives it
 * (as build_hfs). The folder is created if it is missing: an image built here has no "Control Panels"
 * folder (VERIFIED 2026-12-18; the goldens have an empty one). */
static int add_to_system_folder(const logger *L, const char *img, const char *folder, const char *macbin)
{
    buf_t mb = {0};
    hfsvol *vol;
    hfsfile *hf;
    hfsdirent ent;
    char type[5], creator[5], name[32], hp[96], dp[64];
    uint32_t dlen, rlen;
    size_t roff;
    if (read_file(macbin, &mb) != 0 || mb.n < 128 || mb.p[1] < 1 || mb.p[1] > 31) {
        say(L, "ERROR: cannot read %s", macbin);
        free(mb.p);
        return -1;
    }
    dlen = be32(mb.p + 83);
    rlen = be32(mb.p + 87);
    roff = 128 + (((size_t)dlen + 127) & ~(size_t)127);
    if (roff + rlen > mb.n) {
        say(L, "ERROR: %s is not a complete MacBinary file", macbin);
        free(mb.p);
        return -1;
    }
    memcpy(name, mb.p + 2, mb.p[1]);
    name[mb.p[1]] = 0;
    memcpy(type, mb.p + 65, 4);
    memcpy(creator, mb.p + 69, 4);
    type[4] = creator[4] = 0;
    snprintf(hp, sizeof hp, ":Mac OS Folder:%s:%s", folder, name);
    if (!(vol = hfs_mount(img, 1, HFS_MODE_RDWR))) {
        say(L, "ERROR: libhfs mount %s: %s", img, hfs_error ? hfs_error : "?");
        free(mb.p);
        return -1;
    }
    snprintf(dp, sizeof dp, ":Mac OS Folder:%s", folder);
    if (hfs_stat(vol, dp, &ent) != 0) {
        if (hfs_mkdir(vol, dp) != 0) {
            say(L, "ERROR: create folder %s: %s", dp, hfs_error ? hfs_error : "?");
            hfs_umount(vol);
            free(mb.p);
            return -1;
        }
        say(L, "  created folder %s", dp);
    }
    if (!(hf = hfs_create(vol, hp, type, creator))) {
        say(L, "ERROR: create %s: %s", hp, hfs_error ? hfs_error : "?");
        hfs_umount(vol);
        free(mb.p);
        return -1;
    }
    if ((dlen && hfs_write(hf, mb.p + 128, dlen) != (unsigned long)dlen) || hfs_setfork(hf, 1) != 0 ||
        (rlen && hfs_write(hf, mb.p + roff, rlen) != (unsigned long)rlen) || hfs_fstat(hf, &ent) != 0) {
        say(L, "ERROR: write %s: %s", hp, hfs_error ? hfs_error : "?");
        hfs_close(hf);
        hfs_umount(vol);
        free(mb.p);
        return -1;
    }
    ent.fdflags = (short)((mb.p[73] << 8 | mb.p[101]) & ~(HFS_FNDR_ISONDESK | HFS_FNDR_HASBEENINITED | HFS_FNDR_RESERVED));
    ent.crdate = d_ltime(0);
    ent.mddate = d_ltime(0);
    free(mb.p);
    if (hfs_fsetattr(hf, &ent) != 0 || hfs_close(hf) != 0 || hfs_umount(vol) != 0) {
        say(L, "ERROR: finish %s: %s", hp, hfs_error ? hfs_error : "?");
        return -1;
    }
    say(L, "  added %s (%s/%s, data %lu B, rsrc %lu B)", hp, type, creator, (unsigned long)dlen, (unsigned long)rlen);
    return 0;
}

static void pm_entry(unsigned char *disk, int idx, uint32_t start, uint32_t count, const char *name,
                     const char *type, uint32_t status)
{
    unsigned char *e = disk + 512 * idx;
    memset(e, 0, 512);
    e[0] = 'P'; e[1] = 'M';
    put32(e + 4, 3);
    put32(e + 8, start);
    put32(e + 12, count);
    memcpy(e + 16, name, strlen(name));
    memcpy(e + 48, type, strlen(type));
    put32(e + 80, 0);
    put32(e + 84, count);
    put32(e + 88, status);
}

static int build_disk(const logger *L, const char *hfs_img, const buf_t *two_ldr, const unsigned char boot[1024],
                      unsigned long blessed, const char *out)
{
    size_t total = (size_t)TOTAL_SECS * 512;
    unsigned char *disk = calloc(1, total), *e;
    FILE *f;
    size_t k, mdbs[2];
    int i;
    if (!disk)
        return -1;
    disk[0] = 'E'; disk[1] = 'R';
    put16(disk + 2, 512);
    put32(disk + 4, TOTAL_SECS);
    pm_entry(disk, 1, 1, 63, "Apple", "Apple_partition_map", 0x33);
    pm_entry(disk, 2, PREP_START, PREP_SECS, "MacOSPrep", "Apple_MacOSPrep", 0x3B);
    e = disk + 1024;
    put32(e + 92, 0);                    /* LgBootStart */
    put32(e + 96, (uint32_t)two_ldr->n); /* BootSize */
    put32(e + 100, 0x100000);            /* BootAddr */
    put32(e + 104, 0);
    put32(e + 108, 0x100000);            /* BootEntry */
    put32(e + 112, 0);
    memcpy(e + 120, "powerpc", 7);
    pm_entry(disk, 3, HFS_START, HFS_SECS, "Copland HD", "Apple_HFS", 0x40000037);
    memcpy(disk + (size_t)PREP_START * 512, two_ldr->p, two_ldr->n);
    f = fopen(hfs_img, "rb");
    if (!f || (k = fread(disk + (size_t)HFS_START * 512, 1, (size_t)HFS_SECS * 512, f)) != (size_t)HFS_SECS * 512) {
        say(L, "ERROR: cannot read the HFS volume back");
        if (f)
            fclose(f);
        free(disk);
        return -1;
    }
    fclose(f);
    memcpy(disk + (size_t)HFS_START * 512, boot, 1024);
    /* P4: bless Mac OS Folder (drFndrInfo[0] and [5]) in the primary and alternate MDB */
    mdbs[0] = (size_t)HFS_START * 512 + 1024;
    mdbs[1] = (size_t)HFS_START * 512 + (size_t)(HFS_SECS - 2) * 512;
    for (i = 0; i < 2; i++) {
        if (disk[mdbs[i]] != 'B' || disk[mdbs[i] + 1] != 'D') {
            say(L, "ERROR: no HFS MDB at 0x%zx", mdbs[i]);
            free(disk);
            return -1;
        }
        put32(disk + mdbs[i] + 92, (uint32_t)blessed);
        put32(disk + mdbs[i] + 112, (uint32_t)blessed);
    }
    say(L, "  applied P4    blessed Mac OS Folder (CNID %lu)", blessed);
    if (write_file(out, disk, total) != 0) {
        say(L, "ERROR: cannot write %s", out);
        free(disk);
        return -1;
    }
    free(disk);
    return 0;
}

/* ------------------------------------------------------------------------------------------- */

/* ------------------------------------------------------------------------- machines and memory */
/* Models and maximums follow MODEL_PROFILES (tests/b2s_stress_env/copland_stress_env.py) and
 * documentation/architecture/hardware-model.md. The three "primary" machines are the project's
 * test machines; the others reuse the image of their family. */
static const gp_machine MACHINES[] = {
    {"pm7500", "Power Macintosh 7500/100", "pm7500", GP_FAMILY_PCI, 1024, 1},
    {"pm7200", "Power Macintosh 7200/75 and 7200/90", "pm7200", GP_FAMILY_PCI, 512, 0},
    {"pm8500", "Power Macintosh 8500/120", "pm8500", GP_FAMILY_PCI, 1024, 0},
    {"pm9500", "Power Macintosh 9500/120 and 9500/132", "pm9500", GP_FAMILY_PCI, 1280, 0},
    {"pmg3dt", "Power Macintosh G3 Desktop (beige)", "BeigeG3", GP_FAMILY_GOSSAMER, 768, 1},
    {"pm7100", "Power Macintosh 7100/66 and 7100/80", "pm7100", GP_FAMILY_PDM, 136, 1},
    {"pm6100", "Power Macintosh 6100 and Performa 6110CD\xE2\x80\x93" "6118CD", "pm6100", GP_FAMILY_PDM, 264, 0},
    {"pm8100", "Power Macintosh 8100", "pm8100", GP_FAMILY_PDM, 264, 0},
};

const gp_machine *gp_machines(size_t *count)
{
    if (count)
        *count = sizeof MACHINES / sizeof *MACHINES;
    return MACHINES;
}

const gp_machine *gp_machine_by_id(const char *id)
{
    size_t i;
    for (i = 0; id && i < sizeof MACHINES / sizeof *MACHINES; i++)
        if (strcmp(MACHINES[i].id, id) == 0)
            return &MACHINES[i];
    return NULL;
}

/* Copland needs 32 MB (F-03). NuBus machines have 8 MB on the board plus SIMMs: 8 + 64 and 8 + 128
 * are the verified 7100 sizes, 8 + 256 the 6100/8100 maximum (16 + 16 stops in the loader). */
size_t gp_machine_ram_choices(const gp_machine *m, int *out, size_t n)
{
    static const int pci[] = {32, 64, 128, 256, 512, 768, 1024, 1280}, pdm[] = {72, 136, 264};
    const int *src = m->family == GP_FAMILY_PDM ? pdm : pci;
    size_t cnt = m->family == GP_FAMILY_PDM ? sizeof pdm / sizeof *pdm : sizeof pci / sizeof *pci, i, k = 0;
    for (i = 0; i < cnt && k < n; i++)
        if (src[i] <= m->ram_max)
            out[k++] = src[i];
    return k;
}

static int ram_ok(const gp_machine *m, int ram)
{
    int v[16];
    size_t n = gp_machine_ram_choices(m, v, 16), i;
    for (i = 0; i < n; i++)
        if (v[i] == ram)
            return 1;
    return 0;
}

/* The bank layouts the project's harness uses (ram_mb_to_bank_args, tnt_ram_bank_args,
 * gossamer_ram_bank_args, pdm_ram_bank_args). */
void gp_emulator_ram_args(const gp_machine *m, int ram_mb, char *out, size_t outn)
{
    int bank, left, n = 1;
    size_t k = 0;
    out[0] = 0;
    if (m->family == GP_FAMILY_PDM) {
        left = ram_mb - 8;
        bank = left / 2;
    } else if (m->family == GP_FAMILY_GOSSAMER && ram_mb > 256) {
        left = ram_mb;
        bank = 256;
    } else {
        left = ram_mb;
        bank = ram_mb <= 128 ? ram_mb : 128;
    }
    while (left > 0 && k + 32 < outn) {
        k += (size_t)snprintf(out + k, outn - k, "%s--rambank%d_size %d", n > 1 ? " " : "", n, bank);
        left -= bank;
        n++;
    }
}

void gp_output_name(const gp_machine *m, gp_target target, int scsi_id, char *out, size_t outn)
{
    if (target == GP_TARGET_BLUESCSI)
        snprintf(out, outn, "HD%d0_512.hda", scsi_id);
    else
        snprintf(out, outn, "Copland_B4_EndUser_%s.img", m->file_tag);
}

/* ------------------------------------------------------------------------------------- the ROM */
static const struct {
    unsigned long sum;
    const char *name, *machines; /* space-separated machine ids, the first is the best guess */
} ROMS[] = {
    {0x9630C68BUL, "Power Mac 7200, 7500, 8500 and 9500", "pm7500 pm7200 pm8500 pm9500"},
    {0x79D68D63UL, "Power Macintosh G3 desktop", "pmg3dt"},
    {0x9B7A3AADUL, "Power Macintosh 7100 (newer ROM)", "pm7100"},
    {0x9FEB69B3UL, "Power Mac 6100, 7100 and 8100", "pm7100 pm6100 pm8100"},
};

int gp_identify_rom(const char *path, gp_rom_info *out, char *why, size_t whyn)
{
    struct stat st;
    unsigned char b[4];
    FILE *f;
    size_t i;
    memset(out, 0, sizeof *out);
    if (stat(path, &st) != 0 || !S_ISREG(st.st_mode) || !(f = fopen(path, "rb"))) {
        snprintf(why, whyn, "This file cannot be read.");
        return -1;
    }
    if (fread(b, 1, 4, f) != 4 || st.st_size != 4 * 1024 * 1024) {
        fclose(f);
        snprintf(why, whyn, "This is not a 4 MB Power Macintosh ROM file.");
        return -1;
    }
    fclose(f);
    out->checksum = (unsigned long)be32(b);
    for (i = 0; i < sizeof ROMS / sizeof *ROMS; i++)
        if (ROMS[i].sum == out->checksum) {
            char id[16];
            size_t k = strcspn(ROMS[i].machines, " ");
            memcpy(id, ROMS[i].machines, k);
            id[k] = 0;
            out->name = ROMS[i].name;
            out->machine = gp_machine_by_id(id);
        }
    return 0;
}

int gp_rom_fits(const gp_rom_info *rom, const gp_machine *m)
{
    size_t i, n = strlen(m->id);
    for (i = 0; i < sizeof ROMS / sizeof *ROMS; i++)
        if (ROMS[i].sum == rom->checksum) {
            const char *p = ROMS[i].machines;
            while (*p) {
                size_t k = strcspn(p, " ");
                if (k == n && memcmp(p, m->id, n) == 0)
                    return 1;
                p += k;
                while (*p == ' ')
                    p++;
            }
        }
    return 0;
}

/* ----------------------------------------------------------------------- what the user dropped */
static int is_dir(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0 && S_ISDIR(st.st_mode);
}

static int file_exists(const char *p)
{
    struct stat st;
    return stat(p, &st) == 0;
}

static int ends_with_ci(const char *s, const char *suf)
{
    size_t a = strlen(s), b = strlen(suf);
    return a >= b && strcasecmp(s + a - b, suf) == 0;
}

int gp_resolve_source(const char *path, gp_source *out, char *why, size_t whyn)
{
    struct stat st;
    const char *rel = DEBUG_REL;
    char cand[PATH_MAX], probe[PATH_MAX];
    DIR *dh;
    struct dirent *de;
    memset(out, 0, sizeof *out);
    if (!path || stat(path, &st) != 0) {
        snprintf(why, whyn, "This item cannot be read.");
        return -1;
    }
    if (S_ISREG(st.st_mode)) {
        if (!ends_with_ci(path, ".sit")) {
            snprintf(why, whyn, "This is not the \"Copland D11E4.sit\" archive.");
            return -1;
        }
        out->kind = 1;
        snprintf(out->path, sizeof out->path, "%s", path);
        return 0;
    }
    if (!S_ISDIR(st.st_mode)) {
        snprintf(why, whyn, "This is neither a folder nor the archive.");
        return -1;
    }
    /* a folder that holds the archive */
    snprintf(cand, sizeof cand, "%s/Copland D11E4.sit", path);
    if (file_exists(cand)) {
        out->kind = 1;
        snprintf(out->path, sizeof out->path, "%s", cand);
        return 0;
    }
    if ((dh = opendir(path)) != NULL) {
        int found = 0;
        while ((de = readdir(dh)) != NULL)
            if (ends_with_ci(de->d_name, ".sit")) {
                snprintf(cand, sizeof cand, "%s/%s", path, de->d_name);
                found++;
            }
        closedir(dh);
        if (found == 1) {
            out->kind = 1;
            snprintf(out->path, sizeof out->path, "%s", cand);
            return 0;
        }
    }
    /* the unpacked release, entered at any level down to "Mac OS 8 D11E4 (Debug)" */
    for (;;) {
        if (rel[0])
            snprintf(cand, sizeof cand, "%s/%s", path, rel);
        else
            snprintf(cand, sizeof cand, "%s", path);
        snprintf(probe, sizeof probe, "%s/Mac OS Folder", cand);
        if (is_dir(probe)) {
            out->kind = 2;
            snprintf(out->path, sizeof out->path, "%s", cand);
            return 0;
        }
        if (!rel[0])
            break;
        rel = strchr(rel, '/');
        rel = rel ? rel + 1 : "";
    }
    snprintf(why, whyn, "This folder holds neither \"Copland D11E4.sit\" nor the unpacked release.");
    return -1;
}

/* ------------------------------------------------------------------------------- host programs */
/* The full path of this program's own file; 0 on success. */
static int self_exe(char *out, size_t outn)
{
#if defined(_WIN32)
    return gp_win_self_exe(out, outn);
#elif defined(__APPLE__)
    char raw[PATH_MAX], real[PATH_MAX];
    uint32_t n = sizeof raw;
    if (_NSGetExecutablePath(raw, &n) != 0 || !realpath(raw, real) || strlen(real) >= outn)
        return -1;
    strcpy(out, real);
    return 0;
#else
    ssize_t n = readlink("/proc/self/exe", out, outn - 1);
    if (n <= 0)
        return -1;
    out[n] = 0;
    return 0;
#endif
}

static char bundle_ca[PATH_MAX];

const char *gp_bundle_ca_file(void) { return bundle_ca[0] ? bundle_ca : NULL; }

void gp_bundle_env(void)
{
#ifndef _WIN32
    /* the folders GLib was built with (Homebrew's, on Mac OS X) are not on the user's machine; a
     * download carries GLib's TLS module and settings schemas itself, beside the program. Windows
     * needs none of this: GLib finds lib/ and share/ beside its own DLLs. */
    static const char *const roots[] = {"../Resources", ".."}; /* Mac OS X app; other layouts */
    char exe[PATH_MAX], p[PATH_MAX], *s;
    size_t i;
    if (self_exe(exe, sizeof exe) != 0 || !(s = strrchr(exe, '/')))
        return;
    *s = 0;
    for (i = 0; i < sizeof roots / sizeof *roots; i++) {
        snprintf(p, sizeof p, "%s/%s/lib/gio/modules", exe, roots[i]);
        if (!is_dir(p))
            continue;
        if (!getenv("GIO_MODULE_DIR"))
            setenv("GIO_MODULE_DIR", p, 1);
        snprintf(p, sizeof p, "%s/%s/share/glib-2.0/schemas", exe, roots[i]);
        if (is_dir(p) && !getenv("GSETTINGS_SCHEMA_DIR"))
            setenv("GSETTINGS_SCHEMA_DIR", p, 1);
        snprintf(p, sizeof p, "%s/%s/share", exe, roots[i]);
        if (is_dir(p)) {
            const char *old = getenv("XDG_DATA_DIRS");
            char v[2 * PATH_MAX];
            snprintf(v, sizeof v, "%s:%s", p, old && old[0] ? old : "/usr/local/share:/usr/share");
            setenv("XDG_DATA_DIRS", v, 1);
        }
        snprintf(p, sizeof p, "%s/%s/share/ca-certificates/cacert.pem", exe, roots[i]);
        if (file_exists(p))
            snprintf(bundle_ca, sizeof bundle_ca, "%s", p);
        return;
    }
#endif
}

char *gp_default_repo_root(const char *argv0)
{
    char exe[PATH_MAX], *d1, *r;
    (void)argv0;
    if (self_exe(exe, sizeof exe) != 0)
        return NULL;
    d1 = dirname(exe); /* .../copland-os/tools/power-patcher */
    r = malloc(strlen(d1) + 8);
    if (r)
        sprintf(r, "%s/../..", d1);
    return r;
}

/* enduserpatch / mkcfmapp: the given folder, beside the program, then the checkout's build. */
static int find_tool(const gp_options *opt, const char *root, const char *name, char *out, size_t outn)
{
    char exe[PATH_MAX];
    if (opt->tools_dir && opt->tools_dir[0]) {
        snprintf(out, outn, "%s/%s" GP_EXE, opt->tools_dir, name);
        if (access(out, X_OK) == 0)
            return 0;
    }
    if (self_exe(exe, sizeof exe) == 0) {
        char *d;
        d = dirname(exe);
        snprintf(out, outn, "%s/%s" GP_EXE, d, name);
        if (access(out, X_OK) == 0)
            return 0;
        snprintf(out, outn, "%s/../../build/Release/tools/host/%s" GP_EXE, d, name);
        if (access(out, X_OK) == 0)
            return 0;
    }
    snprintf(out, outn, "%s/build/Release/tools/host/%s" GP_EXE, root, name);
    return access(out, X_OK) == 0 ? 0 : -1;
}

/* Copy an optional ZIP (documentation, or internally the emulator settings) next to the image. */
static int copy_alongside(const logger *L, const char *src, const char *out_dir, const char *what)
{
    char dst[PATH_MAX], *copy;
    buf_t z;
    if (!src || !src[0]) {
        say(L, "  no %s given (skipped)", what);
        return 0;
    }
    copy = xstrdup(src);
    snprintf(dst, sizeof dst, "%s/%s", out_dir, basename(copy));
    free(copy);
    if (read_file(src, &z) != 0 || write_file(dst, z.p, z.n) != 0) {
        say(L, "ERROR: cannot copy %s %s", what, src);
        return -1;
    }
    free(z.p);
    say(L, "  copied %s", dst);
    return 0;
}

/* ------------------------------------------------- NuBus Power Macintosh (6100, 7100, 8100) stage */
/* C port of the 7100 builder's first scripts (mk_pm7100_img.py, addres.py, nvrm_set.py and the
 * boot-block / pmBootSize edits; owner decisions 2026-12-06). The developer builder is now
 * tools/scripts/build_pm7100.sh (tools/host/pm7100disk). F-26 and F-27 come
 * with the B3 patch set, and F-28 is left out by building with a 256 MB memory ceiling. */
typedef struct {
    unsigned char type[4];
    int id, has_name;
    unsigned attrs, name_len;
    const unsigned char *name, *data;
    uint32_t len;
} res_t;

typedef struct {
    res_t *r;
    size_t n;
    unsigned attrs;
} resmap;

static int res_parse(const buf_t *f, resmap *out)
{
    uint32_t doff, moff, dlen, mlen;
    const unsigned char *m;
    unsigned tl, nlo, nt, k;
    size_t cap = 0;
    memset(out, 0, sizeof *out);
    if (f->n < 16)
        return -1;
    doff = be32(f->p); moff = be32(f->p + 4); dlen = be32(f->p + 8); mlen = be32(f->p + 12);
    if ((size_t)doff + dlen > f->n || (size_t)moff + mlen > f->n || mlen < 30)
        return -1;
    m = f->p + moff;
    out->attrs = be16(m + 22);
    tl = be16(m + 24);
    nlo = be16(m + 26);
    if (tl + 2u > mlen)
        return -1;
    nt = (be16(m + tl) + 1u) & 0xFFFF;
    for (k = 0; k < nt; k++) {
        const unsigned char *te = m + tl + 2 + 8 * k;
        unsigned cnt, rf, j;
        if (tl + 2 + 8 * (k + 1) > mlen)
            goto bad;
        cnt = be16(te + 4) + 1u;
        rf = be16(te + 6);
        for (j = 0; j < cnt; j++) {
            const unsigned char *e = m + tl + rf + 12 * j;
            uint32_t off;
            unsigned nmo;
            res_t *r;
            if (tl + rf + 12 * (j + 1) > mlen)
                goto bad;
            if (out->n == cap) {
                cap = cap ? cap * 2 : 256;
                out->r = realloc(out->r, cap * sizeof *out->r);
            }
            r = &out->r[out->n];
            memset(r, 0, sizeof *r);
            memcpy(r->type, te, 4);
            r->id = (int16_t)be16(e);
            nmo = be16(e + 2);
            r->attrs = e[4];
            off = be32(e + 4) & 0xFFFFFF;
            if (off + 4 > dlen)
                goto bad;
            r->len = be32(f->p + doff + off);
            if ((uint64_t)off + 4 + r->len > dlen)
                goto bad;
            r->data = f->p + doff + off + 4;
            if (nmo != 0xFFFF) {
                if (nlo + nmo + 1u > mlen || nlo + nmo + 1u + m[nlo + nmo] > mlen)
                    goto bad;
                r->has_name = 1;
                r->name_len = m[nlo + nmo];
                r->name = m + nlo + nmo + 1;
            }
            out->n++;
        }
    }
    return 0;
bad:
    free(out->r);
    memset(out, 0, sizeof *out);
    return -1;
}

static const res_t *res_find(const resmap *rm, const char *type, int id)
{
    size_t i;
    for (i = 0; i < rm->n; i++)
        if (memcmp(rm->r[i].type, type, 4) == 0 && rm->r[i].id == id)
            return &rm->r[i];
    return NULL;
}

/* A resource fork holding rm's resources, grouped by type in first-seen order (addres.py build()). */
static int res_build(const resmap *rm, buf_t *out)
{
    size_t i, j, ntypes = 0, data = 0, names = 0, mlen, total, doff = 256, p, nref = 0, npos = 0;
    int *first = malloc((rm->n + 1) * sizeof *first); /* index of the first resource of each type */
    unsigned char *b, *m;
    if (!first)
        return -1;
    for (i = 0; i < rm->n; i++) {
        for (j = 0; j < i; j++)
            if (memcmp(rm->r[j].type, rm->r[i].type, 4) == 0)
                break;
        if (j == i)
            first[ntypes++] = (int)i;
        data += 4 + (size_t)rm->r[i].len;
        if (rm->r[i].has_name)
            names += 1 + rm->r[i].name_len;
    }
    mlen = 28 + 2 + 8 * ntypes + 12 * rm->n + names;
    total = doff + data + mlen;
    if (ntypes == 0 || data > 0xFFFFFF || mlen > 0xFFFF || !(b = calloc(1, total))) {
        free(first);
        return -1;
    }
    put32(b, (uint32_t)doff);
    put32(b + 4, (uint32_t)(doff + data));
    put32(b + 8, (uint32_t)data);
    put32(b + 12, (uint32_t)mlen);
    m = b + doff + data;
    memcpy(m, b, 16);
    put16(m + 22, (uint16_t)rm->attrs);
    put16(m + 24, 28);
    put16(m + 26, (uint16_t)(28 + 2 + 8 * ntypes + 12 * rm->n));
    put16(m + 28, (uint16_t)(ntypes - 1));
    p = doff;
    for (i = 0; i < ntypes; i++) {
        unsigned char *te = m + 30 + 8 * i;
        size_t cnt = 0;
        memcpy(te, rm->r[first[i]].type, 4);
        put16(te + 6, (uint16_t)(2 + 8 * ntypes + 12 * nref));
        for (j = (size_t)first[i]; j < rm->n; j++) {
            const res_t *r = &rm->r[j];
            unsigned char *e;
            if (memcmp(r->type, te, 4) != 0)
                continue;
            e = m + 28 + 2 + 8 * ntypes + 12 * nref;
            put16(e, (uint16_t)r->id);
            if (r->has_name) {
                unsigned char *nm = m + 28 + 2 + 8 * ntypes + 12 * rm->n + npos;
                put16(e + 2, (uint16_t)npos);
                nm[0] = (unsigned char)r->name_len;
                memcpy(nm + 1, r->name, r->name_len);
                npos += 1 + r->name_len;
            } else {
                put16(e + 2, 0xFFFF);
            }
            put32(e + 4, (uint32_t)(p - doff));
            e[4] = (unsigned char)r->attrs;
            put32(b + p, r->len);
            memcpy(b + p + 4, r->data, r->len);
            p += 4 + (size_t)r->len;
            nref++;
            cnt++;
        }
        put16(te + 4, (uint16_t)(cnt - 1));
    }
    free(first);
    out->p = b;
    out->n = total;
    return 0;
}

static int hfs_get_fork(hfsvol *vol, const char *path, int fork, buf_t *out, hfsdirent *ent)
{
    hfsfile *hf = hfs_open(vol, path);
    unsigned long n;
    out->p = NULL;
    out->n = 0;
    if (!hf)
        return -1;
    if (hfs_fstat(hf, ent) != 0 || hfs_setfork(hf, fork) != 0) {
        hfs_close(hf);
        return -1;
    }
    n = fork ? ent->u.file.rsize : ent->u.file.dsize;
    out->p = malloc(n ? n : 1);
    if (!out->p || (n && hfs_read(hf, out->p, n) != n)) {
        hfs_close(hf);
        free(out->p);
        out->p = NULL;
        return -1;
    }
    out->n = n;
    return hfs_close(hf);
}

/* Replace a fork's content and keep the file's dates (as the project's own builds do). */
static int hfs_put_fork(hfsvol *vol, const char *path, int fork, const buf_t *in, const hfsdirent *was)
{
    hfsfile *hf = hfs_open(vol, path);
    hfsdirent e;
    unsigned long old = fork ? was->u.file.rsize : was->u.file.dsize;
    if (!hf)
        return -1;
    if (hfs_setfork(hf, fork) != 0 || (in->n < old && hfs_truncate(hf, in->n) != 0) ||
        hfs_seek(hf, 0, HFS_SEEK_SET) != 0 || hfs_write(hf, in->p, in->n) != in->n || hfs_fstat(hf, &e) != 0) {
        hfs_close(hf);
        return -1;
    }
    e.crdate = was->crdate;
    e.mddate = was->mddate;
    if (hfs_fsetattr(hf, &e) != 0) {
        hfs_close(hf);
        return -1;
    }
    return hfs_close(hf);
}

static int type_is(const unsigned char *pm, const char *type)
{
    return strncmp((const char *)pm + 48, type, 32) == 0;
}

/* NuBus machines: 'nvrm' 0 of the Mac OS Loader gets the loader's own NuBus boot settings: nvramrc = 'ofpt' -15,
 *    boot-command = 'ofpt' -14, load-base = 'ofpt' 131. Same length, edited in place in rs. */
static uint16_t nv_sum(const unsigned char *p)
{
    uint32_t a = 0;
    int i;
    for (i = 0; i < 0x800; i += 2)
        a += be16(p + i);
    return (uint16_t)((a + (a >> 16)) & 0xFFFF);
}

static int pdm_loader_nvrm(const logger *L, buf_t *rs)
{
    buf_t nv, rc, cmd, lb;
    unsigned char *P, save[0x800];
    const unsigned char *str[10];
    unsigned len[10], here = 0x34 + 40, top = 0x800, i;
    char hex[16];
    unsigned long base;
    if (find_resource(rs, "nvrm", 0, &nv) != 0 || find_resource(rs, "ofpt", -15, &rc) != 0 ||
        find_resource(rs, "ofpt", -14, &cmd) != 0 || find_resource(rs, "ofpt", 131, &lb) != 0 || nv.n < 0x800) {
        say(L, "ERROR: Mac OS Loader lacks 'nvrm' 0 or 'ofpt' -15 / -14 / 131");
        return -1;
    }
    P = nv.p;
    if (P[0] != 0x12 || P[1] != 0x75 || P[3] != 8 || nv_sum(P) != 0xFFFF) {
        say(L, "ERROR: Mac OS Loader 'nvrm' 0 is not an Open Firmware settings block");
        return -1;
    }
    while (rc.n && rc.p[rc.n - 1] == 0)
        rc.n--;
    while (cmd.n && cmd.p[cmd.n - 1] == 0)
        cmd.n--;
    while (lb.n && lb.p[lb.n - 1] == 0)
        lb.n--;
    if (lb.n == 0 || lb.n >= sizeof hex) {
        say(L, "ERROR: Mac OS Loader 'ofpt' 131 (load-base) is not as expected");
        return -1;
    }
    memcpy(hex, lb.p, lb.n);
    hex[lb.n] = 0;
    base = strtoul(hex, NULL, 16);
    memcpy(save, P, 0x800);
    for (i = 0; i < 10; i++) {
        unsigned o = be16(save + 0x34 + 4 * i), l = be16(save + 0x36 + 4 * i);
        if (o + l > 0x800) {
            say(L, "ERROR: Mac OS Loader 'nvrm' 0 has a string outside the block");
            return -1;
        }
        str[i] = save + o;
        len[i] = l;
    }
    str[8] = rc.p; /* nvramrc */
    len[8] = (unsigned)rc.n;
    str[9] = cmd.p; /* boot-command */
    len[9] = (unsigned)cmd.n;
    put32(P + 0x10 + 16, (uint32_t)base); /* load-base, the fifth number */
    memset(P + here, 0, 0x800 - here);
    for (i = 0; i < 10; i++) {
        if (len[i] + here >= top) {
            say(L, "ERROR: the boot settings do not fit the settings block");
            return -1;
        }
        top -= len[i];
        memmove(P + top, str[i], len[i]);
        put16(P + 0x34 + 4 * i, (uint16_t)top);
        put16(P + 0x36 + 4 * i, (uint16_t)len[i]);
    }
    put16(P + 6, (uint16_t)here);
    put16(P + 8, (uint16_t)top);
    put16(P + 4, 0);
    put16(P + 4, (uint16_t)~nv_sum(P));
    if (nv_sum(P) != 0xFFFF) {
        say(L, "ERROR: settings block checksum");
        return -1;
    }
    say(L, "  Mac OS Loader 'nvrm' 0: nvramrc %u B, boot-command %u B, load-base 0x%lx", len[8], len[9], base);
    return 0;
}

/* What the machine stage puts on the disk, gathered and checked before the disk is built. */
typedef struct {
    buf_t loader;            /* our SCSI loader */
    buf_t boot2;             /* 'boot' 2 with its settings table; empty for NuBus machines */
    buf_t mdvr;              /* 'MDVR' 48 of the release's "Drive Setup" */
    buf_t locale;            /* the resource fork of LocaleObjectsBundle, which lm points into */
    resmap lm;
    const res_t *kchr, *itlc;
} selfstart_t;

static void selfstart_free(selfstart_t *ss)
{
    free(ss->loader.p);
    free(ss->boot2.p);
    free(ss->mdvr.p);
    free(ss->locale.p);
    free(ss->lm.r);
}

static int buf_copy(buf_t *to, const buf_t *from)
{
    free(to->p);
    to->n = from->n;
    if (!(to->p = malloc(from->n ? from->n : 1)))
        return -1;
    memcpy(to->p, from->p, from->n);
    return 0;
}

/* The unpacked release keeps "Drive Setup" three folders above the Debug folder; unar -k visible
 * writes its resource fork beside it as an AppleDouble file. */
static int drive_setup_from_folder(const logger *L, tree_t *t, const char *debug_dir)
{
    char path[PATH_MAX];
    unsigned char finfo[16];
    buf_t f = {0};
    snprintf(path, sizeof path, "%s/../../../%s.rsrc", debug_dir, DRIVE_SETUP);
    if (read_file(path, &f) != 0 || appledouble(&f, &t->drive_setup, finfo) != 0) {
        say(L, "ERROR: \"Drive Setup\" is missing: the disk driver comes from it. Choose Copland D11E4.sit, "
               "or the whole release unpacked with `unar -k visible`");
        free(f.p);
        return -1;
    }
    free(f.p);
    return 0;
}

static int load_code(const logger *L, const char *root, int local_files, const char *name, const char *sha,
                     buf_t *out)
{
    char path[PATH_MAX];
    snprintf(path, sizeof path, "%s/config/boot/selfstart/%s", root, name);
    if (read_file(path, out) != 0 || out->n == 0) {
        say(L, "ERROR: the patch files in %s are incomplete (get them from GitHub again)", root);
        return -1;
    }
    switch (gp_ss_check_code(out->p, out->n, sha, local_files)) {
    case 0:
        return 0;
    case 1:
        say(L, "  NOTE: %s is not the build this program was tested with", name);
        return 0;
    default:
        say(L, "ERROR: %s is not the build this program was tested with (get the patch files from GitHub again)",
            name);
        return -1;
    }
}

static int selfstart_load(const logger *L, tree_t *t, const char *root, int local_files, gp_family family,
                          selfstart_t *ss)
{
    static const unsigned char BOOT_COMMAND[] = "BootMacOS\rbye";
    const gp_file *bundle = find_file(t, "Mac OS Folder/System Libraries/LocaleObjectsBundle");
    const gp_file *ldr = find_file(t, "Mac OS Folder/Mac OS Loader");
    unsigned char script[sizeof GOSSAMER_FS];
    buf_t code = {0}, r, ofpt;
    gp_ss_set sets[2];
    char hex[65], why[256];
    size_t n;
    int rc;

    if (load_code(L, root, local_files, "SelfStartLoader.bin", LOADER_SHA256, &ss->loader) != 0)
        return -1;
    if (t->drive_setup.n == 0 || find_resource(&t->drive_setup, "MDVR", 48, &r) != 0) {
        say(L, "ERROR: the release's \"Drive Setup\" holds no 'MDVR' 48 (the disk driver)");
        return -1;
    }
    sha256_hex(r.p, r.n, hex);
    if (strcmp(hex, MDVR_48_SHA256) != 0) {
        say(L, "ERROR: the disk driver in \"Drive Setup\" is not the original one");
        return -1;
    }
    if (buf_copy(&ss->mdvr, &r) != 0)
        return -1;
    if (!bundle || buf_copy(&ss->locale, &bundle->rsrc) != 0 || res_parse(&ss->locale, &ss->lm) != 0 ||
        !(ss->kchr = res_find(&ss->lm, "KCHR", 0)) || !(ss->itlc = res_find(&ss->lm, "itlc", 0))) {
        say(L, "ERROR: the release's LocaleObjectsBundle holds no 'KCHR' 0 and 'itlc' 0");
        return -1;
    }
    if (family == GP_FAMILY_PDM)
        return 0;

    /* 'boot' 2: our code and the two sets of start settings, Open Firmware 1.0.5's and 2.0f1's */
    if (!ldr || find_resource(&ldr->rsrc, "ofpt", 4177, &ofpt) != 0) {
        say(L, "ERROR: Mac OS Loader has no 'ofpt' 4177 (Apple's start script)");
        return -1;
    }
    sha256_hex(ofpt.p, ofpt.n, hex);
    if (strcmp(hex, OFPT_4177_SHA256) != 0) {
        say(L, "ERROR: Mac OS Loader 'ofpt' 4177 is not the original start script");
        return -1;
    }
    memset(sets, 0, sizeof sets);
    sets[0].mask = GP_SS_AUTO_BOOT | GP_SS_USE_NVRAMRC;
    sets[0].value = GP_SS_AUTO_BOOT | GP_SS_USE_NVRAMRC;
    sets[0].has_load_base = 1;
    sets[0].load_base = 0x600000;
    sets[0].nvramrc = ofpt.p;
    sets[0].nvramrc_len = (long)ofpt.n;
    sets[0].boot_command = BOOT_COMMAND;
    sets[0].boot_command_len = sizeof BOOT_COMMAND - 1;
    n = gp_ss_forth_text(GOSSAMER_FS, sizeof GOSSAMER_FS, script, &sets[1].has_load_base, &sets[1].load_base);
    sets[1].mask = GP_SS_AUTO_BOOT | GP_SS_USE_NVRAMRC;
    sets[1].value = GP_SS_AUTO_BOOT; /* the G3 needs no nvramrc: switched off, and emptied */
    sets[1].nvramrc = script;
    sets[1].nvramrc_len = 0;
    sets[1].boot_command = script;
    sets[1].boot_command_len = (long)n;
    if (load_code(L, root, local_files, "SelfStartBoot2.bin", BOOT2_CODE_SHA256, &code) != 0) {
        free(code.p);
        return -1;
    }
    rc = gp_ss_boot2(code.p, code.n, sets, &ss->boot2.p, &ss->boot2.n, why, sizeof why);
    free(code.p);
    if (rc != 0)
        say(L, "ERROR: %s", why);
    return rc;
}

/* (1) the System file gets 'KCHR' 0 and 'itlc' 0 (the ROM's InitResources needs them), Open Firmware
 * machines also 'boot' 2; NuBus machines' Mac OS Loader gets its boot settings. */
static int machine_volume(const logger *L, const char *img, gp_family family, const selfstart_t *ss)
{
    static const char SYS[] = ":Mac OS Folder:System", LDR[] = ":Mac OS Folder:Mac OS Loader";
    buf_t sys = {0}, ldr = {0}, nsys = {0};
    resmap ms = {0};
    hfsdirent e_sys, e_ldr;
    hfsvol *vol;
    res_t add[3];
    int rc = -1, n_add = 0, i;

    add[n_add] = *ss->kchr;
    add[n_add++].attrs &= ~0x04u; /* not preloaded */
    add[n_add] = *ss->itlc;
    add[n_add++].attrs &= ~0x04u;
    if (ss->boot2.n) {
        memset(&add[n_add], 0, sizeof add[n_add]);
        memcpy(add[n_add].type, "boot", 4);
        add[n_add].id = 2;
        add[n_add].attrs = 0x50; /* system heap, locked */
        add[n_add].data = ss->boot2.p;
        add[n_add].len = (uint32_t)ss->boot2.n;
        n_add++;
    }
    if (!(vol = hfs_mount(img, 1, HFS_MODE_RDWR))) {
        say(L, "ERROR: libhfs mount %s: %s", img, hfs_error ? hfs_error : "?");
        return -1;
    }
    if (hfs_get_fork(vol, SYS, 1, &sys, &e_sys) != 0 || res_parse(&sys, &ms) != 0) {
        say(L, "ERROR: cannot read the System file from the new image");
        goto out;
    }
    for (i = 0; i < n_add; i++) {
        res_t *r;
        char type[5] = "";
        memcpy(type, add[i].type, 4);
        if (res_find(&ms, type, add[i].id)) {
            say(L, "ERROR: the System file already has '%s' %d", type, add[i].id);
            goto out;
        }
        if (!(r = realloc(ms.r, (ms.n + 1) * sizeof *ms.r)))
            goto out;
        ms.r = r;
        ms.r[ms.n++] = add[i];
        say(L, "  System: added '%s' %d (%lu B)", type, add[i].id, (unsigned long)add[i].len);
    }
    if (res_build(&ms, &nsys) != 0) {
        say(L, "ERROR: cannot build the System file's resources");
        goto out;
    }
    memcpy(nsys.p + 16, sys.p + 16, 240); /* the fork's reserved bytes, as they were */
    if (hfs_put_fork(vol, SYS, 1, &nsys, &e_sys) != 0) {
        say(L, "ERROR: cannot write the System file's resources: %s", hfs_error ? hfs_error : "?");
        goto out;
    }
    if (family == GP_FAMILY_PDM &&
        (hfs_get_fork(vol, LDR, 1, &ldr, &e_ldr) != 0 || pdm_loader_nvrm(L, &ldr) != 0 ||
         hfs_put_fork(vol, LDR, 1, &ldr, &e_ldr) != 0)) {
        say(L, "ERROR: cannot update the Mac OS Loader");
        goto out;
    }
    rc = 0;
out:
    if (hfs_umount(vol) != 0 && rc == 0) {
        say(L, "ERROR: libhfs unmount: %s", hfs_error ? hfs_error : "?");
        rc = -1;
    }
    free(sys.p);
    free(ldr.p);
    free(nsys.p);
    free(ms.r);
    return rc;
}

static int machine_stage(const logger *L, const char *img, gp_family family, const selfstart_t *ss)
{
    unsigned char hd[64 * 512], w[4];
    uint32_t loader_at = 0, mdvr_at = 0, bs;
    FILE *f;
    char why[256];
    int i, hfs_i = -1, prep_i = -1;

    if (machine_volume(L, img, family, ss) != 0)
        return -1;

    /* (2) the two driver partitions after the volume */
    if (gp_ss_add_drivers(img, ss->loader.p, ss->loader.n, ss->mdvr.p, ss->mdvr.n, &loader_at, &mdvr_at, why,
                          sizeof why) != 0) {
        say(L, "ERROR: %s", why);
        return -1;
    }
    say(L, "  driver partitions: our loader at block %lu, the SCSI Manager 4.3 driver at block %lu",
        (unsigned long)loader_at, (unsigned long)mdvr_at);

    /* (3) boot blocks: no test of low-memory $17B bit 1 (HFS boot block +0x1B0: 673C -> 4E71)
     * (4) NuBus: MacOSPrep pmBootSize 0x121D -> 0x121E (takes in the boot script's NUL) */
    if (!(f = fopen(img, "r+b")) || fread(hd, 1, sizeof hd, f) != sizeof hd) {
        say(L, "ERROR: cannot reopen the new image");
        if (f)
            fclose(f);
        return -1;
    }
    for (i = 1; i < 64 && hd[i * 512] == 'P' && hd[i * 512 + 1] == 'M'; i++) {
        if (hfs_i < 0 && type_is(hd + i * 512, "Apple_HFS"))
            hfs_i = i;
        if (prep_i < 0 && type_is(hd + i * 512, "Apple_MacOSPrep"))
            prep_i = i;
    }
    if (hfs_i < 0 || prep_i < 0) {
        say(L, "ERROR: the new image has no Apple_HFS or Apple_MacOSPrep partition");
        goto bad;
    }
    if (fseeko(f, (off_t)be32(hd + hfs_i * 512 + 8) * 512 + 0x1B0, SEEK_SET) != 0 || fread(w, 1, 2, f) != 2 ||
        !((w[0] == 0x67 && w[1] == 0x3C) || (w[0] == 0x4E && w[1] == 0x71))) {
        say(L, "ERROR: boot block +0x1B0 is not as expected");
        goto bad;
    }
    w[0] = 0x4E;
    w[1] = 0x71;
    if (fseeko(f, (off_t)be32(hd + hfs_i * 512 + 8) * 512 + 0x1B0, SEEK_SET) != 0 || fwrite(w, 1, 2, f) != 2)
        goto cannot;
    if (family == GP_FAMILY_PDM) {
        bs = be32(hd + prep_i * 512 + 96);
        if (bs != 0x121D && bs != 0x121E) {
            say(L, "ERROR: MacOSPrep pmBootSize is 0x%lx, expected 0x121D", (unsigned long)bs);
            goto bad;
        }
        put32(hd + prep_i * 512 + 96, 0x121E);
        if (fseeko(f, (off_t)prep_i * 512, SEEK_SET) != 0 || fwrite(hd + prep_i * 512, 1, 512, f) != 512)
            goto cannot;
    }
    if (fclose(f) != 0) {
        say(L, "ERROR: cannot write the boot block changes");
        return -1;
    }
    say(L, "  boot block +0x1B0 -> 4E71%s", family == GP_FAMILY_PDM ? "; MacOSPrep pmBootSize -> 0x121E" : "");
    return 0;
cannot:
    say(L, "ERROR: cannot write the boot block changes");
bad:
    fclose(f);
    return -1;
}

/* ---------------------------------------------------------------------------------------- build */
/* goldenpatch prints one checkpoint line per step. Collect them, count the steps, and show the last
 * lines only when the step fails. */
typedef struct {
    char *p;
    size_t n, cap;
    unsigned steps;
} collect_t;

static void collect_line(void *ud, const char *line)
{
    collect_t *c = ud;
    size_t k = strlen(line);
    if (c->n + k + 2 > c->cap) {
        c->cap = (c->n + k + 2) * 2;
        c->p = realloc(c->p, c->cap);
    }
    memcpy(c->p + c->n, line, k);
    c->n += k;
    c->p[c->n++] = '\n';
    c->p[c->n] = 0;
    while (*line == ' ') /* run() indents a program's lines */
        line++;
    if (strncmp(line, "OP ", 3) == 0) /* goldenpatch's per-step checkpoint lines */
        c->steps++;
}

static int run_collected(const logger *L, char *const argv[], unsigned *steps)
{
    collect_t c = {0};
    logger Lc = {collect_line, &c};
    int rc = run(&Lc, argv, NULL, 0);
    if (rc != 0 && c.p) {
        const char *q = c.p + c.n;
        int lines = 0;
        while (q > c.p && lines < 26)
            if (*--q == '\n')
                lines++;
        while (*q == '\n')
            q++;
        while (*q) {
            size_t k = strcspn(q, "\n");
            say(L, "%.*s", (int)k, q);
            q += k + (q[k] == '\n');
        }
    }
    if (rc == 0 && c.p) { /* a step that succeeded may still have something to tell the user */
        const char *q = c.p;
        while (*q) {
            size_t k = strcspn(q, "\n"), in = strspn(q, " ");
            if (in < k && strncmp(q + in, "WARNING:", 8) == 0)
                say(L, "  %.*s", (int)(k - in), q + in);
            q += k + (q[k] == '\n');
        }
    }
    if (steps)
        *steps = c.steps;
    free(c.p);
    return rc;
}

static const char *family_name(gp_family f)
{
    return f == GP_FAMILY_PCI ? "Power Macintosh 7500" : f == GP_FAMILY_GOSSAMER ? "beige G3" : "Power Macintosh 7100";
}

int gp_build(const gp_options *opt, gp_log_fn fn, void *ud)
{
    logger L = {fn, ud};
    const gp_machine *M = opt->machine;
    char work[PATH_MAX] = "", hex[65], srchex[65] = "", why[256];
    char root[PATH_MAX], pef[PATH_MAX], gpef[PATH_MAX], bpef[PATH_MAX], sysdir[PATH_MAX], goldenpatch[PATH_MAX], qtlib[PATH_MAX + 64];
    char enduser[PATH_MAX], mkcfmapp[PATH_MAX], dswpef[PATH_MAX], dswbin[PATH_MAX], pdpef[PATH_MAX], pdbin[PATH_MAX];
    char outname[64], outimg[PATH_MAX], b2[PATH_MAX], hfs[PATH_MAX], b3[PATH_MAX], report[PATH_MAX];
    char commit[128] = "unknown", ramarg[16], ramargs[160], dswhex[65], pdhex[65] = "";
    gp_source src;
    gp_rom_info rom;
    tree_t t = {0};
    buf_t sit = {0}, two_ldr, bootres, ldr_rsrc_copy = {0};
    unsigned char boot[1024];
    unsigned long blessed = 0;
    int rc = -1, have_rom = 0, have_pd, ceiling;
    time_t now = time(NULL);
    struct stat st;
    selfstart_t ss = {0};
    FILE *rf;

    say(&L, "Power Patcher prototype %s", GP_VERSION);
    say(&L, "Stage: %s %s, %s", CH_STAGE_VERSION, CH_STAGE_NAME, CH_STAGE_BATCH);
    if (!M || !opt->out_dir || !opt->out_dir[0]) {
        say(&L, "ERROR: choose a machine and a folder to save to");
        return -1;
    }
    if (!ram_ok(M, opt->ram_mb)) {
        say(&L, "ERROR: %d MB is not a memory size for the %s", opt->ram_mb, M->name);
        return -1;
    }
    if (opt->target == GP_TARGET_BLUESCSI && (opt->scsi_id < 0 || opt->scsi_id > 6)) {
        say(&L, "ERROR: the SCSI ID must be 0 to 6");
        return -1;
    }
    if (gp_resolve_source(opt->source_path, &src, why, sizeof why) != 0) {
        say(&L, "ERROR: Copland D11E4: %s", why);
        return -1;
    }
    if (opt->system7_image && opt->system7_image[0])
        say(&L, "NOTE: a System 7.5 disk is no longer needed (not used)");
    if (!opt->files_root || !realpath(opt->files_root, root)) {
        say(&L, "ERROR: the patch files are not here yet (get them from GitHub first)");
        return -1;
    }
    snprintf(pef, sizeof pef, "%s/config/pef/canonical/68kExceptionVectors.pef", root);
    snprintf(gpef, sizeof gpef, "%s/config/pef/canonical/GestaltHardware.pef", root);
    snprintf(bpef, sizeof bpef, "%s/config/pef/canonical/BlockStorageServer.pef", root);
    snprintf(sysdir, sizeof sysdir, "%s/config/pef/canonical", root);
    snprintf(dswpef, sizeof dswpef, "%s/config/pef/canonical/DebuggerSwitch.pef", root);
    snprintf(pdpef, sizeof pdpef, "%s/config/pef/canonical/PowerDebugger.pef", root);
    if (!file_exists(pef) || !file_exists(gpef) || !file_exists(bpef) ||
        sha256_file(dswpef, dswhex) != 0) {
        say(&L, "ERROR: the patch files in %s are incomplete (get them from GitHub again)", root);
        return -1;
    }
    have_pd = sha256_file(pdpef, pdhex) == 0;
    /* End-user stage tools (owner decision 2026-12-15, Study C option (b)): the committed C99
     * enduserpatch and mkcfmapp. */
    if (find_tool(opt, root, "goldenpatch", goldenpatch, sizeof goldenpatch) != 0 ||
        find_tool(opt, root, "enduserpatch", enduser, sizeof enduser) != 0 ||
        find_tool(opt, root, "mkcfmapp", mkcfmapp, sizeof mkcfmapp) != 0) {
        say(&L, "ERROR: the helper programs goldenpatch, enduserpatch and mkcfmapp are missing (they belong "
                "beside this program)");
        return -1;
    }
    if (mkdir(opt->out_dir, 0755) != 0 && errno != EEXIST) {
        say(&L, "ERROR: cannot create output folder %s", opt->out_dir);
        return -1;
    }
    gp_output_name(M, opt->target, opt->scsi_id, outname, sizeof outname);
    snprintf(outimg, sizeof outimg, "%s/%s", opt->out_dir, outname);
    if (file_exists(outimg) && !opt->overwrite) {
        say(&L, "ERROR: %s already exists (choose another folder, delete it, or allow overwriting)", outimg);
        return -1;
    }
    gp_emulator_ram_args(M, opt->ram_mb, ramargs, sizeof ramargs);
    say(&L, "Machine: %s, %d MB, %s", M->name, opt->ram_mb,
        opt->target == GP_TARGET_BLUESCSI ? "real hardware with a BlueSCSI adapter" : "emulator");
    if (opt->rom_path && opt->rom_path[0]) {
        if (gp_identify_rom(opt->rom_path, &rom, why, sizeof why) != 0) {
            say(&L, "  ROM: %s (not used)", why);
        } else {
            have_rom = 1;
            say(&L, "  ROM: checksum %08lX, %s", rom.checksum, rom.name ? rom.name : "not one this program knows");
            if (rom.name && !gp_rom_fits(&rom, M))
                say(&L, "  NOTE: this ROM belongs to another machine than the one chosen");
        }
    }

    snprintf(work, sizeof work, "%s/.gp-work-XXXXXX", opt->out_dir);
    if (!mkdtemp(work)) {
        say(&L, "ERROR: cannot create a work folder in %s", opt->out_dir);
        work[0] = 0;
        return -1;
    }

    /* 1. the release */
    if (src.kind == 1) {
        say(&L, "[1/8] Checking %s", src.path);
        if (read_file(src.path, &sit) != 0) {
            say(&L, "ERROR: cannot read %s", src.path);
            goto done;
        }
        sha256_hex(sit.p, sit.n, srchex);
        if (strcmp(srchex, SIT_SHA256) != 0) {
            free(sit.p);
            say(&L, "ERROR: this is not the original Copland D11E4.sit (SHA-256 %s)", srchex);
            goto done;
        }
        say(&L, "  SHA-256 %s (original D11E4 release)", srchex);
        say(&L, "  reading it (each part checked against the archive's own CRC-16)");
        if (tree_from_sit(&L, &t, &sit) != 0) {
            free(sit.p);
            goto done;
        }
        free(sit.p);
        if (quicktime_check(&L, &t.qt_data, &t.qt_rsrc, "the archive") != 0)
            goto done;
    } else {
        say(&L, "[1/8] Reading the unpacked release in %s", src.path);
        if (quicktime_check_folder(&L, src.path) != 0 ||
            walk(&L, &t, src.path, "") != 0 || drive_setup_from_folder(&L, &t, src.path) != 0)
            goto done;
    }
    qsort(t.f, t.nf, sizeof *t.f, cmp_file);
    say(&L, "  %zu folders, %zu files from \"Mac OS 8 D11E4 (Debug)\"", t.nd, t.nf);
    {   /* two folders a booted system has and the release lacks; goldenpatch's last install needs
         * them (the frozen Python made them itself, with hfsutils) */
        static const char *const extra[2] = {"Mac OS Folder/Preferences",
                                             "Mac OS Folder/Preferences/ColorSync\xE2\x84\xA2 Profiles"};
        size_t i, j;
        for (i = 0; i < 2; i++) {
            for (j = 0; j < t.nd && strcmp(t.d[j], extra[i]) != 0; j++)
                ;
            if (j == t.nd && tree_dir(&t, extra[i]) != 0)
                goto done;
        }
    }

    if (selfstart_load(&L, &t, root, opt->local_files, M->family, &ss) != 0)
        goto done;

    /* 2. Alpha + B2 (+ the beige G3's own patches) */
    say(&L, "[2/8] Alpha and B2 patches");
    {
        gp_file *finder = find_file(&t, "Mac OS Folder/Finder");
        size_t padded;
        if (!finder || finder->rsrc.n < 16) {
            say(&L, "ERROR: the Finder's resource fork is missing%s", src.kind == 2
                    ? " (the folder must be unpacked with `unar -k visible`, which keeps resource forks; "
                      "or give the .sit itself)" : "");
            goto done;
        }
        if (apply_patches(&L, &t, ALPHA, sizeof ALPHA / sizeof *ALPHA) != 0)
            goto done;
        padded = (finder->rsrc.n + 2047) / 2048 * 2048; /* its 2,048 B allocation, as on v3/B2 */
        finder->rsrc.p = realloc(finder->rsrc.p, padded);
        memset(finder->rsrc.p + finder->rsrc.n, 0, padded - finder->rsrc.n);
        finder->rsrc.n = padded;
        if (finder_outer_banks(&L, &finder->rsrc) != 0)
            goto done;
    }
    {
        gp_file *ldr = find_file(&t, "Mac OS Folder/Mac OS Loader");
        if (!ldr || find_resource(&ldr->rsrc, "2ldr", 1, &two_ldr) != 0 ||
            find_resource(&ldr->rsrc, "boot", 1, &bootres) != 0 || two_ldr.n != 4637 || bootres.n != 1024) {
            say(&L, "ERROR: Mac OS Loader '2ldr' 1 / 'boot' 1 not as expected");
            goto done;
        }
        memcpy(boot, bootres.p, 1024);
        memset(boot + 154, 0, 16); /* as on Alpha v3 */
        ldr_rsrc_copy.p = malloc(two_ldr.n);
        memcpy(ldr_rsrc_copy.p, two_ldr.p, two_ldr.n);
        ldr_rsrc_copy.n = two_ldr.n;
    }
    if (M->family == GP_FAMILY_GOSSAMER &&
        apply_patches(&L, &t, GOSSAMER, sizeof GOSSAMER / sizeof *GOSSAMER) != 0)
        goto done;

    /* 3. the fresh B2 disk */
    say(&L, "[3/8] Fresh B2 disk (%s image)", family_name(M->family));
    snprintf(hfs, sizeof hfs, "%s/hfs.img", work);
    snprintf(b2, sizeof b2, "%s/b2.img", work);
    snprintf(b3, sizeof b3, "%s/b3.img", work);
    if (build_hfs(&L, &t, hfs, &blessed) != 0 || build_disk(&L, hfs, &ldr_rsrc_copy, boot, blessed, b2) != 0)
        goto done;
    remove(hfs);

    /* 4. the project's B3 patch set, sized for the machine's memory (F-28). NuBus machines are
     *    built with a 256 MB ceiling, which leaves F-28 out (owner 2026-12-07). */
    ceiling = M->family == GP_FAMILY_PDM ? 256 : opt->ram_mb;
    snprintf(ramarg, sizeof ramarg, "%d", ceiling);
    say(&L, "[4/8] B3 patch set (memory ceiling %d MB)", ceiling);
    /* QuickTime: the unpacked release already holds both forks as files; from the archive they are
     * written beside the other work files (the resource fork raw, which goldenpatch accepts) */
    if (src.kind == 2) {
        snprintf(qtlib, sizeof qtlib, "%s/%s", src.path, QUICKTIME_LIB);
    } else {
        char qtrsrc[PATH_MAX + 8];
        snprintf(qtlib, sizeof qtlib, "%s/QuickTimeLib", work);
        snprintf(qtrsrc, sizeof qtrsrc, "%s.rsrc", qtlib);
        if (write_file(qtlib, t.qt_data.p, t.qt_data.n) != 0 || write_file(qtrsrc, t.qt_rsrc.p, t.qt_rsrc.n) != 0) {
            say(&L, "ERROR: cannot write the QuickTime library to %s", work);
            goto done;
        }
    }
    {
        /* goldenpatch's end-user mode: the golden path's installs on this fresh volume, with this
         * machine's ceiling. The beige G3 pre-patches went in file by file above (table GOSSAMER);
         * its identity install runs in goldenpatch (--gossamer-identity). */
        char *argv[] = {goldenpatch, "--end-user", "--files-root", root, "--src", b2, "--out", b3,
                        "--finder-menu-title", (char *)CH_STAGE_NAME, "--classic-compat", "--blue-box-68k-vectors", pef,
                        "--gestalt-hardware", gpef, "--block-storage-server", bpef, "--system-files", sysdir, "--ram-ceiling-mb", ramarg,
                        "--quicktime-library", qtlib,
                        M->family == GP_FAMILY_GOSSAMER ? "--gossamer-identity" : NULL, NULL};
        unsigned steps = 0;
        if (run_collected(&L, argv, &steps) != 0) {
            say(&L, "ERROR: the B3 patch step failed");
            goto done;
        }
        say(&L, "  %u patch steps applied%s", steps,
            M->family == GP_FAMILY_GOSSAMER ? " (beige G3: PSMotherboard accepts the machine's own name)" : "");
    }
    if (!opt->keep_work)
        remove(b2);

    /* 5. end-user stage */
    say(&L, "[5/8] End-user stage");
    {
        char *argv[] = {enduser, b3, "--in-place", "--no-debugger-traps", NULL};
        say(&L, "  debugger assert traps off");
        if (run(&L, argv, NULL, 0) != 0) {
            say(&L, "ERROR: the end-user stage failed");
            goto done;
        }
    }
    snprintf(dswbin, sizeof dswbin, "%s/DebuggerSwitch.bin", work);
    {
        char *argv[] = {mkcfmapp, dswpef, "--name", "Debugger Switch", "--type", "appe", "--creator", "CpDS",
                        "--size-kb", "256", "--size-flags", "0x1480", "--require-quit-answer", "--out", dswbin, NULL};
        if (run(&L, argv, NULL, 0) != 0) {
            say(&L, "ERROR: packaging the Debugger Switch failed");
            goto done;
        }
    }
    say(&L, "  Debugger Switch in Extensions%s", strcmp(dswhex, DEBUGGER_SWITCH_SHA256) == 0
            ? " (crashing programs quit, no freeze; crash log)"
            : " (not the build this program was tested with)");
    if (add_to_system_folder(&L, b3, "Extensions", dswbin) != 0)
        goto done;
    if (have_pd) {
        char *argv[] = {mkcfmapp, pdpef, "--name", "Power Debugger", "--creator", "CpDP", "--require-quit-answer",
                        "--out", pdbin, NULL};
        snprintf(pdbin, sizeof pdbin, "%s/PowerDebugger.bin", work);
        if (run(&L, argv, NULL, 0) != 0) {
            say(&L, "ERROR: packaging the Power Debugger failed");
            goto done;
        }
        say(&L, "  Power Debugger in Control Panels%s", strcmp(pdhex, POWER_DEBUGGER_SHA256) == 0
                ? " (debugger and crash log settings)" : " (not the build this program was tested with)");
        if (add_to_system_folder(&L, b3, "Control Panels", pdbin) != 0)
            goto done;
    } else {
        say(&L, "  NOTE: these patch files have no Power Debugger control panel yet (left out)");
    }

    /* 6. what the machine itself needs */
    say(&L, "[6/8] Machine stage: the disk starts by itself");
    if (machine_stage(&L, b3, M->family, &ss) != 0)
        goto done;

    /* 6b. the catalog clean-up, the last write to the volume (owner-approved 2026-12-20): libhfs
     *     wrote each fork's start block into the unused filStBlk/filRStBlk fields of the catalog
     *     file records (the stage-5 and stage-6 writes above included), and Apple's fsck_hfs calls
     *     any nonzero value damage. goldenpatch's own copy of the step ran before them; this
     *     one, goldenpatch --clear-start-blocks (the same C function), runs after. The image
     *     is the same volume for the BlueSCSI target, only the file name differs. */
    {
        char b3c[PATH_MAX];
        char *argv[] = {goldenpatch, "--clear-start-blocks", "--src", b3, "--out", b3c, NULL};
        snprintf(b3c, sizeof b3c, "%s/b3_clean.img", work);
        if (run(&L, argv, NULL, 0) != 0 || remove(b3) != 0 || rename(b3c, b3) != 0) {
            say(&L, "ERROR: the catalog clean-up step failed");
            goto done;
        }
        say(&L, "  catalog start-block fields cleared");
    }

    /* 7. the image, under the name its target wants */
    say(&L, "[7/8] Disk image");
    if (stat(b3, &st) != 0 || st.st_size % 512 != 0 || rename(b3, outimg) != 0 || sha256_file(outimg, hex) != 0) {
        say(&L, "ERROR: cannot put the finished image in %s", opt->out_dir);
        goto done;
    }
    say(&L, "  %s  %lld MB  SHA-256 %s", outname, (long long)(st.st_size >> 20), hex);
    if (opt->target == GP_TARGET_BLUESCSI)
        say(&L, "  BlueSCSI: a raw disk of 512-byte blocks for SCSI ID %d; copy it to the root of the SD card",
            opt->scsi_id);
    else
        say(&L, "  emulator: DingusPPC machine %s, memory %s", M->id, ramargs);

    /* 8. extras and the report */
    say(&L, "[8/8] Documentation and report");
    if (copy_alongside(&L, opt->docs_zip, opt->out_dir, "documentation ZIP") != 0)
        goto done;
    if (opt->files_commit && opt->files_commit[0]) {
        snprintf(commit, sizeof commit, "%.12s", opt->files_commit);
    } else {
        char *argv[] = {"git", "-C", root, "rev-parse", "--short=12", "HEAD", NULL};
        if (run(&L, argv, commit, sizeof commit) != 0)
            strcpy(commit, "unknown");
        commit[strcspn(commit, "\n")] = 0;
    }
    snprintf(report, sizeof report, "%s/Copland_B4_EndUser_build.txt", opt->out_dir);
    rf = fopen(report, "w");
    if (rf) {
        char ts[64];
        strftime(ts, sizeof ts, "%Y-%m-%d %H:%M:%S %Z", localtime(&now));
        fprintf(rf, "Copland D11E4 Beta B4 \"%s\" END-USER build (not a golden image; not the Golden Master)\n", CH_STAGE_NAME);
        fprintf(rf, "stage:        %s %s, %s\n", CH_STAGE_VERSION, CH_STAGE_NAME, CH_STAGE_BATCH);
        fprintf(rf, "built:        %s by power-patcher %s\n", ts, GP_VERSION);
        fprintf(rf, "machine:      %s\n", M->name);
        fprintf(rf, "memory:       %d MB (early kernel pool sized for at most %d MB)\n", opt->ram_mb, ceiling);
        fprintf(rf, "runs on:      %s\n", opt->target == GP_TARGET_BLUESCSI
                    ? "real hardware, BlueSCSI adapter" : "an emulator");
        fprintf(rf, "image:        %s\n", outname);
        fprintf(rf, "SHA-256:      %s\n", hex);
        fprintf(rf, "patch files:  github.com/SamwiseMerriadoc/Copland-Revamped commit %s%s\n", commit,
                opt->files_commit && opt->files_commit[0] ? "" : " (a local checkout; it may hold newer work)");
        if (srchex[0])
            fprintf(rf, "source:       Copland D11E4.sit %s\n", srchex);
        else
            fprintf(rf, "source:       unpacked Copland D11E4 release (each patched file was checked)\n");
        if (have_rom)
            fprintf(rf, "ROM:          checksum %08lX%s%s\n", rom.checksum, rom.name ? ", " : "",
                    rom.name ? rom.name : "");
        fprintf(rf, "\nstages\n");
        fprintf(rf, "  Alpha and B2 patches on a fresh disk built from the release\n");
        fprintf(rf, "  B3 patch set: --classic-compat, 68kExceptionVectors, GestaltHardware, BlockStorageServer\n");
        fprintf(rf, "  end-user: debugger assert traps off (runs with no debugger host)\n");
        fprintf(rf, "  catalog clean-up: filStBlk/filRStBlk cleared in every file record (Apple's fsck_hfs finds nothing)\n");
        fprintf(rf, "  end-user: Debugger Switch in Mac OS Folder:Extensions (switches the debugger nub off after "
                    "start-up%s)  %.16s\n", strcmp(dswhex, DEBUGGER_SWITCH_SHA256) == 0
                    ? "; keeps Preferences:Crash Log" : "; not the build this program was tested with", dswhex);
        if (have_pd)
            fprintf(rf, "  end-user: Power Debugger in Mac OS Folder:Control Panels (debugger and crash log settings, "
                        "applied at the next start-up)  %.16s\n", pdhex);
        else
            fprintf(rf, "  (these patch files hold no Power Debugger control panel)\n");
        fprintf(rf, "  self-start: our SCSI loader and the release's SCSI Manager 4.3 driver in two driver partitions; "
                    "'KCHR' 0 and 'itlc' 0 in the System file; boot block change\n");
        if (M->family == GP_FAMILY_PDM)
            fprintf(rf, "  NuBus machine: the loader's own boot settings\n");
        else
            fprintf(rf, "  Open Firmware machine: 'boot' 2 stores the start settings once\n");
        fprintf(rf, "\nhow to use it\n");
        if (opt->target == GP_TARGET_BLUESCSI) {
            fprintf(rf, "  Copy %s to the root folder of the BlueSCSI's SD card. The name gives the SCSI ID (%d),\n"
                        "  the unit (0) and the block size (512).\n", outname, opt->scsi_id);
            fprintf(rf, "  Real hardware has not been verified by the project yet.\n");
        } else {
            fprintf(rf, "  DingusPPC (the project's patched build): machine %s, memory %s\n", M->id, ramargs);
            if (!M->primary)
                fprintf(rf, "  This model reuses the %s image.\n", family_name(M->family));
        }
        fprintf(rf, "  The disk starts by itself: no key is held and nothing is typed.\n");
        if (M->family != GP_FAMILY_PDM)
            fprintf(rf, "  The first time, the Mac restarts once by itself: the disk then writes three Open Firmware\n"
                        "  settings (start automatically, the start script, the start command). To undo them,\n"
                        "  reset PRAM (Command-Option-P-R at startup), or type set-defaults and reset-all in Open\n"
                        "  Firmware. If a question-mark floppy shows although the disk is connected, reset PRAM.\n");
        fclose(rf);
        say(&L, "  wrote %s", report);
    }
    say(&L, "Done. %s is in %s", outname, opt->out_dir);
    rc = 0;

done:
    selfstart_free(&ss);
    tree_free(&t);
    free(ldr_rsrc_copy.p);
    if (!work[0])
        return rc;
    if (opt->keep_work)
        say(&L, "  work folder kept: %s", work);
    else
#ifdef _WIN32
        gp_win_remove_tree(work);
#else
        nftw(work, rm_cb, 16, FTW_DEPTH | FTW_PHYS);
#endif
    return rc;
}
