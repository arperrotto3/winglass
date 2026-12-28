# What does Microsoft Defender think of the program? Prints the name of anything it finds.
param([string[]]$files)
$mp = Get-ChildItem "$env:ProgramData\Microsoft\Windows Defender\Platform\*\MpCmdRun.exe", "$env:ProgramFiles\Windows Defender\MpCmdRun.exe" -ErrorAction SilentlyContinue | Sort-Object FullName -Descending | Select-Object -First 1
if (!$mp) { Write-Host 'defender: not on this machine'; exit 0 }
Set-Service WinDefend -StartupType Automatic -ErrorAction SilentlyContinue; Start-Service WinDefend -ErrorAction SilentlyContinue
Set-MpPreference -MAPSReporting Advanced -CloudBlockLevel High -SubmitSamplesConsent NeverSend -ErrorAction SilentlyContinue
& $mp.FullName -SignatureUpdate 2>&1 | Select-Object -Last 2 | ForEach-Object { Write-Host "defender: $_" }
$s = Get-MpComputerStatus -ErrorAction SilentlyContinue
Write-Host "defender: engine $($s.AMEngineVersion), signatures $($s.AntivirusSignatureVersion), on: $($s.AntivirusEnabled)"
$bad = 0
foreach ($f in $files) {
  $o = & $mp.FullName -Scan -ScanType 3 -File $f -DisableRemediation 2>&1; $c = $LASTEXITCODE
  Write-Host "defender: $(Split-Path $f -Leaf) $((Get-FileHash $f).Hash.Substring(0, 16)) exit $c"
  $o | Where-Object { $_ -match 'Threat|found|error|failed' } | ForEach-Object { Write-Host "defender:   $_" }
  if ($c -eq 2) { $bad++ }
}
exit $bad
