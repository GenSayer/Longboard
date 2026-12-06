# rebuild.ps1 [-Fe] [-Vc6Only]: build both compilers; -Fe drops the frontend's
# objects first, as NMAKE doesn't see header changes.  Prints failures only.
param([switch]$Fe, [switch]$Vc6Only, [string]$Targets = 'all')
$s='C:\Users\anonymous\AppData\Local\Temp\claude\17924a73bbf44418\13edb1d2-5cc8-4acf-9186-e9a82d5ee9a1\scratchpad'
Set-Location C:\Users\anonymous\Documents\netsurf-win9x
python port\tools\genres.py | Out-Null
$sets = @(,@('vc6','Rel_i386_cl1200'))
if (-not $Vc6Only) { $sets += ,@('vc4','Rel_i386_cl1010') }
foreach ($b in $sets) {
  if ($Fe) { Remove-Item "port\out\$($b[1])\obj\netsurf-win32legacy\*.obj" -Force -ErrorAction SilentlyContinue }
  $log = "$s\b_$($b[0]).log"
  & cmd /c "$s\$($b[0]).cmd" $Targets.Split(' ') > $log 2>&1
  "$($b[0]): " + (Get-Content $log -Tail 1)
  Select-String -Path $log -Pattern ' error |fatal|unresolved' -CaseSensitive | Select-Object -First 14 | ForEach-Object { $_.Line.Substring(0,[Math]::Min(160,$_.Line.Length)) }
}
