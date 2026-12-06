/*
 * The 2D canvas for script (legacy-Windows port), included at the end of
 * longboard_qjs.c.  html/canvas2d.c draws; these are its natives, one
 * function with a magic number per operation, in a global __cv object that
 * html5_dom.js's CanvasRenderingContext2D, Path2D, CanvasGradient,
 * CanvasPattern and ImageData take and remove.  The JS side keeps what a
 * script reads back (fillStyle and so on) and checks arguments; offsets
 * and sizes arrive as numbers.  Handles are small objects of four classes
 * whose finalizers drop what they hold: a canvas element (referenced), a
 * gradient, a pattern, a Path2D.  A canvas that changed is redrawn shortly
 * after (canvas2d_bitmap brings its bitmap up to date when it is drawn).
 */

#include "html/canvas2d.h"
#include "netsurf/content.h"
#include "netsurf/misc.h"
#include "netsurf/bitmap.h"
#include "desktop/bitmap.h"
#include "desktop/gui_internal.h"

struct bitmap *qjs_port_img_bitmap(dom_node *node);

static JSClassID s_cv_cls[4];	/* canvas, gradient, pattern, path */

static void cv_fin_canvas(JSRuntime *rt, JSValue v)
{
	dom_node *n = JS_GetOpaque(v, s_cv_cls[0]);
	(void) rt;
	if (n != NULL) dom_node_unref(n);
}
static void cv_fin_grad(JSRuntime *rt, JSValue v)
{
	(void) rt;
	cv_grad_unref(JS_GetOpaque(v, s_cv_cls[1]));
}
static void cv_fin_pat(JSRuntime *rt, JSValue v)
{
	(void) rt;
	cv_pattern_unref(JS_GetOpaque(v, s_cv_cls[2]));
}
static void cv_fin_path(JSRuntime *rt, JSValue v)
{
	(void) rt;
	cv_path_free(JS_GetOpaque(v, s_cv_cls[3]));
}

static JSValue cv_wrap(JSContext *ctx, int k, void *p)
{
	JSValue o;
	if (p == NULL)
		return JS_NULL;
	o = JS_NewObjectClass(ctx, (int) s_cv_cls[k]);
	if (JS_IsException(o))
		return o;
	JS_SetOpaque(o, p);
	return o;
}

/* ---- redrawing changed canvases ---- */

#define CV_DIRTY_MAX 16
static dom_node *s_cv_dirty[CV_DIRTY_MAX];
static int s_cv_ndirty = 0;
static bool s_cv_sched = false;

static void cv_redraw_cb(void *p)
{
	int i;
	(void) p;
	s_cv_sched = false;
	for (i = 0; i < s_cv_ndirty; i++) {
		dom_node *n = s_cv_dirty[i];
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
					macos9_content_is_live(&htmlc->base))
				html__redraw_a_box(htmlc, box);
		}
		if (doc != NULL)
			dom_node_unref(doc);
		dom_node_unref(n);
	}
	s_cv_ndirty = 0;
}

static void cv_touch(struct canvas2d *c, dom_node *n)
{
	int i;
	if (!canvas2d_take_dirty(c))
		return;
	for (i = 0; i < s_cv_ndirty; i++)
		if (s_cv_dirty[i] == n)
			return;
	if (s_cv_ndirty < CV_DIRTY_MAX)
		s_cv_dirty[s_cv_ndirty++] = dom_node_ref(n);
	if (!s_cv_sched) {
		s_cv_sched = true;
		(void) guit->misc->schedule(15, cv_redraw_cb, NULL);
	}
}

/* ---- image sources ---- */

static bool cv_tag_is(dom_node *n, const char *tag)
{
	dom_string *name = NULL;
	bool r = false;
	if (dom_node_get_node_name(n, &name) == DOM_NO_ERR && name != NULL) {
		r = strcasecmp(dom_string_data(name), tag) == 0;
		dom_string_unref(name);
	}
	return r;
}

static struct bitmap *cv_img_bitmap(dom_node *n)
{
	struct box *box = NULL;
	struct bitmap *bm = NULL;
	if (dom_node_get_user_data(n, corestring_dom___ns_key_box_node_data,
			(void **) &box) == DOM_NO_ERR && box != NULL &&
			box->object != NULL)
		bm = content_get_bitmap(box->object);
	if (bm == NULL)
		bm = qjs_port_img_bitmap(n);
	return bm;
}

/* an element's pixels as premultiplied RGBA: a canvas's own, or an
 * image's converted (*tofree); false if it has none (yet) */
static bool cv_source(JSValueConst v, struct cv_image *img, uint8_t **tofree)
{
	dom_node *n = qjs_get_node(v);
	struct bitmap *bm;
	const uint8_t *s;
	uint8_t *d, *buf;
	size_t rs;
	int x, y, a;
	bool opaque;

	*tofree = NULL;
	if (n == NULL)
		return false;
	if (cv_tag_is(n, "canvas")) {
		struct canvas2d *c = canvas2d_for_node(n, true);
		if (c == NULL)
			return false;
		*img = canvas2d_image(c);
		return true;
	}
	if (!cv_tag_is(n, "img") || (bm = cv_img_bitmap(n)) == NULL)
		return false;
	buf = guit->bitmap->get_buffer(bm);
	if (buf == NULL)
		return false;
	rs = guit->bitmap->get_rowstride(bm);
	img->w = guit->bitmap->get_width(bm);
	img->h = guit->bitmap->get_height(bm);
	img->stride = img->w * 4;
	opaque = guit->bitmap->get_opaque(bm);
	if (img->w <= 0 || img->h <= 0)
		return false;
	d = malloc((size_t) img->w * img->h * 4);
	if (d == NULL)
		return false;
	for (y = 0; y < img->h; y++) {
		s = buf + (size_t) y * rs;
		for (x = 0; x < img->w; x++, s += 4) {
			uint8_t *o = d + ((size_t) y * img->w + x) * 4;
			a = opaque ? 255 : s[bitmap_layout.a];
			if (bitmap_fmt.pma || a == 255) {
				o[0] = s[bitmap_layout.r];
				o[1] = s[bitmap_layout.g];
				o[2] = s[bitmap_layout.b];
			} else {
				o[0] = (uint8_t) ((s[bitmap_layout.r] * a + 127) / 255);
				o[1] = (uint8_t) ((s[bitmap_layout.g] * a + 127) / 255);
				o[2] = (uint8_t) ((s[bitmap_layout.b] * a + 127) / 255);
			}
			o[3] = (uint8_t) a;
		}
	}
	img->px = d;
	*tofree = d;
	return true;
}

/* ---- the natives ---- */

enum {
	CVN_CTX, CVN_RESIZE, CVN_SAVE, CVN_RESTORE, CVN_RESET, CVN_TRANSFORM,
	CVN_GETTRANSFORM, CVN_BEGIN, CVN_CMD, CVN_FILL, CVN_STROKE, CVN_CLIP,
	CVN_INPATH, CVN_INSTROKE, CVN_RECT, CVN_SETCOLOR, CVN_SETGRAD,
	CVN_SETPAT, CVN_PARAM, CVN_SETOP, CVN_DASH, CVN_SETFONT, CVN_TEXT,
	CVN_MEASURE, CVN_IMGSIZE, CVN_DRAWIMAGE, CVN_GETDATA, CVN_PUTDATA,
	CVN_GRADNEW, CVN_GRADSTOP, CVN_PATNEW, CVN_PATMATRIX, CVN_PATHNEW,
	CVN_PATHSVG, CVN_PATHADD, CVN_PNG
};

static double cv_d(JSContext *ctx, int argc, JSValueConst *argv, int i)
{
	double v = 0;
	if (i >= argc || JS_IsUndefined(argv[i]))
		return 0;
	if (JS_ToFloat64(ctx, &v, argv[i]))
		JS_FreeValue(ctx, JS_GetException(ctx));
	return v;
}

static JSValue cv_doubles(JSContext *ctx, const double *v, int n)
{
	JSValue a = JS_NewArray(ctx);
	int i;
	for (i = 0; i < n; i++)
		JS_SetPropertyUint32(ctx, a, i, JS_NewFloat64(ctx, v[i]));
	return a;
}

static JSValue qjs_cv(JSContext *ctx, JSValueConst this_val, int argc,
		JSValueConst *argv, int magic)
{
	dom_node *node = NULL;
	struct canvas2d *c = NULL;
	struct cv_path *path = NULL;
	double a[12];
	int i;
	JSValue r = JS_UNDEFINED;

	(void) this_val;
	/* the operations on a canvas take its handle first */
	if (magic != CVN_CTX && magic != CVN_IMGSIZE && magic != CVN_GRADNEW &&
			magic != CVN_GRADSTOP && magic != CVN_PATNEW &&
			magic != CVN_PATMATRIX && magic != CVN_PATHNEW &&
			magic != CVN_PATHSVG && magic != CVN_PATHADD &&
			magic != CVN_PNG && argc >= 1) {
		node = JS_GetOpaque(argv[0], s_cv_cls[0]);
		if (node != NULL)
			c = canvas2d_for_node(node, true);
		if (c == NULL && magic != CVN_CMD)
			return JS_UNDEFINED;
	}

	switch (magic) {
	case CVN_CTX: {
		dom_node *n = argc > 0 ? qjs_get_node(argv[0]) : NULL;
		if (n == NULL || canvas2d_for_node(n, true) == NULL)
			return JS_NULL;
		return cv_wrap(ctx, 0, dom_node_ref(n));
	}
	case CVN_RESIZE:
		canvas2d_resize(c, (int) cv_d(ctx, argc, argv, 1),
			(int) cv_d(ctx, argc, argv, 2));
		break;
	case CVN_SAVE: canvas2d_save(c); break;
	case CVN_RESTORE: canvas2d_restore(c); break;
	case CVN_RESET: canvas2d_reset(c); break;
	case CVN_TRANSFORM:
		for (i = 0; i < 6; i++) a[i] = cv_d(ctx, argc, argv, 1 + i);
		canvas2d_transform(c, a, argc > 7 && JS_ToBool(ctx, argv[7]));
		break;
	case CVN_GETTRANSFORM:
		canvas2d_get_transform(c, a);
		return cv_doubles(ctx, a, 6);
	case CVN_BEGIN: canvas2d_begin_path(c); break;
	case CVN_CMD: {
		/* (canvas or null, path or null, cmd, args...) */
		int cmd;
		if (argc < 3)
			return JS_FALSE;
		path = JS_GetOpaque(argv[1], s_cv_cls[3]);
		if (c == NULL && path == NULL)
			return JS_FALSE;
		cmd = (int) cv_d(ctx, argc, argv, 2);
		if (cmd < CV_MOVE || cmd > CV_CLOSE)
			return JS_FALSE;
		for (i = 0; i < 8; i++) a[i] = cv_d(ctx, argc, argv, 3 + i);
		return JS_NewBool(ctx, canvas2d_path(c, path, (enum cv_cmd) cmd, a));
	}
	case CVN_FILL: case CVN_STROKE: case CVN_CLIP:
		path = argc > 1 ? JS_GetOpaque(argv[1], s_cv_cls[3]) : NULL;
		if (magic == CVN_FILL)
			canvas2d_fill(c, path, argc > 2 && JS_ToBool(ctx, argv[2]));
		else if (magic == CVN_STROKE)
			canvas2d_stroke(c, path);
		else
			canvas2d_clip(c, path, argc > 2 && JS_ToBool(ctx, argv[2]));
		break;
	case CVN_INPATH:
		path = argc > 1 ? JS_GetOpaque(argv[1], s_cv_cls[3]) : NULL;
		return JS_NewBool(ctx, canvas2d_in_path(c, path,
			cv_d(ctx, argc, argv, 2), cv_d(ctx, argc, argv, 3),
			argc > 4 && JS_ToBool(ctx, argv[4])));
	case CVN_INSTROKE:
		path = argc > 1 ? JS_GetOpaque(argv[1], s_cv_cls[3]) : NULL;
		return JS_NewBool(ctx, canvas2d_in_stroke(c, path,
			cv_d(ctx, argc, argv, 2), cv_d(ctx, argc, argv, 3)));
	case CVN_RECT:
		for (i = 0; i < 4; i++) a[i] = cv_d(ctx, argc, argv, 2 + i);
		canvas2d_rect(c, (int) cv_d(ctx, argc, argv, 1), a);
		break;
	case CVN_SETCOLOR: {
		const char *s;
		char out[48];
		if (argc < 3 || (s = JS_ToCString(ctx, argv[2])) == NULL)
			return JS_NULL;
		r = canvas2d_set_color(c, cv_d(ctx, argc, argv, 1) != 0, s, out) ?
			JS_NewString(ctx, out) : JS_NULL;
		JS_FreeCString(ctx, s);
		return r;
	}
	case CVN_SETGRAD: {
		struct cv_grad *g = argc > 2 ? JS_GetOpaque(argv[2], s_cv_cls[1]) : NULL;
		if (g != NULL)
			canvas2d_set_gradient(c, cv_d(ctx, argc, argv, 1) != 0, g);
		break;
	}
	case CVN_SETPAT: {
		struct cv_pattern *p = argc > 2 ? JS_GetOpaque(argv[2], s_cv_cls[2]) : NULL;
		if (p != NULL)
			canvas2d_set_pattern(c, cv_d(ctx, argc, argv, 1) != 0, p);
		break;
	}
	case CVN_PARAM:
		canvas2d_set_param(c, (enum cv_param) (int) cv_d(ctx, argc, argv, 1),
			cv_d(ctx, argc, argv, 2));
		break;
	case CVN_SETOP: {
		const char *s;
		bool ok;
		if (argc < 2 || (s = JS_ToCString(ctx, argv[1])) == NULL)
			return JS_FALSE;
		ok = canvas2d_set_op(c, s);
		JS_FreeCString(ctx, s);
		return JS_NewBool(ctx, ok);
	}
	case CVN_DASH: {
		double d[64];
		uint32_t n = 0, k;
		JSValue l;
		if (argc < 2)
			break;
		l = JS_GetPropertyStr(ctx, argv[1], "length");
		(void) JS_ToUint32(ctx, &n, l);
		JS_FreeValue(ctx, l);
		if (n > 64) n = 64;
		for (k = 0; k < n; k++) {
			JSValue e = JS_GetPropertyUint32(ctx, argv[1], k);
			d[k] = 0;
			(void) JS_ToFloat64(ctx, &d[k], e);
			JS_FreeValue(ctx, e);
		}
		canvas2d_set_dash(c, d, (int) n);
		break;
	}
	case CVN_SETFONT: {
		const char *s;
		char out[256];
		if (argc < 2 || (s = JS_ToCString(ctx, argv[1])) == NULL)
			return JS_NULL;
		r = canvas2d_set_font(c, s, out) ? JS_NewString(ctx, out) : JS_NULL;
		JS_FreeCString(ctx, s);
		return r;
	}
	case CVN_TEXT: {
		const char *s;
		if (argc < 9 || (s = JS_ToCString(ctx, argv[1])) == NULL)
			break;
		canvas2d_text(c, s, cv_d(ctx, argc, argv, 2),
			cv_d(ctx, argc, argv, 3), cv_d(ctx, argc, argv, 4),
			JS_ToBool(ctx, argv[5]), (int) cv_d(ctx, argc, argv, 6),
			(int) cv_d(ctx, argc, argv, 7), JS_ToBool(ctx, argv[8]));
		JS_FreeCString(ctx, s);
		break;
	}
	case CVN_MEASURE: {
		const char *s;
		if (argc < 2 || (s = JS_ToCString(ctx, argv[1])) == NULL)
			return JS_NULL;
		canvas2d_measure(c, s, a);
		JS_FreeCString(ctx, s);
		return cv_doubles(ctx, a, 3);
	}
	case CVN_IMGSIZE: {
		struct cv_image img;
		uint8_t *f;
		dom_node *n = argc > 0 ? qjs_get_node(argv[0]) : NULL;
		struct bitmap *bm;
		if (n == NULL)
			return JS_NULL;
		if (cv_tag_is(n, "img")) {
			if ((bm = cv_img_bitmap(n)) == NULL)
				return JS_NULL;
			a[0] = guit->bitmap->get_width(bm);
			a[1] = guit->bitmap->get_height(bm);
			return cv_doubles(ctx, a, 2);
		}
		if (!cv_source(argv[0], &img, &f))
			return JS_NULL;
		free(f);
		a[0] = img.w;
		a[1] = img.h;
		return cv_doubles(ctx, a, 2);
	}
	case CVN_DRAWIMAGE: {
		struct cv_image img;
		uint8_t *f;
		if (argc < 10 || !cv_source(argv[1], &img, &f))
			break;
		for (i = 0; i < 8; i++) a[i] = cv_d(ctx, argc, argv, 2 + i);
		canvas2d_draw_image(c, img, a, a + 4);
		free(f);
		break;
	}
	case CVN_GETDATA: {
		int w = (int) cv_d(ctx, argc, argv, 3), h = (int) cv_d(ctx, argc, argv, 4);
		uint8_t *d;
		if (w <= 0 || h <= 0 || (double) w * h > 64.0 * 1024 * 1024)
			return JS_ThrowRangeError(ctx, "getImageData: bad size");
		d = canvas2d_get_data(c, (int) floor(cv_d(ctx, argc, argv, 1)),
			(int) floor(cv_d(ctx, argc, argv, 2)), w, h);
		if (d == NULL)
			return JS_ThrowOutOfMemory(ctx);
		r = JS_NewArrayBufferCopy(ctx, d, (size_t) w * h * 4);
		free(d);
		return r;
	}
	case CVN_PUTDATA: {
		size_t len = 0;
		uint8_t *d;
		int w, h;
		JSValue buf;
		size_t off = 0, bl = 0, bpe = 0;
		if (argc < 10)
			break;
		buf = JS_GetTypedArrayBuffer(ctx, argv[1], &off, &bl, &bpe);
		if (JS_IsException(buf))
			return buf;
		d = JS_GetArrayBuffer(ctx, &len, buf);
		w = (int) cv_d(ctx, argc, argv, 2);
		h = (int) cv_d(ctx, argc, argv, 3);
		if (d != NULL && w > 0 && h > 0 && bl >= (size_t) w * h * 4)
			canvas2d_put_data(c, d + off, w, h,
				(int) floor(cv_d(ctx, argc, argv, 4)),
				(int) floor(cv_d(ctx, argc, argv, 5)),
				(int) cv_d(ctx, argc, argv, 6), (int) cv_d(ctx, argc, argv, 7),
				(int) cv_d(ctx, argc, argv, 8), (int) cv_d(ctx, argc, argv, 9));
		JS_FreeValue(ctx, buf);
		break;
	}
	case CVN_GRADNEW:
		for (i = 0; i < 6; i++) a[i] = cv_d(ctx, argc, argv, 1 + i);
		return cv_wrap(ctx, 1, cv_grad_new((int) cv_d(ctx, argc, argv, 0), a));
	case CVN_GRADSTOP: {
		struct cv_grad *g = argc > 0 ? JS_GetOpaque(argv[0], s_cv_cls[1]) : NULL;
		const char *s;
		bool ok;
		if (g == NULL || argc < 3 || (s = JS_ToCString(ctx, argv[2])) == NULL)
			return JS_FALSE;
		ok = cv_grad_stop(g, cv_d(ctx, argc, argv, 1), s);
		JS_FreeCString(ctx, s);
		return JS_NewBool(ctx, ok);
	}
	case CVN_PATNEW: {
		struct cv_image img;
		uint8_t *f;
		struct cv_pattern *p;
		if (argc < 3 || !cv_source(argv[0], &img, &f))
			return JS_NULL;
		p = cv_pattern_new(img, JS_ToBool(ctx, argv[1]), JS_ToBool(ctx, argv[2]));
		free(f);
		return cv_wrap(ctx, 2, p);
	}
	case CVN_PATMATRIX: {
		struct cv_pattern *p = argc > 0 ? JS_GetOpaque(argv[0], s_cv_cls[2]) : NULL;
		if (p != NULL) {
			for (i = 0; i < 6; i++) a[i] = cv_d(ctx, argc, argv, 1 + i);
			cv_pattern_matrix(p, a);
		}
		break;
	}
	case CVN_PATHNEW: {
		struct cv_path *src = argc > 0 ? JS_GetOpaque(argv[0], s_cv_cls[3]) : NULL;
		return cv_wrap(ctx, 3, src != NULL ? cv_path_copy(src) : cv_path_new());
	}
	case CVN_PATHSVG: {
		const char *s;
		path = argc > 0 ? JS_GetOpaque(argv[0], s_cv_cls[3]) : NULL;
		if (path == NULL || argc < 2 || (s = JS_ToCString(ctx, argv[1])) == NULL)
			return JS_FALSE;
		r = JS_NewBool(ctx, cv_path_svg(path, s));
		JS_FreeCString(ctx, s);
		return r;
	}
	case CVN_PATHADD: {
		struct cv_path *q;
		path = argc > 0 ? JS_GetOpaque(argv[0], s_cv_cls[3]) : NULL;
		q = argc > 1 ? JS_GetOpaque(argv[1], s_cv_cls[3]) : NULL;
		if (path != NULL && q != NULL) {
			for (i = 0; i < 6; i++) a[i] = cv_d(ctx, argc, argv, 2 + i);
			cv_path_add(path, q, a);
		}
		break;
	}
	case CVN_PNG: {
		dom_node *n = argc > 0 ? qjs_get_node(argv[0]) : NULL;
		struct canvas2d *cc;
		uint8_t *png;
		size_t len = 0;
		if (n == NULL || (cc = canvas2d_for_node(n, true)) == NULL)
			return JS_NULL;
		png = canvas2d_png(cc, &len);
		if (png == NULL)
			return JS_NULL;
		r = JS_NewArrayBufferCopy(ctx, png, len);
		free(png);
		return r;
	}
	}
	if (c != NULL && node != NULL)
		cv_touch(c, node);
	return r;
}

static void qjs_canvas_install(JSContext *ctx, JSValue global)
{
	static const char *const names[] = {
		"ctx", "resize", "save", "restore", "reset", "transform",
		"getTransform", "begin", "cmd", "fill", "stroke", "clip",
		"inPath", "inStroke", "rect", "setColor", "setGrad", "setPat",
		"param", "setOp", "dash", "setFont", "text", "measure",
		"imgSize", "drawImage", "getData", "putData", "gradNew",
		"gradStop", "patNew", "patMatrix", "pathNew", "pathSvg",
		"pathAdd", "png"
	};
	static JSClassDef defs[4] = {
		{ "CanvasHandle", cv_fin_canvas, NULL, NULL, NULL },
		{ "GradientHandle", cv_fin_grad, NULL, NULL, NULL },
		{ "PatternHandle", cv_fin_pat, NULL, NULL, NULL },
		{ "PathHandle", cv_fin_path, NULL, NULL, NULL }
	};
	JSRuntime *rt = JS_GetRuntime(ctx);
	JSValue o;
	int i;

	for (i = 0; i < 4; i++) {
		if (s_cv_cls[i] == 0)
			JS_NewClassID(rt, &s_cv_cls[i]);
		if (!JS_IsRegisteredClass(rt, s_cv_cls[i]))
			JS_NewClass(rt, s_cv_cls[i], &defs[i]);
	}
	o = JS_NewObject(ctx);
	for (i = 0; i < (int) (sizeof names / sizeof names[0]); i++)
		JS_SetPropertyStr(ctx, o, names[i], JS_NewCFunctionMagic(ctx,
			qjs_cv, names[i], 1, JS_CFUNC_generic_magic, i));
	JS_SetPropertyStr(ctx, global, "__cv", o);
}
