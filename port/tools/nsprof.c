/*
 * nsprof.c - stack-sampling profiler for a 32-bit Win32 program.
 *
 *   nsprof OUTFILE PERIOD_MS PROGRAM [ARGS...]
 *
 * Starts PROGRAM, then every PERIOD_MS suspends its main thread, records EIP
 * and the return addresses on the EBP chain, and resumes it.  OUTFILE is a
 * text file of one sample per line, read by port/tools/nsprof.py:
 *
 *   TICK_MS EIP RETURN RETURN ...
 *
 * PROGRAM must be built with frame pointers (/Oy-), as release builds are not;
 * without them the chain is meaningless.
 *
 * Host tool only (Windows NT or later).  Build with:
 *   cl /nologo /O2 nsprof.c winmm.lib
 */

#include <windows.h>
#include <stdio.h>
#include <string.h>

#pragma comment(lib, "winmm.lib")

#define MAXFRAMES 512

static DWORD frames[MAXFRAMES];

int main(int argc, char **argv)
{
	STARTUPINFO si;
	PROCESS_INFORMATION pi;
	char cmd[4096];
	FILE *out;
	DWORD period, start;
	long samples = 0;
	int i;

	if (argc < 4) {
		fprintf(stderr, "usage: nsprof OUT PERIOD_MS PROGRAM [ARGS]\n");
		return 2;
	}
	out = fopen(argv[1], "w");
	if (out == NULL) {
		perror(argv[1]);
		return 2;
	}
	period = (DWORD)atol(argv[2]);

	cmd[0] = '\0';
	for (i = 3; i < argc; i++) {
		if (strlen(cmd) + strlen(argv[i]) + 4 >= sizeof cmd)
			return 2;
		strcat(cmd, "\"");
		strcat(cmd, argv[i]);
		strcat(cmd, "\" ");
	}

	memset(&si, 0, sizeof si);
	si.cb = sizeof si;
	if (!CreateProcess(NULL, cmd, NULL, NULL, FALSE, 0, NULL, NULL,
			&si, &pi)) {
		fprintf(stderr, "CreateProcess failed: %lu\n", GetLastError());
		return 2;
	}

	timeBeginPeriod(1);
	start = timeGetTime();
	while (WaitForSingleObject(pi.hProcess, period) == WAIT_TIMEOUT) {
		CONTEXT c;
		DWORD n, ebp, count;

		if (SuspendThread(pi.hThread) == (DWORD)-1)
			break;
		c.ContextFlags = CONTEXT_CONTROL;
		if (!GetThreadContext(pi.hThread, &c)) {
			ResumeThread(pi.hThread);
			break;
		}
		/* walk the frame pointer chain */
		ebp = c.Ebp;
		for (n = 0; n < MAXFRAMES; n++) {
			DWORD f[2], got = 0;

			if (!ReadProcessMemory(pi.hProcess, (LPCVOID)ebp, f,
					sizeof f, &got) || got != sizeof f)
				break;
			frames[n] = f[1];
			if (f[0] <= ebp)
				{ n++; break; }
			ebp = f[0];
		}
		count = n;
		ResumeThread(pi.hThread);

		fprintf(out, "%lu %lx", (unsigned long)(timeGetTime() - start),
				(unsigned long)c.Eip);
		for (n = 0; n < count; n++)
			fprintf(out, " %lx", (unsigned long)frames[n]);
		fputc('\n', out);
		samples++;
	}
	timeEndPeriod(1);
	fclose(out);
	fprintf(stderr, "nsprof: %ld samples\n", samples);
	return 0;
}
