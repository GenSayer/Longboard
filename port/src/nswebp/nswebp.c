/*
 * nswebp.c - lbwebp.dll: libwebp's decoder behind port/include/nswebp.h
 * (NetSurf legacy-Windows port)
 *
 * The same libwebp calls NetSurf's image/webp.c made when it called the
 * library directly: WebPGetFeatures for the headers, WebPDecode*Into to
 * write straight into the caller's bitmap.
 *
 * libwebp is Google's (BSD-3-Clause plus a patent grant, libwebp/COPYING
 * and libwebp/PATENTS); see CREDITS.md.
 */

#include <stddef.h>

#include <webp/decode.h>

#include "nswebp.h"

int nswebp_version(void)
{
	return NSWEBP_ABI_VERSION;
}

int nswebp_info(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height, int *has_alpha)
{
	WebPBitstreamFeatures features;

	if (data == NULL || width == NULL || height == NULL ||
	    has_alpha == NULL)
		return NSWEBP_ERR_ARGS;

	if (WebPGetFeatures(data, len, &features) != VP8_STATUS_OK ||
	    features.width <= 0 || features.height <= 0)
		return NSWEBP_ERR_DECODE;

	if ((unsigned long)features.width > max_side ||
	    (unsigned long)features.height > max_side ||
	    (unsigned long)features.width * (unsigned long)features.height >
	    max_pixels)
		return NSWEBP_ERR_SIZE;

	*width = (unsigned long)features.width;
	*height = (unsigned long)features.height;
	*has_alpha = features.has_alpha != 0;
	return NSWEBP_OK;
}

int nswebp_decode(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags)
{
	WebPBitstreamFeatures features;
	size_t size;
	uint8_t *decoded;

	if (data == NULL || out == NULL || rowstride < width * 4)
		return NSWEBP_ERR_ARGS;

	if (WebPGetFeatures(data, len, &features) != VP8_STATUS_OK ||
	    (unsigned long)features.width != width ||
	    (unsigned long)features.height != height)
		return NSWEBP_ERR_DECODE;

	size = rowstride * height;
	if (flags & NSWEBP_BGRA)
		decoded = WebPDecodeBGRAInto(data, len, out, size, (int)rowstride);
	else if (flags & NSWEBP_ARGB)
		decoded = WebPDecodeARGBInto(data, len, out, size, (int)rowstride);
	else
		decoded = WebPDecodeRGBAInto(data, len, out, size, (int)rowstride);

	return decoded != NULL ? NSWEBP_OK : NSWEBP_ERR_DECODE;
}
