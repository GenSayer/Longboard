/* The global scope of a Web Worker (legacy-Windows port).
 *
 * A worker runs in its own QuickJS context in the page's runtime, on the
 * browser's one thread: qjs_worker_impl.h starts it, runs its timers and
 * passes messages between it and the page on the timer pump, serialised
 * with JS_WriteObject/JS_ReadObject (structured clone).  So a worker is
 * isolated from the page and asynchronous, but a busy one holds up the
 * page the way a long script does.
 *
 * The natives (taken here and removed from the global):
 *   __nsPost([kind, payload], transfer)  to the page
 *   __nsClose()                          end after this task
 *   __nsTimer(fn, ms, repeat, args)      -> id;  __nsClearTimer(id)
 *   __nsLog(text)  __nsClone(v)
 * Kinds to the page: 0 message, 1 fetch request, 2 uncaught error,
 * 5 message on a shared worker's port.  From the page (__nsDeliver):
 * 0 message, 1 fetch reply, 4 connect (shared), 5 port message.
 *
 * Network: fetch() is passed to the page, which fetches for the worker.
 * importScripts() takes scripts the page fetched before the worker
 * started (the string arguments of importScripts calls in its source);
 * others fail with NetworkError.  XMLHttpRequest is asynchronous only,
 * over fetch; URL and URLSearchParams are the page's code (qjs_port.c
 * url_js).  No IndexedDB or OffscreenCanvas here. */
(function () {
var g = globalThis, D = Object.defineProperty;
var post = g.__nsPost, closeNative = g.__nsClose, timer = g.__nsTimer,
	clearTimer = g.__nsClearTimer, logNative = g.__nsLog,
	cloneNative = g.__nsClone;
['__nsPost', '__nsClose', '__nsTimer', '__nsClearTimer', '__nsLog',
	'__nsClone'].forEach(function (k) { delete g[k]; });
var seed = null, imports = {}, closed = false;

function hidden(o, k, v) {
	D(o, k, { value: v, writable: true, configurable: true });
}

/* ---- DOMException, events, EventTarget ---- */
var CODES = { IndexSizeError: 1, NotFoundError: 8, NotSupportedError: 9,
	InvalidStateError: 11, SyntaxError: 12, NetworkError: 19,
	AbortError: 20, DataCloneError: 25 };
function DOMException(message, name) {
	this.message = message === undefined ? '' : String(message);
	this.name = name === undefined ? 'Error' : String(name);
	this.code = CODES[this.name] || 0;
}
DOMException.prototype = Object.create(Error.prototype);
hidden(DOMException.prototype, 'constructor', DOMException);

function Event(type, init) {
	if (!(this instanceof Event)) throw new TypeError('Constructor requires new');
	init = init || {};
	this.type = String(type);
	this.bubbles = !!init.bubbles;
	this.cancelable = !!init.cancelable;
	this.defaultPrevented = false;
	this.target = this.currentTarget = null;
	this.timeStamp = Date.now();
	this.isTrusted = false;
	hidden(this, '_stop', false);
}
Event.prototype.preventDefault = function () {
	if (this.cancelable) this.defaultPrevented = true;
};
Event.prototype.stopPropagation = function () {};
Event.prototype.stopImmediatePropagation = function () { this._stop = true; };

function sub(name, base, fields) {
	var C = function (type, init) {
		base.call(this, type, init);
		fields.call(this, init || {});
	};
	C.prototype = Object.create(base.prototype);
	hidden(C.prototype, 'constructor', C);
	D(C, 'name', { value: name });
	return C;
}
var MessageEvent = sub('MessageEvent', Event, function (i) {
	this.data = i.data === undefined ? null : i.data;
	this.origin = i.origin || '';
	this.lastEventId = i.lastEventId || '';
	this.source = i.source || null;
	this.ports = i.ports || [];
});
var ErrorEvent = sub('ErrorEvent', Event, function (i) {
	this.message = i.message || '';
	this.filename = i.filename || '';
	this.lineno = i.lineno || 0;
	this.colno = i.colno || 0;
	this.error = i.error === undefined ? null : i.error;
});

function EventTarget() {}
EventTarget.prototype.addEventListener = function (t, fn) {
	var m, a;
	if (typeof fn !== 'function' && !(fn && typeof fn.handleEvent === 'function'))
		return;
	if (!this.hasOwnProperty('_ls')) hidden(this, '_ls', {});
	m = this._ls; a = m[t] || (m[t] = []);
	if (a.indexOf(fn) < 0) a.push(fn);
	if (this._onListen) this._onListen(String(t));
};
EventTarget.prototype.removeEventListener = function (t, fn) {
	var a = this._ls && this._ls[t], i;
	if (a && (i = a.indexOf(fn)) >= 0) a.splice(i, 1);
};
/* listeners and the on<type> handler; an exception in one is reported
 * and the others still run */
EventTarget.prototype.dispatchEvent = function (ev) {
	var list = [], h = this['on' + ev.type], a = this._ls && this._ls[ev.type],
		i, f, r;
	ev.target = ev.currentTarget = this;
	if (typeof h === 'function') list.push(h);
	if (a) list = list.concat(a);
	for (i = 0; i < list.length && !ev._stop; i++) {
		f = list[i];
		try {
			r = (typeof f === 'function') ? f.call(this, ev) :
				f.handleEvent(ev);
			if (f === h && r === false && ev.cancelable)
				ev.defaultPrevented = true;
		} catch (e) {
			reportError(e);
		}
	}
	return !ev.defaultPrevented;
};

/* ---- the global scope ---- */
function WorkerGlobalScope() { throw new TypeError('Illegal constructor'); }
WorkerGlobalScope.prototype = Object.create(EventTarget.prototype);
function DedicatedWorkerGlobalScope() { throw new TypeError('Illegal constructor'); }
DedicatedWorkerGlobalScope.prototype = Object.create(WorkerGlobalScope.prototype);
function SharedWorkerGlobalScope() { throw new TypeError('Illegal constructor'); }
SharedWorkerGlobalScope.prototype = Object.create(WorkerGlobalScope.prototype);

/* line and column of the innermost frame ("at f (url:L:C)") */
function where(e) {
	var lines = e && e.stack ? String(e.stack).split('\n') : [], i, m;
	for (i = 0; i < lines.length; i++) {
		m = /:(\d+)(?::(\d+))?\)?\s*$/.exec(lines[i]);
		if (m) return { lineno: +m[1], colno: m[2] ? +m[2] : 0 };
	}
	return { lineno: 0, colno: 0 };
}
/* an uncaught exception: the error event here, then (if not cancelled)
 * on the Worker object in the page */
function reportError(e) {
	var msg = (e && e.name && e.message !== undefined) ?
		e.name + ': ' + e.message : 'Uncaught ' + String(e);
	var w = where(e), ev, h, go = true;
	logNative('error ' + msg + (e && e.stack ? '\n' + e.stack : ''));
	ev = new ErrorEvent('error', { cancelable: true, message: msg,
		filename: seed ? seed.url : '', lineno: w.lineno, colno: w.colno,
		error: e });
	h = g.onerror;
	if (typeof h === 'function') {
		try {
			if (h.call(g, msg, ev.filename, w.lineno, w.colno, e) === true)
				go = false;
		} catch (x) {}
	}
	if (go && g._ls && g._ls.error) {
		var a = g._ls.error.slice(), i;
		ev.target = ev.currentTarget = g;
		for (i = 0; i < a.length; i++) {
			try { a[i].call(g, ev); } catch (x) {}
		}
		if (ev.defaultPrevented) go = false;
	}
	if (go) post([2, { message: msg, filename: ev.filename,
		lineno: w.lineno, colno: w.colno }], []);
}
hidden(g, 'reportError', reportError);

function cloneErr(e) {
	if (e instanceof DOMException) return e;
	return new DOMException(String(e && e.message || e), 'DataCloneError');
}
/* WebAssembly.Module in messages (html5_wasm.js, evaluated after this) */
function wpack(d) {
	return typeof g.__nsWasmPack === 'function' ? g.__nsWasmPack(d) : d;
}
function wunpack(d) {
	return typeof g.__nsWasmUnpack === 'function' ? g.__nsWasmUnpack(d) : d;
}
function postMessage(data, transfer) {
	if (transfer && !Array.isArray(transfer)) transfer = transfer.transfer;
	try { post([0, wpack(data)], transfer || []); }
	catch (e) { throw cloneErr(e); }
}

/* ---- timers, console, base64, text codecs, performance ---- */
function addTimer(repeat) {
	return function (fn, ms) {
		var args = Array.prototype.slice.call(arguments, 2);
		if (typeof fn !== 'function') fn = new Function(String(fn));
		ms = +ms || 0;
		return timer(fn, ms < 0 ? 0 : ms, repeat, args);
	};
}
function fmt(a) {
	return Array.prototype.map.call(a, function (x) {
		if (typeof x === 'string') return x;
		try { return JSON.stringify(x); } catch (e) { return String(x); }
	}).join(' ');
}
var console = {};
['log', 'info', 'warn', 'error', 'debug', 'trace'].forEach(function (k) {
	console[k] = function () { logNative(k + ' ' + fmt(arguments)); };
});
console.assert = function (c) {
	if (!c) logNative('assert ' + fmt(Array.prototype.slice.call(arguments, 1)));
};

var B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/';
function btoa(s) {
	var out = '', i, a, b, c;
	s = String(s);
	for (i = 0; i < s.length; i++)
		if (s.charCodeAt(i) > 255)
			throw new DOMException('character out of range',
				'InvalidCharacterError');
	for (i = 0; i < s.length; i += 3) {
		a = s.charCodeAt(i); b = s.charCodeAt(i + 1); c = s.charCodeAt(i + 2);
		out += B64.charAt(a >> 2) + B64.charAt(((a & 3) << 4) | (b >> 4)) +
			(i + 1 < s.length ? B64.charAt(((b & 15) << 2) | (c >> 6)) : '=') +
			(i + 2 < s.length ? B64.charAt(c & 63) : '=');
	}
	return out;
}
function atob(s) {
	var out = '', bits = 0, n = 0, i, v;
	s = String(s).replace(/[\t\n\f\r ]/g, '');
	if (s.length % 4 === 0) s = s.replace(/==?$/, '');
	if (s.length % 4 === 1 || /[^A-Za-z0-9+\/]/.test(s))
		throw new DOMException('invalid base64', 'InvalidCharacterError');
	for (i = 0; i < s.length; i++) {
		v = B64.indexOf(s.charAt(i));
		bits = (bits << 6) | v; n += 6;
		if (n >= 8) { n -= 8; out += String.fromCharCode((bits >> n) & 255); }
	}
	return out;
}
function TextEncoder() {}
D(TextEncoder.prototype, 'encoding', { get: function () { return 'utf-8'; } });
TextEncoder.prototype.encode = function (s) {
	var u = unescape(encodeURIComponent(String(s === undefined ? '' : s))),
		a = new Uint8Array(u.length), i;
	for (i = 0; i < u.length; i++) a[i] = u.charCodeAt(i);
	return a;
};
function TextDecoder(label) {
	label = String(label === undefined ? 'utf-8' : label).toLowerCase();
	if (label !== 'utf-8' && label !== 'utf8')
		throw new RangeError('only utf-8 here');
}
D(TextDecoder.prototype, 'encoding', { get: function () { return 'utf-8'; } });
TextDecoder.prototype.decode = function (b) {
	var a, s = '', i;
	if (b === undefined) return '';
	a = (b instanceof ArrayBuffer) ? new Uint8Array(b) :
		new Uint8Array(b.buffer, b.byteOffset, b.byteLength);
	for (i = 0; i < a.length; i++) s += String.fromCharCode(a[i]);
	try { return decodeURIComponent(escape(s)); }
	catch (e) { return s.replace(/[\x80-\xff]/g, '\ufffd'); }
};
var t0 = Date.now();
var performance = { timeOrigin: t0,
	now: function () { return Date.now() - t0; },
	mark: function () {}, measure: function () {},
	getEntries: function () { return []; } };

/* ---- location, navigator ---- */
function WorkerLocation() {}
function parseUrl(u) {
	var m = /^([a-z][a-z0-9+.\-]*:)(?:\/\/([^\/?#]*))?([^?#]*)(\?[^#]*)?(#.*)?$/i.exec(u) || [];
	var host = m[2] || '', hp = /^(.*?)(?::(\d+))?$/.exec(host.replace(/^.*@/, ''));
	var l = new WorkerLocation();
	l.href = u; l.protocol = (m[1] || '').toLowerCase(); l.host = host;
	l.hostname = hp[1]; l.port = hp[2] || ''; l.pathname = m[3] || '/';
	l.search = m[4] && m[4] !== '?' ? m[4] : '';
	l.hash = m[5] && m[5] !== '#' ? m[5] : '';
	l.origin = (l.protocol === 'http:' || l.protocol === 'https:') ?
		l.protocol + '//' + host : 'null';
	return l;
}
WorkerLocation.prototype.toString = function () { return this.href; };
/* a URL relative to the worker's */
function resolve(u) {
	var base = seed.url, m;
	u = String(u);
	if (/^[a-z][a-z0-9+.\-]*:/i.test(u)) return u;
	m = /^([a-z][a-z0-9+.\-]*:)(\/\/[^\/?#]*)?([^?#]*)/i.exec(base);
	if (!m) return u;
	if (u.slice(0, 2) === '//') return m[1] + u;
	if (u.charAt(0) === '/') return m[1] + (m[2] || '') + u;
	if (u.charAt(0) === '?' || u.charAt(0) === '#')
		return base.replace(u.charAt(0) === '?' ? /[?#].*$/ : /#.*$/, '') + u;
	var dir = m[3].replace(/[^\/]*$/, '') + u, parts = [], i, seg;
	seg = dir.split('/');
	for (i = 0; i < seg.length; i++) {
		if (seg[i] === '..') { if (parts.length > 1) parts.pop(); }
		else if (seg[i] !== '.') parts.push(seg[i]);
	}
	return m[1] + (m[2] || '') + parts.join('/');
}

function importScripts() {
	var i, u, src;
	for (i = 0; i < arguments.length; i++) {
		u = resolve(arguments[i]);
		src = imports[u];
		if (src === undefined)
			throw new DOMException('importScripts: ' + u +
				' was not fetched (only the string arguments of' +
				' importScripts calls in the worker\'s source are)',
				'NetworkError');
		(0, eval)(src);
	}
}

/* ---- fetch, through the page ---- */
var fetches = {}, fetchId = 1;
function Headers(list) {
	var m = {};
	(list || []).forEach(function (p) { m[String(p[0]).toLowerCase()] = String(p[1]); });
	hidden(this, '_m', m);
}
Headers.prototype.get = function (k) {
	var v = this._m[String(k).toLowerCase()];
	return v === undefined ? null : v;
};
Headers.prototype.has = function (k) { return String(k).toLowerCase() in this._m; };
Headers.prototype.forEach = function (cb, t) {
	var k;
	for (k in this._m) cb.call(t, this._m[k], k, this);
};
function Response(r) {
	hidden(this, '_b', r.body || new ArrayBuffer(0));
	hidden(this, '_used', false);
	this.ok = r.status >= 200 && r.status < 300;
	this.status = r.status;
	this.statusText = r.statusText || '';
	this.url = r.url || '';
	this.type = 'basic';
	this.redirected = false;
	this.headers = new Headers(r.headers);
}
function take(r) {
	if (r._used) return Promise.reject(new TypeError('body already used'));
	r._used = true;
	return Promise.resolve(r._b);
}
D(Response.prototype, 'bodyUsed', { get: function () { return this._used; } });
Response.prototype.arrayBuffer = function () { return take(this); };
Response.prototype.text = function () {
	return take(this).then(function (b) { return new TextDecoder().decode(b); });
};
Response.prototype.json = function () {
	return this.text().then(function (t) { return JSON.parse(t); });
};
Response.prototype.clone = function () {
	var r = Object.create(Response.prototype), k;
	for (k in this) if (this.hasOwnProperty(k)) r[k] = this[k];
	hidden(r, '_b', this._b.slice(0));
	hidden(r, '_used', false);
	return r;
};
function fetch(input, init) {
	var id = fetchId++, url = resolve(input && input.url ? input.url : input),
		h = [], body = init && init.body, k;
	init = init || {};
	if (init.headers) {
		if (typeof init.headers.forEach === 'function' && !Array.isArray(init.headers))
			init.headers.forEach(function (v, k2) { h.push([k2, v]); });
		else if (Array.isArray(init.headers)) h = init.headers.slice();
		else for (k in init.headers) h.push([k, init.headers[k]]);
	}
	if (body !== undefined && body !== null && typeof body !== 'string' &&
			!(body instanceof ArrayBuffer) && !ArrayBuffer.isView(body))
		body = String(body);
	return new Promise(function (res, rej) {
		fetches[id] = [res, rej];
		post([1, { id: id, url: url, method: String(init.method || 'GET'),
			headers: h, body: body === undefined ? null : body }], []);
	});
}

/* ---- XMLHttpRequest, asynchronous only, over fetch above (port) ----
 * A synchronous one (open(m, u, false)) would have to wait inside a task
 * for the page to fetch, which runs on the same thread: send() throws
 * NetworkError, as a browser does for a sync request that fails. */
function XMLHttpRequest() {
	hidden(this, '_ls', {});
	hidden(this, '_h', []);
	hidden(this, '_rh', null);
	hidden(this, '_m', 'GET');
	hidden(this, '_u', '');
	hidden(this, '_async', true);
	hidden(this, '_gen', 0);
	this.readyState = 0;
	this.status = 0;
	this.statusText = '';
	this.response = null;
	this.responseText = '';
	this.responseURL = '';
	this.responseType = '';
	this.timeout = 0;
	this.withCredentials = false;
	this.upload = new EventTarget();
	this.onreadystatechange = this.onload = this.onerror = this.onloadend =
		this.onloadstart = this.onprogress = this.onabort = this.ontimeout = null;
}
XMLHttpRequest.prototype = Object.create(EventTarget.prototype);
hidden(XMLHttpRequest.prototype, 'constructor', XMLHttpRequest);
['UNSENT', 'OPENED', 'HEADERS_RECEIVED', 'LOADING', 'DONE'].forEach(function (k, i) {
	D(XMLHttpRequest, k, { value: i, enumerable: true });
	D(XMLHttpRequest.prototype, k, { value: i, enumerable: true });
});
function xfire(x, type, n) {
	var ev = new Event(type);
	ev.lengthComputable = n !== undefined;
	ev.loaded = ev.total = n || 0;
	x.dispatchEvent(ev);
}
function xstate(x, s) {
	x.readyState = s;
	xfire(x, 'readystatechange');
}
XMLHttpRequest.prototype.open = function (m, u, async) {
	this._m = String(m).toUpperCase();
	this._u = resolve(u);
	this._async = async === undefined ? true : !!async;
	this._h = [];
	this._rh = null;
	this._gen++;
	this.status = 0;
	this.statusText = '';
	this.response = null;
	this.responseText = '';
	xstate(this, 1);
};
XMLHttpRequest.prototype.setRequestHeader = function (k, v) {
	if (this.readyState !== 1)
		throw new DOMException('not opened', 'InvalidStateError');
	this._h.push([String(k), String(v)]);
};
XMLHttpRequest.prototype.overrideMimeType = function () {};
XMLHttpRequest.prototype.getResponseHeader = function (k) {
	return this._rh ? this._rh.get(k) : null;
};
XMLHttpRequest.prototype.getAllResponseHeaders = function () {
	var o = '';
	if (this._rh) this._rh.forEach(function (v, k) { o += k + ': ' + v + '\r\n'; });
	return o;
};
XMLHttpRequest.prototype.abort = function () {
	this._gen++;
	if (this.readyState > 0 && this.readyState < 4) {
		this.readyState = 4;
		xfire(this, 'readystatechange');
		xfire(this, 'abort');
		xfire(this, 'loadend');
	}
	this.readyState = 0;
};
XMLHttpRequest.prototype.send = function (body) {
	var x = this, gen = x._gen;
	if (x.readyState !== 1)
		throw new DOMException('not opened', 'InvalidStateError');
	if (!x._async)
		throw new DOMException('synchronous XMLHttpRequest is not' +
			' supported in this worker', 'NetworkError');
	xfire(x, 'loadstart', 0);
	fetch(x._u, { method: x._m, headers: x._h,
		body: x._m === 'GET' || x._m === 'HEAD' ? null : body }).then(function (r) {
		if (gen !== x._gen) return;
		x._rh = r.headers;
		x.status = r.status;
		x.statusText = r.statusText;
		x.responseURL = r.url;
		xstate(x, 2);
		return r.arrayBuffer().then(function (b) {
			var t = x.responseType;
			if (gen !== x._gen) return;
			xstate(x, 3);
			if (t === 'arraybuffer') x.response = b;
			else if (t === 'blob' && typeof Blob === 'function')
				x.response = new Blob([b]);
			else {
				x.responseText = new TextDecoder().decode(b);
				if (t === 'json') {
					try { x.response = JSON.parse(x.responseText); }
					catch (e) { x.response = null; }
				} else x.response = x.responseText;
			}
			xfire(x, 'progress', b.byteLength);
			xstate(x, 4);
			xfire(x, 'load', b.byteLength);
			xfire(x, 'loadend', b.byteLength);
		});
	}, function () {
		if (gen !== x._gen) return;
		x.status = 0;
		xstate(x, 4);
		xfire(x, 'error');
		xfire(x, 'loadend');
	});
};

/* ---- shared worker ports ---- */
var ports = {};
function WorkerPort(id) {
	hidden(this, '_id', id);
	hidden(this, '_started', false);
	hidden(this, '_q', []);
	this.onmessage = null;
	this.onmessageerror = null;
}
WorkerPort.prototype = Object.create(EventTarget.prototype);
hidden(WorkerPort.prototype, 'constructor', WorkerPort);
WorkerPort.prototype.postMessage = function (data, transfer) {
	if (transfer && !Array.isArray(transfer)) transfer = transfer.transfer;
	try { post([5, { port: this._id, d: wpack(data) }], transfer || []); }
	catch (e) { throw cloneErr(e); }
};
WorkerPort.prototype.start = function () {
	var q = this._q, i;
	if (this._started) return;
	this._started = true;
	this._q = [];
	for (i = 0; i < q.length; i++) this.dispatchEvent(q[i]);
};
WorkerPort.prototype.close = function () { delete ports[this._id]; };
/* setting onmessage starts the port, as in browsers */
D(WorkerPort.prototype, 'onmessage', {
	get: function () { return this._onm || null; },
	set: function (f) {
		hidden(this, '_onm', typeof f === 'function' ? f : null);
		this.start();
	} });
WorkerPort.prototype.dispatchEvent = function (ev) {
	var h = this._onm, a = this._ls && this._ls[ev.type], list = [], i;
	ev.target = ev.currentTarget = this;
	if (h && ev.type === 'message') list.push(h);
	if (a) list = list.concat(a);
	for (i = 0; i < list.length; i++) {
		try { list[i].call(this, ev); } catch (e) { reportError(e); }
	}
	return true;
};

/* stand-ins for MessagePorts the page transferred (html5_dom.js __nsPB):
 * what one posts goes back to the page with kind 6, to the real port */
var stands = {};
function standIn(id) {
	var s = stands[id];
	if (s) return s;
	s = stands[id] = new WorkerPort(-1);
	hidden(s, 'postMessage', function (d) { post([6, { back: id, v: d }], []); });
	hidden(s, 'close', function () { delete stands[id]; });
	return s;
}
function unref(v, depth) {
	var k;
	if (!v || typeof v !== 'object' || depth > 2) return v;
	if (typeof v.__nsPortRef === 'string') return standIn(v.__nsPortRef);
	for (k in v) if (Object.prototype.hasOwnProperty.call(v, k))
		v[k] = unref(v[k], depth + 1);
	return v;
}

/* ---- from the page ---- */
function deliver(m) {
	var kind = m[0], p = m[1], f, port, d, ev;
	if (closed) return;
	if (kind === 0) {
		d = wunpack(p);
		if (m[2] && m[2].length) d = unref(d, 0);
		g.dispatchEvent(new MessageEvent('message', { data: d,
			ports: m[2] && m[2].length ? m[2].map(standIn) : [] }));
	} else if (kind === 6) {
		port = p && p.to !== undefined ? stands[p.to] : null;
		if (!port) return;
		ev = new MessageEvent('message', { data: p.v });
		if (port._started) port.dispatchEvent(ev);
		else port._q.push(ev);
	} else if (kind === 1) {
		f = fetches[p.id];
		delete fetches[p.id];
		if (!f) return;
		if (p.error) f[1](new TypeError('Failed to fetch: ' + p.error));
		else f[0](new Response(p));
	} else if (kind === 4) {
		port = ports[p] = new WorkerPort(p);
		g.dispatchEvent(new MessageEvent('connect', { data: '',
			ports: [port], source: port }));
	} else if (kind === 5) {
		port = ports[p.port];
		if (!port) return;
		var ev = new MessageEvent('message', { data: wunpack(p.d) });
		if (port._started) port.dispatchEvent(ev);
		else port._q.push(ev);
	}
}

function init(s) {
	seed = s;
	imports = s.imports || {};
	var proto = s.shared ? SharedWorkerGlobalScope.prototype :
		DedicatedWorkerGlobalScope.prototype;
	try { Object.setPrototypeOf(g, proto); } catch (e) {}
	if (typeof g.dispatchEvent !== 'function')
		['addEventListener', 'removeEventListener', 'dispatchEvent'].forEach(
			function (k) { hidden(g, k, EventTarget.prototype[k]); });
	hidden(g, 'self', g);
	hidden(g, 'name', String(s.name || ''));
	hidden(g, 'location', parseUrl(s.url));
	hidden(g, 'navigator', { userAgent: s.ua || '', appName: 'Netscape',
		appCodeName: 'Mozilla', appVersion: String(s.ua || '').replace(/^Mozilla\//, ''),
		platform: s.platform || 'Win32', product: 'Gecko',
		language: s.lang || 'en-GB', languages: [s.lang || 'en-GB'],
		onLine: true, hardwareConcurrency: 1 });
	hidden(g, 'origin', g.location.origin);
	hidden(g, 'isSecureContext', g.location.protocol === 'https:' ||
		g.location.hostname === 'localhost' || g.location.protocol === 'file:');
	g.onmessage = g.onmessageerror = g.onerror = null;
	if (s.shared) g.onconnect = null;
	else hidden(g, 'postMessage', postMessage);
}

var api = {
	DOMException: DOMException, Event: Event, MessageEvent: MessageEvent,
	ErrorEvent: ErrorEvent, EventTarget: EventTarget,
	WorkerGlobalScope: WorkerGlobalScope,
	DedicatedWorkerGlobalScope: DedicatedWorkerGlobalScope,
	SharedWorkerGlobalScope: SharedWorkerGlobalScope,
	WorkerLocation: WorkerLocation, MessagePort: WorkerPort,
	importScripts: importScripts, close: function () {
		closed = true;
		closeNative();
	},
	setTimeout: addTimer(false), setInterval: addTimer(true),
	clearTimeout: function (id) { clearTimer(+id || 0); },
	clearInterval: function (id) { clearTimer(+id || 0); },
	queueMicrotask: function (fn) { Promise.resolve().then(fn); },
	structuredClone: function (v) {
		try { return cloneNative(v); } catch (e) { throw cloneErr(e); }
	},
	console: console, btoa: btoa, atob: atob,
	TextEncoder: TextEncoder, TextDecoder: TextDecoder,
	performance: performance, fetch: fetch, Headers: Headers,
	Response: Response, XMLHttpRequest: XMLHttpRequest,
	__nsInit: init, __nsDeliver: deliver, __nsReport: reportError
};
Object.keys(api).forEach(function (k) { hidden(g, k, api[k]); });

/* the parts a page loads on first use, the same way here (port): Intl,
 * IndexedDB (a worker's own in-memory databases, as a page's are its own:
 * nothing is saved to disk) and the streams API */
(function () {
	var load = g.__nsLazy;
	if (typeof load !== 'function') return;
	function lazy(mod, names) {
		var done = false;
		function now() {
			if (done) return;
			done = true;
			names.forEach(function (n) { delete g[n]; });
			load(mod);
		}
		names.forEach(function (n) {
			if (n in g) return;
			D(g, n, { configurable: true, enumerable: false,
				get: function () { now(); return g[n]; },
				set: function (v) {
					now();
					D(g, n, { value: v, writable: true, configurable: true });
				} });
		});
	}
	lazy('intl', ['Intl']);
	lazy('idb', ['indexedDB', 'IDBFactory', 'IDBDatabase', 'IDBTransaction',
		'IDBObjectStore', 'IDBIndex', 'IDBCursor', 'IDBCursorWithValue',
		'IDBKeyRange', 'IDBRequest', 'IDBOpenDBRequest']);
	lazy('streams', ['ReadableStream', 'ReadableStreamDefaultReader',
		'ReadableStreamBYOBReader', 'ReadableByteStreamController',
		'ReadableStreamBYOBRequest', 'TextDecoderStream', 'TextEncoderStream',
		'ReadableStreamDefaultController', 'WritableStream',
		'WritableStreamDefaultWriter', 'WritableStreamDefaultController',
		'TransformStream', 'TransformStreamDefaultController',
		'CountQueuingStrategy', 'ByteLengthQueuingStrategy']);
})();
})();
