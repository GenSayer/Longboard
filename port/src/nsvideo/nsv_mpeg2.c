/*
 * nsv_mpeg2.c - lbvideo.dll's MPEG-2 backend (NetSurf legacy-Windows port)
 *
 * nsv_mpeg.c hands MPEG-2 files here (pl_mpeg reads MPEG-1 only, its
 * demuxer included).  The program stream is read here (MPEG-1 and MPEG-2
 * pack and PES headers), the pictures are decoded by lbmpeg2.dll
 * (libmpeg2, GPL-2.0-or-later, port/include/nsmpeg2.h), which is loaded
 * at run time so that lbvideo.dll itself holds no GPL code, and the MPEG
 * audio (MP2, or MP3) is decoded by libmad through nsv_aud.c.  Without
 * lbmpeg2.dll MPEG-2 files are refused.  A static build links it in.
 *
 * The open scan lists the packets that start an I picture, with their
 * times, for seeking; it also gives the length.  A bare elementary stream
 * (.m2v) plays too, timed by counting frames.
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"
#include "nsmpeg2.h"

/* ---- lbmpeg2.dll ------------------------------------------------------ */

#if defined(_WIN32) && !defined(NS_STATIC_CODECS)
#include <windows.h>

static struct {
	int state;              /* 0 not tried, 1 loaded, -1 missing */
	nsmpeg2_new_fn new_;
	nsmpeg2_free_fn free_;
	nsmpeg2_reset_fn reset;
	nsmpeg2_tag_fn tag;
	nsmpeg2_feed_fn feed;
	nsmpeg2_flush_fn flush;
	nsmpeg2_run_fn run;
} nsv_m2;

int nsv_mpeg2_available(void)
{
	HMODULE h;
	nsmpeg2_version_fn ver;

	if (nsv_m2.state != 0)
		return nsv_m2.state > 0;
	nsv_m2.state = -1;
	h = LoadLibraryA("lbmpeg2.dll");
	if (h == NULL)
		return 0;
	ver = (nsmpeg2_version_fn)GetProcAddress(h, "nsmpeg2_version");
	nsv_m2.new_ = (nsmpeg2_new_fn)GetProcAddress(h, "nsmpeg2_new");
	nsv_m2.free_ = (nsmpeg2_free_fn)GetProcAddress(h, "nsmpeg2_free");
	nsv_m2.reset = (nsmpeg2_reset_fn)GetProcAddress(h, "nsmpeg2_reset");
	nsv_m2.tag = (nsmpeg2_tag_fn)GetProcAddress(h, "nsmpeg2_tag");
	nsv_m2.feed = (nsmpeg2_feed_fn)GetProcAddress(h, "nsmpeg2_feed");
	nsv_m2.flush = (nsmpeg2_flush_fn)GetProcAddress(h, "nsmpeg2_flush");
	nsv_m2.run = (nsmpeg2_run_fn)GetProcAddress(h, "nsmpeg2_run");
	if (ver == NULL || ver() != NSMPEG2_ABI_VERSION || nsv_m2.new_ == NULL ||
	    nsv_m2.free_ == NULL || nsv_m2.reset == NULL || nsv_m2.tag == NULL ||
	    nsv_m2.feed == NULL || nsv_m2.flush == NULL || nsv_m2.run == NULL) {
		FreeLibrary(h);
		return 0;
	}
	nsv_m2.state = 1;
	return 1;
}

#define M2_NEW() nsv_m2.new_()
#define M2_FREE(d) nsv_m2.free_(d)
#define M2_RESET(d, f) nsv_m2.reset(d, f)
#define M2_TAG(d, t) nsv_m2.tag(d, t)
#define M2_FEED(d, b, n) nsv_m2.feed(d, b, n)
#define M2_FLUSH(d) nsv_m2.flush(d)
#define M2_RUN(d, p) nsv_m2.run(d, p)

#elif defined(NS_STATIC_CODECS)

int nsv_mpeg2_available(void)
{
	return 1;
}

#define M2_NEW() nsmpeg2_new()
#define M2_FREE(d) nsmpeg2_free(d)
#define M2_RESET(d, f) nsmpeg2_reset(d, f)
#define M2_TAG(d, t) nsmpeg2_tag(d, t)
#define M2_FEED(d, b, n) nsmpeg2_feed(d, b, n)
#define M2_FLUSH(d) nsmpeg2_flush(d)
#define M2_RUN(d, p) nsmpeg2_run(d, p)

#else

/* elsewhere there is no run-time loading yet: MPEG-2 is refused */
int nsv_mpeg2_available(void)
{
	return 0;
}

#define M2_NEW() NULL
#define M2_FREE(d) ((void)(d))
#define M2_RESET(d, f) ((void)(d))
#define M2_TAG(d, t) ((void)(d))
#define M2_FEED(d, b, n) 0
#define M2_FLUSH(d) ((void)(d))
#define M2_RUN(d, p) NSMPEG2_ERROR

#endif

/* ---- the program stream -------------------------------------------------- */

#define NSV_PS_VIDEO 0xe0
#define NSV_PS_AUDIO 0xc0

/* a 33-bit PES time stamp at p, in seconds */
static double nsv_ps_ts(const unsigned char *p)
{
	unsigned long lo = ((unsigned long)p[1] << 22) |
		((unsigned long)(p[2] >> 1) << 15) |
		((unsigned long)p[3] << 7) | (unsigned long)(p[4] >> 1);

	return ((double)((p[0] >> 1) & 7) * 1073741824.0 + (double)lo) /
		90000.0;
}

/* the next PES packet of stream sid from *off: its payload in *d, *n and
 * its time stamp in *pts (-1 if none); 1, or 0 at the end.  *start gets
 * the packet's own offset (to read it again from there) */
static int nsv_ps_next(const unsigned char *b, size_t len, size_t *off,
		int sid, const unsigned char **d, size_t *n, double *pts,
		size_t *start)
{
	size_t i = *off;

	while (i + 4 <= len) {
		int c;
		size_t plen, end, h;
		double t = -1;
		if (b[i] != 0 || b[i + 1] != 0 || b[i + 2] != 1) {
			i++;
			continue;
		}
		c = b[i + 3];
		if (c == 0xba) {        /* pack header: MPEG-2, or MPEG-1 */
			if (i + 14 <= len && (b[i + 4] & 0xc0) == 0x40)
				i += 14 + (b[i + 13] & 7);
			else
				i += 12;
			continue;
		}
		if (c < 0xbb) {         /* program end, or not at a packet */
			i += c == 0xb9 ? 4 : 1;
			continue;
		}
		/* the system header and every PES packet: a 16-bit length */
		if (i + 6 > len)
			break;
		plen = ((size_t)b[i + 4] << 8) | b[i + 5];
		end = i + 6 + plen;
		if (end > len)
			end = len;
		if (c != sid) {
			i = end;
			continue;
		}
		h = i + 6;
		if (h < end && (b[h] & 0xc0) == 0x80) {
			/* MPEG-2 PES header: flags, then its length */
			if (h + 3 > end) {
				i = end;
				continue;
			}
			if ((b[h + 1] & 0x80) && h + 8 <= end)
				t = nsv_ps_ts(b + h + 3);
			h += 3 + (size_t)b[h + 2];
		} else {
			/* MPEG-1: stuffing, buffer size, time stamps */
			while (h < end && b[h] == 0xff)
				h++;
			if (h < end && (b[h] & 0xc0) == 0x40)
				h += 2;
			if (h < end && (b[h] & 0xe0) == 0x20) {
				if (h + 5 <= end)
					t = nsv_ps_ts(b + h);
				h += (b[h] & 0x10) ? 10 : 5;
			} else {
				h++;
			}
		}
		if (h >= end) {
			i = end;
			continue;
		}
		*start = i;
		*off = end;
		*d = b + h;
		*n = end - h;
		*pts = t;
		return 1;
	}
	*off = len;
	return 0;
}

/* the coding type of the first picture starting in d[0..n): 1 I, 2 P,
 * 3 B, 0 none */
static int nsv_ps_pictype(const unsigned char *d, size_t n)
{
	size_t i;

	for (i = 0; i + 6 <= n; i++)
		if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1 && d[i + 3] == 0)
			return (d[i + 5] >> 3) & 7;
	return 0;
}

/* ---- the video side ----------------------------------------------------- */

struct nsv_m2key {
	size_t off;             /* the packet holding an I picture's start */
	double t;               /* its time, from the stream's start */
};

struct nsv_m2 {
	void *dec;              /* nsmpeg2 */
	int es;                 /* an elementary stream, no packets */
	size_t off;             /* the next packet (or ES bytes) */
	int eof;
	double start;           /* the first video time stamp */
	struct nsv_m2key *key;
	long nkey;
	double fps, last;
	nsmpeg2_pic pic;
	int pending;            /* a seek decoded the next frame already */
	double pend_pts;
};

/* the sound: its own reading position */
struct nsv_m2a {
	size_t off;
	double start;
	struct nsv_adec *dec;
};

/* more bytes for the decoder: 1, or 0 at the end */
static int nsv_m2_feed(struct nsv *v, struct nsv_m2 *m)
{
	const unsigned char *d;
	size_t n, at;
	double t;

	if (m->es) {
		if (m->off < v->len) {
			n = v->len - m->off < 65536 ? v->len - m->off : 65536;
			if (!M2_FEED(m->dec, v->data + m->off, n))
				return 0;
			m->off += n;
			return 1;
		}
	} else if (nsv_ps_next(v->data, v->len, &m->off, NSV_PS_VIDEO, &d, &n,
			&t, &at)) {
		/* the picture starting in it gets its time (in ms, +1 so a
		 * tag is never 0) */
		if (t >= 0 && t >= m->start)
			M2_TAG(m->dec, (unsigned long)((t - m->start) * 1000.0 +
					0.5) + 1);
		return M2_FEED(m->dec, d, n);
	}
	if (m->eof)
		return 0;
	m->eof = 1;
	M2_FLUSH(m->dec);
	return 1;
}

/* the next picture into v->pic: 1, 0 at the end, -1 error */
static int nsv_m2_frame(struct nsv *v, struct nsv_m2 *m, double *pts)
{
	for (;;) {
		int r = M2_RUN(m->dec, &m->pic);
		if (r == NSMPEG2_PICTURE) {
			nsmpeg2_pic *p = &m->pic;
			double t = p->has_tag ? (double)(p->tag - 1) / 1000.0 :
				m->last + 1.0 / m->fps;
			m->last = t;
			v->pic.plane[0] = p->plane[0];
			v->pic.plane[1] = p->plane[1];
			v->pic.plane[2] = p->plane[2];
			v->pic.stride[0] = p->stride[0];
			v->pic.stride[1] = p->stride[1];
			v->pic.stride[2] = p->stride[2];
			v->pic.w = p->pic_width;
			v->pic.h = p->pic_height;
			v->pic.xs = p->width > p->chroma_width;
			v->pic.ys = p->height > p->chroma_height;
			v->pic.depth = 8;
			v->pic.full_range = 0;
			v->pic.bt709 = p->matrix == 1;
			v->pic.gbr = 0;
			*pts = t;
			return 1;
		}
		if (r == NSMPEG2_ERROR)
			return -1;
		if (r == NSMPEG2_MORE && !nsv_m2_feed(v, m))
			return 0;
	}
}

static void nsv_m2_rewind(struct nsv_m2 *m)
{
	M2_RESET(m->dec, 1);
	m->off = 0;
	m->eof = 0;
	m->pending = 0;
	m->last = -1.0 / m->fps;
}

static int nsv_m2_audio_pull(void *ctx, const unsigned char **d, size_t *len,
		double *ts)
{
	struct nsv *v = ctx;
	struct nsv_m2a *a = v->apriv;
	double t;
	size_t at;

	if (!nsv_ps_next(v->data, v->len, &a->off, NSV_PS_AUDIO, d, len, &t,
			&at))
		return 0;
	*ts = t >= 0 ? t - a->start : -1;
	return 1;
}

static int nsv_m2_open(struct nsv *v)
{
	struct nsv_m2 *m;
	const unsigned char *d = NULL;
	size_t n = 0, at, off;
	double t, lastt = -1;
	long cap = 0;
	int have_audio = 0, r;

	v->info.format = NSVIDEO_MPEG2;
	if (!(v->allowed & (1 << NSVIDEO_MPEG2)) || !nsv_mpeg2_available())
		return NSVIDEO_ERR_FORMAT;
	m = calloc(1, sizeof *m);
	if (m == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->priv = m;
	m->dec = M2_NEW();
	if (m->dec == NULL)
		return NSVIDEO_ERR_NOMEM;
	m->es = v->data[3] == 0xb3;
	m->start = -1;

	/* the packets: the first time stamp, the I pictures, the last time
	 * stamp, and whether there is MPEG audio */
	if (!m->es) {
		off = 0;
		while (nsv_ps_next(v->data, v->len, &off, NSV_PS_VIDEO, &d, &n,
				&t, &at)) {
			if (t < 0)
				continue;
			if (m->start < 0 || t < m->start)
				m->start = t;
			if (t > lastt)
				lastt = t;
			if (nsv_ps_pictype(d, n) == 1) {
				if (m->nkey == cap) {
					struct nsv_m2key *nk;
					cap = cap ? cap * 2 : 64;
					nk = realloc(m->key, (size_t)cap * sizeof *nk);
					if (nk == NULL)
						return NSVIDEO_ERR_NOMEM;
					m->key = nk;
				}
				m->key[m->nkey].off = at;
				m->key[m->nkey].t = t;
				m->nkey++;
			}
		}
		if (m->start < 0)
			return NSVIDEO_ERR_DECODE;
		off = 0;
		have_audio = nsv_ps_next(v->data, v->len, &off, NSV_PS_AUDIO, &d,
				&n, &t, &at);
	}

	/* the sequence header: sizes and frame rate */
	m->fps = 25.0;
	do {
		r = M2_RUN(m->dec, &m->pic);
		if (r == NSMPEG2_MORE && !nsv_m2_feed(v, m))
			r = NSMPEG2_ERROR;
	} while (r == NSMPEG2_MORE || r == NSMPEG2_PICTURE);
	if (r != NSMPEG2_SEQUENCE || m->pic.pic_width <= 0)
		return NSVIDEO_ERR_DECODE;
	m->fps = m->pic.fps > 1 && m->pic.fps < 200 ? m->pic.fps : 25.0;
	v->info.width = m->pic.pic_width;
	v->info.height = m->pic.pic_height;
	v->info.fps = m->fps;
	v->info.display_width = v->info.width;
	v->info.display_height = v->info.height;
	if (m->pic.pixel_w > 0 && m->pic.pixel_h > 0 &&
	    m->pic.pixel_w != m->pic.pixel_h)
		v->info.display_width = (int)((double)v->info.width *
			m->pic.pixel_w / m->pic.pixel_h + 0.5);
	if (m->es) {
		/* no time stamps: count the frames once */
		long frames = 0;
		double dummy;
		nsv_m2_rewind(m);
		while (nsv_m2_frame(v, m, &dummy) == 1)
			frames++;
		v->info.duration = frames / m->fps;
	} else {
		v->info.duration = lastt - m->start + 1.0 / m->fps;
	}
	nsv_m2_rewind(m);

	if (have_audio && (v->allowed & (1 << NSAUDIO_MPEG))) {
		struct nsv_m2a *a = calloc(1, sizeof *a);
		struct nsv_acfg c;
		static const unsigned long rates[3] = { 44100, 48000, 32000 };
		if (a == NULL)
			return NSVIDEO_ERR_NOMEM;
		v->apriv = a;
		a->start = m->start;
		/* the first frame header: the rate (libmad follows any
		 * change; nsv_aud.c takes the channels from it) */
		memset(&c, 0, sizeof c);
		c.format = NSAUDIO_MPEG;
		c.channels = 2;
		if (n >= 4 && d[0] == 0xff && (d[1] & 0xe0) == 0xe0 &&
		    ((d[2] >> 2) & 3) != 3) {
			int ver = (d[1] >> 3) & 3;      /* 3 MPEG-1, 2 MPEG-2 */
			c.rate = rates[(d[2] >> 2) & 3];
			if (ver != 3)
				c.rate /= ver == 2 ? 2 : 4;
		}
		if (c.rate == 0)
			c.rate = 44100;
		a->dec = nsv_adec_new(&c, nsv_m2_audio_pull, v);
		if (a->dec != NULL) {
			v->info.audio_format = NSAUDIO_MPEG;
			v->info.rate = c.rate;
			v->info.channels = nsv_adec_channels(a->dec) > 2 ? 2 :
				nsv_adec_channels(a->dec);
		}
	}
	return NSVIDEO_OK;
}

static int nsv_m2_next_frame(struct nsv *v, double *pts)
{
	struct nsv_m2 *m = v->priv;

	if (m->pending) {
		m->pending = 0;
		*pts = m->pend_pts;
		return 1;
	}
	return nsv_m2_frame(v, m, pts);
}

/* from the last I picture at or before sec, decoded up to it */
static int nsv_m2_seek(struct nsv *v, double sec)
{
	struct nsv_m2 *m = v->priv;
	double eps = 0.5 / m->fps;
	long i, k = -1;

	for (i = 0; i < m->nkey; i++)
		if (m->key[i].t - m->start <= sec + eps)
			k = i;
	if (k >= 0 && sec > 0) {
		/* the sequence header is kept: start at the I picture */
		M2_RESET(m->dec, 0);
		m->off = m->key[k].off;
		m->eof = 0;
		m->pending = 0;
		m->last = m->key[k].t - m->start - 1.0 / m->fps;
	} else {
		nsv_m2_rewind(m);
	}
	if (sec <= 0)
		return NSVIDEO_OK;
	for (;;) {
		double pts = 0;
		int r = nsv_m2_frame(v, m, &pts);
		if (r <= 0)
			return r == 0 ? NSVIDEO_OK : NSVIDEO_ERR_DECODE;
		if (pts + eps >= sec) {
			m->pending = 1;
			m->pend_pts = pts;
			return NSVIDEO_OK;
		}
	}
}

static long nsv_m2_read_audio(struct nsv *v, short *out, long max_frames)
{
	struct nsv_m2a *a = v->apriv;

	if (a == NULL || a->dec == NULL)
		return 0;
	return nsv_adec_read(v, a->dec, out, max_frames);
}

/* from the last audio packet stamped at or before sec */
static int nsv_m2_seek_audio(struct nsv *v, double sec)
{
	struct nsv_m2a *a = v->apriv;
	const unsigned char *d;
	size_t n, at, off = 0, from = 0;
	double t;

	if (a == NULL || a->dec == NULL)
		return NSVIDEO_OK;
	while (sec > 0 && nsv_ps_next(v->data, v->len, &off, NSV_PS_AUDIO, &d,
			&n, &t, &at)) {
		if (t < 0)
			continue;
		if (t - a->start > sec)
			break;
		from = at;
	}
	a->off = from;
	nsv_adec_seek(a->dec, sec);
	return NSVIDEO_OK;
}

static void nsv_m2_close(struct nsv *v)
{
	struct nsv_m2 *m = v->priv;
	struct nsv_m2a *a = v->apriv;

	if (m != NULL) {
		if (m->dec != NULL)
			M2_FREE(m->dec);
		free(m->key);
		free(m);
	}
	if (a != NULL) {
		nsv_adec_free(a->dec);
		free(a);
	}
	v->priv = NULL;
	v->apriv = NULL;
}

const struct nsv_ops nsv_mpeg2_ops = {
	"mpeg2",
	nsv_m2_open,
	nsv_m2_next_frame,
	nsv_m2_read_audio,
	nsv_m2_seek,
	nsv_m2_seek_audio,
	nsv_m2_close
};
