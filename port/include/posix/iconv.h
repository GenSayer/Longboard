/*
 * iconv.h for MSVC, which never ships one.  A small iconv on top of
 * libparserutils' charset codecs (UTF-8, UTF-16, the ISO 8859 and Windows
 * code pages and the other 8-bit sets it knows), which NetSurf already
 * links.  Implemented in port/src/ns_iconv.c, built with netsurf-core.
 *
 * Behaviour follows POSIX: on EILSEQ (a character the target charset
 * can't represent, or invalid input) *inbuf points at that character;
 * E2BIG when the output is full; EINVAL for an incomplete sequence at the
 * end of the input.  "//TRANSLIT" and "//IGNORE" suffixes select the
 * codecs' transliterating and replacing modes.
 */

#ifndef NS_POSIX_ICONV_H
#define NS_POSIX_ICONV_H

#include <stddef.h>

typedef struct ns_iconv *iconv_t;

iconv_t iconv_open(const char *tocode, const char *fromcode);
size_t iconv(iconv_t cd, char **inbuf, size_t *inbytesleft,
		char **outbuf, size_t *outbytesleft);
int iconv_close(iconv_t cd);

#endif /* NS_POSIX_ICONV_H */
