/*
 * unistd.h for MSVC, which never ships one.  On the include path for every
 * MSVC build (config.mak).
 *
 * The CRT already has read/write/lseek/close/unlink/access/getcwd under
 * their POSIX names (oldnames.lib, back to Visual C++ 2.x); this only pulls
 * in the headers that declare them and adds the few types and constants
 * POSIX code expects from unistd.h.
 */

#ifndef NS_POSIX_UNISTD_H
#define NS_POSIX_UNISTD_H

#include <sys/types.h>
#include <io.h>
#include <direct.h>
#include <process.h>
#include <stdlib.h>

#ifndef _SSIZE_T_DEFINED
#define _SSIZE_T_DEFINED
#ifdef _WIN64
typedef __int64 ssize_t;
#else
typedef int ssize_t;
#endif
#endif

#ifndef F_OK
#define F_OK 0
#endif
#ifndef W_OK
#define W_OK 2
#endif
#ifndef R_OK
#define R_OK 4
#endif

/* POSIX has these in unistd.h as well as stdio.h */
#ifndef SEEK_SET
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#endif

/* open()'s permission bits: MSVC's CRT knows only read and write */
#include <sys/stat.h>
#ifndef S_IRUSR
#define S_IRUSR _S_IREAD
#define S_IWUSR _S_IWRITE
#define S_IXUSR 0
#define S_IRWXU (S_IRUSR | S_IWUSR)
#define S_IRGRP 0
#define S_IWGRP 0
#define S_IXGRP 0
#define S_IRWXG 0
#define S_IROTH 0
#define S_IWOTH 0
#define S_IXOTH 0
#define S_IRWXO 0
#endif

/* ftruncate: the CRT's _chsize (io.h, included above); long-sized */
#ifndef ftruncate
#define ftruncate(fd, len) _chsize((fd), (long)(len))
#endif

#ifndef STDIN_FILENO
#define STDIN_FILENO 0
#define STDOUT_FILENO 1
#define STDERR_FILENO 2
#endif

#endif /* NS_POSIX_UNISTD_H */
