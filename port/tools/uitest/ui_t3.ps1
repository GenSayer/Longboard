param([string]$Target = 'pdf')
$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
$root='C:\Users\anonymous\Documents\netsurf-win9x'
Add-Type -AssemblyName System.Windows.Forms
. "$s\uidrive.ps1"
$u = 'file:///' + ("$root\port\test\print_test.html" -replace '\\','/')
$d = "$s\ui6"
Copy-Item "$root\port\out\Rel_i386_cl1200\netsurf.exe" "$d\" -Force
$log = "$d\p.log"
if (Test-Path $log) { Remove-Item $log }
$p = Start-NS "$d\netsurf.exe" $u $log
$m = Main-Win
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 300
Cmd 10109
Start-Sleep -Milliseconds 1500
$dlg = [IntPtr]::Zero
foreach ($t in (Tops)) { if ([U]::Cls($t) -eq '#32770') { $dlg = $t } }
"print dialog: '" + [U]::Txt($dlg) + "'"
if ($dlg -eq [IntPtr]::Zero) { Stop-NS; return }
Shot $dlg "$s\ui_p_dialog.png"
$combo = [U]::GetDlgItem($dlg, 1139)
"printer: '" + [U]::Txt($combo) + "'"
$want = if ($Target -eq 'pdf') { 'Microsoft Print to PDF' } else { 'HPE625E8 (HP OfficeJet 9010 series)' }
if ($true) {
  $i = [U]::SendText($combo, 0x158, [IntPtr](-1), $want)
  "index of pdf printer: $i"
  [void][U]::SendMessage($combo, 0x14E, $i, [IntPtr]::Zero)
  [void][U]::SendMessage($dlg, 0x111, [IntPtr]((1 -shl 16) -bor 1139), $combo)
  Start-Sleep -Milliseconds 800
  "selected: " + [U]::SendMessage($combo, 0x147, [IntPtr]::Zero, [IntPtr]::Zero)
  Shot $dlg "$s\ui_p_dialog2.png"
}
[void][U]::PostMessage($dlg, 0x111, [IntPtr]1, [IntPtr]::Zero)
Start-Sleep -Milliseconds 2500
if ($Target -eq 'pdf') {
  $sv = [IntPtr]::Zero
  for ($i = 0; $i -lt 20 -and $sv -eq [IntPtr]::Zero; $i++) {
    [U]::EnumWindows
    foreach ($t in (Tops)) { if ([U]::Cls($t) -eq '#32770') { $sv = $t } }
    Start-Sleep -Milliseconds 400
  }
  "save dialog: '" + [U]::Txt($sv) + "'"
  $out = "$s\print_out.pdf"
  if (Test-Path $out) { Remove-Item $out }
  if ($sv -ne [IntPtr]::Zero) {
    [void][U]::SendText((Kid $sv 'Edit'), 0xC, [IntPtr]::Zero, $out)
    Start-Sleep -Milliseconds 300
    "close during the job, with the save box up:"
    [void][U]::PostMessage($m, 0x10, [IntPtr]::Zero, [IntPtr]::Zero)
    Start-Sleep -Milliseconds 800
    "main still there: " + ((Main-Win) -eq $m)
    [void][U]::PostMessage($sv, 0x111, [IntPtr]1, [IntPtr]::Zero)
  }
  Start-Sleep -Milliseconds 5000
  if (Test-Path $out) { "pdf: " + (Get-Item $out).Length + " bytes" } else { 'no pdf' }
}
Shot $m "$s\ui_p_after.png"
"tops: " + ((Tops | ForEach-Object { [U]::Cls($_) + ":" + [U]::Txt($_) }) -join ' | ')
Stop-NS
