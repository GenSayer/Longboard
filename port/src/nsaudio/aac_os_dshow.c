/*
 * aac_os_dshow.c - AAC through whatever DirectShow AAC decoder is
 * installed, for lbaudio.dll (NetSurf legacy-Windows port; built with
 * NSAUDIO_AAC_OS, see nsaac.h).
 *
 * Tried after Media Foundation (aac_os_win32.c), so it is what Windows 95
 * to Vista use: a decoder filter such as CoreAAC, ffdshow or LAV Audio, or
 * the "Microsoft DTV-DVD Audio Decoder" of Windows 7 and later.  The
 * filter work is in dshow_dec.c; this describes the stream to it and turns
 * what comes out into 16-bit PCM.
 */

#if defined(NSAUDIO_AAC_OS) && defined(_WIN32)

#include <stdlib.h>
#include <string.h>

#include "nsaac.h"
#include "dshow_dec.h"

static const dsd_guid G_TYPE_AUDIO = { 0x73647561UL, 0x0000, 0x0010,
	{ 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const dsd_guid G_FORMAT_WFX = { 0x05589f81UL, 0xc356, 0x11ce,
	{ 0xbf, 0x01, 0x00, 0xaa, 0x00, 0x55, 0x59, 0x5a } };
/* MEDIASUBTYPE_PCM and _IEEE_FLOAT; the AAC subtypes are the same GUID
 * with the format tag in front */
static const dsd_guid G_WAVE_BASE = { 0x00000000UL, 0x0000, 0x0010,
	{ 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };

#define TAG_PCM 0x0001
#define TAG_FLOAT 0x0003
#define TAG_RAW_AAC1 0x00ff     /* MEDIASUBTYPE_RAW_AAC1 */
#define TAG_HEAAC 0x1610        /* MEDIASUBTYPE_MPEG_HEAAC */
#define TAG_EXTENSIBLE 0xfffe

struct dsaac {
	struct dsd *d;
	unsigned long core_rate;
	unsigned long units;    /* pushed since the start or the last reset */
	int ended;
	unsigned char *raw;     /* output taken, before conversion */
	size_t raw_cap;
};

static unsigned int le16(const unsigned char *p)
{
	return p[0] | ((unsigned int)p[1] << 8);
}

static unsigned long le32(const unsigned char *p)
{
	return p[0] | ((unsigned long)p[1] << 8) | ((unsigned long)p[2] << 16) |
		((unsigned long)p[3] << 24);
}

static void put16(unsigned char *p, unsigned int v)
{
	p[0] = (unsigned char)(v & 0xff);
	p[1] = (unsigned char)((v >> 8) & 0xff);
}

static void put32(unsigned char *p, unsigned long v)
{
	put16(p, (unsigned int)(v & 0xffff));
	put16(p + 2, (unsigned int)((v >> 16) & 0xffff));
}

/* the subtype for a wave format tag */
static dsd_guid wave_sub(unsigned int tag)
{
	dsd_guid g = G_WAVE_BASE;
	g.d1 = tag;
	return g;
}

/*
 * A usable output: 0 if not, else 1 (I'll still use it) to 4 (16-bit
 * stereo or mono, as nsaudio wants it).
 */
struct pcm_fmt { int ch, bits, is_float; unsigned long rate; };

static int pcm_info(const struct dsd_mt *t, struct pcm_fmt *f)
{
	unsigned int tag;
	dsd_guid pcm = wave_sub(TAG_PCM), flt = wave_sub(TAG_FLOAT);

	if (memcmp(&t->major, &G_TYPE_AUDIO, sizeof t->major) != 0 ||
	    memcmp(&t->format, &G_FORMAT_WFX, sizeof t->format) != 0 ||
	    t->fmt == NULL || t->fmt_len < 16)
		return 0;
	tag = le16(t->fmt);
	f->ch = (int)le16(t->fmt + 2);
	f->rate = le32(t->fmt + 4);
	f->bits = (int)le16(t->fmt + 14);
	if (tag == TAG_EXTENSIBLE && t->fmt_len >= 40) {
		/* the SubFormat GUID's first field is the tag */
		tag = (unsigned int)le32(t->fmt + 24);
	}
	if (memcmp(&t->sub, &pcm, sizeof pcm) == 0 && tag == TAG_PCM)
		f->is_float = 0;
	else if (memcmp(&t->sub, &flt, sizeof flt) == 0 && tag == TAG_FLOAT)
		f->is_float = 1;
	else
		return 0;
	if (f->ch < 1 || f->ch > 8 || f->rate == 0)
		return 0;
	if (f->is_float ? f->bits != 32 :
	    (f->bits != 16 && f->bits != 24 && f->bits != 32))
		return 0;
	return 1;
}

static int pick_pcm(const struct dsd_mt *t, void *ctx)
{
	struct pcm_fmt f;
	(void)ctx;
	if (!pcm_info(t, &f))
		return 0;
	return (f.bits == 16 && !f.is_float ? 2 : 1) + (f.ch <= 2 ? 2 : 0);
}

static int ds_available(void)
{
	return dsd_available();
}

static void ds_close(void *p)
{
	struct dsaac *a = p;
	if (a == NULL)
		return;
	dsd_close(a->d);
	free(a->raw);
	free(a);
}

static void *ds_open(const unsigned char *asc, size_t asc_len,
		unsigned long rate, int channels)
{
	struct dsaac *a;
	unsigned char wfx[18 + 12 + 64];
	struct dsd_mt in;
	int heaac;

	if (asc_len == 0 || asc_len > 64 || !dsd_available())
		return NULL;
	a = calloc(1, sizeof *a);
	if (a == NULL)
		return NULL;
	a->core_rate = rate;
	/*
	 * Two ways of describing raw AAC: RAW_AAC1, a WAVEFORMATEX with the
	 * AudioSpecificConfig after it (what most decoder filters take), and
	 * MPEG_HEAAC, the HEAACWAVEINFO fields before it (Microsoft's)
	 */
	for (heaac = 0; heaac < 2 && a->d == NULL; heaac++) {
		size_t extra = (heaac ? 12 : 0) + asc_len;
		memset(wfx, 0, sizeof wfx);
		put16(wfx, heaac ? TAG_HEAAC : TAG_RAW_AAC1);
		put16(wfx + 2, (unsigned int)(channels > 0 ? channels : 2));
		put32(wfx + 4, rate);
		put16(wfx + 12, 1);             /* nBlockAlign */
		put16(wfx + 14, heaac ? 16 : 0);
		put16(wfx + 16, (unsigned int)extra);
		if (heaac)
			wfx[18 + 2] = 0xfe;     /* profile/level: unknown */
		memcpy(wfx + 18 + (heaac ? 12 : 0), asc, asc_len);
		in.major = G_TYPE_AUDIO;
		in.sub = wave_sub(heaac ? TAG_HEAAC : TAG_RAW_AAC1);
		in.format = G_FORMAT_WFX;
		in.fmt = wfx;
		in.fmt_len = (unsigned long)(18 + extra);
		a->d = dsd_open(&in, pick_pcm, NULL);
	}
	if (a->d == NULL) {
		free(a);
		return NULL;
	}
	return a;
}

static short to16(const unsigned char *p, const struct pcm_fmt *f)
{
	if (f->is_float) {
		union { unsigned long u; float v; } x;
		double v;
		x.u = le32(p);
		v = x.v * 32768.0;
		if (v >= 32767.0)
			return 32767;
		if (v <= -32768.0)
			return -32768;
		return (short)v;
	}
	if (f->bits == 16)
		return (short)le16(p);
	return (short)le16(p + f->bits / 8 - 2);        /* the top 16 bits */
}

static long ds_decode(void *p, const unsigned char *au, size_t len,
		short *out, long max_frames, unsigned long *rate, int *channels)
{
	struct dsaac *a = p;
	struct dsd_mt t;
	struct pcm_fmt f;
	size_t bpf, want, got, i, n;

	if (au == NULL) {
		if (!a->ended)
			dsd_end(a->d, 2000);
		a->ended = 1;
	} else {
		double start = a->core_rate != 0 ?
			(double)a->units * 1024.0 / (double)a->core_rate : -1.0;
		if (dsd_push(a->d, au, len, start, a->units == 0) < 0)
			return -1;
		a->units++;
	}
	if (!dsd_out_type(a->d, &t) || !pcm_info(&t, &f))
		return 0;       /* nothing usable has come out (yet) */
	*rate = f.rate;
	*channels = f.ch;
	bpf = (size_t)f.ch * (size_t)(f.bits / 8);
	want = bpf * (size_t)max_frames;
	if (want > a->raw_cap) {
		unsigned char *r = realloc(a->raw, want);
		if (r == NULL)
			return -1;
		a->raw = r;
		a->raw_cap = want;
	}
	got = dsd_take(a->d, a->raw, want);
	n = got / bpf;          /* the decoder gives whole frames */
	for (i = 0; i < n * (size_t)f.ch; i++)
		out[i] = to16(a->raw + i * (size_t)(f.bits / 8), &f);
	return (long)n;
}

static void ds_reset(void *p)
{
	struct dsaac *a = p;
	dsd_flush(a->d);
	a->units = 0;
	a->ended = 0;
}

const struct nsaac_backend nsaac_dshow_backend = {
	"DirectShow", ds_available, ds_open, ds_decode, ds_reset, ds_close
};

#else

typedef int aac_os_dshow_unused;

#endif
