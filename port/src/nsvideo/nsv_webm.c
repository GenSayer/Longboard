/*
 * nsv_webm.c - lbvideo.dll's WebM/Matroska backend (NetSurf legacy-Windows
 * port)
 *
 * Demuxing is nestegg (Mozilla Foundation, ISC licence, avlibs/nestegg).
 * The video decoders are libvpx for VP8 and VP9 (the WebM project, BSD-3,
 * avlibs/libvpx-1.17.0, generic C only) and dav1d for AV1 (nsv_av1.c).
 * The sound (Vorbis, Opus, MP3, FLAC, PCM) is decoded by nsv_aud.c.
 * See CREDITS.md.
 *
 * The video side and the audio side each have their own nestegg context
 * over the same bytes, so each keeps its own position (nsvideo.h).
 * Seeking uses the file's cues when it has them, else reads from the
 * start again.
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"

#ifdef NSVIDEO_HAVE_WEBM

#include <nestegg/nestegg.h>
#ifdef NSVIDEO_HAVE_VPX
#include "vpx/vpx_decoder.h"
#include "vpx/vp8dx.h"
#endif

#define NSV_NS 1000000000.0

/* reads from the file in memory, for nestegg */
struct nsv_wio {
	const unsigned char *d;
	size_t len, pos;
};

static int64_t nsv_wio_read(void *buf, size_t n, void *u)
{
	struct nsv_wio *io = u;
	size_t left = io->len - io->pos;

	if (n > left)
		n = left;
	memcpy(buf, io->d + io->pos, n);
	io->pos += n;
	return (int64_t)n;
}

static int nsv_wio_seek(int64_t off, int whence, void *u)
{
	struct nsv_wio *io = u;
	int64_t to = whence == NESTEGG_SEEK_SET ? off :
		whence == NESTEGG_SEEK_CUR ? (int64_t)io->pos + off :
		(int64_t)io->len + off;

	if (to < 0 || to > (int64_t)io->len)
		return -1;
	io->pos = (size_t)to;
	return 0;
}

static int64_t nsv_wio_tell(void *u)
{
	return (int64_t)((struct nsv_wio *)u)->pos;
}

static nestegg *nsv_webm_ctx(struct nsv *v, struct nsv_wio *io)
{
	nestegg_io nio;
	nestegg *ne = NULL;

	io->d = v->data;
	io->len = v->len;
	io->pos = 0;
	nio.read = nsv_wio_read;
	nio.seek = nsv_wio_seek;
	nio.tell = nsv_wio_tell;
	nio.userdata = io;
	if (nestegg_init(&ne, nio, NULL, -1) != 0)
		return NULL;
	return ne;
}

/* the next packet of the track, or NULL at the end */
static nestegg_packet *nsv_webm_next(nestegg *ne, unsigned int track)
{
	nestegg_packet *pk;

	while (nestegg_read_packet(ne, &pk) > 0) {
		unsigned int t;
		if (nestegg_packet_track(pk, &t) == 0 && t == track)
			return pk;
		nestegg_free_packet(pk);
	}
	return NULL;
}

/* ---- the video side ----------------------------------------------------- */

struct nsv_webm {
	struct nsv_wio io;
	nestegg *ne;
	unsigned int track;
	int codec;              /* NESTEGG_CODEC_* */
	double fdur;            /* a frame's length in seconds, if known */
	int pending;
	double pend_pts;
	int keyed;              /* a keyframe has been decoded since a seek */
#ifdef NSVIDEO_HAVE_VPX
	vpx_codec_ctx_t vpx;
	int vpx_init;
#endif
#ifdef NSVIDEO_HAVE_AV1
	struct nsv_av1 *d1;
#endif
};

static int nsv_webm_fmt(int codec)
{
	return codec == NESTEGG_CODEC_VP8 ? NSVIDEO_VP8 :
		codec == NESTEGG_CODEC_VP9 ? NSVIDEO_VP9 :
		codec == NESTEGG_CODEC_AV1 ? NSVIDEO_AV1 : 0;
}

static int nsv_webm_audio_open(struct nsv *v, unsigned int track, int codec);

/* the nsaudio.h format of a sound codec, 0 for one not decoded here */
static int nsv_webm_afmt(int codec)
{
	switch (codec) {
	case NESTEGG_CODEC_VORBIS: return NSAUDIO_VORBIS;
	case NESTEGG_CODEC_OPUS: return NSAUDIO_OPUS;
	case NESTEGG_CODEC_MP3: return NSAUDIO_MPEG;
	case NESTEGG_CODEC_FLAC: return NSAUDIO_FLAC;
	case NESTEGG_CODEC_PCM: return NSAUDIO_WAV;
	}
	return 0;
}

static int nsv_webm_open(struct nsv *v)
{
	struct nsv_webm *w;
	unsigned int n, i, at = 0;
	int acodec = -1;
	nestegg_video_params vp;
	uint64_t dur;

	w = calloc(1, sizeof *w);
	if (w == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->priv = w;
	w->codec = -1;
	w->ne = nsv_webm_ctx(v, &w->io);
	if (w->ne == NULL || nestegg_track_count(w->ne, &n) != 0)
		return NSVIDEO_ERR_DECODE;
	for (i = 0; i < n; i++) {
		int type = nestegg_track_type(w->ne, i);
		int c = nestegg_track_codec_id(w->ne, i);
		if (type == NESTEGG_TRACK_VIDEO && w->codec < 0) {
			w->track = i;
			w->codec = c;
		} else if (type == NESTEGG_TRACK_AUDIO && acodec < 0 &&
			   nsv_webm_afmt(c) != 0) {
			at = i;
			acodec = c;
		}
	}
	if (w->codec < 0)
		return NSVIDEO_ERR_DECODE;
	v->info.format = nsv_webm_fmt(w->codec);
	if (v->info.format == 0)
		return NSVIDEO_ERR_FORMAT;
	if (!(v->allowed & (1 << v->info.format)))
		return NSVIDEO_ERR_FORMAT;
	if (nestegg_track_video_params(w->ne, w->track, &vp) != 0)
		return NSVIDEO_ERR_DECODE;
	v->info.width = (int)vp.width;
	v->info.height = (int)vp.height;
	v->info.display_width = vp.display_width ? (int)vp.display_width :
		(int)vp.width;
	v->info.display_height = vp.display_height ? (int)vp.display_height :
		(int)vp.height;
	{
		uint64_t dd;
		if (nestegg_track_default_duration(w->ne, w->track, &dd) == 0 &&
		    dd > 0) {
			w->fdur = (double)(int64_t)dd / NSV_NS;
			v->info.fps = 1.0 / w->fdur;
		}
	}
	if (nestegg_duration(w->ne, &dur) == 0)
		v->info.duration = (double)(int64_t)dur / NSV_NS;

	switch (w->codec) {
#ifdef NSVIDEO_HAVE_VPX
	case NESTEGG_CODEC_VP8:
	case NESTEGG_CODEC_VP9: {
		vpx_codec_dec_cfg_t cfg;
		memset(&cfg, 0, sizeof cfg);
		cfg.threads = 1;
		if (vpx_codec_dec_init(&w->vpx, w->codec == NESTEGG_CODEC_VP8 ?
				vpx_codec_vp8_dx() : vpx_codec_vp9_dx(), &cfg, 0) !=
				VPX_CODEC_OK)
			return NSVIDEO_ERR_DECODE;
		w->vpx_init = 1;
		break;
	}
#endif
#ifdef NSVIDEO_HAVE_AV1
	case NESTEGG_CODEC_AV1:
		w->d1 = nsv_av1_new();
		if (w->d1 == NULL)
			return NSVIDEO_ERR_DECODE;
		break;
#endif
	default:
		return NSVIDEO_ERR_FORMAT;
	}

	if (acodec >= 0 && (v->allowed & (1 << nsv_webm_afmt(acodec)))) {
		if (nsv_webm_audio_open(v, at, acodec) != NSVIDEO_OK) {
			v->info.audio_format = 0;
			v->info.rate = 0;
			v->info.channels = 0;
		}
	}
	return NSVIDEO_OK;
}

#ifdef NSVIDEO_HAVE_VPX
int nsv_vpx_pic(struct nsv *v, vpx_image_t *img)
{
	int i;

	for (i = 0; i < 3; i++) {
		v->pic.plane[i] = img->planes[i];
		v->pic.stride[i] = img->stride[i];
	}
	v->pic.w = (int)img->d_w;
	v->pic.h = (int)img->d_h;
	v->pic.xs = (int)img->x_chroma_shift;
	v->pic.ys = (int)img->y_chroma_shift;
	/* VP9 profiles 2 and 3: 10 or 12 bits in 16-bit words */
	v->pic.depth = (img->fmt & VPX_IMG_FMT_HIGHBITDEPTH) ?
		(int)img->bit_depth : 8;
	v->pic.full_range = img->range == VPX_CR_FULL_RANGE;
	v->pic.bt709 = img->cs == VPX_CS_BT_709 || img->cs == VPX_CS_BT_2020;
	v->pic.gbr = img->cs == VPX_CS_SRGB;
	return img->planes[1] != NULL;
}

/* the next picture from libvpx: 1, 0 at the end, -1 error */
static int nsv_webm_vpx_frame(struct nsv *v, double *pts)
{
	struct nsv_webm *w = v->priv;

	for (;;) {
		nestegg_packet *pk = nsv_webm_next(w->ne, w->track);
		unsigned int cnt = 0, k;
		uint64_t ts = 0;
		int shown = 0;
		if (pk == NULL)
			return 0;
		nestegg_packet_tstamp(pk, &ts);
		if (!w->keyed && nestegg_packet_has_keyframe(pk) ==
				NESTEGG_PACKET_HAS_KEYFRAME_FALSE) {
			nestegg_free_packet(pk);
			continue;       /* after a seek: wait for a keyframe */
		}
		w->keyed = 1;
		nestegg_packet_count(pk, &cnt);
		for (k = 0; k < cnt; k++) {
			unsigned char *d;
			size_t len;
			vpx_codec_iter_t it = NULL;
			vpx_image_t *img;
			if (nestegg_packet_data(pk, k, &d, &len) != 0)
				break;
			if (vpx_codec_decode(&w->vpx, d, (unsigned int)len, NULL,
					0) != VPX_CODEC_OK)
				continue;       /* a damaged frame: go on */
			img = vpx_codec_get_frame(&w->vpx, &it);
			if (img != NULL && nsv_vpx_pic(v, img))
				shown = 1;
		}
		nestegg_free_packet(pk);
		if (shown) {
			*pts = (double)(int64_t)ts / NSV_NS;
			return 1;
		}
	}
}
#endif

#ifdef NSVIDEO_HAVE_AV1
/* the next AV1 temporal unit, for nsv_av1_frame */
static int nsv_webm_d1_feed(struct nsv *v, unsigned char **buf, size_t *len,
		int64_t *ts)
{
	struct nsv_webm *w = v->priv;

	for (;;) {
		nestegg_packet *pk = nsv_webm_next(w->ne, w->track);
		unsigned int cnt = 0;
		unsigned char *d;
		size_t n;
		uint64_t t = 0;
		if (pk == NULL)
			return 0;
		nestegg_packet_tstamp(pk, &t);
		nestegg_packet_count(pk, &cnt);
		if (cnt < 1 || nestegg_packet_data(pk, 0, &d, &n) != 0 || n == 0) {
			nestegg_free_packet(pk);
			continue;
		}
		*buf = malloc(n);
		if (*buf == NULL) {
			nestegg_free_packet(pk);
			return -1;
		}
		memcpy(*buf, d, n);
		nestegg_free_packet(pk);
		*len = n;
		*ts = (int64_t)t;
		return 1;
	}
}
#endif

static int nsv_webm_next_frame(struct nsv *v, double *pts)
{
	struct nsv_webm *w = v->priv;

	if (w->pending) {
		w->pending = 0;
		*pts = w->pend_pts;
		return 1;
	}
#ifdef NSVIDEO_HAVE_VPX
	if (w->vpx_init)
		return nsv_webm_vpx_frame(v, pts);
#endif
#ifdef NSVIDEO_HAVE_AV1
	if (w->d1 != NULL)
		return nsv_av1_frame(v, w->d1, nsv_webm_d1_feed, pts);
#endif
	return -1;
}

/* to the cue at or before t (any track's), else back to the start */
static int nsv_webm_reposition(struct nsv *v, nestegg **ne,
		struct nsv_wio *io, unsigned int track, unsigned int track2,
		double t)
{
	uint64_t ns = (uint64_t)(int64_t)(t * NSV_NS);

	if (t > 0 && nestegg_has_cues(*ne) &&
	    (nestegg_track_seek(*ne, track, ns) == 0 ||
	     (track2 != track && nestegg_track_seek(*ne, track2, ns) == 0)))
		return NSVIDEO_OK;
	nestegg_destroy(*ne);
	*ne = nsv_webm_ctx(v, io);
	return *ne != NULL ? NSVIDEO_OK : NSVIDEO_ERR_DECODE;
}

static int nsv_webm_seek(struct nsv *v, double sec)
{
	struct nsv_webm *w = v->priv;
	double eps = w->fdur > 0 ? w->fdur / 2 : 0.02;
	int r;

	w->pending = 0;
	if (nsv_webm_reposition(v, &w->ne, &w->io, w->track, w->track,
			sec) != NSVIDEO_OK)
		return NSVIDEO_ERR_DECODE;
	w->keyed = 0;
#ifdef NSVIDEO_HAVE_AV1
	if (w->d1 != NULL)
		nsv_av1_flush(w->d1);
#endif
	for (;;) {
		double pts = 0;
		r = nsv_webm_next_frame(v, &pts);
		if (r <= 0)
			return r == 0 ? NSVIDEO_OK : NSVIDEO_ERR_DECODE;
		if (pts + eps >= sec) {
			w->pending = 1;
			w->pend_pts = pts;
			return NSVIDEO_OK;
		}
	}
}

/* ---- the audio side ----------------------------------------------------- */

struct nsv_webma {
	struct nsv_wio io;
	nestegg *ne;
	unsigned int track, vtrack;
	int codec;
	struct nsv_adec *dec;
	nestegg_packet *pk;     /* the packet being given out */
	unsigned int pki, pkn;  /* its next frame (lacing), and how many */
};

/* the next frame of the sound track, for nsv_aud.c */
static int nsv_webma_pull(void *ctx, const unsigned char **d, size_t *len,
		double *ts)
{
	struct nsv_webma *a = ctx;

	for (;;) {
		unsigned char *p;
		if (a->pk != NULL && a->pki < a->pkn) {
			if (nestegg_packet_data(a->pk, a->pki, &p, len) == 0) {
				uint64_t t = 0;
				if (a->pki == 0 && nestegg_packet_tstamp(a->pk, &t) == 0)
					*ts = (double)(int64_t)t / NSV_NS;
				a->pki++;
				*d = p;
				return 1;
			}
			a->pki = a->pkn;
			continue;
		}
		if (a->pk != NULL)
			nestegg_free_packet(a->pk);
		a->pk = nsv_webm_next(a->ne, a->track);
		if (a->pk == NULL)
			return 0;
		a->pki = 0;
		a->pkn = 0;
		nestegg_packet_count(a->pk, &a->pkn);
	}
}

static void nsv_webma_drop(struct nsv_webma *a)
{
	if (a->pk != NULL)
		nestegg_free_packet(a->pk);
	a->pk = NULL;
}

static int nsv_webm_audio_open(struct nsv *v, unsigned int track, int codec)
{
	struct nsv_webma *a = calloc(1, sizeof *a);
	struct nsv_webm *w = v->priv;
	struct nsv_acfg c;
	nestegg_audio_params ap;
	unsigned int nd = 0, i;

	if (a == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->apriv = a;
	a->track = track;
	a->vtrack = w->track;
	a->codec = codec;
	a->ne = nsv_webm_ctx(v, &a->io);
	if (a->ne == NULL || nestegg_track_audio_params(a->ne, track, &ap) != 0)
		return NSVIDEO_ERR_DECODE;
	memset(&c, 0, sizeof c);
	c.format = nsv_webm_afmt(codec);
	c.rate = (unsigned long)ap.rate;
	c.channels = (int)ap.channels;
	c.bits = (int)ap.depth;
	if (nestegg_track_codec_data_count(a->ne, track, &nd) != 0)
		nd = 0;
	for (i = 0; i < nd && i < 3; i++) {
		unsigned char *d;
		if (nestegg_track_codec_data(a->ne, track, i, &d, &c.hlen[i]) == 0)
			c.hdr[i] = d;
	}
	if (codec == NESTEGG_CODEC_PCM) {
		const char *name = "";
		nestegg_track_codec_name(a->ne, track, &name);
		c.isfloat = strcmp(name, "A_PCM/FLOAT/IEEE") == 0;
		c.bigend = strcmp(name, "A_PCM/INT/BIG") == 0;
	}
	a->dec = nsv_adec_new(&c, nsv_webma_pull, a);
	if (a->dec == NULL)
		return NSVIDEO_ERR_DECODE;
	v->info.audio_format = c.format;
	v->info.rate = nsv_adec_rate(a->dec);
	v->info.channels = nsv_adec_channels(a->dec) > 2 ? 2 :
		nsv_adec_channels(a->dec);
	return NSVIDEO_OK;
}

static long nsv_webm_read_audio(struct nsv *v, short *out, long max_frames)
{
	struct nsv_webma *a = v->apriv;

	if (a == NULL || a->dec == NULL)
		return 0;
	return nsv_adec_read(v, a->dec, out, max_frames);
}

static int nsv_webm_seek_audio(struct nsv *v, double sec)
{
	struct nsv_webma *a = v->apriv;
	/* Opus wants 80 ms decoded before the wanted sound (its pre-roll) */
	double from = a != NULL && a->codec == NESTEGG_CODEC_OPUS ?
		sec - 0.08 : sec;

	if (a == NULL || a->dec == NULL)
		return NSVIDEO_OK;
	if (from < 0)
		from = 0;
	nsv_webma_drop(a);
	if (nsv_webm_reposition(v, &a->ne, &a->io, a->track, a->vtrack,
			from) != NSVIDEO_OK)
		return NSVIDEO_ERR_DECODE;
	nsv_adec_seek(a->dec, sec);
	return NSVIDEO_OK;
}

static void nsv_webm_close(struct nsv *v)
{
	struct nsv_webm *w = v->priv;
	struct nsv_webma *a = v->apriv;

	if (w != NULL) {
#ifdef NSVIDEO_HAVE_VPX
		if (w->vpx_init)
			vpx_codec_destroy(&w->vpx);
#endif
#ifdef NSVIDEO_HAVE_AV1
		nsv_av1_free(w->d1);
#endif
		if (w->ne != NULL)
			nestegg_destroy(w->ne);
		free(w);
	}
	if (a != NULL) {
		nsv_adec_free(a->dec);
		nsv_webma_drop(a);
		if (a->ne != NULL)
			nestegg_destroy(a->ne);
		free(a);
	}
	v->priv = NULL;
	v->apriv = NULL;
}

const struct nsv_ops nsv_webm_ops = {
	"webm",
	nsv_webm_open,
	nsv_webm_next_frame,
	nsv_webm_read_audio,
	nsv_webm_seek,
	nsv_webm_seek_audio,
	nsv_webm_close
};

#endif /* NSVIDEO_HAVE_WEBM */
