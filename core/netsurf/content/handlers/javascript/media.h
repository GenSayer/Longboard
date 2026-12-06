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
 * Audio output: what the front end provides for media playback
 * (legacy-Windows port).
 *
 * The core decodes (port/include/nsaudio.h) and the front end only plays
 * 16-bit interleaved PCM, so a new platform needs nothing but this table:
 * waveOut on Windows (frontends/win32legacy/audioout.c); OSS, sndio,
 * ALSA, CoreAudio and so on later.  It is a pull interface: the front end
 * calls fill() from its own thread (or callback) whenever it wants more
 * samples, holding the stream's lock, which the core also takes around
 * anything that touches the decoder.
 */

#ifndef NETSURF_JAVASCRIPT_MEDIA_H
#define NETSURF_JAVASCRIPT_MEDIA_H

#include <stdbool.h>

/**
 * Supplies up to \a frames frames (frames * channels shorts) into \a buf.
 * Returns how many it wrote; fewer than asked, or 0, means the end of the
 * stream, and the front end plays what it has and then stops asking.
 * Called with the stream's lock held, never on the core's own thread.
 */
typedef long (*ns_audio_fill_fn)(void *pw, short *buf, long frames);

struct ns_audio_out_table {
	/**
	 * Opens a stream of \a rate Hz with 1 or 2 \a channels, starting
	 * paused.  NULL if there is no audio device (or it is busy).
	 */
	void *(*open)(unsigned long rate, int channels, ns_audio_fill_fn fill,
			void *pw);
	/** pauses or resumes; paused streams are not asked to fill */
	void (*pause)(void *h, bool paused);
	/**
	 * Drops everything queued and starts asking for samples again;
	 * played() counts from 0 afterwards.  Call it with the lock held
	 * after moving the decoder (seeking).
	 */
	void (*flush)(void *h);
	/** frames actually heard since open or the last flush */
	unsigned long (*played)(void *h);
	/** true once the end was reached and everything queued was heard */
	bool (*drained)(void *h);
	/** the stream's lock (recursive is not needed) */
	void (*lock)(void *h);
	void (*unlock)(void *h);
	/** stops and frees; fill() is not called once this returns */
	void (*close)(void *h);
};

/** set by the front end; NULL: no audio output, media cannot play */
extern const struct ns_audio_out_table *ns_audio_out;

/**
 * The (1 << format) bits, nsaudio.h's and nsvideo.h's numbers, that this
 * build's decoders can play (loads lbaudio.dll and lbvideo.dll if needed):
 * the Media page greys out the others.  0 if neither decoder is there.
 */
int ns_media_formats_built(void);

#endif
