/* nct_main.c -- command line, per-script isolation (fork), TAP output. */
#define _POSIX_C_SOURCE 200809L
#include <dirent.h>
#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include "nct.h"

#define EXIT_PASS 10
#define EXIT_FAIL 11
#define EXIT_SKIP 12
#define EXIT_INFO 13

static int cmp_str(const void *a, const void *b) { return strcmp(*(char *const *)a, *(char *const *)b); }

static const char *base(const char *p) {
    const char *s = strrchr(p, '/');
    return s ? s + 1 : p;
}

static int run_child(const ns_ops *ops, const char *path, int verbose, int dry) {
    ctx c;
    int r;
    nct_ctx_init(&c, ops);
    c.verbose = verbose;
    r = nct_run_script(&c, path, dry);
    printf("@@RESULT %d %s\n", r, r == 1 ? c.failmsg : r == 2 ? (c.skipmsg[0] ? c.skipmsg : "skipped") : r == 3 ? c.skipmsg : "");
    fflush(stdout);
    nct_ctx_free(&c);
    return r == 0 ? EXIT_PASS : r == 1 ? EXIT_FAIL : r == 3 ? EXIT_INFO : EXIT_SKIP;
}

typedef struct outcome {
    int code;          /* 0 pass 1 fail 2 skip 3 info */
    char msg[600];
} outcome;

static void run_isolated(const ns_ops *ops, const char *path, int verbose, int dry, int nofork, outcome *o, FILE *diag_out) {
    int fd[2];
    pid_t pid;
    char *buf = NULL;
    size_t n = 0, cap = 0;
    int status = 0;
    char *line, *save;
    memset(o, 0, sizeof *o);
    if (nofork) {
        int r = run_child(ops, path, verbose, dry);
        o->code = r == EXIT_PASS ? 0 : r == EXIT_FAIL ? 1 : r == EXIT_INFO ? 3 : 2;
        return;
    }
    fflush(stdout);
    if (pipe(fd) != 0) { o->code = 1; snprintf(o->msg, sizeof o->msg, "pipe failed"); return; }
    pid = fork();
    if (pid < 0) { o->code = 1; snprintf(o->msg, sizeof o->msg, "fork failed"); return; }
    if (pid == 0) {
        int r;
        close(fd[0]);
        dup2(fd[1], 1);
        close(fd[1]);
        alarm(180); /* wall-clock watchdog: a stack that loops forever is a failure */
        r = run_child(ops, path, verbose, dry);
        exit(r); /* exit(), not _exit(): LeakSanitizer must run in the child */
    }
    close(fd[1]);
    for (;;) {
        char tmp[4096];
        ssize_t m = read(fd[0], tmp, sizeof tmp);
        if (m < 0 && errno == EINTR) continue;
        if (m <= 0) break;
        if (n + (size_t)m + 1 > cap) { cap = (n + (size_t)m + 1) * 2; buf = realloc(buf, cap); if (!buf) exit(2); }
        memcpy(buf + n, tmp, (size_t)m);
        n += (size_t)m;
    }
    close(fd[0]);
    waitpid(pid, &status, 0);
    if (buf) buf[n] = 0;
    if (WIFSIGNALED(status)) {
        int s = WTERMSIG(status);
        o->code = 1;
        snprintf(o->msg, sizeof o->msg, s == SIGALRM ? "HANG: script did not finish within 180 s of wall-clock time"
                                                     : "CRASH: stack or runner killed by signal %d (%s)",
                 s, strsignal(s));
    } else if (WIFEXITED(status) && (WEXITSTATUS(status) == EXIT_PASS || WEXITSTATUS(status) == EXIT_FAIL || WEXITSTATUS(status) == EXIT_SKIP || WEXITSTATUS(status) == EXIT_INFO)) {
        int e = WEXITSTATUS(status);
        o->code = e == EXIT_PASS ? 0 : e == EXIT_FAIL ? 1 : e == EXIT_INFO ? 3 : 2;
    } else {
        o->code = 1;
        snprintf(o->msg, sizeof o->msg, "abnormal exit status %d (sanitizer report or abort)", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
    }
    /* print child diagnostics, extract @@RESULT message */
    if (buf) {
        for (line = strtok_r(buf, "\n", &save); line; line = strtok_r(NULL, "\n", &save)) {
            if (strncmp(line, "@@RESULT ", 9) == 0) {
                const char *m = strchr(line + 9, ' ');
                if (m && !o->msg[0]) snprintf(o->msg, sizeof o->msg, "%s", m + 1);
                continue;
            }
            fprintf(diag_out, "%s%s\n", line[0] == '#' ? "" : "# ", line);
        }
    }
    free(buf);
}

int main(int argc, char **argv) {
    const ns_ops *ops = ns_plugin_ops();
    char **files = NULL;
    size_t nfiles = 0, i;
    int verbose = 0, nofork = 0, dry = 0, selftest = 0, npass = 0, nfail = 0, nskip = 0, ninfo = 0, nnotes = 0, a;
    const char *dir = NULL;
    for (a = 1; a < argc; a++) {
        if (strcmp(argv[a], "-v") == 0) verbose = 1;
        else if (strcmp(argv[a], "--no-fork") == 0) nofork = 1;
        else if (strcmp(argv[a], "--check") == 0) dry = 1;
        else if (strcmp(argv[a], "--selftest") == 0) selftest = 1;
        else if (strcmp(argv[a], "-d") == 0 && a + 1 < argc) dir = argv[++a];
        else if (argv[a][0] == '-') { fprintf(stderr, "usage: nct_run [-v] [--no-fork] [--check] [--selftest] [-d scriptdir] [script.nct ...]\n"); return 2; }
        else { files = realloc(files, (nfiles + 1) * sizeof *files); { size_t L_ = strlen(argv[a]) + 1; files[nfiles] = malloc(L_); memcpy(files[nfiles], argv[a], L_); nfiles++; } }
    }
    if (selftest) return nct_selftest();
    if (!ops || ops->abi_version != NS_ABI_VERSION || !ops->create || !ops->destroy || !ops->rx_frame || !ops->tx_frame || !ops->tick) {
        fprintf(stderr, "plug-in is missing required operations or has a wrong ABI version\n");
        return 2;
    }
    if (dir) {
        DIR *d = opendir(dir);
        struct dirent *e;
        if (!d) { fprintf(stderr, "cannot open %s\n", dir); return 2; }
        while ((e = readdir(d)) != NULL) {
            size_t L = strlen(e->d_name);
            if (L > 4 && strcmp(e->d_name + L - 4, ".nct") == 0) {
                char *p = malloc(strlen(dir) + L + 2);
                sprintf(p, "%s/%s", dir, e->d_name);
                files = realloc(files, (nfiles + 1) * sizeof *files);
                files[nfiles++] = p;
            }
        }
        closedir(d);
        qsort(files, nfiles, sizeof *files, cmp_str);
    }
    if (nfiles == 0) { fprintf(stderr, "no scripts\n"); return 2; }
    printf("TAP version 13\n1..%zu\n# plug-in: %s%s\n", nfiles, ops->name ? ops->name : "?", dry ? " (syntax check only)" : "");
    for (i = 0; i < nfiles; i++) {
        outcome o;
        const char *nm = base(files[i]);
        /* run first, buffer diagnostics through a temp stream so the result line comes first */
        FILE *tmp = tmpfile();
        run_isolated(ops, files[i], verbose, dry, nofork, &o, tmp ? tmp : stdout);
        if (o.code == 0) { printf("ok %zu - %s\n", i + 1, nm); npass++; }
        else if (o.code == 3) { printf("ok %zu - %s # INFO %s\n", i + 1, nm, o.msg); ninfo++; }
        else if (o.code == 2) { printf("ok %zu - %s # SKIP %s\n", i + 1, nm, o.msg[0] ? o.msg : "skipped"); nskip++; }
        else { printf("not ok %zu - %s # FAIL %s\n", i + 1, nm, o.msg); nfail++; }
        if (tmp) {
            char b[1024];
            rewind(tmp);
            while (fgets(b, sizeof b, tmp)) { if (strncmp(b, "# INFO ", 7) == 0) nnotes++; fputs(b, stdout); }
            fclose(tmp);
        }
        fflush(stdout);
    }
    printf("# summary: %d pass, %d fail, %d skip, %d info (of %zu) -- %s; %d INFO line(s) in total\n", npass, nfail, nskip, ninfo, nfiles, ops->name ? ops->name : "?", nnotes);
    for (i = 0; i < nfiles; i++) free(files[i]);
    free(files);
    return nfail ? 1 : 0;
}
