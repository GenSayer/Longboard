/*
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * WebCrypto primitives for crypto.subtle (legacy-Windows port, JS phase
 * batch 2), on BearSSL: AES (CBC, CTR, GCM, ECB for AES-KW), HMAC, HKDF,
 * PBKDF2, EC (P-256/384/521 ECDSA and ECDH, X25519) and RSA (PKCS#1 v1.5
 * and PSS signatures, OAEP, key generation). Key handling, formats and
 * errors are in html5_dom.js; these take and return ArrayBuffers and
 * return null when the operation fails.
 *
 * Included at the end of longboard_qjs.c (nmake doesn't see changes here:
 * delete macsurf_qjs.obj after editing).
 */

#include "bearssl.h"

#define CR_MAXBUF 1024	/* RSA up to 8192 bits; EC points and scalars */

static uint8_t *cr_buf(JSContext *ctx, JSValueConst v, size_t *len)
{
	uint8_t *p;

	*len = 0;
	if (!JS_IsObject(v))
		return NULL;
	p = JS_GetArrayBuffer(ctx, len, v);
	if (p == NULL) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		*len = 0;
	}
	return p;
}

static const br_hash_class *cr_hash(JSContext *ctx, JSValueConst v,
		const unsigned char **oid)
{
	const char *n = JS_ToCString(ctx, v);
	const br_hash_class *h = NULL;
	const unsigned char *o = NULL;

	if (n == NULL) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return NULL;
	}
	if (strcmp(n, "SHA-1") == 0) {
		h = &br_sha1_vtable; o = BR_HASH_OID_SHA1;
	} else if (strcmp(n, "SHA-256") == 0) {
		h = &br_sha256_vtable; o = BR_HASH_OID_SHA256;
	} else if (strcmp(n, "SHA-384") == 0) {
		h = &br_sha384_vtable; o = BR_HASH_OID_SHA384;
	} else if (strcmp(n, "SHA-512") == 0) {
		h = &br_sha512_vtable; o = BR_HASH_OID_SHA512;
	}
	JS_FreeCString(ctx, n);
	if (oid != NULL)
		*oid = o;
	return h;
}

static size_t cr_hash_len(const br_hash_class *h)
{
	return (size_t) ((h->desc >> BR_HASHDESC_OUT_OFF) & BR_HASHDESC_OUT_MASK);
}

static size_t cr_digest(const br_hash_class *h, const void *d, size_t n,
		unsigned char *out)
{
	br_hash_compat_context hc;

	h->init(&hc.vtable);
	if (n > 0)
		h->update(&hc.vtable, d, n);
	h->out(&hc.vtable, out);
	return cr_hash_len(h);
}

static void cr_drbg(br_hmac_drbg_context *rng)
{
	unsigned char seed[48];

	OSTLS_RandomBytes(seed, (unsigned long) sizeof seed);
	br_hmac_drbg_init(rng, &br_sha256_vtable, seed, sizeof seed);
}

static int cr_str_is(JSContext *ctx, JSValueConst v, const char *s)
{
	const char *n = JS_ToCString(ctx, v);
	int r;

	if (n == NULL) {
		JS_FreeValue(ctx, JS_GetException(ctx));
		return 0;
	}
	r = strcmp(n, s) == 0;
	JS_FreeCString(ctx, n);
	return r;
}

/* ---- AES ----
 * __crAes(mode, key, iv, data, a, b)
 *   'cbc-enc' 'cbc-dec': iv 16 bytes, data a multiple of 16 (JS pads)
 *   'ecb-enc' 'ecb-dec': data a multiple of 16
 *   'ctr': iv the 16-byte counter block, a the counter length in bits
 *   'gcm-enc': a the AAD, b the tag length in bytes; result ct || tag
 *   'gcm-dec': data ct || tag; null if the tag doesn't match */
static void cr_ctr_inc(unsigned char *c, int bits)
{
	int i, n;
	unsigned v, carry = 1;

	for (i = 15; i >= 0 && carry && bits > 0; i--) {
		n = bits >= 8 ? 8 : bits;
		v = (unsigned) c[i] + carry;
		carry = (v >> n) & 1;
		if (n == 8) {
			c[i] = (unsigned char) v;
		} else {
			unsigned m = (1u << n) - 1;
			c[i] = (unsigned char) ((c[i] & ~m) | (v & m));
		}
		bits -= n;
	}
}

static JSValue qjs_cr_aes(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	size_t klen, ivlen, dlen, alen, i;
	uint8_t *key, *iv, *data, *aad;
	unsigned char *out = NULL;
	JSValue r = JS_NULL;
	int32_t a = 0, b = 0;

	(void) this_val;
	if (argc < 4)
		return JS_NULL;
	key = cr_buf(ctx, argv[1], &klen);
	iv = cr_buf(ctx, argv[2], &ivlen);
	data = cr_buf(ctx, argv[3], &dlen);
	if (key == NULL || (klen != 16 && klen != 24 && klen != 32))
		return JS_NULL;
	if (data == NULL)
		dlen = 0;
	out = js_malloc(ctx, dlen + 16 + 1);
	if (out == NULL)
		return JS_EXCEPTION;
	if (dlen > 0)
		memcpy(out, data, dlen);

	if (cr_str_is(ctx, argv[0], "cbc-enc") || cr_str_is(ctx, argv[0], "cbc-dec")) {
		unsigned char ivb[16];
		if (iv == NULL || ivlen != 16 || (dlen & 15) != 0)
			goto done;
		memcpy(ivb, iv, 16);
		if (cr_str_is(ctx, argv[0], "cbc-enc")) {
			br_aes_big_cbcenc_keys k;
			br_aes_big_cbcenc_init(&k, key, klen);
			br_aes_big_cbcenc_run(&k, ivb, out, dlen);
		} else {
			br_aes_big_cbcdec_keys k;
			br_aes_big_cbcdec_init(&k, key, klen);
			br_aes_big_cbcdec_run(&k, ivb, out, dlen);
		}
		r = JS_NewArrayBufferCopy(ctx, out, dlen);
	} else if (cr_str_is(ctx, argv[0], "ecb-enc") || cr_str_is(ctx, argv[0], "ecb-dec")) {
		unsigned char zero[16];
		int enc = cr_str_is(ctx, argv[0], "ecb-enc");
		br_aes_big_cbcenc_keys ke;
		br_aes_big_cbcdec_keys kd;
		if ((dlen & 15) != 0)
			goto done;
		if (enc)
			br_aes_big_cbcenc_init(&ke, key, klen);
		else
			br_aes_big_cbcdec_init(&kd, key, klen);
		for (i = 0; i < dlen; i += 16) {
			memset(zero, 0, 16);
			if (enc)
				br_aes_big_cbcenc_run(&ke, zero, out + i, 16);
			else
				br_aes_big_cbcdec_run(&kd, zero, out + i, 16);
		}
		r = JS_NewArrayBufferCopy(ctx, out, dlen);
	} else if (cr_str_is(ctx, argv[0], "ctr")) {
		unsigned char cnt[16], ks[16], zero[16];
		br_aes_big_cbcenc_keys k;
		size_t j;
		if (iv == NULL || ivlen != 16 || argc < 5 ||
				JS_ToInt32(ctx, &a, argv[4]) || a < 1 || a > 128)
			goto done;
		memcpy(cnt, iv, 16);
		br_aes_big_cbcenc_init(&k, key, klen);
		for (i = 0; i < dlen; i += 16) {
			memcpy(ks, cnt, 16);
			memset(zero, 0, 16);
			br_aes_big_cbcenc_run(&k, zero, ks, 16);
			for (j = 0; j < 16 && i + j < dlen; j++)
				out[i + j] ^= ks[j];
			cr_ctr_inc(cnt, a);
		}
		r = JS_NewArrayBufferCopy(ctx, out, dlen);
	} else if (cr_str_is(ctx, argv[0], "gcm-enc") || cr_str_is(ctx, argv[0], "gcm-dec")) {
		br_aes_big_ctr_keys k;
		br_gcm_context gc;
		unsigned char tag[16];
		int enc = cr_str_is(ctx, argv[0], "gcm-enc");
		aad = argc > 4 ? cr_buf(ctx, argv[4], &alen) : NULL;
		if (aad == NULL)
			alen = 0;
		if (argc < 6 || JS_ToInt32(ctx, &b, argv[5]) || b < 4 || b > 16)
			goto done;
		if (iv == NULL || ivlen == 0)
			goto done;
		if (!enc && dlen < (size_t) b)
			goto done;
		br_aes_big_ctr_init(&k, key, klen);
		br_gcm_init(&gc, &k.vtable, br_ghash_ctmul32);
		br_gcm_reset(&gc, iv, ivlen);
		if (alen > 0)
			br_gcm_aad_inject(&gc, aad, alen);
		br_gcm_flip(&gc);
		if (enc) {
			br_gcm_run(&gc, 1, out, dlen);
			br_gcm_get_tag(&gc, tag);
			memcpy(out + dlen, tag, (size_t) b);
			r = JS_NewArrayBufferCopy(ctx, out, dlen + (size_t) b);
		} else {
			size_t n = dlen - (size_t) b;
			br_gcm_run(&gc, 0, out, n);
			if (br_gcm_check_tag_trunc(&gc, data + n, (size_t) b))
				r = JS_NewArrayBufferCopy(ctx, out, n);
		}
	}
done:
	js_free(ctx, out);
	return r;
}

/* ---- HMAC: __crHmac(hash, key, data) ---- */
static JSValue qjs_cr_hmac(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	const br_hash_class *h;
	br_hmac_key_context kc;
	br_hmac_context hc;
	unsigned char out[64];
	uint8_t *key, *data;
	size_t klen, dlen;

	(void) this_val;
	if (argc < 3 || (h = cr_hash(ctx, argv[0], NULL)) == NULL)
		return JS_NULL;
	key = cr_buf(ctx, argv[1], &klen);
	data = cr_buf(ctx, argv[2], &dlen);
	br_hmac_key_init(&kc, h, key != NULL ? key : (uint8_t *) "", klen);
	br_hmac_init(&hc, &kc, 0);
	if (data != NULL && dlen > 0)
		br_hmac_update(&hc, data, dlen);
	return JS_NewArrayBufferCopy(ctx, out, br_hmac_out(&hc, out));
}

/* ---- KDFs: __crKdf('hkdf', hash, ikm, salt, info, len)
 *            __crKdf('pbkdf2', hash, password, salt, iterations, len) ---- */
static JSValue qjs_cr_kdf(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	const br_hash_class *h;
	uint8_t *k, *salt, *info, *out;
	size_t klen, slen, ilen;
	int32_t n = 0, iter = 0;
	JSValue r = JS_NULL;

	(void) this_val;
	if (argc < 6 || (h = cr_hash(ctx, argv[1], NULL)) == NULL)
		return JS_NULL;
	k = cr_buf(ctx, argv[2], &klen);
	salt = cr_buf(ctx, argv[3], &slen);
	if (JS_ToInt32(ctx, &n, argv[5]) || n <= 0 || n > 1 << 20)
		return JS_NULL;
	out = js_malloc(ctx, (size_t) n);
	if (out == NULL)
		return JS_EXCEPTION;
	if (k == NULL) { k = (uint8_t *) ""; klen = 0; }
	if (salt == NULL) { salt = (uint8_t *) ""; slen = 0; }
	if (cr_str_is(ctx, argv[0], "hkdf")) {
		br_hkdf_context hk;
		info = cr_buf(ctx, argv[4], &ilen);
		if (info == NULL) { info = (uint8_t *) ""; ilen = 0; }
		if ((size_t) n <= 255 * cr_hash_len(h)) {
			br_hkdf_init(&hk, h, salt, slen);
			br_hkdf_inject(&hk, k, klen);
			br_hkdf_flip(&hk);
			br_hkdf_produce(&hk, info, ilen, out, (size_t) n);
			r = JS_NewArrayBufferCopy(ctx, out, (size_t) n);
		}
	} else if (cr_str_is(ctx, argv[0], "pbkdf2")) {
		br_hmac_key_context kc;
		br_hmac_context hc;
		unsigned char u[64], t[64], cnt[4];
		size_t hl = cr_hash_len(h), done = 0, j, take;
		uint32_t blk = 1;
		int32_t it;
		if (JS_ToInt32(ctx, &iter, argv[4]) || iter < 1)
			goto out;
		br_hmac_key_init(&kc, h, k, klen);
		while (done < (size_t) n) {
			cnt[0] = (unsigned char) (blk >> 24);
			cnt[1] = (unsigned char) (blk >> 16);
			cnt[2] = (unsigned char) (blk >> 8);
			cnt[3] = (unsigned char) blk;
			br_hmac_init(&hc, &kc, 0);
			br_hmac_update(&hc, salt, slen);
			br_hmac_update(&hc, cnt, 4);
			br_hmac_out(&hc, u);
			memcpy(t, u, hl);
			for (it = 1; it < iter; it++) {
				br_hmac_init(&hc, &kc, 0);
				br_hmac_update(&hc, u, hl);
				br_hmac_out(&hc, u);
				for (j = 0; j < hl; j++)
					t[j] ^= u[j];
			}
			take = (size_t) n - done < hl ? (size_t) n - done : hl;
			memcpy(out + done, t, take);
			done += take;
			blk++;
		}
		r = JS_NewArrayBufferCopy(ctx, out, (size_t) n);
	}
out:
	js_free(ctx, out);
	return r;
}

/* ---- EC ----
 * __crEc('gen', curve) -> [priv, pub]
 * __crEc('pub', curve, priv) -> pub
 * __crEc('check', curve, pub) -> true if the point is on the curve
 * __crEc('sign', curve, hash, priv, data) -> raw r || s
 * __crEc('verify', curve, hash, pub, data, sig) -> boolean
 * __crEc('dh', curve, priv, peer pub) -> the shared secret (x)
 * curve: 'P-256', 'P-384', 'P-521', 'X25519' */
static int cr_curve(JSContext *ctx, JSValueConst v)
{
	if (cr_str_is(ctx, v, "P-256")) return BR_EC_secp256r1;
	if (cr_str_is(ctx, v, "P-384")) return BR_EC_secp384r1;
	if (cr_str_is(ctx, v, "P-521")) return BR_EC_secp521r1;
	if (cr_str_is(ctx, v, "X25519")) return BR_EC_curve25519;
	return -1;
}

/* BearSSL takes the X25519 scalar big-endian; RFC 7748 (and so WebCrypto
 * and JWK/PKCS#8) has it little-endian. The u coordinate is little-endian
 * in both. */
static void cr_rev(unsigned char *dst, const unsigned char *src, size_t n)
{
	size_t i;

	for (i = 0; i < n; i++)
		dst[i] = src[n - 1 - i];
}

static JSValue cr_pair(JSContext *ctx, const void *a, size_t al,
		const void *b, size_t bl)
{
	JSValue arr = JS_NewArray(ctx);

	JS_SetPropertyUint32(ctx, arr, 0, JS_NewArrayBufferCopy(ctx, a, al));
	JS_SetPropertyUint32(ctx, arr, 1, JS_NewArrayBufferCopy(ctx, b, bl));
	return arr;
}

static JSValue qjs_cr_ec(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	const br_ec_impl *impl = br_ec_get_default();
	br_ec_private_key sk;
	br_ec_public_key pk;
	unsigned char kbuf[BR_EC_KBUF_PRIV_MAX_SIZE], pbuf[BR_EC_KBUF_PUB_MAX_SIZE];
	unsigned char hv[64], sig[160], g[160];
	const br_hash_class *h;
	uint8_t *a, *b, *c;
	size_t al, bl, cl, n;
	int curve;

	(void) this_val;
	if (argc < 2 || (curve = cr_curve(ctx, argv[1])) < 0)
		return JS_NULL;
	if (cr_str_is(ctx, argv[0], "gen")) {
		br_hmac_drbg_context rng;
		cr_drbg(&rng);
		n = br_ec_keygen(&rng.vtable, impl, &sk, kbuf, curve);
		if (n == 0)
			return JS_NULL;
		n = br_ec_compute_pub(impl, &pk, pbuf, &sk);
		if (n == 0)
			return JS_NULL;
		if (curve == BR_EC_curve25519) {
			cr_rev(sig, sk.x, sk.xlen);
			return cr_pair(ctx, sig, sk.xlen, pk.q, pk.qlen);
		}
		return cr_pair(ctx, sk.x, sk.xlen, pk.q, pk.qlen);
	}
	if (argc < 3 || (a = cr_buf(ctx, argv[2], &al)) == NULL || al == 0 ||
			al > sizeof g)
		goto ec_more;
	if (curve == BR_EC_curve25519 && al == 32) {
		cr_rev(sig, a, 32);
		a = sig;
	}
	if (cr_str_is(ctx, argv[0], "pub")) {
		sk.curve = curve; sk.x = a; sk.xlen = al;
		n = br_ec_compute_pub(impl, &pk, pbuf, &sk);
		return n ? JS_NewArrayBufferCopy(ctx, pk.q, pk.qlen) : JS_NULL;
	}
	if (cr_str_is(ctx, argv[0], "check")) {
		unsigned char one = 1;
		memcpy(g, a, al);
		if (curve == BR_EC_curve25519)
			return JS_NewBool(ctx, al == 32);
		return JS_NewBool(ctx, impl->mul(g, al, &one, 1, curve) == 1);
	}
	if (cr_str_is(ctx, argv[0], "dh")) {
		size_t flen;
		if (argc < 4 || (b = cr_buf(ctx, argv[3], &bl)) == NULL ||
				bl == 0 || bl > sizeof g)
			return JS_NULL;
		memcpy(g, b, bl);
		if (impl->mul(g, bl, a, al, curve) != 1)
			return JS_NULL;
		if (curve == BR_EC_curve25519)
			return JS_NewArrayBufferCopy(ctx, g, 32);
		flen = (bl - 1) / 2;
		return JS_NewArrayBufferCopy(ctx, g + 1, flen);
	}
ec_more:
	if (argc < 5 || curve == BR_EC_curve25519 ||
			(h = cr_hash(ctx, argv[2], NULL)) == NULL)
		return JS_NULL;
	a = cr_buf(ctx, argv[3], &al);
	b = cr_buf(ctx, argv[4], &bl);
	if (a == NULL || al == 0)
		return JS_NULL;
	cr_digest(h, b, b ? bl : 0, hv);
	if (cr_str_is(ctx, argv[0], "sign")) {
		sk.curve = curve; sk.x = a; sk.xlen = al;
		n = br_ecdsa_i31_sign_raw(impl, h, hv, &sk, sig);
		return n ? JS_NewArrayBufferCopy(ctx, sig, n) : JS_NULL;
	}
	if (cr_str_is(ctx, argv[0], "verify")) {
		if (argc < 6 || (c = cr_buf(ctx, argv[5], &cl)) == NULL)
			return JS_FALSE;
		pk.curve = curve; pk.q = a; pk.qlen = al;
		return JS_NewBool(ctx, br_ecdsa_i31_vrfy_raw(impl, hv,
			cr_hash_len(h), &pk, c, cl) == 1);
	}
	return JS_NULL;
}

/* ---- RSA ----
 * comps: an array [n, e, d, p, q, dp, dq, qi] of ArrayBuffers
 * __crRsa('gen', bits, e) -> comps
 * __crRsa('sign-pkcs1', hash, comps, data)
 * __crRsa('verify-pkcs1', hash, n, e, data, sig)
 * __crRsa('sign-pss', hash, comps, data, saltLen)
 * __crRsa('verify-pss', hash, n, e, data, sig, saltLen)
 * __crRsa('oaep-enc', hash, n, e, data, label)
 * __crRsa('oaep-dec', hash, comps, data, label) */
static uint8_t *cr_trim(uint8_t *p, size_t *len)
{
	while (*len > 1 && p[0] == 0) {
		p++;
		(*len)--;
	}
	return p;
}

static int cr_pub(JSContext *ctx, JSValueConst n, JSValueConst e,
		br_rsa_public_key *pk)
{
	size_t nl, el;
	uint8_t *np = cr_buf(ctx, n, &nl), *ep = cr_buf(ctx, e, &el);

	if (np == NULL || ep == NULL || nl == 0 || el == 0 || nl > CR_MAXBUF)
		return 0;
	pk->n = cr_trim(np, &nl); pk->nlen = nl;
	pk->e = cr_trim(ep, &el); pk->elen = el;
	return 1;
}

static int cr_priv(JSContext *ctx, JSValueConst comps,
		br_rsa_private_key *sk)
{
	JSValue v[8];
	uint8_t *p[8];
	size_t l[8];
	int i, ok = 1;
	uint32_t bits;

	for (i = 0; i < 8; i++) {
		v[i] = JS_GetPropertyUint32(ctx, comps, (uint32_t) i);
		p[i] = cr_buf(ctx, v[i], &l[i]);
		if (p[i] == NULL || l[i] == 0)
			ok = 0;
		/* the buffers are kept alive by the comps array */
		JS_FreeValue(ctx, v[i]);
	}
	if (!ok || l[0] > CR_MAXBUF)
		return 0;
	p[0] = cr_trim(p[0], &l[0]);
	bits = (uint32_t) l[0] * 8;
	{
		unsigned char top = p[0][0];
		while (bits > 0 && !(top & 0x80)) {
			top = (unsigned char) (top << 1);
			bits--;
		}
	}
	sk->n_bitlen = bits;
	sk->p = cr_trim(p[3], &l[3]); sk->plen = l[3];
	sk->q = cr_trim(p[4], &l[4]); sk->qlen = l[4];
	sk->dp = cr_trim(p[5], &l[5]); sk->dplen = l[5];
	sk->dq = cr_trim(p[6], &l[6]); sk->dqlen = l[6];
	sk->iq = cr_trim(p[7], &l[7]); sk->iqlen = l[7];
	return 1;
}

static JSValue qjs_cr_rsa(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	br_rsa_private_key sk;
	br_rsa_public_key pk;
	const br_hash_class *h;
	const unsigned char *oid;
	unsigned char hv[64], out[CR_MAXBUF];
	br_hmac_drbg_context rng;
	uint8_t *d, *s;
	size_t dl, sl, mlen;
	int32_t salt = 0;

	(void) this_val;
	if (argc < 3)
		return JS_NULL;
	if (cr_str_is(ctx, argv[0], "gen")) {
		int32_t bits = 0;
		size_t el;
		uint8_t *ep = cr_buf(ctx, argv[2], &el);
		uint32_t e = 0;
		unsigned char *kpriv, *kpub, *dbuf;
		JSValue arr;
		size_t i, dlen;
		if (JS_ToInt32(ctx, &bits, argv[1]) || bits < 512 || bits > 4096 ||
				(bits & 7) || ep == NULL || el == 0 || el > 4)
			return JS_NULL;
		for (i = 0; i < el; i++)
			e = (e << 8) | ep[i];
		if (e < 3 || !(e & 1))
			return JS_NULL;
		kpriv = js_malloc(ctx, BR_RSA_KBUF_PRIV_SIZE(4096));
		kpub = js_malloc(ctx, BR_RSA_KBUF_PUB_SIZE(4096));
		dbuf = js_malloc(ctx, 4096 / 8);
		if (kpriv == NULL || kpub == NULL || dbuf == NULL) {
			js_free(ctx, kpriv); js_free(ctx, kpub); js_free(ctx, dbuf);
			return JS_EXCEPTION;
		}
		cr_drbg(&rng);
		arr = JS_NULL;
		if (br_rsa_keygen_get_default()(&rng.vtable, &sk, kpriv, &pk, kpub,
				(unsigned) bits, e)) {
			dlen = br_rsa_compute_privexp_get_default()(dbuf, &sk, e);
			if (dlen) {
				arr = JS_NewArray(ctx);
				JS_SetPropertyUint32(ctx, arr, 0, JS_NewArrayBufferCopy(ctx, pk.n, pk.nlen));
				JS_SetPropertyUint32(ctx, arr, 1, JS_NewArrayBufferCopy(ctx, pk.e, pk.elen));
				JS_SetPropertyUint32(ctx, arr, 2, JS_NewArrayBufferCopy(ctx, dbuf, dlen));
				JS_SetPropertyUint32(ctx, arr, 3, JS_NewArrayBufferCopy(ctx, sk.p, sk.plen));
				JS_SetPropertyUint32(ctx, arr, 4, JS_NewArrayBufferCopy(ctx, sk.q, sk.qlen));
				JS_SetPropertyUint32(ctx, arr, 5, JS_NewArrayBufferCopy(ctx, sk.dp, sk.dplen));
				JS_SetPropertyUint32(ctx, arr, 6, JS_NewArrayBufferCopy(ctx, sk.dq, sk.dqlen));
				JS_SetPropertyUint32(ctx, arr, 7, JS_NewArrayBufferCopy(ctx, sk.iq, sk.iqlen));
			}
		}
		js_free(ctx, kpriv); js_free(ctx, kpub); js_free(ctx, dbuf);
		return arr;
	}
	if ((h = cr_hash(ctx, argv[1], &oid)) == NULL)
		return JS_NULL;
	if (cr_str_is(ctx, argv[0], "sign-pkcs1") || cr_str_is(ctx, argv[0], "sign-pss")) {
		int pss = cr_str_is(ctx, argv[0], "sign-pss");
		if (argc < 4 || !cr_priv(ctx, argv[2], &sk))
			return JS_NULL;
		d = cr_buf(ctx, argv[3], &dl);
		cr_digest(h, d, d ? dl : 0, hv);
		mlen = (sk.n_bitlen + 7) / 8;
		if (pss) {
			if (argc < 5 || JS_ToInt32(ctx, &salt, argv[4]) || salt < 0)
				return JS_NULL;
			cr_drbg(&rng);
			if (!br_rsa_pss_sign_get_default()(&rng.vtable, h, h, hv,
					(size_t) salt, &sk, out))
				return JS_NULL;
		} else if (!br_rsa_pkcs1_sign_get_default()(oid, hv, cr_hash_len(h),
				&sk, out)) {
			return JS_NULL;
		}
		return JS_NewArrayBufferCopy(ctx, out, mlen);
	}
	if (cr_str_is(ctx, argv[0], "verify-pkcs1") || cr_str_is(ctx, argv[0], "verify-pss")) {
		int pss = cr_str_is(ctx, argv[0], "verify-pss");
		unsigned char hout[64];
		if (argc < 6 || !cr_pub(ctx, argv[2], argv[3], &pk))
			return JS_FALSE;
		d = cr_buf(ctx, argv[4], &dl);
		s = cr_buf(ctx, argv[5], &sl);
		if (s == NULL || sl != pk.nlen)
			return JS_FALSE;
		cr_digest(h, d, d ? dl : 0, hv);
		if (pss) {
			if (argc < 7 || JS_ToInt32(ctx, &salt, argv[6]) || salt < 0)
				return JS_FALSE;
			return JS_NewBool(ctx, br_rsa_pss_vrfy_get_default()(s, sl,
				h, h, hv, (size_t) salt, &pk) == 1);
		}
		if (!br_rsa_pkcs1_vrfy_get_default()(s, sl, oid, cr_hash_len(h),
				&pk, hout))
			return JS_FALSE;
		return JS_NewBool(ctx, memcmp(hout, hv, cr_hash_len(h)) == 0);
	}
	if (cr_str_is(ctx, argv[0], "oaep-enc")) {
		uint8_t *lb;
		size_t ll, n;
		if (argc < 6 || !cr_pub(ctx, argv[2], argv[3], &pk))
			return JS_NULL;
		d = cr_buf(ctx, argv[4], &dl);
		lb = cr_buf(ctx, argv[5], &ll);
		cr_drbg(&rng);
		n = br_rsa_oaep_encrypt_get_default()(&rng.vtable, h,
			lb ? lb : (uint8_t *) "", lb ? ll : 0, &pk, out, sizeof out,
			d ? d : (uint8_t *) "", d ? dl : 0);
		return n ? JS_NewArrayBufferCopy(ctx, out, n) : JS_NULL;
	}
	if (cr_str_is(ctx, argv[0], "oaep-dec")) {
		uint8_t *lb;
		size_t ll, n;
		if (argc < 5 || !cr_priv(ctx, argv[2], &sk))
			return JS_NULL;
		d = cr_buf(ctx, argv[3], &dl);
		lb = cr_buf(ctx, argv[4], &ll);
		if (d == NULL || dl == 0 || dl > sizeof out)
			return JS_NULL;
		memcpy(out, d, dl);
		n = dl;
		if (!br_rsa_oaep_decrypt_get_default()(h, lb ? lb : (uint8_t *) "",
				lb ? ll : 0, &sk, out, &n))
			return JS_NULL;
		return JS_NewArrayBufferCopy(ctx, out, n);
	}
	return JS_NULL;
}

static void qjs_crypto_install(JSContext *ctx, JSValue global)
{
	qjs_set_func(ctx, global, "__crAes", qjs_cr_aes, 6);
	qjs_set_func(ctx, global, "__crHmac", qjs_cr_hmac, 3);
	qjs_set_func(ctx, global, "__crKdf", qjs_cr_kdf, 6);
	qjs_set_func(ctx, global, "__crEc", qjs_cr_ec, 6);
	qjs_set_func(ctx, global, "__crRsa", qjs_cr_rsa, 7);
}
