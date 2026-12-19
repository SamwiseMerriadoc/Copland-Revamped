/* SPDX-License-Identifier: GPL-2.0-or-later
 * gp_win.h — Golden Patcher PROTOTYPE, Windows only: the POSIX calls gp_core.c uses that Windows
 * lacks, written with the Win32 API (gp_win.c). File names are UTF-8 on both sides: the program's
 * manifest (gp_win.manifest) makes UTF-8 the code page of the C library's narrow calls.
 */
#ifndef GP_WIN_H
#define GP_WIN_H
#ifdef _WIN32

#include <stddef.h>

/* realpath(): the full path of an existing file or folder; NULL when it does not exist */
char *gp_win_realpath(const char *path, char *resolved, size_t n);
/* mkdtemp(): replace the template's trailing XXXXXX and make the folder; NULL on failure */
char *gp_win_mkdtemp(char *tmpl);
/* rename() as POSIX has it: an existing target file is replaced */
int gp_win_rename(const char *from, const char *to);
/* remove a folder with everything in it (links are removed, not followed) */
int gp_win_remove_tree(const char *path);
/* the full path of this program's own file; 0 on success */
int gp_win_self_exe(char *out, size_t outn);
/* the user's name, the computer's name and the user's home folder (each "" when unknown) */
void gp_win_names(char *user, size_t usern, char *host, size_t hostn, char *home, size_t homen);
/* 1 when a program of this name can be started (a path, or a name looked up as Windows does) */
int gp_win_in_path(const char *name);

/* Start a program and wait for it. Its standard output (and its error output when with_stderr is
 * not 0) arrives piece by piece in sink(). Returns the program's exit code, or -2 when it could
 * not be started (why[] then says why). */
typedef void (*gp_win_sink)(void *ud, const char *data, size_t n);
int gp_win_run(char *const argv[], int with_stderr, gp_win_sink sink, void *ud, char *why, size_t whyn);

#endif /* _WIN32 */
#endif
