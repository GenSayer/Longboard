/*
 * nsavif.c - AVIF decoding for NetSurf's legacy-Windows port, built as
 * lbavif.dll together with dav1d and libavif.  See port/include/nsavif.h.
 *
 * Written for the port; libavif (BSD-2-Clause, AOMedia) and dav1d
 * (BSD-2-Clause, VideoLAN) do the work.  Their notices are in
 * CREDITS.md.
 */

#include <stdlib.h>
#include <string.h>

#include "avif/avif.h"

#include "nsavif.h"

int nsavif_version(void)
{
	return NSAVIF_ABI_VERSION;
}

/* a decoder set up as the port wants it: one thread, dav1d, lenient
 * about the small spec violations real files have (as browsers are),
 * no Exif/XMP (the image's own irot/imir properties give orientation) */
static avifDecoder *nsavif_open(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side, int *err)
{
	avifDecoder *dec;
	avifResult res;

	dec = avifDecoderCreate();
	if (dec == NULL) {
		*err = NSAVIF_ERR_NOMEM;
		return NULL;
	}
	dec->maxThreads = 1;
	dec->codecChoice = AVIF_CODEC_CHOICE_DAV1D;
	dec->strictFlags = AVIF_STRICT_DISABLED;
	dec->ignoreExif = AVIF_TRUE;
	dec->ignoreXMP = AVIF_TRUE;
	if (max_pixels != 0 && max_pixels < dec->imageSizeLimit)
		dec->imageSizeLimit = (uint32_t)max_pixels;
	if (max_side != 0)
		dec->imageDimensionLimit = (uint32_t)max_side;

	res = avifDecoderSetIOMemory(dec, data, len);
	if (res == AVIF_RESULT_OK)
		res = avifDecoderParse(dec);
	if (res != AVIF_RESULT_OK) {
		*err = (res == AVIF_RESULT_OUT_OF_MEMORY) ? NSAVIF_ERR_NOMEM :
			NSAVIF_ERR_DECODE;
		avifDecoderDestroy(dec);
		return NULL;
	}
	*err = NSAVIF_OK;
	return dec;
}

/* irot angle (quarter turns anticlockwise, 0 to 3) and imir axis (-1 for
 * none, 0 top/bottom, 1 left/right) */
static void nsavif_orientation(const avifImage *img, int *angle, int *axis)
{
	*angle = 0;
	*axis = -1;
	if (img->transformFlags & AVIF_TRANSFORM_IROT)
		*angle = img->irot.angle & 3;
	if (img->transformFlags & AVIF_TRANSFORM_IMIR)
		*axis = img->imir.axis ? 1 : 0;
}

/* clap (clean aperture): the part of the decoded image shown, applied
 * before irot and imir.  A clap box libavif finds invalid is ignored. */
static void nsavif_crop(const avifImage *img, avifCropRect *r)
{
	avifDiagnostics diag;

	if (img->transformFlags & AVIF_TRANSFORM_CLAP) {
		avifDiagnosticsClearError(&diag);
		if (avifCropRectFromCleanApertureBox(r, &img->clap,
				img->width, img->height, &diag) &&
				r->width > 0 && r->height > 0 &&
				r->x + r->width <= img->width &&
				r->y + r->height <= img->height)
			return;
	}
	r->x = 0;
	r->y = 0;
	r->width = img->width;
	r->height = img->height;
}

int nsavif_info(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height, int *has_alpha)
{
	avifDecoder *dec;
	int err, angle, axis;
	unsigned long w, h;
	avifCropRect crop;

	if (data == NULL || width == NULL || height == NULL ||
			has_alpha == NULL)
		return NSAVIF_ERR_ARGS;
	dec = nsavif_open(data, len, max_pixels, max_side, &err);
	if (dec == NULL)
		return err;
	w = dec->image->width;
	h = dec->image->height;
	nsavif_crop(dec->image, &crop);
	nsavif_orientation(dec->image, &angle, &axis);
	*has_alpha = dec->alphaPresent ? 1 : 0;
	avifDecoderDestroy(dec);

	if (w == 0 || h == 0)
		return NSAVIF_ERR_DECODE;
	if ((max_side != 0 && (w > max_side || h > max_side)) ||
			(max_pixels != 0 && w > max_pixels / h))
		return NSAVIF_ERR_SIZE;
	w = crop.width;
	h = crop.height;
	if (angle & 1) {
		*width = h;
		*height = w;
	} else {
		*width = w;
		*height = h;
	}
	return NSAVIF_OK;
}

int nsavif_decode(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags)
{
	avifDecoder *dec;
	avifRGBImage rgb;
	avifResult res;
	int err, angle, axis;
	unsigned long w, h, x, y, dx, dy, dw, dh, fw;
	unsigned char *tmp = NULL;
	avifCropRect crop;

	if (data == NULL || out == NULL)
		return NSAVIF_ERR_ARGS;
	dec = nsavif_open(data, len, 0, 0, &err);
	if (dec == NULL)
		return err;
	res = avifDecoderNextImage(dec);
	if (res != AVIF_RESULT_OK) {
		avifDecoderDestroy(dec);
		return (res == AVIF_RESULT_OUT_OF_MEMORY) ? NSAVIF_ERR_NOMEM :
			NSAVIF_ERR_DECODE;
	}
	fw = dec->image->width;
	nsavif_crop(dec->image, &crop);
	w = crop.width;
	h = crop.height;
	nsavif_orientation(dec->image, &angle, &axis);
	dw = (angle & 1) ? h : w;
	dh = (angle & 1) ? w : h;
	if (dw != width || dh != height || rowstride < width * 4) {
		avifDecoderDestroy(dec);
		return NSAVIF_ERR_ARGS;
	}

	avifRGBImageSetDefaults(&rgb, dec->image);
	rgb.format = (flags & NSAVIF_BGRA) ? AVIF_RGB_FORMAT_BGRA :
		AVIF_RGB_FORMAT_RGBA;
	rgb.depth = 8;
	rgb.maxThreads = 1;
	if (angle == 0 && axis < 0 && w == fw &&
			h == dec->image->height) {
		/* straight into the caller's buffer */
		rgb.pixels = out;
		rgb.rowBytes = (uint32_t)rowstride;
	} else {
		tmp = malloc((size_t)fw * dec->image->height * 4);
		if (tmp == NULL) {
			avifDecoderDestroy(dec);
			return NSAVIF_ERR_NOMEM;
		}
		rgb.pixels = tmp;
		rgb.rowBytes = (uint32_t)(fw * 4);
	}
	res = avifImageYUVToRGB(dec->image, &rgb);
	avifDecoderDestroy(dec);
	if (res != AVIF_RESULT_OK) {
		free(tmp);
		return (res == AVIF_RESULT_OUT_OF_MEMORY) ? NSAVIF_ERR_NOMEM :
			NSAVIF_ERR_DECODE;
	}
	if (tmp == NULL)
		return NSAVIF_OK;

	/* crop, rotate (anticlockwise), then mirror, as ISO/IEC 23008-12
	 * orders the clap, irot and imir transforms */
	for (y = 0; y < h; y++) {
		const unsigned char *s = tmp +
			((size_t)(crop.y + y) * fw + crop.x) * 4;
		for (x = 0; x < w; x++, s += 4) {
			switch (angle) {
			case 1:
				dx = y;
				dy = w - 1 - x;
				break;
			case 2:
				dx = w - 1 - x;
				dy = h - 1 - y;
				break;
			case 3:
				dx = h - 1 - y;
				dy = x;
				break;
			default:
				dx = x;
				dy = y;
				break;
			}
			if (axis == 0)
				dy = dh - 1 - dy;
			else if (axis == 1)
				dx = dw - 1 - dx;
			memcpy(out + (size_t)dy * rowstride + (size_t)dx * 4, s, 4);
		}
	}
	free(tmp);
	return NSAVIF_OK;
}
