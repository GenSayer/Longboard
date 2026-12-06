# UI driver helpers: dot-source, then Start-NS / Cmd / Shot etc.
Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Text;
using System.Collections.Generic;
using System.Runtime.InteropServices;
public class U {
  public delegate bool EnumProc(IntPtr h, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumProc p, IntPtr l);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr h, EnumProc p, IntPtr l);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetClassName(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll", CharSet=CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, StringBuilder s, int n);
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] public static extern IntPtr SendText(IntPtr h, uint m, IntPtr w, string l);
  [DllImport("user32.dll", CharSet=CharSet.Unicode, EntryPoint="SendMessageW")] public static extern IntPtr GetText(IntPtr h, uint m, IntPtr w, StringBuilder l);
  [StructLayout(LayoutKind.Sequential)] public struct RECT { public int L, T, R, B; }
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out RECT r);
  [DllImport("user32.dll")] public static extern bool PrintWindow(IntPtr h, IntPtr hdc, uint flags);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetDlgItem(IntPtr h, int id);
  [DllImport("user32.dll")] public static extern bool IsWindowEnabled(IntPtr h);
  [DllImport("user32.dll")] public static extern int GetDlgCtrlID(IntPtr h);
  [DllImport("user32.dll")] public static extern void keybd_event(byte vk, byte scan, uint flags, IntPtr extra);
  public static string Cls(IntPtr h) { var c = new StringBuilder(128); GetClassName(h, c, 128); return c.ToString(); }
  public static string Txt(IntPtr h) { var c = new StringBuilder(256); GetWindowText(h, c, 256); return c.ToString(); }
  public static List<IntPtr> Tops(uint pid) {
    var o = new List<IntPtr>();
    EnumWindows((h, l) => { uint p; GetWindowThreadProcessId(h, out p);
      if (p == pid && IsWindowVisible(h)) o.Add(h); return true; }, IntPtr.Zero);
    return o;
  }
  public static List<IntPtr> Kids(IntPtr top) {
    var o = new List<IntPtr>();
    EnumChildWindows(top, (h, l) => { o.Add(h); return true; }, IntPtr.Zero);
    return o;
  }
}
"@
$script:WM_COMMAND = 0x111
function Start-NS($exe, $url, [string]$log) {
  $d = Split-Path $exe
  $args2 = @()
  if ($log) { $args2 += '-V'; $args2 += $log }
  if ($url) { $args2 += $url }
  $p = Start-Process -FilePath $exe -ArgumentList $args2 -WorkingDirectory $d -PassThru
  $script:proc = $p
  for ($i = 0; $i -lt 40; $i++) {
    Start-Sleep -Milliseconds 250
    if ((Find-Top 'NetSurf') -ne [IntPtr]::Zero -or @([U]::Tops([uint32]$p.Id)).Count -gt 0) { break }
  }
  Start-Sleep -Milliseconds 1200
  return $p
}
function Tops { return @([U]::Tops([uint32]$script:proc.Id)) }
function Find-Top($text) { foreach ($h in (Tops)) { if ([U]::Txt($h) -like "*$text*") { return $h } }; return [IntPtr]::Zero }
function Main-Win { foreach ($h in (Tops)) { if ([U]::Cls($h) -eq 'nswsmainwindow' -or [U]::Cls($h) -like 'nsws*main*') { return $h } }; return (Tops)[0] }
function Kid($top, $cls) { foreach ($h in [U]::Kids($top)) { if ([U]::Cls($h) -like $cls) { return $h } }; return [IntPtr]::Zero }
function Cmd($id) { [void][U]::PostMessage((Main-Win), $script:WM_COMMAND, [IntPtr]$id, [IntPtr]::Zero); Start-Sleep -Milliseconds 600 }
function Shot($h, $file) {
  $r = New-Object U+RECT
  [void][U]::GetWindowRect($h, [ref]$r)
  $bmp = New-Object System.Drawing.Bitmap ($r.R - $r.L), ($r.B - $r.T)
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $hdc = $g.GetHdc()
  [void][U]::PrintWindow($h, $hdc, 2)
  $g.ReleaseHdc($hdc); $g.Dispose()
  $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
}
function Screen($file) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($b.X, $b.Y, 0, 0, $b.Size)
  $g.Dispose(); $bmp.Save($file, [System.Drawing.Imaging.ImageFormat]::Png); $bmp.Dispose()
}
function Stop-NS {
  foreach ($h in (Tops)) { [void][U]::PostMessage($h, 0x10, [IntPtr]::Zero, [IntPtr]::Zero) }
  if (-not $script:proc.WaitForExit(6000)) { Stop-Process -Id $script:proc.Id -Force; 'killed' } else { "exit $($script:proc.ExitCode)" }
}
