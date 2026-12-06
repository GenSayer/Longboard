$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
$root='C:\Users\anonymous\Documents\netsurf-win9x'
Add-Type -AssemblyName System.Windows.Forms
. "$s\uidrive.ps1"
$u = 'file:///' + ("$root\port\test\pdf_test.html" -replace '\\','/')
$d = "$s\ui6"
Copy-Item "$root\port\out\Rel_i386_cl1200\netsurf.exe" "$d\" -Force
$log = "$d\pdf.log"
if (Test-Path $log) { Remove-Item $log }
$out = "$s\netsurf_out.pdf"
if (Test-Path $out) { Remove-Item $out }
$p = Start-NS "$d\netsurf.exe" $u $log
$m = Main-Win
[void][U]::SetForegroundWindow($m); Start-Sleep -Milliseconds 300
Shot $m "$s\ui_pdf_before.png"
Cmd 10106
$dlg = [IntPtr]::Zero
for ($i = 0; $i -lt 12 -and $dlg -eq [IntPtr]::Zero; $i++) {
  foreach ($t in (Tops)) { if ([U]::Cls($t) -eq '#32770') { $dlg = $t } }
  Start-Sleep -Milliseconds 300
}
"dialog: '" + [U]::Txt($dlg) + "'"
if ($dlg -ne [IntPtr]::Zero) {
  [void][U]::SendText((Kid $dlg 'Edit'), 0xC, [IntPtr]::Zero, $out)
  Start-Sleep -Milliseconds 200
  [void][U]::PostMessage($dlg, 0x111, [IntPtr]1, [IntPtr]::Zero)
  Start-Sleep -Milliseconds 3500
}
"tops: " + ((Tops | ForEach-Object { [U]::Cls($_) + ":" + [U]::Txt($_) }) -join ' | ')
foreach ($k in [U]::Kids($m)) { if ([U]::Cls($k) -match 'statusbar') { "status: " + [U]::Txt($k) } }
if (Test-Path $out) { "pdf bytes: " + (Get-Item $out).Length } else { 'NO PDF' }
Shot $m "$s\ui_pdf_after.png"
Stop-NS
