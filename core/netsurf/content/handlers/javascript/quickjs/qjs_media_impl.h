/*
 * Audio and video playback for HTMLMediaElement (legacy-Windows port),
 * included at the end of longboard_qjs.c.
 *
 * html5_dom.js fetches the file and hands the bytes to __nsMedia("open"),
 * which opens it with the decoders in lbaudio.dll (port/include/nsaudio.h)
 * or, for a <video>, lbvideo.dll (port/include/nsvideo.h); each is loaded
 * the first time, or linked in with NS_STATIC_CODECS and on other
 * platforms.  The sound plays through the front end's audio output
 * (javascript/media.h).  A video's frames are decoded here on the core's
 * scheduler, against the sound's clock (or the wall clock when there is
 * no sound), and handed to redraw.c (html/media_ui.h).  The element's
 * state, events and the rest of the API are in html5_dom.js, which polls
 * "time" and "ended" while playing.
 *
 *   __nsMedia("formats")        -> (1 << format) bits that can play now:
 *                                  NSAUDIO_* (AAC only with a backend, all
 *                                  only with an audio output) and
 *                                  NSVIDEO_*; or 0
 *   __nsMedia("open", buffer[, element])
 *                               -> id > 0, or -1 no decoders, -2 not a
 *                                  file it can decode, -3 out of memory.
 *                                  A <video> element tries nsvideo first.
 *   __nsMedia("info", id)       -> [duration s, rate, channels, format,
 *                                  video width, height (0: no video),
 *                                  video format]
 *   __nsMedia("probe", head, tail, size)
 *                               -> [0, format, duration s (0 unknown)],
 *                                  [1] to be called again with the file's
 *                                  end as tail (an ArrayBuffer; head and
 *                                  tail of a Range fetch, size the whole
 *                                  file's or 0), [-1] can't probe (no
 *                                  decoders, or a DLL without it), [-2]
 *                                  not a format it knows
 *   __nsMedia("vprobe", head, tail, size, element)
 *                               -> the same for a <video> (nsvideo_probe):
 *                                  [0, format, duration s, width,
 *                                  height]; the element's box then has
 *                                  its natural size before any frame
 *   __nsMedia("play", id)       -> false if there is no audio output
 *   __nsMedia("pause", id)
 *   __nsMedia("seek", id, s)    -> false if the decoder could not seek
 *   __nsMedia("time", id)       -> position in seconds
 *   __nsMedia("ended", id)      -> true once the end has been heard
 *   __nsMedia("volume", id, v)  -> v from 0 to 1 (0 for muted)
 *   __nsMedia("close", id)
 */

#include "javascript/media.h"
#include "nsaudio.h"
#include "nsvideo.h"
#include "nsdll.h"
#include "html/media_ui.h"
#include "netsurf/bitmap.h"
#include "desktop/bitmap.h"

const struct ns_audio_out_table *ns_audio_out = NULL;

#if defined(NS_STATIC_CODECS) || !defined(_WIN32)
#define med_formats nsaudio_formats
#define med_open nsaudio_open
#define med_info nsaudio_get_info
#define med_read nsaudio_read
#define med_seek nsaudio_seek
#define med_close nsaudio_close
#define med_probe nsaudio_probe
#define med_ensure() true
#else
static nsaudio_formats_fn med_formats;
static nsaudio_open_fn med_open;
static nsaudio_get_info_fn med_info;
static nsaudio_read_fn med_read;
static nsaudio_seek_fn med_seek;
static nsaudio_close_fn med_close;
static nsaudio_probe_fn med_probe; /* optional: NULL in older DLLs */
static int med_state; /* 0 not loaded yet, 1 loaded, -1 failed */

/* lbaudio.dll is loaded the first time a page opens a file, and stays */
static bool med_ensure(void)
{
	void *dll;
	nsaudio_version_fn version;

	if (med_state != 0)
		return med_state > 0;
	med_state = -1;
	if (!nsdll_present("lbaudio.dll"))
		return false;
	dll = nsdll_load("lbaudio.dll");
	if (dll == NULL)
		return false;
	version = (nsaudio_version_fn)nsdll_sym(dll, "nsaudio_version");
	med_formats = (nsaudio_formats_fn)nsdll_sym(dll, "nsaudio_formats");
	med_open = (nsaudio_open_fn)nsdll_sym(dll, "nsaudio_open");
	med_info = (nsaudio_get_info_fn)nsdll_sym(dll, "nsaudio_get_info");
	med_read = (nsaudio_read_fn)nsdll_sym(dll, "nsaudio_read");
	med_seek = (nsaudio_seek_fn)nsdll_sym(dll, "nsaudio_seek");
	med_close = (nsaudio_close_fn)nsdll_sym(dll, "nsaudio_close");
	med_probe = (nsaudio_probe_fn)nsdll_sym(dll, "nsaudio_probe");
	if (version == NULL || version() != NSAUDIO_ABI_VERSION ||
	    med_formats == NULL || med_open == NULL || med_info == NULL || med_read == NULL ||
	    med_seek == NULL || med_close == NULL) {
		nsdll_unload(dll);
		return false;
	}
	med_state = 1;
	return true;
}
#endif

#if defined(NS_STATIC_CODECS) || !defined(_WIN32)
#define vid_formats nsvideo_formats
#define vid_open nsvideo_open
#define vid_info nsvideo_get_info
#define vid_next nsvideo_next_frame
#define vid_pixels nsvideo_frame_pixels
#define vid_read nsvideo_read_audio
#define vid_seek nsvideo_seek
#define vid_seek_audio nsvideo_seek_audio
#define vid_close nsvideo_close
#define vid_probe nsvideo_probe
#define vid_ensure() true
#else
static nsvideo_formats_fn vid_formats;
static nsvideo_open_fn vid_open;
static nsvideo_get_info_fn vid_info;
static nsvideo_next_frame_fn vid_next;
static nsvideo_frame_pixels_fn vid_pixels;
static nsvideo_read_audio_fn vid_read;
static nsvideo_seek_fn vid_seek;
static nsvideo_seek_audio_fn vid_seek_audio;
static nsvideo_close_fn vid_close;
static nsvideo_probe_fn vid_probe;   /* optional: a later export */
static int vid_state; /* 0 not loaded yet, 1 loaded, -1 failed */

/* lbvideo.dll likewise, the first time a page asks about video */
static bool vid_ensure(void)
{
	void *dll;
	nsvideo_version_fn version;

	if (vid_state != 0)
		return vid_state > 0;
	vid_state = -1;
	if (!nsdll_present("lbvideo.dll"))
		return false;
	dll = nsdll_load("lbvideo.dll");
	if (dll == NULL)
		return false;
	version = (nsvideo_version_fn)nsdll_sym(dll, "nsvideo_version");
	vid_formats = (nsvideo_formats_fn)nsdll_sym(dll, "nsvideo_formats");
	vid_open = (nsvideo_open_fn)nsdll_sym(dll, "nsvideo_open");
	vid_info = (nsvideo_get_info_fn)nsdll_sym(dll, "nsvideo_get_info");
	vid_next = (nsvideo_next_frame_fn)nsdll_sym(dll, "nsvideo_next_frame");
	vid_pixels = (nsvideo_frame_pixels_fn)nsdll_sym(dll,
			"nsvideo_frame_pixels");
	vid_read = (nsvideo_read_audio_fn)nsdll_sym(dll, "nsvideo_read_audio");
	vid_seek = (nsvideo_seek_fn)nsdll_sym(dll, "nsvideo_seek");
	vid_seek_audio = (nsvideo_seek_audio_fn)nsdll_sym(dll,
			"nsvideo_seek_audio");
	vid_close = (nsvideo_close_fn)nsdll_sym(dll, "nsvideo_close");
	vid_probe = (nsvideo_probe_fn)nsdll_sym(dll, "nsvideo_probe");
	if (version == NULL || version() != NSVIDEO_ABI_VERSION ||
	    vid_formats == NULL || vid_open == NULL || vid_info == NULL ||
	    vid_next == NULL || vid_pixels == NULL || vid_read == NULL ||
	    vid_seek == NULL || vid_seek_audio == NULL || vid_close == NULL) {
		nsdll_unload(dll);
		return false;
	}
	vid_state = 1;
	return true;
}
#endif

/* exported in javascript/media.h */
int ns_media_formats_built(void)
{
	int f = 0;

	if (med_ensure())
		f |= med_formats();
	if (vid_ensure())
		f |= vid_formats();
	return f;
}

#define MED_MAX 16

/* the (1 << format) bits the user leaves on: the enable_media and
 * media_codecs_off options (the Media page of the Options dialog) */
static int med_allowed(void)
{
	return nsoption_bool(enable_media) ?
		~nsoption_int(media_codecs_off) : 0;
}

struct qjs_med {
	int id;			/* 0: free slot */
	JSContext *ctx;
	void *stream;		/* nsaudio; for a video, its sound when
				 * nsvideo can't decode it, else NULL */
	void *out;		/* ns_audio_out stream, opened at first play */
	nsaudio_info info;	/* for a video, its sound's (rate 0: none) */
	unsigned long base;	/* stream frame where out's played() starts */
	volatile int vol;	/* 0..256 */
	volatile int eof;	/* the decoder has given its last frame */
	/* video (nsvideo) */
	void *vid;
	nsvideo_info vinfo;
	dom_node *node;		/* the <video> (referenced) */
	struct bitmap *bm;	/* the frame shown */
	int vpend;		/* a frame decoded, not yet due */
	double vpts;		/* its time */
	int vend;		/* no more frames */
	int playing;
	double wbase;		/* wall clock: position when wt0 was taken */
	double wt0;		/* ms */
};

static struct qjs_med s_med[MED_MAX];
static int s_med_next = 1;

/* the output thread wants more; out's lock is held */
static long qjs_med_fill(void *pw, short *buf, long frames)
{
	struct qjs_med *m = pw;
	long got = 0, n, i;
	int vol = m->vol;

	while (got < frames && !m->eof) {
		if (m->vid != NULL && m->stream == NULL)
			n = vid_read(m->vid, buf + got * m->info.channels,
					frames - got);
		else
			n = med_read(m->stream, buf + got * m->info.channels,
					frames - got);
		if (n <= 0) {
			m->eof = 1;
			break;
		}
		got += n;
	}
	if (vol < 256) {
		n = got * m->info.channels;
		for (i = 0; i < n; i++)
			buf[i] = (short)(((long)buf[i] * vol) >> 8);
	}
	return got;
}

static struct qjs_med *qjs_med_get(JSContext *ctx, int argc,
		JSValueConst *argv)
{
	int id, i;

	if (argc < 2 || JS_ToInt32(ctx, &id, argv[1]) != 0 || id <= 0)
		return NULL;
	for (i = 0; i < MED_MAX; i++)
		if (s_med[i].id == id && s_med[i].ctx == ctx)
			return &s_med[i];
	return NULL;
}

static void vid_tick(void *p);

static void qjs_med_free(struct qjs_med *m)
{
	if (m->out != NULL)
		ns_audio_out->close(m->out);
	if (m->stream != NULL)
		med_close(m->stream);
	if (m->vid != NULL) {
		macos9_schedule(-1, vid_tick, m);
		vid_close(m->vid);
	}
	if (m->node != NULL) {
		html_media_video_forget(m->node);
		dom_node_unref(m->node);
	}
	if (m->bm != NULL)
		guit->bitmap->destroy(m->bm);
	memset(m, 0, sizeof *m);
}

static unsigned long qjs_med_pos(struct qjs_med *m)
{
	unsigned long p = m->base;
	if (m->out != NULL)
		p += ns_audio_out->played(m->out);
	if (m->info.frames != 0 && p > m->info.frames)
		p = m->info.frames;
	return p;
}

/* asks for the redraw of an <audio controls> or <video> box, as
 * cv_redraw_cb does; or, with relayout, for the box tree to be rebuilt
 * (the video's size is new) */
static void med_redraw(dom_node *n, bool relayout)
{
	struct box *box = NULL;
	html_content *htmlc = NULL;
	dom_document *doc = NULL;

	if (dom_node_get_user_data(n, corestring_dom___ns_key_box_node_data,
			(void **) &box) == DOM_NO_ERR && box != NULL &&
			dom_node_get_owner_document(n, &doc) == DOM_NO_ERR &&
			doc != NULL) {
		if (dom_node_get_user_data(doc,
				corestring_dom___ns_key_html_content_data,
				(void **) &htmlc) == DOM_NO_ERR && htmlc != NULL &&
				macos9_content_is_live(&htmlc->base)) {
			if (relayout)
				html_reconvert_mark(htmlc);
			else
				html__redraw_a_box(htmlc, box);
		}
	}
	if (doc != NULL)
		dom_node_unref(doc);
}

static void med_ui_redraw(dom_node *n)
{
	med_redraw(n, false);
}

/* ---- video ---- */

/* the position: the sound's while it plays, else the wall clock's */
static double vid_time(struct qjs_med *m)
{
	double t;

	if (m->out != NULL)
		return (double)qjs_med_pos(m) / (double)m->info.rate;
	t = m->wbase;
	if (m->playing)
		t += (macsurf_monotonic_ms() - m->wt0) / 1000.0;
	if (m->vinfo.duration > 0 && t > m->vinfo.duration)
		t = m->vinfo.duration;
	return t;
}

/* the frame just decoded into m->bm, and the box redrawn */
static void vid_show(struct qjs_med *m)
{
	unsigned char *buf;
	size_t stride;
	int w = m->vinfo.width, h = m->vinfo.height, x, y;
	bool bgra = bitmap_layout.b == 0 && bitmap_layout.g == 1 &&
		bitmap_layout.r == 2 && bitmap_layout.a == 3;
	bool rgba = bitmap_layout.r == 0 && bitmap_layout.g == 1 &&
		bitmap_layout.b == 2 && bitmap_layout.a == 3;

	if (m->bm == NULL) {
		m->bm = guit->bitmap->create(w, h, BITMAP_OPAQUE);
		if (m->bm == NULL)
			return;
	}
	buf = guit->bitmap->get_buffer(m->bm);
	stride = guit->bitmap->get_rowstride(m->bm);
	if (buf == NULL)
		return;
	if (vid_pixels(m->vid, buf, (long)stride, bgra ? NSVIDEO_BGRA :
			NSVIDEO_RGBA) != NSVIDEO_OK)
		return;
	if (!bgra && !rgba) {
		/* another byte order: from RGBA */
		for (y = 0; y < h; y++) {
			unsigned char *p = buf + (size_t)y * stride;
			for (x = 0; x < w; x++, p += 4) {
				unsigned char r = p[0], g = p[1], b = p[2];
				p[bitmap_layout.r] = r;
				p[bitmap_layout.g] = g;
				p[bitmap_layout.b] = b;
				p[bitmap_layout.a] = 255;
			}
		}
	}
	guit->bitmap->set_opaque(m->bm, true);
	guit->bitmap->modified(m->bm);
	if (m->node != NULL)
		med_redraw(m->node, html_media_video_set(m->node,
				m->vinfo.display_width, m->vinfo.display_height,
				m->bm));
}

/*
 * Shows the frame due now, dropping any that are late, then waits for the
 * next.  Runs on the core's scheduler while the video plays.
 */
static void vid_tick(void *p)
{
	struct qjs_med *m = p;
	double t, pts, wait;
	int i;

	if (m->id == 0 || m->vid == NULL || !m->playing)
		return;
	t = vid_time(m);
	for (i = 0; i < 16; i++) {
		if (!m->vpend) {
			if (vid_next(m->vid, &pts) != 1) {
				m->vend = 1;
				break;
			}
			m->vpend = 1;
			m->vpts = pts;
		}
		if (m->vpts > t + 0.005)
			break;
		/* due: skipped if the one after it is due too */
		m->vpend = 0;
		if (i < 15 && m->vinfo.fps > 0 &&
		    m->vpts + 1.0 / m->vinfo.fps <= t)
			continue;
		vid_show(m);
		break;
	}
	if (m->vend && !m->vpend)
		return;         /* "ended" says when the sound is done too */
	wait = m->vpend ? (m->vpts - t) * 1000.0 :
		(m->vinfo.fps > 0 ? 1000.0 / m->vinfo.fps : 40.0);
	if (wait < 5)
		wait = 5;
	if (wait > 100)
		wait = 100;
	macos9_schedule((int)wait, vid_tick, m);
}

/* after an open or a seek: the first frame there, shown at once */
static void vid_first(struct qjs_med *m)
{
	double pts;

	m->vpend = 0;
	m->vend = 0;
	if (vid_next(m->vid, &pts) == 1)
		vid_show(m);
	else
		m->vend = 1;
}

/* opens buf as a video for element n: the slot filled, or an error as
 * "open" returns it */
static int vid_open_slot(struct qjs_med *m, uint8_t *data, size_t len,
		dom_node *n)
{
	int err = 0;

	m->vid = vid_open(data, len, NSVIDEO_ALL | (NSAUDIO_ALL &
			(ns_audio_out != NULL ? ~0 : 0)) & med_allowed(), &err);
	if (m->vid == NULL || vid_info(m->vid, &m->vinfo) != NSVIDEO_OK) {
		if (m->vid != NULL)
			vid_close(m->vid);
		m->vid = NULL;
		return err == NSVIDEO_ERR_NOMEM ? -3 : -2;
	}
	memset(&m->info, 0, sizeof m->info);
	if (m->vinfo.audio_format != 0 && m->vinfo.rate > 0) {
		m->info.rate = m->vinfo.rate;
		m->info.channels = m->vinfo.channels;
		m->info.source_channels = m->vinfo.channels;
		m->info.format = m->vinfo.audio_format;
		m->info.frames = (unsigned long)(m->vinfo.duration *
				(double)m->vinfo.rate);
	} else if (len > 8 && memcmp(data + 4, "ftyp", 4) == 0 &&
		   ns_audio_out != NULL && med_ensure()) {
		/* an MP4 sound track nsvideo has no decoder for (AAC, in
		 * builds whose lbaudio.dll has one): nsaudio reads the same
		 * bytes for it, and m->stream feeds the output instead.  MP4
		 * only: nsaudio could take a silent MPEG or WebM file's bytes
		 * for MP3 frames */
		int aerr = 0;
		m->stream = med_open(data, len, NSAUDIO_ALL & med_allowed(),
				&aerr);
		if (m->stream != NULL && (med_info(m->stream, &m->info) !=
				NSAUDIO_OK || m->info.rate == 0 ||
				m->info.channels < 1)) {
			med_close(m->stream);
			m->stream = NULL;
			memset(&m->info, 0, sizeof m->info);
		}
	}
	m->node = n;
	dom_node_ref(n);
	vid_first(m);
	return 0;
}

static JSValue qjs_media(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv)
{
	const char *op;
	struct qjs_med *m;
	JSValue r = JS_UNDEFINED;
	double d;

	(void) this_val;
	if (argc < 1 || (op = JS_ToCString(ctx, argv[0])) == NULL)
		return JS_UNDEFINED;

	if (strcmp(op, "ui") == 0) {
		/* ("ui", element, playing, time, duration, error, muted,
		 * volume): the state for the element's controls
		 * (html/media_ui.h) */
		dom_node *n = argc > 1 ? qjs_get_node(argv[1]) : NULL;
		double cur = 0, dur = 0, vol = 1;

		if (n != NULL) {
			if (argc > 3)
				JS_ToFloat64(ctx, &cur, argv[3]);
			if (argc > 4)
				JS_ToFloat64(ctx, &dur, argv[4]);
			if (argc > 7)
				JS_ToFloat64(ctx, &vol, argv[7]);
			html_media_ui_set(n, (bool)(argc > 2 &&
					JS_ToBool(ctx, argv[2]) > 0), cur, dur,
					(bool)(argc > 5 &&
					JS_ToBool(ctx, argv[5]) > 0),
					(bool)(argc > 6 &&
					JS_ToBool(ctx, argv[6]) > 0), vol);
			med_ui_redraw(n);
		}
	} else if (strcmp(op, "formats") == 0) {
		int f = ns_audio_out != NULL && med_ensure() ? med_formats() : 0;
		if (vid_ensure())
			f |= vid_formats();
		r = JS_NewInt32(ctx, f & med_allowed());
	} else if (strcmp(op, "open") == 0) {
		size_t len = 0;
		uint8_t *data = argc > 1 ?
			JS_GetArrayBuffer(ctx, &len, argv[1]) : NULL;
		dom_node *n = argc > 2 ? qjs_get_node(argv[2]) : NULL;
		dom_html_element_type tag = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
		int i, err = 0, ve = -1;
		bool video;

		if (n != NULL && dom_html_element_get_tag_type(
				(dom_html_element *) n, &tag) != DOM_NO_ERR)
			tag = DOM_HTML_ELEMENT_TYPE__UNKNOWN;
		video = tag == DOM_HTML_ELEMENT_TYPE_VIDEO && vid_ensure();
		for (i = 0; i < MED_MAX && s_med[i].id != 0; i++)
			;
		m = i < MED_MAX ? &s_med[i] : NULL;
		if (data == NULL) {
			JS_FreeValue(ctx, JS_GetException(ctx));
			r = JS_NewInt32(ctx, -2);
		} else if (m == NULL) {
			r = JS_NewInt32(ctx, -3);
		} else if (video && (ve = vid_open_slot(m, data, len, n)) == 0) {
			/* a video (its sound, if any, through vid_read) */
			m->id = s_med_next++;
			if (s_med_next > 0x3fffffff)
				s_med_next = 1;
			m->ctx = ctx;
			m->vol = 256;
			r = JS_NewInt32(ctx, m->id);
		} else if (!med_ensure()) {
			/* a <video> nsvideo can't open may be only sound */
			r = JS_NewInt32(ctx, ve == -3 ? -3 : video ? -2 : -1);
		} else {
			m->stream = med_open(data, len,
					NSAUDIO_ALL & med_allowed(), &err);
			if (m->stream == NULL ||
			    med_info(m->stream, &m->info) != NSAUDIO_OK ||
			    m->info.rate == 0 || m->info.channels < 1) {
				if (m->stream != NULL)
					med_close(m->stream);
				memset(m, 0, sizeof *m);
				r = JS_NewInt32(ctx,
					err == NSAUDIO_ERR_NOMEM ? -3 : -2);
			} else {
				m->id = s_med_next++;
				if (s_med_next > 0x3fffffff)
					s_med_next = 1;
				m->ctx = ctx;
				m->vol = 256;
				r = JS_NewInt32(ctx, m->id);
			}
		}
	} else if (strcmp(op, "probe") == 0) {
		/* nsaudio_probe: the length from the headers, for the
		 * metadata preload of <audio controls> (html5_dom.js) */
		size_t hlen = 0, tlen = 0;
		uint8_t *head = argc > 1 ?
			JS_GetArrayBuffer(ctx, &hlen, argv[1]) : NULL;
		uint8_t *tail = NULL;
		double total = 0, sec = 0;
		int fmt = 0, res = -1;

		if (head == NULL)
			JS_FreeValue(ctx, JS_GetException(ctx));
		if (argc > 2 && JS_IsObject(argv[2])) {
			tail = JS_GetArrayBuffer(ctx, &tlen, argv[2]);
			if (tail == NULL)
				JS_FreeValue(ctx, JS_GetException(ctx));
		}
		if (argc > 3)
			JS_ToFloat64(ctx, &total, argv[3]);
		if (total < 0 || total > 4294967295.0 || total != total)
			total = 0;
		if (head == NULL) {
			res = -2;
		} else if (med_ensure() && med_probe != NULL) {
			res = med_probe(head, hlen, tail, tlen,
					(unsigned long)total, &fmt, &sec);
			res = res == NSAUDIO_OK ? 0 :
				res == NSAUDIO_PROBE_TAIL ? 1 : -2;
		}
		r = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, r, 0, JS_NewInt32(ctx, res));
		JS_SetPropertyUint32(ctx, r, 1, JS_NewInt32(ctx, fmt));
		JS_SetPropertyUint32(ctx, r, 2, JS_NewFloat64(ctx, sec));
	} else if (strcmp(op, "vprobe") == 0) {
		/* nsvideo_probe, for a <video>'s metadata preload */
		size_t hlen = 0, tlen = 0;
		uint8_t *head = argc > 1 ?
			JS_GetArrayBuffer(ctx, &hlen, argv[1]) : NULL;
		uint8_t *tail = NULL;
		double total = 0;
		nsvideo_info vi;
		int res = -1;

		memset(&vi, 0, sizeof vi);
		if (head == NULL)
			JS_FreeValue(ctx, JS_GetException(ctx));
		if (argc > 2 && JS_IsObject(argv[2])) {
			tail = JS_GetArrayBuffer(ctx, &tlen, argv[2]);
			if (tail == NULL)
				JS_FreeValue(ctx, JS_GetException(ctx));
		}
		if (argc > 3)
			JS_ToFloat64(ctx, &total, argv[3]);
		if (total < 0 || total > 4294967295.0 || total != total)
			total = 0;
		if (head == NULL) {
			res = -2;
		} else if (vid_ensure() && vid_probe != NULL) {
			res = vid_probe(head, hlen, tail, tlen, (size_t)total,
					NSVIDEO_ALL & med_allowed(), &vi);
			res = res == NSVIDEO_OK ? 0 :
				res == NSVIDEO_PROBE_TAIL ? 1 :
				res == NSVIDEO_ERR_FORMAT ? -2 : -1;
		}
		if (res == 0 && argc > 4) {
			dom_node *n = qjs_get_node(argv[4]);
			if (n != NULL)
				med_redraw(n, html_media_video_set(n,
						vi.display_width,
						vi.display_height, NULL));
		}
		r = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, r, 0, JS_NewInt32(ctx, res));
		JS_SetPropertyUint32(ctx, r, 1, JS_NewInt32(ctx, vi.format));
		JS_SetPropertyUint32(ctx, r, 2, JS_NewFloat64(ctx, vi.duration));
		JS_SetPropertyUint32(ctx, r, 3, JS_NewInt32(ctx,
				vi.display_width));
		JS_SetPropertyUint32(ctx, r, 4, JS_NewInt32(ctx,
				vi.display_height));
	} else if ((m = qjs_med_get(ctx, argc, argv)) == NULL) {
		r = JS_UNDEFINED;
	} else if (strcmp(op, "info") == 0) {
		r = JS_NewArray(ctx);
		JS_SetPropertyUint32(ctx, r, 0, JS_NewFloat64(ctx,
			m->vid != NULL ? m->vinfo.duration :
			m->info.frames != 0 ?
			(double)m->info.frames / (double)m->info.rate : 0.0));
		JS_SetPropertyUint32(ctx, r, 1,
			JS_NewInt32(ctx, (int)m->info.rate));
		JS_SetPropertyUint32(ctx, r, 2,
			JS_NewInt32(ctx, m->info.source_channels));
		JS_SetPropertyUint32(ctx, r, 3,
			JS_NewInt32(ctx, m->info.format));
		JS_SetPropertyUint32(ctx, r, 4, JS_NewInt32(ctx,
			m->vid != NULL ? m->vinfo.display_width : 0));
		JS_SetPropertyUint32(ctx, r, 5, JS_NewInt32(ctx,
			m->vid != NULL ? m->vinfo.display_height : 0));
		JS_SetPropertyUint32(ctx, r, 6, JS_NewInt32(ctx,
			m->vid != NULL ? m->vinfo.format : 0));
	} else if (strcmp(op, "play") == 0) {
		if (m->out == NULL && ns_audio_out != NULL && m->info.rate > 0) {
			m->out = ns_audio_out->open(m->info.rate,
					m->info.channels, qjs_med_fill, m);
		}
		if (m->out != NULL)
			ns_audio_out->pause(m->out, false);
		if (m->vid != NULL && !m->playing) {
			/* a video plays without sound too: the wall clock */
			m->playing = 1;
			m->wt0 = macsurf_monotonic_ms();
			macos9_schedule(0, vid_tick, m);
		}
		r = JS_NewBool(ctx, m->out != NULL || m->vid != NULL);
	} else if (strcmp(op, "pause") == 0) {
		if (m->out != NULL)
			ns_audio_out->pause(m->out, true);
		if (m->vid != NULL && m->playing) {
			m->wbase = vid_time(m);
			m->playing = 0;
			macos9_schedule(-1, vid_tick, m);
		}
	} else if (strcmp(op, "seek") == 0) {
		unsigned long f;
		int ok;

		if (argc < 3 || JS_ToFloat64(ctx, &d, argv[2]) != 0 || !(d >= 0))
			d = 0;
		if (m->vid != NULL && m->vinfo.duration > 0 &&
		    d > m->vinfo.duration)
			d = m->vinfo.duration;
		f = (unsigned long)(d * (double)m->info.rate);
		if (m->info.frames != 0 && f > m->info.frames)
			f = m->info.frames;
		if (m->out != NULL)
			ns_audio_out->lock(m->out);
		if (m->vid != NULL && m->stream == NULL)
			ok = m->info.rate == 0 ||
				vid_seek_audio(m->vid, d) == NSVIDEO_OK;
		else
			ok = med_seek(m->stream, f) == NSAUDIO_OK;
		if (ok) {
			m->base = f;
			m->eof = 0;
			if (m->out != NULL)
				ns_audio_out->flush(m->out);
		}
		if (m->out != NULL)
			ns_audio_out->unlock(m->out);
		if (m->vid != NULL) {
			/* the frame there now, playing or not */
			ok = ok && vid_seek(m->vid, d) == NSVIDEO_OK;
			m->wbase = d;
			m->wt0 = macsurf_monotonic_ms();
			vid_first(m);
			if (m->playing)
				macos9_schedule(0, vid_tick, m);
		}
		r = JS_NewBool(ctx, ok);
	} else if (strcmp(op, "time") == 0) {
		r = JS_NewFloat64(ctx, m->vid != NULL ? vid_time(m) :
			(double)qjs_med_pos(m) / (double)m->info.rate);
	} else if (strcmp(op, "ended") == 0) {
		/* the sound heard to its end (if it is playing), and for a
		 * video the last frame shown and its time passed */
		bool done = m->eof && (m->out == NULL ||
				ns_audio_out->drained(m->out));
		if (m->vid != NULL)
			done = (m->out == NULL || done) && m->vend &&
				!m->vpend && (m->out != NULL ||
				m->vinfo.duration <= 0 ||
				vid_time(m) >= m->vinfo.duration - 0.05);
		r = JS_NewBool(ctx, done);
	} else if (strcmp(op, "volume") == 0) {
		if (argc < 3 || JS_ToFloat64(ctx, &d, argv[2]) != 0 || !(d >= 0))
			d = 0;
		if (d > 1)
			d = 1;
		m->vol = (int)(d * 256.0 + 0.5);
	} else if (strcmp(op, "close") == 0) {
		qjs_med_free(m);
	}
	JS_FreeCString(ctx, op);
	return r;
}

static void qjs_media_install(JSContext *ctx, JSValue global)
{
	qjs_set_func(ctx, global, "__nsMedia", qjs_media, 3);
}

/* the page context is going: stop and free its streams */
static void qjs_media_flush(JSContext *ctx)
{
	int i;
	for (i = 0; i < MED_MAX; i++)
		if (s_med[i].id != 0 && s_med[i].ctx == ctx)
			qjs_med_free(&s_med[i]);
}
