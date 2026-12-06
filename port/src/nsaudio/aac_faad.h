/*
 * aac_faad.h - FAAD2's decoding API (NeAACDec*) as lbaudio.dll's AAC
 * backend uses it (NetSurf legacy-Windows port): aac_os_unix.c, with the
 * system's libfaad through dlopen, fills in a table of the functions;
 * aac_faad.c does the rest.
 *
 * The structures are declared here with the layout of FAAD2 2.x's
 * neaacdec.h (only the members used are read), so no FAAD2 header is
 * needed for the dlopen backend.
 */

#ifndef AAC_FAAD_H
#define AAC_FAAD_H

#include "nsaac.h"

struct faad_config {
	unsigned char defObjectType;
	unsigned long defSampleRate;
	unsigned char outputFormat;     /* 1: 16-bit */
	unsigned char downMatrix;       /* 1: more than 2 channels to 2 */
	unsigned char useOldADTSFormat;
	unsigned char dontUpSampleImplicitSBR;
};

struct faad_frame_info {
	unsigned long bytesconsumed;
	unsigned long samples;          /* frames * channels */
	unsigned char channels;
	unsigned char error;
	unsigned long samplerate;
	unsigned char sbr;
	unsigned char object_type;
	unsigned char header_type;
	unsigned char num_front_channels;
	unsigned char num_side_channels;
	unsigned char num_back_channels;
	unsigned char num_lfe_channels;
	unsigned char channel_position[64];
	unsigned char ps;
	unsigned char spare[64];        /* room for later versions */
};

struct faad_api {
	void *(*open)(void);
	struct faad_config *(*get_config)(void *h);
	unsigned char (*set_config)(void *h, struct faad_config *c);
	char (*init2)(void *h, unsigned char *asc, unsigned long len,
			unsigned long *rate, unsigned char *channels);
	void *(*decode)(void *h, struct faad_frame_info *info,
			unsigned char *buf, unsigned long len);
	void (*close)(void *h);
};

/* the backend functions over an API table; lc_only refuses every
 * object type but AAC-LC (and decodes only the LC core of HE-AAC) */
void *faad_be_open(const struct faad_api *api, int lc_only,
		const unsigned char *asc, size_t asc_len);
long faad_be_decode(void *dec, const unsigned char *au, size_t len,
		short *out, long max_frames, unsigned long *rate, int *channels);
void faad_be_reset(void *dec);
void faad_be_close(void *dec);

#endif
