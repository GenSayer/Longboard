/*
 * html5_wasm.js - WebAssembly for page and worker scripts (netsurf-win9x port)
 *
 * Evaluated after html5_dom.js in a page (longboard_qjs.c) and after
 * html5_worker.js in a worker (qjs_worker_impl.h), once qjs_wasm.c has
 * installed its __wasm* natives; with WebAssembly off (the enable_wasm
 * option) there are none, and this leaves no WebAssembly object.  Was the
 * last part of html5_dom.js until workers needed it too.
 */
/* WebAssembly (legacy-Windows port), over the __wasm* natives of
 * qjs_wasm.c, which run it with wasm3.  The natives exist only when the
 * enable_wasm option is on; they are taken off the global here, so pages see
 * just WebAssembly.  Instances live until the page is left (wasm3 cannot
 * unload one); a memory's buffer is detached whenever the memory moves.
 * Follows the JS API spec (webassembly.github.io/spec/js-api), with the
 * exception-handling and JS String Builtins additions; WebIDL descriptors,
 * argument conversions and evaluation order as wpt wasm/jsapi checks them. */
(function () {
var g = globalThis;
if (typeof g.__wasmCompile !== 'function' || g.WebAssembly) return;

var N = {};
['Validate', 'Compile', 'Instantiate', 'Call', 'FuncInfo', 'Memory',
 'Global', 'Table', 'NewMemory', 'NewGlobal', 'NewTable', 'NewTag',
 'TagTypes', 'JSTag', 'SetHooks', 'JspiStart', 'JspiResume'
].forEach(function (k) {
	N[k] = g['__wasm' + k];
	delete g['__wasm' + k];
});

var D = Object.defineProperty;
var priv = new WeakMap();
var modulesMade = false;
var traps = new WeakSet();
var W = {};

/* ---- WebIDL plumbing ---- */

function named(f, name, len) {
	D(f, 'name', { value: name, configurable: true });
	D(f, 'length', { value: len, configurable: true });
	return f;
}
function op(o, name, len, f) {
	D(o, name, { value: named(f, name, len), writable: true, enumerable: true, configurable: true });
}
function attr(o, name, get, set) {
	var d = { get: named(get, 'get ' + name, 0), enumerable: true, configurable: true };
	if (set) d.set = named(set, 'set ' + name, 1);
	D(o, name, d);
}
function iface(name, C, len) {
	named(C, name, len);
	D(C, 'prototype', { writable: false, enumerable: false, configurable: false });
	D(C.prototype, Symbol.toStringTag, { value: 'WebAssembly.' + name, configurable: true });
	D(W, name, { value: C, writable: true, configurable: true });
}
function needNew(nt, name) {
	if (!nt) throw new TypeError("Constructor WebAssembly." + name + " requires 'new'");
}
function isObj(v) {
	return v !== null && (typeof v === 'object' || typeof v === 'function');
}
/* a dictionary argument: undefined and null are an empty one */
function dict(v, what) {
	if (v === undefined || v === null) return {};
	if (!isObj(v)) throw new TypeError(what + ' must be an object');
	return v;
}
/* [EnforceRange] unsigned long (or long long) */
function enforce(v, top, what) {
	var x = typeof v === 'bigint' ? Number(v) : Number(v);
	if (x !== x || x === Infinity || x === -Infinity) throw new TypeError(what + ' must be a finite number');
	x = x < 0 ? Math.ceil(x) : Math.floor(x);
	if (x < 0 || x > top) throw new TypeError(what + ' is out of range');
	return x;
}
function addrValue(v, addr, what) {
	if (addr === 'i64') {
		if (typeof v !== 'bigint') throw new TypeError(what + ' must be a BigInt for a 64-bit address');
		return enforce(v, 9007199254740991, what);
	}
	return enforce(v, 4294967295, what);
}
function addrType(d) {
	var a = d.address;
	if (a === undefined) return 'i32';
	a = String(a);
	if (a !== 'i32' && a !== 'i64') throw new TypeError('invalid address type ' + a);
	return a;
}

/* ---- errors ---- */

function errclass(name) {
	var C = ({ C: class extends Error {
		constructor(message, options) { super(message, options); }
	} }).C;
	D(C, 'name', { value: name, configurable: true });
	D(C, 'length', { value: 1, configurable: true });
	D(C.prototype, 'name', { value: name, writable: true, configurable: true });
	D(C.prototype, 'message', { value: '', writable: true, configurable: true });
	D(W, name, { value: C, writable: true, configurable: true });
	return C;
}
var CompileError = errclass('CompileError');
var LinkError = errclass('LinkError');
var RuntimeError = errclass('RuntimeError');
var SuspendError = errclass('SuspendError');
var kinds = { CompileError: CompileError, LinkError: LinkError,
	RuntimeError: RuntimeError, TypeError: TypeError, RangeError: RangeError };

/* the natives throw plain Errors named after the class to throw; a
 * RuntimeError made here is a trap, which wasm may never catch */
function conv(e) {
	if (e instanceof Error && e.constructor === Error && kinds[e.name]) {
		var n = new kinds[e.name](e.message);
		if (e.name === 'RuntimeError') traps.add(n);
		return n;
	}
	return e;
}
function trap(msg) {
	var e = new RuntimeError(msg);
	traps.add(e);
	return e;
}

function bytesOf(src) {
	if (src instanceof ArrayBuffer) return new Uint8Array(src);

	if (ArrayBuffer.isView(src)) {
		return new Uint8Array(src.buffer, src.byteOffset, src.byteLength);
	}
	throw new TypeError('first argument must be an ArrayBuffer or typed array');
}

/* ---- section walking (imports in module order, custom sections) ---- */

function utf8(u8, p, n) {
	if (typeof TextDecoder === 'function') return new TextDecoder().decode(u8.subarray(p, p + n));
	var s = '';
	for (var i = p; i < p + n; i++) s += String.fromCharCode(u8[i]);
	return s;
}
/* [kinds of the imports in order, [[name, ArrayBuffer], ...]], or null */
function sections(u8) {
	var p = 8, end = u8.length, kindsSeen = [], customs = [];
	function leb() {
		var r = 0, mul = 1, b;
		do {
			if (p >= end) throw 0;
			b = u8[p++];
			r += (b & 0x7f) * mul;
			mul *= 128;
		} while (b & 0x80);
		return r;
	}
	function name() { var n = leb(), s = utf8(u8, p, n); p += n; return s; }
	function valtype() {
		var b = u8[p++];
		if (b === 0x63 || b === 0x64) leb();     /* (ref null? ht): heap type */
	}
	function limits() { var f = u8[p++]; leb(); if (f & 1) leb(); if (f & 8) leb(); }
	function externtype() {
		var k = u8[p++];
		if (k === 0) leb();
		else if (k === 1) { valtype(); limits(); }
		else if (k === 2) limits();
		else if (k === 3) { valtype(); p++; }
		else if (k === 4) { p++; leb(); }
		else throw 0;
		return k;
	}
	try {
		while (p < end) {
			var id = u8[p++], size = leb(), next = p + size, i, n;
			if (id === 0) {
				var nm = name();
				customs.push([nm, u8.slice(p, next).buffer]);
			} else if (id === 2) {
				n = leb();
				for (i = 0; i < n; i++) {
					var mod = name(), nl = leb(), fld;
					if (nl === 0 && (u8[p] === 0x7f || u8[p] === 0x7e)) {
						/* compact import encoding */
						var form = u8[p++], j, m, k;
						if (form === 0x7f) {
							m = leb();
							for (j = 0; j < m; j++) { fld = name(); kindsSeen.push([externtype(), mod, fld]); }
						} else {
							k = externtype();
							m = leb();
							for (j = 0; j < m; j++) { kindsSeen.push([k, mod, name()]); }
						}
					} else {
						fld = utf8(u8, p, nl);
						p += nl;
						kindsSeen.push([externtype(), mod, fld]);
					}
				}
			}
			p = next;
		}
	} catch (e) {
		return null;
	}
	return [kindsSeen, customs];
}

var KIND = ['function', 'table', 'memory', 'global', 'tag'];

/* ---- values ---- */

var VTYPES = { i32: 1, i64: 1, f32: 1, f64: 1, v128: 1, externref: 1, anyfunc: 1, funcref: 'anyfunc', exnref: 1 };
function vtype(t, what) {
	t = String(t);
	var k = Object.prototype.hasOwnProperty.call(VTYPES, t) ? VTYPES[t] : 0;
	if (!k) throw new TypeError('invalid ' + what + ' type ' + t);
	return k === 1 ? t : k;
}
function isWasmFunc(v) {
	return typeof v === 'function' && typeof v.__wasmFunc === 'number';
}
/* ToWebAssemblyValue, as far as JS can do it (the natives convert again) */
function toWasm(v, t) {
	switch (t) {
	case 'i32': return v | 0;
	case 'i64':
		if (typeof v === 'number') throw new TypeError('cannot convert a Number to a BigInt');
		return BigInt.asIntN(64, v);
	case 'f32': return Math.fround(+v);
	case 'f64': return +v;
	case 'externref': return v;
	case 'anyfunc':
		if (v !== null && !isWasmFunc(v)) throw new TypeError('value must be null or an exported WebAssembly function');
		return v;
	}
	throw new TypeError('type ' + t + ' is not usable from JavaScript');
}
function defaultValue(t) {
	switch (t) {
	case 'i64': return BigInt(0);
	case 'externref': return undefined;
	case 'anyfunc': return null;
	case 'v128': throw new TypeError('v128 is not usable from JavaScript');
	}
	return 0;
}

/* ---- exported functions ---- */

var funcs = new Map();
function wrapFunc(id) {
	var f = funcs.get(id);
	if (f) return f;
	var info = N.FuncInfo(id);
	/* a method: not a constructor, and no prototype property */
	f = ({ x() {
		try {
			return N.Call(id, arguments);
		} catch (e) {
			throw conv(e);
		}
	} }).x;
	named(f, String(info[1]), info[0]);
	D(f, '__wasmFunc', { value: id });
	funcs.set(id, f);
	return f;
}

function check(o, C) {
	var p = isObj(o) ? priv.get(o) : undefined;
	if (!p || p.C !== C) throw new TypeError('Illegal invocation');
	return p;
}

/* Memory, Table, Global and Tag objects for an export, one per object */
var objs = new Map();
function exportObj(C, inst, name) {
	var key = C.name + ':' + inst + ':' + name;
	var o = objs.get(key);
	if (!o) {
		o = Object.create(C.prototype);
		priv.set(o, { C: C, inst: inst, name: name });
		objs.set(key, o);
	}
	return o;
}

/* ---- Tag and Exception ---- */

var tags = new Map();
function Tag(type) {
	needNew(new.target, 'Tag');
	if (!isObj(type)) throw new TypeError('descriptor must be an object');
	var ps = type.parameters;
	if (!isObj(ps) || typeof ps[Symbol.iterator] !== 'function') throw new TypeError('parameters must be a sequence');
	ps = Array.from(ps, function (t) { return vtype(t, 'parameter'); });
	ps.forEach(function (t) { if (t === 'v128' || t === 'exnref') throw new TypeError('invalid parameter type ' + t); });
	var id;
	try { id = N.NewTag(ps); } catch (e) { throw conv(e); }
	priv.set(this, { C: Tag, id: id, types: ps });
	tags.set(id, this);
}
iface('Tag', Tag, 1);
function tagObj(id) {
	var t = tags.get(id);
	if (!t) {
		t = Object.create(Tag.prototype);
		priv.set(t, { C: Tag, id: id, types: N.TagTypes(id) });
		tags.set(id, t);
	}
	return t;
}
var jsTag = null;
function getJSTag() {
	if (!jsTag) {
		jsTag = Object.create(Tag.prototype);
		priv.set(jsTag, { C: Tag, id: 0, types: ['externref'], js: true });
	}
	return jsTag;
}
/* the tag's id, made for WebAssembly.JSTag on first use */
function tagId(t) {
	var p = priv.get(t);
	if (p.js && !p.id) {
		p.id = N.JSTag();
		tags.set(p.id, t);
	}
	return p.id;
}

function Exception(tag, payload, options) {
	needNew(new.target, 'Exception');
	var tp = check(tag, Tag);
	if (tp.js) throw new TypeError('cannot construct an Exception with WebAssembly.JSTag');
	if (!isObj(payload) || typeof payload[Symbol.iterator] !== 'function') {
		throw new TypeError('payload must be a sequence');
	}
	var vals = Array.from(payload);
	if (vals.length !== tp.types.length) throw new TypeError('payload does not match the tag');
	vals = vals.map(function (v, i) { return toWasm(v, tp.types[i]); });
	options = dict(options, 'options');
	priv.set(this, { C: Exception, tag: tag, vals: vals });
	if (options.traceStack) {
		D(this, 'stack', { value: new Error().stack, writable: true, configurable: true });
	}
}
iface('Exception', Exception, 2);
op(Exception.prototype, 'getArg', 2, function (exceptionTag, index) {
	var p = check(this, Exception);
	check(exceptionTag, Tag);
	if (arguments.length < 2) throw new TypeError('index is required');
	index = index >>> 0;          /* unsigned long, without [EnforceRange] */
	if (exceptionTag !== p.tag) throw new TypeError('tag does not match the exception');
	if (index >= p.vals.length) throw new RangeError('index out of range');
	return p.vals[index];
});
op(Exception.prototype, 'is', 1, function (exceptionTag) {
	var p = check(this, Exception);
	check(exceptionTag, Tag);
	return exceptionTag === p.tag;
});

/* exceptions out of and into wasm, for the natives */
function classify(e) {
	if (isObj(e)) {
		if (traps.has(e)) return undefined;
		var p = priv.get(e);
		if (p && p.C === Exception) return [tagId(p.tag), p.vals];
	}
	return [-1];
}
function mkexc(id, vals) {
	var e = Object.create(Exception.prototype);
	priv.set(e, { C: Exception, tag: tagObj(id), vals: vals });
	return e;
}
N.SetHooks(wrapFunc, classify, mkexc, function () {
	return new SuspendError('trying to suspend without a WebAssembly.promising call to suspend');
});

/* ---- Memory ---- */

function Memory(desc) {
	needNew(new.target, 'Memory');
	desc = dict(desc, 'descriptor');
	var addr = addrType(desc);
	var ini = desc.initial;
	if (ini === undefined) throw new TypeError('initial is required');
	ini = addrValue(ini, addr, 'initial');
	var max = desc.maximum;
	if (max !== undefined) max = addrValue(max, addr, 'maximum');
	var shared = !!desc.shared;
	var top = addr === 'i64' ? 262144 : 65536;
	if (ini > top) throw new RangeError('initial is too large');
	if (max !== undefined) {
		if (max > top) throw new RangeError('maximum is too large');
		if (ini > max) throw new RangeError('initial is larger than maximum');
	}
	if (shared && max === undefined) throw new TypeError('a shared memory needs a maximum');
	var id;
	try { id = N.NewMemory(ini, max, shared, addr === 'i64'); } catch (e) { throw conv(e); }
	priv.set(this, { C: Memory, inst: id, name: 'memory' });
	objs.set('Memory:' + id + ':memory', this);
}
iface('Memory', Memory, 1);
attr(Memory.prototype, 'buffer', function () {
	var p = check(this, Memory);
	var b = N.Memory(p.inst, p.name, 0);
	if (typeof SharedArrayBuffer === 'function' && b instanceof SharedArrayBuffer && !Object.isFrozen(b)) {
		Object.freeze(b);
	}
	return b;
});
op(Memory.prototype, 'grow', 1, function (delta) {
	var p = check(this, Memory);
	var info = N.Memory(p.inst, p.name, 2);
	delta = info[3] ? addrValue(delta, 'i64', 'delta') : enforce(delta, 4294967295, 'delta');
	var max = info[1] === undefined ? (info[3] ? 262144 : 65536) : info[1];
	if (info[0] + delta > max) throw new RangeError('cannot grow memory past its maximum');
	var r;
	try { r = N.Memory(p.inst, p.name, 1, delta); } catch (e) { throw conv(e); }
	return info[3] ? BigInt(r) : r;
});

/* ---- Table ---- */

function tableInfo(p) {
	if (!p.el) {
		var i = N.Table(p.inst, p.name, 4);
		p.el = i[0];
		p.is64 = i[2];
	}
	return p;
}
function Table(desc, value) {
	needNew(new.target, 'Table');
	desc = dict(desc, 'descriptor');
	var addr = addrType(desc);
	var el = desc.element;
	if (el === undefined) throw new TypeError('element is required');
	el = String(el);
	if (el === 'funcref') el = 'anyfunc';
	if (el !== 'anyfunc' && el !== 'externref') throw new TypeError('invalid table element type ' + el);
	var ini = desc.initial;
	if (ini === undefined) throw new TypeError('initial is required');
	ini = addrValue(ini, addr, 'initial');
	var max = desc.maximum;
	if (max !== undefined) max = addrValue(max, addr, 'maximum');
	if (ini > 10000000) throw new RangeError('initial is too large');
	if (max !== undefined && ini > max) throw new RangeError('initial is larger than maximum');
	var v = arguments.length < 2 ? defaultValue(el) : toWasm(value, el);
	var id;
	try { id = N.NewTable(ini, max, el === 'externref' ? 'externref' : 'funcref', v); } catch (e) { throw conv(e); }
	priv.set(this, { C: Table, inst: id, name: 'table', el: el, is64: addr === 'i64' });
	objs.set('Table:' + id + ':table', this);
}
iface('Table', Table, 1);
function tableIndex(p, i, what) {
	return p.is64 ? addrValue(i, 'i64', what) : enforce(i, 4294967295, what);
}
attr(Table.prototype, 'length', function () {
	var p = tableInfo(check(this, Table));
	var n = N.Table(p.inst, p.name, 0);
	return p.is64 ? BigInt(n) : n;
});
op(Table.prototype, 'get', 1, function (index) {
	var p = tableInfo(check(this, Table));
	index = tableIndex(p, index, 'index');
	try { return N.Table(p.inst, p.name, 1, index); } catch (e) { throw conv(e); }
});
op(Table.prototype, 'set', 1, function (index, value) {
	var p = tableInfo(check(this, Table));
	index = tableIndex(p, index, 'index');
	var v = arguments.length < 2 ? defaultValue(p.el) : toWasm(value, p.el);
	try { N.Table(p.inst, p.name, 2, index, v); } catch (e) { throw conv(e); }
});
op(Table.prototype, 'grow', 1, function (delta, value) {
	var p = tableInfo(check(this, Table));
	delta = tableIndex(p, delta, 'delta');
	var v = arguments.length < 2 ? defaultValue(p.el) : toWasm(value, p.el);
	var r;
	try { r = N.Table(p.inst, p.name, 3, delta, v); } catch (e) { throw conv(e); }
	return p.is64 ? BigInt(r) : r;
});

/* ---- Global ---- */

function globalInfo(p) {
	if (!p.type) {
		var i = N.Global(p.inst, p.name, null, 1);
		p.type = i[0];
		p.mut = i[1];
	}
	return p;
}
function Global(desc, v) {
	needNew(new.target, 'Global');
	desc = dict(desc, 'descriptor');
	var mut = !!desc.mutable;
	var t = desc.value;
	if (t === undefined) throw new TypeError('value type is required');
	t = vtype(t, 'value');
	if (t === 'v128' || t === 'exnref') throw new TypeError('cannot make a global of type ' + t);
	var val = v === undefined ? defaultValue(t) : toWasm(v, t);
	var id;
	try { id = N.NewGlobal(t, mut, val); } catch (e) { throw conv(e); }
	priv.set(this, { C: Global, inst: id, name: 'global', type: t, mut: mut });
	objs.set('Global:' + id + ':global', this);
}
iface('Global', Global, 1);
function globalGet(o) {
	var p = globalInfo(check(o, Global));
	try { return N.Global(p.inst, p.name); } catch (e) { throw conv(e); }
}
attr(Global.prototype, 'value', function () {
	return globalGet(this);
}, function (v) {
	var p = globalInfo(check(this, Global));
	if (!p.mut) throw new TypeError('cannot set the value of an immutable global');
	try { N.Global(p.inst, p.name, toWasm(v, p.type)); } catch (e) { throw conv(e); }
});
op(Global.prototype, 'valueOf', 0, function () {
	return globalGet(this);
});

/* ---- JS String Builtins (wasm:js-string) ---- */

function str(v) {
	if (typeof v !== 'string') throw trap('not a string');
	return v;
}
function u32(x) { return x >>> 0; }
var SB = {
	cast: [['externref'], ['externref'], function (v) { return str(v); }],
	test: [['externref'], ['i32'], function (v) { return typeof v === 'string' ? 1 : 0; }],
	fromCharCode: [['i32'], ['externref'], function (c) { return String.fromCharCode(c & 0xffff); }],
	fromCodePoint: [['i32'], ['externref'], function (c) {
		c = u32(c);
		if (c > 0x10ffff) throw trap('invalid code point');
		return String.fromCodePoint(c);
	}],
	charCodeAt: [['externref', 'i32'], ['i32'], function (s, i) {
		s = str(s);
		i = u32(i);
		if (i >= s.length) throw trap('string index out of bounds');
		return s.charCodeAt(i);
	}],
	codePointAt: [['externref', 'i32'], ['i32'], function (s, i) {
		s = str(s);
		i = u32(i);
		if (i >= s.length) throw trap('string index out of bounds');
		return s.codePointAt(i);
	}],
	length: [['externref'], ['i32'], function (s) { return str(s).length; }],
	concat: [['externref', 'externref'], ['externref'], function (a, b) { return str(a) + str(b); }],
	substring: [['externref', 'i32', 'i32'], ['externref'], function (s, a, b) {
		s = str(s);
		a = u32(a);
		b = u32(b);
		if (a > s.length || a > b) return '';
		return s.substring(a, b);
	}],
	equals: [['externref', 'externref'], ['i32'], function (a, b) {
		if (a !== null) str(a);
		if (b !== null) str(b);
		return a === b ? 1 : 0;
	}],
	compare: [['externref', 'externref'], ['i32'], function (a, b) {
		a = str(a);
		b = str(b);
		return a < b ? -1 : a > b ? 1 : 0;
	}]
};
/* the compile options: [use js-string builtins, string constants module] */
function compileOptions(o) {
	if (o === undefined || o === null) return [false, undefined];
	if (!isObj(o)) throw new TypeError('options must be an object');
	var b = o.builtins, js = false, c;
	if (b !== undefined) {
		if (!isObj(b) || typeof b[Symbol.iterator] !== 'function') throw new TypeError('builtins must be a sequence');
		Array.from(b, String).forEach(function (n) { if (n === 'js-string') js = true; });
	}
	c = o.importedStringConstants;
	if (c !== undefined && c !== null) c = String(c);
	else c = undefined;
	return [js, c];
}
function sameTypes(a, b) {
	return a.length === b.length && a.every(function (t, i) { return t === b[i]; });
}
/* a CompileError message for builtin and constant imports that don't fit */
function checkBuiltins(imports, opt) {
	for (var i = 0; i < imports.length; i++) {
		var d = imports[i];
		if (opt[0] && d[0] === 'wasm:js-string') {
			var b = Object.prototype.hasOwnProperty.call(SB, d[1]) ? SB[d[1]] : null;
			if (!b || d[2] !== 'function' || !sameTypes(d[3], b[0]) || !sameTypes(d[4], b[1])) {
				return 'import wasm:js-string ' + d[1] + ' does not match the builtin';
			}
		}
		if (opt[1] !== undefined && d[0] === opt[1]) {
			if (d[2] !== 'global' || d[3] !== 'externref' || d[4]) {
				return 'string constant ' + d[1] + ' must be an immutable externref global';
			}
		}
	}
	return null;
}
var sbFuncs = {};
function builtinFunc(name) {
	if (!sbFuncs[name]) {
		var f = SB[name][2];
		sbFuncs[name] = function () { return f.apply(undefined, arguments); };
	}
	return sbFuncs[name];
}

/* ---- Module ---- */

function compileModule(u8, opt) {
	var r;
	try { r = N.Compile(u8); } catch (e) { throw conv(e); }
	var s = sections(u8);
	/* imports in module order: C lists them grouped by kind */
	var grouped = r[1], ordered = grouped;
	var at = {}, start = {}, n = 0;
	KIND.forEach(function (k) {
		start[k] = n;
		at[k] = 0;
		n += grouped.filter(function (d) { return d[2] === k; }).length;
	});
	if (s) {
		if (s[0].length === grouped.length) {
			ordered = s[0].map(function (e) {
				var kn = KIND[e[0]];
				var ci = start[kn] + at[kn]++;
				var d = grouped[ci].slice();
				/* the names as the module spells them: C strings stop at a NUL */
				d[0] = e[1];
				d[1] = e[2];
				d.push(ci);
				return d;
			});
		}
	}
	if (ordered === grouped) ordered = grouped.map(function (d, i) { var c = d.slice(); c.push(i); return c; });
	var bad = checkBuiltins(ordered, opt);
	if (bad) throw new CompileError(bad);
	modulesMade = true;
	return { C: Module, code: r[0], imports: ordered, exports: r[2], customs: s ? s[1] : [],
		opt: opt, start: start, bytes: u8 };
}
/* builtin and string-constant imports are the engine's, not the page's */
function isBuiltinImport(p, d) {
	return (p.opt[0] && d[0] === 'wasm:js-string') || (p.opt[1] !== undefined && d[0] === p.opt[1]);
}

function Module(bytes, options) {
	needNew(new.target, 'Module');
	var u8 = bytesOf(bytes).slice();
	var opt = compileOptions(options);
	priv.set(this, compileModule(u8, opt));
}
iface('Module', Module, 1);
op(Module, 'imports', 1, function (m) {
	var p = check(m, Module);
	return p.imports.filter(function (d) { return !isBuiltinImport(p, d); }).map(function (d) {
		return { module: d[0], name: d[1], kind: d[2] };
	});
});
op(Module, 'exports', 1, function (m) {
	return check(m, Module).exports.map(function (d) {
		return { name: d[0], kind: d[1] };
	});
});
op(Module, 'customSections', 2, function (m, sectionName) {
	var p = check(m, Module);
	if (arguments.length < 2) throw new TypeError('section name required');
	var nm = String(sectionName);
	return p.customs.filter(function (c) { return c[0] === nm; }).map(function (c) {
		return c[1].slice(0);
	});
});

/* ---- Instance ---- */

/* read the imports (spec order, conversions, LinkErrors), giving
 * [values in the natives' order, the JS objects behind them] */
function readImports(p, imp) {
	var list = p.imports;
	if (imp !== undefined && !isObj(imp)) throw new TypeError('imports argument must be an object');
	if (imp === undefined && list.some(function (d) { return !isBuiltinImport(p, d); })) {
		throw new TypeError('imports argument must be present');
	}
	var vals = new Array(list.length), objsC = new Array(list.length);
	list.forEach(function (d) {
		var v, q, C, where = d[0] + '.' + d[1];
		if (p.opt[0] && d[0] === 'wasm:js-string') {
			vals[d[d.length - 1]] = builtinFunc(d[1]);
			return;
		}
		if (p.opt[1] !== undefined && d[0] === p.opt[1]) {
			/* set straight into the importing global, which may be (ref extern) */
			vals[d[d.length - 1]] = { __const: d[1] };
			return;
		}
		var o = imp[d[0]];
		if (!isObj(o)) throw new TypeError('import object field "' + d[0] + '" is not an object');
		v = o[d[1]];
		switch (d[2]) {
		case 'function':
			q = isObj(v) ? priv.get(v) : undefined;
			if (q && q.C === Suspending) v = q.fn;
			if (typeof v !== 'function') throw new LinkError('import ' + where + ' must be callable');
			vals[d[d.length - 1]] = v;
			return;
		case 'global':
			if (v instanceof Global && priv.get(v)) {
				q = globalInfo(priv.get(v));
				if (q.type !== d[3] || q.mut !== d[4]) {
					throw new LinkError('import ' + where + ' has the wrong global type');
				}
			} else {
				if (d[4]) throw new LinkError('import ' + where + ' must be a mutable WebAssembly.Global');
				if (d[3] === 'i64' ? typeof v !== 'bigint' :
				    d[3] === 'externref' ? false :
				    d[3] === 'anyfunc' ? !(v === null || isWasmFunc(v)) :
				    d[3] === 'v128' ? true : typeof v !== 'number') {
					throw new LinkError('import ' + where + ' must be a ' + (d[3] === 'i64' ? 'BigInt' : 'number') + ' or a WebAssembly.Global');
				}
				v = new Global({ value: d[3], mutable: false }, v);
			}
			C = Global;
			break;
		case 'memory': C = Memory; break;
		case 'table': C = Table; break;
		case 'tag':
			q = isObj(v) ? priv.get(v) : undefined;
			if (!q || q.C !== Tag) throw new LinkError('import ' + where + ' must be a WebAssembly.Tag');
			vals[d[d.length - 1]] = tagId(v);
			return;
		default:
			throw new LinkError('imports of kind ' + d[2] + ' are not supported');
		}
		q = isObj(v) ? priv.get(v) : undefined;
		if (!q || q.C !== C) throw new LinkError('import ' + where + ' must be a WebAssembly.' + C.name);
		vals[d[d.length - 1]] = [q.inst, q.name];
		objsC[d[d.length - 1]] = v;
	});
	return [vals, objsC];
}

/* pre: what readImports gave, when the imports were read already */
function instantiateModule(p, imp, pre) {
	var rd = pre || readImports(p, imp), r;
	try { r = N.Instantiate(p.code, rd[0]); } catch (e) { throw conv(e); }
	var ex = Object.create(null);
	/* an export of an imported memory, table or global is that object */
	function reexport(C, d) {
		var o = d[3] >= 0 ? rd[1][p.start[d[1]] + d[3]] : undefined;
		return o || exportObj(C, r[0], d[0]);
	}
	r[1].forEach(function (d) {
		var v;
		switch (d[1]) {
		case 'function': v = wrapFunc(d[2]); break;
		case 'memory': v = reexport(Memory, d); break;
		case 'table': v = reexport(Table, d); break;
		case 'global': v = reexport(Global, d); break;
		case 'tag': v = tagObj(d[2]); break;
		default: return;
		}
		ex[d[0]] = v;
	});
	return Object.freeze(ex);
}

function Instance(module, importObject) {
	needNew(new.target, 'Instance');
	var p = check(module, Module);
	priv.set(this, { C: Instance, exports: instantiateModule(p, importObject) });
}
iface('Instance', Instance, 1);
attr(Instance.prototype, 'exports', function () {
	return check(this, Instance).exports;
});

/* ---- the namespace's functions ---- */

function later(f) {
	return new Promise(function (ok) { ok(); }).then(f);
}
function newModule(u8, opt) {
	var m = Object.create(Module.prototype);
	priv.set(m, compileModule(u8, opt));
	return m;
}
function newInstance(m, imp, pre) {
	var i = Object.create(Instance.prototype);
	priv.set(i, { C: Instance, exports: instantiateModule(priv.get(m), imp, pre) });
	return i;
}

op(W, 'validate', 1, function (bytes, options) {
	var u8 = bytesOf(bytes).slice();
	var opt = compileOptions(options);
	if (!N.Validate(u8)) return false;
	if (opt[0] || opt[1] !== undefined) {
		try { compileModule(u8, opt); } catch (e) { return false; }
	}
	return true;
});
op(W, 'compile', 1, function (bytes, options) {
	var u8, opt;
	try {
		u8 = bytesOf(bytes).slice();
		opt = compileOptions(options);
	} catch (e) {
		return Promise.reject(e);
	}
	return later(function () { return newModule(u8, opt); });
});
op(W, 'instantiate', 1, function (src, importObject, options) {
	if (isObj(src) && priv.get(src) && priv.get(src).C === Module) {
		/* the imports are read now, the instance made in a later job */
		var pre;
		try { pre = readImports(priv.get(src), importObject); } catch (e) { return Promise.reject(e); }
		return later(function () { return newInstance(src, importObject, pre); });
	}
	var u8, opt;
	try {
		u8 = bytesOf(src).slice();
		opt = compileOptions(options);
	} catch (e) {
		return Promise.reject(e);
	}
	return later(function () {
		var m = newModule(u8, opt);
		return later(function () {
			return { module: m, instance: newInstance(m, importObject) };
		});
	});
});

/* the checks a Response passes before its bytes are compiled */
function mimeEssence(h) {
	/* the header, trimmed, must be application/wasm exactly: no parameters */
	if (h === null || h === undefined) return null;
	return String(h).replace(/^[ \t\r\n]+|[ \t\r\n]+$/g, '').toLowerCase();
}
function responseBytes(source) {
	return Promise.resolve(source).then(function (r) {
		var R = g.Response;
		if (typeof R !== 'function' || !(r instanceof R)) {
			throw new TypeError('argument must be a Response or a Promise of one');
		}
		if (mimeEssence(r.headers.get('Content-Type')) !== 'application/wasm') {
			throw new TypeError("Response has an unsupported MIME type; expected 'application/wasm'");
		}
		if (r.type === 'error' || r.type === 'opaque' || r.type === 'opaqueredirect') {
			throw new TypeError('Response type is not usable');
		}
		if (!r.ok) throw new TypeError('HTTP status ' + r.status + ' is not ok');
		if (r.bodyUsed) throw new TypeError('Response body has already been used');
		return r.arrayBuffer();
	});
}
op(W, 'compileStreaming', 1, function (source, options) {
	var opt;
	try { opt = compileOptions(options); } catch (e) { return Promise.reject(e); }
	return responseBytes(source).then(function (b) {
		return newModule(new Uint8Array(b), opt);
	});
});
op(W, 'instantiateStreaming', 1, function (source, importObject, options) {
	var opt;
	try { opt = compileOptions(options); } catch (e) { return Promise.reject(e); }
	return responseBytes(source).then(function (b) {
		var m = newModule(new Uint8Array(b), opt);
		return later(function () {
			return { module: m, instance: newInstance(m, importObject) };
		});
	});
});
attr(W, 'JSTag', function () { return getJSTag(); });

/* ---- JS Promise Integration ---- */

/* an import that suspends the promising call it is made from until the
 * promise its function gives (any value counts, through Promise.resolve)
 * settles; qjs_wasm.c knows it by the __wasmSuspending mark */
function Suspending(f) {
	needNew(new.target, 'Suspending');
	if (typeof f !== 'function') throw new TypeError('argument must be a function');
	var w = function () { return Promise.resolve(f.apply(undefined, arguments)); };
	D(w, '__wasmSuspending', { value: true });
	priv.set(this, { C: Suspending, fn: w });
}
iface('Suspending', Suspending, 1);

/* the result of __wasmJspiStart or __wasmJspiResume, driven to the end */
function jspiDrive(r, resolve, reject) {
	if (r[0] === 0) {
		resolve(r[1]);
		return;
	}
	function step(ok, v) {
		var next;
		try { next = N.JspiResume(r[1], ok, v); } catch (e) { reject(conv(e)); return; }
		jspiDrive(next, resolve, reject);
	}
	r[2].then(function (v) { step(true, v); }, function (e) { step(false, e); });
}
op(W, 'promising', 1, function (f) {
	if (typeof f !== 'function') throw new TypeError('argument must be a function');
	if (!isWasmFunc(f)) throw new TypeError('argument must be a WebAssembly exported function');
	var id = f.__wasmFunc;
	return function () {
		var args = arguments;
		return new Promise(function (resolve, reject) {
			var r;
			try { r = N.JspiStart(id, args); } catch (e) { reject(conv(e)); return; }
			jspiDrive(r, resolve, reject);
		});
	};
});
D(W, Symbol.toStringTag, { value: 'WebAssembly', configurable: true });
D(g, 'WebAssembly', { value: W, writable: true, configurable: true });

/* A Module posted to or from a worker (structured clone): its private
 * state is here, which JS_WriteObject does not see, so postMessage swaps
 * each Module in the message (top level and one level in, where
 * Emscripten and the MDN examples put them) for its bytes, and the other
 * side compiles them again.  Only once a Module has been made here. */
var MARK = '__nsWasmModule';
function isModule(v) {
	var p = isObj(v) ? priv.get(v) : undefined;
	return !!(p && p.C === Module);
}
function packOne(v) {
	var p = priv.get(v), o = {};
	o[MARK] = p.bytes.slice().buffer;
	o.opt = p.opt;
	return o;
}
function unpackOne(v) {
	var m = Object.create(Module.prototype);
	priv.set(m, compileModule(new Uint8Array(v[MARK]), v.opt));
	return m;
}
function marked(v) {
	return isObj(v) && Object.prototype.hasOwnProperty.call(v, MARK) &&
		v[MARK] instanceof ArrayBuffer;
}
function walk(v, test, f) {
	var c, k, any = false;
	if (test(v)) return f(v);
	if (!isObj(v) || (Object.getPrototypeOf(v) !== Object.prototype &&
			!Array.isArray(v)))
		return v;
	c = Array.isArray(v) ? v.slice() : {};
	if (!Array.isArray(v)) for (k in v) if (Object.prototype.hasOwnProperty.call(v, k)) c[k] = v[k];
	for (k in c) {
		if (Object.prototype.hasOwnProperty.call(c, k) && test(c[k])) {
			c[k] = f(c[k]);
			any = true;
		}
	}
	return any ? c : v;
}
D(g, '__nsWasmPack', { configurable: true, writable: true, value: function (v) {
	return modulesMade ? walk(v, isModule, packOne) : v;
} });
D(g, '__nsWasmUnpack', { configurable: true, writable: true, value: function (v) {
	try { return walk(v, marked, unpackOne); } catch (e) { return v; }
} });
})();
