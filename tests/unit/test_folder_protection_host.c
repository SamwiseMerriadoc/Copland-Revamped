/*
 * Host test of source/copland/system/folder_protection.h against a made-up disk (fake_files.h), with a file
 * system that has the rule of "(Protected)" and one that has not.
 */
#include "fake_files.h"
#include "../../source/copland/system/folder_protection.h"

static void test_without_the_rule(void)
{
    fake_disk();
    add_item(kRoot, "Mac OS 8 Applications", 1);
    CHECK(!fp_rule_is_there());
    CHECK(items_in(gTemp) == 0); /* the try leaves nothing */
    for (int i = 0; i < kFpFolders; i++)
        CHECK(fp_state(i, 0) == kPsUnavailable);
}

/* What the refused delete may answer: -61 on the machine, -54 as the File Manager's permErr; another error
 * is not the rule. */
static void test_the_refusal(void)
{
    static const struct { OSErr err; int there; } cases[] = {{-61, 1}, {-54, 1}, {-47, 0}, {-36, 0}, {-43, 0}};
    for (int i = 0; i < 5; i++) {
        fake_disk();
        gProtects = 1;
        gRefusal = cases[i].err;
        CHECK(fp_rule_is_there() == cases[i].there);
    }
}

static void test_the_boxes(void)
{
    int32_t apps;
    fake_disk();
    gProtects = 1;
    apps = add_item(kRoot, "Mac OS 8 Applications", 1)->id;
    CHECK(fp_rule_is_there() && fp_rule_is_there() && items_in(gTemp) == 0);
    CHECK(fp_state(kFpSystem, 1) == 0 && fp_state(kFpApplications, 1) == 0); /* off until turned on */
    fp_set(kFpSystem, 1);
    CHECK(fp_state(kFpSystem, 1) == 1 && fp_state(kFpApplications, 1) == 0);
    Item *marker = item_in(gSystem, "(Protected)");
    PsInfo info;
    CHECK(marker != 0);
    memcpy(&info, marker->info, sizeof info);
    CHECK(info.type == FOURCC('p', 'r', 'o', 't') && info.creator == FOURCC('k', 'r', 'n', 'l') &&
          (info.flags & kPsInvisible));
    fp_set(kFpApplications, 1);
    CHECK(fp_state(kFpApplications, 1) == 1 && item_in(apps, "(Protected)") != 0);
    fp_set(kFpSystem, 0);
    fp_set(kFpApplications, 0);
    fp_set(kFpApplications, 0); /* off again is no error */
    CHECK(fp_state(kFpSystem, 1) == 0 && fp_state(kFpApplications, 1) == 0 && !item_in(apps, "(Protected)"));
    CHECK(gFlushes > 0);
}

static void test_what_can_go_wrong(void)
{
    fake_disk();
    gProtects = 1;
    CHECK(fp_state(kFpApplications, 1) == kPsUnavailable); /* no such folder on this disk */
    gFailSetInfo = 1;
    fp_set(kFpSystem, 1);
    CHECK(fp_state(kFpSystem, 1) == 0 && !item_in(gSystem, "(Protected)"));
    CHECK(!fp_rule_is_there() && items_in(gTemp) == 0);
    gFailSetInfo = 0;
    add_item(gSystem, "(Protected)", 0); /* a file of the name with another type is not the marker */
    CHECK(fp_state(kFpSystem, 1) == 0);
    fake_disk();
    gProtects = 1;
    gTemp = 0;
    CHECK(!fp_rule_is_there());
}

int main(void)
{
    test_without_the_rule();
    test_the_refusal();
    test_the_boxes();
    test_what_can_go_wrong();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
