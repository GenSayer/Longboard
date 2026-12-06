/*
 * html5_canvas.js - the 2D canvas context and its interfaces
 *
 * Loaded on first use (__nsLazy('canvas')) by the stubs in html5_dom.js,
 * which keep the natives (__cv) until then.  Moved out of html5_dom.js
 * unchanged.
 */
/* Canvas 2D over html/canvas2d.c (natives in __cv, qjs_canvas_impl.h).
 * This side keeps what scripts read back and checks arguments as the
 * spec says; the drawing, compositing, clipping and text are native.
 * Shadows and filter are kept but not drawn; strokeText fills the glyphs
 * with the stroke style; only 2d contexts (no WebGL). */
(function () {
var g = globalThis, D = Object.defineProperty, N = g.__cv;
if (!N || !g.HTMLCanvasElement) return;
delete g.__cv;
function hidden(o, k, v) {
	D(o, k, { value: v, writable: true, configurable: true });
}
function method(o, name, f) {
	D(o, name, { value: f, writable: true, configurable: true });
}
function acc(o, name, get, set) {
	D(o, name, { get: get, set: set, configurable: true });
}
function DE(m, n) { return new DOMException(m, n); }
function fin(a) {
	for (var i = 0; i < a.length; i++)
		if (typeof a[i] !== 'number' || !isFinite(a[i])) return false;
	return true;
}
function nums(args, n) {
	var r = [], i;
	for (i = 0; i < n; i++) r.push(+args[i]);
	return r;
}
function need(args, n, what) {
	if (args.length < n)
		throw new TypeError(what + ': ' + n + ' arguments required');
}
var CAPS = ['butt', 'round', 'square'], JOINS = ['miter', 'round', 'bevel'];
var ALIGN = ['start', 'end', 'left', 'right', 'center'];
var BASE = ['alphabetic', 'top', 'hanging', 'middle', 'ideographic', 'bottom'];
var CMD = { moveTo: [0, 2], lineTo: [1, 2], quadraticCurveTo: [2, 4],
	bezierCurveTo: [3, 6], arc: [4, 5], arcTo: [5, 5], ellipse: [6, 7],
	rect: [7, 4] };

/* ---- gradients, patterns ---- */
function CanvasGradient() { throw new TypeError('Illegal constructor'); }
method(CanvasGradient.prototype, 'addColorStop', function (off, color) {
	need(arguments, 2, 'addColorStop');
	off = +off;
	if (!(off >= 0 && off <= 1))
		throw DE('offset must be between 0 and 1', 'IndexSizeError');
	if (!N.gradStop(this._h, off, String(color)))
		throw DE('not a colour: ' + color, 'SyntaxError');
});
function grad(kind, a) {
	var o = Object.create(CanvasGradient.prototype);
	hidden(o, '_h', N.gradNew(kind, a[0], a[1], a[2], a[3] || 0, a[4] || 0, a[5] || 0));
	return o;
}
function CanvasPattern() { throw new TypeError('Illegal constructor'); }
function mtx(m) {
	m = m || {};
	var a = m.a !== undefined ? m.a : m.m11 !== undefined ? m.m11 : 1,
		b = m.b !== undefined ? m.b : m.m12 !== undefined ? m.m12 : 0,
		c = m.c !== undefined ? m.c : m.m21 !== undefined ? m.m21 : 0,
		d = m.d !== undefined ? m.d : m.m22 !== undefined ? m.m22 : 1,
		e = m.e !== undefined ? m.e : m.m41 !== undefined ? m.m41 : 0,
		f = m.f !== undefined ? m.f : m.m42 !== undefined ? m.m42 : 0;
	return [+a, +b, +c, +d, +e, +f];
}
method(CanvasPattern.prototype, 'setTransform', function (m) {
	var t = mtx(m);
	N.patMatrix(this._h, t[0], t[1], t[2], t[3], t[4], t[5]);
});

/* ---- Path2D ---- */
function radii(r) {
	var a;
	if (r === undefined) r = 0;
	a = (typeof r === 'object' && r !== null && typeof r.length === 'number') ?
		Array.prototype.slice.call(r) : [r];
	if (a.length < 1 || a.length > 4)
		throw new RangeError('roundRect needs 1 to 4 radii');
	a = a.map(function (v) {
		v = (typeof v === 'object' && v !== null) ? +v.x : +v;
		if (v < 0) throw new RangeError('negative radius');
		return v;
	});
	if (a.length === 1) return [a[0], a[0], a[0], a[0]];
	if (a.length === 2) return [a[0], a[1], a[0], a[1]];
	if (a.length === 3) return [a[0], a[1], a[2], a[1]];
	return a;
}
/* a path command on the current path (h) or a Path2D (p) */
function pathCmd(h, p, name, args) {
	var c = CMD[name], a = nums(args, c[1]);
	need(args, c[1], name);
	if (name === 'arc' || name === 'ellipse') a.push(args[c[1]] ? 1 : 0);
	if (!N.cmd(h, p, c[0], a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]))
		throw DE('negative radius', 'IndexSizeError');
}
function pathMethods(P, h, p) {
	Object.keys(CMD).forEach(function (name) {
		method(P, name, function () { pathCmd(h(this), p(this), name, arguments); });
	});
	method(P, 'closePath', function () { N.cmd(h(this), p(this), 9); });
	method(P, 'roundRect', function (x, y, w, hh, r) {
		var a = nums(arguments, 4), rr = radii(r);
		need(arguments, 4, 'roundRect');
		if (!fin(a) || !fin(rr)) return;
		N.cmd(h(this), p(this), 8, a[0], a[1], a[2], a[3], rr[0], rr[1], rr[2], rr[3]);
	});
}
function Path2D(arg) {
	if (!(this instanceof Path2D))
		throw new TypeError("Constructor Path2D requires 'new'");
	hidden(this, '_h', N.pathNew(arg instanceof Path2D ? arg._h : null));
	if (typeof arg === 'string') N.pathSvg(this._h, arg);
}
pathMethods(Path2D.prototype, function () { return null; },
	function (o) { return o._h; });
method(Path2D.prototype, 'addPath', function (q, m) {
	var t;
	if (!(q instanceof Path2D)) throw new TypeError('addPath needs a Path2D');
	t = mtx(m);
	N.pathAdd(this._h, q._h, t[0], t[1], t[2], t[3], t[4], t[5]);
});

/* ---- ImageData, TextMetrics ---- */
function ImageData(a, b, c) {
	var w, h, data;
	if (!(this instanceof ImageData))
		throw new TypeError("Constructor ImageData requires 'new'");
	if (a instanceof Uint8ClampedArray) {
		data = a;
		w = b >>> 0;
		if (!w || data.length === 0 || data.length % 4 || (data.length / 4) % w)
			throw DE('data does not fit the width', 'IndexSizeError');
		h = c === undefined ? data.length / 4 / w : c >>> 0;
		if (w * h * 4 !== data.length)
			throw DE('data does not fit the size', 'IndexSizeError');
	} else {
		if (arguments.length < 2) throw new TypeError('ImageData needs a size');
		w = a >>> 0; h = b >>> 0;
		if (!w || !h) throw DE('zero size', 'IndexSizeError');
		data = new Uint8ClampedArray(w * h * 4);
	}
	D(this, 'width', { value: w, enumerable: true });
	D(this, 'height', { value: h, enumerable: true });
	D(this, 'data', { value: data, enumerable: true });
	D(this, 'colorSpace', { value: 'srgb', enumerable: true });
}
function TextMetrics() { throw new TypeError('Illegal constructor'); }

/* ---- the context ---- */
function defaults() {
	return { fillStyle: '#000000', strokeStyle: '#000000', lineWidth: 1,
		lineCap: 'butt', lineJoin: 'miter', miterLimit: 10,
		lineDashOffset: 0, globalAlpha: 1,
		globalCompositeOperation: 'source-over', font: '10px sans-serif',
		textAlign: 'start', textBaseline: 'alphabetic', direction: 'inherit',
		imageSmoothingEnabled: true, imageSmoothingQuality: 'low',
		shadowBlur: 0, shadowColor: 'rgba(0, 0, 0, 0)', shadowOffsetX: 0,
		shadowOffsetY: 0, filter: 'none', letterSpacing: '0px',
		wordSpacing: '0px', fontKerning: 'auto', fontStretch: 'normal',
		fontVariantCaps: 'normal', textRendering: 'auto', dash: [] };
}
function CanvasRenderingContext2D() { throw new TypeError('Illegal constructor'); }
var CP = CanvasRenderingContext2D.prototype;
function makeCtx(canvas) {
	var o = Object.create(CP);
	hidden(o, '_c', canvas);
	hidden(o, '_h', N.ctx(canvas));
	hidden(o, '_s', defaults());
	hidden(o, '_k', []);
	return o;
}
function H(o) { return o._h; }
acc(CP, 'canvas', function () { return this._c; });
function prop(name, set) {
	acc(CP, name, function () { return this._s[name]; },
		function (v) { set.call(this, v, this._s); });
}
function style(which) {
	return function (v, s) {
		var name = which ? 'strokeStyle' : 'fillStyle', r;
		if (v instanceof CanvasGradient) { N.setGrad(this._h, which, v._h); s[name] = v; }
		else if (v instanceof CanvasPattern) { N.setPat(this._h, which, v._h); s[name] = v; }
		else if ((r = N.setColor(this._h, which, String(v))) !== null) s[name] = r;
	};
}
prop('fillStyle', style(0));
prop('strokeStyle', style(1));
prop('lineWidth', function (v, s) {
	v = +v; if (v > 0 && isFinite(v)) { N.param(this._h, 0, v); s.lineWidth = v; }
});
prop('miterLimit', function (v, s) {
	v = +v; if (v > 0 && isFinite(v)) { N.param(this._h, 1, v); s.miterLimit = v; }
});
prop('lineCap', function (v, s) {
	var i = CAPS.indexOf(String(v)); if (i >= 0) { N.param(this._h, 2, i); s.lineCap = CAPS[i]; }
});
prop('lineJoin', function (v, s) {
	var i = JOINS.indexOf(String(v)); if (i >= 0) { N.param(this._h, 3, i); s.lineJoin = JOINS[i]; }
});
prop('globalAlpha', function (v, s) {
	v = +v; if (v >= 0 && v <= 1) { N.param(this._h, 4, v); s.globalAlpha = v; }
});
prop('lineDashOffset', function (v, s) {
	v = +v; if (isFinite(v)) { N.param(this._h, 5, v); s.lineDashOffset = v; }
});
prop('imageSmoothingEnabled', function (v, s) {
	v = !!v; N.param(this._h, 6, v ? 1 : 0); s.imageSmoothingEnabled = v;
});
prop('imageSmoothingQuality', function (v, s) {
	if (['low', 'medium', 'high'].indexOf(String(v)) >= 0) s.imageSmoothingQuality = String(v);
});
prop('globalCompositeOperation', function (v, s) {
	if (N.setOp(this._h, String(v))) s.globalCompositeOperation = String(v);
});
prop('font', function (v, s) {
	var r = N.setFont(this._h, String(v)); if (r !== null) s.font = r;
});
function enumProp(name, list) {
	prop(name, function (v, s) { if (list.indexOf(String(v)) >= 0) s[name] = String(v); });
}
enumProp('textAlign', ALIGN);
enumProp('textBaseline', BASE);
enumProp('direction', ['ltr', 'rtl', 'inherit']);
enumProp('fontKerning', ['auto', 'normal', 'none']);
enumProp('fontStretch', ['ultra-condensed', 'extra-condensed', 'condensed',
	'semi-condensed', 'normal', 'semi-expanded', 'expanded', 'extra-expanded',
	'ultra-expanded']);
enumProp('fontVariantCaps', ['normal', 'small-caps', 'all-small-caps',
	'petite-caps', 'all-petite-caps', 'unicase', 'titling-caps']);
enumProp('textRendering', ['auto', 'optimizeSpeed', 'optimizeLegibility',
	'geometricPrecision']);
['shadowBlur', 'shadowOffsetX', 'shadowOffsetY'].forEach(function (n) {
	prop(n, function (v, s) {
		v = +v; if (isFinite(v) && (n !== 'shadowBlur' || v >= 0)) s[n] = v;
	});
});
prop('shadowColor', function (v, s) {
	/* checked as a colour on a spare canvas: shadows aren't drawn */
	var c = colourCanvas(), r = c ? N.setColor(c, 0, String(v)) : null;
	if (r !== null) s.shadowColor = r;
});
prop('filter', function (v, s) { s.filter = String(v); });
prop('letterSpacing', function (v, s) { s.letterSpacing = String(v); });
prop('wordSpacing', function (v, s) { s.wordSpacing = String(v); });
var colourH = null;
function colourCanvas() {
	if (!colourH && typeof document !== 'undefined')
		colourH = N.ctx(document.createElement('canvas'));
	return colourH;
}

method(CP, 'save', function () {
	var s = {}, k;
	for (k in this._s) s[k] = this._s[k];
	s.dash = this._s.dash.slice();
	this._k.push(s);
	N.save(this._h);
});
method(CP, 'restore', function () {
	if (!this._k.length) return;
	this._s = this._k.pop();
	N.restore(this._h);
});
method(CP, 'reset', function () {
	N.reset(this._h);
	this._s = defaults();
	this._k = [];
});
method(CP, 'isContextLost', function () { return false; });
method(CP, 'getContextAttributes', function () {
	return { alpha: true, colorSpace: 'srgb', desynchronized: false,
		willReadFrequently: false };
});
function tf(o, a, set) {
	if (fin(a)) N.transform(o._h, a[0], a[1], a[2], a[3], a[4], a[5], set);
}
method(CP, 'scale', function (x, y) {
	need(arguments, 2, 'scale'); tf(this, [+x, 0, 0, +y, 0, 0], false);
});
method(CP, 'rotate', function (a) {
	need(arguments, 1, 'rotate'); a = +a;
	tf(this, [Math.cos(a), Math.sin(a), -Math.sin(a), Math.cos(a), 0, 0], false);
});
method(CP, 'translate', function (x, y) {
	need(arguments, 2, 'translate'); tf(this, [1, 0, 0, 1, +x, +y], false);
});
method(CP, 'transform', function () {
	need(arguments, 6, 'transform'); tf(this, nums(arguments, 6), false);
});
method(CP, 'setTransform', function (a) {
	if (arguments.length >= 6) tf(this, nums(arguments, 6), true);
	else tf(this, mtx(a), true);
});
method(CP, 'resetTransform', function () { tf(this, [1, 0, 0, 1, 0, 0], true); });
method(CP, 'getTransform', function () {
	var m = N.getTransform(this._h), r;
	if (typeof g.DOMMatrix === 'function') {
		try { return new g.DOMMatrix(m); } catch (e) {}
	}
	r = { a: m[0], b: m[1], c: m[2], d: m[3], e: m[4], f: m[5],
		m11: m[0], m12: m[1], m21: m[2], m22: m[3], m41: m[4], m42: m[5],
		is2D: true };
	r.isIdentity = m[0] === 1 && m[1] === 0 && m[2] === 0 && m[3] === 1 &&
		m[4] === 0 && m[5] === 0;
	return r;
});
method(CP, 'beginPath', function () { N.begin(this._h); });
pathMethods(CP, H, function () { return null; });

/* fill([path], [rule]) and the like */
function pathArgs(args) {
	var p = null, i = 0;
	if (args[0] instanceof Path2D) { p = args[0]._h; i = 1; }
	return { p: p, i: i };
}
method(CP, 'fill', function () {
	var a = pathArgs(arguments); N.fill(this._h, a.p, args1(arguments, a) === 'evenodd');
});
function args1(args, a) { return args[a.i]; }
method(CP, 'stroke', function (p) {
	N.stroke(this._h, p instanceof Path2D ? p._h : null);
});
method(CP, 'clip', function () {
	var a = pathArgs(arguments); N.clip(this._h, a.p, args1(arguments, a) === 'evenodd');
});
method(CP, 'isPointInPath', function () {
	var p = null, i = 0;
	if (arguments[0] instanceof Path2D) { p = arguments[0]._h; i = 1; }
	need(arguments, i + 2, 'isPointInPath');
	return N.inPath(this._h, p, +arguments[i], +arguments[i + 1],
		arguments[i + 2] === 'evenodd');
});
method(CP, 'isPointInStroke', function () {
	var p = null, i = 0;
	if (arguments[0] instanceof Path2D) { p = arguments[0]._h; i = 1; }
	need(arguments, i + 2, 'isPointInStroke');
	return N.inStroke(this._h, p, +arguments[i], +arguments[i + 1]);
});
['fillRect', 'strokeRect', 'clearRect'].forEach(function (n, what) {
	method(CP, n, function () {
		var a = nums(arguments, 4);
		need(arguments, 4, n);
		N.rect(this._h, what === 0 ? 0 : what === 1 ? 1 : 2, a[0], a[1], a[2], a[3]);
	});
});
method(CP, 'setLineDash', function (d) {
	var a = Array.prototype.slice.call(d || []).map(Number);
	if (a.some(function (v) { return !(v >= 0) || !isFinite(v); })) return;
	if (a.length % 2) a = a.concat(a);
	this._s.dash = a;
	N.dash(this._h, a);
});
method(CP, 'getLineDash', function () { return this._s.dash.slice(); });

function txt(o, t, x, y, mw, stroke) {
	if (mw !== undefined && !(+mw > 0)) return;
	t = String(t).replace(/[\t\n\f\r\x0b]/g, ' ');
	N.text(o._h, t, +x, +y, mw === undefined ? -1 : +mw, stroke,
		ALIGN.indexOf(o._s.textAlign), BASE.indexOf(o._s.textBaseline),
		o._s.direction === 'rtl' || (o._s.direction === 'inherit' &&
		o._c && o._c.dir === 'rtl'));
}
method(CP, 'fillText', function (t, x, y, mw) {
	need(arguments, 3, 'fillText'); txt(this, t, x, y, mw, false);
});
method(CP, 'strokeText', function (t, x, y, mw) {
	need(arguments, 3, 'strokeText'); txt(this, t, x, y, mw, true);
});
method(CP, 'measureText', function (t) {
	var m = N.measure(this._h, String(t).replace(/[\t\n\f\r\x0b]/g, ' ')),
		o = Object.create(TextMetrics.prototype), al = this._s.textAlign,
		left = al === 'center' ? m[0] / 2 : (al === 'right' || al === 'end') ? m[0] : 0;
	o.width = m[0];
	o.actualBoundingBoxLeft = left;
	o.actualBoundingBoxRight = m[0] - left;
	o.actualBoundingBoxAscent = m[1];
	o.actualBoundingBoxDescent = m[2];
	o.fontBoundingBoxAscent = m[1];
	o.fontBoundingBoxDescent = m[2];
	o.emHeightAscent = m[1];
	o.emHeightDescent = m[2];
	o.hangingBaseline = m[1] * 0.8;
	o.alphabeticBaseline = 0;
	o.ideographicBaseline = -m[2];
	return o;
});

function imgCheck(img) {
	var C = [g.HTMLImageElement, g.HTMLCanvasElement, g.HTMLVideoElement,
		g.ImageBitmap, g.OffscreenCanvas, g.SVGImageElement], i;
	for (i = 0; i < C.length; i++)
		if (typeof C[i] === 'function' && img instanceof C[i]) return;
	throw new TypeError('not an image source');
}
method(CP, 'drawImage', function (img) {
	var n = arguments.length, sz, a = nums(Array.prototype.slice.call(arguments, 1), n - 1);
	imgCheck(img);
	if (n !== 3 && n !== 5 && n !== 9)
		throw new TypeError('drawImage takes 3, 5 or 9 arguments');
	if (g.HTMLCanvasElement && img instanceof g.HTMLCanvasElement &&
			(img.width === 0 || img.height === 0))
		throw DE('the canvas has no pixels', 'InvalidStateError');
	sz = N.imgSize(img);
	if (!sz) return;	/* not loaded (yet): nothing is drawn */
	if (n === 3) a = [0, 0, sz[0], sz[1], a[0], a[1], sz[0], sz[1]];
	else if (n === 5) a = [0, 0, sz[0], sz[1], a[0], a[1], a[2], a[3]];
	if (!fin(a)) return;
	N.drawImage(this._h, img, a[0], a[1], a[2], a[3], a[4], a[5], a[6], a[7]);
});
method(CP, 'createLinearGradient', function () {
	var a = nums(arguments, 4);
	need(arguments, 4, 'createLinearGradient');
	if (!fin(a)) throw new TypeError('non-finite gradient coordinates');
	return grad(0, a);
});
method(CP, 'createRadialGradient', function () {
	var a = nums(arguments, 6);
	need(arguments, 6, 'createRadialGradient');
	if (!fin(a)) throw new TypeError('non-finite gradient coordinates');
	if (a[2] < 0 || a[5] < 0) throw DE('negative radius', 'IndexSizeError');
	return grad(1, a);
});
method(CP, 'createConicGradient', function () {
	var a = nums(arguments, 3);
	need(arguments, 3, 'createConicGradient');
	if (!fin(a)) throw new TypeError('non-finite gradient coordinates');
	return grad(2, a);
});
method(CP, 'createPattern', function (img, rep) {
	var o, h, r;
	imgCheck(img);
	r = (rep === null || rep === undefined || rep === '') ? 'repeat' : String(rep);
	if (['repeat', 'repeat-x', 'repeat-y', 'no-repeat'].indexOf(r) < 0)
		throw DE('bad repetition: ' + r, 'SyntaxError');
	if (g.HTMLCanvasElement && img instanceof g.HTMLCanvasElement &&
			(img.width === 0 || img.height === 0))
		throw DE('the canvas has no pixels', 'InvalidStateError');
	h = N.patNew(img, r === 'repeat' || r === 'repeat-x',
		r === 'repeat' || r === 'repeat-y');
	if (!h) return null;
	o = Object.create(CanvasPattern.prototype);
	hidden(o, '_h', h);
	return o;
});
method(CP, 'createImageData', function (a, b) {
	if (a instanceof ImageData) return new ImageData(a.width, a.height);
	need(arguments, 2, 'createImageData');
	a = Math.abs(a | 0); b = Math.abs(b | 0);
	if (!a || !b) throw DE('zero size', 'IndexSizeError');
	return new ImageData(a, b);
});
method(CP, 'getImageData', function (x, y, w, h) {
	var buf;
	need(arguments, 4, 'getImageData');
	x = +x; y = +y; w = +w | 0; h = +h | 0;
	if (!w || !h) throw DE('zero size', 'IndexSizeError');
	if (w < 0) { x += w; w = -w; }
	if (h < 0) { y += h; h = -h; }
	buf = N.getData(this._h, x, y, w, h);
	return new ImageData(new Uint8ClampedArray(buf), w, h);
});
method(CP, 'putImageData', function (d, dx, dy, x0, y0, w, h) {
	if (!(d instanceof ImageData)) throw new TypeError('putImageData needs ImageData');
	need(arguments, 3, 'putImageData');
	dx = +dx | 0; dy = +dy | 0;
	if (arguments.length < 7) { x0 = 0; y0 = 0; w = d.width; h = d.height; }
	x0 = +x0 | 0; y0 = +y0 | 0; w = +w | 0; h = +h | 0;
	if (w < 0) { x0 += w; w = -w; }
	if (h < 0) { y0 += h; h = -h; }
	N.putData(this._h, d.data, d.width, d.height, dx, dy, x0, y0, x0 + w, y0 + h);
});
method(CP, 'drawFocusIfNeeded', function () {});

/* ---- the canvas element ---- */
var CEP = g.HTMLCanvasElement.prototype;
/* the stand-ins longboard_qjs.c put on every element */
['getContext', 'toDataURL', 'toBlob'].forEach(function (k) {
	var o = Object.getPrototypeOf(CEP);
	while (o && !Object.prototype.hasOwnProperty.call(o, k))
		o = Object.getPrototypeOf(o);
	if (o && o !== Object.prototype) try { delete o[k]; } catch (e) {}
});
function dim(el, name, dflt) {
	var v = el.getAttribute(name), n;
	if (v === null) return dflt;
	n = parseInt(v, 10);
	return n >= 0 ? n : dflt;
}
['width', 'height'].forEach(function (name) {
	acc(CEP, name, function () { return dim(this, name, name === 'width' ? 300 : 150); },
		function (v) {
			var c;
			v = v >>> 0;
			this.setAttribute(name, String(v));
			c = this.__ctx2d;
			if (c) {
				N.resize(c._h, this.width, this.height);
				c._s = defaults();
				c._k = [];
			}
		});
});
method(CEP, 'getContext', function (type) {
	if (String(type) !== '2d') return null;
	if (!this.__ctx2d) hidden(this, '__ctx2d', makeCtx(this));
	return this.__ctx2d;
});
function png64(el) {
	var b = N.png(el), u, s = '', i;
	if (!b) return null;
	u = new Uint8Array(b);
	for (i = 0; i < u.length; i += 8192)
		s += String.fromCharCode.apply(null, u.subarray(i, i + 8192));
	return [b, btoa(s)];
}
method(CEP, 'toDataURL', function () {
	var r;
	if (this.width === 0 || this.height === 0) return 'data:,';
	r = png64(this);
	return r ? 'data:image/png;base64,' + r[1] : 'data:,';
});
method(CEP, 'toBlob', function (cb) {
	var r, el = this;
	if (typeof cb !== 'function') throw new TypeError('toBlob needs a callback');
	r = (this.width && this.height) ? N.png(this) : null;
	setTimeout(function () {
		cb(r ? new Blob([r], { type: 'image/png' }) : null);
	}, 0);
	void el;
});

[['CanvasRenderingContext2D', CanvasRenderingContext2D],
 ['CanvasGradient', CanvasGradient], ['CanvasPattern', CanvasPattern],
 ['Path2D', Path2D], ['ImageData', ImageData], ['TextMetrics', TextMetrics]].forEach(function (p) {
	D(g, p[0], { value: p[1], writable: true, configurable: true });
});
})();
