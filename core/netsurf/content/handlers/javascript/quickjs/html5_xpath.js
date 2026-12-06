/*
 * html5_xpath.js - XPath 1.0 for document.evaluate and XPathEvaluator
 *
 * Loaded on first use (__nsLazy('xpath')) by the stubs in html5_dom.js.
 * Defines XPathEvaluator, XPathExpression, XPathResult and the Document
 * methods evaluate, createExpression and createNSResolver.
 *
 * Written for this port from the XPath 1.0 Recommendation
 * (www.w3.org/TR/1999/REC-xpath-19991116) and the DOM Standard's XPath
 * interfaces; no code was taken from another project.  Not supported:
 * variables ($x throws), the namespace axis (always empty).
 */
(function () {
var g = globalThis;

function synErr(m) {
	var E = g.DOMException;
	return E ? new E('The expression is not a legal expression: ' + m,
		'SyntaxError') : new SyntaxError(m);
}

/* ---- tokens ---- */
var AXES = { 'ancestor': 1, 'ancestor-or-self': 1, 'attribute': 1,
	'child': 1, 'descendant': 1, 'descendant-or-self': 1, 'following': 1,
	'following-sibling': 1, 'namespace': 1, 'parent': 1, 'preceding': 1,
	'preceding-sibling': 1, 'self': 1 };
var NODETYPES = { 'comment': 1, 'text': 1, 'processing-instruction': 1,
	'node': 1 };
/* XML name characters, roughly: ASCII ones, middle dot and U+00C0 up */
function wide(k) {
	/* XML leaves out U+2000-U+206F but for the two joiners, and U+D7FF+
	 * surrogates/private use are let through roughly */
	return k >= 0xc0 && k !== 0xd7 && k !== 0xf7 &&
		!(k >= 0x2000 && k <= 0x206f && k !== 0x200c && k !== 0x200d);
}
function nameStart(c) {
	return /[A-Za-z_]/.test(c) || (c !== '' && wide(c.charCodeAt(0)));
}
function nameCh(c) {
	var k = c === '' ? 0 : c.charCodeAt(0);
	return /[A-Za-z0-9_.\-]/.test(c) || k === 0xb7 || wide(k);
}

function tokenize(s) {
	var t = [], i = 0, n = s.length, c, j, q, prev, op;
	function opContext() {
		/* XPath 3.7: * and names are operators unless at the start or
		 * after @ :: ( [ , or an operator */
		if (!t.length) return false;
		prev = t[t.length - 1];
		if (prev.k === 'op' || prev.k === 'opname') return false;
		return !(prev.v === '@' || prev.v === '::' || prev.v === '(' ||
			prev.v === '[' || prev.v === ',');
	}
	while (i < n) {
		c = s.charAt(i);
		if (c === ' ' || c === '\t' || c === '\r' || c === '\n') { i++; continue; }
		if (c === '"' || c === "'") {
			j = s.indexOf(c, i + 1);
			if (j < 0) throw synErr('unterminated literal');
			t.push({ k: 'lit', v: s.substring(i + 1, j) });
			i = j + 1;
			continue;
		}
		if (/[0-9]/.test(c) || (c === '.' && /[0-9]/.test(s.charAt(i + 1)))) {
			j = i;
			while (j < n && /[0-9]/.test(s.charAt(j))) j++;
			if (s.charAt(j) === '.') {
				j++;
				while (j < n && /[0-9]/.test(s.charAt(j))) j++;
			}
			t.push({ k: 'num', v: parseFloat(s.substring(i, j)) });
			i = j;
			continue;
		}
		if (c === '.' && s.charAt(i + 1) === '.') {
			t.push({ k: 'p', v: '..' }); i += 2; continue;
		}
		if (c === '/' && s.charAt(i + 1) === '/') {
			t.push({ k: 'op', v: '//' }); i += 2; continue;
		}
		if (c === ':' && s.charAt(i + 1) === ':') {
			t.push({ k: 'p', v: '::' }); i += 2; continue;
		}
		if (c === '!' && s.charAt(i + 1) === '=') {
			t.push({ k: 'op', v: '!=' }); i += 2; continue;
		}
		if ((c === '<' || c === '>') && s.charAt(i + 1) === '=') {
			t.push({ k: 'op', v: c + '=' }); i += 2; continue;
		}
		if (c === '*') {
			t.push(opContext() ? { k: 'op', v: '*' } : { k: 'name', v: '*' });
			i++;
			continue;
		}
		if ('/|+-=<>'.indexOf(c) >= 0) {
			t.push({ k: 'op', v: c }); i++; continue;
		}
		if ('()[].@,'.indexOf(c) >= 0) {
			t.push({ k: 'p', v: c }); i++; continue;
		}
		if (c === '$') {
			throw synErr('variables are not supported');
		}
		if (nameStart(c)) {
			j = i + 1;
			while (j < n && nameCh(s.charAt(j))) j++;
			/* QName or prefix:* (a single colon, not ::) */
			if (s.charAt(j) === ':' && s.charAt(j + 1) !== ':') {
				if (s.charAt(j + 1) === '*') j += 2;
				else if (nameStart(s.charAt(j + 1))) {
					j += 2;
					while (j < n && nameCh(s.charAt(j))) j++;
				}
			}
			q = s.substring(i, j);
			op = opContext();
			if (op && (q === 'and' || q === 'or' || q === 'div' ||
					q === 'mod'))
				t.push({ k: 'opname', v: q });
			else
				t.push({ k: 'name', v: q });
			i = j;
			continue;
		}
		throw synErr('unexpected "' + c + '"');
	}
	return t;
}

/* ---- this port's DOM ----
 * A document has no firstChild/childNodes here (its child is reached as
 * documentElement), and el.attributes holds plain {name, value} objects,
 * so attribute nodes are wrapped (one wrapper per element and name, for a
 * stable identity) with nodeType 2 and ownerElement. */
function first(n) {
	if (n.nodeType === 9 && !n.firstChild) return n.documentElement || null;
	return n.firstChild || null;
}
var attrCache = new WeakMap();
function attrsOf(el) {
	var at = el.attributes, out = [], i, a, m, w;
	if (!at || !at.length) return out;
	m = attrCache.get(el);
	if (!m) { m = new Map(); attrCache.set(el, m); }
	for (i = 0; i < at.length; i++) {
		/* (wrapped even when it looks like an Attr: el.attributes makes
		 * new objects on every read, so they have no identity) */
		a = at[i];
		w = m.get(a.name);
		if (!w) {
			w = { nodeType: 2, name: a.name, nodeName: a.name,
				localName: a.localName || a.name,
				namespaceURI: a.namespaceURI || null,
				prefix: a.prefix || null, ownerElement: el,
				parentNode: null, firstChild: null, nextSibling: null };
			m.set(a.name, w);
		}
		w.value = w.nodeValue = w.textContent = String(a.value);
		out.push(w);
	}
	return out;
}

/* ---- values ---- */
function strOf(n) {
	switch (n.nodeType) {
	case 1: case 11: return n.textContent || '';
	case 9: return n.documentElement ? n.documentElement.textContent || '' : '';
	case 2: return n.value;
	default: return n.data !== undefined ? String(n.data) : (n.nodeValue || '');
	}
}
function toStr(v) {
	if (Array.isArray(v)) return v.length ? strOf(v[0]) : '';
	if (typeof v === 'number') {
		if (v !== v) return 'NaN';
		if (v === 0) return '0';
		if (!isFinite(v)) return v > 0 ? 'Infinity' : '-Infinity';
		return String(v);
	}
	return String(v);
}
function toNum(v) {
	if (typeof v === 'number') return v;
	if (typeof v === 'boolean') return v ? 1 : 0;
	var s = toStr(v).trim();
	return /^-?(\d+(\.\d*)?|\.\d+)$/.test(s) ? parseFloat(s) : NaN;
}
function toBool(v) {
	if (Array.isArray(v)) return v.length > 0;
	if (typeof v === 'number') return v !== 0 && v === v;
	if (typeof v === 'string') return v.length > 0;
	return !!v;
}

/* document order: a node's position in a walk of its tree, attributes just
 * after their element */
function sortUnique(a) {
	if (a.length < 2) return a;
	var root = a[0], idx = new Map(), k = 0, out = [], i, seen = new Set();
	while (root.parentNode || root.ownerElement)
		root = root.ownerElement || root.parentNode;
	(function walk(n) {
		var c, at, j;
		idx.set(n, k++);
		if (n.nodeType === 1)
			for (at = attrsOf(n), j = 0; j < at.length; j++) idx.set(at[j], k++);
		for (c = first(n); c; c = c.nextSibling) walk(c);
	})(root);
	for (i = 0; i < a.length; i++)
		if (!seen.has(a[i])) { seen.add(a[i]); out.push(a[i]); }
	out.sort(function (x, y) {
		var p = idx.has(x) ? idx.get(x) : 1e15, q = idx.has(y) ? idx.get(y) : 1e15;
		return p - q;
	});
	return out;
}

/* ---- axes ---- */
function descendants(n, out) {
	var c;
	for (c = first(n); c; c = c.nextSibling) {
		out.push(c);
		descendants(c, out);
	}
}
function axis(name, n) {
	var out = [], p, c, d;
	switch (name) {
	case 'child':
		for (c = first(n); c; c = c.nextSibling) out.push(c);
		break;
	case 'descendant': descendants(n, out); break;
	case 'descendant-or-self': out.push(n); descendants(n, out); break;
	case 'self': out.push(n); break;
	case 'parent':
		p = n.nodeType === 2 ? n.ownerElement : n.parentNode;
		if (p) out.push(p);
		break;
	case 'ancestor-or-self': out.push(n);
		/* fall through */
	case 'ancestor':
		p = n.nodeType === 2 ? n.ownerElement : n.parentNode;
		for (; p; p = p.parentNode) out.push(p);
		break;
	case 'following-sibling':
		if (n.nodeType !== 2)
			for (c = n.nextSibling; c; c = c.nextSibling) out.push(c);
		break;
	case 'preceding-sibling':
		if (n.nodeType !== 2)
			for (c = n.previousSibling; c; c = c.previousSibling) out.push(c);
		break;
	case 'following':
		/* an attribute's following nodes start with its element's content */
		if (n.nodeType === 2 && n.ownerElement) {
			descendants(n.ownerElement, out);
			n = n.ownerElement;
		}
		for (p = n; p; p = p.parentNode)
			for (c = p.nextSibling; c; c = c.nextSibling) {
				out.push(c);
				descendants(c, out);
			}
		break;
	case 'preceding':
		/* reverse document order, ancestors left out */
		for (p = n.nodeType === 2 ? n.ownerElement : n; p; p = p.parentNode)
			for (c = p.previousSibling; c; c = c.previousSibling) {
				d = [];
				descendants(c, d);
				out.push.apply(out, d.reverse());
				out.push(c);
			}
		break;
	case 'attribute':
		if (n.nodeType === 1) out = attrsOf(n);
		break;
	}
	return out;
}
var REVERSE = { 'ancestor': 1, 'ancestor-or-self': 1, 'preceding': 1,
	'preceding-sibling': 1 };

/* ---- node tests ---- */
var XHTML = 'http://www.w3.org/1999/xhtml';
function nameTest(test, ax, resolver) {
	var pre, local = test, ns = null, i = test.indexOf(':'), E;
	if (i > 0) {
		pre = test.substring(0, i);
		local = test.substring(i + 1);
		ns = resolver ? resolver(pre) : null;
		if (ns == null) {
			E = g.DOMException;
			throw E ? new E('The namespace prefix "' + pre +
				'" is not defined.', 'NamespaceError') : new Error(pre);
		}
	}
	var principal = ax === 'attribute' ? 2 : 1;
	return function (n) {
		if (n.nodeType !== principal) return false;
		if (ns !== null && (n.namespaceURI || null) !== ns) return false;
		if (local === '*') return true;
		var ln = n.localName || n.nodeName;
		/* HTML elements match case-insensitively, as in browsers; other
		 * elements need a prefix for their namespace */
		if (ns === null && principal === 1 && n.namespaceURI) {
			if (n.namespaceURI !== XHTML) return false;
			return ln.toLowerCase() === local.toLowerCase();
		}
		return ln === local;
	};
}
function typeTest(type) {
	switch (type) {
	case 'node': return function () { return true; };
	case 'text': return function (n) { return n.nodeType === 3 || n.nodeType === 4; };
	case 'comment': return function (n) { return n.nodeType === 8; };
	default: return function (n) { return n.nodeType === 7; };
	}
}

/* ---- functions ---- */
function ctxNode(c, a) { return a.length ? a[0] : [c.node]; }
var FN = {
	'last': function (c) { return c.size; },
	'position': function (c) { return c.pos; },
	'count': function (c, a) { return a[0].length; },
	'id': function (c, a) {
		var ids = Array.isArray(a[0]) ? a[0].map(strOf).join(' ') : toStr(a[0]),
			doc = c.node.nodeType === 9 ? c.node : c.node.ownerDocument,
			out = [];
		ids.split(/\s+/).forEach(function (id) {
			var e = id && doc && doc.getElementById(id);
			if (e) out.push(e);
		});
		return sortUnique(out);
	},
	'local-name': function (c, a) {
		var s = ctxNode(c, a);
		if (!s.length) return '';
		return s[0].nodeType === 7 ? s[0].target : (s[0].localName || '');
	},
	'namespace-uri': function (c, a) {
		var s = ctxNode(c, a);
		return s.length ? s[0].namespaceURI || '' : '';
	},
	'name': function (c, a) {
		var s = ctxNode(c, a), n;
		if (!s.length) return '';
		n = s[0];
		if (n.nodeType === 1)
			return n.namespaceURI === XHTML ? n.localName : n.nodeName;
		if (n.nodeType === 2) return n.name;
		if (n.nodeType === 7) return n.target;
		return '';
	},
	'string': function (c, a) { return a.length ? toStr(a[0]) : strOf(c.node); },
	'concat': function (c, a) { return a.map(toStr).join(''); },
	'starts-with': function (c, a) { return toStr(a[0]).indexOf(toStr(a[1])) === 0; },
	'contains': function (c, a) { return toStr(a[0]).indexOf(toStr(a[1])) >= 0; },
	'substring-before': function (c, a) {
		var s = toStr(a[0]), i = s.indexOf(toStr(a[1]));
		return i < 0 ? '' : s.substring(0, i);
	},
	'substring-after': function (c, a) {
		var s = toStr(a[0]), t = toStr(a[1]), i = s.indexOf(t);
		return i < 0 ? '' : s.substring(i + t.length);
	},
	'substring': function (c, a) {
		var s = toStr(a[0]), st = Math.round(toNum(a[1])), r = '', i,
			end = a.length > 2 ? st + Math.round(toNum(a[2])) : Infinity;
		if (st !== st || end !== end) return '';
		for (i = 0; i < s.length; i++)
			if (i + 1 >= st && i + 1 < end) r += s.charAt(i);
		return r;
	},
	'string-length': function (c, a) {
		return (a.length ? toStr(a[0]) : strOf(c.node)).length;
	},
	'normalize-space': function (c, a) {
		return (a.length ? toStr(a[0]) : strOf(c.node)).replace(/[ \t\r\n]+/g,
			' ').replace(/^ | $/g, '');
	},
	'translate': function (c, a) {
		var s = toStr(a[0]), f = toStr(a[1]), t = toStr(a[2]), r = '', i, j;
		for (i = 0; i < s.length; i++) {
			j = f.indexOf(s.charAt(i));
			r += j < 0 ? s.charAt(i) : (j < t.length ? t.charAt(j) : '');
		}
		return r;
	},
	'boolean': function (c, a) { return toBool(a[0]); },
	'not': function (c, a) { return !toBool(a[0]); },
	'true': function () { return true; },
	'false': function () { return false; },
	'lang': function (c, a) {
		var l = toStr(a[0]).toLowerCase(), n = c.node, v;
		for (; n; n = n.nodeType === 2 ? n.ownerElement : n.parentNode)
			if (n.nodeType === 1 && n.hasAttribute &&
					(n.hasAttribute('xml:lang') || n.hasAttribute('lang'))) {
				v = (n.getAttribute('xml:lang') || n.getAttribute('lang')).toLowerCase();
				return v === l || v.indexOf(l + '-') === 0;
			}
		return false;
	},
	'number': function (c, a) { return toNum(a.length ? a[0] : [c.node]); },
	'sum': function (c, a) {
		var s = 0;
		a[0].forEach(function (n) { s += toNum(strOf(n)); });
		return s;
	},
	'floor': function (c, a) { return Math.floor(toNum(a[0])); },
	'ceiling': function (c, a) { return Math.ceil(toNum(a[0])); },
	'round': function (c, a) {
		var x = toNum(a[0]);
		return (x !== x || !isFinite(x)) ? x : Math.floor(x + 0.5);
	}
};
var NODESET_ARG = { 'count': 1, 'sum': 1 };

/* ---- comparisons (XPath 3.4) ---- */
function prim(op, x, y) {
	var r;
	if (op === '=' || op === '!=') {
		if (typeof x === 'boolean' || typeof y === 'boolean')
			r = toBool(x) === toBool(y);
		else if (typeof x === 'number' || typeof y === 'number')
			r = toNum(x) === toNum(y);
		else r = toStr(x) === toStr(y);
		return op === '=' ? r : !r;
	}
	x = toNum(x); y = toNum(y);
	return op === '<' ? x < y : op === '>' ? x > y :
		op === '<=' ? x <= y : x >= y;
}
function cmp(op, a, b) {
	var i, j, an = Array.isArray(a), bn = Array.isArray(b), ns, o, v;
	if (an && bn) {
		for (i = 0; i < a.length; i++)
			for (j = 0; j < b.length; j++)
				if (prim(op, strOf(a[i]), strOf(b[j]))) return true;
		return false;
	}
	if (an || bn) {
		ns = an ? a : b;
		o = an ? b : a;
		if (typeof o === 'boolean')
			return an ? prim(op, toBool(ns), o) : prim(op, o, toBool(ns));
		for (i = 0; i < ns.length; i++) {
			v = typeof o === 'number' ? toNum(strOf(ns[i])) : strOf(ns[i]);
			if (an ? prim(op, v, o) : prim(op, o, v)) return true;
		}
		return false;
	}
	return prim(op, a, b);
}

function binop(L, R, op) {
	switch (op) {
	case 'or': return function (c) { return toBool(L(c)) || toBool(R(c)); };
	case 'and': return function (c) { return toBool(L(c)) && toBool(R(c)); };
	case '+': return function (c) { return toNum(L(c)) + toNum(R(c)); };
	case '-': return function (c) { return toNum(L(c)) - toNum(R(c)); };
	case '*': return function (c) { return toNum(L(c)) * toNum(R(c)); };
	case 'div': return function (c) { return toNum(L(c)) / toNum(R(c)); };
	case 'mod': return function (c) { return toNum(L(c)) % toNum(R(c)); };
	default: return function (c) { return cmp(op, L(c), R(c)); };
	}
}

/* ---- parser: each node compiles to function (ctx) -> value ---- */
function compile(src, resolver) {
	var t = tokenize(src), i = 0;
	function peek(o) { return t[i + (o || 0)]; }
	function is(v, o) { var x = peek(o); return !!x && x.v === v && x.k !== 'lit'; }
	function eat(v) {
		if (!is(v)) throw synErr('expected "' + v + '"');
		i++;
	}
	function binary(next, ops) {
		var l = next(), op;
		while (peek() && (peek().k === 'op' || peek().k === 'opname') &&
				ops.indexOf(peek().v) >= 0) {
			op = t[i++].v;
			l = binop(l, next(), op);
		}
		return l;
	}
	function orE() { return binary(andE, ['or']); }
	function andE() { return binary(eqE, ['and']); }
	function eqE() { return binary(relE, ['=', '!=']); }
	function relE() { return binary(addE, ['<', '>', '<=', '>=']); }
	function addE() { return binary(mulE, ['+', '-']); }
	function mulE() { return binary(unE, ['*', 'div', 'mod']); }
	function unE() {
		var e;
		if (is('-') && peek().k === 'op') {
			i++;
			e = unE();
			return function (c) { return -toNum(e(c)); };
		}
		return unionE();
	}
	function unionE() {
		var l = pathE();
		while (is('|') && peek().k === 'op') {
			i++;
			l = (function (L, R) {
				return function (c) {
					var a = L(c), b = R(c);
					if (!Array.isArray(a) || !Array.isArray(b))
						throw new TypeError('XPath union of non-node-sets');
					return sortUnique(a.concat(b));
				};
			})(l, pathE());
		}
		return l;
	}
	function startsPath() {
		var x = peek();
		if (!x) return false;
		if (x.k === 'op') return x.v === '/' || x.v === '//';
		if (x.k === 'p') return x.v === '.' || x.v === '..' || x.v === '@';
		if (x.k === 'name') {
			if (is('::', 1)) return true;
			if (is('(', 1)) return !!NODETYPES[x.v];
			return true;
		}
		return false;
	}
	function pathE() {
		var f, steps;
		if (startsPath()) return locPath();
		f = filterE();
		if (is('/') || is('//')) {
			steps = relSteps();
			return function (c) {
				var s = f(c);
				if (!Array.isArray(s)) throw new TypeError('XPath: not a node-set');
				return applySteps(s, steps);
			};
		}
		return f;
	}
	function filterE() {
		var p = primary(), preds = [];
		while (is('[')) preds.push(pred());
		if (!preds.length) return p;
		return function (c) {
			var s = p(c);
			if (!Array.isArray(s)) throw new TypeError('XPath: not a node-set');
			return filter(s, preds, false);
		};
	}
	function primary() {
		var x = peek(), name, args = [], f;
		if (!x) throw synErr('unexpected end');
		if (x.k === 'lit' || x.k === 'num') {
			i++;
			return function () { return x.v; };
		}
		if (is('(')) {
			i++;
			f = orE();
			eat(')');
			return f;
		}
		if (x.k === 'name' && is('(', 1)) {
			name = x.v;
			i += 2;
			if (!is(')')) {
				args.push(orE());
				while (is(',')) { i++; args.push(orE()); }
			}
			eat(')');
			f = FN[name];
			if (!f) throw synErr('unknown function ' + name + '()');
			return function (c) {
				var v = args.map(function (a) { return a(c); });
				if (NODESET_ARG[name] && !Array.isArray(v[0]))
					throw new TypeError('XPath ' + name + '() needs a node-set');
				return f(c, v);
			};
		}
		throw synErr('unexpected "' + x.v + '"');
	}
	function pred() {
		var e;
		eat('[');
		e = orE();
		eat(']');
		return e;
	}
	function step() {
		var ax = 'child', test, preds = [], x, tgt;
		if (is('.')) { i++; return { ax: 'self', test: typeTest('node'), preds: [] }; }
		if (is('..')) { i++; return { ax: 'parent', test: typeTest('node'), preds: [] }; }
		if (is('@')) { i++; ax = 'attribute'; }
		else if (peek() && peek().k === 'name' && is('::', 1)) {
			ax = peek().v;
			if (!AXES[ax]) throw synErr('unknown axis ' + ax);
			i += 2;
		}
		x = peek();
		if (!x || x.k !== 'name') throw synErr('expected a node test');
		i++;
		if (is('(') && NODETYPES[x.v]) {
			i++;
			if (x.v === 'processing-instruction' && peek() && peek().k === 'lit') {
				tgt = t[i++].v;
				eat(')');
				test = function (n) { return n.nodeType === 7 && n.target === tgt; };
			} else {
				eat(')');
				test = typeTest(x.v);
			}
		} else {
			test = nameTest(x.v, ax, resolver);
		}
		while (is('[')) preds.push(pred());
		return { ax: ax, test: test, preds: preds };
	}
	function relSteps() {
		var steps = [];
		for (;;) {
			if (is('//')) {
				i++;
				steps.push({ ax: 'descendant-or-self', test: typeTest('node'), preds: [] });
			} else if (is('/')) {
				i++;
			}
			steps.push(step());
			if (!is('/') && !is('//')) break;
		}
		return steps;
	}
	function locPath() {
		var abs = false, steps = [], x;
		if (is('/')) {
			abs = true;
			i++;
			x = peek();
			if (!x || !(x.k === 'name' || is('.') || is('..') || is('@')))
				return function (c) { return [rootOf(c.node)]; };
			steps.push(step());
			if (is('/') || is('//')) steps = steps.concat(relSteps());
		} else if (is('//')) {
			abs = true;
			steps = relSteps();
		} else {
			steps.push(step());
			if (is('/') || is('//')) steps = steps.concat(relSteps());
		}
		return function (c) {
			return applySteps([abs ? rootOf(c.node) : c.node], steps);
		};
	}
	var top = orE();
	if (i < t.length) throw synErr('unexpected "' + t[i].v + '"');
	return top;
}

function rootOf(n) {
	while (n.ownerElement || n.parentNode) n = n.ownerElement || n.parentNode;
	return n;
}
/* predicates; nodes are in proximity order (reversed for reverse axes) */
function filter(nodes, preds, reverse) {
	var p, k, out, size, v, ord;
	for (p = 0; p < preds.length; p++) {
		out = [];
		size = nodes.length;
		for (k = 0; k < size; k++) {
			ord = reverse ? size - k : k + 1;
			v = preds[p]({ node: nodes[k], pos: ord, size: size });
			if (typeof v === 'number' ? v === ord : toBool(v)) out.push(nodes[k]);
		}
		nodes = out;
	}
	return nodes;
}
function applySteps(nodes, steps) {
	var s, k, res, cand, st, rev;
	for (s = 0; s < steps.length; s++) {
		st = steps[s];
		rev = !!REVERSE[st.ax];
		res = [];
		for (k = 0; k < nodes.length; k++) {
			cand = axis(st.ax, nodes[k]).filter(st.test);
			if (st.preds.length) {
				if (rev) cand = sortUnique(cand);
				cand = filter(cand, st.preds, rev);
			}
			res.push.apply(res, cand);
		}
		nodes = (nodes.length > 1 || rev) ? sortUnique(res) : res;
	}
	return nodes;
}

/* ---- DOM interfaces ---- */
var T = { ANY_TYPE: 0, NUMBER_TYPE: 1, STRING_TYPE: 2, BOOLEAN_TYPE: 3,
	UNORDERED_NODE_ITERATOR_TYPE: 4, ORDERED_NODE_ITERATOR_TYPE: 5,
	UNORDERED_NODE_SNAPSHOT_TYPE: 6, ORDERED_NODE_SNAPSHOT_TYPE: 7,
	ANY_UNORDERED_NODE_TYPE: 8, FIRST_ORDERED_NODE_TYPE: 9 };
var priv = new WeakMap();

function XPathResult() { throw new TypeError('Illegal constructor'); }
Object.keys(T).forEach(function (k) {
	Object.defineProperty(XPathResult, k, { value: T[k], enumerable: true });
	Object.defineProperty(XPathResult.prototype, k, { value: T[k], enumerable: true });
});
function mkResult(v, type) {
	var r = Object.create(XPathResult.prototype);
	if (type === T.ANY_TYPE)
		type = Array.isArray(v) ? T.UNORDERED_NODE_ITERATOR_TYPE :
			typeof v === 'number' ? T.NUMBER_TYPE :
			typeof v === 'string' ? T.STRING_TYPE : T.BOOLEAN_TYPE;
	else if (type === T.NUMBER_TYPE) v = toNum(v);
	else if (type === T.STRING_TYPE) v = toStr(v);
	else if (type === T.BOOLEAN_TYPE) v = toBool(v);
	else if (type < 0 || type > 9)
		throw new TypeError('Unknown XPathResult type');
	if (type >= 4 && !Array.isArray(v))
		throw new TypeError('The result is not a node set');
	priv.set(r, { type: type, v: v, i: 0 });
	return r;
}
function P(r) {
	var d = priv.get(r);
	if (!d) throw new TypeError('Illegal invocation');
	return d;
}
function getter(name, fn) {
	Object.defineProperty(XPathResult.prototype, name, { get: fn,
		configurable: true, enumerable: true });
}
getter('resultType', function () { return P(this).type; });
getter('numberValue', function () {
	var d = P(this);
	if (d.type !== T.NUMBER_TYPE) throw new TypeError('XPathResult is not a number');
	return d.v;
});
getter('stringValue', function () {
	var d = P(this);
	if (d.type !== T.STRING_TYPE) throw new TypeError('XPathResult is not a string');
	return d.v;
});
getter('booleanValue', function () {
	var d = P(this);
	if (d.type !== T.BOOLEAN_TYPE) throw new TypeError('XPathResult is not a boolean');
	return d.v;
});
getter('singleNodeValue', function () {
	var d = P(this);
	if (d.type !== T.ANY_UNORDERED_NODE_TYPE && d.type !== T.FIRST_ORDERED_NODE_TYPE)
		throw new TypeError('XPathResult is not a single node');
	return d.v.length ? d.v[0] : null;
});
getter('snapshotLength', function () {
	var d = P(this);
	if (d.type !== 6 && d.type !== 7) throw new TypeError('XPathResult is not a snapshot');
	return d.v.length;
});
getter('invalidIteratorState', function () { return false; });
XPathResult.prototype.iterateNext = function () {
	var d = P(this);
	if (d.type !== 4 && d.type !== 5) throw new TypeError('XPathResult is not an iterator');
	return d.i < d.v.length ? d.v[d.i++] : null;
};
XPathResult.prototype.snapshotItem = function (k) {
	var d = P(this);
	if (d.type !== 6 && d.type !== 7) throw new TypeError('XPathResult is not a snapshot');
	k = Number(k);
	return k >= 0 && k < d.v.length ? d.v[k] : null;
};
Object.defineProperty(XPathResult.prototype, Symbol.toStringTag,
	{ value: 'XPathResult', configurable: true });

function resolverFn(r) {
	if (r == null) return null;
	if (typeof r === 'function') return function (p) { return r(p); };
	if (typeof r.lookupNamespaceURI === 'function')
		return function (p) { return r.lookupNamespaceURI(p); };
	return null;
}
function XPathExpression() { throw new TypeError('Illegal constructor'); }
function mkExpr(src, resolver) {
	var e = Object.create(XPathExpression.prototype);
	priv.set(e, compile(String(src), resolverFn(resolver)));
	return e;
}
XPathExpression.prototype.evaluate = function (node, type) {
	var f = priv.get(this);
	if (typeof f !== 'function') throw new TypeError('Illegal invocation');
	if (!node || typeof node.nodeType !== 'number')
		throw new TypeError('XPathExpression.evaluate: not a node');
	return mkResult(f({ node: node, pos: 1, size: 1 }), Number(type) || 0);
};
Object.defineProperty(XPathExpression.prototype, Symbol.toStringTag,
	{ value: 'XPathExpression', configurable: true });

function XPathEvaluator() {
	if (!(this instanceof XPathEvaluator))
		throw new TypeError("Constructor XPathEvaluator requires 'new'");
}
var EV = {
	createExpression: function (expr, resolver) { return mkExpr(expr, resolver); },
	createNSResolver: function (n) { return n; },
	evaluate: function (expr, node, resolver, type) {
		return mkExpr(expr, resolver).evaluate(node, type);
	}
};
/* on Document.prototype and on document itself (whose prototype is not
 * Document.prototype in this port); the html5_dom.js stubs call EV */
Object.keys(EV).forEach(function (k) {
	[XPathEvaluator.prototype, g.Document && g.Document.prototype,
		g.document].forEach(function (o) {
		if (o) Object.defineProperty(o, k, { value: EV[k], writable: true,
			configurable: true });
	});
});
Object.defineProperty(g, '__nsXPathEv', { value: EV, writable: true,
	configurable: true, enumerable: false });
Object.defineProperty(XPathEvaluator.prototype, Symbol.toStringTag,
	{ value: 'XPathEvaluator', configurable: true });

[['XPathResult', XPathResult], ['XPathExpression', XPathExpression],
	['XPathEvaluator', XPathEvaluator]].forEach(function (p) {
	Object.defineProperty(g, p[0], { value: p[1], writable: true,
		configurable: true, enumerable: false });
});
})();
