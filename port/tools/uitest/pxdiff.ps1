param([string]$A = 'px_old', [string]$B = 'px_new', [int]$N = 7)
$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
Add-Type -ReferencedAssemblies System.Drawing -TypeDefinition @"
using System;
using System.Drawing;
public class PxDiff {
  public static string Run(string fa, string fb) {
    using (Bitmap a = new Bitmap(fa)) using (Bitmap b = new Bitmap(fb)) {
      if (a.Width != b.Width || a.Height != b.Height) return "size differs";
      int minx = 99999, miny = 99999, maxx = -1, maxy = -1, c = 0; int[] band = new int[16]; int low = 9999;
      for (int y = 0; y < a.Height; y++)
        for (int x = 0; x < a.Width; x++)
          if (a.GetPixel(x, y) != b.GetPixel(x, y)) {
            c++; band[y / 50]++; if (y >= 50 && y < low) low = y;
            if (x < minx) minx = x; if (x > maxx) maxx = x;
            if (y < miny) miny = y; if (y > maxy) maxy = y;
          }
      return a.Width + "x" + a.Height + " diffpixels=" + c + " box=(" + minx + "," + miny + ")-(" + maxx + "," + maxy + ") lowest_below_50=" + low + " bands50px=" + string.Join(",", Array.ConvertAll(band, delegate(int v) { return v.ToString(); }));
    }
  }
}
"@
foreach ($i in 0..$N) { "$i " + [PxDiff]::Run("$s\${A}_${i}_5.png", "$s\${B}_${i}_5.png") }
