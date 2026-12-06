/*
 * nsaudio.c - lbaudio.dll: the audio decoders behind port/include/nsaudio.h
 * (NetSurf legacy-Windows port)
 *
 * WAV and FLAC: dr_wav and dr_flac (David Reid, public domain / MIT-0).
 * MPEG audio layers I-III: libmad (Underbit, GPL-2.0-or-later), driven
 * frame by frame here, with a frame index for an exact length and seeking,
 * and the LAME tag's encoder delay and padding trimmed (gapless).
 * Ogg Vorbis: libvorbis's vorbisfile over a memory reader (Xiph, BSD-3).
 * Ogg Opus: libopus (BSD-3) behind a small Ogg reader of our own on libogg,
 * since opusfile is not part of the port: OpusHead, pre-skip, output gain,
 * channel mapping families 0 and 1, end trimming from the last granule.
 * AAC (ADTS, MP4/M4A): nsaac.c, only with an AAC backend built in (the OS
 * decoder or FAAD2; neither in official binaries).
 * See CREDITS.md for the licences.
 *
 * Everything is single-threaded and allocated here; the caller owns only
 * its PCM buffers.  Written for C89 and MSVC 4.1 onwards.
 */

#include <stdlib.h>
#include <string.h>
#include <limits.h>

#include "dr_wav.h"
#include "dr_flac.h"
#include "mad.h"
#include <ogg/ogg.h>
#include <vorbis/codec.h>
/* no stdio callbacks: they use _fseeki64, which MSVC 4.x/6 lack, and
   every stream here is read from memory */
#define OV_EXCLUDE_STATIC_CALLBACKS
#include <vorbis/vorbisfile.h>
#include "opus_multistream.h"

#include "nsaudio.h"
#include "nsaac.h"

/* the most source channels mixed down (Vorbis and Opus family 1 stop at 8) */
#define NSA_MAXCH 8
/* frames decoded into the mix-down buffer at a time */
#define NSA_CHUNK 1024
/* an Opus packet decodes to at most 120 ms, 5760 frames at 48 kHz */
#define NSA_OPUS_MAXFRAMES 5760
/* MPEG audio: frames decoded before a seek target, to refill the layer III
 * bit reservoir and the synthesis filter */
#define NSA_MAD_PREROLL 10
/* the most frames a length can be (an unsigned long on every target) */
#define NSA_MAXLEN 0xffffffffUL

/* channel orders for the mix-down */
#define NSA_ORDER_WAV 0     /* L R C LFE BL BR SL SR (WAVEFORMATEXTENSIBLE) */
#define NSA_ORDER_VORBIS 1  /* Vorbis I and Opus family 1 */

struct nsa_mad {
	struct mad_stream stream;
	struct mad_frame frame;
	struct mad_synth synth;
	unsigned long *index;   /* byte offset of each audio frame */
	unsigned long nframes;  /* audio frames (the Xing/Info frame excluded) */
	unsigned long first;    /* offset of the first audio frame */
	unsigned int spf;       /* samples per frame */
	unsigned long skip;     /* source samples to drop at the start */
	unsigned long total;    /* output frames after trimming */
	unsigned long next;     /* index of the next frame to decode */
	unsigned int have;      /* samples in synth.pcm not yet given out */
	unsigned int at;        /* first of them */
	int started;
};

struct nsa_opus {
	ogg_sync_state oy;
	ogg_stream_state os;
	OpusMSDecoder *dec;
	long serial;
	int preskip;
	ogg_int64_t end;        /* last granule position: samples incl. pre-skip */
	ogg_int64_t done;       /* samples decoded so far, incl. pre-skip */
	short *pcm;             /* NSA_OPUS_MAXFRAMES * channels */
	int have;               /* frames in pcm not yet given out */
	int at;
	int eos;
	int headers;            /* header packets seen (2 when audio starts) */
};

struct nsa {
	int format;
	unsigned long rate;
	int srcch;
	int outch;
	int order;
	unsigned long frames;
	unsigned char *data;
	size_t len;
	size_t vpos;            /* vorbisfile reader position */
	drwav wav;
	drflac *flac;
	OggVorbis_File vf;
	int vf_open;
	int vlink;              /* the Vorbis link being read */
	struct nsa_mad *mad;
	struct nsa_opus *opus;
	struct nsa_aac *aac;
	short *mix;             /* NSA_CHUNK * srcch, for the mix-down */
	long wl[NSA_MAXCH];     /* mix-down weights, Q8 */
	long wr[NSA_MAXCH];
	long norm;              /* sum of one side's weights */
};

int nsaudio_version(void)
{
	return NSAUDIO_ABI_VERSION;
}

int nsaudio_formats(void)
{
	return nsa_aac_available() ? NSAUDIO_ALL :
		NSAUDIO_ALL & ~(1 << NSAUDIO_AAC);
}

/* ---- sniffing ----------------------------------------------------------- */

static unsigned long nsa_be32(const unsigned char *p)
{
	return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
		((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

static unsigned int nsa_le16(const unsigned char *p)
{
	return (unsigned int)p[0] | ((unsigned int)p[1] << 8);
}

/* length of an ID3v2 tag at data, or 0 */
static size_t nsa_id3_len(const unsigned char *data, size_t len)
{
	size_t n;

	if (len < 10 || memcmp(data, "ID3", 3) != 0 ||
	    ((data[6] | data[7] | data[8] | data[9]) & 0x80) != 0)
		return 0;
	n = ((size_t)data[6] << 21) | ((size_t)data[7] << 14) |
		((size_t)data[8] << 7) | (size_t)data[9];
	n += 10;
	if (data[5] & 0x10)
		n += 10; /* footer */
	return n <= len ? n : len;
}

/* a plausible MPEG audio frame header at p */
static int nsa_mpeg_sync(const unsigned char *p)
{
	return p[0] == 0xff && (p[1] & 0xe0) == 0xe0 &&
		((p[1] >> 1) & 3) != 0 &&       /* layer */
		((p[1] >> 3) & 3) != 1 &&       /* version */
		(p[2] >> 4) != 15 &&            /* bitrate */
		((p[2] >> 2) & 3) != 3;         /* sample rate */
}

int nsaudio_sniff(const unsigned char *data, size_t len)
{
	size_t id3;

	if (data == NULL)
		return 0;
	if (len >= 12 && memcmp(data, "RIFF", 4) == 0 &&
	    memcmp(data + 8, "WAVE", 4) == 0)
		return NSAUDIO_WAV;
	if (len >= 4 && memcmp(data, "fLaC", 4) == 0)
		return NSAUDIO_FLAC;
	if (len >= 28 && memcmp(data, "OggS", 4) == 0) {
		size_t body = 27 + (size_t)data[26];
		if (len >= body + 8) {
			const unsigned char *p = data + body;
			if (memcmp(p, "\001vorbis", 7) == 0)
				return NSAUDIO_VORBIS;
			if (memcmp(p, "OpusHead", 8) == 0)
				return NSAUDIO_OPUS;
			if (memcmp(p, "\177FLAC", 5) == 0)
				return NSAUDIO_FLAC;
		}
		return 0;
	}
	id3 = nsa_id3_len(data, len);
	if (id3 > 0 && len >= id3 + 4) {
		if (memcmp(data + id3, "fLaC", 4) == 0)
			return NSAUDIO_FLAC;
		if (nsa_mpeg_sync(data + id3))
			return NSAUDIO_MPEG;
		if (nsa_aac_sniff(data, len))
			return NSAUDIO_AAC;
		return 0;
	}
	if (len >= 4 && nsa_mpeg_sync(data))
		return NSAUDIO_MPEG;
	if (nsa_aac_sniff(data, len))
		return NSAUDIO_AAC;
	return 0;
}

/* ---- the length from the headers (nsaudio_probe) ------------------------ */

static int nsa_mad_xing(const unsigned char *p, size_t n,
		unsigned long *delay, unsigned long *pad);

static unsigned long nsa_le32(const unsigned char *p)
{
	return (unsigned long)p[0] | ((unsigned long)p[1] << 8) |
		((unsigned long)p[2] << 16) | ((unsigned long)p[3] << 24);
}

/* WAV: the fmt, fact and data chunks */
static double nsa_probe_wav(const unsigned char *d, size_t n,
		unsigned long total)
{
	size_t at = 12;
	unsigned int tag = 0, align = 0;
	unsigned long rate = 0, bps = 0, fact = 0, size;
	int got_fact = 0;

	while (at + 8 <= n) {
		size = nsa_le32(d + at + 4);
		if (memcmp(d + at, "fmt ", 4) == 0 && at + 24 <= n) {
			tag = nsa_le16(d + at + 8);
			rate = nsa_le32(d + at + 12);
			bps = nsa_le32(d + at + 16);
			align = nsa_le16(d + at + 20);
		} else if (memcmp(d + at, "fact", 4) == 0 && at + 12 <= n) {
			fact = nsa_le32(d + at + 8);
			got_fact = 1;
		} else if (memcmp(d + at, "data", 4) == 0) {
			/* streamed files leave the size 0 or ~0 */
			if (total > at + 8 && (size == 0 ||
			    size == 0xffffffffUL || size > total - at - 8))
				size = total - (unsigned long)at - 8;
			if (rate == 0)
				return 0;
			if (tag == 1 || tag == 3 || tag == 6 || tag == 7 ||
			    tag == 0xfffe)
				return align ? (double)(size / align) / rate : 0;
			if (got_fact)
				return (double)fact / rate;
			return bps ? (double)size / bps : 0;
		}
		if (size > n - at - 8)
			break;
		at += 8 + size + (size & 1);
	}
	return 0;
}

/* FLAC: STREAMINFO's sample rate and total samples, s at its data */
static double nsa_probe_streaminfo(const unsigned char *s)
{
	unsigned long rate = ((unsigned long)s[10] << 12) |
		((unsigned long)s[11] << 4) | (s[12] >> 4);
	double samples = (double)(s[13] & 15) * 4294967296.0 +
		(double)nsa_be32(s + 14);

	return rate ? samples / rate : 0;
}

/* MPEG audio: the Xing/Info or VBRI frame count, else the bit rate */
static double nsa_probe_mpeg(const unsigned char *d, size_t n,
		unsigned long total)
{
	static const unsigned short br[5][15] = {
		{ 0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384,
		  416, 448 },                           /* MPEG-1 layer I */
		{ 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320,
		  384 },                                /* MPEG-1 layer II */
		{ 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256,
		  320 },                                /* MPEG-1 layer III */
		{ 0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224,
		  256 },                                /* MPEG-2 layer I */
		{ 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144,
		  160 }                                 /* MPEG-2 layers II, III */
	};
	static const unsigned short sr[3] = { 44100, 48000, 32000 };
	size_t start, side, x;
	const unsigned char *p;
	int ver, layer, mono;
	unsigned long rate, kbps, spf, frames = 0, delay = 0, pad = 0;
	double samples;

	/* the tag's real length: nsa_id3_len stops at n */
	start = 0;
	if (n >= 10 && memcmp(d, "ID3", 3) == 0) {
		start = nsa_id3_len(d, n);
		if (start >= n)
			return 0;       /* the first frame is past what we have */
	}
	if (start + 4 > n || !nsa_mpeg_sync(d + start))
		return 0;
	p = d + start;
	ver = (p[1] >> 3) & 3;                  /* 3 MPEG-1, 2 MPEG-2, 0 2.5 */
	layer = 4 - ((p[1] >> 1) & 3);
	rate = sr[(p[2] >> 2) & 3] >> (ver == 3 ? 0 : ver == 2 ? 1 : 2);
	kbps = br[ver == 3 ? layer - 1 : layer == 1 ? 3 : 4][p[2] >> 4];
	mono = (p[3] >> 6) == 3;
	spf = layer == 1 ? 384 : layer == 3 && ver != 3 ? 576 : 1152;

	if (layer == 3) {
		side = ver == 3 ? (mono ? 17 : 32) : (mono ? 9 : 17);
		x = 4 + side + ((p[1] & 1) ? 0 : 2);    /* after the CRC */
		if (start + x + 12 <= n && (memcmp(p + x, "Xing", 4) == 0 ||
		    memcmp(p + x, "Info", 4) == 0) && (nsa_be32(p + x + 4) & 1)) {
			frames = nsa_be32(p + x + 8);
			nsa_mad_xing(p + x, n - start - x, &delay, &pad);
		} else if (start + 36 + 18 <= n &&
		    memcmp(p + 36, "VBRI", 4) == 0) {
			frames = nsa_be32(p + 36 + 14);
		}
	}
	if (frames != 0 && rate != 0) {
		/* as nsa_mad_open trims it (gapless) */
		samples = (double)frames * spf;
		if (delay != 0 || pad != 0) {
			double cut = (double)delay + 529 +
				(pad > 529 ? pad - 529 : 0);
			if (cut < samples)
				samples -= cut;
		}
		return samples / rate;
	}
	if (kbps == 0 || total <= start)
		return 0;       /* free format, or no size */
	return (double)(total - start) * 8 / (kbps * 1000.0);
}

/* Ogg: the last granule position of the first stream, in its pages in
 * t[0..tn) (the file's end) */
static double nsa_ogg_last_granule(const unsigned char *t, size_t tn,
		unsigned long serial)
{
	size_t i;
	double g;

	if (tn < 27)
		return -1;
	for (i = tn - 27 + 1; i-- > 0; ) {
		if (memcmp(t + i, "OggS", 4) != 0 || t[i + 4] != 0 ||
		    nsa_le32(t + i + 14) != serial)
			continue;
		if (nsa_le32(t + i + 6) == 0xffffffffUL &&
		    nsa_le32(t + i + 10) == 0xffffffffUL)
			continue;       /* no packet ends on this page */
		g = (double)nsa_le32(t + i + 10) * 4294967296.0 +
			(double)nsa_le32(t + i + 6);
		return g;
	}
	return -1;
}

/* MP4: mvhd's duration and time scale, p at its "mvhd" */
static double nsa_probe_mvhd(const unsigned char *p, size_t n)
{
	unsigned long scale;
	double dur;

	if (n < 4 + 32)
		return -1;
	if (p[4] == 1) {
		scale = nsa_be32(p + 4 + 20);
		dur = (double)nsa_be32(p + 4 + 24) * 4294967296.0 +
			(double)nsa_be32(p + 4 + 28);
	} else {
		scale = nsa_be32(p + 4 + 12);
		dur = (double)nsa_be32(p + 4 + 16);
	}
	return scale ? dur / scale : -1;
}

/* an "mvhd" box in d[0..n) */
static const unsigned char *nsa_find_mvhd(const unsigned char *d, size_t n)
{
	size_t i;

	for (i = 4; i + 4 <= n; i++)
		if (memcmp(d + i, "mvhd", 4) == 0 && nsa_be32(d + i - 4) >= 8 + 100)
			return d + i;
	return NULL;
}

int nsaudio_probe(const unsigned char *head, size_t hlen,
		const unsigned char *tail, size_t tlen, unsigned long total,
		int *format, double *seconds)
{
	int fmt;
	double sec = 0, g;
	const unsigned char *p;

	if (format == NULL || seconds == NULL)
		return NSAUDIO_ERR_ARGS;
	*format = 0;
	*seconds = 0;
	fmt = nsaudio_sniff(head, hlen);
	if (fmt == 0)
		return NSAUDIO_ERR_FORMAT;
	*format = fmt;
	/* all of it in head: that is the tail too */
	if (tail == NULL && total != 0 && hlen >= total) {
		tail = head;
		tlen = hlen;
	}
	if (fmt == NSAUDIO_WAV) {
		sec = nsa_probe_wav(head, hlen, total);
	} else if (fmt == NSAUDIO_FLAC && memcmp(head, "OggS", 4) != 0) {
		size_t at = nsa_id3_len(head, hlen);
		if (at + 8 + 34 <= hlen && memcmp(head + at, "fLaC", 4) == 0 &&
		    (head[at + 4] & 0x7f) == 0)
			sec = nsa_probe_streaminfo(head + at + 8);
	} else if (fmt == NSAUDIO_MPEG) {
		sec = nsa_probe_mpeg(head, hlen, total);
	} else if (fmt == NSAUDIO_VORBIS || fmt == NSAUDIO_OPUS ||
	    fmt == NSAUDIO_FLAC) {
		/* the first page's packet: the rate (and Opus's pre-skip) */
		const unsigned char *b = head + 27 + head[26];
		size_t left = hlen - (size_t)(b - head);
		double rate = 0, skip = 0;

		if (fmt == NSAUDIO_VORBIS && left >= 16)
			rate = (double)nsa_le32(b + 12);
		else if (fmt == NSAUDIO_OPUS && left >= 12) {
			rate = 48000;
			skip = (double)nsa_le16(b + 10);
		} else if (fmt == NSAUDIO_FLAC && left >= 17 + 34)
			rate = (double)(((unsigned long)b[17 + 10] << 12) |
				((unsigned long)b[17 + 11] << 4) |
				(b[17 + 12] >> 4));
		if (rate <= 0)
			return NSAUDIO_OK;
		if (tail == NULL)
			return NSAUDIO_PROBE_TAIL;
		g = nsa_ogg_last_granule(tail, tlen, nsa_le32(head + 14));
		if (g > skip)
			sec = (g - skip) / rate;
	} else if (fmt == NSAUDIO_AAC && hlen >= 8 &&
	    memcmp(head + 4, "ftyp", 4) == 0) {
		/* MP4: moov's mvhd, at the start or (after mdat) the end */
		size_t at = 0;
		unsigned long size;

		while (at + 8 <= hlen) {
			size = nsa_be32(head + at);
			if (memcmp(head + at + 4, "moov", 4) == 0) {
				p = nsa_find_mvhd(head + at, hlen - at);
				if (p != NULL)
					sec = nsa_probe_mvhd(p,
						hlen - (size_t)(p - head));
				break;
			}
			if (size < 8 || size > hlen - at) {
				/* mdat (or a 64-bit size) runs past the head */
				if (tail == NULL)
					return NSAUDIO_PROBE_TAIL;
				p = nsa_find_mvhd(tail, tlen);
				if (p != NULL)
					sec = nsa_probe_mvhd(p,
						tlen - (size_t)(p - tail));
				break;
			}
			at += size;
		}
	}
	/* ADTS AAC and anything not found: the length is not known */
	*seconds = sec > 0 ? sec : 0;
	return NSAUDIO_OK;
}

/* ---- mix-down ----------------------------------------------------------- */

/*
 * Weights (Q8) for mixing srcch channels in the given order to stereo:
 * fronts 1, centre and surrounds 1/sqrt(2), LFE left out, normalised by
 * one side's total so nothing clips.
 */
static void nsa_mix_setup(struct nsa *s)
{
	/* role of each channel: 0 left, 1 right, 2 centre, 3 LFE */
	static const signed char wav[NSA_MAXCH] = { 0, 1, 2, 3, 0, 1, 0, 1 };
	static const signed char vorbis[6][NSA_MAXCH] = {
		{ 0, 2, 1 },                    /* 3: L C R */
		{ 0, 1, 0, 1 },                 /* 4: FL FR RL RR */
		{ 0, 2, 1, 0, 1 },              /* 5: FL C FR RL RR */
		{ 0, 2, 1, 0, 1, 3 },           /* 6: FL C FR RL RR LFE */
		{ 0, 2, 1, 0, 1, 2, 3 },        /* 7: FL C FR SL SR RC LFE */
		{ 0, 2, 1, 0, 1, 0, 1, 3 }      /* 8: FL C FR SL SR RL RR LFE */
	};
	int c;
	int front = 1;

	s->norm = 0;
	for (c = 0; c < s->srcch; c++) {
		int role = s->order == NSA_ORDER_VORBIS ?
			vorbis[s->srcch - 3][c] : wav[c];
		/* the first left and right are the fronts, at full weight */
		long w = 181;
		if (role == 0 || role == 1) {
			if (c < 2 || (s->order == NSA_ORDER_VORBIS && c < 3))
				w = 256;
		}
		(void)front;
		s->wl[c] = role == 0 ? w : role == 2 ? 181 : 0;
		s->wr[c] = role == 1 ? w : role == 2 ? 181 : 0;
		s->norm += s->wl[c];
	}
	if (s->norm <= 0)
		s->norm = 256;
}

static void nsa_mix(const struct nsa *s, const short *in, short *out, long n)
{
	long i;
	int c;

	for (i = 0; i < n; i++) {
		long l = 0, r = 0;
		for (c = 0; c < s->srcch; c++) {
			l += (long)in[c] * s->wl[c];
			r += (long)in[c] * s->wr[c];
		}
		l /= s->norm;
		r /= s->norm;
		out[0] = (short)(l > 32767 ? 32767 : l < -32768 ? -32768 : l);
		out[1] = (short)(r > 32767 ? 32767 : r < -32768 ? -32768 : r);
		in += s->srcch;
		out += 2;
	}
}

/* ---- WAV, FLAC ------------------------------------------------------------ */

static int nsa_wav_open(struct nsa *s)
{
	if (!drwav_init_memory(&s->wav, s->data, s->len, NULL))
		return NSAUDIO_ERR_DECODE;
	if (s->wav.channels == 0 || s->wav.sampleRate == 0) {
		drwav_uninit(&s->wav);
		return NSAUDIO_ERR_DECODE;
	}
	s->rate = s->wav.sampleRate;
	s->srcch = s->wav.channels;
	s->order = NSA_ORDER_WAV;
	s->frames = s->wav.totalPCMFrameCount > NSA_MAXLEN ? 0 :
		(unsigned long)s->wav.totalPCMFrameCount;
	return NSAUDIO_OK;
}

static int nsa_flac_open(struct nsa *s)
{
	s->flac = drflac_open_memory(s->data, s->len, NULL);
	if (s->flac == NULL)
		return NSAUDIO_ERR_DECODE;
	if (s->flac->channels == 0 || s->flac->sampleRate == 0)
		return NSAUDIO_ERR_DECODE;
	s->rate = s->flac->sampleRate;
	s->srcch = s->flac->channels;
	s->order = NSA_ORDER_WAV;
	s->frames = s->flac->totalPCMFrameCount > NSA_MAXLEN ? 0 :
		(unsigned long)s->flac->totalPCMFrameCount;
	/* Ogg FLAC writers often leave STREAMINFO's total at
	 * 0; the last page's granule position is the sample count */
	if (s->frames == 0 && s->len >= 27 && memcmp(s->data, "OggS", 4) == 0) {
		double g = nsa_ogg_last_granule(s->data, s->len,
				nsa_le32(s->data + 14));
		if (g > 0 && g <= (double)NSA_MAXLEN)
			s->frames = (unsigned long)g;
	}
	return NSAUDIO_OK;
}

/* ---- Ogg Vorbis ------------------------------------------------------------ */

static size_t nsa_vread(void *ptr, size_t size, size_t nmemb, void *ds)
{
	struct nsa *s = ds;
	size_t want = size * nmemb;
	size_t left = s->len - s->vpos;

	if (size == 0)
		return 0;
	if (want > left)
		want = left - left % size;
	memcpy(ptr, s->data + s->vpos, want);
	s->vpos += want;
	return want / size;
}

static int nsa_vseek(void *ds, ogg_int64_t offset, int whence)
{
	struct nsa *s = ds;
	ogg_int64_t to;

	if (whence == 0)
		to = offset;
	else if (whence == 1)
		to = (ogg_int64_t)s->vpos + offset;
	else
		to = (ogg_int64_t)s->len + offset;
	if (to < 0 || to > (ogg_int64_t)s->len)
		return -1;
	s->vpos = (size_t)to;
	return 0;
}

static long nsa_vtell(void *ds)
{
	struct nsa *s = ds;
	return (long)s->vpos;
}

static int nsa_vorbis_open(struct nsa *s)
{
	ov_callbacks cb;
	vorbis_info *vi;
	ogg_int64_t total;

	cb.read_func = nsa_vread;
	cb.seek_func = nsa_vseek;
	cb.close_func = NULL;
	cb.tell_func = nsa_vtell;
	s->vpos = 0;
	if (ov_open_callbacks(s, &s->vf, NULL, 0, cb) < 0)
		return NSAUDIO_ERR_DECODE;
	s->vf_open = 1;
	vi = ov_info(&s->vf, -1);
	if (vi == NULL || vi->channels <= 0 || vi->rate <= 0 ||
	    vi->channels > NSA_MAXCH)
		return NSAUDIO_ERR_DECODE;
	s->rate = (unsigned long)vi->rate;
	s->srcch = vi->channels;
	s->order = NSA_ORDER_VORBIS;
	s->vlink = -1;
	total = ov_pcm_total(&s->vf, -1);
	s->frames = total > 0 && total <= (ogg_int64_t)NSA_MAXLEN ?
		(unsigned long)total : 0;
	return NSAUDIO_OK;
}

/* source frames into buf (srcch channels) */
static long nsa_vorbis_read(struct nsa *s, short *buf, long n)
{
	for (;;) {
		int link;
		long got = ov_read(&s->vf, (char *)buf,
				(int)(n * s->srcch * 2), 0, 2, 1, &link);
		if (got == OV_HOLE)
			continue;
		if (got < 0)
			return -1;
		if (got == 0)
			return 0;
		if (link != s->vlink) {
			/* a chained stream: go on only while the format holds */
			vorbis_info *vi = ov_info(&s->vf, link);
			if (vi == NULL || vi->channels != s->srcch ||
			    (unsigned long)vi->rate != s->rate)
				return 0;
			s->vlink = link;
		}
		return got / (s->srcch * 2);
	}
}

/* ---- Ogg Opus ----------------------------------------------------------- */

/* feeds the whole file to a fresh sync state */
static int nsa_opus_feed(struct nsa *s, ogg_sync_state *oy)
{
	char *buf;

	ogg_sync_init(oy);
	buf = ogg_sync_buffer(oy, (long)s->len);
	if (buf == NULL)
		return 0;
	memcpy(buf, s->data, s->len);
	ogg_sync_wrote(oy, (long)s->len);
	return 1;
}

static int nsa_opus_open(struct nsa *s)
{
	struct nsa_opus *o;
	ogg_page og;
	ogg_packet op;
	unsigned char mapping[256];
	int streams, coupled, family, i, err;
	int gain;
	const unsigned char *h;

	o = calloc(1, sizeof *o);
	if (o == NULL)
		return NSAUDIO_ERR_NOMEM;
	s->opus = o;
	o->serial = -1;

	/* the identification header: the first packet of a BOS page */
	if (!nsa_opus_feed(s, &o->oy))
		return NSAUDIO_ERR_NOMEM;
	while (ogg_sync_pageout(&o->oy, &og) == 1) {
		if (!ogg_page_bos(&og))
			break;
		ogg_stream_init(&o->os, ogg_page_serialno(&og));
		ogg_stream_pagein(&o->os, &og);
		if (ogg_stream_packetout(&o->os, &op) == 1 && op.bytes >= 19 &&
		    memcmp(op.packet, "OpusHead", 8) == 0) {
			o->serial = ogg_page_serialno(&og);
			break;
		}
		ogg_stream_clear(&o->os);
	}
	if (o->serial == -1)
		return NSAUDIO_ERR_DECODE;
	h = op.packet;
	if ((h[8] & 0xf0) != 0)
		return NSAUDIO_ERR_DECODE; /* major version not 0 */
	s->srcch = h[9];
	o->preskip = (int)nsa_le16(h + 10);
	gain = (int)(short)nsa_le16(h + 16);
	family = h[18];
	if (s->srcch == 0)
		return NSAUDIO_ERR_DECODE;
	if (family == 0) {
		if (s->srcch > 2)
			return NSAUDIO_ERR_DECODE;
		streams = 1;
		coupled = s->srcch - 1;
		mapping[0] = 0;
		mapping[1] = 1;
	} else if (family == 1) {
		if (s->srcch > NSA_MAXCH || op.bytes < 21 + s->srcch)
			return NSAUDIO_ERR_DECODE;
		streams = h[19];
		coupled = h[20];
		for (i = 0; i < s->srcch; i++)
			mapping[i] = h[21 + i];
	} else {
		return NSAUDIO_ERR_DECODE; /* ambisonics, unknown mappings */
	}
	o->dec = opus_multistream_decoder_create(48000, s->srcch, streams,
			coupled, mapping, &err);
	if (o->dec == NULL || err != OPUS_OK)
		return NSAUDIO_ERR_DECODE;
	if (gain != 0)
		opus_multistream_decoder_ctl(o->dec, OPUS_SET_GAIN(gain));
	o->headers = 1;
	o->pcm = malloc(sizeof(short) * NSA_OPUS_MAXFRAMES * s->srcch);
	if (o->pcm == NULL)
		return NSAUDIO_ERR_NOMEM;

	/* the length: the last granule position of this stream */
	{
		ogg_sync_state oy;
		o->end = -1;
		if (!nsa_opus_feed(s, &oy))
			return NSAUDIO_ERR_NOMEM;
		while (ogg_sync_pageout(&oy, &og) == 1) {
			if (ogg_page_serialno(&og) == o->serial &&
			    ogg_page_granulepos(&og) >= 0)
				o->end = ogg_page_granulepos(&og);
		}
		ogg_sync_clear(&oy);
	}
	s->rate = 48000;
	s->order = NSA_ORDER_VORBIS;
	s->frames = o->end > o->preskip &&
		o->end - o->preskip <= (ogg_int64_t)NSA_MAXLEN ?
		(unsigned long)(o->end - o->preskip) : 0;
	return NSAUDIO_OK;
}

/* back to the start of the audio (after the headers) */
static int nsa_opus_rewind(struct nsa *s)
{
	struct nsa_opus *o = s->opus;

	ogg_stream_clear(&o->os);
	ogg_sync_clear(&o->oy);
	if (!nsa_opus_feed(s, &o->oy))
		return NSAUDIO_ERR_NOMEM;
	ogg_stream_init(&o->os, o->serial);
	opus_multistream_decoder_ctl(o->dec, OPUS_RESET_STATE);
	o->done = 0;
	o->have = 0;
	o->at = 0;
	o->eos = 0;
	o->headers = 0;
	return NSAUDIO_OK;
}

/* the next audio packet of the stream; 0 at the end */
static int nsa_opus_packet(struct nsa_opus *o, ogg_packet *op)
{
	ogg_page og;

	for (;;) {
		int r = ogg_stream_packetout(&o->os, op);
		if (r == 1) {
			if (o->headers < 2) {
				o->headers++; /* OpusHead, OpusTags */
				continue;
			}
			return 1;
		}
		if (r < 0)
			continue; /* a gap: carry on */
		if (o->eos)
			return 0;
		do {
			if (ogg_sync_pageout(&o->oy, &og) != 1)
				return 0;
		} while (ogg_page_serialno(&og) != o->serial);
		ogg_stream_pagein(&o->os, &og);
		if (ogg_page_eos(&og))
			o->eos = 1;
	}
}

/* source frames into buf (srcch channels) */
static long nsa_opus_read(struct nsa *s, short *buf, long n)
{
	struct nsa_opus *o = s->opus;
	long out = 0;

	while (out < n) {
		if (o->have == 0) {
			ogg_packet op;
			int got;
			ogg_int64_t keep_from, keep_to;

			if (!nsa_opus_packet(o, &op))
				break;
			got = opus_multistream_decode(o->dec, op.packet,
					(opus_int32)op.bytes, o->pcm,
					NSA_OPUS_MAXFRAMES, 0);
			if (got < 0)
				continue; /* a damaged packet: skip it */
			/* keep the part after the pre-skip and before the end */
			keep_from = o->preskip > o->done ? o->preskip - o->done : 0;
			keep_to = got;
			if (o->end >= 0 && o->done + got > o->end)
				keep_to = o->end - o->done;
			o->done += got;
			if (keep_to <= keep_from)
				continue;
			o->at = (int)keep_from;
			o->have = (int)(keep_to - keep_from);
		}
		{
			long take = o->have < n - out ? o->have : n - out;
			memcpy(buf + out * s->srcch, o->pcm + o->at * s->srcch,
					sizeof(short) * take * s->srcch);
			o->at += (int)take;
			o->have -= (int)take;
			out += take;
		}
	}
	return out;
}

static void nsa_opus_close(struct nsa_opus *o)
{
	if (o->dec != NULL)
		opus_multistream_decoder_destroy(o->dec);
	ogg_stream_clear(&o->os);
	ogg_sync_clear(&o->oy);
	free(o->pcm);
	free(o);
}

/* ---- MPEG audio (libmad) ------------------------------------------------ */

/*
 * The Xing/Info frame's LAME tag: encoder delay and padding.  ancp points
 * at the frame's ancillary data (just after the side information), where
 * "Xing" or "Info" begins.  Returns 1 if it is such a frame.
 */
static int nsa_mad_xing(const unsigned char *p, size_t n,
		unsigned long *delay, unsigned long *pad)
{
	unsigned long flags;
	size_t at;

	*delay = 0;
	*pad = 0;
	if (n < 8 || (memcmp(p, "Xing", 4) != 0 && memcmp(p, "Info", 4) != 0))
		return 0;
	flags = nsa_be32(p + 4);
	at = 8;
	if (flags & 1)
		at += 4;        /* frames */
	if (flags & 2)
		at += 4;        /* bytes */
	if (flags & 4)
		at += 100;      /* TOC */
	if (flags & 8)
		at += 4;        /* quality */
	if (n >= at + 24 && (memcmp(p + at, "LAME", 4) == 0 ||
	    memcmp(p + at, "Lavc", 4) == 0 || memcmp(p + at, "Lavf", 4) == 0)) {
		const unsigned char *t = p + at + 21;
		*delay = ((unsigned long)t[0] << 4) | (t[1] >> 4);
		*pad = ((unsigned long)(t[1] & 15) << 8) | t[2];
	}
	return 1;
}

/* mad_fixed_t to 16 bits, rounded and clipped (as madplay does) */
static short nsa_mad_scale(mad_fixed_t x)
{
	x += (1L << (MAD_F_FRACBITS - 16));
	if (x >= MAD_F_ONE)
		x = MAD_F_ONE - 1;
	else if (x < -MAD_F_ONE)
		x = -MAD_F_ONE;
	return (short)(x >> (MAD_F_FRACBITS + 1 - 16));
}

static int nsa_mad_open(struct nsa *s)
{
	struct nsa_mad *m;
	struct mad_header header;
	size_t start;
	size_t cap = 0;
	unsigned long delay = 0, pad = 0;
	int xing = 0;

	m = calloc(1, sizeof *m);
	if (m == NULL)
		return NSAUDIO_ERR_NOMEM;
	s->mad = m;
	start = nsa_id3_len(s->data, s->len);

	/* index the frames: their headers alone, which is quick */
	mad_stream_init(&m->stream);
	mad_header_init(&header);
	mad_stream_buffer(&m->stream, s->data + start,
			s->len + MAD_BUFFER_GUARD - start);
	for (;;) {
		if (mad_header_decode(&header, &m->stream) == -1) {
			if (m->stream.error == MAD_ERROR_BUFLEN)
				break;
			if (MAD_RECOVERABLE(m->stream.error))
				continue;
			break;
		}
		if (m->nframes == 0 && s->rate == 0) {
			s->rate = header.samplerate;
			s->srcch = MAD_NCHANNELS(&header);
			m->spf = 32 * MAD_NSBSAMPLES(&header);
		}
		if (m->nframes == cap) {
			unsigned long *ni;
			cap = cap ? cap * 2 : 1024;
			ni = realloc(m->index, cap * sizeof *ni);
			if (ni == NULL) {
				mad_header_finish(&header);
				return NSAUDIO_ERR_NOMEM;
			}
			m->index = ni;
		}
		m->index[m->nframes++] =
			(unsigned long)(m->stream.this_frame - s->data);
	}
	mad_header_finish(&header);
	mad_stream_finish(&m->stream);
	if (m->nframes == 0 || s->rate == 0 || m->spf == 0)
		return NSAUDIO_ERR_DECODE;

	/* a Xing/Info first frame carries no audio, maybe a LAME tag */
	mad_stream_init(&m->stream);
	mad_frame_init(&m->frame);
	mad_stream_buffer(&m->stream, s->data + m->index[0],
			s->len + MAD_BUFFER_GUARD - m->index[0]);
	if (mad_frame_decode(&m->frame, &m->stream) == 0 &&
	    m->stream.anc_ptr.left == CHAR_BIT && m->stream.anc_bitlen >= 64)
		xing = nsa_mad_xing(m->stream.anc_ptr.byte,
				m->stream.anc_bitlen / CHAR_BIT, &delay, &pad);
	mad_frame_finish(&m->frame);
	mad_stream_finish(&m->stream);
	if (xing) {
		memmove(m->index, m->index + 1,
				(m->nframes - 1) * sizeof *m->index);
		m->nframes--;
		if (m->nframes == 0)
			return NSAUDIO_ERR_DECODE;
	}

	/* gapless: the encoder's delay plus the decoder's 529 samples at the
	 * start, the padding less those 529 at the end */
	m->skip = 0;
	m->total = m->nframes * (unsigned long)m->spf;
	if (delay != 0 || pad != 0) {
		unsigned long tail = pad > 529 ? pad - 529 : 0;
		m->skip = delay + 529;
		if (m->skip + tail < m->total)
			m->total -= m->skip + tail;
		else
			m->skip = 0;
	}
	s->frames = m->total;
	s->order = NSA_ORDER_WAV;
	m->first = m->index[0];
	return NSAUDIO_OK;
}

/* starts decoding at audio frame k, the preroll frames before it decoded
 * and dropped; then drops skip samples of frame k */
static void nsa_mad_restart(struct nsa *s, unsigned long k, unsigned int skip)
{
	struct nsa_mad *m = s->mad;
	unsigned long from = k > NSA_MAD_PREROLL ? k - NSA_MAD_PREROLL : 0;

	if (m->started) {
		mad_synth_finish(&m->synth);
		mad_frame_finish(&m->frame);
		mad_stream_finish(&m->stream);
	}
	mad_stream_init(&m->stream);
	mad_frame_init(&m->frame);
	mad_synth_init(&m->synth);
	m->started = 1;
	mad_stream_buffer(&m->stream, s->data + m->index[from],
			s->len + MAD_BUFFER_GUARD - m->index[from]);
	m->next = from;
	m->have = 0;
	m->at = 0;
	/* decode the preroll; its output is dropped */
	while (m->next < k) {
		if (mad_frame_decode(&m->frame, &m->stream) == -1) {
			if (m->stream.error == MAD_ERROR_BUFLEN)
				break;
			if (!MAD_RECOVERABLE(m->stream.error))
				break;
			if (m->stream.error != MAD_ERROR_BADDATAPTR)
				continue;
			mad_frame_mute(&m->frame);
		}
		mad_synth_frame(&m->synth, &m->frame);
		m->next++;
	}
	m->at = skip;
	m->have = 0;
	m->stream.error = MAD_ERROR_NONE;
	(void)skip;
}

/* source frames into buf (srcch channels), before the start/end trims */
static long nsa_mad_read(struct nsa *s, short *buf, long n, unsigned int *drop)
{
	struct nsa_mad *m = s->mad;
	long out = 0;

	while (out < n) {
		if (m->have == 0) {
			if (m->next >= m->nframes)
				break;
			if (mad_frame_decode(&m->frame, &m->stream) == -1) {
				if (m->stream.error == MAD_ERROR_BUFLEN)
					break;
				if (!MAD_RECOVERABLE(m->stream.error))
					return out > 0 ? out : -1;
				if (m->stream.error != MAD_ERROR_BADDATAPTR)
					continue;
				/* the frame is there, its data is not: silence,
				 * so the timing holds */
				mad_frame_mute(&m->frame);
			}
			mad_synth_frame(&m->synth, &m->frame);
			m->next++;
			m->have = m->synth.pcm.length;
			if (*drop > 0) {
				unsigned int d = *drop < m->have ? *drop : m->have;
				m->at = d;
				m->have -= d;
				*drop -= d;
			} else {
				m->at = 0;
			}
			continue;
		}
		{
			unsigned int i;
			unsigned int take = m->have;
			int two = m->synth.pcm.channels > 1;
			if ((long)take > n - out)
				take = (unsigned int)(n - out);
			for (i = 0; i < take; i++) {
				short *o = buf + (out + i) * s->srcch;
				o[0] = nsa_mad_scale(m->synth.pcm.samples[0][m->at + i]);
				if (s->srcch > 1)
					o[1] = nsa_mad_scale(m->synth.pcm.samples[two ? 1 : 0][m->at + i]);
			}
			m->at += take;
			m->have -= take;
			out += take;
		}
	}
	return out;
}

static void nsa_mad_close(struct nsa_mad *m)
{
	if (m->started) {
		mad_synth_finish(&m->synth);
		mad_frame_finish(&m->frame);
		mad_stream_finish(&m->stream);
	}
	free(m->index);
	free(m);
}

/* ---- the interface ------------------------------------------------------ */

/* output position, and the drop still owed at the MPEG start */
struct nsa_pos {
	unsigned long out;
	unsigned int mad_drop;
};

/* kept beside each stream, after it in the same allocation */
struct nsa_handle {
	struct nsa s;
	struct nsa_pos pos;
};

void *nsaudio_open(const unsigned char *data, size_t len, int allowed,
		int *err)
{
	struct nsa_handle *h;
	struct nsa *s;
	int res;
	int fmt;

	if (err == NULL)
		return NULL;
	if (data == NULL || len == 0) {
		*err = NSAUDIO_ERR_ARGS;
		return NULL;
	}
	fmt = nsaudio_sniff(data, len);
	if (fmt == 0 || (allowed & (1 << fmt)) == 0) {
		*err = NSAUDIO_ERR_FORMAT;
		return NULL;
	}
	h = calloc(1, sizeof *h);
	if (h == NULL) {
		*err = NSAUDIO_ERR_NOMEM;
		return NULL;
	}
	s = &h->s;
	s->format = fmt;
	/* our own copy, with libmad's guard bytes after it: zeros it must be
	 * given as part of the buffer, or it cannot decode the last frame */
	s->data = malloc(len + MAD_BUFFER_GUARD);
	if (s->data == NULL) {
		free(h);
		*err = NSAUDIO_ERR_NOMEM;
		return NULL;
	}
	memcpy(s->data, data, len);
	memset(s->data + len, 0, MAD_BUFFER_GUARD);
	s->len = len;

	switch (fmt) {
	case NSAUDIO_WAV:
		res = nsa_wav_open(s);
		if (res != NSAUDIO_OK)
			s->format = 0; /* nothing to uninit */
		break;
	case NSAUDIO_FLAC:
		res = nsa_flac_open(s);
		break;
	case NSAUDIO_MPEG:
		res = nsa_mad_open(s);
		break;
	case NSAUDIO_VORBIS:
		res = nsa_vorbis_open(s);
		break;
	case NSAUDIO_OPUS:
		res = nsa_opus_open(s);
		break;
	default:
		/* the decoders work on our copy, which outlives them */
		res = nsa_aac_open(s->data, s->len, &s->aac, &s->rate,
				&s->srcch, &s->frames);
		break;
	}
	if (res == NSAUDIO_OK && (s->srcch <= 0 || s->srcch > NSA_MAXCH))
		res = NSAUDIO_ERR_DECODE;
	if (res == NSAUDIO_OK && s->srcch > 2) {
		s->mix = malloc(sizeof(short) * NSA_CHUNK * s->srcch);
		if (s->mix == NULL)
			res = NSAUDIO_ERR_NOMEM;
		else
			nsa_mix_setup(s);
	}
	if (res == NSAUDIO_OK && fmt == NSAUDIO_MPEG) {
		nsa_mad_restart(s, 0, 0);
		h->pos.mad_drop = (unsigned int)s->mad->skip;
	}
	if (res != NSAUDIO_OK) {
		nsaudio_close(h);
		*err = res;
		return NULL;
	}
	s->outch = s->srcch > 2 ? 2 : s->srcch;
	*err = NSAUDIO_OK;
	return h;
}

int nsaudio_get_info(void *stream, nsaudio_info *info)
{
	struct nsa_handle *h = stream;

	if (h == NULL || info == NULL)
		return NSAUDIO_ERR_ARGS;
	info->format = h->s.format;
	info->rate = h->s.rate;
	info->channels = h->s.outch;
	info->source_channels = h->s.srcch;
	info->frames = h->s.frames;
	return NSAUDIO_OK;
}

/* up to n source frames into buf */
static long nsa_read_source(struct nsa_handle *h, short *buf, long n)
{
	struct nsa *s = &h->s;

	switch (s->format) {
	case NSAUDIO_WAV:
		return (long)drwav_read_pcm_frames_s16(&s->wav,
				(drwav_uint64)n, buf);
	case NSAUDIO_FLAC:
		return (long)drflac_read_pcm_frames_s16(s->flac,
				(drflac_uint64)n, buf);
	case NSAUDIO_MPEG:
		return nsa_mad_read(s, buf, n, &h->pos.mad_drop);
	case NSAUDIO_VORBIS:
		return nsa_vorbis_read(s, buf, n);
	case NSAUDIO_OPUS:
		return nsa_opus_read(s, buf, n);
	case NSAUDIO_AAC:
		return nsa_aac_read(s->aac, buf, n);
	}
	return -1;
}

long nsaudio_read(void *stream, short *out, long max_frames)
{
	struct nsa_handle *h = stream;
	struct nsa *s;
	long done = 0;

	if (h == NULL || out == NULL || max_frames < 0)
		return -1;
	s = &h->s;
	/* the MPEG end trim; the other formats know their own end */
	if (s->format == NSAUDIO_MPEG && s->frames != 0) {
		if (h->pos.out >= s->frames)
			return 0;
		if ((unsigned long)max_frames > s->frames - h->pos.out)
			max_frames = (long)(s->frames - h->pos.out);
	}
	if (s->srcch <= 2) {
		done = nsa_read_source(h, out, max_frames);
	} else {
		while (done < max_frames) {
			long want = max_frames - done;
			long got;
			if (want > NSA_CHUNK)
				want = NSA_CHUNK;
			got = nsa_read_source(h, s->mix, want);
			if (got < 0) {
				if (done == 0)
					done = -1;
				break;
			}
			if (got == 0)
				break;
			nsa_mix(s, s->mix, out + done * 2, got);
			done += got;
		}
	}
	if (done > 0)
		h->pos.out += (unsigned long)done;
	return done;
}

int nsaudio_seek(void *stream, unsigned long frame)
{
	struct nsa_handle *h = stream;
	struct nsa *s;

	if (h == NULL)
		return NSAUDIO_ERR_ARGS;
	s = &h->s;
	if (s->frames != 0 && frame > s->frames)
		frame = s->frames;
	switch (s->format) {
	case NSAUDIO_WAV:
		if (!drwav_seek_to_pcm_frame(&s->wav, (drwav_uint64)frame))
			return NSAUDIO_ERR_DECODE;
		break;
	case NSAUDIO_FLAC:
		if (!drflac_seek_to_pcm_frame(s->flac, (drflac_uint64)frame))
			return NSAUDIO_ERR_DECODE;
		break;
	case NSAUDIO_VORBIS:
		if (ov_pcm_seek(&s->vf, (ogg_int64_t)frame) != 0)
			return NSAUDIO_ERR_DECODE;
		break;
	case NSAUDIO_MPEG: {
		struct nsa_mad *m = s->mad;
		unsigned long src = frame + m->skip;
		unsigned long k = src / m->spf;
		if (k >= m->nframes)
			k = m->nframes;
		nsa_mad_restart(s, k, 0);
		h->pos.mad_drop = (unsigned int)(src - k * m->spf);
		break;
	}
	case NSAUDIO_OPUS: {
		/* decode from the start and drop up to the target (no index
		 * of granule positions yet) */
		short drop[512 * NSA_MAXCH];
		unsigned long left = frame;
		int res = nsa_opus_rewind(s);
		if (res != NSAUDIO_OK)
			return res;
		while (left > 0) {
			long want = left > 512 ? 512 : (long)left;
			long got = nsa_opus_read(s, drop, want);
			if (got <= 0)
				break;
			left -= (unsigned long)got;
		}
		break;
	}
	case NSAUDIO_AAC:
		if (nsa_aac_seek(s->aac, frame) != NSAUDIO_OK)
			return NSAUDIO_ERR_DECODE;
		break;
	default:
		return NSAUDIO_ERR_ARGS;
	}
	h->pos.out = frame;
	return NSAUDIO_OK;
}

void nsaudio_close(void *stream)
{
	struct nsa_handle *h = stream;
	struct nsa *s;

	if (h == NULL)
		return;
	s = &h->s;
	switch (s->format) {
	case NSAUDIO_WAV:
		drwav_uninit(&s->wav);
		break;
	case NSAUDIO_FLAC:
		if (s->flac != NULL)
			drflac_close(s->flac);
		break;
	case NSAUDIO_VORBIS:
		if (s->vf_open)
			ov_clear(&s->vf);
		break;
	}
	if (s->mad != NULL)
		nsa_mad_close(s->mad);
	if (s->opus != NULL)
		nsa_opus_close(s->opus);
	if (s->aac != NULL)
		nsa_aac_close(s->aac);
	free(s->mix);
	free(s->data);
	free(h);
}
