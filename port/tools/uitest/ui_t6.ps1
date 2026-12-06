$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
$root='C:\Users\anonymous\Documents\netsurf-win9x'
Add-Type -AssemblyName System.Windows.Forms
. "$s\uidrive.ps1"
$d = "$s\ui6"
Copy-Item "$root\port\out\Rel_i386_cl1200\netsurf.exe" "$d\" -Force
$srv = Start-Process -FilePath 'py' -ArgumentList "$s\dlserver.py" -PassThru -WindowStyle Hidden
Start-Sleep -Milliseconds 800
$log = "$d\m.log"
if (Test-Path $log) { Remove-Item $log }
$u = 'file:///' + ("$root\port\test\print_test.html" -replace '\\','/')
$p = Start-NS "$d\netsurf.exe" $u $log
"running: " + (-not $p.HasExited) + " windows: " + @(Tops).Count
if (@(Tops).Count -eq 0) { Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue; return }
$m = Main-Win
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 800
$e = [IntPtr]::Zero
foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -match '^(?i)edit$') { $e = $k } }
function UrlText { $b = New-Object System.Text.StringBuilder 300; [void][U]::GetText($e, 0xD, [IntPtr]300, $b); $b.ToString() }
function Sta { foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -match 'statusbar') { return [U]::Txt($k) } } }
function TypeUrl($t) {
  [void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 200
  Cmd 10102
  [void][U]::SendText($e, 0xC, [IntPtr]::Zero, '')
  foreach ($c in $t.ToCharArray()) { [void][U]::SendMessage($e, 0x102, [IntPtr][int]$c, [IntPtr]::Zero) }
  Start-Sleep -Milliseconds 300
}
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 200
Cmd 10102
[void][U]::SendText($e, 0xC, [IntPtr]::Zero, 'http://localhost:8177/page.html')
[void][U]::SendMessage($e, 0x102, [IntPtr]13, [IntPtr]::Zero)
Start-Sleep -Milliseconds 1200
"visited: '" + [U]::Txt($m) + "' " + (UrlText)
"--- type-ahead"
TypeUrl 'local'
"typed local -> " + (UrlText)
TypeUrl 'http://loc'
"typed http://loc -> " + (UrlText)
TypeUrl 'zzz.nothing'
"typed zzz.nothing -> " + (UrlText)
TypeUrl 'local'
[void][U]::SendMessage($e, 0x102, [IntPtr]8, [IntPtr]::Zero)
Start-Sleep -Milliseconds 200
"after backspace -> " + (UrlText)
"--- bookmark"
TypeUrl 'local'
[void][U]::SendMessage($e, 0x102, [IntPtr]13, [IntPtr]::Zero)
Start-Sleep -Milliseconds 900
"enter on the suggestion: title '" + [U]::Txt($m) + "'"
Cmd 10607; Start-Sleep -Milliseconds 300
Shot $m "$sI_m_added.png"
Cmd 10607; Start-Sleep -Milliseconds 300
Cmd 10314
Start-Sleep -Milliseconds 900
$h = [IntPtr]::Zero
foreach ($t in (Tops)) { if ($t -ne $m) { $h = $t } }
"bookmarks window: " + [U]::Cls($h) + " '" + [U]::Txt($h) + "'"
if ($h -ne [IntPtr]::Zero) { Shot $h "$s\ui_m_bookmarks.png"; [void][U]::PostMessage($h, 0x10, [IntPtr]::Zero, [IntPtr]::Zero); Start-Sleep -Milliseconds 400 }
Cmd 10313
Start-Sleep -Milliseconds 900
$h = [IntPtr]::Zero
foreach ($t in (Tops)) { if ($t -ne $m -and [U]::IsWindowVisible($t)) { $h = $t } }
"history window: " + [U]::Cls($h) + " '" + [U]::Txt($h) + "'"
if ($h -ne [IntPtr]::Zero) { Shot $h "$s\ui_m_history.png"; [void][U]::PostMessage($h, 0x10, [IntPtr]::Zero, [IntPtr]::Zero); Start-Sleep -Milliseconds 400 }
Stop-NS
Stop-Process -Id $srv.Id -Force -ErrorAction SilentlyContinue
