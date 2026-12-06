/*
 * nstls.c -- a TLS client session over a non-blocking Winsock socket,
 * for the NetSurf legacy-Windows port. See nstls.h.
 *
 * This is the session half of macTLS's os9/ostls_async.c (macTLS
 * 66b48e9): BearSSL set up as there, macTLS's TLS 1.3 handshake and
 * record layer driven as there, and BearSSL's engine for TLS 1.2. What
 * is not carried over is Open Transport, the connect state machine and
 * the plaintext rings. The differences, and why ("§" numbers are Gateway's
 * PATCHES.md, https://github.com/brunocastello/Gateway, MIT; §30 and §31
 * there were contributed by roytam1, https://github.com/roytam1/Gateway):
 *
 *  - The caller owns the socket. A server that answers in TLS 1.2 needs
 *    a new connection (the 1.3 ClientHello has been spent), so instead
 *    of reconnecting itself the session reports NSTLS_RETRY_TLS12 and
 *    remembers the server, as macTLS's fallback does.
 *  - Reads come straight out of the decrypted record (1.3) or BearSSL's
 *    application buffer (1.2), and a record is only decrypted once the
 *    previous one has been read: nothing can be dropped when the reader
 *    is behind (Gateway PATCHES.md §20).
 *  - An outgoing 1.3 record is staged whole and the next is only built
 *    once it has all gone, as macTLS does, because Winsock's send()
 *    takes part of a buffer as a matter of course (§18).
 *  - A peer that closes during the handshake fails it at once, and one
 *    that closes in the middle of a 1.3 record is a truncation, not a
 *    clean end (§31).
 *  - A 1.3 attempt that fails before the ServerHello (an alert, or the
 *    connection dropped) is retried once as TLS 1.2, as browsers do for
 *    servers that can't take a 1.3 ClientHello; macTLS only fell back on
 *    a 1.2 ServerHello.
 *  - TLS 1.2 sessions accept TLS 1.2 only. BearSSL's default minimum
 *    (1.0) is kept while the ClientHello is built, so its record goes out
 *    as 03 01 like every other client's, and the minimum is raised to 1.2
 *    straight after (§30).
 *
 * MIT licence, as macTLS.
 */

#include <winsock2.h>
#include <windows.h>
#include "ns_systime.h"	/* port: GetSystemTimeAsFileTime looked up at run time */
#include <stdlib.h>
#include <string.h>
#include <stdio.h>

#include "bearssl.h"
#include "ostls_b3_anchors.h"
#include "ostls_entropy.h"
#include "ostls_tls13_handshake.h"
#include "ostls_tls13_record.h"
#include "ostls_ticket_cache.h"
#include "nstls.h"

/** handshake timeout, milliseconds */
#define NSTLS_HS_TIMEOUT 30000
/** most plaintext in one outgoing TLS 1.3 record (RFC 8446 limit) */
#define NSTLS_RECORD_PLAIN 16384
/** steps per pump call */
#define NSTLS_STEPS 64
/** 1.2 sessions and 1.2-only servers remembered */
#define NSTLS_SESS_MAX 16
#define NSTLS_NO13_MAX 32
#define NSTLS_KEY_MAX 280
/** most certificates of a server chain kept (NetSurf's MAX_CERT_DEPTH) */
#define NSTLS_CHAIN_MAX 10

/** Which protocol carries the session */
enum nstls_mode {
	MODE_TLS12,	/**< BearSSL's engine drives everything */
	MODE_TLS13_HS,	/**< macTLS's 1.3 handshake in progress */
	MODE_TLS13	/**< 1.3 established; our record layer is live */
};

struct nstls {
	int status;
	int err;
	int mode;
	int peer_closed;
	DWORD hs_start;
	char server_name[256];
	char key[NSTLS_KEY_MAX];	/**< "name:port" for the caches */
	char err_text[96];
	unsigned version;
	unsigned cipher;

	br_ssl_client_context sc;
	br_x509_minimal_context xc;
	unsigned char iobuf[BR_SSL_BUFSIZE_BIDI];

	/* TLS 1.3: raw inbound bytes are kept in iobuf (BearSSL's record
	 * engine is idle meanwhile), decrypted application data in
	 * hs13->plain_buf[t13_plain_off..t13_plain_len) */
	tls13_hs_ctx *hs13;
	tls13_session_ticket offer_ticket;
	size_t t13_recv_len;
	size_t t13_plain_len;
	size_t t13_plain_off;
	unsigned char t13_send_rec[NSTLS_RECORD_PLAIN + 64];
	size_t t13_send_len;
	size_t t13_send_off;
	unsigned char write_buf[NSTLS_RECORD_PLAIN];
	size_t write_len;

	/* the validator both protocols call: BearSSL's x509_minimal (xc)
	 * wrapped to keep a copy of the server's chain and, for a site
	 * whose certificate the user accepted, to let a failed check
	 * through with the leaf's own key */
	struct nstls_x509 {
		const br_x509_class *vtable;	/* first: BearSSL's handle */
		struct nstls *t;
		int err;			/* x509_minimal's verdict */
		int trust_any;
		int overridden;
		br_x509_decoder_context dc;	/* the leaf, when overridden */
	} xw;
	unsigned char *chain_der[NSTLS_CHAIN_MAX];
	size_t chain_len[NSTLS_CHAIN_MAX];
	size_t chain_fill[NSTLS_CHAIN_MAX];
	int chain_count;
	int chain_cur;		/* certificate being received, or -1 */
};

/* TLS 1.2 session-ID resumption, as macTLS's fixes254 */
static struct {
	char key[NSTLS_KEY_MAX];
	br_ssl_session_parameters params;
} g_sess[NSTLS_SESS_MAX];
static int g_sess_count = 0;

/* servers that answered TLS 1.3 with 1.2 (or not at all) */
static char g_no13[NSTLS_NO13_MAX][NSTLS_KEY_MAX];
static int g_no13_next = 0;

/* the built-in roots plus any from nstls_add_anchors_file */
static br_x509_trust_anchor *g_anchors = NULL;
static size_t g_anchor_count = 0;


/* ---- extra trust anchors (PEM) -------------------------------------- */

/** A growable byte buffer for the decoders' callbacks */
struct nstls_bytes {
	unsigned char *data;
	size_t len;
	size_t size;
	int failed;
};

static void bytes_append(void *ctx, const void *data, size_t len)
{
	struct nstls_bytes *b = ctx;
	unsigned char *n;
	size_t size;

	if (b->failed) {
		return;
	}
	if (b->len + len > b->size) {
		size = (b->size == 0) ? 1024 : b->size;
		while (size < b->len + len) {
			size *= 2;
		}
		n = realloc(b->data, size);
		if (n == NULL) {
			b->failed = 1;
			return;
		}
		b->data = n;
		b->size = size;
	}
	memcpy(b->data + b->len, data, len);
	b->len += len;
}

static unsigned char *bytes_dup(const unsigned char *p, size_t len)
{
	unsigned char *d = malloc(len ? len : 1);

	if (d != NULL) {
		memcpy(d, p, len);
	}
	return d;
}

/** A trust anchor for one DER certificate; 0 on success. */
static int der_to_anchor(const unsigned char *der, size_t len,
			 br_x509_trust_anchor *ta)
{
	br_x509_decoder_context dc;
	struct nstls_bytes dn = { NULL, 0, 0, 0 };
	const br_x509_pkey *pk;

	br_x509_decoder_init(&dc, bytes_append, &dn);
	br_x509_decoder_push(&dc, der, len);
	pk = br_x509_decoder_get_pkey(&dc);
	if (pk == NULL || dn.failed) {
		free(dn.data);
		return -1;
	}
	memset(ta, 0, sizeof(*ta));
	ta->dn.data = dn.data;
	ta->dn.len = dn.len;
	ta->flags = br_x509_decoder_isCA(&dc) ? BR_X509_TA_CA : 0;
	ta->pkey.key_type = pk->key_type;
	if (pk->key_type == BR_KEYTYPE_RSA) {
		ta->pkey.key.rsa.n = bytes_dup(pk->key.rsa.n, pk->key.rsa.nlen);
		ta->pkey.key.rsa.nlen = pk->key.rsa.nlen;
		ta->pkey.key.rsa.e = bytes_dup(pk->key.rsa.e, pk->key.rsa.elen);
		ta->pkey.key.rsa.elen = pk->key.rsa.elen;
		if (ta->pkey.key.rsa.n == NULL || ta->pkey.key.rsa.e == NULL) {
			return -1;
		}
	} else if (pk->key_type == BR_KEYTYPE_EC) {
		ta->pkey.key.ec.curve = pk->key.ec.curve;
		ta->pkey.key.ec.q = bytes_dup(pk->key.ec.q, pk->key.ec.qlen);
		ta->pkey.key.ec.qlen = pk->key.ec.qlen;
		if (ta->pkey.key.ec.q == NULL) {
			return -1;
		}
	} else {
		return -1;
	}
	return 0;
}

/** The built-in roots, copied into g_anchors (once). */
static int anchors_init(void)
{
	const br_x509_trust_anchor *builtin;
	size_t n;

	if (g_anchors != NULL) {
		return 0;
	}
	OSTLS_B3_GetAnchors(&builtin, &n);
	g_anchors = malloc(sizeof(*g_anchors) * (n ? n : 1));
	if (g_anchors == NULL) {
		return -1;
	}
	memcpy(g_anchors, builtin, sizeof(*g_anchors) * n);
	g_anchor_count = n;
	return 0;
}

int nstls_add_anchors_file(const char *path)
{
	FILE *fp;
	struct nstls_bytes file = { NULL, 0, 0, 0 };
	struct nstls_bytes der = { NULL, 0, 0, 0 };
	unsigned char chunk[4096];
	br_pem_decoder_context pc;
	br_x509_trust_anchor ta;
	br_x509_trust_anchor *grown;
	const unsigned char *p;
	size_t left;
	size_t k;
	int in_cert = 0;
	int added = 0;
	int bad = 0;

	if (anchors_init() != 0) {
		return -1;
	}
	fp = fopen(path, "rb");
	if (fp == NULL) {
		return -1;
	}
	while ((k = fread(chunk, 1, sizeof(chunk), fp)) > 0) {
		bytes_append(&file, chunk, k);
	}
	fclose(fp);
	if (file.failed) {
		free(file.data);
		return -1;
	}

	br_pem_decoder_init(&pc);
	p = file.data;
	left = file.len;
	while (left > 0 && !bad) {
		k = br_pem_decoder_push(&pc, p, left);
		p += k;
		left -= k;
		switch (br_pem_decoder_event(&pc)) {
		case BR_PEM_BEGIN_OBJ:
			in_cert = strcmp(br_pem_decoder_name(&pc),
					 "CERTIFICATE") == 0 ||
				strcmp(br_pem_decoder_name(&pc),
				       "X509 CERTIFICATE") == 0;
			der.len = 0;
			br_pem_decoder_setdest(&pc, in_cert ? bytes_append :
					       NULL, &der);
			break;
		case BR_PEM_END_OBJ:
			if (in_cert && !der.failed &&
			    der_to_anchor(der.data, der.len, &ta) == 0) {
				grown = realloc(g_anchors, sizeof(*g_anchors) *
						(g_anchor_count + 1));
				if (grown == NULL) {
					bad = 1;
					break;
				}
				g_anchors = grown;
				g_anchors[g_anchor_count++] = ta;
				added++;
			}
			in_cert = 0;
			break;
		case BR_PEM_ERROR:
			bad = 1;
			break;
		default:
			break;
		}
	}
	free(der.data);
	free(file.data);
	return (bad && added == 0) ? -1 : added;
}


/* ---- caches ----------------------------------------------------------- */

static int sess_find(const char *key)
{
	int i;

	for (i = 0; i < g_sess_count; i++) {
		if (strcmp(g_sess[i].key, key) == 0) {
			return i;
		}
	}
	return -1;
}

static void sess_put(const char *key, const br_ssl_session_parameters *p)
{
	int i = sess_find(key);

	if (i < 0) {
		if (g_sess_count == NSTLS_SESS_MAX) {
			/* drop the oldest */
			memmove(&g_sess[0], &g_sess[1],
				sizeof(g_sess[0]) * (NSTLS_SESS_MAX - 1));
			g_sess_count--;
		}
		i = g_sess_count++;
		strcpy(g_sess[i].key, key);
	}
	g_sess[i].params = *p;
}

static int no13_has(const char *key)
{
	int i;

	for (i = 0; i < NSTLS_NO13_MAX; i++) {
		if (strcmp(g_no13[i], key) == 0) {
			return 1;
		}
	}
	return 0;
}

static void no13_add(const char *key)
{
	if (!no13_has(key)) {
		strcpy(g_no13[g_no13_next], key);
		g_no13_next = (g_no13_next + 1) % NSTLS_NO13_MAX;
	}
}


/* ---- helpers ---------------------------------------------------------- */

static int fail(nstls *t, int err)
{
	if (t->status != NSTLS_FAILED) {
		t->status = NSTLS_FAILED;
		t->err = err;
	}
	return -1;
}

/**
 * BearSSL's X.509 time: days since 1 January AD 0 and seconds in the
 * day, from the system clock (FILETIME counts 100 ns since 1601).
 * Returns 0 if the clock is before 2000, which can only be wrong.
 */
static int bearssl_time(uint32_t *days, uint32_t *seconds)
{
	FILETIME ft;
	ns_uint64 t;

	GetSystemTimeAsFileTime(&ft);
	t = ((ns_uint64)ft.dwHighDateTime << 32) | ft.dwLowDateTime;
	t /= 10000000;				/* seconds since 1601 */
	*days = (uint32_t)(t / 86400) + 584754;	/* day of 1 Jan 1601 */
	*seconds = (uint32_t)(t % 86400);
	return *days >= 730485;			/* 1 Jan 2000 */
}

/**
 * Receive into buf. Returns bytes received, 0 for none now; sets
 * peer_closed on a close or reset; fails the session on other errors.
 */
static int sock_recv(nstls *t, SOCKET s, unsigned char *buf, size_t cap)
{
	int n;
	int err;

	if (cap == 0 || t->peer_closed) {
		return 0;
	}
	n = recv(s, (char *)buf, (int)cap, 0);
	if (n > 0) {
		OSTLS_StirTimer((unsigned long)n);
		return n;
	}
	if (n == 0) {
		t->peer_closed = 1;
		return 0;
	}
	err = WSAGetLastError();
	if (err == WSAEWOULDBLOCK) {
		return 0;
	}
	if (err == WSAECONNRESET || err == WSAECONNABORTED) {
		t->peer_closed = 1;
		return 0;
	}
	fail(t, NSTLS_E_SOCKET);
	return 0;
}

/** Send; returns bytes sent (0 if the socket is full); fails on errors. */
static int sock_send(nstls *t, SOCKET s, const unsigned char *buf,
		     size_t len)
{
	int n;
	int err;

	if (len == 0) {
		return 0;
	}
	n = send(s, (const char *)buf, (int)len, 0);
	if (n >= 0) {
		return n;
	}
	err = WSAGetLastError();
	if (err == WSAEWOULDBLOCK) {
		return 0;
	}
	if (err == WSAECONNRESET || err == WSAECONNABORTED) {
		t->peer_closed = 1;
	}
	fail(t, (t->status == NSTLS_HANDSHAKING) ? NSTLS_E_CLOSED :
	     NSTLS_E_SOCKET);
	return 0;
}

/**
 * The 1.3 attempt ended before the server chose a version (an alert, a
 * close): try again as TLS 1.2 on a new connection, once.
 */
static int retry_tls12(nstls *t, int why)
{
	no13_add(t->key);
	t->status = NSTLS_RETRY_TLS12;
	t->err = why; /* for the log: why 1.3 didn't happen */
	return -1;
}


/* ---- TLS 1.3 ------------------------------------------------------------ */

/**
 * If a whole record is buffered, decrypt it: application data is staged
 * for nstls_read, NewSessionTicket is cached, alerts close or fail.
 * Returns 1 if a record was consumed, 0 if not enough bytes yet.
 */
static int t13_consume_record(nstls *t)
{
	size_t reclen;
	size_t total;
	size_t plen = 0;
	uint8_t inner = 0;
	int dr;
	int desc;

	if (t->t13_recv_len < 5) {
		return 0;
	}
	reclen = ((size_t)t->iobuf[3] << 8) | t->iobuf[4];
	/* decryption copies the whole record into plain_buf, so reject one
	 * that can't fit before waiting for it (macTLS fixes1197, §3) */
	if (reclen > sizeof(t->hs13->plain_buf)) {
		fail(t, BR_ERR_BAD_PARAM);
		return 1;
	}
	total = 5 + reclen;
	if (t->t13_recv_len < total) {
		return 0;
	}

	dr = tls13_record_decrypt(&t->hs13->read_ctx, t->iobuf + 5, reclen,
				  t->hs13->plain_buf, &plen, &inner);
	memmove(t->iobuf, t->iobuf + total, t->t13_recv_len - total);
	t->t13_recv_len -= total;
	if (dr != 0) {
		fail(t, BR_ERR_BAD_MAC);
		return 1;
	}

	if (inner == TLS13_CT_APPLICATION_DATA) {
		t->t13_plain_len = plen;
		t->t13_plain_off = 0;
	} else if (inner == TLS13_CT_ALERT) {
		desc = (plen >= 2) ? t->hs13->plain_buf[1] : -1;
		if (desc == 0) {
			/* close_notify */
			t->peer_closed = 1;
			t->status = NSTLS_CLOSED;
		} else {
			fail(t, BR_ERR_RECV_FATAL_ALERT + (desc & 0xFF));
		}
	} else if (inner == TLS13_CT_HANDSHAKE) {
		/* NewSessionTicket (cached for resumption) or KeyUpdate */
		(void)tls13_handle_post_handshake(t->hs13, t->hs13->plain_buf,
						  plen);
		if (t->hs13->ticket_valid) {
			OSTLS_TicketCachePut(t->key, &t->hs13->ticket,
					     (uint32_t)GetTickCount());
			t->hs13->ticket_valid = 0;
		}
	}
	return 1;
}

/** Encrypt queued plaintext into one outgoing record. */
static int t13_build_send(nstls *t)
{
	size_t chunk = t->write_len;
	size_t clen = 0;

	if (chunk == 0 || t->t13_send_off < t->t13_send_len) {
		return 0;
	}
	if (tls13_record_encrypt(&t->hs13->write_ctx, t->write_buf, chunk,
				 TLS13_CT_APPLICATION_DATA,
				 t->t13_send_rec + 5, &clen) != 0) {
		fail(t, BR_ERR_BAD_PARAM);
		return 1;
	}
	t->t13_send_rec[0] = 0x17;
	t->t13_send_rec[1] = 0x03;
	t->t13_send_rec[2] = 0x03;
	t->t13_send_rec[3] = (unsigned char)(clen >> 8);
	t->t13_send_rec[4] = (unsigned char)clen;
	t->t13_send_len = 5 + clen;
	t->t13_send_off = 0;
	t->write_len = 0;
	return 1;
}

/** Read raw bytes into iobuf behind what is buffered. */
static int t13_recv(nstls *t, SOCKET s)
{
	return sock_recv(t, s, t->iobuf + t->t13_recv_len,
			 sizeof(t->iobuf) - t->t13_recv_len);
}

/**
 * One step of the 1.3 path. Returns >0 for progress, 0 for nothing to
 * do now, <0 for a status change.
 */
static int t13_step(nstls *t, SOCKET s)
{
	int n;
	size_t rl;
	tls13_hs_result r;

	/* 1. our handshake message (ClientHello, Finished) goes out whole
	 * before the state machine moves on */
	if (t->hs13->msg_offset < t->hs13->msg_len) {
		n = sock_send(t, s, t->hs13->msg_buf + t->hs13->msg_offset,
			      t->hs13->msg_len - t->hs13->msg_offset);
		if (t->status == NSTLS_FAILED) {
			return (t->mode == MODE_TLS13_HS &&
				t->hs13->state <= kTLS13_RecvServerHello) ?
				retry_tls12(t, NSTLS_E_CLOSED) : -1;
		}
		t->hs13->msg_offset += n;
		if (t->hs13->msg_offset < t->hs13->msg_len) {
			return n > 0;
		}
	}

	/* 2. an application record in flight */
	if (t->t13_send_off < t->t13_send_len) {
		n = sock_send(t, s, t->t13_send_rec + t->t13_send_off,
			      t->t13_send_len - t->t13_send_off);
		if (t->status == NSTLS_FAILED) {
			return -1;
		}
		t->t13_send_off += n;
		if (t->t13_send_off >= t->t13_send_len) {
			t->t13_send_off = 0;
			t->t13_send_len = 0;
		}
		if (n > 0) {
			return 1;
		}
	}

	/* 3. the handshake */
	if (t->mode == MODE_TLS13_HS) {
		rl = t->t13_recv_len;
		r = tls13_handshake_step(t->hs13, t->iobuf, &rl,
					 t->server_name);
		t->t13_recv_len = rl;

		if (t->hs13->state == kTLS13_Complete &&
		    t->hs13->msg_offset >= t->hs13->msg_len) {
			t->mode = MODE_TLS13;
			t->status = NSTLS_OPEN;
			t->version = 0x0304;
			t->cipher = t->hs13->cipher_suite;
			return -1;
		}
		switch (r) {
		case kTLS13_WantRead:
			n = t13_recv(t, s);
			if (n > 0) {
				t->t13_recv_len += n;
				return 1;
			}
			if (t->status == NSTLS_FAILED) {
				return -1;
			}
			if (t->peer_closed) {
				/* closed with no answer to the 1.3 hello:
				 * a server that can't take it; else a
				 * close mid-handshake (§31) */
				if (t->hs13->state <= kTLS13_RecvServerHello) {
					return retry_tls12(t, NSTLS_E_CLOSED);
				}
				return fail(t, NSTLS_E_CLOSED);
			}
			return 0;
		case kTLS13_WantWrite:
		case kTLS13_OK:
			return 1;
		case kTLS13_Fallback12:
			/* the server chose 1.2, or (macTLS treats it alike)
			 * answered the 1.3 hello with an alert, recorded as
			 * 0x1LLDD: reconnect for BearSSL */
			return retry_tls12(t, (t->hs13->error & 0x10000) ?
					   BR_ERR_RECV_FATAL_ALERT +
					   (t->hs13->error & 0xFF) :
					   NSTLS_E_CHOSE12);
		case kTLS13_Error:
		default:
			if (t->hs13->state <= kTLS13_RecvServerHello &&
			    t->hs13->error != BR_ERR_BAD_MAC) {
				/* refused before choosing a version (an alert
				 * to a 1.3 hello): try 1.2 once */
				return retry_tls12(t, t->hs13->error);
			}
			return fail(t, t->hs13->error != 0 ?
				    t->hs13->error : BR_ERR_BAD_PARAM);
		}
	}

	/* 4. open: records in and out */
	if (t->t13_plain_off < t->t13_plain_len) {
		/* the reader hasn't taken the last record yet; decrypting
		 * the next would overwrite it */
		return 0;
	}
	if (t->write_len > 0 && t13_build_send(t)) {
		return 1;
	}
	if (t13_consume_record(t)) {
		return (t->status == NSTLS_OPEN) ? 1 : -1;
	}
	n = t13_recv(t, s);
	if (n > 0) {
		t->t13_recv_len += n;
		return 1;
	}
	if (t->status == NSTLS_FAILED) {
		return -1;
	}
	if (t->peer_closed) {
		if (t->t13_recv_len > 0) {
			/* a record cut short by the close (§31) */
			return fail(t, NSTLS_E_TRUNCATED);
		}
		t->status = NSTLS_CLOSED;
		return -1;
	}
	return 0;
}


/* ---- TLS 1.2 (BearSSL) ---------------------------------------------- */

static int t12_step(nstls *t, SOCKET s)
{
	unsigned st;
	int err;
	unsigned char *buf;
	size_t len;
	int n;

	st = br_ssl_engine_current_state(&t->sc.eng);
	if ((st & BR_SSL_CLOSED) != 0) {
		err = br_ssl_engine_last_error(&t->sc.eng);
		if (err != BR_ERR_OK) {
			return fail(t, err);
		}
		if (t->status == NSTLS_OPEN) {
			t->status = NSTLS_CLOSED;
			return -1;
		}
		return fail(t, NSTLS_E_CLOSED);
	}

	if (t->status == NSTLS_HANDSHAKING &&
	    (st & (BR_SSL_SENDAPP | BR_SSL_RECVAPP)) != 0) {
		t->status = NSTLS_OPEN;
		t->version = t->sc.eng.session.version;
		t->cipher = t->sc.eng.session.cipher_suite;
		sess_put(t->key, &t->sc.eng.session);
		return -1;
	}

	if ((st & BR_SSL_SENDREC) != 0) {
		buf = br_ssl_engine_sendrec_buf(&t->sc.eng, &len);
		n = sock_send(t, s, buf, len);
		if (t->status == NSTLS_FAILED) {
			return -1;
		}
		if (n > 0) {
			br_ssl_engine_sendrec_ack(&t->sc.eng, n);
			return 1;
		}
	}
	if ((st & BR_SSL_RECVREC) != 0) {
		buf = br_ssl_engine_recvrec_buf(&t->sc.eng, &len);
		n = sock_recv(t, s, buf, len);
		if (n > 0) {
			br_ssl_engine_recvrec_ack(&t->sc.eng, n);
			return 1;
		}
		if (t->status == NSTLS_FAILED) {
			return -1;
		}
	}

	if (t->peer_closed) {
		if (t->status == NSTLS_HANDSHAKING) {
			return fail(t, NSTLS_E_CLOSED);
		}
		if ((st & BR_SSL_RECVAPP) == 0) {
			/* nothing left for the reader */
			t->status = NSTLS_CLOSED;
			return -1;
		}
	}
	return 0;
}


/* ---- the validator wrapper ------------------------------------------ */

#define XW(ctx) ((struct nstls_x509 *)(void *)(ctx))
#define XW_INNER(w) ((const br_x509_class **)&(w)->t->xc.vtable)

static void chain_reset(nstls *t)
{
	int i;

	for (i = 0; i < t->chain_count; i++) {
		free(t->chain_der[i]);
		t->chain_der[i] = NULL;
	}
	t->chain_count = 0;
	t->chain_cur = -1;
}

static void xw_start_chain(const br_x509_class **ctx,
			   const char *server_name)
{
	struct nstls_x509 *w = XW(ctx);

	chain_reset(w->t);
	w->err = 0;
	w->overridden = 0;
	(*XW_INNER(w))->start_chain(XW_INNER(w), server_name);
}

static void xw_start_cert(const br_x509_class **ctx, uint32_t length)
{
	struct nstls_x509 *w = XW(ctx);
	nstls *t = w->t;
	int i = t->chain_count;

	t->chain_cur = -1;
	if (i < NSTLS_CHAIN_MAX) {
		t->chain_der[i] = malloc(length ? length : 1);
		if (t->chain_der[i] != NULL) {
			t->chain_len[i] = length;
			t->chain_fill[i] = 0;
			t->chain_count++;
			t->chain_cur = i;
		}
	}
	(*XW_INNER(w))->start_cert(XW_INNER(w), length);
}

static void xw_append(const br_x509_class **ctx, const unsigned char *buf,
		      size_t len)
{
	struct nstls_x509 *w = XW(ctx);
	nstls *t = w->t;
	int i = t->chain_cur;
	size_t n;

	if (i >= 0) {
		n = t->chain_len[i] - t->chain_fill[i];
		if (n > len) {
			n = len;
		}
		memcpy(t->chain_der[i] + t->chain_fill[i], buf, n);
		t->chain_fill[i] += n;
	}
	(*XW_INNER(w))->append(XW_INNER(w), buf, len);
}

static void xw_end_cert(const br_x509_class **ctx)
{
	struct nstls_x509 *w = XW(ctx);

	w->t->chain_cur = -1;
	(*XW_INNER(w))->end_cert(XW_INNER(w));
}

static unsigned xw_end_chain(const br_x509_class **ctx)
{
	struct nstls_x509 *w = XW(ctx);
	nstls *t = w->t;
	unsigned err;

	err = (*XW_INNER(w))->end_chain(XW_INNER(w));
	w->err = (int)err;
	if (err != 0 && w->trust_any && t->chain_count > 0) {
		/* the user accepted this site's certificate: carry on with
		 * the leaf's own key (x509_minimal withholds it after most
		 * errors) */
		br_x509_decoder_init(&w->dc, NULL, NULL);
		br_x509_decoder_push(&w->dc, t->chain_der[0],
				     t->chain_fill[0]);
		if (br_x509_decoder_get_pkey(&w->dc) != NULL) {
			w->overridden = 1;
			return 0;
		}
	}
	return err;
}

static const br_x509_pkey *xw_get_pkey(const br_x509_class *const *ctx,
				       unsigned *usages)
{
	struct nstls_x509 *w = XW(ctx);

	if (w->overridden) {
		if (usages != NULL) {
			*usages = BR_KEYTYPE_KEYX | BR_KEYTYPE_SIGN;
		}
		return br_x509_decoder_get_pkey(&w->dc);
	}
	return (*XW_INNER(w))->get_pkey(XW_INNER(w), usages);
}

static const br_x509_class xw_vtable = {
	sizeof(struct nstls_x509),
	xw_start_chain,
	xw_start_cert,
	xw_append,
	xw_end_cert,
	xw_end_chain,
	xw_get_pkey
};


/* ---- the interface ---------------------------------------------------- */

nstls *nstls_new(const char *server_name, unsigned short port,
		 int try_tls13, int trust_any)
{
	nstls *t;
	uint32_t days;
	uint32_t seconds;
	uint32_t age_ms = 0;
	int resume = 0;
	int i;
	static const char *alpn[1] = { "http/1.1" };

	t = calloc(1, sizeof(*t));
	if (t == NULL) {
		return NULL;
	}
	t->status = NSTLS_HANDSHAKING;
	t->hs_start = GetTickCount();
	t->chain_cur = -1;
	t->xw.vtable = &xw_vtable;
	t->xw.t = t;
	t->xw.trust_any = trust_any;
	strncpy(t->server_name, server_name, sizeof(t->server_name) - 1);
	sprintf(t->key, "%.255s:%u", server_name, (unsigned)port);

	if (!bearssl_time(&days, &seconds)) {
		fail(t, NSTLS_E_CLOCK);
		return t;
	}
	if (anchors_init() != 0) {
		fail(t, NSTLS_E_NOMEM);
		return t;
	}
	br_ssl_client_init_full(&t->sc, &t->xc, g_anchors, g_anchor_count);
	br_ssl_engine_set_protocol_names(&t->sc.eng, alpn, 1);
	/* both protocols validate through the wrapper */
	br_ssl_engine_set_x509(&t->sc.eng, &t->xw.vtable);
	br_x509_minimal_set_time(&t->xc, days, seconds);
	if (OSTLS_InjectEntropy(&t->sc.eng) != 0) {
		fail(t, NSTLS_E_NOMEM);
		return t;
	}
	br_ssl_engine_set_buffer(&t->sc.eng, t->iobuf, sizeof(t->iobuf), 1);

	if (try_tls13 && !no13_has(t->key)) {
		t->hs13 = calloc(1, sizeof(*t->hs13));
	}
	if (t->hs13 != NULL) {
		/* 1.3 uses the engine only as a seeded generator and for
		 * X.509 validation; resetting it would start BearSSL's own
		 * 1.2 handshake in the same buffers */
		tls13_handshake_init(t->hs13);
		t->hs13->eng = &t->sc.eng;
		t->hs13->x509_ctx = &t->xw.vtable;
		if (OSTLS_TicketCacheGet(t->key, (uint32_t)GetTickCount(),
					 1000, &t->offer_ticket, &age_ms)) {
			t->hs13->resuming = 1;
			t->hs13->offer_ticket = &t->offer_ticket;
			t->hs13->offer_obfuscated_age =
				age_ms + t->offer_ticket.age_add;
		}
		t->mode = MODE_TLS13_HS;
		return t;
	}

	/* TLS 1.2: offer a cached session, reset the engine to build the
	 * ClientHello (its record header uses the 1.0 minimum: 03 01),
	 * then accept 1.2 only */
	t->mode = MODE_TLS12;
	i = sess_find(t->key);
	if (i >= 0) {
		br_ssl_engine_set_session_parameters(&t->sc.eng,
						     &g_sess[i].params);
		resume = 1;
	}
	if (!br_ssl_client_reset(&t->sc, t->server_name, resume)) {
		fail(t, br_ssl_engine_last_error(&t->sc.eng));
		return t;
	}
	br_ssl_engine_set_versions(&t->sc.eng, BR_TLS12, BR_TLS12);
	return t;
}

void nstls_free(nstls *t)
{
	if (t != NULL) {
		chain_reset(t);
		free(t->hs13);
		free(t);
	}
}

int nstls_pump(nstls *t, SOCKET s)
{
	int i;
	int r;

	if (t->status == NSTLS_FAILED || t->status == NSTLS_RETRY_TLS12 ||
	    t->status == NSTLS_CLOSED) {
		return t->status;
	}
	if (t->status == NSTLS_HANDSHAKING &&
	    GetTickCount() - t->hs_start > NSTLS_HS_TIMEOUT) {
		fail(t, NSTLS_E_TIMEOUT);
		return t->status;
	}
	for (i = 0; i < NSTLS_STEPS; i++) {
		r = (t->mode == MODE_TLS12) ? t12_step(t, s) : t13_step(t, s);
		if (r < 0) {
			/* a status change: let an open session make
			 * progress at once (the request may be queued) */
			if (t->status != NSTLS_OPEN) {
				break;
			}
			continue;
		}
		if (r == 0) {
			break;
		}
	}
	return t->status;
}

int nstls_status(const nstls *t)
{
	return t->status;
}

size_t nstls_write(nstls *t, const void *buf, size_t len)
{
	unsigned char *abuf;
	size_t alen;

	if (t->status != NSTLS_OPEN || len == 0) {
		return 0;
	}
	if (t->mode == MODE_TLS12) {
		abuf = br_ssl_engine_sendapp_buf(&t->sc.eng, &alen);
		if (alen == 0) {
			return 0;
		}
		if (alen > len) {
			alen = len;
		}
		memcpy(abuf, buf, alen);
		br_ssl_engine_sendapp_ack(&t->sc.eng, alen);
		br_ssl_engine_flush(&t->sc.eng, 0);
		return alen;
	}
	/* 1.3: queue for the next record (one at a time, see §18) */
	alen = sizeof(t->write_buf) - t->write_len;
	if (alen > len) {
		alen = len;
	}
	memcpy(t->write_buf + t->write_len, buf, alen);
	t->write_len += alen;
	return alen;
}

int nstls_write_pending(const nstls *t)
{
	if (t->mode == MODE_TLS12) {
		return (br_ssl_engine_current_state(&t->sc.eng) &
			BR_SSL_SENDREC) != 0;
	}
	return t->write_len > 0 || t->t13_send_off < t->t13_send_len;
}

size_t nstls_read(nstls *t, void *buf, size_t cap)
{
	unsigned char *abuf;
	size_t alen;

	if (t->status != NSTLS_OPEN && t->status != NSTLS_CLOSED) {
		return 0;
	}
	if (t->mode == MODE_TLS12) {
		if ((br_ssl_engine_current_state(&t->sc.eng) &
		     BR_SSL_RECVAPP) == 0) {
			return 0;
		}
		abuf = br_ssl_engine_recvapp_buf(&t->sc.eng, &alen);
		if (alen > cap) {
			alen = cap;
		}
		memcpy(buf, abuf, alen);
		br_ssl_engine_recvapp_ack(&t->sc.eng, alen);
		return alen;
	}
	alen = t->t13_plain_len - t->t13_plain_off;
	if (alen > cap) {
		alen = cap;
	}
	if (alen > 0) {
		memcpy(buf, t->hs13->plain_buf + t->t13_plain_off, alen);
		t->t13_plain_off += alen;
	}
	return alen;
}

int nstls_error(const nstls *t)
{
	return t->err;
}

int nstls_cert_error(const nstls *t)
{
	return t->status == NSTLS_FAILED &&
		t->err > BR_ERR_X509_OK && t->err < 64;
}

const char *nstls_error_text(nstls *t)
{
	int e = t->err;

	switch (e) {
	case 0:
		return "no error";
	case NSTLS_E_TIMEOUT:
		return "TLS handshake timed out";
	case NSTLS_E_CLOSED:
		return "connection closed during the TLS handshake";
	case NSTLS_E_TRUNCATED:
		return "connection closed in the middle of a TLS record";
	case NSTLS_E_SOCKET:
		return "network error during TLS";
	case NSTLS_E_CLOCK:
		return "the computer's clock is wrong (before 2000)";
	case NSTLS_E_NOMEM:
		return "not enough memory for TLS";
	case NSTLS_E_CHOSE12:
		return "the server chose TLS 1.2";
	case BR_ERR_X509_NOT_TRUSTED:
		return "the server's certificate is not from a trusted "
			"authority";
	case BR_ERR_X509_EXPIRED:
		return "the server's certificate has expired or is not yet "
			"valid (check the computer's clock)";
	case BR_ERR_X509_BAD_SERVER_NAME:
		return "the server's certificate is for a different site";
	case BR_ERR_BAD_MAC:
		return "a TLS record failed its integrity check";
	default:
		break;
	}
	if (e > BR_ERR_X509_OK && e < 64) {
		sprintf(t->err_text, "the server's certificate could not be "
			"verified (BearSSL error %d)", e);
	} else if (e >= BR_ERR_RECV_FATAL_ALERT &&
		   e < BR_ERR_SEND_FATAL_ALERT) {
		sprintf(t->err_text, "the server ended the TLS handshake "
			"(alert %d)", e - BR_ERR_RECV_FATAL_ALERT);
	} else if (e >= BR_ERR_SEND_FATAL_ALERT) {
		sprintf(t->err_text, "TLS failed (sent alert %d)",
			e - BR_ERR_SEND_FATAL_ALERT);
	} else {
		sprintf(t->err_text, "TLS failed (BearSSL error %d)", e);
	}
	return t->err_text;
}

int nstls_chain_count(const nstls *t)
{
	return t->chain_count;
}

const unsigned char *nstls_chain_cert(const nstls *t, int i, size_t *len)
{
	if (i < 0 || i >= t->chain_count) {
		*len = 0;
		return NULL;
	}
	*len = t->chain_fill[i];
	return t->chain_der[i];
}

int nstls_cert_verdict(const nstls *t)
{
	return t->xw.err;
}

int nstls_trusted_anyway(const nstls *t)
{
	return t->xw.overridden;
}

unsigned nstls_version(const nstls *t)
{
	return t->version;
}

unsigned nstls_cipher(const nstls *t)
{
	return t->cipher;
}
