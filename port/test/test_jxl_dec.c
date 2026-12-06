/*
 * test_jxl_dec.c - decodes a JPEG XL file with the port's jxldec component,
 * the way content/handlers/image/jpegxl.c does, and writes the first frame
 * as binary PPM (or PAM with alpha), for comparing with a reference
 * decoder's output (port/tools/run_jxl_tests.py).  C89.
 *
 *   test_jxl_dec [-srgb] [-pam] [-info] [-frame N] in.jxl [out.ppm]
 *
 * -srgb  turn on jxl_ctx_set_srgb_output (NetSurf does; djxl does not)
 * -pam   write RGBA PAM instead of RGB PPM
 * -info  print the header fields and frame count, decode nothing
 * -frame N  render frame N (0-based) instead of the first
 *
 * Exit: 0 decoded, 1 usage or I/O error, 2 not JPEG XL, 3 header failed,
 * 4 render failed.  A crash exits with an exception code.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "jxldec.h"

static void on_error(void *user, jxl_severity sev, const char *msg)
{
	(void)user;
	if (sev >= JXLDEC_SEVERITY_WARNING)
		fprintf(stderr, "jxldec: %s\n", msg);
}

static unsigned char *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	unsigned char *buf;
	long n;

	if (f == NULL)
		return NULL;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	buf = malloc(n > 0 ? (size_t)n : 1);
	if (buf != NULL && fread(buf, 1, (size_t)n, f) != (size_t)n) {
		free(buf);
		buf = NULL;
	}
	fclose(f);
	*len = (size_t)n;
	return buf;
}

int main(int argc, char **argv)
{
	int srgb = 0, pam = 0, info_only = 0, frame = 0;
	const char *in = NULL, *out = NULL;
	unsigned char *data, *pix, *row;
	size_t len;
	jxl_ctx *ctx;
	jxl_doc *doc;
	jxl_image_info info;
	jxl_render_info ri;
	int i, x, y, stride;
	FILE *f;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-srgb") == 0)
			srgb = 1;
		else if (strcmp(argv[i], "-pam") == 0)
			pam = 1;
		else if (strcmp(argv[i], "-info") == 0)
			info_only = 1;
		else if (strcmp(argv[i], "-frame") == 0 && i + 1 < argc)
			frame = atoi(argv[++i]);
		else if (in == NULL)
			in = argv[i];
		else
			out = argv[i];
	}
	if (in == NULL || (out == NULL && !info_only)) {
		fprintf(stderr, "usage: test_jxl_dec [-srgb] [-pam] [-info] "
			"[-frame N] in.jxl [out.ppm]\n");
		return 1;
	}

	data = read_file(in, &len);
	if (data == NULL) {
		fprintf(stderr, "cannot read %s\n", in);
		return 1;
	}
	i = jxl_signature_check(data, len);
	if (i != JXLDEC_SIG_CODESTREAM && i != JXLDEC_SIG_CONTAINER) {
		fprintf(stderr, "not JPEG XL\n");
		return 2;
	}

	ctx = jxl_ctx_new(NULL, NULL, on_error, NULL);
	if (ctx == NULL)
		return 1;
	jxl_ctx_set_srgb_output(ctx, srgb);
	doc = jxl_doc_open(ctx, data, len);
	if (doc == NULL || jxl_doc_info(doc, &info) != 0 ||
	    jxl_frame_render_info(doc, frame, JXLDEC_FORMAT_RGBA32, &ri) != 0) {
		fprintf(stderr, "header failed\n");
		return 3;
	}
	if (info_only) {
		printf("%dx%d bits %d exp %d colour %d extra %d alpha %d%s "
			"frames %d orientation %d xyb %d\n",
			info.width, info.height, info.bits_per_sample,
			info.exponent_bits, info.num_color_channels,
			info.num_extra_channels, info.alpha_bits,
			info.alpha_premultiplied ? " (premultiplied)" : "",
			jxl_doc_frame_count(doc), info.orientation,
			info.uses_original_profile ? 0 : 1);
		jxl_doc_close(doc);
		jxl_ctx_free(ctx);
		free(data);
		return 0;
	}

	stride = ri.width * 4;
	pix = malloc((size_t)stride * (size_t)ri.height);
	if (pix == NULL)
		return 1;
	if (jxl_frame_render_into(doc, frame, JXLDEC_FORMAT_RGBA32, pix,
				  stride) != 0) {
		fprintf(stderr, "render failed\n");
		return 4;
	}

	f = fopen(out, "wb");
	if (f == NULL)
		return 1;
	if (pam)
		fprintf(f, "P7\nWIDTH %d\nHEIGHT %d\nDEPTH 4\nMAXVAL 255\n"
			"TUPLTYPE RGB_ALPHA\nENDHDR\n", ri.width, ri.height);
	else
		fprintf(f, "P6\n%d %d\n255\n", ri.width, ri.height);
	for (y = 0; y < ri.height; y++) {
		row = pix + (size_t)y * (size_t)stride;
		if (pam) {
			fwrite(row, 1, (size_t)stride, f);
		} else {
			for (x = 0; x < ri.width; x++)
				fwrite(row + x * 4, 1, 3, f);
		}
	}
	fclose(f);

	free(pix);
	jxl_doc_close(doc);
	jxl_ctx_free(ctx);
	free(data);
	return 0;
}
