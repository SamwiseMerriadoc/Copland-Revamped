/*
 * test_emumachine.c — CTest for libcoplandhost's machine table, RAM bank maps and DingusPPC argv (shared
 * by copland_play and cstd). The expected command lines were produced on 2026-12-23 by
 * tests/b2s_stress_env/copland_stress_env.py itself (CoplandStressSession.start_and_boot_desktop with
 * subprocess.Popen replaced by a recorder), with the paths written as DINGUS, ROM and IMG.
 */
#include <coplandhost/emumachine.h>

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK(cond)                                                             \
    do {                                                                        \
        if (!(cond)) {                                                          \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);     \
            failures++;                                                         \
        }                                                                       \
    } while (0)

/* want NULL: the total is refused */
static void argv_is(const char *machine, long ram, const char *cpu, const char *mhz, const char *want)
{
    const ch_emu_machine *m = ch_emu_machine_find(machine);
    ch_emu_argv_opts o;
    ch_emu_argv a;
    const char *err = NULL;
    char got[2048];
    size_t i, off = 0;
    int rc;
    if (!m) {
        CHECK(m != NULL);
        return;
    }
    memset(&o, 0, sizeof o);
    o.dingus = "DINGUS";
    o.rom = "ROM";
    o.image = "IMG";
    o.ram_mb = ram;
    o.cpu = ch_emu_effective_cpu(m, cpu);
    o.cpu_mhz = mhz;
    o.setenv = 1;
    o.pci_card = 1;
    rc = ch_emu_argv_build(m, &o, &a, &err);
    got[0] = 0;
    for (i = 0; rc == 0 && i < a.argc; i++)
        off += (size_t)snprintf(got + off, sizeof got - off, "%s%s", i ? " " : "", a.argv[i]);
    if (want ? (rc != 0 || strcmp(got, want) != 0) : (rc != -1 || !err)) {
        fprintf(stderr, "FAIL %s %ld MB: got %s\n", machine, ram, rc ? "an error" : got);
        failures++;
    }
    CHECK(rc != 0 || a.argv[a.argc] == NULL);
}

#define ENV " --setenv auto-boot?=false --setenv input-device=ttya --setenv output-device=ttya"
#define TAIL " --mon_id HiRes12-14in --swap-command-option"
#define OF(m, cpu, banks) "DINGUS -m " m " --cpu " cpu " -b ROM -w . --hdd_img IMG --serial_backend socket" banks TAIL ENV " -r"
#define G3(banks) "DINGUS -m pmg3dt -b ROM -w . --hdd_img2 IMG --serial_backend socket" banks TAIL ENV " -r"
#define PDM(m, banks) "DINGUS -m " m " -b ROM -w . --hdd_img IMG --serial_backend socket" banks TAIL " -r"
#define B1(a) " --rambank1_size " a
#define B2(a, b) B1(a) " --rambank2_size " b

int main(void)
{
    const ch_emu_model *mod;
    int sizes[CH_EMU_MAX_BANKS];
    const char *err;
    size_t i;

    argv_is("pm7500", 16, NULL, NULL, OF("pm7500", "601", B1("16")));
    argv_is("pm7500", 128, NULL, NULL, OF("pm7500", "601", B1("128")));
    argv_is("pm7500", 256, NULL, NULL, OF("pm7500", "601", B2("128", "128")));
    argv_is("pm7500", 512, NULL, NULL,
            OF("pm7500", "601", B2("128", "128") " --rambank3_size 128 --rambank4_size 128"));
    argv_is("pm7500", 0, NULL, NULL, NULL);
    argv_is("pm7500", 96, NULL, NULL, NULL);
    argv_is("pm7500", 2048, NULL, NULL, NULL);
    argv_is("pm7100", 0, NULL, NULL, PDM("pm7100", ""));
    argv_is("pm7100", 2, NULL, NULL, PDM("pm7100", B1("2")));
    argv_is("pm7100", 64, NULL, NULL, PDM("pm7100", B2("32", "32")));
    argv_is("pm7100", 128, NULL, NULL, PDM("pm7100", B2("64", "64")));
    argv_is("pm7100", 256, NULL, NULL, PDM("pm7100", B2("128", "128")));
    argv_is("pm7100", 6, NULL, NULL, NULL);
    argv_is("pm7100", 24, NULL, NULL, NULL);
    argv_is("pmg3dt", 128, "604", NULL, G3(B1("128")));
    argv_is("pmg3dt", 256, NULL, NULL, G3(B2("128", "128")));
    argv_is("pmg3dt", 768, NULL, NULL, G3(B2("256", "256") " --rambank3_size 256"));
    argv_is("pmg3dt", 1024, NULL, NULL, NULL);
    argv_is("pm6100", 128, NULL, "80",
            "DINGUS --cpu-mhz 80 -m pm6100 -b ROM -w . --hdd_img IMG --serial_backend socket" B2("64", "64") TAIL " -r");
    argv_is("pm8100", 256, NULL, NULL, PDM("pm8100", B2("128", "128")));
    argv_is("pm7200", 256, NULL, NULL, OF("pm7200", "601", B2("128", "128")));
    argv_is("pm7200", 768, NULL, NULL, NULL);
    argv_is("pm8500", 192, NULL, NULL, OF("pm8500", "604", B2("128", "64")));
    argv_is("pm8500", 1540, NULL, NULL, NULL);
    argv_is("pm9500", 128, "604e", "66.6667",
            "DINGUS --pci_A1 AtiMach64Gx --cpu-mhz 66.6667 -m pm9500 --cpu 604e -b ROM -w . --hdd_img IMG "
            "--serial_backend socket" B1("128") TAIL ENV " -r");

    CHECK(ch_emu_machine_count() == 8);
    CHECK(ch_emu_machine_find("pm7600") == NULL);
    CHECK(ch_emu_bank_sizes(ch_emu_machine_find("pm7500"), -4, sizes, &err) == -1);
    for (i = 0; i < ch_emu_machine_count(); i++) {
        const ch_emu_machine *m = ch_emu_machine_at(i);
        CHECK(m->roms_n == 2 && m->image_rel && m->default_cpu);
    }
    mod = ch_emu_model_find("9500/132");
    CHECK(mod && strcmp(mod->machine, "pm9500") == 0 && strcmp(mod->cpu, "604") == 0 && mod->mhz == 132);
    CHECK(ch_emu_model_find("9600/200") == NULL);

    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures != 0;
}
