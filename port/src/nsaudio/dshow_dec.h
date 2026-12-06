/*
 * dshow_dec.h - decoding through an installed DirectShow decoder filter
 * (NetSurf legacy-Windows port).
 *
 * The caller supplies the compressed units; this finds a registered filter
 * that takes their media type, connects it between two pins of a small
 * filter of our own (no filter graph), pushes each unit into it and
 * collects what it gives out.  Nothing about the format is known here, so
 * the same code serves audio (aac_os_dshow.c) and, later, video.  Windows
 * only; ole32.dll is loaded the first time, so a program using it still
 * starts where DirectShow is missing (Windows 95 without DirectX, NT 3.51).
 */

#ifndef DSHOW_DEC_H
#define DSHOW_DEC_H

#include <stddef.h>

typedef struct { unsigned long d1; unsigned short d2, d3; unsigned char d4[8]; } dsd_guid;

/* a media type (AM_MEDIA_TYPE without the parts we never set) */
struct dsd_mt {
	dsd_guid major, sub, format;
	const unsigned char *fmt;       /* the format block, e.g. WAVEFORMATEX */
	unsigned long fmt_len;
};

struct dsd;

/* nonzero if DirectShow is there (ole32 and the filter mapper) */
int dsd_available(void);

/*
 * A decoder for units of type in.  pick is shown the output types the
 * decoder offers and returns a score (0: not usable; the highest wins).
 * NULL if no installed filter takes in and offers a usable output.
 */
struct dsd *dsd_open(const struct dsd_mt *in,
		int (*pick)(const struct dsd_mt *out, void *ctx), void *ctx);

/*
 * Pushes one unit; start is its time in seconds (negative: none).  0, or
 * -1 if the decoder failed.
 */
int dsd_push(struct dsd *d, const unsigned char *data, size_t len,
		double start, int discontinuity);

/* end of stream: waits up to ms milliseconds for the decoder's last output */
void dsd_end(struct dsd *d, unsigned long ms);

/* forgets the history and what has been given out but not taken */
void dsd_flush(struct dsd *d);

/*
 * The current output type into type (its format block stays valid until
 * the next dsd_* call on d); 0 if there is none.
 */
int dsd_out_type(struct dsd *d, struct dsd_mt *type);

/* takes up to max bytes of output into buf; the bytes taken */
size_t dsd_take(struct dsd *d, unsigned char *buf, size_t max);

void dsd_close(struct dsd *d);

#endif
