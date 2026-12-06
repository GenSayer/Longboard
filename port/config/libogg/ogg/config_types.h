/*
 * config_types.h for libogg (NetSurf legacy-Windows port).  libogg's
 * configure writes this from config_types.h.in; os_types.h only reads it
 * on systems other than Windows (MSVC gets __int64 types there), which
 * here means the gcc reference build of the decoder tests.
 */
#ifndef __CONFIG_TYPES_H__
#define __CONFIG_TYPES_H__

#include <stdint.h>

typedef int16_t ogg_int16_t;
typedef uint16_t ogg_uint16_t;
typedef int32_t ogg_int32_t;
typedef uint32_t ogg_uint32_t;
typedef int64_t ogg_int64_t;
typedef uint64_t ogg_uint64_t;

#endif
