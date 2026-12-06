/*
 * nsmpeg2.c - lbmpeg2.dll: MPEG-2 video through libmpeg2 (NetSurf
 * legacy-Windows port)
 *
 * libmpeg2 0.5.1 by Aaron Holtzman, Michel Lespinasse and others
 * (GPL-2.0-or-later, avlibs/libmpeg2-0.5.1; see CREDITS.md), built
 * as plain C (port/config/libmpeg2/config.h).  This file is the
 * interface of port/include/nsmpeg2.h around it.
 */

#include <stdlib.h>
#include <string.h>
#include <inttypes.h>

#include "mpeg2.h"
#include "nsmpeg2.h"

struct nsm2 {
	mpeg2dec_t *dec;
	unsigned char *buf;     /* the bytes libmpeg2 is reading */
	size_t cap;
	int have_seq;
};

int nsmpeg2_version(void)
{
	return NSMPEG2_ABI_VERSION;
}

void *nsmpeg2_new(void)
{
	struct nsm2 *d = calloc(1, sizeof *d);

	if (d == NULL)
		return NULL;
	mpeg2_accel(0);         /* plain C */
	d->dec = mpeg2_init();
	if (d->dec == NULL) {
		free(d);
		return NULL;
	}
	return d;
}

void nsmpeg2_free(void *dd)
{
	struct nsm2 *d = dd;

	if (d == NULL)
		return;
	mpeg2_close(d->dec);
	free(d->buf);
	free(d);
}

void nsmpeg2_reset(void *dd, int full)
{
	struct nsm2 *d = dd;

	if (d == NULL)
		return;
	mpeg2_reset(d->dec, full);
	if (full)
		d->have_seq = 0;
}

void nsmpeg2_tag(void *dd, unsigned long tag)
{
	struct nsm2 *d = dd;

	if (d != NULL)
		mpeg2_tag_picture(d->dec, (uint32_t)tag, 0);
}

int nsmpeg2_feed(void *dd, const unsigned char *buf, size_t len)
{
	struct nsm2 *d = dd;

	if (d == NULL || buf == NULL || len == 0)
		return d != NULL;
	/* libmpeg2 reads the buffer in place until it asks for the next,
	 * which is when this is called: one copy is enough */
	if (len > d->cap) {
		unsigned char *nb = realloc(d->buf, len);
		if (nb == NULL)
			return 0;
		d->buf = nb;
		d->cap = len;
	}
	memcpy(d->buf, buf, len);
	mpeg2_buffer(d->dec, d->buf, d->buf + len);
	return 1;
}

void nsmpeg2_flush(void *dd)
{
	/* a sequence end code makes libmpeg2 give its last picture */
	static const unsigned char end[4] = { 0, 0, 1, 0xb7 };

	nsmpeg2_feed(dd, end, sizeof end);
}

static void nsm2_seq(const mpeg2_sequence_t *s, nsmpeg2_pic *p)
{
	p->width = (int)s->width;
	p->height = (int)s->height;
	p->chroma_width = (int)s->chroma_width;
	p->chroma_height = (int)s->chroma_height;
	p->pic_width = (int)s->picture_width;
	p->pic_height = (int)s->picture_height;
	p->pixel_w = s->pixel_width;
	p->pixel_h = s->pixel_height;
	/* frame_period is in 27 MHz ticks */
	p->fps = s->frame_period > 0 ? 27000000.0 / s->frame_period : 25.0;
	p->matrix = (s->flags & SEQ_FLAG_COLOUR_DESCRIPTION) ?
		s->matrix_coefficients : 0;
	p->mpeg2 = (s->flags & SEQ_FLAG_MPEG2) != 0;
}

int nsmpeg2_run(void *dd, nsmpeg2_pic *p)
{
	struct nsm2 *d = dd;
	const mpeg2_info_t *info;

	if (d == NULL || p == NULL)
		return NSMPEG2_ERROR;
	info = mpeg2_info(d->dec);
	for (;;) {
		switch (mpeg2_parse(d->dec)) {
		case STATE_BUFFER:
			return NSMPEG2_MORE;
		case STATE_SEQUENCE:
		case STATE_SEQUENCE_MODIFIED:
			if (info->sequence == NULL)
				break;
			memset(p, 0, sizeof *p);
			nsm2_seq(info->sequence, p);
			d->have_seq = 1;
			return NSMPEG2_SEQUENCE;
		case STATE_SLICE:
		case STATE_END:
		case STATE_INVALID_END:
			if (info->display_fbuf == NULL || info->sequence == NULL)
				break;
			memset(p, 0, sizeof *p);
			nsm2_seq(info->sequence, p);
			p->plane[0] = info->display_fbuf->buf[0];
			p->plane[1] = info->display_fbuf->buf[1];
			p->plane[2] = info->display_fbuf->buf[2];
			p->stride[0] = (long)info->sequence->width;
			p->stride[1] = (long)info->sequence->chroma_width;
			p->stride[2] = (long)info->sequence->chroma_width;
			if (info->display_picture != NULL) {
				p->coding_type = (int)(info->display_picture->flags &
						PIC_MASK_CODING_TYPE);
				if (info->display_picture->flags & PIC_FLAG_TAGS) {
					p->has_tag = 1;
					p->tag = info->display_picture->tag;
				}
			}
			return NSMPEG2_PICTURE;
		default:
			break;
		}
	}
}
