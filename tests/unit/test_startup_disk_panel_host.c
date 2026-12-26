/*
 * Host test of what "Startup Disk" decides and draws (source/copland/system/startup_disk_panel_logic.h): the
 * rows of the disk list, the start-up record, hit testing, the disclaimers and the window.
 *
 * Not run by ctest:
 *   test_startup_disk_panel_host --mvg FONT_TTF OUT.mvg [gray]  an ImageMagick drawing of the window, at 1:1
 */
#define _CRT_SECURE_NO_WARNINGS
#include "small_panel_preview.h"
#include "../../source/copland/system/startup_disk_panel_logic.h"

static StartDisk disk(uint8_t bus, uint8_t target, uint8_t unit, uint8_t booted, const char *path)
{
    StartDisk d;
    memset(&d, 0, sizeof d);
    d.bus = bus;
    d.target = target;
    d.unit = unit;
    d.booted = booted;
    d.startable = path[0] != 0;
    d.known = 1;
    snprintf(d.path, sizeof d.path, "%s", path);
    return d;
}

static SdView two_disks(void)
{
    SdView v;
    StartDisk d[3];
    memset(&v, 0, sizeof v);
    d[0] = disk(0, 0, 0, 1, "/mesh/sd@0");
    d[1] = disk(0, 0, 1, 0, ""); /* another unit of the same ID: not shown */
    d[2] = disk(0, 1, 0, 0, "/mesh/sd@1");
    sd_take_disks(&v, d, 3);
    v.can = 1;
    snprintf(v.volume, sizeof v.volume, "Copland HD");
    return v;
}

static void test_rows(void)
{
    SdView v = two_disks();
    char text[kSdText];
    StartDisk many[kSdMaxDisks];
    CHECK(v.count == 2 && v.selected == -1 && v.target[0] == 0 && v.target[1] == 1);
    CHECK(v.booted[0] == 1 && v.booted[1] == 0 && v.choosable[0] && v.choosable[1]);
    sd_row_text(text, &v, 0);
    CHECK(strcmp(text, "SCSI ID 0   Copland HD") == 0);
    sd_row_text(text, &v, 1);
    CHECK(strcmp(text, "SCSI ID 1") == 0);
    v.volume[0] = 0;
    sd_row_text(text, &v, 0);
    CHECK(strcmp(text, "SCSI ID 0") == 0);
    for (int i = 0; i < kSdMaxDisks; i++)
        many[i] = disk(0, (uint8_t)(i % 7), 0, 0, "x");
    sd_take_disks(&v, many, kSdMaxDisks);
    CHECK(v.count == kSdRows && kSdFirstRow + kSdRows * kSdRowHigh <= kSdListBottom);
    sd_take_disks(&v, many, 0);
    CHECK(v.count == 0);
    sd_take_disks(&v, many, -1);
    CHECK(v.count == 0);
}

static void test_names_and_startable(void)
{
    SdView v;
    StartDisk d[3];
    StartDevice r;
    char text[kSdText];
    memset(&v, 0, sizeof v);
    d[0] = disk(0, 0, 0, 1, "/mesh/sd@0");
    d[0].startable = 0; /* started from it: it can be chosen whatever was published */
    d[1] = disk(0, 1, 0, 0, "/mesh/sd@1");
    d[1].startable = 0;
    snprintf(d[1].name, sizeof d[1].name, "Data");
    d[2] = disk(0, 2, 0, 0, "/mesh/sd@2");
    snprintf(d[2].name, sizeof d[2].name, "Second System");
    sd_take_disks(&v, d, 3);
    v.can = 1;
    CHECK(v.choosable[0] && !v.choosable[1] && v.choosable[2]);
    sd_row_text(text, &v, 1);
    CHECK(strcmp(text, "SCSI ID 1   Data") == 0);
    sd_row_text(text, &v, 2);
    CHECK(strcmp(text, "SCSI ID 2   Second System") == 0);
    /* the saved disk was read and has no system: shown as the choice, not offered */
    sd_make_record(1, &r);
    sd_apply_record(&v, &r);
    CHECK(v.selected == 1 && !v.choosable[1] && sd_hit_row(&v, 30, kSdFirstRow + kSdRowHigh) == -1);
    /* the saved disk could not be read: shown as the choice, and can be chosen */
    d[1].known = 0;
    sd_take_disks(&v, d, 3);
    v.can = 1;
    CHECK(!v.choosable[1]);
    sd_apply_record(&v, &r);
    CHECK(v.selected == 1 && v.choosable[1] && sd_hit_row(&v, 30, kSdFirstRow + kSdRowHigh) == 1);
    /* an unreadable disk that is not the saved one is not offered */
    sd_make_record(2, &r);
    sd_take_disks(&v, d, 3);
    sd_apply_record(&v, &r);
    CHECK(v.selected == 2 && !v.choosable[1]);
    /* without a path it can neither be the choice nor be offered */
    d[1].path[0] = 0;
    sd_take_disks(&v, d, 3);
    sd_make_record(1, &r);
    sd_apply_record(&v, &r);
    CHECK(v.selected == -1 && !v.choosable[1]);
    sd_make_record(3, &r); /* the saved disk is not there */
    sd_apply_record(&v, &r);
    CHECK(v.selected == -1);
    snprintf(d[0].name, sizeof d[0].name, "Old Name");
    sd_take_disks(&v, d, 1);
    snprintf(v.volume, sizeof v.volume, "New Name");
    sd_row_text(text, &v, 0);
    CHECK(strcmp(text, "SCSI ID 0   New Name") == 0); /* the start disk: the name asked now */
    v.volume[0] = 0;
    sd_row_text(text, &v, 0);
    CHECK(strcmp(text, "SCSI ID 0   Old Name") == 0);
    memset(d[0].name, 'x', sizeof d[0].name);
    sd_take_disks(&v, d, 1);
    CHECK(strlen(v.name[0]) == kSdName - 1);
    SdView w = v;
    w.name[0][3] = 'y';
    CHECK(sd_same_view(&v, &v) && !sd_same_view(&v, &w));
}

static void test_record(void)
{
    SdView v = two_disks();
    StartDevice r;
    StartDisk d[2];
    for (int id = 0; id <= 6; id++) {
        sd_make_record(id, &r);
        CHECK(r.byte[0] == 0 && r.byte[1] == 0 && r.byte[2] == 0xFF && r.byte[3] == 0xDF - id);
        CHECK(sd_record_target(&r) == id);
    }
    sd_make_record(1, &r);
    CHECK(sd_selected_row(&v, &r) == 1);
    sd_make_record(3, &r);
    CHECK(sd_selected_row(&v, &r) == -1);
    memset(&r, 0, sizeof r); /* no choice stored */
    CHECK(sd_record_target(&r) == -1 && sd_selected_row(&v, &r) == -1);
    r.byte[2] = 0xFF, r.byte[3] = 0xD8;
    CHECK(sd_record_target(&r) == -1);
    r.byte[3] = 0xE0;
    CHECK(sd_record_target(&r) == -1);
    r.byte[0] = 1, r.byte[3] = 0xDF;
    CHECK(sd_record_target(&r) == -1);
    d[0] = disk(0, 2, 0, 0, "/a/sd@2");
    d[1] = disk(1, 2, 0, 0, "/b/sd@2");
    sd_take_disks(&v, d, 2);
    sd_make_record(2, &r);
    CHECK(sd_selected_row(&v, &r) == -1); /* two buses: the library would refuse the number */
    d[1] = disk(1, 2, 0, 0, "");
    sd_take_disks(&v, d, 2);
    CHECK(sd_selected_row(&v, &r) == 0 && !v.choosable[1]);
}

static void test_hits(void)
{
    SdView v = two_disks(), other = two_disks();
    CHECK(sd_hit_row(&v, 30, kSdFirstRow) == 0 && sd_hit_row(&v, 30, kSdFirstRow + kSdRowHigh) == 1);
    CHECK(sd_hit_row(&v, 30, kSdFirstRow + 2 * kSdRowHigh) == -1 && sd_hit_row(&v, 30, kSdFirstRow - 1) == -1);
    CHECK(sd_hit_row(&v, kSdListLeft, kSdFirstRow) == -1 && sd_hit_row(&v, kSdListRight, kSdFirstRow) == -1);
    v.choosable[1] = 0;
    CHECK(sd_hit_row(&v, 30, kSdFirstRow + kSdRowHigh) == -1);
    v.can = 0;
    CHECK(sd_hit_row(&v, 30, kSdFirstRow) == -1);
    CHECK(sd_hit_restart(kSdButtonLeft, kSdButtonTop) && !sd_hit_restart(kSdButtonRight, kSdButtonTop));
    CHECK(!sd_hit_restart(30, kSdButtonTop) && !sd_hit_restart(kSdButtonLeft, kSdButtonBottom));
    v = two_disks();
    CHECK(sd_same_view(&v, &other));
    other.selected = 1;
    CHECK(!sd_same_view(&v, &other));
    other = two_disks();
    other.can = 0;
    CHECK(!sd_same_view(&v, &other));
    other = two_disks();
    other.volume[0] = 'X';
    CHECK(!sd_same_view(&v, &other));
}

static void test_window(void)
{
    static const char *const grey[kSdBandLines] = {SD_GREY_LINE1, SD_GREY_LINE2, SD_GREY_LINE3};
    SdView v = two_disks();
    check_disclaimer(grey, kSdBandLines,
                     "The greyed part of this control panel is a nonfunctional placeholder prototype: Start up "
                     "from. The system services it needs are not built yet.");
    v.selected = 0;
    reset_drawn(kSdHeightPlain);
    sd_draw_window(&v);
    CHECK(gOutside == 0); /* every part works: no band, and the lower window */
    CHECK(strcmp(gWords, "Startup Disk\nStart up from:\nSCSI ID 0   Copland HD\nSCSI ID 1\nRestart\n") == 0);
    CHECK(strcmp(gFaceWords, "Startup Disk\nStart up from:\n") == 0 && gGreyBoxes == 0);
    CHECK(kSdButtonBottom < kSdHeightPlain);
    v.can = 0;
    v.selected = -1;
    reset_drawn(kSdHeight);
    sd_draw_window(&v);
    CHECK(gOutside == 0 && strstr(gWords, SD_GREY_LINE2 "\n") != NULL);
    CHECK(kSdButtonBottom < kSdHeight - sp_band_height(kSdBandLines));
}

int main(int argc, char **argv)
{
    if (argc >= 4 && strcmp(argv[1], "--mvg") == 0) {
        SdView v = two_disks();
        v.selected = 0;
        v.can = argc == 4;
        if (!preview_open(argv[2], argv[3], v.can ? kSdHeightPlain : kSdHeight))
            return 1;
        sd_draw_window(&v);
        return fclose(gOut) == 0 ? 0 : 1;
    }
    test_rows();
    test_names_and_startable();
    test_record();
    test_hits();
    test_window();
    printf("%d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
