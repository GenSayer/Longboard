/*
 * nsv_aud.c - lbvideo.dll's sound decoders, shared by the WebM and MP4
 * backends (NetSurf legacy-Windows port)
 *
 * Vorbis (libvorbis, Xiph, BSD-3), Opus (libopus, Xiph and others, BSD-3),
 * MP3 and MP2 (libmad, Underbit Technologies, GPL-2+), FLAC (dr_flac,
 * David Reid, public domain or MIT-0) and plain PCM; the same copies
 * lbaudio.dll uses, see CREDITS.md.
 *
 * A decoder pulls the track's packets through the backend's nsv_apull
 * callback, so FLAC (whose decoder reads a byte stream) and the
 * packet decoders work the same way.  After a seek the backend moves its
 * packet source and calls nsv_adec_seek: the first packet then read sets
 * the time of the sound, and everything before the wanted time is
 * dropped.
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"

#include "dr_flac.h"
#include "mad.h"
#include <ogg/ogg.h>
#include <vorbis/codec.h>
#include "opus_multistream.h"

#define NSV_AMAXCH 8

struct nsv_adec {
	int format;             /* NSAUDIO_* */
	int srcch;
	unsigned long rate;
	nsv_apull pull;
	void *pctx;
	/* the time of the next sample out, once known (have_pos) */
	double pos;
	int have_pos;
	double drop_to;         /* drop the sound before this time */
	long skip;              /* and this many samples first (Opus pre-skip) */
	long preskip;
	short *tmp;             /* decoded, srcch channels */
	long tmpcap;            /* in shorts */
	/* Vorbis */
	vorbis_info vi;
	vorbis_comment vc;
	vorbis_dsp_state vd;
	vorbis_block vb;
	int vinit;
	ogg_int64_t pno;
	/* Opus */
	OpusMSDecoder *od;
	/* MP3 */
	struct mad_stream ms;
	struct mad_frame mf;
	struct mad_synth msy;
	int minit;
	unsigned char *mbuf;    /* undecoded bytes, guard space after */
	size_t mlen, mcap;
	int mend;               /* no more packets: let libmad see the guard */
	/* FLAC: its header (the codec private data), then the packets */
	drflac *fl;
	unsigned char *fhdr;
	size_t fhlen, fpos;     /* bytes of the stream served */
	const unsigned char *fpk;
	size_t fpklen, fpkat;
	/* PCM */
	int bits, isfloat, bigend;
};

static int nsv_adec_tmp(struct nsv_adec *a, long shorts)
{
	if (a->tmpcap < shorts) {
		short *nt = realloc(a->tmp, (size_t)shorts * sizeof(short));
		if (nt == NULL)
			return 0;
		a->tmp = nt;
		a->tmpcap = shorts;
	}
	return 1;
}

/* the next packet; the first after a reset sets the time */
static int nsv_adec_next(struct nsv_adec *a, const unsigned char **d,
		size_t *len)
{
	double ts = -1;

	if (!a->pull(a->pctx, d, len, &ts))
		return 0;
	if (!a->have_pos && ts >= 0) {
		a->pos = ts;
		a->have_pos = 1;
	}
	return 1;
}

/* MP3: adds a packet to the bytes kept, zeroed guard space after */
static int nsv_mp3_add(struct nsv_adec *a, const unsigned char *d,
		size_t len)
{
	if (a->mlen + len + MAD_BUFFER_GUARD > a->mcap) {
		size_t cap = (a->mlen + len + MAD_BUFFER_GUARD) * 2;
		unsigned char *nb = realloc(a->mbuf, cap);
		if (nb == NULL)
			return 0;
		a->mbuf = nb;
		a->mcap = cap;
	}
	memcpy(a->mbuf + a->mlen, d, len);
	a->mlen += len;
	memset(a->mbuf + a->mlen, 0, MAD_BUFFER_GUARD);
	return 1;
}

/* ---- FLAC: dr_flac reads the header, then the packets, as one stream --- */

static size_t nsv_fl_read(void *u, void *out, size_t n)
{
	struct nsv_adec *a = u;
	unsigned char *o = out;
	size_t got = 0;

	while (got < n) {
		size_t k;
		if (a->fpos < a->fhlen) {
			k = a->fhlen - a->fpos;
			if (k > n - got)
				k = n - got;
			memcpy(o + got, a->fhdr + a->fpos, k);
		} else {
			if (a->fpkat >= a->fpklen) {
				if (!nsv_adec_next(a, &a->fpk, &a->fpklen))
					break;
				a->fpkat = 0;
				continue;
			}
			k = a->fpklen - a->fpkat;
			if (k > n - got)
				k = n - got;
			memcpy(o + got, a->fpk + a->fpkat, k);
			a->fpkat += k;
		}
		a->fpos += k;
		got += k;
	}
	return got;
}

/* forward only, by reading (dr_flac skips metadata blocks so) */
static drflac_bool32 nsv_fl_seek(void *u, int off, drflac_seek_origin org)
{
	struct nsv_adec *a = u;
	long to = org == DRFLAC_SEEK_SET ? off : (long)a->fpos + off;
	unsigned char junk[256];

	if (to < (long)a->fpos)
		return DRFLAC_FALSE;
	while ((long)a->fpos < to) {
		size_t k = (size_t)(to - (long)a->fpos);
		if (k > sizeof junk)
			k = sizeof junk;
		if (nsv_fl_read(a, junk, k) != k)
			return DRFLAC_FALSE;
	}
	return DRFLAC_TRUE;
}

static drflac_bool32 nsv_fl_tell(void *u, drflac_int64 *at)
{
	*at = (drflac_int64)((struct nsv_adec *)u)->fpos;
	return DRFLAC_TRUE;
}

static int nsv_fl_open(struct nsv_adec *a)
{
	if (a->fl != NULL)
		drflac_close(a->fl);
	a->fpos = 0;
	a->fpk = NULL;
	a->fpklen = a->fpkat = 0;
	a->fl = drflac_open(nsv_fl_read, nsv_fl_seek, nsv_fl_tell, a, NULL);
	return a->fl != NULL;
}

/* ---- set up ---------------------------------------------------------- */

struct nsv_adec *nsv_adec_new(const struct nsv_acfg *c, nsv_apull pull,
		void *pctx)
{
	struct nsv_adec *a = calloc(1, sizeof *a);
	int i, err;

	if (a == NULL)
		return NULL;
	a->format = c->format;
	a->srcch = c->channels;
	a->rate = c->rate;
	a->pull = pull;
	a->pctx = pctx;
	switch (c->format) {
	case NSAUDIO_VORBIS:
		vorbis_info_init(&a->vi);
		vorbis_comment_init(&a->vc);
		a->vinit = 1;
		for (i = 0; i < 3; i++) {
			ogg_packet op;
			memset(&op, 0, sizeof op);
			op.packet = (unsigned char *)c->hdr[i];
			op.bytes = (long)c->hlen[i];
			op.b_o_s = i == 0;
			op.packetno = i;
			if (c->hdr[i] == NULL ||
			    vorbis_synthesis_headerin(&a->vi, &a->vc, &op) != 0)
				goto fail;
		}
		if (a->vi.channels <= 0 || a->vi.channels > NSV_AMAXCH ||
		    a->vi.rate <= 0 || vorbis_synthesis_init(&a->vd, &a->vi) != 0)
			goto fail;
		vorbis_block_init(&a->vd, &a->vb);
		a->vinit = 2;
		a->pno = 3;
		a->srcch = a->vi.channels;
		a->rate = (unsigned long)a->vi.rate;
		break;
	case NSAUDIO_OPUS: {
		/* OpusHead (little-endian): channels, pre-skip, mapping */
		const unsigned char *d = c->hdr[0];
		int ch, streams, coupled;
		unsigned char map[NSV_AMAXCH];
		if (d == NULL || c->hlen[0] < 19 || memcmp(d, "OpusHead", 8) != 0)
			goto fail;
		ch = d[9];
		a->preskip = d[10] | (d[11] << 8);
		if (ch < 1 || ch > NSV_AMAXCH)
			goto fail;
		if (d[18] == 0) {
			if (ch > 2)
				goto fail;
			streams = 1;
			coupled = ch == 2;
			map[0] = 0;
			map[1] = 1;
		} else {
			if (c->hlen[0] < (size_t)(21 + ch))
				goto fail;
			streams = d[19];
			coupled = d[20];
			memcpy(map, d + 21, (size_t)ch);
		}
		a->od = opus_multistream_decoder_create(48000, ch, streams,
				coupled, map, &err);
		if (a->od == NULL || err != OPUS_OK)
			goto fail;
		a->srcch = ch;
		a->rate = 48000;
		a->skip = a->preskip;
		break;
	}
	case NSAUDIO_MPEG:
		if (a->srcch < 1 || a->srcch > 2 || a->rate == 0)
			goto fail;
		mad_stream_init(&a->ms);
		mad_frame_init(&a->mf);
		mad_synth_init(&a->msy);
		a->minit = 1;
		/* the channels from the first frame's header: MP4 files often
		 * say 2 for mono MP3 */
		{
			const unsigned char *d;
			size_t len;
			if (nsv_adec_next(a, &d, &len)) {
				if (len >= 4 && d[0] == 0xff &&
				    (d[1] & 0xe0) == 0xe0)
					a->srcch = (d[3] >> 6) == 3 ? 1 : 2;
				if (!nsv_mp3_add(a, d, len))
					goto fail;
			}
		}
		break;
	case NSAUDIO_FLAC:
		/* "fLaC" and the metadata blocks (Matroska's codec private) */
		if (c->hdr[0] == NULL || c->hlen[0] < 42 ||
		    memcmp(c->hdr[0], "fLaC", 4) != 0)
			goto fail;
		a->fhdr = malloc(c->hlen[0]);
		if (a->fhdr == NULL)
			goto fail;
		memcpy(a->fhdr, c->hdr[0], c->hlen[0]);
		a->fhlen = c->hlen[0];
		if (!nsv_fl_open(a) || a->fl->channels < 1 ||
		    a->fl->channels > NSV_AMAXCH || a->fl->sampleRate == 0)
			goto fail;
		a->srcch = a->fl->channels;
		a->rate = a->fl->sampleRate;
		break;
	case NSAUDIO_WAV:
		a->bits = c->bits;
		a->isfloat = c->isfloat;
		a->bigend = c->bigend;
		if (a->srcch < 1 || a->srcch > NSV_AMAXCH || a->rate == 0 ||
		    (a->isfloat ? (a->bits != 32 && a->bits != 64) :
		     (a->bits != 16 && a->bits != 24 && a->bits != 32)))
			goto fail;
		break;
	default:
		goto fail;
	}
	return a;
fail:
	nsv_adec_free(a);
	return NULL;
}

void nsv_adec_free(struct nsv_adec *a)
{
	if (a == NULL)
		return;
	if (a->vinit >= 2) {
		vorbis_block_clear(&a->vb);
		vorbis_dsp_clear(&a->vd);
	}
	if (a->vinit >= 1) {
		vorbis_comment_clear(&a->vc);
		vorbis_info_clear(&a->vi);
	}
	if (a->od != NULL)
		opus_multistream_decoder_destroy(a->od);
	if (a->minit) {
		mad_synth_finish(&a->msy);
		mad_frame_finish(&a->mf);
		mad_stream_finish(&a->ms);
	}
	if (a->fl != NULL)
		drflac_close(a->fl);
	free(a->fhdr);
	free(a->mbuf);
	free(a->tmp);
	free(a);
}

int nsv_adec_channels(const struct nsv_adec *a)
{
	return a->srcch;
}

unsigned long nsv_adec_rate(const struct nsv_adec *a)
{
	return a->rate;
}

/* the backend has moved its packets to (at or before) sec */
void nsv_adec_seek(struct nsv_adec *a, double sec)
{
	a->have_pos = 0;
	a->drop_to = sec;
	a->skip = sec <= 0 ? a->preskip : 0;
	switch (a->format) {
	case NSAUDIO_VORBIS:
		vorbis_synthesis_restart(&a->vd);
		break;
	case NSAUDIO_OPUS:
		opus_multistream_decoder_ctl(a->od, OPUS_RESET_STATE);
		break;
	case NSAUDIO_MPEG:
		mad_synth_finish(&a->msy);
		mad_frame_finish(&a->mf);
		mad_stream_finish(&a->ms);
		mad_stream_init(&a->ms);
		mad_frame_init(&a->mf);
		mad_synth_init(&a->msy);
		a->mlen = 0;
		a->mend = 0;
		break;
	case NSAUDIO_FLAC:
		nsv_fl_open(a);
		break;
	}
}

/* ---- decoding ---------------------------------------------------------- */

static short nsv_mad_s16(mad_fixed_t x)
{
	x += (1L << (MAD_F_FRACBITS - 16));
	if (x >= MAD_F_ONE)
		x = MAD_F_ONE - 1;
	else if (x < -MAD_F_ONE)
		x = -MAD_F_ONE;
	return (short)(x >> (MAD_F_FRACBITS + 1 - 16));
}

/* MP3 frames from the bytes kept, more packets as needed */
static long nsv_adec_mp3(struct nsv_adec *a)
{
	long got = 0;

	for (;;) {
		const unsigned char *d;
		size_t len;
		if (a->mlen > 0) {
			/* libmad wants the guard bytes after the last frame */
			mad_stream_buffer(&a->ms, a->mbuf, a->mlen +
					(a->mend ? MAD_BUFFER_GUARD : 0));
			for (;;) {
				int c, j, n, fch;
				if (mad_frame_decode(&a->mf, &a->ms) == -1) {
					if (a->ms.error == MAD_ERROR_BUFLEN)
						break;
					if (!MAD_RECOVERABLE(a->ms.error))
						break;
					if (a->ms.error != MAD_ERROR_BADDATAPTR)
						continue;
					mad_frame_mute(&a->mf);
				}
				mad_synth_frame(&a->msy, &a->mf);
				n = a->msy.pcm.length;
				fch = a->msy.pcm.channels;
				if (!nsv_adec_tmp(a, (got + n) * a->srcch))
					return got;
				for (j = 0; j < n; j++)
					for (c = 0; c < a->srcch; c++)
						a->tmp[(got + j) * a->srcch + c] =
							nsv_mad_s16(a->msy.pcm.samples
							[c < fch ? c : 0][j]);
				got += n;
			}
			/* keep what was not decoded */
			if (a->ms.next_frame != NULL) {
				size_t used = (size_t)(a->ms.next_frame - a->mbuf);
				if (used > a->mlen)
					used = a->mlen;
				memmove(a->mbuf, a->mbuf + used, a->mlen - used);
				a->mlen -= used;
			}
		}
		if (got > 0)
			return got;
		if (!nsv_adec_next(a, &d, &len)) {
			if (a->mend || a->mlen == 0)
				return 0;
			a->mend = 1;
			continue;
		}
		if (!nsv_mp3_add(a, d, len))
			return 0;
	}
}

/* one packet's sound (or FLAC's next block) into a->tmp: frames, 0 end */
static long nsv_adec_decode(struct nsv_adec *a)
{
	const unsigned char *d;
	size_t len;

	switch (a->format) {
	case NSAUDIO_MPEG:
		return nsv_adec_mp3(a);
	case NSAUDIO_FLAC: {
		drflac_uint64 n;
		if (a->fl == NULL || !nsv_adec_tmp(a, 4096L * a->srcch))
			return 0;
		n = drflac_read_pcm_frames_s16(a->fl, 4096, a->tmp);
		return (long)n;
	}
	}
	for (;;) {
		long got = 0;
		if (!nsv_adec_next(a, &d, &len))
			return 0;
		if (a->format == NSAUDIO_OPUS) {
			int n;
			if (!nsv_adec_tmp(a, 5760L * a->srcch))
				return 0;
			n = opus_multistream_decode(a->od, d, (opus_int32)len,
					a->tmp, 5760, 0);
			if (n > 0)
				got = n;
		} else if (a->format == NSAUDIO_VORBIS) {
			ogg_packet op;
			float **pcm;
			int n;
			memset(&op, 0, sizeof op);
			op.packet = (unsigned char *)d;
			op.bytes = (long)len;
			op.packetno = a->pno++;
			op.granulepos = -1;
			if (vorbis_synthesis(&a->vb, &op) == 0)
				vorbis_synthesis_blockin(&a->vd, &a->vb);
			while ((n = vorbis_synthesis_pcmout(&a->vd, &pcm)) > 0) {
				int c, j;
				if (!nsv_adec_tmp(a, (got + n) * a->srcch))
					break;
				for (j = 0; j < n; j++)
					for (c = 0; c < a->srcch; c++)
						a->tmp[(got + j) * a->srcch + c] =
							nsv_f2s(pcm[c][j]);
				got += n;
				vorbis_synthesis_read(&a->vd, n);
			}
		} else {
			/* PCM: the top 16 bits of each sample */
			int bps = a->bits / 8, k;
			long ns = (long)(len / (size_t)bps), i;
			if (!nsv_adec_tmp(a, ns + a->srcch))
				return 0;
			for (i = 0; i < ns; i++) {
				const unsigned char *s = d + i * bps;
				unsigned char b[8];
				for (k = 0; k < bps; k++)
					b[k] = a->bigend ? s[bps - 1 - k] : s[k];
				if (a->isfloat && bps == 4) {
					float f;
					memcpy(&f, b, 4);
					a->tmp[i] = nsv_f2s(f);
				} else if (a->isfloat) {
					double f;
					memcpy(&f, b, 8);
					a->tmp[i] = nsv_f2s((float)f);
				} else {
					a->tmp[i] = (short)(b[bps - 1] << 8 |
						b[bps - 2]);
				}
			}
			got = ns / a->srcch;
		}
		if (got > 0)
			return got;
	}
}

long nsv_adec_read(struct nsv *v, struct nsv_adec *a, short *out,
		long max_frames)
{
	int och = v->info.channels;
	long got = nsv_audio_take(v, out, max_frames);

	while (got < max_frames) {
		long n = nsv_adec_decode(a), skip, k;
		short *src;
		if (n <= 0)
			break;
		skip = a->skip;
		if (a->have_pos && a->drop_to > a->pos) {
			long s2 = (long)((a->drop_to - a->pos) * (double)a->rate);
			if (s2 > skip)
				skip = s2;
		}
		a->drop_to = 0;
		if (skip > n) {
			a->skip = skip - n;
			a->pos += (double)n / a->rate;
			continue;
		}
		a->skip = 0;
		a->pos += (double)n / a->rate;
		src = a->tmp + skip * a->srcch;
		n -= skip;
		if (n <= 0)
			continue;
		if (a->srcch > 2) {
			/* down to stereo in place: the output is never longer */
			nsv_downmix(src, a->srcch, n, a->tmp);
			src = a->tmp;
		}
		k = max_frames - got;
		if (k > n)
			k = n;
		memcpy(out + got * och, src, (size_t)k * och * sizeof(short));
		got += k;
		if (k < n && nsv_audio_keep(v, src + k * och, n - k) != NSVIDEO_OK)
			break;
	}
	return got;
}
