/*
 * ns_iconv.c - iconv for MSVC on top of libparserutils' charset codecs
 * (see port/include/posix/iconv.h).  Strict C89.
 *
 * Converts one character at a time: decode it from the source charset to
 * UCS-4, encode it into a small buffer in the target charset, and only
 * then consume the input and copy the result out.  So on EILSEQ or E2BIG
 * the input pointer is exactly at the character that didn't convert, as
 * POSIX requires and NetSurf's utf8.c relies on.
 */

#include <errno.h>
#include <stdlib.h>
#include <string.h>

#include <parserutils/charset/codec.h>

#include "posix/iconv.h"

struct ns_iconv {
	parserutils_charset_codec *from;
	parserutils_charset_codec *to;
};

/* copy name without a "//..." suffix; return the suffix's error mode */
static parserutils_charset_codec_errormode
split_name(const char *name, char *buf, size_t bufsize)
{
	const char *slash = strstr(name, "//");
	size_t len = slash != NULL ? (size_t)(slash - name) : strlen(name);

	if (len >= bufsize)
		len = bufsize - 1;
	memcpy(buf, name, len);
	buf[len] = '\0';
	if (slash != NULL && strstr(slash, "TRANSLIT") != NULL)
		return PARSERUTILS_CHARSET_CODEC_ERROR_TRANSLIT;
	if (slash != NULL && strstr(slash, "IGNORE") != NULL)
		return PARSERUTILS_CHARSET_CODEC_ERROR_LOOSE;
	return PARSERUTILS_CHARSET_CODEC_ERROR_STRICT;
}

static parserutils_charset_codec *open_codec(const char *name,
		parserutils_charset_codec_errormode mode)
{
	parserutils_charset_codec *codec;
	parserutils_charset_codec_optparams params;

	if (parserutils_charset_codec_create(name, &codec) != PARSERUTILS_OK)
		return NULL;
	params.error_mode.mode = mode;
	parserutils_charset_codec_setopt(codec,
			PARSERUTILS_CHARSET_CODEC_ERROR_MODE, &params);
	return codec;
}

iconv_t iconv_open(const char *tocode, const char *fromcode)
{
	char to[64], from[64];
	parserutils_charset_codec_errormode to_mode;
	struct ns_iconv *cd;

	to_mode = split_name(tocode, to, sizeof(to));
	(void)split_name(fromcode, from, sizeof(from));

	cd = malloc(sizeof(*cd));
	if (cd == NULL) {
		errno = ENOMEM;
		return (iconv_t)-1;
	}
	cd->from = open_codec(from, PARSERUTILS_CHARSET_CODEC_ERROR_STRICT);
	cd->to = open_codec(to, to_mode);
	if (cd->from == NULL || cd->to == NULL) {
		if (cd->from != NULL)
			parserutils_charset_codec_destroy(cd->from);
		if (cd->to != NULL)
			parserutils_charset_codec_destroy(cd->to);
		free(cd);
		errno = EINVAL;
		return (iconv_t)-1;
	}
	return cd;
}

int iconv_close(iconv_t cd)
{
	if (cd == NULL || cd == (iconv_t)-1)
		return -1;
	parserutils_charset_codec_destroy(cd->from);
	parserutils_charset_codec_destroy(cd->to);
	free(cd);
	return 0;
}

size_t iconv(iconv_t cd, char **inbuf, size_t *inbytesleft,
		char **outbuf, size_t *outbytesleft)
{
	if (cd == NULL || cd == (iconv_t)-1) {
		errno = EINVAL;
		return (size_t)-1;
	}
	/* NULL input: return to the initial state */
	if (inbuf == NULL || *inbuf == NULL) {
		parserutils_charset_codec_reset(cd->from);
		parserutils_charset_codec_reset(cd->to);
		return 0;
	}

	while (*inbytesleft > 0) {
		uint8_t ucs4[4], enc[16];
		const uint8_t *src = NULL;
		size_t n, srclen;
		uint8_t *dst = ucs4;
		size_t dstlen;
		const uint8_t *usrc;
		size_t usrclen, enclen;
		uint8_t *edst;
		parserutils_error err = PARSERUTILS_NEEDDATA;

		/* one character into UCS-4.  The codecs read ahead (asked for
		 * one character they consume and buffer the next), so offer
		 * them 1, 2, ... bytes from a reset state until exactly those
		 * bytes make one character: that is its length. */
		for (n = 1; n <= *inbytesleft && n <= 8; n++) {
			parserutils_charset_codec_reset(cd->from);
			src = (const uint8_t *)*inbuf;
			srclen = n;
			dst = ucs4;
			dstlen = sizeof(ucs4);
			err = parserutils_charset_codec_decode(cd->from, &src,
					&srclen, &dst, &dstlen);
			if (dst != ucs4 || (err != PARSERUTILS_OK &&
					err != PARSERUTILS_NEEDDATA))
				break;
		}
		parserutils_charset_codec_reset(cd->from);
		if (dst == ucs4) {
			if ((err == PARSERUTILS_NEEDDATA || err == PARSERUTILS_OK)
					&& *inbytesleft <= 8)
				errno = EINVAL;	/* incomplete at the end */
			else
				errno = EILSEQ;
			return (size_t)-1;
		}

		/* and out in the target charset */
		usrc = ucs4;
		usrclen = sizeof(ucs4);
		edst = enc;
		enclen = sizeof(enc);
		err = parserutils_charset_codec_encode(cd->to, &usrc, &usrclen,
				&edst, &enclen);
		if (err != PARSERUTILS_OK || usrclen != 0) {
			parserutils_charset_codec_reset(cd->to);
			errno = EILSEQ;	/* not representable */
			return (size_t)-1;
		}
		enclen = (size_t)(edst - enc);
		if (enclen > *outbytesleft) {
			parserutils_charset_codec_reset(cd->to);
			errno = E2BIG;
			return (size_t)-1;
		}

		memcpy(*outbuf, enc, enclen);
		*outbuf += enclen;
		*outbytesleft -= enclen;
		*inbytesleft -= (size_t)((const char *)src - *inbuf);
		*inbuf = (char *)src;
	}
	return 0;
}
