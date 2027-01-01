/* SPDX-License-Identifier: MIT */
/*
 * test_goldenpatch_network_install.c - the network group of goldenpatch (stage4b.c, "the network group"):
 * network_install_preflight, network_libraries_install, inputdevices_timing_hook_install,
 * control_panels_startup_network_install, third_party_notices_install and tcpip_panel_install, run on a MADE-UP volume (no disk image
 * of Apple's is needed; the stored files are the tracked config/pef/canonical files, whose hashes the operations
 * pin). opentransport_configurator_name and ethernet_pci_reopen need the real code of their libraries and have
 * their own tests (otname_*, ethpci_* in test_goldenpatch_rsrc_guard.c); here they are only part of the gate check.
 *
 * One case per run: `--child <case>`. A "refused" case ends through ch_die (exit code 1), so it is registered with
 * WILL_FAIL. Before it exits, an atexit handler checks two things: that the message names the part, and that the
 * work buffer is byte for byte what it was before the operation ("nothing is written before a refusal"). It exits
 * 0 (= FAILED under WILL_FAIL) when either is wrong. A positive case returns 0 only when all its checks held.
 */
#ifndef _CRT_SECURE_NO_WARNINGS
#define _CRT_SECURE_NO_WARNINGS
#endif
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#include <process.h>
#else
#include <unistd.h>
#endif

#include "coplandhost/buf.h"
#include "coplandhost/cfmapp.h"
#include "coplandhost/hfs.h"
#include "coplandhost/rsrc.h"
#include "coplandhost/sha256.h"
#include "stage4b.h"
#include "stage4b_test.h"
#include "hfs_hcopy.h"

#define OWN_DIR GOLDENPATCH_SOURCE_ROOT "/config/pef/canonical"
#define NOTICE_REL "/config/notices/third_party_notices.txt"
#define NOTICE_BYTES 5902 /* the asset (LF) and the disk text (CR) have the same length */
#define NOTICE_LINES 118  /* its line ends */

#define AL 1024u
#define BLOCKS 1400u
#define MDB 1024u
#define BITMAP 1536u
#define AB 2048u
#define CT_AT 1u /* allocation blocks: extents tree 0, catalog 1..32, files from 33 */
#define CT_LEN 32768u
#define FIRST 33u

static void put16(uint8_t *p, uint32_t v) { ch_wr16(p, (uint16_t)v); }
static void put32(uint8_t *p, uint32_t v) { ch_wr32(p, v); }

/* ------------------------------------------------------------------ the made-up volume */
static ch_buf g_img;
static ch_hfs g_v;
static ch_buf g_snapshot;
static const char *g_name = "";
static int g_panel_icons = 1;      /* the made-up "TCP/IP" has the icons (the real state after panel_icons_install) */
static const char *g_expect = NULL; /* text the refusal must hold */
static int g_refusal;               /* 1: the case must end through ch_die */
static char g_errpath[160];

static void fail(const char *what)
{
    fprintf(stderr, "FAIL %s: %s\n", g_name, what);
    exit(2);
}

static uint32_t rec(uint8_t *node, unsigned n, uint32_t *at, uint32_t parent, const char *name, uint32_t dlen)
{
    size_t len = strlen(name);
    uint32_t data = *at + 1u + 6u + (uint32_t)len;

    node[*at] = (uint8_t)(6u + len);
    put32(node + *at + 2, parent);
    node[*at + 6] = (uint8_t)len;
    memcpy(node + *at + 7, name, len);
    data += data & 1u;
    put16(node + 512 - 2 * (n + 1u), *at);
    *at = data + dlen;
    put16(node + 512 - 2 * (n + 2u), *at);
    return data;
}

/* An empty HFS volume: the root folder "Vol" (CNID 2, with its thread record), a catalog of 64 nodes, 1,400
 * allocation blocks of 1,024 bytes, cleanly unmounted. free_blocks < 0: all that are free. */
static void volume(int free_blocks)
{
    uint8_t *xt, *ct, *leaf;
    uint32_t at = 14, d, b, used;

    ch_buf_init(&g_img);
    ch_buf_zero(&g_img, AB + (size_t)BLOCKS * AL + 2048u);
    xt = g_img.p + AB;
    ct = g_img.p + AB + CT_AT * AL;
    xt[8] = 1;
    put32(xt + 40, 1);
    ct[8] = 1;
    put16(ct + 10, 3);
    put16(ct + 14, 1);
    put32(ct + 16, 1);
    put32(ct + 20, 2);
    put32(ct + 24, 1);
    put32(ct + 28, 1);
    put16(ct + 32, 512);
    put16(ct + 34, 37);
    put32(ct + 36, CT_LEN / 512u);
    put32(ct + 40, CT_LEN / 512u - 2u);
    ct[0xf8] = 0xC0;
    put16(ct + 510, 0x00e);
    put16(ct + 508, 0x078);
    put16(ct + 506, 0x0f8);
    put16(ct + 504, 0x1f8);
    leaf = ct + 512;
    leaf[8] = 0xFF;
    leaf[9] = 1;
    put16(leaf + 10, 2);
    d = rec(leaf, 0, &at, 1, "Vol", 70);
    leaf[d] = 1;
    put32(leaf + d + 6, 2);
    put32(leaf + d + 14, 0x55556666u);
    d = rec(leaf, 1, &at, 2, "", 46);
    leaf[d] = 3;
    put32(leaf + d + 10, 1);
    leaf[d + 14] = 3;
    memcpy(leaf + d + 15, "Vol", 3);
    for (b = 0; b < FIRST; b++)
        g_img.p[BITMAP + b / 8u] |= (uint8_t)(0x80u >> (b & 7u));
    used = FIRST;
    put16(g_img.p + MDB, 0x4244);
    put16(g_img.p + MDB + 10, 0x0100);
    put16(g_img.p + MDB + 12, 0);
    put16(g_img.p + MDB + 14, BITMAP / 512u);
    put16(g_img.p + MDB + 16, FIRST);
    put16(g_img.p + MDB + 18, BLOCKS);
    put32(g_img.p + MDB + 20, AL);
    put32(g_img.p + MDB + 24, 4 * AL);
    put32(g_img.p + MDB + 30, 200);
    put16(g_img.p + MDB + 34, (uint16_t)(free_blocks >= 0 ? (uint32_t)free_blocks : BLOCKS - used));
    put32(g_img.p + MDB + 70, 5);
    memset(&g_v, 0, sizeof g_v);
    g_v.ab_base = AB;
    g_v.dr_al_blk_siz = AL;
    g_v.dr_al_bl_st = AB / 512u;
    g_v.dr_nm_al_blks = BLOCKS;
    g_v.dr_vbm_st = BITMAP / 512u;
    g_v.xt_fl_sz = AL;
    g_v.xt_exts[1] = 1;
    g_v.ct_fl_sz = CT_LEN;
    g_v.ct_exts[0] = CT_AT;
    g_v.ct_exts[1] = CT_LEN / AL;
    memcpy(g_v.mdb, g_img.p + MDB, sizeof g_v.mdb);
}

static ch_buf *catalog(ch_buf *ct)
{
    ch_buf_init(ct);
    ch_hfs_read_fork_buf(&g_v, &g_img, g_v.ct_exts, g_v.ct_fl_sz, ct);
    return ct;
}

static uint32_t folder(uint32_t parent, const char *name)
{
    ch_buf ct;
    uint32_t id = ch_hcopy_child_folder(catalog(&ct), parent, name);

    ch_buf_free(&ct);
    return id ? id : ch_hcopy_add_folder(&g_img, &g_v, parent, name, 0x11111111u, 0x22222222u);
}

static void put_file(uint32_t parent, const char *name, const char *type, const char *creator, const uint8_t *data,
                     size_t len, const uint8_t *rsrc, size_t rlen)
{
    ch_hcopy_file f;

    memset(&f, 0, sizeof f);
    f.folder_id = parent;
    f.name = name;
    f.type = (const uint8_t *)type;
    f.creator = (const uint8_t *)creator;
    f.data = data;
    f.data_len = len;
    f.rsrc = rsrc;
    f.rsrc_len = rlen;
    f.cr_dat = 0x33333333u;
    f.md_dat = 0x44444444u;
    f.label = name;
    ch_hcopy_add_file(&g_img, &g_v, &f);
}

/* The "TCP/IP" file as placeholder_panels_install writes it (with_icons: after panel_icons_install, with the six icons and the
 * Finder flag fHasCustomIcon 0x0400): the forks come from the real code (ch_stage4b_test_tcpip_placeholder). */
static void put_panel(uint32_t parent, int with_icons, int damage)
{
    ch_stage4b_inputs in = { 0 };
    ch_buf data, rsrc;
    ch_hcopy_file f;

    in.system_dir = OWN_DIR;
    ch_stage4b_test_tcpip_placeholder(&in, with_icons, &data, &rsrc);
    if (damage == 1)
        data.p[100] ^= 0x55; /* another program */
    if (damage == 2) {       /* the resource fork of a finished program, not the placeholder's */
        ch_buf_free(&rsrc);
        ch_cfmapp_rsrc("TCPIPPanel", 0, 384, 0x58E0u, &rsrc);
    }
    memset(&f, 0, sizeof f);
    f.folder_id = parent;
    f.name = "TCP/IP";
    f.type = (const uint8_t *)"APPL";
    f.creator = (const uint8_t *)"CpTC";
    f.data = data.p;
    f.data_len = data.len;
    f.rsrc = rsrc.p;
    f.rsrc_len = rsrc.len;
    f.cr_dat = 0x55555555u;
    f.md_dat = 0x66666666u;
    f.finder_flags = with_icons ? 0x0400u : 0u;
    f.label = "TCP/IP";
    ch_hcopy_add_file(&g_img, &g_v, &f);
    ch_buf_free(&data);
    ch_buf_free(&rsrc);
}

/* What the made-up input files hold; the pins of the group are set to their hashes. */
static uint8_t g_otlib[300], g_input[400], g_startup[3000], g_eth[500], g_rsrc[543];
static char g_sha_otlib[65], g_sha_input[65], g_sha_startup[65], g_sha_eth[65];

static void fill(uint8_t *p, size_t n, unsigned seed)
{
    size_t i;

    for (i = 0; i < n; i++)
        p[i] = (uint8_t)(seed * 31u + i * 7u + i / 13u);
}

/* what: 1 = leave out "System Libraries"; 2 = no OpenTransportLib; 3 = no InputDevices; 4 = no Control Panels Startup;
 * 5 = no EthernetPCIBuiltIn; 6 = OpenTransportLib of other bytes; 7 = InputDevices of other bytes; 8 = startup of
 * other bytes; 9 = EthernetPCIBuiltIn of other bytes; 10 = the volume has room for nothing; 11 = no "TCP/IP" panel;
 * 12 = "TCP/IP" is another program; 13 = "TCP/IP" has the resource fork of a finished program; 14 = "TCP/IP" is the
 * placeholder WITHOUT the icons (panel_icons_install did not run); every other value: the placeholder with the icons */
static void make_disk(int what)
{
    uint32_t mac, libs, ext, hw, cp;
    uint8_t other[sizeof g_startup]; /* at least as long as every input it stands in for */

    fill(g_otlib, sizeof g_otlib, 1);
    fill(g_input, sizeof g_input, 2);
    fill(g_startup, sizeof g_startup, 3);
    fill(g_eth, sizeof g_eth, 4);
    fill(g_rsrc, sizeof g_rsrc, 5);
    fill(other, sizeof other, 99);
    ch_sha256_hex(g_otlib, sizeof g_otlib, g_sha_otlib);
    ch_sha256_hex(g_input, sizeof g_input, g_sha_input);
    ch_sha256_hex(g_startup, sizeof g_startup, g_sha_startup);
    ch_sha256_hex(g_eth, sizeof g_eth, g_sha_eth);
    volume(what == 10 ? 40 : -1);
    mac = folder(2, "Mac OS Folder");
    if (what != 1)
        libs = folder(mac, "System Libraries");
    else
        libs = 0;
    ext = folder(mac, "Extensions");
    hw = folder(mac, "Hardware Support");
    cp = folder(mac, "Control Panels");
    if (what != 11)
        put_panel(cp, what != 14, what == 12 ? 1 : what == 13 ? 2 : 0);
    if (libs && what != 2)
        put_file(libs, "OpenTransportLib", "shlb", "otan", what == 6 ? other : g_otlib, sizeof g_otlib, g_rsrc, 100);
    if (libs && what != 3)
        put_file(libs, "InputDevices", "maxb", "maxx", what == 7 ? other : g_input, sizeof g_input, g_rsrc, sizeof g_rsrc);
    if (what != 4)
        put_file(ext, "Control Panels Startup", "appe", "SMon", what == 8 ? other : g_startup, sizeof g_startup, g_rsrc,
                 444);
    if (what != 5)
        put_file(hw, "EthernetPCIBuiltIn", "ndrv", "maxx", what == 9 ? other : g_eth, sizeof g_eth, g_rsrc, 200);
    ch_stage4b_test_network_pins(g_sha_eth, NULL, g_sha_otlib, NULL, g_sha_input, g_sha_startup);
    ch_buf_init(&g_snapshot);
    ch_buf_put(&g_snapshot, g_img.p, g_img.len);
}

static void resnap(void)
{
    ch_buf_free(&g_snapshot);
    ch_buf_init(&g_snapshot);
    ch_buf_put(&g_snapshot, g_img.p, g_img.len);
}

static int unchanged(void) { return g_img.len == g_snapshot.len && memcmp(g_img.p, g_snapshot.p, g_img.len) == 0; }

static ch_stage4b_inputs inputs(const char *system_dir, int gossamer)
{
    ch_stage4b_inputs in;

    memset(&in, 0, sizeof in);
    in.system_dir = system_dir;
    in.gossamer = gossamer;
    return in;
}

static void run(const char *op, const ch_stage4b_inputs *in) { ch_stage4b_test_run_op(op, &g_img, &g_v, in); }

/* ------------------------------------------------------------------ the stored files and the made-up folders */
typedef struct {
    const char *file;
} stored_t;
static const char *const stored[] = {
    "OTNetConfiguratorLib.pef", "OTNetStackLib.pef", "OTInetClientLib.pef", "OTModl_tcp.pef", "OTModl_udp.pef",
    "OTModl_rawip.pef", "OTModl_dnr.pef", "TCPIPHolder.pef", "InputDevicesEntropy.pef", "ControlPanelsStartupNet.pef",
    "TCPIPPanel.pef",
};
#define N_STORED (sizeof stored / sizeof stored[0])

static void copy_file(const char *from, const char *to)
{
    ch_buf b;

    if (ch_read_file(from, &b) != 0 || ch_write_file(to, b.p, b.len) != 0)
        fail("cannot copy a stored file");
    ch_buf_free(&b);
}

/* A system-files folder with the stored files, except file `k`: missing (wrong = 0) or of other bytes (wrong = 1). */
static const char *files_dir(int k, int wrong)
{
    static char dir[96];
    char from[512], to[256];
    size_t i;

    snprintf(dir, sizeof dir, "gp_net_sys_%s", g_name);
    if (ch_mkdirs(dir) != 0)
        fail("cannot make the folder of the stored files");
    for (i = 0; i < N_STORED; i++) {
        snprintf(to, sizeof to, "%s/%s", dir, stored[i]);
        if ((int)i == k) {
            if (wrong) {
                static const uint8_t junk[] = "Joy!peffpwpc";

                if (ch_write_file(to, junk, sizeof junk) != 0)
                    fail("cannot write the wrong file");
            }
            continue;
        }
        snprintf(from, sizeof from, "%s/%s", OWN_DIR, stored[i]);
        copy_file(from, to);
    }
    return dir;
}

static const char *notice_root(int wrong)
{
    static char root[96];
    char to[256], dir[160];

    snprintf(root, sizeof root, "gp_net_notice_%s", g_name);
    snprintf(dir, sizeof dir, "%s/config/notices", root);
    if (ch_mkdirs(dir) != 0)
        fail("cannot make the notice folder");
    if (wrong == 1) {
        static const uint8_t junk[] = "not the notices\n";

        snprintf(to, sizeof to, "%s/third_party_notices.txt", dir);
        if (ch_write_file(to, junk, sizeof junk) != 0)
            fail("cannot write the wrong notice");
    }
    return root;
}

/* ------------------------------------------------------------------ checks of a finished disk */
static const ch_hfs_file *find_file(const ch_hfs_file *files, size_t n, const char *path)
{
    size_t i, sl = strlen(path);
    const ch_hfs_file *hit = NULL;

    for (i = 0; i < n; i++) {
        size_t pl = strlen(files[i].path);

        if (pl >= sl && strcmp(files[i].path + pl - sl, path) == 0) {
            if (hit)
                fail("a file name twice");
            hit = &files[i];
        }
    }
    return hit;
}

static int fork_is(const ch_hfs_file *f, int rsrc, const uint8_t *want, size_t len)
{
    ch_buf b;
    int same;

    if ((rsrc ? f->r_lg_len : f->d_lg_len) != len)
        return 0;
    ch_buf_init(&b);
    if (len)
        ch_hfs_read_fork_buf(&g_v, &g_img, rsrc ? f->r_exts : f->d_exts, (uint32_t)len, &b);
    same = len == 0 || memcmp(b.p, want, len) == 0;
    ch_buf_free(&b);
    return same;
}

static int type_is(const ch_buf *ct, const ch_hfs_file *f, const char *type, const char *creator)
{
    size_t r = (size_t)f->leaf_node * 512 + f->data_off;

    return memcmp(ct->p + r + 4, type, 4) == 0 && memcmp(ct->p + r + 8, creator, 4) == 0;
}

typedef struct {
    const char *path, *pef, *cfrg, *type, *creator;
    int library;
    uint32_t kb;
    unsigned flags;
} want_t;
static const want_t wants[] = {
    { ":Mac OS Folder:System Libraries:OTNetConfiguratorLib", "OTNetConfiguratorLib.pef", "OTNetConfiguratorLib", "shlb", "CSTS", 1, 0, 0 },
    { ":Mac OS Folder:System Libraries:OTNetStackLib", "OTNetStackLib.pef", "OTNetStackLib", "shlb", "CSTS", 1, 0, 0 },
    { ":Mac OS Folder:System Libraries:OTInetClientLib", "OTInetClientLib.pef", "OTInetClientLib", "shlb", "CSTS", 1, 0, 0 },
    { ":Mac OS Folder:System Libraries:OTModl$tcp", "OTModl_tcp.pef", "OTModl$tcp", "shlb", "CSTS", 1, 0, 0 },
    { ":Mac OS Folder:System Libraries:OTModl$udp", "OTModl_udp.pef", "OTModl$udp", "shlb", "CSTS", 1, 0, 0 },
    { ":Mac OS Folder:System Libraries:OTModl$rawip", "OTModl_rawip.pef", "OTModl$rawip", "shlb", "CSTS", 1, 0, 0 },
    { ":Mac OS Folder:System Libraries:OTModl$dnr", "OTModl_dnr.pef", "OTModl$dnr", "shlb", "CSTS", 1, 0, 0 },
    { ":Mac OS Folder:TCP/IP Holder", "TCPIPHolder.pef", "TCPIPHolder", "APPL", "TCPh", 0, 96, 0x14C0 },
};
#define N_WANT (sizeof wants / sizeof wants[0])

static void run_group(const char *dir, const char *root)
{
    ch_stage4b_inputs in = inputs(dir, 0);

    in.files_root = root;
    run("network_install_preflight", &in);
    run("network_libraries_install", &in);
    run("inputdevices_timing_hook_install", &in);
    run("control_panels_startup_network_install", &in);
    run("third_party_notices_install", &in);
    run("tcpip_panel_install", &in);
}

static ch_buf read_stored(const char *name)
{
    char p[512];
    ch_buf b;

    snprintf(p, sizeof p, "%s/%s", OWN_DIR, name);
    if (ch_read_file(p, &b) != 0)
        fail("cannot read a stored file");
    return b;
}

/* The made-up volume is not in a partition map, so hfscheck cannot read it; the two things it would most likely find
 * are checked here: no allocation block held by two forks, and the free count of the MDB is the bitmap's. */
static void volume_ok(const ch_hfs_file *files, size_t n)
{
    static uint8_t owner[BLOCKS];
    uint32_t b, set = 0;
    size_t i, k;
    unsigned e;

    memset(owner, 0, sizeof owner);
    for (i = 0; i < n; i++)
        for (k = 0; k < 2; k++) {
            const uint16_t *x = k ? files[i].r_exts : files[i].d_exts;

            for (e = 0; e < 3; e++) {
                for (b = 0; b < x[2 * e + 1]; b++) {
                    if (x[2 * e] + b >= BLOCKS || owner[x[2 * e] + b]++)
                        fail("an allocation block is held twice or lies outside the volume");
                    if (!(g_img.p[BITMAP + (x[2 * e] + b) / 8u] & (0x80u >> ((x[2 * e] + b) & 7u))))
                        fail("a block of a file is free in the bitmap");
                }
            }
        }
    for (b = 0; b < BLOCKS; b++)
        set += (g_img.p[BITMAP + b / 8u] >> (7u - (b & 7u))) & 1u;
    if (ch_rd16(g_img.p + MDB + 34) != BLOCKS - set)
        fail("the free block count of the MDB is not the bitmap's");
}

/* The flags word of the 'SIZE' (-1) resource in a resource fork read from the made-up volume, or -1 if there is none.
 * Resource fork layout: header (data off, map off, data len, map len), map = 16 header + 4 + 2 attrs + type-list off (u16)
 * + name-list off (u16); type list = count-1 (u16), entries of type(4) count-1(2) ref-list off(2) (from the type list);
 * reference = id(2) name off(2) attrs/data off(4); data = length(4) + bytes ('SIZE': flags u16, size u32). */
static long size_flags_of(const ch_hfs_file *f)
{
    ch_buf b;
    uint32_t doff, moff, tl, k, n;
    long r = -1;

    ch_buf_init(&b);
    ch_hfs_read_fork_buf(&g_v, &g_img, f->r_exts, f->r_lg_len, &b);
    doff = ch_rd32(b.p);
    moff = ch_rd32(b.p + 4);
    tl = moff + ch_rd16(b.p + moff + 24);
    n = (uint32_t)ch_rd16(b.p + tl) + 1u;
    for (k = 0; k < n; k++) {
        const uint8_t *t = b.p + tl + 2 + 8 * k;

        if (memcmp(t, "SIZE", 4) == 0) {
            uint32_t ref = tl + ch_rd16(t + 6);
            uint32_t d = doff + (ch_rd32(b.p + ref + 4) & 0x00FFFFFFu);

            if (ch_rd16(t + 4) == 0 && ch_rd16(b.p + ref) == 0xFFFFu && ch_rd32(b.p + d) >= 6)
                r = (long)ch_rd16(b.p + d + 4);
        }
    }
    ch_buf_free(&b);
    return r;
}

/* The panel: the pinned program, type APPL / creator CpTC, the resource fork mkcfmapp makes ('cfrg' TCPIPPanel, 'SIZE' 384 KB,
 * flags 0x58E0) and, when the old file had the icons, the same six icon resources of ID -16455 and the Finder flags it had. */
static const char *const panel_icon_types[6] = { "ICN#", "icl4", "icl8", "ics#", "ics4", "ics8" };
static void check_panel(const ch_hfs_file *files, size_t n, const ch_buf *ct)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);
    const ch_hfs_file *f = find_file(files, n, ":Mac OS Folder:Control Panels:TCP/IP");
    ch_buf pef, want_plain, old_d, old_r, got_r;
    size_t rec, k;
    int with_icons = g_panel_icons;

    if (!f)
        fail("the TCP/IP panel is gone");
    pef = read_stored("TCPIPPanel.pef");
    ch_cfmapp_rsrc("TCPIPPanel", 0, 384, 0x58E0u, &want_plain);
    if (!fork_is(f, 0, pef.p, pef.len) || !type_is(ct, f, "APPL", "CpTC"))
        fail("the TCP/IP panel is not the stored program of type APPL, creator CpTC");
    if (size_flags_of(f) != 0x58E0)
        fail("the TCP/IP panel's 'SIZE' flags are not 0x58E0");
    rec = (size_t)f->leaf_node * 512 + f->data_off;
    if (ch_rd16(ct->p + rec + 12) != (with_icons ? 0x0400u : 0u))
        fail("the TCP/IP panel's Finder flags are not the old file's");
    if (ch_rd32(ct->p + rec + 44) != 0x55555555u || ch_rd32(ct->p + rec + 48) != 0x66666666u)
        fail("the TCP/IP panel's dates are not the old file's");
    if (!with_icons) {
        if (!fork_is(f, 1, want_plain.p, want_plain.len))
            fail("the TCP/IP panel's resource fork is not the one mkcfmapp makes");
    } else {
        ch_stage4b_test_tcpip_placeholder(&in, 1, &old_d, &old_r);
        ch_buf_init(&got_r);
        ch_hfs_read_fork_buf(&g_v, &g_img, f->r_exts, f->r_lg_len, &got_r);
        if (f->r_lg_len <= want_plain.len)
            fail("the TCP/IP panel's resource fork is not longer than mkcfmapp's (the icons are missing)");
        for (k = 0; k < 6; k++) {
            const uint8_t *a, *b;
            size_t la, lb;

            if (!ch_rsrc_get(old_r.p, old_r.len, panel_icon_types[k], -16455, &a, &la) ||
                !ch_rsrc_get(got_r.p, got_r.len, panel_icon_types[k], -16455, &b, &lb) || la != lb || memcmp(a, b, la) != 0) {
                fprintf(stderr, "the icon '%s' of the TCP/IP panel is not the one the placeholder had\n", panel_icon_types[k]);
                fail("the TCP/IP panel's icons");
            }
        }
        if (ch_rsrc_count(got_r.p, got_r.len, "SIZE", NULL) != 1 || ch_rsrc_count(got_r.p, got_r.len, "cfrg", NULL) != 1 ||
            ch_rsrc_count(got_r.p, got_r.len, "CpPD", NULL) != 0)
            fail("the TCP/IP panel's resource fork: SIZE and cfrg once, no placeholder resource");
        ch_buf_free(&old_d);
        ch_buf_free(&old_r);
        ch_buf_free(&got_r);
    }
    ch_buf_free(&pef);
    ch_buf_free(&want_plain);
}

static void check_done(void)
{
    ch_buf ct, notice, pef, rsrc;
    ch_hfs_file *files = NULL;
    size_t n, i;
    const ch_hfs_file *f;

    catalog(&ct);
    n = ch_hfs_parse_catalog(ct.p, ct.len, &files);
    for (i = 0; i < N_WANT; i++) {
        pef = read_stored(wants[i].pef);
        ch_cfmapp_rsrc(wants[i].cfrg, wants[i].library, wants[i].kb, (uint16_t)wants[i].flags, &rsrc);
        f = find_file(files, n, wants[i].path);
        if (!f)
            fail(wants[i].path);
        if (!fork_is(f, 0, pef.p, pef.len) || !fork_is(f, 1, rsrc.p, rsrc.len) ||
            !type_is(&ct, f, wants[i].type, wants[i].creator)) {
            fprintf(stderr, "%s: forks or type are not as mkcfmapp makes them\n", wants[i].path);
            fail("a new network file");
        }
        if (!wants[i].library && size_flags_of(f) != (long)wants[i].flags) {
            fprintf(stderr, "%s: the 'SIZE' flags read back are %ld, not 0x%X\n", wants[i].path, size_flags_of(f),
                    wants[i].flags);
            fail("the holder's 'SIZE' flags (0x14C0 = background only)");
        }
        if (wants[i].library && size_flags_of(f) != -1)
            fail("a library has a 'SIZE'");
        ch_buf_free(&pef);
        ch_buf_free(&rsrc);
    }
    /* InputDevices: the stored hook library, type shlb, creator kept (maxx), the resource fork of a library */
    pef = read_stored("InputDevicesEntropy.pef");
    ch_cfmapp_rsrc("InputDevices", 1, 0, 0, &rsrc);
    f = find_file(files, n, ":Mac OS Folder:System Libraries:InputDevices");
    if (!f || !fork_is(f, 0, pef.p, pef.len) || !fork_is(f, 1, rsrc.p, rsrc.len) || !type_is(&ct, f, "shlb", "maxx"))
        fail("InputDevices is not the hook library");
    ch_buf_free(&pef);
    ch_buf_free(&rsrc);
    /* Control Panels Startup: the new data fork, the resource fork and the type stay */
    pef = read_stored("ControlPanelsStartupNet.pef");
    f = find_file(files, n, ":Mac OS Folder:Extensions:Control Panels Startup");
    if (!f || !fork_is(f, 0, pef.p, pef.len) || !fork_is(f, 1, g_rsrc, 444) || !type_is(&ct, f, "appe", "SMon"))
        fail("Control Panels Startup is not the network build");
    ch_buf_free(&pef);
    /* the notice: the tracked text with CR line ends, type TEXT, creator of the Viewer */
    {
        char p[512];
        ch_buf raw;

        snprintf(p, sizeof p, "%s%s", GOLDENPATCH_SOURCE_ROOT, NOTICE_REL);
        if (ch_read_file(p, &raw) != 0)
            fail("cannot read the notice text");
        /* the asset has LF line ends and no CR; the disk text (net_read_notice in stage4b.c turns each LF into CR) has no LF
         * and a CR exactly where the asset has an LF, the same length: 5902 bytes at the time of writing */
        {
            size_t lf = 0, cr = 0;

            for (i = 0; i < raw.len; i++) {
                lf += raw.p[i] == '\n';
                cr += raw.p[i] == '\r';
            }
            if (cr != 0 || lf == 0)
                fail("the notice asset must have LF line ends and no CR");
            if (raw.len != NOTICE_BYTES)
                fail("the notice asset is not NOTICE_BYTES long (update NOTICE_BYTES with the pin in stage4b.c)");
        }
        {
            size_t lf_disk = 0, cr_disk = 0;
            const uint8_t *disk;

            for (i = 0; i < raw.len; i++)
                if (raw.p[i] == '\n')
                    raw.p[i] = '\r';
            f = find_file(files, n, ":Mac OS Folder:Third-Party Notices");
            if (!f || !fork_is(f, 0, raw.p, raw.len) || f->r_lg_len != 0 || !type_is(&ct, f, "TEXT", "CpVw"))
                fail("the notice file");
            if (f->d_lg_len != NOTICE_BYTES)
                fail("the notice file on the disk is not NOTICE_BYTES long");
            disk = raw.p; /* equal to the data fork (fork_is above); counted here */
            for (i = 0; i < raw.len; i++) {
                lf_disk += disk[i] == '\n';
                cr_disk += disk[i] == '\r';
            }
            if (lf_disk != 0)
                fail("the notice file on the disk has an LF");
            if (cr_disk == 0 || cr_disk != (size_t)NOTICE_LINES)
                fail("the notice file on the disk has not one CR for each line end of the asset (NOTICE_LINES)");
        }
        notice = raw;
        ch_buf_free(&notice);
    }
    check_panel(files, n, &ct);
    volume_ok(files, n);
    ch_hfs_free_catalog(files, n);
    ch_buf_free(&ct);
}

/* ------------------------------------------------------------------ the cases */
static void case_ok(void)
{
    make_disk(0);
    run_group(OWN_DIR, NULL);
    check_done();
    printf("PASS %s\n", g_name);
}

/* the same bytes again: the patches of existing files change nothing */
static void case_second_patches(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    make_disk(0);
    run_group(OWN_DIR, NULL);
    resnap();
    run("inputdevices_timing_hook_install", &in);
    run("control_panels_startup_network_install", &in);
    if (!unchanged())
        fail("a second run of the hook or the start-up program changed the disk");
    printf("PASS %s\n", g_name);
}

/* a second run of the whole group is refused: the new names are there */
static void case_second_group(void)
{
    g_refusal = 1;
    g_expect = "already on the disk";
    make_disk(0);
    run_group(OWN_DIR, NULL);
    resnap();
    run_group(OWN_DIR, NULL);
    fail("the second run was not refused");
}

/* the Beige G3: every operation of the group does nothing */
static void case_gossamer(void)
{
    static const char *const ops[] = { "network_install_preflight", "network_libraries_install",
                                       "opentransport_configurator_name", "inputdevices_timing_hook_install",
                                       "control_panels_startup_network_install", "third_party_notices_install",
                                       "ethernet_pci_reopen", "tcpip_panel_install" };
    ch_stage4b_inputs in = inputs(OWN_DIR, 1);
    size_t i;

    make_disk(0);
    for (i = 0; i < sizeof ops / sizeof ops[0]; i++) {
        run(ops[i], &in);
        if (!unchanged()) {
            fprintf(stderr, "%s changed the Beige G3 disk\n", ops[i]);
            fail("a gated operation ran on the Beige G3");
        }
    }
    printf("PASS %s\n", g_name);
}

/* a machine without the flag: every operation of the group is in the table and ran (the good run above), and
 * ethernet_pci_reopen and opentransport_configurator_name are reached (they refuse this made-up library) */
static void case_not_gossamer_reaches(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "OpenTransportLib"; /* the made-up OpenTransportLib is not the real size */
    make_disk(0);
    run_group(OWN_DIR, NULL);
    resnap();
    run("opentransport_configurator_name", &in);
    fail("opentransport_configurator_name did not look at the made-up OpenTransportLib");
}

/* a stored file: missing, or not the pinned bytes */
static void case_pef(int k, int wrong, int alone)
{
    const char *dir;

    g_refusal = 1;
    g_expect = stored[k];
    make_disk(0);
    dir = files_dir(k, wrong);
    if (alone) {
        ch_stage4b_inputs in = inputs(dir, 0);
        run("network_libraries_install", &in);
    } else {
        ch_stage4b_inputs in = inputs(dir, 0);
        run("network_install_preflight", &in);
    }
    fail("the group did not refuse");
}

static void case_notice(int wrong)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "third_party_notices";
    make_disk(0);
    in.files_root = notice_root(wrong);
    run("network_install_preflight", &in);
    fail("the group did not refuse");
}

/* the disk lacks a file the group changes, or has another one than the known input */
static void case_input(int what, const char *expect)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = expect;
    make_disk(what);
    run("network_install_preflight", &in);
    fail("the group did not refuse");
}

/* a new name is there already: index 0..7 = the eight files, 8 = the notice */
static void case_exists(int k)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);
    ch_buf ct;
    uint32_t mac, libs;
    static const char *const names[] = { "OTNetConfiguratorLib", "OTNetStackLib", "OTInetClientLib", "OTModl$tcp",
                                         "OTModl$udp", "OTModl$rawip", "OTModl$dnr", "TCP/IP Holder",
                                         "Third-Party Notices" };

    g_refusal = 1;
    g_expect = names[k];
    make_disk(0);
    mac = ch_hcopy_child_folder(catalog(&ct), 2, "Mac OS Folder");
    libs = ch_hcopy_child_folder(&ct, mac, "System Libraries");
    ch_buf_free(&ct);
    put_file(k < 7 ? libs : mac, names[k], "TEXT", "ttxt", (const uint8_t *)"x", 1, NULL, 0);
    resnap();
    run("network_install_preflight", &in);
    fail("the group did not refuse");
}

static void case_no_room(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "no room";
    make_disk(10);
    run("network_install_preflight", &in);
    fail("the group did not refuse");
}

/* the install alone (preflight skipped) refuses a missing folder with nothing written */
static void case_no_libs_folder(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "System Libraries";
    make_disk(1);
    run("network_libraries_install", &in);
    fail("the install did not refuse");
}

/* the start-up program refuses another input, and the hook refuses another InputDevices, with nothing written */
static void case_hook_wrong(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "InputDevices is not the known input";
    make_disk(7);
    run("inputdevices_timing_hook_install", &in);
    fail("the hook did not refuse");
}

static void case_startup_wrong(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "is not the known input";
    make_disk(8);
    run("control_panels_startup_network_install", &in);
    fail("the start-up install did not refuse");
}

/* the panel: a disk whose "TCP/IP" never got the icons (panel_icons_install did not run) is accepted, and the new file has none */
static void case_panel_no_icons(void)
{
    g_panel_icons = 0;
    make_disk(14);
    run_group(OWN_DIR, NULL);
    check_done();
    printf("PASS %s\n", g_name);
}

/* the preflight refuses a disk whose "TCP/IP" is missing / another program / a finished program's resource fork, before any write */
static void case_panel_input(int what)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "is not the placeholder panel";
    make_disk(what);
    run("network_install_preflight", &in);
    fail("the group did not refuse");
}
static void case_panel_missing(void) { case_panel_input(11); }
static void case_panel_other(void) { case_panel_input(12); }
static void case_panel_rsrc(void) { case_panel_input(13); }

/* the operation alone (preflight skipped) refuses the same, with nothing written */
static void case_panel_alone_other(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "is not the placeholder panel";
    make_disk(12);
    run("tcpip_panel_install", &in);
    fail("the operation did not refuse");
}

/* the stored panel is wrong: the operation alone names the file and writes nothing */
static void case_panel_alone_wrong_pef(void)
{
    ch_stage4b_inputs in = inputs(files_dir(10, 1), 0);

    g_refusal = 1;
    g_expect = "TCPIPPanel.pef";
    make_disk(0);
    run("tcpip_panel_install", &in);
    fail("the operation did not refuse");
}

/* the operation on its own result: the file is no longer the placeholder */
static void case_panel_twice(void)
{
    ch_stage4b_inputs in = inputs(OWN_DIR, 0);

    g_refusal = 1;
    g_expect = "is not the placeholder panel";
    make_disk(0);
    run_group(OWN_DIR, NULL);
    resnap();
    run("tcpip_panel_install", &in);
    fail("the second run was not refused");
}

typedef struct {
    const char *name;
    int refusal;
    const char *expect;
    void (*fn)(void);
} case_t;

#define PEF_CASES(k)                                                                                           \
    static void case_pef_missing_##k(void) { case_pef(k, 0, 0); }                                              \
    static void case_pef_wrong_##k(void) { case_pef(k, 1, 0); }
PEF_CASES(0) PEF_CASES(1) PEF_CASES(2) PEF_CASES(3) PEF_CASES(4) PEF_CASES(5) PEF_CASES(6) PEF_CASES(7)
PEF_CASES(8) PEF_CASES(9) PEF_CASES(10)
static void case_libs_alone_wrong_7(void) { case_pef(7, 1, 1); }
static void case_libs_alone_missing_1(void) { case_pef(1, 0, 1); }
static void case_notice_missing(void) { case_notice(0); }
static void case_notice_wrong(void) { case_notice(1); }
static void case_no_otlib(void) { case_input(2, "OpenTransportLib is not on the disk"); }
static void case_no_input(void) { case_input(3, "InputDevices is not on the disk"); }
static void case_no_startup(void) { case_input(4, "is not on the disk"); }
static void case_no_eth(void) { case_input(5, "EthernetPCIBuiltIn is not on the disk"); }
static void case_wrong_otlib(void) { case_input(6, "OpenTransportLib is not the known input"); }
static void case_wrong_input(void) { case_input(7, "InputDevices is not the known input"); }
static void case_wrong_startup(void) { case_input(8, "is not the known input"); }
static void case_wrong_eth(void) { case_input(9, "EthernetPCIBuiltIn is not the known input"); }
#define EXISTS_CASE(k) static void case_exists_##k(void) { case_exists(k); }
EXISTS_CASE(0) EXISTS_CASE(1) EXISTS_CASE(2) EXISTS_CASE(3) EXISTS_CASE(4) EXISTS_CASE(5) EXISTS_CASE(6) EXISTS_CASE(7)
EXISTS_CASE(8)

#define REF(n) { "pef_missing_" #n, 1, NULL, case_pef_missing_##n }, { "pef_wrong_" #n, 1, NULL, case_pef_wrong_##n }
#define EX(n) { "exists_" #n, 1, NULL, case_exists_##n }
static const case_t g_cases[] = {
    { "ok", 0, NULL, case_ok },
    { "second_patches", 0, NULL, case_second_patches },
    { "second_group", 1, NULL, case_second_group },
    { "gossamer", 0, NULL, case_gossamer },
    { "not_gossamer_reaches", 1, NULL, case_not_gossamer_reaches },
    REF(0), REF(1), REF(2), REF(3), REF(4), REF(5), REF(6), REF(7), REF(8), REF(9), REF(10),
    { "libs_alone_wrong_7", 1, NULL, case_libs_alone_wrong_7 },
    { "libs_alone_missing_1", 1, NULL, case_libs_alone_missing_1 },
    { "notice_missing", 1, NULL, case_notice_missing },
    { "notice_wrong", 1, NULL, case_notice_wrong },
    { "no_otlib", 1, NULL, case_no_otlib },
    { "no_input", 1, NULL, case_no_input },
    { "no_startup", 1, NULL, case_no_startup },
    { "no_eth", 1, NULL, case_no_eth },
    { "wrong_otlib", 1, NULL, case_wrong_otlib },
    { "wrong_input", 1, NULL, case_wrong_input },
    { "wrong_startup", 1, NULL, case_wrong_startup },
    { "wrong_eth", 1, NULL, case_wrong_eth },
    EX(0), EX(1), EX(2), EX(3), EX(4), EX(5), EX(6), EX(7), EX(8),
    { "no_room", 1, NULL, case_no_room },
    { "no_libs_folder", 1, NULL, case_no_libs_folder },
    { "hook_wrong", 1, NULL, case_hook_wrong },
    { "startup_wrong", 1, NULL, case_startup_wrong },
    { "panel_no_icons", 0, NULL, case_panel_no_icons },
    { "panel_missing", 1, NULL, case_panel_missing },
    { "panel_other", 1, NULL, case_panel_other },
    { "panel_rsrc", 1, NULL, case_panel_rsrc },
    { "panel_alone_other", 1, NULL, case_panel_alone_other },
    { "panel_alone_wrong_pef", 1, NULL, case_panel_alone_wrong_pef },
    { "panel_twice", 1, NULL, case_panel_twice },
};
#define N_CASES (sizeof g_cases / sizeof g_cases[0])

/* A refusal is right when the message names the part and the work buffer is as it was. Any other end under WILL_FAIL
 * must count as a failure, so those leave with exit code 0; a right refusal leaves with ch_die's own code 1. */
static void verdict(void)
{
    char buf[8192];
    size_t got = 0;
    FILE *f;
    int ok = 1;

    if (!g_refusal)
        return;
    fflush(stderr);
    f = fopen(g_errpath, "r");
    if (f) {
        got = fread(buf, 1, sizeof buf - 1, f);
        fclose(f);
    }
    buf[got] = 0;
    remove(g_errpath);
    if (g_expect && strstr(buf, g_expect) == NULL) {
        fprintf(stdout, "FAIL %s: the message does not name '%s'; got: %s\n", g_name, g_expect, buf);
        ok = 0;
    }
    if (strstr(buf, "FAIL ") != NULL) {
        fprintf(stdout, "FAIL %s: a check failed, not a refusal: %s\n", g_name, buf);
        ok = 0;
    }
    if (!unchanged()) {
        fprintf(stdout, "FAIL %s: the work buffer was changed before the refusal\n", g_name);
        ok = 0;
    }
    if (ok) {
        fprintf(stdout, "PASS %s (refused: %.100s)\n", g_name, buf);
        return;
    }
    fflush(NULL);
    _exit(0);
}

int main(int argc, char **argv)
{
    size_t i;

    if (argc == 3 && strcmp(argv[1], "--child") == 0) {
        for (i = 0; i < N_CASES; i++) {
            if (strcmp(argv[2], g_cases[i].name) != 0)
                continue;
            g_name = g_cases[i].name;
            snprintf(g_errpath, sizeof g_errpath, "gp_net_%s.err", g_name);
            ch_set_progname("test_goldenpatch_network_install");
            if (g_cases[i].refusal) {
                g_refusal = 1;
                if (!freopen(g_errpath, "w", stderr))
                    return 2;
                atexit(verdict);
            }
            g_cases[i].fn();
            return 0; /* a refusal case that returns did not refuse (it ends in fail(), exit code 2) */
        }
        fprintf(stderr, "unknown case '%s'\n", argv[2]);
        return 2;
    }
    fprintf(stderr, "usage: %s --child <case>\n", argv[0]);
    return 2;
}
