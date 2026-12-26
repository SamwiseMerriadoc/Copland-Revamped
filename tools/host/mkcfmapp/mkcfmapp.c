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
 * --resource TYPE ID FILE (C99 only, 2026-12-23; may be given several times) adds the file's bytes to the
 * resource fork as resource TYPE ID, after 'cfrg' and 'SIZE' (a placeholder control panel's 'CpPD' 128).
 * TYPE is 4 ASCII characters; FILE holds 1..32768 bytes; at most 16; no type and ID twice, 'cfrg' 0 and
 * 'SIZE' -1 included. Without it the bytes are the same as before.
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
 * --server NAME (C99 only) packages a server for "Server Libraries": a library (as --library) that also
 * holds 'srvr' 0, with --server-options (default 0x04: found by name and started when a program first
 * looks for it; 0x0C also starts it at start-up, where a faulty server can stop the whole start),
 * --task-name (default 'srvr'), --task-options and --stack-size (default 0).
 * --require-quit-answer (C99 only, 2026-12-25) refuses a program that would never end at Shut Down
 * (cfmapp.h ch_cfmapp_answers_quit). The Power Patcher passes it. Without it nothing changes.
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
                    " [--size-flags 0x58E0] [--library] [--file-name NAME] [--resource TYPE ID FILE]...\n"
                    "       [--require-quit-answer]\n"
                    "       [--server NAME [--server-options 0x04] [--task-name XXXX] [--task-options 0] [--stack-size 0]]\n");
    exit(2);
}

static uint32_t number(const char *option, const char *v)
{
    char *end;
    unsigned long n = strtoul(v, &end, 0);
    if (!*v || *end || *v == '-' || n > 0xFFFFFFFFul)
        ch_die("%s: invalid value %s", option, v);
    return (uint32_t)n;
}

static int ascii(const char *s)
{
    for (; *s; s++)
        if ((unsigned char)*s >= 0x80)
            return 0;
    return 1;
}

enum { kMostResources = 16, kMostBytes = 32768 };

/* One --resource TYPE ID FILE, checked and read into res[*n]; the data stays allocated until exit. */
static void add_resource(ch_resource *res, size_t *n, const char *type, const char *id, const char *path)
{
    char *end;
    long number = strtol(id, &end, 10);
    ch_buf data;
    if (*n >= kMostResources)
        ch_die("--resource: at most %d", kMostResources);
    if (strlen(type) != 4 || !ascii(type))
        ch_die("--resource: the type must be 4 ASCII characters: %s", type);
    if (!*id || *end || number < -32768 || number > 32767)
        ch_die("--resource: invalid ID %s", id);
    int clash = (number == 0 && memcmp(type, "cfrg", 4) == 0) || (number == -1 && memcmp(type, "SIZE", 4) == 0);
    for (size_t i = 0; i < *n; i++)
        clash |= res[i].id == number && memcmp(res[i].type, type, 4) == 0;
    if (clash)
        ch_die("--resource: a second '%s' %s", type, id);
    if (ch_read_file(path, &data) != 0)
        ch_die("cannot read %s", path);
    if (data.len < 1 || data.len > kMostBytes)
        ch_die("--resource: %s must hold 1..%d bytes", path, kMostBytes);
    memcpy(res[*n].type, type, 4);
    res[*n].id = (int16_t)number;
    res[*n].data = data.p;
    res[*n].len = data.len;
    (*n)++;
}

int main(int argc, char **argv)
{
    ch_set_progname("mkcfmapp");
    ch_resource extra[kMostResources];
    size_t n_extra = 0;
    const char *pef_path = NULL, *name = NULL, *out_path = NULL, *type = NULL, *creator = "CSTS", *file_name = NULL;
    int library = 0, require_quit = 0;
    long size_kb = 2048;
    unsigned long size_flags = 0x58E0u;
    const char *task_name = "srvr";
    ch_server_info server = {0x04u, {0}, 0, 0, NULL};
    int server_setting = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = NULL;
        if (strcmp(a, "--resource") == 0) { /* three values, the options below take one */
            if (i + 3 >= argc)
                usage();
            add_resource(extra, &n_extra, argv[i + 1], argv[i + 2], argv[i + 3]);
            i += 3;
            continue;
        }
        if (strcmp(a, "--require-quit-answer") == 0) {
            require_quit = 1;
            continue;
        }
        if (strcmp(a, "--library") == 0) {
            library = 1;
            continue;
        }
        static const char *const opts[] = {"--name", "--out", "--type", "--creator", "--size-kb", "--size-flags",
                                           "--file-name", "--server", "--server-options", "--task-name",
                                           "--task-options", "--stack-size"};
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
        } else if (o == 6) {
            file_name = v;
        } else if (o == 7) {
            server.server_name = v;
        } else if (o == 8) {
            server.options = number("--server-options", v);
            server_setting = 1;
        } else if (o == 9) {
            task_name = v;
            server_setting = 1;
        } else if (o == 10) {
            server.task_options = number("--task-options", v);
            server_setting = 1;
        } else if (o == 11) {
            server.stack_size = number("--stack-size", v);
            server_setting = 1;
        } else if (a[0] == '-' && a[1])
            usage();
        else if (!pef_path)
            pef_path = a;
        else
            usage();
    }
    if (!pef_path || !name || !out_path)
        usage();
    if (server_setting && !server.server_name)
        ch_die("--server-options, --task-name, --task-options and --stack-size need --server");
    if (server.server_name) {
        size_t n = strlen(server.server_name);
        if (n < 1 || n > 63 || !ascii(server.server_name))
            ch_die("--server: the name must be 1..63 ASCII characters");
        if (strlen(task_name) != 4 || !ascii(task_name))
            ch_die("--task-name must be 4 ASCII characters");
        memcpy(server.task_name, task_name, 4);
        library = 1;
    }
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
    if (server.server_name) {
        if (n_extra)
            ch_die("--resource cannot be used with --server");
        ch_cfmapp_server_rsrc(name, &server, &rsrc);
    } else if (n_extra)
        ch_cfmapp_rsrc_with(name, library, (uint32_t)size_kb, (uint16_t)size_flags, extra, n_extra, &rsrc);
    else
        ch_cfmapp_rsrc(name, library, (uint32_t)size_kb, (uint16_t)size_flags, &rsrc);
    if (require_quit && !ch_cfmapp_answers_quit(pef.p, pef.len, rsrc.p, rsrc.len))
        ch_die("%s takes high-level events and does not answer them: Shut Down would wait for it for ever", name);
    if (ch_macbinary2(file_name, type, creator, pef.p, pef.len, rsrc.p, rsrc.len, &mb) != 0)
        ch_die("Mac file name must be 1..31 bytes");

    char *parent = ch_dirname(out_path);
    if (ch_mkdirs(parent) != 0)
        ch_die("cannot create %s", parent);
    if (ch_write_file(out_path, mb.p, mb.len) != 0)
        ch_die("cannot write %s", out_path);
    char dsz[40];
    snprintf(dsz, sizeof dsz, "%s", ch_thousands(pef.len));
    printf("[%s OK] %s: data %s B, rsrc %s B, type %s/%s\n", server.server_name ? "SERVER" : library ? "LIB" : "APP", ch_basename(out_path), dsz, ch_thousands(rsrc.len),
           type, creator);
    return 0;
}
