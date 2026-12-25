/* SPDX-License-Identifier: GPL-2.0-or-later
 *
 * gp_selfstart_test.c — the self-start parts without any Copland file: the 'boot' 2 resource made
 * from the tracked code, the tracked 'ofpt' 4177 fixture and tools/boot/gossamer_selfstart.fs, and
 * the driver partitions on a small made-up disk image.
 *
 * usage: gp_selfstart_test <checkout>      (make test)
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp_gossamer_fs.h"
#include "gp_selfstart.h"
#include "sha256.h"

/* the resource as the tested disks of 2026-12-22 carry it; a change of the code, of the start script
 * or of the table's layout changes it, and then the disks need their start tests again */
/* 2026-12-24: the G3 script changed; this value is NOT yet confirmed by a self-start boot */
static const char BOOT2_SHA256[] = "8eac58b850a70f618cda6ef917d682d66d675517164f8937f329ea7f2b182c9a";

static int failures;

static void check(int ok, const char *what)
{
    printf("%s  %s\n", ok ? "ok  " : "FAIL", what);
    failures += !ok;
}

static unsigned char *slurp(const char *root, const char *rel, size_t *n)
{
    char path[4096];
    unsigned char *p = NULL;
    FILE *f;
    long len;
    snprintf(path, sizeof path, "%s/%s", root, rel);
    if (!(f = fopen(path, "rb")) || fseek(f, 0, SEEK_END) != 0 || (len = ftell(f)) <= 0 ||
        fseek(f, 0, SEEK_SET) != 0 || !(p = malloc((size_t)len)) || fread(p, 1, (size_t)len, f) != (size_t)len) {
        printf("cannot read %s\n", path);
        exit(1);
    }
    fclose(f);
    *n = (size_t)len;
    return p;
}

static void test_boot2(const char *root)
{
    size_t code_n, nv_n, out_n = 0, script_n;
    unsigned char *code = slurp(root, "config/boot/selfstart/SelfStartBoot2.bin", &code_n);
    unsigned char *nv = slurp(root, "tests/fixtures/ofpt/ofpt_4177.txt", &nv_n);
    unsigned char script[sizeof GOSSAMER_FS], *out = NULL;
    static unsigned char big[GP_SS_HEAP + 1];
    gp_ss_set s[2];
    char hex[65], why[256];
    memset(s, 0, sizeof s);
    s[0].mask = GP_SS_AUTO_BOOT | GP_SS_USE_NVRAMRC;
    s[0].value = GP_SS_AUTO_BOOT | GP_SS_USE_NVRAMRC;
    s[0].has_load_base = 1;
    s[0].load_base = 0x600000;
    s[0].nvramrc = nv;
    s[0].nvramrc_len = (long)nv_n;
    s[0].boot_command = (const unsigned char *)"BootMacOS\rbye";
    s[0].boot_command_len = 13;
    s[1].mask = GP_SS_AUTO_BOOT | GP_SS_USE_NVRAMRC;
    s[1].value = GP_SS_AUTO_BOOT;
    script_n = gp_ss_forth_text(GOSSAMER_FS, sizeof GOSSAMER_FS, script, &s[1].has_load_base, &s[1].load_base);
    s[1].nvramrc = script;
    s[1].nvramrc_len = 0;
    s[1].boot_command = script;
    s[1].boot_command_len = (long)script_n;
    check(gp_ss_boot2(code, code_n, s, &out, &out_n, why, sizeof why) == 0, "'boot' 2 is made");
    sha256_hex(out, out_n, hex);
    printf("      %lu bytes, %s\n", (unsigned long)out_n, hex);
    check(strcmp(hex, BOOT2_SHA256) == 0, "'boot' 2 is the tested one");
    free(out);
    out = NULL;
    s[1].boot_command = big;
    s[1].boot_command_len = sizeof big;
    check(gp_ss_boot2(code, code_n, s, &out, &out_n, why, sizeof why) != 0 && !out,
          "a set that does not fit the settings memory is refused");
    s[1].boot_command = script;
    s[1].boot_command_len = (long)script_n;
    check(gp_ss_boot2(code, code_n - 1, s, &out, &out_n, why, sizeof why) != 0 && !out,
          "code of an odd length is refused");
    free(code);
    free(nv);
}

/* Both beige G3 scripts give the boot display the geometry of the firmware's ATI node (the
 * monitor's mode), not only fixed 640 x 480 numbers */
static void test_boot_display_geometry(const char *root)
{
    static const char *const NAMES[3] = {"width", "height", "linebytes"};
    size_t n;
    unsigned char *shim = slurp(root, "tools/boot/gossamer_of20f1_powersurge_shim.fs", &n);
    char *text = calloc(1, n + 1), *self = calloc(1, sizeof GOSSAMER_FS + 1), want[64];
    int i, typed = 1, stored = 1;
    if (!text || !self)
        exit(1);
    memcpy(text, shim, n);
    memcpy(self, GOSSAMER_FS, sizeof GOSSAMER_FS);
    for (i = 0; i < 3; i++) {
        snprintf(want, sizeof want, "\n  \" %s\" aty-prop\n", NAMES[i]);
        typed &= strstr(text, want) != NULL;
        snprintf(want, sizeof want, "\n\" %s\" q\n", NAMES[i]);
        stored &= strstr(self, want) != NULL;
    }
    check(typed && strstr(text, ": aty-prop 2dup screenIH ihandle>phandle get-package-property") != NULL,
          "the typed G3 shim takes the boot display's size from the ATI node");
    check(stored && strstr(self, ": q 2dup screenIH ihandle>phandle get-package-property") != NULL,
          "the stored G3 start script takes the boot display's size from the ATI node");
    free(shim);
    free(text);
    free(self);
}

static void test_check_code(void)
{
    static const unsigned char P[] = "abc";
    static const char SHA[] = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad";
    static const char OTHER[] = "0000000000000000000000000000000000000000000000000000000000000000";
    check(gp_ss_check_code(P, 3, SHA, 0) == 0 && gp_ss_check_code(P, 3, SHA, 1) == 0, "the tested program passes");
    check(gp_ss_check_code(P, 3, OTHER, 0) < 0, "another program in downloaded files is refused");
    check(gp_ss_check_code(P, 3, OTHER, 1) == 1, "another program in a developer's checkout is noted");
}

static void test_forth_text(void)
{
    static const char IN[] = "\\ comment\r\n\\ load-base=0x600000\r\n: a ;\r\n\\x\r\ngo\r\n";
    unsigned char out[sizeof IN];
    int has = 0;
    uint32_t base = 0;
    size_t n = gp_ss_forth_text((const unsigned char *)IN, sizeof IN - 1, out, &has, &base);
    check(n == 11 && memcmp(out, ": a ;\r\\x\rgo", 11) == 0 && has && base == 0x600000,
          "comments dropped, load-base read, lines joined with CR");
}

static uint32_t be32(const unsigned char *p)
{
    return (uint32_t)p[0] << 24 | (uint32_t)p[1] << 16 | (uint32_t)p[2] << 8 | p[3];
}

static void test_drivers(const char *root)
{
    static const char IMG[] = "gp_selfstart_test.img";
    static unsigned char disk[200 * 512], mdvr[16246];
    size_t loader_n, i;
    unsigned char *loader = slurp(root, "config/boot/selfstart/SelfStartLoader.bin", &loader_n);
    unsigned char back[(200 + 76) * 512];
    uint32_t a = 0, b = 0;
    char why[256];
    FILE *f;
    memcpy(disk, "ER\2\0", 4);
    for (i = 1; i <= 2; i++) {
        unsigned char *e = disk + 512 * i;
        memcpy(e, "PM", 2);
        e[7] = 2;
        memcpy(e + 48, i == 1 ? "Apple_partition_map" : "Apple_HFS", i == 1 ? 19 : 9);
    }
    for (i = 0x1A; i < sizeof mdvr; i++)
        mdvr[i] = (unsigned char)(i * 7);
    check((f = fopen(IMG, "wb")) && fwrite(disk, 1, sizeof disk, f) == sizeof disk && fclose(f) == 0,
          "test image written");
    check(gp_ss_add_drivers(IMG, loader, loader_n, mdvr, sizeof mdvr, &a, &b, why, sizeof why) == 0 && a == 200 &&
          b == 202, "driver partitions appended");
    check((f = fopen(IMG, "rb")) && fread(back, 1, sizeof back, f) == sizeof back && fgetc(f) == EOF &&
          fclose(f) == 0, "the image grew by 76 blocks");
    check(be32(back + 4) == 276 && back[17] == 2 && be32(back + 18) == 200 && back[23] == 2 && back[25] == 1 &&
          be32(back + 26) == 202 && back[31] == 32 && back[32] == 0xFF && back[33] == 0xFF, "driver map");
    check(be32(back + 512 * 1 + 4) == 4 && be32(back + 512 * 4 + 4) == 4 && be32(back + 512 * 3 + 8) == 200 &&
          be32(back + 512 * 4 + 8) == 202 && be32(back + 512 * 3 + 96) == loader_n &&
          be32(back + 512 * 4 + 96) == 0x4000 && be32(back + 512 * 3 + 88) == 0x17F &&
          be32(back + 512 * 4 + 88) == 0x37F, "partition map entries");
    check(be32(back + 512 * 3 + 116) == gp_ss_boot_checksum(back + 512 * 200, loader_n) &&
          be32(back + 512 * 4 + 116) == gp_ss_boot_checksum(back + 512 * 202, 0x4000) &&
          be32(back + 512 * 202 + 0x16) == 0x4000 && memcmp(back + 512 * 200, loader, loader_n) == 0,
          "checksums and contents");
    check(gp_ss_add_drivers(IMG, loader, loader_n, mdvr, sizeof mdvr, NULL, NULL, why, sizeof why) != 0,
          "a second time is refused");
    remove(IMG);
    free(loader);
}

int main(int argc, char **argv)
{
    if (argc != 2) {
        fprintf(stderr, "usage: %s <checkout>\n", argv[0]);
        return 2;
    }
    test_boot2(argv[1]);
    test_boot_display_geometry(argv[1]);
    test_check_code();
    test_forth_text();
    test_drivers(argv[1]);
    printf("%d failure%s\n", failures, failures == 1 ? "" : "s");
    return failures != 0;
}
