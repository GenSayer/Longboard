#!/usr/bin/env python3
"""Writes port/test/wasm_test.html, the WebAssembly test page, around a
module assembled from port/test/wasm_test.wat:

    mkwasmtest.py wasm_test.wasm port/test/wasm_test.html

Assemble the .wat with the WABT tools wasm3 ships, run under a WASI build
of the wasm3 CLI:

    wasm3 wasm3/test/wasi/wabt/wat2wasm.wasm --enable-multi-memory \
        port/test/wasm_test.wat -o wasm_test.wasm
"""
import sys
wasm = open(sys.argv[1], 'rb').read()
out = sys.argv[2]
lines = []
for i in range(0, len(wasm), 24):
    lines.append(','.join(str(b) for b in wasm[i:i + 24]))
bytes_js = ',\n'.join(lines)

page = r'''<!DOCTYPE html>
<html>
<head>
<meta charset="utf-8">
<title>WebAssembly test</title>
<style>
body { font-family: sans-serif; }
.p { padding: 2px 6px; margin: 2px 0; }
.ok { background: #8f8; }
.bad { background: #f88; }
</style>
</head>
<body>
<h1>WebAssembly (wasm3)</h1>
<p>Each line is green when it passes. Made from port/test/wasm_test.wat
with port/tools/mkwasmtest.py. Turn WebAssembly off in Options &gt;
General and reload: only the first line stays, reading "no WebAssembly".</p>
<div id="sum" class="p"></div>
<div id="out"></div>
<script>
var out = document.getElementById('out');
var npass = 0, nfail = 0, failed = [];
function line(ok, text) {
	var d = document.createElement('div');
	d.className = 'p ' + (ok ? 'ok' : 'bad');
	d.appendChild(document.createTextNode((ok ? 'PASS ' : 'FAIL ') + text));
	out.appendChild(d);
	if (ok) npass++; else { nfail++; failed.push(text); }
	var s = document.getElementById('sum');
	s.className = 'p ' + (nfail ? 'bad' : 'ok');
	s.textContent = npass + ' passed, ' + nfail + ' failed' +
		(nfail ? ': ' + failed.join(' | ') : '');
}
function t(name, f) {
	var r;
	try { r = f(); } catch (e) { line(false, name + ': threw ' + e); return; }
	if (r === true) line(true, name);
	else line(false, name + ': got ' + r);
}
function throws(name, C, f) {
	try { f(); } catch (e) {
		line(e instanceof C, name + ': ' + (e && e.name) + ': ' + (e && e.message));
		return;
	}
	line(false, name + ': did not throw');
}

var bytes = new Uint8Array([
BYTES
]);

if (typeof WebAssembly !== 'object') {
	line(false, 'no WebAssembly');
} else {
	try {
	line(true, 'WebAssembly is ' + Object.prototype.toString.call(WebAssembly));
	t('validate good module', function () { return WebAssembly.validate(bytes) === true; });
	t('validate garbage', function () { return WebAssembly.validate(new Uint8Array([0, 97, 115, 109, 1, 0, 0, 0, 1, 99])) === false; });
	throws('Module(garbage) is a CompileError', WebAssembly.CompileError, function () {
		new WebAssembly.Module(new Uint8Array([1, 2, 3, 4, 5, 6, 7, 8]));
	});

	var mod = new WebAssembly.Module(bytes);
	line(true, 'imports: ' + WebAssembly.Module.imports(mod).map(function (d) { return d.module + '.' + d.name + ':' + d.kind; }).join(' '));
	line(true, 'exports: ' + WebAssembly.Module.exports(mod).map(function (d) { return d.name + ':' + d.kind; }).join(' '));
	throws('missing import is a TypeError or LinkError', Error, function () {
		new WebAssembly.Instance(mod, {});
	});

	var logged = [];
	var mem2 = new WebAssembly.Memory({ initial: 1, maximum: 4 });
	var inst = new WebAssembly.Instance(mod, { env: {
		log: function (x) { logged.push(x); },
		base: 1000,
		mem2: mem2
	} });
	var e = inst.exports;
	t('add(2, 3) = 5', function () { return e.add(2, 3) === 5; });
	t('add wraps at 32 bits', function () { return e.add(0x7fffffff, 1) === -2147483648; });
	t('fib(20) = 6765', function () { return e.fib(20) === 6765; });
	t('mul64 with BigInt', function () { return e.mul64(BigInt(4294967296), BigInt(3)) === BigInt('12884901888'); });
	throws('mul64 with a Number is a TypeError', TypeError, function () { e.mul64(1, 2); });
	t('fdiv rounds to f32', function () {
		var a = e.fdiv(1, 3), b = Math.fround(1 / 3);
		return a === b || (a + ' vs Math.fround ' + b + ', 0.3333333432674408 expected');
	});
	t('multi-value swap', function () { var r = e.swap(1, 2); return r[0] === 2 && r[1] === 1; });
	t('JS import called 0..4, result n + base', function () {
		return e.callLog(5) === 1005 && logged.join(',') === '0,1,2,3,4';
	});
	t('exported mutable global', function () {
		var a = e.counter.value, b = e.bump();
		return a === 7 && b === 8 && e.counter.value === 8;
	});
	t('set global from JS', function () { e.counter.value = 41; return e.bump() === 42; });
	t('immutable global f64', function () { return e.pi.value === 3.25; });
	throws('setting an immutable global', TypeError, function () { e.pi.value = 1; });
	t('data segment in the imported memory', function () {
		var s = '', b = new Uint8Array(mem2.buffer, 16, 12);
		for (var i = 0; i < 12; i++) s += String.fromCharCode(b[i]);
		return s === 'Hello, wasm!' || s;
	});
	t('JS writes, wasm reads (sumMem2)', function () {
		var b = new Uint8Array(mem2.buffer);
		var before = e.sumMem2(16);
		for (var i = 0; i < 16; i++) b[i] = 1;
		return before === 0 && e.sumMem2(16) === 16;
	});
	t('exported memory is 1 page', function () { return e.memory.buffer.byteLength === 65536; });
	t('buffer is the same object until the memory grows', function () { return mem2.buffer === mem2.buffer; });
	t('wasm grow detaches the old buffer', function () {
		var old = mem2.buffer;
		var r = e.grow(1);
		return r === 1 && old.byteLength === 0 && mem2.buffer.byteLength === 131072;
	});
	t('JS grow', function () {
		return mem2.grow(1) === 2 && mem2.buffer.byteLength === 196608 && e.grow(0) === 3;
	});
	throws('growing past the maximum', RangeError, function () { mem2.grow(5); });
	t('table length and get', function () {
		var f = e.tbl.get(1);
		return e.tbl.length === 2 && typeof f === 'function' && f(10) === 55 && e.tbl.get(0) === e.add;
	});
	throws('unreachable is a RuntimeError', WebAssembly.RuntimeError, function () { e.trap(); });
	throws('division by zero is a RuntimeError', WebAssembly.RuntimeError, function () { e.divz(0); });
	t('new Global', function () {
		var gl = new WebAssembly.Global({ value: 'i32', mutable: true }, 5);
		gl.value = 6;
		return gl.value === 6;
	});
	t('instance still works after traps', function () { return e.fib(10) === 55; });

	WebAssembly.instantiate(bytes, { env: { log: function () {}, base: 1, mem2: new WebAssembly.Memory({ initial: 1 }) } }).then(function (r) {
		line(r.instance.exports.add(40, 2) === 42 && r.module instanceof WebAssembly.Module,
			'WebAssembly.instantiate promise');
	}, function (err) {
		line(false, 'WebAssembly.instantiate promise: ' + err);
	});
	WebAssembly.compile(new Uint8Array([9, 9, 9])).then(function () {
		line(false, 'compile(garbage) rejects');
	}, function (err) {
		line(err instanceof WebAssembly.CompileError, 'compile(garbage) rejects with ' + err.name);
	});
} catch (err) {
	line(false, 'stopped by ' + err + (err && err.stack ? ' at ' + err.stack : ''));
}
}
</script>
</body>
</html>
'''
open(out, 'w', newline='\n').write(page.replace('BYTES', bytes_js))
print('wrote', out, len(wasm), 'bytes of wasm')
