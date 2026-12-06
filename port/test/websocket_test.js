/* WebSocket tests (port/tools/wsecho.py serves this and the sockets) */
var outEl = document.getElementById('out');
function log(s) { console.error('W ' + s); outEl.textContent += s + '\n'; }
function check(n, ok, x) { log((ok ? 'ok   ' : 'FAIL ') + n + (x !== undefined ? ' ' + x : '')); }
function throwsName(f) { try { f(); return 'none'; } catch (e) { return e && e.name; } }

var host = location.host, base = 'ws://' + host;
var wssPort = (location.search.match(/wss=(\d+)/) || [])[1];
var tests = [], cur = 0;
function next() {
	var t = tests[cur++];
	if (!t) { finish(); return; }
	var done = false, timer = setTimeout(function () { if (!done) { done = true; check(t.name, false, 'timed out'); next(); } }, 8000);
	t.fn(function (ok, x) {
		if (done) return;
		done = true; clearTimeout(timer);
		check(t.name, ok, x);
		setTimeout(next, 0);
	});
}
function test(name, fn) { tests.push({ name: name, fn: fn }); }
/* open an echo socket, run body(ws, done) once open */
function withEcho(url, body, protos) {
	return function (done) {
		var ws = protos ? new WebSocket(url, protos) : new WebSocket(url);
		ws.onerror = function () { done(false, 'error event'); };
		ws.onopen = function () { body(ws, function (ok, x) { ws.onclose = null; ws.onerror = null; try { ws.close(); } catch (e) {} done(ok, x); }); };
	};
}

/* synchronous API checks */
check('constants', WebSocket.CONNECTING === 0 && WebSocket.OPEN === 1 && WebSocket.CLOSING === 2 &&
	WebSocket.CLOSED === 3 && WebSocket.prototype.OPEN === 1);
check('binaryType in prototype', 'binaryType' in WebSocket.prototype);
check('bad scheme throws SyntaxError', throwsName(function () { new WebSocket('ftp://x/'); }) === 'SyntaxError');
check('fragment throws SyntaxError', throwsName(function () { new WebSocket(base + '/#x'); }) === 'SyntaxError');
check('bad protocol throws', throwsName(function () { new WebSocket(base + '/', 'a b'); }) === 'SyntaxError');
check('duplicate protocol throws', throwsName(function () { new WebSocket(base + '/', ['a', 'a']); }) === 'SyntaxError');
var w0 = new WebSocket(base + '/echo');
check('initial state', w0.readyState === 0 && w0.binaryType === 'blob' && w0.bufferedAmount === 0 &&
	w0.protocol === '' && w0.extensions === '' && w0.url === base + '/echo', w0.url);
check('send while connecting throws', throwsName(function () { w0.send('x'); }) === 'InvalidStateError');
check('close(999) throws', throwsName(function () { w0.close(999); }) === 'InvalidAccessError');
check('long reason throws', throwsName(function () { w0.close(1000, new Array(125).join('x')); }) === 'SyntaxError');
check('http: becomes ws:', new WebSocket('http://' + host + '/echo').url.indexOf('ws:') === 0);
w0.close();

test('close while connecting', function (done) {
	var ws = new WebSocket(base + '/echo'), err = 0;
	ws.onerror = function () { err++; };
	ws.onclose = function (e) { done(err === 1 && e.code === 1006 && !e.wasClean && ws.readyState === 3, 'err=' + err + ' code=' + e.code); };
	ws.close();
	if (ws.readyState !== 2) done(false, 'readyState ' + ws.readyState);
});
test('open, subprotocol', function (done) {
	var ws = new WebSocket(base + '/echo', ['superchat', 'chat']), opened = 0;
	ws.addEventListener('open', function (e) { opened++; });
	ws.onopen = function (e) {
		var ok = ws.readyState === 1 && ws.protocol === 'superchat' && e.target === ws;
		ws.onclose = function (c) { done(ok && opened === 1 && c.wasClean && c.code === 1000, ws.protocol + ' ' + c.code + ' ' + c.wasClean); };
		ws.close(1000, 'done');
		if (ws.readyState !== 2) done(false, 'not CLOSING');
	};
	ws.onerror = function () { done(false, 'error'); };
});
test('text echo (UTF-8)', withEcho(base + '/echo', function (ws, done) {
	var s = 'h\u00e9llo \u2603 \ud83d\ude00';
	ws.onmessage = function (e) { done(e.data === s && e.origin === base, e.data + ' ' + e.origin); };
	ws.send(s);
}));
test('binary echo (arraybuffer)', withEcho(base + '/echo', function (ws, done) {
	var a = new Uint8Array(256), i;
	for (i = 0; i < 256; i++) a[i] = i;
	ws.binaryType = 'arraybuffer';
	ws.onmessage = function (e) {
		var b = e.data instanceof ArrayBuffer ? new Uint8Array(e.data) : null, ok = b && b.length === 256;
		for (i = 0; ok && i < 256; i++) if (b[i] !== i) ok = false;
		done(ok, b ? b.length : typeof e.data);
	};
	ws.send(a);
}));
test('binary echo (blob)', withEcho(base + '/echo', function (ws, done) {
	ws.onmessage = function (e) { done(e.data instanceof Blob && e.data.size === 10, e.data && e.data.size); };
	ws.send(new ArrayBuffer(10));
}));
test('send Blob, then text in order', withEcho(base + '/echo', function (ws, done) {
	var got = [];
	ws.binaryType = 'arraybuffer';
	ws.onmessage = function (e) {
		got.push(typeof e.data === 'string' ? e.data : 'bin' + e.data.byteLength);
		if (got.length === 2) done(got.join() === 'bin3,after', got.join());
	};
	ws.send(new Blob(['abc']));
	ws.send('after');
}));
test('empty message', withEcho(base + '/echo', function (ws, done) {
	ws.onmessage = function (e) { done(e.data === '', JSON.stringify(e.data)); };
	ws.send('');
}));
test('fragments and a ping between', withEcho(base + '/echo', function (ws, done) {
	ws.onmessage = function (e) { done(e.data === 'hello', e.data); };
	ws.send('frag');
}));
test('100000 bytes', withEcho(base + '/echo', function (ws, done) {
	ws.binaryType = 'arraybuffer';
	ws.onmessage = function (e) {
		var b = new Uint8Array(e.data);
		done(b.length === 100000 && b[99999] === (99999 & 255), b.length);
	};
	ws.send('big');
}));
test('send 70000 bytes', withEcho(base + '/echo', function (ws, done) {
	var s = new Array(70001).join('q');
	ws.onmessage = function (e) { done(e.data === s, e.data.length); };
	ws.send(s);
}));
test('answers server ping', withEcho(base + '/echo', function (ws, done) {
	ws.onmessage = function (e) { done(e.data === 'pong ok', e.data); };
	ws.send('ping-me');
}));
test('handshake headers', withEcho(base + '/echo', function (ws, done) {
	ws.onmessage = function (e) {
		var h = JSON.parse(e.data);
		done(h.origin === location.origin && /wstest=yes/.test(h.cookie || '') && /NetSurf/.test(h.ua || ''), e.data);
	};
	ws.send('headers?');
}));
test('frames are masked', withEcho(base + '/echo', function (ws, done) {
	ws.onmessage = function (e) { done(e.data === 'x', e.data); };
	ws.send('x');
}));
test('server closes 4000 bye', function (done) {
	var ws = new WebSocket(base + '/echo');
	ws.onopen = function () { ws.send('close-me'); };
	ws.onerror = function () { done(false, 'error'); };
	ws.onclose = function (e) { done(e.code === 4000 && e.reason === 'bye' && e.wasClean && e instanceof Event, e.code + ' ' + e.reason + ' ' + e.wasClean); };
});
test('bufferedAmount after close', function (done) {
	var ws = new WebSocket(base + '/echo');
	ws.onopen = function () { ws.close(); ws.send('abc'); done(ws.bufferedAmount >= 3, ws.bufferedAmount); };
});
test('rejected handshake: error, close 1006', function (done) {
	var ws = new WebSocket(base + '/reject'), err = 0, opened = 0;
	ws.onopen = function () { opened++; };
	ws.onerror = function () { err++; };
	ws.onclose = function (e) { done(!opened && err === 1 && e.code === 1006 && !e.wasClean, 'err=' + err + ' code=' + e.code); };
});
test('wrong accept fails', function (done) {
	var ws = new WebSocket(base + '/badaccept'), opened = 0;
	ws.onopen = function () { opened++; };
	ws.onclose = function (e) { done(!opened && e.code === 1006, e.code); };
});
test('nothing listening', function (done) {
	var ws = new WebSocket('ws://127.0.0.1:1/'), err = 0;
	ws.onerror = function () { err++; };
	ws.onclose = function (e) { done(err === 1 && e.code === 1006, 'err=' + err + ' code=' + e.code); };
});
if (wssPort) {
	test('wss echo', withEcho('wss://localhost:' + wssPort + '/echo', function (ws, done) {
		ws.onmessage = function (e) { done(e.data === 'secure \u00fc', e.data); };
		ws.send('secure \u00fc');
	}));
}

function finish() {
	log('done');
	for (var i = 0; i < 8; i++) console.error('W pad ' + new Array(1500).join('x'));
}
next();
