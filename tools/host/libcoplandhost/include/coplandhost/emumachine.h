/*
 * emumachine.h — libcoplandhost: the DingusPPC machines the project boots, their RAM bank maps and the
 * emulator command line (ADR-0009 Phase 4, third `cstd` slice). Shared by copland_play and cstd.
 *
 * Port of the machine table, pdm_ram_bank_args / tnt_ram_bank_args / ram_mb_to_bank_args /
 * gossamer_ram_bank_args, MODEL_PROFILES and the argv assembly in
 * tests/b2s_stress_env/copland_stress_env.py. Pure logic: no I/O, no allocation.
 */
#ifndef COPLANDHOST_EMUMACHINE_H
#define COPLANDHOST_EMUMACHINE_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    CH_EMU_OF105,    /* Open Firmware 1.0.5: pm7500, pm7200, pm8500, pm9500 */
    CH_EMU_PDM,      /* no Open Firmware: pm6100, pm7100, pm8100 */
    CH_EMU_GOSSAMER  /* Beige G3: pmg3dt */
} ch_emu_family;

typedef struct {
    const char *name;          /* DingusPPC -m */
    ch_emu_family family;
    const char *image_rel;     /* default CST golden, repo-relative (run_cst.py DEFAULT_IMAGES) */
    const char *const *roms;   /* ROM candidates (repo or workspace relative), first existing wins */
    size_t roms_n;
    const char *default_cpu;   /* the harness's cfg.cpu when --cpu is not given */
    int banks;                 /* DingusPPC RAM banks filled greedily above the DIMM map */
    const char *pci_slot;      /* display card option, or NULL (pm9500 has no built-in video) */
    const char *pci_card;
    const char *no_firmware;   /* why CST-01/02 do not apply, or NULL */
} ch_emu_machine;

size_t ch_emu_machine_count(void);
const ch_emu_machine *ch_emu_machine_at(size_t i);
const ch_emu_machine *ch_emu_machine_find(const char *name);

/* A named Power Macintosh model (MODEL_PROFILES): sets machine, CPU and clock. */
typedef struct {
    const char *name;
    const char *machine;
    const char *cpu;
    int mhz;
} ch_emu_model;

const ch_emu_model *ch_emu_model_find(const char *name);

/* The CPU the harness reports for a run: pmg3dt is always 750 and PDM boards always 601, whatever was
 * asked for; the other machines take the request. cpu may be NULL. */
const char *ch_emu_effective_cpu(const ch_emu_machine *m, const char *cpu);

#define CH_EMU_MAX_BANKS 12

/* The DIMM sizes (MB) for a total, bank 1 first. Returns the number of banks (0 for a PDM total of 0),
 * or -1 with *err set. */
int ch_emu_bank_sizes(const ch_emu_machine *m, long ram_mb, int sizes[CH_EMU_MAX_BANKS], const char **err);

typedef struct {
    const char *dingus, *rom, *image; /* not copied: must outlive the argv */
    long ram_mb;
    const char *cpu;       /* OF 1.0.5 machines only; NULL = the machine's default */
    const char *cpu_mhz;   /* --cpu-mhz text, or NULL */
    int setenv;            /* the three Open Firmware settings (never on PDM boards) */
    int pci_card;          /* add the machine's display card, if it has one */
} ch_emu_argv_opts;

#define CH_EMU_ARGV_MAX 64

typedef struct {
    const char *argv[CH_EMU_ARGV_MAX]; /* NULL-terminated */
    size_t argc;
    char store[CH_EMU_MAX_BANKS * 2][32];
} ch_emu_argv;

/* The emulator command line. Returns 0, or -1 with *err set for an unsupported RAM total. out points into
 * itself and into opts' strings: do not copy it. */
int ch_emu_argv_build(const ch_emu_machine *m, const ch_emu_argv_opts *opts, ch_emu_argv *out, const char **err);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_EMUMACHINE_H */
