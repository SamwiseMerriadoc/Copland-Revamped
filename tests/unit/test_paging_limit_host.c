/*
 * Host test of source/copland/system/paging_limit.h and the limit rules of memory_panel_logic.h against a
 * made-up disk (fake_files.h).
 */
#include "fake_files.h"
#include "../../source/copland/system/paging_limit.h"

static void test_steps(void)
{
    char words[16];
    CHECK(mm_limit_step(0, 1) == 128 && mm_limit_step(128, -1) == 0 && mm_limit_step(0, -1) == 0);
    CHECK(mm_limit_step(3072, 1) == 4095 && mm_limit_step(4095, 1) == 4095);
    CHECK(mm_limit_step(200, 1) == 256 && mm_limit_step(200, -1) == 192); /* a value set some other way */
    CHECK(mm_limit_in_effect(0) == 0 && mm_limit_in_effect(1) == 128 && mm_limit_in_effect(127) == 128);
    CHECK(mm_limit_in_effect(128) == 128 && mm_limit_in_effect(5000) == 4095);
    CHECK(mm_limit_in_effect(0xFFFF) == 4095 && mm_limit_in_effect(0xFFFFFFFFu) == 4095);
    mm_limit_text(words, 0);
    CHECK(!strcmp(words, "No Limit"));
    mm_limit_text(words, 4095);
    CHECK(!strcmp(words, "4095 MB"));
}

static void test_the_file(void)
{
    int32_t vm;
    PsInfo info;
    fake_disk();
    CHECK(pl_state(1) == kPsUnavailable); /* no "VM Files" */
    vm = add_item(gSystem, "VM Files", 1)->id;
    CHECK(pl_state(0) == kPsUnavailable && pl_state(1) == 0);
    pl_set(512);
    Item *file = item_in(vm, "Paging Limit");
    CHECK(file != 0 && pl_state(1) == 512 && gFlushes > 0);
    memcpy(&info, file->info, sizeof info);
    CHECK(info.type == FOURCC('p', 'l', 'i', 'm') && info.creator == FOURCC('k', 'r', 'n', 'l') &&
          (info.flags & kPsInvisible) && info.v == 0 && info.h == 512);
    pl_set(4095);
    CHECK(pl_state(1) == 4095);
    info.h = 5; /* below the floor: what is in effect is shown */
    memcpy(file->info, &info, sizeof info);
    CHECK(pl_state(1) == 128);
    info.h = -1;
    memcpy(file->info, &info, sizeof info);
    CHECK(pl_state(1) == 4095);
    info.type = FOURCC('T', 'E', 'X', 'T'); /* not the setting */
    memcpy(file->info, &info, sizeof info);
    CHECK(pl_state(1) == 0);
    pl_set(0);
    CHECK(!item_in(vm, "Paging Limit") && pl_state(1) == 0);
    pl_set(0);
    CHECK(pl_state(1) == 0);
    gFailSetInfo = 1; /* a write that fails leaves the true state */
    pl_set(256);
    CHECK(pl_state(1) == 0);
}

static void test_hits(void)
{
    CHECK(mm_hit(kMmArrowLeft, kMmLimitMid - 1, 0) == kMmLimitUp);
    CHECK(mm_hit(kMmArrowLeft + 15, kMmLimitMid, 512) == kMmLimitDown);
    CHECK(mm_hit(kMmArrowLeft, kMmLimitMid, kPsUnavailable) == -1);
    CHECK(mm_hit(kMmArrowLeft + 16, kMmLimitMid, 0) == -1 && mm_hit(kMmArrowLeft, kMmLimitMid + 11, 0) == -1);
}

int main(void)
{
    test_steps();
    test_the_file();
    test_hits();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
