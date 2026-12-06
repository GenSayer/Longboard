/*
 * sys/time.h for MSVC, which never ships one: struct timeval and
 * gettimeofday() (port/src/ns_posix.c, on GetSystemTimeAsFileTime).
 *
 * struct timeval comes from winsock.h, which defines it without a guard
 * (Visual C++ 4.x/6), so defining it here as well would clash in any file
 * that also uses Winsock.  WIN32_LEAN_AND_MEAN keeps windows.h small.
 */

#ifndef NS_POSIX_SYS_TIME_H
#define NS_POSIX_SYS_TIME_H

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock.h>

struct timezone;

int gettimeofday(struct timeval *tv, struct timezone *tz);

#endif /* NS_POSIX_SYS_TIME_H */
