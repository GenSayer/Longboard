/*
 * test_audio_dec.c - decodes one file through port/include/nsaudio.h
 * (NetSurf legacy-Windows port)
 *
 *     test_audio_dec FILE [OUT.raw]
 *
 * Prints "format rate channels source_channels frames decoded seek=OK|FAIL"
 * and writes the decoded 16-bit PCM to OUT.raw.  The seek check decodes
 * again from a frame a third of the way in and compares 2048 frames with
 * the straight decode; formats that seek exactly (all but Opus, which
 * restarts and drops, and so is exact too) must match.  AAC may differ by
 * 2 LSB (decoder state a restart cannot recreate).
 * port/tools/run_audio_tests.py compares the PCM with a reference.
 *
 * Linked with nsaudio.c and the libraries, not through the DLL.
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nsaudio.h"

#define CHUNK 4096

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
	unsigned char *data;
	size_t len;
	void *s;
	int err;
	nsaudio_info info;
	short *pcm = NULL;
	unsigned long cap = 0, total = 0;
	FILE *out = NULL;
	const char *seek = "n/a";

	if (argc < 2) {
		fprintf(stderr, "usage: test_audio_dec FILE [OUT.raw]\n");
		return 2;
	}
	data = load(argv[1], &len);
	if (data == NULL) {
		fprintf(stderr, "cannot read %s\n", argv[1]);
		return 2;
	}
	s = nsaudio_open(data, len, NSAUDIO_ALL, &err);
	free(data);
	if (s == NULL) {
		printf("open failed %d (sniff %d)\n", err, 0);
		return 1;
	}
	nsaudio_get_info(s, &info);
	for (;;) {
		long got;
		if (total + CHUNK > cap) {
			short *np;
			cap = cap ? cap * 2 : 65536;
			np = realloc(pcm, cap * info.channels * sizeof(short));
			if (np == NULL)
				return 3;
			pcm = np;
		}
		got = nsaudio_read(s, pcm + total * info.channels, CHUNK);
		if (got < 0) {
			printf("read error after %lu\n", total);
			break;
		}
		if (got == 0)
			break;
		total += (unsigned long)got;
	}

	if (total > 6000) {
		short buf[2048 * 2];
		unsigned long at = total / 3;
		long got = 0, n;
		seek = "FAIL";
		if (nsaudio_seek(s, at) == NSAUDIO_OK) {
			while (got < 2048) {
				n = nsaudio_read(s, buf + got * info.channels,
						2048 - got);
				if (n <= 0)
					break;
				got += n;
			}
			if (got == 2048 && memcmp(buf, pcm + at * info.channels,
					sizeof(short) * 2048 * info.channels) == 0)
				seek = "OK";
			else if (got == 2048 && info.format == NSAUDIO_AAC) {
				/* AAC decoders keep state a restart cannot
				 * recreate (the random generator for noise
				 * substitution, for one): allow 2 LSB */
				long i, x;
				seek = "OK";
				for (i = 0; i < 2048L * info.channels; i++) {
					x = (long)buf[i] - pcm[at * info.channels + i];
					if (x > 2 || x < -2)
						seek = "FAIL";
				}
			}
		}
	}

	printf("%d %lu %d %d %lu %lu seek=%s\n", info.format, info.rate,
			info.channels, info.source_channels, info.frames, total,
			seek);
	if (argc > 2) {
		out = fopen(argv[2], "wb");
		if (out != NULL) {
			fwrite(pcm, sizeof(short) * info.channels, total, out);
			fclose(out);
		}
	}
	nsaudio_close(s);
	free(pcm);
	return 0;
}
