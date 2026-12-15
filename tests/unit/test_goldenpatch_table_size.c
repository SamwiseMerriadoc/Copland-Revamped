/*
 * test_goldenpatch_table_size.c — per-site patch-table size guard (ADR-0009 Phase 3).
 *
 * Claude ruling 2026-12-14 (moved-file CTest gap list): "fail the build if any site's old or new
 * bytes exceed ~4 KB; report the largest site under tools/host/goldenpatch/."
 *
 * Walks the two generated patch tables — ch_golden_b2s_ops[] (unique-byte before/after specs) and
 * ch_golden_prepatches[] (winref expected/replacement specs) — and checks every site's old and new
 * byte counts against the 4 KiB ceiling. The generated arrays are fixed at the table's widest spec
 * (CH_GOLDEN_B2S_MAX_PATCH / CH_GOLDEN_PREPATCH_MAX), but the per-site len / expected_len /
 * replacement_len fields are what actually govern how many bytes are meaningful, so that is what
 * is checked. Structural b2s ops (MEM_ALLOC_GLOBALS / MEM_ALLOCATORS) carry no byte patterns
 * (patches == NULL) and contribute no sites. Prints every site, then the largest site found, then
 * PASS/FAIL; a non-zero exit fails `make check`.
 *
 * The stage-4b+ installs in stage4b.c embed their old/new byte constants inline (function/file
 * static, not an exported table); a source scan on 2026-12-14 found those all <= 65 bytes (the
 * 65-byte one is the PSMotherboard SHA string, not a patch payload), so they are far under the
 * ceiling and are not part of this table walk.
 */
#include "../../tools/host/goldenpatch/golden_b2s.h"
#include "../../tools/host/goldenpatch/golden_prepatches.h"

#include <stdio.h>

#define SITE_LIMIT 4096 /* ~4 KiB ceiling on any one site's old or new bytes */

static int failures;

/* Largest site seen so far, by max(old, new). */
static size_t largest_old;
static size_t largest_new;
static char largest_desc[256] = "(none)";

static void note_site(const char *desc, size_t old_len, size_t new_len)
{
    size_t biggest = old_len > new_len ? old_len : new_len;
    size_t prev = largest_old > largest_new ? largest_old : largest_new;

    printf("site %-56s old=%4u new=%4u\n", desc, (unsigned)old_len, (unsigned)new_len);

    if (biggest > SITE_LIMIT) {
        fprintf(stderr, "FAIL: site '%s' exceeds %d bytes (old=%u new=%u)\n",
                desc, SITE_LIMIT, (unsigned)old_len, (unsigned)new_len);
        failures++;
    }
    if (biggest > prev) {
        largest_old = old_len;
        largest_new = new_len;
        snprintf(largest_desc, sizeof largest_desc, "%s", desc);
    }
}

int main(void)
{
    size_t i, j;
    size_t n_sites = 0;

    /* B2-S baseline table: each unique-byte patch is one site (before == after, len bytes). */
    for (i = 0; i < ch_golden_b2s_ops_n; i++) {
        const ch_golden_b2s_op *op = &ch_golden_b2s_ops[i];
        if (op->patches == NULL) {
            continue; /* structural op, no byte patterns */
        }
        for (j = 0; j < op->n_patches; j++) {
            const ch_golden_b2s_patch *p = &op->patches[j];
            char desc[256];
            snprintf(desc, sizeof desc, "b2s %s / %s",
                     op->op_name ? op->op_name : "(no op)", p->id ? p->id : "(no id)");
            note_site(desc, p->len, p->len);
            n_sites++;
        }
    }

    /* Winref prepatch table: each entry is one site (expected = old, replacement = new). */
    for (i = 0; i < ch_golden_prepatches_n; i++) {
        const ch_golden_prepatch *pp = &ch_golden_prepatches[i];
        char desc[256];
        snprintf(desc, sizeof desc, "prepatch %s", pp->name ? pp->name : "(no name)");
        note_site(desc, pp->expected_len, pp->replacement_len);
        n_sites++;
    }

    {
        size_t lb = largest_old > largest_new ? largest_old : largest_new;
        printf("checked %u site(s); limit %d bytes/site\n", (unsigned)n_sites, SITE_LIMIT);
        printf("largest site: '%s' (old=%u new=%u, max=%u bytes)\n",
               largest_desc, (unsigned)largest_old, (unsigned)largest_new, (unsigned)lb);
    }

    if (failures == 0) {
        printf("test_goldenpatch_table_size: PASS\n");
    } else {
        printf("test_goldenpatch_table_size: %d failure(s)\n", failures);
    }
    return failures == 0 ? 0 : 1;
}