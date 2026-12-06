/*
 * nsaac.c - AAC in lbaudio.dll: containers and access units (NetSurf
 * legacy-Windows port).  See nsaac.h for the backends; this file holds no
 * AAC decoding of its own, only:
 *
 * - ADTS (.aac): the frame headers, giving the access units and an
 *   AudioSpecificConfig built from the first header;
 * - MP4/M4A: a small box reader for the first AAC sound track (moov, trak,
 *   mdhd, hdlr, stsd/mp4a/esds, stsz, stsc, stco/co64, and elst for the
 *   encoder's priming), not fragmented files.  minimp4 in avlibs is meant
 *   for the video work; for audio this is smaller and plain C89.
 *
 * Every access unit is an index entry, so the length is exact and seeking
 * restarts one unit early (the decoder's overlap) and drops up to the
 * frame asked for.
 */

#include <stdlib.h>
#include <string.h>

#include "nsaudio.h"
#include "nsaac.h"

#define NSAAC_MAXCH 8
#define NSAAC_MAXOUT 4096       /* frames one access unit may give */

struct nsa_aac {
	const struct nsaac_backend *be;
	void *dec;
	const unsigned char *data;      /* nsaudio's copy of the file */
	size_t len;
	unsigned long n;                /* access units */
	unsigned long *off, *size;
	unsigned char asc[64];
	size_t asc_len;
	unsigned long core_rate;
	int core_ch;
	unsigned long rate;             /* output */
	int ch;
	unsigned long spf;              /* output frames per access unit */
	unsigned long skip;             /* priming dropped at the start */
	unsigned long frames;           /* output length */
	unsigned long next;             /* next access unit to decode */
	unsigned long drop;             /* frames still to throw away */
	unsigned long pos;              /* frames given out */
	int drained;                    /* the backend has had its end */
	short *pcm;
	long pcm_len, pcm_pos;
	/* MP4 only, while parsing */
	unsigned long timescale, mvts;
	unsigned long elst_dur, elst_media;
};

static const unsigned long nsaac_rates[13] = {
	96000, 88200, 64000, 48000, 44100, 32000, 24000, 22050, 16000, 12000,
	11025, 8000, 7350
};

static unsigned long be32(const unsigned char *p)
{
	return ((unsigned long)p[0] << 24) | ((unsigned long)p[1] << 16) |
		((unsigned long)p[2] << 8) | (unsigned long)p[3];
}

static unsigned int be16(const unsigned char *p)
{
	return ((unsigned int)p[0] << 8) | (unsigned int)p[1];
}

/* ---- ADTS -------------------------------------------------------------- */

static size_t id3_len(const unsigned char *d, size_t len)
{
	size_t n;

	if (len < 10 || memcmp(d, "ID3", 3) != 0 ||
	    ((d[6] | d[7] | d[8] | d[9]) & 0x80) != 0)
		return 0;
	n = ((size_t)d[6] << 21) | ((size_t)d[7] << 14) |
		((size_t)d[8] << 7) | (size_t)d[9];
	n += 10;
	if (d[5] & 0x10)
		n += 10;
	return n <= len ? n : len;
}

/* an ADTS header at p (left bytes); its header and frame length */
static int adts_header(const unsigned char *p, size_t left,
		unsigned int *hlen, unsigned int *flen)
{
	if (left < 7 || p[0] != 0xff || (p[1] & 0xf6) != 0xf0)
		return 0;
	if (((p[2] >> 2) & 15) > 12)
		return 0;
	*hlen = (p[1] & 1) ? 7 : 9;
	*flen = ((unsigned int)(p[3] & 3) << 11) | ((unsigned int)p[4] << 3) |
		((unsigned int)p[5] >> 5);
	return *flen > *hlen && *flen <= left;
}

static int adts_check(const unsigned char *d, size_t len)
{
	size_t at = id3_len(d, len);
	unsigned int h, f;

	if (!adts_header(d + at, len - at, &h, &f))
		return 0;
	if (at + f == len)
		return 1;
	return adts_header(d + at + f, len - at - f, &h, &f);
}

static int adts_index(struct nsa_aac *a)
{
	size_t at = id3_len(a->data, a->len), cap = 0;
	unsigned int h, f;
	const unsigned char *p = a->data + at;
	int obj;

	obj = ((p[2] >> 6) & 3) + 1;
	a->core_rate = nsaac_rates[(p[2] >> 2) & 15];
	a->core_ch = ((p[2] & 1) << 2) | (p[3] >> 6);
	/* AudioSpecificConfig: object type, frequency index, channels */
	a->asc[0] = (unsigned char)((obj << 3) | (((p[2] >> 2) & 15) >> 1));
	a->asc[1] = (unsigned char)(((((p[2] >> 2) & 15) & 1) << 7) |
		(a->core_ch << 3));
	a->asc_len = 2;
	while (adts_header(a->data + at, a->len - at, &h, &f)) {
		if (a->n == cap) {
			unsigned long *no, *ns;
			cap = cap ? cap * 2 : 1024;
			no = realloc(a->off, cap * sizeof *no);
			if (no == NULL)
				return NSAUDIO_ERR_NOMEM;
			a->off = no;
			ns = realloc(a->size, cap * sizeof *ns);
			if (ns == NULL)
				return NSAUDIO_ERR_NOMEM;
			a->size = ns;
		}
		a->off[a->n] = (unsigned long)(at + h);
		a->size[a->n] = f - h;
		a->n++;
		at += f;
	}
	return a->n > 0 ? NSAUDIO_OK : NSAUDIO_ERR_DECODE;
}

/* ---- MP4 --------------------------------------------------------------- */

/* the box at p (left bytes): its type, header and total size */
static int box(const unsigned char *p, size_t left, unsigned long *type,
		size_t *hdr, size_t *size)
{
	unsigned long s;

	if (left < 8)
		return 0;
	s = be32(p);
	*type = be32(p + 4);
	*hdr = 8;
	if (s == 1) {
		/* 64-bit size: only files under 4 GB are in memory anyway */
		if (left < 16 || be32(p + 8) != 0)
			return 0;
		s = be32(p + 12);
		*hdr = 16;
	} else if (s == 0) {
		s = (unsigned long)left;
	}
	if (s < *hdr || s > left)
		return 0;
	*size = s;
	return 1;
}

#define FOURCC(a, b, c, d) (((unsigned long)(a) << 24) | \
	((unsigned long)(b) << 16) | ((unsigned long)(c) << 8) | (unsigned long)(d))

/* the child of type t inside [p, p+len), or NULL */
static const unsigned char *child(const unsigned char *p, size_t len,
		unsigned long t, size_t *clen)
{
	unsigned long type;
	size_t hdr, size;

	while (box(p, len, &type, &hdr, &size)) {
		if (type == t) {
			*clen = size - hdr;
			return p + hdr;
		}
		p += size;
		len -= size;
	}
	return NULL;
}

/* MPEG-4 descriptor length (1 to 4 bytes of 7 bits) */
static int desc_len(const unsigned char **p, size_t *left, size_t *out)
{
	size_t n = 0;
	int i;

	for (i = 0; i < 4; i++) {
		if (*left == 0)
			return 0;
		n = (n << 7) | (**p & 0x7f);
		(*left)--;
		if (*(*p)++ < 0x80)
			break;
	}
	*out = n;
	return n <= *left;
}

/* the AudioSpecificConfig from an esds body */
static int esds_asc(struct nsa_aac *a, const unsigned char *p, size_t len)
{
	size_t n;
	unsigned int flags;

	if (len < 4)
		return 0;
	p += 4;                 /* version and flags */
	len -= 4;
	if (len < 1 || *p != 0x03)
		return 0;
	p++; len--;
	if (!desc_len(&p, &len, &n) || len < 3)
		return 0;
	flags = p[2];
	p += 3; len -= 3;
	if (flags & 0x80) { if (len < 2) return 0; p += 2; len -= 2; }
	if (flags & 0x40) {
		if (len < 1 || len < (size_t)p[0] + 1) return 0;
		len -= (size_t)p[0] + 1; p += p[0] + 1;
	}
	if (flags & 0x20) { if (len < 2) return 0; p += 2; len -= 2; }
	if (len < 1 || *p != 0x04)
		return 0;
	p++; len--;
	if (!desc_len(&p, &len, &n) || len < 13)
		return 0;
	/* MPEG-4 AAC, or the three MPEG-2 AAC profiles */
	if (p[0] != 0x40 && (p[0] < 0x66 || p[0] > 0x68))
		return 0;
	p += 13; len -= 13;
	if (len < 1 || *p != 0x05)
		return 0;
	p++; len--;
	if (!desc_len(&p, &len, &n) || n < 2 || n > sizeof a->asc)
		return 0;
	memcpy(a->asc, p, n);
	a->asc_len = n;
	return 1;
}

static int mp4_track(struct nsa_aac *a, const unsigned char *trak, size_t tlen)
{
	const unsigned char *mdia, *p, *stbl, *stsz, *stsc, *stco, *co64, *e;
	size_t mlen, l, blen, szl, scl, col, el;
	unsigned long count, i, chunks, k, s, entries, fixed;
	int big;

	mdia = child(trak, tlen, FOURCC('m','d','i','a'), &mlen);
	if (mdia == NULL)
		return 0;
	p = child(mdia, mlen, FOURCC('h','d','l','r'), &l);
	if (p == NULL || l < 12 || be32(p + 8) != FOURCC('s','o','u','n'))
		return 0;
	p = child(mdia, mlen, FOURCC('m','d','h','d'), &l);
	if (p == NULL || l < 24)
		return 0;
	a->timescale = p[0] == 1 ? (l >= 32 ? be32(p + 20) : 0) : be32(p + 12);
	p = child(mdia, mlen, FOURCC('m','i','n','f'), &l);
	if (p == NULL || (stbl = child(p, l, FOURCC('s','t','b','l'), &blen)) == NULL)
		return 0;
	p = child(stbl, blen, FOURCC('s','t','s','d'), &l);
	if (p == NULL || l < 8 || be32(p + 4) < 1)
		return 0;
	{
		/* the first sample entry: mp4a, then its esds */
		const unsigned char *ent = p + 8, *es;
		unsigned long type;
		size_t hdr, size, skip, el2;
		if (!box(ent, l - 8, &type, &hdr, &size) ||
		    type != FOURCC('m','p','4','a') || size < 36)
			return 0;
		/* SoundDescription version 0, 1 or 2 (QuickTime) */
		skip = 36;
		if (be16(ent + 16) == 1) skip += 16;
		else if (be16(ent + 16) == 2) skip += 36;
		if (size < skip)
			return 0;
		es = child(ent + skip, size - skip, FOURCC('e','s','d','s'), &el2);
		if (es == NULL) {
			/* QuickTime puts it inside a wave box */
			const unsigned char *w = child(ent + skip, size - skip,
					FOURCC('w','a','v','e'), &el2);
			if (w != NULL)
				es = child(w, el2, FOURCC('e','s','d','s'), &el2);
		}
		if (es == NULL || !esds_asc(a, es, el2))
			return 0;
	}
	stsz = child(stbl, blen, FOURCC('s','t','s','z'), &szl);
	stsc = child(stbl, blen, FOURCC('s','t','s','c'), &scl);
	stco = child(stbl, blen, FOURCC('s','t','c','o'), &col);
	co64 = child(stbl, blen, FOURCC('c','o','6','4'), &col);
	big = stco == NULL;
	if (big)
		stco = co64;
	if (stsz == NULL || stsc == NULL || stco == NULL || szl < 12 ||
	    scl < 8 || col < 8)
		return 0;
	fixed = be32(stsz + 4);
	count = be32(stsz + 8);
	if (count == 0 || (fixed == 0 && szl < 12 + count * 4))
		return 0;
	entries = be32(stsc + 4);
	chunks = be32(stco + 4);
	if (scl < 8 + entries * 12 || col < 8 + chunks * (big ? 8 : 4) ||
	    entries == 0)
		return 0;
	a->off = malloc(count * sizeof *a->off);
	a->size = malloc(count * sizeof *a->size);
	if (a->off == NULL || a->size == NULL)
		return -1;
	/* walk the chunks, each with the samples stsc gives it */
	s = 0;
	for (k = 0; k < chunks && s < count; k++) {
		unsigned long per = 0, at;
		for (i = 0; i < entries; i++) {
			if (be32(stsc + 8 + i * 12) <= k + 1)
				per = be32(stsc + 8 + i * 12 + 4);
			else
				break;
		}
		if (big) {
			if (be32(stco + 8 + k * 8) != 0)
				return 0;
			at = be32(stco + 8 + k * 8 + 4);
		} else {
			at = be32(stco + 8 + k * 4);
		}
		for (i = 0; i < per && s < count; i++, s++) {
			unsigned long sz = fixed ? fixed : be32(stsz + 12 + s * 4);
			if (at > a->len || sz > a->len - at)
				return 0;
			a->off[s] = at;
			a->size[s] = sz;
			at += sz;
		}
	}
	a->n = s;
	/* the edit list: media_time is the encoder's priming */
	e = child(trak, tlen, FOURCC('e','d','t','s'), &el);
	if (e != NULL && (e = child(e, el, FOURCC('e','l','s','t'), &el)) != NULL &&
	    el >= 8 && be32(e + 4) >= 1) {
		if (e[0] == 0 && el >= 20) {
			a->elst_dur = be32(e + 8);
			a->elst_media = be32(e + 12);
		} else if (e[0] == 1 && el >= 28 && be32(e + 8) == 0 &&
				be32(e + 16) == 0) {
			a->elst_dur = be32(e + 12);
			a->elst_media = be32(e + 20);
		}
		if (a->elst_media == 0xffffffffUL)
			a->elst_media = 0;
	}
	return a->n > 0 ? 1 : 0;
}

static int mp4_index(struct nsa_aac *a)
{
	const unsigned char *moov, *p;
	size_t mlen, l, hdr, size;
	unsigned long type;
	int r;

	moov = child(a->data, a->len, FOURCC('m','o','o','v'), &mlen);
	if (moov == NULL)
		return NSAUDIO_ERR_DECODE;
	p = child(moov, mlen, FOURCC('m','v','h','d'), &l);
	if (p != NULL && l >= 20)
		a->mvts = p[0] == 1 ? (l >= 28 ? be32(p + 20) : 0) : be32(p + 12);
	p = moov;
	l = mlen;
	while (box(p, l, &type, &hdr, &size)) {
		if (type == FOURCC('t','r','a','k')) {
			r = mp4_track(a, p + hdr, size - hdr);
			if (r < 0)
				return NSAUDIO_ERR_NOMEM;
			if (r > 0)
				break;
			free(a->off); a->off = NULL;
			free(a->size); a->size = NULL;
			a->n = 0;
			a->elst_dur = a->elst_media = 0;
		}
		p += size;
		l -= size;
	}
	if (a->n == 0)
		return NSAUDIO_ERR_FORMAT;
	/* core rate and channels from the AudioSpecificConfig */
	{
		unsigned int obj = a->asc[0] >> 3, sfi;
		const unsigned char *q = a->asc;
		unsigned long bits;
		int pos = 5;
		if (obj == 31) { obj = 32 + (((q[0] & 7) << 3) | (q[1] >> 5)); pos = 11; }
		bits = (unsigned long)(((unsigned long)q[0] << 24) | ((unsigned long)q[1] << 16) |
			((unsigned long)(a->asc_len > 2 ? q[2] : 0) << 8) |
			(unsigned long)(a->asc_len > 3 ? q[3] : 0));
		sfi = (unsigned int)((bits >> (28 - pos)) & 15);
		pos += 4;
		if (sfi == 15) {
			/* explicit 24-bit rate: rare; take it from the track */
			a->core_rate = a->timescale;
			pos += 24;
		} else {
			a->core_rate = sfi < 13 ? nsaac_rates[sfi] : 0;
		}
		if (pos <= 28)
			a->core_ch = (int)((bits >> (28 - pos)) & 15);
		(void)obj;
	}
	return NSAUDIO_OK;
}

/* ---- decoding ---------------------------------------------------------- */

int nsa_aac_sniff(const unsigned char *data, size_t len)
{
	if (data == NULL)
		return 0;
	if (len >= 12 && memcmp(data + 4, "ftyp", 4) == 0)
		return 2;
	if (adts_check(data, len))
		return 1;
	return 0;
}

static const struct nsaac_backend *const nsaac_backends[] = {
#if defined(NSAUDIO_AAC_OS)
	&nsaac_os_backend,
#endif
#if defined(NSAUDIO_AAC_OS) && defined(_WIN32)
	&nsaac_dshow_backend,
#endif
#if defined(NSAUDIO_AAC_OS) && !defined(_WIN32)
	&nsaac_gst_backend,
#endif
	NULL
};

/*
 * NSAUDIO_AAC_BACKEND, if set, names the only backend to use (for tests:
 * "DirectShow" tries that one where Media Foundation would win)
 */
static int aac_backend_ok(const struct nsaac_backend *be)
{
	const char *want = getenv("NSAUDIO_AAC_BACKEND");
	if (want != NULL && *want != 0 && strcmp(want, be->name) != 0)
		return 0;
	return be->available();
}

int nsa_aac_available(void)
{
	int i;
	for (i = 0; nsaac_backends[i] != NULL; i++)
		if (aac_backend_ok(nsaac_backends[i]))
			return 1;
	return 0;
}

/* decodes the next access unit into a->pcm */
static int aac_next(struct nsa_aac *a)
{
	unsigned long r = a->rate;
	int c = a->ch;
	long got;

	if (a->next >= a->n) {
		if (a->drained)
			return 0;
		got = a->be->decode(a->dec, NULL, 0, a->pcm, NSAAC_MAXOUT,
				&r, &c);
		if (got <= 0) {
			a->drained = 1;
			return got < 0 ? -1 : 0;
		}
	} else {
		got = a->be->decode(a->dec, a->data + a->off[a->next],
				(size_t)a->size[a->next], a->pcm, NSAAC_MAXOUT,
				&r, &c);
		a->next++;
	}
	if (got < 0)
		return -1;
	/* a change of format mid-stream is not followed: drop that unit */
	if (r != a->rate || c != a->ch)
		got = 0;
	a->pcm_len = got;
	a->pcm_pos = 0;
	return 1;
}

int nsa_aac_open(const unsigned char *data, size_t len, struct nsa_aac **out,
		unsigned long *rate, int *channels, unsigned long *frames)
{
	struct nsa_aac *a;
	int res, i, kind = nsa_aac_sniff(data, len);
	unsigned long k;

	*out = NULL;
	if (kind == 0)
		return NSAUDIO_ERR_FORMAT;
	a = calloc(1, sizeof *a);
	if (a == NULL)
		return NSAUDIO_ERR_NOMEM;
	a->data = data;
	a->len = len;
	res = kind == 1 ? adts_index(a) : mp4_index(a);
	if (res == NSAUDIO_OK && (a->core_rate == 0 || a->core_ch > NSAAC_MAXCH))
		res = NSAUDIO_ERR_DECODE;
	if (res == NSAUDIO_OK) {
		a->pcm = malloc(sizeof(short) * NSAAC_MAXOUT * NSAAC_MAXCH);
		if (a->pcm == NULL)
			res = NSAUDIO_ERR_NOMEM;
	}
	if (res == NSAUDIO_OK) {
		res = NSAUDIO_ERR_FORMAT;
		for (i = 0; nsaac_backends[i] != NULL; i++) {
			const struct nsaac_backend *be = nsaac_backends[i];
			if (!aac_backend_ok(be))
				continue;
			a->dec = be->open(a->asc, a->asc_len, a->core_rate,
					a->core_ch);
			if (a->dec == NULL)
				continue;
			a->be = be;
			res = NSAUDIO_OK;
			break;
		}
	}
	if (res == NSAUDIO_OK) {
		/* the first units give the real output format (SBR doubles
		 * the rate; downmixing changes the channels) */
		long got = 0;
		a->rate = 0;
		a->ch = 0;
		for (k = 0; k < a->n && k < 8 && got == 0; k++) {
			unsigned long r = 0;
			int c = 0;
			got = a->be->decode(a->dec, a->data + a->off[k],
					(size_t)a->size[k], a->pcm, NSAAC_MAXOUT,
					&r, &c);
			if (got < 0)
				break;
			a->rate = r;
			a->ch = c;
		}
		if (got <= 0 || a->rate == 0 || a->ch < 1 || a->ch > NSAAC_MAXCH)
			res = NSAUDIO_ERR_DECODE;
	}
	if (res != NSAUDIO_OK) {
		nsa_aac_close(a);
		return res;
	}
	a->be->reset(a->dec);
	a->spf = a->rate >= a->core_rate * 2 - a->core_rate / 8 ? 2048 : 1024;
	if (a->elst_media != 0 && a->timescale != 0)
		a->skip = (unsigned long)((double)a->elst_media * a->rate /
			a->timescale + 0.5);
	a->frames = a->n * a->spf;
	if (a->elst_dur != 0 && a->mvts != 0) {
		unsigned long e = (unsigned long)((double)a->elst_dur * a->rate /
			a->mvts + 0.5);
		if (e + a->skip < a->frames)
			a->frames = e + a->skip;
	}
	a->frames = a->frames > a->skip ? a->frames - a->skip : 0;
	a->drop = a->skip;
	*rate = a->rate;
	*channels = a->ch;
	*frames = a->frames;
	*out = a;
	return NSAUDIO_OK;
}

long nsa_aac_read(struct nsa_aac *a, short *buf, long n)
{
	long done = 0, take;

	if (a->frames != 0 && a->pos + (unsigned long)n > a->frames)
		n = (long)(a->frames - a->pos);
	while (done < n) {
		if (a->pcm_pos >= a->pcm_len) {
			int r = aac_next(a);
			if (r < 0)
				return done > 0 ? done : -1;
			if (r == 0)
				break;
			continue;
		}
		take = a->pcm_len - a->pcm_pos;
		if (a->drop > 0) {
			if ((unsigned long)take > a->drop)
				take = (long)a->drop;
			a->drop -= (unsigned long)take;
			a->pcm_pos += take;
			continue;
		}
		if (take > n - done)
			take = n - done;
		memcpy(buf + done * a->ch, a->pcm + a->pcm_pos * a->ch,
				sizeof(short) * take * a->ch);
		a->pcm_pos += take;
		done += take;
	}
	a->pos += (unsigned long)done;
	return done;
}

int nsa_aac_seek(struct nsa_aac *a, unsigned long frame)
{
	unsigned long src, k, start;

	if (a->frames != 0 && frame > a->frames)
		frame = a->frames;
	src = frame + a->skip;
	k = src / a->spf;
	start = k > 0 ? k - 1 : 0;
	if (start > a->n)
		start = a->n;
	a->be->reset(a->dec);
	a->drained = 0;
	a->next = start;
	a->pcm_len = a->pcm_pos = 0;
	a->drop = src - start * a->spf;
	a->pos = frame;
	return NSAUDIO_OK;
}

void nsa_aac_close(struct nsa_aac *a)
{
	if (a == NULL)
		return;
	if (a->dec != NULL)
		a->be->close(a->dec);
	free(a->off);
	free(a->size);
	free(a->pcm);
	free(a);
}
