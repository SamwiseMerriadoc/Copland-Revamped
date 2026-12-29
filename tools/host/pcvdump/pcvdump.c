/*
 * pcvdump IMAGE [OUT]: reads a FAT or ISO 9660 image with the PC disk core (source/copland/pcdisk), prints
 * what it found and, with OUT, writes the synthesized HFS volume (hfscheck and hfsutils read it). IMAGE is only
 * read. OUT must not exist. Exit 0: done; 1: the core refused the image; 2: a file problem.
 */
#if !defined(_WIN32) && !defined(_POSIX_C_SOURCE)
#define _POSIX_C_SOURCE 200809L /* fseeko/ftello */
#endif
#define _FILE_OFFSET_BITS 64

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>

#include "coplandhost/buf.h"
#include "pc_volume.h"

static int seek64(FILE *f, uint64_t off, int whence)
{
#ifdef _WIN32
    return _fseeki64(f, (long long)off, whence);
#else
    return fseeko(f, (off_t)off, whence);
#endif
}

static int file_read(void *ctx, uint32_t block, uint32_t count, void *buf)
{
    FILE *f = (FILE *)ctx;

    if (seek64(f, (uint64_t)block * 512u, SEEK_SET) != 0)
        return 1;
    return fread(buf, 512, count, f) != count;
}

static void *heap_alloc(void *ctx, uint32_t n)
{
    (void)ctx;
    return malloc(n);
}

static void heap_free(void *ctx, void *p)
{
    (void)ctx;
    free(p);
}

int main(int argc, char **argv)
{
    FILE *in, *out;
    pcv_device dev;
    pcv_allocator al;
    pcv_volume *v;
    pcv_info info;
    static uint8_t buf[128 * 512];
    uint64_t size;
    uint32_t s;
    int r, status = 0;

    if (argc != 2 && argc != 3) {
        fprintf(stderr, "usage: pcvdump IMAGE [OUT]\n");
        return 2;
    }
    in = fopen(argv[1], "rb");
    if (in == NULL || seek64(in, 0, SEEK_END) != 0) {
        fprintf(stderr, "pcvdump: cannot read %s\n", argv[1]);
        return 2;
    }
#ifdef _WIN32
    size = (uint64_t)_ftelli64(in);
#else
    size = (uint64_t)ftello(in);
#endif
    dev.ctx = in;
    dev.read = file_read;
    dev.block_size = 512;
    dev.block_count = size / 512u > 0xFFFFFFFFu ? 0xFFFFFFFFu : (uint32_t)(size / 512u);
    al.ctx = NULL;
    al.alloc = heap_alloc;
    al.free = heap_free;
    r = pcv_mount(&dev, &al, NULL, &v);
    if (r != PCV_OK) {
        fprintf(stderr, "pcvdump: %s: refused (%d)\n", argv[1], r);
        fclose(in);
        return 1;
    }
    pcv_get_info(v, &info);
    printf("kind %lu: %lu files, %lu folders, %lu left out as too large, %lu damaged, %lu sectors, "
           "%lu bytes per allocation block, %lu bytes of memory\n",
           (unsigned long)info.kind, (unsigned long)info.files, (unsigned long)info.folders,
           (unsigned long)info.skipped_large, (unsigned long)info.damaged, (unsigned long)info.sectors,
           (unsigned long)info.alloc_block, (unsigned long)info.memory);
    if (argc == 3) {
        out = ch_create_new(argv[2]); /* never one that is there */
        if (out == NULL) {
            fprintf(stderr, errno == EEXIST ? "pcvdump: %s exists; not written over\n" : "pcvdump: cannot write %s\n",
                    argv[2]);
            status = 2;
        } else {
            unsigned long bad = 0;
            for (s = 0; s < info.sectors; s++) {
                if (pcv_read(v, s, 1, buf) != PCV_OK) {
                    size_t i;
                    for (i = 0; i < 512; i++)
                        buf[i] = 0;
                    bad++;
                }
                if (fwrite(buf, 1, 512, out) != 512) {
                    status = 2;
                    break;
                }
            }
            if (fclose(out) != 0)
                status = 2;
            if (bad != 0)
                printf("%lu sectors could not be read from the source (written as zeros)\n", bad);
        }
    }
    pcv_unmount(v);
    fclose(in);
    return status;
}
