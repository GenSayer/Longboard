# Longboard artwork

Drawn for Longboard (2026-12-05): a longboard riding a breaking wave.
MIT licence, like NetSurf's artwork. Sources:

- `logo.html`: the icon and the 308 x 86 banner as SVG, built in script.
  Small icon sizes get thicker lines and a wider board. The page renders
  each size in a canvas and posts the pixels to `serve.py`.
- `serve.py`: serves this folder on http://127.0.0.1:8795/ and saves the
  posted pixels as `out/*.rgba`.
- `convert.py DEST`: makes, in DEST, `Longboard.ico` (32-bit 16/24/32/48
  plus 4-bit 16/32 with the VGA palette, as NetSurf.ico had), `banner.bmp`
  (24-bit, the About box), `longboard.png` (the banner, about:logo) and
  `longboard-16/32/256.png`.

To regenerate:

    python serve.py              (leave it running)
    open http://127.0.0.1:8795/logo.html in a browser; wait for "done"
    python convert.py ..\..\..\netsurf\frontends\win32legacy\res
    python ..\genres.py

The banner text uses Trebuchet MS (Verdana, then sans-serif, if missing),
so the browser that renders it should have it.
