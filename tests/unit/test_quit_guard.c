/* The patchers' check that every program they install which says it takes high-level events also answers
 * them (coplandhost/cfmapp.h ch_cfmapp_answers_quit), on our own committed program files. A program without the
 * two Apple event calls is waited for at Shut Down without limit. argv[1]: config/pef/canonical. */
#include <stdio.h>

#include "coplandhost/cfmapp.h"

static int gChecks, gFailures;

static void check(const char *dir, const char *pef_name, int library, uint16_t flags, int want)
{
    char path[1024];
    ch_buf pef, rsrc;

    snprintf(path, sizeof path, "%s/%s", dir, pef_name);
    ch_buf_init(&pef);
    ch_buf_init(&rsrc);
    gChecks++;
    if (ch_read_file(path, &pef) != 0) {
        gFailures++;
        printf("FAIL cannot read %s\n", path);
        return;
    }
    ch_cfmapp_rsrc("Program", library, 256, flags, &rsrc);
    if (ch_cfmapp_answers_quit(pef.p, pef.len, rsrc.p, rsrc.len) != want) {
        gFailures++;
        printf("FAIL %s with SIZE flags 0x%04X: wanted %d\n", pef_name, flags, want);
    }
    ch_buf_free(&pef);
    ch_buf_free(&rsrc);
}

int main(int argc, char **argv)
{
    static const char *const answering[] = { "SoundsMonitors.pef", "Energy.pef", "PlaceholderPanels.pef",
                                             "MousePanel.pef", "ExtensionsManager.pef", "ShutdownWarning.pef",
                                             "PowerDebugger.pef", "ThemingStudio.pef",
                                             "Viewer.pef" };
    size_t i;

    if (argc != 2)
        return 2;
    for (i = 0; i < sizeof answering / sizeof answering[0]; i++)
        check(argv[1], answering[i], 0, 0x58E0u, 1);
    check(argv[1], "SleepHelper.pef", 0, 0x58E0u, 0); /* a window program without the calls */
    check(argv[1], "SleepHelper.pef", 0, 0x14C0u, 1); /* background only: Shut Down does not ask it */
    check(argv[1], "SleepHelper.pef", 0, 0x1480u, 1); /* takes no high-level events */
    check(argv[1], "SleepHelper.pef", 1, 0x58E0u, 1); /* a library has no 'SIZE' */

    printf("quit_guard: %d checks, %d failures\n", gChecks, gFailures);
    return gFailures != 0;
}
