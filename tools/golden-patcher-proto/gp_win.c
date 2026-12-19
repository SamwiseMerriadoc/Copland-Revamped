/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_win.c — Golden Patcher PROTOTYPE, Windows only (see gp_win.h). On other systems this file
 * compiles to nothing.
 */
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "gp_win.h"

/* ---- UTF-8 <-> UTF-16 (malloc'ed; NULL on failure) ---- */
static wchar_t *to_w(const char *s)
{
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, NULL, 0);
    wchar_t *w = n > 0 ? malloc((size_t)n * sizeof *w) : NULL;
    if (w && MultiByteToWideChar(CP_UTF8, 0, s, -1, w, n) <= 0) {
        free(w);
        w = NULL;
    }
    return w;
}

/* 0 on success; fails when the text does not fit */
static int from_w(const wchar_t *w, char *out, size_t outn)
{
    int n;
    if (!outn)
        return -1;
    n = WideCharToMultiByte(CP_UTF8, 0, w, -1, out, (int)outn, NULL, NULL);
    if (n <= 0) {
        out[0] = 0;
        return -1;
    }
    return 0;
}

char *gp_win_realpath(const char *path, char *resolved, size_t n)
{
    wchar_t *w = to_w(path), full[1024];
    DWORD k;
    char *r = NULL;
    if (!w)
        return NULL;
    k = GetFullPathNameW(w, 1024, full, NULL);
    if (k > 0 && k < 1024 && GetFileAttributesW(full) != INVALID_FILE_ATTRIBUTES && from_w(full, resolved, n) == 0)
        r = resolved;
    free(w);
    return r;
}

char *gp_win_mkdtemp(char *tmpl)
{
    static const char set[] = "abcdefghijklmnopqrstuvwxyz0123456789";
    size_t n = strlen(tmpl);
    int tries, i;
    LARGE_INTEGER t;
    unsigned long long seed;
    if (n < 6 || strcmp(tmpl + n - 6, "XXXXXX") != 0)
        return NULL;
    QueryPerformanceCounter(&t);
    seed = (unsigned long long)t.QuadPart ^ ((unsigned long long)GetCurrentProcessId() << 32) ^ GetTickCount();
    for (tries = 0; tries < 200; tries++) {
        wchar_t *w;
        BOOL ok;
        for (i = 0; i < 6; i++) {
            seed = seed * 6364136223846793005ULL + 1442695040888963407ULL;
            tmpl[n - 6 + (size_t)i] = set[(seed >> 33) % 36];
        }
        w = to_w(tmpl);
        if (!w)
            return NULL;
        ok = CreateDirectoryW(w, NULL);
        free(w);
        if (ok)
            return tmpl;
        if (GetLastError() != ERROR_ALREADY_EXISTS)
            return NULL;
    }
    return NULL;
}

int gp_win_rename(const char *from, const char *to)
{
    wchar_t *a = to_w(from), *b = to_w(to);
    int rc = a && b && MoveFileExW(a, b, MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED) ? 0 : -1;
    free(a);
    free(b);
    return rc;
}

static int remove_tree_w(const wchar_t *dir)
{
    WIN32_FIND_DATAW fd;
    HANDLE h;
    size_t n = wcslen(dir);
    wchar_t *pat = malloc((n + 3) * sizeof *pat);
    int rc = 0;
    if (!pat)
        return -1;
    memcpy(pat, dir, n * sizeof *pat);
    memcpy(pat + n, L"\\*", 3 * sizeof *pat);
    h = FindFirstFileW(pat, &fd);
    free(pat);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            wchar_t *p;
            size_t k = wcslen(fd.cFileName);
            if (!wcscmp(fd.cFileName, L".") || !wcscmp(fd.cFileName, L".."))
                continue;
            p = malloc((n + k + 2) * sizeof *p);
            if (!p) {
                rc = -1;
                break;
            }
            memcpy(p, dir, n * sizeof *p);
            p[n] = L'\\';
            memcpy(p + n + 1, fd.cFileName, (k + 1) * sizeof *p);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_READONLY)
                SetFileAttributesW(p, fd.dwFileAttributes & ~(DWORD)FILE_ATTRIBUTE_READONLY);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
                if (fd.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) { /* a link: remove it, do not follow it */
                    if (!RemoveDirectoryW(p))
                        rc = -1;
                } else if (remove_tree_w(p) != 0) {
                    rc = -1;
                }
            } else if (!DeleteFileW(p)) {
                rc = -1;
            }
            free(p);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!RemoveDirectoryW(dir))
        rc = -1;
    return rc;
}

int gp_win_remove_tree(const char *path)
{
    wchar_t *w = to_w(path);
    int rc = w ? remove_tree_w(w) : -1;
    free(w);
    return rc;
}

int gp_win_self_exe(char *out, size_t outn)
{
    wchar_t w[1024];
    DWORD k = GetModuleFileNameW(NULL, w, 1024);
    if (k == 0 || k >= 1024)
        return -1;
    return from_w(w, out, outn);
}

void gp_win_names(char *user, size_t usern, char *host, size_t hostn, char *home, size_t homen)
{
    wchar_t w[512];
    DWORD k;
    user[0] = host[0] = home[0] = 0;
    k = GetEnvironmentVariableW(L"USERNAME", w, 512);
    if (k > 0 && k < 512)
        from_w(w, user, usern);
    k = 512;
    if (GetComputerNameW(w, &k))
        from_w(w, host, hostn);
    k = GetEnvironmentVariableW(L"USERPROFILE", w, 512);
    if (k > 0 && k < 512)
        from_w(w, home, homen);
}

int gp_win_in_path(const char *name)
{
    wchar_t *w = to_w(name), found[1024];
    int ok = 0;
    if (!w)
        return 0;
    if (strpbrk(name, "/\\:")) { /* a path: the file itself, or with .exe */
        size_t n = wcslen(w);
        wchar_t *e = malloc((n + 5) * sizeof *e);
        ok = GetFileAttributesW(w) != INVALID_FILE_ATTRIBUTES;
        if (!ok && e) {
            memcpy(e, w, n * sizeof *e);
            memcpy(e + n, L".exe", 5 * sizeof *e);
            ok = GetFileAttributesW(e) != INVALID_FILE_ATTRIBUTES;
        }
        free(e);
    } else {
        ok = SearchPathW(NULL, w, L".exe", 1024, found, NULL) > 0;
    }
    free(w);
    return ok;
}

/* ---- starting a program ---- */
typedef struct {
    wchar_t *p;
    size_t n, cap;
} wbuf;

static int wb_put(wbuf *b, wchar_t c)
{
    if (b->n + 1 >= b->cap) {
        size_t cap = b->cap ? b->cap * 2 : 256;
        wchar_t *p = realloc(b->p, cap * sizeof *p);
        if (!p)
            return -1;
        b->p = p;
        b->cap = cap;
    }
    b->p[b->n++] = c;
    b->p[b->n] = 0;
    return 0;
}

/* One argument, quoted the way the Microsoft C library takes a command line apart again:
 * backslashes count only before a quotation mark, where each is doubled. */
static int wb_arg(wbuf *b, const wchar_t *a)
{
    const wchar_t *c;
    int rc = 0;
    if (b->n)
        rc |= wb_put(b, L' ');
    if (a[0] && !wcspbrk(a, L" \t\n\v\"")) {
        for (c = a; *c; c++)
            rc |= wb_put(b, *c);
        return rc;
    }
    rc |= wb_put(b, L'"');
    for (c = a;; c++) {
        size_t slashes = 0, i;
        while (*c == L'\\') {
            c++;
            slashes++;
        }
        if (!*c) { /* the closing quotation mark follows: double them */
            for (i = 0; i < slashes * 2; i++)
                rc |= wb_put(b, L'\\');
            break;
        }
        if (*c == L'"') { /* double them, then one more for the mark itself */
            for (i = 0; i < slashes * 2 + 1; i++)
                rc |= wb_put(b, L'\\');
        } else {
            for (i = 0; i < slashes; i++)
                rc |= wb_put(b, L'\\');
        }
        rc |= wb_put(b, *c);
    }
    rc |= wb_put(b, L'"');
    return rc;
}

static void why_last(char *why, size_t whyn)
{
    wchar_t w[512];
    DWORD e = GetLastError();
    if (!whyn)
        return;
    why[0] = 0;
    if (FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS, NULL, e, 0, w, 512, NULL) > 0) {
        size_t n;
        from_w(w, why, whyn);
        n = strlen(why);
        while (n && (why[n - 1] == '\n' || why[n - 1] == '\r' || why[n - 1] == ' ' || why[n - 1] == '.'))
            why[--n] = 0;
    }
    if (!why[0])
        snprintf(why, whyn, "Windows error %lu", (unsigned long)e);
}

int gp_win_run(char *const argv[], int with_stderr, gp_win_sink sink, void *ud, char *why, size_t whyn)
{
    SECURITY_ATTRIBUTES sa;
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    HANDLE rd = NULL, wr = NULL, nul = INVALID_HANDLE_VALUE;
    wbuf cmd = {0};
    char buf[4096];
    DWORD k, code = 0;
    int i, rc = -2, bad = 0;

    if (whyn)
        why[0] = 0;
    for (i = 0; argv[i]; i++) {
        wchar_t *w = to_w(argv[i]);
        if (!w || wb_arg(&cmd, w) != 0)
            bad = 1;
        free(w);
    }
    if (bad || !cmd.p) {
        snprintf(why, whyn, "out of memory");
        free(cmd.p);
        return -2;
    }
    memset(&sa, 0, sizeof sa);
    sa.nLength = sizeof sa;
    sa.bInheritHandle = TRUE;
    if (!CreatePipe(&rd, &wr, &sa, 0)) {
        why_last(why, whyn);
        free(cmd.p);
        return -2;
    }
    SetHandleInformation(rd, HANDLE_FLAG_INHERIT, 0); /* the reading end stays here */
    nul = CreateFileW(L"NUL", GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &sa, OPEN_EXISTING, 0,
                      NULL);
    memset(&si, 0, sizeof si);
    si.cb = sizeof si;
    si.dwFlags = STARTF_USESTDHANDLES;
    si.hStdInput = nul;
    si.hStdOutput = wr;
    si.hStdError = with_stderr ? wr : nul;
    memset(&pi, 0, sizeof pi);
    if (!CreateProcessW(NULL, cmd.p, NULL, NULL, TRUE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) {
        why_last(why, whyn);
        CloseHandle(rd);
        CloseHandle(wr);
        if (nul != INVALID_HANDLE_VALUE)
            CloseHandle(nul);
        free(cmd.p);
        return -2;
    }
    CloseHandle(wr); /* or the pipe would never report its end */
    if (nul != INVALID_HANDLE_VALUE)
        CloseHandle(nul);
    while (ReadFile(rd, buf, sizeof buf, &k, NULL) && k > 0)
        if (sink)
            sink(ud, buf, k);
    CloseHandle(rd);
    WaitForSingleObject(pi.hProcess, INFINITE);
    if (GetExitCodeProcess(pi.hProcess, &code))
        rc = (int)code;
    else
        rc = -1;
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    free(cmd.p);
    return rc;
}

#else
typedef int gp_win_not_used; /* ISO C wants something in every file */
#endif /* _WIN32 */
