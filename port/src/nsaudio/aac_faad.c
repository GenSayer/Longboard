/*
 * aac_faad.c - the AAC backend of aac_os_unix.c (a system libfaad)
 * over FAAD2's NeAACDec API (NetSurf legacy-Windows port; see aac_faad.h).
 */

#if defined(NSAUDIO_AAC_OS) && !defined(_WIN32)

#include <stdlib.h>
#include <string.h>

#include "aac_faad.h"

struct faad_dec {
	const struct faad_api *api;
	void *h;
	unsigned char asc[64];
	size_t asc_len;
	unsigned long core_rate;        /* from the AudioSpecificConfig */
	int chan_config;                /* likewise; 0 if not 1-7 */
	unsigned long rate;
	int ch;
	int first;                      /* nothing decoded since the start */
	int flushed;                    /* the end has been flushed */
};

/*
 * FAAD2 gives no output for the first frame it decodes (decoder.c: "if
 * (hDecoder->frame <= 1) hInfo->samples = 0"), where Media Foundation
 * gives that frame's half-window, and it has no way to drain the last
 * frame's overlap.  So that every backend gives the same frames at the
 * same places (nsaac.c counts output frames from the first unit, and the
 * MP4 edit list assumes the whole stream), faad_be_decode stands in a
 * frame of silence for the first, and at the end decodes one frame of
 * silence of its own to bring out the overlap.
 */

static int faad_bits(const unsigned char *b, size_t len, size_t *pos, int n)
{
	int v = 0;
	while (n-- > 0) {
		if (*pos >= len * 8)
			return -1;
		v = (v << 1) | ((b[*pos >> 3] >> (7 - (*pos & 7))) & 1);
		(*pos)++;
	}
	return v;
}

/* the core sample rate and the channel configuration (1-7, else 0) from
 * an AudioSpecificConfig */
static void faad_asc_info(const unsigned char *asc, size_t len,
		unsigned long *rate, int *chan_config)
{
	static const unsigned long rates[13] = {
		96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050,
		16000, 12000, 11025, 8000, 7350
	};
	size_t pos = 0;
	int obj = faad_bits(asc, len, &pos, 5), sfi, cc;
	long r;

	if (obj == 31)
		faad_bits(asc, len, &pos, 6);
	sfi = faad_bits(asc, len, &pos, 4);
	*rate = 0;
	if (sfi == 15) {
		r = (long)faad_bits(asc, len, &pos, 12) << 12;
		r |= faad_bits(asc, len, &pos, 12);
		*rate = r > 0 ? (unsigned long)r : 0;
	} else if (sfi >= 0 && sfi < 13) {
		*rate = rates[sfi];
	}
	cc = faad_bits(asc, len, &pos, 4);
	*chan_config = cc >= 1 && cc <= 7 ? cc : 0;
}

static void faad_put(unsigned char *b, size_t *pos, int v, int n)
{
	while (n-- > 0) {
		if ((v >> n) & 1)
			b[*pos >> 3] |= (unsigned char)(0x80 >> (*pos & 7));
		(*pos)++;
	}
}

/* an individual_channel_stream with no spectral data: global_gain,
 * ics_info (long window, max_sfb 0, no prediction), no pulse, TNS or gain
 * control */
static void faad_put_ics(unsigned char *b, size_t *pos)
{
	faad_put(b, pos, 100, 8);
	faad_put(b, pos, 0, 11);
	faad_put(b, pos, 0, 3);
}

/* a raw_data_block of silence for channel configuration cc (1-7) */
static size_t faad_silent_frame(int cc, unsigned char *b, size_t size)
{
	/* elements per configuration: S SCE, C CPE, L LFE */
	static const char *const layout[8] = {
		"", "S", "C", "SC", "SCS", "SCC", "SCCL", "SCCCL"
	};
	const char *e;
	size_t pos = 0;
	int sce = 0, cpe = 0;

	memset(b, 0, size);     /* 5 CPEs at most: well under 64 bytes */
	for (e = layout[cc]; *e != 0; e++) {
		if (*e == 'S') {
			faad_put(b, &pos, 0, 3);
			faad_put(b, &pos, sce++, 4);
			faad_put_ics(b, &pos);
		} else if (*e == 'C') {
			faad_put(b, &pos, 1, 3);
			faad_put(b, &pos, cpe++, 4);
			faad_put(b, &pos, 0, 1);        /* common_window */
			faad_put_ics(b, &pos);
			faad_put_ics(b, &pos);
		} else {
			faad_put(b, &pos, 3, 3);
			faad_put(b, &pos, 0, 4);
			faad_put_ics(b, &pos);
		}
	}
	faad_put(b, &pos, 7, 3);        /* ID_END */
	return (pos + 7) / 8;
}

/* a fresh FAAD2 decoder for d's stream */
static int faad_start(struct faad_dec *d)
{
	struct faad_config *c;
	unsigned long rate = 0;
	unsigned char ch = 0;

	d->h = d->api->open();
	if (d->h == NULL)
		return 0;
	c = d->api->get_config(d->h);
	if (c != NULL) {
		c->outputFormat = 1;
		c->downMatrix = 1;
		d->api->set_config(d->h, c);
	}
	if (d->api->init2(d->h, d->asc, (unsigned long)d->asc_len, &rate,
			&ch) < 0) {
		d->api->close(d->h);
		d->h = NULL;
		return 0;
	}
	d->first = 1;
	d->flushed = 0;
	return 1;
}

void *faad_be_open(const struct faad_api *api, int lc_only,
		const unsigned char *asc, size_t asc_len)
{
	struct faad_dec *d;
	unsigned int obj;

	if (asc_len < 2 || asc_len > sizeof d->asc)
		return NULL;
	obj = asc[0] >> 3;
	/* LC (2), or HE-AAC (5, 29) whose LC core is decoded alone */
	if (lc_only && obj != 2 && obj != 5 && obj != 29)
		return NULL;
	d = calloc(1, sizeof *d);
	if (d == NULL)
		return NULL;
	d->api = api;
	memcpy(d->asc, asc, asc_len);
	d->asc_len = asc_len;
	faad_asc_info(asc, asc_len, &d->core_rate, &d->chan_config);
	if (!faad_start(d)) {
		free(d);
		return NULL;
	}
	return d;
}

long faad_be_decode(void *p, const unsigned char *au, size_t len,
		short *out, long max_frames, unsigned long *rate, int *channels)
{
	struct faad_dec *d = p;
	struct faad_frame_info fi;
	unsigned char silent[64];
	short *pcm;
	long n;

	if (d->h == NULL)
		return -1;
	*rate = d->rate;
	*channels = d->ch;
	if (au == NULL) {
		/* end of stream: a silent frame brings out the last overlap */
		if (d->flushed || d->first || d->chan_config == 0)
			return 0;
		d->flushed = 1;
		len = faad_silent_frame(d->chan_config, silent, sizeof silent);
		au = silent;
	}
	memset(&fi, 0, sizeof fi);
	pcm = d->api->decode(d->h, &fi, (unsigned char *)au,
			(unsigned long)len);
	if (fi.error != 0)
		return 0;       /* a damaged unit: skip it and keep going */
	if (fi.channels == 0 || fi.channels > 8 || fi.samplerate == 0)
		return 0;
	d->rate = fi.samplerate;
	d->ch = fi.channels;
	*rate = d->rate;
	*channels = d->ch;
	if (d->first) {
		d->first = 0;
		if (fi.samples == 0) {
			/* the frame FAAD2 keeps back: silence in its place */
			n = d->core_rate != 0 && d->rate >= d->core_rate * 2 -
				d->core_rate / 8 ? 2048 : 1024;
			if (n > max_frames)
				n = max_frames;
			memset(out, 0, sizeof(short) * n * d->ch);
			return n;
		}
	}
	if (pcm == NULL || fi.samples == 0)
		return 0;
	n = (long)(fi.samples / fi.channels);
	if (n > max_frames)
		n = max_frames;
	memcpy(out, pcm, sizeof(short) * n * fi.channels);
	*rate = d->rate;
	*channels = d->ch;
	return n;
}

void faad_be_reset(void *p)
{
	struct faad_dec *d = p;

	/* a new decoder: FAAD2's own post-seek reset leaves the overlap */
	if (d->h != NULL)
		d->api->close(d->h);
	d->h = NULL;
	faad_start(d);
}

void faad_be_close(void *p)
{
	struct faad_dec *d = p;

	if (d == NULL)
		return;
	if (d->h != NULL)
		d->api->close(d->h);
	free(d);
}

#else

typedef int aac_faad_unused;

#endif
