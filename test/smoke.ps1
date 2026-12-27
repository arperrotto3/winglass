# Runs WinGlass on a real Windows desktop: does it start, draw, hide the taskbar, and give it back after a crash?
param([string]$exe, [string]$out)
$ErrorActionPreference = 'Stop'
$env:WINGLASS_TEST = '1'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class W {
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  public struct R { public int L, T, Right, B; }
}
'@
[W]::SetProcessDPIAware() | Out-Null
New-Item -ItemType Directory -Force $out | Out-Null
$ini = "$env:LOCALAPPDATA\WinGlass\winglass.ini"
$fails = @()
function Check($name, $ok) { Write-Host ("{0}  {1}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $name); if (!$ok) { $script:fails += $name } }
function Tray { $h = [W]::FindWindow('Shell_TrayWnd', $null); $h -ne [IntPtr]::Zero -and [W]::IsWindowVisible($h) }
function Bar { [W]::FindWindow('WinGlassBar', 'WinGlass') }
function Shot($name) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $i = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  [System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $i.Save("$out\$name.png")
}
$p = Start-Process $exe -ArgumentList '--shot', "`"$out\preview.png`"" -Wait -PassThru
Check "draws a picture (exit $($p.ExitCode))" ($p.ExitCode -eq 0)

$hadTray = Tray
Write-Host "Windows taskbar present: $hadTray"
$app = Start-Process $exe -PassThru
Start-Sleep 3
Check 'keeps running' (!$app.HasExited)
Check 'shows its bar' ((Bar) -ne [IntPtr]::Zero -and [W]::IsWindowVisible((Bar)))
Check 'leaves the taskbar alone at first' ((Tray) -eq $hadTray)
$r = New-Object W+R; [W]::GetWindowRect((Bar), [ref]$r) | Out-Null; $w1 = $r.Right - $r.L
$n = Start-Process charmap -PassThru; Start-Sleep 3
[W]::GetWindowRect((Bar), [ref]$r) | Out-Null; $w2 = $r.Right - $r.L
Check "grows when a program opens ($w1 -> $w2)" ($w2 -gt $w1)
[W]::SetCursorPos($r.L + 85, [int](($r.T + $r.B) / 2)) | Out-Null; Start-Sleep 1
Shot 'desktop'
[W]::SetCursorPos(5, 5) | Out-Null; Start-Sleep 2
$app.Refresh(); $c = $app.TotalProcessorTime.TotalMilliseconds; Start-Sleep 5; $app.Refresh()
$idle = ($app.TotalProcessorTime.TotalMilliseconds - $c) / 50
Write-Host ("at rest: {0:n2} % of one core, {1:n0} MB" -f $idle, ($app.PrivateMemorySize64 / 1MB))
Check 'is quiet at rest' ($idle -lt 5)
Stop-Process $n
Stop-Process $app; Start-Sleep 1

if ($hadTray) {
  Set-Content $ini "[winglass]`r`nreplace=1" -Encoding ascii
  $app = Start-Process $exe -PassThru; Start-Sleep 4
  Check 'hides the taskbar when asked' (!(Tray))
  Shot 'replaced'
  Stop-Process $app -Force; Start-Sleep 3
  Check 'taskbar is back after a crash' (Tray)
  Remove-Item $ini
}
if ($fails) { Write-Host "failed: $($fails -join '; ')"; exit 1 }
