$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
$root='C:\Users\anonymous\Documents\netsurf-win9x'
Add-Type -AssemblyName System.Windows.Forms
. "$s\uidrive.ps1"
$u = 'file:///' + ("$root\port\test\ui_test.html" -replace '\\','/')
$d = "$s\ui6"
Copy-Item "$root\port\out\Rel_i386_cl1200\netsurf.exe" "$d\" -Force
if (Test-Path "$d\Downloads") { Remove-Item -Recurse -Force "$d\Downloads" }
$out = "$s\uisave"
if (Test-Path $out) { Remove-Item -Recurse -Force $out }
New-Item -ItemType Directory $out | Out-Null
$srv = Start-Process -FilePath 'py' -ArgumentList "$s\dlserver.py" -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 800
$log = "$d\u.log"
if (Test-Path $log) { Remove-Item $log }
$p = Start-NS "$d\netsurf.exe" $u $log
$m = Main-Win
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 300
$draw = Kid $m 'nswsdrawable*'

function FileDlg($path) {
  # fill in the file dialog that is open, and accept it
  $dlg = [IntPtr]::Zero
  for ($i = 0; $i -lt 12 -and $dlg -eq [IntPtr]::Zero; $i++) {
    foreach ($t in (Tops)) { if ([U]::Cls($t) -eq '#32770') { $dlg = $t } }
    Start-Sleep -Milliseconds 300
  }
  if ($dlg -eq [IntPtr]::Zero) { 'no file dialog'; return }
  "dialog '" + [U]::Txt($dlg) + "'"
  $edit = Kid $dlg 'Edit'
  [void][U]::SendText($edit, 0xC, [IntPtr]::Zero, $path)
  Start-Sleep -Milliseconds 200
  [void][U]::PostMessage($dlg, 0x111, [IntPtr]1, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 1300
}
function RClickOn($x, $y) {
  $l = [IntPtr](($y -shl 16) -bor $x)
  [void][U]::PostMessage($draw, 0x204, [IntPtr]2, $l)
  [void][U]::PostMessage($draw, 0x205, [IntPtr]0, $l)
  Start-Sleep -Milliseconds 800
}
function MenuClose {
  [U]::keybd_event(0x1B, 0, 0, [IntPtr]::Zero); [U]::keybd_event(0x1B, 0, 2, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 400
}
function Sta { $e=[IntPtr]::Zero; foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -match 'statusbar') { $e = $k } }; [U]::Txt($e) }

"--- right click link, copy address"
RClickOn 80 140
Screen "$s\ui_7_menu_link.png"
MenuClose
Cmd 10613
"clipboard: " + (Get-Clipboard)

"--- right click image, copy address"
RClickOn 40 190
Screen "$s\ui_7_menu_image.png"
MenuClose
Cmd 10616
"clipboard: " + (Get-Clipboard)

"--- right click field"
RClickOn 80 225
Screen "$s\ui_7_menu_field.png"
MenuClose

"--- select all, copy"
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 200
Cmd 10215
Start-Sleep -Milliseconds 300
Cmd 10212
Start-Sleep -Milliseconds 300
$c = (Get-Clipboard) -join ' '
"clipboard after select all + Edit>Copy starts: " + $c.Substring(0, [Math]::Min(60, $c.Length))

"--- save complete"
Cmd 10104
FileDlg "$out\saved.html"
"status: " + (Sta)
Get-ChildItem "$out" -Recurse | Select-Object FullName, Length | ForEach-Object { "  " + $_.FullName.Replace($out,'') + " " + $_.Length }

"--- save as text"
Cmd 10105
FileDlg "$out\page.txt"
"status: " + (Sta)
if (Test-Path "$out\page.txt") { "text: " + ((Get-Content "$out\page.txt" -TotalCount 3) -join ' / ') }

"--- open file"
Cmd 10600
FileDlg "$out\saved\index.html"
Start-Sleep -Milliseconds 900
"title: " + [U]::Txt($m)
"url: " + [U]::Txt((Kid $m 'Edit'))
Shot $m "$s\ui_8_opened_saved.png"
Cmd 10309   # back
Start-Sleep -Milliseconds 900
"back title: " + [U]::Txt($m)

"--- view source"
Cmd 10306
Start-Sleep -Milliseconds 1500
$new = $null; foreach ($t in (Tops)) { if ($t -ne $m -and [U]::Cls($t) -eq 'nswsmainwindow') { $new = $t } }
if ($new) { Shot $new "$s\ui_8_source.png"; "source title: " + [U]::Txt($new); [void][U]::PostMessage($new, 0x10, [IntPtr]::Zero, [IntPtr]::Zero); Start-Sleep -Milliseconds 700 }

"--- download by clicking a link"
$l = [IntPtr]((140 -shl 16) -bor 80)
[void][U]::PostMessage($draw, 0x201, [IntPtr]1, $l)
[void][U]::PostMessage($draw, 0x202, [IntPtr]0, $l)
Start-Sleep -Milliseconds 1800
$dl = Find-Top 'Downloads'
"downloads window: '" + [U]::Txt($dl) + "'"
"--- two more at once, one without a length, one with a filename header"
"main kids: " + (([U]::Kids($m) | ForEach-Object { [U]::Cls($_) } | Select-Object -Unique) -join ', ')
function Navigate($url) {
  $e = [IntPtr]::Zero
  foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -match '^(?i)edit$') { $e = $k } }
  [void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 300
  Cmd 10102
  [void][U]::SendText($e, 0xC, [IntPtr]::Zero, $url)
  [void][U]::PostMessage($e, 0x102, [IntPtr]13, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 700
}
Navigate 'http://127.0.0.1:8177/nolen.bin'
Navigate 'http://127.0.0.1:8177/Quick%20File.txt'
Start-Sleep -Milliseconds 1500
if ($dl -ne [IntPtr]::Zero) { Shot $dl "$s\ui_9_dl_running.png" }
"--- cancel the top item (the newest running)"
$list = [U]::GetDlgItem($dl, 1811)
"list count " + [U]::SendMessage($list, 0x18B, [IntPtr]::Zero, [IntPtr]::Zero)
[void][U]::SendMessage($list, 0x186, [IntPtr]1, [IntPtr]::Zero)
[void][U]::SendMessage($dl, 0x111, [IntPtr]((1 -shl 16) -bor 1811), $list)
Start-Sleep -Milliseconds 300
"cancel enabled " + [U]::IsWindowEnabled([U]::GetDlgItem($dl, 1812))
[void][U]::PostMessage($dl, 0x111, [IntPtr]1812, [IntPtr]::Zero)
Start-Sleep -Milliseconds 9000
Shot $dl "$s\ui_9_dl_done.png"
"files:"
Get-ChildItem "$d\Downloads" -ErrorAction SilentlyContinue | ForEach-Object { "  " + $_.Name + " " + $_.Length }

"--- second download of the same name gets a number"
Navigate 'http://127.0.0.1:8177/Quick%20File.txt'
Start-Sleep -Milliseconds 1500
Get-ChildItem "$d\Downloads" -ErrorAction SilentlyContinue | ForEach-Object { "  " + $_.Name + " " + $_.Length }

"--- keyboard"
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 400
[void][U]::keybd_event(0x11, 0, 0, [IntPtr]::Zero); [void][U]::keybd_event(0x46, 0, 0, [IntPtr]::Zero); [void][U]::keybd_event(0x46, 0, 2, [IntPtr]::Zero); [void][U]::keybd_event(0x11, 0, 2, [IntPtr]::Zero)
Start-Sleep -Milliseconds 700
"ctrl+f opened find: " + ((Find-Top 'Find') -ne [IntPtr]::Zero)
Stop-NS
Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue
