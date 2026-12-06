import sys,re,bisect
syms=[]
for l in open(sys.argv[1],errors='replace'):
    m=re.match(r'\s*[0-9a-f]{4}:[0-9a-f]{8}\s+(\S+)\s+([0-9a-f]{8})\s+(?:f\s+)?(\S+)?',l,re.I)
    if m: syms.append((int(m.group(2),16),m.group(1),m.group(3) or ''))
syms.sort(); keys=[s[0] for s in syms]
for a in sys.argv[2:]:
    v=int(a,16); i=bisect.bisect_right(keys,v)-1
    s=syms[i]; print(a, s[1], '+0x%x'%(v-s[0]), s[2])
