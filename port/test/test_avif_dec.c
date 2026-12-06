/*
 * test_avif_dec: decode an AVIF file with libavif + dav1d the way
 * content/handlers/image/avif.c does, and write the result.
 *
 *   test_avif_dec [-info] [-yuv] [-frame N] [-depth16] in.avif out
 *
 * Default output is a PAM (RGBA, 8 bit).  -depth16 writes 16-bit PAM
 * samples (libavif's RGB at the image's own depth).  -yuv writes the
 * decoded planes instead, raw: Y, U, V, then alpha if any, 8-bit samples
 * as bytes and deeper ones as 16-bit little-endian, for comparison with a
 * reference build bit for bit.  -info prints the header facts only.
 *
 * Strict C89, so the same source builds against the gcc-built upstream
 * libraries (the reference) and the port's MSVC build.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "avif/avif.h"

static unsigned char *read_file(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	unsigned char *buf;
	long n;

	if (f == NULL)
		return NULL;
	if (fseek(f, 0, SEEK_END) != 0 || (n = ftell(f)) < 0) {
		fclose(f);
		return NULL;
	}
	rewind(f);
	buf = malloc(n > 0 ? (size_t)n : 1);
	if (buf != NULL && fread(buf, 1, (size_t)n, f) != (size_t)n) {
		free(buf);
		buf = NULL;
	}
	fclose(f);
	*len = (size_t)n;
	return buf;
}

static void write_plane(FILE *f, const uint8_t *p, uint32_t rowbytes,
		uint32_t w, uint32_t h, int deep)
{
	uint32_t y, x;

	for (y = 0; y < h; y++) {
		const uint8_t *row = p + (size_t)y * rowbytes;
		if (!deep) {
			fwrite(row, 1, w, f);
		} else {
			const uint16_t *r16 = (const uint16_t *)row;
			for (x = 0; x < w; x++) {
				fputc(r16[x] & 0xff, f);
				fputc(r16[x] >> 8, f);
			}
		}
	}
}

static int write_yuv(const char *path, const avifImage *im)
{
	FILE *f = fopen(path, "wb");
	int deep = im->depth > 8;
	uint32_t cw = im->width, ch = im->height;

	if (f == NULL)
		return 0;
	if (im->yuvFormat == AVIF_PIXEL_FORMAT_YUV420) {
		cw = (cw + 1) / 2;
		ch = (ch + 1) / 2;
	} else if (im->yuvFormat == AVIF_PIXEL_FORMAT_YUV422) {
		cw = (cw + 1) / 2;
	}
	if (im->yuvPlanes[AVIF_CHAN_Y] != NULL)
		write_plane(f, im->yuvPlanes[AVIF_CHAN_Y],
			im->yuvRowBytes[AVIF_CHAN_Y], im->width, im->height, deep);
	if (im->yuvFormat != AVIF_PIXEL_FORMAT_YUV400) {
		if (im->yuvPlanes[AVIF_CHAN_U] != NULL)
			write_plane(f, im->yuvPlanes[AVIF_CHAN_U],
				im->yuvRowBytes[AVIF_CHAN_U], cw, ch, deep);
		if (im->yuvPlanes[AVIF_CHAN_V] != NULL)
			write_plane(f, im->yuvPlanes[AVIF_CHAN_V],
				im->yuvRowBytes[AVIF_CHAN_V], cw, ch, deep);
	}
	if (im->alphaPlane != NULL)
		write_plane(f, im->alphaPlane, im->alphaRowBytes,
			im->width, im->height, deep);
	fclose(f);
	return 1;
}

int main(int argc, char **argv)
{
	int info = 0, yuv = 0, depth16 = 0, frame = 0, i;
	const char *in = NULL, *out = NULL;
	unsigned char *data;
	size_t len;
	avifDecoder *dec;
	avifResult res;
	avifRGBImage rgb;
	int rc = 1;

	for (i = 1; i < argc; i++) {
		if (strcmp(argv[i], "-info") == 0)
			info = 1;
		else if (strcmp(argv[i], "-yuv") == 0)
			yuv = 1;
		else if (strcmp(argv[i], "-depth16") == 0)
			depth16 = 1;
		else if (strcmp(argv[i], "-frame") == 0 && i + 1 < argc)
			frame = atoi(argv[++i]);
		else if (in == NULL)
			in = argv[i];
		else
			out = argv[i];
	}
	if (in == NULL || (out == NULL && !info)) {
		fprintf(stderr, "usage: test_avif_dec [-info] [-yuv] "
			"[-depth16] [-frame N] in.avif out\n");
		return 2;
	}
	data = read_file(in, &len);
	if (data == NULL) {
		fprintf(stderr, "%s: can't read\n", in);
		return 2;
	}

	dec = avifDecoderCreate();
	if (dec == NULL) {
		fprintf(stderr, "avifDecoderCreate failed\n");
		return 2;
	}
	dec->maxThreads = 1;
	dec->codecChoice = AVIF_CODEC_CHOICE_DAV1D;
	dec->strictFlags = AVIF_STRICT_DISABLED;
	dec->ignoreExif = AVIF_TRUE;
	dec->ignoreXMP = AVIF_TRUE;

	res = avifDecoderSetIOMemory(dec, data, len);
	if (res == AVIF_RESULT_OK)
		res = avifDecoderParse(dec);
	if (res != AVIF_RESULT_OK) {
		fprintf(stderr, "%s: parse: %s (%s)\n", in,
			avifResultToString(res), dec->diag.error);
		goto done;
	}
	printf("%s: %ux%u depth %u format %s alpha %d frames %d\n", in,
		(unsigned)dec->image->width, (unsigned)dec->image->height,
		(unsigned)dec->image->depth,
		avifPixelFormatToString(dec->image->yuvFormat),
		dec->alphaPresent ? 1 : 0, dec->imageCount);
	if (info) {
		rc = 0;
		goto done;
	}

	if (frame > 0)
		res = avifDecoderNthImage(dec, (uint32_t)frame);
	else
		res = avifDecoderNextImage(dec);
	if (res != AVIF_RESULT_OK) {
		fprintf(stderr, "%s: decode: %s (%s)\n", in,
			avifResultToString(res), dec->diag.error);
		goto done;
	}

	if (yuv) {
		rc = write_yuv(out, dec->image) ? 0 : 1;
		goto done;
	}

	avifRGBImageSetDefaults(&rgb, dec->image);
	rgb.format = AVIF_RGB_FORMAT_RGBA;
	rgb.depth = depth16 && dec->image->depth > 8 ? 16 : 8;
	if (avifRGBImageAllocatePixels(&rgb) != AVIF_RESULT_OK) {
		fprintf(stderr, "out of memory\n");
		goto done;
	}
	res = avifImageYUVToRGB(dec->image, &rgb);
	if (res != AVIF_RESULT_OK) {
		fprintf(stderr, "%s: YUVToRGB: %s\n", in,
			avifResultToString(res));
	} else {
		FILE *f = fopen(out, "wb");
		if (f != NULL) {
			uint32_t y;
			unsigned bpr = rgb.width * 4 * (rgb.depth > 8 ? 2 : 1);
			fprintf(f, "P7\nWIDTH %u\nHEIGHT %u\nDEPTH 4\n"
				"MAXVAL %u\nTUPLTYPE RGB_ALPHA\nENDHDR\n",
				(unsigned)rgb.width, (unsigned)rgb.height,
				rgb.depth > 8 ? 65535u : 255u);
			for (y = 0; y < rgb.height; y++) {
				const uint8_t *row = rgb.pixels +
					(size_t)y * rgb.rowBytes;
				if (rgb.depth > 8) {
					/* PAM wants big-endian samples */
					unsigned x;
					const uint16_t *r16 = (const uint16_t *)row;
					for (x = 0; x < rgb.width * 4; x++) {
						fputc(r16[x] >> 8, f);
						fputc(r16[x] & 0xff, f);
					}
				} else {
					fwrite(row, 1, bpr, f);
				}
			}
			fclose(f);
			rc = 0;
		}
	}
	avifRGBImageFreePixels(&rgb);

done:
	avifDecoderDestroy(dec);
	free(data);
	return rc;
}
