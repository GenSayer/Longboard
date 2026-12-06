/*
 * html5_crypto.js - crypto.subtle (SubtleCrypto, CryptoKey)
 *
 * Loaded on first use (__nsLazy('crypto')) by the stubs in html5_dom.js,
 * which keep the natives (__cryptoDigest, __cr*) until then.  Moved out of
 * html5_dom.js unchanged.
 */
/* crypto.subtle (JS phase batch 2): the Web Crypto API over the BearSSL
 * natives in qjs_crypto_impl.h. Algorithms: digest (SHA-1/256/384/512);
 * AES-CBC, AES-CTR, AES-GCM, AES-KW; HMAC; PBKDF2, HKDF; ECDSA and ECDH on
 * P-256/384/521; X25519; RSASSA-PKCS1-v1_5, RSA-PSS, RSA-OAEP. Formats raw,
 * jwk, spki, pkcs8. Not supported (NotSupportedError, as a browser without
 * them answers): Ed25519, X448/Ed448, compressed EC points, multi-prime
 * RSA. */
(function () {
var g = globalThis, D = Object.defineProperty;
if (!g.crypto || typeof g.__cryptoDigest !== 'function' || g.crypto.subtle) return;
var N = { digest: g.__cryptoDigest, aes: g.__crAes, hmac: g.__crHmac,
	kdf: g.__crKdf, ec: g.__crEc, rsa: g.__crRsa };
['__cryptoDigest', '__crAes', '__crHmac', '__crKdf', '__crEc',
	'__crRsa'].forEach(function (k) { try { delete g[k]; } catch (e) {} });

function E(name, msg) { return new DOMException(msg, name); }
function NS(msg) { return E('NotSupportedError', msg); }
function IA(msg) { return E('InvalidAccessError', msg); }
function OP(msg) { return E('OperationError', msg || 'The operation failed'); }
function DE(msg) { return E('DataError', msg); }
function SE(msg) { return E('SyntaxError', msg); }

/* ---- bytes ---- */
function bytes(x, what) {
	var u, c;
	if (x instanceof ArrayBuffer) u = new Uint8Array(x);
	else if (ArrayBuffer.isView(x)) u = new Uint8Array(x.buffer, x.byteOffset, x.byteLength);
	else throw new TypeError((what || 'data') + ' must be a BufferSource');
	c = new Uint8Array(u.length);
	c.set(u);
	return c;
}
function ab(u) {
	if (u instanceof ArrayBuffer) return u;
	var c = new Uint8Array(u.length);
	c.set(u);
	return c.buffer;
}
function u8(b) { return b instanceof Uint8Array ? b : new Uint8Array(b); }
function cat() {
	var n = 0, i, o, p = 0;
	for (i = 0; i < arguments.length; i++) n += arguments[i].length;
	o = new Uint8Array(n);
	for (i = 0; i < arguments.length; i++) { o.set(arguments[i], p); p += arguments[i].length; }
	return o;
}
function eq(a, b) {
	var i, d = 0;
	if (a.length !== b.length) return false;
	for (i = 0; i < a.length; i++) d |= a[i] ^ b[i];
	return d === 0;
}
function rnd(n) {
	var u = new Uint8Array(n);
	g.crypto.getRandomValues(u);
	return u;
}
var B64 = 'ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_';
function b64u(u) {
	var s = '', i, n;
	for (i = 0; i < u.length; i += 3) {
		n = (u[i] << 16) | ((u[i + 1] || 0) << 8) | (u[i + 2] || 0);
		s += B64.charAt(n >> 18) + B64.charAt((n >> 12) & 63);
		if (i + 1 < u.length) s += B64.charAt((n >> 6) & 63);
		if (i + 2 < u.length) s += B64.charAt(n & 63);
	}
	return s;
}
function unb64u(s) {
	var o = [], i, n = 0, bits = 0, c;
	if (typeof s !== 'string') throw DE('JWK member is not a string');
	s = s.replace(/=+$/, '');
	for (i = 0; i < s.length; i++) {
		c = B64.indexOf(s.charAt(i));
		if (c < 0) {
			c = '+/'.indexOf(s.charAt(i));
			if (c < 0) throw DE('bad base64url');
			c += 62;
		}
		n = (n << 6) | c;
		bits += 6;
		if (bits >= 8) { bits -= 8; o.push((n >> bits) & 255); }
	}
	return new Uint8Array(o);
}
function strip(u) {
	var i = 0;
	while (i < u.length - 1 && u[i] === 0) i++;
	return u.subarray(i);
}
function pad(u, n) {
	if (u.length >= n) return u.subarray(u.length - n);
	var o = new Uint8Array(n);
	o.set(u, n - u.length);
	return o;
}
function utf8(s) { return new TextEncoder().encode(s); }

/* ---- DER ---- */
function derRead(u, p) {
	var tag = u[p], len = u[p + 1], hl = 2, i;
	if (p + 2 > u.length) throw DE('truncated DER');
	if (len & 0x80) {
		var n = len & 0x7f;
		if (n < 1 || n > 3) throw DE('bad DER length');
		len = 0;
		for (i = 0; i < n; i++) len = (len << 8) | u[p + 2 + i];
		hl = 2 + n;
	}
	if (p + hl + len > u.length) throw DE('truncated DER');
	return { tag: tag, v: u.subarray(p + hl, p + hl + len), end: p + hl + len };
}
function derSeq(u, tag) {
	var out = [], p = 0, x;
	while (p < u.length) {
		x = derRead(u, p);
		out.push(x);
		p = x.end;
	}
	return out;
}
function derTop(u, tag) {
	var x = derRead(u, 0);
	if (x.tag !== tag || x.end !== u.length) throw DE('bad DER structure');
	return x;
}
function derLen(n) {
	if (n < 128) return [n];
	if (n < 256) return [0x81, n];
	if (n < 65536) return [0x82, n >> 8, n & 255];
	return [0x83, n >> 16, (n >> 8) & 255, n & 255];
}
function der(tag) {
	var parts = Array.prototype.slice.call(arguments, 1), body = cat.apply(null, parts);
	return cat(new Uint8Array([tag].concat(derLen(body.length))), body);
}
function derInt(u) {
	u = strip(u);
	if (u[0] & 0x80) u = cat(new Uint8Array([0]), u);
	return der(2, u);
}
function oidEnc(s) {
	var a = s.split('.').map(Number), o = [40 * a[0] + a[1]], i, v, t;
	for (i = 2; i < a.length; i++) {
		v = a[i]; t = [v & 127];
		while ((v = Math.floor(v / 128)) > 0) t.unshift((v & 127) | 128);
		o = o.concat(t);
	}
	return der(6, new Uint8Array(o));
}
function oidDec(u) {
	var s = [Math.floor(u[0] / 40), u[0] % 40], v = 0, i;
	for (i = 1; i < u.length; i++) {
		v = v * 128 + (u[i] & 127);
		if (!(u[i] & 128)) { s.push(v); v = 0; }
	}
	return s.join('.');
}
var OID_RSA = '1.2.840.113549.1.1.1', OID_EC = '1.2.840.10045.2.1',
	OID_X25519 = '1.3.101.110';
var CURVE_OID = { 'P-256': '1.2.840.10045.3.1.7', 'P-384': '1.3.132.0.34',
	'P-521': '1.3.132.0.35' };
var CURVE_LEN = { 'P-256': 32, 'P-384': 48, 'P-521': 66, 'X25519': 32 };
function curveOf(oid) {
	for (var k in CURVE_OID) if (CURVE_OID[k] === oid) return k;
	throw NS('curve ' + oid);
}
/* bit string with no unused bits */
function bits(u) { return der(3, cat(new Uint8Array([0]), u)); }
function unbits(v) {
	if (!v.length || v[0] !== 0) throw DE('bad BIT STRING');
	return v.subarray(1);
}

/* ---- algorithms ---- */
var NAMES = ['AES-CBC', 'AES-CTR', 'AES-GCM', 'AES-KW', 'HMAC', 'PBKDF2',
	'HKDF', 'ECDSA', 'ECDH', 'X25519', 'RSASSA-PKCS1-v1_5', 'RSA-PSS',
	'RSA-OAEP', 'SHA-1', 'SHA-256', 'SHA-384', 'SHA-512'];
function canon(n, op) {
	var i, u = String(n).toUpperCase();
	for (i = 0; i < NAMES.length; i++) if (NAMES[i].toUpperCase() === u) return NAMES[i];
	throw NS('Algorithm ' + n + ' is not supported' + (op ? ' for ' + op : ''));
}
function hashName(h) {
	if (h === undefined) throw new TypeError('hash is required');
	var n = canon(typeof h === 'object' && h ? h.name : h);
	if (!/^SHA-/.test(n)) throw NS('hash ' + n);
	return n;
}
function norm(a, op) {
	if (typeof a === 'string') a = { name: a };
	if (!a || typeof a !== 'object' || a.name === undefined)
		throw new TypeError('Algorithm: name is required');
	var o = {}, k;
	for (k in a) o[k] = a[k];
	o.name = canon(a.name, op);
	if (a.hash !== undefined) o.hash = hashName(a.hash);
	return o;
}
var HLEN = { 'SHA-1': 20, 'SHA-256': 32, 'SHA-384': 48, 'SHA-512': 64 };
var HBLOCK = { 'SHA-1': 512, 'SHA-256': 512, 'SHA-384': 1024, 'SHA-512': 1024 };
var USAGES = {
	'AES-CBC': ['encrypt', 'decrypt', 'wrapKey', 'unwrapKey'],
	'AES-CTR': ['encrypt', 'decrypt', 'wrapKey', 'unwrapKey'],
	'AES-GCM': ['encrypt', 'decrypt', 'wrapKey', 'unwrapKey'],
	'AES-KW': ['wrapKey', 'unwrapKey'],
	'HMAC': ['sign', 'verify'],
	'PBKDF2': ['deriveKey', 'deriveBits'],
	'HKDF': ['deriveKey', 'deriveBits']
};
var PAIR = {	/* [public usages, private usages] */
	'ECDSA': [['verify'], ['sign']],
	'ECDH': [[], ['deriveKey', 'deriveBits']],
	'X25519': [[], ['deriveKey', 'deriveBits']],
	'RSASSA-PKCS1-v1_5': [['verify'], ['sign']],
	'RSA-PSS': [['verify'], ['sign']],
	'RSA-OAEP': [['encrypt', 'wrapKey'], ['decrypt', 'unwrapKey']]
};
function usageList(u) {
	if (!u || typeof u[Symbol.iterator] !== 'function') throw new TypeError('usages must be a sequence');
	var a = [], all = ['encrypt', 'decrypt', 'sign', 'verify', 'deriveKey',
		'deriveBits', 'wrapKey', 'unwrapKey'], i, x;
	u = Array.from(u);
	for (i = 0; i < u.length; i++) {
		x = String(u[i]);
		if (all.indexOf(x) < 0) throw new TypeError('bad key usage ' + x);
		if (a.indexOf(x) < 0) a.push(x);
	}
	return a;
}
function allowed(us, ok) {
	for (var i = 0; i < us.length; i++)
		if (ok.indexOf(us[i]) < 0) throw SE('usage ' + us[i] + ' is not allowed for this key');
	return us;
}

/* ---- CryptoKey ---- */
var SLOT = new WeakMap();
function CryptoKey() { throw new TypeError('Illegal constructor'); }
function mkKey(type, ext, alg, usages, data) {
	var k = Object.create(CryptoKey.prototype);
	SLOT.set(k, { type: type, ext: !!ext, alg: alg, usages: usages, d: data });
	return k;
}
function slot(k) {
	var s = k && SLOT.get(k);
	if (!s) throw new TypeError('not a CryptoKey');
	return s;
}
function pubAlg(a) {
	var o = {}, k;
	for (k in a) o[k] = a[k];
	if (o.hash) o.hash = { name: o.hash };
	if (o.publicExponent) o.publicExponent = new Uint8Array(o.publicExponent);
	return o;
}
D(CryptoKey.prototype, 'type', { configurable: true, enumerable: true, get: function () { return slot(this).type; } });
D(CryptoKey.prototype, 'extractable', { configurable: true, enumerable: true, get: function () { return slot(this).ext; } });
D(CryptoKey.prototype, 'algorithm', { configurable: true, enumerable: true, get: function () {
	var s = slot(this);
	if (!s.algObj) s.algObj = pubAlg(s.alg);
	return s.algObj;
} });
D(CryptoKey.prototype, 'usages', { configurable: true, enumerable: true, get: function () {
	var s = slot(this);
	if (!s.usObj) s.usObj = s.usages.slice();
	return s.usObj;
} });
D(CryptoKey.prototype, Symbol.toStringTag, { value: 'CryptoKey', configurable: true });
function use(k, usage, name) {
	var s = slot(k);
	if (name && s.alg.name !== name) throw IA('key algorithm ' + s.alg.name + ' does not match ' + name);
	if (s.usages.indexOf(usage) < 0) throw IA('key usage does not permit ' + usage);
	return s;
}
function pair(pub, priv) { return { publicKey: pub, privateKey: priv }; }

/* ---- key creation ---- */
function secretKey(alg, raw, ext, us) {
	var a = { name: alg.name }, L = raw.length * 8;
	if (/^AES/.test(alg.name)) {
		if (L !== 128 && L !== 192 && L !== 256) throw DE('AES key length ' + L);
		a.length = L;
	} else if (alg.name === 'HMAC') {
		if (!alg.hash) throw new TypeError('HMAC needs a hash');
		if (!raw.length) throw DE('empty HMAC key');
		a.hash = alg.hash;
		a.length = alg.length !== undefined ? alg.length >>> 0 : L;
		if (a.length > L || a.length <= L - 8) throw DE('HMAC length');
	} else if (alg.name === 'PBKDF2' || alg.name === 'HKDF') {
		if (ext) throw SE(alg.name + ' keys are not extractable');
	} else {
		throw NS(alg.name + ' raw');
	}
	allowed(us, USAGES[alg.name]);
	if (!us.length) throw SE('a secret key needs usages');
	return mkKey('secret', ext, a, us, { raw: raw });
}
function ecAlg(alg) {
	if (alg.name === 'X25519') return { name: 'X25519' };
	var c = alg.namedCurve;
	if (!CURVE_OID[c]) throw NS('curve ' + c);
	return { name: alg.name, namedCurve: c };
}
function ecKey(alg, type, d, ext, us) {
	var a = ecAlg(alg), crv = a.namedCurve || 'X25519', u = PAIR[a.name][type === 'public' ? 0 : 1];
	if (type === 'public') {
		if (crv !== 'X25519' && (d.pub.length !== 2 * CURVE_LEN[crv] + 1 || d.pub[0] !== 4))
			throw DE('EC public point (only uncompressed points are supported)');
		if (crv !== 'X25519' && !N.ec('check', crv, ab(d.pub))) throw DE('point not on the curve');
		if (crv === 'X25519' && d.pub.length !== 32) throw DE('X25519 key length');
	}
	allowed(us, u);
	if (type === 'private' && !us.length) throw SE('a private key needs usages');
	return mkKey(type, ext, a, us, d);
}
function rsaAlg(alg, d) {
	var bitsN = strip(d.n).length * 8, top = strip(d.n)[0];
	while (bitsN > 0 && !(top & 0x80)) { top = (top << 1) & 255; bitsN--; }
	if (!alg.hash) throw new TypeError(alg.name + ' needs a hash');
	return { name: alg.name, modulusLength: bitsN, publicExponent: strip(d.e), hash: alg.hash };
}
function rsaKey(alg, type, d, ext, us) {
	if (!PAIR[alg.name] || !/^RSA/.test(alg.name)) throw NS(alg.name);
	allowed(us, PAIR[alg.name][type === 'public' ? 0 : 1]);
	if (type === 'private' && !us.length) throw SE('a private key needs usages');
	return mkKey(type, ext, rsaAlg(alg, d), us, d);
}
var RSA_PARTS = ['n', 'e', 'd', 'p', 'q', 'dp', 'dq', 'qi'];
function comps(d) { return RSA_PARTS.map(function (k) { return ab(d[k]); }); }

/* ---- import ---- */
function importRaw(alg, u, ext, us) {
	if (alg.name === 'ECDSA' || alg.name === 'ECDH' || alg.name === 'X25519')
		return ecKey(alg, 'public', { pub: u }, ext, us);
	return secretKey(alg, u, ext, us);
}
function jwkAlg(alg, s) {
	var h = s.hash ? s.hash.replace('SHA-', '') : '';
	switch (alg.name || s.name) {
	case 'AES-CBC': return 'A' + s.length + 'CBC';
	case 'AES-CTR': return 'A' + s.length + 'CTR';
	case 'AES-GCM': return 'A' + s.length + 'GCM';
	case 'AES-KW': return 'A' + s.length + 'KW';
	case 'HMAC': return 'HS' + h;
	case 'RSASSA-PKCS1-v1_5': return 'RS' + h;
	case 'RSA-PSS': return 'PS' + h;
	case 'RSA-OAEP': return h === '1' ? 'RSA-OAEP' : 'RSA-OAEP-' + h;
	}
	return undefined;
}
function importJwk(alg, j, ext, us) {
	var d;
	if (!j || typeof j !== 'object') throw new TypeError('jwk must be an object');
	if (j.ext === false && ext) throw DE('JWK is not extractable');
	if (j.key_ops) {
		var ops = Array.from(j.key_ops);
		us.forEach(function (x) { if (ops.indexOf(x) < 0) throw DE('JWK key_ops does not allow ' + x); });
	}
	if (j.kty === 'oct') {
		if (!USAGES[alg.name]) throw DE('kty oct for ' + alg.name);
		return secretKey(alg, unb64u(j.k), ext, us);
	}
	if (j.kty === 'EC') {
		if (alg.name !== 'ECDSA' && alg.name !== 'ECDH') throw DE('kty EC for ' + alg.name);
		if (j.crv !== alg.namedCurve) throw DE('JWK crv does not match');
		var L = CURVE_LEN[j.crv];
		if (!L) throw NS('curve ' + j.crv);
		d = { pub: cat(new Uint8Array([4]), pad(unb64u(j.x), L), pad(unb64u(j.y), L)) };
		if (j.d !== undefined) {
			d.priv = pad(unb64u(j.d), L);
			if (!eq(u8(N.ec('pub', j.crv, ab(d.priv)) || new ArrayBuffer(0)), d.pub))
				throw DE('JWK d does not match x and y');
			return ecKey(alg, 'private', d, ext, us);
		}
		return ecKey(alg, 'public', d, ext, us);
	}
	if (j.kty === 'OKP') {
		if (alg.name !== 'X25519' || j.crv !== 'X25519') throw NS('OKP curve ' + j.crv);
		d = { pub: unb64u(j.x) };
		if (j.d !== undefined) {
			d.priv = unb64u(j.d);
			return ecKey(alg, 'private', d, ext, us);
		}
		return ecKey(alg, 'public', d, ext, us);
	}
	if (j.kty === 'RSA') {
		if (!/^RSA/.test(alg.name)) throw DE('kty RSA for ' + alg.name);
		d = { n: unb64u(j.n), e: unb64u(j.e) };
		if (j.d !== undefined) {
			if (j.p === undefined || j.oth) throw NS('RSA private keys need p and q (no multi-prime keys)');
			RSA_PARTS.slice(2).forEach(function (k) { d[k] = unb64u(j[k]); });
			return rsaKey(alg, 'private', d, ext, us);
		}
		return rsaKey(alg, 'public', d, ext, us);
	}
	throw DE('JWK kty ' + j.kty);
}
function importSpki(alg, u, ext, us) {
	var top = derTop(u, 0x30), s = derSeq(top.v), ai, oid, key;
	if (s.length !== 2 || s[0].tag !== 0x30 || s[1].tag !== 3) throw DE('bad SPKI');
	ai = derSeq(s[0].v);
	oid = oidDec(ai[0].v);
	key = unbits(s[1].v);
	if (oid === OID_RSA) {
		var r = derSeq(derTop(key, 0x30).v);
		return rsaKey(alg, 'public', { n: strip(r[0].v), e: strip(r[1].v) }, ext, us);
	}
	if (oid === OID_EC) {
		if (alg.name !== 'ECDSA' && alg.name !== 'ECDH') throw DE('EC key for ' + alg.name);
		if (curveOf(oidDec(ai[1].v)) !== alg.namedCurve) throw DE('curve does not match');
		return ecKey(alg, 'public', { pub: key }, ext, us);
	}
	if (oid === OID_X25519) {
		if (alg.name !== 'X25519') throw DE('X25519 key for ' + alg.name);
		return ecKey(alg, 'public', { pub: key }, ext, us);
	}
	throw NS('SPKI algorithm ' + oid);
}
function importPkcs8(alg, u, ext, us) {
	var top = derTop(u, 0x30), s = derSeq(top.v), ai, oid, key;
	if (s.length < 3 || s[1].tag !== 0x30 || s[2].tag !== 4) throw DE('bad PKCS#8');
	ai = derSeq(s[1].v);
	oid = oidDec(ai[0].v);
	key = s[2].v;
	if (oid === OID_RSA) {
		var r = derSeq(derTop(key, 0x30).v), d = {}, i;
		if (r.length < 9) throw DE('bad RSAPrivateKey');
		for (i = 0; i < 8; i++) d[RSA_PARTS[i]] = strip(r[i + 1].v);
		return rsaKey(alg, 'private', d, ext, us);
	}
	if (oid === OID_EC) {
		if (alg.name !== 'ECDSA' && alg.name !== 'ECDH') throw DE('EC key for ' + alg.name);
		var crv = curveOf(oidDec(ai[1].v)), e = derSeq(derTop(key, 0x30).v), pub = null;
		if (crv !== alg.namedCurve) throw DE('curve does not match');
		e.forEach(function (x) { if (x.tag === 0xa1) pub = unbits(derRead(x.v, 0).v); });
		var priv = pad(e[1].v, CURVE_LEN[crv]);
		if (!pub) pub = u8(N.ec('pub', crv, ab(priv)));
		return ecKey(alg, 'private', { priv: priv, pub: pub }, ext, us);
	}
	if (oid === OID_X25519) {
		if (alg.name !== 'X25519') throw DE('X25519 key for ' + alg.name);
		var k = derTop(key, 4).v;
		return ecKey(alg, 'private', { priv: k, pub: u8(N.ec('pub', 'X25519', ab(k))) }, ext, us);
	}
	throw NS('PKCS#8 algorithm ' + oid);
}
function doImport(format, data, alg, ext, us) {
	alg = norm(alg, 'importKey');
	us = usageList(us);
	switch (format) {
	case 'raw': return importRaw(alg, bytes(data, 'keyData'), ext, us);
	case 'jwk': return importJwk(alg, data, ext, us);
	case 'spki': return importSpki(alg, bytes(data, 'keyData'), ext, us);
	case 'pkcs8': return importPkcs8(alg, bytes(data, 'keyData'), ext, us);
	}
	throw new TypeError('bad key format ' + format);
}

/* ---- export ---- */
function doExport(format, key) {
	var s = slot(key), a = s.alg, d = s.d, j;
	if (!s.ext) throw IA('key is not extractable');
	var ec = a.name === 'ECDSA' || a.name === 'ECDH', x = a.name === 'X25519', rsa = /^RSA/.test(a.name);
	switch (format) {
	case 'raw':
		if (s.type === 'secret') return ab(d.raw);
		if ((ec || x) && s.type === 'public') return ab(d.pub);
		throw IA('raw export of this key');
	case 'jwk':
		j = {};
		if (s.type === 'secret') {
			j.kty = 'oct';
			j.k = b64u(d.raw);
		} else if (ec) {
			var L = CURVE_LEN[a.namedCurve];
			j.kty = 'EC'; j.crv = a.namedCurve;
			j.x = b64u(d.pub.subarray(1, 1 + L));
			j.y = b64u(d.pub.subarray(1 + L));
			if (s.type === 'private') j.d = b64u(d.priv);
		} else if (x) {
			j.kty = 'OKP'; j.crv = 'X25519'; j.x = b64u(d.pub);
			if (s.type === 'private') j.d = b64u(d.priv);
		} else if (rsa) {
			j.kty = 'RSA';
			j.n = b64u(strip(d.n)); j.e = b64u(strip(d.e));
			if (s.type === 'private') RSA_PARTS.slice(2).forEach(function (k) { j[k] = b64u(strip(d[k])); });
		}
		var al = jwkAlg(a, a);
		if (al) j.alg = al;
		j.key_ops = s.usages.slice();
		j.ext = s.ext;
		return j;
	case 'spki':
		if (s.type !== 'public') throw IA('spki needs a public key');
		if (rsa) return ab(der(0x30, der(0x30, oidEnc(OID_RSA), der(5)),
			bits(der(0x30, derInt(d.n), derInt(d.e)))));
		if (ec) return ab(der(0x30, der(0x30, oidEnc(OID_EC), oidEnc(CURVE_OID[a.namedCurve])),
			bits(d.pub)));
		if (x) return ab(der(0x30, der(0x30, oidEnc(OID_X25519)), bits(d.pub)));
		break;
	case 'pkcs8':
		if (s.type !== 'private') throw IA('pkcs8 needs a private key');
		if (rsa) return ab(der(0x30, derInt(new Uint8Array([0])),
			der(0x30, oidEnc(OID_RSA), der(5)),
			der(4, der.apply(null, [0x30, derInt(new Uint8Array([0]))].concat(
				RSA_PARTS.map(function (k) { return derInt(d[k]); }))))));
		if (ec) return ab(der(0x30, derInt(new Uint8Array([0])),
			der(0x30, oidEnc(OID_EC), oidEnc(CURVE_OID[a.namedCurve])),
			der(4, der(0x30, derInt(new Uint8Array([1])), der(4, d.priv),
				der(0xa1, bits(d.pub))))));
		if (x) return ab(der(0x30, derInt(new Uint8Array([0])),
			der(0x30, oidEnc(OID_X25519)), der(4, der(4, d.priv))));
		break;
	default:
		throw new TypeError('bad key format ' + format);
	}
	throw NS(format + ' export of ' + a.name);
}

/* ---- AES-KW (RFC 3394) over single AES blocks ---- */
var KWIV = [0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6, 0xa6];
function kwWrap(k, p) {
	var n = p.length / 8, A = new Uint8Array(KWIV), R = [], i, j, b, t, q;
	if (p.length % 8 || n < 2) throw OP('AES-KW data must be a multiple of 8 bytes, at least 16');
	for (i = 0; i < n; i++) R.push(p.subarray(i * 8, i * 8 + 8));
	for (j = 0; j < 6; j++) for (i = 0; i < n; i++) {
		b = u8(N.aes('ecb-enc', ab(k), null, ab(cat(A, R[i]))));
		t = n * j + i + 1;
		A = b.slice(0, 8);
		for (q = 7; q >= 0 && t; q--) { A[q] ^= t & 255; t = Math.floor(t / 256); }
		R[i] = b.slice(8);
	}
	return cat.apply(null, [A].concat(R));
}
function kwUnwrap(k, c) {
	var n = c.length / 8 - 1, A = c.slice(0, 8), R = [], i, j, b, t, q;
	if (c.length % 8 || n < 2) throw OP('bad AES-KW data');
	for (i = 0; i < n; i++) R.push(c.slice(8 + i * 8, 16 + i * 8));
	for (j = 5; j >= 0; j--) for (i = n - 1; i >= 0; i--) {
		t = n * j + i + 1;
		for (q = 7; q >= 0 && t; q--) { A[q] ^= t & 255; t = Math.floor(t / 256); }
		b = u8(N.aes('ecb-dec', ab(k), null, ab(cat(A, R[i]))));
		A = b.slice(0, 8);
		R[i] = b.slice(8);
	}
	if (!eq(A, new Uint8Array(KWIV))) throw OP('AES-KW integrity check failed');
	return cat.apply(null, R);
}

/* ---- operations ---- */
function encrypt(alg, key, data, dec) {
	alg = norm(alg, dec ? 'decrypt' : 'encrypt');
	var s = use(key, dec ? 'decrypt' : 'encrypt', alg.name), r;
	return cipher(alg, s, bytes(data), dec);
}
function cipher(alg, s, data, dec) {
	var r, raw = s.d.raw;
	switch (alg.name) {
	case 'AES-CBC':
		var iv = bytes(alg.iv, 'iv');
		if (iv.length !== 16) throw OP('AES-CBC iv must be 16 bytes');
		if (!dec) {
			var pl = 16 - data.length % 16, p = new Uint8Array(data.length + pl);
			p.set(data);
			p.fill(pl, data.length);
			return N.aes('cbc-enc', ab(raw), ab(iv), ab(p));
		}
		if (!data.length || data.length % 16) throw OP('AES-CBC data length');
		r = u8(N.aes('cbc-dec', ab(raw), ab(iv), ab(data)));
		var n = r[r.length - 1], i;
		if (n < 1 || n > 16) throw OP('bad padding');
		for (i = r.length - n; i < r.length; i++) if (r[i] !== n) throw OP('bad padding');
		return ab(r.slice(0, r.length - n));
	case 'AES-CTR':
		var c = bytes(alg.counter, 'counter'), L = alg.length >>> 0;
		if (c.length !== 16 || L < 1 || L > 128) throw OP('AES-CTR counter/length');
		return N.aes('ctr', ab(raw), ab(c), ab(data), L);
	case 'AES-GCM':
		var gv = bytes(alg.iv, 'iv'), aad = alg.additionalData !== undefined ?
			bytes(alg.additionalData) : new Uint8Array(0),
			tl = alg.tagLength === undefined ? 128 : alg.tagLength >>> 0;
		if ([32, 64, 96, 104, 112, 120, 128].indexOf(tl) < 0) throw OP('AES-GCM tagLength');
		if (!gv.length) throw OP('AES-GCM iv');
		r = N.aes(dec ? 'gcm-dec' : 'gcm-enc', ab(raw), ab(gv), ab(data), ab(aad), tl / 8);
		if (r === null) throw OP(dec ? 'AES-GCM authentication failed' : 'AES-GCM');
		return r;
	case 'RSA-OAEP':
		var lb = alg.label !== undefined ? bytes(alg.label) : new Uint8Array(0);
		if (dec) {
			if (s.type !== 'private') throw IA('decrypt needs the private key');
			r = N.rsa('oaep-dec', s.alg.hash, comps(s.d), ab(data), ab(lb));
		} else {
			if (s.type !== 'public') throw IA('encrypt needs the public key');
			r = N.rsa('oaep-enc', s.alg.hash, ab(s.d.n), ab(s.d.e), ab(data), ab(lb));
		}
		if (r === null) throw OP('RSA-OAEP');
		return r;
	}
	throw NS(alg.name + (dec ? ' decrypt' : ' encrypt'));
}
function sign(alg, key, data, sig) {
	var verify = sig !== undefined;
	alg = norm(alg, verify ? 'verify' : 'sign');
	var s = use(key, verify ? 'verify' : 'sign', alg.name), d = bytes(data), r;
	if (verify) sig = bytes(sig, 'signature');
	switch (alg.name) {
	case 'HMAC':
		r = u8(N.hmac(s.alg.hash, ab(s.d.raw), ab(d)));
		return verify ? eq(r, sig) : ab(r);
	case 'ECDSA':
		var h = alg.hash;
		if (!h) throw new TypeError('ECDSA needs a hash');
		if (verify) {
			if (sig.length !== 2 * CURVE_LEN[s.alg.namedCurve]) return false;
			return N.ec('verify', s.alg.namedCurve, h, ab(s.d.pub), ab(d), ab(sig)) === true;
		}
		r = N.ec('sign', s.alg.namedCurve, h, ab(s.d.priv), ab(d));
		if (r === null) throw OP('ECDSA sign');
		return r;
	case 'RSASSA-PKCS1-v1_5':
		if (verify) return N.rsa('verify-pkcs1', s.alg.hash, ab(s.d.n), ab(s.d.e), ab(d), ab(sig)) === true;
		r = N.rsa('sign-pkcs1', s.alg.hash, comps(s.d), ab(d));
		if (r === null) throw OP('RSA sign');
		return r;
	case 'RSA-PSS':
		var sl = alg.saltLength >>> 0;
		if (alg.saltLength === undefined) throw new TypeError('RSA-PSS needs saltLength');
		if (verify) return N.rsa('verify-pss', s.alg.hash, ab(s.d.n), ab(s.d.e), ab(d), ab(sig), sl) === true;
		r = N.rsa('sign-pss', s.alg.hash, comps(s.d), ab(d), sl);
		if (r === null) throw OP('RSA-PSS sign (salt too long for the key?)');
		return r;
	}
	throw NS(alg.name + (verify ? ' verify' : ' sign'));
}
function generate(alg, ext, us) {
	alg = norm(alg, 'generateKey');
	us = usageList(us);
	var n = alg.name;
	if (/^AES/.test(n)) {
		var L = alg.length >>> 0;
		if (L !== 128 && L !== 192 && L !== 256) throw OP('AES length must be 128, 192 or 256');
		return secretKey(alg, rnd(L / 8), ext, us);
	}
	if (n === 'HMAC') {
		if (!alg.hash) throw new TypeError('HMAC needs a hash');
		var hl = alg.length !== undefined ? alg.length >>> 0 : HBLOCK[alg.hash];
		if (!hl) throw OP('HMAC length');
		var k = rnd(Math.ceil(hl / 8));
		if (hl % 8) k[k.length - 1] &= (0xff << (8 - hl % 8)) & 255;
		return secretKey({ name: 'HMAC', hash: alg.hash, length: hl }, k, ext, us);
	}
	if (n === 'ECDSA' || n === 'ECDH' || n === 'X25519') {
		var a = ecAlg(alg), crv = a.namedCurve || 'X25519', kp = N.ec('gen', crv), pu, pr;
		if (!kp) throw OP('EC key generation');
		var both = PAIR[n][0].concat(PAIR[n][1]);
		allowed(us, both);
		pu = us.filter(function (x) { return PAIR[n][0].indexOf(x) >= 0; });
		pr = us.filter(function (x) { return PAIR[n][1].indexOf(x) >= 0; });
		if (!pr.length) throw SE('the private key needs usages');
		var d = { priv: u8(kp[0]), pub: u8(kp[1]) };
		return pair(mkKey('public', true, a, pu, { pub: d.pub }),
			mkKey('private', ext, a, pr, d));
	}
	if (PAIR[n] && /^RSA/.test(n)) {
		var bitsN = alg.modulusLength >>> 0, e = bytes(alg.publicExponent, 'publicExponent');
		if (bitsN < 512 || bitsN > 4096 || bitsN % 8) throw OP('modulusLength ' + bitsN);
		var c = N.rsa('gen', bitsN, ab(strip(e)));
		if (!c) throw OP('RSA key generation (publicExponent must be odd and at most 32 bits)');
		var rd = {};
		RSA_PARTS.forEach(function (k2, i) { rd[k2] = u8(c[i]); });
		var allR = PAIR[n][0].concat(PAIR[n][1]);
		allowed(us, allR);
		var pub2 = us.filter(function (x) { return PAIR[n][0].indexOf(x) >= 0; }),
			pri2 = us.filter(function (x) { return PAIR[n][1].indexOf(x) >= 0; });
		if (!pri2.length) throw SE('the private key needs usages');
		var ra = rsaAlg(alg, rd);
		return pair(mkKey('public', true, ra, pub2, { n: rd.n, e: rd.e }),
			mkKey('private', ext, ra, pri2, rd));
	}
	throw NS(n + ' generateKey');
}
function derive(alg, key, length, usage) {
	alg = norm(alg, usage);
	var s = use(key, usage, alg.name), r;
	switch (alg.name) {
	case 'ECDH':
	case 'X25519':
		var pk = alg['public'], ps;
		if (!pk) throw new TypeError(alg.name + ' needs a public key');
		ps = slot(pk);
		if (ps.type !== 'public' || ps.alg.name !== alg.name ||
				ps.alg.namedCurve !== s.alg.namedCurve)
			throw IA('public key does not match');
		r = N.ec('dh', s.alg.namedCurve || 'X25519', ab(s.d.priv), ab(ps.d.pub));
		if (r === null) throw OP(alg.name);
		r = u8(r);
		if (alg.name === 'X25519' && eq(r, new Uint8Array(32))) throw OP('X25519 small-order point');
		if (length === null || length === undefined) return ab(r);
		length = length >>> 0;
		if (length > r.length * 8) throw OP('length too long');
		var out = r.slice(0, Math.ceil(length / 8));
		if (length % 8) out[out.length - 1] &= (0xff << (8 - length % 8)) & 255;
		return ab(out);
	case 'HKDF':
	case 'PBKDF2':
		if (length === null || length === undefined || length % 8) throw OP('length must be a multiple of 8');
		if (!alg.hash) throw new TypeError(alg.name + ' needs a hash');
		if (length === 0) return new ArrayBuffer(0);
		if (alg.name === 'HKDF')
			r = N.kdf('hkdf', alg.hash, ab(s.d.raw), ab(bytes(alg.salt, 'salt')),
				ab(bytes(alg.info, 'info')), length / 8);
		else {
			if (!(alg.iterations >>> 0)) throw OP('PBKDF2 iterations');
			r = N.kdf('pbkdf2', alg.hash, ab(s.d.raw), ab(bytes(alg.salt, 'salt')),
				alg.iterations >>> 0, length / 8);
		}
		if (r === null) throw OP(alg.name);
		return r;
	}
	throw NS(alg.name + ' ' + usage);
}
function keyLength(a) {
	a = norm(a, 'deriveKey');
	if (/^AES/.test(a.name)) {
		var L = a.length >>> 0;
		if (L !== 128 && L !== 192 && L !== 256) throw OP('AES length');
		return L;
	}
	if (a.name === 'HMAC') {
		if (!a.hash) throw new TypeError('HMAC needs a hash');
		return a.length !== undefined ? a.length >>> 0 : HBLOCK[a.hash];
	}
	if (a.name === 'HKDF' || a.name === 'PBKDF2') return null;
	throw NS(a.name + ' as a derived key');
}

/* ---- SubtleCrypto ---- */
function SubtleCrypto() { throw new TypeError('Illegal constructor'); }
var SP = SubtleCrypto.prototype;
function later(f) {
	return new Promise(function (res) { res(f()); });
}
function m(name, f) { D(SP, name, { value: f, writable: true, configurable: true, enumerable: true }); }
m('digest', function (alg, data) {
	return later(function () {
		var a = norm(alg, 'digest'), out;
		if (!/^SHA-/.test(a.name)) throw NS('digest ' + a.name);
		out = N.digest(a.name, ab(bytes(data)));
		if (out === null) throw NS('digest ' + a.name);
		return out;
	});
});
m('encrypt', function (a, k, d) { return later(function () { return encrypt(a, k, d, false); }); });
m('decrypt', function (a, k, d) { return later(function () { return encrypt(a, k, d, true); }); });
m('sign', function (a, k, d) { return later(function () { return sign(a, k, d); }); });
m('verify', function (a, k, s, d) {
	return later(function () { return sign(a, k, d, s === undefined ? new Uint8Array(0) : s); });
});
m('generateKey', function (a, e, u) { return later(function () { return generate(a, e, u); }); });
m('importKey', function (f, d, a, e, u) { return later(function () { return doImport(f, d, a, e, u); }); });
m('exportKey', function (f, k) { return later(function () { return doExport(f, k); }); });
m('deriveBits', function (a, k, l) {
	return later(function () { return derive(a, k, l, 'deriveBits'); });
});
m('deriveKey', function (a, k, da, e, u) {
	return later(function () {
		var L = keyLength(da), bitsR = derive(a, k, L, 'deriveKey');
		return doImport('raw', bitsR, da, e, u);
	});
});
m('wrapKey', function (f, key, wk, wa) {
	return later(function () {
		var a = norm(wa, 'wrapKey'), s = use(wk, 'wrapKey', a.name), x = doExport(f, key), data;
		data = f === 'jwk' ? utf8(JSON.stringify(x)) : u8(x);
		if (a.name === 'AES-KW') return ab(kwWrap(s.d.raw, data));
		return cipher(a, s, data, false);
	});
});
m('unwrapKey', function (f, w, uk, ua, ka, e, u) {
	return later(function () {
		var a = norm(ua, 'unwrapKey'), s = use(uk, 'unwrapKey', a.name), data;
		data = a.name === 'AES-KW' ? kwUnwrap(s.d.raw, bytes(w)) : u8(cipher(a, s, bytes(w), true));
		if (f === 'jwk') {
			try { data = JSON.parse(new TextDecoder().decode(data)); }
			catch (x) { throw DE('unwrapped JWK is not JSON'); }
		}
		return doImport(f, data, ka, e, u);
	});
});
D(SP, Symbol.toStringTag, { value: 'SubtleCrypto', configurable: true });
var S = Object.create(SP);
D(g, 'SubtleCrypto', { value: SubtleCrypto, writable: true, configurable: true });
D(g, 'CryptoKey', { value: CryptoKey, writable: true, configurable: true });
D(g.crypto, 'subtle', { value: S, enumerable: true, configurable: true });
if (!g.Crypto) {
	var Crypto = function Crypto() { throw new TypeError('Illegal constructor'); };
	if (Object.getPrototypeOf(g.crypto) === Object.prototype)
		Object.setPrototypeOf(g.crypto, Crypto.prototype);
	else Crypto.prototype = Object.getPrototypeOf(g.crypto);
	D(Crypto.prototype, Symbol.toStringTag, { value: 'Crypto', configurable: true });
	D(g, 'Crypto', { value: Crypto, writable: true, configurable: true });
}
})();
