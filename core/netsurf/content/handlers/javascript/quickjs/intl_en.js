/*
 * This file is part of NetSurf, http://www.netsurf-browser.org/
 *
 * Intl for a JS engine without one (quickjs-ng has no Intl): built-in
 * English (en-US), and 19 more locales (major languages, en-GB) from
 * CLDR data in intl_loc.js (generated from ICU, loaded on first use);
 * other locales resolve to en-US. NumberFormat,
 * DateTimeFormat, RelativeTimeFormat, ListFormat, PluralRules, Collator,
 * Segmenter, Locale and DisplayNames, with formatToParts where the real
 * ones have it, and toLocaleString on numbers and dates through them.
 * GitHub's components call Intl.NumberFormat in a callback ref; with no
 * Intl at all React re-ran the failing commit until "Maximum update depth
 * exceeded" and the page stayed blank.
 *
 * Built into intl_en_js.h by port/tools/js2c.py (run it after changing
 * this file; the source must stay ASCII, so write \u escapes). Compiled
 * on a page's first use of Intl, through html5_dom.js's lazy getters.
 */
(function () {
var g = globalThis;
if (g.Intl && g.Intl.NumberFormat) return;

var D = Object.defineProperty;
var LOCALE = 'en-US';
var NBSP = '\u00a0';

function hide(o, k, v) {
	D(o, k, { value: v, writable: true, configurable: true });
}
function opt(o, k, def) {
	return o != null && o[k] !== undefined ? o[k] : def;
}
function locales(l) {
	if (l === undefined) return [];
	if (typeof l === 'string') l = [l];
	return Array.prototype.map.call(l, function (x) {
		x = String(x);
		if (!/^[A-Za-z]{2,8}([-_][A-Za-z0-9]{1,8})*$/.test(x))
			throw new RangeError('Incorrect locale information provided');
		return x.replace(/_/g, '-');
	});
}
function cls(name, ctor, methods) {
	var k;
	for (k in methods) hide(ctor.prototype, k, methods[k]);
	hide(ctor, 'supportedLocalesOf', function (l) {
		return supported(l);
	});
	D(ctor.prototype, Symbol.toStringTag, { value: 'Intl.' + name,
		configurable: true });
	return ctor;
}
function needNew(t, name) {
	if (!(t instanceof Object) || t.__intl !== name)
		throw new TypeError("Constructor Intl." + name +
			" requires 'new'");
}
function mark(t, name, o) {
	hide(t, '__intl', name);
	hide(t, '__o', o);
}

/* ---- locales.  en-US is the built-in English below; the other major
 * languages (and en-GB and its kin) use CLDR data from intl_loc.js
 * (port/tools/genintl.py, from the official ICU source), loaded on first
 * use through the __nsLazyIntlLoc hook html5_dom.js leaves. ---- */
var loadLoc = g.__nsLazyIntlLoc;
try { delete g.__nsLazyIntlLoc; } catch (e) {}
var LOCDATA = null;
var LANGS = ['en', 'de', 'fr', 'es', 'it', 'pt', 'nl', 'ru', 'pl', 'sv', 'tr',
	'ja', 'zh', 'ko', 'ar', 'hi', 'id', 'uk'];
var EN_GB = ['GB', 'AU', 'NZ', 'IE', 'ZA', 'IN', '001', '150'];
function canon(tag) {
	var p = tag.split('-'), out = [p[0].toLowerCase()], i;
	for (i = 1; i < p.length; i++) {
		if (p[i].length === 1) break;
		if (/^[A-Za-z]{4}$/.test(p[i]))
			out.push(p[i].charAt(0).toUpperCase() + p[i].slice(1).toLowerCase());
		else if (/^([A-Za-z]{2}|\d{3})$/.test(p[i])) out.push(p[i].toUpperCase());
		else out.push(p[i].toLowerCase());
	}
	return out.join('-');
}
/* the data key for a canonical tag: null = built-in English, undefined =
 * not supported */
function dataKey(tag) {
	var p = tag.split('-'), lang = p[0], i, script = null, region = null;
	for (i = 1; i < p.length; i++) {
		if (/^[A-Z][a-z]{3}$/.test(p[i])) script = p[i];
		else if (/^([A-Z]{2}|\d{3})$/.test(p[i])) region = p[i];
	}
	if (LANGS.indexOf(lang) < 0) return undefined;
	if (lang === 'en') return EN_GB.indexOf(region) >= 0 ? 'en-GB' : null;
	if (lang === 'zh' && (script === 'Hant' || (!script && /^(TW|HK|MO)$/.test(region))))
		return 'zh-Hant';
	return lang;
}
function locData(k) {
	if (!LOCDATA) {
		if (!g.__nsIntlLoc && typeof loadLoc === 'function') {
			try { loadLoc(); } catch (e) {}
		}
		LOCDATA = g.__nsIntlLoc || {};
		try { delete g.__nsIntlLoc; } catch (e) {}
	}
	return LOCDATA[k] || null;
}
function resolve(l) {
	var list = locales(l), i, t, k;
	for (i = 0; i < list.length; i++) {
		t = canon(list[i]);
		k = dataKey(t);
		if (k !== undefined) return { tag: t, L: k ? locData(k) : null };
	}
	return { tag: LOCALE, L: null };
}
function supported(l) {
	return locales(l).filter(function (x) { return dataKey(canon(x)) !== undefined; });
}

/* CLDR plural rules: operands of the number as formatted */
function operands(s) {
	s = String(s).replace(/^-/, '');
	var dot = s.indexOf('.'), i = dot < 0 ? s : s.slice(0, dot),
		f = dot < 0 ? '' : s.slice(dot + 1), t = f.replace(/0+$/, '');
	return { n: Number(s), i: Number(i), v: f.length, w: t.length,
		f: Number(f || 0), t: Number(t || 0), e: 0, c: 0 };
}
function ruleMatch(rule, op) {
	return rule.split(/\s+or\s+/).some(function (and) {
		return and.split(/\s+and\s+/).every(function (rel) {
			var m = /^([niftvwec])\s*(?:%\s*(\d+))?\s*(!=|=)\s*(.+)$/.exec(rel.trim()), x, hit;
			if (!m) return false;
			x = op[m[1]];
			if (m[2]) x = x % Number(m[2]);
			hit = m[4].split(',').some(function (r) {
				var ab = r.split('..');
				return ab.length === 2 ? x === Math.floor(x) && x >= Number(ab[0]) &&
					x <= Number(ab[1]) : x === Number(ab[0]);
			});
			return m[3] === '=' ? hit : !hit;
		});
	});
}
function pluralOf(L, type, s) {
	var rs = type === 'ordinal' ? L.po : L.pc, op = operands(s), k;
	for (k in rs) if (ruleMatch(rs[k], op)) return k;
	return 'other';
}
var CAT_ORDER = ['zero', 'one', 'two', 'few', 'many', 'other'];
function categories(L, type) {
	var rs = type === 'ordinal' ? L.po : L.pc;
	return CAT_ORDER.filter(function (c) { return c === 'other' || rs[c] !== undefined; });
}

/* numbers: the English parts re-laid with the locale's symbols, grouping
 * and pattern affixes */
function affixParts(s, cur, N) {
	var out = [], i, ch, q = false, lit = '';
	function flush() { if (lit) { out.push({ type: 'literal', value: lit }); lit = ''; } }
	for (i = 0; i < s.length; i++) {
		ch = s.charAt(i);
		if (ch === "'") { q = !q; continue; }
		if (q) { lit += ch; continue; }
		if (ch === '\u00a4') {
			if (cur) { flush(); out.push({ type: 'currency', value: cur }); }
			else lit = lit.replace(/[\s\u00a0]+$/, '');
		} else if (ch === '%') {
			flush(); out.push({ type: 'percentSign', value: N.percentSign || '%' });
		} else if (ch === '-') {
			flush(); out.push({ type: 'minusSign', value: N.minusSign || '-' });
		} else lit += ch;
	}
	flush();
	if (!cur && s.indexOf('\u00a4') >= 0 && out.length && out[0].type === 'literal' &&
			/^[\s\u00a0]+$/.test(out[0].value)) out.shift();
	return out;
}
function locNumber(parts, o, L) {
	var N = L.n, np = L.np, pat, sub, neg = false, sign = null, cur = null,
		core = [], tail = [], intd = '', inCore = true, i, p, sp, a, b, res;
	pat = (o.style === 'currency' ? np.currencyFormat : o.style === 'percent' ?
		np.percentFormat : np.decimalFormat) || '#,##0.###';
	if (o.style === 'currency' && o.currencySign === 'accounting' && np.accountingFormat)
		pat = np.accountingFormat;
	for (i = 0; i < parts.length; i++) {
		p = parts[i];
		switch (p.type) {
		case 'minusSign': neg = true; sign = { type: 'minusSign', value: N.minusSign || '-' }; break;
		case 'plusSign': sign = { type: 'plusSign', value: N.plusSign || '+' }; break;
		case 'currency':
			if (inCore && !core.length && intd === '') cur = p.value.replace(/\u00a0$/, '');
			else tail.push(p);
			break;
		case 'percentSign': break;
		case 'literal':
			if (p.value === '(') { neg = true; sign = { type: 'minusSign', value: N.minusSign || '-' }; }
			else if (p.value === ')') {}
			else if (intd !== '' || core.length) { inCore = false; tail.push(p); }
			break;
		case 'integer': intd += p.value; break;
		case 'group': break;
		case 'decimal': core.push({ type: 'decimal', value: N.decimal || '.' }); break;
		case 'fraction': core.push(p); break;
		case 'nan': core.push({ type: 'nan', value: N.nan || 'NaN' }); break;
		case 'infinity': core.push({ type: 'infinity', value: N.infinity || '\u221e' }); break;
		case 'exponentSeparator': core.push({ type: p.type, value: N.exponential || 'E' }); break;
		case 'exponentMinusSign': core.push({ type: p.type, value: N.minusSign || '-' }); break;
		default:
			if (p.type === 'exponentInteger') core.push(p);
			else { inCore = false; tail.push(p); }
		}
	}
	/* grouping from the pattern: primary size after the last comma,
	 * secondary between the last two (Indian #,##,##0) */
	if (intd !== '') {
		var ip = pat.split(';')[0].replace(/[^#0,.]/g, '').split('.')[0], g1, g2, ci, groups = [];
		ci = ip.lastIndexOf(',');
		g1 = ci < 0 ? 0 : ip.length - ci - 1;
		g2 = ip.lastIndexOf(',', ci - 1);
		g2 = ci < 0 || g2 < 0 ? g1 : ci - g2 - 1;
		if (o.useGrouping && g1 > 0 && intd.length >= g1 + (L.mg || 1)) {
			var x = intd.slice(0, intd.length - g1), last = intd.slice(-g1);
			while (x.length > g2) { groups.unshift(x.slice(-g2)); x = x.slice(0, -g2); }
			if (x) groups.unshift(x);
			groups.push(last);
			var ints = [];
			for (i = 0; i < groups.length; i++) {
				if (i) ints.push({ type: 'group', value: N.group || ',' });
				ints.push({ type: 'integer', value: groups[i] });
			}
			core = ints.concat(core);
		} else {
			core.unshift({ type: 'integer', value: intd });
		}
	}
	sub = pat.split(';');
	sp = neg && sub[1] ? sub[1] : sub[0];
	a = sp.search(/[#0@]/);
	b = Math.max(sp.lastIndexOf('#'), sp.lastIndexOf('0'));
	res = [];
	if (sign && !(neg && sub[1])) res.push(sign);
	res = res.concat(affixParts(sp.slice(0, a < 0 ? 0 : a), cur, N), core,
		affixParts(sp.slice(b + 1), cur, N), tail);
	return res;
}

/* dates: a pattern from the locale's skeletons, then formatted */
function skelOf(f) {
	var s = '';
	if (f.era) s += f.era === 'long' ? 'GGGG' : f.era === 'narrow' ? 'GGGGG' : 'G';
	if (f.year) s += f.year === '2-digit' ? 'yy' : 'y';
	if (f.month) s += { numeric: 'M', '2-digit': 'MM', short: 'MMM', long: 'MMMM', narrow: 'MMMMM' }[f.month] || 'M';
	if (f.weekday) s += f.weekday === 'long' ? 'EEEE' : f.weekday === 'narrow' ? 'EEEEE' : 'E';
	if (f.day) s += f.day === '2-digit' ? 'dd' : 'd';
	if (f.hour) s += f.hour12 ? 'h' : 'H';
	if (f.minute) s += 'm';
	if (f.second) s += 's';
	return s;
}
function fieldMap(s) {
	var m = {}, re = /([A-Za-z])\1*/g, x;
	while ((x = re.exec(s)) !== null) m[x[1] === 'L' ? 'M' : x[1] === 'c' ? 'E' : x[1]] = x[0].length;
	return m;
}
function bestSkel(L, want) {
	var w = fieldMap(want), wk = Object.keys(w).sort().join(''), best = null, bs = 1e9, k, m, mk, sc, f;
	for (k in L.af) {
		m = fieldMap(k);
		mk = Object.keys(m).sort().join('');
		if (mk !== wk) continue;
		sc = 0;
		for (f in w) {
			if (f === 'M' && (w[f] >= 3) !== (m[f] >= 3)) sc += 100;
			sc += Math.abs(w[f] - m[f]);
		}
		if (sc < bs) { bs = sc; best = k; }
	}
	return best === null ? null : L.af[best];
}
function widen(pat, f) {
	/* the matched pattern's field widths as the options ask */
	return pat.replace(/'[^']*'|([A-Za-z])\1*/g, function (t, c) {
		if (!c) return t;
		switch (c) {
		case 'y': return f.year === '2-digit' ? 'yy' : 'y';
		case 'M': case 'L':
			/* only within the pattern's own kind: a locale that writes
			 * long months as numbers (ja: M then the month sign) keeps them */
			var want = { numeric: 1, '2-digit': 2, short: 3, long: 4, narrow: 5 }[f.month] || t.length;
			if ((want >= 3) !== (t.length >= 3)) want = t.length >= 3 ? t.length : (f.month === '2-digit' ? 2 : 1);
			return new Array(want + 1).join(c);
		case 'd': return f.day === '2-digit' ? 'dd' : 'd';
		case 'E': case 'c':
			return f.weekday === 'long' ? 'EEEE' : f.weekday === 'narrow' ? 'EEEEE' : 'E';
		case 'h': case 'H': case 'K': case 'k':
			return f.hour === '2-digit' ? c + c : c;
		}
		return t;
	});
}
var DATE_K = /[GyMdE]/, TIME_K = /[hHms]/;
function locPattern(L, o, f) {
	var idx = { full: 0, long: 1, medium: 2, short: 3 }, s, ds, ts, dp, tp;
	if (o.dateStyle || o.timeStyle) {
		dp = o.dateStyle ? L.dt[4 + idx[o.dateStyle]] : null;
		tp = o.timeStyle ? L.dt[idx[o.timeStyle]] : null;
		if (dp && tp)
			return (L.dt.length > 12 ? L.dt[9 + idx[o.dateStyle]] : L.dt[8])
				.replace('{1}', dp).replace('{0}', tp);
		return dp || tp;
	}
	s = skelOf(f);
	dp = bestSkel(L, s);
	if (dp) return widen(dp, f);
	ds = s.replace(/[hHms]/g, '');
	ts = s.replace(/[GyMdE]/g, '');
	if (!ds || !ts) return null;
	dp = bestSkel(L, ds);
	tp = bestSkel(L, ts);
	if (!dp || !tp) return null;
	return L.dt[8].replace('{1}', widen(dp, f)).replace('{0}', widen(tp, f));
}
function locDateParts(o, d, utc, tzName) {
	var L = o.L, pat = o.pat, parts = [], y, mo, da, wd, h, mi, s, ms;
	y = utc ? d.getUTCFullYear() : d.getFullYear();
	mo = utc ? d.getUTCMonth() : d.getMonth();
	da = utc ? d.getUTCDate() : d.getDate();
	wd = utc ? d.getUTCDay() : d.getDay();
	h = utc ? d.getUTCHours() : d.getHours();
	mi = utc ? d.getUTCMinutes() : d.getMinutes();
	s = utc ? d.getUTCSeconds() : d.getSeconds();
	ms = utc ? d.getUTCMilliseconds() : d.getMilliseconds();
	function push(t, v) {
		if (t === 'literal' && parts.length && parts[parts.length - 1].type === 'literal')
			parts[parts.length - 1].value += v;
		else parts.push({ type: t, value: String(v) });
	}
	function names(set, alt, n) {
		var x = L[set] || L[alt];
		return (n >= 5 ? x.n : n === 4 ? x.w : n === 6 ? x.s : x.a) || x.a;
	}
	pat.replace(/'([^']*)'|([A-Za-z])\2*|[^'A-Za-z]+/g, function (t, q, c) {
		var n = t.length;
		if (q !== undefined) { push('literal', q === '' ? "'" : q); return t; }
		if (!c) { push('literal', t); return t; }
		switch (c) {
		case 'G': push('era', L.era ? L.era[y > 0 ? 1 : 0] : (y > 0 ? 'AD' : 'BC')); break;
		case 'y': case 'u': push('year', n === 2 ? pad2(((y % 100) + 100) % 100) : y); break;
		case 'M': case 'L':
			push('month', n === 1 ? mo + 1 : n === 2 ? pad2(mo + 1) :
				names(c === 'L' ? 'ms' : 'mf', 'mf', n)[mo]);
			break;
		case 'd': push('day', n === 2 ? pad2(da) : da); break;
		case 'E': case 'c': case 'e':
			push('weekday', ((c === 'c' && L.ds || L.df)[n >= 6 ? 's' : n === 5 ? 'n' : n === 4 ? 'w' : 'a'] || L.df.a)[wd]);
			break;
		case 'a': case 'b': case 'B': push('dayPeriod', (L.ap || ['AM', 'PM'])[h < 12 ? 0 : 1]); break;
		case 'h': push('hour', n === 2 ? pad2(h % 12 || 12) : (h % 12 || 12)); break;
		case 'H': push('hour', n === 2 ? pad2(h) : h); break;
		case 'K': push('hour', n === 2 ? pad2(h % 12) : h % 12); break;
		case 'k': push('hour', n === 2 ? pad2(h || 24) : (h || 24)); break;
		case 'm': push('minute', n === 2 ? pad2(mi) : mi); break;
		case 's': push('second', n === 2 ? pad2(s) : s); break;
		case 'S': push('fractionalSecond', String(1000 + ms).slice(1, 1 + Math.min(3, n))); break;
		case 'z': case 'v': case 'V': case 'O': case 'Z': case 'X': case 'x':
			push('timeZoneName', tzName); break;
		default: push('literal', t);
		}
		return t;
	});
	return parts;
}

/* relative time and lists */
function patParts(pat, pieces) {
	/* pattern with {0} {1} ... -> parts, pieces being parts arrays */
	var out = [], re = /\{(\d)\}/g, last = 0, m;
	while ((m = re.exec(pat)) !== null) {
		if (m.index > last) out.push({ type: 'literal', value: pat.slice(last, m.index) });
		out = out.concat(pieces[Number(m[1])] || []);
		last = re.lastIndex;
	}
	if (last < pat.length) out.push({ type: 'literal', value: pat.slice(last) });
	return out;
}
function locRt(o, n, u, numParts) {
	var L = o.L, e = L.rt[u + (o.style === 'long' ? '' : '-' + o.style)] ||
		L.rt[u + '-short'] || L.rt[u], neg, cat, pat;
	if (!e) return null;
	if (o.numeric === 'auto' && e.r && e.r[String(n)] !== undefined && !(n === 0 && 1 / n < 0))
		return [{ type: 'literal', value: e.r[String(n)] }];
	neg = n < 0 || (n === 0 && 1 / n < 0);
	cat = pluralOf(L, 'cardinal', String(Math.abs(n)));
	pat = neg ? e.p : e.f;
	if (!pat) return null;
	return patParts(pat[cat] || pat.other, [numParts]);
}
function locList(o, a) {
	var L = o.L, base = o.type === 'disjunction' ? 'or' : o.type === 'unit' ? 'unit' : 'standard',
		P = L.l[base + (o.style === 'long' ? '' : '-' + o.style)] || L.l[base], i, r;
	if (!P) return null;
	var el = a.map(function (x) { return [{ type: 'element', value: x }]; });
	if (el.length === 0) return [];
	if (el.length === 1) return el[0];
	if (el.length === 2) return patParts(P['2'], [el[0], el[1]]);
	r = patParts(P.end, [el[el.length - 2], el[el.length - 1]]);
	for (i = el.length - 3; i > 0; i--) r = patParts(P.middle, [el[i], r]);
	return patParts(P.start, [el[0], r]);
}

/* ---- numbers ---- */
var CURRENCY = { USD: '$', EUR: '\u20ac', GBP: '\u00a3', JPY: '\u00a5',
	INR: '\u20b9', CNY: 'CN\u00a5', CAD: 'CA$', AUD: 'A$', KRW: '\u20a9',
	BRL: 'R$', MXN: 'MX$', ILS: '\u20aa', VND: '\u20ab', TWD: 'NT$',
	NZD: 'NZ$', HKD: 'HK$', PHP: '\u20b1' };
var CURRENCY_NAME = { USD: ['US dollar', 'US dollars'],
	EUR: ['euro', 'euros'], GBP: ['British pound', 'British pounds'],
	JPY: ['Japanese yen', 'Japanese yen'] };
var ZERO_DIGIT_CURRENCY = { JPY: 1, KRW: 1, VND: 1, CLP: 1, ISK: 1 };
var UNITS = {
	byte: ['byte', 'B'], kilobyte: ['kilobyte', 'kB'],
	megabyte: ['megabyte', 'MB'], gigabyte: ['gigabyte', 'GB'],
	terabyte: ['terabyte', 'TB'], petabyte: ['petabyte', 'PB'],
	bit: ['bit', 'bit'], kilobit: ['kilobit', 'kb'],
	megabit: ['megabit', 'Mb'], gigabit: ['gigabit', 'Gb'],
	percent: ['percent', '%'], millisecond: ['millisecond', 'ms'],
	second: ['second', 'sec'], minute: ['minute', 'min'],
	hour: ['hour', 'hr'], day: ['day', 'day'], week: ['week', 'wk'],
	month: ['month', 'mth'], year: ['year', 'yr'],
	millimeter: ['millimeter', 'mm'], centimeter: ['centimeter', 'cm'],
	meter: ['meter', 'm'], kilometer: ['kilometer', 'km'],
	inch: ['inch', 'in'], foot: ['foot', 'ft'], mile: ['mile', 'mi'],
	gram: ['gram', 'g'], kilogram: ['kilogram', 'kg'],
	pound: ['pound', 'lb'], ounce: ['ounce', 'oz'],
	liter: ['liter', 'L'], milliliter: ['milliliter', 'mL'],
	celsius: ['degree Celsius', '\u00b0C'],
	fahrenheit: ['degree Fahrenheit', '\u00b0F'],
	degree: ['degree', 'deg'] };
var PLURAL_IRREGULAR = { foot: 'feet', inch: 'inches',
	'degree Celsius': 'degrees Celsius',
	'degree Fahrenheit': 'degrees Fahrenheit', century: 'centuries' };
function plural(word, n) {
	if (n === 1) return word;
	return PLURAL_IRREGULAR[word] || word + 's';
}

function NumberFormat(l, o) {
	var style, cur, minF, maxF, t;
	if (!new.target) return new NumberFormat(l, o);
	var R = resolve(l);
	o = o == null ? {} : Object(o);
	style = String(opt(o, 'style', 'decimal'));
	if (['decimal', 'percent', 'currency', 'unit'].indexOf(style) < 0)
		throw new RangeError('Value ' + style + ' out of range for Intl.NumberFormat options property style');
	cur = o.currency !== undefined ? String(o.currency).toUpperCase() : undefined;
	if (style === 'currency' && cur === undefined)
		throw new TypeError('Currency code is required with currency style.');
	if (style === 'unit' && o.unit === undefined)
		throw new TypeError('Unit is required with unit style.');
	minF = o.minimumFractionDigits;
	maxF = o.maximumFractionDigits;
	t = style === 'currency' ? (ZERO_DIGIT_CURRENCY[cur] ? 0 : 2) : 0;
	if (minF === undefined) minF = Math.min(t, maxF !== undefined ? +maxF : t);
	if (maxF === undefined) maxF = Math.max(+minF,
		style === 'currency' ? t : style === 'percent' ? 0 : 3);
	minF = +minF;
	maxF = +maxF;
	if (!(minF >= 0 && minF <= 100 && maxF >= minF && maxF <= 100))
		throw new RangeError('maximumFractionDigits value is out of range.');
	mark(this, 'NumberFormat', {
		locale: R.tag, L: R.L, numberingSystem: 'latn', style: style,
		currency: cur, currencyDisplay: opt(o, 'currencyDisplay', 'symbol'),
		currencySign: opt(o, 'currencySign', 'standard'),
		unit: o.unit, unitDisplay: opt(o, 'unitDisplay', 'short'),
		minimumIntegerDigits: +opt(o, 'minimumIntegerDigits', 1),
		minimumFractionDigits: minF, maximumFractionDigits: maxF,
		minimumSignificantDigits: o.minimumSignificantDigits !== undefined ?
			+o.minimumSignificantDigits : undefined,
		maximumSignificantDigits: o.maximumSignificantDigits !== undefined ?
			+o.maximumSignificantDigits : undefined,
		useGrouping: opt(o, 'useGrouping', true) === false ||
			o.useGrouping === 'false' ? false : true,
		notation: String(opt(o, 'notation', 'standard')),
		compactDisplay: String(opt(o, 'compactDisplay', 'short')),
		signDisplay: String(opt(o, 'signDisplay', 'auto')),
		explicitFraction: o.minimumFractionDigits !== undefined ||
			o.maximumFractionDigits !== undefined,
		explicitSig: o.maximumSignificantDigits !== undefined
	});
}

/* digits of |x| as [integer string, fraction string] */
function digits(x, o, sigMax, fracMin, fracMax) {
	var s, i, f, p;
	if (sigMax !== undefined) {
		s = String(Number(x.toPrecision(Math.max(1, Math.min(21, sigMax)))));
		p = s.split('.');
		i = p[0];
		f = p[1] || '';
		if (o.minimumSignificantDigits !== undefined) {
			var have = (i.replace(/^0+/, '') + f).length;
			while (have < o.minimumSignificantDigits) { f += '0'; have++; }
		}
	} else {
		s = x.toFixed(Math.min(100, fracMax));
		p = s.split('.');
		i = p[0];
		f = p[1] || '';
		while (f.length > fracMin && f.charAt(f.length - 1) === '0')
			f = f.slice(0, -1);
	}
	while (i.length < o.minimumIntegerDigits) i = '0' + i;
	return [i, f];
}

function numberParts(nf, n) {
	var o = nf.__o, parts = [], x, neg, sym, scaled = '', d, i, k,
		grp, unitName, uw, plural1, sigMax = o.maximumSignificantDigits,
		fracMax = o.maximumFractionDigits;
	if (typeof n === 'bigint') n = Number(n);
	x = Number(n);
	neg = x < 0 || (x === 0 && 1 / x < 0);
	if (o.style === 'percent') x *= 100;
	x = Math.abs(x);
	function push(type, value) { parts.push({ type: type, value: value }); }

	if (o.notation === 'compact' && isFinite(x)) {
		var sfx = o.compactDisplay === 'long' ?
			[[1e12, ' trillion'], [1e9, ' billion'], [1e6, ' million'], [1e3, ' thousand']] :
			[[1e12, 'T'], [1e9, 'B'], [1e6, 'M'], [1e3, 'K']];
		for (k = 0; k < sfx.length; k++) {
			if (Number(x.toPrecision(2)) >= sfx[k][0]) {
				x /= sfx[k][0];
				scaled = sfx[k][1];
				break;
			}
		}
		if (!o.explicitFraction && !o.explicitSig)
			if (x < 100) sigMax = 2;
			else fracMax = 0;
	}
	/* scientific and engineering: a mantissa and a power of ten */
	var expo = null, estep = o.notation === 'engineering' ? 3 : 1;
	if ((o.notation === 'scientific' || o.notation === 'engineering') &&
			isFinite(x)) {
		expo = 0;
		if (x !== 0) {
			expo = Math.floor(Math.log(x) / Math.LN10);
			if (Math.pow(10, expo) > x) expo--;
			if (Math.pow(10, expo + 1) <= x) expo++;
			expo = Math.floor(expo / estep) * estep;
			x = x / Math.pow(10, expo);
		}
	}
	/* sign */
	var showSign = o.signDisplay === 'always' ||
		(o.signDisplay === 'exceptZero' && x !== 0) ||
		((o.signDisplay === 'auto' || o.signDisplay === 'negative') && neg &&
			!(o.signDisplay === 'negative' && x === 0));
	if (o.signDisplay === 'never') showSign = false;
	var accounting = o.currencySign === 'accounting' && neg &&
		o.style === 'currency' && showSign;
	if (accounting) push('literal', '(');
	else if (showSign) push(neg ? 'minusSign' : 'plusSign', neg ? '-' : '+');

	if (o.style === 'currency') {
		sym = o.currencyDisplay === 'code' ? o.currency + NBSP :
			o.currencyDisplay === 'name' ? '' :
			(CURRENCY[o.currency] || o.currency + NBSP);
		if (o.currencyDisplay === 'narrowSymbol' && CURRENCY[o.currency])
			sym = CURRENCY[o.currency].replace(/^[A-Z]+/, '');
		if (sym) push('currency', sym);
	}
	if (isNaN(x)) {
		push('nan', 'NaN');
	} else if (!isFinite(x)) {
		push('infinity', '\u221e');
	} else {
		d = digits(x, o, sigMax, scaled && !o.explicitFraction ? 0 :
			o.minimumFractionDigits, fracMax);
		/* rounding carried the mantissa to 10 (or 1000) */
		if (expo !== null && d[0].length > estep) {
			x = x / Math.pow(10, estep);
			expo += estep;
			d = digits(x, o, sigMax, o.minimumFractionDigits, fracMax);
		}
		i = d[0];
		grp = o.useGrouping && i.length > 3;
		if (grp) {
			var first = i.length % 3 || 3;
			push('integer', i.slice(0, first));
			for (k = first; k < i.length; k += 3) {
				push('group', ',');
				push('integer', i.slice(k, k + 3));
			}
		} else {
			push('integer', i);
		}
		if (d[1]) {
			push('decimal', '.');
			push('fraction', d[1]);
		}
		plural1 = d[1] === '' && d[0] === '1' && !expo;
		if (expo !== null) {
			push('exponentSeparator', 'E');
			if (expo < 0) push('exponentMinusSign', '-');
			push('exponentInteger', String(Math.abs(expo)));
		}
	}
	if (scaled.charAt(0) === ' ') {
		push('literal', ' ');
		push('compact', scaled.slice(1));
	} else if (scaled) {
		push('compact', scaled);
	}
	if (o.style === 'percent') push('percentSign', '%');
	if (o.style === 'currency' && o.currencyDisplay === 'name') {
		var cn = CURRENCY_NAME[o.currency] || [o.currency, o.currency];
		push('literal', ' ');
		push('currency', plural1 ? cn[0] : cn[1]);
	}
	if (o.style === 'unit') {
		var units = String(o.unit).split('-per-');
		uw = units.map(function (u, j) {
			var e = UNITS[u] || [u, u];
			if (o.unitDisplay === 'long')
				return j === 0 ? plural(e[0], plural1 ? 1 : 2) : e[0];
			return e[1];
		});
		unitName = o.unitDisplay === 'long' ? uw.join(' per ') : uw.join('/');
		if (o.unit === 'percent' && o.unitDisplay !== 'long') {
			push('unit', '%');
		} else {
			if (o.unitDisplay !== 'long' && /^(day|week|month|year)$/.test(units[0]) && units.length === 1)
				unitName = plural1 ? unitName : unitName + 's';
			push('literal', o.unitDisplay === 'narrow' && unitName.length <= 2 ? '' : ' ');
			push('unit', unitName);
		}
	}
	if (accounting) push('literal', ')');
	return o.L ? locNumber(parts, o, o.L) : parts;
}
function joinParts(p) {
	var s = '', i;
	for (i = 0; i < p.length; i++) s += p[i].value;
	return s;
}
cls('NumberFormat', NumberFormat, {
	formatToParts: function (n) {
		needNew(this, 'NumberFormat');
		return numberParts(this, n);
	},
	resolvedOptions: function () {
		var o = this.__o, r = {}, k;
		needNew(this, 'NumberFormat');
		for (k in o) if (o[k] !== undefined && k.indexOf('explicit') !== 0 && k !== 'L')
			r[k] = o[k];
		return r;
	},
	formatRange: function (a, b) {
		return this.format(a) + '\u2013' + this.format(b);
	}
});
D(NumberFormat.prototype, 'format', { configurable: true, get: function () {
	var self = this;
	needNew(this, 'NumberFormat');
	if (!this.__f) hide(this, '__f', function (n) {
		return joinParts(numberParts(self, n));
	});
	return this.__f;
} });

/* ---- plural rules ---- */
function PluralRules(l, o) {
	if (!new.target) throw new TypeError("Constructor Intl.PluralRules requires 'new'");
	var R = resolve(l);
	var mnfd = opt(o, 'minimumFractionDigits', undefined),
		mxfd = opt(o, 'maximumFractionDigits', undefined),
		mnsd = opt(o, 'minimumSignificantDigits', undefined),
		mxsd = opt(o, 'maximumSignificantDigits', undefined), r;
	r = { locale: R.tag, L: R.L, type: opt(o, 'type', 'cardinal'),
		minimumIntegerDigits: Number(opt(o, 'minimumIntegerDigits', 1)) };
	if (mnsd !== undefined || mxsd !== undefined) {
		r.minimumSignificantDigits = mnsd === undefined ? 1 : Number(mnsd);
		r.maximumSignificantDigits = mxsd === undefined ? 21 : Number(mxsd);
		if (r.minimumSignificantDigits > r.maximumSignificantDigits)
			throw new RangeError('maximumSignificantDigits is out of range');
	} else {
		r.minimumFractionDigits = mnfd === undefined ? 0 : Number(mnfd);
		r.maximumFractionDigits = mxfd === undefined ?
			Math.max(r.minimumFractionDigits, 3) : Number(mxfd);
		if (r.minimumFractionDigits > r.maximumFractionDigits)
			throw new RangeError('maximumFractionDigits is out of range');
	}
	mark(this, 'PluralRules', r);
}
/* the number as it would be formatted: what the plural operands see */
function pluralDigits(o, n) {
	var s;
	if (o.minimumSignificantDigits !== undefined) {
		s = Number(Math.abs(n).toPrecision(o.maximumSignificantDigits)).toString();
		var sig = s.replace('.', '').replace(/^0+/, '').length;
		if (sig < o.minimumSignificantDigits) {
			var need = o.minimumSignificantDigits - sig;
			s += (s.indexOf('.') < 0 ? '.' : '') + new Array(need + 1).join('0');
		}
		return s;
	}
	s = Math.abs(n).toFixed(o.maximumFractionDigits);
	if (s.indexOf('.') >= 0) {
		s = s.replace(/0+$/, '');
		var f = s.length - s.indexOf('.') - 1;
		if (f < o.minimumFractionDigits) s += new Array(o.minimumFractionDigits - f + 1).join('0');
		s = s.replace(/\.$/, '');
	} else if (o.minimumFractionDigits > 0) {
		s += '.' + new Array(o.minimumFractionDigits + 1).join('0');
	}
	return s;
}
cls('PluralRules', PluralRules, {
	select: function (n) {
		n = Number(n);
		if (!isFinite(n)) return 'other';
		var o = this.__o, s = pluralDigits(o, n), dot = s.indexOf('.'),
			i = dot < 0 ? s : s.slice(0, dot), v = dot < 0 ? 0 : s.length - dot - 1;
		if (o.L) return pluralOf(o.L, o.type, s);
		if (o.type === 'ordinal') {
			var a = Number(i), t = a % 10, h = a % 100;
			if (t === 1 && h !== 11) return 'one';
			if (t === 2 && h !== 12) return 'two';
			if (t === 3 && h !== 13) return 'few';
			return 'other';
		}
		return i === '1' && v === 0 ? 'one' : 'other';
	},
	selectRange: function (a, b) { return this.select(b); },
	resolvedOptions: function () {
		var o = this.__o, r = { locale: o.locale, type: o.type,
			minimumIntegerDigits: o.minimumIntegerDigits }, k;
		for (k in o) if (/Digits$/.test(k)) r[k] = o[k];
		r.pluralCategories = o.L ? categories(o.L, o.type) : o.type === 'ordinal' ?
			['few', 'one', 'two', 'other'] : ['one', 'other'];
		r.roundingIncrement = 1;
		r.roundingMode = 'halfExpand';
		r.roundingPriority = 'auto';
		r.trailingZeroDisplay = 'auto';
		return r;
	}
});

/* ---- dates ---- */
var MONTHS = ['January', 'February', 'March', 'April', 'May', 'June',
	'July', 'August', 'September', 'October', 'November', 'December'];
var DAYS = ['Sunday', 'Monday', 'Tuesday', 'Wednesday', 'Thursday',
	'Friday', 'Saturday'];
var STYLES = {
	date: {
		full: { weekday: 'long', year: 'numeric', month: 'long', day: 'numeric' },
		long: { year: 'numeric', month: 'long', day: 'numeric' },
		medium: { year: 'numeric', month: 'short', day: 'numeric' },
		short: { year: '2-digit', month: 'numeric', day: 'numeric' } },
	time: {
		full: { hour: 'numeric', minute: '2-digit', second: '2-digit', timeZoneName: 'short' },
		long: { hour: 'numeric', minute: '2-digit', second: '2-digit', timeZoneName: 'short' },
		medium: { hour: 'numeric', minute: '2-digit', second: '2-digit' },
		short: { hour: 'numeric', minute: '2-digit' } }
};
var FIELDS = ['weekday', 'era', 'year', 'month', 'day', 'dayPeriod', 'hour',
	'minute', 'second', 'fractionalSecondDigits', 'timeZoneName'];

function DateTimeFormat(l, o) {
	var r = {}, k, any = false, tz;
	if (!new.target) return new DateTimeFormat(l, o);
	var R = resolve(l);
	o = o == null ? {} : Object(o);
	for (k = 0; k < FIELDS.length; k++) {
		if (o[FIELDS[k]] !== undefined) {
			r[FIELDS[k]] = o[FIELDS[k]];
			any = true;
		}
	}
	if (o.dateStyle !== undefined || o.timeStyle !== undefined) {
		if (any) throw new TypeError("Can't set option " + 'dateStyle with other date-time fields');
		if (o.dateStyle) for (k in STYLES.date[o.dateStyle]) r[k] = STYLES.date[o.dateStyle][k];
		if (o.timeStyle) for (k in STYLES.time[o.timeStyle]) r[k] = STYLES.time[o.timeStyle][k];
		if (!STYLES.date[o.dateStyle] && o.dateStyle !== undefined ||
				!STYLES.time[o.timeStyle] && o.timeStyle !== undefined)
			throw new RangeError('Invalid dateStyle or timeStyle');
	} else if (!any) {
		r.year = 'numeric';
		r.month = 'numeric';
		r.day = 'numeric';
	}
	tz = o.timeZone !== undefined ? String(o.timeZone) : undefined;
	if (tz !== undefined && /^(utc|gmt|etc\/utc|etc\/gmt)$/i.test(tz)) tz = 'UTC';
	r.hour12 = o.hourCycle === 'h23' || o.hourCycle === 'h24' ? false :
		o.hour12 !== undefined ? !!o.hour12 : R.L ? /[hK]/.test(R.L.dt[3]) : true;
	mark(this, 'DateTimeFormat', { f: r, tz: tz, locale: R.tag, L: R.L,
		pat: R.L ? locPattern(R.L, o, r) : null,
		dateStyle: o.dateStyle, timeStyle: o.timeStyle });
}

function pad2(n) { return n < 10 ? '0' + n : String(n); }
function tzOffsetName(off) {
	/* off: minutes east of UTC */
	if (off === 0) return 'UTC';
	var s = off > 0 ? '+' : '-', a = Math.abs(off);
	return 'GMT' + s + Math.floor(a / 60) + (a % 60 ? ':' + pad2(a % 60) : '');
}
function dateParts(dtf, date) {
	var o = dtf.__o, f = o.f, d, utc, y, mo, da, wd, h, mi, s, ms, parts = [],
		textMonth, h12;
	if (date === undefined) date = Date.now();
	d = new Date(typeof date === 'object' && date !== null ? date.valueOf() : Number(date));
	if (isNaN(d.getTime())) throw new RangeError('Invalid time value');
	utc = o.tz === 'UTC';
	y = utc ? d.getUTCFullYear() : d.getFullYear();
	mo = utc ? d.getUTCMonth() : d.getMonth();
	da = utc ? d.getUTCDate() : d.getDate();
	wd = utc ? d.getUTCDay() : d.getDay();
	h = utc ? d.getUTCHours() : d.getHours();
	mi = utc ? d.getUTCMinutes() : d.getMinutes();
	s = utc ? d.getUTCSeconds() : d.getSeconds();
	ms = utc ? d.getUTCMilliseconds() : d.getMilliseconds();
	if (o.L && o.pat)
		return locDateParts(o, d, utc, utc ? 'UTC' : tzOffsetName(-d.getTimezoneOffset()));
	function push(t, v) { parts.push({ type: t, value: String(v) }); }
	function lit(v) {
		if (parts.length) push('literal', v);
	}
	function yearText() {
		return f.year === '2-digit' ? pad2(y % 100) : String(y);
	}
	function monthText() {
		switch (f.month) {
		case 'long': return MONTHS[mo];
		case 'short': return MONTHS[mo].slice(0, 3);
		case 'narrow': return MONTHS[mo].charAt(0);
		case '2-digit': return pad2(mo + 1);
		}
		return String(mo + 1);
	}
	function dayText() { return f.day === '2-digit' ? pad2(da) : String(da); }
	if (f.weekday) {
		push('weekday', f.weekday === 'long' ? DAYS[wd] :
			f.weekday === 'short' ? DAYS[wd].slice(0, 3) : DAYS[wd].charAt(0));
	}
	textMonth = f.month && f.month !== 'numeric' && f.month !== '2-digit';
	if (textMonth) {
		lit(', ');
		push('month', monthText());
		if (f.day) { push('literal', ' '); push('day', dayText()); }
		if (f.year) { push('literal', f.day ? ', ' : ' '); push('year', yearText()); }
	} else if (f.month || f.day || f.year) {
		lit(', ');
		if (f.month) push('month', monthText());
		if (f.day) { if (f.month) push('literal', '/'); push('day', dayText()); }
		if (f.year) { if (f.month || f.day) push('literal', '/'); push('year', yearText()); }
	}
	if (f.hour || f.minute || f.second) {
		lit(', ');
		h12 = f.hour12;
		if (f.hour) {
			var hv = h12 ? (h % 12 || 12) : h;
			push('hour', f.hour === '2-digit' || (!h12 && (f.minute || f.second)) ? pad2(hv) : hv);
		}
		if (f.minute) {
			if (f.hour) push('literal', ':');
			push('minute', f.hour || f.minute === '2-digit' ? pad2(mi) : mi);
		}
		if (f.second) {
			if (f.hour || f.minute) push('literal', ':');
			push('second', f.hour || f.minute || f.second === '2-digit' ? pad2(s) : s);
		}
		if (f.fractionalSecondDigits) {
			push('literal', '.');
			push('fractionalSecond', String(1000 + ms).slice(1, 1 + (+f.fractionalSecondDigits)));
		}
		if (f.hour && h12) {
			push('literal', ' ');
			push('dayPeriod', h < 12 ? 'AM' : 'PM');
		}
	}
	if (f.timeZoneName) {
		push('literal', ' ');
		push('timeZoneName', utc ? 'UTC' : tzOffsetName(-d.getTimezoneOffset()));
	}
	if (!parts.length) push('literal', '');
	return parts;
}
cls('DateTimeFormat', DateTimeFormat, {
	formatToParts: function (d) {
		needNew(this, 'DateTimeFormat');
		return dateParts(this, d);
	},
	formatRange: function (a, b) {
		return this.format(a) + ' \u2013 ' + this.format(b);
	},
	formatRangeToParts: function (a, b) {
		var p = dateParts(this, a).map(function (x) { x.source = 'startRange'; return x; });
		p.push({ type: 'literal', value: ' \u2013 ', source: 'shared' });
		return p.concat(dateParts(this, b).map(function (x) { x.source = 'endRange'; return x; }));
	},
	resolvedOptions: function () {
		var o = this.__o, r = { locale: o.locale, calendar: 'gregory',
			numberingSystem: 'latn',
			timeZone: o.tz || (g.__nsTimeZone || 'UTC') }, k;
		needNew(this, 'DateTimeFormat');
		if (o.dateStyle) r.dateStyle = o.dateStyle;
		if (o.timeStyle) r.timeStyle = o.timeStyle;
		for (k in o.f) if (k !== 'hour12' || o.f.hour) r[k] = o.f[k];
		if (o.f.hour) r.hourCycle = o.f.hour12 ? 'h12' : 'h23';
		return r;
	}
});
D(DateTimeFormat.prototype, 'format', { configurable: true, get: function () {
	var self = this;
	needNew(this, 'DateTimeFormat');
	if (!this.__f) hide(this, '__f', function (d) {
		return joinParts(dateParts(self, d));
	});
	return this.__f;
} });

/* ---- relative time ---- */
var RT_UNITS = ['second', 'minute', 'hour', 'day', 'week', 'month',
	'quarter', 'year'];
var RT_SHORT = { second: 'sec.', minute: 'min.', hour: 'hr.', day: 'day',
	week: 'wk.', month: 'mo.', quarter: 'qtr.', year: 'yr.' };
var RT_AUTO = {
	day: { '-2': null, '-1': 'yesterday', 0: 'today', 1: 'tomorrow' },
	year: { '-1': 'last year', 0: 'this year', 1: 'next year' },
	quarter: { '-1': 'last quarter', 0: 'this quarter', 1: 'next quarter' },
	month: { '-1': 'last month', 0: 'this month', 1: 'next month' },
	week: { '-1': 'last week', 0: 'this week', 1: 'next week' },
	hour: { 0: 'this hour' }, minute: { 0: 'this minute' },
	second: { 0: 'now' } };
function RelativeTimeFormat(l, o) {
	if (!new.target) throw new TypeError("Constructor Intl.RelativeTimeFormat requires 'new'");
	var R = resolve(l);
	mark(this, 'RelativeTimeFormat', { locale: R.tag, L: R.L,
		style: String(opt(o, 'style', 'long')),
		numeric: String(opt(o, 'numeric', 'always')),
		numberingSystem: 'latn' });
}
function rtParts(rtf, v, unit) {
	var o = rtf.__o, u, n, neg, word, num, nf;
	u = String(unit).replace(/s$/, '');
	if (RT_UNITS.indexOf(u) < 0) throw new RangeError('Invalid unit argument for format() \'' + unit + '\'');
	n = Number(v);
	if (!isFinite(n)) throw new RangeError('Invalid value');
	if (!o.L && o.numeric === 'auto' && RT_AUTO[u] && RT_AUTO[u][n] && !(n === 0 && 1 / n < 0))
		return [{ type: 'literal', value: RT_AUTO[u][n] }];
	neg = n < 0 || (n === 0 && 1 / n < 0);
	n = Math.abs(n);
	nf = new NumberFormat(o.locale);
	num = numberParts(nf, n).map(function (p) { p.unit = u; return p; });
	if (o.L) {
		var lp = locRt(o, neg ? (n === 0 ? -0 : -n) : n, u, num);
		if (lp) return lp;
	}
	if (o.style === 'long') word = plural(u, n);
	else word = u === 'day' ? plural('day', n) :
		u === 'quarter' ? (n === 1 ? 'qtr.' : 'qtrs.') : RT_SHORT[u];
	if (neg) return num.concat([{ type: 'literal', value: ' ' + word + ' ago' }]);
	return [{ type: 'literal', value: 'in ' }].concat(num,
		[{ type: 'literal', value: ' ' + word }]);
}
cls('RelativeTimeFormat', RelativeTimeFormat, {
	format: function (v, u) { return joinParts(rtParts(this, v, u)); },
	formatToParts: function (v, u) { return rtParts(this, v, u); },
	resolvedOptions: function () {
		var o = this.__o;
		return { locale: o.locale, style: o.style, numeric: o.numeric,
			numberingSystem: 'latn' };
	}
});

/* ---- lists ---- */
function ListFormat(l, o) {
	if (!new.target) throw new TypeError("Constructor Intl.ListFormat requires 'new'");
	var R = resolve(l);
	mark(this, 'ListFormat', { locale: R.tag, L: R.L,
		type: String(opt(o, 'type', 'conjunction')),
		style: String(opt(o, 'style', 'long')) });
}
function listParts(lf, list) {
	var o = lf.__o, a = [], parts = [], i, word;
	if (list != null) {
		var it = list[Symbol.iterator] ? list : Array.prototype.slice.call(list);
		for (var x of it) {
			if (typeof x !== 'string') throw new TypeError('Iterable yielded ' + x + ' which is not a string');
			a.push(x);
		}
	}
	if (o.L) {
		var lr = locList(o, a);
		if (lr) return lr;
	}
	word = o.type === 'disjunction' ? 'or' : o.type === 'unit' ? '' :
		o.style === 'long' ? 'and' : '&';
	for (i = 0; i < a.length; i++) {
		if (i > 0) {
			var last = i === a.length - 1, sep;
			if (o.type === 'unit')
				sep = o.style === 'narrow' ? ' ' : ', ';
			else if (!last)
				sep = ', ';
			else
				sep = (a.length > 2 ? ', ' : ' ') + word + ' ';
			parts.push({ type: 'literal', value: sep });
		}
		parts.push({ type: 'element', value: a[i] });
	}
	return parts;
}
cls('ListFormat', ListFormat, {
	format: function (l) { return joinParts(listParts(this, l)); },
	formatToParts: function (l) { return listParts(this, l); },
	resolvedOptions: function () {
		return { locale: this.__o.locale, type: this.__o.type, style: this.__o.style };
	}
});

/* ---- collation ---- */
function Collator(l, o) {
	if (!new.target) return new Collator(l, o);
	var R = resolve(l);
	mark(this, 'Collator', { locale: R.tag,
		usage: String(opt(o, 'usage', 'sort')),
		sensitivity: String(opt(o, 'sensitivity', 'variant')),
		ignorePunctuation: !!opt(o, 'ignorePunctuation', false),
		numeric: !!opt(o, 'numeric', false),
		caseFirst: String(opt(o, 'caseFirst', 'false')),
		collation: 'default' });
}
function fold(s, o) {
	s = String(s);
	if (o.ignorePunctuation) s = s.replace(/[\s!-\/:-@\[-`{-~]/g, '');
	if (s.normalize && (o.sensitivity === 'base' || o.sensitivity === 'case'))
		s = s.normalize('NFD').replace(/[\u0300-\u036f]/g, '');
	if (o.sensitivity === 'base' || o.sensitivity === 'accent')
		s = s.toLowerCase();
	return s;
}
function collate(c, a, b) {
	var o = c.__o, x = fold(a, o), y = fold(b, o), re = /(\d+)|(\D+)/g,
		xa, ya, i, r;
	if (o.numeric) {
		xa = x.match(re) || [];
		ya = y.match(re) || [];
		for (i = 0; i < xa.length && i < ya.length; i++) {
			if (/^\d/.test(xa[i]) && /^\d/.test(ya[i])) {
				r = Number(xa[i]) - Number(ya[i]);
				if (r) return r < 0 ? -1 : 1;
			} else if (xa[i] !== ya[i]) {
				r = xa[i].toLowerCase() < ya[i].toLowerCase() ? -1 :
					xa[i].toLowerCase() > ya[i].toLowerCase() ? 1 :
					xa[i] < ya[i] ? 1 : -1;
				return r;
			}
		}
		return xa.length === ya.length ? 0 : xa.length < ya.length ? -1 : 1;
	}
	if (x === y) return 0;
	r = x.toLowerCase() < y.toLowerCase() ? -1 :
		x.toLowerCase() > y.toLowerCase() ? 1 : 0;
	if (r) return r;
	/* same letters: lower case first, as ICU's root order */
	return x < y ? 1 : -1;
}
cls('Collator', Collator, {
	resolvedOptions: function () {
		var o = this.__o, r = {}, k;
		for (k in o) r[k] = o[k];
		return r;
	}
});
D(Collator.prototype, 'compare', { configurable: true, get: function () {
	var self = this;
	needNew(this, 'Collator');
	if (!this.__f) hide(this, '__f', function (a, b) {
		return collate(self, a, b);
	});
	return this.__f;
} });

/* ---- segmentation ---- */
function Segmenter(l, o) {
	if (!new.target) throw new TypeError("Constructor Intl.Segmenter requires 'new'");
	var R = resolve(l);
	mark(this, 'Segmenter', { locale: R.tag,
		granularity: String(opt(o, 'granularity', 'grapheme')) });
}
var RE_GRAPHEME, RE_WORD, RE_SENTENCE = /[^.!?\u3002]+(?:[.!?\u3002]+|$)\s*|[.!?\u3002]+\s*/g;
try {
	RE_GRAPHEME = new RegExp('\\r\\n|(?:\\p{Regional_Indicator}{2})|' +
		'(?:\\P{M}\\p{M}*(?:\\u200d\\P{M}\\p{M}*)*)', 'gu');
	RE_WORD = new RegExp("[\\p{L}\\p{N}_]+(?:['\u2019.][\\p{L}\\p{N}_]+)*|\\s+|[^\\s\\p{L}\\p{N}_]", 'gu');
} catch (e) {
	RE_GRAPHEME = /[\ud800-\udbff][\udc00-\udfff]|[\s\S]/g;
	RE_WORD = /[A-Za-z0-9_\u00c0-\uffff]+(?:['\u2019.][A-Za-z0-9_\u00c0-\uffff]+)*|\s+|[^\sA-Za-z0-9_]/g;
}
function segmentsOf(sg, str) {
	var gran = sg.__o.granularity, re, m, out = [], wordLike;
	str = String(str);
	re = gran === 'word' ? RE_WORD : gran === 'sentence' ? RE_SENTENCE : RE_GRAPHEME;
	re.lastIndex = 0;
	while ((m = re.exec(str)) !== null) {
		if (m[0] === '') { re.lastIndex++; continue; }
		var seg = { segment: m[0], index: m.index, input: str };
		if (gran === 'word') {
			wordLike = /[^\s!-\/:-@\[-`{-~\u2000-\u206f]/.test(m[0]);
			seg.isWordLike = wordLike;
		}
		out.push(seg);
	}
	return out;
}
cls('Segmenter', Segmenter, {
	segment: function (str) {
		var list = segmentsOf(this, str), res = {};
		hide(res, 'containing', function (i) {
			var k;
			i = i === undefined ? 0 : Number(i);
			for (k = 0; k < list.length; k++)
				if (i >= list[k].index && i < list[k].index + list[k].segment.length)
					return list[k];
			return undefined;
		});
		hide(res, Symbol.iterator, function () {
			var k = 0;
			return { next: function () {
				return k < list.length ? { value: list[k++], done: false } :
					{ value: undefined, done: true };
			}, [Symbol.iterator]: function () { return this; } };
		});
		return res;
	},
	resolvedOptions: function () {
		return { locale: this.__o.locale, granularity: this.__o.granularity };
	}
});

/* ---- locales and names ---- */
var LIKELY = { en: 'en-Latn-US', fr: 'fr-Latn-FR', de: 'de-Latn-DE',
	es: 'es-Latn-ES', ja: 'ja-Jpan-JP', zh: 'zh-Hans-CN', ru: 'ru-Cyrl-RU',
	pt: 'pt-Latn-BR', it: 'it-Latn-IT', ko: 'ko-Kore-KR', ar: 'ar-Arab-EG' };
function Locale(tag, o) {
	var p, t;
	if (!new.target) throw new TypeError("Constructor Intl.Locale requires 'new'");
	if (tag instanceof Locale) tag = tag.toString();
	if (typeof tag !== 'string' && !(tag instanceof Object))
		throw new TypeError('First argument to Intl.Locale constructor can\'t be empty or missing');
	t = locales(String(tag))[0];
	p = t.split('-');
	var r = { language: p[0].toLowerCase(), script: undefined, region: undefined,
		variants: [], ext: '' }, k, ext = -1;
	/* subtags up to the first singleton; extensions (-u-, -t-, -x-) kept */
	for (k = 1; k < p.length; k++) {
		if (p[k].length === 1) { ext = k; break; }
		if (/^[A-Za-z]{4}$/.test(p[k]) && !r.region && !r.variants.length)
			r.script = p[k].charAt(0).toUpperCase() + p[k].slice(1).toLowerCase();
		else if (/^([A-Za-z]{2}|\d{3})$/.test(p[k]) && !r.variants.length)
			r.region = p[k].toUpperCase();
		else r.variants.push(p[k].toLowerCase());
	}
	if (ext > 0) {
		r.ext = p.slice(ext).join('-').toLowerCase();
		var um = /(?:^|-)u((?:-[a-z0-9]{2,8})+)/.exec(r.ext.split(/-x-/)[0]), kw, j;
		if (um) {
			kw = um[1].slice(1).split('-');
			for (j = 0; j < kw.length - 1; j++) {
				if (kw[j] === 'ca') r.calendar = r.calendar || kw[j + 1];
				if (kw[j] === 'hc') r.hourCycle = r.hourCycle || kw[j + 1];
				if (kw[j] === 'nu') r.numberingSystem = r.numberingSystem || kw[j + 1];
				if (kw[j] === 'co') r.collation = r.collation || kw[j + 1];
			}
		}
	}
	if (o) {
		if (o.language) r.language = String(o.language);
		if (o.script) r.script = String(o.script);
		if (o.region) r.region = String(o.region);
	}
	r.calendar = opt(o, 'calendar', r.calendar);
	r.hourCycle = opt(o, 'hourCycle', r.hourCycle);
	r.numberingSystem = opt(o, 'numberingSystem', r.numberingSystem);
	mark(this, 'Locale', r);
}
function localeBase(r) {
	var b = [r.language, r.script, r.region].concat(r.variants || [])
		.filter(Boolean).join('-');
	return r.ext ? b + '-' + r.ext : b;
}
cls('Locale', Locale, {
	toString: function () { return localeBase(this.__o); },
	toJSON: function () { return localeBase(this.__o); },
	maximize: function () {
		var r = this.__o, l = LIKELY[r.language], p;
		if (!l) return new Locale(localeBase(r));
		p = l.split('-');
		return new Locale([r.language, r.script || p[1], r.region || p[2]]
			.concat(r.variants || []).join('-') + (r.ext ? '-' + r.ext : ''));
	},
	minimize: function () { return new Locale(this.__o.language); },
	getCalendars: function () { return ['gregory']; },
	getHourCycles: function () { return ['h12']; },
	getTimeZones: function () { return this.__o.region === 'US' ? ['America/New_York'] : undefined; },
	getWeekInfo: function () { return { firstDay: 7, weekend: [6, 7], minimalDays: 1 }; },
	getTextInfo: function () { return { direction: /^(ar|he|fa|ur)$/.test(this.__o.language) ? 'rtl' : 'ltr' }; }
});
['language', 'script', 'region', 'calendar', 'hourCycle', 'numberingSystem'].forEach(function (k) {
	D(Locale.prototype, k, { configurable: true, get: function () { return this.__o[k]; } });
});
D(Locale.prototype, 'baseName', { configurable: true,
	get: function () {
		var r = this.__o;
		return [r.language, r.script, r.region].concat(r.variants || [])
			.filter(Boolean).join('-');
	} });

var LANG_NAMES = { en: 'English', fr: 'French', de: 'German', es: 'Spanish',
	ja: 'Japanese', zh: 'Chinese', ru: 'Russian', pt: 'Portuguese',
	it: 'Italian', ko: 'Korean', ar: 'Arabic', nl: 'Dutch', sv: 'Swedish',
	pl: 'Polish', tr: 'Turkish', hi: 'Hindi', uk: 'Ukrainian' };
var REGION_NAMES = { US: 'United States', GB: 'United Kingdom', FR: 'France',
	DE: 'Germany', JP: 'Japan', CN: 'China', CA: 'Canada', IN: 'India',
	ES: 'Spain', IT: 'Italy', BR: 'Brazil', RU: 'Russia', AU: 'Australia' };
function DisplayNames(l, o) {
	if (!new.target) throw new TypeError("Constructor Intl.DisplayNames requires 'new'");
	var R = resolve(l);
	if (!o || !o.type) throw new TypeError('Required option type is missing');
	mark(this, 'DisplayNames', { locale: R.tag, type: String(o.type),
		style: String(opt(o, 'style', 'long')),
		fallback: String(opt(o, 'fallback', 'code')) });
}
cls('DisplayNames', DisplayNames, {
	of: function (code) {
		var o = this.__o, c = String(code), n;
		if (o.type === 'language') n = LANG_NAMES[c.split('-')[0].toLowerCase()];
		else if (o.type === 'region') n = REGION_NAMES[c.toUpperCase()];
		else if (o.type === 'currency') n = (CURRENCY_NAME[c.toUpperCase()] || [])[0];
		if (n) return n;
		return o.fallback === 'none' ? undefined : c;
	},
	resolvedOptions: function () {
		var o = this.__o;
		return { locale: o.locale, type: o.type, style: o.style, fallback: o.fallback };
	}
});

var Intl = {};
[['NumberFormat', NumberFormat], ['DateTimeFormat', DateTimeFormat],
	['RelativeTimeFormat', RelativeTimeFormat], ['ListFormat', ListFormat],
	['PluralRules', PluralRules], ['Collator', Collator],
	['Segmenter', Segmenter], ['Locale', Locale],
	['DisplayNames', DisplayNames]].forEach(function (p) {
	hide(Intl, p[0], p[1]);
	D(p[1], 'name', { value: p[0], configurable: true });
});
hide(Intl, 'getCanonicalLocales', function (l) {
	return locales(l).map(function (x) { return new Locale(x).toString(); })
		.filter(function (x, i, a) { return a.indexOf(x) === i; });
});
hide(Intl, 'supportedValuesOf', function (k) {
	switch (String(k)) {
	case 'calendar': return ['gregory'];
	case 'collation': return ['default'];
	case 'currency': return Object.keys(CURRENCY).sort();
	case 'numberingSystem': return ['latn'];
	case 'timeZone': return ['UTC'];
	case 'unit': return Object.keys(UNITS).sort();
	}
	throw new RangeError('Invalid key : ' + k);
});
D(Intl, Symbol.toStringTag, { value: 'Intl', configurable: true });
hide(g, 'Intl', Intl);

/* toLocaleString and friends through the above */
hide(Number.prototype, 'toLocaleString', function (l, o) {
	return new NumberFormat(l, o).format(this.valueOf());
});
if (typeof BigInt === 'function')
	hide(BigInt.prototype, 'toLocaleString', function (l, o) {
		return new NumberFormat(l, o).format(this.valueOf());
	});
function dateWith(o, defs) {
	var r = {}, k, any = false;
	if (o != null) {
		for (k in o) r[k] = o[k];
		for (k = 0; k < FIELDS.length; k++) if (o[FIELDS[k]] !== undefined) any = true;
		if (o.dateStyle || o.timeStyle) any = true;
	}
	if (!any) for (k in defs) r[k] = defs[k];
	return r;
}
hide(Date.prototype, 'toLocaleString', function (l, o) {
	if (isNaN(this.getTime())) return 'Invalid Date';
	return new DateTimeFormat(l, dateWith(o, { year: 'numeric', month: 'numeric',
		day: 'numeric', hour: 'numeric', minute: '2-digit', second: '2-digit' })).format(this);
});
hide(Date.prototype, 'toLocaleDateString', function (l, o) {
	if (isNaN(this.getTime())) return 'Invalid Date';
	return new DateTimeFormat(l, dateWith(o, { year: 'numeric', month: 'numeric',
		day: 'numeric' })).format(this);
});
hide(Date.prototype, 'toLocaleTimeString', function (l, o) {
	if (isNaN(this.getTime())) return 'Invalid Date';
	return new DateTimeFormat(l, dateWith(o, { hour: 'numeric', minute: '2-digit',
		second: '2-digit' })).format(this);
});
hide(String.prototype, 'localeCompare', function (that, l, o) {
	return collate(new Collator(l, o), String(this), String(that));
});
})();
