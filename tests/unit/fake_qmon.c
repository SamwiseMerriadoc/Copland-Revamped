/* fake_qmon.c — test_cmpref.sh: the monitor socket of a 68K machine that does not exist. It serves
 * ./<first argument> (a UNIX socket), prints the prompt, writes every command to <second argument>, moves a
 * classic arrow cursor with mouse_move and draws it for screendump. Nothing else is emulated. */
#define _DEFAULT_SOURCE 1
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>

#define W 640
#define H 480

static unsigned char g_px[H][W][3];
static int g_x = 300, g_y = 300;

static void dot(int x, int y, int v)
{
    if (x >= 0 && x < W && y >= 0 && y < H)
        memset(g_px[y][x], v, 3);
}

static void screendump(const char *path)
{
    FILE *f = fopen(path, "wb");
    int row, c;
    if (!f)
        return;
    memset(g_px, 0x88, sizeof g_px);
    dot(g_x, g_y - 1, 255);
    for (row = 0; row < 8; row++) {
        dot(g_x - 1, g_y + row, 255);
        for (c = 0; c <= row; c++)
            dot(g_x + c, g_y + row, 0);
        dot(g_x + row + 1, g_y + row, 255);
    }
    fprintf(f, "P6\n%d %d\n255\n", W, H);
    fwrite(g_px, 1, sizeof g_px, f);
    fclose(f);
}

static void command(const char *line, FILE *log)
{
    int dx, dy;
    fprintf(log, "%s\n", line);
    fflush(log);
    if (sscanf(line, "mouse_move %d %d", &dx, &dy) == 2 && !getenv("FAKE_QMON_FROZEN")) {
        g_x += dx;
        g_y += dy;
        g_x = g_x < 0 ? 0 : g_x > W - 1 ? W - 1 : g_x;
        g_y = g_y < 0 ? 0 : g_y > H - 1 ? H - 1 : g_y;
    } else if (strncmp(line, "screendump ", 11) == 0) {
        screendump(line + 11);
    }
}

int main(int argc, char **argv)
{
    struct sockaddr_un a;
    FILE *log;
    int s;
    if (argc != 3 || strlen(argv[1]) >= sizeof a.sun_path || !(log = fopen(argv[2], "a")))
        return 2;
    alarm(90); /* never outlive a broken test */
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path, argv[1]);
    unlink(argv[1]);
    s = socket(AF_UNIX, SOCK_STREAM, 0);
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 4) != 0)
        return 2;
    for (;;) {
        static char buf[8192];
        size_t n = 0;
        ssize_t got;
        int c = accept(s, NULL, NULL);
        if (c < 0 || write(c, "(qemu) ", 7) != 7)
            return 2;
        while ((got = read(c, buf + n, sizeof buf - 1 - n)) > 0) {
            char *nl;
            n += (size_t)got;
            buf[n] = 0;
            while ((nl = strchr(buf, '\n')) != NULL) {
                *nl = 0;
                command(buf, log);
                n -= (size_t)(nl + 1 - buf);
                memmove(buf, nl + 1, n + 1);
                if (write(c, "(qemu) ", 7) != 7)
                    break;
            }
        }
        close(c);
    }
}
