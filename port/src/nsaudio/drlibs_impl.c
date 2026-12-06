/*
 * drlibs_impl.c - builds dr_wav and dr_flac (avlibs/dr_libs, David Reid,
 * public domain or MIT-0; see CREDITS.md) for lbaudio.dll.  They are
 * single-header libraries: this file holds their implementations,
 * nsaudio.c includes the same headers for the declarations.
 *
 * No stdio (the DLL decodes from memory), no wide-character file names, no
 * SIMD (C only, as for every decoder in the port), and no encoder half of
 * dr_wav that the port would use.
 */

#define DR_WAV_NO_STDIO
#define DR_WAV_NO_WCHAR
#define DR_WAV_NO_SIMD
#define DR_FLAC_NO_STDIO
#define DR_FLAC_NO_WCHAR
#define DR_FLAC_NO_SIMD

#define DR_WAV_IMPLEMENTATION
#include "dr_wav.h"

#define DR_FLAC_IMPLEMENTATION
#include "dr_flac.h"
