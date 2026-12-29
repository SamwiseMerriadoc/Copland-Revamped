/*
 * One line per sample and damaged image: what the PC disk core made of it, with a digest of every byte of the
 * synthesized volume. Built natively and as freestanding PowerPC (-DUSB_TEST_BARE, under qemu-ppc); the two
 * outputs must be equal (pc_volume_compare.cmake). Exit 1 when a sound sample does not mount.
 */
#ifdef USB_TEST_BARE
#define USB_TEST_BARE_MAIN
#define PFS_BARE
#endif
#include <stddef.h>
#include <stdint.h>

#include "usb_test_bare.h"

#ifdef USB_TEST_BARE
size_t strlen(const char *s)
{
    size_t n = 0;
    while (s[n] != '\0')
        n++;
    return n;
}
#endif

#include "pc_volume_test_dev.h"
#include "../../tools/host/mkpcdisk/pcfs_sample.h"

enum { ARENA = 4 * 1024 * 1024, DUMP_LIMIT = 100000 };

static uint8_t arena[ARENA];
static uint32_t arena_used;
static uint8_t image[PFS_IMAGE_MAX];

static void *arena_alloc(void *ctx, uint32_t n)
{
    void *p;

    (void)ctx;
    n = (n + 7u) & ~7u;
    if (n > ARENA - arena_used)
        return NULL;
    p = arena + arena_used;
    arena_used += n;
    return p;
}

static void arena_free(void *ctx, void *p)
{
    (void)ctx;
    (void)p;
}

static int line(const char *kind, const char *damage, uint32_t bytes, uint32_t block_size)
{
    static uint8_t sec[512];
    test_dev d;
    pcv_device dev;
    pcv_allocator al;
    pcv_volume *v;
    pcv_info in;
    uint32_t s, i, a = 2166136261u, errors = 0, step;
    int r;

    arena_used = 0;
    test_dev_init(&d, image, bytes, block_size);
    test_device(&d, &dev);
    al.ctx = NULL;
    al.alloc = arena_alloc;
    al.free = arena_free;
    r = pcv_mount(&dev, &al, NULL, &v);
    if (r != PCV_OK) {
        printf("%s %s: refused %d\n", kind, damage, r);
        return 1;
    }
    pcv_get_info(v, &in);
    step = in.sectors > DUMP_LIMIT ? in.sectors / DUMP_LIMIT + 1u : 1u;
    for (s = 0; s < in.sectors; s += step) {
        if (pcv_read(v, s, 1, sec) != PCV_OK) {
            errors++;
            continue;
        }
        for (i = 0; i < 512u; i++)
            a = (a ^ sec[i]) * 16777619u;
    }
    for (s = in.sectors; s > 0u; s -= s > step ? step : s) { /* and backwards, from the checkpoints */
        if (pcv_read(v, s - 1u, 1, sec) != PCV_OK) {
            errors++;
            continue;
        }
        for (i = 0; i < 512u; i++)
            a = (a ^ sec[i]) * 16777619u;
    }
    pcv_unmount(v);
    printf("%s %s: %u files %u folders %u damaged %u sectors %u errors digest %08X out %u\n", kind, damage,
           (unsigned)in.files, (unsigned)in.folders, (unsigned)in.damaged, (unsigned)in.sectors,
           (unsigned)errors, (unsigned)a, (unsigned)d.out_of_range);
    return 0;
}

int main(void)
{
    static pfs_tree tree;
    static pfs_layout layout;
    int k, dk, failed = 0;
    uint32_t i;

    pfs_sample(&tree);
    for (k = 0; k < PFS_KINDS; k++) {
        uint32_t bytes = pfs_make(image, (enum pfs_kind)k, &tree, &layout);
        failed |= line(pfs_kind_name[k], "sound", bytes, k >= PFS_ISO ? 2048u : 512u);
    }
    for (k = PFS_FAT12; k <= PFS_FAT32; k++)
        for (dk = 0; dk < PFS_DAMAGE_KINDS; dk++) {
            uint32_t bytes;
            pfs_make(image, (enum pfs_kind)k, &tree, &layout);
            bytes = pfs_damage_fat(image, (enum pfs_damage_kind)dk, &tree, &layout);
            (void)line(pfs_kind_name[k], pfs_damage_name[dk], bytes, 512);
        }
    /* long broken-up chains, with checkpoints; then one of them made to loop */
    for (k = PFS_FAT16; k <= PFS_FAT32; k++) {
        pfs_fat_opt f = { 16, 1, 20000, 3, "CHAINS", 1 };
        uint32_t bytes;

        if (k == PFS_FAT32)
            f.type = 32;
        tree.n = 0;
        pfs_add(&tree, -1, "one.bin", 150000, 0);
        pfs_add(&tree, -1, "two.bin", 90000, 0);
        bytes = pfs_build_fat(image, &f, tree.item, tree.n, &layout);
        failed |= line(pfs_kind_name[k], "chains", bytes, 512);
        {
            pfs_fat fat;
            uint32_t c = layout.first_cluster[0];
            fat.img = image;
            fat.l = &layout;
            fat.type = f.type;
            for (i = 0; i < 100u; i++)
                c = pfs_fat_get(&fat, c);
            pfs_fat_set(&fat, c, layout.first_cluster[0]);
        }
        (void)line(pfs_kind_name[k], "long-loop", bytes, 512);
    }
    return failed;
}
