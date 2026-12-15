/*
 * test_goldenpatch_partial_cleanup.c — .partial-survival CTest for goldenpatch's staging copy.
 *
 * Claude 2026-12-15 08:50 item 4: goldenpatch stages its geometry copy as <dst>.partial next to
 * the output image (portability batch: no /tmp, no getpid) and must remove it on EVERY exit path.
 * The fail-loud stop — "stage 4b+ installs not yet ported", ch_die at op 26 (pm7500) / op 39
 * (gossamer) — exits AFTER the .partial is written and BEFORE the output image is written, so it
 * is exactly the scenario in which a leaked .partial means the removal-on-exit contract broke.
 *
 * The test runs the real goldenpatch (pm mode) on the real B2 asset with a dedicated work dir,
 * and asserts:
 *   1. non-zero exit (the fail-loud stop happened),
 *   2. at least one "OP " line on stdout — the run got past staging, so the absence of a .partial
 *      below is not a vacuous pass (a run that died before staging would leave neither),
 *   3. no <workdir>/golden.img.partial (the staging copy was removed),
 *   4. no <workdir>/golden.img (the stop happens before the output image is written).
 *
 * argv: [1] goldenpatch exe  [2] B2 source asset  [3] work dir (build tree)  [4] PEF config dir.
 * Portable C99: _popen/_pclose on Windows. Needs the B2 source asset (assets/ is .gitignore'd),
 * so CTest registers it only when the asset exists.
 */
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
# define gp_popen(cmd, mode)  _popen(cmd, mode)
# define gp_pclose(f)         _pclose(f)
#else
# define gp_popen(cmd, mode)  popen(cmd, mode)
# define gp_pclose(f)         pclose(f)
#endif

#include "coplandhost/buf.h"

static int file_exists(const char *path)
{
    FILE *f = fopen(path, "rb");
    if (!f)
        return 0;
    fclose(f);
    return 1;
}

int main(int argc, char **argv)
{
    const char *exe, *asset, *workdir, *pefdir;
    char *out_img, *partial, cmd[4096];
    FILE *p;
    char line[512];
    int rc, op_lines = 0, failures = 0;

    if (argc != 5) {
        fprintf(stderr,
                "usage: %s <goldenpatch exe> <B2 asset> <work dir> <PEF config dir>\n", argv[0]);
        return 2;
    }
    exe = argv[1];
    asset = argv[2];
    workdir = argv[3];
    pefdir = argv[4];

    if (ch_mkdirs(workdir) != 0) {
        fprintf(stderr, "FAIL: cannot create work dir: %s\n", workdir);
        return 2;
    }
    out_img = ch_path_join(workdir, "golden.img");
    partial = ch_path_join(workdir, "golden.img.partial");
    /* Clear any residue from a previous run so the assertions below cannot pass on stale state. */
    remove(out_img);
    remove(partial);

    snprintf(cmd, sizeof cmd,
             "\"%s\" --src \"%s\" --out \"%s\" --finder-menu-title Piedmont --classic-compat "
             "--blue-box-68k-vectors \"%s/68kExceptionVectors.pef\" "
             "--gestalt-hardware \"%s/GestaltHardware.pef\" "
             "--block-storage-server \"%s/BlockStorageServer.pef\"",
             exe, asset, out_img, pefdir, pefdir, pefdir);

    /* stdout is captured (the OP lines); stderr flows through to the CTest log. */
    p = gp_popen(cmd, "r");
    if (!p) {
        fprintf(stderr, "FAIL: cannot run goldenpatch: %s\n", cmd);
        return 2;
    }
    while (fgets(line, sizeof line, p) != NULL) {
        if (strncmp(line, "OP ", 3) == 0)
            op_lines++;
    }
    rc = gp_pclose(p);

    if (rc == 0) {
        fprintf(stderr, "FAIL: goldenpatch exited 0; the fail-loud stop did not happen\n");
        failures++;
    }
    if (op_lines == 0) {
        fprintf(stderr, "FAIL: no OP lines on stdout; the run never reached the ops, so the "
                        "no-.partial assertions below would be vacuous\n");
        failures++;
    }
    if (file_exists(partial)) {
        fprintf(stderr, "FAIL: staging copy survived the fail-loud stop: %s\n", partial);
        failures++;
    }
    if (file_exists(out_img)) {
        fprintf(stderr, "FAIL: output image written despite the fail-loud stop: %s\n", out_img);
        failures++;
    }

    if (failures)
        printf("FAILED: %d assertion(s)\n", failures);
    else
        printf("PASS: fail-loud stop left no %s and no %s (%d OP lines, rc %d)\n", partial,
               out_img, op_lines, rc);

    remove(out_img);
    remove(partial);
    free(out_img);
    free(partial);
    return failures ? 1 : 0;
}