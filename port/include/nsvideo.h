/*
 * nsvideo.h - the video decoder DLL's interface (NetSurf legacy-Windows
 * port)
 *
 * lbvideo.dll demuxes and decodes video files held in memory: MPEG-1 and
 * MPEG-2 program streams (pl_mpeg, libmpeg2), Ogg Theora (libtheora),
 * WebM/Matroska (nestegg) with VP8 and VP9 (libvpx) or AV1 (dav1d), and
 * MP4 (minimp4) with AV1 or VP9.  The audio track (MP2, Vorbis, Opus) is
 * decoded too, to the same 16-bit PCM as nsaudio.h.  netsurf.exe loads it
 * on first use (port/include/nsdll.h) and runs without it, minus video.
 *
 * A stream is an opaque handle owned by the DLL: nsvideo_open copies the
 * file, and nsvideo_close frees everything.  The video side (next_frame,
 * frame_pixels, seek) and the audio side (read_audio, seek_audio) each
 * have their own read position in the file, so one thread may decode
 * frames while another reads the sound; neither side is safe from two
 * threads at once.
 *
 * A static build (NS_STATIC_CODECS) links it into netsurf.exe.  __cdecl,
 * exported undecorated through port/src/nsvideo/nsvideo.def.
 */

#ifndef NSVIDEO_H
#define NSVIDEO_H

#include <stddef.h>

#define NSVIDEO_ABI_VERSION 1

/* results: as nsaudio.h */
#define NSVIDEO_OK 0
#define NSVIDEO_ERR_DECODE 1
#define NSVIDEO_ERR_NOMEM 2
#define NSVIDEO_ERR_FORMAT 3
#define NSVIDEO_ERR_ARGS 4

/*
 * Video formats, also bits (1 << format) for nsvideo_open's allowed mask.
 * They follow nsaudio.h's audio formats (1 to 6), so one mask can hold
 * both: the core option media_codecs_off does.
 */
#define NSVIDEO_MPEG1 8
#define NSVIDEO_MPEG2 9
#define NSVIDEO_THEORA 10
#define NSVIDEO_VP8 11
#define NSVIDEO_VP9 12
#define NSVIDEO_AV1 13
#define NSVIDEO_H264 14         /* the OS's decoder only */
#define NSVIDEO_ALL 0x7f00

/* nsvideo_frame_pixels layouts: byte order of each 4-byte pixel */
#define NSVIDEO_RGBA 0
#define NSVIDEO_BGRA 1

typedef struct nsvideo_info {
	int format;             /* NSVIDEO_* */
	int width;              /* of the decoded picture: frame_pixels' size */
	int height;
	int display_width;      /* as shown, the pixel aspect ratio applied */
	int display_height;
	double fps;             /* 0 if not known */
	double duration;        /* seconds; 0 if not known */
	int audio_format;       /* nsaudio.h's NSAUDIO_*, or 0: no sound */
	unsigned long rate;     /* of the sound, frames per second */
	int channels;           /* of the sound as read: 1 or 2 */
} nsvideo_info;

typedef int (*nsvideo_version_fn)(void);

/* the (1 << format) video bits that can be decoded now */
typedef int (*nsvideo_formats_fn)(void);

/* the container the first bytes look like: 1 MPEG-PS, 2 Ogg, 3 WebM/
 * Matroska, 4 MP4; 0 none of them.  The codecs are only known by
 * nsvideo_open. */
typedef int (*nsvideo_sniff_fn)(const unsigned char *data, size_t len);

/*
 * Opens the whole file data[0..len) (copied).  allowed: (1 << format) bits
 * of the video formats and of the audio formats (nsaudio.h) it may use; a
 * video format not in it gives NSVIDEO_ERR_FORMAT, an audio one leaves the
 * video silent.  Returns the stream, or NULL with *err set.
 */
typedef void *(*nsvideo_open_fn)(const unsigned char *data, size_t len,
		int allowed, int *err);

typedef int (*nsvideo_get_info_fn)(void *v, nsvideo_info *info);

/*
 * Decodes the next frame: 1 with its time in seconds in *pts, 0 at the
 * end, -1 on an error that stops the video.
 */
typedef int (*nsvideo_next_frame_fn)(void *v, double *pts);

/*
 * The last frame decoded, as width * height 4-byte pixels (alpha 255) in
 * the given layout, rows stride bytes apart.  NSVIDEO_OK, or
 * NSVIDEO_ERR_ARGS before the first frame.
 */
typedef int (*nsvideo_frame_pixels_fn)(void *v, unsigned char *out,
		long stride, int layout);

/* Sound: as nsaudio_read (max_frames * channels shorts); 0 at the end,
 * or when there is no sound */
typedef long (*nsvideo_read_audio_fn)(void *v, short *out, long max_frames);

/* Moves the video side to the frame at or before sec (the next
 * next_frame gives it) */
typedef int (*nsvideo_seek_fn)(void *v, double sec);

/* Moves the audio side to sec */
typedef int (*nsvideo_seek_audio_fn)(void *v, double sec);

typedef void (*nsvideo_close_fn)(void *v);

/*
 * For preload="metadata": the format, picture size and length from the
 * start of a file (head) and, when asked for, its end (tail, the last
 * tlen of total bytes), without the rest.  Ogg and MPEG files, and MP4s
 * with their index at the end, need the tail: without it the result is
 * NSVIDEO_PROBE_TAIL.  NSVIDEO_OK fills *info (no sound fields); any
 * other result means the whole file is needed.  Added after the first
 * release of ABI 1: look it up as optional.
 */
#define NSVIDEO_PROBE_TAIL 5
typedef int (*nsvideo_probe_fn)(const unsigned char *head, size_t hlen,
		const unsigned char *tail, size_t tlen, size_t total,
		int allowed, nsvideo_info *info);

int nsvideo_version(void);
int nsvideo_formats(void);
int nsvideo_sniff(const unsigned char *data, size_t len);
void *nsvideo_open(const unsigned char *data, size_t len, int allowed,
		int *err);
int nsvideo_get_info(void *v, nsvideo_info *info);
int nsvideo_next_frame(void *v, double *pts);
int nsvideo_frame_pixels(void *v, unsigned char *out, long stride,
		int layout);
long nsvideo_read_audio(void *v, short *out, long max_frames);
int nsvideo_seek(void *v, double sec);
int nsvideo_seek_audio(void *v, double sec);
void nsvideo_close(void *v);
int nsvideo_probe(const unsigned char *head, size_t hlen,
		const unsigned char *tail, size_t tlen, size_t total,
		int allowed, nsvideo_info *info);

#endif
