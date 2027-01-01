/*
 * test_emuboot_seams.c — two checks emuboot.c makes before a run starts: that an X server is already up
 * for exactly the wanted display (":9" is not ":99"; a program that only mentions Xvfb does not count), and
 * that the emulator's binary knows COPLAND_FRAME_BMP (one without the patch writes /tmp/frame.bmp).
 * The "server" is this program itself, started under the name Xvfb. Linux (/proc).
 *
 * usage: test_emuboot_seams <scratch directory>
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#include "coplandhost/buf.h"
#include "coplandhost/emusession.h"

static int failures;

#define CHECK(cond)                                                                                  \
    do {                                                                                             \
        if (!(cond)) {                                                                               \
            fprintf(stderr, "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);                          \
            failures++;                                                                              \
        }                                                                                            \
    } while (0)

/* Starts this program as argv0 with one argument and waits until it says it runs under that name. */
static pid_t stand_in(const char *self, const char *argv0, const char *arg)
{
    int ready[2];
    char c = 0;
    pid_t pid;
    if (pipe(ready) != 0 || (pid = fork()) < 0)
        ch_die("cannot start a stand-in");
    if (pid == 0) {
        dup2(ready[1], 1);
        setenv("EMUBOOT_SEAM_STAND_IN", "1", 1);
        execl(self, argv0, arg, (char *)NULL);
        _exit(127);
    }
    close(ready[1]);
    if (read(ready[0], &c, 1) != 1)
        ch_die("the stand-in did not start");
    close(ready[0]);
    return pid;
}

static void end(pid_t pid)
{
    kill(pid, SIGKILL);
    waitpid(pid, NULL, 0);
}

static void put(const char *path, const char *text)
{
    if (ch_write_file(path, (const uint8_t *)text, strlen(text)) != 0)
        ch_die("cannot write %s", path);
}

int main(int argc, char **argv)
{
    char want[32], longer[40], shorter[32];
    char *with, *without, *part;
    pid_t pid;

    if (getenv("EMUBOOT_SEAM_STAND_IN")) {
        if (write(1, "r", 1) != 1)
            return 1;
        sleep(30); /* never outlive a broken test */
        return 0;
    }
    if (argc != 2 || ch_mkdirs(argv[1]) != 0) {
        fprintf(stderr, "usage: %s <scratch directory>\n", argv[0]);
        return 2;
    }
    /* a display number no real server has */
    snprintf(want, sizeof want, ":%ld", 100000L + (long)getpid());
    snprintf(longer, sizeof longer, "%s0", want);
    snprintf(shorter, sizeof shorter, "%.*s", (int)strlen(want) - 1, want);

    CHECK(!ch_emu_xvfb_running(want));
    pid = stand_in("/proc/self/exe", "/usr/bin/Xvfb", want);
    CHECK(ch_emu_xvfb_running(want));
    CHECK(!ch_emu_xvfb_running(longer));
    CHECK(!ch_emu_xvfb_running(shorter));
    end(pid);
    CHECK(!ch_emu_xvfb_running(want));
    pid = stand_in("/proc/self/exe", "notXvfb", want);
    CHECK(!ch_emu_xvfb_running(want));
    end(pid);

    with = ch_path_join(argv[1], "patched");
    part = ch_path_join(argv[1], "almost");
    without = ch_path_join(argv[1], "no-such-file");
    put(with, "\177ELF junk COPLAND_FRAME_BMP junk");
    put(part, "\177ELF junk COPLAND_FRAME_BM");
    CHECK(ch_emu_binary_writes_frame_env(with));
    CHECK(!ch_emu_binary_writes_frame_env(part));
    CHECK(!ch_emu_binary_writes_frame_env(without));
    remove(with);
    remove(part);
    free(with);
    free(part);
    free(without);
    if (failures)
        fprintf(stderr, "%d failure(s)\n", failures);
    return failures ? 1 : 0;
}
