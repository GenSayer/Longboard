/*
 * nsaac.h - AAC in lbaudio.dll (NetSurf legacy-Windows port): the backend
 * interface, inside the DLL only.
 *
 * nsaac.c reads the containers (ADTS, and MP4/M4A with a small reader of
 * its own) and hands each access unit to a backend.  The backends are
 * build options; official binaries have neither:
 *
 *   NSAUDIO_AAC_OS   the operating system's decoder, found at run time:
 *                    aac_os_win32.c  Media Foundation (Windows 7 and later)
 *                    aac_os_dshow.c  an installed DirectShow AAC decoder
 *                                    filter (Windows 95 with DirectX 6.1
 *                                    and later; tried after Media
 *                                    Foundation), through dshow_dec.c
 *                    aac_os_unix.c   a system libfaad through dlopen
 *                                    (Linux, the BSDs, macOS with it
 *                                    installed)
 *                    aac_os_gst.c    GStreamer through dlopen, with
 *                                    whatever AAC decoder element is
 *                                    installed (tried after libfaad)
 *                    A native AudioToolbox backend belongs beside these
 *                    for macOS.
 *
 * No AAC decoder is in the tree: every backend uses one the system has.
 */

#ifndef NSAAC_H
#define NSAAC_H

#include <stddef.h>

struct nsaac_backend {
	const char *name;
	/* nonzero if it can decode now (libraries found) */
	int (*available)(void);
	/*
	 * A decoder for the stream the AudioSpecificConfig asc describes
	 * (core rate and channels already parsed from it); NULL if not.
	 */
	void *(*open)(const unsigned char *asc, size_t asc_len,
			unsigned long rate, int channels);
	/*
	 * Decodes one access unit into out (at most max_frames frames) and
	 * sets the output format, interleaved 16-bit, channels in WAV order.
	 * Returns the frames written (0 is allowed while a decoder fills its
	 * delay), or -1 on an error that stops the stream.  au NULL means
	 * the end of the stream: give back what the decoder still holds
	 * (Media Foundation keeps one unit back), called again until it
	 * returns 0; reset comes before any further decoding.
	 */
	long (*decode)(void *dec, const unsigned char *au, size_t len,
			short *out, long max_frames, unsigned long *rate,
			int *channels);
	/* forget the stream's history (before decoding from a new place) */
	void (*reset)(void *dec);
	void (*close)(void *dec);
};

#if defined(NSAUDIO_AAC_OS)
extern const struct nsaac_backend nsaac_os_backend;
#endif
#if defined(NSAUDIO_AAC_OS) && defined(_WIN32)
extern const struct nsaac_backend nsaac_dshow_backend;
#endif
#if defined(NSAUDIO_AAC_OS) && !defined(_WIN32)
extern const struct nsaac_backend nsaac_gst_backend;
#endif

/* the interface nsaudio.c uses */
struct nsa_aac;

/* 1 ADTS, 2 MP4/M4A (any ftyp: the track decides), 0 neither */
int nsa_aac_sniff(const unsigned char *data, size_t len);

/* nonzero if some backend can decode AAC now */
int nsa_aac_available(void);

/* NSAUDIO_* error codes; on success the output format and length */
int nsa_aac_open(const unsigned char *data, size_t len, struct nsa_aac **out,
		unsigned long *rate, int *channels, unsigned long *frames);
long nsa_aac_read(struct nsa_aac *a, short *buf, long n);
int nsa_aac_seek(struct nsa_aac *a, unsigned long frame);
void nsa_aac_close(struct nsa_aac *a);

#endif
