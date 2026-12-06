/*
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * HTML5 DOM features written in JS over the native binding: form controls,
 * constraint validation, microdata, template content, and the interfaces of
 * things this browser can't do itself (media, geolocation), which report
 * failure the way a browser without codecs or a location device does.
 *
 * Built into html5_dom_js.h by port/tools/js2c.py; run that after changing
 * this file.  It runs once per context, so keep it cheap: nothing at the top
 * level should touch the document.
 */
(function () {
var g = globalThis;
if (g.__nsH5) return;
g.__nsH5 = 1;

var D = Object.defineProperty;

/* DOMException, as WebIDL has it (wpt webidl es-exceptions): name, message
 * and code are getters on the prototype with a brand check, the instance is
 * a real Error object (Error.isError, stack), the legacy code constants are
 * all there, read-only. The binding only had an empty stub at first; the
 * first version here gave own name/message/code properties. */
(function () {
	var codes = { IndexSizeError: 1, HierarchyRequestError: 3,
		WrongDocumentError: 4, InvalidCharacterError: 5,
		NoModificationAllowedError: 7, NotFoundError: 8, NotSupportedError: 9,
		InUseAttributeError: 10, InvalidStateError: 11, SyntaxError: 12,
		InvalidModificationError: 13, NamespaceError: 14,
		InvalidAccessError: 15, TypeMismatchError: 17, SecurityError: 18,
		NetworkError: 19, AbortError: 20, URLMismatchError: 21,
		QuotaExceededError: 22, TimeoutError: 23, InvalidNodeTypeError: 24,
		DataCloneError: 25 };
	var consts = [['INDEX_SIZE_ERR', 1], ['DOMSTRING_SIZE_ERR', 2],
		['HIERARCHY_REQUEST_ERR', 3], ['WRONG_DOCUMENT_ERR', 4],
		['INVALID_CHARACTER_ERR', 5], ['NO_DATA_ALLOWED_ERR', 6],
		['NO_MODIFICATION_ALLOWED_ERR', 7], ['NOT_FOUND_ERR', 8],
		['NOT_SUPPORTED_ERR', 9], ['INUSE_ATTRIBUTE_ERR', 10],
		['INVALID_STATE_ERR', 11], ['SYNTAX_ERR', 12],
		['INVALID_MODIFICATION_ERR', 13], ['NAMESPACE_ERR', 14],
		['INVALID_ACCESS_ERR', 15], ['VALIDATION_ERR', 16],
		['TYPE_MISMATCH_ERR', 17], ['SECURITY_ERR', 18], ['NETWORK_ERR', 19],
		['ABORT_ERR', 20], ['URL_MISMATCH_ERR', 21], ['QUOTA_EXCEEDED_ERR', 22],
		['TIMEOUT_ERR', 23], ['INVALID_NODE_TYPE_ERR', 24],
		['DATA_CLONE_ERR', 25]];
	var slots = new WeakMap();
	function DOMException(message, name) {
		if (!new.target) throw new TypeError("Failed to construct 'DOMException': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
		var e = Reflect.construct(Error, [], new.target);
		/* Error gave an own (empty) message: the getter answers */
		try { delete e.message; } catch (x) {}
		var n = name === undefined ? 'Error' : String(name);
		slots.set(e, { message: message === undefined ? '' : String(message),
			name: n, code: Object.prototype.hasOwnProperty.call(codes, n) ? codes[n] : 0 });
		return e;
	}
	var P = Object.create(Error.prototype);
	['name', 'message', 'code'].forEach(function (k) {
		var get = { get: function () {
			var s = slots.get(this);
			if (!s) throw new TypeError("'get " + k + "' called on an object that is not a valid instance of DOMException.");
			return s[k];
		} }.get;
		D(get, 'name', { value: 'get ' + k });
		D(P, k, { get: get, enumerable: true, configurable: true });
	});
	D(P, 'constructor', { value: DOMException, writable: true, configurable: true });
	D(P, Symbol.toStringTag, { value: 'DOMException', configurable: true });
	consts.forEach(function (c) {
		D(DOMException, c[0], { value: c[1], enumerable: true });
		D(P, c[0], { value: c[1], enumerable: true });
	});
	D(DOMException, 'prototype', { value: P, writable: false, enumerable: false, configurable: false });
	D(g, 'DOMException', { value: DOMException, writable: true, enumerable: false, configurable: true });
})();

/* Event and CustomEvent as the DOM Standard has them (wpt dom/events):
 * the state lives in a WeakMap (shared with the dispatcher at the end of
 * this file through the hidden global __nsEvState), attributes are
 * prototype accessors, constants on both, Event() without new throws,
 * initEvent resets the flags, cancelBubble/returnValue/defaultPrevented
 * work.  Written from the spec for this port.
 * Compatibility, deliberately not spec:
 *  - the native binding creates its event objects with new Event(type) and
 *    then writes type, bubbles, target, defaultPrevented and the rest with
 *    [[Set]], so every attribute has a setter that stores into the state;
 *  - the older constructors (UIEvent, MouseEvent, ... from the binding)
 *    call Event.call(this, type, opts): allowed when this is already an
 *    Event, so they keep working on top of this one. */
(function () {
	var OldEvent = g.Event, ST = new WeakMap();
	D(g, '__nsEvState', { value: ST, configurable: true });
	function now() {
		return g.performance && performance.now ? performance.now() : Date.now();
	}
	function dict(o) {
		if (o === undefined || o === null) return {};
		if (typeof o !== 'object' && typeof o !== 'function')
			throw new TypeError("The provided value is not of type 'EventInit'");
		return o;
	}
	function init(ev, type, o) {
		var s = {
			type: String(type), bubbles: !!o.bubbles,
			cancelable: !!o.cancelable, composed: !!o.composed,
			target: null, currentTarget: null, related: null, eventPhase: 0,
			stop: false, stopNow: false, canceled: false, initialized: true,
			dispatching: false, trusted: false, passive: false,
			timeStamp: now(), path: []
		};
		ST.set(ev, s);
		/* isTrusted is [LegacyUnforgeable]: an own accessor */
		D(ev, 'isTrusted', { enumerable: true, configurable: true,
			get: function () { var x = ST.get(this); return x ? x.trusted : false; },
			set: function (v) { var x = ST.get(this); if (x) x.trusted = !!v; } });
		return s;
	}
	function Event(type, opts) {
		if (!new.target) {
			/* the older subclass constructors' Event.call(this, ...) */
			if (this instanceof Event && !ST.has(this)) {
				init(this, type, dict(opts));
				return;
			}
			throw new TypeError("Failed to construct 'Event': Please use the 'new' operator");
		}
		if (arguments.length < 1)
			throw new TypeError("Failed to construct 'Event': 1 argument required");
		init(this, type, dict(opts));
	}
	var EP = Event.prototype;
	function S(o) { return ST.get(o); }
	/* fields the binding writes with [[Set]]: store them */
	function field(name, key, conv) {
		D(EP, name, { enumerable: true, configurable: true,
			get: function () { var s = S(this); return s ? s[key] : undefined; },
			set: function (v) {
				var s = S(this);
				if (s) s[key] = conv ? conv(v) : v;
				else D(this, name, { value: v, writable: true,
					enumerable: true, configurable: true });
			} });
	}
	field('type', 'type', String);
	field('target', 'target');
	field('currentTarget', 'currentTarget');
	field('eventPhase', 'eventPhase', Number);
	field('bubbles', 'bubbles', Boolean);
	field('cancelable', 'cancelable', Boolean);
	field('composed', 'composed', Boolean);
	field('timeStamp', 'timeStamp', Number);
	D(EP, 'srcElement', { enumerable: true, configurable: true,
		get: function () { var s = S(this); return s ? s.target : undefined; },
		set: function (v) {
			var s = S(this);
			if (s) s.target = v;
			else D(this, 'srcElement', { value: v, writable: true,
				enumerable: true, configurable: true });
		} });
	D(EP, 'defaultPrevented', { enumerable: true, configurable: true,
		get: function () { var s = S(this); return s ? s.canceled : undefined; },
		set: function (v) {
			var s = S(this);
			if (s) s.canceled = !!v;
			else D(this, 'defaultPrevented', { value: v, writable: true,
				enumerable: true, configurable: true });
		} });
	D(EP, 'cancelBubble', { enumerable: true, configurable: true,
		get: function () { var s = S(this); return s ? s.stop : false; },
		set: function (v) { var s = S(this); if (s && v) s.stop = true; } });
	D(EP, 'returnValue', { enumerable: true, configurable: true,
		get: function () { var s = S(this); return s ? !s.canceled : true; },
		set: function (v) { if (!v) this.preventDefault(); } });
	function M(o, n, f) {
		D(o, n, { value: f, writable: true, enumerable: true, configurable: true });
	}
	M(EP, 'preventDefault', function preventDefault() {
		var s = S(this);
		if (s && s.cancelable && !s.passive) s.canceled = true;
	});
	M(EP, 'stopPropagation', function stopPropagation() {
		var s = S(this);
		if (s) s.stop = true;
	});
	M(EP, 'stopImmediatePropagation', function stopImmediatePropagation() {
		var s = S(this);
		if (s) { s.stop = true; s.stopNow = true; }
		this.__msStopNow = true;	/* the binding's listener loop */
	});
	M(EP, 'composedPath', function composedPath() {
		var s = S(this);
		return s && s.dispatching ? s.path.slice() : [];
	});
	M(EP, 'initEvent', function initEvent(type, bubbles, cancelable) {
		var s = S(this);
		if (arguments.length < 1)
			throw new TypeError("'initEvent' needs 1 argument");
		if (!s || s.dispatching) return;
		s.initialized = true;
		s.stop = s.stopNow = s.canceled = false;
		s.trusted = false;
		s.target = null;
		s.type = String(type);
		s.bubbles = !!bubbles;
		s.cancelable = !!cancelable;
	});
	[['NONE', 0], ['CAPTURING_PHASE', 1], ['AT_TARGET', 2],
		['BUBBLING_PHASE', 3]].forEach(function (c) {
		D(Event, c[0], { value: c[1], enumerable: true });
		D(EP, c[0], { value: c[1], enumerable: true });
	});
	D(EP, Symbol.toStringTag, { value: 'Event', configurable: true });
	D(EP, 'constructor', { value: Event, writable: true, configurable: true });

	function CustomEvent(type, opts) {
		var o;
		if (!new.target) {
			if (this instanceof CustomEvent && !ST.has(this)) {
				o = dict(opts);
				Event.call(this, type, o);
				S(this).detail = o.detail === undefined ? null : o.detail;
				return;
			}
			throw new TypeError("Failed to construct 'CustomEvent': Please use the 'new' operator");
		}
		if (arguments.length < 1)
			throw new TypeError("Failed to construct 'CustomEvent': 1 argument required");
		o = dict(opts);
		init(this, type, o);
		S(this).detail = o.detail === undefined ? null : o.detail;
	}
	var CP = CustomEvent.prototype = Object.create(EP);
	D(CP, 'constructor', { value: CustomEvent, writable: true, configurable: true });
	D(CP, 'detail', { enumerable: true, configurable: true,
		get: function () { var s = S(this); return s && 'detail' in s ? s.detail : null; },
		set: function (v) {
			var s = S(this);
			if (s) s.detail = v;
			else D(this, 'detail', { value: v, writable: true,
				enumerable: true, configurable: true });
		} });
	M(CP, 'initCustomEvent', function initCustomEvent(type, bubbles, cancelable, detail) {
		var s = S(this);
		if (arguments.length < 1)
			throw new TypeError("'initCustomEvent' needs 1 argument");
		if (!s || s.dispatching) return;
		this.initEvent(type, bubbles, cancelable);
		s.detail = detail === undefined ? null : detail;
	});
	D(CP, Symbol.toStringTag, { value: 'CustomEvent', configurable: true });
	/* the binding declared these with global function declarations:
	 * writable but not configurable, so assign */
	function put(n, v) {
		try { D(g, n, { value: v, writable: true, configurable: true }); }
		catch (e) { g[n] = v; }
	}
	put('Event', Event);
	put('CustomEvent', CustomEvent);
	/* the binding's subclasses (UIEvent, MouseEvent, ...) now sit on this
	 * Event; run again at the end of this file for later ones */
	function reparent() {
		if (!OldEvent || !OldEvent.prototype) return;
		Object.getOwnPropertyNames(g).forEach(function (n) {
			var C, p;
			if (!/Event$/.test(n) || n === 'Event' || n === 'CustomEvent') return;
			try { C = g[n]; } catch (e) { return; }
			if (typeof C !== 'function' || !C.prototype) return;
			p = Object.getPrototypeOf(C.prototype);
			if (p === OldEvent.prototype) Object.setPrototypeOf(C.prototype, EP);
		});
	}
	reparent();
	D(g, '__nsEvReparent', { value: reparent, configurable: true });
})();

var EP = g.HTMLElement.prototype;
var P = Object.getPrototypeOf(g.HTMLDivElement.prototype);

function cls(n) {
	var c = g[n];
	if (typeof c !== 'function') {
		c = g[n] = function () { throw new TypeError('Illegal constructor'); };
	}
	Object.setPrototypeOf(c.prototype, P);
	return c.prototype;
}
function method(o, name, f) {
	D(o, name, { value: f, writable: true, configurable: true });
}
function acc(o, name, get, set) {
	D(o, name, { get: get, set: set, configurable: true });
}
/* string attribute */
function rs(o, name, attr, dflt) {
	attr = attr || name.toLowerCase();
	acc(o, name, function () {
		var v = this.getAttribute(attr);
		return v === null ? (dflt || '') : v;
	}, function (v) { this.setAttribute(attr, String(v)); });
}
/* boolean attribute */
function rb(o, name, attr) {
	attr = attr || name.toLowerCase();
	acc(o, name, function () { return this.hasAttribute(attr); },
		function (v) {
			if (v) this.setAttribute(attr, '');
			else this.removeAttribute(attr);
		});
}
/* numeric attribute */
function rn(o, name, attr, dflt) {
	attr = attr || name.toLowerCase();
	acc(o, name, function () {
		var v = parseFloat(this.getAttribute(attr));
		return v === v ? v : dflt;
	}, function (v) { this.setAttribute(attr, String(v)); });
}
function findDesc(o, name) {
	for (; o; o = Object.getPrototypeOf(o)) {
		var d = Object.getOwnPropertyDescriptor(o, name);
		if (d) return d;
	}
	return null;
}
function ancestor(e, tag) {
	for (e = e.parentNode; e; e = e.parentNode) {
		if (e.nodeName === tag) return e;
	}
	return null;
}

var Input = g.HTMLInputElement.prototype;
var TextArea = g.HTMLTextAreaElement.prototype;
var Select = g.HTMLSelectElement.prototype;
var Button = g.HTMLButtonElement.prototype;
var Form = g.HTMLFormElement.prototype;
var Label = g.HTMLLabelElement.prototype;
var FieldSet = cls('HTMLFieldSetElement');
var Output = cls('HTMLOutputElement');
var Progress = cls('HTMLProgressElement');
var Meter = cls('HTMLMeterElement');
var Time = cls('HTMLTimeElement');
var Data = cls('HTMLDataElement');
var Details = cls('HTMLDetailsElement');
var Dialog = cls('HTMLDialogElement');
var Track = cls('HTMLTrackElement');
cls('HTMLDataListElement');
cls('HTMLMenuElement');
var Media = g.HTMLMediaElement.prototype;

/* Value of each input type, as a number */
var DAY = 86400000;
var RE = {
	date: /^(\d{4,})-(\d\d)-(\d\d)$/,
	month: /^(\d{4,})-(\d\d)$/,
	week: /^(\d{4,})-W(\d\d)$/,
	time: /^(\d\d):(\d\d)(?::(\d\d)(?:\.(\d{1,3}))?)?$/,
	'datetime-local': /^\d{4,}-\d\d-\d\dT\d\d:\d\d(:\d\d(\.\d{1,3})?)?$/,
	datetime: /^\d{4,}-\d\d-\d\dT\d\d:\d\d(:\d\d(\.\d{1,3})?)?Z$/
};
var STEP = { date: DAY, month: 1, week: 7 * DAY, time: 60000,
	'datetime-local': 60000, datetime: 60000, number: 1, range: 1 };

function pad(n, w) {
	n = String(n);
	while (n.length < w) n = '0' + n;
	return n;
}
function weekStart(y) {
	/* Monday of ISO week 1 */
	var d = Date.UTC(y, 0, 4);
	var day = new Date(d).getUTCDay() || 7;
	return d - (day - 1) * DAY;
}
function toNum(t, v) {
	var m;
	if (v === '') return NaN;
	switch (t) {
	case 'number': case 'range':
		return parseFloat(v);
	case 'date':
		m = RE.date.exec(v);
		return m ? Date.UTC(+m[1], m[2] - 1, +m[3]) : NaN;
	case 'month':
		m = RE.month.exec(v);
		return m ? (m[1] - 1970) * 12 + (m[2] - 1) : NaN;
	case 'week':
		m = RE.week.exec(v);
		return m ? weekStart(+m[1]) + (m[2] - 1) * 7 * DAY : NaN;
	case 'time':
		m = RE.time.exec(v);
		return m ? (m[1] * 3600000 + m[2] * 60000 + (m[3] || 0) * 1000 +
			+((m[4] || '0') + '00').slice(0, 3)) : NaN;
	case 'datetime-local':
		return Date.parse(v + 'Z');
	case 'datetime':
		return Date.parse(v);
	}
	return NaN;
}
function fromNum(t, n) {
	var d, y;
	switch (t) {
	case 'number': case 'range':
		return String(n);
	case 'date':
		return new Date(n).toISOString().slice(0, 10);
	case 'month':
		y = Math.floor(n / 12);
		return pad(y + 1970, 4) + '-' + pad(n - y * 12 + 1, 2);
	case 'week':
		d = new Date(n + 3 * DAY);
		y = d.getUTCFullYear();
		return pad(y, 4) + '-W' +
			pad(Math.floor((n - weekStart(y)) / (7 * DAY)) + 1, 2);
	case 'time':
		d = new Date(n).toISOString();
		return d.slice(11, d.slice(17, 23) === '00.000' ? 16 : 23);
	case 'datetime-local':
		return new Date(n).toISOString().slice(0, 16);
	case 'datetime':
		return new Date(n).toISOString().slice(0, 17) + '00Z';
	}
	return '';
}
function stepOf(e, t) {
	var s = e.getAttribute('step');
	if (s === 'any' || !(t in STEP)) return 0;
	var n = parseFloat(s);
	if (!(n > 0)) return STEP[t];
	return (t === 'number' || t === 'range' || t === 'month') ? n :
		n * (t === 'date' ? DAY : t === 'week' ? 7 * DAY : 1000);
}
function bound(e, t, attr) {
	var v = e.getAttribute(attr);
	return v === null ? NaN : toNum(t, v);
}
function sanitize(e, t, v) {
	var n, lo, hi;
	switch (t) {
	case 'number':
		return /^[-+]?(\d+\.?\d*|\.\d+)([eE][-+]?\d+)?$/.test(v) ? v : '';
	case 'range':
		lo = bound(e, t, 'min');
		hi = bound(e, t, 'max');
		if (lo !== lo) lo = 0;
		if (hi !== hi) hi = 100;
		n = parseFloat(v);
		if (n !== n) n = lo + (hi - lo) / 2;
		return String(Math.min(Math.max(n, lo), hi));
	case 'color':
		return /^#[0-9a-fA-F]{6}$/.test(v) ? v.toLowerCase() : '#000000';
	case 'date': case 'month': case 'week': case 'time':
	case 'datetime-local': case 'datetime':
		return RE[t].test(v) ? v : '';
	case 'text': case 'search': case 'tel': case 'password': case 'url':
	case 'email':
		return v.replace(/[\r\n]/g, '');
	}
	return v;
}

var valueDesc = findDesc(Input, 'value');
if (valueDesc && valueDesc.set) {
	acc(Input, 'value', function () {
		return valueDesc.get.call(this);
	}, function (v) {
		valueDesc.set.call(this, sanitize(this, this.type,
			v === null ? '' : String(v)));
	});
}

rs(Input, 'min'); rs(Input, 'max'); rs(Input, 'step');
rs(Input, 'pattern'); rs(Input, 'autocomplete'); rs(Input, 'dirName');
rs(Input, 'formAction'); rs(Input, 'formEnctype'); rs(Input, 'formMethod');
rs(Input, 'formTarget'); rb(Input, 'formNoValidate');
rs(Input, 'width'); rs(Input, 'height');
rb(Input, 'required');
rs(Button, 'formAction'); rs(Button, 'formEnctype'); rs(Button, 'formMethod');
rs(Button, 'formTarget'); rb(Button, 'formNoValidate');
rb(Select, 'required');
rb(Form, 'noValidate');
rs(TextArea, 'wrap');
rn(TextArea, 'maxLength', 'maxlength', -1);
rn(TextArea, 'minLength', 'minlength', -1);
rb(TextArea, 'required');
rn(Input, 'maxLength', 'maxlength', -1);
rn(Input, 'minLength', 'minlength', -1);

acc(Input, 'indeterminate', function () { return !!this.__ind; },
	function (v) { this.__ind = !!v; });
acc(Input, 'selectionDirection', function () {
	return this.__dir || 'none';
}, function (v) { this.__dir = v === 'backward' || v === 'forward' ? v : 'none'; });
acc(Input, 'list', function () {
	var id = this.getAttribute('list');
	var e = id ? document.getElementById(id) : null;
	return e && e.nodeName === 'DATALIST' ? e : null;
});
acc(g.HTMLDataListElement.prototype, 'options', function () {
	return this.getElementsByTagName('option');
});

acc(Input, 'valueAsNumber', function () {
	return toNum(this.type, this.value);
}, function (v) {
	this.value = v === v ? fromNum(this.type, v) : '';
});
acc(Input, 'valueAsDate', function () {
	var t = this.type, n;
	if (t !== 'date' && t !== 'month' && t !== 'week' && t !== 'time')
		return null;
	n = toNum(t, this.value);
	if (t === 'month' && n === n)
		n = Date.UTC(1970 + Math.floor(n / 12), n % 12, 1);
	return n === n ? new Date(n) : null;
}, function (d) {
	var t = this.type;
	if (d === null) { this.value = ''; return; }
	this.value = t === 'month' ? d.toISOString().slice(0, 7) :
		fromNum(t, d.getTime());
});
function stepBy(e, n) {
	var t = e.type, s = stepOf(e, t), v, lo, hi;
	if (!s) throw new DOMException('Not steppable', 'InvalidStateError');
	v = toNum(t, e.value);
	if (v !== v) v = 0;
	v += n * s;
	lo = bound(e, t, 'min');
	hi = bound(e, t, 'max');
	if (v < lo) v = lo;
	if (v > hi) v = hi;
	e.value = fromNum(t, v);
}
method(Input, 'stepUp', function (n) { stepBy(this, n === undefined ? 1 : n); });
method(Input, 'stepDown', function (n) { stepBy(this, n === undefined ? -1 : -n); });

/* Constraint validation */
g.ValidityState = g.ValidityState || function () {};
function validity(e) {
	var s = new g.ValidityState();
	var name = e.nodeName;
	var t = name === 'INPUT' ? e.type : '';
	var v = e.value === undefined ? '' : String(e.value);
	var n, lo, hi, pat, st;

	s.valueMissing = e.hasAttribute('required') && (t === 'checkbox' ?
		!e.checked : v === '');
	s.typeMismatch = v !== '' && (
		(t === 'email' && !/^[^@\s]+@[^@\s]+$/.test(v)) ||
		(t === 'url' && !/^[a-zA-Z][a-zA-Z0-9+.-]*:\S*$/.test(v)));
	s.patternMismatch = false;
	s.rangeUnderflow = false;
	s.rangeOverflow = false;
	s.stepMismatch = false;
	s.badInput = false;
	if (t && v !== '') {
		pat = e.getAttribute('pattern');
		if (pat !== null) {
			try {
				s.patternMismatch =
					!new RegExp('^(?:' + pat + ')$').test(v);
			} catch (x) {}
		}
		n = toNum(t, v);
		if (n === n) {
			lo = bound(e, t, 'min');
			hi = bound(e, t, 'max');
			st = stepOf(e, t);
			s.rangeUnderflow = n < lo;
			s.rangeOverflow = n > hi;
			if (st) {
				if (lo !== lo) lo = 0;
				st = (n - lo) / st;
				s.stepMismatch = Math.abs(st - Math.round(st)) > 1e-9;
			}
		}
	}
	lo = parseInt(e.getAttribute('maxlength'), 10);
	s.tooLong = v.length > lo;
	lo = parseInt(e.getAttribute('minlength'), 10);
	s.tooShort = v !== '' && v.length < lo;
	s.customError = !!e.__cv;
	/* valueMissing needs a mutable control (not disabled or readonly) */
	if (ctlDisabled(e) || (e.hasAttribute('readonly') &&
			(name === 'INPUT' || name === 'TEXTAREA')))
		s.valueMissing = false;
	s.valid = !(s.valueMissing || s.typeMismatch || s.patternMismatch ||
		s.rangeUnderflow || s.rangeOverflow || s.stepMismatch ||
		s.tooLong || s.tooShort || s.customError);
	return s;
}
/* disabled itself, or inside a disabled fieldset (not its first legend) */
function ctlDisabled(e) {
	var p, c;
	if (e.hasAttribute('disabled')) return true;
	for (c = e, p = e.parentNode; p && p.nodeType === 1;
			c = p, p = p.parentNode) {
		if (p.nodeName === 'FIELDSET' && p.hasAttribute('disabled') &&
				!(c.nodeName === 'LEGEND' &&
				p.querySelector('legend') === c))
			return true;
	}
	return false;
}
function willValidate(e) {
	var t = e.nodeName === 'INPUT' ? e.type : '';
	return !ctlDisabled(e) && !e.hasAttribute('readonly') &&
		t !== 'hidden' && t !== 'reset' && t !== 'button' &&
		!ancestor(e, 'DATALIST');
}
function check(e) {
	if (!willValidate(e) || validity(e).valid) return true;
	e.dispatchEvent(new Event('invalid', { cancelable: true }));
	return false;
}
function message(e) {
	var s;
	if (!willValidate(e)) return '';	/* barred: empty */
	s = validity(e);
	return s.customError ? e.__cv :
		s.valueMissing ? 'Please fill in this field.' :
		s.typeMismatch ? 'Please enter a valid value.' :
		s.patternMismatch ? 'Please match the requested format.' :
		s.rangeUnderflow || s.rangeOverflow ? 'Value out of range.' :
		s.stepMismatch ? 'Please enter a valid value.' :
		s.tooLong ? 'Please shorten this text.' :
		s.tooShort ? 'Please lengthen this text.' : '';
}
function formControl(o) {
	acc(o, 'validity', function () { return validity(this); });
	acc(o, 'willValidate', function () { return willValidate(this); });
	acc(o, 'validationMessage', function () { return message(this); });
	method(o, 'setCustomValidity', function (m) { this.__cv = String(m); });
	method(o, 'checkValidity', function () { return check(this); });
	method(o, 'reportValidity', function () { return check(this); });
	acc(o, 'form', function () {
		var id = this.getAttribute('form');
		var f = id ? document.getElementById(id) : null;
		return f && f.nodeName === 'FORM' ? f : ancestor(this, 'FORM');
	});
	acc(o, 'labels', function () {
		var all = document.getElementsByTagName('label'), a = [], i;
		for (i = 0; i < all.length; i++) {
			if (all[i].control === this) a.push(all[i]);
		}
		return a;
	});
}
formControl(Input); formControl(TextArea); formControl(Select);
formControl(Button); formControl(Output); formControl(Progress);
formControl(Meter); formControl(FieldSet);

var CONTROLS = { INPUT: 1, TEXTAREA: 1, SELECT: 1, BUTTON: 1, OUTPUT: 1,
	FIELDSET: 1, OBJECT: 1 };
function controls(root) {
	var all = root.getElementsByTagName('*'), a = [], i;
	for (i = 0; i < all.length; i++) {
		if (CONTROLS[all[i].nodeName]) a.push(all[i]);
	}
	return a;
}
function checkAll(f) {
	var a = controls(f), ok = true, i;
	for (i = 0; i < a.length; i++) {
		if (!check(a[i])) ok = false;
	}
	return ok;
}
method(Form, 'checkValidity', function () { return checkAll(this); });
method(Form, 'reportValidity', function () { return checkAll(this); });
acc(FieldSet, 'elements', function () { return controls(this); });
rb(FieldSet, 'disabled');
rs(FieldSet, 'name');
acc(FieldSet, 'type', function () { return 'fieldset'; });
acc(Label, 'control', function () {
	var id = this.getAttribute('for'), e, a, i;
	if (id) {
		e = document.getElementById(id);
		return e && CONTROLS[e.nodeName] ? e : null;
	}
	a = this.getElementsByTagName('*');
	for (i = 0; i < a.length; i++) {
		if (CONTROLS[a[i].nodeName]) return a[i];
	}
	return null;
});

acc(Output, 'value', function () { return this.textContent; },
	function (v) { this.textContent = v; });
acc(Output, 'defaultValue', function () { return this.__dv || ''; },
	function (v) { this.__dv = String(v); });
acc(Output, 'type', function () { return 'output'; });
rs(Output, 'name');
rn(Progress, 'value', 'value', 0);
rn(Progress, 'max', 'max', 1);
acc(Progress, 'position', function () {
	return this.hasAttribute('value') ? this.value / this.max : -1;
});
rn(Meter, 'value', 'value', 0);
rn(Meter, 'min', 'min', 0);
rn(Meter, 'max', 'max', 1);
rn(Meter, 'low', 'low', 0);
rn(Meter, 'high', 'high', 1);
rn(Meter, 'optimum', 'optimum', 0.5);

function FileListImpl() {}
FileListImpl.prototype.length = 0;
FileListImpl.prototype.item = function () { return null; };
if (typeof g.FileList !== 'function') g.FileList = FileListImpl;
else g.FileList.prototype = FileListImpl.prototype;
acc(Input, 'files', function () {
	if (this.type !== 'file') return null;
	return this.__fl || (this.__fl = new g.FileList());
});

/* Other elements */
rb(EP, 'hidden');
rs(g.HTMLAnchorElement.prototype, 'download');
rs(g.HTMLAnchorElement.prototype, 'ping');
rb(g.HTMLOListElement.prototype, 'reversed');
rn(g.HTMLOListElement.prototype, 'start', 'start', 1);
rs(Time, 'dateTime', 'datetime');
rs(Data, 'value');
rb(Details, 'open');
rb(Dialog, 'open');
rs(Dialog, 'returnValue', 'data-returnvalue');
method(Dialog, 'show', function () { this.setAttribute('open', ''); });
method(Dialog, 'showModal', function () { this.setAttribute('open', ''); });
method(Dialog, 'close', function (v) {
	if (v !== undefined) this.returnValue = v;
	this.removeAttribute('open');
	this.dispatchEvent(new Event('close'));
});
rs(Track, 'src'); rs(Track, 'kind'); rs(Track, 'label'); rs(Track, 'srclang');
acc(Track, 'track', function () {
	return this.__tt || (this.__tt = { kind: this.kind, label: this.label,
		language: this.srclang, mode: 'disabled', cues: null });
});

D(g.HTMLTemplateElement.prototype, 'content', { configurable: true,
	get: function () {
		var f = this.__tc, l, i;
		if (f && !this.firstChild) return f;
		if (!f) f = this.__tc = document.createDocumentFragment();
		/* children again after the first read (innerHTML set on the
		 * template once more): they are the new contents */
		else while (f.firstChild) f.removeChild(f.firstChild);
		while (this.firstChild) f.appendChild(this.firstChild);
		/* templates in it get their own contents too (port) */
		if (typeof f.querySelectorAll === 'function') {
			l = f.querySelectorAll('template');
			for (i = 0; i < l.length; i++) l[i].content;
		}
		return f;
	} });
/* a deep clone of a template, or of anything holding templates, takes a
 * copy of their contents, as browsers' clone steps do (port: the contents
 * are a script-side fragment, which the native clone does not see) */
(function () {
	var NP = g.Node && g.Node.prototype, orig = NP && NP.cloneNode;
	if (typeof orig !== 'function') return;
	function tpls(n) {
		var out = [], l, i;
		if (n.nodeType === 1 && String(n.nodeName).toUpperCase() === 'TEMPLATE')
			out.push(n);
		if (typeof n.querySelectorAll === 'function') {
			l = n.querySelectorAll('template');
			for (i = 0; i < l.length; i++) out.push(l[i]);
		}
		return out;
	}
	method(NP, 'cloneNode', function cloneNode(deep) {
		var c = orig.apply(this, arguments), a, b, i;
		if (!deep || !c || (this.nodeType !== 1 && this.nodeType !== 11))
			return c;
		a = tpls(this);
		if (!a.length) return c;
		b = tpls(c);
		for (i = 0; i < a.length && i < b.length; i++)
			if (a[i].__tc) b[i].__tc = a[i].__tc.cloneNode(true);
		return c;
	});
})();
/* Hubbub has no template contents: a <template>'s children are parsed as
 * its children, and stayed there until something read .content.  Alpine
 * walks the tree before its x-for reads .content and so evaluated the
 * template's own elements without the loop's scope (webassembly.org/
 * features).  NetSurf calls this before a script runs when the parser has
 * put a template in since the last one (html/script.c, port). */
D(g, '__nsTplSweep', { configurable: true, writable: true, value: function () {
	var l = document.getElementsByTagName('template'), a = [], i;
	for (i = 0; i < l.length; i++) a.push(l[i]);
	for (i = 0; i < a.length; i++) if (!a[i].__tc && a[i].firstChild) a[i].content;
} });

/* Microdata */
function itemProps(item) {
	var out = [], stack = [], c;
	for (c = item.firstChild; c; c = c.nextSibling) stack.push(c);
	while (stack.length) {
		c = stack.shift();
		if (c.nodeType !== 1) continue;
		if (c.hasAttribute('itemprop')) out.push(c);
		if (!c.hasAttribute('itemscope')) {
			var k = [], n;
			for (n = c.firstChild; n; n = n.nextSibling) k.push(n);
			stack = k.concat(stack);
		}
	}
	return out;
}
acc(EP, 'itemValue', function () {
	if (!this.hasAttribute('itemprop')) return null;
	if (this.hasAttribute('itemscope')) return this;
	switch (this.nodeName) {
	case 'META': return this.getAttribute('content') || '';
	case 'AUDIO': case 'EMBED': case 'IFRAME': case 'IMG': case 'SOURCE':
	case 'TRACK': case 'VIDEO': return this.src;
	case 'A': case 'AREA': case 'LINK': return this.href;
	case 'OBJECT': return this.data;
	case 'DATA': case 'METER': return this.getAttribute('value') || '';
	case 'TIME': return this.getAttribute('datetime') || this.textContent;
	}
	return this.textContent;
}, function (v) { this.textContent = v; });
acc(EP, 'properties', function () {
	var list = itemProps(this), r = { length: list.length, names: [] }, i, j;
	for (i = 0; i < list.length; i++) {
		r[i] = list[i];
		var names = list[i].getAttribute('itemprop').split(/\s+/);
		for (j = 0; j < names.length; j++) {
			if (!r[names[j]]) { r[names[j]] = []; r.names.push(names[j]); }
			r[names[j]].push(list[i]);
		}
	}
	return r;
});
rb(EP, 'itemScope', 'itemscope');
rs(EP, 'itemType', 'itemtype');
rs(EP, 'itemProp', 'itemprop');
rs(EP, 'itemId', 'itemid');
function getItems(types) {
	var all = document.getElementsByTagName('*'), out = [], want, i, j, t;
	want = types ? String(types).split(/\s+/) : [];
	for (i = 0; i < all.length; i++) {
		if (!all[i].hasAttribute('itemscope') ||
				all[i].hasAttribute('itemprop'))
			continue;
		t = (all[i].getAttribute('itemtype') || '').split(/\s+/);
		for (j = 0; j < want.length && t.indexOf(want[j]) < 0; j++);
		if (j < want.length || !want.length) {
			if (!want.length || t.indexOf(want[j]) >= 0) out.push(all[i]);
		}
	}
	return out;
}

/* Media elements (legacy-Windows port).  The file is fetched whole and
 * decoded by lbaudio.dll, or for a <video> lbvideo.dll (and lbmpeg2.dll),
 * and the sound played by the front end's audio output (__nsMedia,
 * qjs_media_impl.h), which also shows a video's frames; this side keeps
 * the element's state and fires its events, polling the position while
 * playing.  A <video> it can't decode errors and its play() rejects, and
 * pages take their fallback.  Playback with sound needs a user's click or
 * key on the page first (as other browsers' autoplay rules). */
var MS = new WeakMap(), mediaSticky = false;
function mediaFormats() {
	return typeof g.__nsMedia === 'function' ? g.__nsMedia('formats') | 0 : 0;
}
function isAudioEl(el) { return String(el.tagName).toUpperCase() === 'AUDIO'; }
function isVideoEl(el) { return String(el.tagName).toUpperCase() === 'VIDEO'; }
/* an <audio controls> or <video controls>, whose controls redraw.c draws */
function isCtlEl(el) {
	return !!el && el.nodeType === 1 && (isAudioEl(el) || isVideoEl(el)) &&
		el.hasAttribute('controls');
}
/* where the controls are: all of an <audio>, the strip along a <video>'s
 * bottom (MEDIA_UI_VIDEO_BAR, html/media_ui.h); r.inBar false for a point
 * above it */
function mCtlRect(el, e) {
	var r = el.getBoundingClientRect(), h = r.height, top = r.top;
	if (isVideoEl(el) && h >= 64) { top = r.bottom - 32; h = 32; }
	return { left: r.left, top: top, width: r.width, height: h,
		inBar: !e || (e.clientY || 0) >= top };
}
function mst(el) {
	var s = MS.get(el);
	if (!s) {
		s = { id: 0, net: 0, ready: 0, paused: true, ended: false, seeking: false,
			dur: NaN, cur: 0, src: '', err: null, gen: 0, timer: null,
			waiters: [], start: 0, rate: 1, drate: 1, vol: 1, muted: null,
			vw: 0, vh: 0 };
		MS.set(el, s);
	}
	return s;
}
function mfire(el, type) {
	try { el.dispatchEvent(new Event(type)); } catch (e) {}
	mUi(el);
}
/* the state for an <audio controls>'s controls, which redraw.c draws
 * (html/media_ui.h) */
function mUi(el) {
	var s;
	if (typeof g.__nsMedia !== 'function' || !isCtlEl(el)) return;
	s = mst(el);
	g.__nsMedia('ui', el, !s.paused, s.id && !s.paused ? g.__nsMedia('time', s.id) :
		(s.id ? s.cur : s.start), s.dur, !!s.err, mIsMuted(el, s) || s.vol === 0, s.vol);
}
function mfireLater(el, type, gen) {
	setTimeout(function () { if (mst(el).gen === gen) mfire(el, type); }, 0);
}
function MediaError(code, msg) { this.code = code; this.message = msg || ''; }
['MEDIA_ERR_ABORTED', 'MEDIA_ERR_NETWORK', 'MEDIA_ERR_DECODE',
	'MEDIA_ERR_SRC_NOT_SUPPORTED'].forEach(function (k, i) {
	D(MediaError, k, { value: i + 1 }); D(MediaError.prototype, k, { value: i + 1 });
});
if (typeof g.MediaError !== 'function')
	D(g, 'MediaError', { value: MediaError, writable: true, configurable: true });
function timeRanges(list) {
	var r = { length: list.length };
	r.start = function (i) {
		if (i < 0 || i >= list.length) throw new DOMException('Index out of range', 'IndexSizeError');
		return list[i][0];
	};
	r.end = function (i) {
		if (i < 0 || i >= list.length) throw new DOMException('Index out of range', 'IndexSizeError');
		return list[i][1];
	};
	return r;
}
function mIsMuted(el, s) { return s.muted === null ? el.hasAttribute('muted') : s.muted; }
function mApplyVol(el, s) {
	if (s.id) g.__nsMedia('volume', s.id, mIsMuted(el, s) ? 0 : s.vol);
}
function mStopTimer(s) {
	if (s.timer !== null) { clearInterval(s.timer); s.timer = null; }
}
function mSettle(s, ok, err) {
	var w = s.waiters;
	s.waiters = [];
	w.forEach(function (p) { if (ok) p[0](); else p[1](err); });
}
function mTick(el) {
	var s = mst(el);
	if (!s.id || s.paused) return;
	s.cur = g.__nsMedia('time', s.id);
	if (g.__nsMedia('ended', s.id)) {
		if (el.loop) {
			g.__nsMedia('seek', s.id, 0);
			s.cur = 0;
			mfire(el, 'timeupdate');
			return;
		}
		if (!isNaN(s.dur)) s.cur = s.dur;
		s.paused = true; s.ended = true;
		mStopTimer(s);
		g.__nsMedia('pause', s.id);
		mfire(el, 'timeupdate'); mfire(el, 'pause'); mfire(el, 'ended');
		return;
	}
	mfire(el, 'timeupdate');
}
/* the element is ready and not paused: make the sound */
function mStart(el, s) {
	if (!g.__nsMedia('play', s.id)) {
		s.paused = true;
		mfire(el, 'pause');
		mSettle(s, false, new DOMException('No audio output', 'NotSupportedError'));
		return;
	}
	mStopTimer(s);
	/* the frames are shown by qjs_media_impl.h; this only follows the
	 * position (timeupdate, the controls, the end) */
	s.timer = setInterval(function () { mTick(el); }, 250);
	mfire(el, 'playing');
	mSettle(s, true);
}
function mFail(el, s, code, msg) {
	s.err = new MediaError(code, msg);
	s.net = code === 4 ? 3 : 1;
	if (s.id) { g.__nsMedia('close', s.id); s.id = 0; }
	mfire(el, 'error');
	if (!s.paused) { s.paused = true; mfire(el, 'pause'); }
	mSettle(s, false, new DOMException(msg || 'Failed to load media',
		code === 4 ? 'NotSupportedError' : 'AbortError'));
}
/* the URL to use: src, else the first <source> whose type can play */
function mPickSrc(el) {
	var a = el.getAttribute('src'), kids, i, t, base;
	base = (el.ownerDocument || document);
	base = base.baseURI || base.URL;
	function abs(u) { try { return new URL(u, base).href; } catch (e) { return ''; } }
	if (a !== null) return a === '' ? '' : abs(a);
	kids = el.children || [];
	for (i = 0; i < kids.length; i++) {
		if (String(kids[i].tagName).toUpperCase() !== 'SOURCE') continue;
		a = kids[i].getAttribute('src');
		if (!a) continue;
		t = kids[i].getAttribute('type');
		if (t && el.canPlayType(t) === '') continue;
		return abs(a);
	}
	return null;
}
/* the load algorithm, cut down to what a whole-file fetch needs.  mode
 * (the page's own preload, after DOMContentLoaded): 1 the whole file, 2
 * over HTTP only the length for now (preload=metadata: mProbe), the file
 * once it is played; both wait their turn in mQueue */
function mLoad(el, mode) {
	var s = mst(el), url, gen;
	s.gen++;
	gen = s.gen;
	mStopTimer(s);
	if (s.id) { g.__nsMedia('close', s.id); s.id = 0; }
	if (s.waiters.length)
		mSettle(s, false, new DOMException('The play() request was interrupted by a new load request', 'AbortError'));
	if (s.net !== 0) mfireLater(el, 'emptied', gen);
	s.net = 0; s.ready = 0; s.err = null; s.dur = NaN; s.cur = 0;
	s.ended = false; s.seeking = false; s.src = ''; s.meta = false;
	s.vw = 0; s.vh = 0;
	if (!s.paused) s.paused = true;
	url = mPickSrc(el);
	if (url === null) return;	/* nothing to load */
	s.net = 2;
	s.src = url;
	mfireLater(el, 'loadstart', gen);
	if (!(isAudioEl(el) || isVideoEl(el)) || url === '' || !mediaFormats()) {
		setTimeout(function () {
			if (s.gen === gen) mFail(el, s, 4, 'Format not supported');
		}, 0);
		return;
	}
	if (mode === 2 && /^https?:/i.test(url))
		mQueue(function () { return mProbe(el, s, gen, url); });
	else if (mode)
		mQueue(function () { return mFetchAll(el, s, gen, url); });
	else mFetchAll(el, s, gen, url);
}
/* a page's preloads, a few at a time: there are only 16 XHR slots
 * (longboard_js_fetch.c) for the page's own requests too */
var mQ = [], mQBusy = 0;
function mQueue(job) {
	mQ.push(job);
	mQNext();
}
function mQNext() {
	function done() { mQBusy--; mQNext(); }
	while (mQBusy < 3 && mQ.length) {
		mQBusy++;
		Promise.resolve().then(mQ.shift()).then(done, done);
	}
}
/* the whole file, then mOpen */
function mFetchAll(el, s, gen, url) {
	if (s.gen !== gen) return null;
	s.net = 2;
	return fetch(url).then(function (r) {
		if (!r.ok) throw new Error('HTTP ' + r.status);
		return r.arrayBuffer();
	}).then(function (buf) {
		if (s.gen === gen) mOpen(el, s, gen, buf);
	}, function (e) {
		if (s.gen === gen) mFail(el, s, 2, String(e && e.message || e));
	});
}
/* the file's bytes are here: open it and say so (loadedmetadata only if
 * mProbe hasn't) */
function mOpen(el, s, gen, buf) {
	var id, info, dur;
	s.meta = false;
	id = g.__nsMedia('open', buf, el);
	if (!(id > 0)) {
		mFail(el, s, id === -3 ? 3 : 4, id === -3 ? 'Out of memory' : 'Format not supported');
		return;
	}
	s.id = id;
	info = g.__nsMedia('info', id);
	dur = info[0] > 0 ? info[0] : NaN;
	s.vw = info[4] | 0; s.vh = info[5] | 0;
	if (s.vw) mfireLater(el, 'resize', gen);
	s.net = 1;
	mApplyVol(el, s);
	if (s.start > 0) {
		g.__nsMedia('seek', id, s.start);
		s.cur = s.start;
		s.start = 0;
	}
	if (s.ready < 1) {
		s.dur = dur;
		s.ready = 1; mfire(el, 'durationchange'); mfire(el, 'loadedmetadata');
	} else if (dur !== s.dur && !(isNaN(dur) && isNaN(s.dur))) {
		/* the probe's estimate (an MP3's bit rate) corrected */
		s.dur = dur; mfire(el, 'durationchange');
	}
	if (s.gen !== gen) return;
	s.ready = 2; mfire(el, 'loadeddata');
	s.ready = 4; mfire(el, 'progress'); mfire(el, 'canplay'); mfire(el, 'canplaythrough');
	if (s.gen !== gen) return;
	if (!s.paused && s.timer === null) mStart(el, s);
	else if (el.autoplay && mAllowed(el, s)) el.play().catch(function () {});
}
/* preload=metadata over HTTP: the first 64 KB (256 KB for a video) and,
 * for Ogg, MPEG or an MP4 with its index at the end, the last 64 KB give
 * the format and length (__nsMedia "probe", "vprobe" for a video, which
 * gives the picture size too); the rest is fetched when it is played
 * (play()).
 * A server that ignores Range sends the whole file, which is opened as
 * it is; a length the headers don't give (ADTS AAC) loads it all too */
var M_PROBE = 65536;
function mProbe(el, s, gen, url) {
	function get(range) {
		return fetch(url, { headers: { Range: 'bytes=' + range } }).then(function (r) {
			if (!r.ok) throw new Error('HTTP ' + r.status);
			return r.arrayBuffer().then(function (b) { return [r.status, b, r]; });
		});
	}
	var head, total = 0, vid = isVideoEl(el), op = vid ? 'vprobe' : 'probe';
	if (s.gen !== gen) return null;
	return get('0-' + ((vid ? 4 : 1) * M_PROBE - 1)).then(function (a) {
		var m;
		if (s.gen !== gen) return null;
		if (a[0] !== 206) { mOpen(el, s, gen, a[1]); return null; }
		m = /\/\s*(\d+)/.exec(a[2].headers.get('Content-Range') || '');
		total = m ? +m[1] : 0;
		head = a[1];
		return g.__nsMedia(op, head, null, total, el);
	}).then(function (p) {
		if (!p || s.gen !== gen) return null;
		if (p[0] !== 1) return p;
		/* the end of the file, after the head */
		return get(total > head.byteLength ?
			Math.max(head.byteLength, total - M_PROBE) + '-' : '-' + M_PROBE).then(function (a) {
			if (s.gen !== gen) return null;
			if (a[0] !== 206) { mOpen(el, s, gen, a[1]); return null; }
			return g.__nsMedia(op, head, a[1], total, el);
		});
	}).then(function (p) {
		if (!p || s.gen !== gen) return null;
		if (p[0] === -2 || (p[0] === 0 && !(mediaFormats() & (1 << p[1])))) {
			mFail(el, s, 4, 'Format not supported');
			return null;
		}
		if (p[0] !== 0 || !(p[2] > 0) || !s.paused)
			return mFetchAll(el, s, gen, url);
		s.dur = p[2]; s.net = 1; s.meta = true;
		if (vid) {
			s.vw = p[3] | 0; s.vh = p[4] | 0;
			if (s.vw) mfire(el, 'resize');
		}
		s.ready = 1; mfire(el, 'durationchange'); mfire(el, 'loadedmetadata');
		if (s.gen === gen && s.meta) mfire(el, 'suspend');
		return null;
	}).catch(function (e) {
		if (s.gen === gen) mFail(el, s, 2, String(e && e.message || e));
	});
}
function mAllowed(el, s) {
	return mediaSticky || mIsMuted(el, s) ||
		typeof g.__nsUserActive !== 'function' || g.__nsUserActive();
}
if (g.addEventListener) ['click', 'keydown', 'mousedown', 'pointerdown', 'touchend'].forEach(function (t) {
	g.addEventListener(t, function (e) { if (e.isTrusted !== false) mediaSticky = true; }, true);
});
/* clicks on an <audio controls> or <video controls>: the button plays and
 * pauses, the bar seeks (the layout is html/media_ui.h's); a click on a
 * video's picture plays and pauses too */
var mKeyEl = null;	/* the media controls clicked last, for keys */
if (g.addEventListener) g.addEventListener('click', function (e) {
	var el = e.target, r, x, w, h;
	if (!isCtlEl(el)) {
		mKeyEl = null;
		return;
	}
	mKeyEl = el;
	r = mCtlRect(el, e);
	w = r.width; h = r.height;
	x = (e.clientX || 0) - r.left;
	if (x < h || !r.inBar) {
		if (el.paused) el.play().catch(function () {}); else el.pause();
		return;
	}
	if (x >= w - h && w >= 5 * h) {	/* the mute button */
		el.muted = !el.muted;
		return;
	}
	mBarSeek(el, e);
}, true);
/* the bar (between the buttons and the time) seeks where it is pressed,
 * and the volume slider (left of the mute button, when w >= 8h) sets the
 * volume; both follow a drag: the browser sends mousemove over
 * <audio controls> only while button 1 is held (html/interaction.c) */
function mBarSeek(el, e) {
	var r = mCtlRect(el, e), w = r.width, h = r.height,
		x = (e.clientX || 0) - r.left, vol = w >= 8 * h,
		b0 = h + 4, b1 = w - 4 * h - 4 - (vol ? 2 * h : 0),
		v0 = w - 3 * h, v1 = w - h - 4, f;
	if (!r.inBar) return;
	if (vol && x >= v0 - 3 && x <= v1 + 3) {
		f = Math.max(0, Math.min(1, (x - v0) / (v1 - v0)));
		el.volume = Math.round(f * 100) / 100;
		if (f > 0 && el.muted) el.muted = false;
		return;
	}
	if (b1 - b0 >= 20 && x >= b0 - 3 && x <= b1 + 3 && el.duration > 0)
		el.currentTime = Math.max(0, Math.min(1, (x - b0) / (b1 - b0))) * el.duration;
}
if (g.addEventListener) ['mousedown', 'mousemove'].forEach(function (t) {
	g.addEventListener(t, function (e) {
		var el = e.target;
		if (isCtlEl(el) && (e.button || 0) === 0) {
			mKeyEl = el;
			mBarSeek(el, e);
		}
	}, true);
});
/* keys for the focused <audio controls> (Tab reaches it), or the one
 * clicked last (until a click elsewhere), unless typing in a field: Space or k play/pause, Left/Right or h/l seek
 * 5 s, Home or 0 to the start, End or $ to the end, Up/Down 10% volume,
 * m mute */
if (g.addEventListener) g.addEventListener('keydown', function (e) {
	var el = mKeyEl, t = e.target, k = e.key, d, a = null;
	/* the focused <audio controls> (Tab, or a click focuses it), else the
	 * one clicked last while nothing else has the focus */
	if (isCtlEl(t)) el = t;
	else {
		try { a = document.activeElement; } catch (err) {}
		if (a && a !== document.body && a !== document.documentElement) return;
	}
	if (!el || !el.isConnected || !el.hasAttribute('controls') || e.ctrlKey ||
		e.altKey || e.metaKey) return;
	if (t && t.nodeType === 1 && (/^(INPUT|TEXTAREA|SELECT)$/.test(String(t.tagName).toUpperCase()) ||
		t.isContentEditable)) return;
	d = el.duration > 0 ? el.duration : 0;
	if (k === ' ' || k === 'Spacebar' || k === 'k') {
		if (el.paused) el.play().catch(function () {}); else el.pause();
	} else if (k === 'ArrowLeft' || k === 'Left' || k === 'h') {
		el.currentTime = Math.max(0, el.currentTime - 5);
	} else if ((k === 'ArrowRight' || k === 'Right' || k === 'l') && d) {
		el.currentTime = Math.min(d, el.currentTime + 5);
	} else if (k === 'Home' || k === '0') {
		el.currentTime = 0;
	} else if ((k === 'End' || k === '$') && d) {
		el.currentTime = d;
	} else if (k === 'ArrowUp' || k === 'Up') {
		el.volume = Math.min(1, Math.round(el.volume * 10 + 1) / 10);
	} else if (k === 'ArrowDown' || k === 'Down') {
		el.volume = Math.max(0, Math.round(el.volume * 10 - 1) / 10);
	} else if (k === 'm') {
		el.muted = !el.muted;
	} else return;
	e.preventDefault();
}, true);
D(g, '__nsMediaSrcSet', { value: function (el) { mLoad(el); }, configurable: true });
acc(Media, 'error', function () { return mst(this).err; });
rs(Media, 'preload', 'preload', 'metadata');
rs(Media, 'crossOrigin', 'crossorigin');
rb(Media, 'loop'); rb(Media, 'autoplay'); rb(Media, 'controls');
rb(Media, 'defaultMuted', 'muted');
acc(Media, 'currentSrc', function () { return mst(this).src; });
acc(Media, 'networkState', function () { return mst(this).net; });
acc(Media, 'readyState', function () { return mst(this).ready; });
acc(Media, 'paused', function () { return mst(this).paused; });
acc(Media, 'ended', function () { return mst(this).ended; });
acc(Media, 'seeking', function () { return mst(this).seeking; });
acc(Media, 'duration', function () { return mst(this).dur; });
acc(Media, 'currentTime', function () {
	var s = mst(this);
	if (s.id && !s.paused) s.cur = g.__nsMedia('time', s.id);
	return s.id ? s.cur : s.start;
}, function (v) {
	var s = mst(this), el = this, gen = s.gen;
	v = +v;
	if (!isFinite(v)) throw new TypeError('currentTime must be finite');
	if (v < 0) v = 0;
	if (!s.id) {
		/* only the length known (mProbe): kept for the open, and the
		 * controls show it */
		if (s.ready >= 1 && !isNaN(s.dur) && v > s.dur) v = s.dur;
		s.start = v;
		if (s.ready >= 1) mfireLater(el, 'timeupdate', gen);
		return;
	}
	if (!isNaN(s.dur) && v > s.dur) v = s.dur;
	s.seeking = true;
	mfire(el, 'seeking');
	g.__nsMedia('seek', s.id, v);
	s.cur = v; s.ended = false;
	setTimeout(function () {
		if (s.gen !== gen) return;
		s.seeking = false;
		mfire(el, 'timeupdate'); mfire(el, 'seeked');
	}, 0);
});
method(Media, 'fastSeek', function (t) { this.currentTime = t; });
acc(Media, 'volume', function () { return mst(this).vol; }, function (v) {
	var s = mst(this);
	v = +v;
	if (!(v >= 0 && v <= 1))
		throw new DOMException('The volume provided is outside the range [0, 1].', 'IndexSizeError');
	if (v === s.vol) return;
	s.vol = v;
	mApplyVol(this, s);
	mfire(this, 'volumechange');
});
acc(Media, 'muted', function () { return mIsMuted(this, mst(this)); }, function (v) {
	var s = mst(this);
	v = !!v;
	if (v === mIsMuted(this, s)) return;
	s.muted = v;
	mApplyVol(this, s);
	mfire(this, 'volumechange');
});
/* other rates are not resampled: the value is kept, playback stays at 1 */
acc(Media, 'playbackRate', function () { return mst(this).rate; }, function (v) {
	var s = mst(this);
	v = +v;
	if (!isFinite(v)) throw new TypeError('playbackRate must be finite');
	if (v !== s.rate) { s.rate = v; mfire(this, 'ratechange'); }
});
acc(Media, 'defaultPlaybackRate', function () { return mst(this).drate; }, function (v) {
	var s = mst(this);
	v = +v;
	if (!isFinite(v)) throw new TypeError('defaultPlaybackRate must be finite');
	if (v !== s.drate) { s.drate = v; mfire(this, 'ratechange'); }
});
acc(Media, 'preservesPitch', function () { return true; }, function () {});
acc(Media, 'buffered', function () {
	var s = mst(this);
	return timeRanges(s.ready > 0 && !isNaN(s.dur) ? [[0, s.dur]] : []);
});
acc(Media, 'seekable', function () {
	var s = mst(this);
	return timeRanges(s.ready > 0 && !isNaN(s.dur) ? [[0, s.dur]] : []);
});
acc(Media, 'played', function () {
	var s = mst(this);
	return timeRanges(s.cur > 0 ? [[0, s.cur]] : []);
});
acc(Media, 'audioTracks', function () { return { length: 0 }; });
acc(Media, 'videoTracks', function () { return { length: 0 }; });
/* Text tracks: the object model (TextTrackList, TextTrack, cue lists,
 * VTTCue) without rendering, which needs playback.  BBC's player adds a
 * hidden "Metadata" track and cues to it at start. */
function evMix(P) {
	P.addEventListener = function (t, fn) {
		var m = this._tls || (D(this, '_tls', { value: {} }), this._tls),
			a = m[t] || (m[t] = []);
		if (fn && a.indexOf(fn) < 0) a.push(fn);
	};
	P.removeEventListener = function (t, fn) {
		var a = this._tls && this._tls[t], i;
		if (a && (i = a.indexOf(fn)) >= 0) a.splice(i, 1);
	};
	P.dispatchEvent = function (ev) {
		var a = (this._tls && this._tls[ev.type] || []).slice(), h = this['on' + ev.type], i;
		try { D(ev, 'target', { value: this, configurable: true }); } catch (e) {}
		if (typeof h === 'function') h.call(this, ev);
		for (i = 0; i < a.length; i++)
			if (typeof a[i] === 'function') a[i].call(this, ev);
			else if (a[i] && typeof a[i].handleEvent === 'function') a[i].handleEvent(ev);
		return !ev.defaultPrevented;
	};
}
function cueList() {
	var l = [];
	D(l, 'getCueById', { value: function (id) {
		for (var i = 0; i < l.length; i++) if (l[i].id === String(id)) return l[i];
		return null;
	} });
	return l;
}
function TextTrackCue() { throw new TypeError('Illegal constructor'); }
evMix(TextTrackCue.prototype);
function VTTCue(start, end, text) {
	if (!(this instanceof VTTCue)) throw new TypeError("Constructor VTTCue requires 'new'");
	if (arguments.length < 3) throw new TypeError('VTTCue needs 3 arguments');
	this.id = ''; this.track = null;
	this.startTime = +start; this.endTime = +end; this.text = String(text);
	this.pauseOnExit = false; this.onenter = this.onexit = null;
	this.vertical = ''; this.snapToLines = true; this.line = 'auto';
	this.lineAlign = 'start'; this.position = 'auto'; this.positionAlign = 'auto';
	this.size = 100; this.align = 'center'; this.region = null;
}
VTTCue.prototype = Object.create(TextTrackCue.prototype);
D(VTTCue.prototype, 'constructor', { value: VTTCue, writable: true, configurable: true });
VTTCue.prototype.getCueAsHTML = function () {
	var f = document.createDocumentFragment();
	f.appendChild(document.createTextNode(this.text));
	return f;
};
function TextTrack() { throw new TypeError('Illegal constructor'); }
evMix(TextTrack.prototype);
TextTrack.prototype.addCue = function (c) {
	if (!c || typeof c.startTime !== 'number') throw new TypeError('addCue: not a cue');
	if (c.track && c.track !== this) c.track.removeCue(c);
	var l = this._cues, i = 0;
	if (l.indexOf(c) >= 0) return;
	while (i < l.length && l[i].startTime <= c.startTime) i++;
	l.splice(i, 0, c);
	c.track = this;
};
TextTrack.prototype.removeCue = function (c) {
	var i = this._cues.indexOf(c);
	if (i < 0) throw new DOMException('The cue is not in this track', 'NotFoundError');
	this._cues.splice(i, 1);
	c.track = null;
};
acc(TextTrack.prototype, 'cues', function () {
	return this.mode === 'disabled' ? null : this._cues;
});
acc(TextTrack.prototype, 'activeCues', function () {
	return this.mode === 'disabled' ? null : this._active;
});
function mkTrack(kind, label, lang) {
	var t = Object.create(TextTrack.prototype);
	D(t, '_cues', { value: cueList() });
	D(t, '_active', { value: cueList() });
	t.kind = String(kind || 'subtitles'); t.label = String(label || '');
	t.language = String(lang || ''); t.id = ''; t.inBandMetadataTrackDispatchType = '';
	t.mode = 'hidden'; t.oncuechange = null;
	return t;
}
function TextTrackList() { throw new TypeError('Illegal constructor'); }
evMix(TextTrackList.prototype);
TextTrackList.prototype.getTrackById = function (id) {
	for (var i = 0; i < this.length; i++) if (this[i].id === String(id)) return this[i];
	return null;
};
var trackLists = new WeakMap();
function tracksOf(el) {
	var l = trackLists.get(el);
	if (!l) {
		l = Object.create(TextTrackList.prototype);
		D(l, 'length', { value: 0, writable: true });
		l.onaddtrack = l.onremovetrack = l.onchange = null;
		trackLists.set(el, l);
	}
	return l;
}
acc(Media, 'textTracks', function () { return tracksOf(this); });
method(Media, 'addTextTrack', function (kind, label, lang) {
	var KINDS = ['subtitles', 'captions', 'descriptions', 'chapters', 'metadata'],
		l = tracksOf(this), t;
	if (KINDS.indexOf(String(kind)) < 0)
		throw new TypeError("addTextTrack: '" + kind + "' is not a valid kind");
	t = mkTrack(kind, label, lang);
	l[l.length] = t;
	l.length++;
	setTimeout(function () {
		var ev = new Event('addtrack');
		try { D(ev, 'track', { value: t }); } catch (e) {}
		l.dispatchEvent(ev);
	}, 0);
	return t;
});
[['TextTrackCue', TextTrackCue], ['VTTCue', VTTCue], ['TextTrack', TextTrack],
	['TextTrackList', TextTrackList]].forEach(function (p) {
	if (typeof g[p[0]] !== 'function')
		D(g, p[0], { value: p[1], writable: true, configurable: true });
});
/* canPlayType: what lbaudio.dll decodes (NSAUDIO_* bits from __nsMedia),
 * answered the way Chrome and Firefox answer for the same types */
method(Media, 'canPlayType', function (type) {
	var t = String(type === undefined ? '' : type).toLowerCase(), f = mediaFormats(),
		m = /^\s*([a-z0-9.+-]+\/[a-z0-9.+-]+)\s*(?:;(.*))?$/.exec(t), mime, codecs = null, c, i, all;
	if (!m || !f) return '';
	mime = m[1];
	if (m[2]) {
		c = /codecs\s*=\s*("([^"]*)"|[^;]*)/.exec(m[2]);
		if (c) codecs = (c[2] !== undefined ? c[2] : c[1]).split(',').map(function (x) {
			return x.trim();
		}).filter(function (x) { return x; });
	}
	function has(fmt) { return (f >> fmt & 1) !== 0; }
	/* a codec string, or its family (vp09.00.10.08 as vp09.*) */
	function look(map, c) { return map[c] || map[c.split('.')[0] + '.*']; }
	function check(map, nocodec) {
		if (codecs === null) return nocodec;
		if (!codecs.length) return '';
		for (i = 0, all = true; i < codecs.length; i++)
			if (!look(map, codecs[i]) || !has(look(map, codecs[i]))) all = false;
		return all ? 'probably' : '';
	}
	/* video: lbvideo.dll's NSVIDEO_* bits (8 MPEG-1 to 14 H.264) */
	var AAC = { 'mp4a.40.2': 6, 'mp4a.40.02': 6, 'mp4a.40.5': 6, 'mp4a.40.29': 6 };
	function vmap(o) {
		var k, r = {};
		for (k in AAC) r[k] = AAC[k];
		for (k in o) r[k] = o[k];
		return r;
	}
	switch (mime) {
	case 'audio/wav': case 'audio/wave': case 'audio/x-wav': case 'audio/vnd.wave':
	case 'audio/x-pn-wav':
		return has(1) ? check({ '1': 1 }, 'maybe') : '';
	case 'audio/flac': case 'audio/x-flac':
		return has(2) ? check({ flac: 2 }, 'probably') : '';
	case 'audio/mpeg': case 'audio/mp3': case 'audio/x-mpeg': case 'audio/mpeg3':
	case 'audio/x-mp3': case 'audio/x-mpeg-3':
		return has(3) ? check({ mp3: 3, 'mp4a.69': 3, 'mp4a.6b': 3, 'mp4a.40.34': 3 },
			'probably') : '';
	case 'audio/ogg': case 'application/ogg': case 'audio/x-ogg':
		return check({ vorbis: 4, opus: 5, flac: 2 }, has(4) || has(5) ? 'maybe' : '');
	case 'audio/opus':
		return has(5) ? check({ opus: 5 }, 'maybe') : '';
	/* AAC: only builds with an AAC backend (never official binaries) */
	case 'audio/mp4': case 'audio/aac': case 'audio/x-m4a': case 'audio/m4a':
	case 'audio/aacp': case 'audio/x-aac':
		return has(6) ? check({ 'mp4a.40.2': 6, 'mp4a.40.02': 6, 'mp4a.40.5': 6,
			'mp4a.40.05': 6, 'mp4a.40.29': 6, 'mp4a.40': 6, 'mp4a.67': 6, 'mp4a.66': 6,
			'mp4a.68': 6 }, 'maybe') : '';
	case 'video/mpeg': case 'video/mpg': case 'video/x-mpeg': case 'video/mpeg1':
	case 'video/mpeg2':
		return has(8) || has(9) ? check({ mp1v: 8, mpeg1: 8, mp2v: 9, mpeg2: 9,
			mp2: 3, mp3: 3 }, 'maybe') : '';
	case 'video/ogg':
		return has(10) ? check({ theora: 10, vorbis: 4, opus: 5 }, 'maybe') : '';
	case 'video/webm':
		return has(11) || has(12) || has(13) ? check({ vp8: 11, 'vp8.0': 11, vp9: 12,
			'vp9.0': 12, 'vp09.*': 12, 'av01.*': 13, vorbis: 4, opus: 5 }, 'maybe') : '';
	case 'video/mp4':
		return has(12) || has(13) || has(14) ? check(vmap({ 'avc1.*': 14,
			'avc3.*': 14, 'vp09.*': 12, 'av01.*': 13, opus: 5, 'mp4a.6b': 3, 'mp4a.69': 3,
			mp3: 3 }), 'maybe') : '';
	}
	return '';
});
method(Media, 'load', function () { mLoad(this); });
method(Media, 'pause', function () {
	var s = mst(this);
	if (s.net === 0 && mPickSrc(this) !== null) mLoad(this);
	if (s.paused) return;
	s.paused = true;
	mStopTimer(s);
	if (s.id) {
		g.__nsMedia('pause', s.id);
		s.cur = g.__nsMedia('time', s.id);
	}
	mfireLater(this, 'timeupdate', s.gen);
	mfireLater(this, 'pause', s.gen);
	mSettle(s, false, new DOMException('The play() request was interrupted by a call to pause()', 'AbortError'));
});
method(Media, 'play', function () {
	var el = this, s = mst(el);
	if (!mAllowed(el, s))
		return Promise.reject(new DOMException(
			"play() failed because the user didn't interact with the document first.",
			'NotAllowedError'));
	if (s.err && s.err.code === 4)
		return Promise.reject(new DOMException('The element has no supported sources.',
			'NotSupportedError'));
	if (s.net === 0 || (s.src === '' && mPickSrc(el) !== null)) mLoad(el);
	else if (s.meta) mFetchAll(el, s, s.gen, s.src);	/* only probed */
	if (s.meta) s.meta = false;
	return new Promise(function (resolve, reject) {
		if (s.ended && s.id) {
			g.__nsMedia('seek', s.id, 0);
			s.cur = 0;
		}
		s.ended = false;
		if (!s.paused) {
			if (s.ready >= 2) resolve(); else s.waiters.push([resolve, reject]);
			return;
		}
		s.paused = false;
		mfireLater(el, 'play', s.gen);
		s.waiters.push([resolve, reject]);
		if (s.ready >= 2) {
			var gen = s.gen;
			setTimeout(function () {
				/* not twice: mOpen may have started it */
				if (s.gen === gen && !s.paused && s.timer === null)
					mStart(el, s);
			}, 0);
		} else if (s.err) {
			mSettle(s, false, new DOMException('The element has no supported sources.',
				'NotSupportedError'));
			s.paused = true;
		} else if (s.ready === 0 && s.net !== 2) {
			mfireLater(el, 'waiting', s.gen);
		}
	});
});
Object.setPrototypeOf(g.HTMLVideoElement.prototype, Media);
Object.setPrototypeOf(g.HTMLAudioElement.prototype, Media);
/* new Audio(src): an <audio preload=auto> */
if (typeof g.Audio !== 'function') {
	var AudioCtor = function Audio(src) {
		if (!(this instanceof AudioCtor)) throw new TypeError("Failed to construct 'Audio': Please use the 'new' operator");
		var a = document.createElement('audio');
		a.setAttribute('preload', 'auto');
		if (src !== undefined) a.src = src;
		return a;
	};
	AudioCtor.prototype = g.HTMLAudioElement.prototype;
	D(g, 'Audio', { value: AudioCtor, writable: true, configurable: true });
}
/* autoplay and preload=auto elements in the page start loading once it
 * is parsed, and so do <audio controls> and every <video> (unless
 * preload=none), so that controls show the duration and a video's box its
 * size before the first play: over HTTP only the headers (mProbe) unless
 * preload is auto (or empty) */
if (typeof document !== 'undefined' && document.addEventListener) {
	/* window listeners added before the document was wired (this file's:
	 * the media controls, sticky activation) are registered with it now,
	 * or real input of those types never reaches them */
	document.addEventListener('DOMContentLoaded', function () {
		var t;
		if (g._winListeners && typeof document.__msRegOnce === 'function')
			for (t in g._winListeners)
				if (Object.prototype.hasOwnProperty.call(g._winListeners, t))
					document.__msRegOnce(t, true);
	});
	document.addEventListener('DOMContentLoaded', function () {
		var l = document.querySelectorAll('audio[autoplay], audio[preload=auto], audio[controls], ' +
			'video'), i;
		var pre;
		for (i = 0; i < l.length; i++) {
			pre = l[i].getAttribute('preload');
			pre = pre === null ? 'metadata' : pre.toLowerCase();
			if (mst(l[i]).net === 0 && (l[i].autoplay || pre !== 'none'))
				mLoad(l[i], l[i].autoplay ? 0 :
					pre === 'auto' || pre === '' ? 1 : 2);
		}
	});
}
rs(g.HTMLVideoElement.prototype, 'poster');
rn(g.HTMLVideoElement.prototype, 'width', 'width', 0);
rn(g.HTMLVideoElement.prototype, 'height', 'height', 0);
acc(g.HTMLVideoElement.prototype, 'videoWidth', function () { return mst(this).vw; });
acc(g.HTMLVideoElement.prototype, 'videoHeight', function () { return mst(this).vh; });
Object.setPrototypeOf(Media, P);

/* Geolocation: no location device. */
if (g.navigator && !navigator.geolocation) {
	navigator.geolocation = {
		getCurrentPosition: function (ok, fail) {
			if (fail) {
				setTimeout(function () {
					fail({ code: 2, message: 'Position unavailable',
						PERMISSION_DENIED: 1,
						POSITION_UNAVAILABLE: 2, TIMEOUT: 3 });
				}, 0);
			}
		},
		watchPosition: function (ok, fail) {
			this.getCurrentPosition(ok, fail);
			return 1;
		},
		clearWatch: function () {}
	};
}

/* Media devices: none (port), as a browser on a machine with no camera or
 * microphone: getUserMedia rejects with NotFoundError, so pages show their
 * own "no camera" message instead of failing on an undefined property
 * (MDN's wasm-sobel webcam demo). */
if (g.navigator && !navigator.mediaDevices) {
	(function () {
		var md = Object.create(g.EventTarget ? g.EventTarget.prototype : Object.prototype);
		function none() {
			return Promise.reject(new DOMException('Requested device not found',
				'NotFoundError'));
		}
		md.getUserMedia = none;
		md.getDisplayMedia = function () {
			return Promise.reject(new DOMException('Not supported',
				'NotSupportedError'));
		};
		md.enumerateDevices = function () { return Promise.resolve([]); };
		md.getSupportedConstraints = function () { return {}; };
		md.ondevicechange = null;
		D(navigator, 'mediaDevices', { value: md, configurable: true, enumerable: true });
	})();
}

acc(EP, 'namespaceURI', function () {
	/* "": no namespace (documents made by new Document()) */
	return this.__ns === '' ? null : this.__ns || 'http://www.w3.org/1999/xhtml';
});
acc(EP, 'oninvalid', function () { return this.__oninv || null; },
	function (f) {
		if (this.__oninv) this.removeEventListener('invalid', this.__oninv);
		this.__oninv = typeof f === 'function' ? f : null;
		if (f) this.addEventListener('invalid', f);
	});
rs(g.HTMLImageElement.prototype, 'srcset');
rs(g.HTMLImageElement.prototype, 'sizes');

/* URLSearchParams: an ordered list of name/value pairs, form-encoded.
 * From here to the url-end mark is also what a worker gets as URL and
 * URLSearchParams (qjs_port_lazy_js "url" takes this text out). */
(function () {/*@url-begin*/
function enc(s) {
	return encodeURIComponent(s).replace(/%20/g, '+')
		.replace(/[!'()~]/g, function (c) {
			return '%' + c.charCodeAt(0).toString(16).toUpperCase();
		});
}
/* percent-decoding as the URL standard does it: each run of %XX escapes
 * decoded as UTF-8 (bad bytes give U+FFFD), anything else left as it is;
 * one bad escape (%2s) no longer leaves the whole string undecoded */
function dec(s) {
	s = s.replace(/\+/g, ' ');
	return s.replace(/(?:%[0-9A-Fa-f]{2})+/g, function (run) {
		try { return decodeURIComponent(run); } catch (e) {}
		var b = run.match(/%[0-9A-Fa-f]{2}/g).map(function (x) {
			return parseInt(x.substr(1), 16);
		});
		if (typeof TextDecoder === 'function')
			return new TextDecoder().decode(new Uint8Array(b));
		return run;
	});
}
/* WebIDL USVString: lone surrogates become U+FFFD */
function usv(s) {
	s = String(s);
	return s.toWellFormed ? s.toWellFormed() :
		s.replace(/[\ud800-\udbff](?![\udc00-\udfff])|(^|[^\ud800-\udbff])[\udc00-\udfff]/g,
			function (m, p) { return (p || '') + '\ufffd'; });
}
var USP = function URLSearchParams(init) {
	if (!(this instanceof USP))
		throw new TypeError("Constructor URLSearchParams requires 'new'");
	this._l = [];
	this._u = null;
	if (init === undefined || init === null) return;
	if (init instanceof USP) {
		this._l = init._l.map(function (p) { return [p[0], p[1]]; });
	} else if (typeof init === 'object' &&
			typeof init[Symbol.iterator] === 'function') {
		var a = Array.from(init), i;
		for (i = 0; i < a.length; i++) {
			if (!a[i] || a[i].length !== 2)
				throw new TypeError('Each pair needs two values');
			this._l.push([usv(a[i][0]), usv(a[i][1])]);
		}
	} else if (typeof init === 'object') {
		var k;
		for (k in init) {
			if (Object.prototype.hasOwnProperty.call(init, k))
				this._l.push([usv(k), usv(init[k])]);
		}
	} else {
		init = usv(init);
		this._parse(init.charAt(0) === '?' ? init.substr(1) : init);
	}
};
var UP = USP.prototype;
method(UP, '_parse', function (s) {
	var parts, i, eq, p;
	this._l = [];
	parts = s.split('&');
	for (i = 0; i < parts.length; i++) {
		p = parts[i];
		if (!p) continue;
		eq = p.indexOf('=');
		this._l.push(eq >= 0 ? [dec(p.substr(0, eq)), dec(p.substr(eq + 1))] :
			[dec(p), '']);
	}
});
/* a URL's searchParams writes back to its query */
method(UP, '_sync', function () {
	if (this._u) this._u._setQuery(this.toString());
});
method(UP, 'append', function (k, v) {
	this._l.push([usv(k), usv(v)]);
	this._sync();
});
method(UP, 'delete', function (k, v) {
	k = String(k);
	this._l = this._l.filter(function (p) {
		return !(p[0] === k && (v === undefined || p[1] === String(v)));
	});
	this._sync();
});
method(UP, 'get', function (k) {
	var i;
	k = String(k);
	for (i = 0; i < this._l.length; i++)
		if (this._l[i][0] === k) return this._l[i][1];
	return null;
});
method(UP, 'getAll', function (k) {
	k = String(k);
	return this._l.filter(function (p) { return p[0] === k; })
		.map(function (p) { return p[1]; });
});
method(UP, 'has', function (k, v) {
	k = String(k);
	return this._l.some(function (p) {
		return p[0] === k && (v === undefined || p[1] === String(v));
	});
});
method(UP, 'set', function (k, v) {
	var i, found = false, out = [];
	k = String(k);
	v = String(v);
	for (i = 0; i < this._l.length; i++) {
		if (this._l[i][0] !== k) {
			out.push(this._l[i]);
		} else if (!found) {
			out.push([k, v]);
			found = true;
		}
	}
	if (!found) out.push([k, v]);
	this._l = out;
	this._sync();
});
method(UP, 'sort', function () {
	var l = this._l.map(function (p, i) { return [p, i]; });
	l.sort(function (a, b) {
		return a[0][0] < b[0][0] ? -1 : a[0][0] > b[0][0] ? 1 : a[1] - b[1];
	});
	this._l = l.map(function (x) { return x[0]; });
	this._sync();
});
/* live iteration over the list, as WebIDL's pair iterators do: changes
 * made while iterating are seen (wpt urlsearchparams-foreach) */
method(UP, 'forEach', function (f, t) {
	var i;
	if (typeof f !== 'function') throw new TypeError('forEach needs a function');
	for (i = 0; i < this._l.length; i++)
		f.call(t, this._l[i][1], this._l[i][0], this);
});
var IterProto = Object.create(Object.getPrototypeOf(
	Object.getPrototypeOf([][Symbol.iterator]())));
D(IterProto, 'next', { writable: true, enumerable: true, configurable: true,
	value: function next() {
		var st = this.__usp;
		if (!st) throw new TypeError('Illegal invocation');
		if (st.i >= st.o._l.length) return { value: undefined, done: true };
		var p = st.o._l[st.i++];
		return { value: st.k === 0 ? p[0] : st.k === 1 ? p[1] : [p[0], p[1]],
			done: false };
	} });
D(IterProto, Symbol.toStringTag, { value: 'URLSearchParams Iterator',
	configurable: true });
function iter(o, k) {
	var it = Object.create(IterProto);
	D(it, '__usp', { value: { o: o, i: 0, k: k } });
	return it;
}
method(UP, 'entries', function () { return iter(this, 2); });
method(UP, 'keys', function () { return iter(this, 0); });
method(UP, 'values', function () { return iter(this, 1); });
method(UP, Symbol.iterator, UP.entries);
method(UP, 'toString', function () {
	return this._l.map(function (p) { return enc(p[0]) + '=' + enc(p[1]); })
		.join('&');
});
acc(UP, 'size', function () { return this._l.length; });
D(UP, Symbol.toStringTag, { value: 'URLSearchParams', configurable: true });
method(g, 'URLSearchParams', USP);

/* URL: the URL Standard's parser (url.spec.whatwg.org), written for this
 * port from the spec; IDNA (UTS #46) is in html5_idna.js, loaded when a
 * host is not plain ASCII.  NetSurf's own fetching still uses nsurl. */
var lazyLoad = g.__nsLazy;
var SPECIAL = { ftp: 21, file: null, http: 80, https: 443, ws: 80, wss: 443 };
function special(s) {
	return Object.prototype.hasOwnProperty.call(SPECIAL, s);
}
function defPort(s) { return special(s) ? SPECIAL[s] : null; }
var EOF = -1;
var S_SCHEME_START = 1, S_SCHEME = 2, S_NO_SCHEME = 3, S_SRA = 4,
	S_PATH_OR_AUTH = 5, S_RELATIVE = 6, S_REL_SLASH = 7, S_SAS = 8,
	S_SAIS = 9, S_AUTHORITY = 10, S_HOST = 11, S_HOSTNAME = 12,
	S_PORT = 13, S_FILE = 14, S_FILE_SLASH = 15, S_FILE_HOST = 16,
	S_PATH_START = 17, S_PATH = 18, S_OPAQUE = 19, S_QUERY = 20,
	S_FRAGMENT = 21;

/* percent-encode sets */
function setC0(c) { return c < 0x20 || c > 0x7e; }
function setFrag(c) {
	return setC0(c) || c === 0x20 || c === 0x22 || c === 0x3c ||
		c === 0x3e || c === 0x60;
}
function setQuery(c) {
	return setC0(c) || c === 0x20 || c === 0x22 || c === 0x23 ||
		c === 0x3c || c === 0x3e;
}
function setSpQuery(c) { return setQuery(c) || c === 0x27; }
function setPath(c) {
	return setQuery(c) || c === 0x3f || c === 0x5e || c === 0x60 ||
		c === 0x7b || c === 0x7d;
}
function setUser(c) {
	return setPath(c) || c === 0x2f || c === 0x3a || c === 0x3b ||
		c === 0x3d || c === 0x40 || (c >= 0x5b && c <= 0x5d) || c === 0x7c;
}
var HEX = '0123456789ABCDEF';
function pct(b) { return '%' + HEX.charAt(b >> 4) + HEX.charAt(b & 15); }
function penc(c, set) {
	if (!set(c)) return String.fromCodePoint(c);
	if (c < 0x80) return pct(c);
	if (c < 0x800) return pct(0xc0 | c >> 6) + pct(0x80 | c & 63);
	if (c < 0x10000)
		return pct(0xe0 | c >> 12) + pct(0x80 | c >> 6 & 63) +
			pct(0x80 | c & 63);
	return pct(0xf0 | c >> 18) + pct(0x80 | c >> 12 & 63) +
		pct(0x80 | c >> 6 & 63) + pct(0x80 | c & 63);
}
/* code points of a string (lone surrogates are U+FFFD already) */
function cps(s) {
	var a = [], i, c, d;
	for (i = 0; i < s.length; i++) {
		c = s.charCodeAt(i);
		if (c >= 0xd800 && c <= 0xdbff && i + 1 < s.length) {
			d = s.charCodeAt(i + 1);
			if (d >= 0xdc00 && d <= 0xdfff) {
				c = 0x10000 + ((c - 0xd800) << 10) + (d - 0xdc00);
				i++;
			}
		}
		a.push(c);
	}
	return a;
}
function encStr(s, set) {
	var a = cps(s), o = '', i;
	for (i = 0; i < a.length; i++) o += penc(a[i], set);
	return o;
}
/* UTF-8 decode without BOM, U+FFFD for each maximal bad subpart */
function utf8dec(b) {
	var o = [], i = 0, c, n, need, lo, hi, s = '', j;
	while (i < b.length) {
		c = b[i++];
		if (c < 0x80) { o.push(c); continue; }
		lo = 0x80; hi = 0xbf;
		if (c >= 0xc2 && c <= 0xdf) { need = 1; n = c & 0x1f; }
		else if (c >= 0xe0 && c <= 0xef) {
			need = 2; n = c & 0xf;
			if (c === 0xe0) lo = 0xa0;
			if (c === 0xed) hi = 0x9f;
		} else if (c >= 0xf0 && c <= 0xf4) {
			need = 3; n = c & 7;
			if (c === 0xf0) lo = 0x90;
			if (c === 0xf4) hi = 0x8f;
		} else { o.push(0xfffd); continue; }
		while (need > 0) {
			if (i >= b.length || b[i] < lo || b[i] > hi) {
				n = -1;
				break;
			}
			n = (n << 6) | (b[i++] & 0x3f);
			lo = 0x80; hi = 0xbf;
			need--;
		}
		o.push(n < 0 ? 0xfffd : n);
	}
	for (j = 0; j < o.length; j += 4096)
		s += String.fromCodePoint.apply(null, o.slice(j, j + 4096));
	return s;
}
/* bytes of the UTF-8 encoding of s, %XX decoded */
function pctDecode(s) {
	var a = cps(s), b = [], i, c, h;
	for (i = 0; i < a.length; i++) {
		c = a[i];
		if (c === 0x25 && i + 2 < a.length + 0 &&
				/^[0-9A-Fa-f]{2}$/.test(String.fromCharCode(a[i + 1] || 0,
					a[i + 2] || 0))) {
			b.push(parseInt(String.fromCharCode(a[i + 1], a[i + 2]), 16));
			i += 2;
		} else if (c < 0x80) b.push(c);
		else {
			h = penc(c, setC0).split('%');
			for (c = 1; c < h.length; c++) b.push(parseInt(h[c], 16));
		}
	}
	return b;
}

/* ---- hosts ---- */
function v4num(s) {
	var r = 10;
	if (s === '') return null;
	if (/^0[xX]/.test(s)) { s = s.substr(2); r = 16; }
	else if (s.length > 1 && s.charAt(0) === '0') { s = s.substr(1); r = 8; }
	if (s === '') return 0;
	if (!(r === 10 ? /^[0-9]+$/ : r === 16 ? /^[0-9A-Fa-f]+$/ :
			/^[0-7]+$/).test(s))
		return null;
	return parseInt(s, r);
}
function endsInNumber(s) {
	var p = s.split('.'), last;
	if (p[p.length - 1] === '') {
		if (p.length === 1) return false;
		p.pop();
	}
	last = p[p.length - 1];
	if (last !== '' && /^[0-9]+$/.test(last)) return true;
	return v4num(last) !== null;
}
function v4parse(s) {
	var p = s.split('.'), n = [], i, v;
	if (p[p.length - 1] === '' && p.length > 1) p.pop();
	if (p.length > 4) return null;
	for (i = 0; i < p.length; i++) {
		v = v4num(p[i]);
		if (v === null) return null;
		n.push(v);
	}
	for (i = 0; i < n.length - 1; i++) if (n[i] > 255) return null;
	if (n[n.length - 1] >= Math.pow(256, 5 - n.length)) return null;
	v = n[n.length - 1];
	for (i = 0; i < n.length - 1; i++) v += n[i] * Math.pow(256, 3 - i);
	return [v >>> 24, v >>> 16 & 255, v >>> 8 & 255, v & 255].join('.');
}
function hexv(c) {
	if (c >= 0x30 && c <= 0x39) return c - 0x30;
	if (c >= 0x41 && c <= 0x46) return c - 0x37;
	if (c >= 0x61 && c <= 0x66) return c - 0x57;
	return -1;
}
function v6parse(s) {
	var a = [0, 0, 0, 0, 0, 0, 0, 0], pi = 0, comp = null, p = 0,
		c = cps(s), v, len, seen, v4, d, sw, t;
	function at(i) { return i < c.length ? c[i] : EOF; }
	if (at(p) === 0x3a) {
		if (at(p + 1) !== 0x3a) return null;
		p += 2;
		comp = ++pi;
	}
	while (at(p) !== EOF) {
		if (pi === 8) return null;
		if (at(p) === 0x3a) {
			if (comp !== null) return null;
			p++;
			comp = ++pi;
			continue;
		}
		v = len = 0;
		while (len < 4 && hexv(at(p)) >= 0) {
			v = v * 16 + hexv(at(p));
			p++;
			len++;
		}
		if (at(p) === 0x2e) {
			if (len === 0) return null;
			p -= len;
			if (pi > 6) return null;
			seen = 0;
			while (at(p) !== EOF) {
				v4 = null;
				if (seen > 0) {
					if (at(p) === 0x2e && seen < 4) p++;
					else return null;
				}
				d = at(p) - 0x30;
				if (d < 0 || d > 9) return null;
				while ((d = at(p) - 0x30) >= 0 && d <= 9) {
					if (v4 === null) v4 = d;
					else if (v4 === 0) return null;
					else v4 = v4 * 10 + d;
					if (v4 > 255) return null;
					p++;
				}
				a[pi] = a[pi] * 0x100 + v4;
				seen++;
				if (seen === 2 || seen === 4) pi++;
			}
			if (seen !== 4) return null;
			break;
		} else if (at(p) === 0x3a) {
			p++;
			if (at(p) === EOF) return null;
		} else if (at(p) !== EOF) {
			return null;
		}
		a[pi++] = v;
	}
	if (comp !== null) {
		sw = pi - comp;
		pi = 7;
		while (pi !== 0 && sw > 0) {
			t = a[pi];
			a[pi] = a[comp + sw - 1];
			a[comp + sw - 1] = t;
			pi--;
			sw--;
		}
	} else if (pi !== 8) {
		return null;
	}
	return a;
}
function v6ser(a) {
	var best = -1, bl = 1, i, j, o = '', ign = false;
	for (i = 0; i < 8; i++) {
		if (a[i] !== 0) continue;
		for (j = i; j < 8 && a[j] === 0; j++) {}
		if (j - i > bl) { best = i; bl = j - i; }
		i = j;
	}
	for (i = 0; i < 8; i++) {
		if (ign && a[i] === 0) continue;
		ign = false;
		if (i === best) {
			o += i === 0 ? '::' : ':';
			ign = true;
			continue;
		}
		o += a[i].toString(16);
		if (i !== 7) o += ':';
	}
	return o;
}
function toAscii(d) {
	var r;
	/* an ASCII domain is only lowercased, even with bad "xn--" labels
	 * (as browsers do; wpt urltestdata "Domain is ASCII, but a label
	 * is invalid IDNA") */
	if (!/[^\x00-\x7f]/.test(d))
		return d.toLowerCase();
	if (typeof g.__nsIdna !== 'function' && lazyLoad) lazyLoad('idna');
	if (typeof g.__nsIdna !== 'function') return null;
	r = g.__nsIdna(d, false);
	return r === '' ? null : r;
}
function hostParse(s, opaque) {
	var a, d;
	if (s.charAt(0) === '[') {
		if (s.charAt(s.length - 1) !== ']') return null;
		a = v6parse(s.substring(1, s.length - 1));
		return a ? '[' + v6ser(a) + ']' : null;
	}
	if (opaque) {
		if (/[\x00\t\n\r #\/:<>?@[\\\]^|]/.test(s)) return null;
		return encStr(s, setC0);
	}
	d = /^[\x00-\x7f]*$/.test(s) && s.indexOf('%') < 0 ? s :
		utf8dec(pctDecode(s));
	d = toAscii(d);
	if (d === null || /[\x00-\x20#%\/:<>?@[\\\]^|\x7f]/.test(d)) return null;
	if (endsInNumber(d)) return v4parse(d);
	return d;
}

/* ---- the basic URL parser ---- */
function isAlpha(c) {
	return (c >= 0x41 && c <= 0x5a) || (c >= 0x61 && c <= 0x7a);
}
function isDigit(c) { return c >= 0x30 && c <= 0x39; }
function drive(s, norm) {
	return s.length === 2 && /^[A-Za-z]$/.test(s.charAt(0)) &&
		(s.charAt(1) === ':' || (!norm && s.charAt(1) === '|'));
}
/* the code points from p on start with a Windows drive letter */
function startsDrive(c, p) {
	var t = c[p + 2];
	return p + 1 < c.length && isAlpha(c[p]) &&
		(c[p + 1] === 0x3a || c[p + 1] === 0x7c) &&
		(p + 2 === c.length || t === 0x2f || t === 0x5c || t === 0x3f ||
			t === 0x23);
}
function shorten(u) {
	if (u.scheme === 'file' && u.path.length === 1 && drive(u.path[0], true))
		return;
	u.path.pop();
}
function dot1(b) { return b === '.' || b.toLowerCase() === '%2e'; }
function dot2(b) {
	b = b.toLowerCase();
	return b === '..' || b === '.%2e' || b === '%2e.' || b === '%2e%2e';
}
function newRec() {
	return { scheme: '', user: '', pass: '', host: null, port: null,
		path: [], query: null, frag: null };
}
function copyRec(u) {
	return { scheme: u.scheme, user: u.user, pass: u.pass, host: u.host,
		port: u.port, path: typeof u.path === 'string' ? u.path :
		u.path.slice(), query: u.query, frag: u.frag };
}
/* the URL record, or null; with a state override, url is changed in
 * place and the result is null for failure, anything else otherwise */
/* Fast path, for speed on slow machines: URLs the state machine would
 * give back unchanged (printable ASCII, http/https/ws/wss/ftp, a plain
 * lowercase host, no userinfo, no dot segments, nothing to escape), and
 * plain relative paths against such a base.  undefined: not one of
 * those, use the state machine. */
var F_ABS = /^(https?|wss?|ftp):\/\/([a-z0-9\-.]+)(?::([0-9]{1,5}))?(\/[A-Za-z0-9\-._~!$&'()*+,;=:@\/%\[\]|]*)?(?:\?([!$-&(-;=?-\[\]-_a-z{|}~]*))?(?:#([!#-;=?-_a-z{-~]*))?$/;
var F_REL = /^([A-Za-z0-9\-._~!$&'()*+,;=@%\[\]|][A-Za-z0-9\-._~!$&'()*+,;=:@\/%\[\]|]*|\/[A-Za-z0-9\-._~!$&'()*+,;=:@%\[\]|][A-Za-z0-9\-._~!$&'()*+,;=:@\/%\[\]|]*)(?:\?([!$-&(-;=?-\[\]-_a-z{|}~]*))?(?:#([!#-;=?-_a-z{-~]*))?$/;
var F_DOTS = /(^|\/)(\.|%2e){1,2}(\/|$)/i;
function fastParse(input, base) {
	var m, r, n, path;
	/* an absolute one: a base makes no difference to these */
	m = F_ABS.exec(input);
	if (m) {
		if (F_DOTS.test(m[4] || '') || endsInNumber(m[2]))
			return undefined;
		r = newRec();
		r.scheme = m[1];
		r.host = m[2];
		if (m[3] !== undefined) {
			n = parseInt(m[3], 10);
			if (n > 65535) return undefined;
			r.port = n === SPECIAL[m[1]] ? null : n;
		}
		r.path = m[4] ? m[4].substr(1).split('/') : [''];
	} else {
		/* relative: the base must be a special non-file URL */
		if (!base || base.host === null || base.scheme === 'file' ||
				!special(base.scheme) || typeof base.path === 'string')
			return undefined;
		m = F_REL.exec(input);
		if (!m || F_DOTS.test(m[1]) ||
				/^[A-Za-z][A-Za-z0-9+.\-]*:/.test(m[1]))
			return undefined;
		r = copyRec(base);
		r.query = r.frag = null;
		if (m[1].charAt(0) === '/') {
			r.path = m[1].substr(1).split('/');
		} else {
			path = base.path.slice(0, base.path.length - 1);
			r.path = path.concat(m[1].split('/'));
		}
		m = [m[0], 0, 0, 0, 0, m[2], m[3]];
	}
	if (m[5] !== undefined) r.query = m[5];
	if (m[6] !== undefined) r.frag = m[6];
	return r;
}
/* parsed bases, by string: pages resolve many URLs against one base */
var baseCache = {}, baseCacheN = 0;
function parseBase(s) {
	var r;
	if (Object.prototype.hasOwnProperty.call(baseCache, s))
		return baseCache[s];
	r = basicParse(s, null);
	if (baseCacheN >= 32) {
		baseCache = {};
		baseCacheN = 0;
	}
	baseCache[s] = r;
	baseCacheN++;
	return r;
}
function basicParse(input, base, url, over) {
	var c, s, p, buf = '', at = false, inBr = false, pwTok = false,
		state, sp, h, i, b, OK = 1;
	if (!url) {
		s = fastParse(input, base);
		if (s !== undefined) return s;
		url = newRec();
		input = input.replace(/^[\x00-\x20]+|[\x00-\x20]+$/g, '');
	}
	input = input.replace(/[\t\n\r]/g, '');
	s = cps(input);
	state = over || S_SCHEME_START;
	for (p = 0; ; p++) {
		c = p < s.length ? s[p] : EOF;
		sp = special(url.scheme);
		switch (state) {
		case S_SCHEME_START:
			if (isAlpha(c)) {
				buf += String.fromCharCode(c).toLowerCase();
				state = S_SCHEME;
			} else if (!over) {
				state = S_NO_SCHEME;
				p--;
			} else return null;
			break;
		case S_SCHEME:
			if (isAlpha(c) || isDigit(c) || c === 0x2b || c === 0x2d ||
					c === 0x2e) {
				buf += String.fromCharCode(c).toLowerCase();
			} else if (c === 0x3a) {
				if (over) {
					if (sp !== special(buf)) return OK;
					if ((url.user || url.pass || url.port !== null) &&
							buf === 'file')
						return OK;
					if (url.scheme === 'file' && url.host === '')
						return OK;
				}
				url.scheme = buf;
				if (over) {
					if (url.port === defPort(buf)) url.port = null;
					return OK;
				}
				buf = '';
				sp = special(url.scheme);
				if (url.scheme === 'file') {
					state = S_FILE;
				} else if (sp && base && base.scheme === url.scheme) {
					state = S_SRA;
				} else if (sp) {
					state = S_SAS;
				} else if (s[p + 1] === 0x2f) {
					state = S_PATH_OR_AUTH;
					p++;
				} else {
					url.path = '';
					state = S_OPAQUE;
				}
			} else if (!over) {
				buf = '';
				state = S_NO_SCHEME;
				p = -1;
			} else return null;
			break;
		case S_NO_SCHEME:
			if (!base || (typeof base.path === 'string' && c !== 0x23))
				return null;
			if (typeof base.path === 'string' && c === 0x23) {
				url.scheme = base.scheme;
				url.path = base.path;
				url.query = base.query;
				url.frag = '';
				state = S_FRAGMENT;
			} else if (base.scheme !== 'file') {
				state = S_RELATIVE;
				p--;
			} else {
				state = S_FILE;
				p--;
			}
			break;
		case S_SRA:
			if (c === 0x2f && s[p + 1] === 0x2f) {
				state = S_SAIS;
				p++;
			} else {
				state = S_RELATIVE;
				p--;
			}
			break;
		case S_PATH_OR_AUTH:
			if (c === 0x2f) state = S_AUTHORITY;
			else {
				state = S_PATH;
				p--;
			}
			break;
		case S_RELATIVE:
			url.scheme = base.scheme;
			sp = special(url.scheme);
			if (c === 0x2f || (sp && c === 0x5c)) {
				state = S_REL_SLASH;
			} else {
				url.user = base.user;
				url.pass = base.pass;
				url.host = base.host;
				url.port = base.port;
				url.path = base.path.slice();
				url.query = base.query;
				if (c === 0x3f) {
					url.query = '';
					state = S_QUERY;
				} else if (c === 0x23) {
					url.frag = '';
					state = S_FRAGMENT;
				} else if (c !== EOF) {
					url.query = null;
					shorten(url);
					state = S_PATH;
					p--;
				}
			}
			break;
		case S_REL_SLASH:
			if (sp && (c === 0x2f || c === 0x5c)) {
				state = S_SAIS;
			} else if (c === 0x2f) {
				state = S_AUTHORITY;
			} else {
				url.user = base.user;
				url.pass = base.pass;
				url.host = base.host;
				url.port = base.port;
				state = S_PATH;
				p--;
			}
			break;
		case S_SAS:
			state = S_SAIS;
			if (c === 0x2f && s[p + 1] === 0x2f) p++;
			else p--;
			break;
		case S_SAIS:
			if (c !== 0x2f && c !== 0x5c) {
				state = S_AUTHORITY;
				p--;
			}
			break;
		case S_AUTHORITY:
			if (c === 0x40) {
				if (at) buf = '%40' + buf;
				at = true;
				b = cps(buf);
				for (i = 0; i < b.length; i++) {
					if (b[i] === 0x3a && !pwTok) {
						pwTok = true;
						continue;
					}
					if (pwTok) url.pass += penc(b[i], setUser);
					else url.user += penc(b[i], setUser);
				}
				buf = '';
			} else if (c === EOF || c === 0x2f || c === 0x3f || c === 0x23 ||
					(sp && c === 0x5c)) {
				if (at && buf === '') return null;
				p -= cps(buf).length + 1;
				buf = '';
				state = S_HOST;
			} else {
				buf += String.fromCodePoint(c);
			}
			break;
		case S_HOST:
		case S_HOSTNAME:
			if (over && url.scheme === 'file') {
				p--;
				state = S_FILE_HOST;
			} else if (c === 0x3a && !inBr) {
				if (buf === '') return null;
				if (over === S_HOSTNAME) return null;
				h = hostParse(buf, !sp);
				if (h === null) return null;
				url.host = h;
				buf = '';
				state = S_PORT;
			} else if (c === EOF || c === 0x2f || c === 0x3f || c === 0x23 ||
					(sp && c === 0x5c)) {
				p--;
				if (sp && buf === '') return null;
				if (over && buf === '' &&
						(url.user || url.pass || url.port !== null))
					return OK;
				h = hostParse(buf, !sp);
				if (h === null) return null;
				url.host = h;
				buf = '';
				state = S_PATH_START;
				if (over) return OK;
			} else {
				if (c === 0x5b) inBr = true;
				if (c === 0x5d) inBr = false;
				buf += String.fromCodePoint(c);
			}
			break;
		case S_PORT:
			if (isDigit(c)) {
				buf += String.fromCharCode(c);
			} else if (c === EOF || c === 0x2f || c === 0x3f || c === 0x23 ||
					(sp && c === 0x5c) || over) {
				if (buf !== '') {
					i = parseInt(buf, 10);
					if (i > 65535) return null;
					url.port = i === defPort(url.scheme) ? null : i;
					buf = '';
					if (over) return OK;
				}
				if (over) return null;
				state = S_PATH_START;
				p--;
			} else return null;
			break;
		case S_FILE:
			url.scheme = 'file';
			url.host = '';
			if (c === 0x2f || c === 0x5c) {
				state = S_FILE_SLASH;
			} else if (base && base.scheme === 'file') {
				url.host = base.host;
				url.path = base.path.slice();
				url.query = base.query;
				if (c === 0x3f) {
					url.query = '';
					state = S_QUERY;
				} else if (c === 0x23) {
					url.frag = '';
					state = S_FRAGMENT;
				} else if (c !== EOF) {
					url.query = null;
					if (!startsDrive(s, p)) shorten(url);
					else url.path = [];
					state = S_PATH;
					p--;
				}
			} else {
				state = S_PATH;
				p--;
			}
			break;
		case S_FILE_SLASH:
			if (c === 0x2f || c === 0x5c) {
				state = S_FILE_HOST;
			} else {
				if (base && base.scheme === 'file') {
					url.host = base.host;
					if (!startsDrive(s, p) && base.path.length &&
							drive(base.path[0], true))
						url.path.push(base.path[0]);
				}
				state = S_PATH;
				p--;
			}
			break;
		case S_FILE_HOST:
			if (c === EOF || c === 0x2f || c === 0x5c || c === 0x3f ||
					c === 0x23) {
				p--;
				if (!over && drive(buf, false)) {
					state = S_PATH;
				} else if (buf === '') {
					url.host = '';
					if (over) return OK;
					state = S_PATH_START;
				} else {
					h = hostParse(buf, !sp);
					if (h === null) return null;
					if (h === 'localhost') h = '';
					url.host = h;
					if (over) return OK;
					buf = '';
					state = S_PATH_START;
				}
			} else {
				buf += String.fromCodePoint(c);
			}
			break;
		case S_PATH_START:
			if (sp) {
				state = S_PATH;
				if (c !== 0x2f && c !== 0x5c) p--;
			} else if (!over && c === 0x3f) {
				url.query = '';
				state = S_QUERY;
			} else if (!over && c === 0x23) {
				url.frag = '';
				state = S_FRAGMENT;
			} else if (c !== EOF) {
				state = S_PATH;
				if (c !== 0x2f) p--;
			} else if (over && url.host === null) {
				url.path.push('');
			}
			break;
		case S_PATH:
			if (c === EOF || c === 0x2f || (sp && c === 0x5c) ||
					(!over && (c === 0x3f || c === 0x23))) {
				i = c === 0x2f || (sp && c === 0x5c);
				if (dot2(buf)) {
					shorten(url);
					if (!i) url.path.push('');
				} else if (dot1(buf)) {
					if (!i) url.path.push('');
				} else {
					if (url.scheme === 'file' && !url.path.length &&
							drive(buf, false))
						buf = buf.charAt(0) + ':';
					url.path.push(buf);
				}
				buf = '';
				if (c === 0x3f) {
					url.query = '';
					state = S_QUERY;
				}
				if (c === 0x23) {
					url.frag = '';
					state = S_FRAGMENT;
				}
			} else {
				buf += penc(c, setPath);
			}
			break;
		case S_OPAQUE:
			if (c === 0x3f) {
				url.query = '';
				state = S_QUERY;
			} else if (c === 0x23) {
				url.frag = '';
				state = S_FRAGMENT;
			} else if (c === 0x20) {
				url.path += s[p + 1] === 0x3f || s[p + 1] === 0x23 ?
					'%20' : ' ';
			} else if (c !== EOF) {
				url.path += penc(c, setC0);
			}
			break;
		case S_QUERY:
			if ((!over && c === 0x23) || c === EOF) {
				if (c === 0x23) {
					url.frag = '';
					state = S_FRAGMENT;
				}
			} else {
				url.query += penc(c, sp ? setSpQuery : setQuery);
			}
			break;
		case S_FRAGMENT:
			if (c !== EOF) url.frag += penc(c, setFrag);
			break;
		}
		if (p >= s.length) break;
	}
	return over ? OK : url;
}
function pathStr(u) {
	return typeof u.path === 'string' ? u.path :
		u.path.length ? '/' + u.path.join('/') : '';
}
function serialize(u, noFrag) {
	var o = u.scheme + ':';
	if (u.host !== null) {
		o += '//';
		if (u.user || u.pass) {
			o += u.user;
			if (u.pass) o += ':' + u.pass;
			o += '@';
		}
		o += u.host;
		if (u.port !== null) o += ':' + u.port;
	} else if (typeof u.path !== 'string' && u.path.length > 1 &&
			u.path[0] === '') {
		o += '/.';
	}
	o += pathStr(u);
	if (u.query !== null) o += '?' + u.query;
	if (!noFrag && u.frag !== null) o += '#' + u.frag;
	return o;
}
function origin(u) {
	var p;
	if (u.scheme === 'blob') {
		p = basicParse(pathStr(u), null);
		return p && (p.scheme === 'http' || p.scheme === 'https') ?
			origin(p) : 'null';
	}
	if (/^(ftp|https?|wss?)$/.test(u.scheme))
		return u.scheme + '://' + u.host + (u.port !== null ? ':' + u.port : '');
	return 'null';
}
function noCreds(u) {
	return u.host === null || u.host === '' || u.scheme === 'file';
}

var URLc = function URL(u, base) {
	var b = null, r;
	if (!(this instanceof URLc))
		throw new TypeError("Constructor URL requires 'new'");
	if (arguments.length < 1)
		throw new TypeError("Failed to construct 'URL': 1 argument required");
	if (base !== undefined) {
		b = parseBase(usv(base));
		if (b === null) throw new TypeError('Invalid base URL: ' + base);
	}
	r = basicParse(usv(u), b);
	if (r === null) throw new TypeError('Invalid URL: ' + u);
	D(this, '_r', { value: r, writable: true });
	D(this, '_sp', { value: null, writable: true });
};
var LP = URLc.prototype;
function rec(o) {
	if (!o || !o._r || !(o instanceof URLc))
		throw new TypeError('Illegal invocation');
	return o._r;
}
function spUpdate(o) {
	if (o._sp) o._sp._parse(o._r.query === null ? '' : o._r.query);
}
/* URLSearchParams' update steps */
method(LP, '_setQuery', function (q) {
	this._r.query = q === '' ? null : q;
});
acc(LP, 'href', function () { return serialize(rec(this)); }, function (v) {
	var r;
	rec(this);
	r = basicParse(usv(v), null);
	if (r === null) throw new TypeError('Invalid URL: ' + v);
	this._r = r;
	spUpdate(this);
});
acc(LP, 'origin', function () { return origin(rec(this)); });
acc(LP, 'protocol', function () { return rec(this).scheme + ':'; },
	function (v) { basicParse(usv(v) + ':', null, rec(this), S_SCHEME_START); });
acc(LP, 'username', function () { return rec(this).user; }, function (v) {
	var r = rec(this);
	if (!noCreds(r)) r.user = encStr(usv(v), setUser);
});
acc(LP, 'password', function () { return rec(this).pass; }, function (v) {
	var r = rec(this);
	if (!noCreds(r)) r.pass = encStr(usv(v), setUser);
});
/* the setters parse into the URL itself, as the spec does: a parse that
 * fails part way keeps what it changed before ("example.com:" sets the
 * host, then fails on the empty port) */
function setPart(o, v, st, prep) {
	var r = rec(o);
	if (prep) prep(r);
	basicParse(v, null, r, st);
}
acc(LP, 'host', function () {
	var r = rec(this);
	if (r.host === null) return '';
	return r.port === null ? r.host : r.host + ':' + r.port;
}, function (v) {
	if (typeof rec(this).path === 'string') return;
	setPart(this, usv(v), S_HOST);
});
acc(LP, 'hostname', function () {
	var r = rec(this);
	return r.host === null ? '' : r.host;
}, function (v) {
	if (typeof rec(this).path === 'string') return;
	setPart(this, usv(v), S_HOSTNAME);
});
acc(LP, 'port', function () {
	var r = rec(this);
	return r.port === null ? '' : String(r.port);
}, function (v) {
	var r = rec(this);
	if (noCreds(r)) return;
	v = usv(v);
	if (v === '') r.port = null;
	else setPart(this, v, S_PORT);
});
acc(LP, 'pathname', function () { return pathStr(rec(this)); },
	function (v) {
		if (typeof rec(this).path === 'string') return;
		setPart(this, usv(v), S_PATH_START, function (t) { t.path = []; });
	});
acc(LP, 'search', function () {
	var q = rec(this).query;
	return q === null || q === '' ? '' : '?' + q;
}, function (v) {
	var r = rec(this);
	v = usv(v);
	if (v === '') {
		r.query = null;
		if (this._sp) this._sp._l = [];
		return;
	}
	if (v.charAt(0) === '?') v = v.substr(1);
	setPart(this, v, S_QUERY, function (t) { t.query = ''; });
	spUpdate(this);
});
acc(LP, 'searchParams', function () {
	var r = rec(this);
	if (!this._sp) {
		/* the query as it is: a leading "?" in it is data */
		this._sp = new USP();
		this._sp._parse(r.query === null ? '' : r.query);
		this._sp._u = this;
	}
	return this._sp;
});
acc(LP, 'hash', function () {
	var f = rec(this).frag;
	return f === null || f === '' ? '' : '#' + f;
}, function (v) {
	var r = rec(this);
	v = usv(v);
	if (v === '') {
		r.frag = null;
		return;
	}
	if (v.charAt(0) === '#') v = v.substr(1);
	setPart(this, v, S_FRAGMENT, function (t) { t.frag = ''; });
});
method(LP, 'toString', function toString() { return serialize(rec(this)); });
method(LP, 'toJSON', function toJSON() { return serialize(rec(this)); });
D(LP, Symbol.toStringTag, { value: 'URL', configurable: true });
method(URLc, 'canParse', function canParse(u, base) {
	var b = null;
	if (arguments.length < 1)
		throw new TypeError("'canParse' needs 1 argument");
	if (base !== undefined && (b = parseBase(usv(base))) === null)
		return false;
	return basicParse(usv(u), b) !== null;
});
method(URLc, 'parse', function parse(u, base) {
	var b = null, r, o;
	if (arguments.length < 1)
		throw new TypeError("'parse' needs 1 argument");
	if (base !== undefined && (b = parseBase(usv(base))) === null)
		return null;
	r = basicParse(usv(u), b);
	if (r === null) return null;
	o = Object.create(LP);
	D(o, '_r', { value: r, writable: true });
	D(o, '_sp', { value: null, writable: true });
	return o;
});
method(g, 'URL', URLc);/*@url-end*/
})();

/* CSSOM over libcss (__msCssParse, __msCssProps): what libcss parses is
 * supported, what it drops is not.  css3test.com and browserscore.dev
 * test features through these: 'prop' in el.style, assigning a value and
 * reading style.length, CSS.supports() and <style>.sheet.cssRules. */
(function () {
/* (a loop, not replace() with a callback: setup runs it for every property
 * in every realm, which slow machines feel; same result as
 * n.replace(/-([a-z])/g, upper)) */
function camel(n) {
	var r, i, c, d;
	if (n.indexOf('-') < 0) return n;
	r = '';
	for (i = 0; i < n.length; i++) {
		c = n.charAt(i);
		if (c === '-' && i + 1 < n.length) {
			d = n.charCodeAt(i + 1);
			if (d >= 97 && d <= 122) {
				r += n.charAt(++i).toUpperCase();
				continue;
			}
		}
		r += c;
	}
	return r;
}
function dashed(n) {
	return n.replace(/([A-Z])/g, '-$1').toLowerCase();
}
/* whether one declaration survives libcss; with computed, whether it is
 * one libcss acts on (2: recognised, kept, but not computed yet) */
function declOk(name, value, computed) {
	var r;
	if (/^--/.test(name)) return true;
	r = __msCssParse(name + ':' + value, true);
	return r.length >= 3 && (computed ? r[2] === 1 : r[2] > 0);
}
/* el.style.setProperty (longboard_qjs.c) drops values libcss rejects, as
 * browsers do; it used to keep anything, and pages read it back */
D(g, '__nsDeclOk', { value: declOk });

/* flex and its longhands in el.style (port).  An inline style is kept as
 * its text, so: flex is composed from flex-grow/-shrink/-basis when read,
 * a longhand comes from flex, setting a longhand splits flex into all
 * three first, setting flex drops the longhands, and a unitless 0 basis
 * reads as 0px (CSSOM serialization; wpt css-flexbox/parsing). */
var FLEXL = ['flex-grow', 'flex-shrink', 'flex-basis'];
var CSSWIDE = /^(inherit|initial|unset|revert|revert-layer)$/i;
function zpx(b) { return b === '0' ? '0px' : b; }
function flexParts(v) {
	var t = String(v).trim(), w = [], d = 0, cur = '', i, ch, gr = null,
		sh = null, ba = null, num = /^[+-]?(\d+\.?\d*|\.\d+)(e[+-]?\d+)?$/i;
	if (/^none$/i.test(t)) return ['0', '0', 'auto'];
	if (/^auto$/i.test(t)) return ['1', '1', 'auto'];
	if (CSSWIDE.test(t)) return null;
	for (i = 0; i < t.length; i++) {
		ch = t.charAt(i);
		if (ch === '(') d++;
		else if (ch === ')') d--;
		if (/\s/.test(ch) && d === 0) {
			if (cur) w.push(cur);
			cur = '';
		} else cur += ch;
	}
	if (cur) w.push(cur);
	/* a math function of numbers alone is a factor, never a basis */
	var isn = function (s) {
		if (num.test(s)) return true;
		if (!/^[a-z-]+\(/i.test(s)) return false;
		return !/[\d.]\s*(%|[a-z])/i.test(s.replace(/[a-z-]+\(/gi, '('));
	};
	for (i = 0; i < w.length; i++) {
		if (isn(w[i]) && gr === null) gr = w[i];
		else if (isn(w[i]) && sh === null && i > 0 && w[i - 1] === gr)
			sh = w[i];
		else if (ba === null) ba = w[i];
		else return null;
	}
	if (ba !== null && isn(ba) && !(num.test(ba) && parseFloat(ba) === 0))
		return null;
	if (gr === null) return ['1', '1', ba];
	return [gr, sh === null ? '1' : sh, ba === null ? '0%' : ba];
}
/* flex-flow: [direction, wrap]; serialized without its defaults */
function flowParts(v) {
	var w = String(v).trim().split(/\s+/), d = null, x = null, i;
	if (CSSWIDE.test(String(v).trim())) return null;
	for (i = 0; i < w.length; i++) {
		if (/^(row|row-reverse|column|column-reverse)$/i.test(w[i]) && d === null)
			d = w[i].toLowerCase();
		else if (/^(nowrap|wrap|wrap-reverse)$/i.test(w[i]) && x === null)
			x = w[i].toLowerCase();
		else return null;
	}
	return [d || 'row', x || 'nowrap'];
}
var SHORT = {
	'flex': { l: FLEXL, parts: flexParts, join: function (p) {
		return p[0] + ' ' + p[1] + ' ' + zpx(p[2]);
	} },
	'flex-flow': { l: ['flex-direction', 'flex-wrap'], parts: flowParts,
		join: function (p) {
			var o = [];
			if (p[0] !== 'row') o.push(p[0]);
			if (p[1] !== 'nowrap') o.push(p[1]);
			return o.length ? o.join(' ') : 'row';
		} }
};
var LONG = {};
(function () {
	var k, i;
	for (k in SHORT) for (i = 0; i < SHORT[k].l.length; i++) LONG[SHORT[k].l[i]] = k;
})();
/* numbers read back as browsers serialize them: "23.4e5" -> "2340000",
 * ".5em" -> "0.5em", "1.50" -> "1.5", "+1" -> "1" (whole number tokens
 * only, not inside names, strings or hex colours) */
function canonNum(r) {
	if (!/[\d.]/.test(r) || /["'#\\]|url\(/i.test(r)) return r;
	return r.replace(/(^|[\s(,/])([+-]?(?:\d+\.?\d*|\.\d+)(?:[eE][+-]?\d+)?)(?=[a-zA-Z%]*(?:$|[\s),/]))/g,
		function (m, pre, n) {
			var v = +n;
			return isFinite(v) ? pre + String(v === 0 ? 0 : v) : m;
		});
}
D(g, '__nsSpecGet', { configurable: true, value: function (n, r, raw) {
	var sh = SHORT[n], p, v, i, h;
	if (sh) {
		if (r) {
			p = sh.parts(r);
			return p ? sh.join(p) : r;
		}
		v = [];
		for (i = 0; i < sh.l.length; i++) {
			h = raw(sh.l[i]);
			if (!h) return '';
			v.push(h);
		}
		return canonNum(sh.join(v));
	}
	if (LONG[n]) {
		if (!r && (p = raw(LONG[n]))) {
			p = SHORT[LONG[n]].parts(p);
			r = p ? p[SHORT[LONG[n]].l.indexOf(n)] : '';
		}
		if (n === 'flex-basis') r = zpx(r);
	}
	return r ? canonNum(r) : r;
} });
/* -webkit- legacy name aliases (as libcss's webkit_alias): el.style reads
 * and writes them as the standard property, and has webkitX / WebkitX /
 * '-webkit-x' accessors for them */
var WKAL = ['align-content', 'align-items', 'align-self', 'flex',
	'flex-basis', 'flex-direction', 'flex-flow', 'flex-grow', 'flex-shrink',
	'flex-wrap', 'justify-content', 'order', 'box-sizing', 'box-shadow',
	'border-radius', 'border-top-left-radius', 'border-top-right-radius',
	'border-bottom-left-radius', 'border-bottom-right-radius',
	'transform-origin', 'perspective', 'perspective-origin',
	'backface-visibility', 'transform-style', 'transition',
	'transition-property', 'transition-duration',
	'transition-timing-function', 'transition-delay', 'animation',
	'animation-name', 'animation-duration', 'animation-timing-function',
	'animation-delay', 'animation-iteration-count', 'animation-direction',
	'animation-fill-mode', 'animation-play-state', 'user-select',
	'column-count', 'column-gap', 'columns', 'column-width', 'column-rule',
	'transform', 'filter', 'appearance', 'mask-image', 'background-clip'];
D(g, '__nsPropAlias', { configurable: true, value: function (n) {
	var m = /^-?webkit-(.*)$/i.exec(n);
	return m && WKAL.indexOf(m[1].toLowerCase()) >= 0 ? m[1].toLowerCase() : n;
} });
var shBusy = false;
D(g, '__nsSpecSet', { configurable: true, value: function (n, raw, st) {
	var i, p, f, sh;
	if (shBusy) return;
	shBusy = true;
	try {
		if (SHORT[n]) {
			for (i = 0; i < SHORT[n].l.length; i++)
				if (raw(SHORT[n].l[i])) st.setProperty(SHORT[n].l[i], '');
		} else if (LONG[n] && (f = raw(LONG[n]))) {
			sh = SHORT[LONG[n]];
			p = sh.parts(f);
			st.setProperty(LONG[n], '');
			if (p) for (i = 0; i < sh.l.length; i++)
				if (sh.l[i] !== n) st.setProperty(sh.l[i], p[i]);
		}
	} finally {
		shBusy = false;
	}
} });
/* the declarations of an inline style text that libcss keeps */
function validDecls(text) {
	var out = [], parts = String(text || '').split(';'), i, c, n;
	for (i = 0; i < parts.length; i++) {
		c = parts[i].indexOf(':');
		if (c < 0) continue;
		n = parts[i].substr(0, c).trim().toLowerCase();
		if (n && declOk(n, parts[i].substr(c + 1).trim())) out.push(n);
	}
	return out;
}

/* CSSStyleDeclaration: the shared prototype of el.style objects */
var SD = g.CSSStyleDeclaration;
if (typeof SD !== 'function') SD = g.CSSStyleDeclaration = function () {};
var SDP = SD.prototype;
var props = __msCssProps(), i;
function prop(n) {
	var get = function () { return this.getPropertyValue(n); };
	var set = function (v) { this.setProperty(n, v); }, c = camel(n);
	if (!(c in SDP)) acc(SDP, c, get, set);
	if (n.indexOf('-') >= 0 && !(n in SDP)) acc(SDP, n, get, set);
}
for (i = 0; i < props.length; i++) prop(props[i]);
prop('float');	/* cssFloat too */
WKAL.forEach(function (name) {
	var d = '-webkit-' + name, c = camel(name);
	c = c.charAt(0).toUpperCase() + c.substr(1);
	[d, 'webkit' + c, 'Webkit' + c].forEach(function (k) {
		if (!(k in SDP)) acc(SDP, k,
			function () { return this.getPropertyValue(d); },
			function (v) { this.setProperty(d, v); });
	});
});
acc(SDP, 'cssFloat', function () { return this.getPropertyValue('float'); },
	function (v) { this.setProperty('float', v); });
acc(SDP, 'length', function () { return validDecls(this.cssText).length; });
method(SDP, 'item', function (i) {
	return validDecls(this.cssText)[i] || '';
});
method(SDP, 'getPropertyPriority', function (n) {
	var m = new RegExp('(?:^|;)\\s*' + dashed(String(n)) +
		'\\s*:[^;]*!\\s*important', 'i').exec(this.cssText);
	return m ? 'important' : '';
});
/* element styles have their own; these serve a rule's style (values of
 * rules aren't kept, so they read empty) */
if (!SDP.getPropertyValue) {
	method(SDP, 'getPropertyValue', function () { return ''; });
	method(SDP, 'setProperty', function () {});
	method(SDP, 'removeProperty', function () { return ''; });
	acc(SDP, 'cssText', function () { return ''; }, function () {});
}
g.__nsSDP = SDP;

/* CSS.supports */
function supportsCond(t) {
	var depth = 0, i, c, parts = [], start = 0, op = null, m;
	t = t.trim();
	m = /^not\s+(.*)$/i.exec(t);
	if (m) return !supportsCond(m[1]);
	for (i = 0; i < t.length; i++) {
		c = t.charAt(i);
		if (c === '(') depth++;
		else if (c === ')') depth--;
		else if (depth === 0 && /\s/.test(c)) {
			m = /^\s+(and|or)\s+/i.exec(t.substr(i));
			if (m) {
				parts.push(t.substring(start, i));
				op = m[1].toLowerCase();
				i += m[0].length - 1;
				start = i + 1;
			}
		}
	}
	if (parts.length) {
		parts.push(t.substr(start));
		return op === 'and' ? parts.every(supportsCond) :
			parts.some(supportsCond);
	}
	m = /^selector\((.*)\)$/i.exec(t);
	if (m) return selectorOk(m[1]);
	if (t.charAt(0) === '(' && t.charAt(t.length - 1) === ')') {
		t = t.slice(1, -1).trim();
		c = t.indexOf(':');
		if (c > 0)
			return declOk(t.substr(0, c).trim().toLowerCase(),
				t.substr(c + 1).trim(), true);
		return supportsCond(t);
	}
	return false;
}
function selectorOk(s) {
	var r = __msCssParse(s + '{color:red}', false);
	return r.length >= 3 && r[1] === 1;
}
var C = g.CSS;
if (!C || typeof C !== 'object') C = g.CSS = {};
method(C, 'supports', function (a, b) {
	if (arguments.length >= 2)
		return declOk(String(a).trim().toLowerCase(), String(b).trim(),
			true);
	return supportsCond(String(a));
});
if (typeof C.escape !== 'function' || C.escape('a b') === 'a b') {
	method(C, 'escape', function (s) {
		return String(s).replace(/[^a-zA-Z0-9_-]/g,
			function (c) {
				return c.charCodeAt(0) >= 160 ? c : '\\' + c;
			})
			.replace(/^(-?)(\d)/, function (m, d, n) {
				return d + '\\3' + n + ' ';
			});
	});
}

/* <style>.sheet: a CSSStyleSheet of the rules libcss kept */
function cls2(name, base) {
	var c = g[name];
	if (typeof c !== 'function') {
		c = g[name] = function () {
			throw new TypeError('Illegal constructor');
		};
	}
	if (base) Object.setPrototypeOf(c.prototype, base.prototype);
	/* css3test finds rules by constructor.name */
	if (c.name !== name) D(c, 'name', { value: name, configurable: true });
	return c;
}
var CR = cls2('CSSRule');
var CRC = { STYLE_RULE: 1, CHARSET_RULE: 2, IMPORT_RULE: 3, MEDIA_RULE: 4,
	FONT_FACE_RULE: 5, PAGE_RULE: 6, KEYFRAMES_RULE: 7, KEYFRAME_RULE: 8,
	MARGIN_RULE: 9, NAMESPACE_RULE: 10, COUNTER_STYLE_RULE: 11,
	SUPPORTS_RULE: 12, FONT_FEATURE_VALUES_RULE: 14 };
(function () {
	var k;
	for (k in CRC) {
		D(CR, k, { value: CRC[k] });
		D(CR.prototype, k, { value: CRC[k] });
	}
})();
/* defaults; each rule has its own parentStyleSheet, parentRule and type.
 * Rule text isn't kept, so cssText, selectorText and conditionText read
 * empty, as rule values do. */
acc(CR.prototype, 'cssText', function () { return ''; }, function () {});
D(CR.prototype, 'parentRule', { value: null, writable: true,
	configurable: true });
D(CR.prototype, 'parentStyleSheet', { value: null, writable: true,
	configurable: true });
D(CR.prototype, 'type', { value: 0, writable: true, configurable: true });
var GR = cls2('CSSGroupingRule', CR);
var CDR = cls2('CSSConditionRule', GR);
var MR = cls2('CSSMediaRule', CDR);
var SR = cls2('CSSSupportsRule', CDR);
var LBR = cls2('CSSLayerBlockRule', GR);
var STR = cls2('CSSStyleRule', CR);
var PR = cls2('CSSPageRule', GR);
var NR = cls2('CSSNamespaceRule', CR);
var FFR = cls2('CSSFontFaceRule', CR);
var IR = cls2('CSSImportRule', CR);
var MGR = cls2('CSSMarginRule', CR);
var ML = cls2('MediaList');
var TYPES = { 1: STR, 3: IR, 4: MR, 5: FFR, 6: PR, 10: NR, 12: SR, 18: LBR };
var CSSRL = cls2('CSSRuleList');
var SSB = cls2('StyleSheet');
var SS = cls2('CSSStyleSheet', SSB);
var SSL = cls2('StyleSheetList');

/* a live list over an array */
function ruleList(a) {
	var l = Object.create(CSSRL.prototype);
	D(l, '__a', { value: a });
	l.__fix();
	return l;
}
acc(CSSRL.prototype, 'length', function () { return this.__a.length; });
method(CSSRL.prototype, 'item', function (i) { return this.__a[i] || null; });
method(CSSRL.prototype, '__fix', function () {
	var i;
	for (i = 0; i < this.__a.length + 8; i++) {
		if (i < this.__a.length)
			D(this, i, { value: this.__a[i], configurable: true,
				enumerable: true });
		else if (Object.prototype.hasOwnProperty.call(this, i))
			delete this[i];
	}
});

function mediaList(text) {
	var m = Object.create(ML.prototype);
	D(m, '__l', { value: text ? String(text).split(',').map(function (x) {
		return x.trim(); }).filter(function (x) { return x; }) : [] });
	return m;
}
acc(ML.prototype, 'mediaText', function () { return this.__l.join(', '); },
	function (v) {
		this.__l.length = 0;
		Array.prototype.push.apply(this.__l, mediaList(v).__l);
	});
acc(ML.prototype, 'length', function () { return this.__l.length; });
method(ML.prototype, 'item', function (i) { return this.__l[i] || null; });
method(ML.prototype, 'appendMedium', function (m) {
	if (this.__l.indexOf(String(m)) < 0) this.__l.push(String(m));
});
method(ML.prototype, 'deleteMedium', function (m) {
	var i = this.__l.indexOf(String(m));
	if (i >= 0) this.__l.splice(i, 1);
});
method(ML.prototype, 'toString', function () { return this.mediaText; });

/* Rules a script adds to a <style> element's sheet reach rendering: their
 * text, in order, goes to the native sheet after the element's own (once
 * per burst of inserts: CSS-in-JS libraries insert hundreds at a time) */
function sheetExtraSync(sheet) {
	var n = sheet && sheet.ownerNode;
	if (!n || n.nodeName !== 'STYLE' ||
			typeof __nsStyleExtra !== 'function' || sheet.__extraPending)
		return;
	D(sheet, '__extraPending', { value: true, writable: true,
		configurable: true });
	Promise.resolve().then(function () {
		var a = sheet.cssRules.__a, t = [], k, s, all = true;
		sheet.__extraPending = false;
		if (n.__nsSheet !== sheet) return;	/* its text changed since */
		if (sheet.__edited) {
			/* an edited or deleted rule of the element's own: the
			 * sheet's text, made again from its rules */
			for (k = 0; k < a.length && all; k++) {
				s = ruleText(a[k]);
				if (s === null) all = false;
				else t.push(s);
			}
			if (all) {
				__nsStyleExtra(n, t.join('\n'), true);
				return;
			}
			t = [];
		}
		/* added rules (and edited ones whose text isn't known) after
		 * the element's own */
		for (k = 0; k < a.length; k++) {
			if (a[k].__src) t.push(a[k].__src);
			else if (a[k].__dirty) {
				s = ruleText(a[k]);
				if (s !== null) t.push(s);
			}
		}
		__nsStyleExtra(n, t.join('\n'), false);
	});
}

/* insertRule / deleteRule over a rule list, for sheets and group rules */
function insertInto(owner, list, text, index, sheet) {
	var built = buildRules(__msCssParse(String(text), false), owner, sheet);
	ensureAligned(sheet);
	if (index === undefined) index = 0;
	index = Number(index) | 0;
	if (index < 0 || index > list.__a.length)
		throw new DOMException('Index out of range', 'IndexSizeError');
	if (built.__a.length !== 1)
		throw new DOMException('Invalid rule', 'SyntaxError');
	list.__a.splice(index, 0, built.__a[0]);
	list.__fix();
	{
		var its = splitRules(String(text));
		if (its.length) {
			setSource(built.__a[0], its[0]);
			if (built.__a[0].cssRules && its[0].kids)
				alignRules(built.__a[0].cssRules.__a, its[0].kids);
		}
	}
	if (owner === null && sheet) {
		D(built.__a[0], '__src', { value: String(text) });
		sheetExtraSync(sheet);
	} else if (owner && sheet) {
		ruleChanged(owner);
	}
	return index;
}
function deleteFrom(list, index, sheet, owner) {
	var r;
	index = Number(index) | 0;
	ensureAligned(sheet);
	if (index < 0 || index >= list.__a.length)
		throw new DOMException('Index out of range', 'IndexSizeError');
	r = list.__a[index];
	list.__a.splice(index, 1);
	list.__fix();
	if (owner) ruleChanged(owner);
	else if (sheet && !r.__src) ruleChanged({ parentStyleSheet: sheet });
}
function groupMethods(P) {
	method(P, 'insertRule', function (t, i) {
		if (!this.cssRules) D(this, 'cssRules', { value: ruleList([]) });
		return insertInto(this, this.cssRules, t, i,
			this.parentStyleSheet);
	});
	method(P, 'deleteRule', function (i) {
		if (this.cssRules) deleteFrom(this.cssRules, i,
			this.parentStyleSheet, this);
	});
}
groupMethods(GR.prototype);
groupMethods(STR.prototype);	/* nesting */
D(GR.prototype, 'cssRules', { value: null, writable: true,
	configurable: true });
D(STR.prototype, 'cssRules', { value: null, writable: true,
	configurable: true });
acc(MR.prototype, 'matches', function () { return true; });
acc(SR.prototype, 'matches', function () { return true; });
D(MR.prototype, 'media', { value: null, writable: true, configurable: true });
acc(LBR.prototype, 'name', function () { return ''; });
acc(PR.prototype, 'selectorText', function () { return ''; },
	function () {});
acc(MGR.prototype, 'selectorText', function () { return ''; });
D(MGR.prototype, 'style', { value: null, writable: true,
	configurable: true });
acc(NR.prototype, 'namespaceURI', function () { return ''; });
acc(NR.prototype, 'prefix', function () { return ''; });
D(SDP, 'parentRule', { value: null, writable: true, configurable: true });

function buildRules(r, parent, sheet) {
	var stack = [[]], owners = [parent], top = [], i, depth, type, rule;
	for (i = 0; i + 2 < r.length; i += 3) {
		depth = r[i];
		type = r[i + 1];
		while (stack.length > depth + 1) {
			stack.pop();
			owners.pop();
		}
		if (!TYPES[type]) continue;
		rule = Object.create(TYPES[type].prototype);
		D(rule, 'type', { value: type === 18 ? 0 : type });
		D(rule, 'parentStyleSheet', { value: sheet });
		D(rule, 'parentRule', { value: owners[owners.length - 1] &&
			owners[owners.length - 1] instanceof CR ?
			owners[owners.length - 1] : null });
		if (type === 1 || type === 5 || type === 6) {
			/* (page and font-face descriptors stay on the shared
			 * prototype: page-descriptors wants them its own) */
			var st = Object.create(type === 1 ? RSD : SDP);
			D(st, 'length', { value: r[i + 2] });
			D(st, 'parentRule', { value: rule });
			D(rule, 'style', { value: st });
		}
		if (type === 4) D(rule, 'media', { value: mediaList('') });
		stack[stack.length - 1].push(rule);
		if (type === 4 || type === 12 || type === 18) {
			var kids = [];
			D(rule, 'cssRules', { value: ruleList(kids) });
			stack.push(kids);
			owners.push(rule);
		}
	}
	/* children were pushed after their lists were made */
	(function fix(list) {
		var k;
		for (k = 0; k < list.length; k++) {
			if (list[k].cssRules) {
				list[k].cssRules.__fix();
				fix(list[k].cssRules.__a);
			}
		}
	})(stack[0]);
	top = stack[0];
	return ruleList(top);
}

/* ---- rule text (legacy-Windows port) ------------------------------------
 * libcss keeps no rule text, so rules had no selectorText, declarations or
 * cssText, and a script's edits of existing rules (rule.style.color = ...,
 * selectorText, deleteRule) changed nothing on screen. Each rule now gets
 * its source: the sheet's text is split into rules here and matched, in
 * order, with the rules libcss kept (a selector with ':' or '\' is checked
 * with libcss first: it drops rules it can't parse). This is done the
 * first time a rule's text is needed. Once a script edits a rule the
 * libcss sheet had, the sheet's text is made again from its rules and
 * takes the element's place (__nsStyleExtra(node, text, true)). */
function scanRule(t, j) {
	var n = t.length, depth = 0, brace = -1, c, q, k;
	for (k = j; k < n; k++) {
		c = t.charCodeAt(k);
		if (c === 34 || c === 39) {		/* " ' */
			for (q = k + 1; q < n; q++) {
				if (t.charCodeAt(q) === 92) { q++; continue; }
				if (t.charCodeAt(q) === c || t.charCodeAt(q) === 10)
					break;
			}
			k = q;
		} else if (c === 47 && t.charCodeAt(k + 1) === 42) {	/* comment */
			q = t.indexOf('*/', k + 2);
			k = q < 0 ? n : q + 1;
		} else if (c === 92) {
			k++;
		} else if (c === 40 || c === 91) {	/* ( [ */
			depth++;
		} else if (c === 41 || c === 93) {
			if (depth > 0) depth--;
		} else if (c === 123) {			/* { */
			if (brace < 0 && depth === 0) brace = k;
			depth++;
		} else if (c === 125) {			/* } */
			if (depth === 0) return { brace: brace, end: k, open: true };
			depth--;
			if (depth === 0 && brace >= 0)
				return { brace: brace, end: k + 1, open: false };
		} else if (c === 59 && depth === 0 && brace < 0) {	/* ; */
			return { brace: -1, end: k + 1, open: false };
		}
	}
	return { brace: brace, end: n, open: brace >= 0 };
}
var GROUP_AT = { media: 1, supports: 1, layer: 1, document: 1,
	'-moz-document': 1, container: 1, scope: 1 };
function splitRules(t) {
	var out = [], i = 0, n = t.length, c, r, it, m, e;
	while (i < n) {
		c = t.charCodeAt(i);
		if (c <= 32) { i++; continue; }
		if (c === 47 && t.charCodeAt(i + 1) === 42) {
			e = t.indexOf('*/', i + 2);
			i = e < 0 ? n : e + 2;
			continue;
		}
		if (t.substr(i, 4) === '<!--') { i += 4; continue; }
		if (t.substr(i, 3) === '-->') { i += 3; continue; }
		if (c === 125) { i++; continue; }	/* stray } */
		r = scanRule(t, i);
		it = { at: null, pre: '', body: null, text: '', kids: null };
		if (r.brace >= 0) {
			it.pre = t.slice(i, r.brace).trim();
			it.body = t.slice(r.brace + 1,
				r.open ? r.end : r.end - 1);
		} else {
			it.pre = t.slice(i, r.end).trim();
		}
		it.text = t.slice(i, r.end).trim();
		if (r.open) it.text += '}';
		m = /^@([-\w]+)/.exec(it.pre);
		if (m) {
			it.at = m[1].toLowerCase();
			if (GROUP_AT[it.at] && it.body !== null)
				it.kids = splitRules(it.body);
		}
		out.push(it);
		i = r.end > i ? r.end : i + 1;
	}
	return out;
}
var AT_TYPE = { 'import': 3, media: 4, 'font-face': 5, page: 6,
	namespace: 10, supports: 12, layer: 18 };
var selCache = {};
function selOk(sel) {
	if (!/[:\\]/.test(sel)) return true;
	if (Object.prototype.hasOwnProperty.call(selCache, sel))
		return selCache[sel];
	var r = __msCssParse(sel + '{color:red}', false);
	return (selCache[sel] = r.length >= 3 && r[1] === 1);
}
function ruleType(r) {
	return (r instanceof LBR) ? 18 : r.type;
}
function setSource(r, it) {
	D(r, '__text', { value: it.text, writable: true, configurable: true });
	if (it.body !== null) {
		D(r, '__pre', { value: it.pre, writable: true,
			configurable: true });
		D(r, '__body', { value: it.body, writable: true,
			configurable: true });
	}
	if (it.at === 'media' && r.media)
		r.media.mediaText = it.pre.replace(/^@media\s*/i, '');
}
function alignRules(rules, items) {
	var k = 0, j, r, it, ty;
	for (j = 0; j < rules.length; j++) {
		r = rules[j];
		if (r.__text !== undefined) continue;	/* inserted: has its own */
		ty = ruleType(r);
		for (; k < items.length; k++) {
			it = items[k];
			if ((it.at === null ? 1 : (AT_TYPE[it.at] || 0)) !== ty)
				continue;
			if (ty === 1 && !selOk(it.pre)) continue;
			break;
		}
		if (k >= items.length) return;	/* the rest have no text */
		setSource(r, it);
		if (r.cssRules && r.cssRules.__a && it.kids)
			alignRules(r.cssRules.__a, it.kids);
		k++;
	}
}
function ensureAligned(sheet) {
	if (!sheet || sheet.__aligned || typeof sheet.__srcText !== 'string')
		return;
	D(sheet, '__aligned', { value: true, writable: true,
		configurable: true });
	if (sheet.cssRules && sheet.cssRules.__a)
		alignRules(sheet.cssRules.__a, splitRules(sheet.__srcText));
}
/* a rule's text as it is now, or null when it isn't known */
function ruleText(r) {
	var a, k, t, parts;
	if (r instanceof STR) {
		if (r.__dirty) {
			if (r.__pre === undefined) return null;
			return r.__pre + ' { ' + r.style.cssText +
				(r.style.__rest ? ' ' + r.style.__rest : '') + ' }';
		}
	} else if (r.cssRules && r.cssRules.__a && r.__pre !== undefined) {
		parts = [];
		a = r.cssRules.__a;
		for (k = 0; k < a.length; k++) {
			t = ruleText(a[k]);
			if (t === null) return null;
			parts.push(t);
		}
		return r.__pre + ' {\n' + parts.join('\n') + '\n}';
	}
	return r.__text !== undefined ? r.__text : null;
}
function ruleChanged(r) {
	var s = r && r.parentStyleSheet;
	if (!r) return;
	D(r, '__dirty', { value: true, writable: true, configurable: true });
	if (s) {
		D(s, '__edited', { value: true, writable: true,
			configurable: true });
		sheetExtraSync(s);
	}
}

/* declarations of a rule's block */
function splitTop(s, ch) {
	var out = [], depth = 0, start = 0, k, c, q, n = s.length;
	for (k = 0; k < n; k++) {
		c = s.charAt(k);
		if (c === '"' || c === "'") {
			for (q = k + 1; q < n && s.charAt(q) !== c; q++)
				if (s.charAt(q) === '\\') q++;
			k = q;
		} else if (c === '(' || c === '[' || c === '{') {
			depth++;
		} else if (c === ')' || c === ']' || c === '}') {
			if (depth > 0) depth--;
		} else if (c === ch && depth === 0) {
			out.push(s.slice(start, k));
			start = k + 1;
		}
	}
	out.push(s.slice(start));
	return out;
}
function parseDecls(body) {
	var out = [], rest = [], parts = splitTop(
		String(body).replace(/\/\*[\s\S]*?\*\//g, ''), ';'), i, p, c, n, v,
		imp;
	for (i = 0; i < parts.length; i++) {
		p = parts[i].trim();
		if (!p) continue;
		if (p.indexOf('{') >= 0) { rest.push(p); continue; }
		c = p.indexOf(':');
		if (c <= 0) continue;
		n = p.slice(0, c).trim();
		if (n.slice(0, 2) !== '--') n = n.toLowerCase();
		v = p.slice(c + 1).trim();
		imp = /!\s*important\s*$/i.test(v);
		if (imp) v = v.replace(/\s*!\s*important\s*$/i, '');
		out.push({ n: n, v: v, i: imp });
	}
	return { d: out, rest: rest.join(' ') };
}
function propName(n) {
	n = String(n).trim();
	return n.slice(0, 2) === '--' ? n : n.toLowerCase();
}
/* a rule's style: its declarations, read from the rule's text */
var RSD = Object.create(SDP);
function rd(st) {
	var r, p;
	if (!st.__d) {
		r = st.parentRule;
		if (r) ensureAligned(r.parentStyleSheet);
		p = parseDecls((r && r.__body) || '');
		D(st, '__d', { value: p.d });
		D(st, '__rest', { value: p.rest, writable: true });
	}
	return st.__d;
}
method(RSD, 'getPropertyValue', function (n) {
	var d = rd(this), k;
	n = propName(n);
	for (k = d.length - 1; k >= 0; k--)
		if (d[k].n === n) return d[k].v;
	return '';
});
method(RSD, 'getPropertyPriority', function (n) {
	var d = rd(this), k;
	n = propName(n);
	for (k = d.length - 1; k >= 0; k--)
		if (d[k].n === n) return d[k].i ? 'important' : '';
	return '';
});
method(RSD, 'setProperty', function (n, v, prio) {
	var d = rd(this), k;
	n = propName(n);
	if (v === null || v === undefined || String(v).trim() === '') {
		this.removeProperty(n);
		return;
	}
	v = String(v).trim();
	if (typeof g.__nsDeclOk === 'function' && !g.__nsDeclOk(n, v))
		return;
	for (k = 0; k < d.length; k++)
		if (d[k].n === n) d.splice(k--, 1);
	d.push({ n: n, v: v, i: /^important$/i.test(String(prio || '')) });
	ruleChanged(this.parentRule);
});
method(RSD, 'removeProperty', function (n) {
	var d = rd(this), k, old = '';
	n = propName(n);
	for (k = 0; k < d.length; k++)
		if (d[k].n === n) { old = d[k].v; d.splice(k--, 1); }
	if (old !== '') ruleChanged(this.parentRule);
	return old;
});
acc(RSD, 'cssText', function () {
	return rd(this).map(function (x) {
		return x.n + ': ' + x.v + (x.i ? ' !important' : '') + ';';
	}).join(' ');
}, function (t) {
	var d = rd(this), p = parseDecls(String(t)), k;
	d.length = 0;
	for (k = 0; k < p.d.length; k++) d.push(p.d[k]);
	this.__rest = p.rest;
	ruleChanged(this.parentRule);
});
acc(RSD, 'length', function () { return rd(this).length; });
method(RSD, 'item', function (i) {
	var d = rd(this);
	return d[i] ? d[i].n : '';
});
/* NetSurf port: canonical selector text (CSSOM "serialize a selector"):
 * comments dropped, attribute selectors as [name op "value" flag] */
function canonSel(s) {
	s = s.replace(/("(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*')|\/\*[\s\S]*?\*\//g,
		function (m, q) { return q || ''; });
	s = s.replace(/\[\s*([^\]\s=~|^$*]+(?:\|[^\]\s=~|^$*]+)?)\s*(?:([~|^$*]?=)\s*("(?:[^"\\]|\\.)*"|'(?:[^'\\]|\\.)*'|[^\s\]]+)\s*([iIsS])?\s*)?\]/g,
		function (m, n, op, v, f) {
			if (!op) return '[' + n + ']';
			if (v.charAt(0) === "'")
				v = '"' + v.slice(1, -1).replace(/\\'/g, "'").replace(/"/g, '\\"') + '"';
			else if (v.charAt(0) !== '"')
				v = '"' + v + '"';
			return '[' + n + op + v + (f ? ' ' + f.toLowerCase() : '') + ']';
		});
	return s.replace(/\s+/g, ' ').trim();
}
acc(STR.prototype, 'selectorText', function () {
	ensureAligned(this.parentStyleSheet);
	return this.__pre !== undefined ? canonSel(this.__pre) : '';
}, function (v) {
	v = String(v).trim();
	ensureAligned(this.parentStyleSheet);
	if (!v || !selOk(v)) return;
	D(this, '__pre', { value: v, writable: true, configurable: true });
	ruleChanged(this);
});
acc(CR.prototype, 'cssText', function () {
	var t;
	ensureAligned(this.parentStyleSheet);
	if (this instanceof STR && this.__pre !== undefined)
		return this.selectorText + ' { ' + this.style.cssText + ' }';
	t = ruleText(this);
	if (t === null) return '';
	/* one line, except for group rules */
	return this.cssRules ? t : t.replace(/\s*\n\s*/g, ' ');
}, function () {});
acc(CDR.prototype, 'conditionText', function () {
	ensureAligned(this.parentStyleSheet);
	if (this.media) return this.media.mediaText;
	return this.__pre !== undefined ?
		this.__pre.replace(/^@[-\w]+\s*/, '') : '';
});


/* StyleSheet and CSSStyleSheet members */
acc(SSB.prototype, 'type', function () { return 'text/css'; });
acc(SSB.prototype, 'href', function () { return null; });
acc(SSB.prototype, 'ownerNode', function () { return null; });
acc(SSB.prototype, 'parentStyleSheet', function () { return null; });
acc(SSB.prototype, 'title', function () {
	var n = this.ownerNode;
	return (n && n.getAttribute && n.getAttribute('title')) || null;
});
acc(SSB.prototype, 'media', function () {
	if (!this.__media) {
		var n = this.ownerNode;
		D(this, '__media', { value: mediaList(n && n.getAttribute &&
			n.getAttribute('media')) });
	}
	return this.__media;
});
D(SSB.prototype, 'disabled', { value: false, writable: true,
	configurable: true });
acc(SS.prototype, 'ownerRule', function () { return null; });
/* a constructed sheet (new CSSStyleSheet(), GitHub's selector check) has
 * no rule list until something is put in it */
function ssRules(s) {
	if (!s.cssRules || !s.cssRules.__a) {
		var l = ruleList([]);
		D(s, 'cssRules', { value: l, configurable: true });
		D(s, 'rules', { value: l, configurable: true });
	}
	return s.cssRules;
}
/* __edited: the rules no longer follow __srcText (the shadow DOM style
 * collector reads the text while they do: libcss drops :host and
 * ::slotted rules, which components' sheets are made of) */
function markEdited(s) {
	D(s, '__edited', { value: true, writable: true, configurable: true });
}
method(SS.prototype, 'insertRule', function (t, i) {
	markEdited(this);
	return insertInto(null, ssRules(this), t, i, this);
});
method(SS.prototype, 'deleteRule', function (i) {
	markEdited(this);
	deleteFrom(ssRules(this), i, this);
	sheetExtraSync(this);
});
method(SS.prototype, 'addRule', function (sel, block, i) {
	if (i === undefined) i = ssRules(this).length;
	markEdited(this);
	insertInto(null, ssRules(this), sel + '{' + (block || '') + '}', i,
		this);
	return -1;
});
method(SS.prototype, 'removeRule', function (i) {
	markEdited(this);
	deleteFrom(ssRules(this), i === undefined ? 0 : i, this);
	sheetExtraSync(this);
});
method(SS.prototype, 'replaceSync', function (t) {
	var l = buildRules(__msCssParse(String(t), false), null, this);
	ssRules(this).__a.length = 0;
	Array.prototype.push.apply(ssRules(this).__a, l.__a);
	ssRules(this).__fix();
	D(this, '__srcText', { value: String(t), writable: true,
		configurable: true });
	D(this, '__aligned', { value: false, writable: true,
		configurable: true });
	D(this, '__edited', { value: false, writable: true,
		configurable: true });
});
method(SS.prototype, 'replace', function (t) {
	var self = this;
	return new Promise(function (ok) { self.replaceSync(t); ok(self); });
});
acc(SSL.prototype, 'length', function () { return this.__a.length; });
method(SSL.prototype, 'item', function (i) { return this.__a[i] || null; });

/* Document and HTMLDocument: the binding's document is a plain object, and
 * GitHub's polyfills patch Document.prototype ("Document is not defined"
 * stopped its whole bundle). instanceof works through hasInstance; the
 * document's own methods still win over anything put on the prototypes. */
if (!g.Document) {
	(function () {
		function isDoc(o) {
			return o != null && typeof o === 'object' &&
				(o === g.document || o.nodeType === 9);
		}
		function Document() {
			throw new TypeError('Illegal constructor');
		}
		function HTMLDocument() {
			throw new TypeError('Illegal constructor');
		}
		Document.prototype = {};
		HTMLDocument.prototype = Object.create(Document.prototype);
		D(Document.prototype, 'constructor', { value: Document,
			writable: true, configurable: true });
		D(HTMLDocument.prototype, 'constructor', { value: HTMLDocument,
			writable: true, configurable: true });
		D(Document, Symbol.hasInstance, { value: isDoc });
		D(HTMLDocument, Symbol.hasInstance, { value: isDoc });
		D(g, 'Document', { value: Document, writable: true,
			configurable: true });
		D(g, 'HTMLDocument', { value: HTMLDocument, writable: true,
			configurable: true });
	})();
}

if (g.Document) {
	acc(g.Document.prototype, 'styleSheets', function () {
		/* style and stylesheet link elements, in document order */
		var l = Object.create(SSL.prototype), a = [], els, i, sh, el;
		els = this.querySelectorAll ?
			this.querySelectorAll('style, link') : [];
		for (i = 0; i < els.length; i++) {
			el = els[i];
			if (el.nodeName === 'LINK' && !/(^|\s)stylesheet(\s|$)/i
					.test(el.getAttribute('rel') || ''))
				continue;
			sh = el.sheet;
			if (sh) a.push(sh);
		}
		D(l, '__a', { value: a });
		for (i = 0; i < a.length; i++) D(l, i, { value: a[i] });
		return l;
	});
	if (!('adoptedStyleSheets' in g.Document.prototype))
		D(g.Document.prototype, 'adoptedStyleSheets', { value: [],
			writable: true, configurable: true });
}
/* ParentNode's members where they are missing: the document is a plain
 * object here and fragments (our shadow roots) had few of them, and
 * GitHub read document.firstElementChild and called replaceChildren on a
 * shadow root. Applied to the document, fragments and elements. */
function parentNodeMixin(o) {
	function els(n) {
		var a = [], c;
		/* the document object here has no child list of its own */
		if (n === g.document)
			return n.documentElement ? [n.documentElement] : [];
		for (c = n.firstChild; c; c = c.nextSibling)
			if (c.nodeType === 1) a.push(c);
		return a;
	}
	function nodes(args) {
		var a = [], i, x;
		for (i = 0; i < args.length; i++) {
			x = args[i];
			a.push(x !== null && typeof x === 'object' && typeof x.nodeType === 'number' ?
				x : document.createTextNode(String(x)));
		}
		return a;
	}
	if (!o) return;
	if (!('firstElementChild' in o)) D(o, 'firstElementChild', { configurable: true,
		get: function () { return els(this)[0] || null; } });
	if (!('lastElementChild' in o)) D(o, 'lastElementChild', { configurable: true,
		get: function () { var a = els(this); return a[a.length - 1] || null; } });
	if (!('childElementCount' in o)) D(o, 'childElementCount', { configurable: true,
		get: function () { return els(this).length; } });
	if (!('children' in o)) D(o, 'children', { configurable: true,
		get: function () { return els(this); } });
	if (typeof o.append !== 'function') D(o, 'append', { configurable: true, writable: true,
		value: function () {
			var a = nodes(arguments), i;
			for (i = 0; i < a.length; i++) this.appendChild(a[i]);
		} });
	if (typeof o.prepend !== 'function') D(o, 'prepend', { configurable: true, writable: true,
		value: function () {
			var a = nodes(arguments), i, first = this.firstChild;
			for (i = 0; i < a.length; i++) this.insertBefore(a[i], first);
		} });
	if (typeof o.replaceChildren !== 'function') D(o, 'replaceChildren', { configurable: true, writable: true,
		value: function () {
			var a = nodes(arguments), i;
			while (this.firstChild) this.removeChild(this.firstChild);
			for (i = 0; i < a.length; i++) this.appendChild(a[i]);
		} });
}
if (typeof document !== 'undefined' && document) parentNodeMixin(document);
if (g.Element) parentNodeMixin(g.Element.prototype);
/* for the fragments' prototype, set up in another part of this file */
D(g, '__nsParentNode', { value: parentNodeMixin, configurable: true });
if (g.PerformanceObserver && !g.PerformanceObserver.supportedEntryTypes)
	D(g.PerformanceObserver, 'supportedEntryTypes', { configurable: true,
		value: Object.freeze(['mark', 'measure', 'navigation', 'resource']) });

/* the document doesn't inherit from Document.prototype, and GitHub's
 * popover polyfill spreads document.adoptedStyleSheets (stored only: the
 * sheets aren't drawn) */
if (typeof document !== 'undefined' && document &&
		!('adoptedStyleSheets' in document)) {
	(function () {
		var adopted = [];
		D(document, 'adoptedStyleSheets', { configurable: true,
			get: function () { return adopted; },
			set: function (v) { adopted = Array.prototype.slice.call(v); } });
	})();
}
/* importNode and adoptNode: there is one document per page here, so an
 * import is a clone and an adopt is a removal from the old parent. Lit
 * (archive.org) clones every template with document.importNode. */
(function () {
	function importNode(n, deep) {
		if (n == null || typeof n.cloneNode !== 'function')
			throw new TypeError('importNode: not a node');
		if (n.nodeType === 9)
			throw new DOMException('cannot import a document',
				'NotSupportedError');
		return n.cloneNode(!!deep);
	}
	function adoptNode(n) {
		if (n == null || typeof n.nodeType !== 'number')
			throw new TypeError('adoptNode: not a node');
		if (n.nodeType === 9)
			throw new DOMException('cannot adopt a document',
				'NotSupportedError');
		if (n.parentNode) n.parentNode.removeChild(n);
		return n;
	}
	var t = [g.Document && g.Document.prototype,
		typeof document !== 'undefined' ? document : null], i;
	for (i = 0; i < t.length; i++) {
		if (!t[i]) continue;
		if (typeof t[i].importNode !== 'function')
			D(t[i], 'importNode', { value: importNode, writable: true,
				configurable: true });
		if (typeof t[i].adoptNode !== 'function')
			D(t[i], 'adoptNode', { value: adoptNode, writable: true,
				configurable: true });
	}
})();
if (g.HTMLStyleElement) {
	acc(g.HTMLStyleElement.prototype, 'sheet', function () {
		var t = this.textContent || '';
		if (!this.__nsSheet || this.__nsSheetText !== t) {
			var s = Object.create(SS.prototype);
			D(s, 'ownerNode', { value: this });
			D(s, 'type', { value: 'text/css' });
			D(s, 'cssRules', { value: buildRules(__msCssParse(t, false),
				null, s) });
			D(s, 'rules', { value: s.cssRules });
			D(s, '__srcText', { value: t });
			this.__nsSheet = s;
			this.__nsSheetText = t;
		}
		return this.__nsSheet;
	});
}
})();

/* Window event handler properties exist (null) before any is set, as in
 * browsers: a module is strict code, where `onload = f` with no onload on
 * the global object is a ReferenceError (css3test.com's csstest.js). */
(function () {
var names = ['onload', 'onunload', 'onbeforeunload', 'onerror', 'onresize',
	'onscroll', 'onhashchange', 'onpopstate', 'onmessage', 'onfocus',
	'onblur', 'onpageshow', 'onpagehide', 'onstorage', 'ononline',
	'onoffline', 'onkeydown', 'onkeyup', 'onkeypress', 'onclick',
	'ondblclick', 'onmousedown', 'onmouseup', 'onmousemove', 'oninput',
	'onchange', 'onsubmit', 'oncontextmenu'];
/* not the ones sites test for features: 'ontouchstart' in window means a
 * touch screen, 'onanimationend' CSS animations */
var i;
for (i = 0; i < names.length; i++) {
	if (!(names[i] in g)) {
		try { g[names[i]] = null; } catch (e) {}
	}
}
})();

/* Images.  new Image() was a plain stand-in object whose src did nothing,
 * so it never fired load or error (html5test.co's image format tests waited
 * forever).  It is now an <img>.  One outside the page has no box to fetch
 * it, so setting its src fetches it through __msImgFetch, which fires load
 * or error and records the natural size (__nsnw, __nsnh, __nsdone). */
(function () {
var IP = g.HTMLImageElement.prototype;
var setA = IP.setAttribute;
function inPage(e) {
	for (; e; e = e.parentNode) if (e.nodeType === 9) return true;
	return false;
}
/* in the page but inside display:none (or none itself): no box either, so
 * nothing fetched it (the SSL Labs client test probes each protocol with
 * images in a hidden div and waited forever).  Checked once parsing is
 * over: until then the page's style sheets may not be in the selection
 * context, and getComputedStyle would not see the display:none. */
var waiting = [], timer = 0;
function check() {
	var w, i, e;
	timer = 0;
	if (g.document && g.document.readyState === 'loading') {
		timer = g.setTimeout(check, 50);
		return;
	}
	w = waiting;
	waiting = [];
	for (i = 0; i < w.length; i++) {
		e = w[i][0];
		if (e.__nsfetch || e.getAttribute('src') !== w[i][1]) continue;
		if (!inPage(e) || noBox(e))
			e.__nsfetch = __msImgFetch(e, w[i][1]);
	}
}
function noBox(e) {
	return typeof __nsImgNoBox === 'function' && __nsImgNoBox(e);
}
function load(e, v) {
	e.__nsdone = 0; e.__nsnw = 0; e.__nsnh = 0;
	e.__nsfetch = false;
	if (typeof __msImgFetch !== 'function') return;
	if (!inPage(e)) {
		e.__nsfetch = __msImgFetch(e, v);
		return;
	}
	waiting.push([e, v]);
	if (!timer && typeof g.setTimeout === 'function')
		timer = g.setTimeout(check, 0);
}
acc(IP, 'src', function () {
	var v = this.getAttribute('src');
	return v === null ? '' : v;
}, function (v) {
	v = String(v);
	setA.call(this, 'src', v);
	load(this, v);
});
if (typeof setA === 'function') {
	method(IP, 'setAttribute', function (n, v) {
		setA.call(this, n, v);
		if (String(n).toLowerCase() === 'src') load(this, String(v));
	});
}
acc(IP, 'naturalWidth', function () { return this.__nsnw || 0; });
acc(IP, 'naturalHeight', function () { return this.__nsnh || 0; });
/* in the page, box construction loads it and nothing here knows when, so
 * say complete rather than have a loader wait for a load already fired */
acc(IP, 'complete', function () {
	return !this.getAttribute('src') || this.__nsdone === 1 ||
		!this.__nsfetch;
});
function dim(a, nat) {
	return function () {
		var v = parseInt(this.getAttribute(a), 10);
		return isNaN(v) ? (this[nat] || 0) : v;
	};
}
function setDim(a) {
	return function (v) { setA.call(this, a, String(v >>> 0)); };
}
acc(IP, 'width', dim('width', 'naturalWidth'), setDim('width'));
acc(IP, 'height', dim('height', 'naturalHeight'), setDim('height'));
method(IP, 'decode', function () {
	var e = this;
	return new Promise(function (ok, fail) {
		if (e.complete) {
			ok();
			return;
		}
		e.addEventListener('load', function () { ok(); });
		e.addEventListener('error', function () {
			fail(new Error('EncodingError'));
		});
	});
});
var Img = function Image(w, h) {
	var e = document.createElement('img');
	if (w !== undefined) setA.call(e, 'width', String(w >>> 0));
	if (h !== undefined) setA.call(e, 'height', String(h >>> 0));
	return e;
};
Img.prototype = IP;
method(g, 'Image', Img);
})();

/* FileReader over Blob */
if (typeof g.FileReader !== 'function' || !g.FileReader.prototype.readAsText) {
	var FR = g.FileReader = function () {
		this.readyState = 0;
		this.result = null;
		this.error = null;
	};
	FR.EMPTY = 0; FR.LOADING = 1; FR.DONE = 2;
	var fp = FR.prototype;
	fp.__fire = function (t) {
		var h = this['on' + t];
		if (h) h.call(this, { type: t, target: this });
	};
	fp.__read = function (blob, conv) {
		var self = this;
		this.readyState = 1;
		this.__fire('loadstart');
		blob.arrayBuffer().then(function (buf) {
			if (self.readyState !== 1) return;
			self.result = conv(buf);
			self.readyState = 2;
			self.__fire('load');
			self.__fire('loadend');
		}, function (e) {
			self.error = e;
			self.readyState = 2;
			self.__fire('error');
			self.__fire('loadend');
		});
	};
	fp.abort = function () {
		if (this.readyState === 1) {
			this.readyState = 2;
			this.__fire('abort');
			this.__fire('loadend');
		}
	};
	fp.addEventListener = function (t, f) { this['on' + t] = f; };
	fp.readAsArrayBuffer = function (b) {
		this.__read(b, function (buf) { return buf; });
	};
	fp.readAsBinaryString = function (b) {
		this.__read(b, function (buf) {
			var u = new Uint8Array(buf), s = '', i;
			for (i = 0; i < u.length; i++) s += String.fromCharCode(u[i]);
			return s;
		});
	};
	fp.readAsText = function (b) {
		this.__read(b, function (buf) {
			var u = new Uint8Array(buf), s = '', i, c, n;
			for (i = 0; i < u.length; i++) {
				c = u[i];
				n = c < 0x80 ? 0 : c < 0xE0 ? 1 : c < 0xF0 ? 2 : 3;
				if (n) c &= 0x3F >> n;
				while (n-- > 0) c = (c << 6) | (u[++i] & 0x3F);
				s += c > 0xFFFF ? String.fromCharCode(
					0xD7C0 + (c >> 10), 0xDC00 + (c & 0x3FF)) :
					String.fromCharCode(c);
			}
			return s;
		});
	};
	fp.readAsDataURL = function (b) {
		var type = b.type || 'application/octet-stream';
		this.__read(b, function (buf) {
			var u = new Uint8Array(buf), s = '', i;
			for (i = 0; i < u.length; i++) s += String.fromCharCode(u[i]);
			return 'data:' + type + ';base64,' + btoa(s);
		});
	};
}

/* What goes on the document object itself */
g.__nsH5Doc = function () {
	if (document.__nsH5) return;
	D(document, '__nsH5', { value: 1 });
	document.getItems = getItems;
	if (document.hidden === undefined) {
		D(document, 'hidden', { value: false, configurable: true });
		D(document, 'visibilityState', { value: 'visible',
			configurable: true });
	}
	if (document.fonts === undefined) {
		/* ready waits (up to 5 s) for the document to load and the
		 * @font-face fetches to finish */
		var fs = { status: 'loaded', size: 0, onloading: null,
			onloadingdone: null, onloadingerror: null,
			check: function () { return __nsFontsPending() === 0; },
			load: function () { return Promise.resolve([]); },
			add: function () { return fs; },
			delete: function () { return false; },
			clear: function () {}, has: function () { return false; },
			forEach: function () {},
			values: function () { return [][Symbol.iterator](); },
			addEventListener: function () {},
			removeEventListener: function () {},
			dispatchEvent: function () { return true; } };
		var fready = null;
		acc(fs, 'ready', function () {
			if (fready === null || (__nsFontsPending() > 0 &&
					fs.status === 'loaded')) {
				fready = new Promise(function (res) {
					var t = 0;
					function poll() {
						if ((__nsFontsPending() === 0 &&
								document.readyState ===
								'complete') || t++ > 250) {
							fs.status = 'loaded';
							setTimeout(function () { res(fs); }, 0);
						} else {
							fs.status = 'loading';
							setTimeout(poll, 20);
						}
					}
					poll();
				});
			}
			return fready;
		});
		D(document, 'fonts', { value: fs, configurable: true });
	}
	if (document.compatMode === undefined) {
		acc(document, 'compatMode', function () {
			return __nsQuirks() ? 'BackCompat' : 'CSS1Compat';
		});
	}
	document.addEventListener('click', function (ev) {
		var e = ev.target;
		for (; e && e.nodeName !== 'SUMMARY'; e = e.parentNode);
		if (e && e.parentNode && e.parentNode.nodeName === 'DETAILS') {
			e.parentNode.open = !e.parentNode.open;
			ev.preventDefault();
		}
	});
};

/* window.open: a new tab through __msOpen, or this one for _self, _top and
 * _parent.  null when pop-ups are blocked (as browsers do); otherwise a
 * small stand-in, as the new tab's window lives in another context. */
method(g, 'open', function (url, target) {
	var u = (url === undefined || url === null) ? '' : String(url);
	var t = (target === undefined || target === null || target === '') ?
		'_blank' : String(target);
	if (t === '_self' || t === '_top' || t === '_parent') {
		if (u !== '') location.href = u;
		return g;
	}
	if (!__msOpen(u)) return null;
	var w = { closed: false, opener: g, name: t,
		location: { href: u === '' ? 'about:blank' : u },
		focus: function () {}, blur: function () {},
		postMessage: function () {},
		close: function () { this.closed = true; } };
	w.document = { write: function () {}, writeln: function () {},
		open: function () { return this; }, close: function () {} };
	w.window = w.self = w;
	return w;
});
})();

/* crypto.subtle: html5_crypto.js, loaded on first use (see lazyAt below) */

/* Parts compiled on first use (html5_streams.js, html5_idb.js): their
 * globals exist from the start, as getters that evaluate the part through
 * the __nsLazy native and then answer with what it defined.  Most pages
 * never touch them, and compiling them on every page costs the 486. */
(function () {
var g = globalThis, load = g.__nsLazy;
if (typeof load !== 'function') return;
delete g.__nsLazy;
/* TextDecoder's labels and tables (html5_enc.js), taken at the end */
Object.defineProperty(g, '__nsLazyEnc', { value: function () { load('enc'); }, writable: true, configurable: true });
/* Intl's locale data (intl_loc.js), taken by intl_en.js */
Object.defineProperty(g, '__nsLazyIntlLoc', { value: function () { load('intlloc'); }, writable: true, configurable: true });
function lazy(mod, names) {
	var done = false;
	function now() {
		if (done) return;
		done = true;
		names.forEach(function (n) { delete g[n]; });
		load(mod);
		if (typeof g.__nsEvWrapAll === 'function') g.__nsEvWrapAll();
	}
	names.forEach(function (n) {
		if (n in g) return;
		Object.defineProperty(g, n, { configurable: true, enumerable: false,
			get: function () { now(); return g[n]; },
			set: function (v) {
				now();
				Object.defineProperty(g, n, { value: v, writable: true,
					configurable: true });
			} });
	});
	return now;
}
var streams = lazy('streams', ['ReadableStream', 'ReadableStreamDefaultReader',
	'ReadableStreamBYOBReader', 'ReadableByteStreamController',
	'ReadableStreamBYOBRequest', 'TextDecoderStream', 'TextEncoderStream',
	'ReadableStreamDefaultController', 'WritableStream',
	'WritableStreamDefaultWriter', 'WritableStreamDefaultController',
	'TransformStream', 'TransformStreamDefaultController',
	'CountQueuingStrategy', 'ByteLengthQueuingStrategy']);
if (g.Blob && g.Blob.prototype.arrayBuffer && !g.Blob.prototype.stream) {
	var stub = function stream() { streams(); return this.stream(); };
	stub._nsLazy = 1;
	g.Blob.prototype.stream = stub;
}
/* Intl, en-US only (intl_en.js): quickjs-ng has none */
var intl = lazy('intl', ['Intl']);
/* and the methods intl_en.js replaces load it on first call (port: they
 * were only right because an earlier walk over the globals loaded every
 * part in every realm) */
[[Number.prototype, 'toLocaleString', 0],
 [g.BigInt && g.BigInt.prototype, 'toLocaleString', 0],
 [Date.prototype, 'toLocaleString', 0],
 [Date.prototype, 'toLocaleDateString', 0],
 [Date.prototype, 'toLocaleTimeString', 0],
 [String.prototype, 'localeCompare', 1]].forEach(function (pm) {
	var o = pm[0], k = pm[1], native, stub;
	if (!o) return;
	native = o[k];
	stub = function () {
		intl();
		return (o[k] === stub ? native : o[k]).apply(this, arguments);
	};
	Object.defineProperty(stub, 'name', { value: k, configurable: true });
	Object.defineProperty(stub, 'length', { value: pm[2], configurable: true });
	Object.defineProperty(o, k, { value: stub, writable: true, configurable: true });
});
lazy('idb', ['indexedDB', 'IDBFactory', 'IDBDatabase', 'IDBTransaction',
	'IDBObjectStore', 'IDBIndex', 'IDBCursor', 'IDBCursorWithValue',
	'IDBKeyRange', 'IDBRequest', 'IDBOpenDBRequest']);
/* XPath 1.0 (html5_xpath.js): htmx makes an XPathEvaluator at load */
var xp = lazy('xpath', ['XPathEvaluator', 'XPathExpression', 'XPathResult']);
/* (on document itself too: its prototype is not Document.prototype) */
[g.Document && g.Document.prototype, g.document].forEach(function (o) {
	if (!o) return;
	['evaluate', 'createExpression', 'createNSResolver'].forEach(function (k) {
		if (k in o) return;
		Object.defineProperty(o, k, { writable: true, configurable: true,
			value: function () {
				xp();
				return g.__nsXPathEv[k].apply(this, arguments);
			} });
	});
});
/* Parts reached through more than globals.  stash: natives the part takes,
 * kept here until it runs.  targets: [object, name, kind, length]; 'get'
 * is a getter (only where the name is missing), 'fn' a method and 'acc' an
 * accessor that load the part and use what it defined.  Each target is put back as it was
 * before the part runs, so the part's own checks see the setup state. */
function lazyAt(mod, stash, targets) {
	var done = false, keep = {}, saved = [];
	stash.forEach(function (k) {
		if (!(k in g)) return;
		keep[k] = g[k];
		try { delete g[k]; } catch (e) {}
	});
	function now() {
		if (done) return;
		done = true;
		saved.forEach(function (s) {
			if (s[2]) Object.defineProperty(s[0], s[1], s[2]);
			else delete s[0][s[1]];
		});
		Object.keys(keep).forEach(function (k) {
			Object.defineProperty(g, k, { value: keep[k], writable: true,
				configurable: true });
		});
		load(mod);
		if (typeof g.__nsEvWrapAll === 'function') g.__nsEvWrapAll();
	}
	targets.forEach(function (t) {
		var o = t[0], n = t[1], d, f;
		if (!o || done) return;
		if (t[2] === 'get' && n in o) return;
		d = Object.getOwnPropertyDescriptor(o, n);
		if (d && !d.configurable) { now(); return; }
		saved.push([o, n, d]);
		if (t[2] === 'fn') {
			f = function () { now(); return this[n].apply(this, arguments); };
			Object.defineProperty(f, 'name', { value: n, configurable: true });
			Object.defineProperty(f, 'length', { value: t[3] || 0, configurable: true });
			Object.defineProperty(o, n, { value: f, writable: true, configurable: true });
		} else if (t[2] === 'acc')
			Object.defineProperty(o, n, { configurable: true, enumerable: false,
				get: function () { now(); return this[n]; },
				set: function (v) { now(); this[n] = v; } });
		else
			Object.defineProperty(o, n, { configurable: true, enumerable: false,
				get: function () { now(); return o[n]; },
				set: function (v) {
					now();
					Object.defineProperty(o, n, { value: v, writable: true,
						configurable: true });
				} });
	});
	return now;
}
/* crypto.subtle (html5_crypto.js) */
if (g.crypto && typeof g.__cryptoDigest === 'function' && !g.crypto.subtle)
	lazyAt('crypto', ['__cryptoDigest', '__crAes', '__crHmac', '__crKdf',
		'__crEc', '__crRsa'], [[g.crypto, 'subtle', 'get'],
		[g, 'SubtleCrypto', 'get'], [g, 'CryptoKey', 'get'], [g, 'Crypto', 'get']]);
/* Canvas 2D (html5_canvas.js) */
if (g.__cv && g.HTMLCanvasElement) (function (P) {
	/* the stand-ins longboard_qjs.c put on every element go now, as the
	 * part would take them away */
	['getContext', 'toDataURL', 'toBlob'].forEach(function (k) {
		var o = Object.getPrototypeOf(P);
		while (o && !Object.prototype.hasOwnProperty.call(o, k))
			o = Object.getPrototypeOf(o);
		if (o && o !== Object.prototype) try { delete o[k]; } catch (e) {}
	});
	lazyAt('canvas', ['__cv'], [[P, 'getContext', 'fn', 1],
		[P, 'width', 'acc'], [P, 'height', 'acc'],
		[P, 'toDataURL', 'fn', 0], [P, 'toBlob', 'fn', 1],
		[g, 'CanvasRenderingContext2D', 'get'], [g, 'CanvasGradient', 'get'],
		[g, 'CanvasPattern', 'get'], [g, 'Path2D', 'get'],
		[g, 'ImageData', 'get'], [g, 'TextMetrics', 'get']]);
})(g.HTMLCanvasElement.prototype);
/* Web Animations (html5_anim.js) */
if (g.Element && !g.Element.prototype.animate &&
	typeof g.requestAnimationFrame === 'function')
	lazyAt('anim', [], [[g.Element.prototype, 'animate', 'fn', 1],
		[g.Element.prototype, 'getAnimations', 'fn', 0],
		[g, 'Animation', 'get'], [g, 'KeyframeEffect', 'get']]);
})();

/* HTML drag and drop: DataTransfer, DragEvent and the draggable property.
 * The drag itself is run by html/interaction.c, which fires dragstart,
 * drag, dragenter, dragleave, dragover, drop and dragend; each event gets
 * this drag's DataTransfer from __nsDndEvent, in the mode its type allows
 * (read/write in dragstart, read-only in drop, protected otherwise).
 * Dragging out to other programs, and files in from them, isn't done. */
(function () {
var g = globalThis, D = Object.defineProperty;
var EFFECTS = ['none', 'copy', 'link', 'move'];
var ALLOWED = ['none', 'copy', 'copyLink', 'copyMove', 'link', 'linkMove',
	'move', 'all', 'uninitialized'];

function norm(t) {
	t = String(t).toLowerCase();
	if (t === 'text') return 'text/plain';
	if (t === 'url') return 'text/uri-list';
	return t;
}

function DataTransferItem(dt, i) { this._dt = dt; this._i = i; }
D(DataTransferItem.prototype, 'kind', { get: function () {
	return this._dt._d[this._i] ? 'string' : ''; }, configurable: true });
D(DataTransferItem.prototype, 'type', { get: function () {
	var e = this._dt._d[this._i]; return e ? e[0] : ''; }, configurable: true });
DataTransferItem.prototype.getAsString = function (cb) {
	var dt = this._dt, e = dt._d[this._i];
	if (typeof cb !== 'function' || !e || dt._mode === 'p') return;
	var v = e[1];
	setTimeout(function () { cb(v); }, 0);
};
DataTransferItem.prototype.getAsFile = function () { return null; };

function DataTransferItemList(dt) { this._dt = dt; }
D(DataTransferItemList.prototype, 'length', { get: function () {
	return this._dt._d.length; }, configurable: true });
DataTransferItemList.prototype._sync = function () {
	var i, n = this._dt._d.length;
	for (i = 0; i < n; i++) this[i] = new DataTransferItem(this._dt, i);
	while (this.hasOwnProperty(i)) { delete this[i]; i++; }
};
DataTransferItemList.prototype.add = function (data, type) {
	var dt = this._dt, t;
	if (dt._mode !== 'rw') return null;
	if (typeof data !== 'string') throw new TypeError('only string items can be added');
	t = norm(type);
	if (dt._d.some(function (e) { return e[0] === t; }))
		throw new DOMException('an item of that type exists', 'NotSupportedError');
	dt._d.push([t, data]);
	this._sync();
	return this[dt._d.length - 1];
};
DataTransferItemList.prototype.remove = function (i) {
	if (this._dt._mode !== 'rw') throw new DOMException('not in dragstart', 'InvalidStateError');
	this._dt._d.splice(i, 1);
	this._sync();
};
DataTransferItemList.prototype.clear = function () {
	if (this._dt._mode !== 'rw') return;
	this._dt._d = [];
	this._sync();
};

function DataTransfer() {
	if (!(this instanceof DataTransfer)) throw new TypeError('Constructor requires new');
	this._d = [];
	this._mode = 'rw';
	this._drop = 'none';
	this._allowed = 'none';
	this._items = new DataTransferItemList(this);
	this._files = [];
	this._files.item = function (i) { return null; };
}
D(DataTransfer.prototype, 'dropEffect', {
	get: function () { return this._drop; },
	set: function (v) { if (EFFECTS.indexOf(v) >= 0) this._drop = v; },
	configurable: true });
D(DataTransfer.prototype, 'effectAllowed', {
	get: function () { return this._allowed; },
	set: function (v) {
		if (this._mode === 'rw' && ALLOWED.indexOf(v) >= 0) this._allowed = v;
	}, configurable: true });
D(DataTransfer.prototype, 'items', { get: function () { return this._items; }, configurable: true });
D(DataTransfer.prototype, 'files', { get: function () { return this._files; }, configurable: true });
D(DataTransfer.prototype, 'types', { get: function () {
	return Object.freeze(this._d.map(function (e) { return e[0]; }));
}, configurable: true });
DataTransfer.prototype.setData = function (type, data) {
	var t;
	if (this._mode !== 'rw') return;
	t = norm(type);
	this._d = this._d.filter(function (e) { return e[0] !== t; });
	this._d.push([t, String(data)]);
	this._items._sync();
};
DataTransfer.prototype.getData = function (type) {
	var t, e, i, lines;
	if (this._mode === 'p') return '';
	type = String(type).toLowerCase();
	t = norm(type);
	for (i = 0; i < this._d.length; i++) {
		if (this._d[i][0] === t) { e = this._d[i][1]; break; }
	}
	if (e === undefined) return '';
	if (type === 'url') {	/* the first URL in the list */
		lines = e.split(/\r?\n/);
		for (i = 0; i < lines.length; i++)
			if (lines[i] && lines[i].charAt(0) !== '#') return lines[i];
		return '';
	}
	return e;
};
DataTransfer.prototype.clearData = function (type) {
	var t;
	if (this._mode !== 'rw') return;
	if (type === undefined) this._d = [];
	else {
		t = norm(type);
		this._d = this._d.filter(function (e) { return e[0] !== t; });
	}
	this._items._sync();
};
DataTransfer.prototype.setDragImage = function (img, x, y) {
	if (this._mode !== 'rw') return;
	this._img = img;	/* kept; the drag shows the move pointer, no image */
};

var M = g.MouseEvent || g.Event;
function DragEvent(type, init) {
	M.call(this, type, init);
	this.dataTransfer = (init && init.dataTransfer) || null;
}
DragEvent.prototype = Object.create(M.prototype);
D(DragEvent.prototype, 'constructor', { value: DragEvent, writable: true, configurable: true });

/* the drag in progress; a new one for each dragstart (seq from the C side) */
var cur = null, curSeq = -1;
function defaultEffect(a) {
	if (a === 'none') return 'none';
	if (a === 'uninitialized' || a === 'all' || a.indexOf('copy') === 0 ||
			a === 'copyLink' || a === 'copyMove') return 'copy';
	if (a.indexOf('link') === 0) return 'link';
	return 'move';
}
D(g, '__nsDndEvent', { configurable: true, value: function (type, seq) {
	if (seq !== curSeq || !cur) {
		cur = new DataTransfer();
		cur._allowed = 'uninitialized';
		curSeq = seq;
	}
	if (type === 'dragstart') cur._mode = 'rw';
	else if (type === 'drop') cur._mode = 'ro';
	else cur._mode = 'p';
	if (type === 'dragenter' || type === 'dragover')
		cur._drop = defaultEffect(cur._allowed);
	return cur;
} });

/* draggable: images and links are by default (they are what the drag
 * starts from without the attribute) */
if (g.HTMLElement && !('draggable' in g.HTMLElement.prototype)) {
	D(g.HTMLElement.prototype, 'draggable', { configurable: true,
		get: function () {
			var v = this.getAttribute('draggable'), t;
			if (v !== null) {
				v = v.toLowerCase();
				if (v === 'true') return true;
				if (v === 'false') return false;
			}
			t = String(this.tagName).toUpperCase();
			return t === 'IMG' || (t === 'A' && this.hasAttribute('href'));
		},
		set: function (v) { this.setAttribute('draggable', v ? 'true' : 'false'); } });
}

[['DataTransfer', DataTransfer], ['DataTransferItem', DataTransferItem],
 ['DataTransferItemList', DataTransferItemList], ['DragEvent', DragEvent]].forEach(function (p) {
	D(g, p[0], { value: p[1], writable: true, configurable: true });
});
})();

/* Editing: contentEditable, isContentEditable, designMode, execCommand and
 * the caret in getSelection(), over the native caret in html/interaction.c
 * (__msEdit).  execCommand does what the native side can: insertText,
 * delete, forwardDelete, insertLineBreak, insertParagraph (a <br>),
 * selectAll, copy and cut (over a range);
 * queryCommandSupported says so, and no more.  No formatting commands. */
(function () {
var g = globalThis, D = Object.defineProperty, E = g.__msEdit;
if (typeof E !== 'function' || !g.HTMLElement) return;
var HP = g.HTMLElement.prototype, designOn = false;
var CMDS = ['insertText', 'delete', 'forwardDelete', 'insertLineBreak',
	'insertParagraph', 'selectAll', 'copy', 'cut'];

function ceAttr(el) {
	var v = el.getAttribute ? el.getAttribute('contenteditable') : null;
	if (v === null || v === undefined) return null;
	v = String(v).toLowerCase();
	if (v === '' || v === 'true') return 'true';
	if (v === 'false' || v === 'plaintext-only') return v;
	return null;
}
D(HP, 'contentEditable', { configurable: true,
	get: function () { return ceAttr(this) || 'inherit'; },
	set: function (v) {
		v = String(v).toLowerCase();
		if (v === 'inherit') this.removeAttribute('contenteditable');
		else if (v === 'true' || v === 'false' || v === 'plaintext-only')
			this.setAttribute('contenteditable', v);
		else throw new DOMException('invalid contentEditable value',
			'SyntaxError');
	} });
D(HP, 'isContentEditable', { configurable: true, get: function () {
	var n, a;
	for (n = this; n && n.nodeType === 1; n = n.parentNode) {
		a = ceAttr(n);
		if (a === 'false') return false;
		if (a) return true;
	}
	return designOn && !!this.parentNode;
} });

function norm(cmd) {
	var c = String(cmd).toLowerCase(), i;
	for (i = 0; i < CMDS.length; i++)
		if (CMDS[i].toLowerCase() === c) return CMDS[i];
	return null;
}
function caret() { return E('caret'); }

/* The one Selection object, over the native selection: the caret, or a
 * range (NetSurf's text selection, made by mouse, Shift and the movement
 * keys, Ctrl+A or script).  Where the native side can't take a range
 * (nodes without boxes), it is kept here only. */
function nodeLen(n) {
	return (n.nodeType === 3 || n.nodeType === 4 || n.nodeType === 8) ?
		String(n.data).length : (n.childNodes ? n.childNodes.length : 0);
}
function mkRange(sn, so, en, eo) {
	var r = document.createRange ? document.createRange() : null;
	if (!r || !sn) return r;
	r.setStart(sn, so);
	r.setEnd(en, eo);
	r.collapsed = (sn === en && so === eo);
	return r;
}
function Selection() {
	D(this, '_js', { value: { an: null, ao: 0, fn: null, fo: 0, fwd: true,
		n: 0 }, writable: true });
}
var SP = Selection.prototype;
function st(s) {
	var c = caret();
	if (c) return { an: c[2], ao: c[3], fn: c[0], fo: c[1], fwd: c[4],
		n: 1, nat: true };
	return s._js;
}
function jsSet(s, an, ao, fn, fo) {
	s._js = { an: an, ao: ao, fn: fn, fo: fo, fwd: true, n: an ? 1 : 0 };
}
function get(name, f) { D(SP, name, { configurable: true, get: f }); }
get('anchorNode', function () { return st(this).an; });
get('anchorOffset', function () { return st(this).ao; });
get('focusNode', function () { return st(this).fn; });
get('focusOffset', function () { return st(this).fo; });
get('rangeCount', function () { return st(this).n; });
get('isCollapsed', function () {
	var x = st(this);
	return x.an === x.fn && x.ao === x.fo;
});
get('type', function () {
	var x = st(this);
	return !x.n ? 'None' : (x.an === x.fn && x.ao === x.fo) ? 'Caret' :
		'Range';
});
get('direction', function () {
	var x = st(this);
	return (!x.n || (x.an === x.fn && x.ao === x.fo)) ? 'none' :
		x.fwd ? 'forward' : 'backward';
});
SP.getRangeAt = function (i) {
	var x = st(this);
	if (!x.n || i) return null;
	return x.fwd ? mkRange(x.an, x.ao, x.fn, x.fo) :
		mkRange(x.fn, x.fo, x.an, x.ao);
};
SP.setBaseAndExtent = function (an, ao, fn, fo) {
	ao = ao || 0; fo = fo || 0;
	if (an && fn && E('range', an, ao, fn, fo) && caret()) {
		jsSet(this, null);
		return;
	}
	E('clear');
	jsSet(this, an, ao, fn, fo);
};
SP.collapse = SP.setPosition = function (n, o) {
	if (!n) { this.removeAllRanges(); return; }
	o = o || 0;
	if (E('set', n, o)) { E('clear'); jsSet(this, null); return; }
	this.setBaseAndExtent(n, o, n, o);
};
SP.addRange = function (r) {
	if (r && r.startContainer)
		this.setBaseAndExtent(r.startContainer, r.startOffset,
			r.endContainer, r.endOffset);
};
SP.removeAllRanges = SP.empty = function () {
	E('clear');
	jsSet(this, null);
};
SP.removeRange = function () { this.removeAllRanges(); };
SP.extend = function (n, o) {
	var x = st(this);
	if (!x.n) throw new DOMException('no selection', 'InvalidStateError');
	this.setBaseAndExtent(x.an, x.ao, n, o || 0);
};
SP.selectAllChildren = function (n) {
	this.setBaseAndExtent(n, 0, n, nodeLen(n));
};
SP.collapseToStart = function () {
	var r = this.getRangeAt(0);
	if (r) this.collapse(r.startContainer, r.startOffset);
};
SP.collapseToEnd = function () {
	var r = this.getRangeAt(0);
	if (r) this.collapse(r.endContainer, r.endOffset);
};
SP.deleteFromDocument = function () {
	if (st(this).nat && !this.isCollapsed) E('cmd', 'delete');
};
SP.containsNode = function () { return false; };	/* not worked out */
SP.modify = function () {};
SP.toString = function () {
	var x = st(this);
	if (!x.nat || (x.an === x.fn && x.ao === x.fo)) return '';
	/* within one text node, from the DOM (the boxes may not have caught
	 * up with an edit yet); else the selected text as laid out */
	if (x.an === x.fn && x.an.nodeType === 3)
		return String(x.an.data).substring(Math.min(x.ao, x.fo),
			Math.max(x.ao, x.fo));
	return E('text');
};
var theSel = new Selection();
function getSelection() { return theSel; }
D(g, 'Selection', { value: Selection, writable: true, configurable: true });
g.getSelection = getSelection;

/* copy, cut and paste: ClipboardEvent with a clipboardData from
 * __nsClipEvent (html/interaction.c fires them).  In copy and cut a
 * listener may setData and cancel the event to put its own text on the
 * clipboard; in paste it can read the text. */
var M = g.Event;
function ClipboardEvent(type, init) {
	M.call(this, type, init);
	this.clipboardData = (init && init.clipboardData) || null;
}
ClipboardEvent.prototype = Object.create(M.prototype);
D(ClipboardEvent.prototype, 'constructor', { value: ClipboardEvent,
	writable: true, configurable: true });
D(g, 'ClipboardEvent', { value: ClipboardEvent, writable: true,
	configurable: true });
g.__nsClipEvent = function (type, data) {
	var DT = g.DataTransfer, dt, set;
	if (typeof DT !== 'function') return null;
	dt = new DT();
	if (type === 'paste') {
		if (data) dt.setData('text/plain', data);
		dt._mode = 'r';
	} else {
		set = dt.setData;
		dt.setData = function (t, v) {
			set.call(this, t, v);
			if (String(t).toLowerCase().indexOf('text') === 0)
				E('clip', String(v));
		};
	}
	return dt;
};

function editDoc(d) {
	if (d.__nsEdit) return;
	D(d, '__nsEdit', { value: 1 });
	D(d, 'designMode', { configurable: true,
		get: function () { return designOn ? 'on' : 'off'; },
		set: function (v) {
			v = String(v).toLowerCase();
			if (v === 'on' || v === 'off') {
				designOn = v === 'on';
				E('design', designOn);
			}
		} });
	d.execCommand = function (cmd, ui, value) {
		var c = norm(cmd), x = caret();
		if (!c || !x) return false;
		/* copy and cut need a range (copy also outside editing) */
		if ((c === 'copy' || c === 'cut') && x[0] === x[2] && x[1] === x[3])
			return false;
		if (c === 'insertText')
			return E('insert', value === undefined ? '' : String(value));
		return E('cmd', c);
	};
	d.queryCommandSupported = function (cmd) { return !!norm(cmd); };
	d.queryCommandEnabled = function (cmd) {
		var c = norm(cmd), x = caret();
		if (!c || !x) return false;
		if (c === 'copy' || c === 'cut')
			return !(x[0] === x[2] && x[1] === x[3]);
		return true;
	};
	d.queryCommandState = function () { return false; };
	d.queryCommandIndeterm = function () { return false; };
	d.queryCommandValue = function () { return ''; };
	d.getSelection = getSelection;
}
var prevDoc = g.__nsH5Doc;
g.__nsH5Doc = function () {
	if (typeof prevDoc === 'function') prevDoc();
	editDoc(document);
};
})();

/* TextEncoder and TextDecoder (UTF-8, UTF-16LE/BE and windows-1252), and
 * a Response that holds bytes, so fetch() has arrayBuffer() and blob() and
 * text() decodes UTF-8.  The earlier ones kept every body as a string and
 * turned characters into their low byte. */
(function () {
var g = globalThis, D = Object.defineProperty;
function hidden(o, k, v) {
	D(o, k, { value: v, writable: true, configurable: true });
}
function view(b) {
	if (b instanceof ArrayBuffer) return new Uint8Array(b);
	if (ArrayBuffer.isView(b))
		return new Uint8Array(b.buffer, b.byteOffset, b.byteLength);
	return null;
}
function encode(s) {
	var out = new Uint8Array(s.length * 3), n = 0, i, c, d;
	for (i = 0; i < s.length; i++) {
		c = s.charCodeAt(i);
		if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.length &&
				(d = s.charCodeAt(i + 1)) >= 0xDC00 && d < 0xE000) {
			c = 0x10000 + ((c - 0xD800) << 10) + (d - 0xDC00);
			i++;
		} else if (c >= 0xD800 && c < 0xE000) {
			c = 0xFFFD;
		}
		if (c < 0x80) {
			out[n++] = c;
		} else if (c < 0x800) {
			out[n++] = 0xC0 | (c >> 6); out[n++] = 0x80 | (c & 63);
		} else if (c < 0x10000) {
			out[n++] = 0xE0 | (c >> 12); out[n++] = 0x80 | ((c >> 6) & 63);
			out[n++] = 0x80 | (c & 63);
		} else {
			out[n++] = 0xF0 | (c >> 18); out[n++] = 0x80 | ((c >> 12) & 63);
			out[n++] = 0x80 | ((c >> 6) & 63); out[n++] = 0x80 | (c & 63);
		}
	}
	return out.slice(0, n);
}
function flush(out, buf) {
	return out + String.fromCharCode.apply(null, buf);
}
/* bytes a[0..end) as UTF-8; returns [string, bytes left at the end of an
 * incomplete sequence (only when stream)] */
function utf8(a, fatal, stream) {
	var out = '', buf = [], i = 0, len = a.length, b, need, cp, lo, hi, k,
		bad;
	while (i < len) {
		b = a[i++];
		if (b < 0x80) {
			buf.push(b);
		} else {
			need = 0;
			if (b >= 0xC2 && b <= 0xDF) { need = 1; cp = b & 31; }
			else if (b >= 0xE0 && b <= 0xEF) { need = 2; cp = b & 15; }
			else if (b >= 0xF0 && b <= 0xF4) { need = 3; cp = b & 7; }
			lo = b === 0xE0 ? 0xA0 : b === 0xF0 ? 0x90 : 0x80;
			hi = b === 0xED ? 0x9F : b === 0xF4 ? 0x8F : 0xBF;
			bad = need === 0;
			for (k = 0; !bad && k < need; k++) {
				if (i >= len) {
					if (stream) return [flush(out, buf), len - (i - k - 1)];
					bad = true;
					break;
				}
				if (a[i] < (k ? 0x80 : lo) || a[i] > (k ? 0xBF : hi)) {
					bad = true;
					break;
				}
				cp = (cp << 6) | (a[i++] & 63);
			}
			if (bad) {
				if (fatal) throw new TypeError('invalid UTF-8');
				buf.push(0xFFFD);
			} else if (cp >= 0x10000) {
				cp -= 0x10000;
				buf.push(0xD800 + (cp >> 10), 0xDC00 + (cp & 0x3FF));
			} else {
				buf.push(cp);
			}
		}
		if (buf.length >= 4096) { out = flush(out, buf); buf = []; }
	}
	return [flush(out, buf), 0];
}
var W1252 = [0x20AC, 0x81, 0x201A, 0x192, 0x201E, 0x2026, 0x2020, 0x2021,
	0x2C6, 0x2030, 0x160, 0x2039, 0x152, 0x8D, 0x17D, 0x8F, 0x90, 0x2018,
	0x2019, 0x201C, 0x201D, 0x2022, 0x2013, 0x2014, 0x2DC, 0x2122, 0x161,
	0x203A, 0x153, 0x9D, 0x17E, 0x178];
var LABELS = { 'utf-8': 'utf-8', 'utf8': 'utf-8', 'unicode-1-1-utf-8': 'utf-8',
	'utf-16le': 'utf-16le', 'utf-16': 'utf-16le', 'utf-16be': 'utf-16be',
	'windows-1252': 'windows-1252', 'iso-8859-1': 'windows-1252',
	'latin1': 'windows-1252', 'ascii': 'windows-1252',
	'us-ascii': 'windows-1252', 'cp1252': 'windows-1252',
	'l1': 'windows-1252', 'iso8859-1': 'windows-1252' };

function TextEncoder() {
	if (!(this instanceof TextEncoder))
		throw new TypeError("Constructor TextEncoder requires 'new'");
}
D(TextEncoder.prototype, 'encoding', { get: function () { return 'utf-8'; },
	configurable: true });
TextEncoder.prototype.encode = function (s) {
	return encode(String(s === undefined ? '' : s));
};
TextEncoder.prototype.encodeInto = function (s, dest) {
	var read = 0, written = 0, i, c, e;
	s = String(s);
	for (i = 0; i < s.length; i++) {
		c = s.charCodeAt(i);
		e = encode(s.substr(i, c >= 0xD800 && c < 0xDC00 ? 2 : 1));
		if (written + e.length > dest.length) break;
		dest.set(e, written);
		written += e.length;
		if (c >= 0xD800 && c < 0xDC00 && i + 1 < s.length) { i++; read++; }
		read++;
	}
	return { read: read, written: written };
};

function TextDecoder(label, opts) {
	if (!(this instanceof TextDecoder))
		throw new TypeError("Constructor TextDecoder requires 'new'");
	var l = String(label === undefined ? 'utf-8' : label).trim().toLowerCase();
	if (!LABELS[l]) throw new RangeError('unsupported encoding: ' + label);
	hidden(this, '_enc', LABELS[l]);
	hidden(this, '_fatal', !!(opts && opts.fatal));
	hidden(this, '_nobom', !!(opts && opts.ignoreBOM));
	hidden(this, '_left', null);
	hidden(this, '_bomDone', false);
}
D(TextDecoder.prototype, 'encoding', { get: function () { return this._enc; },
	configurable: true });
D(TextDecoder.prototype, 'fatal', { get: function () { return this._fatal; },
	configurable: true });
D(TextDecoder.prototype, 'ignoreBOM', { get: function () { return this._nobom; },
	configurable: true });
TextDecoder.prototype.decode = function (input, opts) {
	var a = input === undefined || input === null ? new Uint8Array(0) :
		view(input), stream = !!(opts && opts.stream), r, s = '', i, c, t;
	if (a === null) throw new TypeError('decode needs a buffer');
	if (this._left) {
		t = new Uint8Array(this._left.length + a.length);
		t.set(this._left); t.set(a, this._left.length);
		a = t;
		this._left = null;
	}
	if (this._enc === 'utf-8') {
		r = utf8(a, this._fatal, stream);
		s = r[0];
		if (r[1]) this._left = a.slice(a.length - r[1]);
	} else if (this._enc === 'windows-1252') {
		for (i = 0; i < a.length; i++) {
			c = a[i];
			s += String.fromCharCode(c >= 0x80 && c < 0xA0 ? W1252[c - 0x80] : c);
		}
	} else {
		var be = this._enc === 'utf-16be', n = a.length & ~1, buf = [];
		for (i = 0; i < n; i += 2) {
			buf.push(be ? (a[i] << 8) | a[i + 1] : a[i] | (a[i + 1] << 8));
			if (buf.length >= 4096) { s = flush(s, buf); buf = []; }
		}
		s = flush(s, buf);
		if (n < a.length) {
			if (stream) this._left = a.slice(n);
			else if (this._fatal) throw new TypeError('odd UTF-16 length');
			else s += '\ufffd';
		}
	}
	if (!this._bomDone && !this._nobom && s.charCodeAt(0) === 0xFEFF)
		s = s.slice(1);
	this._bomDone = stream && s.length > 0 ? true : stream && this._bomDone;
	if (!stream) this._bomDone = false;
	return s;
};
[['TextEncoder', TextEncoder], ['TextDecoder', TextDecoder]].forEach(function (p) {
	D(g, p[0], { value: p[1], writable: true, configurable: true });
});

/* ---- Response ---- */
var Headers = g.Headers;
if (typeof Headers !== 'function') return;
function Response(body, init) {
	if (!(this instanceof Response))
		throw new TypeError("Constructor Response requires 'new'");
	init = init || {};
	var st = init.status === undefined ? 200 : +init.status;
	if (!(st >= 200 && st <= 599))
		throw new RangeError('Response status must be 200 to 599');
	setup(this, body, st, init);
}
function setup(r, body, st, init) {
	r.status = st;
	r.statusText = init.statusText === undefined ? '' : String(init.statusText);
	r.ok = st >= 200 && st < 300;
	r.headers = new Headers(init.headers);
	r.url = init.url || '';
	r.type = init.type || 'default';
	r.redirected = false;
	r.bodyUsed = false;
	if (body === undefined) body = null;
	if (body !== null && typeof body !== 'string' && !view(body) &&
			!(g.Blob && body instanceof g.Blob))
		body = String(body);
	if (typeof body === 'string' && !r.headers.has('content-type'))
		r.headers.set('content-type', 'text/plain;charset=UTF-8');
	if (g.Blob && body instanceof g.Blob && body.type &&
			!r.headers.has('content-type'))
		r.headers.set('content-type', body.type);
	hidden(r, '_src', body);
	r.body = null;	/* no body stream; read it with the methods */
}
/* the body's bytes, once */
function bytes(r) {
	var s = r._src, v;
	if (r.bodyUsed) return Promise.reject(new TypeError('body already read'));
	r.bodyUsed = true;
	if (s === null) return Promise.resolve(new Uint8Array(0));
	if (typeof s === 'string') return Promise.resolve(encode(s));
	if ((v = view(s)) !== null) return Promise.resolve(v.slice(0));
	return s.arrayBuffer().then(function (b) { return new Uint8Array(b); });
}
var RP = Response.prototype;
RP.arrayBuffer = function () {
	return bytes(this).then(function (u) {
		return u.byteOffset === 0 && u.byteLength === u.buffer.byteLength ?
			u.buffer : u.slice(0).buffer;
	});
};
RP.text = function () {
	return bytes(this).then(function (u) { return utf8(u, false, false)[0]; });
};
RP.json = function () {
	return this.text().then(function (t) { return JSON.parse(t); });
};
RP.blob = function () {
	var type = this.headers.get('content-type') || '';
	return bytes(this).then(function (u) { return new g.Blob([u], { type: type }); });
};
RP.formData = function () {
	return Promise.reject(new TypeError('Response.formData is not supported here'));
};
RP.clone = function () {
	var c;
	if (this.bodyUsed) throw new TypeError('body already read');
	c = Object.create(RP);
	setup(c, view(this._src) ? view(this._src).slice(0) : this._src,
		this.status, { statusText: this.statusText, headers: this.headers,
		url: this.url, type: this.type });
	c.ok = this.ok;
	return c;
};
Response.error = function () {
	var r = Object.create(RP);
	setup(r, null, 0, { type: 'error' });
	r.ok = false;
	return r;
};
Response.redirect = function (url, status) {
	var r = Object.create(RP);
	status = status === undefined ? 302 : +status;
	if ([301, 302, 303, 307, 308].indexOf(status) < 0)
		throw new RangeError('not a redirect status');
	setup(r, null, status, { headers: { location: String(url) } });
	return r;
};
Response.json = function (data, init) {
	init = init || {};
	var r = new Response(JSON.stringify(data), init);
	r.headers.set('content-type', 'application/json');
	return r;
};
D(g, 'Response', { value: Response, writable: true, configurable: true });
})();

/* Canvas 2D: html5_canvas.js, loaded on first use (see lazyAt) */

/* Batch 6 (legacy-Windows port): XHR progress, EventSource, custom
 * elements, Web Animations, and the properties of iframe srcdoc/sandbox,
 * script defer and integrity (box_special.c, browser_window.c and
 * script.c act on the attributes). */
(function () {
var g = globalThis, D = Object.defineProperty;
function hidden(o, k, v) { D(o, k, { value: v, writable: true, configurable: true }); }
function acc(o, k, get, set) { D(o, k, { get: get, set: set, configurable: true }); }
function strProp(P, name, attr) {
	if (!P || name in P) return;
	acc(P, name, function () { var v = this.getAttribute(attr); return v === null ? '' : v; },
		function (v) { this.setAttribute(attr, String(v)); });
}
function boolProp(P, name) {
	if (!P || name in P) return;
	acc(P, name, function () { return this.hasAttribute(name); },
		function (v) { if (v) this.setAttribute(name, ''); else this.removeAttribute(name); });
}
/* a DOMTokenList over an attribute */
function tokens(el, attr, supported) {
	function list() { var v = el.getAttribute(attr); return v ? v.split(/\s+/).filter(Boolean) : []; }
	function set(a) { el.setAttribute(attr, a.join(' ')); }
	var t = {
		contains: function (x) { return list().indexOf(String(x)) >= 0; },
		add: function () { var a = list(), i; for (i = 0; i < arguments.length; i++) if (a.indexOf(String(arguments[i])) < 0) a.push(String(arguments[i])); set(a); },
		remove: function () { var a = list(), i, v; for (i = 0; i < arguments.length; i++) { v = String(arguments[i]); a = a.filter(function (y) { return y !== v; }); } set(a); },
		toggle: function (x, f) { var has = this.contains(x); if (f === undefined ? has : !f) { set(list().filter(function (y) { return y !== String(x); })); return false; } if (!has) this.add(x); return true; },
		item: function (i) { var a = list(); return i < a.length ? a[i] : null; },
		supports: function (x) { return supported.indexOf(String(x).toLowerCase()) >= 0; },
		toString: function () { return el.getAttribute(attr) || ''; }
	};
	acc(t, 'length', function () { return list().length; });
	acc(t, 'value', function () { return el.getAttribute(attr) || ''; }, function (v) { el.setAttribute(attr, String(v)); });
	return t;
}
var IF = g.HTMLIFrameElement && g.HTMLIFrameElement.prototype;
strProp(IF, 'srcdoc', 'srcdoc');
if (IF && !('sandbox' in IF))
	acc(IF, 'sandbox', function () {
		return tokens(this, 'sandbox', ['allow-scripts', 'allow-forms',
			'allow-same-origin', 'allow-popups', 'allow-modals',
			'allow-top-navigation']);
	}, function (v) { this.setAttribute('sandbox', String(v)); });

/* ---- MessagePort transfer (port) ----
 * Ports in a transfer list: within this page they are handed over as
 * they are (event.ports). Another frame or a worker has a heap of its
 * own, so there the real port stays here and the other side gets a
 * stand-in: what the port's partner posts is sent across to it, and what
 * the stand-in posts comes back and is posted from the real port. In the
 * message itself a port becomes { __nsPortRef: id } on the way.  Google's
 * ad-quality frame (sodar) and Permutive's worker take a port this way. */
(function () {
var MP = g.MessagePort && g.MessagePort.prototype;
if (!MP) return;
function isPort(p) {
	return !!p && typeof p === 'object' && typeof p.postMessage === 'function' &&
		('__msPeer' in p || '_nsSend' in p);
}
function plist(t) {
	t = t && !Array.isArray(t) ? t.transfer || [] : t || [];
	return Array.prototype.filter.call(t, isPort);
}
function fire(port, ev) {
	var a, i, copy;
	if (port.__msClosed) return;
	try {
		if (typeof port.onmessage === 'function') port.onmessage.call(port, ev);
		a = (port.__msListeners && port.__msListeners.message) || [];
		copy = a.slice();
		for (i = 0; i < copy.length; i++) copy[i].call(port, ev);
	} catch (e) { if (typeof g.reportError === 'function') g.reportError(e); }
}
D(MP, 'postMessage', { writable: true, configurable: true,
	value: function postMessage(data, transfer) {
		var peer = this.__msPeer, pl = plist(transfer);
		if (typeof this._nsSend === 'function') { this._nsSend(data, transfer); return; }
		if (!peer || this.__msClosed) return;
		setTimeout(function () {
			fire(peer, new MessageEvent('message', { data: data, ports: pl }));
		}, 0);
	} });
var real = {}, stand = {}, seq = 0;
/* port p goes to another heap; send(ctl) reaches that side */
function out(p, send) {
	var id = 'p' + (++seq) + '.' + Math.random().toString(36).slice(2, 8);
	real[id] = p;
	/* (ports in what comes through go across too: sodar sends more) */
	p.onmessage = function (e) {
		var pk = pack(e.data, e.ports, send);
		send({ to: id, v: pk[0], p: pk[1] });
	};
	return id;
}
function inPort(id, send) {
	var s = new g.MessagePort();
	hidden(s, '_nsSend', function (d, transfer) {
		var pk = pack(d, transfer, send);
		send({ back: id, v: pk[0], p: pk[1] });
	});
	stand[id] = s;
	return s;
}
/* a control message from the other side; send reaches that side */
function ctl(m, send) {
	var p, up;
	if (!m) return;
	up = unpack(m.v, m.p, send);
	if (m.to !== undefined) {
		p = stand[m.to];
		if (p) fire(p, new MessageEvent('message', { data: up[0], ports: up[1] }));
	} else if (m.back !== undefined) {
		p = real[m.back];
		if (p) p.postMessage(up[0], up[1]);
	}
}
/* ports in data (to two levels) and in the transfer list -> references;
 * returns [data, ids of the transfer list's ports] */
function pack(data, transfer, send) {
	var pl = plist(transfer), ids = new Map();
	function ref(p) {
		if (!ids.has(p)) ids.set(p, out(p, send));
		return { __nsPortRef: ids.get(p) };
	}
	function walk(v, depth) {
		var o, k;
		if (isPort(v)) return ref(v);
		if (depth > 2 || !v || typeof v !== 'object' ||
				Object.getPrototypeOf(v) !== Object.prototype && !Array.isArray(v))
			return v;
		o = Array.isArray(v) ? [] : {};
		for (k in v) if (Object.prototype.hasOwnProperty.call(v, k))
			o[k] = walk(v[k], depth + 1);
		return o;
	}
	if (!pl.length) return [data, []];
	data = walk(data, 0);
	return [data, pl.map(function (p) { return ref(p).__nsPortRef; })];
}
function unpack(data, refs, send) {
	var made = {};
	function port(id) { return made[id] || (made[id] = inPort(id, send)); }
	function walk(v, depth) {
		var k;
		if (!v || typeof v !== 'object' || depth > 2) return v;
		if (typeof v.__nsPortRef === 'string') return port(v.__nsPortRef);
		for (k in v) if (Object.prototype.hasOwnProperty.call(v, k))
			v[k] = walk(v[k], depth + 1);
		return v;
	}
	if (!refs || !refs.length) return [data, []];
	return [walk(data, 0), refs.map(port)];
}
hidden(g, '__nsPB', { list: plist, isPort: isPort, pack: pack,
	unpack: unpack, ctl: ctl });
/* window.postMessage to this page itself: ports handed over as they are */
D(g, 'postMessage', { writable: true, configurable: true,
	value: function postMessage(data, targetOrigin, transfer) {
		var o = targetOrigin, mine = g.location && g.location.origin || 'null', pl;
		if (arguments.length < 1) throw new TypeError('postMessage requires a message');
		if (o && typeof o === 'object') { transfer = o.transfer; o = o.targetOrigin; }
		o = o === undefined ? '/' : String(o);
		if (o !== '*' && o !== '/') {
			try { o = new URL(o).origin; }
			catch (e) { throw new DOMException('Invalid target origin: ' + o, 'SyntaxError'); }
			if (o !== mine) return;
		}
		pl = plist(transfer);
		setTimeout(function () {
			g.dispatchEvent(new MessageEvent('message', { data: data,
				origin: mine, source: g, ports: pl }));
		}, 0);
	} });
})();

/* ---- other frames' windows (qjs_notify_impl.h, qjs_port.c) ----
 * Each page has its own heap, so window.parent, window.top and
 * iframe.contentWindow are stand-ins whose use is postMessage; the message
 * travels as JSON (functions, Blobs and the like don't survive it). */
function FrameWindow(kind, el) {
	hidden(this, '_k', kind);
	hidden(this, '_el', el || null);
}
FrameWindow.prototype.postMessage = function (data, targetOrigin, transfer) {
	var to = targetOrigin, json, k = this._k, el = this._el, pk, PB = g.__nsPB;
	if (arguments.length < 1) throw new TypeError('postMessage requires a message');
	if (to && typeof to === 'object') { transfer = to.transfer; to = to.targetOrigin; }
	to = to === undefined ? '/' : String(to);
	if (to !== '*' && to !== '/') {
		try { to = new URL(to).origin; }
		catch (e) { throw new DOMException('Invalid target origin: ' + to, 'SyntaxError'); }
	}
	/* ports: references, and the frame's stand-ins relay through here */
	pk = PB ? PB.pack(data, transfer, function (m) {
		__nsFramePost(k, el, JSON.stringify({ c: m }), '*', location.origin);
	}) : [data, []];
	try { json = JSON.stringify(pk[1].length ? { v: pk[0], p: pk[1] } : { v: pk[0] }); }
	catch (e) { throw new DOMException('The message could not be cloned', 'DataCloneError'); }
	__nsFramePost(k, el, json, to, location.origin);
};
FrameWindow.prototype.focus = function () {};
FrameWindow.prototype.blur = function () {};
FrameWindow.prototype.close = function () {};
acc(FrameWindow.prototype, 'closed', function () {
	return this._k === 2 ? !__nsFrameId(this._el) : false;
});
acc(FrameWindow.prototype, 'window', function () { return this; });
acc(FrameWindow.prototype, 'self', function () { return this; });
acc(FrameWindow.prototype, 'frames', function () { return this; });
acc(FrameWindow.prototype, 'parent', function () { return this._k === 2 ? g : g.top; });
acc(FrameWindow.prototype, 'top', function () { return this._k === 2 ? g.top : this; });
/* ---- same-origin access into other frames: remote objects ----
 * Another frame's objects live in another runtime, so they can't be held
 * here. Each page keeps a table of the objects it has handed out (handle
 * 0 is its window); the other side holds a Proxy whose every get, set,
 * call and the like goes through __nsRemote (qjs_notify_impl.h), which
 * runs __nsRemoteOp in that page's context there and then. Values cross
 * as JSON: primitives as they are, objects and functions as handles (a
 * function passed across, an event listener, becomes a proxy that calls
 * back). Only between pages of the same origin (qjs_port_frame_peer). A
 * page's handles are stamped with an epoch, so a proxy for an object of
 * a page since navigated away throws instead of reaching a stranger. */
var remoteObjs = [g], remoteIds = new Map(), proxies = new Map();
var remoteEpoch = String(Math.random()).slice(2, 10);
var REMOTE = typeof Symbol === 'function' ? Symbol('remote') : '__nsRemoteInfo';
remoteIds.set(g, 0);
function rput(o) {
	var id = remoteIds.get(o);
	if (id === undefined) {
		id = remoteObjs.length;
		remoteObjs.push(o);
		remoteIds.set(o, id);
	}
	return id;
}
/* a peer: { k: 0 } the parent, { k: 1 } the top page, { k: 2, el } the
 * page in iframe el, null one we can't call back */
function peerKey(p) {
	if (!p) return 'x';
	return p.k === 2 ? 'f' + __nsFrameId(p.el) : p.k === 1 ? 't' : 'p';
}
function remoteInfo(v) {
	try { return v[REMOTE]; } catch (e) { return undefined; }
}
function enc(v, peer) {
	var t = typeof v, r;
	if (v === undefined) return { u: 1 };
	if (t === 'number') {
		if (v !== v || v === Infinity || v === -Infinity) return { n: String(v) };
		if (v === 0 && 1 / v < 0) return { n: '-0' };
		return { v: v };
	}
	if (v === null || t === 'string' || t === 'boolean') return { v: v };
	if (t === 'object' || t === 'function') {
		r = remoteInfo(v);
		if (r) return r.key === peerKey(peer) ? { y: r.id, e: r.epoch } : { u: 1 };
		return { m: rput(v), f: t === 'function', e: remoteEpoch };
	}
	return { u: 1 };
}
function dec(d, peer) {
	if (!d || d.u) return undefined;
	if ('v' in d) return d.v;
	if (d.n !== undefined) return d.n === '-0' ? -0 : Number(d.n);
	if (d.y !== undefined) {
		if (d.y !== 0 && d.e !== remoteEpoch) throw new TypeError('an object of a page since left');
		return remoteObjs[d.y];
	}
	if (d.m !== undefined) return peer ? rproxy(peer, d.m, d.f, d.e) : undefined;
	return undefined;
}
/* ask peer; null: no page there yet; throws for another origin */
function rask(peer, req) {
	var out = __nsRemote(peer.k, peer.el || null, JSON.stringify(req)), r, E;
	if (out === false)
		throw new DOMException('Blocked a frame from accessing a cross-origin frame', 'SecurityError');
	if (out === null) return { none: true };
	r = JSON.parse(out);
	if (r.err !== undefined) {
		E = /^[A-Za-z]*Error$/.test(r.name) && typeof g[r.name] === 'function' ? g[r.name] : Error;
		throw new E(r.err);
	}
	return { value: dec(r.ok, peer) };
}
function rcall(peer, req) {
	var r = rask(peer, req);
	if (r.none) throw new TypeError('the frame has no page');
	return r.value;
}
function rproxy(peer, id, isFn, epoch) {
	var key = peerKey(peer) + ':' + epoch + ':' + id, p = proxies.get(key), info;
	if (p) return p;
	info = { key: peerKey(peer), id: id, epoch: epoch };
	function req(o) { o.id = id; o.e = epoch; return rcall(peer, o); }
	function args(a) { return Array.prototype.map.call(a, function (x) { return enc(x, peer); }); }
	p = new Proxy(isFn ? function () {}.bind(null) : {}, {
		get: function (t, k) {
			if (k === REMOTE) return info;
			if (typeof k === 'symbol') return undefined;
			return req({ op: 'get', key: k });
		},
		set: function (t, k, v) {
			if (typeof k !== 'symbol') req({ op: 'set', key: k, val: enc(v, peer) });
			return true;
		},
		has: function (t, k) { return typeof k === 'symbol' ? false : req({ op: 'has', key: k }); },
		deleteProperty: function (t, k) {
			return typeof k === 'symbol' ? true : req({ op: 'del', key: k });
		},
		ownKeys: function (t) {
			var own = Reflect.ownKeys(t), keys = req({ op: 'keys' }), i;
			for (i = 0; i < keys.length; i++) if (own.indexOf(keys[i]) < 0) own.push(keys[i]);
			return own;
		},
		getOwnPropertyDescriptor: function (t, k) {
			var d = Reflect.getOwnPropertyDescriptor(t, k);
			if (d || typeof k === 'symbol') return d;
			if (!req({ op: 'own', key: k })) return undefined;
			return { value: req({ op: 'get', key: k }), writable: true,
				enumerable: true, configurable: true };
		},
		apply: function (t, self, a) {
			return req({ op: 'apply', self: enc(self, peer), args: args(a) });
		},
		construct: function (t, a) { return req({ op: 'new', args: args(a) }); }
	});
	proxies.set(key, p);
	return p;
}
hidden(g, '__nsRemoteOp', function (json, rel, relId) {
	var r, peer = null, o, res, a;
	if (rel === 0) peer = { k: 0 };
	else if (rel === 2) { o = frameById(relId); if (o) peer = { k: 2, el: o }; }
	try {
		r = JSON.parse(json);
		if (r.op === 'frameElement')
			return JSON.stringify({ ok: enc(rel === 2 ? frameById(relId) : null, peer) });
		if (r.id !== 0 && r.e !== remoteEpoch) throw new TypeError('an object of a page since left');
		o = remoteObjs[r.id];
		if (o === undefined) throw new TypeError('no such object');
		switch (r.op) {
		case 'get': res = o[r.key]; break;
		case 'set': o[r.key] = dec(r.val, peer); break;
		case 'has': res = r.key in o; break;
		case 'del': res = delete o[r.key]; break;
		case 'own': res = Object.prototype.hasOwnProperty.call(o, r.key); break;
		case 'keys': return JSON.stringify({ ok: { v: Object.keys(o) } });
		case 'apply':
			res = o.apply(dec(r.self, peer), r.args.map(function (x) { return dec(x, peer); }));
			break;
		case 'new':
			a = r.args.map(function (x) { return dec(x, peer); });
			res = new (Function.prototype.bind.apply(o, [null].concat(a)))();
			break;
		default: throw new TypeError('bad request ' + r.op);
		}
		return JSON.stringify({ ok: enc(res, peer) });
	} catch (e) {
		return JSON.stringify({ err: String(e && e.message !== undefined ? e.message : e),
			name: (e && e.name) || 'Error' });
	}
});

/* window.parent, window.top and iframe.contentWindow: the stand-in's own
 * members (postMessage and the like) here, anything else read from the
 * other page's window when it is of the same origin (a SecurityError
 * otherwise, as elsewhere), undefined while it has no page yet */
var LOCAL = { postMessage: 1, closed: 1, focus: 1, blur: 1, close: 1, window: 1,
	self: 1, parent: 1, top: 1, _k: 1, _el: 1 };
function windowProxy(stand, peer) {
	var info = { key: peerKey(peer), id: 0, epoch: '' };
	return new Proxy(stand, {
		get: function (t, k, recv) {
			var r;
			if (k === REMOTE) { info.key = peerKey(peer); return info; }
			if (typeof k === 'symbol' || LOCAL[k]) return Reflect.get(t, k, recv);
			r = rask(peer, { op: 'get', id: 0, key: k });
			if (r.none) return k === 'document' && peer.k === 2 ? blankDoc(peer.el) : undefined;
			return r.value;
		},
		set: function (t, k, v) {
			if (typeof k === 'symbol' || LOCAL[k]) return Reflect.set(t, k, v);
			rask(peer, { op: 'set', id: 0, key: k, val: enc(v, peer) });
			return true;
		},
		has: function (t, k) {
			var r;
			if (typeof k === 'symbol' || LOCAL[k]) return k in t;
			try { r = rask(peer, { op: 'has', id: 0, key: k }); } catch (e) { return false; }
			return r.none ? false : r.value;
		}
	});
}
/* location.origin and protocol: the parser longboard_qjs.c gives location
 * looks for "://", so a data: page (a srcdoc frame, a written blank one)
 * had origin "//data:text" and no protocol. A srcdoc or written frame has
 * its parent's origin (qjs_port_frame_origin); other pages without a host
 * have an opaque one. */
if (g.location) {
	D(g.location, 'origin', { get: function () {
		var inh = __nsFrameOrigin(), m;
		if (inh) return inh;
		m = /^(https?|wss?|ftp):\/\/(?:[^\/?#@]*@)?([^\/?#]*)/i.exec(String(g.location.href));
		return m ? m[1].toLowerCase() + '://' + m[2].toLowerCase() : 'null';
	}, configurable: true });
	D(g.location, 'protocol', { get: function () {
		var m = /^([a-z][a-z0-9+.\-]*):/i.exec(String(g.location.href));
		return m ? m[1].toLowerCase() + ':' : '';
	}, configurable: true });
}
var frameUp = [null, null];
function upWindow(k) {
	var d = __nsFrameDepth();
	if (!d) return g;
	if (d === 1) k = 0;	/* the parent is the top page */
	return frameUp[k] || (frameUp[k] = windowProxy(new FrameWindow(k), { k: k }));
}
/* parent and frames are replaceable (var parent = ...), top is not */
function replaceable(name, get) {
	D(g, name, { get: get, set: function (v) {
		D(g, name, { value: v, writable: true, configurable: true, enumerable: true });
	}, configurable: true, enumerable: true });
}
replaceable('parent', function () { return upWindow(0); });
replaceable('frameElement', function () {
	var r;
	if (!__nsFrameDepth()) return null;
	try { r = rask({ k: 0 }, { op: 'frameElement', id: 0 }); } catch (e) { return null; }
	return r.none ? null : r.value || null;
});
/* frames[i], frames[name] and window.length: this page's iframes */
function frameList() {
	return Array.prototype.slice.call(document.getElementsByTagName('iframe'));
}
var framesProxy = new Proxy(g, {
	get: function (t, k) {
		var list, i;
		if (typeof k === 'string') {
			list = frameList();
			if (/^\d+$/.test(k)) return list[+k] ? list[+k].contentWindow : undefined;
			if (k === 'length') return list.length;
			for (i = 0; i < list.length; i++)
				if (list[i].getAttribute('name') === k) return list[i].contentWindow;
		}
		return t[k];
	}
});
replaceable('frames', function () { return framesProxy; });
replaceable('length', function () { return frameList().length; });
D(g, 'top', { get: function () { return upWindow(1); }, configurable: true, enumerable: true });
if (IF) {
	acc(IF, 'contentWindow', function () {
		if (this.isConnected === false) return null;
		if (!this.__fw) hidden(this, '__fw', windowProxy(new FrameWindow(2, this), { k: 2, el: this }));
		return this.__fw;
	});
	/* the page's document if it is of this origin, else null; until an
	 * iframe without src has a page, its blank document (blankDoc) */
	acc(IF, 'contentDocument', function () {
		var r;
		if (this.isConnected === false) return null;
		try { r = rask({ k: 2, el: this }, { op: 'get', id: 0, key: 'document' }); }
		catch (e) { return null; }
		return r.none ? blankDoc(this) : r.value;
	});
}

/* An iframe added by script has an empty about:blank document at once in
 * other browsers, and pages write into it straight away (open, write,
 * close, or DOM calls). Here the frame's page loads later, in another
 * runtime, so until it has one an iframe without src (or with an empty
 * one or about:blank) and without srcdoc gets a stand-in: a detached
 * html element of this page, with head and body, in a document-shaped
 * object. Whatever it comes to hold is handed to the frame as its page
 * (__nsFrameWrite: a data: URL with this page's origin, loaded from the
 * next rebuild), where the scripts written into it run. The hand-off
 * happens on close(), and whenever its markup has changed, checked every
 * 100 ms until 4 s pass without a change. */
function blankDoc(el) {
	var src = el.getAttribute('src'), html, head, body, buf = null, last, quiet = 0, d;
	if (el.hasAttribute('srcdoc') || (src && src !== 'about:blank')) return null;
	if (el.__blank) return el.__blank;
	html = document.createElement('html');
	head = document.createElement('head');
	body = document.createElement('body');
	html.appendChild(head);
	html.appendChild(body);
	function sync() {
		var l = html.getElementsByTagName('head'), m = html.getElementsByTagName('body');
		head = l[0] || html.insertBefore(document.createElement('head'), html.firstChild);
		body = m[0] || html.appendChild(document.createElement('body'));
	}
	function markup() { return '<!DOCTYPE html>' + html.outerHTML; }
	function handOff() {
		var m = markup();
		if (m !== last) { last = m; quiet = 0; __nsFrameWrite(el, m); }
	}
	function poll() {
		handOff();
		if (++quiet < 40 && el.__blank === d) setTimeout(poll, 100);
	}
	function all(sel) { return html.querySelectorAll(sel); }
	d = {
		nodeType: 9, nodeName: '#document', URL: 'about:blank', documentURI: 'about:blank',
		readyState: 'complete', contentType: 'text/html', characterSet: 'UTF-8',
		compatMode: 'CSS1Compat', location: { href: 'about:blank' },
		createElement: function (n) { return document.createElement(n); },
		createElementNS: function (ns, n) { return document.createElementNS(ns, n); },
		createTextNode: function (t) { return document.createTextNode(t); },
		createComment: function (t) { return document.createComment(t); },
		createDocumentFragment: function () { return document.createDocumentFragment(); },
		getElementById: function (id) {
			var l = html.getElementsByTagName('*'), i;
			for (i = 0; i < l.length; i++) if (l[i].id === String(id)) return l[i];
			return null;
		},
		getElementsByTagName: function (t) {
			return String(t).toLowerCase() === 'html' ? [html] : html.getElementsByTagName(t);
		},
		getElementsByClassName: function (c) { return html.getElementsByClassName(c); },
		querySelector: function (q) { return html.querySelector(q); },
		querySelectorAll: all,
		open: function () {
			buf = '';
			html.innerHTML = '<head></head><body></body>';
			sync();
			return d;
		},
		write: function () {
			if (buf === null) d.open();
			buf += Array.prototype.join.call(arguments, '');
			html.innerHTML = buf.replace(/^\s*<!doctype[^>]*>/i, '');
			sync();
		},
		writeln: function () {
			d.write(Array.prototype.join.call(arguments, '') + '\n');
		},
		close: function () { buf = null; handOff(); },
		addEventListener: function () {},
		removeEventListener: function () {},
		hasFocus: function () { return false; }
	};
	acc(d, 'documentElement', function () { return html; });
	acc(d, 'head', function () { return head; });
	acc(d, 'body', function () { return body; });
	acc(d, 'defaultView', function () { return el.contentWindow; });
	acc(d, 'title', function () {
		var t = head.getElementsByTagName('title')[0];
		return t ? t.textContent : '';
	}, function (v) {
		var t = head.getElementsByTagName('title')[0];
		if (!t) t = head.appendChild(document.createElement('title'));
		t.textContent = String(v);
	});
	last = markup();
	hidden(el, '__blank', d);
	setTimeout(poll, 0);
	return d;
}
function frameById(id) {
	var list = document.getElementsByTagName('iframe'), i;
	for (i = 0; i < list.length; i++)
		if (__nsFrameId(list[i]) === id) return list[i];
	return null;
}
/* an iframe's page finished loading (qjs_notify_impl.h): load at the
 * element, which runs its onload too */
hidden(g, '__nsFrameLoad', function (id) {
	var el = frameById(id);
	if (el) el.dispatchEvent(new Event('load'));
});
hidden(g, '__nsFrameMessage', function (json, origin, to, fromParent, id) {
	var mine = location.origin, data, src = null, list, o, back, up, PB = g.__nsPB;
	if (to === '/' ? origin !== mine : to !== '*' && to !== mine) return;
	try { o = JSON.parse(json); } catch (e) { return; }
	if (fromParent) src = g.parent;
	else {
		list = frameById(id);
		if (list) src = list.contentWindow;
	}
	back = function (m) {
		__nsFramePost(fromParent ? 0 : 2, fromParent ? null : list,
			JSON.stringify({ c: m }), '*', mine);
	};
	/* a transferred port's traffic (MessagePort transfer above) */
	if (o && o.c) { if (PB) PB.ctl(o.c, back); return; }
	data = o.v;
	up = PB && o.p ? PB.unpack(data, o.p, back) : [data, []];
	g.dispatchEvent(new MessageEvent('message', { data: up[0], origin: origin,
		source: src, ports: up[1] }));
});
var SC = g.HTMLScriptElement && g.HTMLScriptElement.prototype;
boolProp(SC, 'defer');
strProp(SC, 'integrity', 'integrity');
strProp(g.HTMLLinkElement && g.HTMLLinkElement.prototype, 'integrity', 'integrity');
/* the stream's name in the 2015 Streams drafts, which html5test asks for */
/* (a getter, as reading WritableStream here would load the streams part
 * in every realm; it becomes a plain value on first use) */
if ('WritableStream' in g && !('WriteableStream' in g))
	D(g, 'WriteableStream', { configurable: true,
		get: function () {
			var v = g.WritableStream;
			D(g, 'WriteableStream', { value: v, writable: true, configurable: true });
			return v;
		},
		set: function (v) {
			D(g, 'WriteableStream', { value: v, writable: true, configurable: true });
		} });

/* ---- XHR: the text so far (longboard_js_fetch.c, every 50 ms of data) ---- */
if (g.XMLHttpRequest)
	hidden(g.XMLHttpRequest.prototype, '__onNativeProgress', function () {
		if (this.readyState === 4) return;
		this.readyState = 3;
		if (typeof this._fire === 'function') {
			this._fire('readystatechange');
			this._fire('progress');
		}
	});

/* ---- EventSource (server-sent events) over XHR ---- */
function ES(url, init) {
	if (!(this instanceof ES)) throw new TypeError("Constructor EventSource requires 'new'");
	var u;
	try { u = new URL(String(url), document.baseURI || location.href).href; }
	catch (e) { throw new DOMException('bad URL: ' + url, 'SyntaxError'); }
	hidden(this, '_ls', {});
	hidden(this, '_retry', 3000);
	hidden(this, '_last', '');
	hidden(this, '_x', null);
	this.url = u;
	this.withCredentials = !!(init && init.withCredentials);
	this.readyState = 0;
	this.onopen = this.onmessage = this.onerror = null;
	esConnect(this);
}
['CONNECTING', 'OPEN', 'CLOSED'].forEach(function (k, i) {
	D(ES, k, { value: i }); D(ES.prototype, k, { value: i });
});
ES.prototype.addEventListener = function (t, f) { (this._ls[t] = this._ls[t] || []).push(f); };
ES.prototype.removeEventListener = function (t, f) {
	var a = this._ls[t], i; if (a && (i = a.indexOf(f)) >= 0) a.splice(i, 1);
};
ES.prototype.dispatchEvent = function (ev) {
	var h = this['on' + ev.type], a = (this._ls[ev.type] || []).slice(), i;
	if (typeof h === 'function') a.unshift(h);
	for (i = 0; i < a.length; i++) {
		try { if (typeof a[i] === 'function') a[i].call(this, ev); else a[i].handleEvent(ev); }
		catch (e) { if (typeof console !== 'undefined') console.error(e); }
	}
	return true;
};
ES.prototype.close = function () {
	this.readyState = 2;
	if (this._x) { try { this._x.abort(); } catch (e) {} this._x = null; }
};
function esFail(es, again) {
	if (es.readyState === 2) return;
	es.readyState = again ? 0 : 2;
	es.dispatchEvent(new Event('error'));
	if (again) setTimeout(function () { if (es.readyState === 0) esConnect(es); }, es._retry);
}
function esConnect(es) {
	var x = new (g.__nsRawXHR || XMLHttpRequest)(), pos = 0, buf = '', opened = false,
		data = '', type = '', id = null, origin = '';
	try { origin = new URL(es.url).origin; } catch (e) {}
	es._x = x;
	function line(l) {
		var c = l.indexOf(':'), f, v;
		if (l === '') {
			if (id !== null) { es._last = id; id = null; }
			if (data !== '') {
				es.dispatchEvent(new MessageEvent(type || 'message', {
					data: data.slice(0, -1), origin: origin, lastEventId: es._last }));
			}
			data = ''; type = '';
			return;
		}
		if (c === 0) return;
		f = c < 0 ? l : l.slice(0, c);
		v = c < 0 ? '' : l.slice(c + 1);
		if (v.charAt(0) === ' ') v = v.slice(1);
		if (f === 'data') data += v + '\n';
		else if (f === 'event') type = v;
		else if (f === 'id') { if (v.indexOf('\0') < 0) id = v; }
		else if (f === 'retry') { if (/^\d+$/.test(v)) es._retry = +v; }
	}
	function feed() {
		var t = x.responseText || '', m, re = /\r\n|\r|\n/g, start = 0;
		buf += t.slice(pos);
		pos = t.length;
		while ((m = re.exec(buf)) !== null) {
			/* a lone \r at the end may be half of \r\n */
			if (m[0] === '\r' && m.index === buf.length - 1) break;
			line(buf.slice(start, m.index));
			start = m.index + m[0].length;
		}
		buf = buf.slice(start);
	}
	function check() {
		var ct;
		if (opened || x.readyState < 2 || es.readyState === 2) return opened;
		ct = (x.getResponseHeader && x.getResponseHeader('content-type')) || '';
		if (x.status !== 200 || !/^text\/event-stream/i.test(ct)) {
			es._x = null;
			try { x.abort(); } catch (e) {}
			esFail(es, false);
			return false;
		}
		opened = true;
		es.readyState = 1;
		es.dispatchEvent(new Event('open'));
		return true;
	}
	x.onreadystatechange = function () {
		if (es._x !== x) return;
		if (x.readyState >= 3 && check()) feed();
		if (x.readyState === 4 && es._x === x) {
			es._x = null;
			if (opened) esFail(es, true);
			else if (x.status === 0) esFail(es, true);
		}
	};
	x.open('GET', es.url, true);
	try {
		x.setRequestHeader('Accept', 'text/event-stream');
		x.setRequestHeader('Cache-Control', 'no-cache');
		if (es._last) x.setRequestHeader('Last-Event-ID', es._last);
	} catch (e) {}
	x.send();
}
if (!g.EventSource) D(g, 'EventSource', { value: ES, writable: true, configurable: true });

/* ---- WebSocket over content/fetchers/wsock.c (longboard_js_fetch.c's
 * __wsOpen/__wsSend/__wsClose/__wsBuffered; events come to __onWs) ---- */
if (typeof g.CloseEvent !== 'function') {
	var CE = function CloseEvent(type, init) {
		if (!(this instanceof CE)) throw new TypeError("Constructor CloseEvent requires 'new'");
		var e = new Event(String(type), init);
		init = init || {};
		e.code = init.code | 0;
		e.reason = init.reason === undefined ? '' : String(init.reason);
		e.wasClean = !!init.wasClean;
		return e;
	};
	CE.prototype = Event.prototype;
	D(g, 'CloseEvent', { value: CE, writable: true, configurable: true });
}
function utf8len(s) {
	var n = 0, i, c;
	for (i = 0; i < s.length; i++) {
		c = s.charCodeAt(i);
		if (c < 0x80) n += 1;
		else if (c < 0x800) n += 2;
		else if (c >= 0xd800 && c < 0xdc00 && i + 1 < s.length) { n += 4; i++; }
		else n += 3;
	}
	return n;
}
function WS(url, protocols) {
	if (!(this instanceof WS)) throw new TypeError("Constructor WebSocket requires 'new'");
	if (arguments.length < 1) throw new TypeError('WebSocket: a URL is required');
	var u, m, list = [], i, p, origin = 'null';
	try { u = new URL(String(url), document.baseURI || location.href); }
	catch (e) { throw new DOMException("Failed to construct 'WebSocket': The URL '" + url + "' is invalid.", 'SyntaxError'); }
	m = String(u.href).match(/^([a-zA-Z][a-zA-Z0-9+.\-]*):(.*)$/);
	if (!m) throw new DOMException('bad URL: ' + url, 'SyntaxError');
	p = m[1].toLowerCase();
	if (p === 'http') p = 'ws'; else if (p === 'https') p = 'wss';
	if (p !== 'ws' && p !== 'wss')
		throw new DOMException("Failed to construct 'WebSocket': The URL's scheme must be either 'http', 'https', 'ws', or 'wss'. '" + m[1] + "' is not allowed.", 'SyntaxError');
	if (u.hash) throw new DOMException("Failed to construct 'WebSocket': The URL contains a fragment identifier ('" + u.hash + "').", 'SyntaxError');
	if (!/^\/\/[^\/?#]/.test(m[2])) throw new DOMException('bad URL: ' + url, 'SyntaxError');
	if (protocols !== undefined) list = (typeof protocols === 'string' || !protocols || typeof protocols.length !== 'number') ? [String(protocols)] : Array.prototype.map.call(protocols, String);
	for (i = 0; i < list.length; i++) {
		if (!/^[!#$%&'*+\-.0-9A-Z^_`a-z|~]+$/.test(list[i]) || list.indexOf(list[i]) !== i)
			throw new DOMException("Failed to construct 'WebSocket': The subprotocol '" + list[i] + "' is invalid.", 'SyntaxError');
	}
	hidden(this, '_ls', {});
	hidden(this, '_id', -1);
	hidden(this, '_rs', 0);
	hidden(this, '_bt', 'blob');
	hidden(this, '_late', 0);
	hidden(this, '_q', null);
	hidden(this, '_proto', '');
	hidden(this, '_url', p + ':' + m[2]);
	hidden(this, '_origin', p + '://' + u.host);
	this.onopen = this.onmessage = this.onerror = this.onclose = null;
	try { if (location.origin && location.origin !== 'null') origin = location.origin; } catch (e) {}
	var id = typeof g.__wsOpen === 'function' ? g.__wsOpen(this, this._url, list.join(', '), origin) : -1;
	if (id < 0) {
		/* no connection could even be started: fail it a moment later */
		var self = this;
		setTimeout(function () {
			if (self._rs === 3) return;
			self.__onWs('error', '', 0, false);
			self.__onWs('close', '', 1006, false);
		}, 0);
	}
	this._id = id;
}
if (g.EventTarget && g.EventTarget.prototype) WS.prototype = Object.create(g.EventTarget.prototype);
D(WS.prototype, 'constructor', { value: WS, writable: true, configurable: true });
['CONNECTING', 'OPEN', 'CLOSING', 'CLOSED'].forEach(function (k, i) {
	D(WS, k, { value: i, enumerable: true }); D(WS.prototype, k, { value: i, enumerable: true });
});
var WP = WS.prototype;
acc(WP, 'url', function () { return this._url; });
acc(WP, 'readyState', function () { return this._rs; });
acc(WP, 'protocol', function () { return this._proto; });
acc(WP, 'extensions', function () { return ''; });
acc(WP, 'bufferedAmount', function () {
	var n = this._late;
	if (this._id >= 0 && typeof g.__wsBuffered === 'function') n += g.__wsBuffered(this._id);
	return n;
});
acc(WP, 'binaryType', function () { return this._bt; }, function (v) {
	v = String(v);
	if (v === 'blob' || v === 'arraybuffer') this._bt = v;
});
hidden(WP, 'addEventListener', function (t, f) {
	if (!f) return;
	var a = (this._ls[t] = this._ls[t] || []);
	if (a.indexOf(f) < 0) a.push(f);
});
hidden(WP, 'removeEventListener', function (t, f) {
	var a = this._ls[t], i; if (a && (i = a.indexOf(f)) >= 0) a.splice(i, 1);
});
hidden(WP, 'dispatchEvent', function (ev) {
	var h = this['on' + ev.type], a = (this._ls[ev.type] || []).slice(), i;
	try { D(ev, 'target', { value: this, configurable: true }); D(ev, 'currentTarget', { value: this, configurable: true }); } catch (e) {}
	if (typeof h === 'function') a.unshift(h);
	for (i = 0; i < a.length; i++) {
		try { if (typeof a[i] === 'function') a[i].call(this, ev); else if (a[i] && a[i].handleEvent) a[i].handleEvent(ev); }
		catch (e) { if (typeof g.reportError === 'function') g.reportError(e); else if (typeof console !== 'undefined') console.error(e); }
	}
	return !ev.defaultPrevented;
});
function wsBytes(d) {
	if (d instanceof ArrayBuffer) return d;
	if (ArrayBuffer.isView(d)) return d.buffer.slice(d.byteOffset, d.byteOffset + d.byteLength);
	return null;
}
function wsPush(ws, data, bin) {
	if (ws._rs !== 1 || !g.__wsSend(ws._id, data, bin))
		ws._late += bin ? data.byteLength : utf8len(data);
}
hidden(WP, 'send', function (data) {
	var ws = this, b;
	if (arguments.length < 1) throw new TypeError("Failed to execute 'send' on 'WebSocket': 1 argument required, but only 0 present.");
	if (this._rs === 0) throw new DOMException("Failed to execute 'send' on 'WebSocket': Still in CONNECTING state.", 'InvalidStateError');
	if (g.Blob && data instanceof g.Blob) {
		/* blobs read asynchronously: later sends wait their turn */
		var prev = this._q || Promise.resolve();
		this._late += data.size;
		this._q = prev.then(function () { return data.arrayBuffer(); }).then(function (ab) {
			ws._late -= data.size;
			wsPush(ws, ab, true);
		}, function () { ws._late -= data.size; });
		return;
	}
	b = wsBytes(data);
	if (this._q) {
		var item = b !== null ? b : String(data);
		this._q = this._q.then(function () { wsPush(ws, item, b !== null); });
		return;
	}
	if (b !== null) wsPush(this, b, true);
	else wsPush(this, String(data), false);
});
hidden(WP, 'close', function (code, reason) {
	if (code !== undefined) {
		code = Number(code);
		if (code !== 1000 && !(code >= 3000 && code <= 4999))
			throw new DOMException("Failed to execute 'close' on 'WebSocket': The code must be either 1000, or between 3000 and 4999. " + code + ' is neither.', 'InvalidAccessError');
	}
	reason = reason === undefined ? '' : String(reason);
	if (utf8len(reason) > 123) throw new DOMException("Failed to execute 'close' on 'WebSocket': The message must not be greater than 123 bytes.", 'SyntaxError');
	if (this._rs >= 2) return;
	this._rs = 2;
	if (this._id >= 0) g.__wsClose(this._id, code === undefined ? (reason ? 1000 : 0) : code, reason);
});
hidden(WP, '__onWs', function (type, data, code, clean) {
	var ev;
	if (this._rs === 3) return;
	if (type === 'open') {
		if (this._rs !== 0) return;
		this._rs = 1;
		this._proto = data || '';
		this.dispatchEvent(new Event('open'));
	} else if (type === 'text' || type === 'binary') {
		if (this._rs !== 1) return;
		if (type === 'binary' && this._bt === 'blob' && g.Blob) data = new g.Blob([data]);
		this.dispatchEvent(new MessageEvent('message', { data: data, origin: this._origin }));
	} else if (type === 'error') {
		this.dispatchEvent(new Event('error'));
	} else if (type === 'close') {
		this._rs = 3;
		this._id = -1;
		ev = new g.CloseEvent('close', { code: code, reason: data, wasClean: !!clean });
		this.dispatchEvent(ev);
	}
});
D(g, 'WebSocket', { value: WS, writable: true, configurable: true });

/* ---- Fullscreen API (the front end shows only the page: __nsFullscreen;
 * Esc/F11 come back through __nsFsExit). The element is made to
 * fill the viewport with the spec's UA style for :fullscreen, written as
 * inline !important style and put back afterwards. Esc/F11 reach the
 * page as __nsFsExit() from the script pump. ---- */
(function () {
var EP = g.Element && g.Element.prototype, doc = g.document, fsEl = null, saved = null;
if (!EP || !doc) return;
var FS_STYLE = ';position:fixed !important;left:0 !important;top:0 !important;' +
	'right:0 !important;bottom:0 !important;margin:0 !important;' +
	'box-sizing:border-box !important;min-width:0 !important;max-width:none !important;' +
	'min-height:0 !important;max-height:none !important;width:100% !important;' +
	'height:100% !important;object-fit:contain;transform:none !important;' +
	'z-index:2147483647 !important;';
function fsOn(el) {
	if (el === doc.documentElement) { saved = null; return; }
	saved = { el: el, style: el.getAttribute('style') };
	el.setAttribute('style', (saved.style || '') + FS_STYLE);
}
function fsOff() {
	if (!saved) return;
	if (saved.style === null) saved.el.removeAttribute('style');
	else saved.el.setAttribute('style', saved.style);
	saved = null;
}
function fsFire(el, type) {
	var t = el && el.isConnected ? el : doc, ev;
	ev = new Event(type, { bubbles: true });
	try { t.dispatchEvent(ev); } catch (e) {}
	/* the DOM here runs on<type> properties only for the event types it
	 * knows, so the element's and the document's handlers are called here */
	[t, doc].forEach(function (o, i) {
		if ((i === 0 || o !== t) && typeof o['on' + type] === 'function') {
			try { o['on' + type].call(o, ev); } catch (e2) { if (g.reportError) g.reportError(e2); }
		}
	});
	try { t.dispatchEvent(new Event('webkit' + type, { bubbles: true })); } catch (e3) {}
}
function req() {
	var el = this;
	/* only while a user's click or key is handled (transient activation),
	 * so a page can't take the screen unasked */
	var active = typeof g.__nsUserActive !== 'function' || g.__nsUserActive();
	return new Promise(function (resolve, reject) {
		setTimeout(function () {
			var ok = el && el.nodeType === 1 && el.isConnected && (active || fsEl !== null);
			if (ok && fsEl !== el) {
				if (fsEl === null) ok = typeof g.__nsFullscreen === 'function' && g.__nsFullscreen(true, el);
				if (ok) {
					fsOff(); fsEl = el;
					if (g.__nsFullscreenElement) g.__nsFullscreenElement(el);
					fsOn(el);
				}
			}
			if (!ok) {
				fsFire(el, 'fullscreenerror');
				reject(new TypeError('Fullscreen request denied'));
				return;
			}
			fsFire(el, 'fullscreenchange');
			resolve();
		}, 0);
	});
}
function exit() {
	return new Promise(function (resolve, reject) {
		setTimeout(function () {
			var el = fsEl;
			if (!el) { reject(new TypeError('Not in fullscreen')); return; }
			fsEl = null;
			if (typeof g.__nsFullscreen === 'function') g.__nsFullscreen(false);
			fsOff();
			fsFire(el, 'fullscreenchange');
			resolve();
		}, 0);
	});
}
/* the user left (Esc, F11): the front end has already put the window back
 * (called by the script pump, qjs_notify_impl.h) */
hidden(g, '__nsFsExit', function () {
	var el = fsEl;
	if (!el) return;
	fsEl = null;
	if (g.__nsFullscreenElement) g.__nsFullscreenElement(null);
	fsOff();
	fsFire(el, 'fullscreenchange');
});
['requestFullscreen', 'webkitRequestFullscreen', 'webkitRequestFullScreen', 'mozRequestFullScreen'].forEach(function (k) {
	if (!(k in EP)) hidden(EP, k, req);
});
['exitFullscreen', 'webkitExitFullscreen', 'webkitCancelFullScreen', 'mozCancelFullScreen'].forEach(function (k) {
	if (!(k in doc)) hidden(doc, k, exit);
});
var cur = function () { return fsEl; };
['fullscreenElement', 'webkitFullscreenElement', 'webkitCurrentFullScreenElement', 'mozFullScreenElement'].forEach(function (k) {
	acc(doc, k, cur);
});
['fullscreenEnabled', 'webkitFullscreenEnabled', 'mozFullScreenEnabled'].forEach(function (k) {
	acc(doc, k, function () { return typeof g.__nsFullscreen === 'function'; });
});
['fullscreen', 'webkitIsFullScreen', 'mozFullScreen'].forEach(function (k) {
	acc(doc, k, function () { return fsEl !== null; });
});
if (!('onfullscreenchange' in doc)) doc.onfullscreenchange = null;
if (!('onfullscreenerror' in doc)) doc.onfullscreenerror = null;
})();

/* ---- Content Security Policy, the script side (html/csp.c decides;
 * qjs_notify_impl.h has the natives). Violations arrive from the script
 * pump as securitypolicyviolation events at the document. __nsCspLock is
 * run once a policy without 'unsafe-eval' is in force: eval, Function (and
 * the async/generator kinds), string timers and WebAssembly compiling then
 * ask __nsCspEval each time and throw if refused. ---- */
(function () {
var doc = g.document;
var SPVE_FIELDS = ['documentURI', 'referrer', 'blockedURI', 'violatedDirective',
	'effectiveDirective', 'originalPolicy', 'sourceFile', 'sample', 'disposition'];
function SPVE(type, init) {
	if (!(this instanceof SPVE)) throw new TypeError("Constructor SecurityPolicyViolationEvent requires 'new'");
	if (arguments.length < 1) throw new TypeError('SecurityPolicyViolationEvent needs a type');
	var e = new Event(String(type), init), i;
	init = init || {};
	for (i = 0; i < SPVE_FIELDS.length; i++)
		e[SPVE_FIELDS[i]] = init[SPVE_FIELDS[i]] === undefined ? '' : String(init[SPVE_FIELDS[i]]);
	e.statusCode = init.statusCode | 0;
	e.lineNumber = init.lineNumber | 0;
	e.columnNumber = init.columnNumber | 0;
	if (!init.disposition) e.disposition = 'enforce';
	try { Object.setPrototypeOf(e, SPVE.prototype); } catch (x) {}
	return e;
}
SPVE.prototype = Object.create(Event.prototype);
D(SPVE.prototype, 'constructor', { value: SPVE, writable: true, configurable: true });
D(g, 'SecurityPolicyViolationEvent', { value: SPVE, writable: true, configurable: true });

/* document.styleSheets was missing (each <style>/<link>'s .sheet works):
 * the sheets of the document's style and stylesheet link elements, in
 * document order */
if (doc && !('styleSheets' in doc)) {
	acc(doc, 'styleSheets', function () {
		var out = [], els = doc.querySelectorAll('style, link'), i, el, sh;
		for (i = 0; i < els.length; i++) {
			el = els[i];
			if (el.nodeName === 'LINK' && !/(^|\s)stylesheet(\s|$)/i.test(el.getAttribute('rel') || ''))
				continue;
			sh = el.sheet;
			if (sh) out.push(sh);
		}
		out.item = function (n) { return out[n] || null; };
		return out;
	});
}

hidden(g, '__nsCspViolation', function (v) {
	var e, loc = '';
	try { loc = location.href; } catch (x) {}
	v.documentURI = loc;
	v.sourceFile = loc;
	v.referrer = (doc && doc.referrer) || '';
	v.violatedDirective = v.effectiveDirective;
	v.bubbles = true;
	v.composed = true;
	if (typeof console !== 'undefined')
		console.error((v.disposition === 'report' ? '[Report Only] ' : '') +
			"Refused to load '" + v.blockedURI + "' because it violates the Content Security Policy directive '" +
			v.effectiveDirective + "'");
	e = new SPVE('securitypolicyviolation', v);
	try { doc.dispatchEvent(e); } catch (x) {}
	/* handler properties: the DOM runs them only for types it knows */
	if (typeof doc.onsecuritypolicyviolation === 'function') {
		try { doc.onsecuritypolicyviolation.call(doc, e); } catch (x2) {}
	}
	if (typeof g.onsecuritypolicyviolation === 'function') {
		try { g.onsecuritypolicyviolation.call(g, e); } catch (x3) {}
	}
});
if (doc && !('onsecuritypolicyviolation' in doc)) doc.onsecuritypolicyviolation = null;

hidden(g, '__nsCspLock', function () {
	var E = g.__nsCspEval;
	if (g.__nsCspLocked || typeof E !== 'function') return;
	hidden(g, '__nsCspLocked', true);
	function refuse() {
		return new EvalError("Refused to evaluate a string as JavaScript because 'unsafe-eval' is not an allowed source of script in the following Content Security Policy directive: \"script-src\".");
	}
	var oeval = g.eval;
	hidden(g, 'eval', function eval(s) {
		if (typeof s !== 'string') return s;
		if (!E(false)) throw refuse();
		return oeval(s);
	});
	function guard(Orig) {
		var f = function () {
			if (!E(false)) throw refuse();
			return Orig.apply(this, arguments);
		};
		f.prototype = Orig.prototype;
		try { D(Orig.prototype, 'constructor', { value: f, writable: true, configurable: true }); } catch (x) {}
		return f;
	}
	hidden(g, 'Function', guard(g.Function));
	[Object.getPrototypeOf(async function () {}), Object.getPrototypeOf(function* () {}),
	 Object.getPrototypeOf(async function* () {})].forEach(function (P) {
		try { guard(P.constructor); } catch (x) {}
	});
	['setTimeout', 'setInterval'].forEach(function (k) {
		var o = g[k];
		if (typeof o !== 'function') return;
		hidden(g, k, function (f) {
			if (typeof f !== 'function' && !E(false)) return 0;
			return o.apply(this, arguments);
		});
	});
	var W = g.WebAssembly;
	if (W) {
		var werr = function () {
			return new (W.CompileError || Error)("WebAssembly compilation is refused by the Content Security Policy ('wasm-unsafe-eval' is not allowed)");
		};
		['compile', 'compileStreaming'].forEach(function (k) {
			var o = W[k];
			if (typeof o === 'function') W[k] = function () {
				if (!E(true)) return Promise.reject(werr());
				return o.apply(this, arguments);
			};
		});
		var oi = W.instantiate;
		if (typeof oi === 'function') W.instantiate = function (src) {
			if (!(W.Module && src instanceof W.Module) && !E(true)) return Promise.reject(werr());
			return oi.apply(this, arguments);
		};
		var OM = W.Module;
		if (typeof OM === 'function') {
			var M = function Module(b) {
				if (!E(true)) throw werr();
				return new OM(b, arguments[1]);
			};
			M.prototype = OM.prototype;
			['exports', 'imports', 'customSections'].forEach(function (k) { if (OM[k]) M[k] = OM[k]; });
			W.Module = M;
		}
	}
});
})();

/* ---- custom elements: customElements (v1) and registerElement (v0) ----
 * Elements are upgraded when defined, made with createElement, or put in
 * the document (found by a MutationObserver, so connected, disconnected
 * and attributeChanged callbacks come a moment after the change rather
 * than synchronously). No customized built-ins beyond is=, no shadow DOM. */
if (typeof document !== 'undefined' && g.HTMLElement && !g.customElements) (function () {
	var reg = {}, waiting = {}, stack = [], OldHE = g.HTMLElement, rawCreate = document.createElement;
	var RESERVED = ['annotation-xml', 'color-profile', 'font-face', 'font-face-src',
		'font-face-uri', 'font-face-format', 'font-face-name', 'missing-glyph'];
	function valid(n) {
		return /^[a-z][a-z0-9._\-]*-[a-z0-9._\-]*$/.test(n) && RESERVED.indexOf(n) < 0;
	}
	/* HTMLElement as a constructor for subclasses: the element being upgraded,
	 * or a new one for new X() */
	function HTMLElement() {
		var nt = new.target, i, el;
		if (stack.length) return stack[stack.length - 1];
		for (i in reg) if (reg[i].ctor === nt) {
			el = rawCreate.call(document, reg[i].ext || i);
			if (reg[i].ext) el.setAttribute('is', i);
			Object.setPrototypeOf(el, nt.prototype);
			hidden(el, '__ce', 1);
			return el;
		}
		throw new TypeError('Illegal constructor');
	}
	/* the prototype every HTML element shares, under the tag ones, where
	 * the native methods are inherited from: subclasses get them all */
	var NP = g.HTMLDivElement ? Object.getPrototypeOf(g.HTMLDivElement.prototype) : OldHE.prototype;
	HTMLElement.prototype = NP;
	D(HTMLElement.prototype, 'constructor', { value: HTMLElement, writable: true, configurable: true });
	D(g, 'HTMLElement', { value: HTMLElement, writable: true, configurable: true });

	/* No shadow DOM: attachShadow gives a fragment that is never drawn,
	 * and attachInternals a do-nothing ElementInternals. Components that
	 * call them in their constructors (all of GitHub's) failed outright,
	 * and so did the light DOM work after the call. */
	if (!NP.attachShadow) hidden(NP, 'attachShadow', function (init) {
		var f;
		if (this.__sr) throw new DOMException('Shadow root cannot be created on a host which already hosts a shadow tree.', 'NotSupportedError');
		f = document.createDocumentFragment();
		hidden(f, 'host', this);
		hidden(f, 'mode', init && init.mode === 'closed' ? 'closed' : 'open');
		hidden(this, '__sr', f);
		return f;
	});
	if (!('shadowRoot' in NP)) D(NP, 'shadowRoot', { configurable: true,
		get: function () {
			var f = this.__sr;
			return f && f.mode === 'open' ? f : null;
		} });
	/* element.scrollTo/scroll/scrollBy: only the window scrolls here, so
	 * on the root or body they move it and elsewhere they do nothing
	 * (GitHub's carousel called scrollTo in a layout effect, and the
	 * missing method threw on every commit) */
	(function () {
		var EP = g.Element && g.Element.prototype;
		function args(a) {
			var o = a[0];
			if (o !== null && typeof o === 'object')
				return [o.left, o.top];
			return [a[0], a[1]];
		}
		function isRoot(e) {
			return e === document.documentElement || e === document.body;
		}
		if (!EP) return;
		if (!EP.scrollTo) hidden(EP, 'scrollTo', function () {
			var p = args(arguments);
			if (!isRoot(this) || !g.scrollTo) return;
			g.scrollTo(p[0] === undefined ? g.scrollX || 0 : +p[0] || 0,
				p[1] === undefined ? g.scrollY || 0 : +p[1] || 0);
		});
		if (!EP.scroll) hidden(EP, 'scroll', function () {
			return this.scrollTo.apply(this, arguments);
		});
		if (!EP.scrollBy) hidden(EP, 'scrollBy', function () {
			var p = args(arguments);
			if (!isRoot(this) || !g.scrollTo) return;
			g.scrollTo((g.scrollX || 0) + (+p[0] || 0),
				(g.scrollY || 0) + (+p[1] || 0));
		});
	})();
	/* querySelector(All) on fragments, through the child elements' own
	 * (GitHub's selector check failed on createDocumentFragment()) */
	(function () {
		var fr = document.createDocumentFragment && document.createDocumentFragment(),
			FP = fr && Object.getPrototypeOf(fr);
		function all(root, sel, one) {
			var out = [], n, i, l;
			for (n = root.firstChild; n; n = n.nextSibling) {
				if (n.nodeType !== 1) continue;
				if (n.matches(sel)) {
					out.push(n);
					if (one) return out;
				}
				l = n.querySelectorAll(sel);
				for (i = 0; i < l.length; i++) {
					out.push(l[i]);
					if (one) return out;
				}
			}
			return out;
		}
		if (!FP || FP === Object.prototype) return;
		if (typeof g.__nsParentNode === 'function') g.__nsParentNode(FP);
		if (!('adoptedStyleSheets' in fr)) D(FP, 'adoptedStyleSheets', {
			configurable: true,
			get: function () { return this.__as || []; },
			set: function (v) {
				hidden(this, '__as', Array.prototype.slice.call(v));
			} });
		if ('querySelector' in fr) return;
		hidden(FP, 'querySelector', function (s) {
			s = String(s);
			document.createElement('div').querySelector(s);	/* throws on bad syntax */
			return all(this, s, true)[0] || null;
		});
		hidden(FP, 'querySelectorAll', function (s) {
			s = String(s);
			document.createElement('div').querySelector(s);
			return all(this, s, false);
		});
		if (!('getElementById' in fr)) hidden(FP, 'getElementById', function (id) {
			return all(this, '[id="' + String(id).replace(/["\\]/g, '\\$&') + '"]', true)[0] || null;
		});
	})();
	if (!NP.attachInternals) hidden(NP, 'attachInternals', function () {
		var self = this, states = typeof Set === 'function' ? new Set() : [];
		if (this.__ei) throw new DOMException('ElementInternals already attached', 'NotSupportedError');
		hidden(this, '__ei', 1);
		return { form: null, labels: [], states: states, willValidate: false,
			validity: { valid: true }, validationMessage: '',
			get shadowRoot() { return self.__sr || null; },
			setFormValue: function () {}, setValidity: function () {},
			checkValidity: function () { return true; },
			reportValidity: function () { return true; } };
	});

	function nameOf(el) {
		var is = el.getAttribute && el.getAttribute('is');
		return is ? is : String(el.localName || el.tagName || '').toLowerCase();
	}
	function call(el, def, cb, args) {
		var f = def.cb[cb];
		if (typeof f === 'function') {
			try { f.apply(el, args || []); }
			catch (e) { if (typeof console !== 'undefined') console.error(e); }
		}
	}
	/* shadow-including: a shadow root leads on to its host */
	function connected(el) {
		var n = el, k = 0;
		while (k++ < 64) {
			while (n && n.parentNode) n = n.parentNode;
			if (n && n.nodeType === 11 && n.host) n = n.host;
			else break;
		}
		return n === document;
	}
	function upgrade(el) {
		var def, i, a;
		if (!el || el.nodeType !== 1 || el.__ce) return;
		def = reg[nameOf(el)];
		if (!def) return;
		hidden(el, '__ce', 1);
		Object.setPrototypeOf(el, def.proto);
		if (def.v1) {
			stack.push(el);
			try { Reflect.construct(def.ctor, [], def.ctor); }
			catch (e) { if (typeof console !== 'undefined') console.error(e); }
			stack.pop();
			for (i = 0; i < def.observed.length; i++)
				if ((a = el.getAttribute(def.observed[i])) !== null)
					call(el, def, 'attributeChangedCallback', [def.observed[i], null, a, null]);
		} else {
			call(el, def, 'createdCallback');
		}
		if (connected(el)) { hidden(el, '__ceIn', 1); call(el, def, def.v1 ? 'connectedCallback' : 'attachedCallback'); }
	}
	/* root and its element descendants in tree order, shadow trees
	 * included (a shadow root made by f is walked too) */
	function walk(root, f) {
		var list, i, all, c;
		if (root.nodeType === 11) {
			for (c = root.firstChild; c; c = c.nextSibling) walk(c, f);
			return;
		}
		if (root.nodeType !== 1) return;
		all = [root];
		list = root.getElementsByTagName ? root.getElementsByTagName('*') : [];
		for (i = 0; i < list.length; i++) all.push(list[i]);
		for (i = 0; i < all.length; i++) {
			f(all[i]);
			if (all[i].__sr) walk(all[i].__sr, f);
		}
	}
	function defineCommon(name, def) {
		reg[name] = def;
		if (document.documentElement) walk(document.documentElement, upgrade);
		if (waiting[name]) { waiting[name][1](def.ctor); delete waiting[name]; }
	}
	var CE = {
		define: function (name, ctor, opts) {
			name = String(name);
			if (typeof ctor !== 'function') throw new TypeError('define needs a constructor');
			if (!valid(name)) throw new DOMException('not a valid custom element name: ' + name, 'SyntaxError');
			if (reg[name]) throw new DOMException(name + ' is already defined', 'NotSupportedError');
			for (var k in reg) if (reg[k].ctor === ctor) throw new DOMException('constructor already used', 'NotSupportedError');
			var p = ctor.prototype, cb = {};
			['connectedCallback', 'disconnectedCallback', 'adoptedCallback', 'attributeChangedCallback'].forEach(function (c) { cb[c] = p[c]; });
			defineCommon(name, { v1: true, ctor: ctor, proto: p, cb: cb,
				ext: opts && opts.extends ? String(opts.extends) : null,
				observed: Array.prototype.slice.call(ctor.observedAttributes || []).map(String) });
		},
		get: function (name) { var d = reg[String(name)]; return d && d.v1 ? d.ctor : undefined; },
		whenDefined: function (name) {
			name = String(name);
			if (!valid(name)) return Promise.reject(new DOMException('not a valid name', 'SyntaxError'));
			if (reg[name]) return Promise.resolve(reg[name].ctor);
			if (!waiting[name]) {
				var w = [];
				w[0] = new Promise(function (r) { w[1] = r; });
				waiting[name] = w;
			}
			return waiting[name][0];
		},
		upgrade: function (root) { walk(root, upgrade); }
	};
	function CustomElementRegistry() { throw new TypeError('Illegal constructor'); }
	Object.setPrototypeOf(CE, CustomElementRegistry.prototype);
	D(g, 'CustomElementRegistry', { value: CustomElementRegistry, writable: true, configurable: true });
	D(g, 'customElements', { value: CE, writable: true, configurable: true });
	hidden(document, 'registerElement', function (name, opts) {
		name = String(name).toLowerCase();
		if (!valid(name)) throw new DOMException('not a valid custom element name: ' + name, 'SyntaxError');
		if (reg[name]) throw new DOMException(name + ' is already registered', 'NotSupportedError');
		var proto = (opts && opts.prototype) || Object.create(NP), ext = opts && opts.extends;
		var ctor = function () {
			var el = rawCreate.call(document, ext || name);
			if (ext) el.setAttribute('is', name);
			upgrade(el);
			return el;
		};
		ctor.prototype = proto;
		var cb = {};
		['createdCallback', 'attachedCallback', 'detachedCallback', 'attributeChangedCallback'].forEach(function (c) { cb[c] = proto[c]; });
		defineCommon(name, { v1: false, ctor: ctor, proto: proto, cb: cb, ext: ext || null, observed: null });
		return ctor;
	});
	/* on the document as it is finally wired (__nsH5Doc, as editing does) */
	function ceDoc(d) {
		var inner = d.createElement, wrap;
		if (d.__ceDoc || typeof inner !== 'function') return;
		hidden(d, '__ceDoc', 1);
		rawCreate = function () { return inner.apply(d, arguments); };
		wrap = function (n, o) {
			var el = inner.apply(d, arguments), is = o && (typeof o === 'string' ? o : o.is);
			if (is) el.setAttribute('is', String(is));
			upgrade(el);
			return el;
		};
		/* later wiring that sets createElement replaces what is wrapped */
		D(d, 'createElement', { configurable: true, enumerable: false,
			get: function () { return wrap; },
			set: function (f) { if (typeof f === 'function' && f !== wrap) inner = f; } });
	}
	var prevDoc = g.__nsH5Doc;
	g.__nsH5Doc = function () {
		if (typeof prevDoc === 'function') prevDoc();
		ceDoc(document);
	};
	ceDoc(document);
	function inserted(n) {
		walk(n, function (el) {
			var def;
			if (!el.__ce) upgrade(el);
			else if (!el.__ceIn && connected(el) && (def = reg[nameOf(el)])) {
				hidden(el, '__ceIn', 1);
				call(el, def, def.v1 ? 'connectedCallback' : 'attachedCallback');
			}
		});
	}
	function removed(n) {
		walk(n, function (el) {
			var def;
			if (el.__ceIn && !connected(el) && (def = reg[nameOf(el)])) {
				hidden(el, '__ceIn', 0);
				call(el, def, def.v1 ? 'disconnectedCallback' : 'detachedCallback');
			}
		});
	}
	/* for the shadow DOM layer: the observer below sees the document only,
	 * so insertions into and removals from shadow trees are reported */
	hidden(g, '__nsCEIns', inserted);
	hidden(g, '__nsCERem', removed);
	hidden(g, '__nsCEAttr', function (el, name, old) {
		var def = el.__ce && reg[nameOf(el)];
		if (!def || (def.v1 && def.observed.indexOf(name) < 0)) return;
		call(el, def, 'attributeChangedCallback', [name, old, el.getAttribute(name), null]);
	});
	if (typeof MutationObserver === 'function') {
		new MutationObserver(function (records) {
			records.forEach(function (r) {
				var i, def;
				if (r.type === 'childList') {
					for (i = 0; i < r.addedNodes.length; i++) inserted(r.addedNodes[i]);
					for (i = 0; i < r.removedNodes.length; i++) removed(r.removedNodes[i]);
				} else if (r.type === 'attributes' && r.target.__ce && (def = reg[nameOf(r.target)])) {
					if (def.v1 && def.observed.indexOf(r.attributeName) < 0) return;
					call(r.target, def, 'attributeChangedCallback', [r.attributeName,
						r.oldValue, r.target.getAttribute(r.attributeName), null]);
				}
			});
		}).observe(document, { childList: true, subtree: true, attributes: true, attributeOldValue: true });
	}
})();

/* Web Animations: html5_anim.js, loaded on first use (see lazyAt) */
})();

/* Web Notifications over the front end's toast windows (qjs_notify_impl.h,
 * frontends/win32legacy/notify.c): the user is asked once per origin per
 * session; title and body are shown (no icon, image or actions). */
(function () {
var g = globalThis, D = Object.defineProperty, N = g.__nsNotify;
if (typeof N !== 'function') return;
delete g.__nsNotify;
var PERM = ['default', 'granted', 'denied'], live = {};
function origin() {
	try { return location.origin && location.origin !== 'null' ? location.origin : location.href; }
	catch (e) { return 'this page'; }
}
function Notification(title, o) {
	if (!(this instanceof Notification))
		throw new TypeError("Constructor Notification requires 'new'");
	if (arguments.length < 1) throw new TypeError('Notification needs a title');
	var self = this, id;
	o = o || {};
	this.title = String(title);
	this.body = o.body === undefined ? '' : String(o.body);
	this.tag = o.tag === undefined ? '' : String(o.tag);
	this.icon = o.icon === undefined ? '' : String(o.icon);
	this.dir = o.dir || 'auto';
	this.lang = o.lang || '';
	this.data = o.data === undefined ? null : o.data;
	this.silent = !!o.silent;
	this.requireInteraction = !!o.requireInteraction;
	this.onclick = this.onshow = this.onclose = this.onerror = null;
	D(this, '_ls', { value: {} });
	D(this, '_id', { value: 0, writable: true });
	if (this.tag) {
		for (var k in live) if (live[k].tag === this.tag) { N('close', +k); delete live[k]; }
	}
	id = N('perm', origin()) === 1 ? N('show', this.title, this.body) : 0;
	this._id = id;
	if (id) live[id] = this;
	setTimeout(function () { self.dispatchEvent(new Event(id ? 'show' : 'error')); }, 0);
}
D(Notification, 'permission', { get: function () { return PERM[N('perm', origin())] || 'default'; } });
D(Notification, 'maxActions', { value: 0 });
Notification.requestPermission = function (cb) {
	var p = PERM[N('ask', origin())] || 'denied';
	if (typeof cb === 'function') setTimeout(function () { cb(p); }, 0);
	return Promise.resolve(p);
};
var P = Notification.prototype;
P.close = function () { if (this._id) N('close', this._id); };
P.addEventListener = function (t, f) { (this._ls[t] = this._ls[t] || []).push(f); };
P.removeEventListener = function (t, f) { var a = this._ls[t], i; if (a && (i = a.indexOf(f)) >= 0) a.splice(i, 1); };
P.dispatchEvent = function (ev) {
	var h = this['on' + ev.type], a = (this._ls[ev.type] || []).slice(), i;
	if (typeof h === 'function') a.unshift(h);
	for (i = 0; i < a.length; i++) try { a[i].call(this, ev); } catch (e) { if (typeof console !== 'undefined') console.error(e); }
	return !ev.defaultPrevented;
};
D(g, '__nsNotifyEvent', { configurable: true, writable: true, value: function (id, clicked) {
	var n = live[id];
	if (!n) return;
	if (clicked) n.dispatchEvent(new Event('click', { cancelable: true }));
	else { delete live[id]; n._id = 0; n.dispatchEvent(new Event('close')); }
} });
D(g, 'Notification', { value: Notification, writable: true, configurable: true });
})();

/* Web Workers: Worker and SharedWorker over qjs_worker_impl.h (each worker
 * its own context, run on the timer pump; see html5_worker.js), and blob:
 * URLs (URL.createObjectURL) for workers and fetch.  The page fetches a
 * worker's script, and the scripts its importScripts calls name, before
 * it starts, and does the worker's fetches.  A SharedWorker is shared by
 * the documents of this page's script runtime only (one page), not across
 * windows. */
(function () {
var g = globalThis, D = Object.defineProperty;
var New = g.__nsWorkerNew, Start = g.__nsWorkerStart,
	Send = g.__nsWorkerSend, End = g.__nsWorkerEnd;
if (typeof New !== 'function') return;
['__nsWorkerNew', '__nsWorkerStart', '__nsWorkerSend', '__nsWorkerEnd'].forEach(
	function (k) { delete g[k]; });
function hidden(o, k, v) {
	D(o, k, { value: v, writable: true, configurable: true });
}
function DE(msg, name) { return new DOMException(msg, name); }

/* ---- blob: URLs ---- */
var blobs = {};
function origin() {
	try { return location.origin && location.origin !== 'null' ?
		location.origin : 'null'; } catch (e) { return 'null'; }
}
function uuid() {
	var h = '0123456789abcdef', s = '', i, r;
	for (i = 0; i < 32; i++) {
		r = (i === 12) ? 4 : (i === 16) ? (8 | (Math.random() * 4)) :
			(Math.random() * 16) | 0;
		s += h.charAt(r);
		if (i === 7 || i === 11 || i === 15 || i === 19) s += '-';
	}
	return s;
}
if (g.URL) {
	hidden(g.URL, 'createObjectURL', function (b) {
		var u;
		if (!(g.Blob && b instanceof g.Blob))
			throw new TypeError('URL.createObjectURL needs a Blob');
		u = 'blob:' + origin() + '/' + uuid();
		blobs[u] = b;
		return u;
	});
	hidden(g.URL, 'revokeObjectURL', function (u) { delete blobs[String(u)]; });
	/* <script src="blob:..."> (script.c, js_blob_bytes) */
	hidden(g, '__nsBlobGet', function (u) { return blobs[String(u)]; });
}
function blobText(b) {
	if (typeof b.text === 'function') return b.text();
	return b.arrayBuffer().then(function (a) { return new TextDecoder().decode(a); });
}
var oldFetch = g.fetch;
if (typeof oldFetch === 'function') {
	g.fetch = function (input, init) {
		var u = typeof input === 'string' ? input : input && input.url, b;
		if (u && blobs[u] !== undefined) {
			b = blobs[u];
			return Promise.resolve(new Response(b, { status: 200,
				headers: { 'Content-Type': b.type || '' } }));
		}
		if (u && /^blob:/i.test(u))
			return Promise.reject(new TypeError('Failed to fetch: ' + u));
		return oldFetch.apply(this, arguments);
	};
}

/* ---- scripts ---- */
function abs(u) { return new URL(String(u), document.baseURI || location.href).href; }
function dataText(u) {
	var m = /^data:([^,]*),(.*)$/i.exec(u), s, a, i;
	if (!m) throw new TypeError('bad data: URL');
	if (/;base64$/i.test(m[1])) {
		s = atob(decodeURIComponent(m[2]));
		a = new Uint8Array(s.length);
		for (i = 0; i < s.length; i++) a[i] = s.charCodeAt(i);
		return new TextDecoder().decode(a);
	}
	return decodeURIComponent(m[2]);
}
function getText(u) {
	if (/^data:/i.test(u)) {
		try { return Promise.resolve(dataText(u)); }
		catch (e) { return Promise.reject(e); }
	}
	if (/^blob:/i.test(u)) {
		if (blobs[u] === undefined)
			return Promise.reject(new TypeError('no such blob: ' + u));
		return blobText(blobs[u]);
	}
	return g.fetch(u).then(function (r) {
		if (!r.ok) throw new TypeError('HTTP ' + r.status + ' for ' + u);
		return r.text();
	});
}
/* the string arguments of importScripts calls, fetched now (the worker
 * can't wait for the network); one level deep */
function prefetch(src, base) {
	var re = /importScripts\s*\(([^)]*)\)/g, lit = /(['"])((?:\\.|(?!\1).)*)\1/g,
		m, n, list = [], out = {};
	while ((m = re.exec(src)) !== null) {
		while ((n = lit.exec(m[1])) !== null) {
			try {
				list.push(/^[a-z][a-z0-9+.\-]*:/i.test(n[2]) ? n[2] :
					new URL(n[2], base).href);
			} catch (e) {}
		}
	}
	return Promise.all(list.map(function (u) {
		return getText(u).then(function (t) { out[u] = t; },
			function () {});
	})).then(function () { return out; });
}
function sameOrigin(u) {
	var o = origin();
	if (/^(data|blob):/i.test(u)) return true;
	if (o === 'null') return /^file:/i.test(u);
	return new URL(u).origin === o;
}

/* ---- the event side of Worker, SharedWorker and their ports ---- */
function dispatch(ev) {
	var h = this['on' + ev.type], a = this._ls && this._ls[ev.type], list = [],
		i;
	try { D(ev, 'target', { value: this, configurable: true });
		D(ev, 'currentTarget', { value: this, configurable: true }); }
	catch (e) {}
	if (typeof h === 'function') list.push(h);
	if (a) list = list.concat(a);
	for (i = 0; i < list.length; i++) {
		try {
			if (typeof list[i] === 'function') list[i].call(this, ev);
			else list[i].handleEvent(ev);
		} catch (e) {
			if (typeof console !== 'undefined') console.error(e);
		}
	}
	return !ev.defaultPrevented;
}
function on(P) {
	P.addEventListener = function (t, fn) {
		var a;
		if (!fn) return;
		if (!this._ls) hidden(this, '_ls', {});
		a = this._ls[t] || (this._ls[t] = []);
		if (a.indexOf(fn) < 0) a.push(fn);
	};
	P.removeEventListener = function (t, fn) {
		var a = this._ls && this._ls[t], i;
		if (a && (i = a.indexOf(fn)) >= 0) a.splice(i, 1);
	};
	P.dispatchEvent = dispatch;
}
function msgEvent(d) { return new MessageEvent('message', { data: d }); }
function cloneErr(e) {
	return (e instanceof DOMException) ? e :
		DE(String(e && e.message || e), 'DataCloneError');
}
function tlist(t) { return t && !Array.isArray(t) ? t.transfer || [] : t || []; }

var byId = {};
function load(w, url, name, shared) {
	var id = New(url, !!shared);
	hidden(w, '_id', id);
	byId[id] = w;
	getText(url).then(function (src) {
		return prefetch(src, url).then(function (imp) {
			if (!byId[id]) return;
			Start(id, src, { url: url, name: name || '', shared: !!shared,
				ua: navigator.userAgent, platform: navigator.platform,
				lang: navigator.language, imports: imp });
		});
	}).catch(function (e) {
		var ev;
		if (!byId[id]) return;
		End(id);
		delete byId[id];
		ev = new Event('error');
		D(ev, 'message', { value: String(e && e.message || e) });
		w.dispatchEvent(ev);
	});
}

function Worker(url, opts) {
	if (!(this instanceof Worker))
		throw new TypeError("Constructor Worker requires 'new'");
	if (arguments.length < 1) throw new TypeError('Worker needs a URL');
	var u = abs(url);
	if (!sameOrigin(u))
		throw DE('a worker script must be same-origin: ' + u, 'SecurityError');
	if (opts && opts.type === 'module')
		throw new TypeError('module workers are not supported here');
	this.onmessage = this.onmessageerror = this.onerror = null;
	if (typeof g.__nsCspCheck === 'function' && !g.__nsCspCheck('worker-src', u)) {
		/* CSP worker-src: the script is not fetched; error event */
		var w = this;
		setTimeout(function () { w.dispatchEvent(new Event('error')); }, 0);
		return;
	}
	load(this, u, opts && opts.name, false);
}
on(Worker.prototype);
function wpack(d) {
	return typeof g.__nsWasmPack === 'function' ? g.__nsWasmPack(d) : d;
}
function wunpack(d) {
	return typeof g.__nsWasmUnpack === 'function' ? g.__nsWasmUnpack(d) : d;
}
Worker.prototype.postMessage = function (data, transfer) {
	var id = this._id, PB = g.__nsPB, pk, rest;
	if (!byId[id]) return;
	/* MessagePorts: references, relayed with kind 6 (__nsPB) */
	pk = PB ? PB.pack(data, transfer, function (m) {
		if (byId[id]) Send(id, [6, m], []);
	}) : [data, []];
	rest = PB ? tlist(transfer).filter(function (x) { return !PB.isPort(x); }) :
		tlist(transfer);
	try {
		Send(id, pk[1].length ? [0, wpack(pk[0]), pk[1]] : [0, wpack(pk[0])], rest);
	} catch (e) { throw cloneErr(e); }
};
Worker.prototype.terminate = function () {
	if (byId[this._id]) { End(this._id); delete byId[this._id]; }
};

/* SharedWorker: one worker per URL and name; each constructor connects a
 * new port to it */
var sharedBy = {}, portSeq = 1, ports = {};
function Port(id, pid) {
	hidden(this, '_w', id); hidden(this, '_p', pid);
	hidden(this, '_q', []); hidden(this, '_go', false);
	this.onmessageerror = null;
}
on(Port.prototype);
Port.prototype.postMessage = function (data, transfer) {
	if (!byId[this._w]) return;
	try { Send(this._w, [5, { port: this._p, d: wpack(data) }], tlist(transfer)); }
	catch (e) { throw cloneErr(e); }
};
Port.prototype.start = function () {
	var q = this._q, i;
	if (this._go) return;
	this._go = true; this._q = [];
	for (i = 0; i < q.length; i++) this.dispatchEvent(q[i]);
};
Port.prototype.close = function () { delete ports[this._p]; };
D(Port.prototype, 'onmessage', { configurable: true,
	get: function () { return this._onm || null; },
	set: function (f) { hidden(this, '_onm', f); this.start(); } });

function SharedWorker(url, opts) {
	if (!(this instanceof SharedWorker))
		throw new TypeError("Constructor SharedWorker requires 'new'");
	var u = abs(url), name = typeof opts === 'string' ? opts :
		(opts && opts.name) || '', key = u + '\n' + name, w, pid;
	if (!sameOrigin(u))
		throw DE('a worker script must be same-origin: ' + u, 'SecurityError');
	this.onerror = null;
	w = sharedBy[key];
	if (!w || !byId[w._id]) {
		w = sharedBy[key] = { dispatchEvent: function (ev) {
			var k;
			for (k in ports) if (ports[k]._w === this._id && ports[k]._sw)
				ports[k]._sw.dispatchEvent(ev);
			return true;
		} };
		load(w, u, name, true);
	}
	pid = portSeq++;
	this.port = ports[pid] = new Port(w._id, pid);
	hidden(this.port, '_sw', this);
	Send(w._id, [4, pid], []);
}
on(SharedWorker.prototype);

/* ---- from the workers (qjs_worker_impl.h) ---- */
function fetchFor(id, p) {
	var h = {};
	(p.headers || []).forEach(function (x) { h[x[0]] = x[1]; });
	g.fetch(p.url, { method: p.method, headers: h,
		body: p.body === null ? undefined : p.body }).then(function (r) {
		return r.arrayBuffer().then(function (b) {
			var hs = [];
			if (r.headers && typeof r.headers.forEach === 'function')
				r.headers.forEach(function (v, k) { hs.push([k, v]); });
			if (byId[id]) Send(id, [1, { id: p.id, status: r.status,
				statusText: r.statusText, url: r.url || p.url,
				headers: hs, body: b }], [b]);
		});
	}).catch(function (e) {
		if (byId[id]) Send(id, [1, { id: p.id, error: String(e && e.message || e) }], []);
	});
}
hidden(g, '__nsWorkerDeliver', function (id, m) {
	var w = byId[id], kind = m[0], p = m[1], ev, port;
	if (!w) return;
	if (kind === 0) {
		w.dispatchEvent(msgEvent(wunpack(p)));
	} else if (kind === 6) {
		if (g.__nsPB) g.__nsPB.ctl(p, function (c) {
			if (byId[id]) Send(id, [6, c], []);
		});
	} else if (kind === 1) {
		fetchFor(id, p);
	} else if (kind === 2) {
		ev = new Event('error', { cancelable: true });
		['message', 'filename', 'lineno', 'colno'].forEach(function (k) {
			D(ev, k, { value: p[k], configurable: true });
		});
		if (w.dispatchEvent(ev) && typeof console !== 'undefined')
			console.error('Worker: ' + p.message + ' (' + p.filename +
				':' + p.lineno + ')');
	} else if (kind === 5) {
		port = ports[p.port];
		if (!port) return;
		ev = msgEvent(wunpack(p.d));
		if (port._go) port.dispatchEvent(ev);
		else port._q.push(ev);
	}
});

[['Worker', Worker], ['SharedWorker', SharedWorker]].forEach(function (p) {
	D(g, p[0], { value: p[1], writable: true, configurable: true });
});

/* ---- matchMedia: a real media query evaluator ----
 * The binding's matched a handful of exact strings, so "not all and
 * (min-width: 856px)" (GitHub's responsive hooks) was false at 800px
 * while "(min-width: 856px)" was false too, and React went round in an
 * update loop. Media queries level 4: comma lists, not/only, types,
 * and/or chains, min-/max- and range forms. */
if (typeof g.innerWidth !== 'undefined') (function () {
	function px(v) {
		var m = /^(-?[\d.]+)(px|em|rem|vw|vh|)$/.exec(v);
		if (!m) return NaN;
		var n = parseFloat(m[1]);
		switch (m[2]) {
		case 'em': case 'rem': return n * 16;
		case 'vw': return n * g.innerWidth / 100;
		case 'vh': return n * g.innerHeight / 100;
		}
		return n;
	}
	function num(f, v) {
		if (f === 'width' || f === 'height' || f === 'device-width' ||
				f === 'device-height')
			return px(v);
		if (f === 'aspect-ratio' || f === 'device-aspect-ratio') {
			var r = v.split('/');
			return parseFloat(r[0]) / (r.length > 1 ? parseFloat(r[1]) : 1);
		}
		if (f === 'resolution') {
			var m = /^([\d.]+)(dppx|x|dpi|dpcm|)$/.exec(v);	/* bare: -webkit-device-pixel-ratio */
			if (!m) return NaN;
			return parseFloat(m[1]) / (m[2] === 'dpi' ? 96 :
				m[2] === 'dpcm' ? 96 / 2.54 : 1);
		}
		return parseFloat(v);
	}
	function value(f) {
		var w = g.innerWidth, h = g.innerHeight, dpr = g.devicePixelRatio || 1;
		switch (f) {
		case 'width': case 'device-width': return w;
		case 'height': case 'device-height': return h;
		case 'aspect-ratio': case 'device-aspect-ratio': return w / h;
		case 'resolution': case 'device-pixel-ratio': return dpr;
		case 'color': return 8;
		case 'color-index': case 'monochrome': case 'grid': return 0;
		}
		return undefined;
	}
	var IDENT = { orientation: function () {
			return g.innerHeight >= g.innerWidth ? 'portrait' : 'landscape'; },
		'prefers-color-scheme': 'light', 'prefers-reduced-motion': 'reduce',	/* see mq.h */
		'prefers-contrast': 'no-preference', 'prefers-reduced-transparency': 'no-preference',
		'prefers-reduced-data': 'no-preference', 'forced-colors': 'none',
		hover: 'hover', 'any-hover': 'hover', pointer: 'fine', 'any-pointer': 'fine',
		'display-mode': 'browser', scan: 'progressive', update: 'fast',
		'overflow-block': 'scroll', 'overflow-inline': 'scroll',
		'color-gamut': 'srgb', 'dynamic-range': 'standard', scripting: 'enabled',
		'inverted-colors': 'none' };
	function cmp(a, op, b) {
		switch (op) {
		case '<': return a < b; case '<=': return a <= b;
		case '>': return a > b; case '>=': return a >= b;
		}
		return Math.abs(a - b) < 1e-6;
	}
	/* one parenthesised feature, its text without the parentheses */
	function feature(t) {
		var m, f, v, id;
		t = t.replace(/^\s+|\s+$/g, '').toLowerCase();
		t = t.replace(/-webkit-(min-|max-)?device-pixel-ratio/, function (x, p) {
			return (p || '') + 'resolution'; });
		/* range: a op f op b, f op v, v op f */
		m = /^([^<>=]+?)\s*(<=|>=|<|>|=)\s*([a-z-]+)\s*(<=|>=|<|>|=)\s*([^<>=]+)$/.exec(t);
		if (m) {
			f = m[3];
			return cmp(num(f, m[1].trim()), m[2], value(f)) &&
				cmp(value(f), m[4], num(f, m[5].trim()));
		}
		m = /^([a-z-]+)\s*(<=|>=|<|>|=)\s*(.+)$/.exec(t);
		if (m && value(m[1]) !== undefined)
			return cmp(value(m[1]), m[2], num(m[1], m[3].trim()));
		m = /^(.+?)\s*(<=|>=|<|>|=)\s*([a-z-]+)$/.exec(t);
		if (m && value(m[3]) !== undefined)
			return cmp(num(m[3], m[1].trim()), m[2], value(m[3]));
		m = /^([a-z-]+)\s*(?::\s*(.+))?$/.exec(t);
		if (!m) return false;
		f = m[1];
		v = m[2] !== undefined ? m[2].trim() : undefined;
		if (/^(min|max)-/.test(f)) {
			var base = f.slice(4);
			if (value(base) === undefined || v === undefined) return false;
			return cmp(value(base), f.charAt(1) === 'i' ? '>=' : '<=', num(base, v));
		}
		if (value(f) !== undefined)
			return v === undefined ? value(f) !== 0 : cmp(value(f), '=', num(f, v));
		id = IDENT[f];
		if (id === undefined) return false;
		if (typeof id === 'function') id = id();
		if (v === undefined)
			return id !== 'none' && id !== 'no-preference';
		return v === id;
	}
	/* a condition: features and nested groups joined by and/or, with not */
	function condition(s) {
		var parts = [], ops = [], i = 0, depth, start, word, neg, r, res;
		s = s.replace(/^\s+|\s+$/g, '');
		while (i < s.length) {
			while (s.charAt(i) === ' ') i++;
			neg = false;
			if (/^not\s*\(/i.test(s.slice(i))) {
				neg = true;
				i = s.indexOf('(', i);
			}
			if (s.charAt(i) !== '(') return false;
			depth = 0;
			start = i;
			for (; i < s.length; i++) {
				if (s.charAt(i) === '(') depth++;
				else if (s.charAt(i) === ')' && --depth === 0) break;
			}
			if (depth !== 0) return false;
			r = s.slice(start + 1, i);
			i++;
			r = /^\s*(not\s*)?\(/i.test(r) ? condition(r) : feature(r);
			parts.push(neg ? !r : r);
			while (s.charAt(i) === ' ') i++;
			word = /^(and|or)\b/i.exec(s.slice(i));
			if (!word) break;
			ops.push(word[1].toLowerCase());
			i += word[1].length;
		}
		if (i < s.length && s.slice(i).trim() !== '') return false;
		res = parts[0];
		for (i = 1; i < parts.length; i++)
			res = ops[i - 1] === 'and' ? res && parts[i] : res || parts[i];
		return !!res;
	}
	function query(q) {
		var m, neg = false, type, rest, ok;
		q = q.replace(/^\s+|\s+$/g, '');
		if (q === '') return true;
		if (q.charAt(0) === '(' || /^not\s*\(/i.test(q)) return condition(q);
		m = /^(?:(not|only)\s+)?([a-z-]+)\s*(?:and\s+(.*))?$/i.exec(q);
		if (!m) return false;
		neg = m[1] && m[1].toLowerCase() === 'not';
		type = m[2].toLowerCase();
		rest = m[3];
		ok = (type === 'all' || type === 'screen') &&
			(rest === undefined || condition(rest));
		return neg ? !ok : ok;
	}
	function evaluate(list) {
		var qs = String(list).split(','), i;
		if (String(list).replace(/\s/g, '') === '') return true;
		for (i = 0; i < qs.length; i++) if (query(qs[i])) return true;
		return false;
	}
	var MQL = g.MediaQueryList;
	if (typeof MQL !== 'function') {
		MQL = function MediaQueryList() { throw new TypeError('Illegal constructor'); };
		D(g, 'MediaQueryList', { value: MQL, writable: true, configurable: true });
	}
	if (g.EventTarget && Object.getPrototypeOf(MQL.prototype) === Object.prototype)
		Object.setPrototypeOf(MQL.prototype, g.EventTarget.prototype);
	var live = [];
	D(g, 'matchMedia', { writable: true, configurable: true, value: function (q) {
		var l;
		if (arguments.length < 1) throw new TypeError("Failed to execute 'matchMedia' on 'Window': 1 argument required.");
		q = String(q);
		l = Object.create(MQL.prototype);
		D(l, 'media', { value: q, enumerable: true });
		D(l, '__m', { value: evaluate(q), writable: true });
		D(l, '__ls', { value: [] });
		D(l, 'onchange', { value: null, writable: true, enumerable: true });
		live.push(l);
		if (live.length > 400) live.shift();
		return l;
	} });
	D(MQL.prototype, 'matches', { configurable: true, enumerable: true,
		get: function () { return !!this.__m; } });
	function add(t, f) {
		if (typeof f === 'function' && this.__ls.indexOf(f) < 0) this.__ls.push(f);
	}
	function remove(t, f) {
		var i = this.__ls.indexOf(f);
		if (i >= 0) this.__ls.splice(i, 1);
	}
	D(MQL.prototype, 'addListener', { configurable: true, writable: true,
		value: function (f) { add.call(this, 'change', f); } });
	D(MQL.prototype, 'removeListener', { configurable: true, writable: true,
		value: function (f) { remove.call(this, 'change', f); } });
	D(MQL.prototype, 'addEventListener', { configurable: true, writable: true,
		value: function (t, f) { if (t === 'change') add.call(this, t, f); } });
	D(MQL.prototype, 'removeEventListener', { configurable: true, writable: true,
		value: function (t, f) { if (t === 'change') remove.call(this, t, f); } });
	/* window resizes: tell lists whose answer changed (see below) */
	if (g.addEventListener) g.addEventListener('resize', function () {
		live.forEach(function (l) {
			var m = evaluate(l.media), e, i, ls;
			if (m === l.__m) return;
			l.__m = m;
			e = { type: 'change', matches: m, media: l.media, target: l,
				currentTarget: l };
			ls = l.__ls.slice();
			if (typeof l.onchange === 'function') ls.unshift(l.onchange);
			for (i = 0; i < ls.length; i++) {
				try { ls[i].call(l, e); } catch (x) {
					if (typeof console !== 'undefined') console.error(x);
				}
			}
		});
	});
})();

/* ---- script diagnostics (option js_diag_log) ----
 * __nsDiag exists only while the option is set: then console.error and
 * warn, failed assertions, error events (scripts' and failed resource
 * loads') and unhandled rejections go to the log as well. Uncaught
 * exceptions and module failures are logged natively. */
if (typeof g.__nsDiag === 'function') (function () {
	var diag = g.__nsDiag, busy = false;
	delete g.__nsDiag;
	function str(a) {
		if (a !== null && typeof a === 'object' && typeof a.message === 'string' &&
				a.stack !== undefined)
			return String(a) + '\n  stack: ' + a.stack;
		if (a !== null && typeof a === 'object') {
			try { return JSON.stringify(a).slice(0, 600); } catch (e) {}
		}
		return String(a);
	}
	function log(kind, args) {
		var t = [], i;
		if (busy) return;
		busy = true;
		try {
			for (i = 0; i < args.length; i++) t.push(str(args[i]));
			diag(kind + ': ' + t.join(' ').slice(0, 7000));
		} catch (e) {}
		busy = false;
	}
	try { diag('page ' + (g.location ? g.location.href : '?')); } catch (e) {}
	/* a script src inserted again and again (a loader in a loop): logged
	 * at 5, 50 and 500 inserts, with the stack of the insert */
	(function () {
		var HP = g.HTMLElement && g.HTMLElement.prototype, seen = {};
		function watch(n) {
			var u, c, st;
			if (!n || n.nodeType !== 1 || String(n.tagName).toUpperCase() !== 'SCRIPT') return;
			u = n.getAttribute('src');
			if (!u) return;
			c = seen[u] = (seen[u] || 0) + 1;
			if (c === 5 || c === 50 || c === 500) {
				try { throw new Error(); } catch (e) { st = e.stack; }
				log('script inserted ' + c + ' times', [u + '\n  stack: ' + st]);
			}
		}
		['appendChild', 'insertBefore'].forEach(function (k) {
			var f = HP && HP[k];
			if (typeof f !== 'function') return;
			Object.defineProperty(HP, k, { configurable: true, writable: true,
				value: function (n) { watch(n); return f.apply(this, arguments); } });
		});
	})();
	var c = g.console;
	if (c) {
		['error', 'warn'].forEach(function (k) {
			var orig = c[k];
			c[k] = function () {
				log('console.' + k, arguments);
				if (typeof orig === 'function') return orig.apply(c, arguments);
			};
		});
		var oa = c.assert;
		c.assert = function (ok) {
			if (!ok) log('console.assert', Array.prototype.slice.call(arguments, 1));
			if (typeof oa === 'function') return oa.apply(c, arguments);
		};
	}
	if (g.addEventListener) {
		g.addEventListener('error', function (e) {
			var t = e && e.target;
			if (t && t !== g && t.nodeType === 1) {
				log('resource failed', ['<' + String(t.tagName).toLowerCase() + '> ' +
					(t.currentSrc || t.src || t.href || t.getAttribute('src') || '')]);
				return;
			}
			log('error event', [(e && e.message) + ' at ' + (e && e.filename) + ':' +
				(e && e.lineno) + ':' + (e && e.colno)].concat(e && e.error ? [e.error] : []));
		}, true);
		/* (the tracker in longboard_qjs.c logs these already) */
	}
})();
})();

/* ==== JS phase batch 1 (2026-11-27): DOM members real sites use that
 * the IDL probe (port/tools/idlprobe.py) found missing: Node,
 * CharacterData, Text, Element and document members, a real Range
 * (the old one was a stub whose edits did nothing), DOMTokenList,
 * elementFromPoint. Everything is added only where it is missing. */
(function () {
var g = globalThis, D = Object.defineProperty;
if (g.__nsB1) return;
D(g, '__nsB1', { value: 1 });

function M(o, n, f) {
	if (o && !(n in o)) D(o, n, { value: f, writable: true, configurable: true });
}
function A(o, n, get, set) {
	if (o && !(n in o)) D(o, n, { get: get, set: set, configurable: true });
}
/* an accessor that an assignment turns into an own data property (the
 * native event code writes isTrusted, eventPhase... with plain [[Set]]) */
function AS(o, n, get) {
	if (o && !(n in o)) D(o, n, { get: get, configurable: true,
		set: function (v) { D(this, n, { value: v, writable: true,
			enumerable: true, configurable: true }); } });
}
function K(o, n, v) {
	if (o && !(n in o)) D(o, n, { value: v, enumerable: true });
}
function proto(o) { return o ? Object.getPrototypeOf(o) : null; }
function dex(msg, name) { return new DOMException(msg, name); }

var doc = g.document;
var NodeP = g.Node && g.Node.prototype;
var ElP = g.Element && g.Element.prototype;
var HP = g.HTMLElement && g.HTMLElement.prototype;
var TextP = g.Text && g.Text.prototype;
var CDP = TextP ? proto(TextP) : null;
var XHTML = 'http://www.w3.org/1999/xhtml';

/* ---- tree helpers ---- */
function isCD(n) {
	var t = n && n.nodeType;
	return t === 3 || t === 4 || t === 7 || t === 8;
}
function idx(n) {
	var i = 0;
	while ((n = n.previousSibling)) i++;
	return i;
}
function kids(n) {
	if (n === doc) return doc.documentElement ? [doc.documentElement] : [];
	var a = [], c;
	for (c = n.firstChild; c; c = c.nextSibling) a.push(c);
	return a;
}
function nlen(n) {
	if (isCD(n)) return String(n.data).length;
	return kids(n).length;
}
function par(n) {
	var p = n.parentNode;
	if (!p && n === (doc && doc.documentElement)) return doc;
	return p || null;
}
function isAnc(a, b) {	/* a an inclusive ancestor of b */
	for (; b; b = par(b)) if (b === a) return true;
	return false;
}
function path(n) {
	var p = [];
	for (; n; n = par(n)) p.unshift(n);
	return p;
}
function rootOf(n) {
	while (par(n)) n = par(n);
	return n;
}
/* tree order: -1 a first, 1 b first, 0 same, 2 not in one tree */
function order(a, b) {
	if (a === b) return 0;
	var pa = path(a), pb = path(b), i = 0;
	if (pa[0] !== pb[0]) return 2;
	while (i < pa.length && i < pb.length && pa[i] === pb[i]) i++;
	if (i === pa.length) return -1;
	if (i === pb.length) return 1;
	return idx(pa[i]) < idx(pb[i]) ? -1 : 1;
}
/* boundary points: -1 before, 0 equal, 1 after */
function cmpBP(na, oa, nb, ob) {
	if (na === nb) return oa === ob ? 0 : (oa < ob ? -1 : 1);
	if (order(na, nb) === 1) return -cmpBP(nb, ob, na, oa);
	if (isAnc(na, nb)) {
		var c = nb;
		while (par(c) !== na) c = par(c);
		if (idx(c) < oa) return 1;
	}
	return -1;
}
function toNodes(args) {
	var a = [], i, x;
	for (i = 0; i < args.length; i++) {
		x = args[i];
		a.push(x !== null && typeof x === 'object' && typeof x.nodeType === 'number' ?
			x : doc.createTextNode(String(x)));
	}
	if (a.length === 1) return a[0];
	var f = doc.createDocumentFragment();
	for (i = 0; i < a.length; i++) f.appendChild(a[i]);
	return f;
}

/* ---- Node ---- */
if (g.Node) {
	var NC = { DOCUMENT_POSITION_DISCONNECTED: 1, DOCUMENT_POSITION_PRECEDING: 2,
		DOCUMENT_POSITION_FOLLOWING: 4, DOCUMENT_POSITION_CONTAINS: 8,
		DOCUMENT_POSITION_CONTAINED_BY: 16,
		DOCUMENT_POSITION_IMPLEMENTATION_SPECIFIC: 32,
		ELEMENT_NODE: 1, ATTRIBUTE_NODE: 2, TEXT_NODE: 3,
		CDATA_SECTION_NODE: 4, ENTITY_REFERENCE_NODE: 5, ENTITY_NODE: 6,
		PROCESSING_INSTRUCTION_NODE: 7, COMMENT_NODE: 8, DOCUMENT_NODE: 9,
		DOCUMENT_TYPE_NODE: 10, DOCUMENT_FRAGMENT_NODE: 11, NOTATION_NODE: 12 };
	Object.keys(NC).forEach(function (k) {
		K(g.Node, k, NC[k]);
		K(NodeP, k, NC[k]);
	});
}
function cdp(other) {
	var me = this, o;
	if (me === other) return 0;
	o = order(me, other);
	if (o === 2) return 1 | 32 | (me < other ? 2 : 4);
	if (isAnc(other, me)) return 8 | 2;
	if (isAnc(me, other)) return 16 | 4;
	return o < 0 ? 4 : 2;
}
M(NodeP, 'compareDocumentPosition', cdp);
A(NodeP, 'nodeValue', function () { return null; }, function () {});
function baseURI() {
	var b = doc.querySelector && doc.querySelector('base[href]');
	if (b) {
		try { return new URL(b.getAttribute('href'), doc.URL).href; }
		catch (e) {}
	}
	return doc.URL;
}
A(NodeP, 'baseURI', baseURI);
M(NodeP, 'isSameNode', function (o) { return this === o; });
M(NodeP, 'isEqualNode', function (o) {
	if (!o || o.nodeType !== this.nodeType) return false;
	if (isCD(this)) return this.data === o.data;
	return this === o;
});
function lookupNS(n, prefix) {
	if (prefix === 'xml') return 'http://www.w3.org/XML/1998/namespace';
	if (prefix === 'xmlns') return 'http://www.w3.org/2000/xmlns/';
	for (; n; n = n.parentNode) {
		if (n.nodeType !== 1) continue;
		if (!prefix) {
			if (n.hasAttribute('xmlns')) return n.getAttribute('xmlns') || null;
			if (!n.tagName || n.tagName.indexOf(':') < 0)
				return n.namespaceURI || XHTML;
		} else if (n.hasAttribute('xmlns:' + prefix)) {
			return n.getAttribute('xmlns:' + prefix) || null;
		}
	}
	return null;
}
M(NodeP, 'lookupNamespaceURI', function (p) {
	return lookupNS(this.nodeType === 1 ? this : this.parentNode, p || null);
});
M(NodeP, 'lookupPrefix', function (ns) {
	var n;
	if (!ns) return null;
	for (n = this.nodeType === 1 ? this : this.parentNode; n; n = n.parentNode) {
		if (n.nodeType !== 1 || !n.attributes) continue;
		for (var i = 0; i < n.attributes.length; i++) {
			var a = n.attributes[i];
			if (a.name.indexOf('xmlns:') === 0 && a.value === ns)
				return a.name.slice(6);
		}
	}
	return null;
});
M(NodeP, 'isDefaultNamespace', function (ns) {
	return (ns || null) === this.lookupNamespaceURI(null);
});

/* ---- ChildNode / NonDocumentTypeChildNode / CharacterData / Text ---- */
function childNodeMixin(o) {
	M(o, 'remove', function () {
		if (this.parentNode) this.parentNode.removeChild(this);
	});
	M(o, 'before', function () {
		var p = this.parentNode;
		if (p) p.insertBefore(toNodes(arguments), this);
	});
	M(o, 'after', function () {
		var p = this.parentNode;
		if (p) p.insertBefore(toNodes(arguments), this.nextSibling);
	});
	M(o, 'replaceWith', function () {
		var p = this.parentNode, n;
		if (!p) return;
		n = toNodes(arguments);
		if (n === this) return;
		p.replaceChild(n, this);
	});
	A(o, 'nextElementSibling', function () {
		var n = this.nextSibling;
		while (n && n.nodeType !== 1) n = n.nextSibling;
		return n || null;
	});
	A(o, 'previousElementSibling', function () {
		var n = this.previousSibling;
		while (n && n.nodeType !== 1) n = n.previousSibling;
		return n || null;
	});
}
/* NetSurf port: live ranges for text changes (DOM "replace data" and
 * "split a Text node" range steps). Range() adds itself here through
 * a WeakRef, so ranges are still collected; without WeakRef nothing is
 * kept and ranges stay static as before. */
var LRS = [];
try { Object.defineProperty(globalThis, '__nsLiveRanges', { value: LRS }); } catch (e) {}
function lrEach(f) {
	var i = 0, r;
	while (i < LRS.length) {
		r = LRS[i].deref();
		if (!r) { LRS.splice(i, 1); continue; }
		f(r);
		i++;
	}
}
function lrReplace(node, o, c, len) {
	if (!LRS.length) return;
	lrEach(function (r) {
		['_s', '_e'].forEach(function (k) {
			var b = r[k];
			if (b[0] !== node) return;
			if (b[1] > o && b[1] <= o + c) r[k] = [node, o];
			else if (b[1] > o + c) r[k] = [node, b[1] + len - c];
		});
	});
}
function lrSplit(node, o, nn, parent, idx) {
	if (!LRS.length) return;
	lrEach(function (r) {
		['_s', '_e'].forEach(function (k) {
			var b = r[k];
			if (b[0] === node && b[1] > o) r[k] = [nn, b[1] - o];
			else if (parent && b[0] === parent && b[1] > idx) r[k] = [parent, b[1] + 1];
		});
	});
}
/* setting data / nodeValue / textContent replaces all of the data:
 * the node's live range offsets go to 0; our own methods set it raw */
var cdRawSet = null;
if (CDP) (function () {
	var d = Object.getOwnPropertyDescriptor(CDP, 'data');
	if (!d || !d.set || !d.get) return;
	cdRawSet = d.set;
	['data', 'nodeValue', 'textContent'].forEach(function (k) {
		var e = Object.getOwnPropertyDescriptor(CDP, k), s0;
		if (!e || !e.set) return;
		s0 = e.set;
		Object.defineProperty(CDP, k, { get: e.get, configurable: true,
			set: function (v) {
				var o = LRS.length ? String(d.get.call(this)).length : 0;
				s0.call(this, v);
				if (LRS.length) lrReplace(this, 0, o, String(d.get.call(this)).length);
			} });
	});
})();
function cdSet(n, v) { if (cdRawSet) cdRawSet.call(n, v); else n.data = v; }
if (CDP) {
	childNodeMixin(CDP);
	A(CDP, 'length', function () { return String(this.data).length; });
	var off = function (n, o) {
		o = o >>> 0;
		if (o > String(n.data).length) throw dex('offset out of range', 'IndexSizeError');
		return o;
	};
	M(CDP, 'substringData', function (o, c) {
		o = off(this, o);
		return String(this.data).substr(o, c >>> 0);
	});
	M(CDP, 'appendData', function (s) {
		var d = String(this.data);
		s = String(s);
		cdSet(this, d + s);
		lrReplace(this, d.length, 0, s.length);
	});
	M(CDP, 'insertData', function (o, s) {
		var d = String(this.data);
		o = off(this, o);
		s = String(s);
		cdSet(this, d.slice(0, o) + s + d.slice(o));
		lrReplace(this, o, 0, s.length);
	});
	M(CDP, 'deleteData', function (o, c) {
		var d = String(this.data);
		o = off(this, o);
		c = Math.min(c >>> 0, d.length - o);
		cdSet(this, d.slice(0, o) + d.slice(o + c));
		lrReplace(this, o, c, 0);
	});
	M(CDP, 'replaceData', function (o, c, s) {
		var d = String(this.data);
		o = off(this, o);
		c = Math.min(c >>> 0, d.length - o);
		s = String(s);
		cdSet(this, d.slice(0, o) + s + d.slice(o + c));
		lrReplace(this, o, c, s.length);
	});
}
if (TextP) {
	M(TextP, 'splitText', function (o) {
		var d = String(this.data), n;
		if ((o >>> 0) > d.length) throw dex('offset out of range', 'IndexSizeError');
		o = o >>> 0;
		var p = this.parentNode, idx = 0, c;
		n = doc.createTextNode(d.slice(o));
		if (p) {
			for (c = p.firstChild; c && c !== this; c = c.nextSibling) idx++;
			p.insertBefore(n, this.nextSibling);
			lrSplit(this, o, n, p, idx);
		}
		cdSet(this, d.slice(0, o));
		lrReplace(this, o, d.length - o, 0);
		return n;
	});
	A(TextP, 'wholeText', function () {
		var a = this, b = this, s = '';
		while (a.previousSibling && a.previousSibling.nodeType === 3) a = a.previousSibling;
		for (b = a; b && b.nodeType === 3; b = b.nextSibling) s += b.data;
		return s;
	});
	A(TextP, 'assignedSlot', function () { return null; });
}
if (HP) childNodeMixin(HP);

/* ---- Element ---- */
function localName(el) {
	var t = String(el.tagName || el.nodeName || ''), i = t.indexOf(':');
	if (i >= 0) t = t.slice(i + 1);
	return (el.namespaceURI || XHTML) === XHTML ? t.toLowerCase() : t;
}
var EL = ElP || HP;
A(EL, 'localName', function () { return localName(this); });
A(EL, 'prefix', function () {
	var t = String(this.tagName || ''), i = t.indexOf(':');
	return i > 0 ? t.slice(0, i) : null;
});
M(EL, 'hasAttributes', function () {
	return !!(this.attributes && this.attributes.length);
});
function attrByLocal(el, ns, local) {
	var a = el.attributes, i, n;
	if (!a) return null;
	if (!ns) {
		for (i = 0; i < a.length; i++) if (a[i].name === local) return a[i];
		return null;
	}
	for (i = 0; i < a.length; i++) {
		n = a[i].name;
		if (n === local || (n.length > local.length &&
				n.slice(-local.length - 1) === ':' + local))
			return a[i];
	}
	return null;
}
M(EL, 'getAttributeNS', function (ns, l) {
	var a = attrByLocal(this, ns, String(l));
	return a ? a.value : null;
});
M(EL, 'hasAttributeNS', function (ns, l) {
	return !!attrByLocal(this, ns, String(l));
});
M(EL, 'setAttributeNS', function (ns, q, v) {
	this.setAttribute(String(q), v);
});
M(EL, 'removeAttributeNS', function (ns, l) {
	var a = attrByLocal(this, ns, String(l));
	if (a) this.removeAttribute(a.name);
});
M(EL, 'getAttributeNode', function (n) {
	var a = this.attributes, i;
	n = String(n).toLowerCase();
	if (a) for (i = 0; i < a.length; i++) if (a[i].name.toLowerCase() === n) return a[i];
	return null;
});
M(EL, 'getAttributeNodeNS', function (ns, l) {
	return attrByLocal(this, ns, String(l));
});
M(EL, 'setAttributeNode', function (at) {
	var old = this.getAttributeNode(at.name), ov = old ? old.value : null;
	this.setAttribute(at.name, at.value);
	return old ? { name: at.name, value: ov, nodeType: 2 } : null;
});
M(EL, 'setAttributeNodeNS', function (at) { return this.setAttributeNode(at); });
M(EL, 'removeAttributeNode', function (at) {
	if (!this.hasAttribute(at.name)) throw dex('no such attribute', 'NotFoundError');
	this.removeAttribute(at.name);
	return at;
});
M(EL, 'getElementsByTagNameNS', function (ns, l) {
	return this.getElementsByTagName(l);
});
function bw(el, side) {
	try {
		return Math.round(parseFloat(g.getComputedStyle(el)['border' + side + 'Width'])) || 0;
	} catch (e) { return 0; }
}
A(EL, 'clientLeft', function () { return bw(this, 'Left'); });
A(EL, 'clientTop', function () { return bw(this, 'Top'); });
M(EL, 'checkVisibility', function (o) {
	var r, cs;
	if (!this.isConnected) return false;
	r = this.getClientRects ? this.getClientRects() : [];
	if (!this.offsetWidth && !this.offsetHeight &&
			!(r.length && (r[0].width || r[0].height))) {
		cs = g.getComputedStyle(this);
		if (cs && cs.display === 'none') return false;
		if (!this.firstChild) return true;
		return false;
	}
	if (o && (o.visibilityProperty || o.checkVisibilityCSS)) {
		cs = g.getComputedStyle(this);
		if (cs && cs.visibility !== 'visible' && cs.visibility) return false;
	}
	if (o && (o.opacityProperty || o.checkOpacity)) {
		cs = g.getComputedStyle(this);
		if (cs && cs.opacity === '0') return false;
	}
	return true;
});
M(EL, 'getHTML', function () { return this.innerHTML; });
M(EL, 'setHTMLUnsafe', function (h) { this.innerHTML = h; });
M(EL, 'moveBefore', function (n, c) { return this.insertBefore(n, c); });
A(EL, 'slot', function () { return this.getAttribute('slot') || ''; },
	function (v) { this.setAttribute('slot', v); });
A(EL, 'assignedSlot', function () { return null; });
A(EL, 'currentCSSZoom', function () { return 1; });
(function () {
	var cap = {};
	M(EL, 'setPointerCapture', function (id) { cap[id] = this; });
	M(EL, 'releasePointerCapture', function (id) {
		if (cap[id] === this) delete cap[id];
	});
	M(EL, 'hasPointerCapture', function (id) { return cap[id] === this; });
})();
if (g.DocumentFragment) {
	M(g.DocumentFragment.prototype, 'moveBefore', function (n, c) {
		return this.insertBefore(n, c);
	});
	M(g.DocumentFragment.prototype, 'getElementById', function (id) {
		return this.querySelector ? this.querySelector('#' + (g.CSS && CSS.escape ?
			CSS.escape(id) : id)) : null;
	});
}

/* ---- DOMTokenList: classList, relList, sandbox... ---- */
var TLP;
(function () {
	var Base = g.DOMTokenList;
	function TL() { throw new TypeError('Illegal constructor'); }
	if (typeof Base === 'function') {
		TL = Base;
	} else {
		D(g, 'DOMTokenList', { value: TL, writable: true, configurable: true });
	}
	TLP = TL.prototype;
	function toks(l) {
		var v = l.__el.getAttribute(l.__at) || '', a = v.split(/[ \t\n\f\r]+/), o = [], i;
		for (i = 0; i < a.length; i++) if (a[i] && o.indexOf(a[i]) < 0) o.push(a[i]);
		return o;
	}
	function chk(t) {
		t = String(t);
		if (t === '') throw dex('empty token', 'SyntaxError');
		if (/[ \t\n\f\r]/.test(t)) throw dex('token with a space', 'InvalidCharacterError');
		return t;
	}
	function put(l, a) { l.__el.setAttribute(l.__at, a.join(' ')); }
	function def(n, f) { D(TLP, n, { value: f, writable: true, configurable: true }); }
	D(TLP, 'length', { configurable: true, get: function () { return toks(this).length; } });
	D(TLP, 'value', { configurable: true,
		get: function () { return this.__el.getAttribute(this.__at) || ''; },
		set: function (v) { this.__el.setAttribute(this.__at, String(v)); } });
	def('item', function (i) { var a = toks(this); i = i >>> 0; return i < a.length ? a[i] : null; });
	def('contains', function (t) { return toks(this).indexOf(String(t)) >= 0; });
	def('add', function () {
		var a = toks(this), i, t;
		for (i = 0; i < arguments.length; i++) {
			t = chk(arguments[i]);
			if (a.indexOf(t) < 0) a.push(t);
		}
		put(this, a);
	});
	def('remove', function () {
		var a = toks(this), i, t, j;
		for (i = 0; i < arguments.length; i++) {
			t = chk(arguments[i]);
			j = a.indexOf(t);
			if (j >= 0) a.splice(j, 1);
		}
		if (this.__el.hasAttribute(this.__at)) put(this, a);
	});
	def('toggle', function (t, f) {
		var a = toks(this), j;
		t = chk(t);
		j = a.indexOf(t);
		if (j >= 0) {
			if (f === true) return true;
			a.splice(j, 1);
			put(this, a);
			return false;
		}
		if (f === false) return false;
		a.push(t);
		put(this, a);
		return true;
	});
	def('replace', function (o, n) {
		var a = toks(this), j;
		o = chk(o); n = chk(n);
		j = a.indexOf(o);
		if (j < 0) return false;
		if (a.indexOf(n) >= 0 && n !== o) a.splice(j, 1);
		else a[j] = n;
		put(this, a);
		return true;
	});
	def('supports', function () { return true; });
	def('toString', function () { return this.value; });
	def('forEach', function (cb, th) {
		var a = toks(this), i;
		for (i = 0; i < a.length; i++) cb.call(th, a[i], i, this);
	});
	def('keys', function () { return toks(this).keys(); });
	def('values', function () { return toks(this).values(); });
	def('entries', function () { return toks(this).entries(); });
	def(Symbol.iterator, function () { return toks(this).values(); });
	/* indexed access (list[0]) through a proxy over the token list */
	function make(el, at) {
		var l = Object.create(TLP);
		D(l, '__el', { value: el });
		D(l, '__at', { value: at });
		if (typeof Proxy !== 'function') return l;
		return new Proxy(l, {
			get: function (t, k, r) {
				if (typeof k === 'string' && /^\d+$/.test(k)) return t.item(+k);
				return Reflect.get(t, k, t);
			},
			has: function (t, k) {
				if (typeof k === 'string' && /^\d+$/.test(k)) return +k < t.length;
				return k in t;
			}
		});
	}
	D(g, '__nsTokenList', { value: function (el, at) {
		var key = '__tl_' + at;
		if (!el[key]) D(el, key, { value: make(el, at), configurable: true });
		return el[key];
	}, configurable: true });
	if (HP) D(HP, 'classList', { configurable: true,
		get: function () { return g.__nsTokenList(this, 'class'); },
		set: function (v) { this.setAttribute('class', String(v)); } });
	function rl(C, name, at) {
		if (C && C.prototype) A(C.prototype, name, function () {
			return g.__nsTokenList(this, at);
		}, function (v) { this.setAttribute(at, String(v)); });
	}
	rl(g.HTMLAnchorElement, 'relList', 'rel');
	rl(g.HTMLAreaElement, 'relList', 'rel');
	rl(g.HTMLLinkElement, 'relList', 'rel');
	rl(g.HTMLFormElement, 'relList', 'rel');
	rl(g.HTMLIFrameElement, 'sandbox', 'sandbox');
	rl(g.HTMLLinkElement, 'sizes', 'sizes');
	rl(g.HTMLOutputElement, 'htmlFor', 'for');
})();

/* ---- the document ---- */
function docAdd(n, desc) {
	var t = [g.Document && g.Document.prototype, doc], i;
	for (i = 0; i < t.length; i++)
		if (t[i] && !(n in t[i])) D(t[i], n, desc);
}
function docM(n, f) { docAdd(n, { value: f, writable: true, configurable: true }); }
function docA(n, get, set) { docAdd(n, { get: get, set: set, configurable: true }); }
function charset() {
	var m = doc.querySelector && doc.querySelector('meta[charset]');
	var v = m ? m.getAttribute('charset') : '';
	if (!v) {
		m = doc.querySelector && doc.querySelector('meta[http-equiv="Content-Type" i]');
		v = m ? ((m.getAttribute('content') || '').match(/charset=([^;\s]+)/i) || [])[1] : '';
	}
	v = String(v || 'UTF-8').toUpperCase();
	if (v === 'UTF8') v = 'UTF-8';
	if (v === 'ISO-8859-1' || v === 'LATIN1' || v === 'US-ASCII') v = 'windows-1252';
	return v;
}
docA('characterSet', charset);
docA('charset', charset);
docA('inputEncoding', charset);
docA('contentType', function () { return 'text/html'; });
docA('documentURI', function () { return doc.URL; });
docA('baseURI', baseURI);
docA('nodeValue', function () { return null; }, function () {});
docA('dir', function () {
	var e = doc.documentElement;
	return e ? (e.getAttribute('dir') || '') : '';
}, function (v) {
	if (doc.documentElement) doc.documentElement.setAttribute('dir', v);
});
(function () {
	var t = new Date();
	function p(n) { return (n < 10 ? '0' : '') + n; }
	var s = p(t.getMonth() + 1) + '/' + p(t.getDate()) + '/' + t.getFullYear() +
		' ' + p(t.getHours()) + ':' + p(t.getMinutes()) + ':' + p(t.getSeconds());
	docA('lastModified', function () { return s; });
})();
docM('createAttribute', function (n) {
	n = String(n);
	var a = Object.create(g.Attr && g.Attr.prototype || Object.prototype);
	D(a, 'name', { value: n.toLowerCase(), enumerable: true });
	D(a, 'localName', { value: n.toLowerCase(), enumerable: true });
	D(a, 'nodeName', { value: n.toLowerCase() });
	D(a, 'nodeType', { value: 2 });
	D(a, 'value', { value: '', writable: true, enumerable: true });
	D(a, 'namespaceURI', { value: null });
	D(a, 'prefix', { value: null });
	D(a, 'ownerElement', { value: null });
	D(a, 'specified', { value: true });
	return a;
});
docM('createAttributeNS', function (ns, q) { return doc.createAttribute(q); });
docM('createCDATASection', function () {
	throw dex('CDATA sections are not allowed in HTML documents', 'NotSupportedError');
});
docM('createProcessingInstruction', function (t, d) {
	return doc.createComment('?' + t + ' ' + d + '?');
});
docM('getElementsByTagNameNS', function (ns, l) {
	return doc.getElementsByTagName(l);
});
docM('elementsFromPoint', function (x, y) {
	var a = typeof g.__nsHitTest === 'function' ? g.__nsHitTest(+x, +y) : [];
	var r = [], i;
	for (i = 0; i < a.length; i++) r.push(a[i]);
	if (a.length) {
		if (doc.body && r.indexOf(doc.body) < 0) r.push(doc.body);
		if (doc.documentElement && r.indexOf(doc.documentElement) < 0)
			r.push(doc.documentElement);
	}
	return r;
});
docM('elementFromPoint', function (x, y) {
	var vw = g.innerWidth || 0, vh = g.innerHeight || 0;
	if (x < 0 || y < 0 || (vw && x >= vw) || (vh && y >= vh)) return null;
	var a = doc.elementsFromPoint(x, y);
	return a.length ? a[0] : (doc.body || null);
});
docM('caretPositionFromPoint', function () { return null; });
docA('anchors', function () { return doc.querySelectorAll('a[name]'); });
docA('embeds', function () { return doc.querySelectorAll('embed'); });
docA('plugins', function () { return doc.querySelectorAll('embed'); });
docA('applets', function () { return doc.querySelectorAll('applet'); });
docM('clear', function () {});
docM('captureEvents', function () {});
docM('releaseEvents', function () {});
docM('getAnimations', function () { return []; });
docM('moveBefore', function (n, c) {
	if (doc.documentElement) doc.documentElement.insertBefore(n, c);
});
docM('compareDocumentPosition', cdp);
docM('isSameNode', function (o) { return this === o; });
docM('hasAttributes', function () { return false; });
docM('lookupNamespaceURI', function (p) {
	return lookupNS(doc.documentElement, p || null);
});
docM('isDefaultNamespace', function (ns) { return (ns || null) === XHTML; });
docM('lookupPrefix', function () { return null; });
docA('xmlEncoding', function () { return null; });
docA('xmlVersion', function () { return null; });
docA('rootElement', function () { return null; });
docA('timeline', function () { return null; });
docA('fragmentDirective', function () { return {}; });
docA('pictureInPictureEnabled', function () { return false; });
docA('wasDiscarded', function () { return false; });
docA('prerendering', function () { return false; });
/* document.doctype: the binding has no doctype node; a standards-mode
 * page had one, so give it a DocumentType-shaped stand-in */
(function () {
	var dt = null;
	try { if (doc.doctype) return; } catch (e) { return; }
	dt = {};
	D(dt, 'nodeType', { value: 10, enumerable: true });
	D(dt, 'nodeName', { value: 'html', enumerable: true });
	D(dt, 'name', { value: 'html', enumerable: true });
	D(dt, 'publicId', { value: '', enumerable: true });
	D(dt, 'systemId', { value: '', enumerable: true });
	D(dt, 'ownerDocument', { value: doc });
	D(dt, 'parentNode', { get: function () { return doc; } });
	D(dt, 'nextSibling', { get: function () { return doc.documentElement; } });
	D(dt, 'previousSibling', { value: null });
	D(dt, 'childNodes', { value: [] });
	D(dt, 'firstChild', { value: null });
	D(dt, 'textContent', { value: null });
	D(dt, 'nodeValue', { value: null });
	D(dt, '__nsDoctype', { value: true });
	/* decided on use: compatMode is known only once parsing starts */
	try { D(doc, 'doctype', { configurable: true, get: function () {
		return doc.compatMode === 'CSS1Compat' ? dt : null;
	}, set: function () {} }); }
	catch (e) {}
})();

/* ---- Range: the spec's boundary-point algorithms over the live tree
 * (it is not updated by later mutations) ---- */
(function () {
	function Range() {
		if (!(this instanceof Range)) throw new TypeError("Constructor requires 'new'");
		D(this, '_s', { value: [doc, 0], writable: true });
		D(this, '_e', { value: [doc, 0], writable: true });
		/* NetSurf port: live for text changes (lrReplace above) */
		if (typeof WeakRef === 'function' && globalThis.__nsLiveRanges) {
			var L = globalThis.__nsLiveRanges, i;
			if (L.length >= 256)
				for (i = L.length - 1; i >= 0; i--)
					if (!L[i].deref()) L.splice(i, 1);
			L.push(new WeakRef(this));
		}
	}
	var RP = Range.prototype;
	function AbstractRange() { throw new TypeError('Illegal constructor'); }
	function StaticRange(init) {
		if (!(this instanceof StaticRange)) throw new TypeError("Constructor requires 'new'");
		init = init || {};
		var n = [init.startContainer, init.endContainer], i;
		for (i = 0; i < 2; i++)
			if (!n[i] || n[i].nodeType === 10 || n[i].nodeType === 2)
				throw dex('bad container', 'InvalidNodeTypeError');
		D(this, '_s', { value: [init.startContainer, init.startOffset >>> 0] });
		D(this, '_e', { value: [init.endContainer, init.endOffset >>> 0] });
	}
	Object.setPrototypeOf(RP, AbstractRange.prototype);
	StaticRange.prototype = Object.create(AbstractRange.prototype);
	D(StaticRange.prototype, 'constructor', { value: StaticRange, writable: true, configurable: true });
	function ga(o, n, f) { D(o, n, { get: f, set: function () {}, configurable: true }); }
	var AP = AbstractRange.prototype;
	ga(AP, 'startContainer', function () { return this._s[0]; });
	ga(AP, 'startOffset', function () { return this._s[1]; });
	ga(AP, 'endContainer', function () { return this._e[0]; });
	ga(AP, 'endOffset', function () { return this._e[1]; });
	ga(AP, 'collapsed', function () {
		return this._s[0] === this._e[0] && this._s[1] === this._e[1];
	});
	ga(RP, 'commonAncestorContainer', function () {
		var a = this._s[0];
		while (a && !isAnc(a, this._e[0])) a = par(a);
		return a;
	});
	var C = { START_TO_START: 0, START_TO_END: 1, END_TO_END: 2, END_TO_START: 3 };
	Object.keys(C).forEach(function (k) {
		D(Range, k, { value: C[k], enumerable: true });
		D(RP, k, { value: C[k], enumerable: true });
	});
	function m(n, f) { D(RP, n, { value: f, writable: true, configurable: true }); }
	function check(n, o) {
		if (!n || typeof n.nodeType !== 'number') throw new TypeError('not a node');
		if (n.nodeType === 10) throw dex('doctype', 'InvalidNodeTypeError');
		o = o >>> 0;
		if (o > nlen(n)) throw dex('offset out of range', 'IndexSizeError');
		return o;
	}
	m('setStart', function (n, o) {
		o = check(n, o);
		this._s = [n, o];
		if (rootOf(n) !== rootOf(this._e[0]) ||
				cmpBP(n, o, this._e[0], this._e[1]) > 0)
			this._e = [n, o];
	});
	m('setEnd', function (n, o) {
		o = check(n, o);
		this._e = [n, o];
		if (rootOf(n) !== rootOf(this._s[0]) ||
				cmpBP(n, o, this._s[0], this._s[1]) < 0)
			this._s = [n, o];
	});
	function pp(n) {
		var p = par(n);
		if (!p) throw dex('no parent', 'InvalidNodeTypeError');
		return p;
	}
	m('setStartBefore', function (n) { this.setStart(pp(n), idx(n)); });
	m('setStartAfter', function (n) { this.setStart(pp(n), idx(n) + 1); });
	m('setEndBefore', function (n) { this.setEnd(pp(n), idx(n)); });
	m('setEndAfter', function (n) { this.setEnd(pp(n), idx(n) + 1); });
	m('collapse', function (toStart) {
		if (toStart) this._e = this._s.slice();
		else this._s = this._e.slice();
	});
	m('selectNode', function (n) {
		var p = pp(n), i = idx(n);
		this._s = [p, i];
		this._e = [p, i + 1];
	});
	m('selectNodeContents', function (n) {
		if (n.nodeType === 10) throw dex('doctype', 'InvalidNodeTypeError');
		this._s = [n, 0];
		this._e = [n, nlen(n)];
	});
	m('cloneRange', function () {
		var r = new Range();
		r._s = this._s.slice();
		r._e = this._e.slice();
		return r;
	});
	m('detach', function () {});
	m('compareBoundaryPoints', function (how, src) {
		var a, b;
		how = how >>> 0;
		if (how > 3) throw dex('bad how', 'NotSupportedError');
		a = (how === 0 || how === 3) ? this._s : this._e;
		b = (how === 0 || how === 1) ? src._s : src._e;
		if (rootOf(a[0]) !== rootOf(b[0])) throw dex('different trees', 'WrongDocumentError');
		return cmpBP(a[0], a[1], b[0], b[1]);
	});
	m('comparePoint', function (n, o) {
		if (rootOf(n) !== rootOf(this._s[0])) throw dex('different trees', 'WrongDocumentError');
		o = check(n, o);
		if (cmpBP(n, o, this._s[0], this._s[1]) < 0) return -1;
		if (cmpBP(n, o, this._e[0], this._e[1]) > 0) return 1;
		return 0;
	});
	m('isPointInRange', function (n, o) {
		if (rootOf(n) !== rootOf(this._s[0])) return false;
		o = check(n, o);
		return cmpBP(n, o, this._s[0], this._s[1]) >= 0 &&
			cmpBP(n, o, this._e[0], this._e[1]) <= 0;
	});
	m('intersectsNode', function (n) {
		var p, i;
		if (rootOf(n) !== rootOf(this._s[0])) return false;
		p = par(n);
		if (!p) return true;
		i = idx(n);
		return cmpBP(p, i, this._e[0], this._e[1]) < 0 &&
			cmpBP(p, i + 1, this._s[0], this._s[1]) > 0;
	});
	function contained(n, r) {
		return cmpBP(n, 0, r._s[0], r._s[1]) > 0 &&
			cmpBP(n, nlen(n), r._e[0], r._e[1]) < 0;
	}
	/* mode 0 delete, 1 extract, 2 clone */
	function contents(r, mode) {
		var sN = r._s[0], sO = r._s[1], eN = r._e[0], eO = r._e[1];
		var frag = mode ? doc.createDocumentFragment() : null;
		var ca, fpc = null, lpc = null, list = [], c, i, cl, sub, newN, newO, ref;
		if (sN === eN && sO === eO) return frag;
		if (sN === eN && isCD(sN)) {
			if (mode) {
				c = sN.cloneNode(false);
				c.data = String(sN.data).substring(sO, eO);
				frag.appendChild(c);
			}
			if (mode !== 2) sN.data = String(sN.data).slice(0, sO) +
				String(sN.data).slice(eO);
			return frag;
		}
		ca = sN;
		while (!isAnc(ca, eN)) ca = par(ca);
		if (!isAnc(sN, eN)) {
			fpc = sN;
			while (par(fpc) !== ca) fpc = par(fpc);
		}
		if (!isAnc(eN, sN)) {
			lpc = eN;
			while (par(lpc) !== ca) lpc = par(lpc);
		}
		for (c = ca.firstChild; c; c = c.nextSibling)
			if (contained(c, r)) list.push(c);
		if (isAnc(sN, eN)) {
			newN = sN; newO = sO;
		} else {
			ref = sN;
			while (par(ref) && !isAnc(par(ref), eN)) ref = par(ref);
			newN = par(ref); newO = idx(ref) + 1;
		}
		if (fpc && isCD(fpc)) {
			if (mode) {
				c = sN.cloneNode(false);
				c.data = String(sN.data).substring(sO);
				frag.appendChild(c);
			}
			if (mode !== 2) sN.data = String(sN.data).substring(0, sO);
		} else if (fpc) {
			cl = mode ? fpc.cloneNode(false) : null;
			if (mode) frag.appendChild(cl);
			sub = new Range();
			sub._s = [sN, sO]; sub._e = [fpc, nlen(fpc)];
			c = contents(sub, mode);
			if (mode) cl.appendChild(c);
		}
		for (i = 0; i < list.length; i++) {
			if (mode === 2) frag.appendChild(list[i].cloneNode(true));
			else if (mode === 1) frag.appendChild(list[i]);
			else if (list[i].parentNode) list[i].parentNode.removeChild(list[i]);
		}
		if (lpc && isCD(lpc)) {
			if (mode) {
				c = eN.cloneNode(false);
				c.data = String(eN.data).substring(0, eO);
				frag.appendChild(c);
			}
			if (mode !== 2) eN.data = String(eN.data).substring(eO);
		} else if (lpc) {
			cl = mode ? lpc.cloneNode(false) : null;
			if (mode) frag.appendChild(cl);
			sub = new Range();
			sub._s = [lpc, 0]; sub._e = [eN, eO];
			c = contents(sub, mode);
			if (mode) cl.appendChild(c);
		}
		if (mode !== 2) {
			r._s = [newN, newO];
			r._e = [newN, newO];
		}
		return frag;
	}
	m('deleteContents', function () { contents(this, 0); });
	m('extractContents', function () { return contents(this, 1); });
	m('cloneContents', function () { return contents(this, 2); });
	m('insertNode', function (node) {
		var sN = this._s[0], sO = this._s[1], parent, ref, nO, col = this.collapsed;
		if (isCD(sN) && sN.nodeType !== 3) throw dex('bad start', 'HierarchyRequestError');
		if (sN === node) throw dex('inserting the start', 'HierarchyRequestError');
		if (sN.nodeType === 3) {
			parent = sN.parentNode;
			if (!parent) throw dex('no parent', 'HierarchyRequestError');
			ref = sN.splitText(sO);
		} else {
			parent = sN;
			ref = kids(sN)[sO] || null;
		}
		if (ref === node) ref = node.nextSibling;
		if (node.parentNode) node.parentNode.removeChild(node);
		nO = ref ? idx(ref) : nlen(parent);
		nO += node.nodeType === 11 ? nlen(node) : 1;
		parent.insertBefore(node, ref);
		if (col) this._e = [parent, nO];
	});
	m('surroundContents', function (np) {
		var f = this.extractContents();
		while (np.firstChild) np.removeChild(np.firstChild);
		this.insertNode(np);
		np.appendChild(f);
		this.selectNode(np);
	});
	m('toString', function () {
		var sN = this._s[0], sO = this._s[1], eN = this._e[0], eO = this._e[1];
		var s = '', n, stop;
		if (sN === eN && sN.nodeType === 3)
			return String(sN.data).substring(sO, eO);
		if (sN.nodeType === 3) s += String(sN.data).substring(sO);
		/* every text node after the start, up to the end */
		n = sN.nodeType === 3 ? sN : (kids(sN)[sO] || null);
		if (sN.nodeType !== 3 && !n) {
			n = sN;
			while (n && !n.nextSibling) n = par(n);
			n = n ? n.nextSibling : null;
		} else if (sN.nodeType === 3) {
			n = next(sN, null);
		}
		stop = eN.nodeType === 3 ? eN : (kids(eN)[eO] || after(eN));
		while (n && n !== stop) {
			if (n.nodeType === 3) s += n.data;
			n = next(n, null);
		}
		if (eN.nodeType === 3 && eN !== sN) s += String(eN.data).substring(0, eO);
		return s;
	});
	function next(n) {
		if (n.firstChild) return n.firstChild;
		while (n && !n.nextSibling) n = par(n);
		return n ? n.nextSibling : null;
	}
	function after(n) {
		while (n && !n.nextSibling) n = par(n);
		return n ? n.nextSibling : null;
	}
	function rects(r) {
		var out = [], sN = r._s[0], eN = r._e[0], n, stop, el;
		function add(e) {
			if (e && e.nodeType === 1 && e.getBoundingClientRect) {
				var b = e.getBoundingClientRect();
				if (b.width || b.height) out.push(b);
			}
		}
		if (sN === eN) {
			add(sN.nodeType === 1 ? (r.collapsed ? sN : kids(sN)[r._s[1]] || sN) : sN.parentNode);
			return out;
		}
		add(sN.nodeType === 1 ? kids(sN)[r._s[1]] : sN.parentNode);
		n = next(sN);
		stop = eN.nodeType === 3 ? eN : (kids(eN)[r._e[1]] || after(eN));
		while (n && n !== stop) {
			if (n.nodeType === 1 && contained(n, r)) {
				add(n);
				n = after(n);
				continue;
			}
			n = next(n);
		}
		if (eN.nodeType === 3) add(eN.parentNode);
		return out;
	}
	m('getClientRects', function () { return rects(this); });
	m('getBoundingClientRect', function () {
		var a = rects(this), i, l = Infinity, t = Infinity, ri = -Infinity, b = -Infinity;
		if (!a.length) return new g.DOMRect(0, 0, 0, 0);
		for (i = 0; i < a.length; i++) {
			l = Math.min(l, a[i].left); t = Math.min(t, a[i].top);
			ri = Math.max(ri, a[i].right); b = Math.max(b, a[i].bottom);
		}
		return new g.DOMRect(l, t, ri - l, b - t);
	});
	/* scripts in the fragment run when it is inserted, as the spec has it */
	m('createContextualFragment', function (html) {
		var d = doc.createElement('div'), f = doc.createDocumentFragment(), s, i, o, n, a, j;
		d.innerHTML = String(html);
		s = d.querySelectorAll('script');
		for (i = 0; i < s.length; i++) {
			o = s[i];
			n = doc.createElement('script');
			a = o.attributes;
			for (j = 0; a && j < a.length; j++) n.setAttribute(a[j].name, a[j].value);
			n.text = o.textContent;
			o.parentNode.replaceChild(n, o);
		}
		while (d.firstChild) f.appendChild(d.firstChild);
		return f;
	});
	D(g, 'Range', { value: Range, writable: true, configurable: true });
	D(g, 'AbstractRange', { value: AbstractRange, writable: true, configurable: true });
	D(g, 'StaticRange', { value: StaticRange, writable: true, configurable: true });
	D(doc, 'createRange', { value: function () { return new Range(); },
		writable: true, configurable: true });
	if (g.Document) D(g.Document.prototype, 'createRange', { value: doc.createRange,
		writable: true, configurable: true });
	D(g, '__nsRangeCmp', { value: cmpBP });
	/* Selection.containsNode, which was "not worked out" */
	try {
		var sel = g.getSelection && g.getSelection(), SP = sel && proto(sel);
		if (SP && SP !== Object.prototype) D(SP, 'containsNode', { configurable: true,
			writable: true, value: function (n, partial) {
				var r = this.getRangeAt && this.rangeCount ? this.getRangeAt(0) : null;
				if (!r || !n) return false;
				if (partial) return r.intersectsNode(n);
				return cmpBP(n, 0, r._s[0], r._s[1]) >= 0 &&
					cmpBP(n, nlen(n), r._e[0], r._e[1]) <= 0;
			} });
	} catch (e) {}
})();

})();
/* ==== JS phase batch 1, second part: events, the interface objects
 * pages test for (instanceof, typeof X), navigator, window, console,
 * geometry (DOMRect, DOMPoint, DOMMatrix) and HTML element members:
 * forms, select and option, anchors' URL parts, innerText. */
(function () {
var g = globalThis, D = Object.defineProperty, doc = g.document;
if (g.__nsB1b) return;
D(g, '__nsB1b', { value: 1 });
function M(o, n, f) {
	if (o && !(n in o)) D(o, n, { value: f, writable: true, configurable: true });
}
function A(o, n, get, set) {
	if (o && !(n in o)) D(o, n, { get: get, set: set, configurable: true });
}
function AS(o, n, get) {
	if (o && !(n in o)) D(o, n, { get: get, configurable: true,
		set: function (v) { D(this, n, { value: v, writable: true,
			enumerable: true, configurable: true }); } });
}
function K(o, n, v) {
	if (o && !(n in o)) D(o, n, { value: v, enumerable: true });
}
function own(o, n, v) {
	D(o, n, { value: v, writable: true, enumerable: true, configurable: true });
}
function glob(n, v) {
	if (!(n in g)) D(g, n, { value: v, writable: true, configurable: true });
}
function illegal(n) {
	var f = function () { throw new TypeError('Illegal constructor'); };
	D(f, 'name', { value: n });
	return f;
}
/* an interface for an object that already exists: the object gets the
 * prototype (instanceof holds) unless it has one of its own already */
function iface(n, inst, parent) {
	if (n in g) return g[n];
	var C = illegal(n), p = inst ? Object.getPrototypeOf(inst) : null;
	if (p && p !== Object.prototype) {
		C.prototype = p;
	} else if (parent && g[parent]) {
		C.prototype = Object.create(g[parent].prototype);
	}
	D(C.prototype, 'constructor', { value: C, writable: true, configurable: true });
	D(C.prototype, Symbol.toStringTag, { value: n, configurable: true });
	if (inst && Object.getPrototypeOf(inst) === Object.prototype) {
		try { Object.setPrototypeOf(inst, C.prototype); } catch (e) {}
	}
	glob(n, C);
	return C;
}
/* an interface tested by duck typing */
function duck(n, test, parent) {
	if (n in g) return g[n];
	var C = illegal(n);
	if (parent && g[parent]) C.prototype = Object.create(g[parent].prototype);
	D(C.prototype, 'constructor', { value: C, writable: true, configurable: true });
	D(C, Symbol.hasInstance, { value: function (o) {
		if (o === null || (typeof o !== 'object' && typeof o !== 'function')) return false;
		if (C.prototype.isPrototypeOf(o)) return true;
		try { return !!test(o); } catch (e) { return false; }
	} });
	glob(n, C);
	return C;
}

/* ---- events ---- */
var EvP = g.Event && g.Event.prototype;
if (EvP) {
	AS(EvP, 'isTrusted', function () { return false; });
	AS(EvP, 'timeStamp', function () {
		var t = g.performance && performance.now ? performance.now() : Date.now();
		own(this, 'timeStamp', t);
		return t;
	});
	AS(EvP, 'eventPhase', function () { return 0; });
	AS(EvP, 'srcElement', function () { return this.target || null; });
	AS(EvP, 'returnValue', function () { return !this.defaultPrevented; });
	/* the spec Event at the top of this file has all of this */
	if (!g.__nsEvState) (function () {
		var sp = EvP.stopPropagation;
		if (typeof sp === 'function') D(EvP, 'stopPropagation', { writable: true,
			configurable: true, value: function () {
				D(this, '__nsStopped', { value: true, configurable: true });
				return sp.apply(this, arguments);
			} });
		D(EvP, 'cancelBubble', { configurable: true,
			get: function () { return !!this.__nsStopped; },
			set: function (v) { if (v) this.stopPropagation(); } });
		var rv = Object.getOwnPropertyDescriptor(EvP, 'returnValue');
		if (rv && rv.get) D(EvP, 'returnValue', { configurable: true, get: rv.get,
			set: function (v) { if (v === false && this.preventDefault) this.preventDefault(); } });
	})();
	if (!g.__nsEvState) M(EvP, 'initEvent', function (type, b, c) {
		own(this, 'type', String(type));
		own(this, 'bubbles', !!b);
		own(this, 'cancelable', !!c);
	});
}
function mods(o, k) {
	var m = { Shift: 'shiftKey', Control: 'ctrlKey', Alt: 'altKey', Meta: 'metaKey' };
	return m[k] ? !!o[m[k]] : false;
}
if (g.UIEvent) {
	var UP = g.UIEvent.prototype;
	AS(UP, 'which', function () {
		var t = this.type || '';
		if (/^key/.test(t)) return this.keyCode || this.charCode || 0;
		if (typeof this.button === 'number' && /mouse|click|pointer|drag|drop/.test(t))
			return this.button + 1;
		return 0;
	});
	AS(UP, 'detail', function () { return 0; });
	AS(UP, 'view', function () { return null; });
	M(UP, 'initUIEvent', function (type, b, c, view, detail) {
		this.initEvent(type, b, c);
		own(this, 'view', view || null);
		own(this, 'detail', detail | 0);
	});
}
if (g.MouseEvent) {
	var MP = g.MouseEvent.prototype;
	AS(MP, 'x', function () { return this.clientX || 0; });
	AS(MP, 'y', function () { return this.clientY || 0; });
	AS(MP, 'pageX', function () { return (this.clientX || 0) + (g.scrollX || 0); });
	AS(MP, 'pageY', function () { return (this.clientY || 0) + (g.scrollY || 0); });
	function offs(e, k) {
		var t = e.target, r;
		if (!t || t.nodeType !== 1 || !t.getBoundingClientRect) return e[k === 'X' ? 'clientX' : 'clientY'] || 0;
		r = t.getBoundingClientRect();
		return (e[k === 'X' ? 'clientX' : 'clientY'] || 0) - (k === 'X' ? r.left : r.top);
	}
	AS(MP, 'offsetX', function () { return offs(this, 'X'); });
	AS(MP, 'offsetY', function () { return offs(this, 'Y'); });
	AS(MP, 'layerX', function () { return offs(this, 'X'); });
	AS(MP, 'layerY', function () { return offs(this, 'Y'); });
	AS(MP, 'movementX', function () { return 0; });
	AS(MP, 'movementY', function () { return 0; });
	AS(MP, 'buttons', function () {
		if (!/down$/.test(this.type || '')) return 0;
		return [1, 4, 2, 8, 16][this.button | 0] || 0;
	});
	AS(MP, 'relatedTarget', function () { return null; });
	M(MP, 'getModifierState', function (k) { return mods(this, k); });
	M(MP, 'initMouseEvent', function (type, b, c, view, detail, sx, sy, cx, cy,
			ctrl, alt, shift, meta, button, rel) {
		this.initEvent(type, b, c);
		own(this, 'view', view || null);
		own(this, 'detail', detail | 0);
		own(this, 'screenX', sx | 0); own(this, 'screenY', sy | 0);
		own(this, 'clientX', cx | 0); own(this, 'clientY', cy | 0);
		own(this, 'ctrlKey', !!ctrl); own(this, 'altKey', !!alt);
		own(this, 'shiftKey', !!shift); own(this, 'metaKey', !!meta);
		own(this, 'button', button | 0);
		own(this, 'relatedTarget', rel || null);
	});
}
if (g.KeyboardEvent) {
	var KE = g.KeyboardEvent, KP = KE.prototype;
	var KC = { DOM_KEY_LOCATION_STANDARD: 0, DOM_KEY_LOCATION_LEFT: 1,
		DOM_KEY_LOCATION_RIGHT: 2, DOM_KEY_LOCATION_NUMPAD: 3 };
	Object.keys(KC).forEach(function (k) { K(KE, k, KC[k]); K(KP, k, KC[k]); });
	AS(KP, 'charCode', function () {
		var k = this.key;
		return this.type === 'keypress' && typeof k === 'string' && k.length === 1 ?
			k.charCodeAt(0) : 0;
	});
	AS(KP, 'repeat', function () { return false; });
	AS(KP, 'location', function () { return 0; });
	AS(KP, 'isComposing', function () { return false; });
	M(KP, 'getModifierState', function (k) { return mods(this, k); });
	M(KP, 'initKeyboardEvent', function (type, b, c, view, key, loc, ctrl, alt, shift, meta) {
		this.initEvent(type, b, c);
		own(this, 'view', view || null);
		own(this, 'key', key === undefined ? '' : String(key));
		own(this, 'location', loc | 0);
		own(this, 'ctrlKey', !!ctrl); own(this, 'altKey', !!alt);
		own(this, 'shiftKey', !!shift); own(this, 'metaKey', !!meta);
	});
}
if (g.PointerEvent) {
	var PP = g.PointerEvent.prototype;
	AS(PP, 'pointerId', function () { return 1; });
	AS(PP, 'width', function () { return 1; });
	AS(PP, 'height', function () { return 1; });
	AS(PP, 'pressure', function () { return this.buttons ? 0.5 : 0; });
	AS(PP, 'tangentialPressure', function () { return 0; });
	AS(PP, 'tiltX', function () { return 0; });
	AS(PP, 'tiltY', function () { return 0; });
	AS(PP, 'twist', function () { return 0; });
	AS(PP, 'altitudeAngle', function () { return Math.PI / 2; });
	AS(PP, 'azimuthAngle', function () { return 0; });
	AS(PP, 'pointerType', function () { return 'mouse'; });
	AS(PP, 'isPrimary', function () { return true; });
	AS(PP, 'persistentDeviceId', function () { return 0; });
	M(PP, 'getCoalescedEvents', function () { return [this]; });
	M(PP, 'getPredictedEvents', function () { return []; });
}
if (g.CustomEvent) {
	AS(g.CustomEvent.prototype, 'detail', function () { return null; });
	M(g.CustomEvent.prototype, 'initCustomEvent', function (type, b, c, d) {
		this.initEvent(type, b, c);
		own(this, 'detail', d === undefined ? null : d);
	});
}
/* event interfaces: new X(type, init) is the parent's event with the
 * extra fields from init, and X's prototype */
/* an init member converted as its IDL type is, judged by the default */
function conv(d, v) {
	if (typeof d === 'boolean') return !!v;
	if (typeof d === 'number') return Number(v);
	if (typeof d === 'string') return String(v);
	return v;
}
function evClass(n, parent, fields) {
	if (n in g) return;
	var P = g[parent] || g.Event;
	if (typeof P !== 'function') return;
	var C = function (type, init) {
		if (!new.target) throw new TypeError("Constructor requires 'new'");
		if (arguments.length < 1) throw new TypeError('type is required');
		var e = new P(type, init), k;
		init = init || {};
		for (k in fields)
			own(e, k, (init[k] !== undefined) ? conv(fields[k], init[k]) : fields[k]);
		Object.setPrototypeOf(e, new.target.prototype);
		return e;
	};
	D(C, 'name', { value: n });
	C.prototype = Object.create(P.prototype);
	D(C.prototype, 'constructor', { value: C, writable: true, configurable: true });
	Object.setPrototypeOf(C, P);
	for (var k in fields) AS(C.prototype, k, (function (v) {
		return function () { return v; };
	})(fields[k]));
	glob(n, C);
}
evClass('ProgressEvent', 'Event', { lengthComputable: false, loaded: 0, total: 0 });
evClass('PopStateEvent', 'Event', { state: null, hasUAVisualTransition: false });
evClass('HashChangeEvent', 'Event', { oldURL: '', newURL: '' });
evClass('ErrorEvent', 'Event', { message: '', filename: '', lineno: 0, colno: 0, error: null });
evClass('PromiseRejectionEvent', 'Event', { promise: null, reason: undefined });
/* unhandledrejection (port): longboard_qjs.c calls this when the microtask
 * queue has drained and a rejection still has no handler */
D(g, '__nsFireRejection', { configurable: true, writable: true,
	value: function (p, r, handled) {
		/* handled: a handler came after unhandledrejection fired */
		var e, type = handled ? 'rejectionhandled' : 'unhandledrejection';
		try {
			e = new g.PromiseRejectionEvent(type,
				{ cancelable: !handled, promise: p, reason: r });
		} catch (x) {
			e = new g.Event(type, { cancelable: !handled });
			e.promise = p;
			e.reason = r;
		}
		g.dispatchEvent(e);
	} });
evClass('TransitionEvent', 'Event', { propertyName: '', elapsedTime: 0, pseudoElement: '' });
evClass('AnimationEvent', 'Event', { animationName: '', elapsedTime: 0, pseudoElement: '' });
evClass('SubmitEvent', 'Event', { submitter: null });
evClass('StorageEvent', 'Event', { key: null, oldValue: null, newValue: null, url: '', storageArea: null });
evClass('PageTransitionEvent', 'Event', { persisted: false });
evClass('BeforeUnloadEvent', 'Event', {});
evClass('FormDataEvent', 'Event', { formData: null });
evClass('ToggleEvent', 'Event', { oldState: '', newState: '', source: null });
evClass('MediaQueryListEvent', 'Event', { media: '', matches: false });
evClass('TrackEvent', 'Event', { track: null });
evClass('CompositionEvent', 'UIEvent', { data: '' });
evClass('WheelEvent', 'MouseEvent', { deltaX: 0, deltaY: 0, deltaZ: 0, deltaMode: 0 });
if (g.WheelEvent) ['DOM_DELTA_PIXEL', 'DOM_DELTA_LINE', 'DOM_DELTA_PAGE'].forEach(function (k, i) {
	K(g.WheelEvent, k, i); K(g.WheelEvent.prototype, k, i);
});
if (g.CompositionEvent) M(g.CompositionEvent.prototype, 'initCompositionEvent',
	function (type, b, c, view, data) {
		this.initEvent(type, b, c);
		own(this, 'data', data === undefined ? '' : String(data));
	});

/* ---- interface objects for things that exist ---- */
iface('Navigator', g.navigator);
iface('Location', g.location);
iface('Screen', g.screen);
iface('History', g.history);
iface('Performance', g.performance);
(function () {
	var ss = [];
	try { if (g.localStorage) ss.push(g.localStorage); } catch (e) {}
	try { if (g.sessionStorage) ss.push(g.sessionStorage); } catch (e) {}
	duck('Storage', function (o) { return ss.indexOf(o) >= 0; });
})();
duck('DocumentType', function (o) { return o.nodeType === 10; }, 'Node');
duck('ProcessingInstruction', function (o) { return o.nodeType === 7; }, 'CharacterData');
duck('CDATASection', function (o) { return o.nodeType === 4; }, 'Text');
duck('DOMImplementation', function (o) { return o === doc.implementation; });
duck('DOMStringMap', function (o) { return !!(doc.body && o === doc.body.dataset) ||
	(o && typeof o === 'object' && o.__nsDataset === true); });
duck('DOMStringList', function (o) { return Array.isArray(o) && typeof o.contains === 'function'; });
duck('IntersectionObserverEntry', function (o) { return 'isIntersecting' in o && 'intersectionRatio' in o; });
duck('ResizeObserverEntry', function (o) { return 'contentRect' in o && 'target' in o; });
duck('ResizeObserverSize', function (o) { return 'inlineSize' in o && 'blockSize' in o; });
duck('MutationRecord', function (o) { return 'addedNodes' in o && 'removedNodes' in o; });
duck('PerformanceEntry', function (o) { return 'entryType' in o && 'startTime' in o; });
duck('PerformanceMark', function (o) { return o.entryType === 'mark'; }, 'PerformanceEntry');
duck('PerformanceMeasure', function (o) { return o.entryType === 'measure'; }, 'PerformanceEntry');
duck('PerformanceResourceTiming', function (o) { return o.entryType === 'resource'; }, 'PerformanceEntry');
duck('PerformanceNavigationTiming', function (o) { return o.entryType === 'navigation'; }, 'PerformanceResourceTiming');
duck('PerformancePaintTiming', function (o) { return o.entryType === 'paint'; }, 'PerformanceEntry');
duck('PerformanceTiming', function (o) { return g.performance && o === performance.timing; });
duck('PerformanceNavigation', function (o) { return g.performance && o === performance.navigation; });
duck('IdleDeadline', function (o) { return typeof o.timeRemaining === 'function'; });
duck('TimeRanges', function (o) { return typeof o.start === 'function' && typeof o.end === 'function' && 'length' in o; });
duck('MediaError', function (o) { return 'code' in o && 'message' in o && o.MEDIA_ERR_NETWORK === 2; });
duck('HTMLFormControlsCollection', function (o) { return o && o.__nsFCC === true; }, 'HTMLCollection');
duck('HTMLOptionsCollection', function (o) { return o && o.__nsOC === true; }, 'HTMLCollection');
duck('RadioNodeList', function (o) { return o && o.__nsRNL === true; }, 'NodeList');
duck('DOMRectList', function (o) { return o && o.__nsRL === true; });
/* HTML element interfaces the tag table points at; elements made before
 * this ran keep the generic prototype */
(function () {
	var P = Object.getPrototypeOf(g.HTMLDivElement.prototype), names = ['HTMLHeadingElement',
		'HTMLTableSectionElement', 'HTMLOptGroupElement', 'HTMLModElement',
		'HTMLQuoteElement', 'HTMLFrameSetElement', 'HTMLFrameElement',
		'HTMLAreaElement', 'HTMLBaseElement', 'HTMLEmbedElement',
		'HTMLLegendElement', 'HTMLMapElement', 'HTMLObjectElement',
		'HTMLTableCaptionElement', 'HTMLTableColElement', 'HTMLTitleElement',
		'HTMLParamElement', 'HTMLFontElement', 'HTMLDirectoryElement',
		'HTMLMarqueeElement', 'HTMLUnknownElement', 'HTMLHtmlElement',
		'HTMLHeadElement', 'HTMLBodyElement', 'HTMLDataElement', 'HTMLTimeElement',
		'HTMLMenuElement', 'HTMLDialogElement', 'HTMLDetailsElement'], i, C;
	for (i = 0; i < names.length; i++) {
		C = g[names[i]];
		if (typeof C !== 'function') {
			C = illegal(names[i]);
			glob(names[i], C);
		}
		if (C.prototype && Object.getPrototypeOf(C.prototype) !== P &&
				C.prototype !== P && !P.isPrototypeOf(C.prototype))
			Object.setPrototypeOf(C.prototype, P);
	}
})();

/* ---- geometry: DOMRect, DOMPoint, DOMQuad, DOMMatrix ---- */
(function () {
	function RO(x, y, w, h) {
		if (!(this instanceof RO)) throw new TypeError("Constructor requires 'new'");
		own(this, '_x', +x || 0); own(this, '_y', +y || 0);
		own(this, '_w', +w || 0); own(this, '_h', +h || 0);
	}
	function R(x, y, w, h) {
		if (!(this instanceof R)) throw new TypeError("Constructor requires 'new'");
		RO.call(this, x, y, w, h);
	}
	R.prototype = Object.create(RO.prototype);
	Object.setPrototypeOf(R, RO);
	function gs(p, n, k, w) {
		D(p, n, { configurable: true, enumerable: true,
			get: function () { return this[k] !== undefined ? this[k] : 0; },
			set: w ? function (v) { this[k] = +v; } : function () {} });
	}
	['x', 'y', 'width', 'height'].forEach(function (n, i) {
		var k = ['_x', '_y', '_w', '_h'][i];
		gs(RO.prototype, n, k, false);
		gs(R.prototype, n, k, true);
	});
	function der(n, f) { D(RO.prototype, n, { configurable: true, enumerable: true, get: f }); }
	der('left', function () { return Math.min(this.x, this.x + this.width); });
	der('right', function () { return Math.max(this.x, this.x + this.width); });
	der('top', function () { return Math.min(this.y, this.y + this.height); });
	der('bottom', function () { return Math.max(this.y, this.y + this.height); });
	RO.prototype.toJSON = function () {
		return { x: this.x, y: this.y, width: this.width, height: this.height,
			top: this.top, right: this.right, bottom: this.bottom, left: this.left };
	};
	RO.fromRect = function (o) { o = o || {}; return new RO(o.x, o.y, o.width, o.height); };
	R.fromRect = function (o) { o = o || {}; return new R(o.x, o.y, o.width, o.height); };
	D(RO.prototype, 'constructor', { value: RO, writable: true, configurable: true });
	D(R.prototype, 'constructor', { value: R, writable: true, configurable: true });
	D(RO, 'name', { value: 'DOMRectReadOnly' });
	D(R, 'name', { value: 'DOMRect' });
	glob('DOMRectReadOnly', RO);
	glob('DOMRect', R);

	function PO(x, y, z, w) {
		if (!(this instanceof PO)) throw new TypeError("Constructor requires 'new'");
		own(this, '_x', +x || 0); own(this, '_y', +y || 0);
		own(this, '_z', +z || 0); own(this, '_w', w === undefined ? 1 : +w);
	}
	function Pt(x, y, z, w) {
		if (!(this instanceof Pt)) throw new TypeError("Constructor requires 'new'");
		PO.call(this, x, y, z, w);
	}
	Pt.prototype = Object.create(PO.prototype);
	Object.setPrototypeOf(Pt, PO);
	['x', 'y', 'z', 'w'].forEach(function (n) {
		gs(PO.prototype, n, '_' + n, false);
		gs(Pt.prototype, n, '_' + n, true);
	});
	PO.fromPoint = function (o) { o = o || {}; return new PO(o.x, o.y, o.z, o.w); };
	Pt.fromPoint = function (o) { o = o || {}; return new Pt(o.x, o.y, o.z, o.w); };
	PO.prototype.toJSON = function () { return { x: this.x, y: this.y, z: this.z, w: this.w }; };
	PO.prototype.matrixTransform = function (m) {
		return (m instanceof MRO ? m : new MRO(m)).transformPoint(this);
	};
	D(PO.prototype, 'constructor', { value: PO, writable: true, configurable: true });
	D(Pt.prototype, 'constructor', { value: Pt, writable: true, configurable: true });
	D(PO, 'name', { value: 'DOMPointReadOnly' });
	D(Pt, 'name', { value: 'DOMPoint' });
	glob('DOMPointReadOnly', PO);
	glob('DOMPoint', Pt);

	function Q(a, b, c, d) {
		if (!(this instanceof Q)) throw new TypeError("Constructor requires 'new'");
		own(this, 'p1', Pt.fromPoint(a)); own(this, 'p2', Pt.fromPoint(b));
		own(this, 'p3', Pt.fromPoint(c)); own(this, 'p4', Pt.fromPoint(d));
	}
	Q.fromRect = function (r) {
		r = r || {};
		var x = r.x || 0, y = r.y || 0, w = r.width || 0, h = r.height || 0;
		return new Q({ x: x, y: y }, { x: x + w, y: y }, { x: x + w, y: y + h }, { x: x, y: y + h });
	};
	Q.fromQuad = function (q) { q = q || {}; return new Q(q.p1, q.p2, q.p3, q.p4); };
	Q.prototype.getBounds = function () {
		var xs = [this.p1.x, this.p2.x, this.p3.x, this.p4.x],
			ys = [this.p1.y, this.p2.y, this.p3.y, this.p4.y];
		var l = Math.min.apply(0, xs), t = Math.min.apply(0, ys);
		return new R(l, t, Math.max.apply(0, xs) - l, Math.max.apply(0, ys) - t);
	};
	Q.prototype.toJSON = function () { return { p1: this.p1, p2: this.p2, p3: this.p3, p4: this.p4 }; };
	D(Q, 'name', { value: 'DOMQuad' });
	glob('DOMQuad', Q);

	/* DOMMatrix: m[0..15] column-major, m11 m12 m13 m14 m21 ... */
	var MN = ['m11', 'm12', 'm13', 'm14', 'm21', 'm22', 'm23', 'm24',
		'm31', 'm32', 'm33', 'm34', 'm41', 'm42', 'm43', 'm44'];
	function ident() { return [1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1, 0, 0, 0, 0, 1]; }
	function mul(a, b) {	/* a * b */
		var r = new Array(16), i, j, k, s;
		for (i = 0; i < 4; i++)
			for (j = 0; j < 4; j++) {
				s = 0;
				for (k = 0; k < 4; k++) s += a[k * 4 + j] * b[i * 4 + k];
				r[i * 4 + j] = s;
			}
		return r;
	}
	function from6(a) {
		return [a[0], a[1], 0, 0, a[2], a[3], 0, 0, 0, 0, 1, 0, a[4], a[5], 0, 1];
	}
	function ang(s) {
		var m = /^(-?[\d.e+-]+)(deg|rad|turn|grad)?$/.exec(s.trim()), v;
		if (!m) throw new SyntaxError('bad angle ' + s);
		v = parseFloat(m[1]);
		switch (m[2]) {
		case 'rad': return v * 180 / Math.PI;
		case 'turn': return v * 360;
		case 'grad': return v * 0.9;
		}
		return v;
	}
	function px(s) { return parseFloat(s) || 0; }
	/* a CSS transform list, as getComputedStyle or style.transform gives */
	function parse(str) {
		var m = ident(), re = /([a-zA-Z0-9]+)\(([^)]*)\)/g, f, a, t, is2D = true;
		str = String(str).trim();
		if (str === '' || str === 'none') return { m: m, is2D: true };
		while ((f = re.exec(str))) {
			a = f[2].split(/\s*,\s*|\s+/).filter(function (x) { return x !== ''; });
			t = null;
			switch (f[1]) {
			case 'matrix': t = from6(a.map(Number)); break;
			case 'matrix3d': t = a.map(Number); is2D = false; break;
			case 'translate': t = from6([1, 0, 0, 1, px(a[0]), px(a[1] || 0)]); break;
			case 'translateX': t = from6([1, 0, 0, 1, px(a[0]), 0]); break;
			case 'translateY': t = from6([1, 0, 0, 1, 0, px(a[0])]); break;
			case 'translate3d':
				t = ident(); t[12] = px(a[0]); t[13] = px(a[1]); t[14] = px(a[2]);
				if (px(a[2])) is2D = false;
				break;
			case 'translateZ':
				t = ident(); t[14] = px(a[0]); is2D = false; break;
			case 'scale':
				t = from6([+a[0], 0, 0, a.length > 1 ? +a[1] : +a[0], 0, 0]); break;
			case 'scaleX': t = from6([+a[0], 0, 0, 1, 0, 0]); break;
			case 'scaleY': t = from6([1, 0, 0, +a[0], 0, 0]); break;
			case 'rotate': case 'rotateZ':
				t = rot(0, 0, 1, ang(a[0])); break;
			case 'skewX':
				t = from6([1, 0, Math.tan(ang(a[0]) * Math.PI / 180), 1, 0, 0]); break;
			case 'skewY':
				t = from6([1, Math.tan(ang(a[0]) * Math.PI / 180), 0, 1, 0, 0]); break;
			case 'skew':
				t = from6([1, Math.tan(ang(a[1] || '0') * Math.PI / 180),
					Math.tan(ang(a[0]) * Math.PI / 180), 1, 0, 0]); break;
			default:
				throw new SyntaxError('Failed to parse ' + str);
			}
			m = mul(m, t);
		}
		return { m: m, is2D: is2D };
	}
	function rot(x, y, z, deg) {
		var l = Math.sqrt(x * x + y * y + z * z), r = deg * Math.PI / 180,
			s = Math.sin(r), c = Math.cos(r), t = 1 - c;
		if (!l) return ident();
		x /= l; y /= l; z /= l;
		return [t * x * x + c, t * x * y + s * z, t * x * z - s * y, 0,
			t * x * y - s * z, t * y * y + c, t * y * z + s * x, 0,
			t * x * z + s * y, t * y * z - s * x, t * z * z + c, 0, 0, 0, 0, 1];
	}
	function MRO(init) {
		if (!(this instanceof MRO)) throw new TypeError("Constructor requires 'new'");
		var m = ident(), two = true, p;
		if (typeof init === 'string') {
			p = parse(init);
			m = p.m; two = p.is2D;
		} else if (init && init.length === 6) {
			m = from6(Array.prototype.map.call(init, Number));
		} else if (init && init.length === 16) {
			m = Array.prototype.map.call(init, Number);
			two = false;
		} else if (init !== undefined && init !== null && !(init && init.length === 0)) {
			throw new TypeError('DOMMatrix: bad argument');
		}
		D(this, '_m', { value: m, writable: true });
		D(this, '_2', { value: two, writable: true });
	}
	function Mx(init) {
		if (!(this instanceof Mx)) throw new TypeError("Constructor requires 'new'");
		MRO.call(this, init);
	}
	Mx.prototype = Object.create(MRO.prototype);
	Object.setPrototypeOf(Mx, MRO);
	MN.forEach(function (n, i) {
		D(MRO.prototype, n, { configurable: true, enumerable: true,
			get: function () { return this._m[i]; } });
		D(Mx.prototype, n, { configurable: true, enumerable: true,
			get: function () { return this._m[i]; },
			set: function (v) {
				this._m[i] = +v;
				if ([2, 3, 6, 7, 8, 9, 11, 14].indexOf(i) >= 0 && +v !== 0) this._2 = false;
				if ((i === 10 || i === 15) && +v !== 1) this._2 = false;
			} });
	});
	[['a', 0], ['b', 1], ['c', 4], ['d', 5], ['e', 12], ['f', 13]].forEach(function (p) {
		D(MRO.prototype, p[0], { configurable: true, enumerable: true,
			get: function () { return this._m[p[1]]; } });
		D(Mx.prototype, p[0], { configurable: true, enumerable: true,
			get: function () { return this._m[p[1]]; },
			set: function (v) { this._m[p[1]] = +v; } });
	});
	D(MRO.prototype, 'is2D', { configurable: true, get: function () { return this._2; } });
	D(MRO.prototype, 'isIdentity', { configurable: true, get: function () {
		var i = ident(), j;
		for (j = 0; j < 16; j++) if (this._m[j] !== i[j]) return false;
		return true;
	} });
	function mk(C, m, two) {
		var r = Object.create(C.prototype);
		D(r, '_m', { value: m, writable: true });
		D(r, '_2', { value: two, writable: true });
		return r;
	}
	function inv(a) {
		var r = new Array(16), det, i;
		r[0] = a[5]*a[10]*a[15]-a[5]*a[11]*a[14]-a[9]*a[6]*a[15]+a[9]*a[7]*a[14]+a[13]*a[6]*a[11]-a[13]*a[7]*a[10];
		r[4] = -a[4]*a[10]*a[15]+a[4]*a[11]*a[14]+a[8]*a[6]*a[15]-a[8]*a[7]*a[14]-a[12]*a[6]*a[11]+a[12]*a[7]*a[10];
		r[8] = a[4]*a[9]*a[15]-a[4]*a[11]*a[13]-a[8]*a[5]*a[15]+a[8]*a[7]*a[13]+a[12]*a[5]*a[11]-a[12]*a[7]*a[9];
		r[12] = -a[4]*a[9]*a[14]+a[4]*a[10]*a[13]+a[8]*a[5]*a[14]-a[8]*a[6]*a[13]-a[12]*a[5]*a[10]+a[12]*a[6]*a[9];
		r[1] = -a[1]*a[10]*a[15]+a[1]*a[11]*a[14]+a[9]*a[2]*a[15]-a[9]*a[3]*a[14]-a[13]*a[2]*a[11]+a[13]*a[3]*a[10];
		r[5] = a[0]*a[10]*a[15]-a[0]*a[11]*a[14]-a[8]*a[2]*a[15]+a[8]*a[3]*a[14]+a[12]*a[2]*a[11]-a[12]*a[3]*a[10];
		r[9] = -a[0]*a[9]*a[15]+a[0]*a[11]*a[13]+a[8]*a[1]*a[15]-a[8]*a[3]*a[13]-a[12]*a[1]*a[11]+a[12]*a[3]*a[9];
		r[13] = a[0]*a[9]*a[14]-a[0]*a[10]*a[13]-a[8]*a[1]*a[14]+a[8]*a[2]*a[13]+a[12]*a[1]*a[10]-a[12]*a[2]*a[9];
		r[2] = a[1]*a[6]*a[15]-a[1]*a[7]*a[14]-a[5]*a[2]*a[15]+a[5]*a[3]*a[14]+a[13]*a[2]*a[7]-a[13]*a[3]*a[6];
		r[6] = -a[0]*a[6]*a[15]+a[0]*a[7]*a[14]+a[4]*a[2]*a[15]-a[4]*a[3]*a[14]-a[12]*a[2]*a[7]+a[12]*a[3]*a[6];
		r[10] = a[0]*a[5]*a[15]-a[0]*a[7]*a[13]-a[4]*a[1]*a[15]+a[4]*a[3]*a[13]+a[12]*a[1]*a[7]-a[12]*a[3]*a[5];
		r[14] = -a[0]*a[5]*a[14]+a[0]*a[6]*a[13]+a[4]*a[1]*a[14]-a[4]*a[2]*a[13]-a[12]*a[1]*a[6]+a[12]*a[2]*a[5];
		r[3] = -a[1]*a[6]*a[11]+a[1]*a[7]*a[10]+a[5]*a[2]*a[11]-a[5]*a[3]*a[10]-a[9]*a[2]*a[7]+a[9]*a[3]*a[6];
		r[7] = a[0]*a[6]*a[11]-a[0]*a[7]*a[10]-a[4]*a[2]*a[11]+a[4]*a[3]*a[10]+a[8]*a[2]*a[7]-a[8]*a[3]*a[6];
		r[11] = -a[0]*a[5]*a[11]+a[0]*a[7]*a[9]+a[4]*a[1]*a[11]-a[4]*a[3]*a[9]-a[8]*a[1]*a[7]+a[8]*a[3]*a[5];
		r[15] = a[0]*a[5]*a[10]-a[0]*a[6]*a[9]-a[4]*a[1]*a[10]+a[4]*a[2]*a[9]+a[8]*a[1]*a[6]-a[8]*a[2]*a[5];
		det = a[0] * r[0] + a[1] * r[4] + a[2] * r[8] + a[3] * r[12];
		if (!det) return null;
		for (i = 0; i < 16; i++) r[i] /= det;
		return r;
	}
	var MP = MRO.prototype;
	function op(n, f) {
		/* the read-only form returns a new DOMMatrix; Mx's ...Self edits */
		MP[n] = function () { var c = mk(Mx, this._m.slice(), this._2); f.apply(c, arguments); return c; };
		Mx.prototype[n + 'Self'] = function () { f.apply(this, arguments); return this; };
	}
	op('multiply', function (o) {
		o = o instanceof MRO ? o : new MRO(o);
		this._m = mul(this._m, o._m); this._2 = this._2 && o._2;
	});
	Mx.prototype.preMultiplySelf = function (o) {
		o = o instanceof MRO ? o : new MRO(o);
		this._m = mul(o._m, this._m); this._2 = this._2 && o._2;
		return this;
	};
	op('translate', function (x, y, z) {
		var t = ident(); t[12] = +x || 0; t[13] = +y || 0; t[14] = +z || 0;
		this._m = mul(this._m, t);
		if (z) this._2 = false;
	});
	op('scale', function (sx, sy, sz, ox, oy, oz) {
		if (sx === undefined) sx = 1;
		if (sy === undefined) sy = sx;
		if (sz === undefined) sz = 1;
		ox = +ox || 0; oy = +oy || 0; oz = +oz || 0;
		var t = ident();
		t[0] = +sx; t[5] = +sy; t[10] = +sz;
		this._m = mul(mul(mul(this._m, [1,0,0,0,0,1,0,0,0,0,1,0,ox,oy,oz,1]), t),
			[1,0,0,0,0,1,0,0,0,0,1,0,-ox,-oy,-oz,1]);
		if (sz !== 1 || oz) this._2 = false;
	});
	op('scaleNonUniform', function (sx, sy) {
		var t = ident(); t[0] = sx === undefined ? 1 : +sx; t[5] = sy === undefined ? 1 : +sy;
		this._m = mul(this._m, t);
	});
	op('rotate', function (rx, ry, rz) {
		if (ry === undefined && rz === undefined) { rz = rx; rx = 0; ry = 0; }
		rx = +rx || 0; ry = +ry || 0; rz = +rz || 0;
		if (rx || ry) this._2 = false;
		this._m = mul(this._m, rot(0, 0, 1, rz));
		this._m = mul(this._m, rot(0, 1, 0, ry));
		this._m = mul(this._m, rot(1, 0, 0, rx));
	});
	op('rotateAxisAngle', function (x, y, z, a) {
		this._m = mul(this._m, rot(+x || 0, +y || 0, +z || 0, +a || 0));
		if (x || y) this._2 = false;
	});
	op('skewX', function (a) {
		this._m = mul(this._m, from6([1, 0, Math.tan((+a || 0) * Math.PI / 180), 1, 0, 0]));
	});
	op('skewY', function (a) {
		this._m = mul(this._m, from6([1, Math.tan((+a || 0) * Math.PI / 180), 0, 1, 0, 0]));
	});
	op('invert', function () {
		var r = inv(this._m);
		if (!r) { this._m = this._m.map(function () { return NaN; }); this._2 = false; }
		else this._m = r;
	});
	MP.inverse = MP.invert;
	delete MP.invert;
	MP.flipX = function () { return this.multiply([-1, 0, 0, 1, 0, 0]); };
	MP.flipY = function () { return this.multiply([1, 0, 0, -1, 0, 0]); };
	MP.transformPoint = function (p) {
		p = p || {};
		var x = p.x || 0, y = p.y || 0, z = p.z || 0, w = p.w === undefined ? 1 : p.w, m = this._m;
		return new Pt(m[0] * x + m[4] * y + m[8] * z + m[12] * w,
			m[1] * x + m[5] * y + m[9] * z + m[13] * w,
			m[2] * x + m[6] * y + m[10] * z + m[14] * w,
			m[3] * x + m[7] * y + m[11] * z + m[15] * w);
	};
	MP.toFloat32Array = function () { return new Float32Array(this._m); };
	MP.toFloat64Array = function () { return new Float64Array(this._m); };
	MP.toJSON = function () {
		var o = {}, me = this;
		MN.forEach(function (n) { o[n] = me[n]; });
		['a', 'b', 'c', 'd', 'e', 'f'].forEach(function (n) { o[n] = me[n]; });
		o.is2D = this.is2D; o.isIdentity = this.isIdentity;
		return o;
	};
	MP.toString = function () {
		var m = this._m;
		if (this._2) return 'matrix(' + [m[0], m[1], m[4], m[5], m[12], m[13]].join(', ') + ')';
		return 'matrix3d(' + m.join(', ') + ')';
	};
	Mx.prototype.setMatrixValue = function (s) {
		var p = parse(s);
		this._m = p.m; this._2 = p.is2D;
		return this;
	};
	function fromM(C, o) {
		if (o instanceof MRO) return mk(C, o._m.slice(), o._2);
		o = o || {};
		var m = ident();
		m[0] = o.m11 !== undefined ? o.m11 : (o.a !== undefined ? o.a : 1);
		m[1] = o.m12 !== undefined ? o.m12 : (o.b || 0);
		m[4] = o.m21 !== undefined ? o.m21 : (o.c || 0);
		m[5] = o.m22 !== undefined ? o.m22 : (o.d !== undefined ? o.d : 1);
		m[12] = o.m41 !== undefined ? o.m41 : (o.e || 0);
		m[13] = o.m42 !== undefined ? o.m42 : (o.f || 0);
		['m13', 'm14', 'm23', 'm24', 'm31', 'm32', 'm33', 'm34', 'm43', 'm44'].forEach(function (n) {
			if (o[n] !== undefined) m[MN.indexOf(n)] = +o[n];
		});
		return mk(C, m, o.is2D !== undefined ? !!o.is2D : true);
	}
	MRO.fromMatrix = function (o) { return fromM(MRO, o); };
	Mx.fromMatrix = function (o) { return fromM(Mx, o); };
	MRO.fromFloat32Array = Mx.fromFloat32Array = function (a) { return new this(Array.prototype.slice.call(a)); };
	MRO.fromFloat64Array = Mx.fromFloat64Array = MRO.fromFloat32Array;
	D(MRO.prototype, 'constructor', { value: MRO, writable: true, configurable: true });
	D(Mx.prototype, 'constructor', { value: Mx, writable: true, configurable: true });
	D(MRO, 'name', { value: 'DOMMatrixReadOnly' });
	D(Mx, 'name', { value: 'DOMMatrix' });
	glob('DOMMatrixReadOnly', MRO);
	glob('DOMMatrix', Mx);
	glob('WebKitCSSMatrix', g.DOMMatrix);
	glob('SVGMatrix', g.DOMMatrix);

	/* the rects the native code makes are DOMRects now */
	var HP = g.HTMLElement && g.HTMLElement.prototype;
	function wrapRect(o, n) {
		var f = o && o[n];
		if (typeof f !== 'function' || f.__nsRect) return;
		var w = function () {
			var r = f.apply(this, arguments);
			if (r && typeof r === 'object' && !(r instanceof RO)) {
				try { Object.setPrototypeOf(r, R.prototype); } catch (e) {}
			}
			return r;
		};
		D(w, '__nsRect', { value: true });
		D(o, n, { value: w, writable: true, configurable: true });
	}
	function wrapRects(o, n) {
		var f = o && o[n];
		if (typeof f !== 'function' || f.__nsRect) return;
		var w = function () {
			var a = f.apply(this, arguments), r = [], i;
			for (i = 0; a && i < a.length; i++) {
				if (a[i] && typeof a[i] === 'object' && !(a[i] instanceof RO))
					try { Object.setPrototypeOf(a[i], R.prototype); } catch (e) {}
				r.push(a[i]);
			}
			D(r, 'item', { value: function (i) { return this[i] || null; } });
			D(r, '__nsRL', { value: true });
			return r;
		};
		D(w, '__nsRect', { value: true });
		D(o, n, { value: w, writable: true, configurable: true });
	}
	wrapRect(HP, 'getBoundingClientRect');
	wrapRects(HP, 'getClientRects');
	wrapRects(g.Range && g.Range.prototype, 'getClientRects');
})();

/* ---- navigator ---- */
(function () {
	var n = g.navigator;
	if (!n) return;
	function arr(name, itemName) {
		var C = g[name] || illegal(name), a;
		glob(name, C);
		if (itemName) glob(itemName, g[itemName] || illegal(itemName));
		a = Object.create(C.prototype);
		D(a, 'length', { value: 0, enumerable: true });
		D(C.prototype, 'item', { value: function () { return null; }, configurable: true });
		D(C.prototype, 'namedItem', { value: function () { return null; }, configurable: true });
		D(C.prototype, Symbol.iterator, { value: function () { return [][Symbol.iterator](); },
			configurable: true });
		return a;
	}
	var plugins = arr('PluginArray', 'Plugin'), mimes = arr('MimeTypeArray', 'MimeType');
	D(g.PluginArray.prototype, 'refresh', { value: function () {}, configurable: true });
	function nv(k, v) { if (!(k in n)) D(n, k, { value: v, enumerable: true, configurable: true }); }
	function na(k, f) { if (!(k in n)) D(n, k, { get: f, enumerable: true, configurable: true }); }
	nv('plugins', plugins);
	nv('mimeTypes', mimes);
	nv('pdfViewerEnabled', false);
	nv('webdriver', false);
	nv('maxTouchPoints', 0);
	nv('userActivation', { hasBeenActive: false, isActive: false });
	nv('registerProtocolHandler', function () {});
	nv('unregisterProtocolHandler', function () {});
	nv('getGamepads', function () { return []; });
	na('appCodeName', function () { return 'Mozilla'; });
	nv('product', 'Gecko');
	nv('vendorSub', '');
	if (!('permissions' in n)) {
		var PS = illegal('PermissionStatus'), Pm = illegal('Permissions'), perms;
		PS.prototype = Object.create(g.EventTarget ? EventTarget.prototype : Object.prototype);
		glob('PermissionStatus', PS);
		glob('Permissions', Pm);
		perms = Object.create(Pm.prototype);
		D(Pm.prototype, 'query', { configurable: true, writable: true, value: function (d) {
			if (!d || typeof d.name !== 'string')
				return Promise.reject(new TypeError('permission name required'));
			var s = Object.create(PS.prototype);
			own(s, 'name', d.name);
			own(s, 'state', d.name === 'notifications' && g.Notification ?
				({ granted: 'granted', denied: 'denied' }[Notification.permission] || 'prompt') :
				'prompt');
			own(s, 'onchange', null);
			return Promise.resolve(s);
		} });
		nv('permissions', perms);
	}
	if (!('storage' in n)) {
		var SM = illegal('StorageManager'), sm;
		glob('StorageManager', SM);
		sm = Object.create(SM.prototype);
		SM.prototype.estimate = function () { return Promise.resolve({ quota: 64 << 20, usage: 0 }); };
		SM.prototype.persist = function () { return Promise.resolve(false); };
		SM.prototype.persisted = function () { return Promise.resolve(false); };
		nv('storage', sm);
	}
})();

/* ---- window ---- */
(function () {
	function wv(k, v) { if (!(k in g)) D(g, k, { value: v, writable: true, enumerable: true, configurable: true }); }
	/* "replaceable": an assignment replaces the getter with the value */
	function wa(k, f, s) {
		if (!(k in g)) D(g, k, { get: f, enumerable: true, configurable: true,
			set: s || function (v) { D(g, k, { value: v, writable: true,
				enumerable: true, configurable: true }); } });
	}
	var wname = '';
	wa('name', function () { return wname; }, function (v) { wname = String(v); });
	wv('closed', false);
	['focus', 'blur', 'moveTo', 'moveBy', 'resizeTo', 'resizeBy', 'releaseEvents',
		'captureEvents'].forEach(function (k) { wv(k, function () {}); });
	wv('close', function () {});
	wa('isSecureContext', function () {
		var p = g.location && location.protocol, h = g.location && location.hostname;
		return p === 'https:' || p === 'file:' || h === 'localhost' || h === '127.0.0.1';
	});
	wv('crossOriginIsolated', false);
	wa('clientInformation', function () { return g.navigator; });
	wv('external', { AddSearchProvider: function () {},
		IsSearchProviderInstalled: function () { return 0; } });
	var BP = iface('BarProp', null);
	['locationbar', 'menubar', 'personalbar', 'scrollbars', 'statusbar',
		'toolbar'].forEach(function (k) {
		var b = Object.create(BP.prototype);
		D(b, 'visible', { value: true, enumerable: true });
		wv(k, b);
	});
	wv('originAgentCluster', false);
	wv('opener', null);
	wa('origin', function () { return g.location ? location.origin : 'null'; });
	wv('status', '');
	wv('stop', function () {});
	wv('print', function () {});
	['screenX', 'screenY', 'screenLeft', 'screenTop'].forEach(function (k) {
		wa(k, function () { return 0; });
	});
	/* File: a Blob with a name and a date */
	if (g.Blob && !('File' in g)) {
		var F = function File(bits, name, o) {
			if (!new.target) throw new TypeError("Constructor requires 'new'");
			if (arguments.length < 2) throw new TypeError('File needs bits and a name');
			var b = new Blob(bits, o);
			Object.setPrototypeOf(b, new.target.prototype);
			D(b, 'name', { value: String(name), enumerable: true });
			D(b, 'lastModified', { value: o && o.lastModified !== undefined ?
				+o.lastModified : Date.now(), enumerable: true });
			D(b, 'webkitRelativePath', { value: '', enumerable: true });
			return b;
		};
		F.prototype = Object.create(Blob.prototype);
		D(F.prototype, 'constructor', { value: F, writable: true, configurable: true });
		D(F.prototype, Symbol.toStringTag, { value: 'File', configurable: true });
		Object.setPrototypeOf(F, Blob);
		glob('File', F);
	}
	wv('credentialless', false);
	/* window.event: the event being dispatched, where the dispatch goes
	 * through a listener we can see; undefined otherwise */
	wa('event', function () { return undefined; });
	/* visualViewport: the window's own size and scroll, no pinch zoom */
	if (!('visualViewport' in g) && g.EventTarget) {
		var VV = illegal('VisualViewport'), vv;
		VV.prototype = Object.create(EventTarget.prototype);
		D(VV.prototype, 'constructor', { value: VV, writable: true, configurable: true });
		glob('VisualViewport', VV);
		vv = Object.create(VV.prototype);
		function vg(k, f) { D(VV.prototype, k, { get: f, enumerable: true, configurable: true }); }
		vg('width', function () { return g.innerWidth || 0; });
		vg('height', function () { return g.innerHeight || 0; });
		vg('scale', function () { return 1; });
		vg('offsetLeft', function () { return 0; });
		vg('offsetTop', function () { return 0; });
		vg('pageLeft', function () { return g.scrollX || 0; });
		vg('pageTop', function () { return g.scrollY || 0; });
		['onresize', 'onscroll', 'onscrollend'].forEach(function (k) {
			D(VV.prototype, k, { value: null, writable: true, configurable: true });
		});
		if (g.addEventListener) ['resize', 'scroll'].forEach(function (t) {
			g.addEventListener(t, function () {
				var e = new Event(t);
				try { vv.dispatchEvent(e); } catch (x) {}
				if (typeof vv['on' + t] === 'function') try { vv['on' + t](e); } catch (x) {}
			});
		});
		wv('visualViewport', vv);
	}
	/* scheduler.postTask / yield, and TaskController */
	if (!('scheduler' in g)) {
		var Sch = illegal('Scheduler'), sch = Object.create(Sch.prototype);
		glob('Scheduler', Sch);
		Sch.prototype.postTask = function (cb, o) {
			o = o || {};
			return new Promise(function (res, rej) {
				var sig = o.signal, id;
				if (sig && sig.aborted) { rej(sig.reason || new DOMException('aborted', 'AbortError')); return; }
				id = setTimeout(function () {
					try { res(cb()); } catch (e) { rej(e); }
				}, +o.delay || 0);
				if (sig && sig.addEventListener) sig.addEventListener('abort', function () {
					clearTimeout(id);
					rej(sig.reason || new DOMException('aborted', 'AbortError'));
				});
			});
		};
		Sch.prototype.yield = function () {
			return new Promise(function (res) { setTimeout(res, 0); });
		};
		wv('scheduler', sch);
		if (g.AbortController && !('TaskController' in g)) {
			var TC = function TaskController(o) {
				var c = new AbortController();
				Object.setPrototypeOf(c, TC.prototype);
				D(c.signal, 'priority', { value: (o && o.priority) || 'user-visible', writable: true });
				return c;
			};
			TC.prototype = Object.create(AbortController.prototype);
			TC.prototype.setPriority = function (p) { this.signal.priority = p; };
			glob('TaskController', TC);
		}
	}
})();

/* ---- on* handler properties: Preact and others decide an event's name
 * from whether "on" + name is in the element ---- */
(function () {
	function handler(o, name) {
		if (!o || name in o) return;
		var type = name.slice(2), key = '__nsOn_' + type;
		D(o, name, { configurable: true, enumerable: true,
			get: function () { var h = this[key]; return h ? h.f : null; },
			set: function (v) {
				var h = this[key];
				if (h && this.removeEventListener) this.removeEventListener(type, h.w);
				if (typeof v !== 'function') {
					if (h) D(this, key, { value: null, writable: true, configurable: true });
					return;
				}
				h = { f: v, w: function (e) {
					var r = v.call(this, e);
					if (r === false && e && e.preventDefault) e.preventDefault();
					return r;
				} };
				D(this, key, { value: h, writable: true, configurable: true });
				if (this.addEventListener) this.addEventListener(type, h.w);
			} });
	}
	var common = ('abort auxclick beforeinput beforematch beforetoggle blur cancel ' +
		'canplay canplaythrough change click close contextlost contextmenu ' +
		'contextrestored copy cuechange cut dblclick drag dragend dragenter ' +
		'dragleave dragover dragstart drop durationchange emptied ended error ' +
		'focus formdata input invalid keydown keypress keyup load loadeddata ' +
		'loadedmetadata loadstart mousedown mouseenter mouseleave mousemove ' +
		'mouseout mouseover mouseup paste pause play playing progress ' +
		'ratechange reset resize scroll scrollend securitypolicyviolation ' +
		'seeked seeking select slotchange stalled submit suspend timeupdate ' +
		'toggle volumechange waiting wheel animationstart animationend ' +
		'animationiteration animationcancel transitionrun transitionstart ' +
		'transitionend transitioncancel gotpointercapture lostpointercapture ' +
		'pointerdown pointermove pointerrawupdate pointerup pointercancel ' +
		'pointerover pointerout pointerenter pointerleave selectstart ' +
		'selectionchange webkitanimationstart webkitanimationend ' +
		'webkitanimationiteration webkittransitionend command').split(' ');
	var win = ('afterprint beforeprint beforeunload hashchange languagechange ' +
		'message messageerror offline online pagehide pagereveal pageshow ' +
		'pageswap popstate rejectionhandled storage unhandledrejection ' +
		'unload devicemotion deviceorientation').split(' ');
	var HP = g.HTMLElement && g.HTMLElement.prototype, i;
	/* the window's dispatch calls window['on' + type] itself: plain
	 * properties there, or the handler would run twice */
	function wprop(n) {
		if (!(n in g)) D(g, n, { value: null, writable: true, enumerable: true,
			configurable: true });
	}
	for (i = 0; i < common.length; i++) {
		handler(HP, 'on' + common[i]);
		wprop('on' + common[i]);
		handler(doc, 'on' + common[i]);
	}
	for (i = 0; i < win.length; i++) {
		wprop('on' + win[i]);
		/* body.onpopstate and the like are the window's */
		if (g.HTMLBodyElement) (function (n) {
			A(g.HTMLBodyElement.prototype, n, function () { return g[n]; },
				function (v) { g[n] = v; });
		})('on' + win[i]);
	}
	handler(doc, 'onreadystatechange');
	handler(doc, 'onvisibilitychange');
	handler(doc, 'onpointerlockchange');
	handler(doc, 'onpointerlockerror');
	if (g.XMLHttpRequest && !('onreadystatechange' in XMLHttpRequest.prototype))
		D(XMLHttpRequest.prototype, 'onreadystatechange', { value: null, writable: true,
			configurable: true });
	D(g, '__nsHandlerProp', { value: handler });
	if (g.matchMedia) {
		var mm = g.matchMedia;
		g.matchMedia = function (q) {
			var r = mm.apply(this, arguments);
			if (r && typeof r === 'object') {
				if (!('media' in r)) D(r, 'media', { value: String(q), enumerable: true });
				if (!('onchange' in r)) {
					var h = null;
					D(r, 'onchange', { configurable: true, enumerable: true,
						get: function () { return h; },
						set: function (v) {
							if (h && r.removeListener) r.removeListener(h);
							h = typeof v === 'function' ? v : null;
							if (h && r.addListener) r.addListener(h);
						} });
				}
			}
			return r;
		};
	}
})();

/* ---- console ---- */
(function () {
	var c = g.console;
	if (!c) return;
	var lg = typeof c.log === 'function' ? c.log : function () {}, depth = 0,
		timers = {}, counts = {};
	function out(args) { lg.apply(c, args); }
	function now() { return g.performance && performance.now ? performance.now() : Date.now(); }
	function cm(n, f) { if (typeof c[n] !== 'function') c[n] = f; }
	cm('debug', function () { out(arguments); });
	cm('info', function () { out(arguments); });
	cm('trace', function () {
		var a = Array.prototype.slice.call(arguments);
		try { throw new Error(); } catch (e) { a.push(e.stack); }
		out(a);
	});
	cm('dir', function (o) { out([o]); });
	cm('dirxml', function () { out(arguments); });
	cm('table', function (o) { out([o]); });
	cm('group', function () { depth++; if (arguments.length) out(arguments); });
	cm('groupCollapsed', c.group);
	cm('groupEnd', function () { if (depth) depth--; });
	cm('clear', function () {});
	cm('time', function (l) { timers[l === undefined ? 'default' : l] = now(); });
	cm('timeLog', function (l) {
		l = l === undefined ? 'default' : l;
		if (l in timers) out([l + ': ' + (now() - timers[l]) + ' ms']);
	});
	cm('timeEnd', function (l) {
		l = l === undefined ? 'default' : l;
		if (l in timers) { out([l + ': ' + (now() - timers[l]) + ' ms']); delete timers[l]; }
	});
	cm('count', function (l) {
		l = l === undefined ? 'default' : l;
		counts[l] = (counts[l] || 0) + 1;
		out([l + ': ' + counts[l]]);
	});
	cm('countReset', function (l) { counts[l === undefined ? 'default' : l] = 0; });
	cm('timeStamp', function () {});
	cm('profile', function () {});
	cm('profileEnd', function () {});
})();

/* ---- fetch bits ---- */
(function () {
	if (g.Headers) M(g.Headers.prototype, 'getSetCookie', function () { return []; });
	function bytes() {
		return this.arrayBuffer().then(function (b) { return new Uint8Array(b); });
	}
	if (g.Response) M(g.Response.prototype, 'bytes', bytes);
	if (g.Blob) M(g.Blob.prototype, 'bytes', bytes);
	if (g.AbortSignal && !g.AbortSignal.any) D(g.AbortSignal, 'any', { writable: true,
		configurable: true, value: function (list) {
			var c = new AbortController(), i, s;
			list = Array.prototype.slice.call(list || []);
			for (i = 0; i < list.length; i++) {
				s = list[i];
				if (s.aborted) { c.abort(s.reason); return c.signal; }
			}
			for (i = 0; i < list.length; i++) (function (s) {
				s.addEventListener('abort', function () {
					if (!c.signal.aborted) c.abort(s.reason);
				});
			})(list[i]);
			return c.signal;
		} });
})();

/* ---- HTML elements ---- */
(function () {
	var HP = g.HTMLElement.prototype;
	function proto(n) { return g[n] && g[n].prototype; }
	function rs(p, name, attr, dflt) {
		attr = attr || name.toLowerCase();
		A(p, name, function () {
			var v = this.getAttribute(attr);
			return v === null ? (dflt || '') : v;
		}, function (v) { this.setAttribute(attr, String(v)); });
	}
	function rb(p, name, attr) {
		attr = attr || name.toLowerCase();
		A(p, name, function () { return this.hasAttribute(attr); },
			function (v) { if (v) this.setAttribute(attr, ''); else this.removeAttribute(attr); });
	}
	function rn(p, name, attr, dflt) {	/* null when absent */
		attr = attr || name.toLowerCase();
		A(p, name, function () {
			var v = this.getAttribute(attr);
			return v === null ? (dflt === undefined ? null : dflt) : v;
		}, function (v) {
			if (v === null) this.removeAttribute(attr);
			else this.setAttribute(attr, String(v));
		});
	}
	function ri(p, name, attr, dflt) {
		attr = attr || name.toLowerCase();
		A(p, name, function () {
			var v = parseInt(this.getAttribute(attr), 10);
			return isNaN(v) ? (dflt || 0) : v;
		}, function (v) { this.setAttribute(attr, String(v | 0)); });
	}
	/* URL attribute (HTML "reflect" for USVString URLs): the attribute
	 * parsed against the document's base URL; the attribute as it is
	 * when it doesn't parse, '' when absent (these returned the raw
	 * attribute before).  empty: what an empty or missing attribute
	 * gives instead (form.action: the document's URL). */
	function ru(p, name, attr, empty) {
		if (!p) return;
		attr = attr || name.toLowerCase();
		/* not A(): the native Element prototype has src and href
		 * already (raw attribute), these must shadow them */
		Object.defineProperty(p, name, { configurable: true, get: function () {
			var v = this.getAttribute(attr), d;
			if (v === null || (empty && v === '')) {
				if (!empty) return '';
				d = this.ownerDocument || doc;
				return d.URL;
			}
			d = this.ownerDocument || doc;
			try { return new URL(v, d.baseURI || d.URL).href; }
			catch (e) { return v; }
		}, set: function (v) { this.setAttribute(attr, String(v)); } });
	}
	[['HTMLAnchorElement', 'href'], ['HTMLAreaElement', 'href'],
		['HTMLLinkElement', 'href'], ['HTMLImageElement', 'src'],
		['HTMLScriptElement', 'src'], ['HTMLIFrameElement', 'src'],
		['HTMLFrameElement', 'src'], ['HTMLEmbedElement', 'src'],
		['HTMLSourceElement', 'src'], ['HTMLTrackElement', 'src'],
		['HTMLVideoElement', 'src'], ['HTMLAudioElement', 'src'],
		['HTMLInputElement', 'src'], ['HTMLVideoElement', 'poster'],
		['HTMLObjectElement', 'data'], ['HTMLQuoteElement', 'cite'],
		['HTMLModElement', 'cite']].forEach(function (x) {
		ru(proto(x[0]), x[1]);
	});
	ru(proto('HTMLFormElement'), 'action', 'action', true);
	ru(proto('HTMLButtonElement'), 'formAction', 'formaction', true);
	ru(proto('HTMLInputElement'), 'formAction', 'formaction', true);
	/* HTMLElement */
	/* tabIndex: the attribute, else 0 for what is focusable by default */
	A(HP, 'tabIndex', function () {
		var v = parseInt(this.getAttribute('tabindex'), 10), t;
		if (!isNaN(v)) return v;
		t = String(this.tagName).toUpperCase();
		if (/^(BUTTON|INPUT|SELECT|TEXTAREA|IFRAME|OBJECT|EMBED|SUMMARY)$/.test(t)) return 0;
		if ((t === 'A' || t === 'AREA') && this.hasAttribute('href')) return 0;
		if (this.isContentEditable) return 0;
		return -1;
	}, function (v) { this.setAttribute('tabindex', String(v | 0)); });
	rs(HP, 'lang'); rs(HP, 'dir'); rs(HP, 'accessKey', 'accesskey');
	/* ARIA reflection (ARIA 1.3 ARIAMixin): role and aria-* as nullable
	 * strings on Element; null removes the attribute */
	(function (EP) {
		if (!EP) return;
		('role atomic autoComplete brailleLabel brailleRoleDescription busy ' +
			'checked colCount colIndex colIndexText colSpan current ' +
			'description disabled expanded hasPopup hidden invalid ' +
			'keyShortcuts label level live modal multiLine multiSelectable ' +
			'orientation placeholder posInSet pressed readOnly relevant ' +
			'required roleDescription rowCount rowIndex rowIndexText ' +
			'rowSpan selected setSize sort valueMax valueMin valueNow ' +
			'valueText').split(' ').forEach(function (n) {
			var prop = n === 'role' ? 'role' :
				'aria' + n.charAt(0).toUpperCase() + n.slice(1);
			var attr = n === 'role' ? 'role' : 'aria-' + n.toLowerCase();
			if (Object.prototype.hasOwnProperty.call(EP, prop)) return;
			Object.defineProperty(EP, prop, { configurable: true,
				enumerable: true,
				get: function () { return this.getAttribute(attr); },
				set: function (v) {
					if (v === null || v === undefined)
						this.removeAttribute(attr);
					else
						this.setAttribute(attr, String(v));
				} });
		});
	})(typeof Element !== 'undefined' && Element.prototype);
	rs(HP, 'inputMode', 'inputmode'); rs(HP, 'enterKeyHint', 'enterkeyhint');
	rs(HP, 'autocapitalize'); rb(HP, 'inert'); rs(HP, 'nonce');
	rs(HP, 'popover');
	A(HP, 'accessKeyLabel', function () { return ''; });
	A(HP, 'autocorrect', function () { return this.getAttribute('autocorrect') !== 'off'; },
		function (v) { this.setAttribute('autocorrect', v ? 'on' : 'off'); });
	A(HP, 'translate', function () { return this.getAttribute('translate') !== 'no'; },
		function (v) { this.setAttribute('translate', v ? 'yes' : 'no'); });
	A(HP, 'spellcheck', function () { return this.getAttribute('spellcheck') !== 'false'; },
		function (v) { this.setAttribute('spellcheck', v ? 'true' : 'false'); });
	M(HP, 'showPopover', function () { this.style.display = 'block'; });
	M(HP, 'hidePopover', function () { this.style.display = ''; });
	M(HP, 'togglePopover', function () {
		var on = this.style.display !== 'block';
		if (on) this.showPopover(); else this.hidePopover();
		return on;
	});
	/* innerText: the text as laid out, approximately: blocks on their own
	 * lines, br as a line break, hidden things and scripts left out */
	var SKIP = /^(SCRIPT|STYLE|TEMPLATE|NOSCRIPT|HEAD|TITLE|META|LINK|IFRAME|OBJECT|SVG|CANVAS|VIDEO|AUDIO|SELECT|DATALIST)$/;
	var BLOCK = /^(ADDRESS|ARTICLE|ASIDE|BLOCKQUOTE|DD|DETAILS|DIALOG|DIV|DL|DT|FIELDSET|FIGCAPTION|FIGURE|FOOTER|FORM|H[1-6]|HEADER|HGROUP|HR|LI|MAIN|MENU|NAV|OL|P|PRE|SECTION|SUMMARY|TABLE|TR|UL|CAPTION|THEAD|TBODY|TFOOT|CENTER|LEGEND|OPTION)$/;
	function walk(n, out, pre) {
		var c, t, b, s;
		for (c = n.firstChild; c; c = c.nextSibling) {
			if (c.nodeType === 3) {
				s = String(c.data);
				out.push(pre ? s : s.replace(/[ \t\n\r\f]+/g, ' '));
			} else if (c.nodeType === 1) {
				t = String(c.tagName).toUpperCase();
				if (SKIP.test(t) || c.hasAttribute('hidden')) continue;
				if (c.style && c.style.display === 'none') continue;
				if (t === 'BR') { out.push('\n'); continue; }
				b = BLOCK.test(t);
				if (b) out.push('\n');
				walk(c, out, pre || t === 'PRE' || t === 'TEXTAREA');
				if (t === 'TD' || t === 'TH') { if (c.nextElementSibling) out.push('\t'); }
				if (b) out.push(t === 'P' ? '\n\n' : '\n');
			}
		}
	}
	function itext(el) {
		var out = [], s;
		if (!el.isConnected || (el.style && el.style.display === 'none') ||
				SKIP.test(String(el.tagName).toUpperCase()))
			return el.textContent || '';
		walk(el, out, String(el.tagName).toUpperCase() === 'PRE');
		s = out.join('');
		s = s.replace(/ *\n */g, '\n').replace(/^ +| +$/g, '');
		s = s.replace(/\n{3,}/g, '\n\n').replace(/^\n+|\n+$/g, '');
		return s;
	}
	function setText(el, v) {
		var parts = String(v).split(/\r\n|\r|\n/), i;
		el.textContent = '';
		for (i = 0; i < parts.length; i++) {
			if (i) el.appendChild(doc.createElement('br'));
			if (parts[i]) el.appendChild(doc.createTextNode(parts[i]));
		}
	}
	A(HP, 'innerText', function () { return itext(this); }, function (v) { setText(this, v); });
	A(HP, 'outerText', function () { return itext(this); }, function (v) {
		var p = this.parentNode, f;
		if (!p) throw new DOMException('no parent', 'NoModificationAllowedError');
		f = doc.createDocumentFragment();
		String(v).split(/\r\n|\r|\n/).forEach(function (t, i) {
			if (i) f.appendChild(doc.createElement('br'));
			f.appendChild(doc.createTextNode(t));
		});
		p.replaceChild(f, this);
	});

	/* anchors and areas: the URL parts of href */
	function urlParts(p) {
		if (!p) return;
		function u(el) {
			var h = el.getAttribute('href');
			if (h === null) return null;
			try { return new URL(h, doc.baseURI || doc.URL); } catch (e) { return null; }
		}
		['protocol', 'host', 'hostname', 'port', 'pathname', 'search', 'hash',
			'username', 'password'].forEach(function (k) {
			A(p, k, function () {
				var x = u(this);
				return x ? x[k] : (k === 'protocol' ? ':' : '');
			}, function (v) {
				var x = u(this);
				if (!x) return;
				x[k] = v;
				this.setAttribute('href', x.href);
			});
		});
		A(p, 'origin', function () { var x = u(this); return x ? x.origin : ''; });
		rs(p, 'hreflang'); rs(p, 'referrerPolicy', 'referrerpolicy');
		rs(p, 'charset'); rs(p, 'coords'); rs(p, 'shape'); rs(p, 'rev');
		rs(p, 'alt');
		M(p, 'toString', function () { return this.href; });
	}
	urlParts(proto('HTMLAnchorElement'));
	urlParts(proto('HTMLAreaElement'));
	var AP = proto('HTMLAnchorElement');
	A(AP, 'text', function () { return this.textContent; },
		function (v) { this.textContent = v; });

	/* scripts */
	var SP = proto('HTMLScriptElement');
	A(SP, 'text', function () { return this.textContent; },
		function (v) { this.textContent = v; });
	rb(SP, 'noModule', 'nomodule');
	rn(SP, 'crossOrigin', 'crossorigin');
	rs(SP, 'referrerPolicy', 'referrerpolicy');
	rs(SP, 'fetchPriority', 'fetchpriority', 'auto');
	rs(SP, 'charset'); rs(SP, 'event'); rs(SP, 'htmlFor', 'for');
	rs(SP, 'blocking');
	if (g.HTMLScriptElement && !g.HTMLScriptElement.supports)
		D(g.HTMLScriptElement, 'supports', { writable: true, configurable: true,
			value: function (t) {
				return t === 'classic' || t === 'module' || t === 'importmap';
			} });

	/* images */
	var IP = proto('HTMLImageElement');
	rn(IP, 'crossOrigin', 'crossorigin');
	A(IP, 'currentSrc', function () { return this.src || ''; });
	rs(IP, 'decoding', 'decoding', 'auto'); rs(IP, 'loading', 'loading', 'eager');
	rs(IP, 'fetchPriority', 'fetchpriority', 'auto');
	rs(IP, 'referrerPolicy', 'referrerpolicy'); rb(IP, 'isMap', 'ismap');
	rs(IP, 'useMap', 'usemap'); rs(IP, 'align'); rs(IP, 'border');
	ri(IP, 'hspace'); ri(IP, 'vspace'); rs(IP, 'lowsrc'); rs(IP, 'longDesc', 'longdesc');
	rs(IP, 'sizes'); rs(IP, 'srcset');
	A(IP, 'x', function () { return this.getBoundingClientRect().left + (g.scrollX || 0); });
	A(IP, 'y', function () { return this.getBoundingClientRect().top + (g.scrollY || 0); });

	/* links */
	var LP = proto('HTMLLinkElement');
	rs(LP, 'as'); rn(LP, 'crossOrigin', 'crossorigin'); rs(LP, 'hreflang');
	rs(LP, 'imageSizes', 'imagesizes'); rs(LP, 'imageSrcset', 'imagesrcset');
	rs(LP, 'referrerPolicy', 'referrerpolicy'); rs(LP, 'fetchPriority', 'fetchpriority', 'auto');
	rs(LP, 'charset'); rs(LP, 'rev'); rs(LP, 'blocking'); rs(LP, 'integrity');
	/* a stylesheet link's sheet: href and media, no rules (the native
	 * sheet's text isn't kept) */
	A(LP, 'sheet', function () {
		if (!/(^|\s)stylesheet(\s|$)/i.test(this.getAttribute('rel') || '')) return null;
		if (!this.isConnected) return null;
		if (this.__nsSheet) return this.__nsSheet;
		var s = Object.create(g.CSSStyleSheet ? CSSStyleSheet.prototype : Object.prototype), el = this;
		D(s, 'ownerNode', { value: el });
		D(s, 'href', { get: function () { return el.href || null; } });
		D(s, 'type', { value: 'text/css' });
		D(s, 'title', { get: function () { return el.getAttribute('title'); } });
		D(s, 'media', { get: function () {
			var m = el.getAttribute('media') || '';
			var a = m ? m.split(/\s*,\s*/) : [];
			a.mediaText = m;
			return a;
		} });
		D(s, 'disabled', { value: false, writable: true });
		D(s, 'cssRules', { value: [] });
		D(s, 'rules', { value: s.cssRules });
		D(s, 'ownerRule', { value: null });
		D(s, 'parentStyleSheet', { value: null });
		D(s, 'insertRule', { value: function () { return 0; }, writable: true });
		D(s, 'deleteRule', { value: function () {}, writable: true });
		D(this, '__nsSheet', { value: s, configurable: true });
		return s;
	});

	/* iframes */
	var FP = proto('HTMLIFrameElement');
	rs(FP, 'allow'); rb(FP, 'allowFullscreen', 'allowfullscreen');
	rs(FP, 'loading', 'loading', 'eager'); rs(FP, 'referrerPolicy', 'referrerpolicy');
	rs(FP, 'frameBorder', 'frameborder'); rs(FP, 'scrolling'); rs(FP, 'align');
	rs(FP, 'longDesc', 'longdesc'); rs(FP, 'marginHeight', 'marginheight');
	rs(FP, 'marginWidth', 'marginwidth');
	M(FP, 'getSVGDocument', function () { return null; });

	var TP = proto('HTMLTemplateElement');
	rs(TP, 'shadowRootMode', 'shadowrootmode');
	rb(TP, 'shadowRootDelegatesFocus', 'shadowrootdelegatesfocus');
	rb(TP, 'shadowRootClonable', 'shadowrootclonable');
	rb(TP, 'shadowRootSerializable', 'shadowrootserializable');

	var MeP = proto('HTMLMediaElement');
	if (g.HTMLMediaElement) ['NETWORK_EMPTY', 'NETWORK_IDLE', 'NETWORK_LOADING',
		'NETWORK_NO_SOURCE'].forEach(function (k, i) { K(g.HTMLMediaElement, k, i); K(MeP, k, i); });
	if (g.HTMLMediaElement) ['HAVE_NOTHING', 'HAVE_METADATA', 'HAVE_CURRENT_DATA',
		'HAVE_FUTURE_DATA', 'HAVE_ENOUGH_DATA'].forEach(function (k, i) { K(g.HTMLMediaElement, k, i); K(MeP, k, i); });
	rb(proto('HTMLVideoElement'), 'playsInline', 'playsinline');
	/* media src: setting it runs the load algorithm (__nsMediaSrcSet) */
	['HTMLAudioElement', 'HTMLVideoElement'].forEach(function (n) {
		var p = proto(n), d = p && Object.getOwnPropertyDescriptor(p, 'src');
		if (!d || !d.set || typeof g.__nsMediaSrcSet !== 'function') return;
		D(p, 'src', { configurable: true, enumerable: d.enumerable, get: d.get,
			set: function (v) { d.set.call(this, v); g.__nsMediaSrcSet(this); } });
	});

	/* ---- forms ---- */
	var CTL = 'input,select,textarea,button,fieldset,output,object';
	function formOf(el) {
		var id = el.getAttribute('form'), f;
		if (id !== null) {
			f = doc.getElementById(id);
			return f && f.tagName && f.tagName.toUpperCase() === 'FORM' ? f : null;
		}
		for (f = el.parentNode; f && f.nodeType === 1; f = f.parentNode)
			if (String(f.tagName).toUpperCase() === 'FORM') return f;
		return null;
	}
	function named(list, n) {
		var i, a = [];
		for (i = 0; i < list.length; i++)
			if (list[i].id === n || list[i].getAttribute('name') === n) a.push(list[i]);
		if (!a.length) return null;
		if (a.length === 1) return a[0];
		var r = a.slice();
		D(r, '__nsRNL', { value: true });
		D(r, 'value', { get: function () {
			for (var j = 0; j < a.length; j++) if (a[j].checked) return a[j].value;
			return '';
		}, set: function (v) {
			for (var j = 0; j < a.length; j++) if (a[j].value === String(v)) { a[j].checked = true; break; }
		} });
		D(r, 'item', { value: function (i) { return this[i] || null; } });
		return r;
	}
	function coll(list, flag) {
		D(list, flag, { value: true });
		D(list, 'item', { value: function (i) { return this[i >>> 0] || null; } });
		D(list, 'namedItem', { value: function (n) { return named(this, String(n)); } });
		return list;
	}
	function controls(form) {
		var a = [], all = doc.querySelectorAll(CTL), i, el;
		for (i = 0; i < all.length; i++) {
			el = all[i];
			if (String(el.tagName).toUpperCase() === 'INPUT' &&
					String(el.getAttribute('type') || '').toLowerCase() === 'image')
				continue;
			if (formOf(el) === form) a.push(el);
		}
		/* named access: form.elements.q */
		var r = coll(a, '__nsFCC');
		for (i = 0; i < a.length; i++) {
			var k = a[i].getAttribute('name') || a[i].id;
			if (k && !(k in r) && !/^\d+$/.test(k)) D(r, k, { value: named(a, k), enumerable: false });
		}
		return r;
	}
	var FoP = proto('HTMLFormElement');
	A(FoP, 'elements', function () { return controls(this); });
	A(FoP, 'length', function () { return controls(this).length; });
	rs(FoP, 'acceptCharset', 'accept-charset');
	rs(FoP, 'autocomplete', 'autocomplete', 'on');
	A(FoP, 'enctype', function () {
		var v = String(this.getAttribute('enctype') || '').toLowerCase();
		return v === 'multipart/form-data' || v === 'text/plain' ? v :
			'application/x-www-form-urlencoded';
	}, function (v) { this.setAttribute('enctype', v); });
	A(FoP, 'encoding', function () { return this.enctype; },
		function (v) { this.setAttribute('enctype', v); });
	rs(FoP, 'target'); rs(FoP, 'rel');
	M(FoP, 'submit', function () {
		if (typeof g.__nsFormSubmit === 'function') g.__nsFormSubmit(this, null, false);
	});
	M(FoP, 'requestSubmit', function (sub) {
		if (sub && formOf(sub) !== this)
			throw new DOMException('submitter is not in this form', 'NotFoundError');
		if (this.reportValidity && !this.reportValidity()) return;
		if (typeof g.__nsFormSubmit === 'function') g.__nsFormSubmit(this, sub || null, true);
	});
	M(FoP, 'reset', function () {
		var ev = new Event('reset', { bubbles: true, cancelable: true }), c, i, t, o, j;
		if (!this.dispatchEvent(ev)) return;
		c = controls(this);
		for (i = 0; i < c.length; i++) {
			t = String(c[i].tagName).toUpperCase();
			if (t === 'INPUT') {
				var ty = String(c[i].getAttribute('type') || '').toLowerCase();
				if (ty === 'checkbox' || ty === 'radio') c[i].checked = c[i].defaultChecked;
				else if (ty !== 'file') c[i].value = c[i].defaultValue;
			} else if (t === 'TEXTAREA') {
				c[i].value = c[i].defaultValue;
			} else if (t === 'SELECT') {
				o = c[i].options;
				for (j = 0; j < o.length; j++) o[j].selected = o[j].defaultSelected;
			}
		}
	});

	/* option */
	var OP = proto('HTMLOptionElement');
	function otext(o) {
		return String(o.textContent || '').replace(/[ \t\n\r\f]+/g, ' ').replace(/^ | $/g, '');
	}
	function selOf(o) {
		var p = o.parentNode;
		if (p && String(p.tagName).toUpperCase() === 'OPTGROUP') p = p.parentNode;
		return p && String(p.tagName).toUpperCase() === 'SELECT' ? p : null;
	}
	if (OP) {
		D(OP, 'value', { configurable: true,
			get: function () {
				var v = this.getAttribute('value');
				return v === null ? otext(this) : v;
			}, set: function (v) { this.setAttribute('value', String(v)); } });
		A(OP, 'text', function () { return otext(this); },
			function (v) { this.textContent = v; });
		A(OP, 'label', function () {
			var v = this.getAttribute('label');
			return v === null ? otext(this) : v;
		}, function (v) { this.setAttribute('label', v); });
		rb(OP, 'defaultSelected', 'selected');
		A(OP, 'index', function () {
			var s = selOf(this), o, i;
			if (!s) return 0;
			o = s.options;
			for (i = 0; i < o.length; i++) if (o[i] === this) return i;
			return 0;
		});
		A(OP, 'form', function () { var s = selOf(this); return s ? formOf(s) : null; });
		/* selecting one option of a single select deselects the others */
		D(OP, 'selected', { configurable: true,
			get: function () { return this.hasAttribute('selected'); },
			set: function (v) {
				var s = selOf(this), o, i;
				if (v && s && !s.multiple) {
					o = s.options;
					for (i = 0; i < o.length; i++)
						if (o[i] !== this && o[i].hasAttribute('selected'))
							o[i].removeAttribute('selected');
				}
				if (v) this.setAttribute('selected', '');
				else this.removeAttribute('selected');
			} });
		if (!g.Option) {
			var Opt = function Option(text, value, defSel, sel) {
				var o = doc.createElement('option');
				if (text !== undefined) o.textContent = String(text);
				if (value !== undefined) o.setAttribute('value', String(value));
				if (defSel) o.setAttribute('selected', '');
				if (sel) o.selected = true;
				return o;
			};
			Opt.prototype = OP;
			glob('Option', Opt);
		}
	}
	var OGP = proto('HTMLOptGroupElement');
	rb(OGP, 'disabled'); rs(OGP, 'label');

	/* select */
	var SeP = proto('HTMLSelectElement');
	function opts(s) {
		var a = [], c, d;
		for (c = s.firstChild; c; c = c.nextSibling) {
			if (c.nodeType !== 1) continue;
			var t = String(c.tagName).toUpperCase();
			if (t === 'OPTION') a.push(c);
			else if (t === 'OPTGROUP')
				for (d = c.firstChild; d; d = d.nextSibling)
					if (d.nodeType === 1 && String(d.tagName).toUpperCase() === 'OPTION') a.push(d);
		}
		return a;
	}
	function selIndex(s) {
		var o = opts(s), i, first = -1;
		for (i = 0; i < o.length; i++) if (o[i].hasAttribute('selected')) return i;
		/* a single select with no selected option shows its first one */
		if (!s.multiple && !(parseInt(s.getAttribute('size'), 10) > 1))
			for (i = 0; i < o.length; i++) if (!o[i].disabled) { first = i; break; }
		return first;
	}
	function addOpt(s, el, before) {
		var ref = null;
		if (typeof before === 'number') ref = opts(s)[before] || null;
		else if (before) ref = before;
		if (ref && ref.parentNode) ref.parentNode.insertBefore(el, ref);
		else s.appendChild(el);
	}
	if (SeP) {
		A(SeP, 'options', function () {
			var s = this, a = coll(opts(this), '__nsOC');
			D(a, 'selectedIndex', { get: function () { return s.selectedIndex; },
				set: function (v) { s.selectedIndex = v; } });
			D(a, 'add', { value: function (el, b) { addOpt(s, el, b); } });
			D(a, 'remove', { value: function (i) { s.remove(i); } });
			return a;
		});
		D(SeP, 'length', { configurable: true,
			get: function () { return opts(this).length; },
			set: function (n) {
				var o = opts(this), i;
				n = n >>> 0;
				for (i = o.length - 1; i >= n; i--) o[i].parentNode.removeChild(o[i]);
				for (i = o.length; i < n; i++) this.appendChild(doc.createElement('option'));
			} });
		D(SeP, 'selectedIndex', { configurable: true,
			get: function () { return selIndex(this); },
			set: function (v) {
				var o = opts(this), i;
				v = v | 0;
				for (i = 0; i < o.length; i++)
					if (i !== v && o[i].hasAttribute('selected')) o[i].removeAttribute('selected');
				if (o[v]) o[v].setAttribute('selected', '');
			} });
		A(SeP, 'selectedOptions', function () {
			var o = opts(this), a = [], i = selIndex(this), j;
			if (this.multiple) {
				for (j = 0; j < o.length; j++) if (o[j].hasAttribute('selected')) a.push(o[j]);
			} else if (i >= 0) a.push(o[i]);
			return coll(a, '__nsSO');
		});
		D(SeP, 'value', { configurable: true,
			get: function () {
				var i = selIndex(this);
				return i >= 0 ? opts(this)[i].value : '';
			}, set: function (v) {
				var o = opts(this), i, hit = false;
				v = String(v);
				for (i = 0; i < o.length; i++) {
					if (!hit && o[i].value === v) {
						o[i].setAttribute('selected', '');
						hit = true;
					} else if (o[i].hasAttribute('selected')) {
						o[i].removeAttribute('selected');
					}
				}
			} });
		D(SeP, 'type', { configurable: true, get: function () {
			return this.multiple ? 'select-multiple' : 'select-one'; } });
		ri(SeP, 'size');
		rs(SeP, 'autocomplete');
		M(SeP, 'item', function (i) { return opts(this)[i >>> 0] || null; });
		M(SeP, 'namedItem', function (n) { return named(opts(this), String(n)); });
		M(SeP, 'add', function (el, b) { addOpt(this, el, b); });
		/* remove(i) removes an option; remove() the select itself */
		var nativeRemove = HP.remove;
		D(SeP, 'remove', { configurable: true, writable: true, value: function (i) {
			if (!arguments.length) return nativeRemove.call(this);
			var o = opts(this)[i | 0];
			if (o && o.parentNode) o.parentNode.removeChild(o);
		} });
		M(SeP, 'showPicker', function () {});
		if (typeof Symbol === 'function') M(SeP, Symbol.iterator, function () {
			return opts(this)[Symbol.iterator]();
		});
	}

	/* input and textarea */
	var InP = proto('HTMLInputElement'), TaP = proto('HTMLTextAreaElement');
	A(InP, 'defaultValue', function () { return this.getAttribute('value') || ''; },
		function (v) { this.setAttribute('value', String(v)); });
	rb(InP, 'defaultChecked', 'checked');
	rs(InP, 'accept'); rs(InP, 'align'); rs(InP, 'useMap', 'usemap');
	ri(InP, 'size', 'size', 20); ri(InP, 'hspace'); ri(InP, 'vspace');
	rs(InP, 'alt');
	A(TaP, 'defaultValue', function () { return this.textContent; },
		function (v) { this.textContent = v; });
	A(TaP, 'textLength', function () { return String(this.value).length; });
	if (TaP) D(TaP, 'type', { configurable: true, get: function () { return 'textarea'; } });
	/* libdom's textarea value is its text content (set_value rewrites it) */
	if (TaP) D(TaP, 'value', { configurable: true,
		get: function () { return this.textContent; },
		set: function (v) { this.textContent = v === null ? '' : String(v); } });
	function selApi(p) {
		if (!p) return;
		function st(el) {
			if (!el.__nsSel) D(el, '__nsSel', { value: { s: -1, e: -1, d: 'none' }, configurable: true });
			var v = String(el.value), x = el.__nsSel;
			if (x.s < 0 || x.s > v.length) x.s = v.length;
			if (x.e < 0 || x.e > v.length) x.e = v.length;
			return x;
		}
		A(p, 'selectionStart', function () { return st(this).s; },
			function (v) { var x = st(this); x.s = v >>> 0; if (x.e < x.s) x.e = x.s; });
		A(p, 'selectionEnd', function () { return st(this).e; },
			function (v) { var x = st(this); x.e = v >>> 0; if (x.s > x.e) x.s = x.e; });
		A(p, 'selectionDirection', function () { return st(this).d; },
			function (v) { st(this).d = String(v); });
		M(p, 'setSelectionRange', function (s, e, d) {
			var x = st(this), l = String(this.value).length;
			x.s = Math.min(s >>> 0, l); x.e = Math.min(e >>> 0, l);
			if (x.s > x.e) x.s = x.e;
			x.d = d || 'none';
		});
		M(p, 'select', function () {
			var x = st(this);
			x.s = 0; x.e = String(this.value).length;
			try { this.dispatchEvent(new Event('select', { bubbles: true })); } catch (e) {}
		});
		M(p, 'setRangeText', function (r, s, e, mode) {
			var x = st(this), v = String(this.value), ns;
			if (s === undefined) { s = x.s; e = x.e; }
			s = Math.min(s >>> 0, v.length); e = Math.min(e >>> 0, v.length);
			this.value = v.slice(0, s) + r + v.slice(e);
			ns = s + String(r).length;
			if (mode === 'select') { x.s = s; x.e = ns; }
			else if (mode === 'start') { x.s = x.e = s; }
			else if (mode === 'end') { x.s = x.e = ns; }
		});
		M(p, 'showPicker', function () {});
	}
	selApi(InP);
	selApi(TaP);

	var BuP = proto('HTMLButtonElement');
	rs(BuP, 'formAction', 'formaction'); rs(BuP, 'formEnctype', 'formenctype');
	rs(BuP, 'formMethod', 'formmethod'); rs(BuP, 'formTarget', 'formtarget');
	rb(BuP, 'formNoValidate', 'formnovalidate');
	if (BuP) D(BuP, 'type', { configurable: true, get: function () {
		var t = String(this.getAttribute('type') || '').toLowerCase();
		return t === 'reset' || t === 'button' ? t : 'submit';
	}, set: function (v) { this.setAttribute('type', v); } });
	[BuP, InP, SeP, TaP, proto('HTMLOutputElement'), proto('HTMLFieldSetElement'),
		proto('HTMLObjectElement')].forEach(function (p) {
		A(p, 'form', function () { return formOf(this); });
	});
	A(proto('HTMLLabelElement'), 'form', function () {
		var c = this.control;
		return c ? formOf(c) : null;
	});
	A(proto('HTMLLabelElement'), 'control', function () {
		var f = this.getAttribute('for');
		if (f !== null) return doc.getElementById(f);
		return this.querySelector('input,select,textarea,button,meter,output,progress');
	});
	A(proto('HTMLLegendElement'), 'form', function () {
		var p = this.parentNode;
		return p && String(p.tagName).toUpperCase() === 'FIELDSET' ? formOf(p) : null;
	});

	/* tables: the section and row collections */
	var TbP = proto('HTMLTableElement');
	function ch(el, re) {
		var a = [], c;
		for (c = el.firstChild; c; c = c.nextSibling)
			if (c.nodeType === 1 && re.test(String(c.tagName).toUpperCase())) a.push(c);
		return a;
	}
	A(TbP, 'tHead', function () { return ch(this, /^THEAD$/)[0] || null; });
	A(TbP, 'tFoot', function () { return ch(this, /^TFOOT$/)[0] || null; });
	A(TbP, 'caption', function () { return ch(this, /^CAPTION$/)[0] || null; });
	A(TbP, 'tBodies', function () { return coll(ch(this, /^TBODY$/), '__nsTB'); });
	A(TbP, 'rows', function () {
		var a = [], me = this;
		ch(this, /^(THEAD|TBODY|TFOOT|TR)$/).forEach(function (s) {
			if (String(s.tagName).toUpperCase() === 'TR') a.push(s);
			else a = a.concat(ch(s, /^TR$/));
		});
		return coll(a, '__nsRows');
	});
	var TsP = proto('HTMLTableSectionElement');
	A(TsP, 'rows', function () { return coll(ch(this, /^TR$/), '__nsRows'); });
	M(TsP, 'insertRow', function (i) {
		var r = doc.createElement('tr'), rows = ch(this, /^TR$/);
		if (i === undefined || i === -1 || i >= rows.length) this.appendChild(r);
		else this.insertBefore(r, rows[i]);
		return r;
	});
	M(TsP, 'deleteRow', function (i) {
		var rows = ch(this, /^TR$/);
		if (i === -1) i = rows.length - 1;
		if (rows[i]) this.removeChild(rows[i]);
	});
	var TrP = proto('HTMLTableRowElement');
	A(TrP, 'cells', function () { return coll(ch(this, /^(TD|TH)$/), '__nsCells'); });
	A(TrP, 'sectionRowIndex', function () {
		var p = this.parentNode;
		return p ? ch(p, /^TR$/).indexOf(this) : -1;
	});
	A(TrP, 'rowIndex', function () {
		var t = this.parentNode;
		while (t && String(t.tagName).toUpperCase() !== 'TABLE') t = t.parentNode;
		return t && t.rows ? Array.prototype.indexOf.call(t.rows, this) : -1;
	});
	M(TrP, 'insertCell', function (i) {
		var c = doc.createElement('td'), cells = ch(this, /^(TD|TH)$/);
		if (i === undefined || i === -1 || i >= cells.length) this.appendChild(c);
		else this.insertBefore(c, cells[i]);
		return c;
	});
	M(TrP, 'deleteCell', function (i) {
		var cells = ch(this, /^(TD|TH)$/);
		if (i === -1) i = cells.length - 1;
		if (cells[i]) this.removeChild(cells[i]);
	});
	var TcP = proto('HTMLTableCellElement');
	A(TcP, 'cellIndex', function () {
		var p = this.parentNode;
		return p ? ch(p, /^(TD|TH)$/).indexOf(this) : -1;
	});
	ri(TcP, 'colSpan', 'colspan', 1); ri(TcP, 'rowSpan', 'rowspan', 1);
	rs(TcP, 'headers'); rs(TcP, 'scope'); rs(TcP, 'abbr');
	var QP = proto('HTMLQuoteElement'); rs(QP, 'cite');
	var MoP = proto('HTMLModElement'); rs(MoP, 'cite'); rs(MoP, 'dateTime', 'datetime');
	var BaP = proto('HTMLBaseElement');
	A(BaP, 'href', function () {
		var h = this.getAttribute('href') || '';
		try { return new URL(h, doc.URL).href; } catch (e) { return h; }
	}, function (v) { this.setAttribute('href', v); });
	rs(BaP, 'target');
	var TiP = proto('HTMLTitleElement');
	A(TiP, 'text', function () { return this.textContent; }, function (v) { this.textContent = v; });
	var HeP = proto('HTMLHeadingElement'); rs(HeP, 'align');
	var ObP = proto('HTMLObjectElement');
	rs(ObP, 'data'); rs(ObP, 'type'); rs(ObP, 'useMap', 'usemap');
	A(ObP, 'contentDocument', function () { return null; });
	A(ObP, 'contentWindow', function () { return null; });
	var EmP = proto('HTMLEmbedElement'); rs(EmP, 'src'); rs(EmP, 'type');
	var MapP = proto('HTMLMapElement');
	A(MapP, 'areas', function () { return this.querySelectorAll('area'); });
})();
})();

/* ==== Performance (JS phase): the binding's performance object was a stub
 * (mark/measure did nothing, no entries, and now() and timeOrigin were
 * both system uptime, so timeOrigin + now() was nowhere near Date.now()).
 * Now: now() from the page's start, timeOrigin in epoch ms, timing filled
 * in as DOMContentLoaded and load happen, a navigation entry, real marks
 * and measures, and PerformanceObserver with a real entry list (it was a
 * no-op that called back with a bare array). No resource or paint timing:
 * the network layer doesn't report it. */
(function () {
var g = globalThis, D = Object.defineProperty, P = g.performance;
if (!P || g.__nsPerf) return;
D(g, '__nsPerf', { value: 1 });
var mono = typeof g.__macsurf_monotonic_ms === 'function' ? g.__macsurf_monotonic_ms :
	function () { return Date.now(); };
var base = (P.timing && typeof P.timing.navigationStart === 'number') ?
	P.timing.navigationStart : mono();
var origin = Date.now() - (mono() - base);
function now() { return mono() - base; }
function hide(o, k, v) { D(o, k, { value: v, writable: true, configurable: true }); }
function illegal(n) {
	var f = function () { throw new TypeError('Illegal constructor'); };
	D(f, 'name', { value: n });
	return f;
}
function cls(n, parent) {
	var C = illegal(n);
	if (parent) {
		C.prototype = Object.create(parent.prototype);
		Object.setPrototypeOf(C, parent);
	}
	hide(C.prototype, 'constructor', C);
	D(C.prototype, Symbol.toStringTag, { value: n, configurable: true });
	D(g, n, { value: C, writable: true, configurable: true });
	return C;
}
var Entry = cls('PerformanceEntry');
['name', 'entryType', 'startTime', 'duration'].forEach(function (k) {
	D(Entry.prototype, k, { configurable: true, enumerable: true,
		get: function () { return this['_' + k]; } });
});
hide(Entry.prototype, 'toJSON', function () {
	var o = {}, k;
	for (k in this) if (typeof this[k] !== 'function') o[k] = this[k];
	return o;
});
function entry(C, name, type, start, dur, extra) {
	var e = Object.create(C.prototype), k;
	hide(e, '_name', String(name));
	hide(e, '_entryType', type);
	hide(e, '_startTime', start);
	hide(e, '_duration', dur);
	if (extra) for (k in extra) D(e, k, { value: extra[k], enumerable: true, configurable: true });
	return e;
}
var Mark = cls('PerformanceMark', Entry);
var Measure = cls('PerformanceMeasure', Entry);
var Resource = cls('PerformanceResourceTiming', Entry);
var Nav = cls('PerformanceNavigationTiming', Resource);
cls('PerformancePaintTiming', Entry);
D(Mark.prototype, 'detail', { configurable: true, enumerable: true,
	get: function () { return this._detail === undefined ? null : this._detail; } });
D(Measure.prototype, 'detail', { configurable: true, enumerable: true,
	get: function () { return this._detail === undefined ? null : this._detail; } });

/* ---- timing (legacy) and the navigation entry ---- */
var T = cls('PerformanceTiming');
var times = {};
var TK = ['navigationStart', 'unloadEventStart', 'unloadEventEnd',
	'redirectStart', 'redirectEnd', 'fetchStart', 'domainLookupStart',
	'domainLookupEnd', 'connectStart', 'connectEnd', 'secureConnectionStart',
	'requestStart', 'responseStart', 'responseEnd', 'domLoading',
	'domInteractive', 'domContentLoadedEventStart',
	'domContentLoadedEventEnd', 'domComplete', 'loadEventStart',
	'loadEventEnd'];
/* the fetch happened before this page's script context existed: the
 * network phases are all given as the navigation start */
['navigationStart', 'fetchStart', 'domainLookupStart', 'domainLookupEnd',
	'connectStart', 'connectEnd', 'requestStart', 'responseStart',
	'responseEnd', 'domLoading'].forEach(function (k) { times[k] = 0; });
var timing = Object.create(T.prototype);
TK.forEach(function (k) {
	D(T.prototype, k, { configurable: true, enumerable: true, get: function () {
		return times[k] === undefined ? 0 : Math.round(origin + times[k]);
	} });
});
hide(T.prototype, 'toJSON', function () {
	var o = {};
	TK.forEach(function (k) { o[k] = timing[k]; });
	return o;
});
var PN = cls('PerformanceNavigation');
var navigation = Object.create(PN.prototype);
['TYPE_NAVIGATE', 'TYPE_RELOAD', 'TYPE_BACK_FORWARD'].forEach(function (k, i) {
	D(PN, k, { value: i, enumerable: true });
	D(PN.prototype, k, { value: i, enumerable: true });
});
D(PN.prototype, 'TYPE_RESERVED', { value: 255, enumerable: true });
D(PN.prototype, 'type', { configurable: true, enumerable: true, get: function () { return 0; } });
D(PN.prototype, 'redirectCount', { configurable: true, enumerable: true, get: function () { return 0; } });
hide(PN.prototype, 'toJSON', function () { return { type: 0, redirectCount: 0 }; });

var navEntry = entry(Nav, g.location ? g.location.href : '', 'navigation', 0, 0, {
	initiatorType: 'navigation', nextHopProtocol: '', renderBlockingStatus:
	'non-blocking', workerStart: 0, redirectStart: 0, redirectEnd: 0,
	fetchStart: 0, domainLookupStart: 0, domainLookupEnd: 0, connectStart: 0,
	connectEnd: 0, secureConnectionStart: 0, requestStart: 0,
	responseStart: 0, responseEnd: 0, transferSize: 0, encodedBodySize: 0,
	decodedBodySize: 0, responseStatus: 200, serverTiming: [],
	unloadEventStart: 0, unloadEventEnd: 0, type: 'navigate', redirectCount: 0,
	activationStart: 0, criticalCHRestart: 0 });
['domInteractive', 'domContentLoadedEventStart', 'domContentLoadedEventEnd',
	'domComplete', 'loadEventStart', 'loadEventEnd'].forEach(function (k) {
	D(navEntry, k, { enumerable: true, configurable: true,
		get: function () { return times[k] === undefined ? 0 : times[k]; } });
});
D(navEntry, '_duration', { configurable: true, get: function () {
	return times.loadEventEnd === undefined ? 0 : times.loadEventEnd;
} });
function stamp(keys) { var t = now(); keys.forEach(function (k) { if (times[k] === undefined) times[k] = t; }); }
if (g.document && g.document.addEventListener) {
	g.document.addEventListener('readystatechange', function () {
		if (g.document.readyState === 'interactive') stamp(['domInteractive']);
		if (g.document.readyState === 'complete') stamp(['domInteractive', 'domComplete']);
	});
	g.document.addEventListener('DOMContentLoaded', function () {
		stamp(['domInteractive', 'domContentLoadedEventStart', 'domContentLoadedEventEnd']);
	});
}
if (g.addEventListener) g.addEventListener('load', function () {
	stamp(['domInteractive', 'domContentLoadedEventStart',
		'domContentLoadedEventEnd', 'domComplete', 'loadEventStart']);
	setTimeout(function () { stamp(['loadEventEnd']); }, 0);
});

/* ---- the entry buffer ---- */
var marks = [], measures = [];
function all() {
	return [navEntry].concat(marks, measures).sort(function (a, b) {
		return a.startTime - b.startTime;
	});
}
function byType(t) {
	switch (String(t)) {
	case 'navigation': return [navEntry];
	case 'mark': return marks.slice();
	case 'measure': return measures.slice();
	}
	return [];
}
function byName(n, t) {
	return (t === undefined ? all() : byType(t)).filter(function (e) { return e.name === String(n); });
}
function markTime(m) {
	if (typeof m === 'number') return m;
	if (typeof m === 'string') {
		if (TK.indexOf(m) >= 0) {
			if (times[m] === undefined) throw new DOMException(m + ' has not happened yet', 'InvalidAccessError');
			return times[m];
		}
		for (var i = marks.length - 1; i >= 0; i--) if (marks[i].name === m) return marks[i].startTime;
		throw new DOMException("The mark '" + m + "' does not exist.", 'SyntaxError');
	}
	throw new TypeError('bad mark');
}
function setP(k, v) { D(P, k, { value: v, writable: true, configurable: true, enumerable: true }); }
setP('now', now);
D(P, 'timeOrigin', { get: function () { return origin; }, configurable: true, enumerable: true });
D(P, 'timing', { get: function () { return timing; }, configurable: true, enumerable: true });
D(P, 'navigation', { get: function () { return navigation; }, configurable: true, enumerable: true });
setP('getEntries', function () { return all(); });
setP('getEntriesByType', function (t) { return byType(t); });
setP('getEntriesByName', function (n, t) { return byName(n, t); });
setP('mark', function (name, o) {
	if (arguments.length < 1) throw new TypeError('mark needs a name');
	if (TK.indexOf(String(name)) >= 0) throw new DOMException(name + ' is a timing attribute', 'SyntaxError');
	var t = o && o.startTime !== undefined ? Number(o.startTime) : now();
	if (t < 0) throw new TypeError('negative startTime');
	var e = entry(Mark, name, 'mark', t, 0);
	if (o && o.detail !== undefined) hide(e, '_detail', structuredCloneSafe(o.detail));
	marks.push(e);
	notify(e);
	return e;
});
function structuredCloneSafe(v) {
	try { return typeof g.structuredClone === 'function' ? g.structuredClone(v) : v; }
	catch (x) { return v; }
}
setP('measure', function (name, a, b) {
	var s = 0, e = now(), detail;
	if (arguments.length < 1) throw new TypeError('measure needs a name');
	if (a !== null && typeof a === 'object') {
		if (a.start !== undefined) s = markTime(a.start);
		if (a.end !== undefined) e = markTime(a.end);
		if (a.duration !== undefined) {
			if (a.start !== undefined) e = s + Number(a.duration);
			else s = e - Number(a.duration);
		}
		detail = a.detail;
	} else {
		if (a !== undefined) s = markTime(a);
		if (b !== undefined) e = markTime(b);
	}
	var m = entry(Measure, name, 'measure', s, e - s);
	if (detail !== undefined) hide(m, '_detail', structuredCloneSafe(detail));
	measures.push(m);
	notify(m);
	return m;
});
setP('clearMarks', function (n) {
	marks = n === undefined ? [] : marks.filter(function (e) { return e.name !== String(n); });
});
setP('clearMeasures', function (n) {
	measures = n === undefined ? [] : measures.filter(function (e) { return e.name !== String(n); });
});
setP('clearResourceTimings', function () {});
setP('setResourceTimingBufferSize', function () {});
setP('toJSON', function () {
	return { timeOrigin: origin, timing: timing.toJSON(), navigation: navigation.toJSON() };
});

/* ---- PerformanceObserver ---- */
var observers = [];
var List = cls('PerformanceObserverEntryList');
function mkList(entries) {
	var l = Object.create(List.prototype);
	hide(l, '_e', entries.slice().sort(function (a, b) { return a.startTime - b.startTime; }));
	return l;
}
hide(List.prototype, 'getEntries', function () { return this._e.slice(); });
hide(List.prototype, 'getEntriesByType', function (t) {
	return this._e.filter(function (e) { return e.entryType === String(t); });
});
hide(List.prototype, 'getEntriesByName', function (n, t) {
	return this._e.filter(function (e) {
		return e.name === String(n) && (t === undefined || e.entryType === String(t));
	});
});
var SUPPORTED = ['mark', 'measure', 'navigation'];
function PerformanceObserver(cb) {
	if (!new.target) throw new TypeError("Constructor requires 'new'");
	if (typeof cb !== 'function') throw new TypeError('PerformanceObserver needs a callback');
	hide(this, '_cb', cb);
	hide(this, '_types', []);
	hide(this, '_queue', []);
	hide(this, '_sched', false);
}
var OP = PerformanceObserver.prototype;
function deliver(o) {
	o._sched = false;
	if (!o._queue.length) return;
	var q = o._queue;
	o._queue = [];
	try { o._cb.call(o, mkList(q), o, { droppedEntriesCount: 0 }); }
	catch (e) { setTimeout(function () { throw e; }, 0); }
}
function queue(o, e) {
	o._queue.push(e);
	if (!o._sched) {
		o._sched = true;
		setTimeout(function () { deliver(o); }, 0);
	}
}
function notify(e) {
	observers.forEach(function (o) { if (o._types.indexOf(e.entryType) >= 0) queue(o, e); });
}
hide(OP, 'observe', function (opt) {
	opt = opt || {};
	var types, self = this;
	if (opt.entryTypes !== undefined) {
		if (opt.type !== undefined) throw new TypeError('entryTypes and type together');
		types = Array.from(opt.entryTypes).map(String);
	} else if (opt.type !== undefined) {
		types = [String(opt.type)];
	} else {
		throw new TypeError('observe needs entryTypes or type');
	}
	types = types.filter(function (t) { return SUPPORTED.indexOf(t) >= 0; });
	types.forEach(function (t) { if (self._types.indexOf(t) < 0) self._types.push(t); });
	if (observers.indexOf(this) < 0) observers.push(this);
	if (opt.buffered && opt.type !== undefined)
		byType(opt.type).forEach(function (e) { queue(self, e); });
});
hide(OP, 'disconnect', function () {
	var i = observers.indexOf(this);
	if (i >= 0) observers.splice(i, 1);
	this._types = [];
	this._queue = [];
});
hide(OP, 'takeRecords', function () {
	var q = this._queue;
	this._queue = [];
	return q;
});
D(PerformanceObserver, 'supportedEntryTypes', { configurable: true, enumerable: true,
	get: function () { return Object.freeze(SUPPORTED.slice()); } });
D(OP, Symbol.toStringTag, { value: 'PerformanceObserver', configurable: true });
D(g, 'PerformanceObserver', { value: PerformanceObserver, writable: true, configurable: true });
})();

/* ==== Shadow DOM drawn (JS phase batch 3). attachShadow's fragment is
 * registered natively (__nsAttachShadow -> box_shadow_attach), and box
 * construction draws the flat tree: shadow children instead of the
 * host's light ones, and each <slot> showing the light nodes assigned
 * to it. Styles: <style> elements in shadow roots, their adopted sheets
 * and document.adoptedStyleSheets are collected into one document sheet,
 * shadow rules scoped to the host's tag (:host, :host(), :host-context()
 * and ::slotted() rewritten). This is not encapsulation: page rules
 * still reach into shadow trees, and two components of one tag share
 * their rules (which is what they normally are anyway).
 * Also: declarative <template shadowrootmode>, ShadowRoot.innerHTML,
 * slot.assignedNodes()/assignedElements(), element.assignedSlot. */
(function () {
var g = globalThis, D = Object.defineProperty, doc = g.document;
if (!doc || g.__nsShadow) return;
D(g, '__nsShadow', { value: 1 });
var HP = g.HTMLElement && g.HTMLElement.prototype;
var attachNative = typeof g.__nsAttachShadow === 'function' ? g.__nsAttachShadow : null;
try { delete g.__nsAttachShadow; } catch (e) {}
var orig = HP && HP.attachShadow;
if (typeof orig !== 'function') return;
function hidden(o, k, v) { D(o, k, { value: v, writable: true, configurable: true }); }

var roots = [];	/* shadow roots made here, for the style collector */
var SR = g.ShadowRoot;
if (typeof SR !== 'function' || !SR.prototype) {
	SR = function ShadowRoot() { throw new TypeError('Illegal constructor'); };
	D(g, 'ShadowRoot', { value: SR, writable: true, configurable: true });
}
D(SR, Symbol.hasInstance, { configurable: true, value: function (o) {
	return !!(o && o.nodeType === 11 && o.__nsRoot === true);
} });

hidden(HP, 'attachShadow', function (init) {
	var f = orig.call(this, init), self = this;
	hidden(f, '__nsRoot', true);
	hidden(f, 'delegatesFocus', !!(init && init.delegatesFocus));
	hidden(f, 'clonable', !!(init && init.clonable));
	hidden(f, 'serializable', !!(init && init.serializable));
	hidden(f, 'slotAssignment', init && init.slotAssignment === 'manual' ? 'manual' : 'named');
	roots.push(f);
	wrapRoot(f);
	if (attachNative) attachNative(this, f);
	schedule();
	return f;
});

/* ---- ShadowRoot members on the fragments made here ---- */
var fr = doc.createDocumentFragment(), FP = Object.getPrototypeOf(fr);
function rootOnly(name, desc) {
	if (!FP || name in FP) return;
	D(FP, name, desc);
}
rootOnly('innerHTML', { configurable: true,
	get: function () {
		var s = '', c;
		for (c = this.firstChild; c; c = c.nextSibling) {
			if (c.nodeType === 1) s += c.outerHTML;
			else if (c.nodeType === 3) s += String(c.data).replace(/&/g, '&amp;')
				.replace(/</g, '&lt;').replace(/>/g, '&gt;');
			else if (c.nodeType === 8) s += '<!--' + c.data + '-->';
		}
		return s;
	},
	set: function (v) {
		var d = doc.createElement('div');
		while (this.firstChild) this.removeChild(this.firstChild);
		d.innerHTML = String(v);
		while (d.firstChild) this.appendChild(d.firstChild);
		if (this.__nsRoot) schedule();
	} });
rootOnly('getHTML', { configurable: true, writable: true,
	value: function () { return this.innerHTML; } });
rootOnly('setHTMLUnsafe', { configurable: true, writable: true,
	value: function (h) { this.innerHTML = h; } });
rootOnly('activeElement', { configurable: true, get: function () {
	var a = doc.activeElement;
	return a && this.contains && this.contains(a) ? a : null;
} });
rootOnly('styleSheets', { configurable: true, get: function () {
	var a = [], s = this.querySelectorAll ? this.querySelectorAll('style') : [], i;
	for (i = 0; i < s.length; i++) if (s[i].sheet) a.push(s[i].sheet);
	return a;
} });
rootOnly('fullscreenElement', { configurable: true, get: function () { return null; } });
rootOnly('onslotchange', { configurable: true, writable: true, value: null });

/* insertions into a shadow root may bring <style> elements */
['appendChild', 'insertBefore', 'replaceChild', 'append', 'prepend',
	'replaceChildren'].forEach(function (k) {
	var f = FP && FP[k];
	if (typeof f !== 'function') return;
	hidden(FP, k, function () {
		var r = f.apply(this, arguments);
		if (this.__nsRoot) schedule();
		return r;
	});
});

/* custom elements in shadow trees: the registry's MutationObserver
 * watches the document only, so nodes put into (or taken out of) a
 * shadow tree, and attribute changes there, are reported to it here */
var ceIns = g.__nsCEIns, ceRem = g.__nsCERem, ceAttr = g.__nsCEAttr;
function inShadow(n) {
	var k = 0;
	while (n && n.parentNode && k++ < 4096) n = n.parentNode;
	return !!(n && n.nodeType === 11 && n.__nsRoot);
}
function nodesOf(args) {
	var out = [], i, a, c;
	for (i = 0; i < args.length; i++) {
		a = args[i];
		if (!a || typeof a !== 'object' || typeof a.nodeType !== 'number') continue;
		if (a.nodeType === 11) for (c = a.firstChild; c; c = c.nextSibling) out.push(c);
		else out.push(a);
	}
	return out;
}
/* fragments carry their own copies of the node methods (not inherited),
 * so each shadow root's are wrapped as it is made: the style collector
 * and the custom element registry hear of what goes in and out */
function wrapRoot(f) {
	['appendChild', 'insertBefore', 'replaceChild', 'append', 'prepend',
		'replaceChildren', 'removeChild'].forEach(function (k) {
		var m = f[k];
		if (typeof m !== 'function' || m.__nsRw) return;
		var w = function () {
			var ns = k === 'removeChild' ? [] : nodesOf(arguments), olds = [], i, r;
			if (k === 'replaceChild' || k === 'removeChild')
				olds.push(arguments[k === 'removeChild' ? 0 : 1]);
			else if (k === 'replaceChildren')
				olds = Array.prototype.slice.call(this.childNodes);
			r = m.apply(this, arguments);
			schedule();
			if (ceRem) for (i = 0; i < olds.length; i++)
				if (olds[i] && !olds[i].parentNode) ceRem(olds[i]);
			if (ceIns) for (i = 0; i < ns.length; i++)
				if (ns[i].parentNode) ceIns(ns[i]);
			return r;
		};
		hidden(w, '__nsRw', true);
		hidden(f, k, w);
	});
}
function ownerOf(o, k) {
	while (o && !Object.prototype.hasOwnProperty.call(o, k)) o = Object.getPrototypeOf(o);
	return o;
}
if (typeof ceIns === 'function') (function () {
	var probe = doc.createElement('div');
	function wrapIns(o, k, removes) {
		var f = o && o[k];
		if (o === probe || typeof f !== 'function' || f.__nsCEw) return;
		var w = function () {
			if (!roots.length) return f.apply(this, arguments);	/* no shadow trees yet */
			var ns = nodesOf(arguments), old = null, i, r;
			if (removes === 'arg1' && arguments[1]) old = arguments[1];
			else if (removes === 'self') old = this;
			r = f.apply(this, arguments);
			if (old && old !== ns[0] && !old.parentNode && ceRem) ceRem(old);
			for (i = 0; i < ns.length; i++) if (inShadow(ns[i])) ceIns(ns[i]);
			return r;
		};
		hidden(w, '__nsCEw', true);
		hidden(o, k, w);
	}
	[['appendChild'], ['insertBefore'], ['replaceChild', 'arg1'], ['append'],
		['prepend'], ['before'], ['after'], ['replaceWith', 'self']].forEach(function (e) {
		wrapIns(ownerOf(probe, e[0]), e[0], e[1]);
		wrapIns(ownerOf(FP, e[0]), e[0], e[1]);
	});
	['removeChild', 'remove'].forEach(function (k) {
		[ownerOf(probe, k), ownerOf(FP, k)].forEach(function (o) {
			var f = o && o[k];
			if (o === probe || typeof f !== 'function' || f.__nsCEw) return;
			var w = function (c) {
				var n = k === 'remove' ? this : c, was = roots.length && n && ceRem && inShadow(n);
				var r = f.apply(this, arguments);
				if (was) ceRem(n);
				return r;
			};
			hidden(w, '__nsCEw', true);
			hidden(o, k, w);
		});
	});
	if (typeof ceAttr === 'function') ['setAttribute', 'removeAttribute', 'toggleAttribute'].forEach(function (k) {
		var o = ownerOf(probe, k), f = o && o[k];
		if (o === probe || typeof f !== 'function' || f.__nsCEw) return;
		var w = function (name) {
			if (!roots.length || !this.__ce || !inShadow(this)) return f.apply(this, arguments);
			var nm = String(name).toLowerCase(), old = this.getAttribute(nm);
			var r = f.apply(this, arguments);
			if (old !== this.getAttribute(nm)) ceAttr(this, nm, old);
			return r;
		};
		hidden(w, '__nsCEw', true);
		hidden(o, k, w);
	});
})();

/* feature tests look on Element.prototype (webcomponents-loader picks its
 * ShadyDOM polyfill without both) */
if (g.Element && g.Element.prototype) {
	if (!('attachShadow' in g.Element.prototype))
		hidden(g.Element.prototype, 'attachShadow', function (init) { return HP.attachShadow.call(this, init); });
	if (!('getRootNode' in g.Element.prototype) && g.Node && g.Node.prototype.getRootNode)
		hidden(g.Element.prototype, 'getRootNode', g.Node.prototype.getRootNode);
}
/* getRootNode({composed}) and isConnected cross shadow roots */
(function () {
	var NPr = g.Node && g.Node.prototype, gr = NPr && NPr.getRootNode;
	if (typeof gr !== 'function') return;
	hidden(NPr, 'getRootNode', function (o) {
		var n = this, k = 0;
		while (k++ < 4096) {
			while (n.parentNode) n = n.parentNode;
			if (o && o.composed && n.nodeType === 11 && n.__nsRoot && n.host) n = n.host;
			else break;
		}
		return n;
	});
	var ic = Object.getOwnPropertyDescriptor(NPr, 'isConnected');
	if (ic && ic.get) D(NPr, 'isConnected', { configurable: true, get: function () {
		var n = this.getRootNode({ composed: true });
		return !!(n && (n.nodeType === 9 || n === doc || n === doc.documentElement));
	} });
})();
/* and so may a change of a shadow root's adopted sheets */
(function () {
	var d = FP && Object.getOwnPropertyDescriptor(FP, 'adoptedStyleSheets');
	if (d && d.set) D(FP, 'adoptedStyleSheets', { configurable: true, get: d.get,
		set: function (v) { d.set.call(this, v); schedule(); } });
	var dd = Object.getOwnPropertyDescriptor(doc, 'adoptedStyleSheets');
	if (dd && dd.set) D(doc, 'adoptedStyleSheets', { configurable: true, get: dd.get,
		set: function (v) { dd.set.call(this, v); schedule(); } });
})();

/* ---- slots ---- */
function slotName(n) {
	if (n.nodeType === 3) return '';
	if (n.nodeType !== 1) return null;
	return n.getAttribute('slot') || '';
}
function firstSlot(root, name) {
	var s = root.querySelectorAll ? root.querySelectorAll('slot') : [], i;
	for (i = 0; i < s.length; i++)
		if ((s[i].getAttribute('name') || '') === name) return s[i];
	return null;
}
function hostOf(n) {
	while (n && n.nodeType !== 11) n = n.parentNode;
	return n && n.__nsRoot ? n.host : null;
}
function assigned(slot) {
	var h = hostOf(slot), out = [], c, nm, root;
	if (!h) return out;
	root = h.__sr;
	for (c = h.firstChild; c; c = c.nextSibling) {
		nm = slotName(c);
		if (nm !== null && firstSlot(root, nm) === slot) out.push(c);
	}
	return out;
}
var SlotP = g.HTMLSlotElement && g.HTMLSlotElement.prototype;
if (SlotP) {
	hidden(SlotP, 'assignedNodes', function (o) {
		var a = assigned(this);
		if (o && o.flatten && !a.length) {
			for (var c = this.firstChild; c; c = c.nextSibling) a.push(c);
		}
		return a;
	});
	hidden(SlotP, 'assignedElements', function (o) {
		return this.assignedNodes(o).filter(function (n) { return n.nodeType === 1; });
	});
	hidden(SlotP, 'assign', function () {});
	if (!('name' in SlotP)) D(SlotP, 'name', { configurable: true,
		get: function () { return this.getAttribute('name') || ''; },
		set: function (v) { this.setAttribute('name', v); } });
}
function assignedSlot() {
	var p = this.parentNode;
	if (!p || !p.__sr || p.__sr.mode !== 'open') return null;
	var nm = slotName(this);
	return nm === null ? null : firstSlot(p.__sr, nm);
}
if (HP) D(HP, 'assignedSlot', { configurable: true, get: assignedSlot });
if (g.Text) D(g.Text.prototype, 'assignedSlot', { configurable: true, get: assignedSlot });

/* ---- styles ---- */
function sheetText(s) {
	var r, i, t = '';
	if (!s) return '';
	/* the text as written while the rules still follow it: the rules
	 * lack what libcss drops (:host, ::slotted) */
	if (typeof s.__srcText === 'string' && !s.__edited) return s.__srcText;
	try {
		r = s.cssRules;
		if (r && r.length) {
			for (i = 0; i < r.length; i++) t += (r[i].cssText || '') + '\n';
			if (t.replace(/\s/g, '')) return t;
		}
	} catch (e) {}
	return typeof s.__srcText === 'string' ? s.__srcText : '';
}
/* split a selector list on top-level commas */
function splitSel(s) {
	var out = [], d = 0, q = null, cur = '', i, c;
	for (i = 0; i < s.length; i++) {
		c = s.charAt(i);
		if (q) { cur += c; if (c === q && s.charAt(i - 1) !== '\\') q = null; continue; }
		if (c === '"' || c === "'") { q = c; cur += c; continue; }
		if (c === '(' || c === '[') d++;
		else if (c === ')' || c === ']') d--;
		if (c === ',' && d === 0) { out.push(cur); cur = ''; continue; }
		cur += c;
	}
	out.push(cur);
	return out;
}
/* the argument of fn(...) at the start of s, and what follows */
function arg(s, i) {
	var d = 0, j;
	for (j = i; j < s.length; j++) {
		if (s.charAt(j) === '(') d++;
		else if (s.charAt(j) === ')') { d--; if (!d) return [s.slice(i + 1, j), j + 1]; }
	}
	return [s.slice(i + 1), s.length];
}
function scopeOne(sel, tag) {
	var out = '', i = 0, m, a, hostOnly = false;
	sel = sel.trim();
	if (!sel) return '';
	/* :host, :host(x), :host-context(x) */
	if (/^:host-context\(/.test(sel)) {
		a = arg(sel, 13);
		return a[0].trim() + ' ' + tag + scopeRest(sel.slice(a[1]), tag);
	}
	if (/^:host\(/.test(sel)) {
		a = arg(sel, 5);
		return tag + a[0].trim() + scopeRest(sel.slice(a[1]), tag);
	}
	if (/^:host(?![\w-])/.test(sel)) return tag + scopeRest(sel.slice(5), tag);
	/* ::slotted(x) at the start: a light child of the host */
	if (/^::slotted\(/.test(sel)) {
		a = arg(sel, 9);
		return tag + ' > ' + a[0].trim() + sel.slice(a[1]);
	}
	if (sel.indexOf('::slotted(') >= 0) return tag + ' ' + slotted(sel, tag);
	return tag + ' ' + inTree(sel, tag);
}
function scopeRest(rest, tag) {
	if (!rest) return '';
	if (rest.indexOf('::slotted(') >= 0) return slotted(rest, tag);
	/* :host(...) followed by a descendant: that one is in the tree */
	return /^\s*[\s>+~]/.test(rest) ? inTree(rest, tag) : rest;
}
/* sel with its subject limited to the host's own shadow tree:
 * [data-nstree=tag] is answered by css/select.c (no such attribute is
 * set). Without it a component's "a:link { display: block }" reached
 * the links of every component nested in it, as our selector matching
 * steps from a shadow root to its host (archive.org's media icons). */
function inTree(sel, tag) {
	var mark = '[data-nstree="' + tag + '"]', d = 0, q = null, i, c, last = 0, pe = -1;
	for (i = 0; i < sel.length; i++) {
		c = sel.charAt(i);
		if (q) { if (c === q && sel.charAt(i - 1) !== '\\') q = null; continue; }
		if (c === '"' || c === "'") { q = c; continue; }
		if (c === '(' || c === '[') d++;
		else if (c === ')' || c === ']') d--;
		else if (!d && (c === ' ' || c === '>' || c === '+' || c === '~')) { last = i + 1; pe = -1; }
		else if (!d && c === ':' && pe < 0 && i >= last &&
				(sel.charAt(i + 1) === ':' ||
				/^:(before|after|first-line|first-letter)\b/i.test(sel.slice(i))))
			pe = i;
	}
	sel = sel.replace(/\s+$/, '');
	if (pe >= 0 && pe < sel.length) return sel.slice(0, pe) + mark + sel.slice(pe);
	return sel + mark;
}
/* x::slotted(y) inside a selector: y is a light child of the host */
function slotted(s, tag) {
	var i = s.indexOf('::slotted(');
	if (i < 0) return s;
	var a = arg(s, i + 9);
	return tag + ' > ' + a[0].trim() + s.slice(a[1]);
}
/* rewrite a style sheet's text with every rule scoped to tag */
function scopeCss(text, tag) {
	var out = '', i = 0, n = text.length, start, d, j, pre, body, c, q;
	text = text.replace(/\/\*[\s\S]*?\*\//g, '');
	n = text.length;
	while (i < n) {
		start = i;
		/* prelude up to { or ; */
		q = null;
		while (i < n) {
			c = text.charAt(i);
			if (q) { if (c === q) q = null; i++; continue; }
			if (c === '"' || c === "'") { q = c; i++; continue; }
			if (c === '{' || c === ';') break;
			i++;
		}
		pre = text.slice(start, i).trim();
		if (i >= n) break;
		if (text.charAt(i) === ';') { out += pre + ';\n'; i++; continue; }
		/* block */
		d = 0;
		for (j = i; j < n; j++) {
			c = text.charAt(j);
			if (c === '{') d++;
			else if (c === '}') { d--; if (!d) break; }
		}
		body = text.slice(i + 1, j);
		i = j + 1;
		if (pre.charAt(0) === '@') {
			if (/^@(media|supports|container|layer|document|scope)\b/i.test(pre))
				out += pre + ' {\n' + scopeCss(body, tag) + '}\n';
			else
				out += pre + ' {' + body + '}\n';
		} else if (pre) {
			out += splitSel(pre).map(function (x) { return scopeOne(x, tag); })
				.filter(Boolean).join(', ') + ' {' + body + '}\n';
		}
	}
	return out;
}
var styleEl = null, pending = false, lastCss = '';
function schedule() {
	if (pending) return;
	pending = true;
	setTimeout(sync, 0);
}
function sync() {
	var css = '', seen = {}, i, r, tag, s, k, t, list;
	pending = false;
	/* document.adoptedStyleSheets: page-wide */
	list = doc.adoptedStyleSheets || [];
	for (i = 0; i < list.length; i++) css += sheetText(list[i]) + '\n';
	for (i = 0; i < roots.length; i++) {
		r = roots[i];
		if (!r.host || !r.host.isConnected) continue;
		tag = String(r.host.tagName).toLowerCase();
		s = (r.__as || []).map(sheetText);
		list = r.querySelectorAll ? r.querySelectorAll('style') : [];
		for (k = 0; k < list.length; k++) s.push(list[k].textContent || '');
		for (k = 0; k < s.length; k++) {
			t = tag + '\u0000' + s[k];
			if (seen[t] || !s[k]) continue;
			seen[t] = 1;
			css += '/* ' + tag + ' */\n' + scopeCss(s[k], tag);
		}
	}
	if (css === lastCss) return;
	lastCss = css;
	if (!styleEl) {
		styleEl = doc.createElement('style');
		styleEl.setAttribute('data-ns-shadow-styles', '');
	}
	styleEl.textContent = css;
	if (!styleEl.parentNode) {
		var h = doc.head || doc.documentElement;
		if (h) h.appendChild(styleEl);
	}
}
D(g, '__nsShadowScope', { value: scopeCss, configurable: true });

/* ---- declarative shadow DOM: <template shadowrootmode> ---- */
function declarative() {
	var t = doc.querySelectorAll('template[shadowrootmode]'), i, p, f, mode, c;
	for (i = 0; i < t.length; i++) {
		p = t[i].parentNode;
		if (!p || p.nodeType !== 1 || p.__sr) continue;
		mode = t[i].getAttribute('shadowrootmode') === 'closed' ? 'closed' : 'open';
		try { f = p.attachShadow({ mode: mode }); } catch (e) { continue; }
		c = t[i].content;
		if (c) while (c.firstChild) f.appendChild(c.firstChild);
		else while (t[i].firstChild) f.appendChild(t[i].firstChild);
		p.removeChild(t[i]);
	}
}
if (doc.readyState === 'loading') doc.addEventListener('DOMContentLoaded', declarative);
else declarative();
if (g.addEventListener) g.addEventListener('load', schedule);
})();

/* ==== TreeWalker and NodeIterator (JS phase batch 3), after the DOM
 * spec's traversal algorithms. The earlier stub walked elements and text
 * only, so lit-html (whose template markers are comments, walked with
 * whatToShow 133) never found its parts and rendered nothing. Not done:
 * a NodeIterator is not moved when its reference node is removed. */
(function () {
var g = globalThis, doc = g.document, D = Object.defineProperty;
if (!doc || g.__nsTW) return;
D(g, '__nsTW', { value: 1 });
function hidden(o, k, v) { D(o, k, { value: v, writable: true, configurable: true }); }
function isNode(n) { return !!(n && typeof n === 'object' && typeof n.nodeType === 'number'); }

var NF = g.NodeFilter;
if (!NF || typeof NF !== 'object' && typeof NF !== 'function') {
	NF = {};
	hidden(g, 'NodeFilter', NF);
}
[['FILTER_ACCEPT', 1], ['FILTER_REJECT', 2], ['FILTER_SKIP', 3],
	['SHOW_ALL', 0xFFFFFFFF], ['SHOW_ELEMENT', 1], ['SHOW_ATTRIBUTE', 2],
	['SHOW_TEXT', 4], ['SHOW_CDATA_SECTION', 8], ['SHOW_ENTITY_REFERENCE', 16],
	['SHOW_ENTITY', 32], ['SHOW_PROCESSING_INSTRUCTION', 64], ['SHOW_COMMENT', 128],
	['SHOW_DOCUMENT', 256], ['SHOW_DOCUMENT_TYPE', 512],
	['SHOW_DOCUMENT_FRAGMENT', 1024], ['SHOW_NOTATION', 2048]].forEach(function (c) {
	try { D(NF, c[0], { value: c[1], enumerable: true, configurable: true }); } catch (e) {}
});

/* "filter a node": 1 accept, 2 reject, 3 skip */
function accept(t, n) {
	var f = t.__f, r;
	if (t.__active) throw new DOMException('the filter is already running', 'InvalidStateError');
	if (!((t.__w >>> 0) & (1 << (n.nodeType - 1)))) return 3;
	if (f === null || f === undefined) return 1;
	t.__active = true;
	try {
		if (typeof f === 'function') r = f(n);
		else if (typeof f.acceptNode === 'function') r = f.acceptNode(n);
		else throw new TypeError('NodeFilter has no acceptNode');
	} finally { t.__active = false; }
	return Number(r) >>> 0 & 0xFFFF;
}

function TreeWalker() { throw new TypeError('Illegal constructor'); }
function NodeIterator() { throw new TypeError('Illegal constructor'); }
var TWP = TreeWalker.prototype, NIP = NodeIterator.prototype;
[TWP, NIP].forEach(function (P) {
	D(P, 'root', { configurable: true, enumerable: true, get: function () { return this.__r; } });
	D(P, 'whatToShow', { configurable: true, enumerable: true, get: function () { return this.__w >>> 0; } });
	D(P, 'filter', { configurable: true, enumerable: true, get: function () { return this.__f; } });
});
D(TWP, 'currentNode', { configurable: true, enumerable: true,
	get: function () { return this.__c; },
	set: function (n) {
		if (!isNode(n)) throw new TypeError("Failed to set 'currentNode': not a Node");
		this.__c = n;
	} });
function make(P, root, what, filter) {
	if (!isNode(root)) throw new TypeError('parameter 1 is not of type Node');
	var t = Object.create(P);
	hidden(t, '__r', root);
	hidden(t, '__w', what === undefined ? 0xFFFFFFFF : Number(what) >>> 0);
	hidden(t, '__f', filter === undefined ? null : filter);
	hidden(t, '__active', false);
	return t;
}

hidden(TWP, 'parentNode', function () {
	var n = this.__c;
	while (n && n !== this.__r) {
		n = n.parentNode;
		if (n && accept(this, n) === 1) { this.__c = n; return n; }
	}
	return null;
});
function children(t, first) {
	var n = first ? t.__c.firstChild : t.__c.lastChild, r, c, s, p;
	while (n) {
		r = accept(t, n);
		if (r === 1) { t.__c = n; return n; }
		if (r === 3) {
			c = first ? n.firstChild : n.lastChild;
			if (c) { n = c; continue; }
		}
		while (n) {
			s = first ? n.nextSibling : n.previousSibling;
			if (s) { n = s; break; }
			p = n.parentNode;
			if (!p || p === t.__r || p === t.__c) return null;
			n = p;
		}
	}
	return null;
}
hidden(TWP, 'firstChild', function () { return children(this, true); });
hidden(TWP, 'lastChild', function () { return children(this, false); });
function siblings(t, next) {
	var n = t.__c, s, r;
	if (n === t.__r) return null;
	for (;;) {
		s = next ? n.nextSibling : n.previousSibling;
		while (s) {
			n = s;
			r = accept(t, n);
			if (r === 1) { t.__c = n; return n; }
			s = next ? n.firstChild : n.lastChild;
			if (r === 2 || !s) s = next ? n.nextSibling : n.previousSibling;
		}
		n = n.parentNode;
		if (!n || n === t.__r) return null;
		if (accept(t, n) === 1) return null;
	}
}
hidden(TWP, 'nextSibling', function () { return siblings(this, true); });
hidden(TWP, 'previousSibling', function () { return siblings(this, false); });
hidden(TWP, 'previousNode', function () {
	var n = this.__c, s, r;
	while (n !== this.__r) {
		s = n.previousSibling;
		while (s) {
			n = s;
			r = accept(this, n);
			while (r !== 2 && n.lastChild) { n = n.lastChild; r = accept(this, n); }
			if (r === 1) { this.__c = n; return n; }
			s = n.previousSibling;
		}
		if (n === this.__r || !n.parentNode) return null;
		n = n.parentNode;
		if (accept(this, n) === 1) { this.__c = n; return n; }
	}
	return null;
});
hidden(TWP, 'nextNode', function () {
	var n = this.__c, r = 1, t;
	for (;;) {
		while (r !== 2 && n.firstChild) {
			n = n.firstChild;
			r = accept(this, n);
			if (r === 1) { this.__c = n; return n; }
		}
		t = n;
		n = null;
		while (t) {
			if (t === this.__r) return null;
			if (t.nextSibling) { n = t.nextSibling; break; }
			t = t.parentNode;
		}
		if (!n) return null;
		r = accept(this, n);
		if (r === 1) { this.__c = n; return n; }
	}
});

D(NIP, 'referenceNode', { configurable: true, enumerable: true, get: function () { return this.__ref; } });
D(NIP, 'pointerBeforeReferenceNode', { configurable: true, enumerable: true, get: function () { return this.__before; } });
function following(n, root) {
	if (n.firstChild) return n.firstChild;
	while (n && n !== root) {
		if (n.nextSibling) return n.nextSibling;
		n = n.parentNode;
	}
	return null;
}
function preceding(n, root) {
	var p;
	if (n === root) return null;
	p = n.previousSibling;
	if (p) {
		while (p.lastChild) p = p.lastChild;
		return p;
	}
	return n.parentNode;
}
function traverse(it, next) {
	var n = it.__ref, before = it.__before;
	for (;;) {
		if (next) {
			if (!before) { n = following(n, it.__r); if (!n) return null; }
			else before = false;
		} else {
			if (before) { n = preceding(n, it.__r); if (!n) return null; }
			else before = true;
		}
		if (accept(it, n) === 1) break;
	}
	it.__ref = n;
	it.__before = before;
	return n;
}
hidden(NIP, 'nextNode', function () { return traverse(this, true); });
hidden(NIP, 'previousNode', function () { return traverse(this, false); });
hidden(NIP, 'detach', function () {});

function createTreeWalker(root, what, filter) {
	var t = make(TWP, root, what, filter);
	hidden(t, '__c', root);
	return t;
}
function createNodeIterator(root, what, filter) {
	var t = make(NIP, root, what, filter);
	hidden(t, '__ref', root);
	hidden(t, '__before', true);
	return t;
}
hidden(g, 'TreeWalker', TreeWalker);
hidden(g, 'NodeIterator', NodeIterator);
hidden(TWP, 'constructor', TreeWalker);
hidden(NIP, 'constructor', NodeIterator);
[doc, g.Document && g.Document.prototype].forEach(function (o) {
	if (!o) return;
	try {
		hidden(o, 'createTreeWalker', createTreeWalker);
		hidden(o, 'createNodeIterator', createNodeIterator);
	} catch (e) {}
});
})();

/* ==== Web Storage (JS phase, wpt webstorage). The binding's _Storage was a
 * plain object with methods: storage.foo = 'x' and storage['foo'] never
 * reached the store, length stayed 0, Object.keys() showed internals and
 * there was no quota. Here localStorage and sessionStorage are proxies over
 * a Storage object, named properties mapping to getItem/setItem/removeItem
 * (the prototype's members win, as the spec's named properties do), the
 * items kept in a closure. localStorage still persists through
 * __storageSave, starting from what the binding loaded. Not done: storage
 * events between windows. */
(function () {
var g = globalThis, D = Object.defineProperty;
if (g.__nsStorage || typeof Proxy !== 'function') return;
D(g, '__nsStorage', { value: 1 });
var QUOTA = 5 * 1024 * 1024;	/* UTF-16 code units, keys and values */
var save = typeof g.__storageSave === 'function' ? g.__storageSave : null;
var data = new WeakMap();	/* storage object -> { m: Map, persist: bool } */

function Storage() { throw new TypeError('Illegal constructor'); }
var SP = Storage.prototype;
function st(o) {
	var d = data.get(o);
	if (!d) throw new TypeError('Illegal invocation');
	return d;
}
function persist(d) {
	if (!d.persist || !save) return;
	var o = {};
	d.m.forEach(function (v, k) { o[k] = v; });
	try { save(JSON.stringify(o)); } catch (e) {}
}
function used(d, skip) {
	var n = 0;
	d.m.forEach(function (v, k) { if (k !== skip) n += k.length + v.length; });
	return n;
}
function method(name, len, f) {
	D(f, 'name', { value: name });
	D(f, 'length', { value: len });
	D(SP, name, { value: f, writable: true, enumerable: true, configurable: true });
}
method('key', 1, function key(i) {
	var d = st(this), n;
	if (arguments.length < 1) throw new TypeError("Failed to execute 'key' on 'Storage': 1 argument required, but only 0 present.");
	n = Number(i);
	n = (n !== n || !isFinite(n)) ? 0 : Math.trunc(n) % 4294967296;
	if (n < 0) n += 4294967296;
	if (n >= d.m.size) return null;
	var k = null, j = 0;
	d.m.forEach(function (v, kk) { if (j++ === n) k = kk; });
	return k;
});
method('getItem', 1, function getItem(k) {
	var d = st(this);
	if (arguments.length < 1) throw new TypeError("Failed to execute 'getItem' on 'Storage': 1 argument required, but only 0 present.");
	k = String(k);
	return d.m.has(k) ? d.m.get(k) : null;
});
method('setItem', 2, function setItem(k, v) {
	var d = st(this);
	if (arguments.length < 2) throw new TypeError("Failed to execute 'setItem' on 'Storage': 2 arguments required, but only " + arguments.length + " present.");
	k = String(k);
	v = String(v);
	if (d.m.get(k) === v) return;
	if (used(d, k) + k.length + v.length > QUOTA)
		throw new DOMException("Failed to execute 'setItem' on 'Storage': Setting the value of '" + k + "' exceeded the quota.", 'QuotaExceededError');
	d.m.set(k, v);
	persist(d);
});
method('removeItem', 1, function removeItem(k) {
	var d = st(this);
	if (arguments.length < 1) throw new TypeError("Failed to execute 'removeItem' on 'Storage': 1 argument required, but only 0 present.");
	k = String(k);
	if (d.m.delete(k)) persist(d);
});
method('clear', 0, function clear() {
	var d = st(this);
	if (d.m.size) { d.m.clear(); persist(d); }
});
D(SP, 'length', { configurable: true, enumerable: true,
	get: function () { return st(this).m.size; } });
D(SP, Symbol.toStringTag, { value: 'Storage', configurable: true });
D(SP, 'constructor', { value: Storage, writable: true, configurable: true });

/* a named property is one the prototype chain doesn't have */
function named(t, k) {
	return typeof k === 'string' && !(k in SP) && !(k in Object.prototype) &&
		data.get(t).m.has(k);
}
function make(init, persistent) {
	var t = Object.create(SP), m = new Map(), k;
	if (init) for (k in init)
		if (Object.prototype.hasOwnProperty.call(init, k)) m.set(String(k), String(init[k]));
	var d = { m: m, persist: persistent };
	var p = new Proxy(t, {
		get: function (t, k, r) {
			if (named(t, k)) return data.get(t).m.get(k);
			return Reflect.get(t, k, r === p ? t : r);
		},
		set: function (t, k, v, r) {
			if (typeof k === 'string' && r === p) {
				SP.setItem.call(p, k, v);
				return true;
			}
			return Reflect.set(t, k, v, r);
		},
		has: function (t, k) { return named(t, k) || Reflect.has(t, k); },
		deleteProperty: function (t, k) {
			if (typeof k === 'string' && data.get(t).m.has(k)) {
				SP.removeItem.call(p, k);
				return true;
			}
			return Reflect.deleteProperty(t, k);
		},
		ownKeys: function (t) {
			var ks = [];
			data.get(t).m.forEach(function (v, k) { ks.push(k); });
			return ks.concat(Reflect.ownKeys(t).filter(function (k) { return ks.indexOf(k) < 0; }));
		},
		getOwnPropertyDescriptor: function (t, k) {
			if (typeof k === 'string' && data.get(t).m.has(k))
				return { value: data.get(t).m.get(k), writable: true,
					enumerable: true, configurable: true };
			return Reflect.getOwnPropertyDescriptor(t, k);
		},
		defineProperty: function (t, k, desc) {
			if (typeof k === 'string') {
				if (desc.get || desc.set) return false;
				SP.setItem.call(p, k, desc.value);
				return true;
			}
			return Reflect.defineProperty(t, k, desc);
		}
	});
	data.set(t, d);
	data.set(p, d);
	return p;
}
function oldItems(o) {
	try { return o && o._m ? o._m : null; } catch (e) { return null; }
}
var ls = make(oldItems(g.localStorage), true);
var ss = make(oldItems(g.sessionStorage), false);
D(g, 'Storage', { value: Storage, writable: true, configurable: true });
D(g, 'localStorage', { configurable: true, enumerable: true, get: function () { return ls; } });
D(g, 'sessionStorage', { configurable: true, enumerable: true, get: function () { return ss; } });
})();

/* ==== CompressionStream / DecompressionStream (JS phase, wpt compression):
 * TransformStreams over zlib (__nsZNew/__nsZPush/__nsZFree,
 * qjs_zlib_impl.h). Formats gzip, deflate and deflate-raw. */
(function () {
var g = globalThis, D = Object.defineProperty;
if (g.CompressionStream || typeof g.__nsZNew !== 'function') return;
var zNew = g.__nsZNew, zPush = g.__nsZPush, zFree = g.__nsZFree;
try { delete g.__nsZNew; delete g.__nsZPush; delete g.__nsZFree; } catch (e) {}
var FORMATS = ['gzip', 'deflate', 'deflate-raw'];
/* brotli: decompression only (no encoder in the tree) */
var DFORMATS = FORMATS.concat(['brotli']);
var priv = new WeakMap();

/* a BufferSource as a Uint8Array over the same bytes */
function bytes(c) {
	var buf;
	if (c instanceof ArrayBuffer) return new Uint8Array(c);
	if (ArrayBuffer.isView(c)) {
		buf = c.buffer;
		if (typeof SharedArrayBuffer === 'function' && buf instanceof SharedArrayBuffer)
			throw new TypeError('The chunk must not be backed by a SharedArrayBuffer');
		return new Uint8Array(buf, c.byteOffset, c.byteLength);
	}
	throw new TypeError('The chunk is not a BufferSource');
}

function make(self, format, decompress, name) {
	format = String(format);
	if ((decompress ? DFORMATS : FORMATS).indexOf(format) < 0)
		throw new TypeError("Failed to construct '" + name + "': Unsupported compression format: '" + format + "'");
	var TS = g.TransformStream;	/* loads the streams code */
	var id = zNew(decompress, format);
	if (id < 0) throw new TypeError("Failed to construct '" + name + "': no compressor free");
	var done = false;
	function out(ctrl, u) { if (u.byteLength) ctrl.enqueue(u); }
	var ts = new TS({
		transform: function (chunk, ctrl) {
			var u;
			try { u = bytes(chunk); }
			catch (e) { done = true; zFree(id); throw e; }
			try { out(ctrl, zPush(id, u, false)); }
			catch (e) { done = true; throw e; }
		},
		flush: function (ctrl) {
			done = true;
			out(ctrl, zPush(id, null, true));
		},
		cancel: function () { if (!done) { done = true; zFree(id); } }
	});
	priv.set(self, ts);
}

function CompressionStream(format) {
	if (!new.target) throw new TypeError("Failed to construct 'CompressionStream': Please use the 'new' operator");
	if (arguments.length < 1) throw new TypeError("Failed to construct 'CompressionStream': 1 argument required, but only 0 present.");
	make(this, format, false, 'CompressionStream');
}
function DecompressionStream(format) {
	if (!new.target) throw new TypeError("Failed to construct 'DecompressionStream': Please use the 'new' operator");
	if (arguments.length < 1) throw new TypeError("Failed to construct 'DecompressionStream': 1 argument required, but only 0 present.");
	make(this, format, true, 'DecompressionStream');
}
[CompressionStream, DecompressionStream].forEach(function (C) {
	var P = C.prototype;
	['readable', 'writable'].forEach(function (k) {
		D(P, k, { configurable: true, enumerable: true, get: function () {
			var ts = priv.get(this);
			if (!ts) throw new TypeError('Illegal invocation');
			return ts[k];
		} });
	});
	D(P, Symbol.toStringTag, { value: C.name, configurable: true });
	D(g, C.name, { value: C, writable: true, configurable: true });
});
})();

/* ==== File API (JS phase, wpt FileAPI): the Blob constructor's arguments
 * as WebIDL converts them, ahead of the native Blob (any iterable of parts,
 * USVStrings, "endings", option checks; Blob.length 0; subclassing), text()
 * without a BOM, textStream(); and FileReader as the spec has it: an
 * EventTarget, events a task later, ProgressEvents, readyState constants,
 * InvalidStateError while loading, readAsText's encoding (label, else the
 * blob type's charset, else BOM, else UTF-8). The earlier FileReader fired
 * loadstart synchronously and had no constants on instances. */
(function () {
var g = globalThis, D = Object.defineProperty;
if (g.__nsFileApi || typeof g.Blob !== 'function') return;
D(g, '__nsFileApi', { value: 1 });

function usv(s) {
	s = String(s);
	return s.toWellFormed ? s.toWellFormed() :
		s.replace(/[\ud800-\udbff](?![\udc00-\udfff])|(^|[^\ud800-\udbff])[\udc00-\udfff]/g,
			function (m, p) { return (p || '') + '\ufffd'; });
}
function isObj(v) { return v !== null && (typeof v === 'object' || typeof v === 'function'); }

/* ---- Blob ---- */
var NB = g.Blob, BP = NB.prototype;
function convParts(parts, native) {
	var out = [], a, i, p;
	if (parts === undefined) return out;
	if (!isObj(parts) || typeof parts[Symbol.iterator] !== 'function')
		throw new TypeError("Failed to construct 'Blob': The provided value cannot be converted to a sequence.");
	a = Array.from(parts);
	for (i = 0; i < a.length; i++) {
		p = a[i];
		if (p instanceof ArrayBuffer || ArrayBuffer.isView(p) || p instanceof NB) {
			out.push(p);
		} else {
			p = usv(p);
			if (native) p = p.replace(/\r\n|\r|\n/g, '\r\n');	/* Windows */
			out.push(p);
		}
	}
	return out;
}
function convOpts(o, name) {
	var type = '', endings = 'transparent';
	if (o !== undefined && o !== null) {
		if (!isObj(o)) throw new TypeError("Failed to construct '" + name + "': The provided value is not of type '" + name + "PropertyBag'.");
		endings = o.endings === undefined ? 'transparent' : String(o.endings);
		if (endings !== 'transparent' && endings !== 'native')
			throw new TypeError("Failed to construct '" + name + "': The provided value '" + endings + "' is not a valid enum value of type EndingType.");
		type = o.type === undefined ? '' : String(o.type);
	}
	return { type: type, native: endings === 'native', o: o };
}
function Blob(parts, options) {
	if (!new.target) throw new TypeError("Failed to construct 'Blob': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
	var op = convOpts(options, 'Blob');
	var b = new NB(convParts(parts, op.native), { type: op.type });
	if (new.target !== Blob) Object.setPrototypeOf(b, new.target.prototype);
	return b;
}
Blob.prototype = BP;
D(BP, 'constructor', { value: Blob, writable: true, configurable: true });
D(BP, Symbol.toStringTag, { value: 'Blob', configurable: true });
D(Blob, 'length', { value: 0 });
D(g, 'Blob', { value: Blob, writable: true, configurable: true });
g.__nsBlobParts = convParts;	/* for File below */
g.__nsBlobOpts = convOpts;

/* text(): UTF-8 decode, a leading BOM dropped (TextDecoder does) */
D(BP, 'text', { writable: true, enumerable: true, configurable: true,
	value: function text() {
		return this.arrayBuffer().then(function (b) {
			return new TextDecoder('utf-8').decode(b);
		});
	} });
if (!BP.textStream) D(BP, 'textStream', { writable: true, enumerable: true, configurable: true,
	value: function textStream() {
		var self = this;
		return new g.ReadableStream({
			start: function (c) {
				return self.text().then(function (t) {
					if (t.length) c.enqueue(t);
					c.close();
				});
			}
		});
	} });

/* File: name and lastModified over a Blob, the same argument rules */
if (typeof g.File === 'function') (function () {
	var NF = g.File, FP = NF.prototype;
	function File(bits, name, options) {
		if (!new.target) throw new TypeError("Failed to construct 'File': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
		if (arguments.length < 2) throw new TypeError("Failed to construct 'File': 2 arguments required, but only " + arguments.length + " present.");
		var op = convOpts(options, 'File'), lm;
		lm = op.o && op.o.lastModified !== undefined ? op.o.lastModified : undefined;
		var o = { type: op.type };
		if (lm !== undefined) o.lastModified = lm;
		var f = new NF(convParts(bits, op.native), usv(name), o);
		if (new.target !== File) Object.setPrototypeOf(f, new.target.prototype);
		return f;
	}
	File.prototype = FP;
	D(FP, 'constructor', { value: File, writable: true, configurable: true });
	D(File, 'length', { value: 2 });
	Object.setPrototypeOf(File, Blob);
	D(g, 'File', { value: File, writable: true, configurable: true });
})();

/* ---- FileReader ---- */
var ET = g.EventTarget;
if (typeof ET !== 'function') return;
var st = new WeakMap();
function S(o) {
	var s = st.get(o);
	if (!s) throw new TypeError('Illegal invocation');
	return s;
}
function FileReader() {
	if (!new.target) throw new TypeError("Failed to construct 'FileReader': Please use the 'new' operator, this DOM object constructor cannot be called as a function.");
	var r = Reflect.construct(ET, [], new.target);
	st.set(r, { state: 0, result: null, error: null, gen: 0, handlers: {} });
	return r;
}
var FRP = Object.create(ET.prototype);
FileReader.prototype = FRP;
D(FRP, 'constructor', { value: FileReader, writable: true, configurable: true });
D(FRP, Symbol.toStringTag, { value: 'FileReader', configurable: true });
[['EMPTY', 0], ['LOADING', 1], ['DONE', 2]].forEach(function (c) {
	D(FileReader, c[0], { value: c[1], enumerable: true });
	D(FRP, c[0], { value: c[1], enumerable: true });
});
D(FRP, 'readyState', { enumerable: true, configurable: true, get: function () { return S(this).state; } });
D(FRP, 'result', { enumerable: true, configurable: true, get: function () { return S(this).result; } });
D(FRP, 'error', { enumerable: true, configurable: true, get: function () { return S(this).error; } });
['loadstart', 'progress', 'load', 'abort', 'error', 'loadend'].forEach(function (t) {
	D(FRP, 'on' + t, { enumerable: true, configurable: true,
		get: function () { return S(this).handlers[t] || null; },
		set: function (f) {
			var s = S(this), old = s.handlers[t];
			if (old) this.removeEventListener(t, old);
			s.handlers[t] = (typeof f === 'function' || isObj(f)) ? f : null;
			if (s.handlers[t]) this.addEventListener(t, s.handlers[t]);
		} });
});
function fire(r, type, loaded, total) {
	var e;
	try { e = new g.ProgressEvent(type, { lengthComputable: total !== undefined,
		loaded: loaded || 0, total: total || 0 }); }
	catch (x) { e = new g.Event(type); }
	r.dispatchEvent(e);
}
function later(f) { setTimeout(f, 0); }
function charsetOf(type) {
	var m = /;\s*charset\s*=\s*"?([^";\s]+)/i.exec(type || '');
	return m ? m[1] : null;
}
function decodeText(buf, label, type) {
	var u = new Uint8Array(buf), enc = null;
	function ok(l) { try { new TextDecoder(l); return true; } catch (e) { return false; } }
	if (label !== undefined && label !== null && ok(String(label))) enc = String(label);
	if (!enc && charsetOf(type) && ok(charsetOf(type))) enc = charsetOf(type);
	/* a BOM wins over the encoding (the spec's "decode") */
	if (u.length >= 3 && u[0] === 0xEF && u[1] === 0xBB && u[2] === 0xBF) enc = 'utf-8';
	else if (u.length >= 2 && u[0] === 0xFE && u[1] === 0xFF) enc = 'utf-16be';
	else if (u.length >= 2 && u[0] === 0xFF && u[1] === 0xFE) enc = 'utf-16le';
	return new TextDecoder(enc || 'utf-8').decode(u);
}
function read(r, blob, kind, arg) {
	var s = S(r), gen;
	if (!(blob instanceof Blob)) throw new TypeError("Failed to execute 'read' on 'FileReader': parameter 1 is not of type 'Blob'.");
	if (s.state === 1) throw new DOMException("Failed to execute 'read' on 'FileReader': The object is already busy reading Blobs.", 'InvalidStateError');
	s.state = 1;
	s.result = null;
	s.error = null;
	gen = ++s.gen;
	var size = blob.size, type = blob.type;
	var p = blob.arrayBuffer();
	later(function () {
		if (s.gen !== gen) return;
		fire(r, 'loadstart', 0, size);
		p.then(function (buf) {
			if (s.gen !== gen) return;
			var res, u, i, bin;
			if (kind === 'buffer') res = buf;
			else if (kind === 'text') res = decodeText(buf, arg, type);
			else {
				u = new Uint8Array(buf);
				bin = '';
				for (i = 0; i < u.length; i++) bin += String.fromCharCode(u[i]);
				res = kind === 'binary' ? bin :
					'data:' + (type || 'application/octet-stream') + ';base64,' + btoa(bin);
			}
			later(function () {
				if (s.gen !== gen) return;
				fire(r, 'progress', size, size);
				s.state = 2;
				s.result = res;
				fire(r, 'load', size, size);
				if (s.gen === gen && s.state === 2) fire(r, 'loadend', size, size);
			});
		}, function (e) {
			later(function () {
				if (s.gen !== gen) return;
				s.state = 2;
				s.error = e instanceof DOMException ? e : new DOMException(String(e && e.message || e), 'NotReadableError');
				fire(r, 'error', 0, size);
				if (s.state === 2) fire(r, 'loadend', 0, size);
			});
		});
	});
}
function m(name, kind) {
	D(FRP, name, { writable: true, enumerable: true, configurable: true,
		value: { f: function (blob, arg) {
			if (arguments.length < 1) throw new TypeError("Failed to execute '" + name + "' on 'FileReader': 1 argument required, but only 0 present.");
			read(this, blob, kind, arg);
		} }.f });
}
m('readAsArrayBuffer', 'buffer');
m('readAsBinaryString', 'binary');
m('readAsText', 'text');
m('readAsDataURL', 'url');
D(FRP, 'abort', { writable: true, enumerable: true, configurable: true,
	value: function abort() {
		var s = S(this);
		if (s.state === 0 || s.state === 2) { s.result = null; return; }
		s.gen++;	/* drops the read's pending tasks */
		s.state = 2;
		s.result = null;
		fire(this, 'abort');
		if (s.state === 2) fire(this, 'loadend');
	} });
D(g, 'FileReader', { value: FileReader, writable: true, configurable: true });
})();

/* Live HTMLCollection (dom/collections): getElementsByTagName,
 * getElementsByTagNameNS, getElementsByClassName and children were static
 * arrays taken when called.  Now each is a proxy over a query that is run
 * again only when libdom's mutation serial (__nsDomSerial: bumped by every
 * insertion, removal and attribute change) has moved since the last
 * access, so loops over c[i] and c.length stay cheap.  Indices and named
 * properties (id, then name for HTML elements) as WebIDL has them. */
(function () {
var g = globalThis, D = Object.defineProperty, serial = g.__nsDomSerial;
if (typeof serial !== 'function' || typeof Proxy !== 'function' ||
		typeof WeakMap !== 'function' || !g.HTMLCollection)
	return;
delete g.__nsDomSerial;
var HC = g.HTMLCollection, HCP = HC.prototype, ST = new WeakMap(), PK = Symbol('nsColl');
var HTMLNS = 'http://www.w3.org/1999/xhtml';
function st(o) {
	var s = ST.get(o);
	if (!s) throw new TypeError('Illegal invocation');
	return s;
}
function list(s) {
	var n = serial(), r, a, i;
	if (s.ser !== n || s.l === null) {
		r = s.f();
		if (Array.isArray(r)) {
			a = r;
		} else {
			a = [];
			for (i = 0; r && i < r.length; i++) a.push(r[i]);
		}
		s.l = a;
		s.ser = n;
	}
	return s.l;
}
function isIndex(k) {
	var c;
	if (typeof k !== 'string' || !k.length || k.length > 10) return false;
	c = k.charCodeAt(0);
	if (c < 48 || c > 57 || (c === 48 && k.length > 1)) return false;
	return /^[0-9]+$/.test(k) && +k < 4294967295;
}
function names(l) {
	var out = [], seen = {}, i, e, v;
	for (i = 0; i < l.length; i++) {
		e = l[i];
		v = e.getAttribute && e.getAttribute('id');
		if (v && !seen['$' + v]) { seen['$' + v] = 1; out.push(v); }
		if (e.namespaceURI === HTMLNS || !e.namespaceURI) {
			v = e.getAttribute && e.getAttribute('name');
			if (v && !seen['$' + v]) { seen['$' + v] = 1; out.push(v); }
		}
	}
	return out;
}
function named(l, k) {
	var i, e;
	if (k === '') return null;
	for (i = 0; i < l.length; i++) {
		e = l[i];
		if (e.getAttribute('id') === k) return e;
		if ((e.namespaceURI === HTMLNS || !e.namespaceURI) &&
				e.getAttribute('name') === k)
			return e;
	}
	return null;
}
/* a named property shows only where nothing on the prototype chain has
 * that name ([LegacyUnenumerableNamedProperties], no OverrideBuiltIns) */
function namedVisible(t, k) {
	return typeof k === 'string' && !(k in t);
}
var handler = {
	get: function (t, k, r) {
		var s = ST.get(r) || ST.get(t[PK]), l, e;
		if (s && isIndex(k)) {
			l = list(s);
			return l[+k];
		}
		if (s && namedVisible(t, k) &&
				!Object.prototype.hasOwnProperty.call(t, k)) {
			e = named(list(s), k);
			if (e) return e;
		}
		return Reflect.get(t, k, r);
	},
	has: function (t, k) {
		var s = ST.get(t[PK]);
		if (isIndex(k)) return +k < list(s).length;
		if (typeof k === 'string' && named(list(s), k)) return true;
		return k in t;
	},
	set: function (t, k, v, r) {
		var s = ST.get(t[PK]);
		/* an object that only inherits from the collection gets its own
		 * property, as with any prototype */
		if (r !== t[PK]) return Reflect.set(t, k, v, r);
		if (isIndex(k)) return false;
		if (typeof k === 'string' && namedVisible(t, k) &&
				!Object.prototype.hasOwnProperty.call(t, k) &&
				named(list(s), k))
			return false;
		return Reflect.set(t, k, v, t);
	},
	defineProperty: function (t, k, d) {
		var s = ST.get(t[PK]);
		if (isIndex(k)) return false;
		if (typeof k === 'string' && !Object.prototype.hasOwnProperty.call(t, k) &&
				named(list(s), k))
			return false;
		return Reflect.defineProperty(t, k, d);
	},
	deleteProperty: function (t, k) {
		var s = ST.get(t[PK]);
		if (isIndex(k)) return !(+k < list(s).length);
		if (typeof k === 'string' && !Object.prototype.hasOwnProperty.call(t, k) &&
				named(list(s), k))
			return false;
		return Reflect.deleteProperty(t, k);
	},
	getOwnPropertyDescriptor: function (t, k) {
		var s = ST.get(t[PK]), l = list(s), e;
		if (isIndex(k)) {
			if (+k >= l.length) return undefined;
			return { value: l[+k], writable: false, enumerable: true,
				configurable: true };
		}
		if (typeof k === 'string' && namedVisible(t, k) &&
				!Object.prototype.hasOwnProperty.call(t, k)) {
			e = named(l, k);
			if (e) return { value: e, writable: false, enumerable: false,
				configurable: true };
		}
		return Reflect.getOwnPropertyDescriptor(t, k);
	},
	ownKeys: function (t) {
		var s = ST.get(t[PK]), l = list(s), out = [], i, n;
		for (i = 0; i < l.length; i++) out.push(String(i));
		n = names(l);
		for (i = 0; i < n.length; i++)
			if (!Object.prototype.hasOwnProperty.call(t, n[i])) out.push(n[i]);
		return out.concat(Reflect.ownKeys(t).filter(function (k) {
			return k !== PK;
		}));
	}
};
function make(f) {
	var t = Object.create(HCP), p;
	p = new Proxy(t, handler);
	D(t, PK, { value: p, configurable: true });
	ST.set(p, { f: f, ser: -1, l: null });
	return p;
}
/* HTMLCollection.prototype */
function M(n, f) {
	D(HCP, n, { value: f, writable: true, enumerable: true, configurable: true });
}
D(HCP, 'length', { enumerable: true, configurable: true,
	get: function () { return list(st(this)).length; } });
M('item', function item(i) {
	var l = list(st(this));
	i = Number(i) >>> 0;
	return i < l.length ? l[i] : null;
});
M('namedItem', function namedItem(k) {
	return named(list(st(this)), String(k));
});
D(HCP, Symbol.iterator, { value: Array.prototype.values, writable: true,
	configurable: true });
D(HCP, Symbol.toStringTag, { value: 'HTMLCollection', configurable: true });
D(HC, Symbol.hasInstance, { configurable: true, value: function (o) {
	return o !== null && typeof o === 'object' &&
		(ST.has(o) || HCP.isPrototypeOf(o));
} });

/* the queries */
var WS = /[\t\n\f\r ]+/;
function all(root) { return root.querySelectorAll('*'); }
function byTag(root, qsa, name) {
	var a, out = [], i, e, lo;
	name = String(name);
	if (name === '') return [];
	if (name === '*' || /^[a-z][a-z0-9\-]*$/.test(name))
		return qsa.call(root, name);
	a = qsa.call(root, '*');
	lo = name.toLowerCase();
	for (i = 0; i < a.length; i++) {
		e = a[i];
		if ((e.namespaceURI === HTMLNS || !e.namespaceURI) ?
				e.localName === lo || e.tagName === name :
				e.tagName === name || e.nodeName === name)
			out.push(e);
	}
	return out;
}
function byNS(root, qsa, ns, local) {
	var a = qsa.call(root, '*'), out = [], i, e;
	ns = ns === null || ns === undefined || ns === '' ? null : String(ns);
	local = String(local);
	for (i = 0; i < a.length; i++) {
		e = a[i];
		if ((ns === '*' || (e.namespaceURI || null) === ns) &&
				(local === '*' || e.localName === local))
			out.push(e);
	}
	return out;
}
function byClass(root, qsa, cls) {
	var want = String(cls).split(WS).filter(function (x) { return x; }),
		a, out = [], i, j, c, ok;
	if (!want.length) return [];
	if (want.every(function (x) { return /^-?[A-Za-z_][A-Za-z0-9_\-]*$/.test(x); }))
		return qsa.call(root, '.' + want.join('.'));
	a = qsa.call(root, '*');
	for (i = 0; i < a.length; i++) {
		c = ' ' + String(a[i].getAttribute('class') || '').split(WS).join(' ') + ' ';
		ok = true;
		for (j = 0; j < want.length && ok; j++)
			ok = c.indexOf(' ' + want[j] + ' ') >= 0;
		if (ok) out.push(a[i]);
	}
	return out;
}
/* the same object for the same root and arguments, as browsers give */
var CACHE = new WeakMap();
function cached(root, key, f) {
	var m = CACHE.get(root), c;
	if (!m) { m = {}; CACHE.set(root, m); }
	c = m[key];
	if (!c) c = m[key] = make(f);
	return c;
}
function owner(o, n) {
	while (o && !Object.prototype.hasOwnProperty.call(o, n))
		o = Object.getPrototypeOf(o);
	return o;
}
function install(o) {
	var qsa = o && o.querySelectorAll;
	if (!o || typeof qsa !== 'function') return;
	function def(n, f) {
		var w = owner(o, n) || o;
		D(w, n, { value: f, writable: true, configurable: true });
	}
	def('getElementsByTagName', function getElementsByTagName(name) {
		var me = this;
		name = String(name);
		return cached(this, 't:' + name, function () { return byTag(me, qsa, name); });
	});
	def('getElementsByTagNameNS', function getElementsByTagNameNS(ns, local) {
		var me = this;
		ns = ns === null || ns === undefined ? '' : String(ns);
		local = String(local);
		return cached(this, 'n:' + ns + '\u0000' + local, function () {
			return byNS(me, qsa, ns, local);
		});
	});
	def('getElementsByClassName', function getElementsByClassName(c) {
		var me = this;
		c = String(c);
		return cached(this, 'c:' + c, function () { return byClass(me, qsa, c); });
	});
}
/* the element side once, the document side for each document (it can
 * arrive after html5_dom.js ran: __nsH5Doc) */
var elDone = false, DONE = Symbol('nsCollDoc');
function setup() {
	var doc = g.document, el, cw, cd, oldChildren;
	if (!doc || typeof doc.createElement !== 'function') return;
	if (!elDone) {
		elDone = true;
		el = doc.createElement('div');
		install(el);
		/* children: the element children, live */
		cw = owner(el, 'children');
		cd = cw && Object.getOwnPropertyDescriptor(cw, 'children');
		if (cd && cd.get) {
			oldChildren = cd.get;
			D(cw, 'children', { configurable: true, enumerable: true,
				get: function () {
					var me = this;
					return cached(this, 'children', function () {
						return oldChildren.call(me);
					});
				} });
		}
	}
	if (!doc[DONE]) {
		D(doc, DONE, { value: 1 });
		install(doc);
	}
}
setup();
var prevDoc = g.__nsH5Doc;
g.__nsH5Doc = function () {
	if (typeof prevDoc === 'function') prevDoc();
	setup();
};
})();

/* EventTarget listeners and dispatch as the DOM Standard has them (wpt
 * dom/events), written from the spec for this port.
 *  - addEventListener/removeEventListener of every implementation (the
 *    binding's element, document and window ones, XHR, AbortSignal,
 *    MessagePort, EventTarget, ...) are wrapped: options (capture, once,
 *    passive, signal), handleEvent objects, no duplicates, listener errors
 *    reported (reportError), window.event set while a listener runs.  The
 *    underlying implementation gets a trampoline per listener, so events
 *    the binding fires itself (real clicks, load, XHR progress) reach the
 *    listeners as before, with these rules.
 *  - dispatchEvent of an Event made here (new Event, createEvent) runs the
 *    spec's dispatch: the path is fixed first (parents, shadow host when
 *    composed, document -> window except for load), capture listeners
 *    then bubble ones, at the target capture ones first, stopPropagation,
 *    stopImmediatePropagation, retargeting out of shadow trees, the
 *    return value.  Anything else (the binding's internal plain-object
 *    dispatches) goes to the old dispatchEvent unchanged. */
(function () {
var g = globalThis, D = Object.defineProperty, ST = g.__nsEvState;
if (!ST || typeof WeakMap !== 'function') return;
delete g.__nsEvState;
if (typeof g.__nsEvReparent === 'function') {
	g.__nsEvReparent();
	delete g.__nsEvReparent;
}
var REG = new WeakMap(), TRAMP = Symbol('nsTramp'), WRAPPED = Symbol('nsEvWrapped');
var curEvent;	/* window.event */
function report(e) {
	try {
		if (typeof g.reportError === 'function') g.reportError(e);
		else if (g.console) console.error(e);
	} catch (e2) {}
}
function flatten(o) {
	if (typeof o === 'boolean' || o === undefined || o === null)
		return { capture: !!o, once: false, passive: false, signal: null };
	if (typeof o !== 'object' && typeof o !== 'function')
		return { capture: !!o, once: false, passive: false, signal: null };
	return { capture: !!o.capture, once: !!o.once, passive: !!o.passive,
		signal: o.signal === undefined ? null : o.signal };
}
function list(t, type, make) {
	var m = REG.get(t), l;
	if (!m) {
		if (!make) return null;
		m = {};
		REG.set(t, m);
	}
	l = m['$' + type];
	if (!l && make) l = m['$' + type] = [];
	return l || null;
}
/* run one listener: the inner invoke of the spec */
function call(entry, ev, ct) {
	var prev = curEvent, s = ST.get(ev), cb = entry.cb, f, ownPD, hadPD;
	if (entry.removed) return;
	if (entry.once) removeEntry(entry);
	curEvent = ev;
	if (entry.passive) {
		if (s) s.passive = true;
		/* the binding's events can carry their own preventDefault */
		hadPD = Object.prototype.hasOwnProperty.call(ev, 'preventDefault');
		if (hadPD || !s) {
			ownPD = ev.preventDefault;
			try { D(ev, 'preventDefault', { value: function () {},
				writable: true, configurable: true }); } catch (e) {}
		}
	}
	try {
		if (typeof cb === 'function') {
			cb.call(ct, ev);
		} else {
			f = cb.handleEvent;
			if (typeof f !== 'function')
				throw new TypeError("'handleEvent' is not a function");
			f.call(cb, ev);
		}
	} catch (e) {
		report(e);
	} finally {
		if (entry.passive) {
			if (s) s.passive = false;
			if (hadPD || !s) {
				try {
					if (hadPD) D(ev, 'preventDefault', { value: ownPD,
						writable: true, configurable: true });
					else delete ev.preventDefault;
				} catch (e) {}
			}
		}
		curEvent = prev;
	}
}
function removeEntry(entry) {
	var l = list(entry.t, entry.type, false), i;
	entry.removed = true;
	if (l) {
		i = l.indexOf(entry);
		if (i >= 0) l.splice(i, 1);
	}
	if (entry.oldRemove) {
		try { entry.oldRemove.call(entry.t, entry.type, entry.tramp, entry.capture); }
		catch (e) {}
	}
}
function wrapAdd(owner, name) {
	var oldAdd = owner.addEventListener, oldRemove = owner.removeEventListener,
		oldDispatch = owner.dispatchEvent;
	if (typeof oldAdd !== 'function' || oldAdd[WRAPPED]) return;
	function addEventListener(type, cb, opts) {
		var o, l, i, e, me = this, entry;
		if (arguments.length < 2)
			throw new TypeError("'addEventListener' needs 2 arguments");
		if (cb === null || cb === undefined) return;
		if (typeof cb !== 'function' && typeof cb !== 'object')
			throw new TypeError("The listener is not an object");
		type = String(type);
		o = flatten(opts);
		if (o.signal && o.signal.aborted) return;
		l = list(this, type, true);
		for (i = 0; i < l.length; i++) {
			e = l[i];
			if (e.cb === cb && e.capture === o.capture) return;
		}
		entry = { t: this, type: type, cb: cb, capture: o.capture,
			once: o.once, passive: o.passive, removed: false,
			oldRemove: typeof oldRemove === 'function' ? oldRemove : null };
		entry.tramp = function (ev) { call(entry, ev, this === undefined || this === g && me !== g ? me : this); };
		entry.tramp[TRAMP] = entry;
		l.push(entry);
		if (o.signal && typeof o.signal.addEventListener === 'function') {
			o.signal.addEventListener('abort', function () {
				if (!entry.removed) removeEntry(entry);
			});
		}
		try { oldAdd.call(this, type, entry.tramp, o.capture); }
		catch (err) { /* the old one may refuse some targets */ }
	}
	function removeEventListener(type, cb, opts) {
		var o, l, i;
		if (arguments.length < 2)
			throw new TypeError("'removeEventListener' needs 2 arguments");
		if (cb === null || cb === undefined) return;
		type = String(type);
		o = flatten(opts);
		l = list(this, type, false);
		if (l) {
			for (i = 0; i < l.length; i++) {
				if (l[i].cb === cb && l[i].capture === o.capture) {
					removeEntry(l[i]);
					return;
				}
			}
		}
		/* one the old add registered before this wrapper existed */
		if (typeof oldRemove === 'function') oldRemove.apply(this, arguments);
	}
	function dispatchEvent(ev) {
		if (ev === null || ev === undefined ||
				(typeof ev !== 'object' && typeof ev !== 'function'))
			throw new TypeError("Failed to execute 'dispatchEvent': parameter 1 is not of type 'Event'");
		if (!ST.has(ev)) {
			/* the binding's own plain-object events */
			if (typeof oldDispatch === 'function') return oldDispatch.call(this, ev);
			return true;
		}
		return dispatch(this, ev);
	}
	addEventListener[WRAPPED] = true;
	function put(n, f) {
		try {
			D(owner, n, { value: f, writable: true, configurable: true,
				enumerable: owner !== g });
		} catch (e) {
			try { owner[n] = f; } catch (e2) {}
		}
	}
	put('addEventListener', addEventListener);
	put('removeEventListener', removeEventListener);
	put('dispatchEvent', dispatchEvent);
	/* the binding's fan-out for events it delivers (qjs_fire_dispatch)
	 * calls __msFireLocal, else dispatchEvent, meaning "run this node's
	 * listeners now": document and window have no __msFireLocal, so give
	 * them the old dispatchEvent under that name, or the spec dispatch
	 * above would start a second dispatch with the wrong target */
	/* legacy-Windows port: window inherits a __msFireLocal from a
	 * prototype, which fires that prototype's listeners and not window's,
	 * so no real mouse or key event ever reached a window listener; only
	 * window's own property counts */
	if (typeof oldDispatch === 'function' && (owner === g ?
			!Object.prototype.hasOwnProperty.call(g, '__msFireLocal') :
			!('__msFireLocal' in owner))) {
		try {
			D(owner, '__msFireLocal', { value: function (ev) {
				return oldDispatch.call(this, ev);
			}, writable: true, configurable: true });
		} catch (e) {}
	}
}

/* ---- the dispatch algorithm ---- */
function isNode(o) {
	return o !== null && typeof o === 'object' && typeof o.nodeType === 'number' &&
		o !== g;
}
function isShadowRoot(n) {
	return isNode(n) && n.nodeType === 11 && !!n.host;
}
function rootOf(n) {
	var r = n;
	while (r.parentNode) r = r.parentNode;
	return r;
}
/* is a a shadow-including inclusive ancestor of b */
function shadowAnc(a, b) {
	while (b) {
		if (b === a) return true;
		b = b.parentNode || (isShadowRoot(b) ? b.host : null);
	}
	return false;
}
function retarget(a, b) {
	var r;
	for (;;) {
		if (!isNode(a)) return a;
		r = rootOf(a);
		if (!isShadowRoot(r) || (isNode(b) && shadowAnc(r, b))) return a;
		a = r.host;
	}
}
function parentOf(n, ev, s, first) {
	var p;
	if (n === g) return null;
	if (!isNode(n)) return null;
	if (isShadowRoot(n)) {
		if (!s.composed && rootOf(first) === n) return null;
		return n.host;
	}
	if (n.nodeType === 9) {
		if (s.type === 'load' || n !== g.document) return null;
		return g;
	}
	p = n.parentNode;
	return p || null;
}
function handlerOf(n, type, l) {
	var h, i;
	try { h = n['on' + type]; } catch (e) { return null; }
	if (typeof h !== 'function' || h[TRAMP]) return null;
	if (l) for (i = 0; i < l.length; i++) if (l[i].cb === h) return null;
	/* handlers html5_dom.js's handler() keeps as a listener (h.w) */
	try {
		i = n['__nsOn_' + type];
		if (i && i.f === h) return null;
	} catch (e) {}
	return h;
}
/* listeners the old registries hold that were added before the wrappers
 * existed (html5_dom.js's own, the binding's): [fn, capture] pairs. The
 * binding keeps a capture flag index-aligned with each list. */
function oldList(node, type) {
	var out = [];
	function take(fns, caps) {
		var i, f;
		if (!fns || typeof fns.length !== 'number') return;
		for (i = 0; i < fns.length; i++) {
			f = fns[i];
			if (typeof f === 'function' && !f[TRAMP])
				out.push([f, !!(caps && caps[i]), fns]);
		}
	}
	try {
		if (node === g) {
			if (g._winListeners) take(g._winListeners[type], g._winCap && g._winCap[type]);
		} else {
			if (node._L) take(node._L[type], node._LC && node._LC[type]);
			if (node._listeners) take(node._listeners[type], node._lcap && node._lcap[type]);
			if (node._ls) take(node._ls[type], null);
		}
	} catch (e) {}
	return out;
}
function invokeAt(node, ev, s, phase, atTarget) {
	var l = list(node, s.type, false), snap = l ? l.slice() : [], i, e, h, r,
		prev, old = oldList(node, s.type);
	if (s.stop) return;
	s.currentTarget = node;
	s.eventPhase = atTarget ? 2 : phase;
	for (i = 0; i < old.length; i++) {
		if (phase === 1 ? !old[i][1] : old[i][1]) continue;
		if (old[i][2].indexOf(old[i][0]) < 0) continue;	/* removed since */
		prev = curEvent;
		curEvent = ev;
		try { old[i][0].call(node, ev); }
		catch (err) { report(err); }
		finally { curEvent = prev; }
		if (s.stopNow) return;
	}
	for (i = 0; i < snap.length; i++) {
		e = snap[i];
		if (e.removed) continue;
		if (phase === 1 && !e.capture) continue;
		if (phase === 3 && e.capture) continue;
		call(e, ev, node);
		if (s.stopNow) return;
	}
	/* the event handler attribute (onclick and friends), non-capture */
	if (phase === 3) {
		h = handlerOf(node, s.type, l);
		if (h) {
			prev = curEvent;
			curEvent = ev;
			try {
				r = h.call(node, ev);
				if (s.type === 'error' ? r === true : r === false)
					ev.preventDefault();
			} catch (err) {
				report(err);
			} finally {
				curEvent = prev;
			}
		}
	}
}
function dispatch(target, ev) {
	var s = ST.get(ev), path = [], n, i, tg, first = target, node;
	if (s.dispatching || !s.initialized)
		throw new DOMException('The event is already being dispatched or was not initialized',
			'InvalidStateError');
	s.dispatching = true;
	s.trusted = false;
	s.target = target;
	/* the path, fixed before any listener runs */
	for (n = target; n; n = parentOf(n, ev, s, first)) {
		path.push({ node: n, target: retarget(target, n) });
		if (path.length > 4096) break;
	}
	s.path = path.map(function (x) { return x.node; });
	try {
		for (i = path.length - 1; i >= 0; i--) {
			node = path[i].node;
			tg = path[i].target;
			s.target = tg;
			invokeAt(node, ev, s, 1, tg === node);
		}
		for (i = 0; i < path.length; i++) {
			node = path[i].node;
			tg = path[i].target;
			s.target = tg;
			if (tg === node) invokeAt(node, ev, s, 3, true);
			else if (s.bubbles) invokeAt(node, ev, s, 3, false);
		}
	} finally {
		s.eventPhase = 0;
		s.currentTarget = null;
		s.path = [];
		s.dispatching = false;
		s.stop = s.stopNow = false;
		/* the target as seen from outside its shadow tree */
		s.target = path.length ? path[path.length - 1].target : target;
		if (isNode(s.target) && isShadowRoot(rootOf(s.target))) s.target = null;
	}
	return !s.canceled;
}

/* window.event: the event whose listener is running */
try {
	D(g, 'event', { configurable: true, enumerable: false,
		get: function () { return curEvent; },
		set: function (v) {
			D(g, 'event', { value: v, writable: true, configurable: true });
		} });
} catch (e) {}

/* document.createEvent: real Event objects, not yet initialized */
var CE = { event: 'Event', events: 'Event', htmlevents: 'Event',
	svgevents: 'Event', customevent: 'CustomEvent', uievent: 'UIEvent',
	uievents: 'UIEvent', mouseevent: 'MouseEvent', mouseevents: 'MouseEvent',
	keyboardevent: 'KeyboardEvent', focusevent: 'FocusEvent',
	compositionevent: 'CompositionEvent', textevent: 'CompositionEvent',
	dragevent: 'DragEvent', hashchangeevent: 'HashChangeEvent',
	messageevent: 'MessageEvent', storageevent: 'StorageEvent',
	beforeunloadevent: 'BeforeUnloadEvent', devicemotionevent: 'DeviceMotionEvent',
	deviceorientationevent: 'DeviceOrientationEvent', touchevent: 'TouchEvent' };
function createEvent(iface) {
	var n = CE[String(iface).toLowerCase()], C = n && g[n], e, s;
	if (arguments.length < 1) throw new TypeError("'createEvent' needs 1 argument");
	if (typeof C !== 'function')
		throw new DOMException('The provided event type is not supported',
			'NotSupportedError');
	e = new g.Event('');
	if (C !== g.Event) Object.setPrototypeOf(e, C.prototype);
	s = ST.get(e);
	s.initialized = false;
	s.timeStamp = g.performance && performance.now ? performance.now() : Date.now();
	if (n === 'CustomEvent') s.detail = null;
	return e;
}
/* the legacy init methods the older subclasses don't have */
function initUI(proto, n, extra) {
	if (!proto || typeof proto[n] === 'function') return;
	D(proto, n, { writable: true, configurable: true, enumerable: true,
		value: function (type, bubbles, cancelable, view, detail) {
			var s = ST.get(this), i, a = arguments;
			if (!s || s.dispatching) return;
			this.initEvent(type, bubbles, cancelable);
			this.view = view === undefined ? null : view;
			this.detail = detail | 0;
			if (extra) for (i = 0; i < extra.length; i++)
				if (a.length > i + 5) this[extra[i]] = a[i + 5];
		} });
}
initUI(g.UIEvent && g.UIEvent.prototype, 'initUIEvent');
initUI(g.MouseEvent && g.MouseEvent.prototype, 'initMouseEvent',
	['screenX', 'screenY', 'clientX', 'clientY', 'ctrlKey', 'altKey',
	'shiftKey', 'metaKey', 'button', 'relatedTarget']);

/* wrap every addEventListener there is */
function owner(o, n) {
	while (o && !Object.prototype.hasOwnProperty.call(o, n))
		o = Object.getPrototypeOf(o);
	return o;
}
function wrapAll() {
	var seen = [], doc = g.document;
	function w(o) {
		o = o && owner(o, 'addEventListener');
		if (!o || seen.indexOf(o) >= 0) return;
		seen.push(o);
		wrapAdd(o);
	}
	if (doc && typeof doc.createElement === 'function') {
		w(doc.createElement('div'));
		try { w(doc.createTextNode('')); } catch (e) {}
		try { w(doc.createDocumentFragment()); } catch (e) {}
		w(doc);
	}
	w(g);
	Object.getOwnPropertyNames(g).forEach(function (n) {
		var C, d;
		if (!/^[A-Z]/.test(n)) return;
		/* a getter here is a part compiled on first use (see "Parts
		 * compiled on first use"): reading it would load the part in
		 * every realm, which costs slow machines a lot per page and
		 * frame (port).  Its classes inherit addEventListener. */
		d = Object.getOwnPropertyDescriptor(g, n);
		if (d && d.get) return;
		try { C = g[n]; } catch (e) { return; }
		if (typeof C === 'function' && C.prototype &&
				Object.prototype.hasOwnProperty.call(C.prototype, 'addEventListener'))
			w(C.prototype);
	});
}
var DONE = Symbol('nsEvDoc');
function setup() {
	var doc = g.document;
	wrapAll();
	if (doc && !doc[DONE]) {
		D(doc, DONE, { value: 1 });
		D(doc, 'createEvent', { value: createEvent, writable: true,
			configurable: true });
	}
}
setup();
/* for the parts compiled on first use, once loaded (IndexedDB's classes
 * have their own addEventListener) */
D(g, '__nsEvWrapAll', { value: wrapAll, writable: true, configurable: true });
var prevDoc = g.__nsH5Doc;
g.__nsH5Doc = function () {
	if (typeof prevDoc === 'function') prevDoc();
	setup();
};
})();

/* Documents other than the page's (wpt dom/ranges, dom/nodes): new
 * Document(), document.implementation.createHTMLDocument(),
 * createDocument() and XMLDocument make real libdom documents
 * (__nsDocNew), with createElement and friends making nodes in THAT
 * document (__nsDocMake).  These were stand-ins whose createElement made
 * page nodes; new Document() threw "Illegal constructor".  Written for
 * this port.  Not done: a doctype node (no wrapper of that shape yet), a
 * getElementById index, live document.forms and the like. */
(function () {
var g = globalThis, D = Object.defineProperty, mk = g.__nsDocNew,
	make = g.__nsDocMake;
if (typeof mk !== 'function' || typeof make !== 'function') return;
delete g.__nsDocNew;
delete g.__nsDocMake;
var ownerOf = g.__nsOwnerDoc;
delete g.__nsOwnerDoc;
var HTMLNS = 'http://www.w3.org/1999/xhtml';
var KIND = typeof WeakMap === 'function' ? new WeakMap() : null;
function M(o, n, f) {
	try { D(o, n, { value: f, writable: true, enumerable: true, configurable: true }); }
	catch (e) { try { o[n] = f; } catch (e2) {} }
}
function A(o, n, get) {
	try { D(o, n, { get: get, enumerable: true, configurable: true }); } catch (e) {}
}
/* an XML Name, roughly: ASCII punctuation and spaces refused, no leading
 * digit, dot or hyphen; anything above ASCII allowed */
var BAD = ' \t\n\f\r"\'<>/=!#$%&()*+,;?@[]^`{|}~';
function checkName(n) {
	var i, c, ok = n.length > 0;
	for (i = 0; ok && i < n.length; i++) {
		c = n.charCodeAt(i);
		if (c < 0x20 || c === 0x7f || BAD.indexOf(n.charAt(i)) >= 0 ||
				c === 0x5c)
			ok = false;
		else if (i === 0 && ((c >= 0x30 && c <= 0x39) || c === 0x2e ||
				c === 0x2d))
			ok = false;
	}
	if (!ok)
		throw new DOMException("The string contains invalid characters.",
			'InvalidCharacterError');
}
function makePI(d, t, v, n) {
	if (n < 2) throw new TypeError("'createProcessingInstruction' needs 2 arguments");
	t = String(t); v = String(v);
	checkName(t);
	if (v.indexOf('?>') >= 0)
		throw new DOMException('"?>" in a processing instruction', 'InvalidCharacterError');
	var p = make(d, 'p', t, v);
	if (!p) throw new DOMException('createProcessingInstruction failed', 'InvalidCharacterError');
	/* the data is set again: the value given at creation did not show */
	p.data = v;
	return p;
}
/* the page's own document: a real PI made in a spare document and
 * adopted (was a comment) */
var spare = null;
if (g.document && typeof g.document.adoptNode === 'function') {
	M(g.document, 'createProcessingInstruction', function createProcessingInstruction(t, v) {
		if (!spare) spare = mk(false);
		return g.document.adoptNode(makePI(spare, t, v, arguments.length));
	});
}
if (g.ProcessingInstruction && g.ProcessingInstruction.prototype)
	A(g.ProcessingInstruction.prototype, 'target', function () { return this.nodeType === 7 ? this.nodeName : undefined; });
function firstEl(d, tag) {
	var c = d.firstChild;
	while (c) {
		if (c.nodeType === 1 && (!tag || String(c.localName || c.tagName).toLowerCase() === tag))
			return c;
		c = c.nextSibling;
	}
	return null;
}
function childEl(p, tag) {
	var c = p ? p.firstChild : null;
	while (c) {
		if (c.nodeType === 1 && String(c.localName || c.tagName).toLowerCase() === tag)
			return c;
		c = c.nextSibling;
	}
	return null;
}
function decorate(d, html) {
	if (KIND) KIND.set(d, html ? 'html' : 'xml');
	M(d, 'nodeType', 9);
	M(d, 'nodeName', '#document');
	M(d, 'nodeValue', null);
	M(d, 'createElement', function createElement(n) {
		if (arguments.length < 1) throw new TypeError("'createElement' needs 1 argument");
		n = String(n);
		checkName(n);
		var e = html ? make(d, 'n', HTMLNS, n.toLowerCase()) : make(d, 'e', n);
		if (!e) throw new DOMException('createElement failed', 'InvalidCharacterError');
		return e;
	});
	M(d, 'createElementNS', function createElementNS(ns, q) {
		if (arguments.length < 2) throw new TypeError("'createElementNS' needs 2 arguments");
		q = String(q);
		checkName(q);
		var e = make(d, 'n', ns === null || ns === undefined || ns === '' ? null : String(ns), q);
		if (!e) throw new DOMException('createElementNS failed', 'NamespaceError');
		return e;
	});
	M(d, 'createTextNode', function createTextNode(t) {
		return make(d, 't', String(t));
	});
	M(d, 'createComment', function createComment(t) {
		return make(d, 'c', String(t));
	});
	M(d, 'createCDATASection', function createCDATASection(t) {
		t = String(t);
		if (html) throw new DOMException('Not supported in an HTML document', 'NotSupportedError');
		if (t.indexOf(']]>') >= 0)
			throw new DOMException('"]]>" in a CDATA section', 'InvalidCharacterError');
		return make(d, 'd', t);
	});
	M(d, 'createDocumentFragment', function createDocumentFragment() {
		return make(d, 'f');
	});
	M(d, 'createProcessingInstruction', function createProcessingInstruction(t, v) {
		return makePI(d, t, v, arguments.length);
	});
	A(d, 'documentElement', function () { return firstEl(d); });
	A(d, 'head', function () { var h = firstEl(d, 'html'); return h ? childEl(h, 'head') : null; });
	A(d, 'body', function () {
		var h = firstEl(d, 'html');
		return h ? childEl(h, 'body') || childEl(h, 'frameset') : null;
	});
	A(d, 'title', function () {
		var h = firstEl(d), t = h && h.querySelector ? h.querySelector('title') : null;
		return t ? String(t.textContent).replace(/[\t\n\f\r ]+/g, ' ').trim() : '';
	});
	A(d, 'ownerDocument', function () { return null; });
	A(d, 'parentNode', function () { return null; });
	A(d, 'parentElement', function () { return null; });
	A(d, 'contentType', function () { return html ? 'text/html' : 'application/xml'; });
	A(d, 'URL', function () { return 'about:blank'; });
	A(d, 'documentURI', function () { return 'about:blank'; });
	A(d, 'characterSet', function () { return 'UTF-8'; });
	A(d, 'charset', function () { return 'UTF-8'; });
	A(d, 'inputEncoding', function () { return 'UTF-8'; });
	A(d, 'compatMode', function () { return 'CSS1Compat'; });
	A(d, 'readyState', function () { return 'complete'; });
	A(d, 'defaultView', function () { return null; });
	A(d, 'doctype', function () { return null; });
	/* each document has its own DOMImplementation object */
	var myImpl = Object.create(impl);
	A(d, 'implementation', function () { return myImpl; });
	M(d, 'getElementById', function getElementById(id) {
		var all = d.querySelectorAll ? d.querySelectorAll('*') : [], i;
		id = String(id);
		for (i = 0; i < all.length; i++) if (all[i].getAttribute('id') === id) return all[i];
		return null;
	});
	/* what the page's document already has and that works on any node */
	['importNode', 'adoptNode', 'createRange', 'createTreeWalker',
		'createNodeIterator', 'createEvent', 'evaluate', 'createExpression',
		'createNSResolver'].forEach(function (k) {
		var f = g.document && g.document[k];
		if (typeof f === 'function' && !Object.prototype.hasOwnProperty.call(d, k))
			M(d, k, function () { return f.apply(g.document, arguments); });
	});
	return d;
}
function newDoc(html) {
	var d = mk(!!html);
	if (!d) throw new DOMException('Could not create a document', 'NotSupportedError');
	return decorate(d, html);
}
var impl = {
	hasFeature: function hasFeature() { return true; },
	createHTMLDocument: function createHTMLDocument(title) {
		var d = newDoc(true), h = d.createElement('html'), head = d.createElement('head'), t;
		d.appendChild(h);
		h.appendChild(head);
		if (title !== undefined) {
			t = d.createElement('title');
			t.appendChild(d.createTextNode(String(title)));
			head.appendChild(t);
		}
		h.appendChild(d.createElement('body'));
		return d;
	},
	createDocument: function createDocument(ns, qname) {
		var d = newDoc(false);
		if (qname !== null && qname !== undefined && String(qname) !== '')
			d.appendChild(d.createElementNS(ns, String(qname)));
		return d;
	},
	createDocumentType: function createDocumentType(q, p, s) {
		return { nodeType: 10, nodeName: String(q), name: String(q),
			publicId: String(p), systemId: String(s) };
	}
};
function isDoc(o) {
	return o !== null && typeof o === 'object' && o.nodeType === 9;
}
/* the constructors */
var OldDoc = g.Document, DP = OldDoc && OldDoc.prototype;
function Document() {
	if (!new.target) throw new TypeError("Failed to construct 'Document': Please use the 'new' operator");
	return newDoc(false);
}
if (DP) Document.prototype = DP;
D(Document, Symbol.hasInstance, { value: isDoc, configurable: true });
function XMLDocument() { throw new TypeError('Illegal constructor'); }
D(XMLDocument, Symbol.hasInstance, { configurable: true, value: function (o) {
	return isDoc(o) && (KIND ? KIND.get(o) === 'xml' : false);
} });
function put(n, v) {
	try { D(g, n, { value: v, writable: true, configurable: true }); }
	catch (e) { try { g[n] = v; } catch (e2) {} }
}
put('Document', Document);
put('XMLDocument', XMLDocument);
/* ownerDocument: the node's own document (it was always the page's) */
var ownerFixed = false;
function ownerFix() {
	var el = g.document && g.document.createElement && g.document.createElement('p'), o;
	if (ownerFixed || !el || typeof ownerOf !== 'function') return;
	ownerFixed = true;
	o = el;
	while (o && !Object.prototype.hasOwnProperty.call(o, 'ownerDocument'))
		o = Object.getPrototypeOf(o);
	if (!o) o = Object.getPrototypeOf(el);
	try {
		D(o, 'ownerDocument', { configurable: true, enumerable: true,
			get: function () {
				if (this.nodeType === 9) return null;
				var d = ownerOf(this);
				return d || g.document || null;
			} });
	} catch (e) {}
}
/* the page's document.implementation */
function setup() {
	var doc = g.document;
	if (!doc) return;
	ownerFix();
	try {
		D(doc, 'implementation', { value: impl, writable: true, configurable: true });
	} catch (e) {
		try { doc.implementation = impl; } catch (e2) {}
	}
}
setup();
var prevDoc = g.__nsH5Doc;
g.__nsH5Doc = function () {
	if (typeof prevDoc === 'function') prevDoc();
	setup();
};
})();

/* ==== XMLHttpRequest as the XHR Standard has it (JS phase, wpt xhr):
 * states and their checks (InvalidStateError, SyntaxError for bad methods
 * and header names, SecurityError for CONNECT/TRACE/TRACK), forbidden
 * request headers, header combining, body extraction with its
 * Content-Type (string, URLSearchParams, FormData, Blob, BufferSource,
 * Document), events in the spec's order (loadstart, upload events,
 * readystatechange per state, progress, load/error/abort/timeout,
 * loadend), timeout, abort, overrideMimeType, responseType and the
 * response getters, getAllResponseHeaders sorted and lowercased.
 * Written for this port from the spec, over the same native transport
 * (__xhrNativeSend in longboard_js_fetch.c), which fills a private sink
 * object instead of the XHR itself.  The old shim stays as the hidden
 * __nsRawXHR, which fetch() and EventSource use.  Limits: a synchronous
 * XHR is still delivered a task later (no nested event loop), and the
 * transport sends the body as a C string (binary bodies go as UTF-8). */
(function () {
var g = globalThis, D = Object.defineProperty;
var Raw = g.XMLHttpRequest, ET = g.EventTarget;
if (typeof Raw !== 'function' || typeof ET !== 'function' ||
		typeof g.__xhrNativeSend !== 'function' || g.__nsRawXHR) return;
try { new ET(); } catch (e) { return; }
D(g, '__nsRawXHR', { value: Raw, writable: true, configurable: true });
D(g, '__nsRawUpload', { value: g.XMLHttpRequestUpload, writable: true, configurable: true });
var nsend = g.__xhrNativeSend, nabort = g.__xhrNativeAbort;
/* kept: pages may delete or replace the globals (wpt progressevent-interface) */
var Ev = g.Event, PEv = g.ProgressEvent || g.Event;
var S = new WeakMap(), UP = new WeakMap();
function dex(m, n) { return new DOMException(m, n); }
var TOKEN = /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/;
var FORBID = ['accept-charset', 'accept-encoding', 'access-control-request-headers',
	'access-control-request-method', 'connection', 'content-length', 'cookie',
	'cookie2', 'date', 'dnt', 'expect', 'host', 'keep-alive', 'origin', 'referer',
	'set-cookie', 'te', 'trailer', 'transfer-encoding', 'upgrade', 'via'];
var NORM = ['DELETE', 'GET', 'HEAD', 'OPTIONS', 'POST', 'PUT'];
var EVS = ['loadstart', 'progress', 'abort', 'error', 'load', 'timeout', 'loadend'];
var making = false;

function forbidden(n, v) {
	var ms, i, m;
	n = n.toLowerCase();
	if (FORBID.indexOf(n) >= 0 || n.indexOf('proxy-') === 0 || n.indexOf('sec-') === 0) return true;
	/* NetSurf port: method-override headers naming a forbidden method
	 * (as fetch's Headers already checks) */
	if (n === 'x-http-method' || n === 'x-http-method-override' || n === 'x-method-override') {
		ms = String(v).split(',');
		for (i = 0; i < ms.length; i++) {
			m = trimWs(ms[i]).toUpperCase();
			if (m === 'CONNECT' || m === 'TRACE' || m === 'TRACK') return true;
		}
	}
	return false;
}
function trimWs(v) { return v.replace(/^[\t\n\r ]+|[\t\n\r ]+$/g, ''); }
function usvStr(s) {
	s = String(s);
	return typeof s.toWellFormed === 'function' ? s.toWellFormed() : s;
}
function parseMime(s) {
	var m = /^[\t\n\r ]*([!#$%&'*+\-.^_`|~0-9A-Za-z]+)\/([!#$%&'*+\-.^_`|~0-9A-Za-z]+)[\t\n\r ]*(;.*)?$/.exec(String(s));
	if (!m) return null;
	var r = { essence: (m[1] + '/' + m[2]).toLowerCase(), charset: null };
	var c = /;[\t\n\r ]*charset=("?)([^";]*)\1/i.exec(m[3] || '');
	if (c) r.charset = c[2].trim().toLowerCase();
	return r;
}
function isXml(e) {
	return e === 'text/xml' || e === 'application/xml' || /\+xml$/.test(e);
}

/* ---- the classes ---- */
function XMLHttpRequestEventTarget() { throw new TypeError('Illegal constructor'); }
XMLHttpRequestEventTarget.prototype = Object.create(ET.prototype);
D(XMLHttpRequestEventTarget.prototype, 'constructor', { value: XMLHttpRequestEventTarget, writable: true, configurable: true });
Object.setPrototypeOf(XMLHttpRequestEventTarget, ET);
function handlerProp(P, t) {
	var key = typeof Symbol === 'function' ? Symbol('on' + t) : '__on' + t;
	D(P, 'on' + t, {
		get: function () { return this[key] || null; },
		set: function (f) {
			var x = UP.get(this);
			if (x && f) S.get(x).upl = true;
			D(this, key, { value: (typeof f === 'function' || (f && typeof f === 'object')) ? f : null,
				writable: true, configurable: true });
		},
		enumerable: true, configurable: true
	});
}
EVS.forEach(function (t) { handlerProp(XMLHttpRequestEventTarget.prototype, t); });

function XMLHttpRequestUpload() { throw new TypeError('Illegal constructor'); }
XMLHttpRequestUpload.prototype = Object.create(XMLHttpRequestEventTarget.prototype);
D(XMLHttpRequestUpload.prototype, 'constructor', { value: XMLHttpRequestUpload, writable: true, configurable: true });
Object.setPrototypeOf(XMLHttpRequestUpload, XMLHttpRequestEventTarget);
/* the upload listener flag: any listener added to the upload object */
D(XMLHttpRequestUpload.prototype, 'addEventListener', {
	value: function addEventListener(t, f) {
		var x = UP.get(this);
		if (x && f) S.get(x).upl = true;
		return ET.prototype.addEventListener.apply(this, arguments);
	}, writable: true, configurable: true
});

function newTarget(P) {
	/* an EventTarget object with P as its prototype */
	var o = new ET();
	Object.setPrototypeOf(o, P);
	return o;
}

function XMLHttpRequest() {
	if (!new.target) throw new TypeError("Constructor XMLHttpRequest requires 'new'");
	var x = newTarget(new.target.prototype);
	var u = newTarget(XMLHttpRequestUpload.prototype);
	UP.set(u, x);
	S.set(x, { state: 0, send: false, sync: false, method: 'GET', url: null,
		hdrs: [], timeout: 0, cred: false, rtype: '', over: null, upload: u,
		upl: false, updone: true, gen: 0, slot: -1, timer: 0, t0: 0,
		status: 0, stext: '', rurl: '', rh: [], bytes: null, text: '',
		err: true, cache: undefined, cached: false });
	return x;
}
XMLHttpRequest.prototype = Object.create(XMLHttpRequestEventTarget.prototype);
D(XMLHttpRequest.prototype, 'constructor', { value: XMLHttpRequest, writable: true, configurable: true });
Object.setPrototypeOf(XMLHttpRequest, XMLHttpRequestEventTarget);
handlerProp(XMLHttpRequest.prototype, 'readystatechange');
['UNSENT', 'OPENED', 'HEADERS_RECEIVED', 'LOADING', 'DONE'].forEach(function (k, i) {
	D(XMLHttpRequest, k, { value: i, enumerable: true });
	D(XMLHttpRequest.prototype, k, { value: i, enumerable: true });
});
if (typeof Symbol === 'function' && Symbol.toStringTag) {
	D(XMLHttpRequest.prototype, Symbol.toStringTag, { value: 'XMLHttpRequest', configurable: true });
	D(XMLHttpRequestUpload.prototype, Symbol.toStringTag, { value: 'XMLHttpRequestUpload', configurable: true });
	D(XMLHttpRequestEventTarget.prototype, Symbol.toStringTag, { value: 'XMLHttpRequestEventTarget', configurable: true });
}

function st(x) {
	var s = S.get(x);
	if (!s) throw new TypeError('Illegal invocation');
	return s;
}
function fire(t, type, loaded, total, lc) {
	var ev;
	if (loaded === undefined) ev = new Ev(type);
	else ev = new PEv(type, { loaded: loaded, total: total || 0, lengthComputable: !!lc });
	t.dispatchEvent(ev);
}
function terminate(s) {
	s.gen++;
	if (s.slot >= 0 && typeof nabort === 'function') { try { nabort(s.slot); } catch (e) {} }
	s.slot = -1;
	if (s.timer) { clearTimeout(s.timer); s.timer = 0; }
}
function netErr(s) {
	s.status = 0; s.stext = ''; s.rh = []; s.bytes = null; s.text = ''; s.err = true;
	s.cached = false; s.cache = undefined;
}
function errorSteps(x, s, type) {
	s.state = 4;
	s.send = false;
	netErr(s);
	fire(x, 'readystatechange');
	if (!s.updone) {
		s.updone = true;
		if (s.upl) {
			fire(s.upload, type, 0, 0, false);
			fire(s.upload, 'loadend', 0, 0, false);
		}
	}
	fire(x, type, 0, 0, false);
	fire(x, 'loadend', 0, 0, false);
}
function hdrList(raw) {
	var out = [], lines = String(raw || '').split(/\r?\n/), i, c, l, stext = '';
	for (i = 0; i < lines.length; i++) {
		l = lines[i];
		if (/^HTTP\/[0-9.]+ /.test(l)) {
			/* a new status line (redirects): only the last block counts */
			out = [];
			stext = l.replace(/^HTTP\/[0-9.]+ +[0-9]+ ?/, '');
			continue;
		}
		c = l.indexOf(':');
		if (c > 0) out.push([l.slice(0, c).trim(), trimWs(l.slice(c + 1))]);
	}
	return { list: out, stext: stext };
}
function gotHeaders(x, s, sink) {
	var h = hdrList(sink.__responseHeadersRaw);
	s.status = sink.status | 0;
	s.stext = h.stext;
	s.rh = h.list;
	s.err = false;
	try {
		var u = new URL(String(sink.responseURL || s.url));
		u.hash = '';
		s.rurl = u.href;
	} catch (e) { s.rurl = ''; }
	if (!s.updone) {
		s.updone = true;
		if (s.upl) {
			fire(s.upload, 'progress', s.blen, s.blen, true);
			fire(s.upload, 'load', s.blen, s.blen, true);
			fire(s.upload, 'loadend', s.blen, s.blen, true);
		}
	}
	if (s.state !== 1 || !s.send) return false;
	s.state = 2;
	fire(x, 'readystatechange');
	return s.state === 2;
}
function clen(s) {
	var v = header(s, 'content-length');
	return v !== null && /^[0-9]+$/.test(v) ? +v : 0;
}
function onProgress(x, s, gen, sink) {
	if (gen !== s.gen) return;
	if (s.state === 1 && !gotHeaders(x, s, sink)) return;
	if (gen !== s.gen) return;
	s.text = String(sink.responseText || '');
	if (s.state === 2) s.state = 3;
	if (s.state !== 3) return;
	fire(x, 'readystatechange');
	if (gen !== s.gen) return;
	var n = clen(s);
	if (!s.sync) fire(x, 'progress', s.text.length, n, n > 0);
}
function onComplete(x, s, gen, sink) {
	if (gen !== s.gen) return;
	if (s.timer) { clearTimeout(s.timer); s.timer = 0; }
	s.slot = -1;
	if (!(sink.status > 0)) {
		errorSteps(x, s, 'error');
		return;
	}
	if (s.state === 1 && !gotHeaders(x, s, sink)) return;
	if (gen !== s.gen) return;
	var b = sink.__responseBytes;
	s.bytes = b instanceof ArrayBuffer ? b : new ArrayBuffer(0);
	s.text = String(sink.responseText || '');
	s.cached = false;
	if (s.state === 2 && s.bytes.byteLength > 0) {
		s.state = 3;
		fire(x, 'readystatechange');
		if (gen !== s.gen) return;
	}
	var n = s.bytes.byteLength, len = clen(s);
	if (!s.sync) fire(x, 'progress', n, len, len > 0);
	if (gen !== s.gen) return;
	s.state = 4;
	s.send = false;
	fire(x, 'readystatechange');
	if (gen !== s.gen) return;
	fire(x, 'load', n, len, len > 0);
	if (gen !== s.gen) return;
	fire(x, 'loadend', n, len, len > 0);
}
function header(s, name) {
	var i, r = null;
	if (s.state < 2 || s.err) return null;
	name = String(name).toLowerCase();
	for (i = 0; i < s.rh.length; i++) {
		if (s.rh[i][0].toLowerCase() === name)
			r = r === null ? s.rh[i][1] : r + ', ' + s.rh[i][1];
	}
	return r;
}
function mimeOf(s) {
	if (s.over) return s.over;
	var c = header(s, 'content-type');
	return (c !== null && parseMime(c)) || { essence: 'text/xml', charset: null };
}
function decodeText(s) {
	var cs = mimeOf(s).charset, enc = 'utf-8', u;
	if (s.state === 4 && s.bytes && typeof TextDecoder === 'function') {
		/* the Encoding Standard's decode: a BOM wins, then the label; an
		 * unknown label is UTF-8, "replacement" one U+FFFD */
		u = new Uint8Array(s.bytes);
		if (u[0] === 0xEF && u[1] === 0xBB && u[2] === 0xBF) enc = 'utf-8';
		else if (u[0] === 0xFF && u[1] === 0xFE) enc = 'utf-16le';
		else if (u[0] === 0xFE && u[1] === 0xFF) enc = 'utf-16be';
		else if (cs && typeof g.__nsEncLookup === 'function') enc = g.__nsEncLookup(cs) || 'utf-8';
		if (enc === 'replacement') return u.length ? String.fromCharCode(0xFFFD) : '';
		try { return new TextDecoder(enc).decode(s.bytes); } catch (e) {}
	}
	return s.text;
}

var XP = XMLHttpRequest.prototype;
function M(n, f) { D(XP, n, { value: f, writable: true, enumerable: true, configurable: true }); }
function G(n, get, set) { D(XP, n, { get: get, set: set, enumerable: true, configurable: true }); }

M('open', function open(method, url, async, user, pass) {
	var s = st(this), u;
	if (arguments.length < 2) throw new TypeError("'open' needs 2 arguments");
	method = String(method);
	if (!TOKEN.test(method)) throw dex('Invalid method', 'SyntaxError');
	var up = method.toUpperCase();
	if (up === 'CONNECT' || up === 'TRACE' || up === 'TRACK')
		throw dex('Forbidden method', 'SecurityError');
	if (NORM.indexOf(up) >= 0) method = up;
	try { u = new URL(usvStr(url), (g.document && g.document.baseURI) || g.location.href); }
	catch (e) { throw dex('Invalid URL', 'SyntaxError'); }
	async = arguments.length < 3 ? true : !!async;
	if (u.host) {
		if (arguments.length > 3 && user !== undefined && user !== null) u.username = usvStr(user);
		if (arguments.length > 4 && pass !== undefined && pass !== null) u.password = usvStr(pass);
	}
	if (!async && g.document && (s.timeout !== 0 || s.rtype !== ''))
		throw dex('Synchronous requests take no timeout or responseType', 'InvalidAccessError');
	terminate(s);
	s.send = false; s.upl = false; s.method = method; s.url = u.href;
	s.sync = !async; s.hdrs = []; s.rurl = '';
	netErr(s);
	if (s.state !== 1) {
		s.state = 1;
		fire(this, 'readystatechange');
	}
});
M('setRequestHeader', function setRequestHeader(name, value) {
	var s = st(this), i;
	if (arguments.length < 2) throw new TypeError("'setRequestHeader' needs 2 arguments");
	if (s.state !== 1 || s.send) throw dex('Not opened', 'InvalidStateError');
	name = String(name);
	value = trimWs(String(value));
	if (!TOKEN.test(name)) throw dex('Invalid header name', 'SyntaxError');
	if (/[\0\r\n]/.test(value)) throw dex('Invalid header value', 'SyntaxError');
	for (i = 0; i < value.length; i++)
		if (value.charCodeAt(i) > 255) throw dex('Invalid header value', 'SyntaxError');
	if (forbidden(name, value)) return;
	for (i = 0; i < s.hdrs.length; i++) {
		if (s.hdrs[i][0].toLowerCase() === name.toLowerCase()) {
			s.hdrs[i][1] += ', ' + value;
			return;
		}
	}
	s.hdrs.push([name, value]);
});
G('readyState', function () { return st(this).state; });
G('timeout', function () { return st(this).timeout; }, function (v) {
	var s = st(this), x = this;
	if (g.document && s.sync) throw dex('Synchronous requests take no timeout', 'InvalidAccessError');
	s.timeout = Number(v) >>> 0;
	if (s.send && !s.sync) {
		if (s.timer) clearTimeout(s.timer);
		s.timer = 0;
		if (s.timeout) s.timer = setTimeout(function () { timedOut(x, s); },
			Math.max(0, s.timeout - (Date.now() - s.t0)));
	}
});
G('withCredentials', function () { return st(this).cred; }, function (v) {
	var s = st(this);
	if ((s.state !== 0 && s.state !== 1) || s.send)
		throw dex('Too late to set withCredentials', 'InvalidStateError');
	s.cred = !!v;
});
G('upload', function () { return st(this).upload; });
function timedOut(x, s) {
	s.timer = 0;
	if (!s.send) return;
	terminate(s);
	errorSteps(x, s, 'timeout');
}

function bodyOf(s, body) {
	/* -> { text, type, len, wait } ; wait: a promise for the text */
	var t = null, type = null;
	if (body === null || body === undefined) return null;
	if (typeof body === 'object' && body.nodeType === 9) {
		try { t = new XMLSerializer().serializeToString(body); }
		catch (e) { t = body.documentElement ? body.documentElement.outerHTML : ''; }
		var html = /html/i.test(String(body.contentType || 'text/html'));
		type = (html ? 'text/html' : 'application/xml') + ';charset=UTF-8';
		return { text: usvStr(t), type: type, doc: true };
	}
	if (typeof Blob === 'function' && body instanceof Blob) {
		return { text: '', type: body.type || null, len: body.size,
			wait: body.arrayBuffer().then(bytesText) };
	}
	if (body instanceof ArrayBuffer || ArrayBuffer.isView(body)) {
		var ab = body instanceof ArrayBuffer ? body : body.buffer.slice(body.byteOffset, body.byteOffset + body.byteLength);
		return { text: bytesText(ab), type: null, len: ab.byteLength };
	}
	if (typeof FormData === 'function' && body instanceof FormData) return formBody(body);
	if (typeof URLSearchParams === 'function' && body instanceof URLSearchParams)
		return { text: body.toString(), type: 'application/x-www-form-urlencoded;charset=UTF-8' };
	return { text: usvStr(body), type: 'text/plain;charset=UTF-8', str: true };
}
function bytesText(ab) {
	try { return new TextDecoder('utf-8').decode(ab); } catch (e) {}
	var u = new Uint8Array(ab), r = '', i;
	for (i = 0; i < u.length; i++) r += String.fromCharCode(u[i]);
	return r;
}
function formBody(fd) {
	var b = '----NetSurfFormBoundary' + Math.random().toString(36).slice(2) +
		Date.now().toString(36);
	var parts = [], waits = [], i;
	function q(v) { return String(v).replace(/\r\n|\r|\n/g, '\r\n').replace(/"/g, '%22').replace(/\r\n/g, '%0D%0A'); }
	var ks = fd._k || [], vs = fd._v || [], fs = fd._f || [];
	for (i = 0; i < ks.length; i++) (function (k, v, fn, idx) {
		var head = '--' + b + '\r\nContent-Disposition: form-data; name="' + q(k) + '"';
		if (v && typeof v === 'object' && typeof Blob === 'function' && v instanceof Blob) {
			head += '; filename="' + q(fn !== undefined ? fn : (v.name !== undefined ? v.name : 'blob')) +
				'"\r\nContent-Type: ' + (v.type || 'application/octet-stream') + '\r\n\r\n';
			parts[idx] = head;
			waits.push(v.arrayBuffer().then(function (ab) { parts[idx] = head + bytesText(ab) + '\r\n'; }));
		} else {
			parts[idx] = head + '\r\n\r\n' + String(v).replace(/\r\n|\r|\n/g, '\r\n') + '\r\n';
		}
	})(ks[i], vs[i], fs[i], i);
	var type = 'multipart/form-data; boundary=' + b;
	function join() { return parts.join('') + '--' + b + '--\r\n'; }
	if (!waits.length) return { text: join(), type: type };
	return { text: '', type: type, wait: Promise.all(waits).then(join) };
}

M('send', function send(body) {
	var s = st(this), x = this, i, ct = -1, b;
	if (s.state !== 1 || s.send) throw dex('Not opened, or already sent', 'InvalidStateError');
	if (s.method === 'GET' || s.method === 'HEAD') body = null;
	b = bodyOf(s, body);
	for (i = 0; i < s.hdrs.length; i++) if (s.hdrs[i][0].toLowerCase() === 'content-type') ct = i;
	if (b) {
		if (ct >= 0 && (b.str || b.doc)) {
			var v = s.hdrs[ct][1];
			if (/;[\t ]*charset=/i.test(v))
				s.hdrs[ct][1] = v.replace(/(;[\t ]*charset=)("[^"]*"|[^;]*)/gi, function (m0, p) {
					return /^"?utf-8"?$/i.test(m0.slice(p.length)) ? m0 : p + 'UTF-8';
				});
		} else if (ct < 0 && b.type) {
			s.hdrs.push(['Content-Type', b.type]);
		}
	}
	s.updone = !b;
	s.blen = b ? (b.len !== undefined ? b.len : b.text.length) : 0;
	s.send = true;
	s.t0 = Date.now();
	if (!s.sync) {
		fire(x, 'loadstart', 0, 0, false);
		if (!s.updone && s.upl) fire(s.upload, 'loadstart', 0, s.blen, true);
		if (s.state !== 1 || !s.send) return;
	}
	var gen = s.gen;
	function go(text) {
		if (gen !== s.gen || !s.send) return;
		var lines = [], sink = {};
		for (i = 0; i < s.hdrs.length; i++) lines.push(s.hdrs[i][0] + ': ' + s.hdrs[i][1]);
		sink.__onNativeProgress = function () { onProgress(x, s, gen, sink); };
		sink.__onNativeComplete = function () { onComplete(x, s, gen, sink); };
		var id = -1;
		try { id = nsend(sink, s.method, s.url, b ? text : null, lines, !s.sync); } catch (e) { id = -1; }
		if (id < 0) {
			setTimeout(function () {
				if (gen === s.gen && s.send) errorSteps(x, s, 'error');
			}, 0);
			return;
		}
		s.slot = id;
	}
	if (s.timeout) s.timer = setTimeout(function () { timedOut(x, s); }, s.timeout);
	if (b && b.wait) b.wait.then(go, function () { go(''); });
	else go(b ? b.text : null);
});
M('abort', function abort() {
	var s = st(this);
	terminate(s);
	if ((s.state === 1 && s.send) || s.state === 2 || s.state === 3)
		errorSteps(this, s, 'abort');
	if (s.state === 4) {
		s.state = 0;
		netErr(s);
	}
});
G('responseURL', function () { return st(this).rurl; });
G('status', function () { return st(this).status; });
G('statusText', function () { return st(this).stext; });
M('getResponseHeader', function getResponseHeader(name) {
	var s = st(this), n = String(name).toLowerCase();
	if (n === 'set-cookie' || n === 'set-cookie2') return null;
	return header(s, n);
});
M('getAllResponseHeaders', function getAllResponseHeaders() {
	var s = st(this), map = {}, names = [], i, n, out = '';
	if (s.state < 2 || s.err) return '';
	for (i = 0; i < s.rh.length; i++) {
		n = s.rh[i][0].toLowerCase();
		if (n === 'set-cookie' || n === 'set-cookie2') continue;
		if (map[n] === undefined) { map[n] = s.rh[i][1]; names.push(n); }
		else map[n] += ', ' + s.rh[i][1];
	}
	names.sort(function (a, b) { return a < b ? -1 : a > b ? 1 : 0; });
	for (i = 0; i < names.length; i++) out += names[i] + ': ' + map[names[i]] + '\r\n';
	return out;
});
M('overrideMimeType', function overrideMimeType(mime) {
	var s = st(this);
	if (arguments.length < 1) throw new TypeError("'overrideMimeType' needs 1 argument");
	if (s.state === 3 || s.state === 4) throw dex('Too late to override the MIME type', 'InvalidStateError');
	s.over = parseMime(mime) || { essence: 'application/octet-stream', charset: null };
});
G('responseType', function () { return st(this).rtype; }, function (v) {
	var s = st(this);
	v = String(v);
	if (['', 'arraybuffer', 'blob', 'document', 'json', 'text'].indexOf(v) < 0) return;
	if (s.state === 3 || s.state === 4) throw dex('Too late to set responseType', 'InvalidStateError');
	if (g.document && s.sync && s.state !== 0)
		throw dex('Synchronous requests take no responseType', 'InvalidAccessError');
	s.rtype = v;
});
G('responseText', function () {
	var s = st(this);
	if (s.rtype !== '' && s.rtype !== 'text')
		throw dex('responseText needs responseType "" or "text"', 'InvalidStateError');
	if (s.state !== 3 && s.state !== 4) return '';
	return decodeText(s);
});
function docOf(s) {
	if (s.err || s.state !== 4) return null;
	var e = mimeOf(s).essence, html = e === 'text/html';
	if (s.rtype === '' && html) return null;
	if (!html && !isXml(e)) return null;
	try {
		var d = new DOMParser().parseFromString(decodeText(s), html ? 'text/html' : 'application/xml');
		if (!html && d && d.getElementsByTagName && d.getElementsByTagName('parsererror').length) return null;
		return d;
	} catch (e2) { return null; }
}
G('responseXML', function () {
	var s = st(this);
	if (s.rtype !== '' && s.rtype !== 'document')
		throw dex('responseXML needs responseType "" or "document"', 'InvalidStateError');
	if (s.state !== 4) return null;
	if (!s.cached) { s.cache = docOf(s); s.cached = true; }
	return s.cache;
});
G('response', function () {
	var s = st(this), t = s.rtype;
	if (t === '' || t === 'text') return (s.state === 3 || s.state === 4) ? decodeText(s) : '';
	if (s.state !== 4 || s.err) return null;
	if (s.cached) return s.cache;
	var r = null;
	if (t === 'arraybuffer') r = s.bytes ? s.bytes.slice(0) : new ArrayBuffer(0);
	else if (t === 'blob') r = new Blob([s.bytes || ''], { type: s.over ? s.over.essence : (header(s, 'content-type') || '') });
	else if (t === 'document') r = docOf(s);
	else if (t === 'json') {
		var tx = s.bytes ? bytesText(s.bytes) : s.text;
		if (tx.charCodeAt(0) === 0xfeff) tx = tx.slice(1);
		try { r = JSON.parse(tx); } catch (e) { r = null; }
	}
	s.cache = r; s.cached = true;
	return r;
});

[['XMLHttpRequest', XMLHttpRequest], ['XMLHttpRequestUpload', XMLHttpRequestUpload],
	['XMLHttpRequestEventTarget', XMLHttpRequestEventTarget]].forEach(function (p) {
	/* the shim's global is a function declaration: not configurable, but
	 * writable */
	try { D(g, p[0], { value: p[1], writable: true, configurable: true }); }
	catch (e) { try { g[p[0]] = p[1]; } catch (e2) {} }
});
})();

/* ==== Fetch Standard: Headers, Request, Response, fetch() (JS phase, wpt
 * fetch/api).  Headers with guards (request: forbidden names and method
 * overrides dropped; response: set-cookie dropped; immutable), value
 * normalising and checks, sorted/combined iteration with set-cookie kept
 * apart, getSetCookie; the Body mixin (body as a ReadableStream, bodyUsed,
 * text/json/arrayBuffer/bytes/blob/formData, one use only) over strings,
 * URLSearchParams, FormData, Blob, BufferSource and ReadableStream bodies
 * with their Content-Type; Request and Response constructors with the
 * spec's checks, clone(), Response.error/redirect/json; fetch() over the
 * old XHR shim's native transport (__nsRawXHR), abortable.  Written for
 * this port from the spec; it replaces the earlier shims (longboard_qjs.c
 * fixes1140).  Limits: no cache modes, no CORS checks, no no-cors
 * filtering, request bodies go out as UTF-8 text. */
(function () {
var g = globalThis, D = Object.defineProperty;
var RawX = g.__nsRawXHR;
if (typeof RawX !== 'function' || g.__nsFetch) return;
D(g, '__nsFetch', { value: 1 });
/* ReadableStream is a lazy part (html5_streams.js): looked up only when a
 * body stream is really used, so plain pages never load it */
var BlobC = g.Blob, FD = g.FormData, USP = g.URLSearchParams;
function isRS(x) {
	return x !== null && typeof x === 'object' && typeof x.getReader === 'function' &&
		typeof x.pipeTo === 'function' && x instanceof g.ReadableStream;
}
var TOKEN = /^[!#$%&'*+\-.^_`|~0-9A-Za-z]+$/;
function te(m) { return new TypeError(m); }
function own(o, n, v) { D(o, n, { value: v, writable: true, configurable: true }); }
function trimWs(v) { return v.replace(/^[\t\n\r ]+|[\t\n\r ]+$/g, ''); }
function bstr(v, what) {
	v = String(v);
	for (var i = 0; i < v.length; i++)
		if (v.charCodeAt(i) > 255) throw te(what + ' is not a ByteString');
	return v;
}
function utf8(s) {
	if (typeof TextEncoder === 'function') return new TextEncoder().encode(s);
	var b = unescape(encodeURIComponent(s)), u = new Uint8Array(b.length), i;
	for (i = 0; i < b.length; i++) u[i] = b.charCodeAt(i);
	return u;
}
function deutf8(u) {
	if (typeof TextDecoder === 'function') return new TextDecoder('utf-8').decode(u);
	var s = '', i;
	for (i = 0; i < u.length; i++) s += String.fromCharCode(u[i]);
	try { return decodeURIComponent(escape(s)); } catch (e) { return s; }
}
function usvStr(s) {
	s = String(s);
	return typeof s.toWellFormed === 'function' ? s.toWellFormed() : s;
}
function baseURL() { return (g.document && g.document.baseURI) || g.location.href; }

/* ---- Headers ---- */
var HS = new WeakMap();
var FORBID = ['accept-charset', 'accept-encoding', 'access-control-request-headers',
	'access-control-request-method', 'connection', 'content-length', 'cookie',
	'cookie2', 'date', 'dnt', 'expect', 'host', 'keep-alive', 'origin', 'referer',
	'set-cookie', 'te', 'trailer', 'transfer-encoding', 'upgrade', 'via'];
var OVERRIDE = ['x-http-method', 'x-http-method-override', 'x-method-override'];
function forbiddenReq(n, v) {
	if (FORBID.indexOf(n) >= 0 || n.indexOf('proxy-') === 0 || n.indexOf('sec-') === 0) return true;
	if (OVERRIDE.indexOf(n) >= 0) {
		var ms = v.split(','), i, m;
		for (i = 0; i < ms.length; i++) {
			m = trimWs(ms[i]).toUpperCase();
			if (m === 'CONNECT' || m === 'TRACE' || m === 'TRACK') return true;
		}
	}
	return false;
}
function hstate(h) {
	var s = HS.get(h);
	if (!s) throw te('Illegal invocation');
	return s;
}
function checkHeader(name, value) {
	name = bstr(name, 'Header name');
	value = trimWs(bstr(value, 'Header value'));
	if (!TOKEN.test(name)) throw te('Invalid header name: ' + name);
	if (/[\0\r\n]/.test(value)) throw te('Invalid header value');
	return [name, value];
}
function guardOk(s, n, v) {
	if (s.guard === 'immutable') throw te('Headers are immutable');
	if (s.guard === 'request' && forbiddenReq(n, v)) return false;
	if (s.guard === 'response' && (n === 'set-cookie' || n === 'set-cookie2')) return false;
	return true;
}
function hAppend(s, name, value) {
	var p = checkHeader(name, value), n = p[0].toLowerCase(), i;
	if (!guardOk(s, n, p[1])) return;
	for (i = 0; i < s.list.length; i++) {
		if (s.list[i][0].toLowerCase() === n) { p[0] = s.list[i][0]; break; }
	}
	s.list.push(p);
}
function fill(h, init) {
	var s = hstate(h), k, it, pair, arr;
	if (init === undefined) return;
	if (init === null || (typeof init !== 'object' && typeof init !== 'function'))
		throw te('Headers init must be an object');
	if (init instanceof Headers) {
		hstate(init).list.forEach(function (p) { hAppend(s, p[0], p[1]); });
		return;
	}
	if (typeof Symbol === 'function' && typeof init[Symbol.iterator] === 'function') {
		it = init[Symbol.iterator]();
		for (pair = it.next(); !pair.done; pair = it.next()) {
			var e = pair.value;
			if (e === null || typeof e !== 'object' || typeof e[Symbol.iterator] !== 'function')
				throw te('Header pairs must be sequences');
			arr = Array.from(e);
			if (arr.length !== 2) throw te('Header pairs need two items');
			hAppend(s, arr[0], arr[1]);
		}
		return;
	}
	var keys = Reflect.ownKeys(init);
	for (k = 0; k < keys.length; k++) {
		var d = Reflect.getOwnPropertyDescriptor(init, keys[k]);
		if (!d || !d.enumerable) continue;
		if (typeof keys[k] === 'symbol') throw te('Symbol keys are not allowed');
		hAppend(s, keys[k], init[keys[k]]);
	}
}
function Headers(init) {
	if (!new.target) throw te("Constructor Headers requires 'new'");
	HS.set(this, { list: [], guard: 'none' });
	fill(this, init);
}
function sorted(s) {
	var map = {}, names = [], out = [], i, n;
	for (i = 0; i < s.list.length; i++) {
		n = s.list[i][0].toLowerCase();
		if (n === 'set-cookie') continue;
		if (map[n] === undefined) { map[n] = s.list[i][1]; names.push(n); }
		else map[n] += ', ' + s.list[i][1];
	}
	for (i = 0; i < s.list.length; i++)
		if (s.list[i][0].toLowerCase() === 'set-cookie') names.push('set-cookie');
	names.sort(function (a, b) { return a < b ? -1 : a > b ? 1 : 0; });
	var sc = 0, cookies = s.list.filter(function (p) { return p[0].toLowerCase() === 'set-cookie'; });
	for (i = 0; i < names.length; i++) {
		if (names[i] === 'set-cookie') out.push(['set-cookie', cookies[sc++][1]]);
		else out.push([names[i], map[names[i]]]);
	}
	return out;
}
var HP = Headers.prototype;
function HM(n, f) { D(HP, n, { value: f, writable: true, enumerable: true, configurable: true }); }
HM('append', function append(name, value) {
	if (arguments.length < 2) throw te("'append' needs 2 arguments");
	hAppend(hstate(this), name, value);
});
HM('delete', function (name) {
	var s = hstate(this);
	name = bstr(name, 'Header name');
	if (!TOKEN.test(name)) throw te('Invalid header name');
	var n = name.toLowerCase();
	if (!guardOk(s, n, '')) return;
	s.list = s.list.filter(function (p) { return p[0].toLowerCase() !== n; });
});
HM('get', function get(name) {
	var s = hstate(this), r = null, i, n;
	name = bstr(name, 'Header name');
	if (!TOKEN.test(name)) throw te('Invalid header name');
	n = name.toLowerCase();
	for (i = 0; i < s.list.length; i++)
		if (s.list[i][0].toLowerCase() === n) r = r === null ? s.list[i][1] : r + ', ' + s.list[i][1];
	return r;
});
HM('getSetCookie', function getSetCookie() {
	return hstate(this).list.filter(function (p) { return p[0].toLowerCase() === 'set-cookie'; })
		.map(function (p) { return p[1]; });
});
HM('has', function has(name) {
	var s = hstate(this), n;
	name = bstr(name, 'Header name');
	if (!TOKEN.test(name)) throw te('Invalid header name');
	n = name.toLowerCase();
	return s.list.some(function (p) { return p[0].toLowerCase() === n; });
});
HM('set', function set(name, value) {
	var s = hstate(this);
	if (arguments.length < 2) throw te("'set' needs 2 arguments");
	var p = checkHeader(name, value), n = p[0].toLowerCase(), i, at = -1, out = [];
	if (!guardOk(s, n, p[1])) return;
	for (i = 0; i < s.list.length; i++) {
		if (s.list[i][0].toLowerCase() === n) {
			if (at < 0) { at = out.length; out.push([s.list[i][0], p[1]]); }
		} else out.push(s.list[i]);
	}
	if (at < 0) out.push(p);
	s.list = out;
});
HM('forEach', function forEach(cb, thisArg) {
	var h = this, s = hstate(this), i, l;
	if (typeof cb !== 'function') throw te('forEach needs a function');
	for (i = 0; (l = sorted(s)) && i < l.length; i++) cb.call(thisArg, l[i][1], l[i][0], h);
});
function HIter(h, kind) { this._s = hstate(h); this._k = kind; this._i = 0; }
var HIP = Object.create(Object.getPrototypeOf(Object.getPrototypeOf([][Symbol.iterator]())));
HIter.prototype = HIP;
own(HIP, 'next', function next() {
	var l = sorted(this._s), p = l[this._i];
	if (!p) return { value: undefined, done: true };
	this._i++;
	return { value: this._k === 'keys' ? p[0] : this._k === 'values' ? p[1] : [p[0], p[1]], done: false };
});
D(HIP, Symbol.toStringTag, { value: 'Headers Iterator', configurable: true });
HM('entries', function entries() { return new HIter(this, 'entries'); });
HM('keys', function keys() { return new HIter(this, 'keys'); });
HM('values', function values() { return new HIter(this, 'values'); });
D(HP, Symbol.iterator, { value: HP.entries, writable: true, configurable: true });
D(HP, Symbol.toStringTag, { value: 'Headers', configurable: true });
function mkHeaders(guard, list) {
	var h = new Headers();
	var s = hstate(h);
	if (list) s.list = list.slice();
	s.guard = guard;
	return h;
}

/* ---- bodies ---- */
var BS = new WeakMap();
function extract(body, keepalive) {
	/* -> { src: Uint8Array | Promise | stream, type, len } */
	if (body === null || body === undefined) return null;
	if (isRS(body)) {
		if (keepalive) throw te('keepalive bodies cannot be streams');
		if (body.locked || isDisturbed(body)) throw te('The stream is locked or disturbed');
		return { stream: body, type: null };
	}
	if (BlobC && body instanceof BlobC)
		return { src: body.arrayBuffer().then(function (b) { return new Uint8Array(b); }),
			type: body.type || null, len: body.size };
	if (body instanceof ArrayBuffer) return { src: new Uint8Array(body.slice(0)), type: null };
	if (ArrayBuffer.isView(body))
		return { src: new Uint8Array(body.buffer.slice(body.byteOffset, body.byteOffset + body.byteLength)), type: null };
	if (FD && body instanceof FD) return formBody(body);
	if (USP && body instanceof USP)
		return { src: utf8(body.toString()), type: 'application/x-www-form-urlencoded;charset=UTF-8' };
	return { src: utf8(usvStr(body)), type: 'text/plain;charset=UTF-8' };
}
function formBody(fd) {
	var b = '----NetSurfFormBoundary' + Math.random().toString(36).slice(2);
	var parts = [], waits = [];
	function q(v) { return String(v).replace(/\r\n|\r|\n/g, '\r\n').replace(/"/g, '%22').replace(/\r/g, '%0D').replace(/\n/g, '%0A'); }
	var ks = fd._k || [], vs = fd._v || [], fs = fd._f || [], i;
	for (i = 0; i < ks.length; i++) (function (k, v, fn, idx) {
		var head = '--' + b + '\r\nContent-Disposition: form-data; name="' + q(k) + '"';
		if (BlobC && v instanceof BlobC) {
			head += '; filename="' + q(fn !== undefined ? fn : (v.name !== undefined ? v.name : 'blob')) +
				'"\r\nContent-Type: ' + (v.type || 'application/octet-stream') + '\r\n\r\n';
			parts[idx] = [utf8(head)];
			waits.push(v.arrayBuffer().then(function (ab) { parts[idx] = [utf8(head), new Uint8Array(ab), utf8('\r\n')]; }));
		} else {
			parts[idx] = [utf8(head + '\r\n\r\n' + String(v).replace(/\r\n|\r|\n/g, '\r\n') + '\r\n')];
		}
	})(ks[i], vs[i], fs[i], i);
	function join() {
		var all = [], j;
		for (j = 0; j < parts.length; j++) all = all.concat(parts[j]);
		all.push(utf8('--' + b + '--\r\n'));
		return concat(all);
	}
	var type = 'multipart/form-data; boundary=' + b;
	return { src: waits.length ? Promise.all(waits).then(join) : join(), type: type };
}
function concat(arr) {
	var n = 0, i, o, u;
	for (i = 0; i < arr.length; i++) n += arr[i].length;
	u = new Uint8Array(n);
	for (i = 0, o = 0; i < arr.length; i++) { u.set(arr[i], o); o += arr[i].length; }
	return u;
}
function isDisturbed(st) {
	return typeof g.__nsRSDisturbed === 'function' && g.__nsRSDisturbed(st);
}
function bodyInit(o, ex, headers) {
	BS.set(o, { ex: ex, stream: ex && ex.stream ? ex.stream : null, used: false, headers: headers });
}
function bstate(o) {
	var s = BS.get(o);
	if (!s) throw te('Illegal invocation');
	return s;
}
function streamOf(s) {
	if (s.stream) return s.stream;
	if (!s.ex) return null;
	var src = s.ex.src;
	s.stream = new g.ReadableStream({
		start: function (c) {
			if (src instanceof Uint8Array) {
				if (src.length) c.enqueue(src);
				c.close();
			}
		},
		pull: function (c) {
			if (src instanceof Uint8Array) return;
			return Promise.resolve(src).then(function (u) {
				if (u && u.length) c.enqueue(u);
				c.close();
				src = new Uint8Array(0);
			});
		},
		type: undefined
	});
	return s.stream;
}
function used(s) { return s.used || (s.stream ? isDisturbed(s.stream) : false); }
function readAll(s) {
	if (used(s) || (s.stream && s.stream.locked))
		return Promise.reject(te('Body has already been used'));
	s.used = true;
	if (!s.ex && !s.stream) return Promise.resolve(new Uint8Array(0));
	if (!s.stream) return Promise.resolve(s.ex.src);
	var st = s.stream, r = st.getReader(), parts = [];
	function step() {
		return r.read().then(function (x) {
			if (x.done) return concat(parts);
			var v = x.value;
			if (!(v instanceof Uint8Array)) throw te('Body stream chunks must be Uint8Array');
			parts.push(v);
			return step();
		});
	}
	return step();
}
function ctype(o) {
	var h = bstate(o).headers.get('content-type');
	return h;
}
function parseForm(bytes, ct) {
	var fd = new FD(), m, s;
	ct = ct || '';
	if (/^application\/x-www-form-urlencoded/i.test(ct)) {
		new USP(deutf8(bytes)).forEach(function (v, k) { fd.append(k, v); });
		return fd;
	}
	m = /^multipart\/form-data\s*;.*boundary=("?)([^";]+)\1/i.exec(ct);
	if (!m) throw te('Could not parse the body as form data');
	s = '';
	for (var i = 0; i < bytes.length; i++) s += String.fromCharCode(bytes[i]);
	var parts = s.split('--' + m[2]);
	if (parts.length < 2) throw te('Bad multipart body');
	for (i = 1; i < parts.length; i++) {
		var p = parts[i];
		if (p.indexOf('--') === 0) break;
		p = p.replace(/^\r\n/, '').replace(/\r\n$/, '');
		var e = p.indexOf('\r\n\r\n');
		if (e < 0) throw te('Bad multipart part');
		var head = p.slice(0, e), data = p.slice(e + 4);
		var nm = /name="([^"]*)"/i.exec(head), fn = /filename="([^"]*)"/i.exec(head);
		var pt = /content-type:\s*([^\r\n]*)/i.exec(head);
		if (!nm) throw te('Bad multipart part');
		var u8 = new Uint8Array(data.length);
		for (var j = 0; j < data.length; j++) u8[j] = data.charCodeAt(j);
		var name = deutf8(utf8(nm[1]).length ? latin(nm[1]) : new Uint8Array(0));
		if (fn) fd.append(name, new File([u8], deutf8(latin(fn[1])), { type: pt ? pt[1] : '' }));
		else fd.append(name, deutf8(u8));
	}
	return fd;
}
function latin(s) {
	var u = new Uint8Array(s.length), i;
	for (i = 0; i < s.length; i++) u[i] = s.charCodeAt(i) & 255;
	return u;
}
function bodyMixin(P) {
	function A(n, f) { D(P, n, { get: f, enumerable: true, configurable: true }); }
	function M(n, f) { D(P, n, { value: f, writable: true, enumerable: true, configurable: true }); }
	A('body', function () { return streamOf(bstate(this)); });
	A('bodyUsed', function () { return used(bstate(this)); });
	M('arrayBuffer', function arrayBuffer() {
		try { return readAll(bstate(this)).then(function (u) { return u.buffer.slice(u.byteOffset, u.byteOffset + u.byteLength); }); }
		catch (e) { return Promise.reject(e); }
	});
	M('bytes', function bytes() {
		try { return readAll(bstate(this)).then(function (u) { return new Uint8Array(u); }); }
		catch (e) { return Promise.reject(e); }
	});
	M('blob', function blob() {
		var o = this;
		try {
			return readAll(bstate(this)).then(function (u) {
				var t = ctype(o);
				return new BlobC([u], { type: t ? t.toLowerCase() : '' });
			});
		} catch (e) { return Promise.reject(e); }
	});
	M('text', function text() {
		try { return readAll(bstate(this)).then(deutf8); }
		catch (e) { return Promise.reject(e); }
	});
	M('json', function json() {
		try { return readAll(bstate(this)).then(function (u) { return JSON.parse(deutf8(u)); }); }
		catch (e) { return Promise.reject(e); }
	});
	M('formData', function formData() {
		var o = this;
		try { return readAll(bstate(this)).then(function (u) { return parseForm(u, ctype(o)); }); }
		catch (e) { return Promise.reject(e); }
	});
}
function teeBody(s) {
	if (!s.ex && !s.stream) return null;
	if (!s.stream && s.ex.src instanceof Uint8Array) return { src: s.ex.src, type: s.ex.type };
	var st = streamOf(s), pair = st.tee();
	s.stream = pair[0];
	return { stream: pair[1], type: s.ex ? s.ex.type : null };
}

/* ---- Request ---- */
var RQ = new WeakMap();
function enumCheck(v, list, what) {
	v = String(v);
	if (list.indexOf(v) < 0) throw te('Bad ' + what + ': ' + v);
	return v;
}
var NORM = ['DELETE', 'GET', 'HEAD', 'OPTIONS', 'POST', 'PUT'];
function Request(input, init) {
	if (!new.target) throw te("Constructor Request requires 'new'");
	if (arguments.length < 1) throw te("'Request' needs 1 argument");
	init = init === undefined || init === null ? {} : init;
	if (typeof init !== 'object' && typeof init !== 'function') throw te('RequestInit must be an object');
	var r, inReq = null, u;
	if (input instanceof Request) {
		inReq = RQ.get(input);
		r = {};
		for (var k in inReq) r[k] = inReq[k];
		r.headersList = hstate(input.headers).list.slice();
	} else {
		try { u = new URL(usvStr(input), baseURL()); }
		catch (e) { throw te('Invalid URL: ' + input); }
		if (u.username || u.password) throw te('URL has credentials');
		r = { method: 'GET', url: u.href, mode: 'cors', credentials: 'same-origin',
			cache: 'default', redirect: 'follow', referrer: 'about:client',
			referrerPolicy: '', integrity: '', keepalive: false, priority: 'auto',
			signal: null, headersList: [], duplex: 'half' };
	}
	var has = function (n) { return init[n] !== undefined; };
	if (init.window !== undefined && init.window !== null) throw te('RequestInit.window must be null');
	var anyInit = false;
	['method', 'headers', 'body', 'referrer', 'referrerPolicy', 'mode', 'credentials',
		'cache', 'redirect', 'integrity', 'keepalive', 'signal', 'window', 'priority', 'duplex']
		.forEach(function (n) { if (init[n] !== undefined) anyInit = true; });
	if (anyInit && r.mode === 'navigate') r.mode = 'same-origin';
	if (has('referrer')) {
		var rf = usvStr(init.referrer);
		if (rf === '') r.referrer = '';
		else {
			var ru;
			try { ru = new URL(rf, baseURL()); } catch (e) { throw te('Invalid referrer'); }
			r.referrer = (ru.protocol === 'about:' && ru.pathname === 'client') ? 'about:client' : ru.href;
		}
	}
	if (has('referrerPolicy')) r.referrerPolicy = enumCheck(init.referrerPolicy, ['', 'no-referrer',
		'no-referrer-when-downgrade', 'same-origin', 'origin', 'strict-origin',
		'origin-when-cross-origin', 'strict-origin-when-cross-origin', 'unsafe-url'], 'referrerPolicy');
	if (has('mode')) {
		r.mode = enumCheck(init.mode, ['navigate', 'same-origin', 'no-cors', 'cors'], 'mode');
		if (r.mode === 'navigate') throw te('mode "navigate" is not allowed');
	}
	if (has('credentials')) r.credentials = enumCheck(init.credentials, ['omit', 'same-origin', 'include'], 'credentials');
	if (has('cache')) r.cache = enumCheck(init.cache, ['default', 'no-store', 'reload', 'no-cache', 'force-cache', 'only-if-cached'], 'cache');
	if (r.cache === 'only-if-cached' && r.mode !== 'same-origin') throw te('only-if-cached needs mode same-origin');
	if (has('redirect')) r.redirect = enumCheck(init.redirect, ['follow', 'error', 'manual'], 'redirect');
	if (has('integrity')) r.integrity = String(init.integrity);
	if (has('keepalive')) r.keepalive = !!init.keepalive;
	if (has('priority')) r.priority = enumCheck(init.priority, ['high', 'low', 'auto'], 'priority');
	if (has('method')) {
		var m = bstr(init.method, 'method');
		if (!TOKEN.test(m)) throw te('Invalid method: ' + m);
		var up = m.toUpperCase();
		if (up === 'CONNECT' || up === 'TRACE' || up === 'TRACK') throw te('Forbidden method: ' + m);
		r.method = NORM.indexOf(up) >= 0 ? up : m;
	}
	var sig = has('signal') ? init.signal : (inReq ? inReq.signal : null);
	if (has('signal') && init.signal !== null && !(g.AbortSignal && init.signal instanceof g.AbortSignal))
		throw te('signal must be an AbortSignal');
	if (has('duplex')) r.duplex = enumCheck(init.duplex, ['half'], 'duplex');
	var self = this;
	RQ.set(this, r);
	/* the request's own signal follows the given one */
	var ac = g.AbortController ? new g.AbortController() : null;
	if (ac && sig) {
		if (sig.aborted) ac.abort(sig.reason);
		else sig.addEventListener('abort', function () { ac.abort(sig.reason); });
	}
	r.signal = ac ? ac.signal : sig;
	r.mySignal = r.signal;
	var hdrs = mkHeaders(r.mode === 'no-cors' ? 'request-no-cors' : 'request');
	if (has('headers')) fill(hdrs, init.headers);
	else hstate(hdrs).list = r.headersList.slice();
	own(this, '__h', hdrs);
	if (r.mode === 'no-cors' && ['GET', 'HEAD', 'POST'].indexOf(r.method) < 0)
		throw te('Method not allowed in no-cors mode');
	var inBody = inReq ? BS.get(input) : null;
	if ((has('body') && init.body !== null || (inBody && (inBody.ex || inBody.stream))) &&
			(r.method === 'GET' || r.method === 'HEAD'))
		throw te('GET and HEAD requests cannot have a body');
	var ex = null;
	if (has('body') && init.body !== null) {
		ex = extract(init.body, r.keepalive);
		if (ex.type && !hdrs.has('content-type')) hstate(hdrs).list.push(['Content-Type', ex.type]);
		if (ex.stream && !has('duplex')) throw te('duplex "half" is needed for a stream body');
	} else if (inBody && (inBody.ex || inBody.stream) && !has('body')) {
		if (used(inBody) || (inBody.stream && inBody.stream.locked)) throw te('The input body is used');
		ex = inBody.stream ? { stream: inBody.stream, type: inBody.ex ? inBody.ex.type : null } : inBody.ex;
		inBody.used = true;
	} else if (inBody && has('body') && init.body === null) {
		ex = null;
	}
	bodyInit(this, ex, hdrs);
	void self;
}
var QP = Request.prototype;
function QA(n, f) { D(QP, n, { get: f, enumerable: true, configurable: true }); }
function rq(o) { var r = RQ.get(o); if (!r) throw te('Illegal invocation'); return r; }
['method', 'url', 'mode', 'credentials', 'cache', 'redirect', 'referrerPolicy', 'integrity',
	'keepalive', 'duplex'].forEach(function (n) { QA(n, function () { return rq(this)[n]; }); });
QA('referrer', function () { var r = rq(this).referrer; return r === 'about:client' ? 'about:client' : r; });
QA('headers', function () { rq(this); return this.__h; });
QA('destination', function () { rq(this); return ''; });
QA('signal', function () { return rq(this).signal; });
QA('isReloadNavigation', function () { rq(this); return false; });
QA('isHistoryNavigation', function () { rq(this); return false; });
bodyMixin(QP);
D(QP, 'clone', { value: function clone() {
	var r = rq(this), s = bstate(this);
	if (used(s) || (s.stream && s.stream.locked)) throw te('Body has already been used');
	var c = Object.create(QP), k, nr = {};
	for (k in r) nr[k] = r[k];
	var ac = g.AbortController ? new g.AbortController() : null;
	if (ac && r.signal) {
		if (r.signal.aborted) ac.abort(r.signal.reason);
		else r.signal.addEventListener('abort', function () { ac.abort(r.signal.reason); });
		nr.signal = ac.signal;
	}
	RQ.set(c, nr);
	var h = mkHeaders(hstate(this.__h).guard, hstate(this.__h).list);
	own(c, '__h', h);
	bodyInit(c, teeBody(s), h);
	return c;
}, writable: true, enumerable: true, configurable: true });
D(QP, Symbol.toStringTag, { value: 'Request', configurable: true });

/* ---- Response ---- */
var RP_ = new WeakMap();
var NULLBODY = [101, 103, 204, 205, 304];
function initResponse(o, init, ex) {
	init = init === undefined || init === null ? {} : init;
	if (typeof init !== 'object' && typeof init !== 'function') throw te('ResponseInit must be an object');
	var status = init.status === undefined ? 200 : Number(init.status) & 0xffff;
	if (init.status !== undefined && (status !== Number(init.status) || status < 200 || status > 599))
		throw new RangeError('Invalid status: ' + init.status);
	var st = init.statusText === undefined ? '' : bstr(init.statusText, 'statusText');
	if (!/^[\t !-~\x80-\xff]*$/.test(st)) throw te('Invalid statusText');
	var r = { type: 'default', url: '', status: status, statusText: st, redirected: false, urlList: [] };
	RP_.set(o, r);
	var h = mkHeaders('response');
	if (init.headers !== undefined) fill(h, init.headers);
	own(o, '__h', h);
	if (ex) {
		if (NULLBODY.indexOf(status) >= 0) throw te('This status cannot have a body');
		if (ex.type && !h.has('content-type')) hstate(h).list.push(['Content-Type', ex.type]);
	}
	bodyInit(o, ex, h);
}
function Response(body, init) {
	if (!new.target) throw te("Constructor Response requires 'new'");
	initResponse(this, init, extract(body === undefined ? null : body, false));
}
var PP = Response.prototype;
function PA(n, f) { D(PP, n, { get: f, enumerable: true, configurable: true }); }
function rp(o) { var r = RP_.get(o); if (!r) throw te('Illegal invocation'); return r; }
['type', 'status', 'statusText', 'redirected'].forEach(function (n) { PA(n, function () { return rp(this)[n]; }); });
PA('url', function () {
	var u = rp(this).url;
	if (!u) return '';
	try { var x = new URL(u); x.hash = ''; return x.href; } catch (e) { return u; }
});
PA('ok', function () { var s = rp(this).status; return s >= 200 && s <= 299; });
PA('headers', function () { rp(this); return this.__h; });
bodyMixin(PP);
D(PP, 'clone', { value: function clone() {
	var r = rp(this), s = bstate(this);
	if (used(s) || (s.stream && s.stream.locked)) throw te('Body has already been used');
	var c = Object.create(PP), k, nr = {};
	for (k in r) nr[k] = r[k];
	RP_.set(c, nr);
	var h = mkHeaders(hstate(this.__h).guard, hstate(this.__h).list);
	own(c, '__h', h);
	bodyInit(c, teeBody(s), h);
	return c;
}, writable: true, enumerable: true, configurable: true });
D(PP, Symbol.toStringTag, { value: 'Response', configurable: true });
function SM(n, f) { D(Response, n, { value: f, writable: true, enumerable: true, configurable: true }); }
SM('error', function error() {
	var o = Object.create(PP);
	RP_.set(o, { type: 'error', url: '', status: 0, statusText: '', redirected: false });
	var h = mkHeaders('immutable');
	own(o, '__h', h);
	bodyInit(o, null, h);
	return o;
});
SM('redirect', function redirect(url, status) {
	var u;
	try { u = new URL(usvStr(url), baseURL()); } catch (e) { throw te('Invalid URL'); }
	status = status === undefined ? 302 : Number(status);
	if ([301, 302, 303, 307, 308].indexOf(status) < 0) throw new RangeError('Invalid redirect status');
	var o = Object.create(PP);
	RP_.set(o, { type: 'default', url: '', status: status, statusText: '', redirected: false });
	var h = mkHeaders('immutable', [['Location', u.href]]);
	own(o, '__h', h);
	bodyInit(o, null, h);
	return o;
});
SM('json', function json(data, init) {
	var t = JSON.stringify(data);
	if (t === undefined) throw te('The data cannot be serialised as JSON');
	var o = Object.create(PP);
	initResponse(o, init, { src: utf8(t), type: 'application/json' });
	return o;
});

/* ---- fetch() ---- */
function hdrList(raw) {
	var out = [], lines = String(raw || '').split(/\r?\n/), i, c, l, stext = '';
	for (i = 0; i < lines.length; i++) {
		l = lines[i];
		if (/^HTTP\/[0-9.]+ /.test(l)) { out = []; stext = l.replace(/^HTTP\/[0-9.]+ +[0-9]+ ?/, ''); continue; }
		c = l.indexOf(':');
		if (c > 0) out.push([l.slice(0, c).trim(), trimWs(l.slice(c + 1))]);
	}
	return { list: out, stext: stext };
}
function fetch(input, init) {
	var req;
	try { req = new Request(input, init); } catch (e) { return Promise.reject(e); }
	var r = RQ.get(req), sig = r.signal;
	if (sig && sig.aborted) return Promise.reject(sig.reason);
	var bs = BS.get(req);
	var bodyP = (bs.ex || bs.stream) ? readAll(bs) : Promise.resolve(null);
	return new Promise(function (resolve, reject) {
		var x = new RawX(), done = false;
		function fail(e) { if (!done) { done = true; reject(e); } }
		if (sig) sig.addEventListener('abort', function () {
			try { x.abort(); } catch (e) {}
			fail(sig.reason);
		});
		bodyP.then(function (u) {
			if (done) return;
			try {
				x.open(r.method, r.url, true);
				x.responseType = 'arraybuffer';
				hstate(req.headers).list.forEach(function (p) { x.setRequestHeader(p[0], p[1]); });
			} catch (e) { fail(te('Failed to fetch')); return; }
			x.onreadystatechange = function () {
				if (x.readyState !== 4 || done) return;
				if (!x.status) { fail(te('Failed to fetch')); return; }
				var h = hdrList(x.__responseHeadersRaw || (x.getAllResponseHeaders && x.getAllResponseHeaders()));
				var o = Object.create(PP), url = x.responseURL || r.url;
				RP_.set(o, { type: 'basic', url: url, status: x.status, statusText: h.stext,
					redirected: url !== r.url });
				var hd = mkHeaders('immutable', h.list.filter(function (p) {
					var n = p[0].toLowerCase(); return n !== 'set-cookie' && n !== 'set-cookie2'; }));
				own(o, '__h', hd);
				var ab = x.response instanceof ArrayBuffer ? x.response : utf8(String(x.responseText || '')).buffer;
				bodyInit(o, NULLBODY.indexOf(x.status) >= 0 || r.method === 'HEAD' ? null :
					{ src: new Uint8Array(ab), type: null }, hd);
				done = true;
				resolve(o);
			};
			x.send(u && u.length ? deutf8(u) : null);
		}, fail);
	});
}

[['Headers', Headers], ['Request', Request], ['Response', Response], ['fetch', fetch]].forEach(function (p) {
	try { D(g, p[0], { value: p[1], writable: true, configurable: true }); }
	catch (e) { try { g[p[0]] = p[1]; } catch (e2) {} }
});
})();

/* ==== TextDecoder as the Encoding Standard has it (JS phase, wpt
 * encoding): every label (html5_enc.js, loaded on first use for anything
 * but UTF-8), the single-byte legacy encodings, x-user-defined, UTF-8 and
 * UTF-16LE/BE decoders written as the spec's state machines (so streaming
 * and fatal mode behave), the BOM rules (ignoreBOM, one BOM per stream),
 * a copy of the input, RangeError for "replacement".  Written for this
 * port from the spec.  The CJK decoders (gbk/gb18030, big5, euc-jp,
 * iso-2022-jp, shift_jis, euc-kr) follow the spec's algorithms over
 * native indexes (qjs_cjk_impl.h, port/tools/gencjk.py). */
(function () {
var g = globalThis, D = Object.defineProperty;
var loadEnc = g.__nsLazyEnc;
if (typeof loadEnc === 'function') delete g.__nsLazyEnc;
var FAST = { 'utf-8': 'utf-8', 'utf8': 'utf-8', 'unicode-1-1-utf-8': 'utf-8',
	'unicode11utf8': 'utf-8', 'unicode20utf8': 'utf-8', 'x-unicode20utf8': 'utf-8' };
var data = null;
function tables() {
	if (!data) {
		if (!g.__nsEncData && loadEnc) { try { loadEnc(); } catch (e) {} }
		data = g.__nsEncData || { labels: FAST, sb: {} };
		try { delete g.__nsEncData; } catch (e) {}
	}
	return data;
}
function lookup(label) {
	/* ASCII lower case only, as the spec says (a Kelvin sign is no 'k') */
	var l = String(label).replace(/^[\t\n\f\r ]+|[\t\n\f\r ]+$/g, '')
		.replace(/[A-Z]+/g, function (c) { return c.toLowerCase(); });
	return FAST[l] || tables().labels[l] || null;
}
function sbTable(name) {
	var sb = tables().sb;
	return sb[name] || (name === 'iso-8859-8-i' ? sb['iso-8859-8'] : null);
}
/* the CJK decoders, from the Encoding Standard's algorithms; the indexes
 * are native (__nsEncIndex / __nsEncGbRange, qjs_cjk_impl.h) */
var encIndex = g.__nsEncIndex, gbRange = g.__nsEncGbRange;
try { delete g.__nsEncIndex; delete g.__nsEncGbRange; } catch (e) {}
var HAVE_CJK = typeof encIndex === 'function' && typeof gbRange === 'function';
function idx(t, p) { return p === null ? null : encIndex(t, p); }
function gb18030Dec() {
	var first = 0, second = 0, third = 0;
	return {
		push: function (o, b) {
			var s2, t3, cp, lead, ptr, off;
			if (third) {
				if (b < 0x30 || b > 0x39) {
					s2 = second; t3 = third;
					first = second = third = 0;
					o.err();
					this.push(o, s2); this.push(o, t3); this.push(o, b);
					return;
				}
				cp = gbRange((first - 0x81) * 12600 + (second - 0x30) * 1260 +
					(third - 0x81) * 10 + b - 0x30);
				first = second = third = 0;
				if (cp === null) o.err(); else o.cp(cp);
				return;
			}
			if (second) {
				if (b >= 0x81 && b <= 0xFE) { third = b; return; }
				s2 = second;
				first = second = 0;
				o.err();
				this.push(o, s2); this.push(o, b);
				return;
			}
			if (first) {
				if (b >= 0x30 && b <= 0x39) { second = b; return; }
				lead = first; first = 0; ptr = null;
				off = b < 0x7F ? 0x40 : 0x41;
				if ((b >= 0x40 && b <= 0x7E) || (b >= 0x80 && b <= 0xFE))
					ptr = (lead - 0x81) * 190 + (b - off);
				cp = idx(4, ptr);
				if (cp !== null) { o.cp(cp); return; }
				o.err();
				if (b < 0x80) this.push(o, b);
				return;
			}
			if (b < 0x80) o.cp(b);
			else if (b === 0x80) o.cp(0x20AC);
			else if (b <= 0xFE) first = b;
			else o.err();
		},
		end: function (o) { if (first || second || third) { first = second = third = 0; o.err(); } }
	};
}
function big5Dec() {
	var lead = 0;
	return {
		push: function (o, b) {
			var l, ptr = null, off, cp;
			if (lead) {
				l = lead; lead = 0;
				off = b < 0x7F ? 0x40 : 0x62;
				if ((b >= 0x40 && b <= 0x7E) || (b >= 0xA1 && b <= 0xFE))
					ptr = (l - 0x81) * 157 + (b - off);
				if (ptr === 1133) { o.cp(0xCA); o.cp(0x304); return; }
				if (ptr === 1135) { o.cp(0xCA); o.cp(0x30C); return; }
				if (ptr === 1164) { o.cp(0xEA); o.cp(0x304); return; }
				if (ptr === 1166) { o.cp(0xEA); o.cp(0x30C); return; }
				cp = idx(3, ptr);
				if (cp !== null) { o.cp(cp); return; }
				o.err();
				if (b < 0x80) this.push(o, b);
				return;
			}
			if (b < 0x80) o.cp(b);
			else if (b >= 0x81 && b <= 0xFE) lead = b;
			else o.err();
		},
		end: function (o) { if (lead) { lead = 0; o.err(); } }
	};
}
function eucJpDec() {
	var lead = 0, j212 = false;
	return {
		push: function (o, b) {
			var l, cp = null;
			if (lead === 0x8E && b >= 0xA1 && b <= 0xDF) { lead = 0; o.cp(0xFF61 - 0xA1 + b); return; }
			if (lead === 0x8F && b >= 0xA1 && b <= 0xFE) { j212 = true; lead = b; return; }
			if (lead) {
				l = lead; lead = 0;
				if (l >= 0xA1 && l <= 0xFE && b >= 0xA1 && b <= 0xFE)
					cp = idx(j212 ? 1 : 0, (l - 0xA1) * 94 + b - 0xA1);
				j212 = false;
				if (cp !== null) { o.cp(cp); return; }
				o.err();
				if (b < 0x80) this.push(o, b);
				return;
			}
			if (b < 0x80) o.cp(b);
			else if (b === 0x8E || b === 0x8F || (b >= 0xA1 && b <= 0xFE)) lead = b;
			else o.err();
		},
		end: function (o) { if (lead) { lead = 0; o.err(); } }
	};
}
function shiftJisDec() {
	var lead = 0;
	return {
		push: function (o, b) {
			var l, ptr = null, off, lo, cp;
			if (lead) {
				l = lead; lead = 0;
				off = b < 0x7F ? 0x40 : 0x41;
				lo = l < 0xA0 ? 0x81 : 0xC1;
				if ((b >= 0x40 && b <= 0x7E) || (b >= 0x80 && b <= 0xFC))
					ptr = (l - lo) * 188 + b - off;
				if (ptr !== null && ptr >= 8836 && ptr <= 10715) { o.cp(0xE000 - 8836 + ptr); return; }
				cp = idx(0, ptr);
				if (cp !== null) { o.cp(cp); return; }
				o.err();
				if (b < 0x80) this.push(o, b);
				return;
			}
			if (b <= 0x80) o.cp(b);
			else if (b >= 0xA1 && b <= 0xDF) o.cp(0xFF61 - 0xA1 + b);
			else if ((b >= 0x81 && b <= 0x9F) || (b >= 0xE0 && b <= 0xFC)) lead = b;
			else o.err();
		},
		end: function (o) { if (lead) { lead = 0; o.err(); } }
	};
}
function eucKrDec() {
	var lead = 0;
	return {
		push: function (o, b) {
			var l, cp = null;
			if (lead) {
				l = lead; lead = 0;
				if (b >= 0x41 && b <= 0xFE) cp = idx(2, (l - 0x81) * 190 + (b - 0x41));
				if (cp !== null) { o.cp(cp); return; }
				o.err();
				if (b < 0x80) this.push(o, b);
				return;
			}
			if (b < 0x80) o.cp(b);
			else if (b >= 0x81 && b <= 0xFE) lead = b;
			else o.err();
		},
		end: function (o) { if (lead) { lead = 0; o.err(); } }
	};
}
function iso2022JpDec() {
	/* states: 0 ASCII, 1 Roman, 2 Katakana, 3 lead byte, 4 trail byte,
	 * 5 escape start, 6 escape */
	var st = 0, outSt = 0, lead = 0, outFlag = false;
	function emit(o, c) { outFlag = false; o.cp(c); }
	return {
		push: function (o, b) {
			var l, ns;
			switch (st) {
			case 0:
				if (b === 0x1B) { st = 5; return; }
				if (b < 0x80 && b !== 0x0E && b !== 0x0F) { emit(o, b); return; }
				outFlag = false; o.err(); return;
			case 1:
				if (b === 0x1B) { st = 5; return; }
				if (b === 0x5C) { emit(o, 0xA5); return; }
				if (b === 0x7E) { emit(o, 0x203E); return; }
				if (b < 0x80 && b !== 0x0E && b !== 0x0F) { emit(o, b); return; }
				outFlag = false; o.err(); return;
			case 2:
				if (b === 0x1B) { st = 5; return; }
				if (b >= 0x21 && b <= 0x5F) { emit(o, 0xFF61 - 0x21 + b); return; }
				outFlag = false; o.err(); return;
			case 3:
				if (b === 0x1B) { st = 5; return; }
				if (b >= 0x21 && b <= 0x7E) { outFlag = false; lead = b; st = 4; return; }
				outFlag = false; o.err(); return;
			case 4:
				if (b === 0x1B) { st = 5; o.err(); return; }
				st = 3;
				if (b >= 0x21 && b <= 0x7E) {
					var cp = idx(0, (lead - 0x21) * 94 + b - 0x21);
					if (cp === null) o.err(); else o.cp(cp);
					return;
				}
				o.err(); return;
			case 5:
				if (b === 0x24 || b === 0x28) { lead = b; st = 6; return; }
				outFlag = false; st = outSt; o.err();
				this.push(o, b);
				return;
			case 6:
				l = lead; lead = 0; ns = -1;
				if (l === 0x28 && b === 0x42) ns = 0;
				else if (l === 0x28 && b === 0x4A) ns = 1;
				else if (l === 0x28 && b === 0x49) ns = 2;
				else if (l === 0x24 && (b === 0x40 || b === 0x42)) ns = 3;
				if (ns >= 0) {
					st = outSt = ns;
					var was = outFlag;
					outFlag = true;
					if (was) o.err();
					return;
				}
				outFlag = false; st = outSt; o.err();
				this.push(o, l); this.push(o, b);
				return;
			}
		},
		end: function (o) {
			if (st === 4) { st = 3; o.err(); }
			else if (st === 5) { outFlag = false; st = outSt; o.err(); }
			else if (st === 6) {
				var l = lead;
				lead = 0; outFlag = false; st = outSt; o.err();
				this.push(o, l);
				/* the byte pushed back meets the end of the input too */
				this.end(o);
			}
		}
	};
}
var CJK = { 'gbk': gb18030Dec, 'gb18030': gb18030Dec, 'big5': big5Dec,
	'euc-jp': eucJpDec, 'iso-2022-jp': iso2022JpDec, 'shift_jis': shiftJisDec,
	'euc-kr': eucKrDec };
var UNSUPPORTED = HAVE_CJK ? [] : ['gbk', 'gb18030', 'big5', 'euc-jp', 'iso-2022-jp', 'shift_jis', 'euc-kr'];
var S = new WeakMap();
function st(o) {
	var s = S.get(o);
	if (!s) throw new TypeError('Illegal invocation');
	return s;
}

/* decoders: push(out, byte) and end(out); out.err() reports an error */
function utf8Dec() {
	var cp = 0, need = 0, seen = 0, lo = 0x80, hi = 0xBF;
	return {
		push: function (o, b) {
			if (need === 0) {
				if (b < 0x80) { o.cp(b); return; }
				if (b >= 0xC2 && b <= 0xDF) { need = 1; cp = b & 0x1F; }
				else if (b >= 0xE0 && b <= 0xEF) {
					if (b === 0xE0) lo = 0xA0;
					if (b === 0xED) hi = 0x9F;
					need = 2; cp = b & 0xF;
				} else if (b >= 0xF0 && b <= 0xF4) {
					if (b === 0xF0) lo = 0x90;
					if (b === 0xF4) hi = 0x8F;
					need = 3; cp = b & 0x7;
				} else { o.err(); }
				return;
			}
			if (b < lo || b > hi) {
				cp = need = seen = 0; lo = 0x80; hi = 0xBF;
				o.err();
				this.push(o, b);
				return;
			}
			lo = 0x80; hi = 0xBF;
			cp = (cp << 6) | (b & 0x3F);
			if (++seen !== need) return;
			var c = cp;
			cp = need = seen = 0;
			o.cp(c);
		},
		end: function (o) {
			if (need) { cp = need = seen = 0; lo = 0x80; hi = 0xBF; o.err(); }
		}
	};
}
function utf16Dec(be) {
	var lead = -1, sur = -1;
	return {
		push: function (o, b) {
			if (lead < 0) { lead = b; return; }
			var cu = be ? (lead << 8) + b : (b << 8) + lead;
			lead = -1;
			if (sur >= 0) {
				var s = sur;
				sur = -1;
				if (cu >= 0xDC00 && cu <= 0xDFFF) {
					o.cp(0x10000 + ((s - 0xD800) << 10) + (cu - 0xDC00));
					return;
				}
				o.err();
				/* the unit is processed again */
			}
			if (cu >= 0xD800 && cu <= 0xDBFF) { sur = cu; return; }
			if (cu >= 0xDC00 && cu <= 0xDFFF) { o.err(); return; }
			o.cp(cu);
		},
		end: function (o) {
			if (lead >= 0 || sur >= 0) { lead = sur = -1; o.err(); }
		}
	};
}
function sbDec(table) {
	return {
		push: function (o, b) {
			if (b < 0x80) { o.cp(b); return; }
			var c = table.charCodeAt(b - 0x80);
			if (c === 0xFFFD) o.err(); else o.cp(c);
		},
		end: function () {}
	};
}
function xudDec() {
	return {
		push: function (o, b) { o.cp(b < 0x80 ? b : 0xF780 + b - 0x80); },
		end: function () {}
	};
}
function newDec(enc) {
	if (enc === 'utf-8') return utf8Dec();
	if (enc === 'utf-16le') return utf16Dec(false);
	if (enc === 'utf-16be') return utf16Dec(true);
	if (enc === 'x-user-defined') return xudDec();
	if (CJK[enc]) return CJK[enc]();
	return sbDec(sbTable(enc));
}

function TextDecoder(label, options) {
	if (!new.target) throw new TypeError("Constructor TextDecoder requires 'new'");
	var enc = lookup(label === undefined ? 'utf-8' : label);
	if (!enc || enc === 'replacement') throw new RangeError('The encoding label is not supported: ' + label);
	if (UNSUPPORTED.indexOf(enc) >= 0 || (enc !== 'utf-8' && enc !== 'utf-16le' &&
			enc !== 'utf-16be' && enc !== 'x-user-defined' && !CJK[enc] && !sbTable(enc)))
		throw new RangeError('The encoding is not supported yet: ' + enc);
	if (options !== undefined && options !== null && typeof options !== 'object' && typeof options !== 'function')
		throw new TypeError('options must be an object');
	options = options || {};
	S.set(this, { enc: enc, fatal: !!options.fatal, nobom: !!options.ignoreBOM,
		dec: null, bomSeen: false, more: false });
}
var P = TextDecoder.prototype;
D(P, 'encoding', { get: function () { return st(this).enc; }, enumerable: true, configurable: true });
D(P, 'fatal', { get: function () { return st(this).fatal; }, enumerable: true, configurable: true });
D(P, 'ignoreBOM', { get: function () { return st(this).nobom; }, enumerable: true, configurable: true });
function bytesOf(input) {
	if (input === undefined) return new Uint8Array(0);
	var buf, off = 0, len;
	if (input instanceof ArrayBuffer ||
			(typeof SharedArrayBuffer === 'function' && input instanceof SharedArrayBuffer)) {
		buf = input; len = input.byteLength;
	} else if (ArrayBuffer.isView(input)) {
		buf = input.buffer; off = input.byteOffset; len = input.byteLength;
	} else {
		throw new TypeError('decode needs an ArrayBuffer or a view of one');
	}
	/* a copy: the caller may change the buffer during decoding (a detached
	 * buffer reads as empty) */
	if (!len || !buf.byteLength) return new Uint8Array(0);
	return new Uint8Array(buf.slice(off, off + len));
}
D(P, 'decode', { value: function decode(input, options) {
	var s = st(this);
	if (options !== undefined && options !== null && typeof options !== 'object' && typeof options !== 'function')
		throw new TypeError('options must be an object');
	/* WebIDL converts the options before the body copies the bytes */
	var stream = !!(options && options.stream), a = bytesOf(input);
	if (!s.more) { s.dec = newDec(s.enc); s.bomSeen = false; }
	s.more = stream;
	var out = '', buf = [], fatal = s.fatal, bomRule = !s.nobom &&
		(s.enc === 'utf-8' || s.enc === 'utf-16le' || s.enc === 'utf-16be');
	var o = {
		cp: function (c) {
			if (bomRule && !s.bomSeen) {
				s.bomSeen = true;
				if (c === 0xFEFF) return;
			}
			if (c >= 0x10000) {
				c -= 0x10000;
				buf.push(0xD800 + (c >> 10), 0xDC00 + (c & 0x3FF));
			} else buf.push(c);
			if (buf.length >= 4096) { out += String.fromCharCode.apply(null, buf); buf = []; }
		},
		err: function () {
			if (fatal) {
				s.more = false;
				throw new TypeError('The encoded data is not valid ' + s.enc);
			}
			o.cp(0xFFFD);
		}
	};
	var d = s.dec, i;
	for (i = 0; i < a.length; i++) d.push(o, a[i]);
	if (!stream) d.end(o);
	return out + String.fromCharCode.apply(null, buf);
}, writable: true, enumerable: true, configurable: true });
if (typeof Symbol === 'function' && Symbol.toStringTag)
	D(P, Symbol.toStringTag, { value: 'TextDecoder', configurable: true });
/* for XMLHttpRequest's text decoding */
D(g, '__nsEncLookup', { value: lookup, writable: true, configurable: true });
try { D(g, 'TextDecoder', { value: TextDecoder, writable: true, configurable: true }); }
catch (e) { try { g.TextDecoder = TextDecoder; } catch (e2) {} }
})();
