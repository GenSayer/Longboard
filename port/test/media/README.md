# Audio test corpus

Files for `port/test/test_audio_dec.c` and `port/tools/run_audio_tests.py`
(NetSurf legacy-Windows port).

- `src.wav` - made by a small Python script: 4 s, 44.1 kHz, 16-bit stereo.
  The left channel is a sine sweep; the right is a chord with some noise.
- Every other file here was encoded from `src.wav` with ffmpeg:
  - MP3: `s128.mp3`, `mono22k.mp3` and `vbr32k_id3.mp3` (the last has an
    ID3v2 tag and a LAME header).
  - MP2: `s192.mp2`.
  - Vorbis: `ffvorbis.ogg`.
  - Opus: `s64.opus`, `mono16k.opus`, and `surround51.opus`, a 5.1 file that
    tests the mix-down to stereo.
  - FLAC: `s16.flac`, and `s24_48k.flac` at 24-bit, 48 kHz.
  - WAV: `u8mono.wav` and `imaadpcm.wav`.
- The run also uses four files from a web-platform-tests checkout, if
  there is one (`media/`; see `port/tools/extdirs.py`): `sound_5.mp3`,
  `sine440.mp3`, `speech.wav` and `sound_5.oga`. Without it they are
  skipped.
- `audio_ref.txt` holds the expected results. It was recorded with gcc from the
  port's avlibs tree, built the same way as the MSVC build (opus with
  `OPUS_FAST_INT64=0`). That build matches the untouched upstream
  sources, except Opus, which differs by at most 1 LSB because upstream
  takes its 64-bit multiply path. Every format is checked by the md5 of
  its PCM, except Vorbis, which decodes in floating point and is checked
  against block averages with a small tolerance.

## aac/ (not part of the reference run)

AAC is only in the `aac` build, through the system's decoder, and
never in the official binaries, so these files are kept apart
from the corpus
above and `audio_ref.txt` has no entries for them: the operating system's
decoder differs from one version to the next, so there is nothing to
compare bit for bit. `port/test/audio_test.html` plays them when
`canPlayType` says AAC is available.

- Encoded with ffmpeg's own AAC encoder (AAC-LC only):
  - `lc128.aac`: ADTS, from `src.wav`. ADTS has no edit list, so the
    length includes the encoder's 1024-sample priming.
  - `lc96.m4a` and `mono22k.m4a` (mono, 22.05 kHz): MP4, from `src.wav`;
    the edit list trims the priming, so they last exactly 4 s.
  - `surround51.m4a`: 2 s of six sines (220, 330, 440, 60, 550 and
    660 Hz, made by a Python script) at 48 kHz in 5.1, which tests the
    mix-down.

## Video (`video/`)

Files for `port/test/test_video_dec.c` and `port/tools/run_video_tests.py`,
all made with ffmpeg: short 160x120 clips at
25 fps (`mpeg1_noaudio.mpg` is 176x144 and silent).

- One per video format: `mpeg1.mpg`, `mpeg2.mpg` (decoded by
  lbmpeg2.dll; refused without it), `theora.ogv`, `vp8.webm`, `vp9.webm`, `av1.webm`, `av1.mp4`.
- Other sound codecs in the same containers: `vp8_mp3.mkv`,
  `vp8_flac.mkv`, `vp8_pcm.mkv` (16-bit stereo) and `vp8_f32.mkv` (float)
  keep the video of `vp8.webm` (copied, not re-encoded); the PCM ones are
  cut to 1.5 s to stay small.  `av1_mp3.mp4`, `av1_opus.mp4` and
  `av1_aac.mp4` put MP3, Opus and AAC beside AV1 in MP4.  The AAC one has
  sound only in builds whose lbaudio.dll decodes AAC.
- `port/test/video_formats.html` and `port/test/video_sound.html` show
  them in the browser.
