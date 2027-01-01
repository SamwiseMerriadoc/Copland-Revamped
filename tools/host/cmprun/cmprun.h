/*
 * cmprun.h — the B3 comparison harness in C99 (ADR-0009 group E): the parts shared by its files. Port of
 * tests/b3_native_reference/compare/{run_compare,machines,montage_compare}.py. POSIX only.
 */
#ifndef CMPRUN_H
#define CMPRUN_H

#include <coplandhost/buf.h>
#include <coplandhost/cmpscen.h>
#include <coplandhost/json.h>
#include <coplandhost/jsonw.h>

#include <signal.h>
#include <stddef.h>

#define CMP_PATH 4096

extern volatile sig_atomic_t cmp_stop;

/* "[HH:MM:SS] text" on stdout */
void cmp_say(const char *fmt, ...);
/* latin1 guest text behind a prefix */
void cmp_say_latin1(const char *prefix, const char *s);

typedef struct { /* parsed JSON values, in order */
    cj_value **v;
    size_t n;
} cmp_list;

/* Parses one JSON text and appends it. */
void cmp_list_add(cmp_list *l, const ch_buf *json);
void cmp_list_move(cmp_list *to, cmp_list *from);
void cmp_list_free(cmp_list *l);

/* ------------------------------------------------------------- disk.c */

typedef struct {
    const char *asset, *folder, *new_name;
} cmp_install;

/* The MacBinary file of an asset name (malloc'd), made first for "system755"; NULL with err set. */
char *cmp_asset(const char *repo, const char *name, char *err, size_t errlen);
/* Puts the assets on the image (hfsutils). 0, or -1 with err. */
int cmp_install_into(const char *repo, const char *image, const cmp_install *in, size_t n, char *err,
                     size_t errlen);
/* Reads the paths back from a copy of the image into dest, appending one record per file to files and one
 * log line each; a record says whether its file holds text (may be NULL) among the markers. 0, or -1 with err. */
/* 1 when the MacBinary file's data or resource fork holds text ("^text": the data fork begins with it) */
int cmp_mb_holds(const uint8_t *mb, size_t len, const char *text);

int cmp_extract(const char *image, const char *const *paths, size_t n, const char *text, const char *dest,
                cmp_list *files, char *err, size_t errlen);

/* ------------------------------------------------------------- the machines */

typedef struct {
    const char *machine;   /* "pm7500", ..., "refppc", "ref68k" */
    const char *repo;
    const char *run_dir;   /* the comparison run */
    const char *image;     /* the Copland image, as given: it goes into result.json */
    const char *cpu;       /* or NULL */
    double cpu_mhz;        /* 0 = not given */
    long ram_mb;
} cmp_config;

typedef struct cmp_machine cmp_machine;

/* One machine's verbs. boot, step and event return as described; the reason of a -1 is in error(). */
typedef struct {
    /* Boots a fresh disk (the image plus the installs) and appends the boot records to steps; a Copland
     * machine leaves the session's folder in stress_run. 0 or -1. */
    int (*boot)(cmp_machine *m, const cmp_install *in, size_t nin, cmp_list *steps, char *stress_run, size_t cap);
    /* One step of a scenario; shots are named <prefix>_<name>. 0 or -1. */
    int (*step)(cmp_machine *m, const ch_cmp_step *st, const char *prefix);
    /* The nub's 0x0451 and 0x044d messages since the last call: text (latin1, at most 300 bytes) and whether
     * it is a task halt. Returns 0 when there is no further one. */
    int (*event)(cmp_machine *m, const char **msg, int *halt);
    /* Writes the session's report and ends the emulator. */
    void (*shutdown)(cmp_machine *m);
    const char *(*disk_image)(const cmp_machine *m);
    const char *(*error)(const cmp_machine *m);
    void (*free)(cmp_machine *m);
} cmp_ops;

struct cmp_machine { /* the head of each machine's own struct */
    const cmp_ops *ops;
};

cmp_machine *cmp_copland_new(const cmp_config *cfg); /* copland.c */
cmp_machine *cmp_ref_new(const cmp_config *cfg);     /* ref.c: the System 7.5.5 machines */

/* 1 if an emulator is still running after 30 s (copland.c). */
int cmp_emulator_running(void);
/* The display outside an emulator slot (":45"): started if missing, restarted if it no longer answers.
 * 0, or -1 with err. */
int cmp_shared_display(char *err, size_t errlen);

/* ref.c: "cmprun point <machine> X Y [act] [VIAX VIAY]" and "cmprun menu TITLE_X ITEM_Y", the pointer by
 * hand (macpoint.py, mp68.py, menu.py). */
int cmp_point(const char *repo, int argc, char **argv, int menu);

/* ------------------------------------------------------------- montage.c */

int cmp_montage(const char *repo, int argc, char **argv);

#endif /* CMPRUN_H */
