/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_core.h — Power Patcher PROTOTYPE pipeline (proof of concept, not the shipped tool).
 *
 * The user's Copland D11E4 release (archive or unpacked)  ->  a fresh B2 image (C99 + libhfs)  ->
 * one B3 end-user image for the machine, memory and target the user chose (the project's patch
 * files, taken from the download snapshot or a checkout)  ->  output folder (+ documentation ZIP).
 */
#ifndef GP_CORE_H
#define GP_CORE_H

#include <stddef.h>

typedef void (*gp_log_fn)(void *ud, const char *line);

/* Which disk image a machine boots. */
typedef enum {
    GP_FAMILY_PCI = 0,      /* Open Firmware 1.0.5 boards: 7200, 7500, 8500, 9500 */
    GP_FAMILY_GOSSAMER = 1, /* beige Power Macintosh G3 */
    GP_FAMILY_PDM = 2       /* NuBus Power Macintosh: 6100, 7100, 8100 (no Open Firmware) */
} gp_family;

typedef struct {
    const char *id;       /* stable name, also the emulator's machine name: "pm7500" */
    const char *name;     /* shown to the user */
    const char *file_tag; /* used in the image's file name */
    gp_family family;
    int ram_max;          /* MB, the most this model takes */
    int primary;          /* 1: one of the project's three test machines; 0: a model that reuses its image */
} gp_machine;

typedef enum {
    GP_TARGET_EMULATOR = 0, /* a standard raw disk image, <name>.img */
    GP_TARGET_BLUESCSI = 1  /* the same disk, named the way a BlueSCSI adapter wants: HD<id>0_512.hda */
} gp_target;

typedef struct {
    const char *source_path;   /* "Copland D11E4.sit", a folder that holds it, or the unpacked release */
    const char *out_dir;       /* where the finished image is written */
    const char *files_root;    /* the project's patch files, repo-relative: gp_fetch()'s snapshot or a checkout */
    const char *files_commit;  /* commit they come from, for the report (NULL: ask git in files_root) */
    const char *tools_dir;     /* goldenpatch, enduserpatch, mkcfmapp (NULL: beside the program, then the
                                * checkout's build) */
    const char *docs_zip;      /* optional: documentation ZIP to copy next to the image */
    const gp_machine *machine; /* the user's machine */
    int ram_mb;                /* its memory, one of gp_machine_ram_choices() */
    gp_target target;
    int scsi_id;               /* BlueSCSI: the SCSI ID in the file name, 0..6 */
    const char *rom_path;      /* optional: the user's ROM file, checked against the machine */
    const char *system7_image; /* NuBus machines: a System 7.5 hard-disk image (Apple's disk driver,
                                * 'itlc' 0 and 'KCHR' 0 come from it; the project ships no Apple files) */
    int keep_work;             /* keep the temporary work folder (debugging) */
    int overwrite;             /* replace an existing output image */
} gp_options;

/* Returns 0 on success; on failure a reason has been logged. Blocking; safe to run on a thread
 * (it uses no global state apart from libhfs, so run one build at a time). */
int gp_build(const gp_options *opt, gp_log_fn log, void *ud);

/* The machines the program knows, in menu order. */
const gp_machine *gp_machines(size_t *count);
const gp_machine *gp_machine_by_id(const char *id);
/* Memory sizes (MB) offered for a machine, smallest first; returns how many were written. */
size_t gp_machine_ram_choices(const gp_machine *m, int *out, size_t n);
/* The emulator's memory arguments for this machine and size, e.g. "--rambank1_size 128". */
void gp_emulator_ram_args(const gp_machine *m, int ram_mb, char *out, size_t outn);
/* File name of the finished image. */
void gp_output_name(const gp_machine *m, gp_target target, int scsi_id, char *out, size_t outn);

/* A Macintosh ROM file, recognised by its size (4 MB) and the checksum in its first four bytes. */
typedef struct {
    unsigned long checksum;
    const char *name;          /* Apple's name for the ROM, NULL when the checksum is not known */
    const gp_machine *machine; /* the first machine this ROM belongs to, NULL when not known */
} gp_rom_info;
/* 0: a ROM image (name NULL when unknown); -1: unreadable or not a 4 MB ROM image (reason in why). */
int gp_identify_rom(const char *path, gp_rom_info *out, char *why, size_t whyn);
/* 1 when this ROM belongs to machine m. */
int gp_rom_fits(const gp_rom_info *rom, const gp_machine *m);

/* What the user dropped as "Copland D11E4". */
typedef struct {
    int kind;        /* 1: the StuffIt archive, 2: an unpacked release folder */
    char path[4096]; /* kind 1: the .sit; kind 2: the "Mac OS 8 D11E4 (Debug)" folder */
} gp_source;
/* 0 and *out filled, or -1 with a reason in why. No hashing here: gp_build() checks the content. */
int gp_resolve_source(const char *path, gp_source *out, char *why, size_t whyn);

/* A quick look at a System 7.5 hard-disk image: 0 when it has a driver map and Apple_Driver43
 * partitions, -1 with a reason. gp_build() does the full check. */
int gp_check_system7_image(const char *path, char *why, size_t whyn);

/* Best guess at the copland-os checkout from the executable's location (exe/../..). */
char *gp_default_repo_root(const char *argv0);

/* A downloaded, self-contained program (the Mac OS X app): point GLib at the TLS module and the
 * settings schemas it carries, before GLib starts; nothing happens when they are not there or the
 * user set the variables. Call first in main(). */
void gp_bundle_env(void);

/* The list of trusted certificates a download carries (the Mac OS X app: Homebrew's TLS library
 * reads Homebrew's own list, which users do not have), found by gp_bundle_env(); NULL if none. */
const char *gp_bundle_ca_file(void);

/* Privacy (owner, 2026-12-02): nothing the patcher shows or writes may reveal the host's user or
 * machine name. Rewrites the home folder to "~" and any remaining user name / host name to
 * "<user>" / "<host>". Every log line goes through this; front ends use it for displayed paths. */
void gp_redact(const char *in, char *out, size_t outn);

/* The program's version, e.g. "0.3-proto". */
const char *gp_version(void);

#endif
