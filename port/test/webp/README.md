# WebP test files

Made for this project with ffmpeg's libwebp encoder from
`port/test/jxl/rgb-alpha-8.png`, a copy of libpng's test image
`contrib/testpngs/rgb-alpha-8.png` (libpng licence; see CREDITS.md):

- `rgb-8_q80.webp`: lossy, quality 80, no alpha;
- `rgb-alpha-8_q80.webp`: lossy, quality 80, with alpha;
- `rgb-alpha-8_ll.webp`: lossless, with alpha.

Used by `port/test/codec_dll_test.html`.
