function log(s) { console.error('P ' + s); }
function desc(n) {
	if (!n) return 'null';
	if (n.nodeType === 3) return '#text(' + JSON.stringify(n.nodeValue) + ')';
	if (n.nodeType === 8) return '#comment(' + JSON.stringify(n.nodeValue) + ')';
	var s = n.nodeName, i, c = [];
	for (i = 0; i < n.childNodes.length; i++) c.push(desc(n.childNodes[i]));
	return s + (c.length ? '[' + c.join(',') + ']' : '');
}
function t(name, f, show) {
	var r, e = document.createElement('div');
	try { r = f(e); } catch (x) { r = 'threw ' + x; }
	log((r === true ? 'ok   ' : 'FAIL ') + name + (r === true ? '' : ' ' + r + ' :: ' + desc(show ? show(e) : e)));
}
function is(c) { return !!c; }
t('tok div<div', function (e) { e.innerHTML = "<div<div>"; return is(e.firstChild && e.firstChild.nodeName == "DIV<DIV"); });
t('tok foo<bar attr', function (e) { e.innerHTML = "<div foo<bar=''>"; return is(e.firstChild.attributes[0].nodeName == "foo<bar" || e.firstChild.attributes[0].name == "foo<bar"); });
t('tok backtick', function (e) { e.innerHTML = "<div foo=`bar`>"; return is(e.firstChild.getAttribute("foo") == "`bar`"); });
t('tok "foo attr', function (e) { e.innerHTML = "<div \"foo=''>"; return is(e.firstChild && (e.firstChild.attributes[0].nodeName == "\"foo" || e.firstChild.attributes[0].name == "\"foo")); });
t('tok newline in href', function (e) { e.innerHTML = "<a href='\nbar'></a>"; return is(e.firstChild && e.firstChild.getAttribute("href") == "\nbar"); });
t('tok doctype ignored', function (e) { e.innerHTML = "<!DOCTYPE html>"; return is(e.firstChild == null); });
t('tok CR', function (e) { e.innerHTML = "\u000D"; return is(e.firstChild && e.firstChild.nodeValue == "\u000A"); });
t('tok lang rang', function (e) { e.innerHTML = "&lang;&rang;"; return is(e.firstChild.nodeValue == "\u27e8\u27e9"); });
t('tok apos', function (e) { e.innerHTML = "&apos;"; return is(e.firstChild.nodeValue == "'"); });
t('tok ImaginaryI', function (e) { e.innerHTML = "&ImaginaryI;"; return is(e.firstChild.nodeValue == "\u2148"); });
t('tok Kopf', function (e) { e.innerHTML = "&Kopf;"; return is(e.firstChild.nodeValue == "\ud835\udd42"); });
t('tok notinva', function (e) { e.innerHTML = "&notinva;"; return is(e.firstChild.nodeValue == "\u2209"); });
t('tok ?import', function (e) { e.innerHTML = '<?import namespace="foo" implementation="#bar">'; return is(e.firstChild && e.firstChild.nodeType == 8 && e.firstChild.nodeValue == '?import namespace="foo" implementation="#bar"'); });
t('tok comment --', function (e) { e.innerHTML = '<!--foo--bar-->'; return is(e.firstChild && e.firstChild.nodeType == 8 && e.firstChild.nodeValue == 'foo--bar'); });
t('tok CDATA', function (e) { e.innerHTML = '<![CDATA[x]]>'; return is(e.firstChild && e.firstChild.nodeType == 8 && e.firstChild.nodeValue == '[CDATA[x]]'); });
t('tok textarea 1', function (e) { e.innerHTML = "<textarea><!--</textarea>--></textarea>"; return is(e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--"); });
t('tok textarea 2', function (e) { e.innerHTML = "<textarea><!--</textarea>-->"; return is(e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--"); });
t('tok style 1', function (e) { e.innerHTML = "<style><!--</style>--></style>"; return is(e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--"); });
t('tok style 2', function (e) { e.innerHTML = "<style><!--</style>-->"; return is(e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.nodeValue == "<!--"); });
var hh, tt;
t('tree html innerHTML', function (e) { hh = document.createElement("html"); hh.innerHTML = ""; return is(hh.firstChild && hh.firstChild.nodeName == "HEAD" && hh.lastChild.nodeName == "BODY" && hh.firstChild.nextSibling == hh.lastChild); }, function () { return hh; });
t('tree table col', function (e) { tt = document.createElement("table"); tt.innerHTML = "<col>"; return is(tt.firstChild && tt.firstChild.nodeName == "COLGROUP"); }, function () { return tt; });
t('tree li text', function (e) { e.innerHTML = "<ul><li>A </li> <li>B</li></ul>"; return is(e.firstChild && e.firstChild.firstChild && e.firstChild.firstChild.firstChild && e.firstChild.firstChild.firstChild.nodeValue == "A "); });
t('tree table form', function (e) {
	e.innerHTML = "<table><form><input type=hidden><input></form><div></div></table>";
	return is(e.firstChild && e.firstChild.nodeName == "INPUT" && e.firstChild.nextSibling && e.firstChild.nextSibling.nodeName == "DIV" &&
		e.lastChild.nodeName == "TABLE" && e.firstChild.nextSibling.nextSibling == e.lastChild && e.lastChild.firstChild &&
		e.lastChild.firstChild.nodeName == "FORM" && e.lastChild.firstChild.firstChild == null &&
		e.lastChild.lastChild.nodeName == "INPUT" && e.lastChild.firstChild.nextSibling == e.lastChild.lastChild);
});
t('tree adoption agency', function (e) {
	e.innerHTML = "<i>A<b>B<p></i>C</b>D";
	var c = e.childNodes;
	return is(e.firstChild && c.length == 3 && c[0].nodeName == "I" && c[0].childNodes.length == 2 && c[0].childNodes[0].nodeValue == "A" &&
		c[0].childNodes[1].nodeName == "B" && c[0].childNodes[1].childNodes.length == 1 && c[0].childNodes[1].childNodes[0].nodeValue == "B" &&
		c[1].nodeName == "B" && c[1].firstChild == null && c[2].nodeName == "P" && c[2].childNodes.length == 2 &&
		c[2].childNodes[0].nodeName == "B" && c[2].childNodes[0].childNodes.length == 2 && c[2].childNodes[0].childNodes[0].nodeName == "I" &&
		c[2].childNodes[0].childNodes[0].firstChild == null && c[2].childNodes[0].childNodes[1].nodeValue == "C" && c[2].childNodes[1].nodeValue == "D");
});
t('tree namespace', function (e) { e.innerHTML = "<div></div>"; return is(e.firstChild && "namespaceURI" in e.firstChild && e.firstChild.namespaceURI == "http://www.w3.org/1999/xhtml"); });
log('done');
for (var i = 0; i < 8; i++) console.error('P pad ' + new Array(1500).join('x'));
