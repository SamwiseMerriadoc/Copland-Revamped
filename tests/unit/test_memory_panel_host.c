/*
 * Host test of what "Memory" decides and draws (source/copland/system/memory_panel_logic.h):
 * the megabytes, which files count as paging files, what answers, the disclaimers
 * and the window.
 *
 * Not run by ctest:
 *   test_memory_panel_host --mvg FONT_TTF OUT.mvg  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/memory_panel_logic.h"

#define TYPE(a, b, c, d) (((uint32_t)(a) << 24) | ((uint32_t)(b) << 16) | ((uint32_t)(c) << 8) | (uint32_t)(d))
#define MB ((uint64_t)1048576)

static const MmSizes kShown = {128 * 1048576, 56 * 1048576, 1, 1};

static int shows(uint64_t bytes, int known, const char *want)
{
    char out[16];
    mm_format(out, bytes, known);
    return strcmp(out, want) == 0;
}

static void test_format(void)
{
    CHECK(shows(0, 1, "<1 MB") && shows(1, 1, "<1 MB") && shows(MB - 1, 1, "<1 MB"));
    CHECK(shows(MB, 1, "1 MB") && shows(2 * MB - 1, 1, "1 MB"));
    CHECK(shows(128 * MB, 1, "128 MB") && shows(0x08000000u, 1, "128 MB"));
    CHECK(shows(1024 * MB, 1, "1024 MB") && shows(1536 * MB, 1, "1536 MB"));
    CHECK(shows(0x80000000u, 1, "2048 MB") && shows(8192 * MB, 1, "8192 MB"));
    CHECK(shows(59252736u, 1, "56 MB")); /* the paging files of a golden image */
    CHECK(shows(0, 0, "\xD1") && shows(128 * MB, 0, "\xD1"));
}

static void test_paging(void)
{
    MmSizes s = {0, 0, 0, 0};
    uint32_t swap = TYPE('s', 'w', 'a', 'p'), krnl = TYPE('k', 'r', 'n', 'l');
    CHECK(!mm_add_paging(&s, 1, swap, krnl, 100)); /* a folder */
    CHECK(!mm_add_paging(&s, 0, TYPE('T', 'E', 'X', 'T'), krnl, 100));
    CHECK(!mm_add_paging(&s, 0, swap, TYPE('t', 't', 'x', 't'), 100));
    CHECK(s.paging == 0 && !s.paging_known);
    CHECK(mm_add_paging(&s, 0, swap, krnl, 0) && s.paging == 0 && s.paging_known);
    CHECK(mm_add_paging(&s, 0, swap, krnl, 0x80000000u) && mm_add_paging(&s, 0, swap, krnl, 0x80000000u));
    CHECK(s.paging == 0x100000000ull && shows(s.paging, s.paging_known, "4096 MB"));
}

static void test_text_and_window(void)
{
    static const char *const lines[kMmBandLines] = {MM_DISCLAIMER_LINE1, MM_DISCLAIMER_LINE2, MM_DISCLAIMER_LINE3,
                                                    MM_DISCLAIMER_LINE4};
    static const MmSizes unknown = {0, 0, 0, 0};
    check_disclaimer(lines, kMmBandLines,
                     "The greyed parts of this control panel are nonfunctional placeholder prototypes: "
                     "Paging-File Limit, Disk Cache, RAM Disk. The system services they need are not built yet.");
    static const char *const limiting[3] = {MM_DISCLAIMER_LINE1, MM_LIMITING_LINE2, MM_LIMITING_LINE3};
    check_disclaimer(limiting, 3,
                     "The greyed parts of this control panel are nonfunctional placeholder prototypes: Disk Cache, "
                     "RAM Disk. The system services they need are not built yet.");
    reset_drawn(kMmHeight);
    mm_draw_window(&kShown, 512);
    CHECK(gOutside == 0 && strstr(gWords, "Paging-File Limit\n512 MB\n") != NULL);
    CHECK(strstr(gWords, "Paging-File Limit, ") == NULL);
    /* the label of a working limit is the window's text, and the note stands under it, inside the group */
    CHECK(strstr(gFaceWords, "Paging-File Limit\n") != NULL);
    CHECK(strcmp(MM_RESTART_NOTE, "A new paging-file limit is used after a restart.") == 0);
    CHECK(strstr(gFaceWords, MM_RESTART_NOTE "\n") != NULL);
    CHECK(kMmNoteBase - 9 >= kMmLimitMid + kSpArrowHigh && kMmNoteBase + 3 <= 172);
    CHECK(22 + (int)strlen(MM_RESTART_NOTE) * 6 < kSpGroupRight);
    reset_drawn(kMmHeight);
    mm_draw_window(&kShown, 0);
    CHECK(strstr(gWords, "Paging-File Limit\nNo Limit\n") != NULL);
    reset_drawn(kMmHeight);
    mm_draw_window(&kShown, -1);
    CHECK(strstr(gWords, "Paging-File Limit\n") != NULL && strstr(gFaceWords, "Paging-File Limit\n") == NULL);
    CHECK(strstr(gWords, MM_RESTART_NOTE) == NULL); /* greyed: no note */
    CHECK(gOutside == 0 && gDots == 1); /* the greyed "Off" */
    CHECK(gDotLeft == kMmRamDisk[1].left);
    CHECK(strcmp(gWords, "Memory\nBuilt-in Memory\nPaging File\nSize\n128 MB\n56 MB\nPaging-File Limit\n"
                         "Disk Cache\nCache Size\n\xD1\nRAM Disk\nOn\nOff\n" MM_DISCLAIMER_LINE1
                         "\n" MM_DISCLAIMER_LINE2 "\n" MM_DISCLAIMER_LINE3 "\n" MM_DISCLAIMER_LINE4 "\n") == 0);
    CHECK(strstr(gFaceWords, "Memory\nSize\n128 MB\n56 MB\n") == gFaceWords && gGreyBoxes == 0);
    CHECK(strstr(gWords, "Virtual") == NULL);
    reset_drawn(kMmHeight);
    mm_draw_window(&unknown, -1);
    CHECK(gOutside == 0 && strstr(gWords, "Size\n\xD1\n\xD1\n") != NULL);
    CHECK(kMmHeight < 480 && 298 < kMmHeight - sp_band_height(kMmBandLines));
    CHECK(strcmp(&MM_PAGING_FOLDER[1], "VM Files") == 0 && MM_PAGING_FOLDER[0] == 8);
}

static void test_hits(void)
{
    int answered = 0; /* the sizes, the greyed slider, arrows and radio buttons, and all else */
    for (int v = 0; v < kMmHeight; v++)
        for (int h = 0; h < kSpWidth; h++)
            answered += mm_hit(h, v, -1) >= 0;
    CHECK(answered == 0);
}

int main(int argc, char **argv)
{
    if (argc == 4 && strcmp(argv[1], "--mvg") == 0) {
        if (!preview_open(argv[2], argv[3], kMmHeight))
            return 1;
        mm_draw_window(&kShown, 512);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_format();
    test_paging();
    test_text_and_window();
    test_hits();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
