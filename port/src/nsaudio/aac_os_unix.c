/*
 * aac_os_unix.c - AAC through the system's libfaad, found with dlopen at
 * run time (NetSurf legacy-Windows port; built with NSAUDIO_AAC_OS on
 * anything but Windows, see nsaac.h).  Linux distributions and the BSDs
 * package FAAD2 as libfaad.so.2; on macOS it is libfaad.2.dylib from
 * Homebrew or MacPorts.  Nothing is linked, so the program runs the same
 * without it, only without AAC.
 *
 * A native macOS backend (AudioToolbox's AudioConverter, which every Mac
 * has) belongs beside this one once the port reaches macOS; until then
 * macOS uses this file too.
 */

#if defined(NSAUDIO_AAC_OS) && !defined(_WIN32)

#include <stddef.h>
#include <dlfcn.h>

#include "aac_faad.h"

static struct faad_api faad_sys;
static int faad_state; /* 0 not tried, 1 found, -1 not there */

static const char *const faad_names[] = {
	"libfaad.so.2", "libfaad.so", "libfaad.2.dylib",
	"/opt/homebrew/lib/libfaad.2.dylib", "/usr/local/lib/libfaad.2.dylib",
	"/opt/local/lib/libfaad.2.dylib", NULL
};

/* dlsym gives a data pointer; going through a union keeps C89 quiet */
static void (*sym(void *lib, const char *name))(void)
{
	union { void *p; void (*f)(void); } u;
	u.p = dlsym(lib, name);
	return u.f;
}

static int unix_available(void)
{
	void *lib = NULL;
	int i;

	if (faad_state != 0)
		return faad_state > 0;
	faad_state = -1;
	for (i = 0; lib == NULL && faad_names[i] != NULL; i++)
		lib = dlopen(faad_names[i], RTLD_NOW | RTLD_LOCAL);
	if (lib == NULL)
		return 0;
	faad_sys.open = (void *(*)(void))sym(lib, "NeAACDecOpen");
	faad_sys.get_config = (struct faad_config *(*)(void *))
		sym(lib, "NeAACDecGetCurrentConfiguration");
	faad_sys.set_config = (unsigned char (*)(void *, struct faad_config *))
		sym(lib, "NeAACDecSetConfiguration");
	faad_sys.init2 = (char (*)(void *, unsigned char *, unsigned long,
		unsigned long *, unsigned char *))sym(lib, "NeAACDecInit2");
	faad_sys.decode = (void *(*)(void *, struct faad_frame_info *,
		unsigned char *, unsigned long))sym(lib, "NeAACDecDecode");
	faad_sys.close = (void (*)(void *))sym(lib, "NeAACDecClose");
	if (faad_sys.open == NULL || faad_sys.get_config == NULL ||
	    faad_sys.set_config == NULL || faad_sys.init2 == NULL ||
	    faad_sys.decode == NULL || faad_sys.close == NULL) {
		dlclose(lib);
		return 0;
	}
	faad_state = 1;
	return 1;
}

static void *unix_open(const unsigned char *asc, size_t asc_len,
		unsigned long rate, int channels)
{
	(void)rate;
	(void)channels;
	if (!unix_available())
		return NULL;
	/* the system's library decodes whatever profiles it was built with */
	return faad_be_open(&faad_sys, 0, asc, asc_len);
}

const struct nsaac_backend nsaac_os_backend = {
	"libfaad (system)", unix_available, unix_open, faad_be_decode,
	faad_be_reset, faad_be_close
};

#else

typedef int aac_os_unix_unused;

#endif
