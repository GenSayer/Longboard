/*
 * dshow_dec.c - decoding through an installed DirectShow decoder filter
 * (NetSurf legacy-Windows port; see dshow_dec.h).
 *
 * DirectShow filters only talk to pins, so this is a small filter of our
 * own with an output pin (which feeds the decoder) and an input pin (which
 * the decoder feeds), connected straight to the decoder's pins without a
 * filter graph.  The decoder is put in the paused state, where transform
 * filters already process what they are given.
 *
 * As in aac_os_win32.c nothing is imported: ole32.dll is loaded on first
 * use and the COM interfaces are called through their vtables in C.  The
 * slot numbers, structures and GUIDs are from the DirectShow headers of
 * the Windows SDK (strmif.h, uuids.h, objidl.h); our own objects follow the
 * DirectShow base classes' behaviour (CBasePin, CBaseInputPin) as
 * Microsoft documents it.
 */

#if defined(_WIN32)

#include <stdlib.h>
#include <string.h>
#include <windows.h>

#include "dshow_dec.h"

/* HRESULTs */
#define S_OK_ 0L
#define S_FALSE_ 1L
#define E_NOTIMPL_ ((long)0x80004001L)
#define E_NOINTERFACE_ ((long)0x80004002L)
#define E_POINTER_ ((long)0x80004003L)
#define E_UNEXPECTED_ ((long)0x8000FFFFL)
#define VFW_E_NO_ALLOCATOR_ ((long)0x8004020AL)
#define VFW_E_NOT_FOUND_ ((long)0x80040216L)
#define VFW_E_NOT_CONNECTED_ ((long)0x80040209L)

#define MERIT_DO_NOT_USE_ 0x200000UL
#define PINDIR_INPUT_ 0
#define PINDIR_OUTPUT_ 1

typedef dsd_guid guid_t;

static const guid_t G_IID_IUNKNOWN = { 0x00000000UL, 0x0000, 0x0000,
	{ 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const guid_t G_IID_IPERSIST = { 0x0000010cUL, 0x0000, 0x0000,
	{ 0xc0, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x46 } };
static const guid_t G_IID_IMEDIAFILTER = { 0x56a86899UL, 0x0ad4, 0x11ce,
	{ 0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static const guid_t G_IID_IBASEFILTER = { 0x56a86895UL, 0x0ad4, 0x11ce,
	{ 0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static const guid_t G_IID_IPIN = { 0x56a86891UL, 0x0ad4, 0x11ce,
	{ 0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static const guid_t G_IID_IMEMINPUTPIN = { 0x56a8689dUL, 0x0ad4, 0x11ce,
	{ 0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static const guid_t G_IID_IMEMALLOCATOR = { 0x56a8689cUL, 0x0ad4, 0x11ce,
	{ 0xb0, 0x3a, 0x00, 0x20, 0xaf, 0x0b, 0xa7, 0x70 } };
static const guid_t G_CLSID_MEMORYALLOCATOR = { 0x1e651cc0UL, 0xb199, 0x11d0,
	{ 0x82, 0x12, 0x00, 0xc0, 0x4f, 0xc3, 0x2c, 0x45 } };
static const guid_t G_CLSID_FILTERMAPPER2 = { 0xcda42200UL, 0xbd88, 0x11d0,
	{ 0xbd, 0x4e, 0x00, 0xa0, 0xc9, 0x11, 0xce, 0x86 } };
static const guid_t G_IID_IFILTERMAPPER2 = { 0xb79bb0b0UL, 0x33c1, 0x11d1,
	{ 0xab, 0xe1, 0x00, 0xa0, 0xc9, 0x05, 0xf3, 0x75 } };

/* vtable slots */
#define VT_QI 0
#define VT_ADDREF 1
#define VT_RELEASE 2
#define MAPPER_ENUM_MATCHING 6
#define ENUM_NEXT 3
#define MONIKER_BIND_TO_OBJECT 8
#define FILTER_STOP 4
#define FILTER_PAUSE 5
#define FILTER_ENUM_PINS 10
#define PIN_CONNECT 3
#define PIN_RECEIVE_CONNECTION 4
#define PIN_DISCONNECT 5
#define PIN_QUERY_DIRECTION 9
#define PIN_ENUM_MEDIA_TYPES 12
#define PIN_END_OF_STREAM 14
#define PIN_BEGIN_FLUSH 15
#define PIN_END_FLUSH 16
#define PIN_NEW_SEGMENT 17
#define MEMIN_GET_ALLOCATOR 3
#define MEMIN_NOTIFY_ALLOCATOR 4
#define MEMIN_RECEIVE 6
#define ALLOC_SET_PROPERTIES 3
#define ALLOC_COMMIT 5
#define ALLOC_DECOMMIT 6
#define ALLOC_GET_BUFFER 7
#define SAMPLE_GET_POINTER 3
#define SAMPLE_GET_SIZE 4
#define SAMPLE_SET_TIME 6
#define SAMPLE_SET_SYNC_POINT 8
#define SAMPLE_GET_ACTUAL_LENGTH 11
#define SAMPLE_SET_ACTUAL_LENGTH 12
#define SAMPLE_GET_MEDIA_TYPE 13
#define SAMPLE_SET_DISCONTINUITY 16

#define VT(o, i) ((*(void ***)(o))[i])

/* AM_MEDIA_TYPE, ALLOCATOR_PROPERTIES, PIN_INFO, FILTER_INFO */
struct am_mt {
	guid_t major, sub;
	int fixed, temporal;
	unsigned long sample_size;
	guid_t format;
	void *unk;
	unsigned long cb;
	unsigned char *pb;
};
struct alloc_props { long buffers, size, align, prefix; };
struct pin_info { void *filter; int dir; unsigned short name[128]; };
struct filter_info { unsigned short name[128]; void *graph; };

typedef unsigned long (__stdcall *ref_fn)(void *);
typedef long (__stdcall *qi_fn)(void *, const guid_t *, void **);
typedef long (__stdcall *simple_fn)(void *);
typedef long (__stdcall *obj_out_fn)(void *, void **);
typedef long (__stdcall *obj_in_fn)(void *, void *);
typedef long (__stdcall *enum_next_fn)(void *, unsigned long, void **,
		unsigned long *);
typedef long (__stdcall *mapper_enum_fn)(void *, void **, unsigned long,
		int, unsigned long, int, unsigned long, const guid_t *,
		const void *, const guid_t *, int, int, unsigned long,
		const guid_t *, const void *, const guid_t *);
typedef long (__stdcall *bind_fn)(void *, void *, void *, const guid_t *,
		void **);
typedef long (__stdcall *dir_fn)(void *, int *);
typedef long (__stdcall *connect_fn)(void *, void *, const struct am_mt *);
typedef long (__stdcall *segment_fn)(void *, ns_int64, ns_int64, double);
typedef long (__stdcall *notify_alloc_fn)(void *, void *, int);
typedef long (__stdcall *set_props_fn)(void *, struct alloc_props *,
		struct alloc_props *);
typedef long (__stdcall *get_buffer_fn)(void *, void **, ns_int64 *,
		ns_int64 *, unsigned long);
typedef long (__stdcall *get_ptr_fn)(void *, unsigned char **);
typedef long (__stdcall *set_time_fn)(void *, ns_int64 *, ns_int64 *);
typedef long (__stdcall *set_bool_fn)(void *, int);
typedef long (__stdcall *set_len_fn)(void *, long);
typedef long (__stdcall *get_mt_fn)(void *, struct am_mt **);

/* ole32.dll */
typedef long (__stdcall *coinit_fn)(void *);
typedef long (__stdcall *coinitex_fn)(void *, unsigned long);
typedef long (__stdcall *cocreate_fn)(const guid_t *, void *, unsigned long,
		const guid_t *, void **);
typedef void *(__stdcall *cotaskalloc_fn)(unsigned long);
typedef void (__stdcall *cotaskfree_fn)(void *);

static struct {
	int state;
	coinit_fn coinit;
	coinitex_fn coinitex;
	cocreate_fn cocreate;
	cotaskalloc_fn taskalloc;
	cotaskfree_fn taskfree;
} ds;

struct dsd {
	/* our COM objects: each interface pointer points at its vtable */
	const void *filter_vt;          /* IBaseFilter */
	const void *opin_vt;            /* IPin, output (feeds the decoder) */
	const void *ipin_vt;            /* IPin, input (the decoder feeds) */
	const void *memin_vt;           /* IMemInputPin of the input pin */
	long refs;
	int state;                      /* FILTER_STATE */

	void *dec;                      /* the decoder: IBaseFilter */
	void *dec_in, *dec_out;         /* its pins (IPin) */
	void *dec_memin;                /* IMemInputPin of dec_in */
	void *alloc;                    /* IMemAllocator for our units */
	long alloc_size;
	struct am_mt in_mt;             /* our output pin's connection */
	struct am_mt out_mt;            /* the decoder's output, current */
	int has_out;
	void *in_peer;                  /* what feeds our input: dec_out */

	CRITICAL_SECTION lock;
	HANDLE eos;
	int flushing;
	unsigned char *q;               /* output not yet taken */
	size_t qpos, qlen, qcap;
};

#define FROM(p, member) ((struct dsd *)((char *)(p) - \
		offsetof(struct dsd, member)))
#define AS(d, member) ((void *)&(d)->member)

static void rel(void *o)
{
	if (o != NULL)
		((ref_fn)VT(o, VT_RELEASE))(o);
}

static int guid_eq(const guid_t *a, const guid_t *b)
{
	return memcmp(a, b, sizeof *a) == 0;
}

static void mt_clear(struct am_mt *m)
{
	free(m->pb);
	m->pb = NULL;
	m->cb = 0;
}

/* a copy of src into dst in our own memory; 0 if out of memory */
static int mt_copy(struct am_mt *dst, const struct am_mt *src)
{
	unsigned char *pb = NULL;

	if (src->cb > 0 && src->pb != NULL) {
		pb = malloc(src->cb);
		if (pb == NULL)
			return 0;
		memcpy(pb, src->pb, src->cb);
	}
	free(dst->pb);
	*dst = *src;
	dst->unk = NULL;
	dst->pb = pb;
	dst->cb = pb != NULL ? src->cb : 0;
	return 1;
}

/* frees a type DirectShow gave us (DeleteMediaType) */
static void mt_delete(struct am_mt *m)
{
	if (m == NULL)
		return;
	if (m->pb != NULL)
		ds.taskfree(m->pb);
	rel(m->unk);
	ds.taskfree(m);
}

static void coinit(void)
{
	/* COINIT_MULTITHREADED where DCOM is there; already set is fine */
	if (ds.coinitex != NULL)
		ds.coinitex(NULL, 0);
	else
		ds.coinit(NULL);
}

int dsd_available(void)
{
	HMODULE o;
	void *m = NULL;

	if (ds.state != 0)
		return ds.state > 0;
	ds.state = -1;
	o = LoadLibraryA("ole32.dll");
	if (o == NULL)
		return 0;
	ds.coinit = (coinit_fn)GetProcAddress(o, "CoInitialize");
	ds.coinitex = (coinitex_fn)GetProcAddress(o, "CoInitializeEx");
	ds.cocreate = (cocreate_fn)GetProcAddress(o, "CoCreateInstance");
	ds.taskalloc = (cotaskalloc_fn)GetProcAddress(o, "CoTaskMemAlloc");
	ds.taskfree = (cotaskfree_fn)GetProcAddress(o, "CoTaskMemFree");
	if (ds.coinit == NULL || ds.cocreate == NULL ||
	    ds.taskalloc == NULL || ds.taskfree == NULL)
		return 0;
	coinit();
	/* DirectShow 6 (DirectX 6.1) or later */
	if (ds.cocreate(&G_CLSID_FILTERMAPPER2, NULL, 1, &G_IID_IFILTERMAPPER2,
			&m) < 0 || m == NULL)
		return 0;
	rel(m);
	ds.state = 1;
	return 1;
}

/* ---- our objects --------------------------------------------------- */

static unsigned long __stdcall d_addref(struct dsd *d)
{
	return (unsigned long)InterlockedIncrement(&d->refs);
}

static unsigned long __stdcall d_release(struct dsd *d)
{
	long n = InterlockedDecrement(&d->refs);
	if (n == 0) {
		DeleteCriticalSection(&d->lock);
		if (d->eos != NULL)
			CloseHandle(d->eos);
		mt_clear(&d->in_mt);
		mt_clear(&d->out_mt);
		free(d->q);
		free(d);
	}
	return (unsigned long)(n > 0 ? n : 0);
}

/* IBaseFilter */

static long __stdcall f_qi(void *self, const guid_t *iid, void **out)
{
	struct dsd *d = FROM(self, filter_vt);
	if (guid_eq(iid, &G_IID_IUNKNOWN) || guid_eq(iid, &G_IID_IPERSIST) ||
	    guid_eq(iid, &G_IID_IMEDIAFILTER) ||
	    guid_eq(iid, &G_IID_IBASEFILTER)) {
		*out = self;
		d_addref(d);
		return S_OK_;
	}
	*out = NULL;
	return E_NOINTERFACE_;
}
static unsigned long __stdcall f_addref(void *self)
{
	return d_addref(FROM(self, filter_vt));
}
static unsigned long __stdcall f_release(void *self)
{
	return d_release(FROM(self, filter_vt));
}
static long __stdcall f_get_class_id(void *self, guid_t *id)
{
	(void)self;
	memset(id, 0, sizeof *id);
	return S_OK_;
}
static long __stdcall f_stop(void *self)
{
	FROM(self, filter_vt)->state = 0;
	return S_OK_;
}
static long __stdcall f_pause(void *self)
{
	FROM(self, filter_vt)->state = 1;
	return S_OK_;
}
static long __stdcall f_run(void *self, ns_int64 start)
{
	(void)start;
	FROM(self, filter_vt)->state = 2;
	return S_OK_;
}
static long __stdcall f_get_state(void *self, unsigned long ms, int *state)
{
	(void)ms;
	if (state == NULL)
		return E_POINTER_;
	*state = FROM(self, filter_vt)->state;
	return S_OK_;
}
static long __stdcall f_set_sync(void *self, void *clock)
{
	(void)self;
	(void)clock;
	return S_OK_;
}
static long __stdcall f_get_sync(void *self, void **clock)
{
	(void)self;
	if (clock == NULL)
		return E_POINTER_;
	*clock = NULL;
	return S_OK_;
}
static long __stdcall f_enum_pins(void *self, void **e)
{
	(void)self;
	if (e != NULL)
		*e = NULL;
	return E_NOTIMPL_;
}
static long __stdcall f_find_pin(void *self, const unsigned short *id,
		void **pin)
{
	(void)self;
	(void)id;
	if (pin != NULL)
		*pin = NULL;
	return VFW_E_NOT_FOUND_;
}
static long __stdcall f_query_info(void *self, struct filter_info *fi)
{
	(void)self;
	if (fi == NULL)
		return E_POINTER_;
	memset(fi, 0, sizeof *fi);
	return S_OK_;
}
static long __stdcall f_join(void *self, void *graph,
		const unsigned short *name)
{
	(void)self;
	(void)graph;
	(void)name;
	return S_OK_;
}
static long __stdcall f_vendor(void *self, unsigned short **s)
{
	(void)self;
	if (s != NULL)
		*s = NULL;
	return E_NOTIMPL_;
}

static void *const filter_vtbl[15] = {
	(void *)f_qi, (void *)f_addref, (void *)f_release,
	(void *)f_get_class_id, (void *)f_stop, (void *)f_pause,
	(void *)f_run, (void *)f_get_state, (void *)f_set_sync,
	(void *)f_get_sync, (void *)f_enum_pins, (void *)f_find_pin,
	(void *)f_query_info, (void *)f_join, (void *)f_vendor
};

/* IPin, both directions (self tells which) */

static void *const opin_vtbl[18], *const ipin_vtbl[18];

/* the two pins have the same methods but their own tables, which tell
 * them apart */
static struct dsd *pin_dsd(void *self, int *dir)
{
	if (*(const void *const *)self == (const void *)opin_vtbl) {
		*dir = PINDIR_OUTPUT_;
		return FROM(self, opin_vt);
	}
	*dir = PINDIR_INPUT_;
	return FROM(self, ipin_vt);
}

static long __stdcall p_qi(void *self, const guid_t *iid, void **out)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	if (guid_eq(iid, &G_IID_IUNKNOWN) || guid_eq(iid, &G_IID_IPIN))
		*out = self;
	else if (dir == PINDIR_INPUT_ && guid_eq(iid, &G_IID_IMEMINPUTPIN))
		*out = AS(d, memin_vt);
	else {
		*out = NULL;
		return E_NOINTERFACE_;
	}
	d_addref(d);
	return S_OK_;
}
static unsigned long __stdcall p_addref(void *self)
{
	int dir;
	return d_addref(pin_dsd(self, &dir));
}
static unsigned long __stdcall p_release(void *self)
{
	int dir;
	return d_release(pin_dsd(self, &dir));
}
static long __stdcall p_connect(void *self, void *pin, const struct am_mt *mt)
{
	(void)self;
	(void)pin;
	(void)mt;
	return E_NOTIMPL_;      /* we connect ourselves (dsd_open) */
}
static long __stdcall p_receive_connection(void *self, void *pin,
		const struct am_mt *mt)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	if (dir != PINDIR_INPUT_ || pin == NULL || mt == NULL)
		return E_UNEXPECTED_;
	if (d->in_peer != NULL)
		return E_UNEXPECTED_;
	EnterCriticalSection(&d->lock);
	if (!mt_copy(&d->out_mt, mt)) {
		LeaveCriticalSection(&d->lock);
		return E_UNEXPECTED_;
	}
	d->has_out = 1;
	LeaveCriticalSection(&d->lock);
	((ref_fn)VT(pin, VT_ADDREF))(pin);
	d->in_peer = pin;
	return S_OK_;
}
static long __stdcall p_disconnect(void *self)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	if (dir == PINDIR_INPUT_) {
		if (d->in_peer == NULL)
			return S_FALSE_;
		rel(d->in_peer);
		d->in_peer = NULL;
	}
	return S_OK_;
}
static long __stdcall p_connected_to(void *self, void **pin)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	void *p = dir == PINDIR_INPUT_ ? d->in_peer : d->dec_in;
	if (pin == NULL)
		return E_POINTER_;
	*pin = p;
	if (p == NULL)
		return VFW_E_NOT_CONNECTED_;
	((ref_fn)VT(p, VT_ADDREF))(p);
	return S_OK_;
}
static long __stdcall p_connection_mt(void *self, struct am_mt *mt)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	const struct am_mt *src = dir == PINDIR_INPUT_ ? &d->out_mt : &d->in_mt;
	if (mt == NULL)
		return E_POINTER_;
	*mt = *src;
	mt->unk = NULL;
	mt->pb = NULL;
	if (src->cb > 0) {
		mt->pb = ds.taskalloc(src->cb);
		if (mt->pb == NULL) {
			mt->cb = 0;
			return E_UNEXPECTED_;
		}
		memcpy(mt->pb, src->pb, src->cb);
	}
	return S_OK_;
}
static long __stdcall p_query_info(void *self, struct pin_info *pi)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	if (pi == NULL)
		return E_POINTER_;
	memset(pi, 0, sizeof *pi);
	pi->filter = AS(d, filter_vt);
	pi->dir = dir;
	pi->name[0] = dir == PINDIR_INPUT_ ? 'I' : 'O';
	d_addref(d);
	return S_OK_;
}
static long __stdcall p_query_dir(void *self, int *dir)
{
	if (dir == NULL)
		return E_POINTER_;
	pin_dsd(self, dir);
	return S_OK_;
}
static long __stdcall p_query_id(void *self, unsigned short **id)
{
	(void)self;
	if (id != NULL)
		*id = NULL;
	return E_NOTIMPL_;
}
static long __stdcall p_query_accept(void *self, const struct am_mt *mt)
{
	int dir;
	pin_dsd(self, &dir);
	(void)mt;
	/* the input takes what the decoder offers, also mid-stream */
	return dir == PINDIR_INPUT_ ? S_OK_ : S_FALSE_;
}
static long __stdcall p_enum_mt(void *self, void **e)
{
	(void)self;
	if (e != NULL)
		*e = NULL;
	return E_NOTIMPL_;
}
static long __stdcall p_internal(void *self, void **pins, unsigned long *n)
{
	(void)self;
	(void)pins;
	(void)n;
	return E_NOTIMPL_;
}
static long __stdcall p_end_of_stream(void *self)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	if (dir != PINDIR_INPUT_)
		return E_UNEXPECTED_;
	SetEvent(d->eos);
	return S_OK_;
}
static long __stdcall p_begin_flush(void *self)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	if (dir != PINDIR_INPUT_)
		return E_UNEXPECTED_;
	EnterCriticalSection(&d->lock);
	d->flushing = 1;
	d->qpos = d->qlen = 0;
	LeaveCriticalSection(&d->lock);
	return S_OK_;
}
static long __stdcall p_end_flush(void *self)
{
	int dir;
	struct dsd *d = pin_dsd(self, &dir);
	if (dir != PINDIR_INPUT_)
		return E_UNEXPECTED_;
	EnterCriticalSection(&d->lock);
	d->flushing = 0;
	LeaveCriticalSection(&d->lock);
	return S_OK_;
}
static long __stdcall p_new_segment(void *self, ns_int64 start,
		ns_int64 stop, double rate)
{
	(void)self;
	(void)start;
	(void)stop;
	(void)rate;
	return S_OK_;
}

static void *const opin_vtbl[18] = {
	(void *)p_qi, (void *)p_addref, (void *)p_release,
	(void *)p_connect, (void *)p_receive_connection,
	(void *)p_disconnect, (void *)p_connected_to,
	(void *)p_connection_mt, (void *)p_query_info,
	(void *)p_query_dir, (void *)p_query_id, (void *)p_query_accept,
	(void *)p_enum_mt, (void *)p_internal, (void *)p_end_of_stream,
	(void *)p_begin_flush, (void *)p_end_flush, (void *)p_new_segment
};
static void *const ipin_vtbl[18] = {
	(void *)p_qi, (void *)p_addref, (void *)p_release,
	(void *)p_connect, (void *)p_receive_connection,
	(void *)p_disconnect, (void *)p_connected_to,
	(void *)p_connection_mt, (void *)p_query_info,
	(void *)p_query_dir, (void *)p_query_id, (void *)p_query_accept,
	(void *)p_enum_mt, (void *)p_internal, (void *)p_end_of_stream,
	(void *)p_begin_flush, (void *)p_end_flush, (void *)p_new_segment
};

/* IMemInputPin of the input pin */

static long __stdcall m_qi(void *self, const guid_t *iid, void **out)
{
	struct dsd *d = FROM(self, memin_vt);
	return p_qi(AS(d, ipin_vt), iid, out);
}
static unsigned long __stdcall m_addref(void *self)
{
	return d_addref(FROM(self, memin_vt));
}
static unsigned long __stdcall m_release(void *self)
{
	return d_release(FROM(self, memin_vt));
}
static long __stdcall m_get_allocator(void *self, void **a)
{
	(void)self;
	if (a != NULL)
		*a = NULL;
	return VFW_E_NO_ALLOCATOR_;     /* the decoder brings its own */
}
static long __stdcall m_notify_allocator(void *self, void *a, int ro)
{
	(void)self;
	(void)a;
	(void)ro;
	return S_OK_;
}
static long __stdcall m_requirements(void *self, struct alloc_props *p)
{
	(void)self;
	(void)p;
	return E_NOTIMPL_;
}
static long __stdcall m_receive(void *self, void *sample)
{
	struct dsd *d = FROM(self, memin_vt);
	struct am_mt *mt = NULL;
	unsigned char *p = NULL;
	long len;
	size_t need;

	if (sample == NULL)
		return E_POINTER_;
	EnterCriticalSection(&d->lock);
	if (d->flushing) {
		LeaveCriticalSection(&d->lock);
		return S_FALSE_;
	}
	/* a new output type comes with the first sample in it */
	if (((get_mt_fn)VT(sample, SAMPLE_GET_MEDIA_TYPE))(sample, &mt) == S_OK_ &&
	    mt != NULL) {
		if (mt_copy(&d->out_mt, mt))
			d->has_out = 1;
		mt_delete(mt);
	}
	len = ((simple_fn)VT(sample, SAMPLE_GET_ACTUAL_LENGTH))(sample);
	if (len > 0 && ((get_ptr_fn)VT(sample, SAMPLE_GET_POINTER))(sample,
			&p) >= 0 && p != NULL) {
		if (d->qpos > 0 && d->qpos == d->qlen)
			d->qpos = d->qlen = 0;
		need = d->qlen + (size_t)len;
		if (need > d->qcap) {
			/* move what is left to the front before growing */
			if (d->qpos > 0) {
				memmove(d->q, d->q + d->qpos, d->qlen - d->qpos);
				d->qlen -= d->qpos;
				d->qpos = 0;
				need = d->qlen + (size_t)len;
			}
			if (need > d->qcap) {
				size_t cap = d->qcap ? d->qcap * 2 : 65536;
				unsigned char *q;
				while (cap < need)
					cap *= 2;
				q = realloc(d->q, cap);
				if (q == NULL) {
					LeaveCriticalSection(&d->lock);
					return S_OK_;   /* dropped */
				}
				d->q = q;
				d->qcap = cap;
			}
		}
		memcpy(d->q + d->qlen, p, (size_t)len);
		d->qlen += (size_t)len;
	}
	LeaveCriticalSection(&d->lock);
	return S_OK_;
}
static long __stdcall m_receive_multiple(void *self, void **samples,
		long n, long *done)
{
	long i;
	for (i = 0; i < n; i++)
		if (m_receive(self, samples[i]) != S_OK_)
			break;
	if (done != NULL)
		*done = i;
	return S_OK_;
}
static long __stdcall m_can_block(void *self)
{
	(void)self;
	return S_FALSE_;
}

static void *const memin_vtbl[9] = {
	(void *)m_qi, (void *)m_addref, (void *)m_release,
	(void *)m_get_allocator, (void *)m_notify_allocator,
	(void *)m_requirements, (void *)m_receive,
	(void *)m_receive_multiple, (void *)m_can_block
};

/* ---- the decoder ---------------------------------------------------- */

/* the decoder's first pin of direction dir (AddRef'd), or NULL */
static void *find_pin(void *filter, int want)
{
	void *e = NULL, *pin = NULL, *found = NULL;
	unsigned long n;
	int dir;

	if (((obj_out_fn)VT(filter, FILTER_ENUM_PINS))(filter, &e) < 0 ||
	    e == NULL)
		return NULL;
	while (found == NULL && ((enum_next_fn)VT(e, ENUM_NEXT))(e, 1, &pin,
			&n) == S_OK_ && pin != NULL) {
		if (((dir_fn)VT(pin, PIN_QUERY_DIRECTION))(pin, &dir) >= 0 &&
		    dir == want)
			found = pin;
		else
			rel(pin);
		pin = NULL;
	}
	rel(e);
	return found;
}

/* undoes what try_filter did */
static void unhook(struct dsd *d)
{
	if (d->dec != NULL)
		((simple_fn)VT(d->dec, FILTER_STOP))(d->dec);
	if (d->alloc != NULL)
		((simple_fn)VT(d->alloc, ALLOC_DECOMMIT))(d->alloc);
	if (d->dec_out != NULL)
		((simple_fn)VT(d->dec_out, PIN_DISCONNECT))(d->dec_out);
	p_disconnect(AS(d, ipin_vt));
	if (d->dec_in != NULL)
		((simple_fn)VT(d->dec_in, PIN_DISCONNECT))(d->dec_in);
	rel(d->alloc);
	rel(d->dec_memin);
	rel(d->dec_out);
	rel(d->dec_in);
	rel(d->dec);
	d->alloc = d->dec_memin = d->dec_out = d->dec_in = d->dec = NULL;
	d->has_out = 0;
}

/* connects filter f as d's decoder; nonzero on success */
static int try_filter(struct dsd *d, void *f,
		int (*pick)(const struct dsd_mt *out, void *ctx), void *ctx)
{
	void *e = NULL, *alloc = NULL;
	struct am_mt *mt, best;
	struct alloc_props want, got;
	unsigned long n;
	int score, best_score = 0, i;

	d->dec = f;
	d->dec_in = find_pin(f, PINDIR_INPUT_);
	d->dec_out = find_pin(f, PINDIR_OUTPUT_);
	if (d->dec_in == NULL || d->dec_out == NULL)
		return 0;
	if (((connect_fn)VT(d->dec_in, PIN_RECEIVE_CONNECTION))(d->dec_in,
			AS(d, opin_vt), &d->in_mt) < 0)
		return 0;
	if (((qi_fn)VT(d->dec_in, VT_QI))(d->dec_in, &G_IID_IMEMINPUTPIN,
			&d->dec_memin) < 0 || d->dec_memin == NULL)
		return 0;

	/* the allocator for our units: the decoder's, else a standard one */
	if (((obj_out_fn)VT(d->dec_memin, MEMIN_GET_ALLOCATOR))(d->dec_memin,
			&alloc) < 0 || alloc == NULL) {
		alloc = NULL;
		if (ds.cocreate(&G_CLSID_MEMORYALLOCATOR, NULL, 1,
				&G_IID_IMEMALLOCATOR, &alloc) < 0 || alloc == NULL)
			return 0;
	}
	d->alloc = alloc;
	want.buffers = 4;
	want.size = d->alloc_size;
	want.align = 1;
	want.prefix = 0;
	memset(&got, 0, sizeof got);
	if (((set_props_fn)VT(alloc, ALLOC_SET_PROPERTIES))(alloc, &want,
			&got) < 0 || got.size < d->alloc_size ||
	    ((notify_alloc_fn)VT(d->dec_memin, MEMIN_NOTIFY_ALLOCATOR))(
			d->dec_memin, alloc, 0) < 0)
		return 0;

	/* the output: the best of what the decoder offers */
	memset(&best, 0, sizeof best);
	if (((obj_out_fn)VT(d->dec_out, PIN_ENUM_MEDIA_TYPES))(d->dec_out,
			&e) < 0 || e == NULL)
		return 0;
	for (i = 0; i < 64; i++) {
		struct dsd_mt o;
		mt = NULL;
		if (((enum_next_fn)VT(e, ENUM_NEXT))(e, 1, (void **)&mt,
				&n) != S_OK_ || mt == NULL)
			break;
		o.major = mt->major;
		o.sub = mt->sub;
		o.format = mt->format;
		o.fmt = mt->pb;
		o.fmt_len = mt->pb != NULL ? mt->cb : 0;
		score = pick(&o, ctx);
		if (score > best_score && mt_copy(&best, mt))
			best_score = score;
		mt_delete(mt);
	}
	rel(e);
	if (best_score == 0)
		return 0;
	i = ((connect_fn)VT(d->dec_out, PIN_CONNECT))(d->dec_out,
			AS(d, ipin_vt), &best) >= 0;
	mt_clear(&best);
	if (!i || d->in_peer == NULL)
		return 0;

	if (((simple_fn)VT(alloc, ALLOC_COMMIT))(alloc) < 0 ||
	    ((simple_fn)VT(f, FILTER_PAUSE))(f) < 0)
		return 0;
	((segment_fn)VT(d->dec_in, PIN_NEW_SEGMENT))(d->dec_in, 0,
			NS_I64C(0x7fffffffffffffff), 1.0);
	return 1;
}

struct dsd *dsd_open(const struct dsd_mt *in,
		int (*pick)(const struct dsd_mt *out, void *ctx), void *ctx)
{
	struct dsd *d;
	void *mapper = NULL, *e = NULL, *mon = NULL, *f;
	guid_t types[2];
	unsigned long n;
	int ok = 0, tries = 0;

	if (!dsd_available())
		return NULL;
	coinit();
	d = calloc(1, sizeof *d);
	if (d == NULL)
		return NULL;
	d->filter_vt = filter_vtbl;
	d->opin_vt = opin_vtbl;
	d->ipin_vt = ipin_vtbl;
	d->memin_vt = memin_vtbl;
	d->refs = 1;
	d->alloc_size = 65536;
	InitializeCriticalSection(&d->lock);
	d->eos = CreateEventA(NULL, TRUE, FALSE, NULL);
	d->in_mt.major = in->major;
	d->in_mt.sub = in->sub;
	d->in_mt.format = in->format;
	d->in_mt.sample_size = 1;
	if (in->fmt_len > 0) {
		d->in_mt.pb = malloc(in->fmt_len);
		if (d->in_mt.pb != NULL) {
			memcpy(d->in_mt.pb, in->fmt, in->fmt_len);
			d->in_mt.cb = in->fmt_len;
		}
	}
	if (d->eos == NULL || (in->fmt_len > 0 && d->in_mt.pb == NULL) ||
	    ds.cocreate(&G_CLSID_FILTERMAPPER2, NULL, 1,
			&G_IID_IFILTERMAPPER2, &mapper) < 0 || mapper == NULL) {
		d_release(d);
		return NULL;
	}
	types[0] = in->major;
	types[1] = in->sub;
	if (((mapper_enum_fn)VT(mapper, MAPPER_ENUM_MATCHING))(mapper, &e, 0,
			0, MERIT_DO_NOT_USE_ + 1, 1, 1, types, NULL, NULL, 0, 1,
			0, NULL, NULL, NULL) >= 0 && e != NULL) {
		/* in merit order; a few at most, as each costs a load */
		while (!ok && tries < 8 && ((enum_next_fn)VT(e, ENUM_NEXT))(e, 1,
				&mon, &n) == S_OK_ && mon != NULL) {
			f = NULL;
			tries++;
			if (((bind_fn)VT(mon, MONIKER_BIND_TO_OBJECT))(mon, NULL,
					NULL, &G_IID_IBASEFILTER, &f) >= 0 &&
			    f != NULL) {
				ok = try_filter(d, f, pick, ctx);
				if (!ok)
					unhook(d);      /* releases f */
			}
			rel(mon);
			mon = NULL;
		}
		rel(e);
	}
	rel(mapper);
	if (!ok) {
		d_release(d);
		return NULL;
	}
	return d;
}

int dsd_push(struct dsd *d, const unsigned char *data, size_t len,
		double start, int discontinuity)
{
	void *s = NULL;
	unsigned char *p = NULL;
	ns_int64 t;
	long hr;

	if (len > (size_t)d->alloc_size)
		return -1;
	if (((get_buffer_fn)VT(d->alloc, ALLOC_GET_BUFFER))(d->alloc, &s, NULL,
			NULL, 0) < 0 || s == NULL)
		return -1;
	if (((get_ptr_fn)VT(s, SAMPLE_GET_POINTER))(s, &p) < 0 || p == NULL ||
	    ((simple_fn)VT(s, SAMPLE_GET_SIZE))(s) < (long)len) {
		rel(s);
		return -1;
	}
	memcpy(p, data, len);
	((set_len_fn)VT(s, SAMPLE_SET_ACTUAL_LENGTH))(s, (long)len);
	if (start >= 0) {
		t = (ns_int64)(start * 10000000.0);
		((set_time_fn)VT(s, SAMPLE_SET_TIME))(s, &t, NULL);
	}
	((set_bool_fn)VT(s, SAMPLE_SET_SYNC_POINT))(s, 1);
	((set_bool_fn)VT(s, SAMPLE_SET_DISCONTINUITY))(s, discontinuity != 0);
	hr = ((obj_in_fn)VT(d->dec_memin, MEMIN_RECEIVE))(d->dec_memin, s);
	rel(s);
	return hr < 0 ? -1 : 0;
}

void dsd_end(struct dsd *d, unsigned long ms)
{
	ResetEvent(d->eos);
	if (((simple_fn)VT(d->dec_in, PIN_END_OF_STREAM))(d->dec_in) >= 0)
		WaitForSingleObject(d->eos, ms);
}

void dsd_flush(struct dsd *d)
{
	((simple_fn)VT(d->dec_in, PIN_BEGIN_FLUSH))(d->dec_in);
	((simple_fn)VT(d->dec_in, PIN_END_FLUSH))(d->dec_in);
	((segment_fn)VT(d->dec_in, PIN_NEW_SEGMENT))(d->dec_in, 0,
			NS_I64C(0x7fffffffffffffff), 1.0);
	EnterCriticalSection(&d->lock);
	d->qpos = d->qlen = 0;
	LeaveCriticalSection(&d->lock);
	ResetEvent(d->eos);
}

int dsd_out_type(struct dsd *d, struct dsd_mt *type)
{
	int has;

	EnterCriticalSection(&d->lock);
	has = d->has_out;
	type->major = d->out_mt.major;
	type->sub = d->out_mt.sub;
	type->format = d->out_mt.format;
	type->fmt = d->out_mt.pb;
	type->fmt_len = d->out_mt.pb != NULL ? d->out_mt.cb : 0;
	LeaveCriticalSection(&d->lock);
	return has;
}

size_t dsd_take(struct dsd *d, unsigned char *buf, size_t max)
{
	size_t n;

	EnterCriticalSection(&d->lock);
	n = d->qlen - d->qpos;
	if (n > max)
		n = max;
	if (n > 0)
		memcpy(buf, d->q + d->qpos, n);
	d->qpos += n;
	LeaveCriticalSection(&d->lock);
	return n;
}

void dsd_close(struct dsd *d)
{
	if (d == NULL)
		return;
	unhook(d);
	d_release(d);
}

#else

typedef int dshow_dec_unused;

#endif
