/*
 * fake_dingus.c — test only: takes DingusPPC's place on the serial socket for test_cstd.sh (CTest).
 *
 * It listens on ./dingussocket, prints an Open Firmware prompt (not for PDM machines), answers typed lines
 * and the words cst01/cst02, and after the boot words plays TLLNub notifications as a Copland guest would:
 * "[CST]" lines, a task halt, a duplicate frame, "SUITE END". FAKE_DINGUS_MODE picks the variant:
 *   pass (default)  CST-03..14 pass       fail     CST-07 fails        cst15  CST-15 passes in the guest
 *   close, noisy, idle, nosocket, ends   for copland_play (test_copland_play.sh)
 *   gone            compare, then the emulator ends
 *   other           another runner's two tests (LPR-01, LPR-02)
 *   hang            no SUITE END          die      exits after a few lines
 *   retrans         every frame is sent twice
 *   noprompt        exits without an Open Firmware prompt
 *   alert           CST-15's marker after its result, then the suite ends (the screen is fake_screen.c's)
 *   compare         one assert message and nothing else (test_cmprun.sh)
 *   capture         "[CST] capture now", then a task halt whose context the host reads over the nub
 *   restart         as after a guest restart: nothing on the first socket, then a second one,
 *                   ./dingussocket_b, carries the notifications (copland_play, self-starting disks)
 * It writes into its working directory: fake_argv.txt, fake_input.bin (every byte received),
 * fake_replies.txt ("seq type continue-flag" per host frame) and fake_pid.txt. Like the emulator it keeps a
 * frame in $COPLAND_FRAME_BMP: a white menu bar over a gray desktop.
 */
#define _DEFAULT_SOURCE 1
#include <coplandhost/buf.h>
#include <coplandhost/tllnub.h>

#include <poll.h>
#include <signal.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#ifdef __linux__
#include <sys/prctl.h>
#endif

static int g_fd = -1;
static FILE *g_input, *g_replies;
static ch_tllnub_parser g_parser;
static const char *g_mode = "pass";
static unsigned g_seq = 1;
static char g_line[512];
static size_t g_len;
static int g_booted;

static void say(const char *s)
{
    size_t n = strlen(s);
    while (n) {
        ssize_t w = write(g_fd, s, n);
        if (w <= 0)
            _exit(0);
        s += w;
        n -= (size_t)w;
    }
}

static void typed(const uint8_t *d, size_t n);
static void answer(const ch_tllnub_event *ev);

static void le32(uint8_t *p, unsigned long v)
{
    int i;
    for (i = 0; i < 4; i++)
        p[i] = (uint8_t)(v >> (8 * i));
}

/* a bottom-up 32-bit BMP of 640x480, written beside and renamed so it is never read half done */
static void write_frame(void)
{
    static uint8_t px[640 * 480 * 4];
    uint8_t head[54];
    const char *path = getenv("COPLAND_FRAME_BMP");
    char tmp[4200];
    FILE *f;
    int y;
    if (!path || access(path, F_OK) == 0)
        return;
    for (y = 0; y < 480; y++) /* row 0 is the bottom one */
        memset(px + y * 640 * 4, y >= 480 - 20 ? 0xFF : 0x88, 640 * 4);
    /* where the "Sounds & Monitors" panel has its colour strip: red, green and blue ramps of as many levels
     * as the screen's depth shows (16 at 256 colours; FAKE_DINGUS_LEVELS=32 is thousands) */
    {
        const char *env = getenv("FAKE_DINGUS_LEVELS");
        int levels = env ? atoi(env) : 16, band, x, row;
        for (band = 0; band < 3 && levels > 1; band++)
            for (row = 223 + 5 * band; row < 228 + 5 * band; row++)
                for (x = 0; x < 140; x++) {
                    uint8_t *p = px + ((479 - row) * 640 + 143 + x) * 4; /* blue, green, red */
                    memset(p, 0, 3);
                    p[2 - band] = (uint8_t)((x * levels / 140) * 255 / (levels - 1));
                }
    }
    memset(head, 0, sizeof head);
    head[0] = 'B';
    head[1] = 'M';
    le32(head + 2, sizeof head + sizeof px);
    le32(head + 10, sizeof head);
    le32(head + 14, 40);
    le32(head + 18, 640);
    le32(head + 22, 480);
    head[26] = 1;
    head[28] = 32;
    snprintf(tmp, sizeof tmp, "%s.new", path);
    if (!(f = fopen(tmp, "wb")))
        return;
    fwrite(head, 1, sizeof head, f);
    fwrite(px, 1, sizeof px, f);
    fclose(f);
    rename(tmp, path);
}

/* Reads what the host sent, for up to ms. */
static void pump(int ms)
{
    struct pollfd p;
    uint8_t buf[4096];
    p.fd = g_fd;
    p.events = POLLIN;
    write_frame();
    while (poll(&p, 1, ms) > 0) {
        ssize_t n = read(g_fd, buf, sizeof buf);
        ch_tllnub_event ev[CH_TLLNUB_PARSE_SLOTS];
        size_t k, i;
        if (n <= 0) {
            /* the host closed the line; to interrupt it, wait for the SIGTERM that follows (alarm bounds it) */
            while (getenv("FAKE_DINGUS_STOP_PARENT"))
                pause();
            _exit(0);
        }
        fwrite(buf, 1, (size_t)n, g_input);
        fflush(g_input);
        if (g_booted) {
            ch_tllnub_parser_feed(&g_parser, buf, (size_t)n);
            while ((k = ch_tllnub_parser_parse(&g_parser, ev, CH_TLLNUB_PARSE_SLOTS)) > 0)
                for (i = 0; i < k; i++) {
                    fprintf(g_replies, "%u %u %d\n", ev[i].seq, ev[i].ptype,
                            ev[i].ptype == 105 && ev[i].pay_len == 26 ? ev[i].pay[25] : -1);
                    answer(&ev[i]);
                }
            fflush(g_replies);
        } else {
            typed(buf, (size_t)n);
        }
        ms = 0;
    }
}

static void frame(unsigned seq, unsigned type, const uint8_t *body, size_t n)
{
    static uint8_t out[CH_TLLNUB_FRAME_CAP];
    size_t len, done = 0;
    int times = strcmp(g_mode, "retrans") == 0 ? 2 : 1;
    if (ch_tllnub_encode(out, sizeof out, (uint16_t)seq, (uint16_t)type, body, n, &len) != 0)
        _exit(3);
    while (times--) {
        for (done = 0; done < len;) {
            ssize_t w = write(g_fd, out + done, len - done);
            if (w <= 0)
                _exit(0);
            done += (size_t)w;
        }
        pump(30);
    }
}

static void printf_msg(const char *s)
{
    uint8_t body[280];
    size_t n = strlen(s);
    memset(body, 0, sizeof body);
    body[22] = (uint8_t)n; /* pay[26] */
    memcpy(body + 23, s, n);
    frame(g_seq, 0x0451, body, 23 + n);
    g_seq += 2;
}

/* The nub's side of the host's inspection requests: registers, memory, current process, symbols. */
static void answer(const ch_tllnub_event *ev)
{
    static uint8_t out[CH_TLLNUB_FRAME_CAP];
    uint8_t body[2 + 4 + 38 * 4];
    const uint8_t *req = ev->pay + 4;
    size_t n = 0, len, done, i, rn = ev->pay_len - 4;
    uint16_t type;
    memset(body, 0, sizeof body);
    if (ev->ptype == 102) { /* r1 = 0x1000, PC = 0x2000 */
        type = 0x04B2;
        for (i = 0; i < 38; i++)
            body[6 + 4 * i + 3] = (uint8_t)i;
        body[6 + 4 + 2] = 0x10;
        body[6 + 4 + 3] = 0;
        body[6 + 4 * 32 + 2] = 0x20;
        n = sizeof body;
    } else if (ev->ptype == 300) {
        type = 0x0515;
        memset(body + 2, 0x11, 16);
        n = 18;
    } else if (ev->ptype == 201 && rn >= 22) {
        uint32_t addr = ch_rd32(req + 16);
        size_t count = ch_rd16(req + 20);
        type = 0x0514;
        if (count > 128)
            count = 128;
        ch_wr16(body + 2, (uint16_t)count);
        for (i = 0; i < count; i++)
            body[4 + i] = (uint8_t)(addr + i);
        if (addr == 0x1000 && count == 12) { /* one frame back, then the end */
            memset(body + 4, 0, 12);
            ch_wr32(body + 4, 0x1100);
            ch_wr32(body + 12, 0x3000);
        }
        n = 4 + count;
    } else if (ev->ptype == 210) {
        type = 0x0516;
        ch_wr32(body + 2, 0x2FF0);
        ch_wr32(body + 6, 0x10);
        ch_wr16(body + 10, 7);
        memcpy(body + 12, "Crashes", 7);
        n = 19;
    } else {
        return;
    }
    if (ch_tllnub_encode(out, sizeof out, ev->seq, type, body, n, &len) != 0)
        _exit(3);
    for (done = 0; done < len;) {
        ssize_t w = write(g_fd, out + done, len - done);
        if (w <= 0)
            _exit(0);
        done += (size_t)w;
    }
}

static void halt(void)
{
    uint8_t body[182];
    size_t i;
    for (i = 0; i < sizeof body; i++)
        body[i] = (uint8_t)(i * 7);
    frame(g_seq, 0x044D, body, sizeof body);
    g_seq += 2;
}

/* FAKE_DINGUS_DAMAGE: the planted volume fault. The guest "writes" a free block count that is one too high
 * into the disk it runs from (MDB of the partition at sector 64 of fake_repo.sh's image). */
static void damage_disk(void)
{
    FILE *f = fopen("scratch.img", "r+b");
    const long at = 64 * 512 + 1024 + 34;
    int hi, lo;
    unsigned v;
    if (!f || fseek(f, at, SEEK_SET) != 0 || (hi = fgetc(f)) == EOF || (lo = fgetc(f)) == EOF)
        _exit(3);
    v = (((unsigned)hi << 8) | (unsigned)lo) + 1u;
    if (fseek(f, at, SEEK_SET) != 0 || fputc((int)(v >> 8 & 255u), f) == EOF || fputc((int)(v & 255u), f) == EOF ||
        fclose(f) != 0)
        _exit(3);
}

/* What the host passed on: "<descriptors above 2> <SIGPIPE ignored>", in fake_fds.txt. */
static void report_inherited(void)
{
    struct sigaction sa;
    FILE *f;
    int fd, extra = 0;
    memset(&sa, 0, sizeof sa);
    sigaction(SIGPIPE, NULL, &sa);
    for (fd = 3; fd < 256; fd++)
        extra += fcntl(fd, F_GETFD) >= 0;
    if ((f = fopen("fake_fds.txt", "w")) != NULL) {
        fprintf(f, "%d %d\n", extra, sa.sa_handler == SIG_IGN);
        fclose(f);
    }
}

/* FAKE_DINGUS_STOP_PARENT=1: when the host ends this emulator, interrupt the host (a signal that arrives
 * after a program's last step). */
static void stop_parent(int sig)
{
    (void)sig;
    kill(getppid(), SIGTERM);
    _exit(0);
}

static void play_guest(void)
{
    char line[128];
    int i;
    g_booted = 1;
    if (getenv("FAKE_DINGUS_DAMAGE"))
        damage_disk();
    if (getenv("FAKE_DINGUS_LOSE_DISK"))
        unlink("scratch.img");
    usleep(200000);
    if (strcmp(g_mode, "compare") == 0 || strcmp(g_mode, "gone") == 0) {
        printf_msg("Assert Failed, File \":IconPanel.c\"; Line 328 #");
        if (strcmp(g_mode, "gone") == 0) {
            sleep(2);
            _exit(0);
        }
        return;
    }
    if (strcmp(g_mode, "other") == 0) { /* another runner's suite, two tests */
        printf_msg("[CST] SUITE BEGIN tests=2");
        printf_msg("[CST] LPR-01 RESULT PASS");
        printf_msg("[CST] LPR-02 RESULT PASS");
        printf_msg("[CST] SUITE END");
        return;
    }
    printf_msg("[CST] SUITE BEGIN");
    if (strcmp(g_mode, "die") == 0) {
        printf_msg("[CST] CST-03 RESULT PASS before the end");
        usleep(100000);
        _exit(9);
    }
    frame(g_seq, 0x044C, NULL, 0); /* TaskCreated: ACK only */
    g_seq += 2;
    printf_msg("[CST] EXPECT bus-error task='abcd'");
    halt();
    printf_msg("Unhandled task exception in task 'abcd'");
    printf_msg("[CST] EXPECT-END");
    printf_msg("about to adjust");
    printf_msg("caf\xe9 \"quoted\" \\ text");
    for (i = 3; i <= 14; i++) {
        snprintf(line, sizeof line, "[CST] CST-%02d RESULT %s n=%d ", i,
                 strcmp(g_mode, "fail") == 0 && i == 7 ? "FAIL" : "PASS", i);
        printf_msg(line);
    }
    if (strcmp(g_mode, "capture") == 0) {
        printf_msg("[CST] capture now");
        halt();
        for (i = 0; i < 15; i++) /* halted: nothing more is sent while the host reads */
            pump(100);
    }
    if (strcmp(g_mode, "assert") == 0) {
        printf_msg("Assert Failed, File \":Triage.c\"; Line 7 #");
        for (i = 0; i < 15; i++) /* halted: nothing more is sent while the host reads */
            pump(100);
    }
    if (strcmp(g_mode, "cst15") == 0 || strcmp(g_mode, "alert") == 0) {
        printf_msg("[CST] CST-15 ALERT-CHECK app='CST Fault Helper' type=1");
        printf_msg("[CST] CST-15 RESULT PASS bluebox");
    }
    /* the same notification again, as a guest that missed the ACK sends it */
    printf_msg("[CST] last line before the end");
    g_seq -= 2;
    printf_msg("[CST] last line before the end");
    if (strcmp(g_mode, "hang") != 0)
        printf_msg("[CST] SUITE END");
}

static int listen_on(const char *name)
{
    struct sockaddr_un a;
    int s = socket(AF_UNIX, SOCK_STREAM, 0);
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    snprintf(a.sun_path, sizeof a.sun_path, "%s", name);
    unlink(a.sun_path);
    if (s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) != 0 || listen(s, 1) != 0)
        _exit(2);
    return s;
}

static void line_done(void)
{
    g_line[g_len] = 0;
    say("\r\n");
    if (strcmp(g_line, "cst01") == 0)
        say("[CST] CST-01 BEGIN Firmware RAM\r\n[CST] CST-01 RESULT PASS ms=1  ok\r\n0 > ");
    else if (strcmp(g_line, "cst02") == 0)
        say("[CST] CST-02 BEGIN Device tree\r\n[CST] CST-02 RESULT \x1b[4@PASS ms=2  \x1b[0m ok\r\n0 > ");
    else
        say(" ok\r\n0 > ");
    if (strstr(g_line, "scsi/sd@0") || strcmp(g_line, "go") == 0)
        play_guest();
    g_len = 0;
}

static void typed(const uint8_t *d, size_t n)
{
    size_t i;
    for (i = 0; i < n && !g_booted; i++) {
        if (d[i] == '\r')
            line_done();
        else if (g_len + 1 < sizeof g_line)
            g_line[g_len++] = (char)d[i];
    }
}

int main(int argc, char **argv)
{
    const char *mode = getenv("FAKE_DINGUS_MODE");
    FILE *f;
    int s, i, pdm = 0;
    if (mode)
        g_mode = mode;
#ifdef __linux__
    /* the file is installed as "dingusppc"; the process must not be: tools/scripts/emu_slot.sh takes any
     * process of that name for a real emulator and holds the real test runs back */
    prctl(PR_SET_NAME, "fake-emulator", 0, 0, 0);
#endif
    report_inherited();
    signal(SIGPIPE, SIG_IGN);
    if (getenv("FAKE_DINGUS_STOP_PARENT"))
        signal(SIGTERM, stop_parent);
    alarm(60); /* never outlive a broken test */
    if (!(f = fopen("fake_argv.txt", "w")))
        return 2;
    for (i = 1; i < argc; i++) {
        fprintf(f, "%s\n", argv[i]);
        if (strcmp(argv[i], "pm7100") == 0 || strcmp(argv[i], "pm6100") == 0 || strcmp(argv[i], "pm8100") == 0)
            pdm = 1;
    }
    fclose(f);
    if (!(f = fopen("fake_pid.txt", "w")))
        return 2;
    fprintf(f, "%ld\n", (long)getpid());
    fclose(f);
    g_input = fopen("fake_input.bin", "wb");
    g_replies = fopen("fake_replies.txt", "w");
    if (!g_input || !g_replies)
        return 2;
    if (strcmp(g_mode, "nosocket") == 0)
        for (;;)
            pause();
    if (strcmp(g_mode, "ends") == 0)
        return 0;
    s = listen_on("dingussocket");
    g_fd = accept(s, NULL, NULL);
    if (g_fd < 0)
        return 2;
    ch_tllnub_parser_init(&g_parser);
    if (strcmp(g_mode, "close") == 0) { /* the window is closed: the line ends before the process does */
        usleep(500000);
        close(g_fd);
        usleep(300000);
        return 0;
    }
    if (strcmp(g_mode, "noisy") == 0) { /* much output and never a prompt */
        char line[32];
        for (i = 0; i < 400; i++) {
            snprintf(line, sizeof line, "line %03d\r\n", i);
            say(line);
        }
        for (;;)
            pump(1000);
    }
    if (strcmp(g_mode, "idle") == 0)
        for (;;)
            pump(1000);
    if (strcmp(g_mode, "restart") == 0) {
        int b;
        usleep(500000);
        b = listen_on("dingussocket_b");
        g_fd = accept(b, NULL, NULL);
        if (g_fd < 0)
            return 2;
        play_guest();
    } else if (pdm)
        play_guest();
    else if (strcmp(g_mode, "noprompt") == 0) {
        usleep(300000);
        return 4;
    } else
        say("Open Firmware, fake\r\n0 > ");
    for (;;)
        pump(1000);
}
