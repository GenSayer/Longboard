/*
 * nsaudio.h - the audio decoder DLL's interface (NetSurf legacy-Windows
 * port)
 *
 * lbaudio.dll holds the audio decoders behind these functions: WAV and
 * FLAC (dr_wav, dr_flac), MPEG audio layers I-III (libmad), Ogg Vorbis
 * (libogg, libvorbis) and Ogg Opus (libogg, libopus).  netsurf.exe loads
 * it on first use (port/include/nsdll.h) and runs without it, minus audio.
 *
 * A stream is an opaque handle owned by the DLL: nsaudio_open copies the
 * file, so the caller's buffer may go away, and nsaudio_close frees
 * everything.  The caller owns only the PCM buffers it passes to
 * nsaudio_read.  The exe and the DLL each have their own static C library,
 * so nothing allocated on one side is freed on the other.
 *
 * Output is always signed 16-bit interleaved PCM, at the stream's own
 * sample rate, with at most two channels: streams with more are mixed down
 * to stereo.  Lengths are counted in frames (one sample per channel).
 *
 * A static build (NS_STATIC_CODECS) links nsaudio.c into netsurf.exe and
 * calls the functions directly.  __cdecl, exported undecorated through
 * port/src/nsaudio/nsaudio.def.
 */

#ifndef NSAUDIO_H
#define NSAUDIO_H

#include <stddef.h>

/* bump when a function's meaning or signature changes */
#define NSAUDIO_ABI_VERSION 2 /* 2: AAC, nsaudio_formats */

/* results */
#define NSAUDIO_OK 0
#define NSAUDIO_ERR_DECODE 1   /* corrupt or unsupported */
#define NSAUDIO_ERR_NOMEM 2
#define NSAUDIO_ERR_FORMAT 3   /* not a format this DLL decodes, or disabled */
#define NSAUDIO_ERR_ARGS 4

/* formats, also bits for nsaudio_open's allowed mask (1 << format) */
#define NSAUDIO_WAV 1
#define NSAUDIO_FLAC 2
#define NSAUDIO_MPEG 3         /* MPEG-1/2 audio layers I, II, III (MP3) */
#define NSAUDIO_VORBIS 4
#define NSAUDIO_OPUS 5
/* AAC in ADTS or MP4/M4A: only in builds with an AAC backend (the aac
 * build option; never in official binaries), and only when the
 * backend's decoder is there: see nsaudio_formats */
#define NSAUDIO_AAC 6
#define NSAUDIO_ALL 0x7e

typedef struct nsaudio_info {
	int format;             /* NSAUDIO_WAV ... */
	unsigned long rate;     /* frames per second */
	int channels;           /* of the output: 1 or 2 */
	int source_channels;    /* in the file */
	unsigned long frames;   /* total output frames; 0 if not known */
} nsaudio_info;

/* returns NSAUDIO_ABI_VERSION */
typedef int (*nsaudio_version_fn)(void);

/* the (1 << format) bits that can be decoded now: all but AAC, which
 * needs a backend built in and its decoder found */
typedef int (*nsaudio_formats_fn)(void);

/*
 * The format the first bytes of a file look like (NSAUDIO_WAV ...), or 0.
 * For Ogg it reads the first packet, so give it at least the first page.
 */
typedef int (*nsaudio_sniff_fn)(const unsigned char *data, size_t len);

/*
 * Opens the whole file data[0..len) (copied).  allowed is a mask of
 * (1 << format) bits; a format not in it gives NSAUDIO_ERR_FORMAT.
 * Returns the stream, or NULL with *err set.
 */
typedef void *(*nsaudio_open_fn)(const unsigned char *data, size_t len,
		int allowed, int *err);

typedef int (*nsaudio_get_info_fn)(void *stream, nsaudio_info *info);

/*
 * Decodes up to max_frames frames into out (max_frames * channels
 * shorts).  Returns the frames written, 0 at the end, or -1 on an error
 * that stops the stream.
 */
typedef long (*nsaudio_read_fn)(void *stream, short *out, long max_frames);

/* Moves to output frame number frame (from 0); NSAUDIO_OK or an error. */
typedef int (*nsaudio_seek_fn)(void *stream, unsigned long frame);

typedef void (*nsaudio_close_fn)(void *stream);

/* nsaudio_probe: the length is at the end of the file; call it again with
 * the file's last bytes as tail */
#define NSAUDIO_PROBE_TAIL 5

/*
 * The format and length of a file from its headers, without decoding:
 * head[0..hlen) is the start of the file, tail[0..tlen) its end (NULL
 * until asked for), total its size (0 if not known).  Returns NSAUDIO_OK
 * with *format and *seconds (0 when the headers don't say, as for ADTS
 * AAC), NSAUDIO_PROBE_TAIL (Ogg; MP4 with its index after the audio) or
 * NSAUDIO_ERR_FORMAT.  A bit-rate estimate for MP3s without a Xing or
 * VBRI frame.  Added after ABI version 2 without a bump: callers look it
 * up and do without it (a whole-file load) if it is missing.
 */
typedef int (*nsaudio_probe_fn)(const unsigned char *head, size_t hlen,
		const unsigned char *tail, size_t tlen, unsigned long total,
		int *format, double *seconds);

int nsaudio_version(void);
int nsaudio_formats(void);
int nsaudio_sniff(const unsigned char *data, size_t len);
void *nsaudio_open(const unsigned char *data, size_t len, int allowed,
		int *err);
int nsaudio_get_info(void *stream, nsaudio_info *info);
long nsaudio_read(void *stream, short *out, long max_frames);
int nsaudio_seek(void *stream, unsigned long frame);
void nsaudio_close(void *stream);
int nsaudio_probe(const unsigned char *head, size_t hlen,
		const unsigned char *tail, size_t tlen, unsigned long total,
		int *format, double *seconds);

#endif
