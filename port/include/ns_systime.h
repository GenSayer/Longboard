/*
 * GetSystemTimeAsFileTime, looked up at run time (legacy-Windows port).
 *
 * Include after <windows.h>.  The few places that read the clock this way
 * call it through here, so the program's import table does not name the
 * function; a kernel32 without it gets GetSystemTime +
 * SystemTimeToFileTime instead (the same value).
 */

#ifndef NS_SYSTIME_H
#define NS_SYSTIME_H

typedef VOID (WINAPI *ns_gstaft_fn)(LPFILETIME);

static void ns_get_system_time_ft(LPFILETIME ft)
{
	static ns_gstaft_fn fn = NULL;
	static int looked = 0;
	SYSTEMTIME st;

	if (!looked) {
		HMODULE k = GetModuleHandleA("KERNEL32.DLL");
		if (k != NULL)
			fn = (ns_gstaft_fn) GetProcAddress(k,
					"GetSystemTimeAsFileTime");
		looked = 1;
	}
	if (fn != NULL) {
		fn(ft);
		return;
	}
	GetSystemTime(&st);
	if (!SystemTimeToFileTime(&st, ft)) {
		ft->dwLowDateTime = 0;
		ft->dwHighDateTime = 0;
	}
}

#undef GetSystemTimeAsFileTime
#define GetSystemTimeAsFileTime(ft) ns_get_system_time_ft(ft)

#endif
