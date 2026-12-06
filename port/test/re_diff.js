/* re_diff.js - prints what the regexp engine does with many pattern, flag and
 * subject combinations, one line each.  Run it through qjs_run on two builds
 * and diff the output: any changed line is a behaviour change.  It aims at the
 * literal-prefix search in lre_exec, so it mixes patterns that do and don't
 * start with literals with subjects that have near misses, overlaps, wide
 * characters, surrogates and matches at both ends.
 *
 *   qjs_run re_diff.js > out.txt
 */
var bodies = [
	'a', 'ab', 'abc', 'aab', 'aaa', 'ba', 'feature=', 'key=([0-9]+)',
	'a(b)c', 'a(?:b|c)d', 'a(b)?c', '(a)b', '(?:a)b', 'a|b', 'ab|ac', 'a*b',
	'a+b', 'a?b', 'a{2}', 'a{0}b', 'a{0,1}b', 'ab*', 'ab+', 'ab?c', 'ab{2,3}',
	'a.c', 'a[bc]d', '[ab]c', 'a\\d', 'a\\b', '\\ba', 'a\\B', '^a', 'a$', '^$',
	'$', '^', '\\b', '(?=a)ab', 'a(?=b)', 'a(?!b)', '(?!b)a', 'b(?<=ab)',
	'(?<=a)b', '(?<!a)b', 'ab(?<=b)c', 'a(b)\\1', '(a)\\1', 'a(?<n>b)\\k<n>',
	'', '(?:)', 'a()', '()a', 'a(?:)b', 'aa+', 'aa*b', '(?:ab)+', '(?:ab)*c',
	'a.*c', 'a.*?c', 'a[^]c', 'a\\nb', '\\u00e9', 'caf\\u00e9', '\\u0100',
	'\\u0100b', 'a\\u0100', '\\ud83d', '\\ude00', '\\ud83d\\ude00',
	'\\u{1f600}', 'x\\u{1f600}', '\\u{1f600}y', '.', 'a.', 'a..', 'a\\.b',
	'A', 'Ab', '\\u017f', 'k', 's', 'long-literal-prefix-longer-than-sixteen',
	'long-literal-prefix-longer-than-sixteen-x(y)', 'ab\\/c', 'a-b'
];
var flags = ['', 'g', 'y', 'i', 'm', 's', 'u', 'gi', 'gy', 'gu', 'iu', 'yu',
	'gm', 'gs', 'd', 'gd', 'v', 'gv'];
var wide = 'Ā';
var subjects = [
	'', 'a', 'b', 'ab', 'ba', 'abc', 'aab', 'aaab', 'aaaa', 'abab', 'ababab',
	'abcabc', 'xabx', 'xxab', 'abxx', 'aXbXab', 'acd', 'abd', 'a\nb', 'a\nc',
	'\na', 'a\n', 'ab\nab', 'abb', 'abbb', 'abbbb', 'a1', 'b1a2',
	'feature=', 'xfeature=1', 'key=12,key=34', 'k=1,ke=2,key=3', 'key=,key=5',
	'A', 'AB', 'aB', 'Ab', 'ABC', 'K', 'K', 's', 'S', 'ſ',
	'café', 'CAFÉ', 'é', 'xéy', 'ÿ', 'Ÿ',
	wide, wide + 'b', 'a' + wide, 'x' + wide + 'b', 'ab' + wide, wide + 'ab',
	wide + 'aab', 'xa' + wide + 'ab', wide + 'abc' + wide + 'abc',
	'\ud83d', '\ude00', '😀', 'x😀y', '\ude00\ud83d',
	'a😀b', 'ab\ud83d', '\ude00ab', '\ud83dab', '😀ab',
	'long-literal-prefix-longer-than-sixteen',
	'long-literal-prefix-longer-than-sixtee',
	'xlong-literal-prefix-longer-than-sixteen-xy',
	'long-literal-prefix-longer-than-sixteen-x',
	'long-literal-prefix-longer-than-sixteen-xz long-literal-prefix-longer-than-sixteen-xy',
	'ab/c', 'a-b', 'a.b', 'aXb'
];
var starts = [0, 1, 2, 5];

function show(v) {
	var s = '', i, c;
	if (v === null) return 'null';
	if (v === undefined) return 'undef';
	v = String(v);
	for (i = 0; i < v.length; i++) {
		c = v.charCodeAt(i);
		s += (c < 32 || c > 126) ? '\\' + c.toString(16) : v.charAt(i);
	}
	return s;
}
function showm(m) {
	var s, i;
	if (m === null) return 'null';
	s = '@' + m.index + '[';
	for (i = 0; i < m.length; i++) s += (i ? '|' : '') + show(m[i]);
	s += ']';
	if (m.groups) s += ' n=' + show(m.groups.n);
	if (m.indices) s += ' i=' + show(m.indices.join(';'));
	return s;
}

var lines = 0, hash = 0;
function out(s) {
	var i;
	print(s);
	lines++;
	for (i = 0; i < s.length; i++)
		hash = (hash * 31 + s.charCodeAt(i)) & 0x3fffffff;
}

function one(b, f, s) {
	var re, i, m, r, n;
	try {
		re = new RegExp(b, f);
	} catch (e) {
		return null;
	}
	r = '';
	for (i = 0; i < starts.length; i++) {
		if (starts[i] > s.length + 1) break;
		try {
			re.lastIndex = starts[i];
			m = re.exec(s);
			r += ' ' + showm(m) + '/' + re.lastIndex;
		} catch (e2) {
			r += ' THROW ' + e2;
		}
		if (!re.global && !re.sticky) break;
	}
	try {
		re.lastIndex = 0;
		r += ' t=' + re.test(s);
		re.lastIndex = 0;
		r += ' r=' + show(s.replace(re, '<$&>'));
		re.lastIndex = 0;
		r += ' s=' + show(s.split(re).join('~'));
		re.lastIndex = 0;
		r += ' q=' + s.search(re);
		if (re.global) {
			re.lastIndex = 0;
			m = s.match(re);
			r += ' m=' + show(m && m.join('~'));
			if (s.matchAll) {
				n = 0;
				m = s.matchAll(re);
				for (i = m.next(); !i.done && n < 20; i = m.next()) {
					r += ' ' + i.value.index;
					n++;
				}
			}
		}
	} catch (e3) {
		r += ' THROW ' + e3;
	}
	return r;
}

var bi, fi, si, r;
for (bi = 0; bi < bodies.length; bi++)
	for (fi = 0; fi < flags.length; fi++)
		for (si = 0; si < subjects.length; si++) {
			r = one(bodies[bi], flags[fi], subjects[si]);
			if (r === null) {
				if (si == 0)
					out('/' + bodies[bi] + '/' + flags[fi] + ' compile error');
				continue;
			}
			out('/' + bodies[bi] + '/' + flags[fi] + ' ' + show(subjects[si]) + r);
		}

/* A subclass exec, and a long run of near misses to cross the interpreter's
 * poll interval and the stack growth path. */
(function () {
	var big = '', i, m;
	for (i = 0; i < 20000; i++) big += 'aab,';
	big += 'aabb';
	m = /aabb/.exec(big);
	out('big ' + showm(m));
	m = /aab(?:b|,aab)*b/.exec(big);
	out('big2 ' + (m && m.index) + ' ' + (m && m[0].length));
	m = /a(a(b(,)))+x/.exec(big);
	out('big3 ' + showm(m));
	m = big.replace(/aab/g, 'z');
	out('big4 ' + m.length);
	m = big.split(/,/);
	out('big5 ' + m.length);
	big = wide + big;
	m = /aabb/.exec(big);
	out('bigw ' + showm(m));
	m = big.replace(/aab/g, 'z');
	out('bigw4 ' + m.length);
})();

print('lines ' + lines + ' hash ' + hash);
