/*
 * cstreport.h — libcoplandhost: what a CST run records and the two reports it writes (ADR-0009 Phase 4,
 * third `cstd` slice). Port of the event records, save_report(), classify_llnub_events() and
 * run_provenance() of tests/b2s_stress_env/copland_stress_env.py and of the report in
 * tests/b3_stress_suite/run_cst.py. Same keys, same order, same text. Pure logic apart from allocation.
 *
 * cst_report.json carries the CST verdict (cstverdict.h). result.json first carries the B2-S classifier's
 * own verdict and is rewritten with the CST's, as run_cst.py's reconcile_session_report() does.
 */
#ifndef COPLANDHOST_CSTREPORT_H
#define COPLANDHOST_CSTREPORT_H

#include <coplandhost/buf.h>
#include <coplandhost/cstverdict.h>
#include <coplandhost/json.h>
#include <coplandhost/jsonw.h>
#include <coplandhost/screen.h>
#include <coplandhost/volcheck.h>

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ------------------------------------------------------------- events */

#define CH_CST_TYPE_SERIAL_TIMEOUT 0xFFFEu /* the emulator stopped reading the serial line */

typedef struct {
    double t;                /* seconds since the boot words, rounded to 0.01 */
    uint16_t seq, type;
    uint32_t len;            /* payload bytes; for a serial timeout, the bytes not sent */
    char *msg;               /* 0x0451 text (latin1, NUL-terminated), or NULL */
    size_t msg_len;
    uint8_t *pay;            /* 0x044d payload, or NULL */
    const char *known_benign;
    int duplicate;           /* a retransmission: recorded, not answered */
    int declined;            /* 0x044d handed to the task's own handler */
    const char *reply;       /* "propagate" or "decline" when declined */
    cj_value *halt_context;  /* what was read over the nub at this halt, owned by the log; or NULL */
} ch_cst_rec;

typedef struct {
    ch_cst_rec *ev;
    size_t n, cap;
} ch_cst_log;

void ch_cst_log_free(ch_cst_log *log);
/* Records one nub notification and decodes it. The pointer is valid until the next add. */
ch_cst_rec *ch_cst_log_nub(ch_cst_log *log, double t, const uint8_t *pay, size_t pay_len);
void ch_cst_log_timeout(ch_cst_log *log, double t, size_t len);
/* Python's round(t, 2). */
double ch_cst_round2(double t);

/* classify_llnub_events(): the verdict and, in faults (may be NULL, room for log->n indices), the events
 * that make it. The framebuffer faults of shots follow those events in the report's fault list. */
const char *ch_cst_session_verdict(const ch_cst_log *log, const ch_shot *shots, size_t nshots,
                                   size_t *faults, size_t *n_faults);

/* ------------------------------------------------------------- reports */

typedef struct { /* any string may be NULL (null in the report) */
    const char *image, *image_sha256, *rom, *rom_sha256, *emulator, *emulator_sha256, *patch_sha256;
    const char *commit, *branch;
    int dirty; /* 1, 0, or -1 unknown */
    const char *recorded;
} ch_cst_provenance;

typedef struct { /* post_run_disk; present = 0 writes null */
    int present;
    const char *disk, *sha256;
    unsigned long long size;
    const char *kept, *note, *error; /* NULL = key absent */
    int deleted;
} ch_cst_disk;

typedef struct {
    const char *machine, *model;        /* model NULL = none */
    long ram_mb;
    const char *cpu;                    /* result.json only */
    int native_g3_root;                 /* result.json only */
    const char *run_name;               /* result.json only */
    const char *prepared_image;         /* result.json only */
    const char *golden_image;
    const int *plan;                    /* NULL = no --only */
    size_t plan_n;
    const char *run_dir;
    const char *reply;                  /* --task-exception-reply */
    const char *no_firmware;            /* why CST-01/02 do not apply, or NULL */
    int skip_firmware;
    double cpu_mhz;                     /* 0 = not given */
    int cpu_mhz_is_int;                 /* taken from a --model profile */
    const char *ram_note;               /* PDM boards, or NULL */
    ch_cst_provenance prov;
    const char *source_image_sha256;
    const char *runner, *runner_sha256; /* NULL = the built runner */
    int compact_result;                 /* --compact-result: result.json only, see ch_cst_write_result() */
    char *const *fw_lines;              /* latin1 */
    size_t fw_n;
    const char *transcript;             /* latin1 */
    size_t transcript_len;
    const ch_shot *shots;               /* result.json: every captured picture, in order */
    size_t nshots;
    const cj_value *alert_check;        /* the CST-15 host check's record, or NULL */
    int suite_end;
    const char *results_file;           /* MacRoman bytes from the disk, or NULL */
    size_t results_file_len;
    ch_cst_disk disk;
    const char *host_error;             /* cstd only: why the host gave the run up; NULL = it did not */
    const char *probe, *probe_run;      /* result.json: "probe" (NULL = "cst") and "run" (cmprun) */
    const ch_vol_check *volume;         /* the post-run disk against the source image; NULL = not checked */
} ch_cst_run;

typedef struct {
    ch_cst_ev_class *cls; /* one per event */
    ch_cst_counts counts;
    ch_cst_results res;
    struct {
        const char *detail;
        size_t len;
    } detail[100];
    int order[100];       /* stages in the order their first result arrived */
    size_t n_order;
    ch_cst_verdict v;
    struct { /* a firmware CST-nn FAIL seen while the in-guest tests are another suite's */
        int seen;
        const char *detail;
        size_t len;
    } fw_fail[CH_CST_STAGES + 1];
    size_t n_fw_fail;
    int no_results_file;  /* SUITE END seen, but "CST Results" was not read back */
    int pass;             /* v.pass, no firmware failure, no host error, results file, no new disk damage */
} ch_cst_eval;

/* Classifies the events and computes the verdict. e points into run and log: keep both. */
void ch_cst_evaluate(const ch_cst_run *run, const ch_cst_log *log, ch_cst_eval *e);
void ch_cst_eval_free(ch_cst_eval *e);

/* The "provenance" object, at the writer's place; empty when p->image is NULL. */
void ch_cst_write_provenance(ch_jsonw *w, const ch_cst_provenance *p);

void ch_cst_write_report(const ch_cst_run *run, const ch_cst_log *log, const ch_cst_eval *e, ch_buf *out);
/* result.json. cst_verdict NULL: the session classifier's verdict; otherwise the reconciled form. */
/* result.json. With run->compact_result the halts (0x044d) are thinned, after the session verdict has read
 * the whole log: per test (the last "[CST] <test> BEGIN" before the halt) the first and the last
 * CH_CST_COMPACT_HALTS; halts that were not declined, or that have a halt_context, are always kept; repeats
 * are left out; no words_off6; type 0x0000 events only counted. "halt_counts" and "compact" hold the
 * totals, fault_count stays the true total. */
#define CH_CST_COMPACT_HALTS 100
void ch_cst_write_result(const ch_cst_run *run, const ch_cst_log *log, const char *cst_verdict, ch_buf *out);

/* ------------------------------------------------------------- names and the plan */

/* "cst_<machine>_all" or "cst_<machine>_only_3_4". */
void ch_cst_run_name(const char *machine, const int *plan, size_t plan_n, ch_buf *out);
/* The "CST Plan" file the runner reads, as MacBinary II. Returns 0 or -1. */
int ch_cst_plan_file(const int *plan, size_t plan_n, ch_buf *out);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_CSTREPORT_H */
