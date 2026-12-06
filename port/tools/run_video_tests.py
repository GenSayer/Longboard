#!/usr/bin/env python3
"""
run_video_tests.py - decodes the video test corpus with test_video_dec and
compares the frames with ffmpeg's (NetSurf legacy-Windows port).

    py port/tools/run_video_tests.py EXE [--ffmpeg PATH] [--keep DIR]
    py port/tools/run_video_tests.py --vm DIR [--ffmpeg PATH]

--vm: the RISC builds run in NT VMs without Python.  The binary zips carry
a videotest folder (test_video_dec.exe, lbmpeg2.dll, the clips and
port/test/media/run_video_vm.cmd as run.cmd); run.cmd writes out/log.txt
and out/NAME.bgra, and DIR is that out folder copied back.

For each file in port/test/media/video that the build can decode, ffmpeg
writes its frames as BGRA (-pix_fmt bgra -f rawvideo) and test_video_dec
writes its own; each frame's PSNR is worked out over the three colour
channels, and the file passes when the frame count matches and the worst
frame is at least MIN_PSNR dB.  Theora, VP8, VP9 and AV1 define the
decoded picture bit for bit; MPEG-1 and MPEG-2 only bound the IDCT's error
(IEEE 1180), so pl_mpeg and ffmpeg may differ a little and the difference
can build up until the next intra frame.  On top of that, the YUV to RGB
conversion is table-driven and rounded differently from ffmpeg's swscale.  The MD5 of each output
is printed too: builds of the same tree must agree on it.

test_video_dec's own checks (seeking to the middle frame, reading the
sound) are in its seek= field.
"""

import array
import hashlib
import math
import os
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
VDIR = os.path.join(ROOT, 'port', 'test', 'media', 'video')
FFMPEG = os.path.join(os.environ.get('APPDATA', ''), 'ffmpeg.exe')
MIN_PSNR = 35.0

# file, video format number (nsvideo.h) it needs
CORPUS = [
    ('mpeg1.mpg', 8),
    ('mpeg1_noaudio.mpg', 8),
    ('mpeg2.mpg', 9),
    ('theora.ogv', 10),
    ('vp8.webm', 11),
    ('vp9.webm', 12),
    ('av1.webm', 13),
    ('av1.mp4', 13),
    ('vp9.mp4', 12),
    # more than 8 bits: ffmpeg interpolates the chroma there, nsvideo takes
    # the nearest sample, so the reference is made with the nearest too
    ('vp9_10bit.webm', 12, 'nearest'),
    ('vp9_12bit444.webm', 12, 'nearest'),
    # sound tracks in other codecs (test_video_dec reads them; the sound
    # was checked against ffmpeg by hand)
    ('theora_opus.ogv', 10),
    ('vp8_mp3.mkv', 11),
    ('vp8_flac.mkv', 11),
    ('vp8_pcm.mkv', 11),
    ('vp8_f32.mkv', 11),
    ('av1_mp3.mp4', 13),
    ('av1_opus.mp4', 13),
    ('av1_aac.mp4', 13),
]


def psnr(a, b):
    """PSNR of two equal-length BGRA byte strings, alpha left out"""
    if len(a) != len(b) or not a:
        return 0.0
    x = array.array('B', a)
    y = array.array('B', b)
    se = 0
    n = 0
    for c in range(3):
        xs = x[c::4]
        ys = y[c::4]
        se += sum((p - q) * (p - q) for p, q in zip(xs, ys))
        n += len(xs)
    if se == 0:
        return 99.0
    return 10 * math.log10(255.0 * 255.0 * n / se)


def vm_results(d):
    """name -> (test_video_dec line, frames) from a run.cmd out folder"""
    res = {}
    name = None
    with open(os.path.join(d, 'log.txt')) as f:
        for line in f:
            line = line.strip()
            if not line:
                continue
            if name is None:
                name = line
                continue
            bgra = b''
            p = os.path.join(d, name + '.bgra')
            if os.path.exists(p):
                with open(p, 'rb') as r:
                    bgra = r.read()
            res[name.lower()] = (line, bgra)
            name = None
    return res


def main():
    args = sys.argv[1:]
    if not args:
        print(__doc__)
        return 2
    vm = None
    if args[0] == '--vm' and len(args) > 1:
        vm = vm_results(args[1])
        exe = None
    else:
        exe = os.path.abspath(args[0])
    ffmpeg = FFMPEG
    keep = None
    if '--ffmpeg' in args:
        ffmpeg = args[args.index('--ffmpeg') + 1]
    if '--keep' in args:
        keep = args[args.index('--keep') + 1]
    work = keep or tempfile.mkdtemp(prefix='nsvid')
    os.makedirs(work, exist_ok=True)
    fails = 0
    for entry in CORPUS:
        name, fmt = entry[0], entry[1]
        src = os.path.join(VDIR, name)
        if not os.path.exists(src):
            continue
        base = os.path.join(work, name.replace('.', '_'))
        if vm is not None:
            if name.lower() not in vm:
                continue
            line, bgra = vm[name.lower()]
            with open(base + '.bgra', 'wb') as o:
                o.write(bgra)
            rc = 1 if line.startswith('open failed') else 0
            err = ''
        else:
            res = subprocess.run([exe, src, base + '.bgra', base + '.raw'],
                                 capture_output=True, text=True)
            line = (res.stdout.strip().splitlines() or [''])[-1]
            rc, err = res.returncode, res.stderr.strip()
        f = line.split()
        if rc != 0 and line.startswith('open failed'):
            print('%-20s skipped (%s)' % (name, line))
            continue
        if len(f) < 13:
            print('%-20s FAIL: %s %s' % (name, line, err))
            fails += 1
            continue
        w, h, frames = int(f[1]), int(f[2]), int(f[10])
        # -vsync 0: each decoded frame once (else ffmpeg repeats the last
        # one when the sound track runs longer)
        conv = ['-pix_fmt', 'bgra']
        if 'nearest' in entry[2:]:
            conv = ['-vf', 'scale=flags=neighbor:sws_dither=none,format=bgra']
        subprocess.run([ffmpeg, '-v', 'error', '-y', '-i', src, '-vsync',
                        '0'] + conv + ['-f', 'rawvideo', base + '.ref'],
                       check=True)
        ours = open(base + '.bgra', 'rb').read()
        ref = open(base + '.ref', 'rb').read()
        fsz = w * h * 4
        rframes = len(ref) // fsz if fsz else 0
        worst = 99.0
        for i in range(min(frames, rframes)):
            p = psnr(ours[i * fsz:(i + 1) * fsz], ref[i * fsz:(i + 1) * fsz])
            worst = min(worst, p)
        ok = frames == rframes and worst >= MIN_PSNR and line.endswith('seek=OK')
        if not ok:
            fails += 1
        print('%-20s %s  %dx%d frames %d/%d worst %.1f dB  %s  md5 %s' % (
            name, 'ok  ' if ok else 'FAIL', w, h, frames, rframes, worst,
            f[12], hashlib.md5(ours).hexdigest()[:12]))
    print('%d failed' % fails)
    return 1 if fails else 0


if __name__ == '__main__':
    sys.exit(main())
