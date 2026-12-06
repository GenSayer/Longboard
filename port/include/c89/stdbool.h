/*
 * stdbool.h for C89 compilers (MSVC 4.x - 11.0, and the gcc lint run).
 *
 * bool is unsigned char, as in MacSurf.  This is NOT a C99 _Bool: storing
 * a value converts by truncation, not by != 0, so
 *
 *     bool b = flags & 0x100;     -- b is 0, not 1
 *
 * silently goes wrong.  Such assignments have to be written as
 * (flags & 0x100) != 0.  Phase 1 audits the libraries for them.
 */

#ifndef NS_C89_STDBOOL_H
#define NS_C89_STDBOOL_H

#ifndef __cplusplus

typedef unsigned char ns_bool;

#define bool ns_bool
#define true 1
#define false 0
#define __bool_true_false_are_defined 1

#endif

#endif /* NS_C89_STDBOOL_H */
