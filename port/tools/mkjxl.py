"""Encode test JPEG XL files with IrfanView's Jpeg_XL plugin (libjxl), using
a private ini folder per setting (the user's IrfanView settings are left
alone), and decode each back to PPM with IrfanView as the reference for
run_jxl_tests.py.  Native Windows Python; made port/test/jxl/matrix.

    python mkjxl.py OUTDIR SRC...

The plugin reads [JXL] Lossless, Quality, Speed (effort) and Progressive
from i_view64.ini in the /ini= folder.
"""
import os
import subprocess
import sys

IV = r"C:\Program Files\IrfanView\i_view64.exe"
SETTINGS = {
    "ll": dict(Lossless=1, Quality=100, Speed=7, Progressive=0),
    "q90": dict(Lossless=0, Quality=90, Speed=7, Progressive=0),
    "q60": dict(Lossless=0, Quality=60, Speed=7, Progressive=0),
    "q75p": dict(Lossless=0, Quality=75, Speed=7, Progressive=1),
    "llfast": dict(Lossless=1, Quality=100, Speed=1, Progressive=0),
    "q85e9": dict(Lossless=0, Quality=85, Speed=9, Progressive=0),
}


def run(args):
    subprocess.run(args, timeout=120, check=False)


def main():
    out = os.path.abspath(sys.argv[1])
    os.makedirs(out, exist_ok=True)
    for name, st in SETTINGS.items():
        ini = os.path.join(out, "ini_" + name)
        os.makedirs(ini, exist_ok=True)
        with open(os.path.join(ini, "i_view64.ini"), "w") as f:
            f.write("[JXL]\n")
            for k, v in st.items():
                f.write("%s=%s\n" % (k, v))
        for src in sys.argv[2:]:
            base = os.path.splitext(os.path.basename(src))[0]
            dst = os.path.join(out, "%s_%s.jxl" % (base, name))
            run([IV, os.path.abspath(src), "/ini=" + ini + "\\",
                 "/convert=" + dst])
            if os.path.exists(dst):
                run([IV, dst, "/ini=" + ini + "\\",
                     "/convert=" + dst[:-4] + ".ref.ppm"])
                print(dst, os.path.getsize(dst))
            else:
                print("FAILED", dst)


main()
