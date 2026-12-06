/*
 * aac_os_win32.c - AAC through Windows' own decoder, Media Foundation's
 * AAC decoder MFT (Windows 7 and later), for lbaudio.dll (NetSurf
 * legacy-Windows port; built with NSAUDIO_AAC_OS, see nsaac.h).
 *
 * Nothing is imported: mfplat.dll and ole32.dll are loaded the first time,
 * so the DLL still loads on NT 3.51 and Windows 95, where AAC is simply
 * not available.  The COM interfaces are called through their vtables in
 * C; the slot numbers and GUIDs are from the Windows SDK headers
 * (mfobjects.h, mftransform.h, mfapi.h, wmcodecdsp.h).
 *
 * The decoder object is "Both"-threaded, so the stream may be opened on
 * one thread and read on another (the browser opens on its main thread
 * and decodes on the audio output's).
 */

#if defined(NSAUDIO_AAC_OS) && defined(_WIN32)

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "nsaac.h"

#define S_OK_ 0L
#define MF_E_NOTACCEPTING_ ((long)0xC00D36B5L)
#define MF_E_TRANSFORM_STREAM_CHANGE_ ((long)0xC00D6D61L)
#define MF_E_TRANSFORM_NEED_MORE_INPUT_ ((long)0xC00D6D72L)
#define MF_VERSION_ 0x00020070UL
#define MFSTARTUP_LITE_ 1UL
#define MFT_OUTPUT_STREAM_PROVIDES_SAMPLES_ 0x100UL
#define MFT_MESSAGE_COMMAND_FLUSH_ 0
#define MFT_MESSAGE_COMMAND_DRAIN_ 1
#define MFT_MESSAGE_NOTIFY_BEGIN_STREAMING_ 0x10000000
#define MFT_MESSAGE_NOTIFY_START_OF_STREAM_ 0x10000003

typedef struct { unsigned long d1; unsigned short d2, d3; unsigned char d4[8]; } guid_t;

static const guid_t G_MAJOR_TYPE = { 0x48eba18eUL, 0xf8c9, 0x4687,
	{ 0xbf, 0x11, 0x0a, 0x74, 0xc9, 0xf9, 0x6a, 0x8f } };
static const guid_t G_SUBTYPE = { 0xf7e34c9aUL, 0x42e8, 0x4714,
	{ 0xb7, 0x4b, 0xcb, 0x29, 0xd7, 0x2c, 0x35, 0xe5 } };
static const guid_t G_SAMPLES_PER_SECOND = { 0x5faeeae7UL, 0x0290, 0x4c31,
	{ 0x9e, 0x8a, 0xc5, 0x34, 0xf6, 0x8d, 0x9d, 0xba } };
static const guid_t G_NUM_CHANNELS = { 0x37e48bf5UL, 0x645e, 0x4c5b,
	{ 0x89, 0xde, 0xad, 0xa9, 0xe2, 0x9b, 0x69, 0x6a } };
static const guid_t G_BITS_PER_SAMPLE = { 0xf2deb57fUL, 0x40fa, 0x4764,
	{ 0xaa, 0x33, 0xed, 0x4f, 0x2d, 0x1f, 0xf6, 0x69 } };
static const guid_t G_USER_DATA = { 0xb6bc765fUL, 0x4c3b, 0x40a4,
	{ 0xbd, 0x51, 0x25, 0x35, 0xb6, 0x6f, 0xe0, 0x9d } };
static const guid_t G_AAC_PAYLOAD_TYPE = { 0xbfbabe79UL, 0x7434, 0x4d1c,
	{ 0x94, 0xf0, 0x72, 0xa3, 0xb9, 0xe1, 0x71, 0x88 } };
static const guid_t G_AAC_PROFILE = { 0x7632f0e6UL, 0x9538, 0x4d61,
	{ 0xac, 0xda, 0xea, 0x29, 0xc8, 0xc1, 0x44, 0x56 } };
static const guid_t G_TYPE_AUDIO = { 0x73647561UL, 0x0000, 0x0010,
	{ 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const guid_t G_FORMAT_AAC = { 0x00001610UL, 0x0000, 0x0010,
	{ 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const guid_t G_FORMAT_PCM = { 0x00000001UL, 0x0000, 0x0010,
	{ 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 } };
static const guid_t G_CLSID_AACDEC = { 0x32d186a7UL, 0x218f, 0x4c75,
	{ 0x88, 0x76, 0xdd, 0x77, 0x27, 0x3a, 0x89, 0x99 } };
static const guid_t G_IID_TRANSFORM = { 0xbf94c121UL, 0x5b05, 0x4e6f,
	{ 0x80, 0x00, 0xba, 0x59, 0x89, 0x61, 0x41, 0x4d } };

/* vtable slots (Windows SDK) */
#define VT_RELEASE 2
#define ATTR_GET_UINT32 7
#define ATTR_GET_GUID 10
#define ATTR_SET_UINT32 21
#define ATTR_SET_GUID 24
#define ATTR_SET_BLOB 26
#define SAMPLE_CONVERT_TO_CONTIGUOUS 41
#define SAMPLE_ADD_BUFFER 42
#define BUF_LOCK 3
#define BUF_UNLOCK 4
#define BUF_GET_CURRENT_LENGTH 5
#define BUF_SET_CURRENT_LENGTH 6
#define MFT_GET_OUTPUT_STREAM_INFO 7
#define MFT_GET_OUTPUT_AVAILABLE_TYPE 14
#define MFT_SET_INPUT_TYPE 15
#define MFT_SET_OUTPUT_TYPE 16
#define MFT_PROCESS_MESSAGE 23
#define MFT_PROCESS_INPUT 24
#define MFT_PROCESS_OUTPUT 25

#define VT(o, i) ((*(void ***)(o))[i])

typedef unsigned long (__stdcall *release_fn)(void *);
typedef long (__stdcall *get_u32_fn)(void *, const guid_t *, unsigned int *);
typedef long (__stdcall *get_guid_fn)(void *, const guid_t *, guid_t *);
typedef long (__stdcall *set_u32_fn)(void *, const guid_t *, unsigned int);
typedef long (__stdcall *set_guid_fn)(void *, const guid_t *, const guid_t *);
typedef long (__stdcall *set_blob_fn)(void *, const guid_t *,
		const unsigned char *, unsigned int);
typedef long (__stdcall *obj_out_fn)(void *, void **);
typedef long (__stdcall *obj_in_fn)(void *, void *);
typedef long (__stdcall *buf_lock_fn)(void *, unsigned char **,
		unsigned long *, unsigned long *);
typedef long (__stdcall *simple_fn)(void *);
typedef long (__stdcall *get_len_fn)(void *, unsigned long *);
typedef long (__stdcall *set_len_fn)(void *, unsigned long);

struct mft_out_info { unsigned long flags, size, align; };
struct mft_out_buf { unsigned long id; void *sample; unsigned long status;
	void *events; };

typedef long (__stdcall *mft_info_fn)(void *, unsigned long,
		struct mft_out_info *);
typedef long (__stdcall *mft_avail_fn)(void *, unsigned long, unsigned long,
		void **);
typedef long (__stdcall *mft_set_type_fn)(void *, unsigned long, void *,
		unsigned long);
typedef long (__stdcall *mft_msg_fn)(void *, int, size_t);
typedef long (__stdcall *mft_in_fn)(void *, unsigned long, void *,
		unsigned long);
typedef long (__stdcall *mft_out_fn)(void *, unsigned long, unsigned long,
		struct mft_out_buf *, unsigned long *);

/* mfplat.dll and ole32.dll */
typedef long (__stdcall *mfstartup_fn)(unsigned long, unsigned long);
typedef long (__stdcall *mfcreate_fn)(void **);
typedef long (__stdcall *mfcreatebuf_fn)(unsigned long, void **);
typedef long (__stdcall *coinit_fn)(void *, unsigned long);
typedef long (__stdcall *cocreate_fn)(const guid_t *, void *, unsigned long,
		const guid_t *, void **);

static struct {
	int state;
	mfcreate_fn create_type, create_sample;
	mfcreatebuf_fn create_buffer;
	coinit_fn coinit;
	cocreate_fn cocreate;
} mf;

struct mfdec {
	void *mft;
	void *osample, *obuf;   /* ours when the decoder wants them */
	unsigned long obuf_size;
	int provides;
	unsigned long rate;
	int ch;
	int draining;           /* DRAIN sent; cleared by reset */
};

static void rel(void *o)
{
	if (o != NULL)
		((release_fn)VT(o, VT_RELEASE))(o);
}

static int mf_available(void)
{
	HMODULE p, o;
	mfstartup_fn startup;

	if (mf.state != 0)
		return mf.state > 0;
	mf.state = -1;
	p = LoadLibraryA("mfplat.dll");
	o = LoadLibraryA("ole32.dll");
	if (p == NULL || o == NULL)
		return 0;
	startup = (mfstartup_fn)GetProcAddress(p, "MFStartup");
	mf.create_type = (mfcreate_fn)GetProcAddress(p, "MFCreateMediaType");
	mf.create_sample = (mfcreate_fn)GetProcAddress(p, "MFCreateSample");
	mf.create_buffer = (mfcreatebuf_fn)GetProcAddress(p,
			"MFCreateMemoryBuffer");
	mf.coinit = (coinit_fn)GetProcAddress(o, "CoInitializeEx");
	mf.cocreate = (cocreate_fn)GetProcAddress(o, "CoCreateInstance");
	if (startup == NULL || mf.create_type == NULL ||
	    mf.create_sample == NULL || mf.create_buffer == NULL ||
	    mf.coinit == NULL || mf.cocreate == NULL)
		return 0;
	if (startup(MF_VERSION_, MFSTARTUP_LITE_) < 0)
		return 0;
	mf.state = 1;
	return 1;
}

/* picks 16-bit PCM from what the decoder offers, two channels or fewer
 * if it can downmix */
static int mf_pick_output(struct mfdec *d)
{
	unsigned long i;
	void *t, *best = NULL;
	unsigned int bits, ch, rate, best_ch = 0;
	guid_t sub;

	for (i = 0; i < 32; i++) {
		if (((mft_avail_fn)VT(d->mft, MFT_GET_OUTPUT_AVAILABLE_TYPE))(
				d->mft, 0, i, &t) < 0)
			break;
		if (((get_guid_fn)VT(t, ATTR_GET_GUID))(t, &G_SUBTYPE, &sub) >= 0 &&
		    memcmp(&sub, &G_FORMAT_PCM, sizeof sub) == 0 &&
		    ((get_u32_fn)VT(t, ATTR_GET_UINT32))(t, &G_BITS_PER_SAMPLE,
				&bits) >= 0 && bits == 16 &&
		    ((get_u32_fn)VT(t, ATTR_GET_UINT32))(t, &G_NUM_CHANNELS,
				&ch) >= 0 && ch >= 1 && ch <= 8 &&
		    (best == NULL || (best_ch > 2 && ch <= 2))) {
			rel(best);
			best = t;
			best_ch = ch;
			continue;
		}
		rel(t);
	}
	if (best == NULL)
		return 0;
	if (((mft_set_type_fn)VT(d->mft, MFT_SET_OUTPUT_TYPE))(d->mft, 0,
			best, 0) < 0 ||
	    ((get_u32_fn)VT(best, ATTR_GET_UINT32))(best, &G_SAMPLES_PER_SECOND,
			&rate) < 0) {
		rel(best);
		return 0;
	}
	d->rate = rate;
	d->ch = (int)best_ch;
	rel(best);
	return 1;
}

static void mf_close(void *p)
{
	struct mfdec *d = p;
	if (d == NULL)
		return;
	rel(d->obuf);
	rel(d->osample);
	rel(d->mft);
	free(d);
}

static void *mf_open(const unsigned char *asc, size_t asc_len,
		unsigned long rate, int channels)
{
	struct mfdec *d;
	void *t = NULL;
	unsigned char ud[12 + 64];
	struct mft_out_info info;
	int ok;

	if (asc_len > 64 || !mf_available())
		return NULL;
	d = calloc(1, sizeof *d);
	if (d == NULL)
		return NULL;
	mf.coinit(NULL, 0); /* COINIT_MULTITHREADED; already set is fine */
	if (mf.cocreate(&G_CLSID_AACDEC, NULL, 1 /* CLSCTX_INPROC_SERVER */,
			&G_IID_TRANSFORM, &d->mft) < 0 || d->mft == NULL) {
		free(d);
		return NULL;
	}
	/* the input: raw AAC with its AudioSpecificConfig after the
	 * HEAACWAVEINFO fields MF_MT_USER_DATA carries */
	memset(ud, 0, 12);
	ud[2] = 0xfe;           /* wAudioProfileLevelIndication: unknown */
	memcpy(ud + 12, asc, asc_len);
	ok = mf.create_type(&t) >= 0 &&
		((set_guid_fn)VT(t, ATTR_SET_GUID))(t, &G_MAJOR_TYPE, &G_TYPE_AUDIO) >= 0 &&
		((set_guid_fn)VT(t, ATTR_SET_GUID))(t, &G_SUBTYPE, &G_FORMAT_AAC) >= 0 &&
		((set_u32_fn)VT(t, ATTR_SET_UINT32))(t, &G_SAMPLES_PER_SECOND,
			(unsigned int)rate) >= 0 &&
		((set_u32_fn)VT(t, ATTR_SET_UINT32))(t, &G_NUM_CHANNELS,
			(unsigned int)(channels > 0 ? channels : 2)) >= 0 &&
		((set_u32_fn)VT(t, ATTR_SET_UINT32))(t, &G_BITS_PER_SAMPLE, 16) >= 0 &&
		((set_u32_fn)VT(t, ATTR_SET_UINT32))(t, &G_AAC_PAYLOAD_TYPE, 0) >= 0 &&
		((set_u32_fn)VT(t, ATTR_SET_UINT32))(t, &G_AAC_PROFILE, 0xfe) >= 0 &&
		((set_blob_fn)VT(t, ATTR_SET_BLOB))(t, &G_USER_DATA, ud,
			(unsigned int)(12 + asc_len)) >= 0 &&
		((mft_set_type_fn)VT(d->mft, MFT_SET_INPUT_TYPE))(d->mft, 0, t, 0) >= 0;
	rel(t);
	if (!ok || !mf_pick_output(d) ||
	    ((mft_info_fn)VT(d->mft, MFT_GET_OUTPUT_STREAM_INFO))(d->mft, 0,
			&info) < 0) {
		mf_close(d);
		return NULL;
	}
	d->provides = (info.flags & MFT_OUTPUT_STREAM_PROVIDES_SAMPLES_) != 0;
	if (!d->provides) {
		d->obuf_size = info.size > 32768 ? info.size : 32768;
		if (mf.create_sample(&d->osample) < 0 ||
		    mf.create_buffer(d->obuf_size, &d->obuf) < 0 ||
		    ((obj_in_fn)VT(d->osample, SAMPLE_ADD_BUFFER))(d->osample,
				d->obuf) < 0) {
			mf_close(d);
			return NULL;
		}
	}
	((mft_msg_fn)VT(d->mft, MFT_PROCESS_MESSAGE))(d->mft,
			MFT_MESSAGE_NOTIFY_BEGIN_STREAMING_, 0);
	((mft_msg_fn)VT(d->mft, MFT_PROCESS_MESSAGE))(d->mft,
			MFT_MESSAGE_NOTIFY_START_OF_STREAM_, 0);
	return d;
}

/* takes what output there is into out; frames written, or -1 */
static long mf_drain(struct mfdec *d, short *out, long max_frames)
{
	long done = 0;

	for (;;) {
		struct mft_out_buf ob;
		unsigned long status = 0, len = 0, maxlen;
		unsigned char *bytes;
		void *buf = NULL;
		long hr, n;

		memset(&ob, 0, sizeof ob);
		if (!d->provides) {
			((set_len_fn)VT(d->obuf, BUF_SET_CURRENT_LENGTH))(d->obuf, 0);
			ob.sample = d->osample;
		}
		hr = ((mft_out_fn)VT(d->mft, MFT_PROCESS_OUTPUT))(d->mft, 0, 1,
				&ob, &status);
		rel(ob.events);
		if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT_)
			break;
		if (hr == MF_E_TRANSFORM_STREAM_CHANGE_) {
			if (!mf_pick_output(d))
				return -1;
			continue;
		}
		if (hr < 0) {
			if (d->provides)
				rel(ob.sample);
			return done > 0 ? done : -1;
		}
		if (((obj_out_fn)VT(ob.sample, SAMPLE_CONVERT_TO_CONTIGUOUS))(
				ob.sample, &buf) >= 0 && buf != NULL) {
			if (((buf_lock_fn)VT(buf, BUF_LOCK))(buf, &bytes, &maxlen,
					&len) >= 0) {
				n = (long)(len / (unsigned long)(d->ch * 2));
				if (n > max_frames - done)
					n = max_frames - done;
				if (n > 0)
					memcpy(out + done * d->ch, bytes,
						(size_t)n * d->ch * 2);
				done += n > 0 ? n : 0;
				((simple_fn)VT(buf, BUF_UNLOCK))(buf);
			}
			rel(buf);
		}
		if (d->provides)
			rel(ob.sample);
	}
	return done;
}

static long mf_decode(void *p, const unsigned char *au, size_t len,
		short *out, long max_frames, unsigned long *rate, int *channels)
{
	struct mfdec *d = p;
	void *buf = NULL, *sample = NULL;
	unsigned char *bytes;
	unsigned long maxlen, cur;
	long hr, done = 0, n;

	if (au == NULL) {
		/* end of stream: the decoder gives up the unit it holds */
		if (!d->draining)
			((mft_msg_fn)VT(d->mft, MFT_PROCESS_MESSAGE))(d->mft,
					MFT_MESSAGE_COMMAND_DRAIN_, 0);
		d->draining = 1;
		*rate = d->rate;
		*channels = d->ch;
		return mf_drain(d, out, max_frames);
	}
	if (mf.create_buffer((unsigned long)len, &buf) < 0)
		return -1;
	if (((buf_lock_fn)VT(buf, BUF_LOCK))(buf, &bytes, &maxlen, &cur) < 0) {
		rel(buf);
		return -1;
	}
	memcpy(bytes, au, len);
	((simple_fn)VT(buf, BUF_UNLOCK))(buf);
	((set_len_fn)VT(buf, BUF_SET_CURRENT_LENGTH))(buf, (unsigned long)len);
	if (mf.create_sample(&sample) < 0 ||
	    ((obj_in_fn)VT(sample, SAMPLE_ADD_BUFFER))(sample, buf) < 0) {
		rel(sample);
		rel(buf);
		return -1;
	}
	hr = ((mft_in_fn)VT(d->mft, MFT_PROCESS_INPUT))(d->mft, 0, sample, 0);
	if (hr == MF_E_NOTACCEPTING_) {
		/* output waiting first */
		n = mf_drain(d, out, max_frames);
		if (n < 0)
			done = -1;
		else
			done = n;
		hr = ((mft_in_fn)VT(d->mft, MFT_PROCESS_INPUT))(d->mft, 0,
				sample, 0);
	}
	rel(sample);
	rel(buf);
	if (done >= 0) {
		n = mf_drain(d, out + done * d->ch, max_frames - done);
		if (n < 0)
			done = done > 0 ? done : -1;
		else
			done += n;
	}
	(void)hr;
	*rate = d->rate;
	*channels = d->ch;
	return done;
}

static void mf_reset(void *p)
{
	struct mfdec *d = p;
	d->draining = 0;
	((mft_msg_fn)VT(d->mft, MFT_PROCESS_MESSAGE))(d->mft,
			MFT_MESSAGE_COMMAND_FLUSH_, 0);
	((mft_msg_fn)VT(d->mft, MFT_PROCESS_MESSAGE))(d->mft,
			MFT_MESSAGE_NOTIFY_START_OF_STREAM_, 0);
}

const struct nsaac_backend nsaac_os_backend = {
	"Media Foundation", mf_available, mf_open, mf_decode, mf_reset,
	mf_close
};

#else

/* an ISO C translation unit may not be empty */
typedef int nsaac_os_win32_unused;

#endif
