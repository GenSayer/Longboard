$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
$root='C:\Users\anonymous\Documents\netsurf-win9x'
Add-Type -AssemblyName System.Windows.Forms
. "$s\uidrive.ps1"
$u = 'file:///' + ("$root\port\test\ui_test.html" -replace '\\','/')
$d = "$s\ui6"
New-Item -ItemType Directory -Force $d | Out-Null
if (-not (Test-Path "$d\NetSurf")) { Copy-Item -Recurse -Force "$s\base6\NetSurf" "$d\" }
Copy-Item "$root\port\out\Rel_i386_cl1200\netsurf.exe" "$d\" -Force
$log = "$d\u.log"
if (Test-Path $log) { Remove-Item $log }
$p = Start-NS "$d\netsurf.exe" $u $log
$m = Main-Win
[void][U]::SetForegroundWindow($m)
Start-Sleep -Milliseconds 400
"main: " + [U]::Cls($m) + " '" + [U]::Txt($m) + "'"
Shot $m "$s\ui_0_page.png"
$draw = Kid $m 'nswsdrawable*'
"drawing area: " + [U]::Cls($draw)

"--- Find"
Cmd 10216
$f = Find-Top 'Find'
"find window: '" + [U]::Txt($f) + "'"
[void][U]::SendText([U]::GetDlgItem($f, 1801), 0xC, [IntPtr]::Zero, 'needle')
[void][U]::PostMessage($f, 0x111, [IntPtr]1803, [IntPtr]::Zero)
Start-Sleep -Milliseconds 700
"status: '" + [U]::Txt([U]::GetDlgItem($f, 1805)) + "'"
Shot $m "$s\ui_1_find.png"
[void][U]::SendText([U]::GetDlgItem($f, 1801), 0xC, [IntPtr]::Zero, 'zzzqqq')
[void][U]::PostMessage($f, 0x111, [IntPtr]1803, [IntPtr]::Zero)
Start-Sleep -Milliseconds 500
"status for absent text: '" + [U]::Txt([U]::GetDlgItem($f, 1805)) + "'"
[void][U]::PostMessage($f, 0x111, [IntPtr]2, [IntPtr]::Zero)
Start-Sleep -Milliseconds 400
"find closed: " + ((Find-Top 'Find') -eq [IntPtr]::Zero)

"--- Right click on plain text"
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 300
function RClick($x, $y) {
  $l = [IntPtr](($y -shl 16) -bor $x)
  [void][U]::PostMessage($draw, 0x204, [IntPtr]2, $l)
  [void][U]::PostMessage($draw, 0x205, [IntPtr]0, $l)
  Start-Sleep -Milliseconds 700
}
function MenuOpen {
  $h = [IntPtr]::Zero
  foreach ($t in (Tops)) { if ([U]::Cls($t) -eq '#32768') { $h = $t } }
  return $h
}
RClick 200 70
"menu shown on text: " + ((MenuOpen) -ne [IntPtr]::Zero)
Screen "$s\ui_2_menu_text.png"
[void][U]::PostMessage($m, 0x1F, [IntPtr]::Zero, [IntPtr]::Zero)  # WM_CANCELMODE
Start-Sleep -Milliseconds 400
[U]::keybd_event(0x1B, 0, 0, [IntPtr]::Zero); [U]::keybd_event(0x1B, 0, 2, [IntPtr]::Zero)
Start-Sleep -Milliseconds 400

"--- Preview"
Cmd 10108
Start-Sleep -Milliseconds 800
$pv = Find-Top 'Print Preview'
"preview window: '" + [U]::Txt($pv) + "'"
if ($pv -ne [IntPtr]::Zero) {
  "label: '" + [U]::Txt([U]::GetDlgItem($pv, 1824)) + "' next enabled " + [U]::IsWindowEnabled([U]::GetDlgItem($pv, 1822))
  Shot $pv "$s\ui_3_preview1.png"
  [void][U]::PostMessage($pv, 0x111, [IntPtr]1822, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 900
  "label: '" + [U]::Txt([U]::GetDlgItem($pv, 1824)) + "'"
  Shot $pv "$s\ui_3_preview2.png"
  [void][U]::PostMessage($pv, 0x111, [IntPtr]1821, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 900
  "back at: '" + [U]::Txt([U]::GetDlgItem($pv, 1824)) + "'"
  Shot $pv "$s\ui_3_preview1b.png"
  [void][U]::PostMessage($pv, 0x111, [IntPtr]2, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 800
}
Shot $m "$s\ui_4_after_preview.png"

"--- View source"
$n = @(Tops).Count
Cmd 10306
Start-Sleep -Milliseconds 1500
"windows before $n after " + @(Tops).Count
$new = $null; foreach ($t in (Tops)) { if ($t -ne $m -and [U]::Cls($t) -eq 'nswsmainwindow') { $new = $t } }
if ($new) { Shot $new "$s\ui_5_source.png"; [void][U]::PostMessage($new, 0x10, [IntPtr]::Zero, [IntPtr]::Zero); Start-Sleep -Milliseconds 700 }

"--- Prefs"
Cmd 10435
Start-Sleep -Milliseconds 700
$ps = $null; foreach ($t in (Tops)) { if ([U]::Cls($t) -eq '#32770') { $ps = $t } }
if ($ps) { "prefs: '" + [U]::Txt($ps) + "'"; Shot $ps "$s\ui_6_prefs.png"; [void][U]::PostMessage($ps, 0x111, [IntPtr]2, [IntPtr]::Zero); Start-Sleep -Milliseconds 500 }

Stop-NS
Select-String -Path $log -Pattern 'ERROR|assert|exception' | Select-Object -First 4 | ForEach-Object { $_.Line.Substring(0,[Math]::Min(140,$_.Line.Length)) }
