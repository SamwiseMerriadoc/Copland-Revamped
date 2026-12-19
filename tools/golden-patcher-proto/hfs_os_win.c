/* SPDX-License-Identifier: GPL-2.0-or-later
 * hfs_os_win.c — Golden Patcher PROTOTYPE: file access for GNU libhfs on Windows.
 *
 * libhfs keeps its system-dependent part in one file, os.c, and ships only a Unix one (os/unix.c).
 * This is the Windows one: the same six functions with the same results. fetch_libhfs.sh copies it
 * into the libhfs sources as os.c. Differences from the Unix file: the image is opened in binary
 * mode with 64-bit offsets, and there is no lock (the patcher is the only user of its work folder).
 */
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <share.h>
#include <stdint.h>
#include <windows.h>
#undef ERROR /* a Windows constant; libhfs has its own ERROR() */

#include "libhfs.h"
#include "os.h"

/* NAME: os->open(); open a new descriptor from the given path and mode */
int os_open(void **priv, const char *path, int mode)
{
    int fd = _sopen(path, (mode == HFS_MODE_RDONLY ? _O_RDONLY : _O_RDWR) | _O_BINARY, _SH_DENYNO);
    if (fd == -1)
        ERROR(errno, "error opening medium");
    *priv = (void *)(intptr_t)fd;
    return 0;
fail:
    return -1;
}

/* NAME: os->close(); close an open descriptor */
int os_close(void **priv)
{
    int fd = (int)(intptr_t)*priv;
    *priv = (void *)(intptr_t)-1;
    if (_close(fd) == -1)
        ERROR(errno, "error closing medium");
    return 0;
fail:
    return -1;
}

/* NAME: os->same(); return 1 iff path is the same file as the open descriptor */
int os_same(void **priv, const char *path)
{
    int fd = (int)(intptr_t)*priv;
    BY_HANDLE_FILE_INFORMATION a, b;
    HANDLE ha = (HANDLE)_get_osfhandle(fd), hb;
    BOOL ok;
    hb = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
                     FILE_FLAG_BACKUP_SEMANTICS, NULL);
    if (ha == INVALID_HANDLE_VALUE || hb == INVALID_HANDLE_VALUE) {
        if (hb != INVALID_HANDLE_VALUE)
            CloseHandle(hb);
        ERROR(ENOENT, "can't get path information");
    }
    ok = GetFileInformationByHandle(ha, &a) && GetFileInformationByHandle(hb, &b);
    CloseHandle(hb);
    if (!ok)
        ERROR(EIO, "can't get path information");
    return a.dwVolumeSerialNumber == b.dwVolumeSerialNumber && a.nFileIndexHigh == b.nFileIndexHigh &&
           a.nFileIndexLow == b.nFileIndexLow;
fail:
    return -1;
}

/* NAME: os->seek(); set a descriptor's seek pointer (offset in blocks) */
unsigned long os_seek(void **priv, unsigned long offset)
{
    int fd = (int)(intptr_t)*priv;
    __int64 result;
    /* offset == -1 special; seek to last block of device */
    if (offset == (unsigned long)-1)
        result = _lseeki64(fd, 0, SEEK_END);
    else
        result = _lseeki64(fd, (__int64)offset << HFS_BLOCKSZ_BITS, SEEK_SET);
    if (result == -1)
        ERROR(errno, "error seeking medium");
    return (unsigned long)(result >> HFS_BLOCKSZ_BITS);
fail:
    return -1;
}

/* NAME: os->read(); read blocks from an open descriptor */
unsigned long os_read(void **priv, void *buf, unsigned long len)
{
    int fd = (int)(intptr_t)*priv;
    int result = _read(fd, buf, (unsigned int)(len << HFS_BLOCKSZ_BITS));
    if (result == -1)
        ERROR(errno, "error reading from medium");
    return (unsigned long)result >> HFS_BLOCKSZ_BITS;
fail:
    return -1;
}

/* NAME: os->write(); write blocks to an open descriptor */
unsigned long os_write(void **priv, const void *buf, unsigned long len)
{
    int fd = (int)(intptr_t)*priv;
    int result = _write(fd, buf, (unsigned int)(len << HFS_BLOCKSZ_BITS));
    if (result == -1)
        ERROR(errno, "error writing to medium");
    return (unsigned long)result >> HFS_BLOCKSZ_BITS;
fail:
    return -1;
}
