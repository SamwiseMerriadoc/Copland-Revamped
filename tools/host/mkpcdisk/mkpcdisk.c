/*
 * mkpcdisk KIND OUT: writes one disk image for the PC disk tests. OUT must not exist (never written over).
 *
 *   partition tables only, 8 MB (pcdisk.h, for BSPCPar): fat mix four loop self beyond wrap overlap gpt
 *       bootfat hybrid hfsbare empty badlogical mac long deep
 *   real file systems with the sample tree (pcfs_sample.h): fat12 fat16 fat32 iso joliet multiextent
 *   damaged FAT: fat12:DAMAGE, fat16:DAMAGE or fat32:DAMAGE, DAMAGE one of loop shortchain longchain
 *       hugesize crosslink dirloop outside dirchain lfnsum bpb-bps bpb-spc bpb-fats bpb-huge bpb-fatsz
 *       bpb-root truncated
 */
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "coplandhost/buf.h"
#include "pcdisk.h"
#include "pcfs_sample.h"

static void write_new(const char *path, const uint8_t *p, size_t n)
{
    FILE *f = ch_create_new(path);
    int bad;

    if (f == NULL)
        ch_die(errno == EEXIST ? "%s exists; not written over" : "cannot write %s", path);
    bad = fwrite(p, 1, n, f) != n;
    if (fclose(f) != 0 || bad)
        ch_die("cannot write %s", path);
}

static int file_system(const char *kind, const char *out)
{
    static pfs_tree tree;
    static pfs_layout layout;
    const char *colon = strchr(kind, ':');
    size_t len = colon != NULL ? (size_t)(colon - kind) : strlen(kind);
    int k, d = -1;
    uint32_t bytes;
    uint8_t *img;

    for (k = 0; k < PFS_KINDS; k++)
        if (strlen(pfs_kind_name[k]) == len && memcmp(kind, pfs_kind_name[k], len) == 0)
            break;
    if (k == PFS_KINDS)
        return 0;
    if (colon != NULL) {
        for (d = 0; d < PFS_DAMAGE_KINDS && strcmp(colon + 1, pfs_damage_name[d]) != 0; d++)
            ;
        if (d == PFS_DAMAGE_KINDS || k > PFS_FAT32)
            return 0;
    }
    img = (uint8_t *)ch_xmalloc(PFS_IMAGE_MAX);
    pfs_sample(&tree);
    bytes = pfs_make(img, (enum pfs_kind)k, &tree, &layout);
    if (bytes == 0)
        ch_die("cannot make %s", kind);
    if (d >= 0)
        bytes = pfs_damage_fat(img, (enum pfs_damage_kind)d, &tree, &layout);
    write_new(out, img, bytes);
    free(img);
    return 1;
}

int main(int argc, char **argv)
{
    int k;
    uint8_t *img;

    ch_set_progname("mkpcdisk");
    if (argc != 3) {
        fprintf(stderr, "usage: mkpcdisk KIND OUT\n");
        return 2;
    }
    if (file_system(argv[1], argv[2]))
        return 0;
    for (k = 0; k < PCD_KINDS && strcmp(argv[1], pcd_names[k]) != 0; k++)
        ;
    if (k == PCD_KINDS)
        ch_die("unknown kind %s", argv[1]);
    img = (uint8_t *)ch_xmalloc((size_t)PCD_SECTORS * PCD_SECTOR);
    pcd_build(img, (enum PcdKind)k);
    write_new(argv[2], img, (size_t)PCD_SECTORS * PCD_SECTOR);
    free(img);
    return 0;
}
