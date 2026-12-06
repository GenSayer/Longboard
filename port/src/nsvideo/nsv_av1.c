/*
 * nsv_av1.c - lbvideo.dll's AV1 decoding through dav1d, shared by the
 * WebM and MP4 backends (NetSurf legacy-Windows port)
 *
 * dav1d is by VideoLAN and the dav1d authors (BSD-2, dav1d-1.5.4, the
 * copy lbavif.dll uses; see CREDITS.md).  One thread, one frame of
 * delay, so a picture comes out for each temporal unit sent in.
 */

#include <stdlib.h>
#include <string.h>

#include "nsv_int.h"

#ifdef NSVIDEO_HAVE_AV1

#include "dav1d/dav1d.h"

struct nsv_av1 {
	Dav1dContext *c;
	Dav1dPicture pic;       /* the picture v->pic shows */
	int have;
	Dav1dData data;         /* sent in part */
	unsigned char *gray;    /* chroma for a monochrome picture */
	int eof;
};

struct nsv_av1 *nsv_av1_new(void)
{
	struct nsv_av1 *a = calloc(1, sizeof *a);
	Dav1dSettings s;

	if (a == NULL)
		return NULL;
	dav1d_default_settings(&s);
	s.n_threads = 1;
	s.max_frame_delay = 1;
	s.all_layers = 0;
	s.frame_size_limit = 8192 * 8192;
	if (dav1d_open(&a->c, &s) < 0) {
		free(a);
		return NULL;
	}
	return a;
}

void nsv_av1_free(struct nsv_av1 *a)
{
	if (a == NULL)
		return;
	dav1d_data_unref(&a->data);
	if (a->have)
		dav1d_picture_unref(&a->pic);
	dav1d_close(&a->c);
	free(a->gray);
	free(a);
}

void nsv_av1_flush(struct nsv_av1 *a)
{
	dav1d_data_unref(&a->data);
	dav1d_flush(a->c);
	a->eof = 0;
}

static void nsv_av1_bfree(const uint8_t *buf, void *cookie)
{
	(void)cookie;
	free((void *)buf);
}

/* chroma planes for a monochrome picture: a row of mid-grey samples */
static int nsv_av1_gray(struct nsv *v, struct nsv_av1 *a, int depth)
{
	size_t n = (size_t)v->info.width * 2 + 32, i;

	if (a->gray == NULL) {
		a->gray = malloc(n * 2);
		if (a->gray == NULL)
			return 0;
	}
	if (depth > 8) {
		unsigned short *g = (unsigned short *)a->gray;
		for (i = 0; i < n; i++)
			g[i] = (unsigned short)(128 << (depth - 8));
	} else {
		memset(a->gray, 128, n * 2);
	}
	v->pic.plane[1] = a->gray;
	v->pic.plane[2] = a->gray;
	v->pic.stride[1] = 0;
	v->pic.stride[2] = 0;
	return 1;
}

static int nsv_av1_pic(struct nsv *v, struct nsv_av1 *a, Dav1dPicture *p)
{
	int lay = p->p.layout;
	const Dav1dSequenceHeader *sh = p->seq_hdr;

	if (a->have)
		dav1d_picture_unref(&a->pic);
	a->pic = *p;
	a->have = 1;
	v->pic.plane[0] = p->data[0];
	v->pic.plane[1] = p->data[1];
	v->pic.plane[2] = p->data[2];
	v->pic.stride[0] = (long)p->stride[0];
	v->pic.stride[1] = (long)p->stride[1];
	v->pic.stride[2] = (long)p->stride[1];
	v->pic.w = p->p.w;
	v->pic.h = p->p.h;
	v->pic.xs = lay == DAV1D_PIXEL_LAYOUT_I444 ? 0 : 1;
	v->pic.ys = lay == DAV1D_PIXEL_LAYOUT_I420 ? 1 : 0;
	v->pic.depth = p->p.bpc;
	v->pic.full_range = sh != NULL && sh->color_range;
	v->pic.bt709 = sh != NULL && (sh->mtrx == DAV1D_MC_BT709 ||
		sh->mtrx == DAV1D_MC_BT2020_NCL);
	v->pic.gbr = sh != NULL && sh->mtrx == DAV1D_MC_IDENTITY;
	if (lay == DAV1D_PIXEL_LAYOUT_I400 && !nsv_av1_gray(v, a, p->p.bpc))
		return 0;
	return 1;
}

int nsv_av1_frame(struct nsv *v, struct nsv_av1 *a, nsv_av1_feed feed,
		double *pts)
{
	for (;;) {
		Dav1dPicture p;
		int r;
		if (a->data.sz == 0 && !a->eof) {
			unsigned char *buf = NULL;
			size_t len = 0;
			int64_t ts = 0;
			r = feed(v, &buf, &len, &ts);
			if (r < 0)
				return -1;
			if (r == 0) {
				a->eof = 1;
			} else {
				if (dav1d_data_wrap(&a->data, buf, len, nsv_av1_bfree,
						NULL) < 0) {
					free(buf);
					return -1;
				}
				a->data.m.timestamp = ts;
			}
		}
		if (a->data.sz > 0) {
			r = dav1d_send_data(a->c, &a->data);
			if (r < 0 && r != DAV1D_ERR(EAGAIN)) {
				dav1d_data_unref(&a->data);
				continue;       /* a damaged frame: go on */
			}
		}
		memset(&p, 0, sizeof p);
		r = dav1d_get_picture(a->c, &p);
		if (r == 0) {
			*pts = (double)p.m.timestamp / 1000000000.0;
			return nsv_av1_pic(v, a, &p) ? 1 : -1;
		}
		if (r != DAV1D_ERR(EAGAIN))
			return -1;
		if (a->eof && a->data.sz == 0)
			return 0;
	}
}

#endif /* NSVIDEO_HAVE_AV1 */
