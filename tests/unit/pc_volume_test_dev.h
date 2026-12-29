/*
 * pc_volume_test_dev.h: the made-up source device and allocator of the PC disk core's tests. The device is an
 * image in memory that may claim to be larger than the image (the rest reads as zeros); it counts requests
 * that reach past its end, which the core must never make, and it can be told to fail.
 */
#include "pc_volume.h"

typedef struct {
    const uint8_t *img;
    uint32_t bytes;      /* of the image */
    uint32_t block_size; /* what the device says */
    uint32_t blocks;     /* what the device says */
    uint32_t reads, out_of_range;
    uint32_t fail_at;    /* 0: never; n: the n-th read and all after it fail */
} test_dev;

typedef struct {
    uint32_t live, count;
    uint32_t fail_at;    /* 0: never; n: the n-th allocation and all after it fail */
} test_mem;

static int test_read(void *ctx, uint32_t block, uint32_t count, void *buf)
{
    test_dev *d = (test_dev *)ctx;
    uint64_t off = (uint64_t)block * d->block_size, len = (uint64_t)count * d->block_size;
    uint8_t *out = (uint8_t *)buf;
    uint32_t have = 0;

    d->reads++;
    if (block > d->blocks || count > d->blocks - block || count == 0u) {
        d->out_of_range++;
        return 1;
    }
    if (d->fail_at != 0u && d->reads >= d->fail_at)
        return 1;
    if (off < d->bytes) {
        have = d->bytes - off < len ? (uint32_t)(d->bytes - off) : (uint32_t)len;
        memcpy(out, d->img + (uint32_t)off, have);
    }
    memset(out + have, 0, (size_t)(len - have));
    return 0;
}

static void test_dev_init(test_dev *d, const uint8_t *img, uint32_t bytes, uint32_t block_size)
{
    memset(d, 0, sizeof *d);
    d->img = img;
    d->bytes = bytes;
    d->block_size = block_size;
    d->blocks = bytes / block_size;
}

static void test_device(test_dev *d, pcv_device *out)
{
    out->ctx = d;
    out->read = test_read;
    out->block_size = d->block_size;
    out->block_count = d->blocks;
}
