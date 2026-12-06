/*
 * nsv_mpeg.c - lbvideo.dll's MPEG-1 program stream backend (NetSurf
 * legacy-Windows port)
 *
 * Demuxing and the MPEG-1 video and MP2 audio decoders are pl_mpeg by
 * Dominic Szablewski (avlibs/pl_mpeg/pl_mpeg.h, MIT licence, see
 * CREDITS.md), turned into C89 for MSVC 4.1.  Two pl_mpeg instances
 * read the same bytes: one with only the video enabled, one with only the
 * sound, so each side keeps its own position (nsvideo.h).
 *
 * MPEG-2 (a sequence extension after the sequence header) is told apart
 * here and handed to nsv_mpeg2.c (lbmpeg2.dll); pl_mpeg decodes MPEG-1
 * only.
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"

#define PL_MPEG_IMPLEMENTATION
#define PLM_NO_STDIO
#define PLM_NO_FRAME_CONVERT    /* nsvideo.c converts; see pl_mpeg.h */
#include "pl_mpeg.h"

struct nsv_mpeg {
	plm_t *plm;
	plm_frame_t *pending;   /* found by a seek, given by the next frame */
};

/* a sequence extension (00 00 01 B5) soon after the first sequence header
 * marks MPEG-2 */
static int nsv_mpeg_is_mpeg2(const unsigned char *d, size_t n)
{
	size_t i, end;

	if (n > 65536)
		n = 65536;
	for (i = 0; i + 4 <= n; i++) {
		if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1 && d[i + 3] == 0xb3)
			break;
	}
	if (i + 4 > n)
		return 0;
	end = i + 200 < n ? i + 200 : n;
	for (i += 4; i + 4 <= end; i++) {
		if (d[i] == 0 && d[i + 1] == 0 && d[i + 2] == 1) {
			if (d[i + 3] == 0xb5)
				return 1;
			if (d[i + 3] == 0xb8 || d[i + 3] == 0x00)
				return 0;       /* a GOP or a picture first */
		}
	}
	return 0;
}

static struct nsv_mpeg *nsv_mpeg_new(struct nsv *v, int video)
{
	struct nsv_mpeg *m = calloc(1, sizeof *m);

	if (m == NULL)
		return NULL;
	m->plm = plm_create_with_memory(v->data, v->len, FALSE);
	if (m->plm == NULL) {
		free(m);
		return NULL;
	}
	plm_set_loop(m->plm, FALSE);
	plm_set_video_enabled(m->plm, video);
	plm_set_audio_enabled(m->plm, !video);
	return m;
}

static void nsv_mpeg_free(struct nsv_mpeg *m)
{
	if (m == NULL)
		return;
	if (m->plm != NULL)
		plm_destroy(m->plm);
	free(m);
}

static int nsv_mpeg_open(struct nsv *v)
{
	struct nsv_mpeg *m;
	double par;

	if (nsv_mpeg_is_mpeg2(v->data, v->len)) {
		/* the rest (close included) is nsv_mpeg2.c's */
		v->ops = &nsv_mpeg2_ops;
		return v->ops->open(v);
	}
	v->info.format = NSVIDEO_MPEG1;
	m = nsv_mpeg_new(v, 1);
	if (m == NULL)
		return NSVIDEO_ERR_NOMEM;
	v->priv = m;
	if (!plm_has_headers(m->plm) || plm_get_num_video_streams(m->plm) < 1)
		return NSVIDEO_ERR_DECODE;
	v->info.width = plm_get_width(m->plm);
	v->info.height = plm_get_height(m->plm);
	v->info.fps = plm_get_framerate(m->plm);
	v->info.duration = plm_get_duration(m->plm);
	v->info.display_width = v->info.width;
	v->info.display_height = v->info.height;
	/* MPEG-1's ratio is of a pixel's height to its width */
	par = plm_get_pixel_aspect_ratio(m->plm);
	if (par > 0.1 && par < 10.0 && (par < 0.99 || par > 1.01))
		v->info.display_width = (int)(v->info.width / par + 0.5);

	if (plm_get_num_audio_streams(m->plm) > 0 &&
	    (v->allowed & (1 << NSAUDIO_MPEG))) {
		struct nsv_mpeg *a = nsv_mpeg_new(v, 0);
		if (a == NULL)
			return NSVIDEO_ERR_NOMEM;
		v->apriv = a;
		if (plm_get_samplerate(a->plm) > 0) {
			v->info.audio_format = NSAUDIO_MPEG;
			v->info.rate = (unsigned long)plm_get_samplerate(a->plm);
			v->info.channels = 2;
		}
	}
	return NSVIDEO_OK;
}

static int nsv_mpeg_next_frame(struct nsv *v, double *pts)
{
	struct nsv_mpeg *m = v->priv;
	plm_frame_t *f = m->pending;

	m->pending = NULL;
	if (f == NULL)
		f = plm_decode_video(m->plm);
	if (f == NULL)
		return 0;
	v->pic.plane[0] = f->y.data;
	v->pic.plane[1] = f->cb.data;
	v->pic.plane[2] = f->cr.data;
	v->pic.stride[0] = (long)f->y.width;
	v->pic.stride[1] = (long)f->cb.width;
	v->pic.stride[2] = (long)f->cr.width;
	v->pic.w = (int)f->width;
	v->pic.h = (int)f->height;
	v->pic.xs = 1;
	v->pic.ys = 1;
	v->pic.depth = 8;
	v->pic.full_range = 0;
	v->pic.bt709 = 0;
	*pts = f->time;
	return 1;
}

static long nsv_mpeg_read_audio(struct nsv *v, short *out, long max_frames)
{
	struct nsv_mpeg *a = v->apriv;
	long got = 0;

	if (a == NULL)
		return 0;
	got = nsv_audio_take(v, out, max_frames);
	while (got < max_frames) {
		short pcm[PLM_AUDIO_SAMPLES_PER_FRAME * 2];
		plm_samples_t *s = plm_decode_audio(a->plm);
		long n, i, k;
		if (s == NULL)
			break;
		n = (long)s->count;
		for (i = 0; i < n * 2; i++)
			pcm[i] = nsv_f2s(s->interleaved[i]);
		k = max_frames - got;
		if (k > n)
			k = n;
		memcpy(out + got * 2, pcm, (size_t)k * 2 * sizeof(short));
		got += k;
		if (k < n && nsv_audio_keep(v, pcm + k * 2, n - k) != NSVIDEO_OK)
			break;
	}
	return got;
}

static int nsv_mpeg_seek(struct nsv *v, double sec)
{
	struct nsv_mpeg *m = v->priv;

	if (sec <= 0) {
		plm_rewind(m->plm);
		m->pending = NULL;
		return NSVIDEO_OK;
	}
	m->pending = plm_seek_frame(m->plm, sec, TRUE);
	return m->pending != NULL ? NSVIDEO_OK : NSVIDEO_ERR_DECODE;
}

/* plm_seek needs the video; the sound alone is found as plm_seek finds it
 * (pl_mpeg.h), from the audio packet nearest before sec */
static int nsv_mpeg_seek_audio(struct nsv *v, double sec)
{
	struct nsv_mpeg *a = v->apriv;
	plm_t *p;
	plm_packet_t *pk;
	double start;

	if (a == NULL)
		return NSVIDEO_OK;
	p = a->plm;
	if (sec <= 0 || !p->audio_packet_type) {
		plm_rewind(p);
		return NSVIDEO_OK;
	}
	start = plm_demux_get_start_time(p->demux, p->audio_packet_type);
	pk = plm_demux_seek(p->demux, sec, p->audio_packet_type, FALSE);
	if (pk == NULL)
		return NSVIDEO_ERR_DECODE;
	plm_audio_rewind(p->audio_decoder);
	plm_audio_set_time(p->audio_decoder, pk->pts - start);
	plm_buffer_write(p->audio_buffer, pk->data, pk->length);
	p->time = pk->pts - start;
	p->has_ended = FALSE;
	return NSVIDEO_OK;
}

static void nsv_mpeg_close(struct nsv *v)
{
	nsv_mpeg_free(v->priv);
	nsv_mpeg_free(v->apriv);
	v->priv = NULL;
	v->apriv = NULL;
}

const struct nsv_ops nsv_mpeg_ops = {
	"mpeg",
	nsv_mpeg_open,
	nsv_mpeg_next_frame,
	nsv_mpeg_read_audio,
	nsv_mpeg_seek,
	nsv_mpeg_seek_audio,
	nsv_mpeg_close
};
