/*
 * goldenpatch.c — C port of the B2-S / Gossamer golden image builder (ADR-0009 Phase 3).
 *
 * Ports tools/image-analysis/b2s_golden_patcher.py @ 6899163 (frozen reference; ADR-0009
 * Decision 1). Full golden-path build:
 *   stage 1  Rule-15 destination guards + source read + SHA-256 (build_golden_image)
 *   stage 2  staging copy; for --gossamer the twelve winref prepatch ops
 *            (_apply_gossamer_prepatches -> gp.apply_patches_non_destructive, table generated
 *            into golden_prepatches.c by build/goldenpatch_src/extract_tables.py)
 *   stage 3  HFS volume expansion (expand_hfs_volume, via libcoplandhost ch_hfs_expand_volume;
 *            new_al_blk_siz is 4096, hardcoded in the frozen caller)
 *   stage 4a B2-S baseline patches (apply_b2s_patches, via b2s_apply.c and the generated table
 *            golden_b2s.{h,c} from build/goldenpatch_src/extract_b2s_tables.py;
 *            --perm-pool-2mb / --no-perm-pool-2mb gate the BASE-PermPool-* batch exactly as
 *            the frozen code does — last explicit flag wins, absent means off)
 *   stage 4b+ the remaining golden-path installs (stage4b.c), ported install by install and
 *            gated line-for-line against build/goldenpatch_src/golden_ops_ref_*.txt (Claude
 *            review 2026-12-14 09:06: each frozen install must be ported — replaying
 *            whole-image byte deltas is not a port). All of them are ported (2026-12-15),
 *            including the three post-write file adds the frozen tool makes with hfsutils
 *            (hfs_hcopy.c reproduces their bytes); the full per-op list and FINAL hash match
 *            the frozen tool on both machines. A NULL entry in the op table would still stop
 *            the tool before any output is written.
 *   stage 5  catalog_clear_start_blocks (owner-approved 2026-12-20, B4): clears filStBlk and
 *            filRStBlk in every catalog file record, the last step before the FINAL hash
 *            (documentation/research/findings/Disk_Catalog_Hygiene_2026-12-19.md). Not in the
 *            frozen tool. `--clear-start-blocks --src A --out B` runs this step alone, for the
 *            end-user patcher and the local 7100 builder, whose libhfs writes come later.
 * The tool builds golden-path images only: the stage-4b+ flags are required, and their
 * values are validated against the golden path (canonical PEF hashes, "Appalachia" title,
 * machine-default RAM ceiling, 256 MiB expansion, perm-pool off) before any work, so the
 * tool can never silently produce a partial or divergent golden.
 *
 * --quicktime-library PATH (item L14; required in both modes) names the data fork of D11E4's complete
 * QuickTimeLib ("Optional Pieces/QuickTimeLib" of the user's release), PATH.rsrc its resource fork, raw
 * or AppleDouble. It is Apple's and never in the repository; both forks are pinned in stage4b.c, and
 * the quicktime_library_install op puts it in place of the installed placeholder.
 *
 * End-user mode (--end-user; owner decision 2026-12-19, "Native route": the end-user patcher's B3
 * step without Python). The end-user patcher (tools/power-patcher, the patcher on Linux, Mac
 * OS X and Windows) builds a fresh B2 volume from the user's release and ran the frozen Python with
 * the golden-path flags but its own RAM ceiling. This mode runs the same port on such a volume:
 *  - --ram-ceiling-mb is required and may be any value from 1 MB up; 256 and below leave the F-28
 *    early-pool install out, as the frozen `if ceiling > 256` does (no checkpoint line).
 *  - --gossamer is refused: its twelve prepatches are image offsets of the golden B2 source, which
 *    a fresh volume does not share (the patcher applies the same changes file by file).
 *    --gossamer-identity runs the beige G3 identity install alone (the frozen
 *    install_psmotherboard_gossamer_compatible, which the patcher ran after the frozen tool).
 *  - --files-root DIR: tracked build inputs are read below DIR (the patcher's downloaded patch
 *    files) instead of the source tree this program was built from.
 *  - the last install takes the frozen end-user branch when the volume lacks its golden sibling
 *    file; the folders it needs must already exist (the frozen code would create them with
 *    hfsutils; the patcher builds them into the volume).
 *  - viewer_install: a "Desktop" file that is damaged, fragmented or cannot grow is left as it is and the
 *    step ends with a line "WARNING: ..." on stderr; on the golden path the same stops the build.
 *  - the output may not lie under assets/disk-images (Rule 15: goldens stay untouched).
 * Everything else (256 MiB expansion, perm-pool off, "Appalachia", classic compat, canonical PEFs,
 * the per-op list) is the golden path's. Without --end-user, --files-root and --gossamer-identity
 * are refused and the golden path is unchanged.
 *
 * Per-operation checkpoints (owner review 2026-12-13 14:06, rulings (ii)/(iv)): after EVERY
 * operation the tool prints its SHA-256 as an "OP nnn name sha" line, in the exact format of
 * the scratch per-operation driver (build/goldenpatch_src/perop_driver.py, untracked), so the
 * C list and the Python list diff line-for-line; the first differing line names the culprit.
 * The EXPAND geometry line and the FINAL line follow the same driver's format.
 *
 * Divergences from the frozen Python (all documented):
 *  - stdout carries the per-op hash list instead of the JSON summary (--json-report stays
 *    refused until the report port lands).
 *  - the frozen tool writes the output image and then runs hfsutils on it for the last three
 *    installs; here those adds run in memory (hfs_hcopy.c) and the image is written once,
 *    with the same final bytes. The frozen tool's canonical-PEF hash mismatch is a warning that proceeds with the given PEF, while
 *    here a non-canonical PEF dies before any work. Likewise --expand-mb must be exactly 256
 *    and --perm-pool-2mb is refused: the golden path is fixed (256 MiB expansion, perm-pool
 *    off).
 *  - uncaught Python ValueErrors (Rule 15, prepatch mismatch) print a clean
 *    "goldenpatch: <message>" and exit 1 instead of a traceback; messages are verbatim.
 *  - argparse's usage line and help wrapping are not reproduced; --help prints a plain
 *    listing. Unknown-flag and missing-required-argument errors keep argparse's wording and
 *    exit status 2. Invalid --expand-mb/--ram-ceiling-mb values likewise exit 2.
 *  - Path.resolve() symlink semantics: ch_abspath() resolves symlinks where the path exists
 *    (realpath on POSIX; MSVC _fullpath is lexical — symlinks unresolved there), absolute-path
 *    fallback otherwise.
 *  - --expand-mb beyond uint32 is refused (the frozen Python would attempt a gigantic
 *    allocation); --expand-mb <= 0 skips expansion exactly as the frozen "if expand_mb > 0".
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "stage_info.h" /* the stage name, version and batch: one place (Rule 23) */
#include "coplandhost/buf.h"
#include "coplandhost/sha256.h"
#include "coplandhost/hfs.h"
#include "coplandhost/hfs_expand.h"
#include "coplandhost/hfs_write.h"
#include "b2s_apply.h"
#include "golden_prepatches.h"
#include "stage4b.h"
#include "hfs_hcopy.h"

/* ------------------------------------------------------------------ CLI (argparse parity) */

typedef struct {
    const char *src; /* required */
    const char *out; /* NULL when absent */
    int in_place;
    long long expand_mb; /* default 256 */
    int gossamer;
    int perm_pool_2mb; /* last explicit --perm(-no)-pool-2mb wins; absent = frozen None -> off */
    /* Stage-4b+ flags: parsed here, then validated against the golden-path values before
     * any work runs (see the header note). */
    const char *finder_title; /* --finder-menu-title; must be "Appalachia" (B3 was "Piedmont"; B4 "Appalachia" from 2026-12-20) */
    int classic_compat;       /* --classic-compat; required on the golden path */
    const char *vectors_pef;  /* --blue-box-68k-vectors; must hash canonical */
    const char *gestalt_pef;  /* --gestalt-hardware; must hash canonical */
    const char *bss_pef;      /* --block-storage-server; must hash canonical */
    const char *system_dir;   /* --system-files; each file is pinned in stage4b.c */
    const char *quicktime_library; /* --quicktime-library; both forks are pinned in stage4b.c */
    const char *file_exchange_icon; /* --file-exchange-icon: local picture (Apple Inc.), SHA-256 checked; absent = committed drawing */
    long long ram_ceiling_mb; /* --ram-ceiling-mb; absent = machine default (frozen `or`) */
    int ram_ceiling_given;    /* distinguishes absent from an explicit value */
    const char *json_report;  /* --json-report; still refused (report not ported) */
    int end_user;             /* --end-user (see the header note) */
    int gossamer_identity;    /* --gossamer-identity (end-user mode only) */
    const char *files_root;   /* --files-root (end-user mode only) */
    int clear_only;           /* --clear-start-blocks: only the catalog clean-up step, SRC -> OUT */
} opts;

/* Rule-15 geometry staging file (<dst>.partial next to the output image) for stage 4a;
 * removed on every exit path, including ch_die. */
static char *g_tmp_path;

static void cleanup_tmp(void)
{
    if (g_tmp_path) {
        remove(g_tmp_path);
        free(g_tmp_path);
        g_tmp_path = NULL;
    }
}

static void usage(FILE *f)
{
    fputs("usage: goldenpatch --src SRC [options]\n"
          "\n"
          "Build Copland D11E4 B2-S (& Gossamer) golden image\n"
          "(golden-path build: all stages ported, stage 4b+ installs included;\n"
          "--json-report still refused; stage-4b+ flags are required and validated\n"
          "against the golden path; see the header comment for divergences)\n"
          "\n"
          "options:\n"
          "  --src SRC                   Source B2 disk image\n"
          "  --out OUT                   Output golden image path (Rule 15 safe)\n"
          "  --in-place                  Explicitly allow modifying --src in place\n"
          "  --expand-mb EXPAND_MB       Expand APM/HFS volume to N MiB (0 to skip)\n"
          "  --gossamer                  Also apply Beige G3 F-11..F-22 patches before expansion\n"
          "  --perm-pool-2mb             Force Mac OS Loader 2 MB permanent pool patch\n"
          "                             (default off on both machines; the patch stalls microkernel init)\n"
          "  --no-perm-pool-2mb          Keep original 64 KB Mac OS Loader permanent pool\n"
          "  --finder-menu-title TITLE   Rename the Finder milestone menu title (fmnu 512/518)\n"
          "  --blue-box-68k-vectors PEF  Install the 68kExceptionVectors library\n"
          "  --classic-compat            Beta B3 68K/classic compatibility fixes\n"
          "  --gestalt-hardware PEF      Install the GestaltHardware library\n"
          "  --block-storage-server PEF  Replace D11E4's BlockStorageServer with the rebuild\n"
          "  --system-files DIR          Folder with the project's power, sound and panel files\n"
          "                              (config/pef/canonical)\n"
          "  --quicktime-library PATH    Data fork of \"Optional Pieces/QuickTimeLib\" in your D11E4\n"
          "                              release; PATH.rsrc holds its resource fork\n"
          "  --file-exchange-icon PATH   Local picture (Apple Inc., not in the repository) for the File\n"
          "                              Exchange panel's icon; SHA-256 checked; default: committed drawing\n"
          "  --ram-ceiling-mb MB         Size the early kernel pool for this much RAM at most\n"
          "  --json-report PATH          Optional path to write JSON build report\n"
          "  --end-user                  End-user build of a fresh volume (the end-user patcher's\n"
          "                             B3 step): any RAM ceiling; see the header comment\n"
          "  --gossamer-identity         (end-user) the beige G3 identity install alone\n"
          "  --files-root DIR            (end-user) read tracked build inputs below DIR\n"
          "  --clear-start-blocks        Only the catalog clean-up step on SRC (needs --out; no other\n"
          "                             option): clear filStBlk/filRStBlk in every file record\n"
          "  -h, --help                  Show this listing and exit\n",
          f);
}

/* Match --name or --name=value; *val receives the inline value (NULL for --name value). */
static int flag_is(const char *a, const char *name, const char **val)
{
    size_t n = strlen(name);
    if (strcmp(a, name) == 0) {
        *val = NULL;
        return 1;
    }
    if (strncmp(a, name, n) == 0 && a[n] == '=') {
        *val = a + n + 1;
        return 1;
    }
    return 0;
}

static const char *want_value(int argc, char **argv, int *ip, const char *flag, const char *inline_val)
{
    if (inline_val)
        return inline_val;
    if (*ip + 1 >= argc) {
        fprintf(stderr, "goldenpatch: error: argument %s: expected one argument\n", flag);
        exit(2);
    }
    return argv[++(*ip)];
}

static void want_no_inline(const char *flag, const char *inline_val)
{
    if (inline_val) {
        fprintf(stderr, "goldenpatch: error: argument %s: ignored explicit argument '%s'\n", flag, inline_val);
        exit(2);
    }
}

/* argparse int() parity: optional surrounding whitespace, optional sign, full-string digits. */
static long long parse_int(const char *s, const char *flag)
{
    char *end;
    long long v;
    v = strtoll(s, &end, 10);
    if (end == s)
        goto bad;
    while (*end == ' ' || *end == '\t' || *end == '\n' || *end == '\v' || *end == '\f' || *end == '\r')
        end++;
    if (*end != '\0')
        goto bad;
    return v;
bad:
    fprintf(stderr, "goldenpatch: error: argument %s: invalid int value: '%s'\n", flag, s);
    exit(2);
}

static void hex_encode(const uint8_t *p, size_t n, char *out)
{
    static const char hx[] = "0123456789abcdef";
    size_t i;
    for (i = 0; i < n; i++) {
        out[2 * i] = hx[p[i] >> 4];
        out[2 * i + 1] = hx[p[i] & 15u];
    }
    out[2 * n] = '\0';
}

/* Canonical build-input hashes (frozen b2s_golden_patcher.py CANONICAL_*_SHA256, lines
 * 999 / 1001 / 2756 @ 6899163). Golden-path validation refuses a non-canonical PEF
 * before any work runs. */
#define CANONICAL_68K_VECTORS_SHA256 \
    "d3e98577f6a6e7d6cf55949e7bd7ef8017dead5b5dfe871de810819b436a6337"
#define CANONICAL_GESTALT_HW_SHA256 \
    "5fa7367745283bb68dfce6b5fab5eb45c2fe91e71440d3ad643a807ff6127198"
#define CANONICAL_BSS_SHA256 \
    "70120ef18cb3b90d9ab58d93b1e1d1313154cc1f23a0c1c059ff731768ed61ca"

/* Rule 15 for end-user builds: their output must never land among the goldens (as enduserpatch). */
static void refuse_golden_dir(const char *dst)
{
    char *dir = ch_dirname(dst);
    char *abs = ch_abspath(dir);
    for (char *p = abs; *p; p++)
        if (*p == '\\')
            *p = '/';
    if (strstr(abs, "/assets/disk-images") != NULL)
        ch_die("refusing to write an end-user image into %s (goldens stay untouched, Rule 15)", abs);
    free(abs);
    free(dir);
}

/* The frozen tool only warns on a non-canonical PEF and proceeds with the given bytes;
 * here the divergence would silently produce a non-golden image, so a mismatch dies
 * before any work. */
static void check_pef_canonical(const char *path, const char *canonical_sha)
{
    ch_buf b;
    char sha[65];
    ch_buf_init(&b);
    if (ch_read_file(path, &b) != 0)
        ch_die("cannot read PEF: %s", path);
    ch_sha256_hex(b.p, b.len, sha);
    if (strcmp(sha, canonical_sha) != 0)
        ch_die("%s: sha256 %s != canonical %s (the stage-4b+ tables bake in the canonical "
               "PEF bytes)", path, sha, canonical_sha);
    ch_buf_free(&b);
}

/* Final step of every image build (owner-approved 2026-12-20, Disk_Catalog_Hygiene_2026-12-19.md):
 * hfsutils/libhfs writes each fork's start block into the unused filStBlk/filRStBlk fields of a
 * catalog file record, and Apple's fsck_hfs flags any nonzero value. Clear both in every file
 * record, in place in the image buffer; v is open on a copy with the buffer's geometry. */
static void catalog_clear_step(ch_hfs *v, ch_buf *work, int *op)
{
    size_t files = 0, changed;
    char sha[65];
    changed = ch_hfs_clear_start_blocks(v, work, &files);
    ch_sha256_hex(work->p, work->len, sha);
    printf("OP %02d catalog_clear_start_blocks %s\n", ++*op, sha);
    printf("CATCLEAN file_records=%lu cleared=%lu\n", (unsigned long)files, (unsigned long)changed);
}

int main(int argc, char **argv)
{
    opts o;
    const char *unrecognized = NULL; /* first unrecognized token, if any */
    int i;
    ch_set_progname("goldenpatch");
    /* Keep the checkpoint list intact even if we die mid-run with stdout redirected. */
    setvbuf(stdout, NULL, _IOLBF, 4096);
    /* The stage-4a geometry temp file must not survive ch_die paths. */
    atexit(cleanup_tmp);

    memset(&o, 0, sizeof o);
    o.expand_mb = 256;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];
        const char *val;
        if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(stdout);
            return 0;
        }
        if (strcmp(a, "--") == 0) {
            /* No positional arguments exist; everything after -- is unrecognized. */
            if (!unrecognized)
                unrecognized = (i + 1 < argc) ? argv[i + 1] : "--";
            break;
        }
        if (flag_is(a, "--src", &val)) {
            o.src = want_value(argc, argv, &i, "--src", val);
        } else if (flag_is(a, "--out", &val)) {
            o.out = want_value(argc, argv, &i, "--out", val);
        } else if (flag_is(a, "--in-place", &val)) {
            want_no_inline("--in-place", val);
            o.in_place = 1;
        } else if (flag_is(a, "--expand-mb", &val)) {
            o.expand_mb = parse_int(want_value(argc, argv, &i, "--expand-mb", val), "--expand-mb");
        } else if (flag_is(a, "--gossamer", &val)) {
            want_no_inline("--gossamer", val);
            o.gossamer = 1;
        } else if (flag_is(a, "--perm-pool-2mb", &val)) {
            want_no_inline("--perm-pool-2mb", val);
            o.perm_pool_2mb = 1;
        } else if (flag_is(a, "--no-perm-pool-2mb", &val)) {
            want_no_inline("--no-perm-pool-2mb", val);
            o.perm_pool_2mb = 0;
        } else if (flag_is(a, "--finder-menu-title", &val)) {
            o.finder_title = want_value(argc, argv, &i, "--finder-menu-title", val);
        } else if (flag_is(a, "--blue-box-68k-vectors", &val)) {
            o.vectors_pef = want_value(argc, argv, &i, "--blue-box-68k-vectors", val);
        } else if (flag_is(a, "--classic-compat", &val)) {
            want_no_inline("--classic-compat", val);
            o.classic_compat = 1;
        } else if (flag_is(a, "--gestalt-hardware", &val)) {
            o.gestalt_pef = want_value(argc, argv, &i, "--gestalt-hardware", val);
        } else if (flag_is(a, "--system-files", &val)) {
            o.system_dir = want_value(argc, argv, &i, "--system-files", val);
        } else if (flag_is(a, "--quicktime-library", &val)) {
            o.quicktime_library = want_value(argc, argv, &i, "--quicktime-library", val);
        } else if (flag_is(a, "--file-exchange-icon", &val)) {
            o.file_exchange_icon = want_value(argc, argv, &i, "--file-exchange-icon", val);
        } else if (flag_is(a, "--block-storage-server", &val)) {
            o.bss_pef = want_value(argc, argv, &i, "--block-storage-server", val);
        } else if (flag_is(a, "--ram-ceiling-mb", &val)) {
            o.ram_ceiling_mb =
                parse_int(want_value(argc, argv, &i, "--ram-ceiling-mb", val), "--ram-ceiling-mb");
            o.ram_ceiling_given = 1;
        } else if (flag_is(a, "--json-report", &val)) {
            o.json_report = want_value(argc, argv, &i, "--json-report", val);
        } else if (flag_is(a, "--end-user", &val)) {
            want_no_inline("--end-user", val);
            o.end_user = 1;
        } else if (flag_is(a, "--gossamer-identity", &val)) {
            want_no_inline("--gossamer-identity", val);
            o.gossamer_identity = 1;
        } else if (flag_is(a, "--clear-start-blocks", &val)) {
            want_no_inline("--clear-start-blocks", val);
            o.clear_only = 1;
        } else if (flag_is(a, "--files-root", &val)) {
            o.files_root = want_value(argc, argv, &i, "--files-root", val);
        } else {
            if (!unrecognized)
                unrecognized = a;
        }
    }

    if (unrecognized) {
        fprintf(stderr, "goldenpatch: error: unrecognized arguments: %s\n", unrecognized);
        return 2;
    }
    if (!o.src) {
        fprintf(stderr, "goldenpatch: error: the following arguments are required: --src\n");
        return 2;
    }
    if (o.clear_only) {
        /* The standalone step (the end-user patcher and the 7100 builder call it after their own
         * libhfs writes). Rule 15: SRC is never modified; OUT must be a different file. */
        ch_buf img;
        ch_hfs v;
        int op = 0;
        char *s_res, *d_res;
        char sha[65];
        if (!o.out || o.in_place)
            ch_die("--clear-start-blocks needs --out (a path other than --src; Rule 15)");
        s_res = ch_abspath(o.src);
        d_res = ch_abspath(o.out);
        if (strcmp(s_res, d_res) == 0)
            ch_die("Refusing src == dst write (Rule 15)");
        free(s_res);
        free(d_res);
        ch_buf_init(&img);
        if (ch_read_file(o.src, &img) != 0)
            ch_die("cannot read source image: %s", o.src);
        ch_hfs_open(o.src, &v);
        ch_sha256_hex(img.p, img.len, sha);
        printf("# src_sha256=%s\n", sha);
        catalog_clear_step(&v, &img, &op);
        ch_hfs_close(&v);
        ch_sha256_hex(img.p, img.len, sha);
        printf("FINAL %s\n", sha);
        if (ch_write_file(o.out, img.p, img.len) != 0)
            ch_die("cannot write output image: %s", o.out);
        ch_buf_free(&img);
        return 0;
    }
    if (o.json_report) {
        ch_die("--json-report: not yet ported; the build report needs the frozen JSON "
               "summary pipeline (this build prints the per-op hash list instead)");
    }
    /* Golden-path input validation, before any work: the stage-4b+ tables bake in these
     * exact inputs (256 MiB expansion, perm-pool off, canonical PEFs, "Appalachia" title,
     * machine-default RAM ceiling, classic compat on). Divergent inputs would produce a
     * non-golden image or die mid-table, so they die here instead. */
    if (o.expand_mb != 256)
        ch_die("--expand-mb must be 256 for a golden-path build: the stage-4b+ tables were "
               "captured on the 256 MiB / 4096-allocation-block expansion geometry");
    if (o.perm_pool_2mb)
        ch_die("--perm-pool-2mb: the stage-4b+ tables were captured on the perm-pool-off "
               "path (the golden default); the BASE-PermPool-* batch must stay off");
    if (!o.finder_title || strcmp(o.finder_title, CH_STAGE_NAME) != 0)
        ch_die("--finder-menu-title must be \"%s\" (the golden-path title baked into "
               "the stage-4b+ tables); got %s",
               CH_STAGE_NAME, o.finder_title ? o.finder_title : "(absent)");
    fprintf(stderr, "goldenpatch: STAGE version \"%s\", name \"%s\", batch \"%s\"\n", CH_STAGE_VERSION,
            CH_STAGE_NAME, CH_STAGE_BATCH);
    if (!o.classic_compat)
        ch_die("--classic-compat is required: the stage-4b+ tables include all classic-compat "
               "installs (the golden path passes the flag)");
    if (!o.vectors_pef)
        ch_die("--blue-box-68k-vectors PEF is required (the golden path installs it)");
    if (!o.gestalt_pef)
        ch_die("--gestalt-hardware PEF is required (the golden path installs it)");
    if (!o.bss_pef)
        ch_die("--block-storage-server PEF is required (the golden path installs it)");
    if (!o.system_dir)
        ch_die("--system-files DIR is required (the golden path installs the files in it)");
    if (!o.quicktime_library)
        ch_die("the QuickTime library is needed: --quicktime-library PATH (the data fork of "
               "\"Optional Pieces/QuickTimeLib\" in your D11E4 release, its resource fork beside it as PATH.rsrc)");
    if (!o.end_user && (o.gossamer_identity || o.files_root))
        ch_die("--gossamer-identity and --files-root belong to --end-user builds");
    if (o.end_user) {
        if (o.gossamer)
            ch_die("--gossamer with --end-user: the prepatches are image offsets of the golden B2 "
                   "source; an end-user volume takes them file by file (use --gossamer-identity)");
        if (!o.ram_ceiling_given || o.ram_ceiling_mb < 1)
            ch_die("--end-user needs --ram-ceiling-mb (the machine's memory, 1 MB or more)");
    }
    {
        long long ceiling_default = o.gossamer ? 768 : 1024; /* frozen F28_DEFAULT_CEILING */
        long long ceiling = o.ram_ceiling_given ? o.ram_ceiling_mb : ceiling_default;
        if (!o.end_user && ceiling != ceiling_default)
            ch_die("--ram-ceiling-mb %lld differs from the %s default %lld; the stage-4b+ "
                   "tables bake in the F-28 early pool for the default ceiling",
                   ceiling, o.gossamer ? "gossamer" : "pm7500", ceiling_default);
        check_pef_canonical(o.vectors_pef, CANONICAL_68K_VECTORS_SHA256);
        check_pef_canonical(o.gestalt_pef, CANONICAL_GESTALT_HW_SHA256);
        check_pef_canonical(o.bss_pef, CANONICAL_BSS_SHA256);
    }

    /* ---------------------------------------------------------- stage 1: Rule-15 guards */
    /* Frozen order: normalize perm_pool_2mb (parsed above; last explicit flag wins,
     * absent -> off), then the two Rule-15 destination guards, then the source SHA-256. */
    if (o.out == NULL && !o.in_place) {
        ch_die("Refusing in-place write without --in-place or distinct --out path (Rule 15)");
    }
    char *src_res = ch_abspath(o.src);
    const char *dst_path = o.out ? o.out : o.src;
    char *dst_res = ch_abspath(dst_path);
    if (o.out != NULL && strcmp(dst_res, src_res) == 0 && !o.in_place) {
        ch_die("Refusing src == dst write without explicit --in-place (Rule 15)");
    }
    if (o.end_user)
        refuse_golden_dir(dst_path);

    ch_buf img;
    ch_buf_init(&img);
    if (ch_read_file(o.src, &img) != 0) {
        ch_die("cannot read source image: %s", o.src);
    }
    char src_sha[65];
    ch_sha256_hex(img.p, img.len, src_sha);

    if (o.end_user)
        printf("# machine=end-user%s ceiling=%lld\n", o.gossamer_identity ? " gossamer-identity" : "",
               o.ram_ceiling_mb);
    else
        printf("# machine=%s\n", o.gossamer ? "gossamer" : "pm7500");
    printf("# src_sha256=%s\n", src_sha);

    /* ------------------------------------------------------------- stage 2: staging copy */
    ch_buf work;
    ch_buf_init(&work);
    ch_buf_put(&work, img.p, img.len); /* shutil.copy2 content semantics */
    int op = 0;
    char sha[65];
    ch_sha256_hex(work.p, work.len, sha);
    printf("OP %02d staging_copy %s\n", ++op, sha);

    if (o.gossamer) {
        /* _apply_gossamer_prepatches: twelve winref specs in probe order, each verified
         * against the expected bytes before the replacement is written (probe
         * apply_patches_non_destructive semantics; a short read is a mismatch). */
        size_t k;
        for (k = 0; k < ch_golden_prepatches_n; k++) {
            const ch_golden_prepatch *pp = &ch_golden_prepatches[k];
            size_t avail = pp->offset < work.len ? work.len - pp->offset : 0;
            size_t cmp = avail < pp->expected_len ? avail : pp->expected_len;
            if (cmp != pp->expected_len || memcmp(work.p + pp->offset, pp->expected, cmp) != 0) {
                char exp_hex[2 * CH_GOLDEN_PREPATCH_MAX + 1];
                char cur_hex[2 * CH_GOLDEN_PREPATCH_MAX + 1];
                hex_encode(pp->expected, pp->expected_len, exp_hex);
                hex_encode(work.p + pp->offset, cmp, cur_hex);
                ch_die("Mismatch at 0x%llx (%s): expected %s, found %s",
                       (unsigned long long)pp->offset, pp->label, exp_hex, cur_hex);
            }
            memcpy(work.p + pp->offset, pp->replacement, pp->replacement_len);
            ch_sha256_hex(work.p, work.len, sha);
            printf("OP %02d %s %s\n", ++op, pp->name, sha);
        }
    }

    /* ------------------------------------------------------- stage 3: HFS volume expansion */
    if (o.expand_mb > 0) {
        ch_hfs v;
        ch_buf out;
        ch_hfs_expand_info info;
        if (o.expand_mb > (long long)UINT32_MAX) {
            ch_die("--expand-mb %lld exceeds the port's uint32 target range", o.expand_mb);
        }
        /* Geometry from the original source image; the bytes repacked are the current work
         * buffer (prepatched for gossamer) — the C analogue of the frozen bytearray. */
        ch_hfs_open(o.src, &v);
        ch_buf_init(&out);
        ch_hfs_expand_volume(&v, &work, (uint32_t)o.expand_mb, 4096u, &out, &info);
        ch_hfs_close(&v);
        ch_sha256_hex(out.p, out.len, sha);
        printf("OP %02d expand %s\n", ++op, sha);
        printf("EXPAND old_size=%llu new_size=%llu old_al_blk=%u new_al_blk=%u new_nm=%u "
               "used=%u free=%u free_bytes=%llu repacked=%u\n",
               (unsigned long long)info.old_size_bytes, (unsigned long long)info.new_size_bytes,
               info.old_al_blk_siz, info.new_al_blk_siz, info.new_nm_al_blks, info.used_al_blks,
               info.free_al_blks, (unsigned long long)info.free_bytes, info.repacked_files);
        ch_buf_free(&work);
        work = out;
    }

    /* ------------------------------------------------- stage 4a + 4b: geometry staging file */
    /* apply_b2s_patches and the stage-4b+ installs: the expanded image lives in `work`, so
     * the catalog/extents geometry is re-parsed from a staging copy of the CURRENT work bytes
     * (the C analogue of Python re-parsing the bytearray) — while every fork read and write
     * below goes against `work` itself; re-reading forks from the staging copy would see stale
     * bytes and lose earlier batches' writes. The staging file is Rule-15 scratch: `<dst>.partial`
     * next to the output image (same-filesystem locality; no /tmp dependency — the frozen tool's
     * /tmp staging copy is deliberately not reproduced), removed on every exit path. */
    {
        ch_hfs v2;
        ch_hfs_file *files = NULL;
        size_t n_files;
        ch_stage4b_inputs in4b;
        size_t plen = strlen(dst_path) + sizeof ".partial"; /* strlen + ".partial" + NUL */
        g_tmp_path = ch_xmalloc(plen);
        snprintf(g_tmp_path, plen, "%s.partial", dst_path);
        if (ch_write_file(g_tmp_path, work.p, work.len) != 0) {
            ch_die("cannot write geometry temp file: %s", g_tmp_path);
        }
        ch_hfs_open(g_tmp_path, &v2);

        /* stage 4a: B2-S baseline patch tables */
        n_files = ch_hfs_catalog(&v2, &files);
        ch_b2s_apply(&work, &v2, files, n_files, o.perm_pool_2mb, &op);
        ch_hfs_free_catalog(files, n_files);

        /* stage 4b+: the remaining golden-path installs, ported one by one and gated
         * line-for-line against build/goldenpatch_src/golden_ops_ref_*.txt (Claude review
         * 2026-12-14 09:06: each frozen install must be ported — argument-captured patch
         * sites plus real HFS/PEF structural operations; replaying whole-image byte deltas
         * is not a port). The op list dies loudly at the first install that is not yet
         * ported, before any output is written. */
        memset(&in4b, 0, sizeof in4b);
        in4b.finder_title = o.finder_title;
        in4b.vectors_pef = o.vectors_pef;
        in4b.gestalt_pef = o.gestalt_pef;
        in4b.bss_pef = o.bss_pef;
        in4b.system_dir = o.system_dir;
        in4b.quicktime_library = o.quicktime_library;
        in4b.file_exchange_icon = o.file_exchange_icon;
        in4b.ram_ceiling_mb = o.ram_ceiling_given ? o.ram_ceiling_mb
                                                  : (o.gossamer ? 768 : 1024);
        in4b.gossamer = o.gossamer || o.gossamer_identity;
        in4b.end_user = o.end_user;
        in4b.files_root = o.files_root;
        ch_stage4b_apply(&work, &v2, &in4b, &op);
        if (ch_hcopy_quit_failures())
            ch_die("%u programs would never end at Shut Down (named above); no image written",
                   ch_hcopy_quit_failures());

        /* the last step before the FINAL hash: nothing writes through libhfs-style code after it */
        catalog_clear_step(&v2, &work, &op);

        ch_hfs_close(&v2);
        remove(g_tmp_path);
        free(g_tmp_path);
        g_tmp_path = NULL;
    }

    ch_sha256_hex(work.p, work.len, sha);
    printf("FINAL %s\n", sha);

    /* dst receives the final golden image. The frozen tool writes dst before its post-write
     * adds (hash-list ops add_vectors_file / add_gestalt_library / add_keepsake) and runs
     * hfsutils on that file; here the adds already ran in memory in stage 4b+, with the same
     * resulting bytes, so dst is written once. */
    if (ch_write_file(dst_path, work.p, work.len) != 0) {
        ch_die("cannot write output image: %s", dst_path);
    }

    ch_buf_free(&img);
    ch_buf_free(&work);
    free(src_res);
    free(dst_res);
    return 0;
}