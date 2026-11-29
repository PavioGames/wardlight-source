/* Wardlight on Windows: paths are UTF-8 throughout the game (SDL gives them
 * so), but the C library's fopen and the like read them in the machine's
 * old code page, so a folder with an accent or a c-cedilla in its name (a
 * user called "Joao" with a tilde, say) could not be opened: the world was
 * never saved nor opened, and began anew each time. These take the UTF-8
 * path to the wide functions Windows has for every letter. Included where
 * files are opened (sim.c, platform_sdl.c), after the C headers. */
#ifndef WARDLIGHT_WIN_PATHS_H
#define WARDLIGHT_WIN_PATHS_H
#ifdef _WIN32
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <io.h>
#include <direct.h>
#include <wchar.h>
#include <dirent.h>
#include <sys/stat.h>
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#undef near
#undef far

#define WIN_PATH_MOST 4096
/* [s] as UTF-16 in [out] (room for [room]). Returns 0 when it is not UTF-8 or too long. */
static int win_wide(const char* s, wchar_t* out, int room) {
    return s && MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, s, -1, out, room) > 0;
}
static FILE* win_fopen(const char* path, const char* mode) {
    static wchar_t wp[WIN_PATH_MOST];
    wchar_t wm[16];
    if (!win_wide(path, wp, WIN_PATH_MOST) || !win_wide(mode, wm, 16)) return NULL;
    return _wfopen(wp, wm);
}
static int win_unlink(const char* path) {
    static wchar_t wp[WIN_PATH_MOST];
    return win_wide(path, wp, WIN_PATH_MOST) ? _wunlink(wp) : -1;
}
static int win_remove(const char* path) {
    static wchar_t wp[WIN_PATH_MOST];
    return win_wide(path, wp, WIN_PATH_MOST) ? _wremove(wp) : -1;
}
static int win_access(const char* path, int mode) {
    static wchar_t wp[WIN_PATH_MOST];
    return win_wide(path, wp, WIN_PATH_MOST) ? _waccess(wp, mode) : -1;
}
static int win_mkdir(const char* path) {
    static wchar_t wp[WIN_PATH_MOST];
    return win_wide(path, wp, WIN_PATH_MOST) ? _wmkdir(wp) : -1;
}
static int win_rmdir(const char* path) {
    static wchar_t wp[WIN_PATH_MOST];
    return win_wide(path, wp, WIN_PATH_MOST) ? _wrmdir(wp) : -1;
}
/* rename() does not replace a file on Windows: this does. */
static int replace_file(const char* from, const char* to) {
    static wchar_t wf[WIN_PATH_MOST], wt[WIN_PATH_MOST];
    if (!win_wide(from, wf, WIN_PATH_MOST) || !win_wide(to, wt, WIN_PATH_MOST)) return -1;
    return MoveFileExW(wf, wt, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) ? 0 : -1;
}
/* A folder's entries, their names as UTF-8 (the mods, the texture packs). */
typedef struct {
    _WDIR* d;
    struct dirent e;
} WinDir;
static WinDir* win_opendir(const char* path) {
    static wchar_t wp[WIN_PATH_MOST];
    if (!win_wide(path, wp, WIN_PATH_MOST)) return NULL;
    _WDIR* d = _wopendir(wp);
    if (!d) return NULL;
    WinDir* w = calloc(1, sizeof *w);
    if (!w) {
        _wclosedir(d);
        return NULL;
    }
    w->d = d;
    return w;
}
static struct dirent* win_readdir(WinDir* w) {
    for (struct _wdirent* we; (we = _wreaddir(w->d));)
        if (WideCharToMultiByte(CP_UTF8, 0, we->d_name, -1, w->e.d_name, (int)sizeof w->e.d_name, NULL, NULL) > 0)
            return &w->e; /* (a name too long for d_name is passed over) */
    return NULL;
}
static int win_closedir(WinDir* w) {
    int r = _wclosedir(w->d);
    free(w);
    return r;
}
static int win_stat(const char* path, struct stat* st) {
    static wchar_t wp[WIN_PATH_MOST];
    struct _stat64 ws;
    if (!win_wide(path, wp, WIN_PATH_MOST) || _wstat64(wp, &ws) != 0) return -1;
    memset(st, 0, sizeof *st);
    st->st_mode = ws.st_mode;
    st->st_size = (off_t)ws.st_size;
    st->st_mtime = (time_t)ws.st_mtime;
    return 0;
}
#define DIR WinDir
#define opendir(path) win_opendir(path)
#define readdir(d) win_readdir(d)
#define closedir(d) win_closedir(d)
#define stat(path, st) win_stat(path, st)
#define fopen(path, mode) win_fopen(path, mode)
#define unlink(path) win_unlink(path)
#define remove(path) win_remove(path)
#define access(path, mode) win_access(path, mode)
#define rmdir(path) win_rmdir(path)
#endif
#endif
