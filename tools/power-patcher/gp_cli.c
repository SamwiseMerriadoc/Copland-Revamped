/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_cli.c — Power Patcher PROTOTYPE, command-line front end.
 */
#include "gp_core.h"
#include "gp_fetch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void log_line(void *ud, const char *line)
{
    (void)ud;
    puts(line);
    fflush(stdout);
}

static void usage(void)
{
    fprintf(stderr, "Power Patcher %s\n\n", gp_version());
    fputs("usage: power-patcher-cli --source <Copland D11E4.sit or folder> --out <folder> --machine <id>\n"
          "           [--ram <MB>] [--target emulator|bluescsi] [--scsi-id <0-6>] [--rom <file>]\n"
          "           [--system7 <System 7.5 disk image>] [--fetch] [--cache <folder>] [--files <folder>]\n"
          "           [--no-docs] [--overwrite] [--keep-work]\n"
          "       power-patcher-cli --list-machines\n"
          "       power-patcher-cli --version\n"
          "       power-patcher-cli --fetch [--cache <folder>]\n\n"
          "  --fetch    connect to GitHub now and bring the patch files and the documentation up to date.\n"
          "             Without it the program never connects; a build then uses the files of the last --fetch.\n"
          "  --files    developer option: take the patch files from this copland-os checkout instead.\n",
          stderr);
}

int main(int argc, char **argv)
{
    gp_options o;
    gp_snapshot snap;
    const char *machine = NULL, *target = "emulator", *cache = NULL, *files = NULL;
    char *cache_own = NULL;
    int i, fetch = 0, docs = 1, list = 0, have_snap = 0, ram = 0, rc;
    gp_bundle_env();
    memset(&o, 0, sizeof o);
    for (i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
        if (!strcmp(a, "--help") || !strcmp(a, "-h")) {
            usage();
            return 0;
        }
        else if (!strcmp(a, "--version")) {
            printf("Power Patcher %s\npatch files pinned to commit: %s\n", gp_version(),
                   gp_pin_marker[16] ? gp_pin_marker + 16 : "(none: a local build; it uses the newest commit)");
            return 0;
        }
        else if (!strcmp(a, "--list-machines")) list = 1;
        else if (!strcmp(a, "--fetch")) fetch = 1;
        else if (!strcmp(a, "--no-docs")) docs = 0;
        else if (!strcmp(a, "--overwrite")) o.overwrite = 1;
        else if (!strcmp(a, "--keep-work")) o.keep_work = 1;
        else if (!v) { usage(); return 2; }
        else if (!strcmp(a, "--source")) { o.source_path = v; i++; }
        else if (!strcmp(a, "--out")) { o.out_dir = v; i++; }
        else if (!strcmp(a, "--machine")) { machine = v; i++; }
        else if (!strcmp(a, "--ram")) { ram = atoi(v); i++; }
        else if (!strcmp(a, "--target")) { target = v; i++; }
        else if (!strcmp(a, "--scsi-id")) { o.scsi_id = atoi(v); i++; }
        else if (!strcmp(a, "--rom")) { o.rom_path = v; i++; }
        else if (!strcmp(a, "--system7")) { o.system7_image = v; i++; }
        else if (!strcmp(a, "--cache")) { cache = v; i++; }
        else if (!strcmp(a, "--files")) { files = v; i++; }
        else if (!strcmp(a, "--tools")) { o.tools_dir = v; i++; }
        else { usage(); return 2; }
    }
    if (list) {
        size_t n, k;
        const gp_machine *m = gp_machines(&n);
        for (k = 0; k < n; k++) {
            int r[16];
            size_t nr = gp_machine_ram_choices(&m[k], r, 16), j;
            printf("%-8s %s\n         memory (MB):", m[k].id, m[k].name);
            for (j = 0; j < nr; j++)
                printf(" %d", r[j]);
            printf("%s\n", m[k].family == GP_FAMILY_PDM ? "   needs --system7" : "");
        }
        return 0;
    }
    if (!cache)
        cache = cache_own = gp_default_cache_dir();
    if (fetch) {
        if (gp_fetch(cache, log_line, NULL, NULL, NULL, &snap) != 0)
            return 1;
        have_snap = 1;
        if (!o.source_path)
            return 0;
    }
    if (!o.source_path || !o.out_dir || !machine) {
        usage();
        return 2;
    }
    if (!(o.machine = gp_machine_by_id(machine))) {
        fprintf(stderr, "unknown machine %s (see --list-machines)\n", machine);
        return 2;
    }
    if (!strcmp(target, "bluescsi")) o.target = GP_TARGET_BLUESCSI;
    else if (!strcmp(target, "emulator")) o.target = GP_TARGET_EMULATOR;
    else { usage(); return 2; }
    o.ram_mb = ram ? ram : (o.machine->family == GP_FAMILY_PDM ? 136 : 128);
    if (files) {
        o.files_root = files;
    } else {
        if (!have_snap && gp_snapshot_load(cache, &snap) != 0) {
            fputs("The patch files are not on this computer yet. Run again with --fetch to get them from GitHub.\n",
                  stderr);
            return 1;
        }
        o.files_root = snap.snapshot;
        o.files_commit = snap.patch_commit;
        if (docs)
            o.docs_zip = snap.docs_zip;
    }
    rc = gp_build(&o, log_line, NULL);
    free(cache_own);
    return rc == 0 ? 0 : 1;
}
