/*
 * NetSurf port: stand-in for <stdatomic.h> for dav1d.
 *
 * The port runs dav1d single-threaded (NS_DAV1D_NO_THREADS in config.h),
 * and the compilers it targets (MSVC 4.1 to 6, PINT) have no C11 atomics.
 * Only the operations dav1d uses are given, as plain loads and stores on
 * int; atomic_uint is unsigned int, the same size, so the helpers take
 * both through an int pointer.
 */

#ifndef NS_DAV1D_STDATOMIC_H
#define NS_DAV1D_STDATOMIC_H

typedef int atomic_int;
typedef unsigned int atomic_uint;

typedef enum {
    memory_order_relaxed,
    memory_order_acquire,
    memory_order_release,
    memory_order_seq_cst
} ns_memory_order;

static inline int ns_atomic_fetch_add(int *const p, const int v) {
    const int o = *p;
    *p = o + v;
    return o;
}

static inline int ns_atomic_fetch_or(int *const p, const int v) {
    const int o = *p;
    *p = o | v;
    return o;
}

static inline int ns_atomic_exchange(int *const p, const int v) {
    const int o = *p;
    *p = v;
    return o;
}

static inline int ns_atomic_cas(int *const p, int *const expected,
                                const int desired)
{
    if (*p == *expected) {
        *p = desired;
        return 1;
    }
    *expected = *p;
    return 0;
}

#define atomic_init(p, v) (*(p) = (v))
#define atomic_store(p, v) (*(p) = (v))
#define atomic_store_explicit(p, v, mo) (*(p) = (v))
#define atomic_load(p) (*(p))
#define atomic_load_explicit(p, mo) (*(p))
#define atomic_exchange(p, v) \
    ns_atomic_exchange((int *) (p), (int) (v))
#define atomic_compare_exchange_strong(p, e, d) \
    ns_atomic_cas((int *) (p), (int *) (e), (int) (d))
#define atomic_fetch_add(p, v) \
    ns_atomic_fetch_add((int *) (p), (int) (v))
#define atomic_fetch_add_explicit(p, v, mo) atomic_fetch_add(p, v)
#define atomic_fetch_sub(p, v) \
    ns_atomic_fetch_add((int *) (p), -(int) (v))
#define atomic_fetch_or(p, v) \
    ns_atomic_fetch_or((int *) (p), (int) (v))

#endif /* NS_DAV1D_STDATOMIC_H */
