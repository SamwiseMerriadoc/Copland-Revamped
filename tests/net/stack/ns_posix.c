#define _DEFAULT_SOURCE 1
/* ns_posix.c -- the POSIX part of the tests (fork/exec of the test binary), kept apart because lwIP's arch.h and
 * <sys/types.h> disagree about ssize_t. Linux only. Returns the child's exit code, or -1 if it did not run. */
#include <stdio.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

int ns_posix_run_child(const char *self, unsigned epoch)
{
    pid_t pid;
    int status = -1;
    char ep[16];
    fflush(NULL);
    pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        snprintf(ep, sizeof ep, "%u", epoch);
        execl(self, self, "--child", ep, (char *)NULL);
        _exit(99);
    }
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return -1;
    return WEXITSTATUS(status);
}

/* ---- two-process test (ns_two.c): a child process per NetStack, joined to the parent (the relay) by a SOCK_SEQPACKET socketpair ---- */
#include <stdlib.h>
#include <sys/socket.h>

/* fork a child that runs childmain(fd, role) and exits with its result; returns the pid, and in *parent_fd the parent's end */
int tw_spawn(int (*childmain)(int fd, int role), int role, int *parent_fd)
{
    int sv[2];
    pid_t pid;
    if (socketpair(AF_UNIX, SOCK_SEQPACKET, 0, sv) != 0) return -1;
    fflush(NULL);
    pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) {
        int rc;
        close(sv[0]);
        rc = childmain(sv[1], role);
        exit(rc);                                   /* exit(), not _exit(): the sanitizers' leak check runs */
    }
    close(sv[1]);
    *parent_fd = sv[0];
    return (int)pid;
}
int tw_send(int fd, const void *p, unsigned n) { return send(fd, p, n, 0) == (ssize_t)n ? 0 : -1; }
int tw_recv(int fd, void *p, unsigned cap) { ssize_t r = recv(fd, p, cap, 0); return r < 0 ? -1 : (int)r; }
int tw_wait(int pid)
{
    int status = -1;
    if (waitpid((pid_t)pid, &status, 0) != (pid_t)pid) return -1;
    if (WIFEXITED(status)) return WEXITSTATUS(status);
    return 128 + (WIFSIGNALED(status) ? WTERMSIG(status) : 0);
}

/* debugging aid of the fuzzers: run fn() in a forked copy of the process and return its exit status (the parent's state is untouched) */
int ns_posix_fork_check(int (*fn)(void))
{
    pid_t pid;
    int status = -1;
    fflush(NULL);
    pid = fork();
    if (pid < 0) return -1;
    if (pid == 0) _exit(fn());
    if (waitpid(pid, &status, 0) != pid || !WIFEXITED(status)) return -1;
    return WEXITSTATUS(status);
}
