#!/usr/bin/env python3
"""
run_audio_tests.py - decodes the audio test corpus with test_audio_dec and
compares the PCM with port/test/media/audio_ref.txt (NetSurf legacy-Windows
port).

    py port/tools/run_audio_tests.py EXE            compare
    py port/tools/run_audio_tests.py EXE --record   write the reference
    py port/tools/run_audio_tests.py --vm DIR       check a VM run

--vm: the RISC builds run in NT VMs without Python.  The binary zips carry
an audiotest folder (test_audio_dec.exe, the corpus files side by side and
port/test/media/run_audio_vm.cmd as run.cmd); run.cmd writes out/log.txt and
out/NAME.raw, and DIR is that out folder copied back.

EXE is a test_audio_dec build (gcc reference, MSVC, or one run through
ntrun on a RISC host: give "nt:CPU" style wrappers by editing RUNNER).

The reference was recorded with gcc from the working avlibs tree, with
ns_c89.h force-included and opus built with OPUS_FAST_INT64=0 as
components.json builds it.  That build was checked against the untouched
upstream sources: every file matched, except Opus, where the
pristine 64-bit path rounds some products differently, by 1 LSB at most.
Every decoder but Vorbis is integer or fixed point and must
match bit for bit (md5 of the PCM).  Vorbis decodes in floating point, so for
it each channel is cut into 4096-frame blocks and the mean and mean absolute
value of each block are compared, allowing a small difference.
"""

import hashlib
import os
import struct
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
REF = os.path.join(ROOT, 'port', 'test', 'media', 'audio_ref.txt')
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import extdirs


def path(rel):
    """A corpus entry's file: 'wpt:' entries are in the wpt checkout
    (extdirs.py) and are skipped when it is missing."""
    if rel.startswith('wpt:'):
        return os.path.join(extdirs.WPT, rel[4:])
    return os.path.join(ROOT, rel)
CORPUS = [
    'port/test/media/src.wav',
    'port/test/media/u8mono.wav',
    'port/test/media/imaadpcm.wav',
    'port/test/media/s16.flac',
    'port/test/media/s24_48k.flac',
    'port/test/media/s16_flac.oga',
    'port/test/media/s128.mp3',
    'port/test/media/mono22k.mp3',
    'port/test/media/vbr32k_id3.mp3',
    'port/test/media/s192.mp2',
    'port/test/media/ffvorbis.ogg',
    'port/test/media/s64.opus',
    'port/test/media/mono16k.opus',
    'port/test/media/surround51.opus',
    'wpt:media/sound_5.mp3',
    'wpt:media/sine440.mp3',
    'wpt:media/speech.wav',
    'wpt:media/sound_5.oga',
]
FLOAT_FORMATS = ('4',)          # NSAUDIO_FORMAT_VORBIS
BLOCK = 4096
TOLERANCE = 3                   # per block mean / mean |x|, in LSBs


def blocks(pcm, channels):
    n = len(pcm) // 2
    v = struct.unpack('<%dh' % n, pcm)
    out = []
    for c in range(channels):
        ch = v[c::channels]
        for i in range(0, len(ch), BLOCK):
            b = ch[i:i + BLOCK]
            out.append(sum(b) // len(b))
            out.append(sum(abs(x) for x in b) // len(b))
    return out


def decode(exe, rel, tmp):
    p = subprocess.run([exe, path(rel), tmp],
                       capture_output=True, text=True)
    info = p.stdout.strip()
    pcm = b''
    if os.path.exists(tmp):
        with open(tmp, 'rb') as f:
            pcm = f.read()
        os.remove(tmp)
    return info, pcm


def vm_results(d):
    """name -> (test_audio_dec line, pcm) from a run.cmd out folder"""
    res = {}
    name = None
    with open(os.path.join(d, 'log.txt')) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            if name is None or (' ' not in line and '.' in line):
                name = line
                continue
            pcm = b''
            p = os.path.join(d, name + '.raw')
            if os.path.exists(p):
                with open(p, 'rb') as r:
                    pcm = r.read()
            res[name.lower()] = (line, pcm)
            name = None
    return res


def main():
    if len(sys.argv) < 2:
        print(__doc__)
        return 2
    vm = None
    if sys.argv[1] == '--vm' and len(sys.argv) > 2:
        vm = vm_results(sys.argv[2])
    exe = sys.argv[1]
    record = '--record' in sys.argv and vm is None
    tmp = os.path.join(os.environ.get('TEMP', '.'), 'run_audio_tests.raw')
    ref = {}
    if not record:
        with open(REF) as f:
            for line in f:
                if line.startswith('#') or not line.strip():
                    continue
                parts = line.rstrip('\n').split('|')
                ref[parts[0]] = parts[1:]
    lines = []
    fails = 0
    for rel in CORPUS:
        if vm is not None:
            key = os.path.basename(rel).lower()
            if key not in vm:
                print('FAIL %s: not in the VM log' % rel)
                fails += 1
                continue
            info, pcm = vm[key]
        elif not os.path.exists(path(rel)):
            print('SKIP %s (missing)' % rel)
            continue
        else:
            info, pcm = decode(exe, rel, tmp)
        fields = info.split()
        fmt = fields[0] if fields else '?'
        if fmt in FLOAT_FORMATS:
            chans = int(fields[2])
            check = ','.join(str(x) for x in blocks(pcm, chans))
        else:
            check = hashlib.md5(pcm).hexdigest()
        if record:
            lines.append('%s|%s|%s' % (rel, info, check))
            print('%s: %s' % (rel, info))
            continue
        if rel not in ref:
            print('NEW  %s: %s' % (rel, info))
            continue
        rinfo, rcheck = ref[rel]
        ok = info == rinfo
        why = '' if ok else 'info %s, want %s' % (info, rinfo)
        if ok and fmt in FLOAT_FORMATS:
            a = [int(x) for x in check.split(',')]
            b = [int(x) for x in rcheck.split(',')]
            worst = max(abs(x - y) for x, y in zip(a, b)) if a else 0
            ok = len(a) == len(b) and worst <= TOLERANCE
            why = 'block difference %d' % worst
        elif ok:
            ok = check == rcheck
            why = 'pcm md5 differs'
        print('%s %s%s' % ('ok  ' if ok else 'FAIL', rel,
                           '' if ok else ': ' + why))
        if not ok:
            fails += 1
    if record:
        with open(REF, 'w', newline='\n') as f:
            f.write('# audio_ref.txt - written by port/tools/run_audio_tests.py'
                    ' --record (see its header for the build used)\n'
                    '# path|test_audio_dec line|md5 or blocks\n')
            for l in lines:
                f.write(l + '\n')
        print('wrote %s' % REF)
        return 0
    print('%d failed' % fails)
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
