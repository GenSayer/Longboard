/*
 * nsmpeg2.h - lbmpeg2.dll, the MPEG-2 video decoder (NetSurf legacy-Windows
 * port)
 *
 * A thin layer over libmpeg2 0.5.1 (GPL-2.0-or-later, avlibs/
 * libmpeg2-0.5.1, plain C).  It is a DLL of its own so that lbvideo.dll
 * stays made of permissively licensed code only; nsvideo's MPEG backend
 * (port/src/nsvideo/nsv_mpeg.c) demuxes the program stream, decodes the
 * MP2 sound itself, and loads this DLL at run time for MPEG-2 pictures.
 * Without it, MPEG-2 files are refused.  A static build links it in.
 *
 * Use: nsmpeg2_feed() elementary-stream bytes (copied), calling
 * nsmpeg2_run() until it asks for more; at the end of the stream,
 * nsmpeg2_flush() and nsmpeg2_run() again for the last picture.
 */

#ifndef NSMPEG2_H
#define NSMPEG2_H

#include <stddef.h>

#define NSMPEG2_ABI_VERSION 1

typedef struct nsmpeg2_pic {
	/* a decoded picture (nsmpeg2_run gave 1): valid until the next
	 * nsmpeg2_run */
	const unsigned char *plane[3];  /* Y, Cb, Cr */
	long stride[3];
	/* the stream (from its sequence header; also filled when
	 * nsmpeg2_run gives 2) */
	int width, height;              /* coded size */
	int chroma_width, chroma_height;
	int pic_width, pic_height;      /* the part to show */
	unsigned int pixel_w, pixel_h;  /* pixel aspect ratio */
	double fps;
	int matrix;                     /* matrix_coefficients: 1 BT.709 */
	int mpeg2;                      /* 0: an MPEG-1 stream */
	/* the picture's tag (nsmpeg2_tag), if has_tag */
	int has_tag;
	unsigned long tag;
	int coding_type;                /* 1 I, 2 P, 3 B */
} nsmpeg2_pic;

/* results of nsmpeg2_run */
#define NSMPEG2_MORE 0          /* feed more bytes */
#define NSMPEG2_PICTURE 1       /* a picture, in display order */
#define NSMPEG2_SEQUENCE 2      /* a (new) sequence header: sizes known */
#define NSMPEG2_ERROR -1

typedef int (*nsmpeg2_version_fn)(void);
typedef void *(*nsmpeg2_new_fn)(void);
typedef void (*nsmpeg2_free_fn)(void *d);
/* after a seek: drops the pictures held; full also forgets the sequence
 * header (wait for the next) */
typedef void (*nsmpeg2_reset_fn)(void *d, int full);
/* the next picture whose start code is in the bytes fed after this
 * carries the tag (a time, say) */
typedef void (*nsmpeg2_tag_fn)(void *d, unsigned long tag);
/* bytes for the decoder: 1, or 0 out of memory.  Call only when
 * nsmpeg2_run gave NSMPEG2_MORE (or before the first run) */
typedef int (*nsmpeg2_feed_fn)(void *d, const unsigned char *buf,
		size_t len);
/* the end of the stream: the last picture comes out */
typedef void (*nsmpeg2_flush_fn)(void *d);
typedef int (*nsmpeg2_run_fn)(void *d, nsmpeg2_pic *pic);

int nsmpeg2_version(void);
void *nsmpeg2_new(void);
void nsmpeg2_free(void *d);
void nsmpeg2_reset(void *d, int full);
void nsmpeg2_tag(void *d, unsigned long tag);
int nsmpeg2_feed(void *d, const unsigned char *buf, size_t len);
void nsmpeg2_flush(void *d);
int nsmpeg2_run(void *d, nsmpeg2_pic *pic);

#endif
