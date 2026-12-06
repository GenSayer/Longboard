"""Find the MSVC 4.1 PPC clobber bug: a JSValue parameter's register pair
overwritten in place while the value is still needed.

 A. Entry scan: for each function with JSValue params, walk the code from the
    entry; report an instruction that writes the low/high register of a
    JSValue param from itself (lbz r5,9(r5) etc.), where the register was
    never saved first.
 B. Call scan: for each call to a known function, within its basic block, the
    last writer of each JSValue argument register; report a writer that isn't
    a plain move, a load from another base, a constant, or a call result.
"""
import collections
import re
import sys
sys.path.insert(0, __import__('os').path.dirname(__import__('os').path.abspath(__file__)))
import ppcdis

E, SRC = sys.argv[1], sys.argv[2]
img = ppcdis.Image(E + '/longboard.exe', E + '/longboard.map')

FILES = ['thirdparty/quickjs/quickjs.c', 'thirdparty/quickjs/quickjs.h',
         'core/netsurf/content/handlers/javascript/quickjs/longboard_qjs.c',
         'core/netsurf/content/handlers/javascript/quickjs/longboard_qjs_audit.c',
         'core/netsurf/content/handlers/javascript/quickjs/longboard_js_fetch.c',
         'core/netsurf/content/handlers/javascript/quickjs/longboard_dom_dispatch.c',
         'core/netsurf/content/handlers/javascript/quickjs/qjs_port.c']
sig = {}
pat = re.compile(r'^(?:[A-Za-z_][\w ]*[\s\*]+|JS_EXTERN [\w \*]+)\b(\w+)\s*\(([^;{}()]*(?:\([^()]*\)[^;{}()]*)*)\)\s*(?:\n\{|;)',
                 re.M)
for f in FILES:
    try:
        s = open(SRC + '/' + f, errors='replace').read()
    except OSError:
        continue
    s = re.sub(r'/\*.*?\*/', ' ', s, flags=re.S)
    for m in pat.finditer(s):
        name, params = m.group(1), m.group(2)
        word = 0
        pairs = []
        for p in re.split(r',(?![^()]*\))', params):
            p = p.strip()
            if p in ('void', '') or p == '...':
                continue
            big = (re.search(r'\bJSValue(Const)?\b', p) and '*' not in p) or \
                re.search(r'\b(int64_t|uint64_t)\b', p) and '*' not in p
            dbl = re.search(r'\bdouble\b', p) and '*' not in p
            if big or dbl:
                word += word & 1
                if big and re.search(r'JSValue', p) and word + 1 < 8:
                    pairs.append((3 + word, 4 + word))
                word += 2
            else:
                word += 1
        if pairs:
            sig[name] = pairs
print(len(sig), 'functions with JSValue params')

base, size = img.text()
W = {a: img.word(a) for a in range(base, base + size, 4)}
T = {a: ppcdis.dis1(w, a) for a, w in W.items()}


def dest_src(t):
    """(dest reg, set of source regs) or None for things that don't write a GPR"""
    m = re.match(r'(\S+)\s+(.*)', t)
    if not m:
        return None
    op, rest = m.group(1), m.group(2)
    if op.startswith(('stw', 'stb', 'sth', 'stf', 'cmp', 'b', 'mtspr', 'lf', 'fp', 'cr', 'mtcrf', 'nop', '.long')):
        return None
    regs = [int(x) for x in re.findall(r'\br(\d+)', rest)]
    if not regs:
        return None
    return regs[0], set(regs[1:])


# function extents from the map
syms = [s for s in img.sym if s[1].startswith('..')]
ext = {}
for i, s in enumerate(syms):
    e = syms[i + 1][0] if i + 1 < len(syms) else base + size
    ext[s[1][2:]] = (s[0], e)

print('--- A: in-place overwrite of a JSValue parameter register, unsaved')
hitsA = []
for name, pairs in sig.items():
    if name not in ext:
        continue
    a0, a1 = ext[name]
    regs = {r for p in pairs for r in p}
    saved = set()
    for a in range(a0, min(a1, a0 + 4 * 600), 4):
        t = T.get(a, '')
        ds = dest_src(t)
        if t.startswith(('bl ',)):
            break  # past the first call the arg registers are volatile
        if ds is None:
            continue
        d, src = ds
        if d in regs:
            m = re.match(r'ori r\d+,r(\d+),0x0$', t)
            if d in src and d not in saved:
                hitsA.append((name, a, t))
            regs.discard(d) if False else None
        m = re.match(r'(?:ori r(\d+),r(\d+),0x0)$', t)
        if m and int(m.group(2)) in regs:
            saved.add(int(m.group(2)))
for h in hitsA:
    print('%s %s %s' % (h[0], hex(h[1]), h[2]))
print(len(hitsA), 'hits')

print('--- B: call sites whose JSValue argument register has a non-move writer')
hitsB = []
cnt = 0
for a, w in W.items():
    if (w >> 26) != 18 or (w & 3) != 1:
        continue
    li = w & 0x3fffffc
    li = li - 0x4000000 if li & 0x2000000 else li
    tgt = a + li
    s = img.owner(tgt)
    if s[0] != tgt or not s[1].startswith('..'):
        continue
    pairs = sig.get(s[1][2:])
    if not pairs:
        continue
    cnt += 1
    for pair in pairs:
        for r in pair:
            for k in range(1, 30):
                b = a - 4 * k
                t = T.get(b, '')
                if t.startswith(('bl ', 'b ', 'bc', 'bclr', 'bcctr')):
                    break
                ds = dest_src(t)
                if ds and ds[0] == r:
                    if re.match(r'ori r\d+,r\d+,0x0$', t) or t.startswith(('li ', 'lis ')):
                        pass
                    elif re.match(r'l[bhw]zu? r\d+,-?\d+\(r\d+\)', t) and r not in ds[1]:
                        pass
                    elif t.startswith('addi ') or t.startswith('add '):
                        pass
                    else:
                        hitsB.append((img.owner(a)[1], a, s[1], r, t))
                    break
print(cnt, 'calls checked')
for h in hitsB:
    print('%s at %s -> %s r%d: %s' % (h[0], hex(h[1]), h[2], h[3], h[4]))
print(len(hitsB), 'hits')
