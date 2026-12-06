/*
 * legacy-Windows port: CompressionStream / DecompressionStream over zlib.
 *
 * Included at the end of longboard_qjs.c (not a unit of its own, like the
 * other *_impl.h files there; nmake does not track it: delete
 * macsurf_qjs.obj after changing it). html5_dom.js wraps these natives in
 * TransformStreams:
 *
 *   __nsZNew(decompress, format) -> id, or -1 when none is free
 *       (format: "gzip", "deflate", "deflate-raw"; "brotli" for
 *       decompression only, through Google's brotli decoder, brotli/c)
 *   __nsZPush(id, bytes, finish) -> Uint8Array of the output so far;
 *       throws TypeError for corrupt data, for data after the end of the
 *       compressed stream or, with finish, when it ended early. A stream
 *       that finished or failed is freed.
 *   __nsZFree(id) (a cancelled stream)
 */

#include <zlib.h>
#include <brotli/decode.h>

#define QJS_Z_MAX 64
#define QJS_Z_OUT 16384

static struct qjs_z {
	z_stream z;
	int used;
	int decompress;
	int ended;	/* inflate saw the end of the stream */
	BrotliDecoderState *br;	/* "brotli": the decoder, else NULL */
} qjs_z[QJS_Z_MAX];

static void qjs_z_free(int id)
{
	if (id < 0 || id >= QJS_Z_MAX || !qjs_z[id].used)
		return;
	if (qjs_z[id].br != NULL) {
		BrotliDecoderDestroyInstance(qjs_z[id].br);
		qjs_z[id].br = NULL;
	} else if (qjs_z[id].decompress)
		inflateEnd(&qjs_z[id].z);
	else
		deflateEnd(&qjs_z[id].z);
	qjs_z[id].used = 0;
}

static JSValue qjs_z_new(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	const char *fmt;
	int dec, bits, id, r;

	(void) this_val;
	if (argc < 2)
		return JS_NewInt32(ctx, -1);
	dec = JS_ToBool(ctx, argv[0]);
	fmt = JS_ToCString(ctx, argv[1]);
	if (fmt == NULL)
		return JS_EXCEPTION;
	if (strcmp(fmt, "gzip") == 0)
		bits = 15 + 16;
	else if (strcmp(fmt, "deflate") == 0)
		bits = 15;
	else if (strcmp(fmt, "deflate-raw") == 0)
		bits = -15;
	else if (strcmp(fmt, "brotli") == 0 && dec)
		bits = 1;	/* marker: brotli */
	else
		bits = 0;
	JS_FreeCString(ctx, fmt);
	if (bits == 0)
		return JS_ThrowTypeError(ctx, "Unsupported compression format");
	for (id = 0; id < QJS_Z_MAX && qjs_z[id].used; id++)
		;
	if (id == QJS_Z_MAX)
		return JS_NewInt32(ctx, -1);
	memset(&qjs_z[id], 0, sizeof qjs_z[id]);
	if (bits == 1) {
		qjs_z[id].br = BrotliDecoderCreateInstance(NULL, NULL, NULL);
		if (qjs_z[id].br == NULL)
			return JS_NewInt32(ctx, -1);
		qjs_z[id].used = 1;
		qjs_z[id].decompress = 1;
		return JS_NewInt32(ctx, id);
	}
	if (dec)
		r = inflateInit2(&qjs_z[id].z, bits);
	else
		r = deflateInit2(&qjs_z[id].z, Z_DEFAULT_COMPRESSION, Z_DEFLATED,
				bits, 8, Z_DEFAULT_STRATEGY);
	if (r != Z_OK)
		return JS_NewInt32(ctx, -1);
	qjs_z[id].used = 1;
	qjs_z[id].decompress = dec;
	return JS_NewInt32(ctx, id);
}

static JSValue qjs_z_push(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	struct qjs_z *s;
	unsigned char *out = NULL, *grown;
	size_t in_len = 0, out_len = 0, out_cap = 0;
	uint8_t *in = NULL;
	int32_t id = -1;
	int finish, r;
	const char *err = NULL;
	JSValue ret;

	(void) this_val;
	if (argc < 3 || JS_ToInt32(ctx, &id, argv[0]) != 0 || id < 0 ||
			id >= QJS_Z_MAX || !qjs_z[id].used)
		return JS_ThrowTypeError(ctx, "The stream is not usable");
	s = &qjs_z[id];
	finish = JS_ToBool(ctx, argv[2]);
	if (!JS_IsUndefined(argv[1]) && !JS_IsNull(argv[1])) {
		in = JS_GetUint8Array(ctx, &in_len, argv[1]);
		if (in == NULL)
			return JS_EXCEPTION;
	}
	if (s->decompress && s->ended && in_len > 0) {
		qjs_z_free(id);
		return JS_ThrowTypeError(ctx,
				"Junk found after the end of the compressed data.");
	}
	if (s->br != NULL) {
		const uint8_t *bin = in;
		size_t bavail = in_len, bout;
		uint8_t *bnext;
		BrotliDecoderResult br;

		for (;;) {
			if (out_cap - out_len < QJS_Z_OUT) {
				grown = realloc(out, out_cap + QJS_Z_OUT * 2);
				if (grown == NULL) {
					err = "Out of memory";
					break;
				}
				out = grown;
				out_cap += QJS_Z_OUT * 2;
			}
			bnext = out + out_len;
			bout = out_cap - out_len;
			br = s->ended ? BROTLI_DECODER_RESULT_SUCCESS :
				BrotliDecoderDecompressStream(s->br, &bavail, &bin,
						&bout, &bnext, NULL);
			out_len = out_cap - bout;
			if (br == BROTLI_DECODER_RESULT_ERROR) {
				err = "The compressed data was not valid.";
				break;
			}
			if (br == BROTLI_DECODER_RESULT_SUCCESS) {
				s->ended = 1;
				if (bavail > 0)
					err = "Junk found after the end of the compressed data.";
				break;
			}
			if (br == BROTLI_DECODER_RESULT_NEEDS_MORE_INPUT)
				break;
		}
		goto done;
	}
	s->z.next_in = in;
	s->z.avail_in = (uInt) in_len;
	for (;;) {
		if (out_cap - out_len < QJS_Z_OUT) {
			grown = realloc(out, out_cap + QJS_Z_OUT * 2);
			if (grown == NULL) {
				err = "Out of memory";
				break;
			}
			out = grown;
			out_cap += QJS_Z_OUT * 2;
		}
		s->z.next_out = out + out_len;
		s->z.avail_out = (uInt) (out_cap - out_len);
		if (s->decompress)
			r = s->ended ? Z_STREAM_END : inflate(&s->z, Z_NO_FLUSH);
		else
			r = deflate(&s->z, finish ? Z_FINISH : Z_NO_FLUSH);
		out_len = out_cap - s->z.avail_out;
		if (r == Z_STREAM_END) {
			if (s->decompress) {
				s->ended = 1;
				if (s->z.avail_in > 0) {
					err = "Junk found after the end of the compressed data.";
					break;
				}
			}
			break;
		}
		if (r == Z_BUF_ERROR) {
			/* no progress possible: all input taken, room left */
			if (s->z.avail_out > 0)
				break;
			continue;
		}
		if (r != Z_OK) {
			err = "The compressed data was not valid.";
			break;
		}
		if (s->z.avail_out > 0 && s->z.avail_in == 0 &&
				(s->decompress || !finish))
			break;
	}
done:
	if (err == NULL && finish && s->decompress && !s->ended)
		err = "The compressed data ended too early.";
	if (err != NULL) {
		free(out);
		qjs_z_free(id);
		return JS_ThrowTypeError(ctx, "%s", err);
	}
	ret = JS_NewUint8ArrayCopy(ctx, out, out_len);
	free(out);
	if (finish)
		qjs_z_free(id);
	return ret;
}

static JSValue qjs_z_free_js(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	int32_t id = -1;

	(void) this_val;
	if (argc > 0 && JS_ToInt32(ctx, &id, argv[0]) == 0)
		qjs_z_free(id);
	return JS_UNDEFINED;
}

static void qjs_zlib_install(JSContext *ctx, JSValue global)
{
	qjs_set_func(ctx, global, "__nsZNew", qjs_z_new, 2);
	qjs_set_func(ctx, global, "__nsZPush", qjs_z_push, 3);
	qjs_set_func(ctx, global, "__nsZFree", qjs_z_free_js, 1);
}
