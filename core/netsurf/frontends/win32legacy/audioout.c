/*
 * Copyright 2026 The NetSurf legacy-Windows port contributors
 *
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * NetSurf is free software; you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation; version 2 of the License.
 *
 * NetSurf is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

/**
 * \file
 * Audio output for media playback (content/handlers/javascript/media.h)
 * through waveOut, which NT 3.51 and Windows 95 already have.
 *
 * winmm.dll is loaded the first time a stream opens, not imported, so
 * netsurf.exe starts the same on a machine without sound.  Each stream
 * has a thread that keeps AO_BUFS buffers of a quarter second queued
 * (a second of slack for the decoder on a slow CPU), woken by the
 * device's event (CALLBACK_EVENT) as buffers finish.
 *
 * When no device can be opened (no winmm, no sound card, or a driver that
 * allows one stream at a time and is busy with another element, as on
 * the NT MIPS boxes) the stream plays silently instead: its position
 * follows the clock and the decoded sound is taken at the real rate and
 * dropped, so playback, timing and the end work as with sound.  The
 * environment variable NETSURF_AUDIO_NODEV forces this, for tests.
 */

#include "win32legacy/compat.h"
#include <stdlib.h>
#include <string.h>
#include <windows.h>
#include <mmsystem.h>

#include "content/handlers/javascript/media.h"
#include "win32legacy/audioout.h"

#define AO_BUFS 4

/* waveOut through GetProcAddress; the handle-sized arguments are size_t
 * so the same types are right on Win64 (DWORD_PTR is not in every SDK) */
typedef MMRESULT (WINAPI *wo_open_fn)(HWAVEOUT *, UINT, const void *,
		size_t, size_t, DWORD);
typedef MMRESULT (WINAPI *wo_hdr_fn)(HWAVEOUT, WAVEHDR *, UINT);
typedef MMRESULT (WINAPI *wo_simple_fn)(HWAVEOUT);
typedef MMRESULT (WINAPI *wo_pos_fn)(HWAVEOUT, MMTIME *, UINT);

static struct {
	int state; /* 0 not tried, 1 loaded, -1 none */
	wo_open_fn open;
	wo_hdr_fn prepare, unprepare, write;
	wo_simple_fn reset, close, pause, restart;
	wo_pos_fn getpos;
} wo;

/* WAVEFORMATEX by hand: the NT 3.51 SDK's mmsystem.h has only the
 * older PCMWAVEFORMAT under some names; this is the same layout */
struct ao_format {
	WORD tag, channels;
	DWORD rate, bytes_per_sec;
	WORD align, bits, extra;
};

struct ao {
	HWAVEOUT dev;
	HANDLE event, thread;
	CRITICAL_SECTION cs;
	WAVEHDR hdr[AO_BUFS];
	int busy[AO_BUFS];
	short *mem;
	long buf_frames;
	int channels;
	ns_audio_fill_fn fill;
	void *pw;
	volatile LONG quit;
	int paused;
	int eof;
	unsigned long written; /* frames queued since open or flush */
	/* silent stream (no device): position from the clock */
	int nodev;
	unsigned long rate;
	unsigned long base;    /* frames played before the current run */
	DWORD t0;              /* GetTickCount() when the run started */
};

/* a silent stream's position in frames; the lock is held */
static unsigned long ao_clock(struct ao *a)
{
	DWORD ms;

	if (a->paused)
		return a->base;
	ms = GetTickCount() - a->t0;
	return a->base + (unsigned long)(ms / 1000) * a->rate +
		(unsigned long)(ms % 1000) * a->rate / 1000;
}

/* a silent stream takes the sound a second ahead of its position, as a
 * device would; the lock is held */
static void ao_clock_feed(struct ao *a)
{
	unsigned long want;
	long got;

	if (a->paused || a->eof)
		return;
	want = ao_clock(a) + (unsigned long)(a->buf_frames * AO_BUFS);
	while (a->written < want && !a->eof) {
		got = a->fill(a->pw, a->mem, a->buf_frames);
		if (got < a->buf_frames)
			a->eof = 1;
		if (got <= 0)
			break;
		a->written += (unsigned long)got;
	}
}

static bool wo_load(void)
{
	HMODULE m;

	if (wo.state != 0)
		return wo.state > 0;
	wo.state = -1;
	m = LoadLibraryA("winmm.dll");
	if (m == NULL)
		return false;
	wo.open = (wo_open_fn)GetProcAddress(m, "waveOutOpen");
	wo.prepare = (wo_hdr_fn)GetProcAddress(m, "waveOutPrepareHeader");
	wo.unprepare = (wo_hdr_fn)GetProcAddress(m, "waveOutUnprepareHeader");
	wo.write = (wo_hdr_fn)GetProcAddress(m, "waveOutWrite");
	wo.reset = (wo_simple_fn)GetProcAddress(m, "waveOutReset");
	wo.close = (wo_simple_fn)GetProcAddress(m, "waveOutClose");
	wo.pause = (wo_simple_fn)GetProcAddress(m, "waveOutPause");
	wo.restart = (wo_simple_fn)GetProcAddress(m, "waveOutRestart");
	wo.getpos = (wo_pos_fn)GetProcAddress(m, "waveOutGetPosition");
	if (wo.open == NULL || wo.prepare == NULL || wo.unprepare == NULL ||
	    wo.write == NULL || wo.reset == NULL || wo.close == NULL ||
	    wo.pause == NULL || wo.restart == NULL || wo.getpos == NULL) {
		FreeLibrary(m);
		return false;
	}
	wo.state = 1;
	return true;
}

/* queues every free buffer; the lock is held */
static void ao_top_up(struct ao *a)
{
	int i;
	long got;

	if (a->nodev) {
		ao_clock_feed(a);
		return;
	}
	for (i = 0; i < AO_BUFS; i++) {
		if (a->busy[i] && (a->hdr[i].dwFlags & WHDR_DONE))
			a->busy[i] = 0;
	}
	if (a->paused || a->eof)
		return;
	for (i = 0; i < AO_BUFS && !a->eof; i++) {
		if (a->busy[i])
			continue;
		got = a->fill(a->pw, (short *)a->hdr[i].lpData, a->buf_frames);
		if (got < a->buf_frames)
			a->eof = 1;
		if (got <= 0)
			break;
		a->hdr[i].dwBufferLength = (DWORD)(got * a->channels * 2);
		a->hdr[i].dwFlags &= ~WHDR_DONE;
		if (wo.write(a->dev, &a->hdr[i], sizeof(WAVEHDR)) ==
				MMSYSERR_NOERROR) {
			a->busy[i] = 1;
			a->written += (unsigned long)got;
		}
	}
}

static DWORD WINAPI ao_thread(LPVOID p)
{
	struct ao *a = p;

	while (!a->quit) {
		WaitForSingleObject(a->event, 250);
		if (a->quit)
			break;
		EnterCriticalSection(&a->cs);
		ao_top_up(a);
		LeaveCriticalSection(&a->cs);
	}
	return 0;
}

static void *ao_open(unsigned long rate, int channels,
		ns_audio_fill_fn fill, void *pw)
{
	struct ao *a;
	struct ao_format f;
	DWORD id;
	int i;

	if (channels < 1 || channels > 2 || rate < 1000 || rate > 192000)
		return NULL;
	a = calloc(1, sizeof *a);
	if (a == NULL)
		return NULL;
	a->channels = channels;
	a->fill = fill;
	a->pw = pw;
	a->paused = 1;
	a->rate = rate;
	a->buf_frames = (long)(rate / 4);
	a->mem = malloc((size_t)a->buf_frames * channels * 2 * AO_BUFS);
	a->event = CreateEventA(NULL, FALSE, FALSE, NULL);
	if (a->mem == NULL || a->event == NULL)
		goto fail;
	f.tag = WAVE_FORMAT_PCM;
	f.channels = (WORD)channels;
	f.rate = rate;
	f.align = (WORD)(channels * 2);
	f.bytes_per_sec = rate * f.align;
	f.bits = 16;
	f.extra = 0;
	/* NETSURF_AUDIO_NODEV=1 forces the silent stream, for tests */
	if (getenv("NETSURF_AUDIO_NODEV") != NULL ||
	    !wo_load() || wo.open(&a->dev, WAVE_MAPPER, &f,
			(size_t)a->event, 0, CALLBACK_EVENT) != MMSYSERR_NOERROR) {
		/* no device for this stream: play it silently (see the top) */
		a->nodev = 1;
		a->dev = NULL;
	} else {
		/* starts paused: nothing plays until the first resume */
		wo.pause(a->dev);
		for (i = 0; i < AO_BUFS; i++) {
			a->hdr[i].lpData = (LPSTR)(a->mem +
					(size_t)i * a->buf_frames * channels);
			a->hdr[i].dwBufferLength =
				(DWORD)(a->buf_frames * channels * 2);
			wo.prepare(a->dev, &a->hdr[i], sizeof(WAVEHDR));
		}
	}
	InitializeCriticalSection(&a->cs);
	a->thread = CreateThread(NULL, 0, ao_thread, a, 0, &id);
	if (a->thread == NULL) {
		DeleteCriticalSection(&a->cs);
		if (!a->nodev) {
			for (i = 0; i < AO_BUFS; i++)
				wo.unprepare(a->dev, &a->hdr[i],
						sizeof(WAVEHDR));
			wo.close(a->dev);
		}
		goto fail;
	}
	SetThreadPriority(a->thread, THREAD_PRIORITY_ABOVE_NORMAL);
	return a;
fail:
	if (a->event != NULL)
		CloseHandle(a->event);
	free(a->mem);
	free(a);
	return NULL;
}

static void ao_pause(void *h, bool paused)
{
	struct ao *a = h;

	EnterCriticalSection(&a->cs);
	if (a->nodev) {
		if (a->paused != (int)paused) {
			if (paused) {
				a->base = ao_clock(a);
				a->paused = 1;
			} else {
				a->t0 = GetTickCount();
				a->paused = 0;
				ao_clock_feed(a);
			}
		}
		LeaveCriticalSection(&a->cs);
		return;
	}
	if (a->paused != (int)paused) {
		a->paused = paused;
		if (paused) {
			wo.pause(a->dev);
		} else {
			ao_top_up(a);
			wo.restart(a->dev);
		}
	}
	LeaveCriticalSection(&a->cs);
}

static void ao_flush(void *h)
{
	struct ao *a = h;
	int i;

	EnterCriticalSection(&a->cs);
	if (a->nodev) {
		a->base = 0;
		a->t0 = GetTickCount();
		a->eof = 0;
		a->written = 0;
		ao_clock_feed(a);
		LeaveCriticalSection(&a->cs);
		return;
	}
	/* returns every buffer (WHDR_DONE) and sets the position to 0; a
	 * paused device stays paused */
	wo.reset(a->dev);
	for (i = 0; i < AO_BUFS; i++)
		a->busy[i] = 0;
	a->eof = 0;
	a->written = 0;
	if (a->paused)
		wo.pause(a->dev);
	else
		ao_top_up(a);
	LeaveCriticalSection(&a->cs);
}

static unsigned long ao_played(void *h)
{
	struct ao *a = h;
	MMTIME t;
	unsigned long n = 0;

	EnterCriticalSection(&a->cs);
	memset(&t, 0, sizeof t);
	t.wType = TIME_SAMPLES;
	if (a->nodev) {
		n = ao_clock(a);
	} else if (wo.getpos(a->dev, &t, sizeof t) == MMSYSERR_NOERROR) {
		if (t.wType == TIME_SAMPLES)
			n = t.u.sample;
		else if (t.wType == TIME_BYTES)
			n = t.u.cb / (unsigned long)(a->channels * 2);
	}
	if (n > a->written)
		n = a->written;
	LeaveCriticalSection(&a->cs);
	return n;
}

static bool ao_drained(void *h)
{
	struct ao *a = h;
	int i, any = 0;

	EnterCriticalSection(&a->cs);
	if (a->nodev)
		any = ao_clock(a) < a->written;
	for (i = 0; !a->nodev && i < AO_BUFS; i++)
		if (a->busy[i] && !(a->hdr[i].dwFlags & WHDR_DONE))
			any = 1;
	i = a->eof && !any;
	LeaveCriticalSection(&a->cs);
	return i != 0;
}

static void ao_lock(void *h)
{
	EnterCriticalSection(&((struct ao *)h)->cs);
}

static void ao_unlock(void *h)
{
	LeaveCriticalSection(&((struct ao *)h)->cs);
}

static void ao_close(void *h)
{
	struct ao *a = h;
	int i;

	a->quit = 1;
	SetEvent(a->event);
	WaitForSingleObject(a->thread, INFINITE);
	CloseHandle(a->thread);
	if (!a->nodev) {
		wo.reset(a->dev);
		for (i = 0; i < AO_BUFS; i++)
			wo.unprepare(a->dev, &a->hdr[i], sizeof(WAVEHDR));
		wo.close(a->dev);
	}
	CloseHandle(a->event);
	DeleteCriticalSection(&a->cs);
	free(a->mem);
	free(a);
}

static const struct ns_audio_out_table audio_out_table = {
	ao_open, ao_pause, ao_flush, ao_played, ao_drained,
	ao_lock, ao_unlock, ao_close
};

void win32_audio_out_init(void)
{
	ns_audio_out = &audio_out_table;
}
