"""idlprobe.py OUT.html [IDL...] - make a page that reports, through
console.error (so netsurf --js_diag_log catches it), every Window-exposed
interface and member from wpt's WebIDL files that the page can't see.

With no IDL names, a default set of the specs real sites lean on is used
(interfaces/NAME.idl in the wpt checkout, see extdirs.py).  Output lines:
  NOIFACE Name             the interface object is missing from window
  MISSING Name: a b c      members missing from the prototype (and from a
                           sample instance, where the page can make one)
  PROBE n interfaces, m members missing   (last line)
"""
import json
import os
import re
import sys

ROOT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..')
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extdirs
IDLDIR = os.path.join(extdirs.WPT, 'interfaces')

DEFAULT = ('dom html cssom cssom-view uievents url fetch xhr encoding hr-time '
           'FileAPI geometry intersection-observer resize-observer '
           'performance-timeline navigation-timing user-timing '
           'resource-timing selection-api pointerevents touch-events '
           'console streams IndexedDB requestidlecallback page-visibility '
           'permissions storage clipboard-apis web-animations fullscreen '
           'notifications beacon css-font-loading compression '
           'scheduling-apis webcrypto WebCryptoAPI websockets '
           'webstorage postmessage css-conditional css-animations '
           'css-transitions referrer-policy trusted-types '
           'scroll-animations service-workers').split()


def strip_comments(s):
    s = re.sub(r'/\*.*?\*/', '', s, flags=re.S)
    return re.sub(r'//[^\n]*', '', s)


def match_brace(s, i):
    """s[i] == '{': index of the matching '}'."""
    d = 0
    for j in range(i, len(s)):
        if s[j] == '{':
            d += 1
        elif s[j] == '}':
            d -= 1
            if not d:
                return j
    return len(s)


def split_top(body, sep=';'):
    out, d, cur = [], 0, []
    for ch in body:
        if ch in '([{<':
            d += 1
        elif ch in ')]}>':
            d -= 1
        if ch == sep and d == 0:
            out.append(''.join(cur).strip())
            cur = []
        else:
            cur.append(ch)
    if ''.join(cur).strip():
        out.append(''.join(cur).strip())
    return out


def ext_attrs(s):
    """Leading [..] extended attributes of s -> (text, rest)."""
    s = s.strip()
    if not s.startswith('['):
        return '', s
    d = 0
    for i, ch in enumerate(s):
        if ch == '[':
            d += 1
        elif ch == ']':
            d -= 1
            if not d:
                return s[1:i], s[i + 1:].strip()
    return '', s


def exposed_window(ea):
    m = re.search(r'Exposed\s*=\s*(\([^)]*\)|\*|\w+)', ea)
    if not m:
        return None	# unknown (partials, mixins): the main one decides
    v = m.group(1)
    return v == '*' or 'Window' in v


def member_name(m):
    """-> (kind, name) or None."""
    ea, m = ext_attrs(m)
    m = m.strip()
    if not m or m.startswith(('constructor', 'iterable', 'async iterable',
                              'async_iterable', 'maplike', 'setlike',
                              'readonly maplike', 'readonly setlike')):
        return None
    if m == 'stringifier':
        return None
    static = False
    if m.startswith('static '):
        static, m = True, m[7:]
    if m.startswith('const '):
        name = m.split('=')[0].split()[-1]
        return ('const', name, ea)
    if m.endswith(')'):
        # operation: name is the identifier before the matching '('
        d = 0
        for i in range(len(m) - 1, -1, -1):
            if m[i] == ')':
                d += 1
            elif m[i] == '(':
                d -= 1
                if not d:
                    break
        head = m[:i].strip()
        mm = re.search(r'(\w+)$', head)
        if not mm:
            return None
        name = mm.group(1)
        if name in ('getter', 'setter', 'deleter', 'legacycaller'):
            return None
        # a special op with a name: "getter Element? item(...)" keeps item
        return ('static' if static else 'op', name, ea)
    if 'attribute' in m.split():
        name = m.split()[-1]
        return ('static' if static else 'attr', name, ea)
    return None


def parse(files):
    ifaces = {}	# name -> dict(kind, parent, members{name:kind}, exposed, ...)
    includes = []
    for fn in files:
        s = strip_comments(open(fn, encoding='utf8').read())
        i = 0
        while i < len(s):
            ea, rest = '', s[i:]
            # skip whitespace
            m = re.match(r'\s+', rest)
            if m:
                i += m.end()
                continue
            if rest.startswith('['):
                ea, after = ext_attrs(rest)
                i += len(rest) - len(after)
                rest = after
            m = re.match(r'(partial\s+)?(callback\s+interface|interface\s+mixin'
                         r'|interface|namespace|dictionary|enum|callback|typedef)'
                         r'\b', rest)
            mi = re.match(r'(\w+)\s+includes\s+(\w+)\s*;', rest)
            if mi:
                includes.append((mi.group(1), mi.group(2)))
                i += mi.end()
                continue
            if not m:
                j = rest.find(';')
                i += (j + 1) if j >= 0 else len(rest)
                continue
            partial, kind = bool(m.group(1)), m.group(2).split()[0]
            if m.group(2) == 'interface mixin':
                kind = 'mixin'
            if kind in ('enum', 'callback', 'typedef') and \
                    m.group(2) != 'callback interface':
                j = rest.find(';')
                if '{' in rest[:j] if j >= 0 else False:
                    j = match_brace(rest, rest.find('{'))
                    j = rest.find(';', j)
                i += j + 1
                continue
            hm = re.match(r'\s*(\w+)\s*(?::\s*(\w+))?\s*\{', rest[m.end():])
            if not hm:
                i += m.end()
                continue
            name, parent = hm.group(1), hm.group(2)
            bstart = m.end() + hm.end() - 1
            bend = match_brace(rest, bstart)
            body = rest[bstart + 1:bend]
            semi = rest.find(';', bend)
            i += semi + 1
            if kind == 'dictionary' or m.group(2) == 'callback interface':
                continue
            d = ifaces.setdefault(name, {'kind': kind, 'parent': None,
                                         'members': {}, 'exposed': None,
                                         'noobj': False, 'global': False})
            if kind == 'mixin':
                d['kind'] = 'mixin'
            if not partial:
                d['kind'] = kind
                d['parent'] = parent
                d['exposed'] = exposed_window(ea)
                d['noobj'] = 'LegacyNoInterfaceObject' in ea
                d['global'] = 'Global' in re.sub(r'Exposed\s*=\s*\S+', '', ea)
            elif d['exposed'] is None and exposed_window(ea) is not None \
                    and not d.get('seen_main'):
                pass
            if not partial:
                d['seen_main'] = True
            pexp = exposed_window(ea) if partial else None
            for mem in split_top(body):
                r = member_name(mem)
                if not r:
                    continue
                k, n, mea = r
                me = exposed_window(mea)
                if me is False or pexp is False:
                    continue
                d['members'].setdefault(n, (k, 'LegacyUnforgeable' in mea))
    for a, b in includes:
        if a in ifaces and b in ifaces:
            for n, v in ifaces[b]['members'].items():
                ifaces[a]['members'].setdefault(n, v)
    out = {}
    for n, d in ifaces.items():
        if d['kind'] == 'mixin' or not d.get('seen_main'):
            continue
        if d['exposed'] is False:
            continue
        out[n] = {'k': d['kind'], 'p': d['parent'], 'noobj': d['noobj'],
                  'm': sorted(d['members'].items())}
    return out


PAGE = r'''<!DOCTYPE html>
<html><head><meta charset="utf-8"><title>idl probe</title></head>
<body><p id="st">running</p>
<script>
var IDL = %s;
var SAMPLE = {
  Window: function () { return window; },
  Document: function () { return document; },
  HTMLDocument: function () { return document; },
  Location: function () { return location; },
  Navigator: function () { return navigator; },
  History: function () { return history; },
  Screen: function () { return screen; },
  Performance: function () { return performance; },
  Storage: function () { return localStorage; },
  Event: function () { return new Event('x'); },
  Node: function () { return document.body; },
  Element: function () { return document.body; },
  HTMLElement: function () { return document.body; },
  EventTarget: function () { return document.body; },
  Text: function () { return document.createTextNode('x'); },
  CharacterData: function () { return document.createTextNode('x'); },
  DocumentFragment: function () { return document.createDocumentFragment(); },
  Range: function () { return document.createRange(); },
  Selection: function () { return getSelection(); },
  CSSStyleDeclaration: function () { return document.body.style; },
  DOMTokenList: function () { return document.body.classList; },
  NodeList: function () { return document.querySelectorAll('p'); },
  HTMLCollection: function () { return document.getElementsByTagName('p'); },
  NamedNodeMap: function () { return document.body.attributes; },
  DOMRect: function () { return document.body.getBoundingClientRect(); },
  DOMRectReadOnly: function () { return document.body.getBoundingClientRect(); },
  CustomElementRegistry: function () { return customElements; },
  Crypto: function () { return crypto; },
  SubtleCrypto: function () { return crypto.subtle; },
  CSSStyleSheet: function () { return document.styleSheets[0]; },
  URL: function () { return new URL('http://a/'); },
  URLSearchParams: function () { return new URLSearchParams(''); },
  Headers: function () { return new Headers(); },
  Request: function () { return new Request('http://a/'); },
  Response: function () { return new Response(''); },
  XMLHttpRequest: function () { return new XMLHttpRequest(); },
  Blob: function () { return new Blob([]); },
  AbortController: function () { return new AbortController(); },
  AbortSignal: function () { return new AbortController().signal; },
  MutationObserver: function () { return new MutationObserver(function(){}); },
  TreeWalker: function () { return document.createTreeWalker(document, 1); },
  NodeIterator: function () { return document.createNodeIterator(document, 1); },
  UIEvent: function () { return new UIEvent('x'); },
  MouseEvent: function () { return new MouseEvent('click'); },
  PointerEvent: function () { return new PointerEvent('pointerdown'); },
  KeyboardEvent: function () { return new KeyboardEvent('keydown'); },
  FocusEvent: function () { return new FocusEvent('focus'); },
  InputEvent: function () { return new InputEvent('input'); },
  WheelEvent: function () { return new WheelEvent('wheel'); },
  CustomEvent: function () { return new CustomEvent('x'); },
  MediaQueryList: function () { return matchMedia('screen'); },
  IntersectionObserver: function () { return new IntersectionObserver(function(){}); },
  ResizeObserver: function () { return new ResizeObserver(function(){}); },
  ShadowRoot: function () { return document.createElement('div').attachShadow({mode:'open'}); },
  DOMImplementation: function () { return document.implementation; },
  DocumentType: function () { return document.doctype; },
  Comment: function () { return document.createComment('x'); },
  Attr: function () { return document.body.attributes[0] || null; },
  CanvasRenderingContext2D: function () { return document.createElement('canvas').getContext('2d'); },
  StyleSheetList: function () { return document.styleSheets; },
  FormData: function () { return new FormData(); },
  TextDecoder: function () { return new TextDecoder(); },
  TextEncoder: function () { return new TextEncoder(); },
  ReadableStream: function () { return new ReadableStream(); },
  WritableStream: function () { return new WritableStream(); }
};
var TAGS = {HTMLAnchorElement:'a', HTMLInputElement:'input',
  HTMLFormElement:'form', HTMLImageElement:'img', HTMLScriptElement:'script',
  HTMLTemplateElement:'template', HTMLIFrameElement:'iframe',
  HTMLCanvasElement:'canvas', HTMLSelectElement:'select',
  HTMLButtonElement:'button', HTMLTextAreaElement:'textarea',
  HTMLVideoElement:'video', HTMLMediaElement:'video', HTMLAudioElement:'audio',
  HTMLLinkElement:'link', HTMLStyleElement:'style', HTMLDivElement:'div',
  HTMLDialogElement:'dialog', HTMLTableElement:'table',
  HTMLOptionElement:'option', HTMLLabelElement:'label',
  HTMLDetailsElement:'details', HTMLSlotElement:'slot',
  HTMLBodyElement:'body', HTMLMetaElement:'meta', HTMLSourceElement:'source',
  HTMLObjectElement:'object', HTMLOutputElement:'output',
  HTMLFieldSetElement:'fieldset', HTMLTableRowElement:'tr',
  HTMLTableCellElement:'td', HTMLTableSectionElement:'tbody',
  HTMLProgressElement:'progress', HTMLMeterElement:'meter',
  HTMLPictureElement:'picture', HTMLSpanElement:'span',
  HTMLParagraphElement:'p', HTMLHeadingElement:'h1',
  HTMLUListElement:'ul', HTMLOListElement:'ol', HTMLLIElement:'li',
  HTMLPreElement:'pre', HTMLBRElement:'br', HTMLHRElement:'hr',
  HTMLDataListElement:'datalist', HTMLTimeElement:'time',
  HTMLEmbedElement:'embed', HTMLTrackElement:'track', HTMLAreaElement:'area',
  HTMLMapElement:'map', HTMLBaseElement:'base', HTMLHeadElement:'head',
  HTMLHtmlElement:'html', HTMLTitleElement:'title', HTMLQuoteElement:'q',
  HTMLModElement:'del', HTMLDataElement:'data', HTMLMenuElement:'menu',
  HTMLOptGroupElement:'optgroup', HTMLLegendElement:'legend',
  HTMLTableCaptionElement:'caption', HTMLTableColElement:'col',
  HTMLDListElement:'dl', HTMLFrameSetElement:'frameset',
  HTMLFrameElement:'frame', HTMLMarqueeElement:'marquee',
  HTMLFontElement:'font', HTMLDirectoryElement:'dir'};
function sample(n) {
  try {
    if (SAMPLE[n]) return SAMPLE[n]();
    if (TAGS[n]) return document.createElement(TAGS[n]);
  } catch (e) {}
  return null;
}
function has(o, k) {
  try { return o !== null && o !== undefined && (k in Object(o)); }
  catch (e) { return false; }
}
var noif = [], miss = 0, lines = [];
for (var n in IDL) {
  var d = IDL[n], obj;
  try { obj = window[n]; } catch (e) { obj = undefined; }
  if (d.k === 'namespace') {
    if (obj === undefined) { noif.push(n); continue; }
  } else if (!d.noobj && obj === undefined) {
    noif.push(n);
    continue;
  }
  var proto = (obj && obj.prototype) || null, inst = null, got = false;
  var m = [];
  for (var i = 0; i < d.m.length; i++) {
    var k = d.m[i][0], kind = d.m[i][1][0];
    var ok;
    if (d.k === 'namespace' || kind === 'static') ok = has(obj, k);
    else if (kind === 'const') ok = has(obj, k) || has(proto, k);
    else {
      ok = has(proto, k);
      if (!ok) {
        if (!got) { inst = sample(n); got = true; }
        ok = has(inst, k);
      }
      if (!ok && n === 'Window') ok = has(window, k);
    }
    if (!ok) m.push(k);
  }
  if (m.length) { miss += m.length; lines.push('MISSING ' + n + ': ' + m.join(' ')); }
}
lines.sort();
console.error('NOIFACE ' + noif.sort().join(' '));
for (var j = 0; j < lines.length; j++) console.error(lines[j]);
console.error('PROBE ' + noif.length + ' interfaces, ' + miss + ' members missing');
document.getElementById('st').textContent = 'done ' + noif.length + ' / ' + miss;
</script></body></html>
'''


def main():
    out = sys.argv[1]
    names = sys.argv[2:] or DEFAULT
    files = []
    for n in names:
        p = os.path.join(IDLDIR, n + '.idl')
        if os.path.exists(p):
            files.append(p)
        else:
            print('no', p)
    data = parse(files)
    with open(out, 'w', encoding='ascii', errors='backslashreplace') as f:
        f.write(PAGE % json.dumps(data, separators=(',', ':')))
    print(len(data), 'interfaces,', sum(len(d['m']) for d in data.values()),
          'members ->', out)


if __name__ == '__main__':
    main()
