/*
 * emumachine.c — libcoplandhost: machine table, RAM bank maps and emulator argv; see
 * include/coplandhost/emumachine.h.
 */
#include <coplandhost/emumachine.h>

#include <stdio.h>
#include <string.h>

#define N(a) (sizeof(a) / sizeof((a)[0]))

/* ROM candidate lists mirror the harness's _first_existing() chains. */
static const char *const TNT_ROMS[] = {
    "assets/rom/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM",
    "user_uploaded_files/ttl=63d/user_uploaded/1995-08 - 9630C68B - Power Mac 7200&7500&8500&9500 v2.ROM",
};
static const char *const PM7100_ROMS[] = {
    "assets/rom/1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM",
    "Old_World_Mac_Roms/4MB ROMs/1995-01 - 9B7A3AAD - Power Mac 7100 (newer).ROM",
};
static const char *const PDM_ROMS[] = {
    "assets/rom/1994-03 - 9FEB69B3 - Power Mac 6100 & 7100 & 8100.ROM",
    "Old_World_Mac_Roms/4MB ROMs/1994-03 - 9FEB69B3 - Power Mac 6100 & 7100 & 8100.ROM",
};
static const char *const G3_ROMS[] = {
    "assets/rom/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM",
    "artifacts/copland_emu/roms/1997-11 - 79D68D63 - Power Mac G3 desktop.ROM",
};

#define IMG_7500 "assets/disk-images/copland_b3_piedmont_256mb_pm7500.img"
#define IMG_7100 "assets/disk-images/copland_b3_piedmont_256mb_pm7100.img"
#define IMG_G3 "assets/disk-images/copland_b3_piedmont_256mb_gossamer.img"
#define NO_OF "no Open Firmware in the PDM ROM; the ROM boots the disk directly"

static const ch_emu_machine MACHINES[] = {
    { "pm7500", CH_EMU_OF105, IMG_7500, TNT_ROMS, N(TNT_ROMS), "601", 12, NULL, NULL, NULL },
    { "pm7100", CH_EMU_PDM, IMG_7100, PM7100_ROMS, N(PM7100_ROMS), "601", 0, NULL, NULL, NO_OF },
    { "pmg3dt", CH_EMU_GOSSAMER, IMG_G3, G3_ROMS, N(G3_ROMS), "750", 0, NULL, NULL, NULL },
    { "pm6100", CH_EMU_PDM, IMG_7100, PDM_ROMS, N(PDM_ROMS), "601", 0, NULL, NULL, NO_OF },
    { "pm8100", CH_EMU_PDM, IMG_7100, PDM_ROMS, N(PDM_ROMS), "601", 0, NULL, NULL, NO_OF },
    { "pm7200", CH_EMU_OF105, IMG_7500, TNT_ROMS, N(TNT_ROMS), "601", 4, NULL, NULL, NULL },
    { "pm8500", CH_EMU_OF105, IMG_7500, TNT_ROMS, N(TNT_ROMS), "604", 12, NULL, NULL, NULL },
    { "pm9500", CH_EMU_OF105, IMG_7500, TNT_ROMS, N(TNT_ROMS), "604", 12, "--pci_A1", "AtiMach64Gx", NULL },
};

static const ch_emu_model MODELS[] = {
    { "6100/60", "pm6100", "601", 60 }, { "6100/60 AV", "pm6100", "601", 60 },
    { "6100/66", "pm6100", "601", 66 }, { "6100/66 AV", "pm6100", "601", 66 },
    { "6100/66 DOS", "pm6100", "601", 66 },
    { "Performa 6110CD", "pm6100", "601", 60 }, { "Performa 6112CD", "pm6100", "601", 60 },
    { "Performa 6115CD", "pm6100", "601", 60 }, { "Performa 6117CD", "pm6100", "601", 60 },
    { "Performa 6118CD", "pm6100", "601", 60 },
    { "7100/66", "pm7100", "601", 66 }, { "7100/66 AV", "pm7100", "601", 66 },
    { "7100/80", "pm7100", "601", 80 }, { "7100/80 AV", "pm7100", "601", 80 },
    { "8100/80", "pm8100", "601", 80 }, { "8100/100", "pm8100", "601", 100 },
    { "8100/100 AV", "pm8100", "601", 100 }, { "8100/110", "pm8100", "601", 110 },
    { "7200/75", "pm7200", "601", 75 }, { "7200/90", "pm7200", "601", 90 },
    { "7500/100", "pm7500", "601", 100 },
    { "8500/120", "pm8500", "604", 120 },
    { "9500/120", "pm9500", "604", 120 }, { "9500/132", "pm9500", "604", 132 },
};

size_t ch_emu_machine_count(void)
{
    return N(MACHINES);
}

const ch_emu_machine *ch_emu_machine_at(size_t i)
{
    return i < N(MACHINES) ? &MACHINES[i] : NULL;
}

const ch_emu_machine *ch_emu_machine_find(const char *name)
{
    size_t i;
    for (i = 0; i < N(MACHINES); i++)
        if (strcmp(MACHINES[i].name, name) == 0)
            return &MACHINES[i];
    return NULL;
}

const ch_emu_model *ch_emu_model_find(const char *name)
{
    size_t i;
    for (i = 0; i < N(MODELS); i++)
        if (strcmp(MODELS[i].name, name) == 0)
            return &MODELS[i];
    return NULL;
}

const char *ch_emu_effective_cpu(const ch_emu_machine *m, const char *cpu)
{
    if (m->family != CH_EMU_OF105 || !cpu)
        return m->default_cpu;
    return cpu;
}

/* ------------------------------------------------------------- RAM banks */

/* ram_mb_to_bank_args: pm7500 Hammerhead DIMM banks. */
static int hammerhead_sizes(long ram, int *sizes, const char **err)
{
    static const int map[] = { 16, 32, 64, 128, 256 };
    size_t i;
    for (i = 0; i < N(map); i++) {
        if (map[i] != ram)
            continue;
        if (ram == 256) {
            sizes[0] = 128;
            sizes[1] = 128;
            return 2;
        }
        sizes[0] = map[i];
        return 1;
    }
    *err = "unsupported; supported totals: 16, 32, 64, 128, 256";
    return -1;
}

static int is_dimm_half(long half)
{
    return half == 2 || half == 4 || half == 8 || half == 16 || half == 32 || half == 64 || half == 128;
}

/* pdm_ram_bank_args: PDM boards (8 MB on the board plus SIMMs). */
static int pdm_sizes(long ram, int *sizes, const char **err)
{
    if (ram == 64 || ram == 128 || ram == 256) { /* verified mapping: 2 SIMMs */
        sizes[0] = sizes[1] = (int)(ram / 2);
        return 2;
    }
    if (ram == 2 || ram == 4 || ram == 8 || ram == 16 || ram == 32) {
        sizes[0] = (int)ram;
        return 1;
    }
    if (ram == 0)
        return 0;
    if (ram > 0 && ram % 2 == 0 && is_dimm_half(ram / 2)) {
        sizes[0] = sizes[1] = (int)(ram / 2);
        return 2;
    }
    *err = "unsupported PDM SIMM total (one bank of 2..32 MB or two equal banks of 2..128 MB)";
    return -1;
}

/* tnt_ram_bank_args: banks of up to 128 MB from rambank1, largest first. */
static int greedy_sizes(long ram, int banks, int *sizes, const char **err)
{
    static const int dimm[] = { 128, 64, 32, 16, 8, 4 };
    long left = ram;
    int n = 0;
    if (ram < 0) {
        *err = "total is not a sum of 4/8/16/32/64/128 MB banks";
        return -1;
    }
    while (left > 0) {
        size_t i;
        int sz = 0;
        if (n >= banks) {
            *err = banks == 4 ? "does not fit the machine's 4 DingusPPC banks"
                              : "does not fit the machine's 12 DingusPPC banks";
            return -1;
        }
        for (i = 0; i < N(dimm) && sz == 0; i++)
            if (dimm[i] <= left)
                sz = dimm[i];
        if (sz == 0) { /* 1..3 MB left: no bank fits */
            *err = "total is not a sum of 4/8/16/32/64/128 MB banks";
            return -1;
        }
        sizes[n++] = sz;
        left -= sz;
    }
    return n;
}

int ch_emu_bank_sizes(const ch_emu_machine *m, long ram, int sizes[CH_EMU_MAX_BANKS], const char **err)
{
    if (m->family == CH_EMU_PDM)
        return pdm_sizes(ram, sizes, err);
    if (m->family == CH_EMU_GOSSAMER) {
        /* <= 256 MB as the pm7500 map; 512/768 are N x 256 MB from slot 1 */
        if (ram <= 256)
            return hammerhead_sizes(ram, sizes, err);
        if (ram == 512 || ram == 768) {
            int b, n = (int)(ram / 256);
            for (b = 0; b < n; b++)
                sizes[b] = 256;
            return n;
        }
        *err = "unsupported; supported: 16..256 as the pm7500 map, 512, 768";
        return -1;
    }
    /* only the pm7500 takes the DIMM map up to 256 MB; its TNT relatives always fill greedily */
    if (strcmp(m->name, "pm7500") == 0 && ram <= 256)
        return hammerhead_sizes(ram, sizes, err);
    return greedy_sizes(ram, m->banks, sizes, err);
}

/* ------------------------------------------------------------- argv */

static void add(ch_emu_argv *a, const char *s)
{
    if (a->argc + 1 < CH_EMU_ARGV_MAX)
        a->argv[a->argc++] = s;
    a->argv[a->argc] = NULL;
}

int ch_emu_argv_build(const ch_emu_machine *m, const ch_emu_argv_opts *o, ch_emu_argv *out, const char **err)
{
    int sizes[CH_EMU_MAX_BANKS];
    int b, n;
    out->argc = 0;
    out->argv[0] = NULL;
    n = ch_emu_bank_sizes(m, o->ram_mb, sizes, err);
    if (n < 0)
        return -1;
    add(out, o->dingus);
    /* the harness inserts these two after the program name: the card first, then the clock */
    if (o->pci_card && m->pci_slot) {
        add(out, m->pci_slot);
        add(out, m->pci_card);
    }
    if (o->cpu_mhz) {
        add(out, "--cpu-mhz");
        add(out, o->cpu_mhz);
    }
    add(out, "-m");
    add(out, m->name);
    if (m->family == CH_EMU_OF105) {
        add(out, "--cpu");
        add(out, o->cpu ? o->cpu : m->default_cpu);
    }
    add(out, "-b");
    add(out, o->rom);
    add(out, "-w");
    add(out, ".");
    add(out, m->family == CH_EMU_GOSSAMER ? "--hdd_img2" : "--hdd_img");
    add(out, o->image);
    add(out, "--serial_backend");
    add(out, "socket"); /* ESCC channel A: the TLLNub */
    for (b = 0; b < n; b++) {
        snprintf(out->store[2 * b], sizeof out->store[0], "--rambank%d_size", b + 1);
        snprintf(out->store[2 * b + 1], sizeof out->store[0], "%d", sizes[b]);
        add(out, out->store[2 * b]);
        add(out, out->store[2 * b + 1]);
    }
    add(out, "--mon_id");
    add(out, "HiRes12-14in");
    add(out, "--swap-command-option");
    if (m->family != CH_EMU_PDM && o->setenv) {
        add(out, "--setenv");
        add(out, "auto-boot?=false");
        add(out, "--setenv");
        add(out, "input-device=ttya");
        add(out, "--setenv");
        add(out, "output-device=ttya");
    }
    add(out, "-r");
    return 0;
}
