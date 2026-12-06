/*
 * nsvideo.c - lbvideo.dll: the video decoders behind port/include/
 * nsvideo.h (NetSurf legacy-Windows port)
 *
 * This file holds the public functions, the container sniffing, the
 * picture conversion to RGB and the sound helpers; the containers and
 * their decoders are in the backends (nsv_int.h):
 *   nsv_mpeg.c  MPEG-1 program streams: pl_mpeg (Dominic Szablewski, MIT)
 *   nsv_ogg.c   Ogg Theora: libtheora (Xiph, BSD-3), with Vorbis or Opus
 *   nsv_webm.c  WebM/Matroska: nestegg (ISC) with VP8/VP9 (libvpx,
 *               BSD-3) or AV1 (dav1d, BSD-2), Vorbis or Opus sound
 *   nsv_mp4.c   MP4: minimp4 (CC0) with AV1 or VP9
 * See CREDITS.md for the licences.  Written for C89 and MSVC 4.1
 * onwards.
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"

int nsvideo_version(void)
{
	return NSVIDEO_ABI_VERSION;
}

/* the backends compiled in decide (each can be left out of a build) */
int nsvideo_formats(void)
{
	return (1 << NSVIDEO_MPEG1)
		| (nsv_mpeg2_available() ? 1 << NSVIDEO_MPEG2 : 0)
#ifdef NSVIDEO_HAVE_THEORA
		| (1 << NSVIDEO_THEORA)
#endif
#ifdef NSVIDEO_HAVE_VPX
		| (1 << NSVIDEO_VP8) | (1 << NSVIDEO_VP9)
#endif
#ifdef NSVIDEO_HAVE_AV1
		| (1 << NSVIDEO_AV1)
#endif
		;
}

int nsvideo_sniff(const unsigned char *d, size_t n)
{
	if (d == NULL || n < 4)
		return 0;
	if (d[0] == 0 && d[1] == 0 && d[2] == 1 && (d[3] == 0xba || d[3] == 0xb3))
		return 1;
	if (memcmp(d, "OggS", 4) == 0)
		return 2;
	if (d[0] == 0x1a && d[1] == 0x45 && d[2] == 0xdf && d[3] == 0xa3)
		return 3;
	if (n >= 8 && memcmp(d + 4, "ftyp", 4) == 0)
		return 4;
	return 0;
}

static const struct nsv_ops *nsv_backend(int kind)
{
	switch (kind) {
	case 1:
		return &nsv_mpeg_ops;
#ifdef NSVIDEO_HAVE_OGG
	case 2:
		return &nsv_ogg_ops;
#endif
#ifdef NSVIDEO_HAVE_WEBM
	case 3:
		return &nsv_webm_ops;
#endif
#ifdef NSVIDEO_HAVE_MP4
	case 4:
		return &nsv_mp4_ops;
#endif
	}
	return NULL;
}

void *nsvideo_open(const unsigned char *data, size_t len, int allowed,
		int *err)
{
	struct nsv *v;
	int e;

	if (err == NULL)
		return NULL;
	*err = NSVIDEO_ERR_ARGS;
	if (data == NULL || len == 0)
		return NULL;
	*err = NSVIDEO_ERR_FORMAT;
	v = calloc(1, sizeof *v);
	if (v == NULL) {
		*err = NSVIDEO_ERR_NOMEM;
		return NULL;
	}
	v->ops = nsv_backend(nsvideo_sniff(data, len));
	if (v->ops == NULL) {
		free(v);
		return NULL;
	}
	v->data = malloc(len);
	if (v->data == NULL) {
		free(v);
		*err = NSVIDEO_ERR_NOMEM;
		return NULL;
	}
	memcpy(v->data, data, len);
	v->len = len;
	v->allowed = allowed;
	e = v->ops->open(v);
	if (e == NSVIDEO_OK && (v->info.width <= 0 || v->info.height <= 0))
		e = NSVIDEO_ERR_DECODE;
	if (e == NSVIDEO_OK && !(allowed & (1 << v->info.format)))
		e = NSVIDEO_ERR_FORMAT;
	if (e != NSVIDEO_OK) {
		nsvideo_close(v);
		*err = e;
		return NULL;
	}
	if (v->info.display_width <= 0 || v->info.display_height <= 0) {
		v->info.display_width = v->info.width;
		v->info.display_height = v->info.height;
	}
	*err = NSVIDEO_OK;
	return v;
}

/* an MP4 whose index (moov) is whole within its first n bytes */
static int nsv_moov_first(const unsigned char *d, size_t n)
{
	size_t off = 0;

	while (off + 8 <= n) {
		unsigned long sz = ((unsigned long)d[off] << 24) |
			((unsigned long)d[off + 1] << 16) |
			((unsigned long)d[off + 2] << 8) | d[off + 3];
		if (memcmp(d + off + 4, "moov", 4) == 0)
			return sz >= 8 && sz <= n - off;
		if (memcmp(d + off + 4, "mdat", 4) == 0 || sz < 8)
			return 0;       /* (64-bit and to-the-end sizes too) */
		off += sz;
	}
	return 0;
}

int nsvideo_probe(const unsigned char *head, size_t hlen,
		const unsigned char *tail, size_t tlen, size_t total,
		int allowed, nsvideo_info *info)
{
	struct nsv *v;
	int kind, e;

	if (head == NULL || hlen == 0 || info == NULL)
		return NSVIDEO_ERR_ARGS;
	kind = nsvideo_sniff(head, hlen);
	if (nsv_backend(kind) == NULL)
		return NSVIDEO_ERR_FORMAT;
	if (total != 0 && hlen >= total) {
		tail = NULL;    /* the whole file */
		tlen = 0;
	} else if (tail == NULL || tlen == 0 || total == 0 || tlen > total) {
		/* the length of MPEG and Ogg files is at their end, and so
		 * is an MP4's index unless it was moved to the front; WebM
		 * says it in its head */
		if (kind == 1 || kind == 2 ||
		    (kind == 4 && !nsv_moov_first(head, hlen)))
			return NSVIDEO_PROBE_TAIL;
		tail = NULL;
		tlen = 0;
	} else if (hlen + tlen >= total) {
		/* the two overlap: the rest of the file after head */
		size_t skip = hlen - (total - tlen);
		tail += skip;
		tlen -= skip;
	}
	v = calloc(1, sizeof *v);
	if (v == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->ops = nsv_backend(kind);
	if (kind == 4) {
		/* MP4 reads by offset: the head, and the tail at its place */
		v->len = hlen;
		v->ptail = tail;
		v->ptlen = tlen;
		v->ptotal = tail != NULL ? total : 0;
	} else {
		/* the others scan: the head and the tail joined (the Ogg and
		 * MPEG readers find their way across the join) */
		v->len = hlen + tlen;
	}
	v->data = malloc(v->len);
	if (v->data == NULL) {
		free(v);
		return NSVIDEO_ERR_NOMEM;
	}
	memcpy(v->data, head, hlen);
	if (kind != 4 && tlen > 0)
		memcpy(v->data + hlen, tail, tlen);
	v->allowed = allowed & NSVIDEO_ALL;     /* no sound: not needed */
	e = v->ops->open(v);
	if (e == NSVIDEO_OK && (v->info.width <= 0 || v->info.height <= 0 ||
			!(v->info.duration > 0)))
		e = NSVIDEO_ERR_DECODE;
	if (e == NSVIDEO_OK && !(allowed & (1 << v->info.format)))
		e = NSVIDEO_ERR_FORMAT;
	if (e == NSVIDEO_OK) {
		if (v->info.display_width <= 0 || v->info.display_height <= 0) {
			v->info.display_width = v->info.width;
			v->info.display_height = v->info.height;
		}
		*info = v->info;
	}
	nsvideo_close(v);
	return e;
}

int nsvideo_get_info(void *vv, nsvideo_info *info)
{
	struct nsv *v = vv;

	if (v == NULL || info == NULL)
		return NSVIDEO_ERR_ARGS;
	*info = v->info;
	return NSVIDEO_OK;
}

int nsvideo_next_frame(void *vv, double *pts)
{
	struct nsv *v = vv;
	double t = 0;
	int r;

	if (v == NULL)
		return -1;
	r = v->ops->next_frame(v, &t);
	if (r == 1)
		v->have_pic = 1;
	if (pts != NULL)
		*pts = t;
	return r;
}

long nsvideo_read_audio(void *vv, short *out, long max_frames)
{
	struct nsv *v = vv;

	if (v == NULL || out == NULL || max_frames <= 0 ||
	    v->info.audio_format == 0 || v->ops->read_audio == NULL)
		return 0;
	return v->ops->read_audio(v, out, max_frames);
}

int nsvideo_seek(void *vv, double sec)
{
	struct nsv *v = vv;

	if (v == NULL)
		return NSVIDEO_ERR_ARGS;
	if (sec < 0)
		sec = 0;
	return v->ops->seek(v, sec);
}

int nsvideo_seek_audio(void *vv, double sec)
{
	struct nsv *v = vv;

	if (v == NULL)
		return NSVIDEO_ERR_ARGS;
	if (v->info.audio_format == 0 || v->ops->seek_audio == NULL)
		return NSVIDEO_OK;
	if (sec < 0)
		sec = 0;
	nsv_audio_drop(v);
	return v->ops->seek_audio(v, sec);
}

void nsvideo_close(void *vv)
{
	struct nsv *v = vv;

	if (v == NULL)
		return;
	if (v->ops != NULL && v->ops->close != NULL)
		v->ops->close(v);
	free(v->abuf);
	free(v->data);
	free(v);
}

/* ---- YUV to RGB -------------------------------------------------------- */

/*
 * Table lookups rather than multiplies (slow on a 486).  The tables are
 * for one matrix and range at a time, rebuilt when a picture needs
 * another; frame_pixels runs on one thread (nsvideo.h).
 */
static long nsv_ty[256], nsv_tr[256], nsv_tgu[256], nsv_tgv[256], nsv_tb[256];
static int nsv_tkey = -1;
static unsigned char nsv_clip[1024];    /* index + 384, clamped to 0..255 */

static void nsv_tables(int full, int bt709)
{
	/* 16.16 fixed point coefficients */
	long ky, kr, kgu, kgv, kb;
	int i, key = full * 2 + bt709;

	if (key == nsv_tkey)
		return;
	if (full) {
		ky = 65536L;
		kr = bt709 ? 103206L : 91881L;  /* 1.5748, 1.402 */
		kgu = bt709 ? 12276L : 22554L;  /* 0.1873, 0.3441 */
		kgv = bt709 ? 30679L : 46802L;  /* 0.4681, 0.7141 */
		kb = bt709 ? 121609L : 116130L; /* 1.8556, 1.772 */
	} else {
		ky = 76309L;                    /* 1.1644 */
		kr = bt709 ? 117489L : 104597L; /* 1.7927, 1.5960 */
		kgu = bt709 ? 13975L : 25675L;  /* 0.2132, 0.3918 */
		kgv = bt709 ? 34925L : 53279L;  /* 0.5329, 0.8130 */
		kb = bt709 ? 138438L : 132201L; /* 2.1124, 2.0172 */
	}
	for (i = 0; i < 256; i++) {
		nsv_ty[i] = (full ? i : i - 16) * ky + 32768L;
		nsv_tr[i] = (i - 128) * kr;
		nsv_tgu[i] = (i - 128) * kgu;
		nsv_tgv[i] = (i - 128) * kgv;
		nsv_tb[i] = (i - 128) * kb;
	}
	for (i = 0; i < 1024; i++)
		nsv_clip[i] = (unsigned char)(i < 384 ? 0 : i > 384 + 255 ?
				255 : i - 384);
	nsv_tkey = key;
}

#define NSV_CLIP(x) nsv_clip[(((x) >> 16) + 384) & 1023]

/* a sample of plane p at (x, y), as 8 bits */
static int nsv_sample(const struct nsv_pic *p, int pl, int x, int y)
{
	const unsigned char *row = p->plane[pl] + (long)y * p->stride[pl];

	if (p->depth > 8) {
		unsigned int s = ((const unsigned short *)row)[x];
		s >>= p->depth - 8;
		return s > 255 ? 255 : (int)s;
	}
	return row[x];
}

int nsvideo_frame_pixels(void *vv, unsigned char *out, long stride,
		int layout)
{
	struct nsv *v = vv;
	const struct nsv_pic *p;
	int x, y, ri, bi, w, h;

	if (v == NULL || out == NULL || !v->have_pic)
		return NSVIDEO_ERR_ARGS;
	p = &v->pic;
	nsv_tables(p->full_range, p->bt709);
	ri = layout == NSVIDEO_BGRA ? 2 : 0;
	bi = 2 - ri;
	/* the caller's buffer is info.width x info.height: a stream that
	 * changes size later is cut to it */
	w = p->w < v->info.width ? p->w : v->info.width;
	h = p->h < v->info.height ? p->h : v->info.height;

	if (p->gbr) {
		for (y = 0; y < h; y++) {
			unsigned char *o = out + (long)y * stride;
			for (x = 0; x < w; x++) {
				o[ri] = (unsigned char)nsv_sample(p, 2, x >> p->xs,
						y >> p->ys);
				o[1] = (unsigned char)nsv_sample(p, 0, x, y);
				o[bi] = (unsigned char)nsv_sample(p, 1, x >> p->xs,
						y >> p->ys);
				o[3] = 255;
				o += 4;
			}
		}
		return NSVIDEO_OK;
	}

	if (p->depth == 8 && p->xs == 1) {
		/* the usual 8-bit 4:2:0 / 4:2:2: one chroma pair per two
		 * pixels */
		for (y = 0; y < h; y++) {
			const unsigned char *py = p->plane[0] + (long)y * p->stride[0];
			const unsigned char *pu = p->plane[1] +
				(long)(y >> p->ys) * p->stride[1];
			const unsigned char *pv = p->plane[2] +
				(long)(y >> p->ys) * p->stride[2];
			unsigned char *o = out + (long)y * stride;
			for (x = 0; x + 1 < w; x += 2) {
				long r = nsv_tr[*pv], b = nsv_tb[*pu];
				long g = nsv_tgu[*pu] + nsv_tgv[*pv];
				long l = nsv_ty[py[0]];
				o[ri] = NSV_CLIP(l + r);
				o[1] = NSV_CLIP(l - g);
				o[bi] = NSV_CLIP(l + b);
				o[3] = 255;
				l = nsv_ty[py[1]];
				o[4 + ri] = NSV_CLIP(l + r);
				o[5] = NSV_CLIP(l - g);
				o[4 + bi] = NSV_CLIP(l + b);
				o[7] = 255;
				o += 8;
				py += 2;
				pu++;
				pv++;
			}
			if (x < w) {
				long l = nsv_ty[*py];
				o[ri] = NSV_CLIP(l + nsv_tr[*pv]);
				o[1] = NSV_CLIP(l - nsv_tgu[*pu] - nsv_tgv[*pv]);
				o[bi] = NSV_CLIP(l + nsv_tb[*pu]);
				o[3] = 255;
			}
		}
		return NSVIDEO_OK;
	}

	/* anything else: 4:4:4, 4:4:0, more than 8 bits */
	for (y = 0; y < h; y++) {
		unsigned char *o = out + (long)y * stride;
		for (x = 0; x < w; x++) {
			int cu = nsv_sample(p, 1, x >> p->xs, y >> p->ys);
			int cv = nsv_sample(p, 2, x >> p->xs, y >> p->ys);
			long l = nsv_ty[nsv_sample(p, 0, x, y)];
			o[ri] = NSV_CLIP(l + nsv_tr[cv]);
			o[1] = NSV_CLIP(l - nsv_tgu[cu] - nsv_tgv[cv]);
			o[bi] = NSV_CLIP(l + nsv_tb[cu]);
			o[3] = 255;
			o += 4;
		}
	}
	return NSVIDEO_OK;
}

/* ---- sound helpers ------------------------------------------------------ */

int nsv_audio_keep(struct nsv *v, const short *pcm, long n)
{
	int ch = v->info.channels;
	long have = v->alen - v->apos;

	if (n <= 0)
		return NSVIDEO_OK;
	/* move what is left to the front, then grow */
	if (v->apos > 0 && have > 0)
		memmove(v->abuf, v->abuf + v->apos * ch,
				(size_t)have * ch * sizeof(short));
	v->alen = have > 0 ? have : 0;
	v->apos = 0;
	if (v->alen + n > v->acap) {
		long cap = (v->alen + n) * 2;
		short *nb = realloc(v->abuf, (size_t)cap * ch * sizeof(short));
		if (nb == NULL)
			return NSVIDEO_ERR_NOMEM;
		v->abuf = nb;
		v->acap = cap;
	}
	memcpy(v->abuf + v->alen * ch, pcm, (size_t)n * ch * sizeof(short));
	v->alen += n;
	return NSVIDEO_OK;
}

long nsv_audio_take(struct nsv *v, short *out, long max_frames)
{
	int ch = v->info.channels;
	long n = v->alen - v->apos;

	if (n > max_frames)
		n = max_frames;
	if (n <= 0)
		return 0;
	memcpy(out, v->abuf + v->apos * ch, (size_t)n * ch * sizeof(short));
	v->apos += n;
	return n;
}

void nsv_audio_drop(struct nsv *v)
{
	v->alen = 0;
	v->apos = 0;
}

short nsv_f2s(float f)
{
	long s = (long)(f * 32767.0f + (f >= 0 ? 0.5f : -0.5f));

	if (s > 32767)
		s = 32767;
	else if (s < -32768)
		s = -32768;
	return (short)s;
}

/*
 * Down to stereo, Vorbis/Opus channel order (as nsaudio.c mixes): fronts
 * at full weight, centre and surrounds at 1/sqrt(2), the LFE left out,
 * then scaled so nothing clips.
 */
void nsv_downmix(const short *src, int ch, long n, short *dst)
{
	/* role of each channel: 0 left, 1 right, 2 centre, 3 LFE */
	static const signed char role[6][8] = {
		{ 0, 2, 1 },
		{ 0, 1, 0, 1 },
		{ 0, 2, 1, 0, 1 },
		{ 0, 2, 1, 0, 1, 3 },
		{ 0, 2, 1, 0, 1, 2, 3 },
		{ 0, 2, 1, 0, 1, 0, 1, 3 }
	};
	long i, l, r, norm;
	int c;

	if (ch <= 2) {
		memmove(dst, src, (size_t)n * ch * sizeof(short));
		return;
	}
	if (ch > 8)
		ch = 8;
	/* weights in Q8: fronts 256, others 181; norm = one side's total */
	norm = 0;
	for (c = 0; c < ch; c++) {
		int ro = role[ch - 3][c];
		norm += ro == 0 ? (c < 3 ? 256 : 181) : ro == 2 ? 181 : 0;
	}
	if (norm <= 0)
		norm = 256;
	for (i = 0; i < n; i++) {
		const short *s = src + i * ch;
		l = r = 0;
		for (c = 0; c < ch; c++) {
			int ro = role[ch - 3][c];
			long w = c < 3 ? 256 : 181;
			if (ro == 0)
				l += s[c] * w;
			else if (ro == 1)
				r += s[c] * w;
			else if (ro == 2) {
				l += s[c] * 181L;
				r += s[c] * 181L;
			}
		}
		dst[i * 2] = (short)(l / norm);
		dst[i * 2 + 1] = (short)(r / norm);
	}
}
