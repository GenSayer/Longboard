/*
 * test_video_dec.c - decodes one file through port/include/nsvideo.h
 * (NetSurf legacy-Windows port)
 *
 *     test_video_dec FILE [OUT.bgra [OUT.raw]]
 *
 * Prints "format width height dwidth dheight fps duration audio rate
 * channels frames audio_frames seek=OK|FAIL|n/a" and writes every frame
 * as width * height BGRA pixels to OUT.bgra (as ffmpeg -pix_fmt bgra -f
 * rawvideo writes them) and the sound as 16-bit PCM to OUT.raw.  The seek
 * check seeks to the middle frame and compares it with the one the
 * straight decode gave.  port/tools/run_video_tests.py compares the output
 * with ffmpeg's.
 *
 * Linked with nsvideo.c and the backends, not through the DLL.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nsvideo.h"

static unsigned char *load(const char *path, size_t *len)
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
	if (buf == NULL || fread(buf, 1, (size_t)n, f) != (size_t)n) {
		fclose(f);
		free(buf);
		return NULL;
	}
	fclose(f);
	*len = (size_t)n;
	return buf;
}

int main(int argc, char **argv)
{
	unsigned char *data, *px, *mid = NULL;
	size_t len, fsz;
	void *v;
	int err, r;
	nsvideo_info info;
	long frames = 0, midno, audio = 0, n;
	double pts, midpts = 0;
	FILE *out = NULL, *aout = NULL;
	const char *seek = "n/a";
	short pcm[4096 * 2];

	if (argc < 2) {
		fprintf(stderr, "usage: test_video_dec FILE [OUT.bgra [OUT.raw]]\n");
		return 2;
	}
	data = load(argv[1], &len);
	if (data == NULL) {
		fprintf(stderr, "cannot read %s\n", argv[1]);
		return 2;
	}
	v = nsvideo_open(data, len, NSVIDEO_ALL | 0x7e, &err);
	free(data);
	if (v == NULL) {
		printf("open failed %d\n", err);
		return 1;
	}
	nsvideo_get_info(v, &info);
	fsz = (size_t)info.width * info.height * 4;
	px = malloc(fsz);
	mid = malloc(fsz);
	if (px == NULL || mid == NULL)
		return 3;
	if (argc > 2) {
		out = fopen(argv[2], "wb");
		if (out == NULL)
			return 2;
	}
	/* the middle frame, from the duration and rate when known */
	midno = info.fps > 0 && info.duration > 0 ?
		(long)(info.duration * info.fps / 2) : 10;
	while ((r = nsvideo_next_frame(v, &pts)) == 1) {
		nsvideo_frame_pixels(v, px, (long)info.width * 4, NSVIDEO_BGRA);
		if (out != NULL)
			fwrite(px, 1, fsz, out);
		if (frames == midno) {
			memcpy(mid, px, fsz);
			midpts = pts;
		}
		frames++;
	}
	if (out != NULL)
		fclose(out);
	if (r < 0)
		printf("decode error after %ld frames\n", frames);

	if (info.audio_format != 0) {
		if (argc > 3)
			aout = fopen(argv[3], "wb");
		while ((n = nsvideo_read_audio(v, pcm, 4096)) > 0) {
			if (aout != NULL)
				fwrite(pcm, sizeof(short) * info.channels, (size_t)n, aout);
			audio += n;
		}
		if (aout != NULL)
			fclose(aout);
	}

	if (frames > midno) {
		seek = "FAIL";
		if (nsvideo_seek(v, midpts) == NSVIDEO_OK &&
		    nsvideo_next_frame(v, &pts) == 1 && pts > midpts - 0.001 &&
		    pts < midpts + 0.001) {
			nsvideo_frame_pixels(v, px, (long)info.width * 4,
					NSVIDEO_BGRA);
			if (memcmp(px, mid, fsz) == 0)
				seek = "OK";
		}
		/* the sound side seeks on its own */
		if (info.audio_format != 0 &&
		    (nsvideo_seek_audio(v, info.duration / 2) != NSVIDEO_OK ||
		     nsvideo_read_audio(v, pcm, 1024) <= 0))
			seek = "FAIL";
	}

	printf("%d %d %d %d %d %.3f %.3f %d %lu %d %ld %ld seek=%s\n",
			info.format, info.width, info.height,
			info.display_width, info.display_height, info.fps,
			info.duration, info.audio_format, info.rate,
			info.channels, frames, audio, seek);
	nsvideo_close(v);
	free(px);
	free(mid);
	return r < 0;
}
