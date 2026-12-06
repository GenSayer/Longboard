/*
 * legacy-Windows port: the Encoding Standard's CJK index lookups for
 * TextDecoder's gb18030/gbk, big5, euc-jp, iso-2022-jp, shift_jis and
 * euc-kr decoders (html5_dom.js).
 *
 * Included at the end of longboard_qjs.c (nmake does not track it: delete
 * macsurf_qjs.obj after changing it or qjs_cjk_tables.h).
 *
 *   __nsEncIndex(table, pointer) -> code point, or null for none
 *       table: 0 jis0208, 1 jis0212, 2 euc-kr, 3 big5, 4 gb18030
 *   __nsEncGbRange(pointer) -> the gb18030 ranges code point, or null
 */

#include "qjs_cjk_tables.h"

static const unsigned short *const qjs_cjk_tab[5] = {
	qjs_cjk_jis0208, qjs_cjk_jis0212, qjs_cjk_euckr, qjs_cjk_big5,
	qjs_cjk_gb18030
};
static const unsigned long qjs_cjk_len[5] = {
	sizeof qjs_cjk_jis0208 / sizeof qjs_cjk_jis0208[0],
	sizeof qjs_cjk_jis0212 / sizeof qjs_cjk_jis0212[0],
	sizeof qjs_cjk_euckr / sizeof qjs_cjk_euckr[0],
	sizeof qjs_cjk_big5 / sizeof qjs_cjk_big5[0],
	sizeof qjs_cjk_gb18030 / sizeof qjs_cjk_gb18030[0]
};

static JSValue qjs_enc_index(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int32_t t = -1, p = -1;
	unsigned long lo, hi, mid;

	(void) this_val;
	if (argc < 2 || JS_ToInt32(ctx, &t, argv[0]) != 0 ||
			JS_ToInt32(ctx, &p, argv[1]) != 0)
		return JS_NULL;
	if (t < 0 || t > 4 || p < 0 || (unsigned long) p >= qjs_cjk_len[t])
		return JS_NULL;
	if (qjs_cjk_tab[t][p] != 0)
		return JS_NewInt32(ctx, (int32_t) qjs_cjk_tab[t][p]);
	/* big5: the code points above U+FFFF, as sorted (pointer, cp) pairs */
	if (t == 3 && QJS_CJK_BIG5_BIG > 0) {
		lo = 0;
		hi = QJS_CJK_BIG5_BIG;
		while (lo < hi) {
			mid = (lo + hi) / 2;
			if (qjs_cjk_big5_big[mid * 2] < (unsigned long) p)
				lo = mid + 1;
			else
				hi = mid;
		}
		if (lo < QJS_CJK_BIG5_BIG &&
				qjs_cjk_big5_big[lo * 2] == (unsigned long) p)
			return JS_NewInt32(ctx,
					(int32_t) qjs_cjk_big5_big[lo * 2 + 1]);
	}
	return JS_NULL;
}

static JSValue qjs_enc_gbrange(JSContext *ctx, JSValueConst this_val,
		int argc, JSValueConst *argv)
{
	int32_t p = -1;
	unsigned long lo, hi, mid;

	(void) this_val;
	if (argc < 1 || JS_ToInt32(ctx, &p, argv[0]) != 0 || p < 0)
		return JS_NULL;
	/* the Encoding Standard's "index gb18030 ranges code point" */
	if ((p > 39419 && p < 189000) || p > 1237575)
		return JS_NULL;
	if (p == 7457)
		return JS_NewInt32(ctx, 0xE7C7);
	if (p >= 189000)
		return JS_NewInt32(ctx, 0x10000 + p - 189000);
	/* the last range starting at or before p */
	lo = 0;
	hi = QJS_CJK_GBRANGES;
	while (hi - lo > 1) {
		mid = (lo + hi) / 2;
		if (qjs_cjk_gbranges[mid * 2] <= (unsigned long) p)
			lo = mid;
		else
			hi = mid;
	}
	return JS_NewInt32(ctx, (int32_t) (qjs_cjk_gbranges[lo * 2 + 1] +
			((unsigned long) p - qjs_cjk_gbranges[lo * 2])));
}

static void qjs_cjk_install(JSContext *ctx, JSValue global)
{
	qjs_set_func(ctx, global, "__nsEncIndex", qjs_enc_index, 2);
	qjs_set_func(ctx, global, "__nsEncGbRange", qjs_enc_gbrange, 1);
}
