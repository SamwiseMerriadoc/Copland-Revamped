/*
 * mkcfmapp.c — package a PEF code fragment as a Copland/Mac OS PowerPC application (MacBinary II),
 * C99 port of tools/packaging/make_cfm_app.py (ADR-0009 Phase 2). Same arguments, same bytes.
 *
 * usage: mkcfmapp PEF --name NAME --out FILE [--type APPL] [--creator CSTS] [--size-kb 2048]
 *        [--size-flags 0x58E0] [--library] [--file-name NAME]
 *
 * The resource fork holds cfrg 0 (version-1 code fragment resource, one 'pwpc' member: application,
 * data-fork locator, whole fork; the member layout of every D11E4 PowerPC application) and SIZE -1
 * (flags 0x58E0, preferred = minimum = size-kb KiB). Nothing here touches a disk image.
 * --size-flags (C99 only, 2026-12-18; not in make_cfm_app.py) sets the SIZE flags word, e.g. 0x1480
 * (canBackground + onlyBackground + is32BitCompatible, as D11E4's background 'appe' NotificationServer)
 * for a faceless program; without it the bytes are the same as before.
 * --library (C99 only, 2026-12-18) packages a shared library instead: the cfrg member's usage is 0
 * (import library) with a zero stack-size field, there is no SIZE resource, and the type defaults to
 * 'shlb'. The fragment name is --name, which is how CFM finds the library (the OpenCarbon library's is
 * "CarbonLib"). Without it the bytes are the same as before.
 * --file-name (C99 only, 2026-12-23) sets the Mac file name (the name in the MacBinary header) separately
 * from the fragment name in 'cfrg' (--name), e.g. --name CarbonLib --file-name OpenCarbon --library. It takes
 * the same checks as --name. Without it the file name is --name, and the bytes are the same as before.
 * Differences from the Python tool, for invalid input only: names must be ASCII (Python encodes
 * MacRoman; every caller passes ASCII), and type/creator must be exactly 4 characters.
 */
#include "coplandhost/buf.h"
#include "coplandhost/cfmapp.h"
#include "coplandhost/rsrc.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void usage(void)
{
    fprintf(stderr, "usage: mkcfmapp PEF --name NAME --out FILE [--type APPL] [--creator CSTS] [--size-kb 2048]"
                    " [--size-flags 0x58E0] [--library] [--file-name NAME]\n");
    exit(2);
}

static int ascii(const char *s)
{
    for (; *s; s++)
        if ((unsigned char)*s >= 0x80)
            return 0;
    return 1;
}

int main(int argc, char **argv)
{
    ch_set_progname("mkcfmapp");
    const char *pef_path = NULL, *name = NULL, *out_path = NULL, *type = NULL, *creator = "CSTS", *file_name = NULL;
    int library = 0;
    long size_kb = 2048;
    unsigned long size_flags = 0x58E0u;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = NULL;
        if (strcmp(a, "--library") == 0) {
            library = 1;
            continue;
        }
        static const char *const opts[] = {"--name", "--out", "--type", "--creator", "--size-kb", "--size-flags",
                                           "--file-name"};
        size_t o;
        for (o = 0; o < sizeof opts / sizeof opts[0]; o++) {
            size_t k = strlen(opts[o]);
            if (strncmp(a, opts[o], k) == 0 && (a[k] == '\0' || a[k] == '=')) {
                if (a[k] == '=')
                    v = a + k + 1;
                else if (i + 1 < argc)
                    v = argv[++i];
                else
                    usage();
                break;
            }
        }
        if (o == 0) name = v;
        else if (o == 1) out_path = v;
        else if (o == 2) type = v;
        else if (o == 3) creator = v;
        else if (o == 4) {
            char *end;
            size_kb = strtol(v, &end, 10);
            if (!*v || *end || size_kb < 0 || size_kb > 4194303)
                ch_die("--size-kb: invalid value %s", v);
        } else if (o == 5) {
            char *end;
            size_flags = strtoul(v, &end, 0);
            if (!*v || *end || size_flags > 0xFFFFu)
                ch_die("--size-flags: invalid value %s", v);
        } else if (o == 6)
            file_name = v;
        else if (a[0] == '-' && a[1])
            usage();
        else if (!pef_path)
            pef_path = a;
        else
            usage();
    }
    if (!pef_path || !name || !out_path)
        usage();
    if (!type)
        type = library ? "shlb" : "APPL";
    if (!file_name)
        file_name = name;
    if (!ascii(name))
        ch_die("--name must be ASCII");
    if (!ascii(file_name))
        ch_die("--file-name must be ASCII");
    if (strlen(type) != 4 || strlen(creator) != 4 || !ascii(type) || !ascii(creator))
        ch_die("--type and --creator must be 4 ASCII characters");
    if (strlen(name) < 1 || strlen(name) > 31)
        ch_die("Mac file name must be 1..31 bytes");
    if (strlen(file_name) < 1 || strlen(file_name) > 31)
        ch_die("--file-name: Mac file name must be 1..31 bytes");

    ch_buf pef;
    if (ch_read_file(pef_path, &pef) != 0)
        ch_die("cannot read %s", pef_path);
    if (pef.len < 12 || memcmp(pef.p, "Joy!peffpwpc", 12) != 0)
        ch_die("input is not a PowerPC PEF container");

    ch_buf rsrc, mb;
    ch_cfmapp_rsrc(name, library, (uint32_t)size_kb, (uint16_t)size_flags, &rsrc);
    if (ch_macbinary2(file_name, type, creator, pef.p, pef.len, rsrc.p, rsrc.len, &mb) != 0)
        ch_die("Mac file name must be 1..31 bytes");

    char *parent = ch_dirname(out_path);
    if (ch_mkdirs(parent) != 0)
        ch_die("cannot create %s", parent);
    if (ch_write_file(out_path, mb.p, mb.len) != 0)
        ch_die("cannot write %s", out_path);
    char dsz[40];
    snprintf(dsz, sizeof dsz, "%s", ch_thousands(pef.len));
    printf("[%s OK] %s: data %s B, rsrc %s B, type %s/%s\n", library ? "LIB" : "APP", ch_basename(out_path), dsz, ch_thousands(rsrc.len),
           type, creator);
    return 0;
}
