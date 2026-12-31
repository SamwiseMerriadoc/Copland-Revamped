/* netseed.h -- the seed file logic of the programs (design: design note ENTROPY_SEED_DESIGN section 3).  C99, freestanding, no OS calls: HOST-TESTABLE.
 * The program that owns the file system supplies the five callbacks; the stack side is reached through the control stream messages SEED_GET / SEED_PUT (otmod_core.c).
 * Order at start (netseed_start): read the old file -> ask the stack for a NEW export (GET) -> write the file with it -> hand the OLD bytes to the stack (PUT) with
 * rewritten = (the write succeeded) and time_ok = (the old file's modification time is not in the future).  The stack credits (at most 32, and at most what the file says the pool held when it was written) only if both are 1; if the rewrite failed the old bytes are still handed over with rewritten = 0: mixed in, credited 0.
 * Never credited: a missing, short, long or all-zero file, a file whose rewrite failed, a file dated in the future.  No path blocks the start: every failure only returns a code.
 * Weakness, stated in the design: a COPY of the file (cloned image, restored backup) is accepted once per copy; the live sources are what makes the pool ready. */
#ifndef NETSEED_H
#define NETSEED_H
#include <stddef.h>
#include <stdint.h>

#define NETSEED_LEN 32u

typedef struct netseed_io {
    void *ctx;
    /* read the whole file: returns 0 and sets *got (bytes read, at most cap) and *mtime (seconds), or a nonzero code (missing, unreadable) */
    int      (*read_file)(void *ctx, uint8_t *buf, size_t cap, size_t *got, uint32_t *mtime);
    /* replace the file with exactly 32 bytes (create if missing): 0 = written and closed */
    int      (*write_file)(void *ctx, const uint8_t seed[NETSEED_LEN]);
    /* ask the stack for a new export; 0 = got it */
    int      (*get)(void *ctx, uint8_t out[NETSEED_LEN]);
    /* hand the old bytes to the stack; *credited = bits it credited (0 or 32); returns 0 = delivered */
    int      (*put)(void *ctx, const uint8_t in[NETSEED_LEN], int rewritten, int time_ok, unsigned *credited);
    /* current time in seconds, or 0 if unknown (then time_ok is 0: nothing is credited) */
    uint32_t (*now)(void *ctx);
} netseed_io;

typedef enum {
    NETSEED_OK_CREDITED = 0,     /* old file used, 32 bits credited */
    NETSEED_NO_FILE,             /* missing/unreadable: a new file was written, nothing credited */
    NETSEED_BAD_SIZE,            /* short or long: replaced, nothing credited */
    NETSEED_BLANK,               /* all zero: replaced, nothing credited */
    NETSEED_FUTURE,              /* modification time in the future (or time unknown): replaced, nothing credited */
    NETSEED_WRITE_FAILED,        /* the new file could not be written: old bytes were NOT credited */
    NETSEED_NO_STACK,            /* GET failed: the file is left as it is, nothing credited */
    NETSEED_PUT_FAILED           /* the stack did not answer the PUT: nothing known to be credited */
} netseed_result;

/* at the start of the program (after TCP/IP is on) */
netseed_result netseed_start(const netseed_io *io, unsigned *credited);
/* refresh at a clean off: GET + write (round 35f: NO 10-minute write: a moved disk usage count keeps a disk from resting, power_server.c pm_usage_reply); returns 0 or the failing step (1 = GET, 2 = write) */
int netseed_refresh(const netseed_io *io);
const char *netseed_result_name(netseed_result r);
#endif
