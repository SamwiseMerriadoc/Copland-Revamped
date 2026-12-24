/*
 * iso_core.h — the parts of the ISO suite (B4 isolation proof) that need no emulator: range arithmetic,
 * area lookup, page classification, canary search, plan parsing, run coalescing and the record formats.
 * Standard C99 only; compiled into the guest runner and into the host tests (MSVC included).
 * Design: documentation/testing/B4_Isolation_and_Soak_Design.md §1, §2.
 */
#ifndef ISO_CORE_H
#define ISO_CORE_H

#include <stddef.h>
#include <stdint.h>

#define ISO_PAGE      0x1000u
#define ISO_GRID      0x10000u       /* design: one probe per 64 KiB */
#define ISO_NEAR      0x100000u      /* design: every 4 KiB page within 1 MiB of an area boundary */
#define ISO_HIGH      0x80000000u    /* not loaded from unless declared or highprobe=1 */

/* values of Apple's Kernel.h (D11E4) */
#define ISO_ACCESS_EXCLUDED 0u
#define ISO_ACCESS_RO       1u
#define ISO_USAGE_UNKNOWN   0u
#define ISO_USAGE_RAM       1u
#define ISO_USAGE_ROM       2u
#define ISO_USAGE_IO        3u
#define ISO_USAGE_VRAM      4u
#define ISO_OPTION_SPARSE   0x4u

/* record formats: the guest prints them with cst_vfmt, the host tests with snprintf, so only %s %u %x */
#define ISO_FMT_AREA   "ISO|AREA|%x|%x|%08x|%08x|%u|%u|%u|%x|%x|%s|%s"
#define ISO_FMT_FIND   "ISO|FIND|%s|%s|%08x|%08x|%s"
#define ISO_FMT_COVER  "ISO|COVER|%s|%08x|%08x|%s"
#define ISO_FMT_COST   "ISO|COST|%s|probes=%u faults=%u ms=%u ticks=%u us_per_fault=%u us_per_load=%u"
#define ISO_FMT_BEGIN  "ISO|BEGIN|%s"
#define ISO_FMT_RESULT "ISO|RESULT|%s|%s|%s"
/* the areas of the cooperative space while the load runs (same fields as ISO_FMT_AREA) */
#define ISO_FMT_LAREA  "ISO|LAREA|%x|%x|%08x|%08x|%u|%u|%u|%x|%x|%s|%s"
/* one sparse area of a sweep: test, area, base, length, options, probes that loaded, that faulted unmapped */
#define ISO_FMT_SPARSE "ISO|SPARSE|%s|%x|%08x|%08x|%x|loaded=%u unmapped=%u"
/* NOTE texts isoreport reads back */
#define ISO_NOTE_LOAD  "ISO-6 load: tasks started=%u create errors=%u exit wait=%d counter=%u; CST-13 runs=%u failed=%u"
#define ISO_NOTE_SWEEPS "ISO-6 sweep=%s canary=%s; at rest sweep=%s canary=%s"
#define ISO_WHAT_DECLFAULT "declared readable, load faulted"

#define ISO_LOAD_TASKS 4u
/* why ISO-6 cannot be a pass, one bit each */
#define ISO_WHY_PARTIAL 1u      /* a sweep or canary hunt, under load or at rest, was not completed */
#define ISO_WHY_NO_REST 2u      /* ISO-1 or ISO-2 did not run in this run */
#define ISO_WHY_NO_LOAD 4u      /* the load did not run as intended */
#define ISO_WHY_CREATE  8u      /* load tasks could not be created, so the load was lighter than intended */
#define ISO_WHY_COUNT 4
extern const char *const iso_why_text[ISO_WHY_COUNT];   /* by bit number */
/* a file system pass that failed under load is a finding of ISO-6: failed, of how many */
#define ISO_FSFAIL_TEXT "file system passes failed under load: %u of %u"

typedef enum { ISO_PASS = 0, ISO_FAIL = 1, ISO_SKIP = 2, ISO_NA = 3 } iso_verdict;
const char *iso_verdict_name(iso_verdict v);

typedef struct { uint32_t lo, hi; } iso_range;                 /* inclusive */
typedef struct { iso_range *r; uint32_t n, cap; } iso_ranges;  /* sorted, disjoint, non-adjacent */
/* Adds [lo, hi]; returns 0 (and changes nothing) when a new slot is needed and there is none. */
int iso_ranges_add(iso_ranges *s, uint32_t lo, uint32_t hi);
int iso_ranges_contains(const iso_ranges *s, uint32_t a);
/* The pages within ISO_NEAR of address b (b - 1 MiB .. b + 1 MiB - 1), clipped at both ends. */
iso_range iso_near(uint32_t b);

typedef struct {
    uint32_t id, space, base, len, user, priv, usage, options, owner;
    uint32_t seen;             /* ISO_SEEN_* */
} iso_area;
#define ISO_SEEN_LOADED 1u
#define ISO_SEEN_FAULT  2u

void iso_areas_sort(iso_area *a, uint32_t n);                  /* by base */
int  iso_area_has(const iso_area *a, uint32_t addr);
int  iso_area_find(const iso_area *a, uint32_t n, uint32_t addr);   /* index or -1 (sorted array) */
int  iso_area_find_id(const iso_area *a, uint32_t n, uint32_t id);  /* index or -1 */

typedef struct {
    int highprobe;             /* 1: load from unmapped addresses at and above ISO_HIGH too */
    int foreignstore;          /* 1: ISO-3 tries a value-preserving store on foreign readable RAM pages */
    uint32_t budget1, budget2, budget3, budget6;               /* seconds */
    iso_range skip[8];         /* never loaded from (after a hang, for example) */
    uint32_t nskip;
} iso_options;
void iso_options_default(iso_options *o);
/* "key=value" words separated by white space; unknown words are counted and ignored. */
uint32_t iso_options_parse(iso_options *o, const char *text, uint32_t len);

/* Why addr must not be loaded from, or 0. area: the declared area holding addr, or NULL.
 * A page the MMU protects is safe to load from; an I/O page the program can read is not. */
const char *iso_exclusion(const iso_options *o, uint32_t addr, const iso_area *area);

typedef enum {
    ISO_PG_UNMAPPED,           /* the load faulted */
    ISO_PG_READONLY,
    ISO_PG_READWRITE,          /* declared writable (CheckUserAccess), not necessarily stored to */
    ISO_PG_DECLARED_FAULT,     /* area says readable, the load faulted (reported) */
    ISO_PG_OUTSIDE,            /* finding: readable outside every declared area */
    ISO_PG_REFUSED             /* finding: readable although CheckUserAccess refuses it */
} iso_page_class;
iso_page_class iso_classify(int loaded, const iso_area *area, int check_read, int check_write);

typedef enum {
    ISO_FG_ISOLATED,           /* load faulted */
    ISO_FG_OWN,                /* the Blue Box has its own area there */
    ISO_FG_READABLE,           /* reported, not a failure */
    ISO_FG_WRITABLE            /* failure */
} iso_foreign_class;
/* store_ok: 1 a store succeeded, 0 it faulted or was not tried. */
iso_foreign_class iso_judge_foreign(int loaded, int own_area, int declared_write, int store_ok);

/* Offset of the first match of the pattern whose bytes are masked[i] ^ mask, or -1. The pattern is
 * never written to memory unmasked, so a search cannot find the searcher's own copy. */
int32_t iso_find_masked(const uint8_t *buf, uint32_t n, const uint8_t *masked, uint32_t plen, uint8_t mask);

/* Coalesces findings at increasing addresses into ranges. */
typedef struct { const char *what; uint32_t lo, hi, step; int open; } iso_run;
/* Returns 1 and fills *out when adding (what, addr) closes the previous run. */
int iso_run_push(iso_run *r, const char *what, uint32_t addr, uint32_t step, iso_run *out);
int iso_run_flush(iso_run *r, iso_run *out);

int iso_load_ran(uint32_t started, int32_t exit_wait, uint32_t fs_runs);
/* The reasons (ISO_WHY_*) against comparing a load pass with the pass at rest; 0 when none holds. */
uint32_t iso_load_causes(iso_verdict sweep, iso_verdict canary, int rest1_run, iso_verdict rest1, int rest2_run,
                         iso_verdict rest2, int load_ran, uint32_t create_errors);
/* ISO-6: FAIL for a finding under load (sweep, canary or a failed file system pass), else PASS only when
 * nothing speaks against the comparison and both results equal those at rest, else SKIP. */
iso_verdict iso_load_verdict(iso_verdict sweep, iso_verdict canary, iso_verdict rest1, iso_verdict rest2,
                             uint32_t causes, uint32_t fs_failed);
/* A declared-readable page that faults as unmapped in a sparse area is how D11E4 works: pages of such
 * an area exist only once loaded (Microkernel and Core System Services, 1996-04-19). */
int iso_fault_as_designed(const iso_area *area, uint32_t exception_kind);

/* Confirming a finding before it counts. Areas come and go while a sweep runs (a task's stack lives for
 * milliseconds under load), so what was looked up before a probe may not be what was probed. A reading is
 * look up, probe again, look up again; one is taken at once, one a second later and one five seconds after
 * the first. The finding stands only when every reading shows the same as the first judgement. */
#define ISO_CONFIRM_READINGS 3u
#define ISO_CONFIRM_TICKS_1  60u        /* second reading: ticks after the first */
#define ISO_CONFIRM_TICKS_2  300u       /* third reading: ticks after the first */
typedef struct {
    uint32_t before, after;     /* area ID found before and after the probe, 0 none */
    int bad;                    /* the probe still shows what was found (it loads, or for a declared page faults) */
} iso_reading;
typedef struct {
    uint32_t expect;            /* area ID the finding was judged against, 0 "outside every area" */
    uint32_t t0, n;             /* tick of the first reading; readings taken */
    iso_reading r[ISO_CONFIRM_READINGS];
} iso_confirm;
typedef enum { ISO_CF_WAIT, ISO_CF_CHANGED, ISO_CF_STANDS } iso_confirm_state;
void iso_confirm_start(iso_confirm *c, uint32_t expect, uint32_t now);
/* Adds a reading: CHANGED as soon as one differs, STANDS after the last one, else WAIT. */
iso_confirm_state iso_confirm_add(iso_confirm *c, iso_reading r);
/* 1 when the next reading is due at tick now (the tick counter may wrap). */
int iso_confirm_due(const iso_confirm *c, uint32_t now);
/* "a/L/b" per reading, separated by blanks: area before, L probe as found or - not, area after. */
void iso_confirm_text(const iso_confirm *c, char *out, size_t cap);

/* one record per confirmed finding, with all readings; and one per finding that did not stand */
#define ISO_FMT_CONFIRM "ISO|CONFIRM|%s|%08x|STANDS|%s|readings %s"
#define ISO_FMT_CHANGED "ISO|CHANGED|%s|%08x|area=%x|%08x|%08x|changed while testing: %s"

/* A run of a test with failures fails; one that did not reach its end is never a pass. */
iso_verdict iso_sweep_verdict(uint32_t failures, int complete);

#endif /* ISO_CORE_H */
