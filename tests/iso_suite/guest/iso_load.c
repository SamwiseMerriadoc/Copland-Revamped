/*
 * iso_load.c — ISO-6: ISO-1 and ISO-2 again while the system is busy. Load = four preemptive tasks in
 * IncrementAtomic loops (CST-04's worker, cst_tasks.c), respawned as they end, plus CST-13 itself
 * (file system) run from the main task between probe batches: preemptive tasks may not use the File
 * Manager, so the file system part is interleaved with the sweep, not simultaneous.
 */
#include "iso.h"

enum { LOAD_TASKS = ISO_LOAD_TASKS, LOAD_ITER = 200000 };
extern int32_t g_shared_counter;
static cst_task_ctx s_ctx[LOAD_TASKS];
static EventGroupID s_group;
static uint32_t s_live, s_spawned, s_spawn_err, s_fs_runs, s_fs_fail, s_fs_at;

static void spawn(int i) {
    KernelNotification onExit = { s_group, 1u << i, 0, 0, 0, 0 };
    TaskID t = kNoID;
    s_ctx[i].role = ROLE_ATOMIC;
    s_ctx[i].index = i;
    s_ctx[i].iterations = LOAD_ITER;
    if (cst_spawn(CST_OSTYPE('I', 'S', 'O', 'w'), &s_ctx[i], 0, &onExit, &t) == noErr) {
        s_live |= 1u << i;
        s_spawned++;
    } else s_spawn_err++;
}

static void files(void) {
    s_fs_runs++;
    if (cst13_file_system() != CST_PASS) s_fs_fail++;
    s_fs_at = TickCount();
}

/* called from the sweeps with no exception handler armed */
void iso_load_tick(void) {
    if (!g_load_on) return;
    EventMask now = 0;
    (void)ReadEvents(s_group, &now);
    now &= s_live;
    if (now) {
        (void)ClearEvents(s_group, now);
        for (int i = 0; i < LOAD_TASKS; i++)
            if (now >> i & 1u) { s_live &= ~(1u << i); spawn(i); }
    }
    if (TickCount() - s_fs_at >= 45u * 60u) files();
}

cst_result iso6(void) {
    iso_line(ISO_FMT_BEGIN, "ISO-6");
    if (CreateEventGroup(&s_group) != noErr) {
        iso_result("ISO-6", ISO_SKIP, "CreateEventGroup failed");
        return CST_SKIP;
    }
    g_shared_counter = 0;
    s_live = s_spawned = s_spawn_err = s_fs_runs = s_fs_fail = 0;
    for (int i = 0; i < LOAD_TASKS; i++) spawn(i);
    g_load_on = 1;
    files();
    iso_verdict v1 = iso_sweep("ISO-6", g_opt.budget6 / 3u * 2u, 0);
    iso_verdict v2 = iso_canary("ISO-6", g_opt.budget6 / 3u);
    files();
    g_load_on = 0;
    OSStatus err = s_live ? WaitForEvents(s_group, 60000, s_live, kEventFlagAllClear, 0) : noErr;
    (void)DeleteEventGroup(s_group);
    iso_line("ISO|NOTE|" ISO_NOTE_LOAD, s_spawned, s_spawn_err, err, (uint32_t)g_shared_counter, s_fs_runs, s_fs_fail);
    iso_line("ISO|NOTE|" ISO_NOTE_SWEEPS, iso_verdict_name(v1), iso_verdict_name(v2),
             g_rest1_run ? iso_verdict_name(g_rest1) : "not-run", g_rest2_run ? iso_verdict_name(g_rest2) : "not-run");
    uint32_t why = iso_load_causes(v1, v2, g_rest1_run, g_rest1, g_rest2_run, g_rest2,
                                   iso_load_ran(s_spawned, err, s_fs_runs), s_spawn_err);
    for (uint32_t i = 0; i < ISO_WHY_COUNT; i++)
        if (why >> i & 1u) iso_line("ISO|NOTE|ISO-6 not comparable, %s", iso_why_text[i]);
    if (s_fs_fail) iso_line("ISO|FIND|ISO-6|FAIL|00000000|00000000|" ISO_FSFAIL_TEXT, s_fs_fail, s_fs_runs);
    iso_verdict v = iso_load_verdict(v1, v2, g_rest1, g_rest2, why, s_fs_fail);
    const char *text = v == ISO_PASS ? "same results as at rest, with tasks and file system running" :
                       v == ISO_FAIL ? "see FIND lines" : why ? "several causes, see the NOTE lines" :
                       "results differ from those at rest";
    for (uint32_t i = 0; v == ISO_SKIP && i < ISO_WHY_COUNT; i++)
        if (why == 1u << i) text = iso_why_text[i];
    iso_result("ISO-6", v, text);
    return iso_to_cst(v);
}
