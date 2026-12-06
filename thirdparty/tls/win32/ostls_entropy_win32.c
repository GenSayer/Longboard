/*
 * ostls_entropy_win32.c -- macTLS's entropy interface (ostls_entropy.h)
 * on Windows 95 / NT 3.51 and later, for the NetSurf legacy-Windows port.
 *
 * The design is macEntropy's: a running BearSSL SHA-256 pool that every
 * sample is folded into; a seed is taken by cloning the pool, mixing a
 * domain-separation tag and finalising, and is folded back so successive
 * seeds are independent. Only the sources differ, and they are Gateway's
 * (third_party/certainly/src/entropy_win32.c):
 *
 *  - the system generator, when there is one: RtlGenRandom
 *    (advapi32 SystemFunction036, XP on) or CryptGenRandom (95 OSR2 /
 *    NT 4 on). Both are looked up at run time, never imported, so the
 *    EXE still loads on Windows 95 RTM and NT 3.51 (Gateway PATCHES.md
 *    §21), which simply have one source fewer;
 *  - machine state: drives, computer name, volume serial, free space;
 *  - timing: the performance counter, tick count, system time, cursor
 *    position, process and thread ids, memory status; and the arrival time
 *    of every TLS read (OSTLS_StirTimer);
 *  - a seed file, NetSurf\tlsseed.bin beside the EXE, written after the
 *    first handshake of each run, so a machine with no system generator
 *    doesn't start every run from the same few sources. It is only ever
 *    mixed in, never trusted alone.
 *
 * MIT licence, as macTLS (LICENSE.macTLS) and Gateway (Copyright (c) 2026
 * Bruno Castello, https://github.com/brunocastello/Gateway,
 * LICENSE.Gateway), whose entropy_win32.c the sources above follow.
 */

#include <windows.h>
#include "ns_systime.h"	/* port: GetSystemTimeAsFileTime looked up at run time */
#include <stdio.h>
#include <string.h>

#include "bearssl.h"
#include "ostls_entropy.h"

#define SEED_BYTES 32

static br_sha256_context g_pool;
static int g_pool_init = 0;
static int g_sources_done = 0;
static int g_seed_saved = 0;
static unsigned long g_samples = 0;
static const char *g_system_rng = "none";

static void pool_ensure_init(void)
{
	if (!g_pool_init) {
		br_sha256_init(&g_pool);
		g_pool_init = 1;
	}
}

static void pool_update(const void *data, size_t len)
{
	pool_ensure_init();
	br_sha256_update(&g_pool, data, len);
	g_samples++;
}

/* A 32-byte seed under a domain-separation tag; folded back in. */
static void pool_extract(const unsigned char *tag, size_t tag_len,
			 unsigned char *out)
{
	br_sha256_context tmp;

	pool_ensure_init();
	tmp = g_pool;
	br_sha256_update(&tmp, tag, tag_len);
	br_sha256_out(&tmp, out);
	br_sha256_update(&g_pool, out, SEED_BYTES);
}


/* ---- sources ---------------------------------------------------------- */

/* advapi32 entry points, declared here so nothing can import them by
 * accident (see the header comment) */
typedef unsigned long nstls_hcryptprov;
typedef BOOL (WINAPI *acquire_fn)(nstls_hcryptprov *, LPCSTR, LPCSTR,
				  DWORD, DWORD);
typedef BOOL (WINAPI *release_fn)(nstls_hcryptprov, DWORD);
typedef BOOL (WINAPI *genrandom_fn)(nstls_hcryptprov, DWORD, BYTE *);
typedef BOOLEAN (WINAPI *rtlgenrandom_fn)(PVOID, ULONG);

#define NSTLS_PROV_RSA_FULL 1
#define NSTLS_CRYPT_VERIFYCONTEXT 0xF0000000UL

static void add_system_rng(void)
{
	HMODULE adv;
	rtlgenrandom_fn rtl;
	acquire_fn acquire;
	release_fn release;
	genrandom_fn gen;
	nstls_hcryptprov prov = 0;
	unsigned char buf[32];

	adv = LoadLibraryA("advapi32.dll");
	if (adv == NULL) {
		return;
	}
	rtl = (rtlgenrandom_fn)GetProcAddress(adv, "SystemFunction036");
	if (rtl != NULL && rtl(buf, (ULONG)sizeof(buf))) {
		pool_update(buf, sizeof(buf));
		memset(buf, 0, sizeof(buf));
		g_system_rng = "RtlGenRandom";
		FreeLibrary(adv);
		return;
	}
	acquire = (acquire_fn)GetProcAddress(adv, "CryptAcquireContextA");
	release = (release_fn)GetProcAddress(adv, "CryptReleaseContext");
	gen = (genrandom_fn)GetProcAddress(adv, "CryptGenRandom");
	if (acquire != NULL && release != NULL && gen != NULL &&
	    acquire(&prov, NULL, NULL, NSTLS_PROV_RSA_FULL,
		    NSTLS_CRYPT_VERIFYCONTEXT)) {
		/* VERIFYCONTEXT: no key container needed, which an old
		 * machine may never have had */
		if (gen(prov, (DWORD)sizeof(buf), buf)) {
			pool_update(buf, sizeof(buf));
			memset(buf, 0, sizeof(buf));
			g_system_rng = "CryptGenRandom";
		}
		release(prov, 0);
	}
	FreeLibrary(adv);
}

static void add_machine(void)
{
	char name[MAX_COMPUTERNAME_LENGTH + 1];
	DWORD len = sizeof(name);
	DWORD drives;
	DWORD serial = 0;
	DWORD complen = 0;
	DWORD flags = 0;
	DWORD sectors, bytes, freeclusters, clusters;
	char volume[128];
	char fsname[128];

	drives = GetLogicalDrives();
	pool_update(&drives, sizeof(drives));
	if (GetComputerNameA(name, &len)) {
		pool_update(name, len);
	}
	volume[0] = '\0';
	fsname[0] = '\0';
	if (GetVolumeInformationA(NULL, volume, sizeof(volume), &serial,
				  &complen, &flags, fsname, sizeof(fsname))) {
		pool_update(volume, strlen(volume));
		pool_update(&serial, sizeof(serial));
		pool_update(fsname, strlen(fsname));
	}
	if (GetDiskFreeSpaceA(NULL, &sectors, &bytes, &freeclusters,
			      &clusters)) {
		pool_update(&freeclusters, sizeof(freeclusters));
		pool_update(&clusters, sizeof(clusters));
		pool_update(&bytes, sizeof(bytes));
	}
}

static void add_timing(void)
{
	LARGE_INTEGER qpc;
	FILETIME ft;
	DWORD t;
	POINT pt;
	MEMORYSTATUS mem;

	if (QueryPerformanceCounter(&qpc)) {
		pool_update(&qpc, sizeof(qpc));
	}
	t = GetTickCount();
	pool_update(&t, sizeof(t));
	GetSystemTimeAsFileTime(&ft);
	pool_update(&ft, sizeof(ft));
	if (GetCursorPos(&pt)) {
		pool_update(&pt, sizeof(pt));
	}
	t = GetCurrentProcessId();
	pool_update(&t, sizeof(t));
	t = GetCurrentThreadId();
	pool_update(&t, sizeof(t));
	mem.dwLength = sizeof(mem);
	GlobalMemoryStatus(&mem);
	pool_update(&mem, sizeof(mem));
}

/** The seed file: NetSurf\tlsseed.bin beside the EXE (the profile). */
static int seed_path(char *out, size_t size)
{
	DWORD n;
	char *slash;
	static const char name[] = "\\NetSurf\\tlsseed.bin";

	n = GetModuleFileNameA(NULL, out, (DWORD)size);
	if (n == 0 || n >= size) {
		return 0;
	}
	slash = strrchr(out, '\\');
	if (slash == NULL ||
	    (size_t)(slash - out) + sizeof(name) > size) {
		return 0;
	}
	strcpy(slash, name);
	return 1;
}

static void gather_sources(void)
{
	if (g_sources_done) {
		return;
	}
	g_sources_done = 1;
	add_system_rng();
	add_machine();
	add_timing();
	OSTLS_LoadSeed();
}


/* ---- ostls_entropy.h ------------------------------------------------ */

void OSTLS_LoadSeed(void)
{
	char path[MAX_PATH + 32];
	unsigned char seed[SEED_BYTES];
	FILE *fp;
	size_t n;

	if (!seed_path(path, sizeof(path))) {
		return;
	}
	fp = fopen(path, "rb");
	if (fp == NULL) {
		return;
	}
	n = fread(seed, 1, sizeof(seed), fp);
	fclose(fp);
	if (n > 0) {
		pool_update(seed, n);
		memset(seed, 0, sizeof(seed));
	}
}

void OSTLS_SaveSeed(void)
{
	/* a tag of its own, so the file says nothing about TLS seeds */
	static const unsigned char seed_tag[8] =
		{ 'N', 'S', 'S', 'E', 'E', 'D', '0', '1' };
	char path[MAX_PATH + 32];
	unsigned char seed[SEED_BYTES];
	FILE *fp;

	if (!seed_path(path, sizeof(path))) {
		return;
	}
	add_timing();
	pool_extract(seed_tag, sizeof(seed_tag), seed);
	fp = fopen(path, "wb");
	if (fp != NULL) {
		fwrite(seed, 1, sizeof(seed), fp);
		fclose(fp);
	}
	memset(seed, 0, sizeof(seed));
}

void OSTLS_CollectEntropy(void)
{
	add_timing();
}

void OSTLS_StirTimer(unsigned long hint)
{
	LARGE_INTEGER qpc;
	DWORD t;

	if (QueryPerformanceCounter(&qpc)) {
		pool_update(&qpc, sizeof(qpc));
	}
	t = GetTickCount();
	pool_update(&t, sizeof(t));
	pool_update(&hint, sizeof(hint));
}

unsigned long OSTLS_EntropySampleCount(void)
{
	return g_samples;
}

void OSTLS_StirEntropy(const void *data, unsigned long len)
{
	if (data != NULL && len > 0) {
		pool_update(data, len);
	}
	OSTLS_StirTimer(len);
}

int OSTLS_EntropySelfTest(unsigned long *out_fp)
{
	static const unsigned char test_tag[8] =
		{ 'N', 'S', 'T', 'E', 'S', 'T', '0', '1' };
	unsigned char seed[SEED_BYTES];
	unsigned char prev[SEED_BYTES];
	unsigned char fp_out[32];
	br_sha256_context fp_ctx;
	unsigned long ones = 0;
	int i;
	int j;
	int fail = 0;

	gather_sources();
	br_sha256_init(&fp_ctx);
	memset(prev, 0, sizeof(prev));
	for (i = 0; i < 16; i++) {
		pool_extract(test_tag, sizeof(test_tag), seed);
		if (memcmp(seed, prev, SEED_BYTES) == 0) {
			fail = 1;
		}
		for (j = 0; j < SEED_BYTES; j++) {
			unsigned char b = seed[j];
			while (b != 0) {
				ones += b & 1;
				b >>= 1;
			}
		}
		memcpy(prev, seed, SEED_BYTES);
		br_sha256_update(&fp_ctx, seed, SEED_BYTES);
	}
	/* 16 x 256 bits: expect about 2048 ones */
	if (ones < 1800 || ones > 2300) {
		fail = 1;
	}
	br_sha256_out(&fp_ctx, fp_out);
	if (out_fp != NULL) {
		*out_fp = ((unsigned long)fp_out[0] << 24) |
			((unsigned long)fp_out[1] << 16) |
			((unsigned long)fp_out[2] << 8) | fp_out[3];
	}
	return fail;
}

void OSTLS_RandomBytes(void *out, unsigned long len)
{
	static const unsigned char rand_tag[8] =
		{ 'N', 'S', 'R', 'A', 'N', 'D', '0', '1' };
	unsigned char block[SEED_BYTES];
	unsigned char *p = out;
	unsigned long n;

	if (out == NULL || len == 0) {
		return;
	}
	gather_sources();
	add_timing();
	while (len > 0) {
		pool_extract(rand_tag, sizeof(rand_tag), block);
		n = (len < SEED_BYTES) ? len : SEED_BYTES;
		memcpy(p, block, n);
		p += n;
		len -= n;
	}
	memset(block, 0, sizeof(block));
}

int OSTLS_InjectEntropy(br_ssl_engine_context *eng)
{
	static const unsigned char inject_tag[8] =
		{ 'N', 'S', 'T', 'L', 'S', 'S', 'D', '1' };
	unsigned char seed[SEED_BYTES];

	if (eng == NULL) {
		return -1;
	}
	gather_sources();
	add_timing();
	pool_extract(inject_tag, sizeof(inject_tag), seed);
	br_ssl_engine_inject_entropy(eng, seed, sizeof(seed));
	memset(seed, 0, sizeof(seed));

	/* refresh the seed file once a run, after real use */
	if (!g_seed_saved) {
		g_seed_saved = 1;
		OSTLS_SaveSeed();
	}
	return 0;
}

/** Which system generator fed the pool (for the log). */
const char *nstls_entropy_source(void)
{
	gather_sources();
	return g_system_rng;
}
