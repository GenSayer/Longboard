/*
 * brotli_test.c - legacy-Windows port: decodes brotli's own test files
 * (brotli/tests/testdata/X.compressed) with the in-tree decoder and
 * compares the result with X.  Built by hand with each compiler, e.g.
 *
 *   cl /I..\..\brotli\c\include /I..\..\brotli\c brotli_test.c <decoder .c files>
 *   brotli_test ..\..\brotli\tests\testdata alice29.txt 64x ...
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <brotli/decode.h>

static unsigned char *slurp(const char *path, size_t *len)
{
	FILE *f = fopen(path, "rb");
	unsigned char *b;
	long n;

	if (f == NULL) return NULL;
	fseek(f, 0, SEEK_END);
	n = ftell(f);
	fseek(f, 0, SEEK_SET);
	b = (unsigned char *) malloc((size_t) n + 1);
	if (b != NULL) *len = fread(b, 1, (size_t) n, f);
	fclose(f);
	return b;
}

int main(int argc, char **argv)
{
	int i, bad = 0;
	char path[512];

	for (i = 2; i < argc; i++) {
		size_t clen = 0, olen = 0, cap, avail_in, avail_out, total = 0;
		unsigned char *c, *o, *out, *next_out;
		const unsigned char *next_in;
		BrotliDecoderState *s;
		BrotliDecoderResult r;

		sprintf(path, "%s\\%s.compressed", argv[1], argv[i]);
		c = slurp(path, &clen);
		sprintf(path, "%s\\%s", argv[1], argv[i]);
		o = slurp(path, &olen);
		if (c == NULL || o == NULL) { printf("%s: missing\n", argv[i]); bad++; continue; }
		cap = olen + 1;
		out = (unsigned char *) malloc(cap);
		s = BrotliDecoderCreateInstance(NULL, NULL, NULL);
		next_in = c; avail_in = clen;
		next_out = out; avail_out = cap;
		/* feed in 1000-byte slices, as a network would */
		do {
			size_t slice = avail_in > 1000 ? 1000 : avail_in, left = avail_in - slice;
			avail_in = slice;
			r = BrotliDecoderDecompressStream(s, &avail_in, &next_in,
					&avail_out, &next_out, &total);
			avail_in += left;
		} while (r == BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT && avail_in > 0);
		if (r != BROTLI_DECODER_RESULT_SUCCESS || total != olen ||
				memcmp(out, o, olen) != 0) {
			printf("%s: FAIL (result %d, %lu of %lu bytes)\n", argv[i], (int) r,
					(unsigned long) total, (unsigned long) olen);
			bad++;
		} else {
			printf("%s: ok (%lu bytes)\n", argv[i], (unsigned long) olen);
		}
		BrotliDecoderDestroyInstance(s);
		free(c); free(o); free(out);
	}
	return bad;
}
