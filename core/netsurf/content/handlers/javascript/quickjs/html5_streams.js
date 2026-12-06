/*
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * Streams API in JS.
 *
 * Built into html5_streams_js.h by port/tools/js2c.py; run that after changing
 * this file.
 * Loaded on first use: html5_dom.js puts placeholder getters on the globals
 * this file defines, and the first access evaluates it (__nsLazy).
 */
/* Streams as the WHATWG Streams Standard has them, written for this port
 * from the spec's algorithms (names follow the spec): ReadableStream with
 * default and byte controllers, default and BYOB readers, tee (default and
 * byte), pipeTo/pipeThrough, async iteration, ReadableStream.from;
 * WritableStream with its writer and controller (signal); TransformStream
 * (incl. transformer.cancel); the queuing strategies; TextEncoderStream
 * and TextDecoderStream; Blob.prototype.stream as a byte stream.  Internal
 * slots live behind one symbol per object.  Not done: transferring
 * streams (postMessage), real ArrayBuffer detaching where the engine has
 * no ArrayBuffer.prototype.transfer (then buffers are copied). */
(function () {
var g = globalThis;
if (g.__nsStreamsLoaded) return;
Object.defineProperty(g, '__nsStreamsLoaded', { value: 1 });
var K = typeof Symbol === 'function' ? Symbol('streams') : '__nsS';
var D = Object.defineProperty;
function noop() {}
function te(m) { return new TypeError(m); }
function sl(o) { return (o !== null && (typeof o === 'object' || typeof o === 'function')) ? o[K] : undefined; }
function mk(o, kind, fields) {
	fields.kind = kind;
	D(o, K, { value: fields });
	return fields;
}
function is(o, kind) { var s = sl(o); return !!s && s.kind === kind; }
function defer() {
	var d = { settled: false };
	d.p = new Promise(function (r, j) {
		d.res = function (v) { if (!d.settled) { d.settled = true; r(v); } };
		d.rej = function (e) { if (!d.settled) { d.settled = true; j(e); } };
	});
	return d;
}
function handled(p) { p.then(undefined, noop); return p; }
function resolvedD(v) { var d = defer(); d.res(v); return d; }
function rejectedD(e) { var d = defer(); handled(d.p); d.rej(e); return d; }
function pcall(f, o, args) {
	if (f === undefined) return Promise.resolve();
	try { return Promise.resolve(Reflect.apply(f, o, args)); } catch (e) { return Promise.reject(e); }
}
function micro(f) { Promise.resolve().then(f); }
function isObj(x) { return x !== null && (typeof x === 'object' || typeof x === 'function'); }
function method(o, name, what) {
	var f = o[name];
	if (f === undefined || f === null) return undefined;
	if (typeof f !== 'function') throw te(what + '.' + name + ' is not a function');
	return f;
}
function dict(x, what) {
	if (x === undefined || x === null) return {};
	if (!isObj(x)) throw te(what + ' must be an object');
	return x;
}
function transfer(buf) {
	if (isDetached(buf)) throw te('The buffer is detached');
	if (typeof buf.transfer === 'function') return buf.transfer();
	return buf.slice(0);
}
function isDetached(buf) {
	if (buf.detached !== undefined) return buf.detached;
	return false;
}
function canTransfer(buf) { return !isDetached(buf); }
function isNonNegNum(v) { return typeof v === 'number' && v === v && v >= 0; }

/* ---- queue with sizes ---- */
function enqueueValueWithSize(c, v, size) {
	if (!isNonNegNum(size) || size === Infinity) throw new RangeError('Invalid chunk size');
	c.queue.push({ v: v, size: size });
	c.queueTotalSize += size;
}
function dequeueValue(c) {
	var p = c.queue.shift();
	c.queueTotalSize -= p.size;
	if (c.queueTotalSize < 0) c.queueTotalSize = 0;
	return p.v;
}
function peekQueueValue(c) { return c.queue[0].v; }
function resetQueue(c) { c.queue = []; c.queueTotalSize = 0; }

/* ---- strategies ---- */
function strategyDict(s, what) {
	s = dict(s, what);
	var hwm = s.highWaterMark, size = s.size;
	if (size !== undefined && typeof size !== 'function') throw te(what + '.size is not a function');
	return { hwm: hwm === undefined ? undefined : Number(hwm), size: size };
}
function extractHWM(sd, def) {
	if (sd.hwm === undefined) return def;
	if (sd.hwm !== sd.hwm || sd.hwm < 0) throw new RangeError('Invalid highWaterMark');
	return sd.hwm;
}
function extractSize(sd) {
	var f = sd.size;
	if (f === undefined) return function () { return 1; };
	return function (chunk) { return f(chunk); };
}

/* ======================= ReadableStream ======================= */
function ReadableStream(source, strategy) {
	if (!new.target) throw te("Constructor ReadableStream requires 'new'");
	var src = source === undefined ? null : source;
	if (source === null || (src !== null && !isObj(src))) throw te('The underlying source must be an object');
	var sd = strategyDict(strategy, 'strategy');
	src = src || {};
	var aacs = src.autoAllocateChunkSize, cancel = method(src, 'cancel', 'source'),
		pull = method(src, 'pull', 'source'), start = method(src, 'start', 'source'),
		type = src.type;
	if (type !== undefined) type = String(type);
	if (aacs !== undefined) {
		aacs = Number(aacs);
		if (!(aacs === aacs && aacs !== Infinity && aacs !== -Infinity) || aacs < 0 || aacs > 9007199254740991)
			throw te('Invalid autoAllocateChunkSize');
		aacs = Math.floor(aacs);
	}
	initRS(this);
	if (type === 'bytes') {
		if (sd.size !== undefined) throw new RangeError('A byte stream cannot have a size function');
		var hwm = extractHWM(sd, 0);
		if (aacs === 0) throw te('autoAllocateChunkSize must be greater than 0');
		var bc = Object.create(ReadableByteStreamController.prototype);
		setUpRBSC(this, bc, function (c) { return start ? Reflect.apply(start, src, [c]) : undefined; },
			function (c) { return pcall(pull, src, [c]); },
			function (r) { return pcall(cancel, src, [r]); }, hwm, aacs);
	} else if (type !== undefined) {
		throw te('Invalid type: ' + type);
	} else {
		var dc = Object.create(ReadableStreamDefaultController.prototype);
		setUpRSDC(this, dc, function (c) { return start ? Reflect.apply(start, src, [c]) : undefined; },
			function (c) { return pcall(pull, src, [c]); },
			function (r) { return pcall(cancel, src, [r]); }, extractHWM(sd, 1), extractSize(sd));
	}
}
function initRS(stream) {
	return mk(stream, 'rs', { state: 'readable', reader: undefined, storedError: undefined,
		disturbed: false, controller: undefined });
}
function createRS(start, pull, cancel, hwm, size) {
	var s = Object.create(ReadableStream.prototype);
	initRS(s);
	var c = Object.create(ReadableStreamDefaultController.prototype);
	setUpRSDC(s, c, start, pull, cancel, hwm === undefined ? 1 : hwm, size || function () { return 1; });
	return s;
}
function createRBS(start, pull, cancel) {
	var s = Object.create(ReadableStream.prototype);
	initRS(s);
	var c = Object.create(ReadableByteStreamController.prototype);
	setUpRBSC(s, c, start, pull, cancel, 0, undefined);
	return s;
}
function rsOf(o) {
	var s = sl(o);
	if (!s || s.kind !== 'rs') throw te('Illegal invocation');
	return s;
}
function isLocked(stream) { return sl(stream).reader !== undefined; }
var RSP = ReadableStream.prototype;
function M(P, n, f) { D(P, n, { value: f, writable: true, enumerable: true, configurable: true }); }
function G(P, n, f) { D(P, n, { get: f, enumerable: true, configurable: true }); }
G(RSP, 'locked', function () { rsOf(this); return isLocked(this); });
M(RSP, 'cancel', function cancel(reason) {
	if (!is(this, 'rs')) return Promise.reject(te('Illegal invocation'));
	if (isLocked(this)) return Promise.reject(te('The stream is locked'));
	return rsCancel(this, reason);
});
M(RSP, 'getReader', function getReader(options) {
	rsOf(this);
	options = dict(options, 'options');
	var mode = options.mode;
	if (mode === undefined) return acquireDefaultReader(this);
	mode = String(mode);
	if (mode !== 'byob') throw te('Invalid reader mode: ' + mode);
	return acquireBYOBReader(this);
});
function isSignal(x) {
	/* the binding's AbortSignal keeps its own listener list (longboard_qjs.c);
	 * an object merely made from AbortSignal.prototype has none */
	return isObj(x) && !!g.AbortSignal && g.AbortSignal.prototype.isPrototypeOf(x) &&
		Object.prototype.hasOwnProperty.call(x, '_listeners');
}
function pipeOptions(o) {
	o = dict(o, 'options');
	var pa = !!o.preventAbort, pc = !!o.preventCancel, pcl = !!o.preventClose, sig = o.signal;
	if (sig !== undefined && !isSignal(sig))
		throw te('options.signal is not an AbortSignal');
	return { preventAbort: pa, preventCancel: pc, preventClose: pcl, signal: sig };
}
M(RSP, 'pipeThrough', function pipeThrough(transform, options) {
	rsOf(this);
	if (!isObj(transform)) throw te('pipeThrough needs a {readable, writable} pair');
	var readable = transform.readable;
	if (!is(readable, 'rs')) throw te('transform.readable is not a ReadableStream');
	var writable = transform.writable;
	if (!is(writable, 'ws')) throw te('transform.writable is not a WritableStream');
	var o = pipeOptions(options);
	if (isLocked(this)) throw te('The stream is locked');
	if (isWSLocked(writable)) throw te('transform.writable is locked');
	handled(rsPipeTo(this, writable, o.preventClose, o.preventAbort, o.preventCancel, o.signal));
	return readable;
});
M(RSP, 'pipeTo', function pipeTo(dest, options) {
	if (!is(this, 'rs')) return Promise.reject(te('Illegal invocation'));
	if (!is(dest, 'ws')) return Promise.reject(te('pipeTo needs a WritableStream'));
	var o;
	try { o = pipeOptions(options); } catch (e) { return Promise.reject(e); }
	if (isLocked(this)) return Promise.reject(te('The stream is locked'));
	if (isWSLocked(dest)) return Promise.reject(te('The destination is locked'));
	return rsPipeTo(this, dest, o.preventClose, o.preventAbort, o.preventCancel, o.signal);
});
M(RSP, 'tee', function tee() {
	rsOf(this);
	return is(sl(this).controller, 'rbsc') ? byteTee(this) : defaultTee(this);
});
D(ReadableStream, 'from', { value: function from(asyncIterable) {
	return rsFromIterable(asyncIterable);
}, writable: true, enumerable: true, configurable: true });

function rsCancel(stream, reason) {
	var s = sl(stream);
	s.disturbed = true;
	if (s.state === 'closed') return Promise.resolve();
	if (s.state === 'errored') return Promise.reject(s.storedError);
	rsClose(stream);
	var r = s.reader;
	if (r !== undefined && is(r, 'byobr')) {
		var rr = sl(r).readIntoRequests;
		sl(r).readIntoRequests = [];
		rr.forEach(function (q) { q.close(undefined); });
	}
	var c = s.controller;
	return sl(c).cancelSteps(reason).then(noop);
}
function rsClose(stream) {
	var s = sl(stream);
	s.state = 'closed';
	var r = s.reader;
	if (r === undefined) return;
	sl(r).closed.res(undefined);
	if (is(r, 'dr')) {
		var rq = sl(r).readRequests;
		sl(r).readRequests = [];
		rq.forEach(function (q) { q.close(); });
	}
}
function rsError(stream, e) {
	var s = sl(stream);
	s.state = 'errored';
	s.storedError = e;
	var r = s.reader;
	if (r === undefined) return;
	handled(sl(r).closed.p);
	sl(r).closed.rej(e);
	if (is(r, 'dr')) errorReadRequests(r, e);
	else errorReadIntoRequests(r, e);
}
function errorReadRequests(r, e) {
	var rq = sl(r).readRequests;
	sl(r).readRequests = [];
	rq.forEach(function (q) { q.error(e); });
}
function errorReadIntoRequests(r, e) {
	var rq = sl(r).readIntoRequests;
	sl(r).readIntoRequests = [];
	rq.forEach(function (q) { q.error(e); });
}
function addReadRequest(stream, rr) { sl(sl(stream).reader).readRequests.push(rr); }
function addReadIntoRequest(stream, rr) { sl(sl(stream).reader).readIntoRequests.push(rr); }
function fulfillReadRequest(stream, chunk, done) {
	var r = sl(stream).reader, q = sl(r).readRequests.shift();
	if (done) q.close(); else q.chunk(chunk);
}
function fulfillReadIntoRequest(stream, chunk, done) {
	var r = sl(stream).reader, q = sl(r).readIntoRequests.shift();
	if (done) q.close(chunk); else q.chunk(chunk);
}
function numReadRequests(stream) { return sl(sl(stream).reader).readRequests.length; }
function numReadIntoRequests(stream) { return sl(sl(stream).reader).readIntoRequests.length; }
function hasDefaultReader(stream) { var r = sl(stream).reader; return r !== undefined && is(r, 'dr'); }
function hasBYOBReader(stream) { var r = sl(stream).reader; return r !== undefined && is(r, 'byobr'); }

/* ---- readers ---- */
function genericInit(reader, stream) {
	var r = sl(reader), s = sl(stream);
	r.stream = stream;
	s.reader = reader;
	if (s.state === 'readable') r.closed = defer();
	else if (s.state === 'closed') r.closed = resolvedD(undefined);
	else r.closed = rejectedD(s.storedError);
}
function genericRelease(reader) {
	var r = sl(reader), stream = r.stream, s = sl(stream);
	var err = te('The reader was released');
	if (s.state === 'readable') { handled(r.closed.p); r.closed.rej(err); }
	else r.closed = rejectedD(err);
	handled(r.closed.p);
	sl(s.controller).releaseSteps();
	s.reader = undefined;
	r.stream = undefined;
}
function genericCancel(reader, reason) { return rsCancel(sl(reader).stream, reason); }

function ReadableStreamDefaultReader(stream) {
	if (!new.target) throw te("Constructor ReadableStreamDefaultReader requires 'new'");
	if (!is(stream, 'rs')) throw te('Not a ReadableStream');
	setUpDefaultReader(this, stream);
}
function setUpDefaultReader(reader, stream) {
	if (isLocked(stream)) throw te('The stream is locked');
	mk(reader, 'dr', { stream: undefined, closed: undefined, readRequests: [] });
	genericInit(reader, stream);
}
function acquireDefaultReader(stream) {
	var r = Object.create(ReadableStreamDefaultReader.prototype);
	setUpDefaultReader(r, stream);
	return r;
}
function defaultReaderRead(reader, rr) {
	var stream = sl(reader).stream, s = sl(stream);
	s.disturbed = true;
	if (s.state === 'closed') rr.close();
	else if (s.state === 'errored') rr.error(s.storedError);
	else sl(s.controller).pullSteps(rr);
}
function defaultReaderRelease(reader) {
	genericRelease(reader);
	errorReadRequests(reader, te('The reader was released'));
}
function readerMethods(P, kind) {
	G(P, 'closed', function () {
		if (!is(this, kind)) return Promise.reject(te('Illegal invocation'));
		return sl(this).closed.p;
	});
	M(P, 'cancel', function cancel(reason) {
		if (!is(this, kind)) return Promise.reject(te('Illegal invocation'));
		if (sl(this).stream === undefined) return Promise.reject(te('The reader has no stream'));
		return genericCancel(this, reason);
	});
}
var DRP = ReadableStreamDefaultReader.prototype;
readerMethods(DRP, 'dr');
M(DRP, 'read', function read() {
	if (!is(this, 'dr')) return Promise.reject(te('Illegal invocation'));
	if (sl(this).stream === undefined) return Promise.reject(te('The reader has no stream'));
	var d = defer();
	defaultReaderRead(this, {
		chunk: function (c) { d.res({ value: c, done: false }); },
		close: function () { d.res({ value: undefined, done: true }); },
		error: function (e) { d.rej(e); }
	});
	return d.p;
});
M(DRP, 'releaseLock', function releaseLock() {
	if (!is(this, 'dr')) throw te('Illegal invocation');
	if (sl(this).stream === undefined) return;
	defaultReaderRelease(this);
});

function ReadableStreamBYOBReader(stream) {
	if (!new.target) throw te("Constructor ReadableStreamBYOBReader requires 'new'");
	if (!is(stream, 'rs')) throw te('Not a ReadableStream');
	setUpBYOBReader(this, stream);
}
function setUpBYOBReader(reader, stream) {
	if (isLocked(stream)) throw te('The stream is locked');
	if (!is(sl(stream).controller, 'rbsc')) throw te('BYOB readers need a byte stream');
	mk(reader, 'byobr', { stream: undefined, closed: undefined, readIntoRequests: [] });
	genericInit(reader, stream);
}
function acquireBYOBReader(stream) {
	var r = Object.create(ReadableStreamBYOBReader.prototype);
	setUpBYOBReader(r, stream);
	return r;
}
function byobReaderRead(reader, view, min, rir) {
	var stream = sl(reader).stream, s = sl(stream);
	s.disturbed = true;
	if (s.state === 'errored') rir.error(s.storedError);
	else rbscPullInto(s.controller, view, min, rir);
}
function byobReaderRelease(reader) {
	genericRelease(reader);
	errorReadIntoRequests(reader, te('The reader was released'));
}
var BRP = ReadableStreamBYOBReader.prototype;
readerMethods(BRP, 'byobr');
M(BRP, 'read', function read(view, options) {
	if (!is(this, 'byobr')) return Promise.reject(te('Illegal invocation'));
	if (!ArrayBuffer.isView(view)) return Promise.reject(te('read() needs an ArrayBufferView'));
	var min;
	try {
		options = dict(options, 'options');
		min = options.min === undefined ? 1 : Number(options.min);
		if (min !== min || min === Infinity || min < 0 || min > 9007199254740991) throw te('Invalid min');
		min = Math.floor(min);
	} catch (e) { return Promise.reject(e); }
	if (view.byteLength === 0) return Promise.reject(te('The view is empty'));
	if (view.buffer.byteLength === 0) return Promise.reject(te('The buffer is empty'));
	if (isDetached(view.buffer)) return Promise.reject(te('The buffer is detached'));
	if (min === 0) return Promise.reject(te('min must be greater than 0'));
	if (view instanceof DataView) {
		if (min > view.byteLength) return Promise.reject(new RangeError('min is larger than the view'));
	} else if (min > view.length) {
		return Promise.reject(new RangeError('min is larger than the view'));
	}
	if (sl(this).stream === undefined) return Promise.reject(te('The reader has no stream'));
	var d = defer();
	byobReaderRead(this, view, min, {
		chunk: function (c) { d.res({ value: c, done: false }); },
		close: function (c) { d.res({ value: c, done: true }); },
		error: function (e) { d.rej(e); }
	});
	return d.p;
});
M(BRP, 'releaseLock', function releaseLock() {
	if (!is(this, 'byobr')) throw te('Illegal invocation');
	if (sl(this).stream === undefined) return;
	byobReaderRelease(this);
});

/* ---- default controller ---- */
function ReadableStreamDefaultController() { throw te('Illegal constructor'); }
function setUpRSDC(stream, controller, start, pull, cancel, hwm, size) {
	var c = mk(controller, 'rsdc', { stream: stream, queue: [], queueTotalSize: 0,
		started: false, closeRequested: false, pullAgain: false, pulling: false,
		strategySizeAlgorithm: size, strategyHWM: hwm, pullAlgorithm: pull,
		cancelAlgorithm: cancel });
	c.cancelSteps = function (reason) {
		resetQueue(c);
		var result = c.cancelAlgorithm(reason);
		rsdcClearAlgorithms(c);
		return result;
	};
	c.pullSteps = function (rr) {
		if (c.queue.length > 0) {
			var chunk = dequeueValue(c);
			if (c.closeRequested && c.queue.length === 0) {
				rsdcClearAlgorithms(c);
				rsClose(stream);
			} else rsdcCallPullIfNeeded(controller);
			rr.chunk(chunk);
		} else {
			addReadRequest(stream, rr);
			rsdcCallPullIfNeeded(controller);
		}
	};
	c.releaseSteps = noop;
	sl(stream).controller = controller;
	var r;
	r = start(controller);
	Promise.resolve(r).then(function () {
		c.started = true;
		rsdcCallPullIfNeeded(controller);
	}, function (e) { rsdcError(controller, e); });
}
function rsdcClearAlgorithms(c) { c.pullAlgorithm = undefined; c.cancelAlgorithm = undefined; c.strategySizeAlgorithm = undefined; }
function rsdcCanCloseOrEnqueue(controller) {
	var c = sl(controller);
	return !c.closeRequested && sl(c.stream).state === 'readable';
}
function rsdcShouldCallPull(controller) {
	var c = sl(controller), stream = c.stream;
	if (!rsdcCanCloseOrEnqueue(controller) || !c.started) return false;
	if (isLocked(stream) && numReadRequests(stream) > 0) return true;
	return rsdcDesiredSize(controller) > 0;
}
function rsdcCallPullIfNeeded(controller) {
	var c = sl(controller);
	if (!rsdcShouldCallPull(controller)) return;
	if (c.pulling) { c.pullAgain = true; return; }
	c.pulling = true;
	c.pullAlgorithm(controller).then(function () {
		c.pulling = false;
		if (c.pullAgain) { c.pullAgain = false; rsdcCallPullIfNeeded(controller); }
	}, function (e) { rsdcError(controller, e); });
}
function rsdcDesiredSize(controller) {
	var c = sl(controller), st = sl(c.stream).state;
	if (st === 'errored') return null;
	if (st === 'closed') return 0;
	return c.strategyHWM - c.queueTotalSize;
}
function rsdcHasBackpressure(controller) { return !rsdcShouldCallPull(controller); }
function rsdcClose(controller) {
	var c = sl(controller);
	if (!rsdcCanCloseOrEnqueue(controller)) return;
	c.closeRequested = true;
	if (c.queue.length === 0) {
		rsdcClearAlgorithms(c);
		rsClose(c.stream);
	}
}
function rsdcEnqueue(controller, chunk) {
	var c = sl(controller), stream = c.stream, size;
	if (!rsdcCanCloseOrEnqueue(controller)) return;
	if (isLocked(stream) && numReadRequests(stream) > 0) {
		fulfillReadRequest(stream, chunk, false);
	} else {
		try { size = c.strategySizeAlgorithm(chunk); }
		catch (e) { rsdcError(controller, e); throw e; }
		try { enqueueValueWithSize(c, chunk, size); }
		catch (e) { rsdcError(controller, e); throw e; }
	}
	rsdcCallPullIfNeeded(controller);
}
function rsdcError(controller, e) {
	var c = sl(controller);
	if (sl(c.stream).state !== 'readable') return;
	resetQueue(c);
	rsdcClearAlgorithms(c);
	rsError(c.stream, e);
}
var DCP = ReadableStreamDefaultController.prototype;
function dcOf(o) { if (!is(o, 'rsdc')) throw te('Illegal invocation'); return o; }
G(DCP, 'desiredSize', function () { return rsdcDesiredSize(dcOf(this)); });
M(DCP, 'close', function close() {
	dcOf(this);
	if (!rsdcCanCloseOrEnqueue(this)) throw te('The stream cannot be closed');
	rsdcClose(this);
});
M(DCP, 'enqueue', function enqueue(chunk) {
	dcOf(this);
	if (!rsdcCanCloseOrEnqueue(this)) throw te('The stream cannot be enqueued to');
	rsdcEnqueue(this, chunk);
});
M(DCP, 'error', function error(e) { rsdcError(dcOf(this), e); });

/* ---- byte controller ---- */
function ReadableByteStreamController() { throw te('Illegal constructor'); }
function ReadableStreamBYOBRequest() { throw te('Illegal constructor'); }
function setUpRBSC(stream, controller, start, pull, cancel, hwm, aacs) {
	var c = mk(controller, 'rbsc', { stream: stream, pullAgain: false, pulling: false,
		byobRequest: null, queue: [], queueTotalSize: 0, closeRequested: false,
		started: false, strategyHWM: hwm, pullAlgorithm: pull, cancelAlgorithm: cancel,
		autoAllocateChunkSize: aacs, pendingPullIntos: [] });
	c.cancelSteps = function (reason) {
		rbscClearPendingPullIntos(controller);
		resetQueue(c);
		var result = c.cancelAlgorithm(reason);
		rbscClearAlgorithms(c);
		return result;
	};
	c.pullSteps = function (rr) {
		if (c.queueTotalSize > 0) { rbscFillReadRequestFromQueue(controller, rr); return; }
		var size = c.autoAllocateChunkSize;
		if (size !== undefined) {
			var buffer;
			try { buffer = new ArrayBuffer(size); } catch (e) { rr.error(e); return; }
			c.pendingPullIntos.push({ buffer: buffer, bufferByteLength: size, byteOffset: 0,
				byteLength: size, bytesFilled: 0, minimumFill: 1, elementSize: 1,
				viewConstructor: Uint8Array, readerType: 'default' });
		}
		addReadRequest(stream, rr);
		rbscCallPullIfNeeded(controller);
	};
	c.releaseSteps = function () {
		if (c.pendingPullIntos.length > 0) {
			var first = c.pendingPullIntos[0];
			first.readerType = 'none';
			c.pendingPullIntos = [first];
		}
	};
	sl(stream).controller = controller;
	var r = start(controller);
	Promise.resolve(r).then(function () {
		c.started = true;
		rbscCallPullIfNeeded(controller);
	}, function (e) { rbscError(controller, e); });
}
function rbscClearAlgorithms(c) { c.pullAlgorithm = undefined; c.cancelAlgorithm = undefined; }
function rbscClearPendingPullIntos(controller) {
	rbscInvalidateBYOBRequest(controller);
	sl(controller).pendingPullIntos = [];
}
function rbscInvalidateBYOBRequest(controller) {
	var c = sl(controller);
	if (c.byobRequest === null) return;
	var r = sl(c.byobRequest);
	r.controller = undefined;
	r.view = null;
	c.byobRequest = null;
}
function rbscGetBYOBRequest(controller) {
	var c = sl(controller);
	if (c.byobRequest === null && c.pendingPullIntos.length > 0) {
		var first = c.pendingPullIntos[0];
		var view = new Uint8Array(first.buffer, first.byteOffset + first.bytesFilled,
			first.byteLength - first.bytesFilled);
		var req = Object.create(ReadableStreamBYOBRequest.prototype);
		mk(req, 'byobreq', { controller: controller, view: view });
		c.byobRequest = req;
	}
	return c.byobRequest;
}
function rbscDesiredSize(controller) {
	var c = sl(controller), st = sl(c.stream).state;
	if (st === 'errored') return null;
	if (st === 'closed') return 0;
	return c.strategyHWM - c.queueTotalSize;
}
function rbscShouldCallPull(controller) {
	var c = sl(controller), stream = c.stream;
	if (sl(stream).state !== 'readable' || c.closeRequested || !c.started) return false;
	if (hasDefaultReader(stream) && numReadRequests(stream) > 0) return true;
	if (hasBYOBReader(stream) && numReadIntoRequests(stream) > 0) return true;
	return rbscDesiredSize(controller) > 0;
}
function rbscCallPullIfNeeded(controller) {
	var c = sl(controller);
	if (!rbscShouldCallPull(controller)) return;
	if (c.pulling) { c.pullAgain = true; return; }
	c.pulling = true;
	c.pullAlgorithm(controller).then(function () {
		c.pulling = false;
		if (c.pullAgain) { c.pullAgain = false; rbscCallPullIfNeeded(controller); }
	}, function (e) { rbscError(controller, e); });
}
function rbscError(controller, e) {
	var c = sl(controller);
	if (sl(c.stream).state !== 'readable') return;
	rbscClearPendingPullIntos(controller);
	resetQueue(c);
	rbscClearAlgorithms(c);
	rsError(c.stream, e);
}
function rbscClose(controller) {
	var c = sl(controller), stream = c.stream;
	if (c.closeRequested || sl(stream).state !== 'readable') return;
	if (c.queueTotalSize > 0) { c.closeRequested = true; return; }
	if (c.pendingPullIntos.length > 0) {
		var first = c.pendingPullIntos[0];
		if (first.bytesFilled % first.elementSize !== 0) {
			var e = te('Insufficient bytes to fill elements in the given buffer');
			rbscError(controller, e);
			throw e;
		}
	}
	rbscClearAlgorithms(c);
	rsClose(stream);
}
function rbscEnqueueChunkToQueue(c, buffer, off, len) {
	c.queue.push({ buffer: buffer, byteOffset: off, byteLength: len });
	c.queueTotalSize += len;
}
function rbscEnqueueClonedChunkToQueue(controller, buffer, off, len) {
	var clone;
	try { clone = buffer.slice(off, off + len); }
	catch (e) { rbscError(controller, e); throw e; }
	rbscEnqueueChunkToQueue(sl(controller), clone, 0, len);
}
function rbscEnqueueDetachedPullIntoToQueue(controller, p) {
	if (p.bytesFilled > 0) rbscEnqueueClonedChunkToQueue(controller, p.buffer, p.byteOffset, p.bytesFilled);
	rbscShiftPendingPullInto(controller);
}
function rbscShiftPendingPullInto(controller) { return sl(controller).pendingPullIntos.shift(); }
function rbscEnqueue(controller, chunk) {
	var c = sl(controller), stream = c.stream;
	if (c.closeRequested || sl(stream).state !== 'readable') return;
	var buffer = chunk.buffer, off = chunk.byteOffset, len = chunk.byteLength;
	if (isDetached(buffer)) throw te('The chunk buffer is detached');
	var tb = transfer(buffer);
	if (c.pendingPullIntos.length > 0) {
		var first = c.pendingPullIntos[0];
		if (isDetached(first.buffer)) throw te('The BYOB request buffer is detached');
		rbscInvalidateBYOBRequest(controller);
		first.buffer = transfer(first.buffer);
		if (first.readerType === 'none') rbscEnqueueDetachedPullIntoToQueue(controller, first);
	}
	if (hasDefaultReader(stream)) {
		rbscProcessReadRequestsUsingQueue(controller);
		if (numReadRequests(stream) === 0) {
			rbscEnqueueChunkToQueue(c, tb, off, len);
		} else {
			if (c.pendingPullIntos.length > 0) rbscShiftPendingPullInto(controller);
			fulfillReadRequest(stream, new Uint8Array(tb, off, len), false);
		}
	} else if (hasBYOBReader(stream)) {
		rbscEnqueueChunkToQueue(c, tb, off, len);
		rbscProcessPullIntoDescriptorsUsingQueue(controller).forEach(function (p) {
			rbscCommitPullIntoDescriptor(stream, p);
		});
	} else {
		rbscEnqueueChunkToQueue(c, tb, off, len);
	}
	rbscCallPullIfNeeded(controller);
}
function rbscProcessReadRequestsUsingQueue(controller) {
	var c = sl(controller), reader = sl(c.stream).reader;
	while (sl(reader).readRequests.length > 0) {
		if (c.queueTotalSize === 0) return;
		rbscFillReadRequestFromQueue(controller, sl(reader).readRequests.shift());
	}
}
function rbscFillReadRequestFromQueue(controller, rr) {
	var c = sl(controller), entry = c.queue.shift();
	c.queueTotalSize -= entry.byteLength;
	rbscHandleQueueDrain(controller);
	rr.chunk(new Uint8Array(entry.buffer, entry.byteOffset, entry.byteLength));
}
function rbscHandleQueueDrain(controller) {
	var c = sl(controller);
	if (c.queueTotalSize === 0 && c.closeRequested) {
		rbscClearAlgorithms(c);
		rsClose(c.stream);
	} else rbscCallPullIfNeeded(controller);
}
function rbscProcessPullIntoDescriptorsUsingQueue(controller) {
	var c = sl(controller), filled = [];
	while (c.pendingPullIntos.length > 0) {
		if (c.queueTotalSize === 0) break;
		var p = c.pendingPullIntos[0];
		if (rbscFillPullIntoDescriptorFromQueue(controller, p)) {
			rbscShiftPendingPullInto(controller);
			filled.push(p);
		}
	}
	return filled;
}
function rbscFillPullIntoDescriptorFromQueue(controller, p) {
	var c = sl(controller);
	var maxBytesToCopy = Math.min(c.queueTotalSize, p.byteLength - p.bytesFilled);
	var maxBytesFilled = p.bytesFilled + maxBytesToCopy;
	var remaining = maxBytesToCopy, ready = false;
	var maxAligned = maxBytesFilled - (maxBytesFilled % p.elementSize);
	if (maxAligned >= p.minimumFill) {
		remaining = maxAligned - p.bytesFilled;
		ready = true;
	}
	while (remaining > 0) {
		var head = c.queue[0];
		var n = Math.min(remaining, head.byteLength);
		var destStart = p.byteOffset + p.bytesFilled;
		new Uint8Array(p.buffer, destStart, n).set(new Uint8Array(head.buffer, head.byteOffset, n));
		if (head.byteLength === n) c.queue.shift();
		else { head.byteOffset += n; head.byteLength -= n; }
		c.queueTotalSize -= n;
		p.bytesFilled += n;
		remaining -= n;
	}
	return ready;
}
function rbscConvertPullIntoDescriptor(p) {
	var buffer = transfer(p.buffer);
	return new p.viewConstructor(buffer, p.byteOffset, p.bytesFilled / p.elementSize);
}
function rbscCommitPullIntoDescriptor(stream, p) {
	var done = sl(stream).state === 'closed';
	var view = rbscConvertPullIntoDescriptor(p);
	if (p.readerType === 'default') fulfillReadRequest(stream, view, done);
	else fulfillReadIntoRequest(stream, view, done);
}
function rbscPullInto(controller, view, min, rir) {
	var c = sl(controller), stream = c.stream, elementSize = 1, ctor = DataView;
	if (!(view instanceof DataView)) {
		elementSize = view.BYTES_PER_ELEMENT;
		ctor = view.constructor;
	}
	var minimumFill = min * elementSize, off = view.byteOffset, len = view.byteLength, buffer;
	try { buffer = transfer(view.buffer); } catch (e) { rir.error(e); return; }
	var p = { buffer: buffer, bufferByteLength: buffer.byteLength, byteOffset: off,
		byteLength: len, bytesFilled: 0, minimumFill: minimumFill, elementSize: elementSize,
		viewConstructor: ctor, readerType: 'byob' };
	if (c.pendingPullIntos.length > 0) {
		c.pendingPullIntos.push(p);
		addReadIntoRequest(stream, rir);
		return;
	}
	if (sl(stream).state === 'closed') {
		rir.close(new ctor(p.buffer, p.byteOffset, 0));
		return;
	}
	if (c.queueTotalSize > 0) {
		if (rbscFillPullIntoDescriptorFromQueue(controller, p)) {
			var fv = rbscConvertPullIntoDescriptor(p);
			rbscHandleQueueDrain(controller);
			rir.chunk(fv);
			return;
		}
		if (c.closeRequested) {
			var e = te('Insufficient bytes to fill elements in the given buffer');
			rbscError(controller, e);
			rir.error(e);
			return;
		}
	}
	c.pendingPullIntos.push(p);
	addReadIntoRequest(stream, rir);
	rbscCallPullIfNeeded(controller);
}
function rbscRespond(controller, n) {
	var c = sl(controller), first = c.pendingPullIntos[0], st = sl(c.stream).state;
	if (st === 'closed') {
		if (n !== 0) throw te('bytesWritten must be 0 when the stream is closed');
	} else {
		if (n === 0) throw te('bytesWritten must be greater than 0');
		if (first.bytesFilled + n > first.byteLength) throw new RangeError('bytesWritten out of range');
	}
	first.buffer = transfer(first.buffer);
	rbscRespondInternal(controller, n);
}
function rbscRespondInternal(controller, n) {
	var c = sl(controller), first = c.pendingPullIntos[0];
	rbscInvalidateBYOBRequest(controller);
	if (sl(c.stream).state === 'closed') rbscRespondInClosedState(controller, first);
	else rbscRespondInReadableState(controller, n, first);
	rbscCallPullIfNeeded(controller);
}
function rbscRespondInClosedState(controller, first) {
	var stream = sl(controller).stream;
	if (first.readerType === 'none') rbscShiftPendingPullInto(controller);
	if (hasBYOBReader(stream)) {
		while (numReadIntoRequests(stream) > 0)
			rbscCommitPullIntoDescriptor(stream, rbscShiftPendingPullInto(controller));
	}
}
function rbscRespondInReadableState(controller, n, p) {
	var stream = sl(controller).stream;
	p.bytesFilled += n;
	if (p.readerType === 'none') {
		rbscEnqueueDetachedPullIntoToQueue(controller, p);
		rbscProcessPullIntoDescriptorsUsingQueue(controller).forEach(function (q) {
			rbscCommitPullIntoDescriptor(stream, q);
		});
		return;
	}
	if (p.bytesFilled < p.minimumFill) return;
	rbscShiftPendingPullInto(controller);
	var rem = p.bytesFilled % p.elementSize;
	if (rem > 0) {
		var end = p.byteOffset + p.bytesFilled;
		rbscEnqueueClonedChunkToQueue(controller, p.buffer, end - rem, rem);
	}
	p.bytesFilled -= rem;
	var filled = rbscProcessPullIntoDescriptorsUsingQueue(controller);
	rbscCommitPullIntoDescriptor(stream, p);
	filled.forEach(function (q) { rbscCommitPullIntoDescriptor(stream, q); });
}
function rbscRespondWithNewView(controller, view) {
	var c = sl(controller), first = c.pendingPullIntos[0], st = sl(c.stream).state;
	if (st === 'closed') {
		if (view.byteLength !== 0) throw te('The view must be empty when the stream is closed');
	} else if (view.byteLength === 0) {
		throw te('The view must not be empty');
	}
	if (first.byteOffset + first.bytesFilled !== view.byteOffset) throw new RangeError('The view has a different offset');
	if (first.bufferByteLength !== view.buffer.byteLength) throw new RangeError('The view has a different buffer length');
	if (first.bytesFilled + view.byteLength > first.byteLength) throw new RangeError('The view is too large');
	var n = view.byteLength;
	first.buffer = transfer(view.buffer);
	rbscRespondInternal(controller, n);
}
var BCP = ReadableByteStreamController.prototype;
function bcOf(o) { if (!is(o, 'rbsc')) throw te('Illegal invocation'); return o; }
G(BCP, 'byobRequest', function () { return rbscGetBYOBRequest(bcOf(this)); });
G(BCP, 'desiredSize', function () { return rbscDesiredSize(bcOf(this)); });
M(BCP, 'close', function close() {
	var c = sl(bcOf(this));
	if (c.closeRequested) throw te('The stream is already closing');
	if (sl(c.stream).state !== 'readable') throw te('The stream is not readable');
	rbscClose(this);
});
M(BCP, 'enqueue', function enqueue(chunk) {
	var c = sl(bcOf(this));
	if (!ArrayBuffer.isView(chunk)) throw te('enqueue() needs an ArrayBufferView');
	if (chunk.byteLength === 0) throw te('The chunk is empty');
	if (chunk.buffer.byteLength === 0) throw te('The chunk buffer is empty');
	if (c.closeRequested) throw te('The stream is closing');
	if (sl(c.stream).state !== 'readable') throw te('The stream is not readable');
	rbscEnqueue(this, chunk);
});
M(BCP, 'error', function error(e) { rbscError(bcOf(this), e); });
var BQP = ReadableStreamBYOBRequest.prototype;
function bqOf(o) { if (!is(o, 'byobreq')) throw te('Illegal invocation'); return sl(o); }
G(BQP, 'view', function () { return bqOf(this).view; });
function ullong(v) {
	v = Number(v);
	if (v !== v || v === Infinity || v === -Infinity) throw te('Not a finite number');
	v = v < 0 ? Math.ceil(v) : Math.floor(v);
	if (v < 0 || v > 9007199254740991) throw te('Out of range');
	return v;
}
M(BQP, 'respond', function respond(bytesWritten) {
	var r = bqOf(this);
	bytesWritten = ullong(bytesWritten);
	if (r.controller === undefined) throw te('This BYOB request is no longer valid');
	if (isDetached(r.view.buffer)) throw te('The view buffer is detached');
	rbscRespond(r.controller, bytesWritten);
});
M(BQP, 'respondWithNewView', function respondWithNewView(view) {
	var r = bqOf(this);
	if (!ArrayBuffer.isView(view)) throw te('respondWithNewView() needs an ArrayBufferView');
	if (r.controller === undefined) throw te('This BYOB request is no longer valid');
	if (isDetached(view.buffer)) throw te('The view buffer is detached');
	rbscRespondWithNewView(r.controller, view);
});

/* ---- tee ---- */
function defaultTee(stream) {
	var reader = acquireDefaultReader(stream), reading = false, readAgain = false,
		canceled1 = false, canceled2 = false, reason1, reason2, branch1, branch2,
		cancelD = defer();
	function pull() {
		if (reading) { readAgain = true; return Promise.resolve(); }
		reading = true;
		defaultReaderRead(reader, {
			chunk: function (chunk) {
				micro(function () {
					readAgain = false;
					if (!canceled1) rsdcEnqueue(sl(branch1).controller, chunk);
					if (!canceled2) rsdcEnqueue(sl(branch2).controller, chunk);
					reading = false;
					if (readAgain) pull();
				});
			},
			close: function () {
				reading = false;
				if (!canceled1) rsdcClose(sl(branch1).controller);
				if (!canceled2) rsdcClose(sl(branch2).controller);
				if (!canceled1 || !canceled2) cancelD.res(undefined);
			},
			error: function () { reading = false; }
		});
		return Promise.resolve();
	}
	function cancel1(reason) {
		canceled1 = true; reason1 = reason;
		if (canceled2) cancelD.res(rsCancel(stream, [reason1, reason2]));
		return cancelD.p;
	}
	function cancel2(reason) {
		canceled2 = true; reason2 = reason;
		if (canceled1) cancelD.res(rsCancel(stream, [reason1, reason2]));
		return cancelD.p;
	}
	branch1 = createRS(noop, pull, cancel1);
	branch2 = createRS(noop, pull, cancel2);
	sl(reader).closed.p.then(undefined, function (r) {
		rsdcError(sl(branch1).controller, r);
		rsdcError(sl(branch2).controller, r);
		if (!canceled1 || !canceled2) cancelD.res(undefined);
	});
	return [branch1, branch2];
}
function cloneAsUint8Array(o) {
	var b = o.buffer.slice(o.byteOffset, o.byteOffset + o.byteLength);
	return new Uint8Array(b);
}
function byteTee(stream) {
	var reader = acquireDefaultReader(stream), reading = false, readAgain1 = false,
		readAgain2 = false, canceled1 = false, canceled2 = false, reason1, reason2,
		branch1, branch2, cancelD = defer();
	function c1() { return sl(branch1).controller; }
	function c2() { return sl(branch2).controller; }
	function forwardReaderError(thisReader) {
		sl(thisReader).closed.p.then(undefined, function (r) {
			if (thisReader !== reader) return;
			rbscError(c1(), r);
			rbscError(c2(), r);
			if (!canceled1 || !canceled2) cancelD.res(undefined);
		});
	}
	function pullWithDefaultReader() {
		if (is(reader, 'byobr')) {
			byobReaderRelease(reader);
			reader = acquireDefaultReader(stream);
			forwardReaderError(reader);
		}
		defaultReaderRead(reader, {
			chunk: function (chunk) {
				micro(function () {
					readAgain1 = false; readAgain2 = false;
					var chunk1 = chunk, chunk2 = chunk;
					if (!canceled1 && !canceled2) {
						try { chunk2 = cloneAsUint8Array(chunk); }
						catch (e) {
							rbscError(c1(), e); rbscError(c2(), e);
							cancelD.res(rsCancel(stream, e));
							return;
						}
					}
					if (!canceled1) rbscEnqueue(c1(), chunk1);
					if (!canceled2) rbscEnqueue(c2(), chunk2);
					reading = false;
					if (readAgain1) pull1(); else if (readAgain2) pull2();
				});
			},
			close: function () {
				reading = false;
				if (!canceled1) rbscClose(c1());
				if (!canceled2) rbscClose(c2());
				if (sl(c1()).pendingPullIntos.length > 0) rbscRespond(c1(), 0);
				if (sl(c2()).pendingPullIntos.length > 0) rbscRespond(c2(), 0);
				if (!canceled1 || !canceled2) cancelD.res(undefined);
			},
			error: function () { reading = false; }
		});
	}
	function pullWithBYOBReader(view, forBranch2) {
		if (is(reader, 'dr')) {
			defaultReaderRelease(reader);
			reader = acquireBYOBReader(stream);
			forwardReaderError(reader);
		}
		var byobBranch = forBranch2 ? branch2 : branch1, otherBranch = forBranch2 ? branch1 : branch2;
		byobReaderRead(reader, view, 1, {
			chunk: function (chunk) {
				micro(function () {
					readAgain1 = false; readAgain2 = false;
					var byobCanceled = forBranch2 ? canceled2 : canceled1;
					var otherCanceled = forBranch2 ? canceled1 : canceled2;
					if (!otherCanceled) {
						var cloned;
						try { cloned = cloneAsUint8Array(chunk); }
						catch (e) {
							rbscError(sl(byobBranch).controller, e);
							rbscError(sl(otherBranch).controller, e);
							cancelD.res(rsCancel(stream, e));
							return;
						}
						if (!byobCanceled) rbscRespondWithNewView(sl(byobBranch).controller, chunk);
						rbscEnqueue(sl(otherBranch).controller, cloned);
					} else if (!byobCanceled) {
						rbscRespondWithNewView(sl(byobBranch).controller, chunk);
					}
					reading = false;
					if (readAgain1) pull1(); else if (readAgain2) pull2();
				});
			},
			close: function (chunk) {
				reading = false;
				var byobCanceled = forBranch2 ? canceled2 : canceled1;
				var otherCanceled = forBranch2 ? canceled1 : canceled2;
				if (!byobCanceled) rbscClose(sl(byobBranch).controller);
				if (!otherCanceled) rbscClose(sl(otherBranch).controller);
				if (chunk !== undefined) {
					if (!byobCanceled) rbscRespondWithNewView(sl(byobBranch).controller, chunk);
					if (!otherCanceled && sl(sl(otherBranch).controller).pendingPullIntos.length > 0)
						rbscRespond(sl(otherBranch).controller, 0);
				}
				if (!byobCanceled || !otherCanceled) cancelD.res(undefined);
			},
			error: function () { reading = false; }
		});
	}
	function pull1() {
		if (reading) { readAgain1 = true; return Promise.resolve(); }
		reading = true;
		var req = rbscGetBYOBRequest(c1());
		if (req === null) pullWithDefaultReader(); else pullWithBYOBReader(sl(req).view, false);
		return Promise.resolve();
	}
	function pull2() {
		if (reading) { readAgain2 = true; return Promise.resolve(); }
		reading = true;
		var req = rbscGetBYOBRequest(c2());
		if (req === null) pullWithDefaultReader(); else pullWithBYOBReader(sl(req).view, true);
		return Promise.resolve();
	}
	function cancel1(reason) {
		canceled1 = true; reason1 = reason;
		if (canceled2) cancelD.res(rsCancel(stream, [reason1, reason2]));
		return cancelD.p;
	}
	function cancel2(reason) {
		canceled2 = true; reason2 = reason;
		if (canceled1) cancelD.res(rsCancel(stream, [reason1, reason2]));
		return cancelD.p;
	}
	branch1 = createRBS(noop, pull1, cancel1);
	branch2 = createRBS(noop, pull2, cancel2);
	forwardReaderError(reader);
	return [branch1, branch2];
}

/* ---- pipeTo ---- */
function rsPipeTo(source, dest, preventClose, preventAbort, preventCancel, signal) {
	var reader = acquireDefaultReader(source), writer = acquireWriter(dest);
	var ss = sl(source), ds = sl(dest);
	ss.disturbed = true;
	var shuttingDown = false, currentWrite = Promise.resolve(), d = defer(), abortAlgorithm;
	if (signal !== undefined) {
		abortAlgorithm = function () {
			var error = signal.reason, actions = [];
			if (error === undefined) error = new DOMException('The operation was aborted', 'AbortError');
			if (!preventAbort) actions.push(function () {
				return ds.state === 'writable' ? wsAbort(dest, error) : Promise.resolve();
			});
			if (!preventCancel) actions.push(function () {
				return ss.state === 'readable' ? rsCancel(source, error) : Promise.resolve();
			});
			shutdownWithAnAction(function () {
				return Promise.all(actions.map(function (a) { return a(); }));
			}, true, error);
		};
		if (signal.aborted) { abortAlgorithm(); return d.p; }
		signal.addEventListener('abort', abortAlgorithm);
	}
	function pipeStep() {
		if (shuttingDown) return Promise.resolve(true);
		return sl(writer).ready.p.then(function () {
			return new Promise(function (res, rej) {
				defaultReaderRead(reader, {
					chunk: function (chunk) {
						/* not from inside enqueue(): the write waits a microtask */
						micro(function () {
							currentWrite = writerWrite(writer, chunk).then(undefined, noop);
							res(false);
						});
					},
					close: function () { res(true); },
					error: rej
				});
			});
		});
	}
	function pipeLoop() {
		return new Promise(function (resolveLoop, rejectLoop) {
			function next(done) {
				if (done) resolveLoop();
				else pipeStep().then(next, rejectLoop);
			}
			next(false);
		});
	}
	function isOrBecomesErrored(s, p, action) {
		if (s.state === 'errored') action(s.storedError);
		else p.then(undefined, action);
	}
	function isOrBecomesClosed(s, p, action) {
		if (s.state === 'closed') action();
		else p.then(action, noop);
	}
	function waitForWritesToFinish() {
		var old = currentWrite;
		return old.then(function () { return old !== currentWrite ? waitForWritesToFinish() : undefined; });
	}
	function shutdownWithAnAction(action, originalIsError, originalError) {
		if (shuttingDown) return;
		shuttingDown = true;
		function doTheRest() {
			action().then(function () { finalize(originalIsError, originalError); },
				function (e) { finalize(true, e); });
		}
		if (ds.state === 'writable' && !wsCloseQueuedOrInFlight(dest)) waitForWritesToFinish().then(doTheRest);
		else doTheRest();
	}
	function shutdown(isError, error) {
		if (shuttingDown) return;
		shuttingDown = true;
		if (ds.state === 'writable' && !wsCloseQueuedOrInFlight(dest))
			waitForWritesToFinish().then(function () { finalize(isError, error); });
		else finalize(isError, error);
	}
	function finalize(isError, error) {
		writerRelease(writer);
		defaultReaderRelease(reader);
		if (signal !== undefined) signal.removeEventListener('abort', abortAlgorithm);
		if (isError) d.rej(error); else d.res(undefined);
	}
	isOrBecomesErrored(ss, sl(reader).closed.p, function (e) {
		if (!preventAbort) shutdownWithAnAction(function () { return wsAbort(dest, e); }, true, e);
		else shutdown(true, e);
	});
	isOrBecomesErrored(ds, sl(writer).closed.p, function (e) {
		if (!preventCancel) shutdownWithAnAction(function () { return rsCancel(source, e); }, true, e);
		else shutdown(true, e);
	});
	isOrBecomesClosed(ss, sl(reader).closed.p, function () {
		if (!preventClose) shutdownWithAnAction(function () { return writerCloseWithErrorPropagation(writer); });
		else shutdown();
	});
	if (wsCloseQueuedOrInFlight(dest) || ds.state === 'closed') {
		var destClosed = te('The destination stream is closed');
		if (!preventCancel) shutdownWithAnAction(function () { return rsCancel(source, destClosed); }, true, destClosed);
		else shutdown(true, destClosed);
	}
	handled(pipeLoop());
	return d.p;
}

/* ---- from() and async iteration ---- */
function getAsyncIterator(obj) {
	var m = obj === null || obj === undefined ? undefined : obj[Symbol.asyncIterator];
	if (m === undefined || m === null) {
		var sm = obj === null || obj === undefined ? undefined : obj[Symbol.iterator];
		if (typeof sm !== 'function') throw te('The object is not iterable');
		var si = sm.call(obj);
		if (!isObj(si)) throw te('The iterator is not an object');
		var snext = si.next;
		var wrap = function (r) {
			if (!isObj(r)) throw te('The iterator result is not an object');
			var done = !!r.done;
			return Promise.resolve(r.value).then(function (v) { return { value: v, done: done }; });
		};
		return { iterator: {
			next: function () {
				try { return wrap(snext.call(si)); } catch (e) { return Promise.reject(e); }
			},
			'return': si['return'] === undefined ? undefined : function (v) {
				var rm = si['return'];
				if (rm === undefined || rm === null) return Promise.resolve({ value: v, done: true });
				try { return wrap(rm.call(si, v)); } catch (e) { return Promise.reject(e); }
			}
		}, sync: true };
	}
	if (typeof m !== 'function') throw te('Symbol.asyncIterator is not a function');
	var it = m.call(obj);
	if (!isObj(it)) throw te('The async iterator is not an object');
	return { iterator: it, next: it.next };
}
function rsFromIterable(obj) {
	if (!isObj(obj)) throw te('ReadableStream.from needs an iterable object');
	var rec = getAsyncIterator(obj), stream;
	var it = rec.iterator, nextM = rec.next || it.next;
	stream = createRS(noop, function () {
		var nr;
		try { nr = nextM.call(it); } catch (e) { return Promise.reject(e); }
		return Promise.resolve(nr).then(function (r) {
			if (!isObj(r)) throw te('The iterator result is not an object');
			if (r.done) rsdcClose(sl(stream).controller);
			else rsdcEnqueue(sl(stream).controller, r.value);
		});
	}, function (reason) {
		var rm;
		try {
			rm = it['return'];
			if (rm === undefined || rm === null) return Promise.resolve();
			if (typeof rm !== 'function') throw te('return is not a function');
		} catch (e) { return Promise.reject(e); }
		var rr;
		try { rr = rm.call(it, reason); } catch (e) { return Promise.reject(e); }
		return Promise.resolve(rr).then(function (r) {
			if (!isObj(r)) throw te('The iterator result is not an object');
		});
	}, 0);
	return stream;
}
var AIP = Object.getPrototypeOf(Object.getPrototypeOf((async function* () {}).prototype));
var RSAIP = Object.create(AIP);
function rsAsyncIterator(stream, preventCancel) {
	var reader = acquireDefaultReader(stream);
	var it = Object.create(RSAIP);
	mk(it, 'rsai', { reader: reader, preventCancel: !!preventCancel, ongoing: undefined, finished: false });
	return it;
}
function aiState(o) { if (!is(o, 'rsai')) throw te('Illegal invocation'); return sl(o); }
M(RSAIP, 'next', function next() {
	var s;
	try { s = aiState(this); } catch (e) { return Promise.reject(e); }
	function nextSteps() {
		if (s.finished) return Promise.resolve({ value: undefined, done: true });
		var reader = s.reader;
		var d = defer();
		if (sl(reader).stream === undefined) {
			d.rej(te('The iterator has no stream'));
		} else defaultReaderRead(reader, {
			chunk: function (c) { d.res({ value: c, done: false }); },
			close: function () {
				defaultReaderRelease(reader);
				d.res({ value: undefined, done: true });
			},
			error: function (e) { defaultReaderRelease(reader); d.rej(e); }
		});
		return d.p.then(function (r) {
			if (r.done) { s.finished = true; s.ongoing = undefined; }
			return r;
		}, function (e) { s.ongoing = undefined; s.finished = true; throw e; });
	}
	s.ongoing = s.ongoing ? s.ongoing.then(nextSteps, nextSteps) : nextSteps();
	return s.ongoing;
});
M(RSAIP, 'return', function (value) {
	var s;
	try { s = aiState(this); } catch (e) { return Promise.reject(e); }
	function returnSteps() {
		if (s.finished) return Promise.resolve({ value: value, done: true });
		s.finished = true;
		var reader = s.reader, p;
		if (sl(reader).stream === undefined) p = Promise.resolve();
		else if (!s.preventCancel) {
			p = genericCancel(reader, value);
			defaultReaderRelease(reader);
		} else {
			defaultReaderRelease(reader);
			p = Promise.resolve();
		}
		return p.then(function () { return { value: value, done: true }; });
	}
	s.ongoing = s.ongoing ? s.ongoing.then(returnSteps, returnSteps) : returnSteps();
	return s.ongoing;
});
D(RSAIP['return'], 'name', { value: 'return' });
D(RSAIP, Symbol.toStringTag, { value: 'ReadableStream AsyncIterator', configurable: true });
M(RSP, 'values', function values(options) {
	rsOf(this);
	options = dict(options, 'options');
	return rsAsyncIterator(this, options.preventCancel);
});
D(RSP, Symbol.asyncIterator, { value: RSP.values, writable: true, configurable: true });

/* ======================= WritableStream ======================= */
function WritableStream(sink, strategy) {
	if (!new.target) throw te("Constructor WritableStream requires 'new'");
	var snk = sink === undefined ? null : sink;
	if (sink === null || (snk !== null && !isObj(snk))) throw te('The underlying sink must be an object');
	var sd = strategyDict(strategy, 'strategy');
	snk = snk || {};
	var abort = method(snk, 'abort', 'sink'), close = method(snk, 'close', 'sink'),
		start = method(snk, 'start', 'sink'), type = snk.type, write = method(snk, 'write', 'sink');
	if (type !== undefined) throw new RangeError('Invalid type');
	initWS(this);
	var c = Object.create(WritableStreamDefaultController.prototype);
	setUpWSDC(this, c, function (ctl) { return start ? Reflect.apply(start, snk, [ctl]) : undefined; },
		function (chunk, ctl) { return pcall(write, snk, [chunk, ctl]); },
		function () { return pcall(close, snk, []); },
		function (r) { return pcall(abort, snk, [r]); }, extractHWM(sd, 1), extractSize(sd));
}
function initWS(stream) {
	return mk(stream, 'ws', { state: 'writable', storedError: undefined, writer: undefined,
		controller: undefined, inFlightWriteRequest: undefined, closeRequest: undefined,
		inFlightCloseRequest: undefined, pendingAbortRequest: undefined, writeRequests: [],
		backpressure: false });
}
function createWS(start, write, close, abort, hwm, size) {
	var s = Object.create(WritableStream.prototype);
	initWS(s);
	var c = Object.create(WritableStreamDefaultController.prototype);
	setUpWSDC(s, c, start, write, close, abort, hwm, size);
	return s;
}
function isWSLocked(stream) { return sl(stream).writer !== undefined; }
function wsOf(o) { var s = sl(o); if (!s || s.kind !== 'ws') throw te('Illegal invocation'); return s; }
var WSP = WritableStream.prototype;
G(WSP, 'locked', function () { wsOf(this); return isWSLocked(this); });
M(WSP, 'abort', function abort(reason) {
	if (!is(this, 'ws')) return Promise.reject(te('Illegal invocation'));
	if (isWSLocked(this)) return Promise.reject(te('The stream is locked'));
	return wsAbort(this, reason);
});
M(WSP, 'close', function close() {
	if (!is(this, 'ws')) return Promise.reject(te('Illegal invocation'));
	if (isWSLocked(this)) return Promise.reject(te('The stream is locked'));
	if (wsCloseQueuedOrInFlight(this)) return Promise.reject(te('The stream is already closing'));
	return wsClose(this);
});
M(WSP, 'getWriter', function getWriter() { wsOf(this); return acquireWriter(this); });

function wsAbort(stream, reason) {
	var s = sl(stream);
	if (s.state === 'closed' || s.state === 'errored') return Promise.resolve();
	var ac = sl(s.controller).abortController;
	if (ac) ac.abort(reason === undefined ? new DOMException('The stream was aborted', 'AbortError') : reason);
	var state = s.state;
	if (state === 'closed' || state === 'errored') return Promise.resolve();
	if (s.pendingAbortRequest !== undefined) return s.pendingAbortRequest.d.p;
	var wasAlreadyErroring = false;
	if (state === 'erroring') { wasAlreadyErroring = true; reason = undefined; }
	var d = defer();
	s.pendingAbortRequest = { d: d, reason: reason, wasAlreadyErroring: wasAlreadyErroring };
	if (!wasAlreadyErroring) wsStartErroring(stream, reason);
	return d.p;
}
function wsClose(stream) {
	var s = sl(stream), state = s.state;
	if (state === 'closed' || state === 'errored') return Promise.reject(te('The stream is closed or errored'));
	var d = defer();
	s.closeRequest = d;
	var w = s.writer;
	if (w !== undefined && s.backpressure && state === 'writable') sl(w).ready.res(undefined);
	wsdcClose(s.controller);
	return d.p;
}
function wsAddWriteRequest(stream) {
	var d = defer();
	sl(stream).writeRequests.push(d);
	return d.p;
}
function wsDealWithRejection(stream, error) {
	if (sl(stream).state === 'writable') { wsStartErroring(stream, error); return; }
	wsFinishErroring(stream);
}
function wsStartErroring(stream, reason) {
	var s = sl(stream), c = s.controller;
	s.state = 'erroring';
	s.storedError = reason;
	if (s.writer !== undefined) writerEnsureReadyPromiseRejected(s.writer, reason);
	if (!wsHasOperationMarkedInFlight(stream) && sl(c).started) wsFinishErroring(stream);
}
function wsFinishErroring(stream) {
	var s = sl(stream);
	s.state = 'errored';
	sl(s.controller).errorSteps();
	var e = s.storedError;
	s.writeRequests.forEach(function (d) { d.rej(e); });
	s.writeRequests = [];
	if (s.pendingAbortRequest === undefined) { wsRejectCloseAndClosedPromiseIfNeeded(stream); return; }
	var ar = s.pendingAbortRequest;
	s.pendingAbortRequest = undefined;
	if (ar.wasAlreadyErroring) {
		ar.d.rej(e);
		wsRejectCloseAndClosedPromiseIfNeeded(stream);
		return;
	}
	sl(s.controller).abortSteps(ar.reason).then(function () {
		ar.d.res(undefined);
		wsRejectCloseAndClosedPromiseIfNeeded(stream);
	}, function (r) {
		ar.d.rej(r);
		wsRejectCloseAndClosedPromiseIfNeeded(stream);
	});
}
function wsFinishInFlightWrite(stream) {
	var s = sl(stream);
	s.inFlightWriteRequest.res(undefined);
	s.inFlightWriteRequest = undefined;
}
function wsFinishInFlightWriteWithError(stream, error) {
	var s = sl(stream);
	s.inFlightWriteRequest.rej(error);
	s.inFlightWriteRequest = undefined;
	wsDealWithRejection(stream, error);
}
function wsFinishInFlightClose(stream) {
	var s = sl(stream);
	s.inFlightCloseRequest.res(undefined);
	s.inFlightCloseRequest = undefined;
	if (s.state === 'erroring') {
		s.storedError = undefined;
		if (s.pendingAbortRequest !== undefined) {
			s.pendingAbortRequest.d.res(undefined);
			s.pendingAbortRequest = undefined;
		}
	}
	s.state = 'closed';
	if (s.writer !== undefined) sl(s.writer).closed.res(undefined);
}
function wsFinishInFlightCloseWithError(stream, error) {
	var s = sl(stream);
	s.inFlightCloseRequest.rej(error);
	s.inFlightCloseRequest = undefined;
	if (s.pendingAbortRequest !== undefined) {
		s.pendingAbortRequest.d.rej(error);
		s.pendingAbortRequest = undefined;
	}
	wsDealWithRejection(stream, error);
}
function wsCloseQueuedOrInFlight(stream) {
	var s = sl(stream);
	return s.closeRequest !== undefined || s.inFlightCloseRequest !== undefined;
}
function wsHasOperationMarkedInFlight(stream) {
	var s = sl(stream);
	return s.inFlightWriteRequest !== undefined || s.inFlightCloseRequest !== undefined;
}
function wsRejectCloseAndClosedPromiseIfNeeded(stream) {
	var s = sl(stream);
	if (s.closeRequest !== undefined) {
		s.closeRequest.rej(s.storedError);
		s.closeRequest = undefined;
	}
	if (s.writer !== undefined) {
		var w = sl(s.writer);
		handled(w.closed.p);
		w.closed.rej(s.storedError);
	}
}
function wsUpdateBackpressure(stream, bp) {
	var s = sl(stream), w = s.writer;
	if (w !== undefined && bp !== s.backpressure) {
		if (bp) sl(w).ready = defer();
		else sl(w).ready.res(undefined);
	}
	s.backpressure = bp;
}

/* ---- writer ---- */
function WritableStreamDefaultWriter(stream) {
	if (!new.target) throw te("Constructor WritableStreamDefaultWriter requires 'new'");
	if (!is(stream, 'ws')) throw te('Not a WritableStream');
	setUpWriter(this, stream);
}
function setUpWriter(writer, stream) {
	if (isWSLocked(stream)) throw te('The stream is locked');
	var s = sl(stream), w = mk(writer, 'wr', { stream: stream, ready: undefined, closed: undefined });
	s.writer = writer;
	var state = s.state;
	if (state === 'writable') {
		w.ready = (!wsCloseQueuedOrInFlight(stream) && s.backpressure) ? defer() : resolvedD(undefined);
		w.closed = defer();
	} else if (state === 'erroring') {
		w.ready = rejectedD(s.storedError);
		w.closed = defer();
	} else if (state === 'closed') {
		w.ready = resolvedD(undefined);
		w.closed = resolvedD(undefined);
	} else {
		w.ready = rejectedD(s.storedError);
		w.closed = rejectedD(s.storedError);
	}
}
function acquireWriter(stream) {
	var w = Object.create(WritableStreamDefaultWriter.prototype);
	setUpWriter(w, stream);
	return w;
}
function writerEnsureClosedPromiseRejected(writer, error) {
	var w = sl(writer);
	if (!w.closed.settled) w.closed.rej(error); else w.closed = rejectedD(error);
	handled(w.closed.p);
}
function writerEnsureReadyPromiseRejected(writer, error) {
	var w = sl(writer);
	if (!w.ready.settled) w.ready.rej(error); else w.ready = rejectedD(error);
	handled(w.ready.p);
}
function writerRelease(writer) {
	var w = sl(writer), err = te('The writer was released');
	writerEnsureReadyPromiseRejected(writer, err);
	writerEnsureClosedPromiseRejected(writer, err);
	sl(w.stream).writer = undefined;
	w.stream = undefined;
}
function writerDesiredSize(writer) {
	var s = sl(sl(writer).stream), st = s.state;
	if (st === 'errored' || st === 'erroring') return null;
	if (st === 'closed') return 0;
	return wsdcDesiredSize(s.controller);
}
function writerWrite(writer, chunk) {
	var stream = sl(writer).stream, s = sl(stream), c = s.controller;
	var size = wsdcGetChunkSize(c, chunk);
	if (stream !== sl(writer).stream) return Promise.reject(te('The writer was released'));
	var st = s.state;
	if (st === 'errored') return Promise.reject(s.storedError);
	if (wsCloseQueuedOrInFlight(stream) || st === 'closed') return Promise.reject(te('The stream is closing or closed'));
	if (st === 'erroring') return Promise.reject(s.storedError);
	var p = wsAddWriteRequest(stream);
	wsdcWrite(c, chunk, size);
	return p;
}
function writerCloseWithErrorPropagation(writer) {
	var stream = sl(writer).stream, s = sl(stream), st = s.state;
	if (wsCloseQueuedOrInFlight(stream) || st === 'closed') return Promise.resolve();
	if (st === 'errored') return Promise.reject(s.storedError);
	return wsClose(stream);
}
var WRP = WritableStreamDefaultWriter.prototype;
function wrOk(o) { return is(o, 'wr'); }
G(WRP, 'closed', function () {
	if (!wrOk(this)) return Promise.reject(te('Illegal invocation'));
	return sl(this).closed.p;
});
G(WRP, 'desiredSize', function () {
	if (!wrOk(this)) throw te('Illegal invocation');
	if (sl(this).stream === undefined) throw te('The writer was released');
	return writerDesiredSize(this);
});
G(WRP, 'ready', function () {
	if (!wrOk(this)) return Promise.reject(te('Illegal invocation'));
	return sl(this).ready.p;
});
M(WRP, 'abort', function abort(reason) {
	if (!wrOk(this)) return Promise.reject(te('Illegal invocation'));
	if (sl(this).stream === undefined) return Promise.reject(te('The writer was released'));
	return wsAbort(sl(this).stream, reason);
});
M(WRP, 'close', function close() {
	if (!wrOk(this)) return Promise.reject(te('Illegal invocation'));
	var stream = sl(this).stream;
	if (stream === undefined) return Promise.reject(te('The writer was released'));
	if (wsCloseQueuedOrInFlight(stream)) return Promise.reject(te('The stream is already closing'));
	return wsClose(stream);
});
M(WRP, 'releaseLock', function releaseLock() {
	if (!wrOk(this)) throw te('Illegal invocation');
	if (sl(this).stream === undefined) return;
	writerRelease(this);
});
M(WRP, 'write', function write(chunk) {
	if (!wrOk(this)) return Promise.reject(te('Illegal invocation'));
	if (sl(this).stream === undefined) return Promise.reject(te('The writer was released'));
	return writerWrite(this, chunk);
});

/* ---- writable controller ---- */
function WritableStreamDefaultController() { throw te('Illegal constructor'); }
var CLOSE = {};
function setUpWSDC(stream, controller, start, write, close, abort, hwm, size) {
	var c = mk(controller, 'wsdc', { stream: stream, queue: [], queueTotalSize: 0,
		abortController: g.AbortController ? new g.AbortController() : null, started: false,
		strategySizeAlgorithm: size, strategyHWM: hwm, writeAlgorithm: write,
		closeAlgorithm: close, abortAlgorithm: abort });
	c.abortSteps = function (reason) {
		var r = c.abortAlgorithm(reason);
		wsdcClearAlgorithms(c);
		return r;
	};
	c.errorSteps = function () { resetQueue(c); };
	sl(stream).controller = controller;
	wsUpdateBackpressure(stream, wsdcDesiredSize(controller) <= 0);
	var r = start(controller);
	Promise.resolve(r).then(function () {
		c.started = true;
		wsdcAdvanceQueueIfNeeded(controller);
	}, function (e) {
		c.started = true;
		wsDealWithRejection(stream, e);
	});
}
function wsdcClearAlgorithms(c) {
	c.writeAlgorithm = undefined; c.closeAlgorithm = undefined;
	c.abortAlgorithm = undefined; c.strategySizeAlgorithm = undefined;
}
function wsdcDesiredSize(controller) {
	var c = sl(controller);
	return c.strategyHWM - c.queueTotalSize;
}
function wsdcClose(controller) {
	enqueueValueWithSize(sl(controller), CLOSE, 0);
	wsdcAdvanceQueueIfNeeded(controller);
}
function wsdcGetChunkSize(controller, chunk) {
	var c = sl(controller);
	if (c.strategySizeAlgorithm === undefined) return 1;
	try { return c.strategySizeAlgorithm(chunk); }
	catch (e) { wsdcErrorIfNeeded(controller, e); return 1; }
}
function wsdcWrite(controller, chunk, size) {
	var c = sl(controller), stream = c.stream;
	try { enqueueValueWithSize(c, chunk, size); }
	catch (e) { wsdcErrorIfNeeded(controller, e); return; }
	if (!wsCloseQueuedOrInFlight(stream) && sl(stream).state === 'writable')
		wsUpdateBackpressure(stream, wsdcDesiredSize(controller) <= 0);
	wsdcAdvanceQueueIfNeeded(controller);
}
function wsdcAdvanceQueueIfNeeded(controller) {
	var c = sl(controller), stream = c.stream, s = sl(stream);
	if (!c.started || s.inFlightWriteRequest !== undefined) return;
	if (s.state === 'erroring') { wsFinishErroring(stream); return; }
	if (c.queue.length === 0) return;
	var v = peekQueueValue(c);
	if (v === CLOSE) wsdcProcessClose(controller);
	else wsdcProcessWrite(controller, v);
}
function wsdcErrorIfNeeded(controller, e) {
	if (sl(sl(controller).stream).state === 'writable') wsdcError(controller, e);
}
function wsdcProcessClose(controller) {
	var c = sl(controller), stream = c.stream, s = sl(stream);
	s.inFlightCloseRequest = s.closeRequest;
	s.closeRequest = undefined;
	dequeueValue(c);
	var p = c.closeAlgorithm();
	wsdcClearAlgorithms(c);
	p.then(function () { wsFinishInFlightClose(stream); },
		function (r) { wsFinishInFlightCloseWithError(stream, r); });
}
function wsdcProcessWrite(controller, chunk) {
	var c = sl(controller), stream = c.stream, s = sl(stream);
	s.inFlightWriteRequest = s.writeRequests.shift();
	c.writeAlgorithm(chunk, controller).then(function () {
		wsFinishInFlightWrite(stream);
		var st = s.state;
		dequeueValue(c);
		if (!wsCloseQueuedOrInFlight(stream) && st === 'writable')
			wsUpdateBackpressure(stream, wsdcDesiredSize(controller) <= 0);
		wsdcAdvanceQueueIfNeeded(controller);
	}, function (r) {
		if (s.state === 'writable') wsdcClearAlgorithms(c);
		wsFinishInFlightWriteWithError(stream, r);
	});
}
function wsdcError(controller, e) {
	var c = sl(controller);
	wsdcClearAlgorithms(c);
	wsStartErroring(c.stream, e);
}
var WCP = WritableStreamDefaultController.prototype;
function wcOf(o) { if (!is(o, 'wsdc')) throw te('Illegal invocation'); return sl(o); }
G(WCP, 'signal', function () {
	var c = wcOf(this);
	return c.abortController ? c.abortController.signal : undefined;
});
M(WCP, 'error', function error(e) {
	var c = wcOf(this);
	if (sl(c.stream).state !== 'writable') return;
	wsdcError(this, e);
});

/* ======================= TransformStream ======================= */
function TransformStream(transformer, writableStrategy, readableStrategy) {
	if (!new.target) throw te("Constructor TransformStream requires 'new'");
	var tr = transformer === undefined ? null : transformer;
	if (transformer === null || (tr !== null && !isObj(tr))) throw te('The transformer must be an object');
	var wsd = strategyDict(writableStrategy, 'writableStrategy');
	var rsd = strategyDict(readableStrategy, 'readableStrategy');
	tr = tr || {};
	var cancel = method(tr, 'cancel', 'transformer'), flush = method(tr, 'flush', 'transformer'),
		readableType = tr.readableType, start = method(tr, 'start', 'transformer'),
		transform = method(tr, 'transform', 'transformer'), writableType = tr.writableType;
	if (readableType !== undefined) throw new RangeError('Invalid readableType');
	if (writableType !== undefined) throw new RangeError('Invalid writableType');
	var rHWM = extractHWM(rsd, 0), rSize = extractSize(rsd);
	var wHWM = extractHWM(wsd, 1), wSize = extractSize(wsd);
	var startD = defer();
	initTS(this, startD.p, wHWM, wSize, rHWM, rSize);
	var controller = Object.create(TransformStreamDefaultController.prototype);
	var transformAlgorithm = transform ? function (chunk) { return pcall(transform, tr, [chunk, controller]); } :
		function (chunk) {
			try { tsdcEnqueue(controller, chunk); return Promise.resolve(); }
			catch (e) { return Promise.reject(e); }
		};
	setUpTSDC(this, controller, transformAlgorithm,
		function () { return pcall(flush, tr, [controller]); },
		function (r) { return pcall(cancel, tr, [r]); });
	if (start) startD.res(Reflect.apply(start, tr, [controller]));
	else startD.res(undefined);
}
function initTS(stream, startP, wHWM, wSize, rHWM, rSize) {
	var t = mk(stream, 'ts', { readable: undefined, writable: undefined, backpressure: undefined,
		backpressureChange: undefined, controller: undefined });
	function start() { return startP; }
	t.writable = createWS(start, function (chunk) { return tsSinkWrite(stream, chunk); },
		function () { return tsSinkClose(stream); },
		function (r) { return tsSinkAbort(stream, r); }, wHWM, wSize);
	t.readable = createRS(start, function () { return tsSourcePull(stream); },
		function (r) { return tsSourceCancel(stream, r); }, rHWM, rSize);
	tsSetBackpressure(stream, true);
}
function tsError(stream, e) {
	rsdcError(sl(sl(stream).readable).controller, e);
	tsErrorWritableAndUnblockWrite(stream, e);
}
function tsErrorWritableAndUnblockWrite(stream, e) {
	tsdcClearAlgorithms(sl(sl(stream).controller));
	wsdcErrorIfNeeded(sl(sl(stream).writable).controller, e);
	tsUnblockWrite(stream);
}
function tsUnblockWrite(stream) { if (sl(stream).backpressure) tsSetBackpressure(stream, false); }
function tsSetBackpressure(stream, bp) {
	var t = sl(stream);
	if (t.backpressureChange !== undefined) t.backpressureChange.res(undefined);
	t.backpressureChange = defer();
	t.backpressure = bp;
}
function TransformStreamDefaultController() { throw te('Illegal constructor'); }
function setUpTSDC(stream, controller, transform, flush, cancel) {
	mk(controller, 'tsdc', { stream: stream, transformAlgorithm: transform,
		flushAlgorithm: flush, cancelAlgorithm: cancel, finish: undefined });
	sl(stream).controller = controller;
}
function tsdcClearAlgorithms(c) { c.transformAlgorithm = undefined; c.flushAlgorithm = undefined; c.cancelAlgorithm = undefined; }
function tsdcEnqueue(controller, chunk) {
	var stream = sl(controller).stream, rc = sl(sl(stream).readable).controller;
	if (!rsdcCanCloseOrEnqueue(rc)) throw te('The readable side cannot be enqueued to');
	try { rsdcEnqueue(rc, chunk); }
	catch (e) {
		tsErrorWritableAndUnblockWrite(stream, e);
		throw sl(sl(stream).readable).storedError;
	}
	var bp = rsdcHasBackpressure(rc);
	if (bp !== sl(stream).backpressure) tsSetBackpressure(stream, true);
}
function tsdcPerformTransform(controller, chunk) {
	var c = sl(controller);
	return c.transformAlgorithm(chunk).then(undefined, function (r) {
		tsError(c.stream, r);
		throw r;
	});
}
function tsdcTerminate(controller) {
	var stream = sl(controller).stream;
	rsdcClose(sl(sl(stream).readable).controller);
	tsErrorWritableAndUnblockWrite(stream, te('The transform stream was terminated'));
}
function tsSinkWrite(stream, chunk) {
	var t = sl(stream), controller = t.controller;
	if (t.backpressure) {
		return t.backpressureChange.p.then(function () {
			var ws = sl(t.writable);
			if (ws.state === 'erroring') throw ws.storedError;
			return tsdcPerformTransform(controller, chunk);
		});
	}
	return tsdcPerformTransform(controller, chunk);
}
function tsSinkAbort(stream, reason) {
	var t = sl(stream), c = sl(t.controller);
	if (c.finish !== undefined) return c.finish.p;
	var readable = t.readable;
	c.finish = defer();
	var p = c.cancelAlgorithm(reason);
	tsdcClearAlgorithms(c);
	p.then(function () {
		if (sl(readable).state === 'errored') c.finish.rej(sl(readable).storedError);
		else { rsdcError(sl(readable).controller, reason); c.finish.res(undefined); }
	}, function (r) {
		rsdcError(sl(readable).controller, r);
		c.finish.rej(r);
	});
	return c.finish.p;
}
function tsSinkClose(stream) {
	var t = sl(stream), c = sl(t.controller);
	if (c.finish !== undefined) return c.finish.p;
	var readable = t.readable;
	c.finish = defer();
	var p = c.flushAlgorithm();
	tsdcClearAlgorithms(c);
	p.then(function () {
		if (sl(readable).state === 'errored') c.finish.rej(sl(readable).storedError);
		else { rsdcClose(sl(readable).controller); c.finish.res(undefined); }
	}, function (r) {
		rsdcError(sl(readable).controller, r);
		c.finish.rej(r);
	});
	return c.finish.p;
}
function tsSourcePull(stream) {
	tsSetBackpressure(stream, false);
	return sl(stream).backpressureChange.p;
}
function tsSourceCancel(stream, reason) {
	var t = sl(stream), c = sl(t.controller);
	if (c.finish !== undefined) return c.finish.p;
	var writable = t.writable;
	c.finish = defer();
	var p = c.cancelAlgorithm(reason);
	tsdcClearAlgorithms(c);
	p.then(function () {
		if (sl(writable).state === 'errored') c.finish.rej(sl(writable).storedError);
		else {
			wsdcErrorIfNeeded(sl(writable).controller, reason);
			tsUnblockWrite(stream);
			c.finish.res(undefined);
		}
	}, function (r) {
		wsdcErrorIfNeeded(sl(writable).controller, r);
		tsUnblockWrite(stream);
		c.finish.rej(r);
	});
	return c.finish.p;
}
var TSP = TransformStream.prototype;
function tsOf(o) { if (!is(o, 'ts')) throw te('Illegal invocation'); return sl(o); }
G(TSP, 'readable', function () { return tsOf(this).readable; });
G(TSP, 'writable', function () { return tsOf(this).writable; });
var TCP = TransformStreamDefaultController.prototype;
function tcOf(o) { if (!is(o, 'tsdc')) throw te('Illegal invocation'); return o; }
G(TCP, 'desiredSize', function () {
	tcOf(this);
	return rsdcDesiredSize(sl(sl(sl(this).stream).readable).controller);
});
M(TCP, 'enqueue', function enqueue(chunk) { tsdcEnqueue(tcOf(this), chunk); });
M(TCP, 'error', function error(reason) { tsError(sl(tcOf(this)).stream, reason); });
M(TCP, 'terminate', function terminate() { tsdcTerminate(tcOf(this)); });

/* ======================= queuing strategies ======================= */
function strategyInit(init, name) {
	if (init === undefined || init === null || !isObj(init)) throw te(name + ' needs an init dictionary');
	if (init.highWaterMark === undefined) throw te(name + ' needs a highWaterMark');
	return Number(init.highWaterMark);
}
var countSize = ({ size() { return 1; } }).size;
var byteSize = ({ size(chunk) { return chunk.byteLength; } }).size;
function ByteLengthQueuingStrategy(init) {
	if (!new.target) throw te("Constructor ByteLengthQueuingStrategy requires 'new'");
	mk(this, 'blqs', { hwm: strategyInit(init, 'ByteLengthQueuingStrategy') });
}
function CountQueuingStrategy(init) {
	if (!new.target) throw te("Constructor CountQueuingStrategy requires 'new'");
	mk(this, 'cqs', { hwm: strategyInit(init, 'CountQueuingStrategy') });
}
G(ByteLengthQueuingStrategy.prototype, 'highWaterMark', function () {
	if (!is(this, 'blqs')) throw te('Illegal invocation');
	return sl(this).hwm;
});
G(ByteLengthQueuingStrategy.prototype, 'size', function () {
	if (!is(this, 'blqs')) throw te('Illegal invocation');
	return byteSize;
});
G(CountQueuingStrategy.prototype, 'highWaterMark', function () {
	if (!is(this, 'cqs')) throw te('Illegal invocation');
	return sl(this).hwm;
});
G(CountQueuingStrategy.prototype, 'size', function () {
	if (!is(this, 'cqs')) throw te('Illegal invocation');
	return countSize;
});

/* ======================= text streams ======================= */
function TextDecoderStream(label, options) {
	if (!new.target) throw te("Constructor TextDecoderStream requires 'new'");
	var dec = new g.TextDecoder(label, options);
	var ts = new TransformStream({
		transform: function (chunk, c) {
			if (!(chunk instanceof ArrayBuffer) && !ArrayBuffer.isView(chunk) &&
					!(typeof SharedArrayBuffer === 'function' && chunk instanceof SharedArrayBuffer))
				throw te('TextDecoderStream needs BufferSource chunks');
			var s = dec.decode(chunk, { stream: true });
			if (s) c.enqueue(s);
		},
		flush: function (c) {
			var s = dec.decode();
			if (s) c.enqueue(s);
		}
	});
	mk(this, 'tds', { dec: dec, ts: ts });
}
function TextEncoderStream() {
	if (!new.target) throw te("Constructor TextEncoderStream requires 'new'");
	var enc = new g.TextEncoder(), pending = null;
	var ts = new TransformStream({
		transform: function (chunk, c) {
			var s = String(chunk);
			if (pending !== null) { s = pending + s; pending = null; }
			var last = s.charCodeAt(s.length - 1);
			if (last >= 0xD800 && last <= 0xDBFF) { pending = s.charAt(s.length - 1); s = s.slice(0, -1); }
			if (s) c.enqueue(enc.encode(s));
		},
		flush: function (c) {
			if (pending !== null) c.enqueue(new Uint8Array([0xEF, 0xBF, 0xBD]));
		}
	});
	mk(this, 'tes', { ts: ts });
}
function tdOf(o, k) { if (!is(o, k)) throw te('Illegal invocation'); return sl(o); }
G(TextDecoderStream.prototype, 'encoding', function () { return tdOf(this, 'tds').dec.encoding; });
G(TextDecoderStream.prototype, 'fatal', function () { return tdOf(this, 'tds').dec.fatal; });
G(TextDecoderStream.prototype, 'ignoreBOM', function () { return tdOf(this, 'tds').dec.ignoreBOM; });
G(TextDecoderStream.prototype, 'readable', function () { return tdOf(this, 'tds').ts.readable; });
G(TextDecoderStream.prototype, 'writable', function () { return tdOf(this, 'tds').ts.writable; });
G(TextEncoderStream.prototype, 'encoding', function () { tdOf(this, 'tes'); return 'utf-8'; });
G(TextEncoderStream.prototype, 'readable', function () { return tdOf(this, 'tes').ts.readable; });
G(TextEncoderStream.prototype, 'writable', function () { return tdOf(this, 'tes').ts.writable; });

/* ======================= globals ======================= */
var ALL = [['ReadableStream', ReadableStream],
	['ReadableStreamDefaultReader', ReadableStreamDefaultReader],
	['ReadableStreamBYOBReader', ReadableStreamBYOBReader],
	['ReadableStreamDefaultController', ReadableStreamDefaultController],
	['ReadableByteStreamController', ReadableByteStreamController],
	['ReadableStreamBYOBRequest', ReadableStreamBYOBRequest],
	['WritableStream', WritableStream],
	['WritableStreamDefaultWriter', WritableStreamDefaultWriter],
	['WritableStreamDefaultController', WritableStreamDefaultController],
	['TransformStream', TransformStream],
	['TransformStreamDefaultController', TransformStreamDefaultController],
	['CountQueuingStrategy', CountQueuingStrategy],
	['ByteLengthQueuingStrategy', ByteLengthQueuingStrategy]];
if (typeof g.TextDecoder === 'function') ALL.push(['TextDecoderStream', TextDecoderStream]);
if (typeof g.TextEncoder === 'function') ALL.push(['TextEncoderStream', TextEncoderStream]);
ALL.forEach(function (p) {
	var C = p[1];
	D(C.prototype, 'constructor', { value: C, writable: true, configurable: true });
	if (typeof Symbol === 'function' && Symbol.toStringTag)
		D(C.prototype, Symbol.toStringTag, { value: p[0], configurable: true });
	D(g, p[0], { value: C, writable: true, configurable: true });
});
/* for html5_dom.js's Fetch layer: a stream's [[disturbed]] */
D(g, '__nsRSDisturbed', { value: function (s) { var x = sl(s); return !!(x && x.disturbed); },
	writable: true, configurable: true });

/* Blob.stream(), where it is the placeholder */
if (g.Blob && g.Blob.prototype.arrayBuffer &&
		(!g.Blob.prototype.stream || g.Blob.prototype.stream._nsLazy)) {
	D(g.Blob.prototype, 'stream', { value: function stream() {
		var b = this, done = false;
		return new ReadableStream({
			type: 'bytes',
			pull: function (c) {
				if (done) return;
				done = true;
				return b.arrayBuffer().then(function (buf) {
					if (buf.byteLength) c.enqueue(new Uint8Array(buf));
					c.close();
					var r = c.byobRequest;
					if (r) r.respond(0);
				});
			}
		});
	}, writable: true, enumerable: true, configurable: true });
}
})();
