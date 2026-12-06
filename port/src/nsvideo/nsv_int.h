/*
 * nsv_int.h - inside lbvideo.dll: what the container backends share
 * (NetSurf legacy-Windows port)
 *
 * nsvideo.c keeps the file and the public functions (port/include/
 * nsvideo.h) and converts pictures to RGB; each backend (nsv_mpeg.c,
 * nsv_ogg.c, nsv_webm.c, nsv_mp4.c) demuxes one container and drives its
 * decoders through struct nsv_ops.  The video side and the audio side of
 * a backend keep separate state, so the two may run on different
 * threads (nsvideo.h).
 */

#ifndef NSV_INT_H
#define NSV_INT_H

#include <stddef.h>
#include <stdint.h>
#include "nsvideo.h"
#include "nsaudio.h"

/* a decoded picture, as the decoder left it (borrowed until its next
 * frame) */
struct nsv_pic {
	const unsigned char *plane[3];  /* Y, Cb (U), Cr (V) */
	long stride[3];                 /* bytes */
	int w, h;                       /* luma size shown */
	int xs, ys;                     /* chroma shift: 1,1 4:2:0; 1,0 4:2:2 */
	int depth;                      /* bits per sample: 8, or 10/12 in
					 * 16-bit words */
	int full_range;                 /* 0-255 rather than 16-235 */
	int bt709;                      /* the BT.709 matrix, else BT.601 */
	int gbr;                        /* no matrix: the planes hold G, B, R
					 * (VP9 sRGB, AV1 identity) */
};

struct nsv;

struct nsv_ops {
	const char *name;
	/* fills v->info (and v->pic sizes); NSVIDEO_OK or an error */
	int (*open)(struct nsv *v);
	/* next picture into v->pic: 1, 0 at the end, -1 error */
	int (*next_frame)(struct nsv *v, double *pts);
	/* decoded sound (v->info.channels, max 2): frames written, 0 end */
	long (*read_audio)(struct nsv *v, short *out, long max_frames);
	int (*seek)(struct nsv *v, double sec);
	int (*seek_audio)(struct nsv *v, double sec);
	void (*close)(struct nsv *v);
};

struct nsv {
	unsigned char *data;    /* the file (our copy) */
	size_t len;
	/* nsvideo_probe of an MP4: data is the file's start, ptail its last
	 * ptlen bytes (or NULL), ptotal its size; 0 otherwise */
	const unsigned char *ptail;
	size_t ptlen, ptotal;
	int allowed;            /* (1 << format) bits */
	const struct nsv_ops *ops;
	void *priv;             /* the backend's video side */
	void *apriv;            /* the backend's audio side */
	nsvideo_info info;
	struct nsv_pic pic;
	int have_pic;
	/* sound the backend decoded beyond what was asked for */
	short *abuf;
	long alen, apos;        /* in frames */
	long acap;
};

/* the backends */
extern const struct nsv_ops nsv_mpeg_ops;
extern const struct nsv_ops nsv_mpeg2_ops;  /* nsv_mpeg.c hands over */
extern const struct nsv_ops nsv_ogg_ops;
extern const struct nsv_ops nsv_webm_ops;
extern const struct nsv_ops nsv_mp4_ops;

/* lbmpeg2.dll can be had (nsv_mpeg2.c) */
int nsv_mpeg2_available(void);

/* shared helpers (nsvideo.c) */

/* keeps n frames of interleaved sound at pcm for later reads */
int nsv_audio_keep(struct nsv *v, const short *pcm, long n);
/* reads kept sound into out; frames given */
long nsv_audio_take(struct nsv *v, short *out, long max_frames);
void nsv_audio_drop(struct nsv *v);
/* float samples (-1..1) to 16 bits */
short nsv_f2s(float f);
/* mixes ch interleaved channels of src (n frames) down to 2 (or keeps 1),
 * into dst; Vorbis/Opus channel order */
void nsv_downmix(const short *src, int ch, long n, short *dst);

/* sound decoders (nsv_aud.c), for the WebM and MP4 backends */
struct nsv_acfg {
	int format;             /* NSAUDIO_VORBIS, _OPUS, _MPEG, _FLAC, _WAV */
	unsigned long rate;     /* as the container says (MP3, PCM) */
	int channels;
	/* Vorbis: the three headers; Opus: OpusHead; FLAC: "fLaC" and the
	 * metadata blocks */
	const unsigned char *hdr[3];
	size_t hlen[3];
	int bits, isfloat, bigend;      /* PCM */
};
/* the track's next packet: 1, with its time in seconds in *ts (or -1 if
 * not known); 0 at the end.  The bytes stay valid until the next call. */
typedef int (*nsv_apull)(void *ctx, const unsigned char **d, size_t *len,
		double *ts);
struct nsv_adec;
struct nsv_adec *nsv_adec_new(const struct nsv_acfg *c, nsv_apull pull,
		void *pctx);
void nsv_adec_free(struct nsv_adec *a);
int nsv_adec_channels(const struct nsv_adec *a);
unsigned long nsv_adec_rate(const struct nsv_adec *a);
/* the packets have been moved to at or before sec: drop up to sec */
void nsv_adec_seek(struct nsv_adec *a, double sec);
/* as nsvideo_read_audio, through v's kept-sound buffer */
long nsv_adec_read(struct nsv *v, struct nsv_adec *a, short *out,
		long max_frames);

/* a libvpx picture into v->pic (nsv_webm.c, also for MP4): 1, or 0 if it
 * cannot be shown */
struct vpx_image;
int nsv_vpx_pic(struct nsv *v, struct vpx_image *img);

/* AV1 through dav1d (nsv_av1.c), for the WebM and MP4 backends */
struct nsv_av1;
/* the next temporal unit: 1 with a malloc'd copy in *buf (taken over),
 * its time in nanoseconds in *ts; 0 at the end; -1 on an error */
typedef int (*nsv_av1_feed)(struct nsv *v, unsigned char **buf,
		size_t *len, int64_t *ts);
struct nsv_av1 *nsv_av1_new(void);
void nsv_av1_free(struct nsv_av1 *a);
void nsv_av1_flush(struct nsv_av1 *a);
/* the next picture into v->pic: 1 (*pts in seconds), 0 end, -1 error */
int nsv_av1_frame(struct nsv *v, struct nsv_av1 *a, nsv_av1_feed feed,
		double *pts);

#endif
