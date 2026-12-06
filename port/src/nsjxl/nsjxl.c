/*
 * nsjxl.c - lbjxl.dll: jxldec behind port/include/nsjxl.h (NetSurf
 * legacy-Windows port)
 *
 * The decoding steps are the ones NetSurf's image/jpegxl.c used when it
 * called jxldec directly: display-referred sRGB output (as SumatraPDF,
 * jxldec's main user, does), the frame rendered with its orientation,
 * BGR order on request so a Windows DIB is written without a conversion.
 * Only the first frame of an animation is decoded.
 *
 * jxldec is Krzysztof Kowalczyk's (MIT, with jxl-oxide and libjxl parts;
 * jxldec/LICENSE.md); see CREDITS.md.
 */

#include <stddef.h>

#include "jxldec.h"
#include "nsjxl.h"

int nsjxl_version(void)
{
	return NSJXL_ABI_VERSION;
}

/* opens data in a new context; NSJXL_OK or an error */
static int nsjxl_open(const unsigned char *data, size_t len, int bgra,
		jxl_ctx **pctx, jxl_doc **pdoc)
{
	jxl_ctx *ctx;
	jxl_doc *doc;
	jxl_signature sig;

	sig = jxl_signature_check(data, len);
	if (sig != JXLDEC_SIG_CODESTREAM && sig != JXLDEC_SIG_CONTAINER)
		return NSJXL_ERR_SIGNATURE;

	ctx = jxl_ctx_new(NULL, NULL, NULL, NULL);
	if (ctx == NULL)
		return NSJXL_ERR_NOMEM;
	jxl_ctx_set_srgb_output(ctx, 1);
	if (bgra)
		jxl_ctx_set_bgr(ctx, 1);

	doc = jxl_doc_open(ctx, data, len);
	if (doc == NULL) {
		jxl_ctx_free(ctx);
		return NSJXL_ERR_DECODE;
	}
	*pctx = ctx;
	*pdoc = doc;
	return NSJXL_OK;
}

int nsjxl_info(const unsigned char *data, size_t len,
		unsigned long max_pixels, unsigned long max_side,
		unsigned long *width, unsigned long *height,
		int *has_alpha, int *premultiplied)
{
	jxl_ctx *ctx;
	jxl_doc *doc;
	jxl_image_info info;
	jxl_render_info rinfo;
	int res;

	if (data == NULL || width == NULL || height == NULL ||
	    has_alpha == NULL || premultiplied == NULL)
		return NSJXL_ERR_ARGS;

	res = nsjxl_open(data, len, 0, &ctx, &doc);
	if (res != NSJXL_OK)
		return res;

	/* the render's size: orientation applied, as the bitmap will be */
	if (jxl_doc_info(doc, &info) != 0 ||
	    jxl_frame_render_info(doc, 0, JXLDEC_FORMAT_RGBA32, &rinfo) != 0)
		res = NSJXL_ERR_DECODE;
	jxl_doc_close(doc);
	jxl_ctx_free(ctx);
	if (res != NSJXL_OK)
		return res;

	if (rinfo.width <= 0 || rinfo.height <= 0 ||
	    (unsigned long)rinfo.width > max_side ||
	    (unsigned long)rinfo.height > max_side ||
	    (unsigned long)rinfo.width * (unsigned long)rinfo.height >
	    max_pixels)
		return NSJXL_ERR_SIZE;

	*width = (unsigned long)rinfo.width;
	*height = (unsigned long)rinfo.height;
	*has_alpha = info.alpha_bits != 0;
	*premultiplied = info.alpha_bits != 0 && info.alpha_premultiplied;
	return NSJXL_OK;
}

int nsjxl_decode(const unsigned char *data, size_t len,
		unsigned char *out, size_t rowstride,
		unsigned long width, unsigned long height, int flags)
{
	jxl_ctx *ctx;
	jxl_doc *doc;
	jxl_render_info rinfo;
	int res;

	if (data == NULL || out == NULL || rowstride < width * 4)
		return NSJXL_ERR_ARGS;

	res = nsjxl_open(data, len, (flags & NSJXL_BGRA) != 0, &ctx, &doc);
	if (res != NSJXL_OK)
		return res;

	if (jxl_frame_render_info(doc, 0, JXLDEC_FORMAT_RGBA32, &rinfo) != 0 ||
	    (unsigned long)rinfo.width != width ||
	    (unsigned long)rinfo.height != height)
		res = NSJXL_ERR_DECODE;
	else if (jxl_frame_render_into(doc, 0, JXLDEC_FORMAT_RGBA32,
			out, (int)rowstride) != 0)
		res = NSJXL_ERR_DECODE;

	jxl_doc_close(doc);
	jxl_ctx_free(ctx);
	return res;
}
