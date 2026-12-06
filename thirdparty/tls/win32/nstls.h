/*
 * nstls.h -- a TLS client session over a non-blocking Winsock socket,
 * for the NetSurf legacy-Windows port.
 *
 * TLS 1.3 is macTLS's (tls/core); TLS 1.2 is BearSSL's engine. The
 * session logic is macTLS's ostls_async.c, with its Open Transport
 * connection handling taken out: the caller owns the socket (connects it,
 * keeps it alive, closes it), and nstls_pump() only reads and writes it.
 *
 *   t = nstls_new("example.com", 443, true);
 *   loop:
 *       status = nstls_pump(t, sock);
 *       NSTLS_RETRY_TLS12: close sock, connect a new one, nstls_free(t),
 *                          t = nstls_new(..., false), go on;
 *       NSTLS_OPEN:        nstls_write() the request, nstls_read() the
 *                          response;
 *       NSTLS_CLOSED:      the peer finished; nstls_read() what is left;
 *       NSTLS_FAILED:      nstls_error_text() says why.
 *
 * Every function is non-blocking. Strict C89 (MSVC 4.1 and later); every
 * system call is one Windows 95 and NT 3.51 have.
 *
 * MIT licence, as macTLS.
 */

#ifndef NSTLS_H
#define NSTLS_H

#include <stddef.h>
#include <winsock2.h>

typedef struct nstls nstls;

/** What a session is doing */
enum nstls_status {
	NSTLS_HANDSHAKING,	/**< keep pumping */
	NSTLS_OPEN,		/**< application data flows both ways */
	NSTLS_CLOSED,		/**< the peer finished cleanly; read the rest */
	NSTLS_FAILED,		/**< see nstls_error / nstls_error_text */
	NSTLS_RETRY_TLS12	/**< reconnect and start a TLS 1.2 session */
};

/** Errors of this layer (BearSSL's BR_ERR_* are below 1024) */
#define NSTLS_E_TIMEOUT		2001	/**< the handshake took too long */
#define NSTLS_E_CLOSED		2002	/**< closed during the handshake */
#define NSTLS_E_TRUNCATED	2003	/**< closed in the middle of a record */
#define NSTLS_E_SOCKET		2004	/**< send/recv failed */
#define NSTLS_E_CLOCK		2005	/**< the clock is before 2000 */
#define NSTLS_E_NOMEM		2006
#define NSTLS_E_CHOSE12		2007	/**< (with NSTLS_RETRY_TLS12) */

/**
 * A new client session for server_name (SNI and the certificate's name)
 * on port, starting with a TLS 1.3 ClientHello if try_tls13 is set and
 * the server isn't known to be 1.2-only. With trust_any (the user has
 * accepted this site's certificate) a certificate that fails validation
 * is used anyway; the verdict is still kept (nstls_cert_verdict). Never
 * NULL unless out of memory; a session that can't start reports
 * NSTLS_FAILED.
 */
nstls *nstls_new(const char *server_name, unsigned short port,
		 int try_tls13, int trust_any);

/** Free a session. The socket is the caller's and is left alone. */
void nstls_free(nstls *t);

/** Make what progress the socket allows; returns the status. */
int nstls_pump(nstls *t, SOCKET s);

/** The status, without doing anything. */
int nstls_status(const nstls *t);

/**
 * Queue plaintext to send (NSTLS_OPEN only). Returns how many bytes were
 * taken, possibly fewer than len (pump, then offer the rest again).
 */
size_t nstls_write(nstls *t, const void *buf, size_t len);

/** Whether queued data has yet to reach the socket. */
int nstls_write_pending(const nstls *t);

/** Decrypted bytes, up to cap; 0 when none are ready now. */
size_t nstls_read(nstls *t, void *buf, size_t cap);

/** The failure's code: BR_ERR_* or NSTLS_E_*; 0 if none. */
int nstls_error(const nstls *t);

/** Whether the failure was the server's certificate. */
int nstls_cert_error(const nstls *t);

/** The failure, in words (a static or session-owned string). */
const char *nstls_error_text(nstls *t);

/**
 * The server's certificate chain as received (leaf first): how many
 * certificates, and each one's DER. Kept for the session's life.
 */
int nstls_chain_count(const nstls *t);
const unsigned char *nstls_chain_cert(const nstls *t, int i, size_t *len);

/** The validator's verdict on the chain: 0, or a BR_ERR_X509_* code
 * (also when the session went ahead under trust_any). */
int nstls_cert_verdict(const nstls *t);

/** Whether the session is using a certificate that failed validation. */
int nstls_trusted_anyway(const nstls *t);

/** The protocol version (0x0303, 0x0304) and cipher suite, once open. */
unsigned nstls_version(const nstls *t);
unsigned nstls_cipher(const nstls *t);

/** Which system random generator seeded the entropy pool. */
const char *nstls_entropy_source(void);

/**
 * Trust the certificates in a PEM file as well as the built-in Mozilla
 * roots (for NetSurf's ca_bundle option). A CA certificate becomes a
 * trust anchor; any other is trusted as that server's own certificate.
 * Affects sessions created afterwards. Returns the number added, or -1
 * if the file can't be read or isn't PEM.
 */
int nstls_add_anchors_file(const char *path);

#endif
