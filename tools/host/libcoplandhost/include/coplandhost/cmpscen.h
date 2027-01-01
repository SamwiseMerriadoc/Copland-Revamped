/*
 * cmpscen.h — libcoplandhost: the B3 comparison scenarios, read from the text file
 * tests/b3_native_reference/compare/scenarios.txt (its head describes the format). Port of the data in
 * scenarios.py. Pure logic apart from allocation.
 */
#ifndef COPLANDHOST_CMPSCEN_H
#define COPLANDHOST_CMPSCEN_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CH_CMP_OPEN, CH_CMP_KEY, CH_CMP_TEXT, CH_CMP_CLICK, CH_CMP_DRAG, CH_CMP_WIGGLE, CH_CMP_WAIT,
    CH_CMP_SETTLE, CH_CMP_SHOT, CH_CMP_CHANGED, CH_CMP_SHOWS, CH_CMP_NOPS
} ch_cmp_opcode;

extern const char *const ch_cmp_op_names[CH_CMP_NOPS];

#define CH_CMP_PARTS 8
#define CH_CMP_COPLAND 1
#define CH_CMP_REF 2

typedef struct {
    ch_cmp_opcode op;
    int on;                           /* 0: every machine; CH_CMP_COPLAND or CH_CMP_REF: only those */
    int n[4];                         /* click x y; drag x1 y1 x2 y2; wait s; settle max polls; changed px */
    const char *part[CH_CMP_PARTS];   /* open: the path; key, text, shot: part[0]; click: how,
                                         if given; changed: the two shot names;
                                         shows: a shot name and a picture file */
    size_t nparts;
} ch_cmp_step;

typedef struct {
    ch_cmp_step *s;
    size_t n, cap;
} ch_cmp_steps;

typedef struct { /* a program of A-01/A-02 */
    const char *key, *title;
    ch_cmp_step open;
    ch_cmp_steps first, again; /* again is a copy of first when the file gives none */
} ch_cmp_program;

#define CH_CMP_EXTRAS 8

typedef struct { /* one fresh boot of A-03 .. */
    const char *scenario, *name;
    struct {
        const char *asset, *folder, *new_name; /* new_name may be NULL */
    } install[CH_CMP_EXTRAS];
    size_t ninstall;
    const char *extract[CH_CMP_EXTRAS];
    size_t nextract;
    const char *contains; /* text one of the extracted files must hold, or NULL */
    ch_cmp_steps steps;
} ch_cmp_boot;

typedef struct {
    char *text; /* the file, cut into the strings above */
    ch_cmp_program *prog;
    size_t nprog;
    ch_cmp_boot *boot;
    size_t nboot;
    struct {
        const char *name;
        ch_cmp_steps steps;
    } *def;
    size_t ndef;
} ch_cmp_scen;

/* Parses len bytes of the file. 0, or -1 with a message ("line N: ...") in err; free s either way. */
int ch_cmp_scen_parse(ch_cmp_scen *s, const char *data, size_t len, char *err, size_t errlen);
void ch_cmp_scen_free(ch_cmp_scen *s);
const ch_cmp_program *ch_cmp_program_find(const ch_cmp_scen *s, const char *key);
/* 1 when at least one boot belongs to scenario id. */
int ch_cmp_has_scenario(const ch_cmp_scen *s, const char *id);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_CMPSCEN_H */
