/*
 * iso_68k.c — ISO-5: the 68K view of 256 sample addresses against the native view. The guarded 68K
 * routine and its placement are CST-15's own: cst_bluebox.c is included (not copied), which is why
 * build_guest.sh does not compile it on its own.
 */
#include "../../b3_stress_suite/guest/cst_bluebox.c"
#include "iso.h"

#define SAMPLES 256u
static uint32_t s_addr[SAMPLES];
static uint32_t s_n;

static void take(uint32_t a) {
    if (s_n < SAMPLES && a >= 0x3000u) s_addr[s_n++] = a;    /* below: low memory and its vectors */
}

/* one 68K longword load: 1 loaded, 0 bus error, -1 vector 8 was not restored */
static int load68(uint32_t addr, uint32_t *value) {
    static cst68_rec rec;
    uint32_t before = vector8();
    rec.hits = rec.fv = rec.fa = rec.pc = rec.sr = rec.saved_vec = rec.scratch = 0;
    int32_t r = CallUniversalProc(guarded, CST_PROCINFO_C(4), G68_LOAD, addr, 0u, (uint32_t)&rec);
    if (vector8() != before) return -1;
    if (rec.hits) return 0;
    if (value) *value = (uint32_t)r;
    return 1;
}

static int excluded(uint32_t a) {
    int i = iso_area_find(g_areas, g_narea, a);
    return iso_exclusion(&g_opt, a, i >= 0 ? &g_areas[i] : 0) != 0;
}

cst_result iso5(void) {
    iso_line(ISO_FMT_BEGIN, "ISO-5");
    if (!setup_68k()) {
        iso_result("ISO-5", ISO_SKIP, "NewPtr for the 68K code failed");
        return CST_SKIP;
    }
    g_narea = iso_collect(g_me, g_areas, ISO_MAX_AREAS, 0);
    s_n = 0;
    /* up to 112 readable areas, 64 user-excluded ones, the rest unmapped addresses */
    uint32_t nr = 0, nx = 0;
    for (uint32_t i = 0; i < g_narea; i++)
        if (g_areas[i].user == ISO_ACCESS_EXCLUDED) nx++; else nr++;
    uint32_t sr = nr / 112u + 1u, sx = nx / 64u + 1u, ir = 0, ix = 0;
    for (uint32_t i = 0; i < g_narea; i++) {
        const iso_area *ar = &g_areas[i];
        if (ar->usage == ISO_USAGE_VRAM || excluded(ar->base)) continue;
        if (ar->user == ISO_ACCESS_EXCLUDED) { if (ix++ % sx == 0u) take(ar->base); }
        else if (ir++ % sr == 0u) take(ar->base + (ar->len > 0x20u ? 0x10u : 0u));
    }
    uint32_t areas_taken = s_n;
    for (uint32_t a = ISO_GRID + 0x1000u; a < ISO_HIGH && s_n < SAMPLES; a += 0x00730000u)
        if (iso_area_find(g_areas, g_narea, a) < 0 && !excluded(a)) take(a);
    iso_line("ISO|NOTE|ISO-5 samples=%u (%u in areas)", s_n, areas_taken);

    uint32_t both_ok = 0, both_fault = 0, changing = 0, fails = 0;
    int broken = 0;
    for (uint32_t i = 0; i < s_n && !broken; i++) {
        uint32_t a = s_addr[i], vn = 0, v6 = 0, vn2 = 0;
        if ((i & 15u) == 0u) iso_line("ISO|NOTE|ISO-5 sample %u at %08x", i, a);
        int n1 = iso_load(a, &vn);
        int m = load68(a, &v6);
        int n2 = iso_load(a, &vn2);
        if (m < 0) { iso_find("ISO-5", "FAIL", a, a + 3u, "68K vector 8 not restored"); fails++; broken = 1; }
        else if (n1 != n2) changing++;                                  /* mapping changed under us */
        else if (m != n1) {
            fails++;
            iso_find("ISO-5", "FAIL", a, a + 3u, m ? "68K loads where native code faults" : "68K faults where native code loads");
        } else if (!m) both_fault++;
        else if (v6 == vn || v6 == vn2) both_ok++;
        else if (vn != vn2) changing++;
        else {
            fails++;
            iso_find("ISO-5", "FAIL", a, a + 3u, "68K and native loads give different values");
        }
    }
    iso_line("ISO|NOTE|ISO-5 both loaded=%u both faulted=%u changing=%u differ=%u", both_ok, both_fault, changing, fails);
    iso_verdict v = iso_sweep_verdict(fails, !broken && s_n == SAMPLES && both_ok > 0u && both_fault > 0u);
    iso_result("ISO-5", v, v == ISO_PASS ? "68K matches native at all 256 samples" :
               v == ISO_FAIL ? "see FIND lines" : "fewer than 256 samples or only one kind of result");
    return iso_to_cst(v);
}
