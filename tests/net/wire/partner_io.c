#define _DEFAULT_SOURCE 1
#include "partner_io.h"

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/types.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

int pio_open(const char *path)
{
    struct sockaddr_un a;
    int fd;
    if (strlen(path) >= sizeof a.sun_path) return -1;
    fd = socket(AF_UNIX, SOCK_DGRAM, 0);
    if (fd < 0) return -1;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strcpy(a.sun_path, path);
    (void)unlink(path);
    if (bind(fd, (struct sockaddr *)&a, sizeof a) != 0) { close(fd); return -1; }
    return fd;
}
int pio_recv(int fd, uint8_t *buf, unsigned cap, int timeout_ms)
{
    struct pollfd p;
    ssize_t n;
    p.fd = fd; p.events = POLLIN; p.revents = 0;
    if (poll(&p, 1, timeout_ms) <= 0) return 0;
    n = recv(fd, buf, cap, 0);
    return n < 0 ? -1 : (int)n;
}
int pio_send(int fd, const char *to, const uint8_t *f, unsigned n)
{
    struct sockaddr_un a;
    memset(&a, 0, sizeof a);
    a.sun_family = AF_UNIX;
    strncpy(a.sun_path, to, sizeof a.sun_path - 1);
    return sendto(fd, f, n, 0, (struct sockaddr *)&a, sizeof a) == (ssize_t)n ? 0 : -1;
}
void pio_close(int fd, const char *unlink_path) { close(fd); if (unlink_path) (void)unlink(unlink_path); }
uint64_t pio_now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint64_t)t.tv_sec * 1000u + (uint64_t)t.tv_nsec / 1000000u;
}
void pio_sleep_ms(unsigned ms) { struct timespec t; t.tv_sec = ms / 1000u; t.tv_nsec = (long)(ms % 1000u) * 1000000L; nanosleep(&t, NULL); }
int pio_fork(void) { fflush(NULL); return (int)fork(); }
int pio_wait(int pid)
{
    int st = 0;
    if (waitpid((pid_t)pid, &st, 0) != (pid_t)pid || !WIFEXITED(st)) return -1;
    return WEXITSTATUS(st);
}
void pio_kill(int pid) { (void)kill((pid_t)pid, SIGTERM); }
void pio_exit(int code) { fflush(NULL); _exit(code); }
