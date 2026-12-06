/*
 * nsv_mp4.c - lbvideo.dll's MP4 backend (NetSurf legacy-Windows port)
 *
 * Demuxing is minimp4 (aspt and lieff, CC0, avlibs/minimp4/minimp4.h,
 * made C89; see CREDITS.md).  The video decoder is dav1d for AV1
 * (nsv_av1.c) and libvpx for VP9 (as nsv_webm.c).  H.264 and HEVC tracks
 * are recognised and refused: they are for the OS's decoders only.
 * MP3 and Opus sound is decoded here (nsv_aud.c);
 * AAC is not, and the browser then asks lbaudio.dll, which reads AAC in
 * MP4 in the builds that have it (qjs_media_impl.h).
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"

#if defined(NSVIDEO_HAVE_MP4) && defined(NSVIDEO_HAVE_AV1)

#define MINIMP4_IMPLEMENTATION
#include "minimp4.h"
#ifdef NSVIDEO_HAVE_VPX
#include "vpx/vpx_decoder.h"
#include "vpx/vp8dx.h"
#endif

struct nsv_mp4 {
	MP4D_demux_t mp4;
	int open;
	unsigned int track;
	unsigned int next;      /* the next sample */
	unsigned int ts;        /* the track's timescale */
	struct nsv_av1 *d1;     /* AV1, or */
#ifdef NSVIDEO_HAVE_VPX
	vpx_codec_ctx_t vpx;    /* VP9 */
	int vpx_init;
#endif
	int pending;
	double pend_pts;
	double fdur;
};

/* the audio side: its own demuxer state, as the two sides may run on
 * different threads */
struct nsv_mp4a {
	MP4D_demux_t mp4;
	int open;
	unsigned int track;
	unsigned int next;
	unsigned int ts;
	struct nsv_adec *dec;
	unsigned char head[32]; /* OpusHead, made from dOps */
};

static int nsv_mp4_audio_open(struct nsv *v);

static int nsv_mp4_read(int64_t off, void *buf, size_t size, void *token)
{
	struct nsv *v = token;

	if (off >= 0 && (uint64_t)off <= v->len && size <= v->len - (size_t)off) {
		memcpy(buf, v->data + (size_t)off, size);
		return 0;
	}
	/* nsvideo_probe: the file's end, where the index often is */
	if (v->ptail != NULL && off >= 0 &&
	    (uint64_t)off >= v->ptotal - v->ptlen &&
	    (uint64_t)off <= v->ptotal && size <= v->ptotal - (size_t)off) {
		memcpy(buf, v->ptail + ((size_t)off - (v->ptotal - v->ptlen)),
				size);
		return 0;
	}
	return 1;
}

static int64_t nsv_mp4_size(const struct nsv *v)
{
	return (int64_t)(v->ptotal > v->len ? v->ptotal : v->len);
}

static int nsv_mp4_open(struct nsv *v)
{
	struct nsv_mp4 *m;
	unsigned int i;
	int found = 0;

	m = calloc(1, sizeof *m);
	if (m == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->priv = m;
	if (!MP4D_open(&m->mp4, nsv_mp4_read, v, nsv_mp4_size(v)))
		return NSVIDEO_ERR_DECODE;
	m->open = 1;
	for (i = 0; i < m->mp4.track_count && !found; i++) {
		MP4D_track_t *tr = &m->mp4.track[i];
		if (tr->handler_type != MP4D_HANDLER_TYPE_VIDE)
			continue;
		if (tr->sample_entry == BOX_av01) {
			v->info.format = NSVIDEO_AV1;
			m->track = i;
			found = 1;
#ifdef NSVIDEO_HAVE_VPX
		} else if (tr->sample_entry == BOX_vp09) {
			v->info.format = NSVIDEO_VP9;
			m->track = i;
			found = 1;
#endif
		} else if (tr->sample_entry == BOX_avc1 ||
			   tr->sample_entry == BOX_hvc1) {
			v->info.format = NSVIDEO_H264;
		}
	}
	if (!found)
		return NSVIDEO_ERR_FORMAT;
	if (!(v->allowed & (1 << v->info.format)))
		return NSVIDEO_ERR_FORMAT;
	{
		MP4D_track_t *tr = &m->mp4.track[m->track];
		m->ts = tr->timescale ? tr->timescale : 1000;
		v->info.width = (int)tr->SampleDescription.video.width;
		v->info.height = (int)tr->SampleDescription.video.height;
		v->info.duration = ((double)tr->duration_hi * 4294967296.0 +
			(double)tr->duration_lo) / m->ts;
		if (tr->sample_count > 0 && v->info.duration > 0) {
			v->info.fps = tr->sample_count / v->info.duration;
			m->fdur = 1.0 / v->info.fps;
		}
	}
#ifdef NSVIDEO_HAVE_VPX
	if (v->info.format == NSVIDEO_VP9) {
		vpx_codec_dec_cfg_t cfg;
		memset(&cfg, 0, sizeof cfg);
		cfg.threads = 1;
		if (vpx_codec_dec_init(&m->vpx, vpx_codec_vp9_dx(), &cfg, 0) !=
				VPX_CODEC_OK)
			return NSVIDEO_ERR_DECODE;
		m->vpx_init = 1;
	} else
#endif
	{
		m->d1 = nsv_av1_new();
		if (m->d1 == NULL)
			return NSVIDEO_ERR_DECODE;
	}
	if (nsv_mp4_audio_open(v) != NSVIDEO_OK) {
		v->info.audio_format = 0;
		v->info.rate = 0;
		v->info.channels = 0;
	}
	return NSVIDEO_OK;
}

static int nsv_mp4_feed(struct nsv *v, unsigned char **buf, size_t *len,
		int64_t *ts)
{
	struct nsv_mp4 *m = v->priv;
	MP4D_track_t *tr = &m->mp4.track[m->track];

	while (m->next < tr->sample_count) {
		unsigned int bytes = 0, dts = 0, pts = 0, dur = 0;
		int sync = 0;
		MP4D_file_offset_t off = MP4D_frame_offset(&m->mp4, m->track,
				m->next++, &bytes, &dts, &pts, &dur, &sync);
		if (bytes == 0 || (uint64_t)off > v->len ||
		    bytes > v->len - (size_t)off)
			continue;
		*buf = malloc(bytes);
		if (*buf == NULL)
			return -1;
		memcpy(*buf, v->data + (size_t)off, bytes);
		*len = bytes;
		*ts = (int64_t)((double)pts * 1000000000.0 / m->ts);
		return 1;
	}
	return 0;
}

/* the next picture, AV1 or VP9: 1, 0 at the end, -1 error */
static int nsv_mp4_frame(struct nsv *v, double *pts)
{
	struct nsv_mp4 *m = v->priv;

#ifdef NSVIDEO_HAVE_VPX
	if (m->vpx_init) {
		for (;;) {
			unsigned char *buf;
			size_t len;
			int64_t ts;
			vpx_codec_iter_t it = NULL;
			vpx_image_t *img;
			int r = nsv_mp4_feed(v, &buf, &len, &ts), shown = 0;
			if (r <= 0)
				return r;
			if (vpx_codec_decode(&m->vpx, buf, (unsigned int)len,
					NULL, 0) == VPX_CODEC_OK) {
				img = vpx_codec_get_frame(&m->vpx, &it);
				shown = img != NULL && nsv_vpx_pic(v, img);
			}
			free(buf);
			if (shown) {
				*pts = (double)ts / 1000000000.0;
				return 1;
			}
		}
	}
#endif
	return nsv_av1_frame(v, m->d1, nsv_mp4_feed, pts);
}

static int nsv_mp4_next_frame(struct nsv *v, double *pts)
{
	struct nsv_mp4 *m = v->priv;

	if (m->pending) {
		m->pending = 0;
		*pts = m->pend_pts;
		return 1;
	}
	return nsv_mp4_frame(v, pts);
}

/* from the sync sample at or before sec, decoded up to it */
static int nsv_mp4_seek(struct nsv *v, double sec)
{
	struct nsv_mp4 *m = v->priv;
	MP4D_track_t *tr = &m->mp4.track[m->track];
	double eps = m->fdur > 0 ? m->fdur / 2 : 0.02;
	unsigned int want = 0;

	m->pending = 0;
	while (want + 1 < tr->sample_count) {
		unsigned int bytes, dts, pts = 0, dur;
		int sync;
		MP4D_frame_offset(&m->mp4, m->track, want + 1, &bytes, &dts,
				&pts, &dur, &sync);
		if ((double)pts / m->ts > sec + eps)
			break;
		want++;
	}
	m->next = MP4D_nearest_sync_frame(&m->mp4, m->track, want);
	if (m->d1 != NULL)
		nsv_av1_flush(m->d1);   /* (VP9 restarts at the keyframe) */
	for (;;) {
		double pts = 0;
		int r = nsv_mp4_frame(v, &pts);
		if (r <= 0)
			return r == 0 ? NSVIDEO_OK : NSVIDEO_ERR_DECODE;
		if (pts + eps >= sec) {
			m->pending = 1;
			m->pend_pts = pts;
			return NSVIDEO_OK;
		}
	}
}

/* ---- the audio side ----------------------------------------------------- */

static unsigned int nsv_be16(const unsigned char *p)
{
	return ((unsigned int)p[0] << 8) | p[1];
}

static int nsv_mp4a_pull(void *ctx, const unsigned char **d, size_t *len,
		double *ts)
{
	struct nsv *v = ctx;
	struct nsv_mp4a *a = v->apriv;
	MP4D_track_t *tr = &a->mp4.track[a->track];

	while (a->next < tr->sample_count) {
		unsigned int bytes = 0, dts = 0, pts = 0, dur = 0;
		int sync = 0;
		MP4D_file_offset_t off = MP4D_frame_offset(&a->mp4, a->track,
				a->next++, &bytes, &dts, &pts, &dur, &sync);
		if (bytes == 0 || (uint64_t)off > v->len ||
		    bytes > v->len - (size_t)off)
			continue;
		*d = v->data + (size_t)off;
		*len = bytes;
		*ts = (double)pts / a->ts;
		return 1;
	}
	return 0;
}

static int nsv_mp4_audio_open(struct nsv *v)
{
	struct nsv_mp4a *a;
	struct nsv_acfg c;
	unsigned int i;
	int found = 0;

	if (!(v->allowed & 0x7e))      /* no sound formats (nsvideo_probe) */
		return NSVIDEO_ERR_FORMAT;
	a = calloc(1, sizeof *a);
	if (a == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->apriv = a;
	if (!MP4D_open(&a->mp4, nsv_mp4_read, v, nsv_mp4_size(v)))
		return NSVIDEO_ERR_DECODE;
	a->open = 1;
	memset(&c, 0, sizeof c);
	for (i = 0; i < a->mp4.track_count && !found; i++) {
		MP4D_track_t *tr = &a->mp4.track[i];
		if (tr->handler_type != MP4D_HANDLER_TYPE_SOUN)
			continue;
		c.rate = tr->SampleDescription.audio.samplerate_hz;
		c.channels = (int)tr->SampleDescription.audio.channelcount;
		if (tr->sample_entry == BOX_mp4a &&
		    (tr->object_type_indication == 0x6B ||
		     tr->object_type_indication == 0x69)) {
			c.format = NSAUDIO_MPEG;
			found = 1;
		} else if (tr->sample_entry == BOX_Opus && tr->esds_bytes >= 11 &&
			   (uint64_t)tr->esds_offset + tr->esds_bytes <= v->len) {
			/* dOps (big-endian) to OpusHead (little-endian) */
			const unsigned char *o = v->data + tr->esds_offset;
			unsigned int ch = o[1], pre = nsv_be16(o + 2), n = 19;
			unsigned char *h = a->head;
			memcpy(h, "OpusHead", 8);
			h[8] = 1;
			h[9] = (unsigned char)ch;
			h[10] = (unsigned char)(pre & 255);
			h[11] = (unsigned char)(pre >> 8);
			h[12] = o[7];
			h[13] = o[6];
			h[14] = o[5];
			h[15] = o[4];
			h[16] = o[9];
			h[17] = o[8];
			h[18] = o[10];
			if (o[10] != 0) {
				if (ch > 8 || tr->esds_bytes < 13 + ch)
					continue;
				memcpy(h + 19, o + 11, 2 + ch);
				n += 2 + ch;
			}
			c.format = NSAUDIO_OPUS;
			c.hdr[0] = h;
			c.hlen[0] = n;
			found = 1;
		}
		if (found) {
			a->track = i;
			a->ts = tr->timescale ? tr->timescale : 1000;
		}
	}
	if (!found || !(v->allowed & (1 << c.format)))
		return NSVIDEO_ERR_FORMAT;
	a->dec = nsv_adec_new(&c, nsv_mp4a_pull, v);
	if (a->dec == NULL)
		return NSVIDEO_ERR_DECODE;
	v->info.audio_format = c.format;
	v->info.rate = nsv_adec_rate(a->dec);
	v->info.channels = nsv_adec_channels(a->dec) > 2 ? 2 :
		nsv_adec_channels(a->dec);
	return NSVIDEO_OK;
}

static long nsv_mp4_read_audio(struct nsv *v, short *out, long max_frames)
{
	struct nsv_mp4a *a = v->apriv;

	if (a == NULL || a->dec == NULL)
		return 0;
	return nsv_adec_read(v, a->dec, out, max_frames);
}

/* from a little before sec (Opus's 80 ms pre-roll, MP3's bit reservoir) */
static int nsv_mp4_seek_audio(struct nsv *v, double sec)
{
	struct nsv_mp4a *a = v->apriv;
	MP4D_track_t *tr;
	double from = sec - 0.08;
	unsigned int i;

	if (a == NULL || a->dec == NULL)
		return NSVIDEO_OK;
	tr = &a->mp4.track[a->track];
	for (i = 0; i + 1 < tr->sample_count; i++) {
		unsigned int bytes, dts, pts = 0, dur;
		int sync;
		MP4D_frame_offset(&a->mp4, a->track, i + 1, &bytes, &dts, &pts,
				&dur, &sync);
		if ((double)pts / a->ts > from)
			break;
	}
	a->next = from <= 0 ? 0 : i;
	nsv_adec_seek(a->dec, sec);
	return NSVIDEO_OK;
}

static void nsv_mp4_close(struct nsv *v)
{
	struct nsv_mp4 *m = v->priv;
	struct nsv_mp4a *a = v->apriv;

	if (a != NULL) {
		nsv_adec_free(a->dec);
		if (a->open)
			MP4D_close(&a->mp4);
		free(a);
	}
	v->apriv = NULL;

	if (m != NULL) {
		nsv_av1_free(m->d1);
#ifdef NSVIDEO_HAVE_VPX
		if (m->vpx_init)
			vpx_codec_destroy(&m->vpx);
#endif
		if (m->open)
			MP4D_close(&m->mp4);
		free(m);
	}
	v->priv = NULL;
}

const struct nsv_ops nsv_mp4_ops = {
	"mp4",
	nsv_mp4_open,
	nsv_mp4_next_frame,
	nsv_mp4_read_audio,
	nsv_mp4_seek,
	nsv_mp4_seek_audio,
	nsv_mp4_close
};

#endif
