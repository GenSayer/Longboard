/* checks for csp_test.html (prefix "C ") */
function log(s) { console.error('C ' + s); }
function check(n, ok, x) { log((ok ? 'ok   ' : 'FAIL ') + n + (x !== undefined ? ' ' + x : '')); }
function threw(f) { try { f(); return 'none'; } catch (e) { return e && e.name; } }
check('inline script without nonce blocked', window.bad1 === undefined);
check('inline script by hash runs', window.hashOk === 1);
check('same-origin script runs', window.extOk === 1);
check('other-origin script blocked', window.ext2 === undefined);
check('eval refused', threw(function () { eval('1'); }) === 'EvalError');
check('new Function refused', threw(function () { return new Function('return 1'); }) === 'EvalError');
check('Function via constructor refused', threw(function () { return (function () {}).constructor('return 1'); }) === 'EvalError');
setTimeout('window.bad3 = 1', 0);
check('onclick attribute not compiled', typeof document.getElementById('c').onclick !== 'function');
check('SecurityPolicyViolationEvent', typeof SecurityPolicyViolationEvent === 'function' &&
	new SecurityPolicyViolationEvent('securitypolicyviolation', { blockedURI: 'x' }).blockedURI === 'x');
var xs = new XMLHttpRequest(), xo = new XMLHttpRequest(), xsDone = false, xoDone = false;
xs.onload = function () { xsDone = xs.status === 200; };
xs.open('GET', 'csp_ext.js'); xs.send();
xo.onerror = xo.onload = function () { xoDone = 'status ' + xo.status; };
try { xo.open('GET', 'http://localhost:8766/csp_ext.js?xhr'); xo.send(); } catch (e) { xoDone = 'threw ' + e.name; }
var ws = new WebSocket('ws://localhost:8766/echo'), wsErr = false;
ws.onerror = function () { wsErr = true; };
setTimeout(function () {
	check('string timer refused', window.bad3 === undefined);
	check('same-origin XHR works', xsDone === true);
	check('other-origin XHR refused', xoDone !== false && xoDone !== 'status 200', xoDone);
	check('other-origin WebSocket refused', wsErr === true);
	var sn = -1, rn = -1;
	try { sn = document.styleSheets.length; rn = document.styleSheets[0].cssRules.length; } catch (e) { rn = String(e); }
	check('inline style allowed by unsafe-inline', sn > 0 && rn > 0, sn + ' sheets, ' + rn + ' rules');
	var v = V.join(' ');
	log('violations ' + v);
	[['enforce:script-src-elem:inline', 'inline script reported'],
	 ['enforce:script-src-elem:LH/csp_ext.js?2', 'blocked script reported'],
	 ['enforce:script-src-attr:inline', 'onclick attribute reported'],
	 ['enforce:img-src:LH/fit_test.png?2', 'blocked image reported'],
	 ['enforce:frame-src:/parsing_test.html', 'blocked frame reported'],
	 ['enforce:connect-src:LH/csp_ext.js?xhr', 'blocked XHR reported'],
	 ['enforce:script-src:eval', 'eval reported'],
	 ['report:img-src:/fit_test.png', 'report-only image reported']].forEach(function (p) {
		check(p[1], v.indexOf(p[0]) >= 0);
	});
	var e = window.lastV;
	check('event fields', e instanceof SecurityPolicyViolationEvent && typeof e.originalPolicy === 'string' &&
		e.originalPolicy.length > 0 && e.documentURI === location.href);
	log('done');
	for (var i = 0; i < 8; i++) console.error('C pad ' + new Array(1500).join('x'));
}, 3000);
