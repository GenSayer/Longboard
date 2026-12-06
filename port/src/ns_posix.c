/*
 * ns_posix.c - the POSIX pieces MSVC lacks, for port/include/posix:
 * opendir/readdir/closedir.  Strict C89; Win32 calls available on
 * Windows 95 and NT 3.51.
 */

#ifdef _WIN32

#include <stdlib.h>
#include <string.h>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include "ns_systime.h"	/* port: GetSystemTimeAsFileTime looked up at run time */

#include "posix/dirent.h"
#include "posix/sys/time.h"

struct ns_dir {
	HANDLE find;
	WIN32_FIND_DATAA data;
	int have_entry;		/* data holds an entry not yet returned */
	struct dirent ent;
};

DIR *opendir(const char *path)
{
	size_t len;
	char *pattern;
	DIR *dir;

	if (path == NULL || *path == '\0')
		return NULL;
	len = strlen(path);
	pattern = malloc(len + 3);
	if (pattern == NULL)
		return NULL;
	memcpy(pattern, path, len);
	/* path\* (or path* when it already ends in a separator) */
	if (path[len - 1] != '\\' && path[len - 1] != '/')
		pattern[len++] = '\\';
	pattern[len++] = '*';
	pattern[len] = '\0';

	dir = malloc(sizeof(*dir));
	if (dir == NULL) {
		free(pattern);
		return NULL;
	}
	dir->find = FindFirstFileA(pattern, &dir->data);
	free(pattern);
	if (dir->find == INVALID_HANDLE_VALUE) {
		free(dir);
		return NULL;
	}
	dir->have_entry = 1;
	return dir;
}

struct dirent *readdir(DIR *dir)
{
	if (dir == NULL)
		return NULL;
	if (!dir->have_entry) {
		if (!FindNextFileA(dir->find, &dir->data))
			return NULL;
	}
	dir->have_entry = 0;
	strncpy(dir->ent.d_name, dir->data.cFileName,
			sizeof(dir->ent.d_name) - 1);
	dir->ent.d_name[sizeof(dir->ent.d_name) - 1] = '\0';
	return &dir->ent;
}

int closedir(DIR *dir)
{
	if (dir == NULL)
		return -1;
	FindClose(dir->find);
	free(dir);
	return 0;
}

/* gettimeofday: FILETIME counts 100 ns units since 1601-01-01; the Unix
 * epoch is 11644473600 s later.  The two 32-bit halves are combined in a
 * double, which avoids MSVC 4.x's unsigned 64-bit to double conversion
 * (C2520); the count (~1.3e17) is past double's 2^53, so the result can
 * be off by a couple of microseconds, which NetSurf's timing doesn't
 * notice. */
int gettimeofday(struct timeval *tv, struct timezone *tz)
{
	FILETIME ft;
	double t;
	double secs;

	(void)tz;
	if (tv == NULL)
		return 0;
	GetSystemTimeAsFileTime(&ft);
	t = (double)ft.dwHighDateTime * 4294967296.0 +
			(double)ft.dwLowDateTime;
	t = t / 10.0 - 11644473600.0 * 1000000.0;	/* microseconds */
	secs = (double)(long)(t / 1000000.0);
	tv->tv_sec = (long)secs;
	tv->tv_usec = (long)(t - secs * 1000000.0);
	return 0;
}

#else

/* not Windows: the C library has the real ones; keep the unit non-empty */
typedef int ns_posix_unused;

#endif /* _WIN32 */
