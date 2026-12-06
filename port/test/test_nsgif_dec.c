/*
 * test_nsgif_dec.c -- libnsgif's test decoder (libnsgif/test/nsgif.c), cut
 * down to what its runtest.sh uses and written in C89, so libnsgif can be
 * checked as MSVC 4.1/6 compile it.
 *
 *     test_nsgif_dec FILE.gif OUT.ppm OUT.pbm
 *
 * Writes every frame, stacked vertically, as a plain PPM (colour) and PBM
 * (transparency: 1 = transparent), byte for byte as nsgif.c does, so the
 * output compares with libnsgif's test/data/*.ppm and *.pbm, and prints the
 * same stderr lines (checked against the "stderr:" lines in *.meta).
 * Differences from nsgif.c: positional arguments, no --info/--palette/
 * --loops, and binary output files (nsgif.c's "w+" would write CRLF here).
 *
 * This file is part of the NetSurf legacy-Windows port.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nsgif.h"

#define BYTES_PER_PIXEL 4

static void *bitmap_create(int width, int height)
{
	/* as nsgif.c: refuse a silly size */
	if (width > 4096 || height > 4096) {
		return NULL;
	}
	return calloc((size_t)width * (size_t)height, BYTES_PER_PIXEL);
}

static uint8_t *bitmap_get_buffer(void *bitmap)
{
	return bitmap;
}

static void bitmap_destroy(void *bitmap)
{
	free(bitmap);
}

static uint8_t *load_file(const char *path, size_t *data_size)
{
	FILE *fd;
	long size;
	uint8_t *buffer;

	fd = fopen(path, "rb");
	if (fd == NULL) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	if (fseek(fd, 0, SEEK_END) != 0 || (size = ftell(fd)) < 0 ||
			fseek(fd, 0, SEEK_SET) != 0) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	buffer = malloc(size > 0 ? (size_t)size : 1);
	if (buffer == NULL) {
		fprintf(stderr, "Unable to allocate %ld bytes\n", size);
		exit(EXIT_FAILURE);
	}
	if (fread(buffer, 1, (size_t)size, fd) != (size_t)size) {
		perror(path);
		exit(EXIT_FAILURE);
	}
	fclose(fd);
	*data_size = (size_t)size;
	return buffer;
}

static void warning(const char *context, nsgif_error err)
{
	fprintf(stderr, "%s: %s\n", context, nsgif_strerror(err));
}

static void write_ppm_rows(FILE *f, const nsgif_info_t *info,
		const uint8_t *image)
{
	uint32_t x, y;

	for (y = 0; y != info->height; y++) {
		for (x = 0; x != info->width; x++) {
			size_t z = ((size_t)y * info->width + x) *
					BYTES_PER_PIXEL;
			fprintf(f, "%s%u %u %u", x == 0 ? "" : " ",
					(unsigned)image[z],
					(unsigned)image[z + 1],
					(unsigned)image[z + 2]);
		}
		fprintf(f, "\n");
	}
}

static void write_pbm_rows(FILE *f, const nsgif_info_t *info,
		const uint8_t *image, uint32_t frame)
{
	uint32_t x, y;

	for (y = 0; y != info->height; y++) {
		for (x = 0; x != info->width; x++) {
			size_t z = ((size_t)y * info->width + x) *
					BYTES_PER_PIXEL;
			uint8_t alpha = image[z + 3];

			if (alpha != 0x00 && alpha != 0xFF) {
				fprintf(stderr, "Frame %lu: "
						"Pixel (%lu,%lu) "
						"has alpha %u; expected 0 or 255\n",
						(unsigned long)frame,
						(unsigned long)x, (unsigned long)y,
						(unsigned)alpha);
				exit(EXIT_FAILURE);
			}
			fprintf(f, "%s%u", x == 0 ? "" : " ", alpha == 0);
		}
		fprintf(f, "\n");
	}
}

static void write_plain_header(FILE *f, const char *magic, const char *name,
		const nsgif_info_t *info)
{
	fprintf(f, "%s\n", magic);
	fprintf(f, "# %s\n", name);
	fprintf(f, "# width                %u\n", (unsigned)info->width);
	fprintf(f, "# height               %u\n", (unsigned)info->height);
	fprintf(f, "# frame_count          %u\n", (unsigned)info->frame_count);
	fprintf(f, "# loop_max             %d\n", (int)info->loop_max);
}

static void decode(FILE *ppm, FILE *pbm, const char *name, nsgif_t *gif)
{
	nsgif_error err;
	uint32_t frame_prev = 0;
	const nsgif_info_t *info = nsgif_get_info(gif);

	write_plain_header(ppm, "P3", name, info);
	fprintf(ppm, "%u %u 256\n", (unsigned)info->width,
			(unsigned)(info->height * info->frame_count));
	write_plain_header(pbm, "P1", name, info);
	fprintf(pbm, "%u %u\n", (unsigned)info->width,
			(unsigned)(info->height * info->frame_count));

	for (;;) {
		nsgif_bitmap_t *bitmap;
		uint32_t frame_new;
		uint32_t delay_cs;
		nsgif_rect_t area;

		err = nsgif_frame_prepare(gif, &area, &delay_cs, &frame_new);
		if (err != NSGIF_OK) {
			warning("nsgif_frame_prepare", err);
			return;
		}
		if (frame_new < frame_prev) {
			/* looped: each frame once is enough */
			return;
		}
		frame_prev = frame_new;

		err = nsgif_frame_decode(gif, frame_new, &bitmap);
		if (err != NSGIF_OK) {
			fprintf(stderr, "Frame %lu: "
					"nsgif_decode_frame failed: %s\n",
					(unsigned long)frame_new,
					nsgif_strerror(err));
			/* carry on with the other frames */
		} else {
			const uint8_t *image = (const uint8_t *)bitmap;

			fprintf(ppm, "# frame %u:\n", (unsigned)frame_new);
			write_ppm_rows(ppm, info, image);
			fprintf(pbm, "# frame %u:\n", (unsigned)frame_new);
			write_pbm_rows(pbm, info, image, frame_new);
		}

		if (delay_cs == NSGIF_INFINITE) {
			return;
		}
	}
}

int main(int argc, char *argv[])
{
	nsgif_bitmap_cb_vt cb;
	size_t size;
	nsgif_t *gif;
	uint8_t *data;
	nsgif_error err;
	FILE *ppm;
	FILE *pbm;

	if (argc != 4) {
		fprintf(stderr, "usage: %s FILE.gif OUT.ppm OUT.pbm\n", argv[0]);
		return EXIT_FAILURE;
	}

	memset(&cb, 0, sizeof(cb));
	cb.create = bitmap_create;
	cb.destroy = bitmap_destroy;
	cb.get_buffer = bitmap_get_buffer;

	ppm = fopen(argv[2], "wb");
	pbm = fopen(argv[3], "wb");
	if (ppm == NULL || pbm == NULL) {
		fprintf(stderr, "Unable to open the output files\n");
		return EXIT_FAILURE;
	}

	err = nsgif_create(&cb, NSGIF_BITMAP_FMT_R8G8B8A8, &gif);
	if (err != NSGIF_OK) {
		warning("nsgif_create", err);
		return EXIT_FAILURE;
	}

	data = load_file(argv[1], &size);

	err = nsgif_data_scan(gif, size, data);
	if (err != NSGIF_OK) {
		/* not fatal: decode what frames there are */
		warning("nsgif_data_scan", err);
	}
	nsgif_data_complete(gif);

	decode(ppm, pbm, argv[1], gif);

	fclose(ppm);
	fclose(pbm);
	nsgif_destroy(gif);
	free(data);
	return 0;
}
