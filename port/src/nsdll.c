/*
 * nsdll.c - finding and loading the port's codec DLLs (NetSurf
 * legacy-Windows port); see port/include/nsdll.h.
 *
 * Only Win32 calls that Windows NT 3.51 and Windows 95 have.
 */

#include <string.h>
#include <windows.h>

#include "nsdll.h"

/* path of name in netsurf.exe's directory; 0 if it does not fit */
static int nsdll_path(const char *name, char *path, size_t size)
{
	DWORD n;
	char *slash;

	n = GetModuleFileNameA(NULL, path, (DWORD)size);
	if (n == 0 || n >= size)
		return 0;
	path[n] = '\0';
	slash = strrchr(path, '\\');
	if (slash == NULL)
		return 0;
	if ((size_t)(slash + 1 - path) + strlen(name) + 1 > size)
		return 0;
	strcpy(slash + 1, name);
	return 1;
}

int nsdll_present(const char *name)
{
	char path[MAX_PATH + 16];
	DWORD attr;

	if (!nsdll_path(name, path, sizeof path))
		return 0;
	attr = GetFileAttributesA(path);
	return attr != 0xFFFFFFFF && (attr & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

void *nsdll_load(const char *name)
{
	char path[MAX_PATH + 16];
	UINT olderr;
	HMODULE dll;

	if (!nsdll_path(name, path, sizeof path))
		return NULL;
	/* no "cannot find DLL" message box for a broken copy: the caller
	 * just goes without the format */
	olderr = SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
	dll = LoadLibraryA(path);
	SetErrorMode(olderr);
	return (void *)dll;
}

void (*nsdll_sym(void *dll, const char *sym))(void)
{
	if (dll == NULL)
		return NULL;
	return (void (*)(void))GetProcAddress((HMODULE)dll, sym);
}

void nsdll_unload(void *dll)
{
	if (dll != NULL)
		FreeLibrary((HMODULE)dll);
}
