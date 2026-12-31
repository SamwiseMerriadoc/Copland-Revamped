/*
 * emusession.h — libcoplandhost: one DingusPPC session: spawn, serial socket, Open Firmware console, boot
 * words, golden copy, NVRAM seeding (ADR-0009 Phase 4, third `cstd` slice). POSIX only. Shared by
 * copland_play and cstd; the port of the session handling in tests/b2s_stress_env/copland_stress_env.py.
 *
 * Functions report failures to their caller; none of them ends the process (except on out of memory and
 * ch_hfs_open's refusal of an unreadable image, both through ch_die).
 */
#ifndef COPLANDHOST_EMUSESSION_H
#define COPLANDHOST_EMUSESSION_H

#include <coplandhost/emumachine.h>
#include <coplandhost/ofconsole.h>

#include <signal.h>
#include <stddef.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
    pid_t child;                        /* the emulator this session started, or -1 */
    int sock;                           /* serial socket, or -1 */
    volatile sig_atomic_t eof;          /* the line is gone: a write failed, or a drain saw its end */
    int die_with_parent;                /* Linux: kill the emulator if this process dies */
    ch_console_ring ring;
    ch_console_ctx ctx;
    void (*log)(void *user, const char *line);            /* may be NULL */
    void (*send_timeout)(void *user, size_t len);         /* a send blocked > 5 s; may be NULL */
    void *user;
} ch_emu_session;

/* Clears s (it is over 64 KiB: allocate it, or make it static). stop may be NULL. on_llnub receives the
 * serial bytes of every drain that asks for them, with user. */
void ch_emu_session_init(ch_emu_session *s, const volatile sig_atomic_t *stop,
                         int (*on_llnub)(void *user, const uint8_t *d, size_t n), void *user);

/* The environment for the emulator: this process's without WAYLAND_DISPLAY (SDL would open the window on
 * the host desktop) and without the names in set; then set ("NAME=value"), then those defaults whose name
 * is not present. Returns a malloc'd NULL-terminated array; free the array, not the strings. */
char **ch_emu_build_env(const char *const *set, size_t nset, const char *const *defaults, size_t ndefaults);

/* For a child between fork() and exec: closes every descriptor above 2 except keep (-1: none), so it holds
 * none of this process's locks or sockets, and gives it SIGPIPE's default action again. */
void ch_emu_child_setup(int keep);

/* Starts argv[0] in workdir with stdin and stdout on /dev/null and stderr in errlog. Returns 0, or -1 with
 * errno set when the process could not be created (a failed exec shows as an early exit, status 127). */
int ch_emu_spawn(ch_emu_session *s, const char *const *argv, char *const *envp, const char *workdir,
                 const char *errlog);

/* Waits about 6 s for the serial socket and connects, through a short link /tmp/<tag>_<pid>.sock because a
 * run directory's path can exceed the socket address. Gives up at once when the session's stop flag is set
 * or its emulator has ended. Returns the non-blocking fd, or -1. */
int ch_emu_wait_socket(const ch_emu_session *s, const char *path, const char *tag);

/* ch_emu_wait_socket, then makes it the session's serial line. Returns 0 or -1. */
int ch_emu_connect(ch_emu_session *s, const char *path, const char *tag);

/* Replaces the serial line (the emulator opened a new socket after a guest restart). */
void ch_emu_adopt_socket(ch_emu_session *s, int fd);

/* SIGTERM the child this session started, reap within 5 s, SIGKILL as last resort. */
void ch_emu_stop_child(ch_emu_session *s);

/* Paced send (8-byte chunks). 0; -1 chunk timeout (reported to send_timeout); -2 write error (s->eof). */
int ch_emu_send(ch_emu_session *s, const void *data, size_t n, long delay_us);

enum ch_drain_result ch_emu_drain(ch_emu_session *s, double sec, const char *stop_pat, int want_llnub);

/* Waits up to 12 s for the Open Firmware "0 > " prompt. */
enum ch_of_prompt_result ch_emu_wait_prompt(ch_emu_session *s);

/* The boot words, at the prompt. 0 = typed; -1 = the line failed; 2 = stop requested. */
int ch_emu_type_pm7500(ch_emu_session *s);                        /* Open Firmware 1.0.5 machines */
int ch_emu_type_gossamer(ch_emu_session *s, int keep_legacy_root); /* pmg3dt */

/* Copies src to dst, hashing the bytes copied. Returns 0; on failure -1 with a message in err and no
 * destination left behind. A dst that is src itself (also by hard link) or a symbolic link is refused and
 * left as it is. */
int ch_emu_copy_sha256(const char *src, const char *dst, char out_hex[65], char *err, size_t errlen);

typedef struct {
    const char *path;  /* NVRAM or PRAM seed file */
    const char *label; /* for the log line */
} ch_emu_seed;

/* Copies the first existing candidate to dst, unless dst already holds something; an empty dst (an
 * interrupted copy) is replaced. No candidate is not an error: the emulator zeroes the device. Returns 0,
 * or -1 with a message in err. */
int ch_emu_seed_file(ch_emu_session *s, const char *dst, const ch_emu_seed *cand, size_t n, char *err,
                     size_t errlen);

/* Does the image's PSMotherboard carry the G3 identity patch? needle_len says how much of the name must
 * match: _NAME_LEN is Python's rule (the name and its NUL); _PLAY_LEN is what copland_play has always
 * required (a second NUL too). Every built golden answers the same to both. */
#define CH_EMU_G3_NAME_LEN 14
#define CH_EMU_G3_PLAY_LEN 15
int ch_emu_native_g3_root(ch_emu_session *s, const char *image, size_t needle_len);

/* ------------------------------------------------------------- emuboot.c (cstd and cmprun) */

/* 1 when a process named Xvfb was started for exactly this display (":9" is not ":99"). */
int ch_emu_xvfb_running(const char *display);
/* 1 when the emulator's binary knows COPLAND_FRAME_BMP, so its frame can be sent to the run's folder. */
int ch_emu_binary_writes_frame_env(const char *binary);
/* Starts Xvfb on display unless a server has it; *started is its pid when this call started one, and that
 * server dies with this process (Linux). A missing Xvfb, or one that ends at once, is an error. */
int ch_emu_ensure_xvfb(const char *display, pid_t *started, char *err, size_t errlen);
/* The same for a display that is left running for later runs: it outlives this process. */
int ch_emu_ensure_shared_xvfb(const char *display, char *err, size_t errlen);
void ch_emu_stop_xvfb(pid_t *started);

/* The harness's work folder (NVRAM seeds, runs/): malloc'd. */
char *ch_emu_env_root(const char *repo, const char *workspace);

/* COPLAND_REPO_ROOT, else the checkout the program was built in, else the current one (malloc'd; ends the
 * program when there is none). */
char *ch_find_repo(void);

typedef struct {
    const ch_emu_machine *machine;
    const char *repo, *run_dir, *dingus, *rom, *image; /* image: the disk the emulator writes */
    long ram_mb;
    const char *cpu;
    double cpu_mhz; /* 0 = not given */
    int no_xvfb;    /* tests */
} ch_emu_launch;

/* Seeds NVRAM and PRAM, starts the X server on COPLAND_EMU_DISPLAY (default :45), sets DISPLAY and spawns
 * the emulator in run_dir with its socket at run_dir/dingussocket. bmp receives the path of its fallback
 * frame. Returns 0, or -1 with a message in err (empty when *stop ended it). */
int ch_emu_launch_start(ch_emu_session *s, const ch_emu_launch *l, pid_t *xvfb, char *bmp, size_t bmp_cap,
                        const volatile sig_atomic_t *stop, char *err, size_t errlen);

#ifdef __cplusplus
}
#endif

#endif /* COPLANDHOST_EMUSESSION_H */
