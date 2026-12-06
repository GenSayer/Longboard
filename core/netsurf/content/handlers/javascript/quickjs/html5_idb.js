/*
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * IndexedDB in JS.
 *
 * Built into html5_idb_js.h by port/tools/js2c.py; run that after changing
 * this file.
 * Loaded on first use: html5_dom.js puts placeholder getters on the globals
 * this file defines, and the first access evaluates it (__nsLazy).
 */
/* IndexedDB.  Databases live in memory for the life of the page (they are
 * not saved to disk yet); everything else follows the API: versioned open
 * with upgradeneeded, object stores with key paths and key generators,
 * indexes (unique, multiEntry), key ranges, cursors, and transactions that
 * commit when their requests are done or roll back on abort. */
(function () {
var g = globalThis;
if (g.indexedDB) return;

function later(f) { setTimeout(f, 0); }
function dex(name, msg) { return new DOMException(msg || name, name); }

/* ---- events ---- */
function Evt(type, target, extra) {
	this.type = type; this.target = target; this.currentTarget = target;
	this.bubbles = false; this.cancelable = type === 'error';
	this.defaultPrevented = false;
	if (extra) for (var k in extra) this[k] = extra[k];
}
Evt.prototype.preventDefault = function () { this.defaultPrevented = true; };
Evt.prototype.stopPropagation = function () {};
Evt.prototype.stopImmediatePropagation = function () { this._stop = true; };

var ET = {
	addEventListener: function (t, f) {
		if (!f) return;
		var l = this._l || (this._l = {});
		(l[t] || (l[t] = [])).push(f);
	},
	removeEventListener: function (t, f) {
		var a = this._l && this._l[t], i;
		if (a && (i = a.indexOf(f)) >= 0) a.splice(i, 1);
	},
	dispatchEvent: function (e) {
		var h = this['on' + e.type], a = this._l && this._l[e.type], i;
		if (typeof h === 'function') h.call(this, e);
		if (a) {
			a = a.slice();
			for (i = 0; i < a.length && !e._stop; i++) {
				if (typeof a[i] === 'function') a[i].call(this, e);
				else if (a[i] && a[i].handleEvent) a[i].handleEvent(e);
			}
		}
		return !e.defaultPrevented;
	}
};
function mix(C) { for (var k in ET) C.prototype[k] = ET[k]; }
function fire(t, type, extra) {
	var e = new Evt(type, t, extra);
	try { t.dispatchEvent(e); }
	catch (x) {
		if (t.transaction) t.transaction._throwErr = x;
		setTimeout(function () { throw x; }, 0);
	}
	return e;
}

/* ---- keys ---- */
function keyType(k) {
	if (typeof k === 'number') return k === k ? 1 : 0;
	if (k instanceof Date) return isNaN(k.getTime()) ? 0 : 2;
	if (typeof k === 'string') return 3;
	if (k instanceof ArrayBuffer || ArrayBuffer.isView(k)) return 4;
	if (Array.isArray(k)) return 5;
	return 0;
}
function validKey(k, seen) {
	var t = keyType(k), i;
	if (t !== 5) return t !== 0;
	seen = seen || [];
	if (seen.indexOf(k) >= 0) return false;
	seen.push(k);
	for (i = 0; i < k.length; i++)
		if (!(i in k) || !validKey(k[i], seen)) return false;
	seen.pop();
	return true;
}
function bytes(k) {
	return k instanceof ArrayBuffer ? new Uint8Array(k)
		: new Uint8Array(k.buffer, k.byteOffset, k.byteLength);
}
function cmp(a, b) {
	var ta = keyType(a), tb = keyType(b), i, n, c, x, y;
	if (ta !== tb) return ta < tb ? -1 : 1;
	switch (ta) {
	case 1: return a < b ? -1 : a > b ? 1 : 0;
	case 2: x = a.getTime(); y = b.getTime(); return x < y ? -1 : x > y ? 1 : 0;
	case 3: return a < b ? -1 : a > b ? 1 : 0;
	case 4:
		x = bytes(a); y = bytes(b); n = Math.min(x.length, y.length);
		for (i = 0; i < n; i++) if (x[i] !== y[i]) return x[i] < y[i] ? -1 : 1;
		return x.length < y.length ? -1 : x.length > y.length ? 1 : 0;
	case 5:
		n = Math.min(a.length, b.length);
		for (i = 0; i < n; i++) if ((c = cmp(a[i], b[i]))) return c;
		return a.length < b.length ? -1 : a.length > b.length ? 1 : 0;
	}
	return 0;
}
function copyKey(k) {
	if (k instanceof Date) return new Date(k.getTime());
	if (Array.isArray(k)) return k.map(copyKey);
	if (keyType(k) === 4) return bytes(k).slice().buffer;
	return k;
}
function needKey(k) {
	if (!validKey(k)) throw dex('DataError', 'not a valid key');
	return copyKey(k);
}

/* ---- structured clone (the parts a page can store) ---- */
function clone(v, map) {
	var t = typeof v, r, k, i;
	if (v === null || t !== 'object') {
		if (t === 'function' || t === 'symbol') throw dex('DataCloneError', 'value cannot be cloned');
		return v;
	}
	map = map || new Map();
	if (map.has(v)) return map.get(v);
	if (v instanceof Date) r = new Date(v.getTime());
	else if (v instanceof RegExp) r = new RegExp(v.source, v.flags);
	else if (v instanceof ArrayBuffer) r = v.slice(0);
	else if (ArrayBuffer.isView(v)) {
		r = new v.constructor(clone(v.buffer, map), v.byteOffset,
			v instanceof DataView ? v.byteLength : v.length);
	}
	else if (g.Blob && v instanceof g.Blob) r = v;	/* immutable */
	else if (v instanceof Boolean || v instanceof Number || v instanceof String)
		r = Object(v.valueOf());
	else if (v instanceof Map) {
		r = new Map(); map.set(v, r);
		v.forEach(function (val, key) { r.set(clone(key, map), clone(val, map)); });
		return r;
	} else if (v instanceof Set) {
		r = new Set(); map.set(v, r);
		v.forEach(function (val) { r.add(clone(val, map)); });
		return r;
	} else if (v instanceof Error) {
		r = new Error(v.message); r.name = v.name;
	} else if (Array.isArray(v)) {
		r = new Array(v.length); map.set(v, r);
		for (i = 0; i < v.length; i++) if (i in v) r[i] = clone(v[i], map);
		return r;
	} else if (typeof Node !== 'undefined' && v instanceof Node) {
		throw dex('DataCloneError', 'DOM nodes cannot be cloned');
	} else {
		r = {}; map.set(v, r);
		for (k in v) if (Object.prototype.hasOwnProperty.call(v, k)) r[k] = clone(v[k], map);
		return r;
	}
	map.set(v, r);
	return r;
}

/* ---- key paths ---- */
function validPath(p) {
	if (Array.isArray(p)) return p.length > 0 && p.every(function (x) { return typeof x === 'string' && validPath(x); });
	if (typeof p !== 'string') return false;
	if (p === '') return true;
	return p.split('.').every(function (s) { return /^[A-Za-z_$][A-Za-z0-9_$]*$/.test(s); });
}
function evalPath(v, p) {
	var parts, i, r;
	if (Array.isArray(p)) {
		r = [];
		for (i = 0; i < p.length; i++) {
			var x = evalPath(v, p[i]);
			if (x === undefined) return undefined;
			r.push(x);
		}
		return r;
	}
	if (p === '') return v;
	parts = p.split('.');
	for (i = 0; i < parts.length; i++) {
		if (v === null || v === undefined) return undefined;
		if (typeof v === 'string' && parts[i] === 'length') v = v.length;
		else if (typeof v !== 'object' || !(parts[i] in v)) return undefined;
		else v = v[parts[i]];
	}
	return v;
}
function injectPath(v, p, key) {
	var parts = p.split('.'), i, o = v;
	for (i = 0; i < parts.length - 1; i++) {
		if (o[parts[i]] === undefined) o[parts[i]] = {};
		o = o[parts[i]];
		if (o === null || typeof o !== 'object') throw dex('DataError', 'cannot inject key');
	}
	o[parts[i]] = key;
}

/* ---- the databases ---- */
var dbs = new Map();	/* name -> { version, stores: Map(name -> storeData) } */

function newStore(name, keyPath, auto) {
	return { name: name, keyPath: keyPath, auto: auto, next: 1, recs: [],
		indexes: new Map() };
}
function find(recs, key) {	/* binary search: index of key or insertion point */
	var lo = 0, hi = recs.length, mid, c;
	while (lo < hi) {
		mid = (lo + hi) >> 1;
		c = cmp(recs[mid].k, key);
		if (c === 0) return { i: mid, hit: true };
		if (c < 0) lo = mid + 1; else hi = mid;
	}
	return { i: lo, hit: false };
}
function indexKeys(ix, value) {
	var k = evalPath(value, ix.keyPath), out = [], seen = [];
	if (k === undefined) return out;
	if (ix.multi && Array.isArray(k)) {
		k.forEach(function (x) {
			if (validKey(x) && !seen.some(function (y) { return cmp(x, y) === 0; })) {
				seen.push(x); out.push(copyKey(x));
			}
		});
		return out;
	}
	if (validKey(k)) out.push(copyKey(k));
	return out;
}
function snapshot(sd) {
	var ixs = new Map();
	sd.indexes.forEach(function (ix, n) {
		var c = {}, k;
		for (k in ix) c[k] = ix[k];
		c.recs = ix.recs.slice();
		ixs.set(n, c);
	});
	return { recs: sd.recs.slice(), next: sd.next, indexes: ixs };
}

/* ---- IDBKeyRange ---- */
function IDBKeyRange(lower, upper, lo, uo) {
	this.lower = lower; this.upper = upper;
	this.lowerOpen = !!lo; this.upperOpen = !!uo;
}
IDBKeyRange.only = function (v) { v = needKey(v); return new IDBKeyRange(v, v, false, false); };
IDBKeyRange.lowerBound = function (v, o) { return new IDBKeyRange(needKey(v), undefined, o, true); };
IDBKeyRange.upperBound = function (v, o) { return new IDBKeyRange(undefined, needKey(v), true, o); };
IDBKeyRange.bound = function (l, u, lo, uo) {
	l = needKey(l); u = needKey(u);
	var c = cmp(l, u);
	if (c > 0 || (c === 0 && (lo || uo))) throw dex('DataError', 'lower is greater than upper');
	return new IDBKeyRange(l, u, lo, uo);
};
IDBKeyRange.prototype.includes = function (k) {
	k = needKey(k);
	return inRange(this, k);
};
function inRange(r, k) {
	var c;
	if (!r) return true;
	if (r.lower !== undefined) {
		c = cmp(k, r.lower);
		if (c < 0 || (c === 0 && r.lowerOpen)) return false;
	}
	if (r.upper !== undefined) {
		c = cmp(k, r.upper);
		if (c > 0 || (c === 0 && r.upperOpen)) return false;
	}
	return true;
}
function toRange(q, allowNull) {
	if (q instanceof IDBKeyRange) return q;
	if (q === undefined || q === null) {
		if (allowNull) return null;
		throw dex('DataError', 'no key or key range');
	}
	return IDBKeyRange.only(q);
}

/* ---- IDBRequest ---- */
function IDBRequest() { throw new TypeError('Illegal constructor'); }
mix(IDBRequest);
function newReq(source, tx, C) {
	var r = Object.create((C || IDBRequest).prototype);
	r.source = source; r.transaction = tx; r.readyState = 'pending';
	r._result = undefined; r._error = null;
	r.onsuccess = null; r.onerror = null;
	return r;
}
Object.defineProperty(IDBRequest.prototype, 'result', { get: function () {
	if (this.readyState !== 'done') throw dex('InvalidStateError', 'request is not done');
	return this._result; }, configurable: true });
Object.defineProperty(IDBRequest.prototype, 'error', { get: function () {
	if (this.readyState !== 'done') throw dex('InvalidStateError', 'request is not done');
	return this._error; }, configurable: true });
function IDBOpenDBRequest() { throw new TypeError('Illegal constructor'); }
IDBOpenDBRequest.prototype = Object.create(IDBRequest.prototype);
IDBOpenDBRequest.prototype.constructor = IDBOpenDBRequest;

/* ---- IDBTransaction ---- */
function IDBTransaction() { throw new TypeError('Illegal constructor'); }
mix(IDBTransaction);
function newTx(db, names, mode) {
	var t = Object.create(IDBTransaction.prototype);
	t.db = db; t.mode = mode; t._names = names; t._q = []; t._state = 'active';
	t._snap = new Map(); t._stores = new Map(); t._error = null;
	t.oncomplete = t.onerror = t.onabort = null;
	t.durability = 'default';
	db._txs.push(t);
	if (mode !== 'readonly') {
		names.forEach(function (n) { t._snap.set(n, snapshot(db._d.stores.get(n))); });
	}
	later(function () { txRun(t); });
	return t;
}
Object.defineProperty(IDBTransaction.prototype, 'objectStoreNames', { get: function () {
	return names(this._names); }, configurable: true });
Object.defineProperty(IDBTransaction.prototype, 'error', { get: function () {
	return this._error; }, configurable: true });
IDBTransaction.prototype.objectStore = function (n) {
	var s;
	if (this._state === 'finished') throw dex('InvalidStateError', 'transaction is finished');
	if (this._names.indexOf(n) < 0) throw dex('NotFoundError', 'no object store named ' + n);
	s = this._stores.get(n);
	if (!s) { s = mkStore(this, n); this._stores.set(n, s); }
	return s;
};
IDBTransaction.prototype.abort = function () {
	if (this._state === 'finished' || this._state === 'committing')
		throw dex('InvalidStateError', 'transaction is finished');
	txAbort(this, null);
};
IDBTransaction.prototype.commit = function () {
	if (this._state !== 'active') throw dex('InvalidStateError', 'transaction is not active');
	this._commitReq = true;
};
function txActive(t) {
	if (t._state !== 'active') throw dex('TransactionInactiveError', 'transaction is not active');
}
function txAdd(t, req, op) {
	t._q.push({ req: req, op: op });
	if (!t._running) later(function () { txRun(t); });
}
function txRun(t) {
	var item, res, err, e;
	if (t._running || t._state === 'finished') return;
	t._running = true;
	while (t._q.length && t._state === 'active') {
		item = t._q.shift();
		err = null;
		try { res = item.op(); }
		catch (x) { err = x; }
		item.req.readyState = 'done';
		t._throwErr = null;
		if (err) {
			item.req._error = err; item.req._result = undefined;
			e = fire(item.req, 'error');
			if (t._state === 'active') {
				if (!e.defaultPrevented || t._throwErr) { txAbort(t, err); break; }
				fire(t, 'error', { target: item.req });
			}
		} else {
			item.req._result = res; item.req._error = null;
			fire(item.req, 'success');
			if (t._throwErr && t._state === 'active') { txAbort(t, dex('AbortError', 'handler threw')); break; }
		}
	}
	t._running = false;
	if (t._state === 'active' && !t._q.length) {
		/* nothing more queued by the handlers: commit once this task ends */
		later(function () {
			if (t._state === 'active' && !t._q.length) txCommit(t);
			else if (t._state === 'active') txRun(t);
		});
	}
}
function txFinish(t) {
	var i = t.db._txs.indexOf(t);
	if (i >= 0) t.db._txs.splice(i, 1);
	t._state = 'finished';
	if (t._done) t._done();
	t.db._pump();
}
function txCommit(t) {
	t._state = 'committing';
	t._snap.clear();
	t._state = 'finished';
	fire(t, 'complete');
	txFinish(t);
}
function txAbort(t, err) {
	var d = t.db._d;
	t._state = 'finished';
	t._snap.forEach(function (s, n) {
		var sd = d.stores.get(n);
		if (sd) { sd.recs = s.recs; sd.next = s.next; sd.indexes = s.indexes; }
	});
	if (t._vc) t._vc();	/* versionchange: undo schema changes */
	t._error = err || dex('AbortError', 'transaction was aborted');
	t._q.forEach(function (it) {
		it.req.readyState = 'done';
		it.req._error = dex('AbortError', 'transaction was aborted');
		fire(it.req, 'error');
	});
	t._q = [];
	later(function () {
		fire(t, 'abort');
		txFinish(t);
	});
}

function names(a) {
	var r = a.slice().sort();
	r.contains = function (n) { return r.indexOf(n) >= 0; };
	r.item = function (i) { return r[i] === undefined ? null : r[i]; };
	return r;
}

/* ---- IDBObjectStore ---- */
function IDBObjectStore() { throw new TypeError('Illegal constructor'); }
function mkStore(tx, n) {
	var s = Object.create(IDBObjectStore.prototype);
	s.transaction = tx; s._n = n; s._ix = new Map();
	return s;
}
function sdOf(s) {
	var sd = s.transaction.db._d.stores.get(s._n);
	if (!sd || s._deleted) throw dex('InvalidStateError', 'object store was deleted');
	return sd;
}
Object.defineProperty(IDBObjectStore.prototype, 'name', { get: function () { return this._n; },
	set: function (v) {
		var t = this.transaction, d = t.db._d, sd = sdOf(this);
		v = String(v);
		if (t.mode !== 'versionchange') throw dex('InvalidStateError', 'not in an upgrade');
		if (v === this._n) return;
		if (d.stores.has(v)) throw dex('ConstraintError', 'name in use');
		d.stores.delete(this._n); sd.name = v; d.stores.set(v, sd);
		t._names[t._names.indexOf(this._n)] = v;
		this._n = v;
	}, configurable: true });
Object.defineProperty(IDBObjectStore.prototype, 'keyPath', { get: function () {
	var p = sdOf(this).keyPath; return Array.isArray(p) ? p.slice() : p; }, configurable: true });
Object.defineProperty(IDBObjectStore.prototype, 'autoIncrement', { get: function () {
	return sdOf(this).auto; }, configurable: true });
Object.defineProperty(IDBObjectStore.prototype, 'indexNames', { get: function () {
	return names(Array.from(sdOf(this).indexes.keys())); }, configurable: true });

function storePut(s, value, key, noOverwrite) {
	var t = s.transaction, sd = sdOf(s), k, v, req;
	txActive(t);
	if (t.mode === 'readonly') throw dex('ReadOnlyError', 'transaction is read-only');
	if (sd.keyPath !== null && key !== undefined)
		throw dex('DataError', 'store uses in-line keys');
	if (sd.keyPath === null && key === undefined && !sd.auto)
		throw dex('DataError', 'no key given');
	v = clone(value);
	if (key !== undefined) k = needKey(key);
	else if (sd.keyPath !== null) {
		k = evalPath(v, sd.keyPath);
		if (k === undefined) {
			if (!sd.auto || Array.isArray(sd.keyPath)) throw dex('DataError', 'value has no key');
		} else k = needKey(k);
	}
	req = newReq(s, t);
	txAdd(t, req, function () {
		var f, entries = [], ok;
		if (k === undefined) {
			if (sd.next > 9007199254740992) throw dex('ConstraintError', 'key generator exhausted');
			k = sd.next++;
			if (sd.keyPath !== null) injectPath(v, sd.keyPath, k);
		} else if (sd.auto && typeof k === 'number' && k >= sd.next) {
			sd.next = Math.floor(k) + 1;
		}
		f = find(sd.recs, k);
		if (f.hit && noOverwrite) throw dex('ConstraintError', 'key already exists');
		/* index constraints before anything changes */
		sd.indexes.forEach(function (ix) {
			var ks = indexKeys(ix, v);
			if (ix.unique) ks.forEach(function (ik) {
				ok = ix.recs.some(function (e) {
					return cmp(e.k, ik) === 0 && cmp(e.p, k) !== 0;
				});
				if (ok) throw dex('ConstraintError', 'unique index ' + ix.name + ' already has that key');
			});
			entries.push([ix, ks]);
		});
		if (f.hit) {
			removeFromIndexes(sd, k);
			sd.recs[f.i] = { k: k, v: v };
		} else sd.recs.splice(f.i, 0, { k: k, v: v });
		entries.forEach(function (e) { addToIndex(e[0], e[1], k); });
		return copyKey(k);
	});
	return req;
}
function ixFind(ix, k, p) {
	var lo = 0, hi = ix.recs.length, mid, c;
	while (lo < hi) {
		mid = (lo + hi) >> 1;
		c = cmp(ix.recs[mid].k, k) || cmp(ix.recs[mid].p, p);
		if (c === 0) return mid;
		if (c < 0) lo = mid + 1; else hi = mid;
	}
	return lo;
}
function addToIndex(ix, ks, p) {
	ks.forEach(function (k) { ix.recs.splice(ixFind(ix, k, p), 0, { k: k, p: p }); });
}
function removeFromIndexes(sd, p) {
	sd.indexes.forEach(function (ix, n) {
		var nx = {}, k;
		for (k in ix) nx[k] = ix[k];
		nx.recs = ix.recs.filter(function (e) { return cmp(e.p, p) !== 0; });
		sd.indexes.set(n, nx);
	});
}
function storeRead(s, q, fn, allowNull) {
	var t = s.transaction, sd = sdOf(s), r, req;
	txActive(t);
	r = toRange(q, allowNull);
	req = newReq(s, t);
	txAdd(t, req, function () { return fn(sd, r); });
	return req;
}
function collect(recs, r, count, keyOf) {
	var out = [], i;
	for (i = 0; i < recs.length; i++) {
		if (inRange(r, keyOf(recs[i]))) {
			out.push(recs[i]);
			if (count && out.length >= count) break;
		}
	}
	return out;
}
function cnt(c) {
	if (c === undefined) return 0;
	c = Number(c);
	if (!(c >= 0) || c > 4294967295) throw new TypeError('invalid count');
	return Math.floor(c);
}
IDBObjectStore.prototype.put = function (v, k) { return storePut(this, v, k, false); };
IDBObjectStore.prototype.add = function (v, k) { return storePut(this, v, k, true); };
IDBObjectStore.prototype.get = function (q) {
	return storeRead(this, q, function (sd, r) {
		var a = collect(sd.recs, r, 1, function (e) { return e.k; });
		return a.length ? clone(a[0].v) : undefined;
	});
};
IDBObjectStore.prototype.getKey = function (q) {
	return storeRead(this, q, function (sd, r) {
		var a = collect(sd.recs, r, 1, function (e) { return e.k; });
		return a.length ? copyKey(a[0].k) : undefined;
	});
};
IDBObjectStore.prototype.getAll = function (q, c) {
	c = cnt(c);
	return storeRead(this, q, function (sd, r) {
		return collect(sd.recs, r, c, function (e) { return e.k; })
			.map(function (e) { return clone(e.v); });
	}, true);
};
IDBObjectStore.prototype.getAllKeys = function (q, c) {
	c = cnt(c);
	return storeRead(this, q, function (sd, r) {
		return collect(sd.recs, r, c, function (e) { return e.k; })
			.map(function (e) { return copyKey(e.k); });
	}, true);
};
IDBObjectStore.prototype.count = function (q) {
	return storeRead(this, q, function (sd, r) {
		return collect(sd.recs, r, 0, function (e) { return e.k; }).length;
	}, true);
};
IDBObjectStore.prototype['delete'] = function (q) {
	var t = this.transaction;
	txActive(t);
	if (t.mode === 'readonly') throw dex('ReadOnlyError', 'transaction is read-only');
	return storeRead(this, q, function (sd, r) {
		sd.recs = sd.recs.filter(function (e) {
			if (!inRange(r, e.k)) return true;
			removeFromIndexes(sd, e.k);
			return false;
		});
		return undefined;
	});
};
IDBObjectStore.prototype.clear = function () {
	var t = this.transaction;
	txActive(t);
	if (t.mode === 'readonly') throw dex('ReadOnlyError', 'transaction is read-only');
	return storeRead(this, null, function (sd) {
		sd.recs = [];
		sd.indexes.forEach(function (ix, n) {
			var nx = {}, k;
			for (k in ix) nx[k] = ix[k];
			nx.recs = [];
			sd.indexes.set(n, nx);
		});
		return undefined;
	}, true);
};
IDBObjectStore.prototype.openCursor = function (q, dir) { return openCursor(this, null, q, dir, false); };
IDBObjectStore.prototype.openKeyCursor = function (q, dir) { return openCursor(this, null, q, dir, true); };
IDBObjectStore.prototype.createIndex = function (n, keyPath, opt) {
	var t = this.transaction, sd = sdOf(this), ix;
	n = String(n); opt = opt || {};
	if (t.mode !== 'versionchange') throw dex('InvalidStateError', 'not in an upgrade');
	txActive(t);
	if (sd.indexes.has(n)) throw dex('ConstraintError', 'index exists');
	if (!validPath(keyPath)) throw dex('SyntaxError', 'invalid key path');
	if (Array.isArray(keyPath) && opt.multiEntry) throw dex('InvalidAccessError', 'multiEntry with an array key path');
	ix = { name: n, keyPath: keyPath, unique: !!opt.unique, multi: !!opt.multiEntry, recs: [] };
	sd.recs.forEach(function (e) {
		var ks = indexKeys(ix, e.v);
		if (ix.unique) ks.forEach(function (k) {
			if (ix.recs.some(function (x) { return cmp(x.k, k) === 0; })) {
				later(function () { txAbort(t, dex('ConstraintError', 'existing records break unique index')); });
			}
		});
		addToIndex(ix, ks, e.k);
	});
	sd.indexes.set(n, ix);
	return this.index(n);
};
IDBObjectStore.prototype.deleteIndex = function (n) {
	var t = this.transaction, sd = sdOf(this);
	if (t.mode !== 'versionchange') throw dex('InvalidStateError', 'not in an upgrade');
	if (!sd.indexes.has(n)) throw dex('NotFoundError', 'no index named ' + n);
	sd.indexes.delete(n);
	this._ix.delete(n);
};
IDBObjectStore.prototype.index = function (n) {
	var sd = sdOf(this), x;
	if (this.transaction._state === 'finished') throw dex('InvalidStateError', 'transaction is finished');
	if (!sd.indexes.has(n)) throw dex('NotFoundError', 'no index named ' + n);
	x = this._ix.get(n);
	if (!x) {
		x = Object.create(IDBIndex.prototype);
		x.objectStore = this; x._n = n;
		this._ix.set(n, x);
	}
	return x;
};

/* ---- IDBIndex ---- */
function IDBIndex() { throw new TypeError('Illegal constructor'); }
function ixOf(x) {
	var ix = sdOf(x.objectStore).indexes.get(x._n);
	if (!ix) throw dex('InvalidStateError', 'index was deleted');
	return ix;
}
Object.defineProperty(IDBIndex.prototype, 'name', { get: function () { return this._n; }, configurable: true });
Object.defineProperty(IDBIndex.prototype, 'keyPath', { get: function () { return ixOf(this).keyPath; }, configurable: true });
Object.defineProperty(IDBIndex.prototype, 'unique', { get: function () { return ixOf(this).unique; }, configurable: true });
Object.defineProperty(IDBIndex.prototype, 'multiEntry', { get: function () { return ixOf(this).multi; }, configurable: true });
function ixRead(x, q, fn, allowNull) {
	var ix = ixOf(x);
	return storeRead(x.objectStore, q, function (sd, r) {
		ix = sd.indexes.get(x._n) || ix;
		return fn(sd, ix, r);
	}, allowNull);
}
function recOf(sd, p) {
	var f = find(sd.recs, p);
	return f.hit ? sd.recs[f.i] : null;
}
function ixK(e) { return e.k; }
IDBIndex.prototype.get = function (q) {
	return ixRead(this, q, function (sd, ix, r) {
		var a = collect(ix.recs, r, 1, ixK);
		return a.length ? clone(recOf(sd, a[0].p).v) : undefined;
	});
};
IDBIndex.prototype.getKey = function (q) {
	return ixRead(this, q, function (sd, ix, r) {
		var a = collect(ix.recs, r, 1, ixK);
		return a.length ? copyKey(a[0].p) : undefined;
	});
};
IDBIndex.prototype.getAll = function (q, c) {
	c = cnt(c);
	return ixRead(this, q, function (sd, ix, r) {
		return collect(ix.recs, r, c, ixK).map(function (e) { return clone(recOf(sd, e.p).v); });
	}, true);
};
IDBIndex.prototype.getAllKeys = function (q, c) {
	c = cnt(c);
	return ixRead(this, q, function (sd, ix, r) {
		return collect(ix.recs, r, c, ixK).map(function (e) { return copyKey(e.p); });
	}, true);
};
IDBIndex.prototype.count = function (q) {
	return ixRead(this, q, function (sd, ix, r) { return collect(ix.recs, r, 0, ixK).length; }, true);
};
IDBIndex.prototype.openCursor = function (q, dir) { return openCursor(this.objectStore, this, q, dir, false); };
IDBIndex.prototype.openKeyCursor = function (q, dir) { return openCursor(this.objectStore, this, q, dir, true); };

/* ---- cursors ---- */
function IDBCursor() { throw new TypeError('Illegal constructor'); }
function IDBCursorWithValue() { throw new TypeError('Illegal constructor'); }
IDBCursorWithValue.prototype = Object.create(IDBCursor.prototype);
IDBCursorWithValue.prototype.constructor = IDBCursorWithValue;

function openCursor(s, x, q, dir, keyOnly) {
	var t = s.transaction, r, c, req;
	txActive(t);
	sdOf(s);
	if (x) ixOf(x);
	r = toRange(q, true);
	dir = dir === undefined ? 'next' : String(dir);
	if (['next', 'nextunique', 'prev', 'prevunique'].indexOf(dir) < 0)
		throw new TypeError('invalid cursor direction');
	req = newReq(x || s, t);
	c = Object.create((keyOnly ? IDBCursor : IDBCursorWithValue).prototype);
	c.source = x || s; c.direction = dir; c.request = req;
	c._s = s; c._x = x; c._r = r; c._keyOnly = keyOnly;
	c._key = undefined; c._pk = undefined; c._val = undefined; c._got = false;
	txAdd(t, req, function () { return cursorStep(c, undefined, undefined, 1); });
	return req;
}
Object.defineProperty(IDBCursor.prototype, 'key', { get: function () { return this._key; }, configurable: true });
Object.defineProperty(IDBCursor.prototype, 'primaryKey', { get: function () { return this._pk; }, configurable: true });
Object.defineProperty(IDBCursorWithValue.prototype, 'value', { get: function () { return this._val; }, configurable: true });

/* move to the next matching entry after the current position; null at the end */
function cursorStep(c, toKey, toPk, n) {
	var sd = sdOf(c._s), fwd = c.direction.charAt(0) === 'n',
		uniq = c.direction.indexOf('unique') > 0, list, i, e, k, p, prevKey = c._key,
		started = c._key !== undefined;
	list = c._x ? (sd.indexes.get(c._x._n) || ixOf(c._x)).recs
		: sd.recs.map(function (e) { return { k: e.k, p: e.k }; });
	if (fwd) {
		for (i = 0; i < list.length; i++) {
			e = list[i]; k = e.k; p = e.p;
			if (!inRange(c._r, k)) continue;
			if (started) {
				var ck = cmp(k, prevKey);
				if (ck < 0) continue;
				if (ck === 0 && (uniq || cmp(p, c._pk) <= 0)) continue;
			}
			if (toKey !== undefined) {
				var tk = cmp(k, toKey);
				if (tk < 0) continue;
				if (tk === 0 && toPk !== undefined && cmp(p, toPk) < 0) continue;
			}
			if (--n > 0) { prevKey = k; c._pk = p; started = true; continue; }
			return cursorAt(c, sd, k, p);
		}
	} else {
		for (i = list.length - 1; i >= 0; i--) {
			e = list[i]; k = e.k; p = e.p;
			if (!inRange(c._r, k)) continue;
			if (uniq) {	/* prevunique reports the first entry of each key */
				while (i > 0 && cmp(list[i - 1].k, k) === 0) { i--; }
				p = list[i].p;
			}
			if (started) {
				var ck2 = cmp(k, prevKey);
				if (ck2 > 0) continue;
				if (ck2 === 0 && (uniq || cmp(p, c._pk) >= 0)) continue;
			}
			if (toKey !== undefined) {
				var tk2 = cmp(k, toKey);
				if (tk2 > 0) continue;
				if (tk2 === 0 && toPk !== undefined && cmp(p, toPk) > 0) continue;
			}
			if (--n > 0) { prevKey = k; c._pk = p; started = true; continue; }
			return cursorAt(c, sd, k, p);
		}
	}
	c._key = c._pk = c._val = undefined;
	c._done = true;
	return null;
}
function cursorAt(c, sd, k, p) {
	var rec;
	c._key = copyKey(k); c._pk = copyKey(p); c._got = true;
	if (!c._keyOnly) { rec = recOf(sd, p); c._val = rec ? clone(rec.v) : undefined; }
	return c;
}
function cursorAgain(c, fn) {
	var t = c._s.transaction, req = c.request;
	txActive(t);
	if (!c._got || c._done) throw dex('InvalidStateError', 'cursor is not positioned');
	c._got = false;
	req.readyState = 'pending';
	txAdd(t, req, fn);
}
IDBCursor.prototype['continue'] = function (key) {
	var c = this, k;
	if (key !== undefined) {
		k = needKey(key);
		var d = cmp(k, c._key), fwd = c.direction.charAt(0) === 'n';
		if ((fwd && d <= 0) || (!fwd && d >= 0)) throw dex('DataError', 'key is not past the cursor');
	}
	cursorAgain(c, function () { return cursorStep(c, k, undefined, 1); });
};
IDBCursor.prototype.continuePrimaryKey = function (key, pk) {
	var c = this, k = needKey(key), p = needKey(pk);
	if (!c._x) throw dex('InvalidAccessError', 'not an index cursor');
	cursorAgain(c, function () { return cursorStep(c, k, p, 1); });
};
IDBCursor.prototype.advance = function (n) {
	var c = this;
	n = Number(n);
	if (!(n >= 1)) throw new TypeError('advance count must be at least 1');
	cursorAgain(c, function () { return cursorStep(c, undefined, undefined, Math.floor(n)); });
};
IDBCursor.prototype.update = function (v) {
	var c = this, s = c._s, sd = sdOf(s);
	txActive(s.transaction);
	if (s.transaction.mode === 'readonly') throw dex('ReadOnlyError', 'transaction is read-only');
	if (c._keyOnly || !c._got) throw dex('InvalidStateError', 'cursor has no value');
	if (sd.keyPath !== null) {
		var k = evalPath(v, sd.keyPath);
		if (k === undefined || cmp(k, c._pk) !== 0) throw dex('DataError', 'key changed');
		return storePut(s, v, undefined, false);
	}
	return storePut(s, v, c._pk, false);
};
IDBCursor.prototype['delete'] = function () {
	var c = this;
	txActive(c._s.transaction);
	if (c._s.transaction.mode === 'readonly') throw dex('ReadOnlyError', 'transaction is read-only');
	if (c._keyOnly || !c._got) throw dex('InvalidStateError', 'cursor has no value');
	return c._s['delete'](c._pk);
};

/* ---- IDBDatabase ---- */
function IDBDatabase() { throw new TypeError('Illegal constructor'); }
mix(IDBDatabase);
function newDb(name, d) {
	var db = Object.create(IDBDatabase.prototype);
	db.name = name; db._d = d; db._txs = []; db._closed = false; db._closePending = false;
	db.onabort = db.onclose = db.onerror = db.onversionchange = null;
	db._pump = function () {
		if (db._closePending && !db._txs.length) {
			db._closePending = false; db._closed = true;
			if (db._onClosed) db._onClosed();
		}
	};
	return db;
}
Object.defineProperty(IDBDatabase.prototype, 'version', { get: function () {
	return this._version; }, configurable: true });
Object.defineProperty(IDBDatabase.prototype, 'objectStoreNames', { get: function () {
	return names(Array.from(this._d.stores.keys())); }, configurable: true });
IDBDatabase.prototype.createObjectStore = function (n, opt) {
	var t = this._vtx, kp, auto, sd;
	n = String(n); opt = opt || {};
	if (!t || t._state === 'finished') throw dex('InvalidStateError', 'not in an upgrade');
	txActive(t);
	kp = opt.keyPath === undefined ? null : opt.keyPath;
	auto = !!opt.autoIncrement;
	if (this._d.stores.has(n)) throw dex('ConstraintError', 'object store exists');
	if (kp !== null && !validPath(kp)) throw dex('SyntaxError', 'invalid key path');
	if (auto && (kp === '' || Array.isArray(kp))) throw dex('InvalidAccessError', 'autoIncrement with that key path');
	sd = newStore(n, kp, auto);
	this._d.stores.set(n, sd);
	t._names.push(n);
	return t.objectStore(n);
};
IDBDatabase.prototype.deleteObjectStore = function (n) {
	var t = this._vtx, s;
	if (!t || t._state === 'finished') throw dex('InvalidStateError', 'not in an upgrade');
	txActive(t);
	if (!this._d.stores.has(n)) throw dex('NotFoundError', 'no object store named ' + n);
	this._d.stores.delete(n);
	s = t._stores.get(n);
	if (s) s._deleted = true;
	t._names.splice(t._names.indexOf(n), 1);
};
IDBDatabase.prototype.transaction = function (ns, mode) {
	var d = this._d, list;
	if (this._closed || this._closePending) throw dex('InvalidStateError', 'database is closed');
	if (this._vtx && this._vtx._state !== 'finished') throw dex('InvalidStateError', 'an upgrade is running');
	list = typeof ns === 'string' ? [ns] : Array.from(ns || []);
	if (!list.length) throw dex('InvalidAccessError', 'no object stores');
	list = list.filter(function (n, i) { return list.indexOf(n) === i; });
	list.forEach(function (n) {
		if (!d.stores.has(n)) throw dex('NotFoundError', 'no object store named ' + n);
	});
	mode = mode === undefined ? 'readonly' : String(mode);
	if (mode !== 'readonly' && mode !== 'readwrite') throw new TypeError('invalid mode');
	return newTx(this, list, mode);
};
IDBDatabase.prototype.close = function () {
	if (this._closed) return;
	this._closePending = true;
	this._pump();
};

/* ---- IDBFactory ---- */
function IDBFactory() { throw new TypeError('Illegal constructor'); }
var open = [];	/* open IDBDatabase objects, for versionchange */

function closeOthers(name, oldV, newV, then) {
	var waiting = open.filter(function (db) { return db.name === name && !db._closed; });
	waiting.forEach(function (db) {
		fire(db, 'versionchange', { oldVersion: oldV, newVersion: newV });
	});
	waiting = waiting.filter(function (db) { return !db._closed && !db._closePending; });
	if (waiting.length) return false;
	/* those that started closing finish when their transactions do */
	var pend = open.filter(function (db) { return db.name === name && db._closePending; });
	if (!pend.length) { then(); return true; }
	var left = pend.length;
	pend.forEach(function (db) {
		db._onClosed = function () { if (--left === 0) then(); };
	});
	return true;
}

IDBFactory.prototype.open = function (name, version) {
	var req = newReq(null, null, IDBOpenDBRequest);
	name = String(name);
	if (version !== undefined) {
		version = Number(version);
		if (!(version >= 1) || version > 9007199254740991 || version !== Math.floor(version))
			throw new TypeError('invalid version');
	}
	req.onupgradeneeded = req.onblocked = null;
	later(function () {
		var d = dbs.get(name), oldV, newV, db;
		if (!d) { d = { version: 0, stores: new Map() }; }
		oldV = d.version;
		newV = version === undefined ? (oldV || 1) : version;
		if (newV < oldV) {
			req.readyState = 'done';
			req._error = dex('VersionError', 'requested version is lower than the current one');
			fire(req, 'error');
			return;
		}
		function success() {
			db._version = d.version;
			open.push(db);
			req.readyState = 'done'; req._result = db; req.transaction = null;
			fire(req, 'success');
		}
		function upgrade() {
			var t, before = new Map(), ver = d.version;
			dbs.set(name, d);
			d.stores.forEach(function (sd, n) { before.set(n, { sd: sd, snap: snapshot(sd), name: sd.name }); });
			db = newDb(name, d);
			d.version = newV; db._version = newV;
			t = newTx(db, Array.from(d.stores.keys()), 'versionchange');
			db._vtx = t;
			t._vc = function () {	/* abort: put the old schema and data back */
				d.stores = new Map();
				before.forEach(function (b, n) {
					b.sd.recs = b.snap.recs; b.sd.next = b.snap.next;
					b.sd.indexes = b.snap.indexes; b.sd.name = b.name;
					d.stores.set(n, b.sd);
				});
				d.version = ver; db._version = ver;
				if (!ver) dbs.delete(name);
			};
			t._done = function () {
				db._vtx = null;
				if (t._error) {
					db._closed = true;
					req.readyState = 'done'; req._result = undefined;
					req._error = dex('AbortError', 'upgrade was aborted');
					req.transaction = null;
					fire(req, 'error');
					return;
				}
				success();
			};
			req.readyState = 'done'; req._result = db; req.transaction = t;
			fire(req, 'upgradeneeded', { oldVersion: oldV, newVersion: newV });
		}
		if (newV === oldV) {
			db = newDb(name, d);
			dbs.set(name, d);
			success();
			return;
		}
		if (!closeOthers(name, oldV, newV, upgrade)) {
			fire(req, 'blocked', { oldVersion: oldV, newVersion: newV });
			var iv = setInterval(function () {
				if (closeOthers(name, oldV, newV, upgrade)) clearInterval(iv);
			}, 50);
		}
	});
	return req;
};
IDBFactory.prototype.deleteDatabase = function (name) {
	var req = newReq(null, null, IDBOpenDBRequest);
	name = String(name);
	req.onupgradeneeded = req.onblocked = null;
	later(function () {
		var d = dbs.get(name), oldV = d ? d.version : 0;
		function del() {
			dbs.delete(name);
			req.readyState = 'done'; req._result = undefined;
			fire(req, 'success', { oldVersion: oldV, newVersion: null });
		}
		if (!d) { del(); return; }
		if (!closeOthers(name, oldV, null, del)) {
			fire(req, 'blocked', { oldVersion: oldV, newVersion: null });
			var iv = setInterval(function () {
				if (closeOthers(name, oldV, null, del)) clearInterval(iv);
			}, 50);
		}
	});
	return req;
};
IDBFactory.prototype.databases = function () {
	var out = [];
	dbs.forEach(function (d, n) { out.push({ name: n, version: d.version }); });
	return Promise.resolve(out);
};
IDBFactory.prototype.cmp = function (a, b) { return cmp(needKey(a), needKey(b)); };

[['IDBFactory', IDBFactory], ['IDBDatabase', IDBDatabase],
 ['IDBTransaction', IDBTransaction], ['IDBObjectStore', IDBObjectStore],
 ['IDBIndex', IDBIndex], ['IDBCursor', IDBCursor],
 ['IDBCursorWithValue', IDBCursorWithValue], ['IDBKeyRange', IDBKeyRange],
 ['IDBRequest', IDBRequest], ['IDBOpenDBRequest', IDBOpenDBRequest]].forEach(function (p) {
	Object.defineProperty(g, p[0], { value: p[1], writable: true, configurable: true });
});
Object.defineProperty(g, 'indexedDB', { value: Object.create(IDBFactory.prototype),
	enumerable: true, configurable: true });
})();
