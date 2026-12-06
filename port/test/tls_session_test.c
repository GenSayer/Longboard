/*
 * tls_session_test.c -- nstls against real servers, for the legacy-
 * Windows port's TLS layer (tls/win32).
 *
 * usage: tls_session_test [-a CAFILE] [-t] [-2] host port path [expect]
 *   -a  also trust the certificates in CAFILE (as ca_bundle does)
 *   -t  trust_any: the user has accepted this site's certificate
 *   -2  TLS 1.2 only
 *
 * Connects, runs the handshake (reconnecting for TLS 1.2 if the server
 * won't do 1.3, as the fetcher does), sends "GET path HTTP/1.0", and
 * prints the outcome: version, suite, the certificate verdict, the
 * chain's length, and whether the response contains `expect`. Exit
 * status 0 if the response was received (and contained `expect`).
 *
 * Strict C89; Winsock 1.1.
 */
#include <winsock2.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "nstls.h"

static SOCKET open_conn(unsigned long addr, unsigned short port)
{
	SOCKET s;
	struct sockaddr_in sa;
	u_long on = 1;

	s = socket(AF_INET, SOCK_STREAM, 0);
	if (s == INVALID_SOCKET) {
		return s;
	}
	memset(&sa, 0, sizeof(sa));
	sa.sin_family = AF_INET;
	sa.sin_port = htons(port);
	sa.sin_addr.s_addr = addr;
	if (connect(s, (struct sockaddr *)&sa, sizeof(sa)) != 0) {
		closesocket(s);
		return INVALID_SOCKET;
	}
	ioctlsocket(s, FIONBIO, &on);
	return s;
}

int main(int argc, char **argv)
{
	WSADATA wsa;
	struct hostent *he;
	unsigned long addr;
	const char *host;
	const char *path;
	const char *expect = NULL;
	unsigned short port;
	int trust_any = 0;
	int try13 = 1;
	int i = 1;
	SOCKET s;
	nstls *t;
	int st;
	DWORD start;
	char req[512];
	size_t sent = 0;
	size_t reqlen;
	static char resp[65536];
	size_t got = 0;
	size_t n;

	while (i < argc && argv[i][0] == '-') {
		if (strcmp(argv[i], "-a") == 0 && i + 1 < argc) {
			printf("ca file: %d certificates\n",
			       nstls_add_anchors_file(argv[i + 1]));
			i += 2;
		} else if (strcmp(argv[i], "-t") == 0) {
			trust_any = 1;
			i++;
		} else if (strcmp(argv[i], "-2") == 0) {
			try13 = 0;
			i++;
		} else {
			break;
		}
	}
	if (argc - i < 3) {
		fprintf(stderr, "usage: tls_session_test [-a CAFILE] [-t] [-2] "
			"host port path [expect]\n");
		return 2;
	}
	host = argv[i];
	port = (unsigned short)atoi(argv[i + 1]);
	path = argv[i + 2];
	if (argc - i > 3) {
		expect = argv[i + 3];
	}

	WSAStartup(MAKEWORD(1, 1), &wsa);
	he = gethostbyname(host);
	if (he == NULL) {
		printf("FAIL resolve\n");
		return 1;
	}
	memcpy(&addr, he->h_addr_list[0], 4);

	for (;;) {
		s = open_conn(addr, port);
		if (s == INVALID_SOCKET) {
			printf("FAIL connect\n");
			return 1;
		}
		t = nstls_new(host, port, try13, trust_any);
		start = GetTickCount();
		do {
			st = nstls_pump(t, s);
			Sleep(1);
		} while (st == NSTLS_HANDSHAKING &&
			 GetTickCount() - start < 30000);
		if (st != NSTLS_RETRY_TLS12) {
			break;
		}
		printf("fallback: %s\n", nstls_error_text(t));
		nstls_free(t);
		closesocket(s);
		try13 = 0;
	}

	printf("chain %d, verdict %d, trusted anyway %d\n",
	       nstls_chain_count(t), nstls_cert_verdict(t),
	       nstls_trusted_anyway(t));
	if (st != NSTLS_OPEN) {
		printf("FAIL %s%s\n", nstls_error_text(t),
		       nstls_cert_error(t) ? " (certificate)" : "");
		return 1;
	}
	printf("open: TLS %s, suite 0x%04x\n",
	       nstls_version(t) == 0x0304 ? "1.3" : "1.2", nstls_cipher(t));

	sprintf(req, "GET %.300s HTTP/1.0\r\nHost: %.100s\r\n\r\n", path,
		host);
	reqlen = strlen(req);
	start = GetTickCount();
	while (GetTickCount() - start < 30000) {
		if (sent < reqlen) {
			sent += nstls_write(t, req + sent, reqlen - sent);
		}
		st = nstls_pump(t, s);
		n = nstls_read(t, resp + got, sizeof(resp) - 1 - got);
		got += n;
		if (getenv("NSTLS_TRACE") != NULL && (n > 0 || st != NSTLS_OPEN)) {
			printf("  [st %d n %lu sent %lu pend %d]\n", st,
			       (unsigned long)n, (unsigned long)sent,
			       nstls_write_pending(t));
		}
		if (n == 0 && (st == NSTLS_CLOSED || st == NSTLS_FAILED)) {
			break;
		}
		if (n == 0) {
			Sleep(1);
		}
	}
	resp[got] = '\0';
	printf("response: %lu bytes, %s [%.60s]\n", (unsigned long)got,
	       st == NSTLS_FAILED ? nstls_error_text(t) : "closed", resp);
	nstls_free(t);
	closesocket(s);
	if (expect != NULL) {
		if (strstr(resp, expect) == NULL) {
			printf("FAIL: \"%s\" not in the response\n", expect);
			return 1;
		}
		printf("PASS: found \"%s\"\n", expect);
	}
	return 0;
}
