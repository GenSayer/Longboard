/*
 * nsdll.h - finding and loading the port's codec DLLs (NetSurf
 * legacy-Windows port)
 *
 * The image decoders that are not needed for most pages (AVIF, JPEG XL,
 * WebP) live in DLLs next to netsurf.exe: lbavif.dll, lbjxl.dll and
 * lbwebp.dll.  At startup the handlers only check that the file is there
 * (so the type can be registered and advertised); the DLL is loaded the
 * first time an image of that type is decoded, and stays loaded.  A DLL
 * is only ever loaded by full path from netsurf.exe's own directory,
 * never from the search path, so a stray copy elsewhere is not picked up.
 *
 * Each DLL has its own static C library: the interfaces pass no
 * allocations across, the caller owns every buffer.
 *
 * With NS_STATIC_CODECS defined (build.cmd ... static) the decoders are
 * linked into netsurf.exe instead and the handlers call them directly.
 */

#ifndef NSDLL_H
#define NSDLL_H

/* nonzero if name (e.g. "lbavif.dll") is in netsurf.exe's directory */
int nsdll_present(const char *name);

/* loads name from netsurf.exe's directory; NULL on failure */
void *nsdll_load(const char *name);

/* looks a function up in a DLL from nsdll_load; NULL if missing */
void (*nsdll_sym(void *dll, const char *sym))(void);

/* unloads a DLL from nsdll_load (when its version check fails) */
void nsdll_unload(void *dll);

#endif
