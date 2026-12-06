$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
$root='C:\Users\anonymous\Documents\netsurf-win9x'
Add-Type -AssemblyName System.Windows.Forms
. "$s\uidrive.ps1"
$u = 'file:///' + ("$root\port\test\ui_test.html" -replace '\\','/')
$d = "$s\ui6"
Copy-Item "$root\port\out\Rel_i386_cl1200\netsurf.exe" "$d\" -Force
$log = "$d\t.log"
if (Test-Path $log) { Remove-Item $log }
$p = Start-NS "$d\netsurf.exe" $u $log
$m = Main-Win
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 300
function TabCtl { foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -eq 'SysTabControl32') { return $k } }; return [IntPtr]::Zero }
function TabCount { $t = TabCtl; [int][U]::SendMessage($t, 0x1304, [IntPtr]::Zero, [IntPtr]::Zero) }
function TabCur { $t = TabCtl; [int][U]::SendMessage($t, 0x130B, [IntPtr]::Zero, [IntPtr]::Zero) }
function Url { foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -match '^(?i)edit$') { $b = New-Object System.Text.StringBuilder 300; [void][U]::GetText($k, 0xD, [IntPtr]300, $b); return $b.ToString() } } }
function State($n) { "$n tabs=" + (TabCount) + " current=" + (TabCur) + " title='" + [U]::Txt($m) + "' url=" + (Url) }
$draw0 = Kid $m 'nswsdrawable*'
State 'start'
"strip visible with one tab: " + [U]::IsWindowVisible((TabCtl))

"--- Ctrl+T"
[U]::keybd_event(0x11,0,0,[IntPtr]::Zero); [U]::keybd_event(0x54,0,0,[IntPtr]::Zero); [U]::keybd_event(0x54,0,2,[IntPtr]::Zero); [U]::keybd_event(0x11,0,2,[IntPtr]::Zero)
Start-Sleep -Milliseconds 1200
State 'after ctrl+t'
"strip visible: " + [U]::IsWindowVisible((TabCtl))
Shot $m "$s\ui_t_two.png"

"--- open link in a background tab from the first tab"
Cmd 10603
Start-Sleep -Milliseconds 1000
State 'third tab'
Cmd 10606
Start-Sleep -Milliseconds 600
State 'prev tab'
Cmd 10605
Start-Sleep -Milliseconds 600
Cmd 10605
Start-Sleep -Milliseconds 600
State 'next x2 wraps'
"--- switch by the strip"
$t = TabCtl
[void][U]::SendMessage($t, 0x1330, [IntPtr]1, [IntPtr]::Zero)   # TCM_SETCURFOCUS
Start-Sleep -Milliseconds 600
State 'strip select 1'

"--- right click link in tab 0, open in new tab"
Cmd 10606
Start-Sleep -Milliseconds 500
State 'back on first'
$draw = [IntPtr]::Zero
foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -like 'nswsdrawable*' -and [U]::IsWindowVisible($k)) { $draw = $k } }
$l = [IntPtr]((140 -shl 16) -bor 300)
[void][U]::PostMessage($draw, 0x204, [IntPtr]2, $l)
[void][U]::PostMessage($draw, 0x205, [IntPtr]0, $l)
Start-Sleep -Milliseconds 800
Screen "$s\ui_t_menu.png"
[U]::keybd_event(0x1B,0,0,[IntPtr]::Zero); [U]::keybd_event(0x1B,0,2,[IntPtr]::Zero)
Start-Sleep -Milliseconds 400
Cmd 10617
Start-Sleep -Milliseconds 1200
State 'link opened in background'
Shot $m "$s\ui_t_four.png"

"--- each tab keeps its scroll"
Cmd 10605; Start-Sleep -Milliseconds 400
Cmd 10606; Start-Sleep -Milliseconds 400
State 'round trip'

"--- find binds to one tab, tab switch closes it"
Cmd 10216
"find open: " + ((Find-Top 'Find') -ne [IntPtr]::Zero)
Cmd 10605
Start-Sleep -Milliseconds 400
"find after switching: " + ((Find-Top 'Find') -ne [IntPtr]::Zero)

"--- view source lands in a tab"
Cmd 10306
Start-Sleep -Milliseconds 1200
State 'source tab'

"--- close tabs"
Cmd 10604; Start-Sleep -Milliseconds 700
State 'closed one'
Cmd 10604; Start-Sleep -Milliseconds 700
State 'closed two'
Cmd 10604; Start-Sleep -Milliseconds 700
State 'closed three'
Shot $m "$s\ui_t_after_close.png"
Cmd 10604; Start-Sleep -Milliseconds 700
State 'closed four'
"strip visible: " + [U]::IsWindowVisible((TabCtl))
Shot $m "$s\ui_t_one.png"

"--- + button"
$plus = [IntPtr]::Zero
foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -eq 'Button' -and [U]::Txt($k) -eq '+') { $plus = $k } }
"plus found: " + ($plus -ne [IntPtr]::Zero) + " visible: " + [U]::IsWindowVisible($plus)
[void][U]::PostMessage($plus, 0xF5, [IntPtr]::Zero, [IntPtr]::Zero)
Start-Sleep -Milliseconds 1000
State 'after plus'
Shot $m "$s\ui_t_plus.png"
foreach ($i in 1..12) { Cmd 10603; Start-Sleep -Milliseconds 200 }
State 'many tabs'
Shot $m "$s\ui_t_many.png"
foreach ($i in 1..12) { Cmd 10604; Start-Sleep -Milliseconds 200 }
State 'closed many'
"--- whole window with tabs open"
Cmd 10603; Start-Sleep -Milliseconds 800
Cmd 10603; Start-Sleep -Milliseconds 800
State 'three again'
Stop-NS
Select-String -Path $log -Pattern 'font width cache' | ForEach-Object { $_.Line -replace '^.*\\','' }
