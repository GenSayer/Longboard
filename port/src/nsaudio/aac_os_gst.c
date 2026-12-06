/*
 * aac_os_gst.c - AAC through GStreamer, found with dlopen at run time
 * (NetSurf legacy-Windows port; built with NSAUDIO_AAC_OS on anything but
 * Windows, see nsaac.h).
 *
 * Desktop Linux and BSD systems usually have GStreamer and an AAC decoder
 * element for it even where libfaad is not installed: avdec_aac
 * (gst-libav), fdkaacdec (gst-plugins-bad), faad (gst-plugins-bad), or on
 * macOS atdec (AudioToolbox, gst-plugins-bad's applemedia).  Whichever is
 * there is used; nothing is linked, so without GStreamer the program runs
 * the same, only without this backend.  nsaac.c tries the system libfaad
 * (aac_os_unix.c) first, then this.
 *
 * Each decoder is a small pipeline:
 *
 *   appsrc (raw AAC access units, the AudioSpecificConfig as codec_data)
 *     ! <decoder> ! audioconvert
 *     ! audio/x-raw, S16 native endian, interleaved, 1 or 2 channels
 *     ! appsink
 *
 * GStreamer decodes on its own threads, so decode() pushes a unit and
 * collects whatever has come out, waiting only when output falls more than
 * two units behind; the end of the stream (au NULL) sends EOS and collects
 * the rest.  Output is kept in order, which is all nsaac.c's frame
 * counting needs.  reset() builds a new pipeline.
 *
 * Only exported GStreamer 1.x functions are called (no macros that reach
 * into structures), so no GStreamer headers are needed to build this;
 * gst_app_sink_try_pull_sample needs GStreamer 1.10 or later.
 */

#if defined(NSAUDIO_AAC_OS) && !defined(_WIN32)

#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <dlfcn.h>

#include "nsaac.h"

#define GST_STATE_NULL_ 1
#define GST_STATE_PLAYING_ 4
#define GST_MESSAGE_ERROR_ (1 << 1)
#define GST_FLOW_OK_ 0

/* waits for output when it falls behind: 2 s, in nanoseconds */
#define GST_WAIT_NS_ ((ns_uint64)2000000000UL)

static struct {
	int state;              /* 0 not tried, 1 usable, -1 not */
	const char *decoder;    /* element name found */
	int (*init_check)(int *, char ***, void **);
	void *(*factory_find)(const char *);
	void (*object_unref)(void *);
	void *(*parse_launch)(const char *, void **);
	void *(*bin_get_by_name)(void *, const char *);
	int (*set_state)(void *, int);
	void *(*buffer_new_allocate)(void *, size_t, void *);
	size_t (*buffer_fill)(void *, size_t, const void *, size_t);
	size_t (*buffer_get_size)(void *);
	size_t (*buffer_extract)(void *, size_t, void *, size_t);
	void *(*sample_get_buffer)(void *);
	void *(*sample_get_caps)(void *);
	void *(*caps_get_structure)(const void *, unsigned int);
	int (*structure_get_int)(const void *, const char *, int *);
	void (*mini_object_unref)(void *);
	void *(*element_get_bus)(void *);
	void *(*bus_pop_filtered)(void *, int);
	int (*app_src_push_buffer)(void *, void *);
	int (*app_src_end_of_stream)(void *);
	void *(*app_sink_try_pull_sample)(void *, ns_uint64);
	int (*app_sink_is_eos)(void *);
} gs;

struct gstdec {
	char *desc;             /* the pipeline, kept for reset */
	void *pipe, *src, *sink, *bus;
	unsigned long core_rate;
	unsigned long rate;
	int ch;
	unsigned long pushed;   /* access units since the pipeline started */
	unsigned long frames;   /* output frames received since then */
	int eos_sent;
	short *left;            /* received, not yet handed out */
	long left_len, left_cap;
};

static const char *const gst_libs[] = {
	"libgstreamer-1.0.so.0", "libgstreamer-1.0.so",
	"libgstreamer-1.0.0.dylib",
	"/opt/homebrew/lib/libgstreamer-1.0.0.dylib",
	"/usr/local/lib/libgstreamer-1.0.0.dylib",
	"/Library/Frameworks/GStreamer.framework/Libraries/libgstreamer-1.0.0.dylib",
	NULL
};
static const char *const gstapp_libs[] = {
	"libgstapp-1.0.so.0", "libgstapp-1.0.so", "libgstapp-1.0.0.dylib",
	"/opt/homebrew/lib/libgstapp-1.0.0.dylib",
	"/usr/local/lib/libgstapp-1.0.0.dylib",
	"/Library/Frameworks/GStreamer.framework/Libraries/libgstapp-1.0.0.dylib",
	NULL
};
/* in order of preference */
static const char *const gst_decoders[] = {
	"avdec_aac", "fdkaacdec", "faad", "atdec", NULL
};

/* dlsym gives a data pointer; going through a union keeps C89 quiet */
static void (*gsym(void *lib, const char *name))(void)
{
	union { void *p; void (*f)(void); } u;
	u.p = dlsym(lib, name);
	return u.f;
}

static void *gopen(const char *const *names)
{
	void *lib = NULL;
	int i;
	for (i = 0; lib == NULL && names[i] != NULL; i++)
		lib = dlopen(names[i], RTLD_NOW | RTLD_GLOBAL);
	return lib;
}

static int gst_available(void)
{
	void *core, *app, *f;
	int i;

	if (gs.state != 0)
		return gs.state > 0;
	gs.state = -1;
	core = gopen(gst_libs);
	app = core != NULL ? gopen(gstapp_libs) : NULL;
	if (app == NULL) {
		if (core != NULL)
			dlclose(core);
		return 0;
	}
	gs.init_check = (int (*)(int *, char ***, void **))
		gsym(core, "gst_init_check");
	gs.factory_find = (void *(*)(const char *))
		gsym(core, "gst_element_factory_find");
	gs.object_unref = (void (*)(void *))gsym(core, "gst_object_unref");
	gs.parse_launch = (void *(*)(const char *, void **))
		gsym(core, "gst_parse_launch");
	gs.bin_get_by_name = (void *(*)(void *, const char *))
		gsym(core, "gst_bin_get_by_name");
	gs.set_state = (int (*)(void *, int))
		gsym(core, "gst_element_set_state");
	gs.buffer_new_allocate = (void *(*)(void *, size_t, void *))
		gsym(core, "gst_buffer_new_allocate");
	gs.buffer_fill = (size_t (*)(void *, size_t, const void *, size_t))
		gsym(core, "gst_buffer_fill");
	gs.buffer_get_size = (size_t (*)(void *))
		gsym(core, "gst_buffer_get_size");
	gs.buffer_extract = (size_t (*)(void *, size_t, void *, size_t))
		gsym(core, "gst_buffer_extract");
	gs.sample_get_buffer = (void *(*)(void *))
		gsym(core, "gst_sample_get_buffer");
	gs.sample_get_caps = (void *(*)(void *))
		gsym(core, "gst_sample_get_caps");
	gs.caps_get_structure = (void *(*)(const void *, unsigned int))
		gsym(core, "gst_caps_get_structure");
	gs.structure_get_int = (int (*)(const void *, const char *, int *))
		gsym(core, "gst_structure_get_int");
	gs.mini_object_unref = (void (*)(void *))
		gsym(core, "gst_mini_object_unref");
	gs.element_get_bus = (void *(*)(void *))
		gsym(core, "gst_element_get_bus");
	gs.bus_pop_filtered = (void *(*)(void *, int))
		gsym(core, "gst_bus_pop_filtered");
	gs.app_src_push_buffer = (int (*)(void *, void *))
		gsym(app, "gst_app_src_push_buffer");
	gs.app_src_end_of_stream = (int (*)(void *))
		gsym(app, "gst_app_src_end_of_stream");
	gs.app_sink_try_pull_sample = (void *(*)(void *, ns_uint64))
		gsym(app, "gst_app_sink_try_pull_sample");
	gs.app_sink_is_eos = (int (*)(void *))
		gsym(app, "gst_app_sink_is_eos");
	if (gs.init_check == NULL || gs.factory_find == NULL ||
	    gs.object_unref == NULL || gs.parse_launch == NULL ||
	    gs.bin_get_by_name == NULL || gs.set_state == NULL ||
	    gs.buffer_new_allocate == NULL || gs.buffer_fill == NULL ||
	    gs.buffer_get_size == NULL || gs.buffer_extract == NULL ||
	    gs.sample_get_buffer == NULL || gs.sample_get_caps == NULL ||
	    gs.caps_get_structure == NULL || gs.structure_get_int == NULL ||
	    gs.mini_object_unref == NULL || gs.element_get_bus == NULL ||
	    gs.bus_pop_filtered == NULL || gs.app_src_push_buffer == NULL ||
	    gs.app_src_end_of_stream == NULL ||
	    gs.app_sink_try_pull_sample == NULL ||
	    gs.app_sink_is_eos == NULL ||
	    !gs.init_check(NULL, NULL, NULL)) {
		dlclose(app);
		dlclose(core);
		return 0;
	}
	/* an AAC decoder element and audioconvert must be installed */
	for (i = 0; gs.decoder == NULL && gst_decoders[i] != NULL; i++) {
		f = gs.factory_find(gst_decoders[i]);
		if (f != NULL) {
			gs.decoder = gst_decoders[i];
			gs.object_unref(f);
		}
	}
	f = gs.factory_find("audioconvert");
	if (f != NULL)
		gs.object_unref(f);
	if (gs.decoder == NULL || f == NULL)
		return 0;   /* the libraries stay loaded; harmless */
	gs.state = 1;
	return 1;
}

static void gst_teardown(struct gstdec *d)
{
	if (d->pipe != NULL)
		gs.set_state(d->pipe, GST_STATE_NULL_);
	if (d->bus != NULL)
		gs.object_unref(d->bus);
	if (d->src != NULL)
		gs.object_unref(d->src);
	if (d->sink != NULL)
		gs.object_unref(d->sink);
	if (d->pipe != NULL)
		gs.object_unref(d->pipe);
	d->pipe = d->src = d->sink = d->bus = NULL;
	d->pushed = d->frames = 0;
	d->eos_sent = 0;
	d->left_len = 0;
}

static int gst_build(struct gstdec *d)
{
	void *err = NULL;

	d->pipe = gs.parse_launch(d->desc, &err);
	/* a GError, if any, is leaked rather than pull in GLib for it */
	if (d->pipe == NULL)
		return 0;
	d->src = gs.bin_get_by_name(d->pipe, "nssrc");
	d->sink = gs.bin_get_by_name(d->pipe, "nssink");
	d->bus = gs.element_get_bus(d->pipe);
	if (d->src == NULL || d->sink == NULL || d->bus == NULL ||
	    gs.set_state(d->pipe, GST_STATE_PLAYING_) == 0 /* FAILURE */) {
		gst_teardown(d);
		return 0;
	}
	return 1;
}

static void gst_close(void *p)
{
	struct gstdec *d = p;
	if (d == NULL)
		return;
	gst_teardown(d);
	free(d->desc);
	free(d->left);
	free(d);
}

static void *gst_open(const unsigned char *asc, size_t asc_len,
		unsigned long rate, int channels)
{
	static const char hex[] = "0123456789abcdef";
	unsigned short one = 1;
	struct gstdec *d;
	char data[2 * 64 + 1];
	size_t i, n;

	if (asc_len == 0 || asc_len > 64 || !gst_available())
		return NULL;
	for (i = 0; i < asc_len; i++) {
		data[2 * i] = hex[asc[i] >> 4];
		data[2 * i + 1] = hex[asc[i] & 15];
	}
	data[2 * asc_len] = 0;
	d = calloc(1, sizeof *d);
	if (d == NULL)
		return NULL;
	n = 600 + strlen(gs.decoder);
	d->desc = malloc(n);
	if (d->desc == NULL) {
		free(d);
		return NULL;
	}
	sprintf(d->desc, "appsrc name=nssrc format=time "
		"caps=\"audio/mpeg,mpegversion=(int)4,"
		"stream-format=(string)raw,framed=(boolean)true,"
		"rate=(int)%lu,channels=(int)%d,codec_data=(buffer)%s\" "
		"! %s ! audioconvert "
		"! audio/x-raw,format=(string)%s,layout=(string)interleaved,"
		"channels=(int)[1,2] "
		"! appsink name=nssink sync=false",
		rate, channels > 0 ? channels : 2, data, gs.decoder,
		*(unsigned char *)&one ? "S16LE" : "S16BE");
	d->core_rate = rate;
	if (!gst_build(d)) {
		gst_close(d);
		return NULL;
	}
	return d;
}

/* takes one decoded sample into d->left: 1, 0 none within timeout, -1 */
static int gst_pull(struct gstdec *d, ns_uint64 timeout)
{
	void *s, *buf, *caps, *st, *msg;
	size_t size;
	int r = 0, c = 0;
	long frames;

	s = gs.app_sink_try_pull_sample(d->sink, timeout);
	if (s == NULL) {
		msg = gs.bus_pop_filtered(d->bus, GST_MESSAGE_ERROR_);
		if (msg != NULL) {
			gs.mini_object_unref(msg);
			return -1;
		}
		return 0;
	}
	caps = gs.sample_get_caps(s);
	st = caps != NULL ? gs.caps_get_structure(caps, 0) : NULL;
	if (st != NULL && gs.structure_get_int(st, "rate", &r) &&
	    gs.structure_get_int(st, "channels", &c) && r > 0 &&
	    c >= 1 && c <= 2) {
		d->rate = (unsigned long)r;
		d->ch = c;
	}
	buf = gs.sample_get_buffer(s);
	size = buf != NULL ? gs.buffer_get_size(buf) : 0;
	if (d->ch > 0 && size > 0) {
		frames = (long)(size / (2 * (size_t)d->ch));
		if (d->left_len + frames > d->left_cap) {
			long cap = (d->left_len + frames) * 2;
			short *nl = realloc(d->left,
					sizeof(short) * (size_t)cap * 2);
			if (nl == NULL) {
				gs.mini_object_unref(s);
				return -1;
			}
			d->left = nl;
			d->left_cap = cap;
		}
		gs.buffer_extract(buf, 0, d->left + d->left_len * d->ch,
				(size_t)frames * 2 * (size_t)d->ch);
		d->left_len += frames;
		d->frames += (unsigned long)frames;
	}
	gs.mini_object_unref(s);
	return 1;
}

/* hands out up to max_frames from d->left */
static long gst_take(struct gstdec *d, short *out, long max_frames)
{
	long n = d->left_len < max_frames ? d->left_len : max_frames;
	if (n <= 0)
		return 0;
	memcpy(out, d->left, sizeof(short) * (size_t)n * d->ch);
	d->left_len -= n;
	memmove(d->left, d->left + n * d->ch,
			sizeof(short) * (size_t)d->left_len * d->ch);
	return n;
}

static long gst_decode(void *p, const unsigned char *au, size_t len,
		short *out, long max_frames, unsigned long *rate, int *channels)
{
	struct gstdec *d = p;
	void *buf;
	unsigned long unit;
	int r;

	if (d->pipe == NULL)
		return -1;
	if (au == NULL) {
		/* end of stream: everything still inside comes out */
		if (!d->eos_sent) {
			gs.app_src_end_of_stream(d->src);
			d->eos_sent = 1;
		}
		while (d->left_len < max_frames && !gs.app_sink_is_eos(d->sink))
			if ((r = gst_pull(d, GST_WAIT_NS_)) <= 0) {
				if (r < 0 && d->left_len == 0)
					return -1;
				break;
			}
	} else {
		buf = gs.buffer_new_allocate(NULL, len, NULL);
		if (buf == NULL)
			return -1;
		gs.buffer_fill(buf, 0, au, len);
		if (gs.app_src_push_buffer(d->src, buf) != GST_FLOW_OK_)
			return -1;
		d->pushed++;
		/* collect what is ready, and wait if output is more than
		 * two units behind (until the first output, a unit's size is
		 * not known: wait from the third unit on) */
		while ((r = gst_pull(d, 0)) > 0)
			;
		for (;;) {
			int behind;
			if (r < 0)
				return -1;
			if (d->frames == 0) {
				behind = d->pushed > 2;
			} else {
				/* 2048 output frames a unit with SBR (as nsaac.c) */
				unit = d->rate >= d->core_rate * 2 -
					d->core_rate / 8 ? 2048 : 1024;
				behind = d->frames + 2 * unit < d->pushed * unit;
			}
			if (!behind)
				break;
			r = gst_pull(d, GST_WAIT_NS_);
			if (r == 0)
				break;  /* slow, but not broken: go on */
		}
	}
	*rate = d->rate;
	*channels = d->ch;
	return gst_take(d, out, max_frames);
}

static void gst_reset(void *p)
{
	struct gstdec *d = p;
	gst_teardown(d);
	gst_build(d);   /* on failure, decode() reports it */
}

const struct nsaac_backend nsaac_gst_backend = {
	"GStreamer", gst_available, gst_open, gst_decode, gst_reset,
	gst_close
};

#else

typedef int aac_os_gst_unused;

#endif
