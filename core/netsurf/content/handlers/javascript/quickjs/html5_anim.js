/*
 * html5_anim.js - Web Animations: element.animate(), Animation,
 * KeyframeEffect
 *
 * Loaded on first use (__nsLazy('anim')) by the stubs in html5_dom.js.
 * Moved out of html5_dom.js unchanged, with the helpers it used there.
 */
(function () {
var g = globalThis, D = Object.defineProperty;
function hidden(o, k, v) { D(o, k, { value: v, writable: true, configurable: true }); }
function acc(o, k, get, set) { D(o, k, { get: get, set: set, configurable: true }); }
/* ---- Web Animations: element.animate() ----
 * Keyframes are interpolated on requestAnimationFrame and written to the
 * element's inline style: numbers with units, and any value whose numbers
 * line up (transforms, rgb() colours, #hex colours made rgb), the rest
 * switching half way.  Timing: duration, delay, endDelay, iterations,
 * direction, fill, easing (named, cubic-bezier, steps).  No timeline
 * other than the document's, no composite modes. */
(function () {
	var EP = g.Element && g.Element.prototype;
	if (!EP || EP.animate || typeof g.requestAnimationFrame !== 'function') return;
	var running = [], ticking = false;
	function bez(x1, y1, x2, y2) {
		return function (t) {
			var lo = 0, hi = 1, m, x, i;
			for (i = 0; i < 30; i++) {
				m = (lo + hi) / 2;
				x = 3 * (1 - m) * (1 - m) * m * x1 + 3 * (1 - m) * m * m * x2 + m * m * m;
				if (x < t) lo = m; else hi = m;
			}
			m = (lo + hi) / 2;
			return 3 * (1 - m) * (1 - m) * m * y1 + 3 * (1 - m) * m * m * y2 + m * m * m;
		};
	}
	function easing(s) {
		var m;
		s = String(s || 'linear').trim();
		if (s === 'linear') return function (t) { return t; };
		if (s === 'ease') return bez(0.25, 0.1, 0.25, 1);
		if (s === 'ease-in') return bez(0.42, 0, 1, 1);
		if (s === 'ease-out') return bez(0, 0, 0.58, 1);
		if (s === 'ease-in-out') return bez(0.42, 0, 0.58, 1);
		if (s === 'step-start') s = 'steps(1, start)';
		if (s === 'step-end') s = 'steps(1, end)';
		if ((m = /^cubic-bezier\(([^)]*)\)$/.exec(s))) {
			m = m[1].split(',').map(Number);
			if (m.length === 4 && m.every(isFinite)) return bez(m[0], m[1], m[2], m[3]);
		}
		if ((m = /^steps\(\s*(\d+)\s*(?:,\s*(start|end|jump-start|jump-end))?\s*\)$/.exec(s))) {
			var n = +m[1], start = m[2] === 'start' || m[2] === 'jump-start';
			return function (t) { var v = Math.floor(t * n + (start ? 1 : 0)) / n; return v > 1 ? 1 : v; };
		}
		throw new TypeError('bad easing: ' + s);
	}
	function hexrgb(v) {
		return String(v).replace(/#([0-9a-f]{3,8})\b/gi, function (all, h) {
			if (h.length === 3 || h.length === 4) h = h.replace(/./g, '$&$&');
			if (h.length !== 6 && h.length !== 8) return all;
			var r = parseInt(h.slice(0, 2), 16), gg = parseInt(h.slice(2, 4), 16), b = parseInt(h.slice(4, 6), 16);
			return h.length === 8 ? 'rgba(' + r + ', ' + gg + ', ' + b + ', ' + (parseInt(h.slice(6), 16) / 255) + ')' :
				'rgb(' + r + ', ' + gg + ', ' + b + ')';
		});
	}
	var NUM = /-?(?:\d+\.?\d*|\.\d+)(?:e[+-]?\d+)?/gi;
	function lerp(a, b, t) {
		var sa, sb, na, nb, i = 0;
		a = hexrgb(a); b = hexrgb(b);
		sa = a.replace(NUM, '#'); sb = b.replace(NUM, '#');
		na = a.match(NUM) || []; nb = b.match(NUM) || [];
		if (sa !== sb || na.length !== nb.length) return t < 0.5 ? a : b;
		return sa.replace(/#/g, function () {
			var x = +na[i], y = +nb[i], v = x + (y - x) * t;
			i++;
			/* colour channels stay whole numbers */
			return /rgba?\($/.test(sa) ? String(Math.round(v)) : String(Math.round(v * 1000) / 1000);
		});
	}
	function frames(kf) {
		var list = [], k, n, i;
		if (kf === null || kf === undefined) return [];
		if (Array.isArray(kf)) list = kf.map(function (f) { var o = {}, k2; for (k2 in f) o[k2] = f[k2]; return o; });
		else {
			n = 0;
			for (k in kf) if (k !== 'offset' && k !== 'easing' && k !== 'composite') n = Math.max(n, [].concat(kf[k]).length);
			for (i = 0; i < n; i++) list.push({});
			for (k in kf) {
				var vs = [].concat(kf[k]);
				vs.forEach(function (v, j) { list[vs.length === 1 ? n - 1 : Math.round(j * (n - 1) / (vs.length - 1))][k] = v; });
			}
		}
		for (i = 0; i < list.length; i++)
			if (list[i].offset === undefined || list[i].offset === null)
				list[i].offset = list.length === 1 ? 1 : i / (list.length - 1);
		return list;
	}
	function KeyframeEffect(target, kf, t) {
		this.target = target;
		hidden(this, '_f', frames(kf));
		hidden(this, '_t', t);
	}
	KeyframeEffect.prototype.getKeyframes = function () { return this._f.map(function (f) { var o = {}, k; for (k in f) o[k] = f[k]; return o; }); };
	KeyframeEffect.prototype.setKeyframes = function (kf) { this._f = frames(kf); };
	KeyframeEffect.prototype.getTiming = function () { var o = {}, k; for (k in this._t) o[k] = this._t[k]; return o; };
	KeyframeEffect.prototype.updateTiming = function (t) { var k; for (k in t) this._t[k] = t[k]; this._t.ease = easing(this._t.easing); };
	function timing(o) {
		var t = { delay: 0, endDelay: 0, fill: 'auto', iterationStart: 0, iterations: 1,
			duration: 0, direction: 'normal', easing: 'linear' }, k;
		if (typeof o === 'number') t.duration = o;
		else if (o) for (k in t) if (o[k] !== undefined) t[k] = o[k];
		t.duration = +t.duration || 0;
		if (t.duration < 0 || !(t.iterations >= 0)) throw new TypeError('bad timing');
		t.ease = easing(t.easing);
		return t;
	}
	function Animation(effect) {
		if (!(this instanceof Animation)) throw new TypeError("Constructor Animation requires 'new'");
		var self = this;
		this.effect = effect || null;
		this.id = '';
		this.playbackRate = 1;
		this.startTime = null;
		this.onfinish = this.oncancel = this.onremove = null;
		hidden(this, '_ls', {});
		hidden(this, '_held', 0);
		hidden(this, '_state', 'idle');
		hidden(this, '_saved', null);
		hidden(this, '_fin', null);
		this.finished = new Promise(function (r) { self._fin = r; });
		this.ready = Promise.resolve(this);
	}
	var AP = Animation.prototype;
	AP.addEventListener = function (t, f) { (this._ls[t] = this._ls[t] || []).push(f); };
	AP.removeEventListener = function (t, f) { var a = this._ls[t], i; if (a && (i = a.indexOf(f)) >= 0) a.splice(i, 1); };
	AP.dispatchEvent = function (ev) {
		var h = this['on' + ev.type], a = (this._ls[ev.type] || []).slice(), i;
		if (typeof h === 'function') a.unshift(h);
		for (i = 0; i < a.length; i++) try { a[i].call(this, ev); } catch (e) { if (typeof console !== 'undefined') console.error(e); }
		return true;
	};
	function now() { return g.performance ? performance.now() : Date.now(); }
	acc(AP, 'playState', function () { return this._state; });
	acc(AP, 'pending', function () { return false; });
	acc(AP, 'currentTime', function () {
		if (this._state === 'idle') return null;
		if (this._state === 'paused' || this._state === 'finished') return this._held;
		return (now() - this.startTime) * this.playbackRate;
	}, function (v) {
		if (v === null) return;
		this._held = +v;
		if (this._state === 'running') this.startTime = now() - this._held / this.playbackRate;
		apply(this);
	});
	function total(t) { return t.delay + t.duration * t.iterations + t.endDelay; }
	function save(a) {
		var el = a.effect && a.effect.target, s = {}, k, f = a.effect ? a.effect._f : [], i;
		if (!el || a._saved) return;
		for (i = 0; i < f.length; i++) for (k in f[i]) if (k !== 'offset' && k !== 'easing' && k !== 'composite') s[k] = el.style[k];
		a._saved = s;
	}
	function restore(a) {
		var el = a.effect && a.effect.target, k;
		if (el && a._saved) for (k in a._saved) el.style[k] = a._saved[k];
		a._saved = null;
	}
	/* the style at local time ct */
	function apply(a) {
		var e = a.effect, t, el, ct, active, it, p, f, k, i, lo, hi, props = {}, dir, fwd;
		if (!e || !(el = e.target)) return;
		t = e._t; ct = a.currentTime; if (ct === null) return;
		active = ct - t.delay;
		if (active < 0 && !(t.fill === 'backwards' || t.fill === 'both')) { restore(a); save(a); return; }
		if (active >= t.duration * t.iterations && t.duration * t.iterations !== Infinity) {
			if (!(t.fill === 'forwards' || t.fill === 'both')) { restore(a); return; }
			active = t.duration * t.iterations;
		}
		if (active < 0) active = 0;
		it = t.duration > 0 ? active / t.duration : t.iterations;
		p = it - Math.floor(it);
		if (p === 0 && it > 0 && it >= t.iterations) p = 1;
		i = Math.floor(it); if (p === 1) i -= 1;
		dir = t.direction;
		fwd = dir === 'normal' || (dir === 'alternate' && i % 2 === 0) || (dir === 'alternate-reverse' && i % 2 === 1);
		if (!fwd) p = 1 - p;
		p = t.ease(p);
		f = e._f;
		for (i = 0; i < f.length; i++) for (k in f[i]) if (k !== 'offset' && k !== 'easing' && k !== 'composite') props[k] = 1;
		for (k in props) {
			lo = null; hi = null;
			for (i = 0; i < f.length; i++) if (f[i][k] !== undefined) {
				if (f[i].offset <= p) lo = f[i];
				if (f[i].offset >= p && hi === null) hi = f[i];
			}
			if (lo === null) lo = hi; if (hi === null) hi = lo;
			if (lo === null) continue;
			el.style[k] = lo === hi || hi.offset === lo.offset ? String(lo[k]) :
				lerp(String(lo[k]), String(hi[k]), (p - lo.offset) / (hi.offset - lo.offset));
		}
	}
	function tick() {
		var i, a, keep = [];
		ticking = false;
		for (i = 0; i < running.length; i++) {
			a = running[i];
			if (a._state !== 'running') continue;
			apply(a);
			if (a.playbackRate >= 0 ? a.currentTime >= total(a.effect._t) : a.currentTime <= 0) finishNow(a);
			else keep.push(a);
		}
		running = keep;
		if (running.length && !ticking) { ticking = true; requestAnimationFrame(tick); }
	}
	function run(a) {
		if (running.indexOf(a) < 0) running.push(a);
		if (!ticking) { ticking = true; requestAnimationFrame(tick); }
	}
	function finishNow(a) {
		a._held = a.playbackRate >= 0 ? total(a.effect._t) : 0;
		a._state = 'finished';
		apply(a);
		a._fin(a);
		var ev = new Event('finish');
		try { D(ev, 'currentTime', { value: a._held }); } catch (e) {}
		a.dispatchEvent(ev);
	}
	AP.play = function () {
		var from = this._state === 'paused' ? this._held :
			(this._state === 'finished' || this._state === 'idle') ? (this.playbackRate >= 0 ? 0 : total(this.effect._t)) : null;
		if (from === null) return;
		if (this._state === 'finished') { var self = this; this.finished = new Promise(function (r) { self._fin = r; }); }
		save(this);
		this.startTime = now() - from / (this.playbackRate || 1);
		this._state = 'running';
		apply(this);
		run(this);
	};
	AP.pause = function () {
		if (this._state === 'running') this._held = this.currentTime;
		else if (this._state === 'idle') { this._held = 0; save(this); }
		this._state = 'paused';
		apply(this);
	};
	AP.finish = function () {
		if (this.playbackRate === 0 || total(this.effect._t) === Infinity)
			throw new DOMException('cannot finish', 'InvalidStateError');
		finishNow(this);
	};
	AP.cancel = function () {
		if (this._state === 'idle') return;
		this._state = 'idle';
		this.startTime = null;
		restore(this);
		this.dispatchEvent(new Event('cancel'));
	};
	AP.reverse = function () { this.playbackRate = -this.playbackRate; this.play(); };
	AP.updatePlaybackRate = function (r) { var ct = this.currentTime; this.playbackRate = +r; if (ct !== null) this.currentTime = ct; };
	AP.commitStyles = function () { this._saved = null; };
	AP.persist = function () {};
	hidden(EP, 'animate', function (kf, opts) {
		var t = timing(opts), a = new Animation(new KeyframeEffect(this, kf, t));
		if (opts && opts.id) a.id = String(opts.id);
		a.play();
		return a;
	});
	hidden(EP, 'getAnimations', function () {
		var el = this;
		return running.filter(function (a) { return a.effect && a.effect.target === el; });
	});
	D(g, 'Animation', { value: Animation, writable: true, configurable: true });
	D(g, 'KeyframeEffect', { value: KeyframeEffect, writable: true, configurable: true });
})();
})();
