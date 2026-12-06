/*
 * dirent.h for MSVC, which never ships one: opendir/readdir/closedir on
 * FindFirstFileA/FindNextFileA (Windows 95 and NT 3.51 on).  On the
 * include path for every MSVC build; implemented in port/src/ns_posix.c.
 *
 * Only d_name is provided, which is all NetSurf reads.  Names are in the
 * ANSI code page, as FindFirstFileA returns them.
 */

#ifndef NS_POSIX_DIRENT_H
#define NS_POSIX_DIRENT_H

#define NS_DIRENT_NAME_MAX 260 /* MAX_PATH, without windows.h */

struct dirent {
	char d_name[NS_DIRENT_NAME_MAX];
};

typedef struct ns_dir DIR;

DIR *opendir(const char *path);
struct dirent *readdir(DIR *dir);
int closedir(DIR *dir);

#endif /* NS_POSIX_DIRENT_H */
