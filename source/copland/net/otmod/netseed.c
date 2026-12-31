/* netseed.c -- see netseed.h */
#include "netseed.h"

static int blank(const uint8_t *b)
{
    unsigned i;
    for (i = 0; i < NETSEED_LEN; i++) if (b[i] != 0u) return 0;
    return 1;
}

netseed_result netseed_start(const netseed_io *io, unsigned *credited)
{
    uint8_t old[NETSEED_LEN + 1u], fresh[NETSEED_LEN];
    size_t got = 0;
    uint32_t mtime = 0, now;
    int have_old = 0, usable = 0, rewritten, time_ok = 0;
    netseed_result res = NETSEED_OK_CREDITED;
    unsigned bits = 0;
    if (credited != NULL) *credited = 0;
    if (io == NULL || io->read_file == NULL || io->write_file == NULL || io->get == NULL || io->put == NULL || io->now == NULL) return NETSEED_NO_STACK;
    if (io->read_file(io->ctx, old, sizeof old, &got, &mtime) != 0) { res = NETSEED_NO_FILE; }
    else if (got != NETSEED_LEN) { res = NETSEED_BAD_SIZE; }
    else if (blank(old)) { res = NETSEED_BLANK; }
    else { have_old = 1; usable = 1; }
    now = io->now(io->ctx);
    if (usable) {
        time_ok = (now != 0u && mtime <= now);
        if (!time_ok) { res = NETSEED_FUTURE; usable = 0; }
    }
    if (io->get(io->ctx, fresh) != 0) return NETSEED_NO_STACK;      /* the file stays as it is: nothing was changed */
    rewritten = (io->write_file(io->ctx, fresh) == 0);
    if (!have_old || !usable) return res;                            /* nothing to hand over; the new file is in place (or not: no credit either way) */
    if (!rewritten) { unsigned none = 0; (void)io->put(io->ctx, old, 0, 1, &none); return NETSEED_WRITE_FAILED; }   /* round 35f: the old bytes are MIXED in but credited 0 (the same bytes may be read again at the next start) */
    if (io->put(io->ctx, old, 1, 1, &bits) != 0) return NETSEED_PUT_FAILED;
    if (credited != NULL) *credited = bits;
    return NETSEED_OK_CREDITED;
}

int netseed_refresh(const netseed_io *io)
{
    uint8_t fresh[NETSEED_LEN];
    if (io == NULL || io->get == NULL || io->write_file == NULL) return 1;
    if (io->get(io->ctx, fresh) != 0) return 1;
    return io->write_file(io->ctx, fresh) == 0 ? 0 : 2;
}

const char *netseed_result_name(netseed_result r)
{
    switch (r) {
    case NETSEED_OK_CREDITED: return "old seed used";
    case NETSEED_NO_FILE: return "no seed file";
    case NETSEED_BAD_SIZE: return "seed file has the wrong size";
    case NETSEED_BLANK: return "seed file is blank";
    case NETSEED_FUTURE: return "seed file is dated in the future";
    case NETSEED_WRITE_FAILED: return "seed file could not be rewritten";
    case NETSEED_NO_STACK: return "stack did not answer";
    case NETSEED_PUT_FAILED: return "seed not delivered";
    }
    return "?";
}
