#!/usr/bin/env python3
"""Generates core/netsurf/content/handlers/javascript/quickjs/intl_loc.js: locale
data for Intl (intl_en.js) in the major languages, from the official ICU
source (CLDR data; Unicode License v3, see CREDITS.md).

    genintl.py [ICU_DATA_DIR]

ICU_DATA_DIR defaults to icu4c/source/data in the ICU checkout
extdirs.py names.  For each locale the
output holds number symbols and patterns, Gregorian month/day/day-period
names, date/time patterns and the available skeleton formats, relative
time fields, list patterns, and the CLDR plural rules (cardinal, ordinal).
"""
import copy, json, os, re, sys

R = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extdirs
DATA = sys.argv[1] if len(sys.argv) > 1 else os.path.join(extdirs.ICU, 'icu4c', 'source', 'data')
OUT = os.path.join(R, 'core', 'netsurf', 'content', 'handlers', 'javascript', 'quickjs', 'intl_loc.js')
LOCALES = ['en', 'en_GB', 'de', 'fr', 'es', 'it', 'pt', 'nl', 'ru', 'pl', 'sv', 'tr',
           'ja', 'zh', 'zh_Hant', 'ko', 'ar', 'hi', 'id', 'uk']

# ---- ICU resource text ----
TOK = re.compile(r'\s+|//[^\n]*|/\*.*?\*/|"((?:[^"\\]|\\.)*)"|([{},])|([^\s{},"]+)', re.S)


def unescape(s):
    def rep(m):
        e = m.group(1)
        if e[0] == 'u':
            return chr(int(e[1:5], 16))
        if e[0] == 'U':
            return chr(int(e[1:9], 16))
        return {'n': '\n', 't': '\t'}.get(e, e)
    return re.sub(r'\\(u[0-9a-fA-F]{4}|U[0-9a-fA-F]{8}|.)', rep, s)


def tokens(text):
    out = []
    for m in TOK.finditer(text):
        if m.group(1) is not None:
            out.append(('s', unescape(m.group(1))))
        elif m.group(2):
            out.append((m.group(2), None))
        elif m.group(3):
            out.append(('w', m.group(3)))
    return out


def parse(text):
    t = tokens(text)
    pos = [0]

    def body():
        # after '{': items until '}'
        table, items = {}, []
        while True:
            k, v = t[pos[0]]
            if k == '}':
                pos[0] += 1
                break
            if k == ',':
                pos[0] += 1
                continue
            if k == '{':
                pos[0] += 1
                items.append(body())
                continue
            if k in ('s', 'w') and pos[0] + 1 < len(t) and t[pos[0] + 1][0] == '{':
                pos[0] += 2
                name = v
                val = body()
                if name.endswith(':alias'):
                    val = {'__alias': val}
                name = name.split(':')[0]
                table[name] = val
                continue
            # a value: adjacent strings concatenate
            s = v
            pos[0] += 1
            while pos[0] < len(t) and t[pos[0]][0] == 's' and k == 's':
                s += t[pos[0]][1]
                pos[0] += 1
            items.append(s)
        if table:
            return table
        if len(items) == 1 and isinstance(items[0], str):
            return items[0]
        return items

    k, name = t[0]
    pos[0] = 2
    return body()


_cache = {}


def load(path):
    if path not in _cache:
        _cache[path] = parse(open(path, encoding='utf-8-sig').read()) if os.path.exists(path) else {}
    return _cache[path]


def parent(loc):
    d = load(os.path.join(DATA, 'locales', loc + '.txt'))
    if isinstance(d, dict) and '%%Parent' in d:
        return d['%%Parent']
    if loc == 'root':
        return None
    return loc.rsplit('_', 1)[0] if '_' in loc else 'root'


def chain(loc):
    out = []
    while loc:
        out.append(loc)
        loc = parent(loc)
    return out


def get(loc, path):
    """value at path ('a/b/c') with locale inheritance and aliases"""
    for l in chain(loc):
        d = load(os.path.join(DATA, 'locales', l + '.txt'))
        cur = d
        ok = True
        for p in path.split('/'):
            if isinstance(cur, dict) and p in cur:
                cur = cur[p]
                if isinstance(cur, dict) and '__alias' in cur:
                    a = cur['__alias']
                    if a.startswith('/LOCALE/'):
                        rest = path.split('/')[path.split('/').index(p) + 1:]
                        return get(loc, a[len('/LOCALE/'):] + ('/' + '/'.join(rest) if rest else ''))
                    ok = False
                    break
            else:
                ok = False
                break
        if ok:
            return cur
    return None


def merged(loc, path):
    """a table merged down the inheritance chain (child keys win)"""
    out = {}
    for l in reversed(chain(loc)):
        d = load(os.path.join(DATA, 'locales', l + '.txt'))
        cur = d
        for p in path.split('/'):
            cur = cur.get(p) if isinstance(cur, dict) else None
        if isinstance(cur, dict) and '__alias' in cur:
            a = cur['__alias']
            cur = get(loc, a[len('/LOCALE/'):]) if a.startswith('/LOCALE/') else None
        if isinstance(cur, dict):
            deep(out, cur)
    return out


def deep(out, cur):
    for k, v in cur.items():
        if isinstance(v, dict) and '__alias' in v:
            continue
        if isinstance(v, dict) and isinstance(out.get(k), dict):
            deep(out[k], v)
        else:
            out[k] = copy.deepcopy(v)  # never share the cached tables


# ---- plural rules ----
plur = load(os.path.join(DATA, 'misc', 'plurals.txt'))


def rules(loc, ordinal):
    sets = plur['locales_ordinals' if ordinal else 'locales']
    l = loc
    while l and l not in sets:
        l = l.rsplit('_', 1)[0] if '_' in l else None
    if not l:
        return {}
    rs = plur['rules'][sets[l]]
    return {k: v.split('@')[0].strip() for k, v in rs.items() if k != 'other'}


def locale_data(loc):
    L = {}
    sym = merged(loc, 'NumberElements/latn/symbols')
    pat = merged(loc, 'NumberElements/latn/patterns')
    L['n'] = {k: sym.get(k) for k in ('decimal', 'group', 'percentSign', 'minusSign', 'plusSign',
                                       'exponential', 'infinity', 'nan')}
    L['np'] = {k: pat.get(k) for k in ('decimalFormat', 'percentFormat', 'currencyFormat',
                                        'accountingFormat')}
    mg = get(loc, 'NumberElements/minimumGroupingDigits')
    L['mg'] = int(mg) if isinstance(mg, str) and mg.isdigit() else 1
    G = 'calendar/gregorian/'
    def names(kind, ctx):
        r = {}
        for w, key in (('wide', 'w'), ('abbreviated', 'a'), ('narrow', 'n'), ('short', 's')):
            v = get(loc, G + kind + '/' + ctx + '/' + w)
            if isinstance(v, list):
                r[key] = v
        return r
    L['mf'] = names('monthNames', 'format')
    L['ms'] = names('monthNames', 'stand-alone')
    L['df'] = names('dayNames', 'format')
    L['ds'] = names('dayNames', 'stand-alone')
    L['ap'] = get(loc, G + 'AmPmMarkersAbbr') or get(loc, G + 'AmPmMarkers')
    L['dt'] = get(loc, G + 'DateTimePatterns')
    af = merged(loc, G + 'availableFormats')
    # only skeletons DateTimeFormat's options can produce (no eras, quarters,
    # weeks or flexible day periods)
    L['af'] = {k: (v if isinstance(v, str) else (v.get('other') if isinstance(v, dict) else v[0]))
               for k, v in af.items() if re.match(r'^[yMLdEhHmsaz]+$', k)}
    L['era'] = get(loc, G + 'eras/abbreviated')
    rt = {}
    for u in ('second', 'minute', 'hour', 'day', 'week', 'month', 'quarter', 'year'):
        for sfx in ('', '-short', '-narrow'):
            f = merged(loc, 'fields/' + u + sfx)
            if not f:
                continue
            e = {}
            if isinstance(f.get('relative'), dict):
                e['r'] = f['relative']
            rtt = f.get('relativeTime')
            if isinstance(rtt, dict):
                if isinstance(rtt.get('future'), dict):
                    e['f'] = rtt['future']
                if isinstance(rtt.get('past'), dict):
                    e['p'] = rtt['past']
            if e and (not sfx or e != rt.get(u + ('-short' if sfx == '-narrow' else ''))):
                rt[u + sfx] = e
    L['rt'] = rt
    lp = merged(loc, 'listPattern')
    L['l'] = {k: v for k, v in lp.items() if isinstance(v, dict) and
              k in ('standard', 'standard-short', 'standard-narrow', 'or', 'or-short',
                    'or-narrow', 'unit', 'unit-short', 'unit-narrow')}
    for k in list(L['l']):
        base = k.split('-')[0]
        if k != base and L['l'][k] == L['l'].get(base):
            del L['l'][k]
    for k in ('ms', 'ds'):
        if L[k] == L[k.replace('s', 'f', 1)]:
            del L[k]
    L['pc'] = rules(loc, False)
    L['po'] = rules(loc, True)
    return L


data = {}
for loc in LOCALES:
    data[loc.replace('_', '-')] = locale_data(loc)
# one item per line: js2c makes a C string literal per line, and MSVC
# limits those to 2,048 bytes
js = json.dumps(data, ensure_ascii=True, separators=(',', ':'), sort_keys=True, indent=0)
ver = ''
m = re.search(r'Version\{"([0-9.]+)"\}', open(os.path.join(DATA, 'locales', 'root.txt'), encoding='utf-8-sig').read())
if m:
    ver = m.group(1)
hdr = ['/*',
       ' * intl_loc.js - locale data for Intl (intl_en.js) in ' + str(len(LOCALES)) + ' languages,',
       ' * loaded on first use of a locale other than en-US (__nsLazy(\'intlloc\')).',
       ' * GENERATED by port/tools/genintl.py from the official ICU source',
       ' * (github.com/unicode-org/icu; CLDR ' + ver + '); do not edit.',
       ' * Unicode License v3: Copyright (c) Unicode, Inc. -- see CREDITS.md.',
       ' */',
       'globalThis.__nsIntlLoc = ' + js + ';', '']
open(OUT, 'w', encoding='ascii', newline='\n').write('\n'.join(hdr))
print(len(LOCALES), 'locales,', os.path.getsize(OUT), 'bytes ->', OUT)
