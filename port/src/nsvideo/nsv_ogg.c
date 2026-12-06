/*
 * nsv_ogg.c - lbvideo.dll's Ogg Theora backend (NetSurf legacy-Windows
 * port)
 *
 * The video decoder is libtheora (Xiph.Org Foundation, BSD-3, avlibs/
 * libtheora-1.2.0, decoder files only, no assembly); the sound is Vorbis
 * through vorbisfile (libvorbis, Xiph, BSD-3), which picks the first
 * Vorbis stream of a multiplexed file and seeks in it on its own.  See
 * CREDITS.md.
 *
 * The Ogg pages are read straight from the file in memory: the open scan
 * lists every page of the Theora stream with the frame its granule
 * position ends on, which is all a seek needs (granule = keyframe number
 * << shift | frames since it).  Opus sound beside Theora (rarer) is read
 * the same way, page by page, and decoded by nsv_aud.c (libopus).
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"

#ifdef NSVIDEO_HAVE_OGG

#include <ogg/ogg.h>
#include <theora/theoradec.h>
/* no stdio callbacks (_fseeki64 is missing from MSVC 4.x/6): read from
 * memory, as nsaudio.c does */
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>

struct nsv_opage {
	size_t off;
	ogg_int64_t endf;       /* absolute frame the page ends on, -1 none */
	ogg_int64_t kf;         /* the keyframe that frame follows */
};

struct nsv_ogg {
	int serial;             /* of the Theora stream, if have_serial */
	int have_serial;
	th_info ti;
	th_dec_ctx *dec;
	ogg_stream_state os;
	int os_init;
	struct nsv_opage *pg;
	long npg, ipg;          /* pages; the next one to read */
	ogg_int64_t first;      /* absolute number of the first frame */
	ogg_int64_t fno;        /* absolute number of the next packet */
	double fps;
	int pending;            /* a seek decoded the next frame already */
	ogg_int64_t pend_no;
};

/* a page of the Opus stream */
struct nsv_oopage {
	size_t off;
	ogg_int64_t gran;       /* -1: no packet ends on it */
	int cont;               /* starts with the rest of a packet */
};

struct nsv_ogga {
	/* Vorbis: vorbisfile */
	OggVorbis_File vf;
	int open;
	size_t pos;
	const unsigned char *data;
	size_t len;
	int srcch;
	short *tmp;
	long tmpcap;
	/* Opus: our own page reading, nsv_aud.c decodes */
	struct nsv_adec *dec;
	int oserial;
	ogg_stream_state os;
	int os_init;
	struct nsv_oopage *pg;
	long npg;
	size_t off;             /* the next page to read */
	int hdrs;               /* header packets passed (2 to skip) */
	long preskip;
	double next_ts;         /* time of the next packet, -1 not known */
	unsigned char head[300];        /* OpusHead */
	size_t headlen;
};

static int nsv_ogg_audio_open(struct nsv *v);
static int nsv_ogg_opus_open(struct nsv *v);

/* the page at d[off..], pointing into the file; its length, or 0 */
static size_t nsv_ogg_page(const unsigned char *d, size_t len, size_t off,
		ogg_page *pg)
{
	size_t hl, bl, i;
	int ns;

	if (off + 27 > len || memcmp(d + off, "OggS", 4) != 0)
		return 0;
	ns = d[off + 26];
	hl = 27 + (size_t)ns;
	if (off + hl > len)
		return 0;
	bl = 0;
	for (i = 0; i < (size_t)ns; i++)
		bl += d[off + 27 + i];
	if (off + hl + bl > len)
		return 0;
	pg->header = (unsigned char *)d + off;
	pg->header_len = (long)hl;
	pg->body = (unsigned char *)d + off + hl;
	pg->body_len = (long)bl;
	return hl + bl;
}

/* frame number (absolute, from 0) and keyframe number of a granule */
static void nsv_ogg_gran(const struct nsv_ogg *o, ogg_int64_t g,
		ogg_int64_t *f, ogg_int64_t *kf)
{
	int shift = o->ti.keyframe_granule_shift;
	ogg_int64_t i = g >> shift;
	ogg_int64_t p = g - (i << shift);
	/* from bitstream 3.2.1 the first frame has granule 1 */
	int adj = (o->ti.version_major > 3 ||
		(o->ti.version_major == 3 && (o->ti.version_minor > 2 ||
		(o->ti.version_minor == 2 && o->ti.version_subminor >= 1))))
		? 1 : 0;

	*f = i + p - adj;
	*kf = i - adj;
}

static int nsv_ogg_open(struct nsv *v)
{
	struct nsv_ogg *o;
	th_comment tc;
	th_setup_info *ts = NULL;
	ogg_stream_state hs;
	ogg_page pg;
	ogg_packet op;
	size_t off, n;
	long cap = 0;
	int hdrs = 0, hs_init = 0, have_vorbis = 0, have_opus = 0;
	int e = NSVIDEO_ERR_DECODE;
	ogg_int64_t lastf = -1;
	long data_pkts = 0;

	v->info.format = NSVIDEO_THEORA;
	o = calloc(1, sizeof *o);
	if (o == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->priv = o;
	o->first = -1;
	th_info_init(&o->ti);
	th_comment_init(&tc);

	/* one pass over the pages: the Theora headers, the page list, and
	 * whether there is Vorbis.  After damage, or the gap between the
	 * start and the end that nsvideo_probe joins, the next "OggS" */
	for (off = 0; off < v->len; off += n) {
		int sn;
		n = nsv_ogg_page(v->data, v->len, off, &pg);
		if (n == 0) {
			size_t k = off + 1;
			while (k + 4 <= v->len &&
			       memcmp(v->data + k, "OggS", 4) != 0)
				k++;
			if (k + 4 > v->len)
				break;
			n = k - off;
			continue;
		}
		sn = ogg_page_serialno(&pg);
		if (ogg_page_bos(&pg) && !o->have_serial && pg.body_len >= 7 &&
		    pg.body[0] == 0x80 && memcmp(pg.body + 1, "theora", 6) == 0) {
			o->serial = sn;
			o->have_serial = 1;
			if (ogg_stream_init(&hs, sn) != 0)
				goto out;
			hs_init = 1;
		}
		if (ogg_page_bos(&pg) && pg.body_len >= 7 &&
		    pg.body[0] == 1 && memcmp(pg.body + 1, "vorbis", 6) == 0)
			have_vorbis = 1;
		if (ogg_page_bos(&pg) && pg.body_len >= 19 &&
		    memcmp(pg.body, "OpusHead", 8) == 0)
			have_opus = 1;
		if (!o->have_serial || sn != o->serial)
			continue;
		if (o->npg == cap) {
			struct nsv_opage *np;
			cap = cap ? cap * 2 : 64;
			np = realloc(o->pg, (size_t)cap * sizeof *np);
			if (np == NULL) {
				e = NSVIDEO_ERR_NOMEM;
				goto out;
			}
			o->pg = np;
		}
		o->pg[o->npg].off = off;
		o->pg[o->npg].endf = -1;
		o->pg[o->npg].kf = -1;
		ogg_stream_pagein(&hs, &pg);
		while (ogg_stream_packetout(&hs, &op) == 1) {
			if (hdrs < 3) {
				int r = th_decode_headerin(&o->ti, &tc, &ts, &op);
				if (r < 0)
					goto out;
				if (r > 0) {
					hdrs++;
					continue;
				}
				hdrs = 3;
			}
			if (op.bytes > 0 && (op.packet[0] & 0x80))
				continue;
			data_pkts++;
		}
		if (hdrs >= 3 && ogg_page_granulepos(&pg) >= 0) {
			ogg_int64_t f, kf;
			nsv_ogg_gran(o, ogg_page_granulepos(&pg), &f, &kf);
			o->pg[o->npg].endf = f;
			o->pg[o->npg].kf = kf;
			if (o->first < 0 && data_pkts > 0)
				o->first = f - data_pkts + 1;
			lastf = f;
		}
		o->npg++;
	}
	if (!o->have_serial || ts == NULL || o->ti.frame_width == 0)
		goto out;
	o->dec = th_decode_alloc(&o->ti, ts);
	if (o->dec == NULL)
		goto out;
	if (o->first < 0)
		o->first = 0;
	if (ogg_stream_init(&o->os, o->serial) != 0)
		goto out;
	o->os_init = 1;
	o->fno = o->first;
	o->fps = o->ti.fps_denominator > 0 && o->ti.fps_numerator > 0 ?
		(double)o->ti.fps_numerator / o->ti.fps_denominator : 25.0;

	v->info.width = (int)o->ti.pic_width;
	v->info.height = (int)o->ti.pic_height;
	v->info.fps = o->fps;
	if (lastf >= o->first)
		v->info.duration = (double)(lastf - o->first + 1) / o->fps;
	v->info.display_width = v->info.width;
	v->info.display_height = v->info.height;
	if (o->ti.aspect_numerator > 0 && o->ti.aspect_denominator > 0 &&
	    o->ti.aspect_numerator != o->ti.aspect_denominator)
		v->info.display_width = (int)((double)v->info.width *
			o->ti.aspect_numerator / o->ti.aspect_denominator + 0.5);

	if ((have_vorbis && (v->allowed & (1 << NSAUDIO_VORBIS)) &&
	     nsv_ogg_audio_open(v) != NSVIDEO_OK) ||
	    (!have_vorbis && have_opus && (v->allowed & (1 << NSAUDIO_OPUS)) &&
	     nsv_ogg_opus_open(v) != NSVIDEO_OK)) {
		v->info.audio_format = 0;
		v->info.rate = 0;
		v->info.channels = 0;
	}
	e = NSVIDEO_OK;
out:
	if (ts != NULL)
		th_setup_free(ts);
	th_comment_clear(&tc);
	if (hs_init)
		ogg_stream_clear(&hs);
	return e;
}

/* the next data packet of the Theora stream: 1, or 0 at the end */
static int nsv_ogg_packet(struct nsv *v, ogg_packet *op)
{
	struct nsv_ogg *o = v->priv;

	for (;;) {
		ogg_page pg;
		if (ogg_stream_packetout(&o->os, op) == 1) {
			if (op->bytes > 0 && (op->packet[0] & 0x80))
				continue;       /* a header */
			return 1;
		}
		if (o->ipg >= o->npg ||
		    nsv_ogg_page(v->data, v->len, o->pg[o->ipg].off, &pg) == 0)
			return 0;
		o->ipg++;
		ogg_stream_pagein(&o->os, &pg);
	}
}

static void nsv_ogg_pic(struct nsv *v)
{
	struct nsv_ogg *o = v->priv;
	th_ycbcr_buffer yb;
	int xs, ys, i;

	th_decode_ycbcr_out(o->dec, yb);
	xs = o->ti.pixel_fmt == TH_PF_444 ? 0 : 1;
	ys = o->ti.pixel_fmt == TH_PF_420 ? 1 : 0;
	for (i = 0; i < 3; i++) {
		long px = (long)o->ti.pic_x, py = (long)o->ti.pic_y;
		if (i > 0) {
			px >>= xs;
			py >>= ys;
		}
		v->pic.plane[i] = yb[i].data + py * yb[i].stride + px;
		v->pic.stride[i] = yb[i].stride;
	}
	v->pic.w = (int)o->ti.pic_width;
	v->pic.h = (int)o->ti.pic_height;
	v->pic.xs = xs;
	v->pic.ys = ys;
	v->pic.depth = 8;
	v->pic.full_range = 0;
	v->pic.bt709 = 0;               /* Rec. 470 M and BG: the 601 matrix */
}

static int nsv_ogg_next_frame(struct nsv *v, double *pts)
{
	struct nsv_ogg *o = v->priv;
	ogg_packet op;

	if (o->pending) {
		o->pending = 0;
		*pts = (double)(o->pend_no - o->first) / o->fps;
		return 1;
	}
	if (!nsv_ogg_packet(v, &op))
		return 0;
	if (th_decode_packetin(o->dec, &op, NULL) < 0)
		return -1;
	nsv_ogg_pic(v);
	*pts = (double)(o->fno - o->first) / o->fps;
	o->fno++;
	return 1;
}

/*
 * To the frame at or before sec: back to the latest keyframe the page
 * list knows at or before it, read on from the last page that ends before
 * that keyframe (its packets dropped), and decode from the keyframe up to
 * the frame, which the next next_frame gives.
 */
static int nsv_ogg_seek(struct nsv *v, double sec)
{
	struct nsv_ogg *o = v->priv;
	ogg_int64_t t, kf;
	long i, start = -1;
	ogg_packet op;
	int keyed = 0;

	t = o->first + (ogg_int64_t)(sec * o->fps + 1e-6);
	kf = o->first;
	for (i = 0; i < o->npg; i++)
		if (o->pg[i].endf >= 0 && o->pg[i].kf <= t && o->pg[i].kf > kf)
			kf = o->pg[i].kf;
	for (i = 0; i < o->npg; i++)
		if (o->pg[i].endf >= 0 && o->pg[i].endf < kf)
			start = i;
	ogg_stream_reset(&o->os);
	o->pending = 0;
	if (start < 0) {
		o->ipg = 0;
		o->fno = o->first;
	} else {
		ogg_page pg;
		o->ipg = start;
		if (nsv_ogg_page(v->data, v->len, o->pg[start].off, &pg) == 0)
			return NSVIDEO_ERR_DECODE;
		o->ipg++;
		ogg_stream_pagein(&o->os, &pg);
		while (ogg_stream_packetout(&o->os, &op) == 1)
			;
		o->fno = o->pg[start].endf + 1;
	}
	for (;;) {
		if (!nsv_ogg_packet(v, &op))
			return NSVIDEO_OK;      /* past the end: next_frame says 0 */
		if (o->fno < kf || (!keyed && th_packet_iskeyframe(&op) != 1)) {
			o->fno++;
			continue;
		}
		keyed = 1;
		if (th_decode_packetin(o->dec, &op, NULL) < 0)
			return NSVIDEO_ERR_DECODE;
		if (o->fno >= t) {
			nsv_ogg_pic(v);
			o->pending = 1;
			o->pend_no = o->fno++;
			return NSVIDEO_OK;
		}
		o->fno++;
	}
}

/* ---- the sound: vorbisfile over the same bytes -------------------------- */

static size_t nsv_ogga_read(void *ptr, size_t size, size_t nmemb, void *ds)
{
	struct nsv_ogga *a = ds;
	size_t want = size * nmemb, left = a->len - a->pos;

	if (size == 0)
		return 0;
	if (want > left)
		want = left - left % size;
	memcpy(ptr, a->data + a->pos, want);
	a->pos += want;
	return want / size;
}

static int nsv_ogga_seekf(void *ds, ogg_int64_t offset, int whence)
{
	struct nsv_ogga *a = ds;
	ogg_int64_t to = whence == 0 ? offset : whence == 1 ?
		(ogg_int64_t)a->pos + offset : (ogg_int64_t)a->len + offset;

	if (to < 0 || to > (ogg_int64_t)a->len)
		return -1;
	a->pos = (size_t)to;
	return 0;
}

static long nsv_ogga_tell(void *ds)
{
	return (long)((struct nsv_ogga *)ds)->pos;
}

static int nsv_ogg_audio_open(struct nsv *v)
{
	struct nsv_ogga *a = calloc(1, sizeof *a);
	ov_callbacks cb;
	vorbis_info *vi;

	if (a == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->apriv = a;
	a->data = v->data;
	a->len = v->len;
	cb.read_func = nsv_ogga_read;
	cb.seek_func = nsv_ogga_seekf;
	cb.close_func = NULL;
	cb.tell_func = nsv_ogga_tell;
	if (ov_open_callbacks(a, &a->vf, NULL, 0, cb) < 0)
		return NSVIDEO_ERR_DECODE;
	a->open = 1;
	vi = ov_info(&a->vf, -1);
	if (vi == NULL || vi->channels <= 0 || vi->channels > 8 || vi->rate <= 0)
		return NSVIDEO_ERR_DECODE;
	a->srcch = vi->channels;
	v->info.audio_format = NSAUDIO_VORBIS;
	v->info.rate = (unsigned long)vi->rate;
	v->info.channels = vi->channels > 2 ? 2 : vi->channels;
	return NSVIDEO_OK;
}

/* ---- Opus beside Theora: the pages read here, nsv_aud.c decodes ------- */

/* the Opus stream's next packet (nsv_apull) */
static int nsv_oggo_pull(void *ctx, const unsigned char **d, size_t *len,
		double *ts)
{
	struct nsv *v = ctx;
	struct nsv_ogga *a = v->apriv;
	ogg_packet op;
	ogg_page pg;
	size_t n;

	for (;;) {
		int r = ogg_stream_packetout(&a->os, &op);
		if (r == 1) {
			if (a->hdrs < 2) {      /* OpusHead, OpusTags */
				a->hdrs++;
				continue;
			}
			*d = op.packet;
			*len = (size_t)op.bytes;
			*ts = a->next_ts;
			a->next_ts = -1;
			return 1;
		}
		if (r < 0)
			continue;       /* a gap */
		n = nsv_ogg_page(a->data, a->len, a->off, &pg);
		if (n == 0)
			return 0;
		a->off += n;
		if (ogg_page_serialno(&pg) == a->oserial)
			ogg_stream_pagein(&a->os, &pg);
	}
}

static int nsv_ogg_opus_open(struct nsv *v)
{
	struct nsv_ogga *a = calloc(1, sizeof *a);
	struct nsv_acfg c;
	ogg_page pg;
	size_t off, n;
	long cap = 0;
	int found = 0;

	if (a == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->apriv = a;
	a->data = v->data;
	a->len = v->len;
	/* the first Opus stream: its header and its pages */
	for (off = 0; (n = nsv_ogg_page(v->data, v->len, off, &pg)) != 0;
			off += n) {
		int sn = ogg_page_serialno(&pg);
		if (!found && ogg_page_bos(&pg) && pg.body_len >= 19 &&
		    memcmp(pg.body, "OpusHead", 8) == 0) {
			found = 1;
			a->oserial = sn;
			a->headlen = (size_t)pg.body_len < sizeof a->head ?
				(size_t)pg.body_len : sizeof a->head;
			memcpy(a->head, pg.body, a->headlen);
			a->preskip = a->head[10] | (a->head[11] << 8);
		}
		if (!found || sn != a->oserial)
			continue;
		if (a->npg == cap) {
			struct nsv_oopage *np;
			cap = cap ? cap * 2 : 64;
			np = realloc(a->pg, (size_t)cap * sizeof *np);
			if (np == NULL)
				return NSVIDEO_ERR_NOMEM;
			a->pg = np;
		}
		a->pg[a->npg].off = off;
		a->pg[a->npg].gran = ogg_page_granulepos(&pg);
		a->pg[a->npg].cont = ogg_page_continued(&pg);
		a->npg++;
	}
	if (!found || ogg_stream_init(&a->os, a->oserial) != 0)
		return NSVIDEO_ERR_DECODE;
	a->os_init = 1;
	a->next_ts = -1;
	memset(&c, 0, sizeof c);
	c.format = NSAUDIO_OPUS;
	c.rate = 48000;
	c.channels = a->head[9];
	c.hdr[0] = a->head;
	c.hlen[0] = a->headlen;
	a->dec = nsv_adec_new(&c, nsv_oggo_pull, v);
	if (a->dec == NULL)
		return NSVIDEO_ERR_DECODE;
	v->info.audio_format = NSAUDIO_OPUS;
	v->info.rate = nsv_adec_rate(a->dec);
	v->info.channels = nsv_adec_channels(a->dec) > 2 ? 2 :
		nsv_adec_channels(a->dec);
	return NSVIDEO_OK;
}

static int nsv_oggo_seek(struct nsv *v, struct nsv_ogga *a, double sec)
{
	/* Opus wants 80 ms decoded before the wanted sound (its pre-roll) */
	double from = sec - 0.08;
	long i, start = 0;

	/* after the last page that ends before from; back over pages that
	 * start inside a packet, so the first packet out is whole and starts
	 * where the page before ends */
	for (i = 0; i < a->npg; i++)
		if (a->pg[i].gran >= 0 &&
		    (double)(a->pg[i].gran - a->preskip) / 48000.0 <= from)
			start = i + 1;
	while (start > 0 && start < a->npg &&
	       (a->pg[start].cont || a->pg[start - 1].gran < 0))
		start--;
	ogg_stream_reset(&a->os);
	if (start <= 0 || start >= a->npg) {
		a->off = 0;
		a->hdrs = 0;
		a->next_ts = -1;
		if (start >= a->npg && a->npg > 0) {
			/* past the end */
			a->off = a->len;
			a->hdrs = 2;
		}
	} else {
		a->off = a->pg[start].off;
		a->hdrs = 2;
		a->next_ts = (double)(a->pg[start - 1].gran - a->preskip) /
			48000.0;
	}
	nsv_adec_seek(a->dec, sec);
	return NSVIDEO_OK;
}

static long nsv_ogg_read_audio(struct nsv *v, short *out, long max_frames)
{
	struct nsv_ogga *a = v->apriv;
	long got = 0;

	if (a != NULL && a->dec != NULL)
		return nsv_adec_read(v, a->dec, out, max_frames);
	if (a == NULL || !a->open)
		return 0;
	while (got < max_frames) {
		long want = max_frames - got, r;
		int link;
		short *dst = out + got * v->info.channels;
		if (a->srcch > 2) {
			if (a->tmpcap < want * a->srcch) {
				short *nt = realloc(a->tmp,
					(size_t)want * a->srcch * sizeof(short));
				if (nt == NULL)
					break;
				a->tmp = nt;
				a->tmpcap = want * a->srcch;
			}
			dst = a->tmp;
		}
		r = ov_read(&a->vf, (char *)dst, (int)(want * a->srcch * 2),
				0, 2, 1, &link);
		if (r == OV_HOLE)
			continue;
		if (r <= 0)
			break;
		r /= a->srcch * 2;
		if (a->srcch > 2)
			nsv_downmix(a->tmp, a->srcch, r,
					out + got * v->info.channels);
		got += r;
	}
	return got;
}

static int nsv_ogg_seek_audio(struct nsv *v, double sec)
{
	struct nsv_ogga *a = v->apriv;

	if (a != NULL && a->dec != NULL)
		return nsv_oggo_seek(v, a, sec);
	if (a == NULL || !a->open)
		return NSVIDEO_OK;
	return ov_time_seek(&a->vf, sec) == 0 ? NSVIDEO_OK : NSVIDEO_ERR_DECODE;
}

static void nsv_ogg_close(struct nsv *v)
{
	struct nsv_ogg *o = v->priv;
	struct nsv_ogga *a = v->apriv;

	if (o != NULL) {
		if (o->dec != NULL)
			th_decode_free(o->dec);
		if (o->os_init)
			ogg_stream_clear(&o->os);
		th_info_clear(&o->ti);
		free(o->pg);
		free(o);
	}
	if (a != NULL) {
		if (a->open)
			ov_clear(&a->vf);
		nsv_adec_free(a->dec);
		if (a->os_init)
			ogg_stream_clear(&a->os);
		free(a->pg);
		free(a->tmp);
		free(a);
	}
	v->priv = NULL;
	v->apriv = NULL;
}

const struct nsv_ops nsv_ogg_ops = {
	"ogg",
	nsv_ogg_open,
	nsv_ogg_next_frame,
	nsv_ogg_read_audio,
	nsv_ogg_seek,
	nsv_ogg_seek_audio,
	nsv_ogg_close
};

#endif /* NSVIDEO_HAVE_OGG */
