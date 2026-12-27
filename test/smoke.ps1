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
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, int d, UIntPtr e);
  public static void Move(int x, int y) { SetCursorPos(x, y); mouse_event(1, 1, 0, 0, UIntPtr.Zero); mouse_event(1, -1, 0, 0, UIntPtr.Zero); }
  public static void Down() { mouse_event(2, 0, 0, 0, UIntPtr.Zero); }
  public static void Up() { mouse_event(4, 0, 0, 0, UIntPtr.Zero); }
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
$p = Start-Process $exe -ArgumentList '--shot', "`"$out\drawing.png`"" -Wait -PassThru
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
function Rect($h) { $q = New-Object W+R; [W]::GetWindowRect($h, [ref]$q) | Out-Null; $q }
function Panel { [W]::FindWindow('WinGlassPreview', 'WinGlass preview') }
$n.Refresh(); $cm = $n.MainWindowHandle
# From the right: clock 86 + margin 8, quick settings 48, gap 8, then the newest app.
$y = [int](($r.T + $r.B) / 2); $last = $r.Right - 86 - 8 - 48 - 8 - 24
[W]::Move($last, $y); Start-Sleep 2
Check 'shows a preview on hover' ([W]::IsWindowVisible((Panel)))
$v = Rect (Panel); Write-Host "preview $($v.Right - $v.L) x $($v.B - $v.T)"
Check 'the preview has a picture and sits above the bar' (($v.B - $v.T) -gt 120 -and $v.B -lt $r.T)
Shot 'preview'
$i = New-Object System.Drawing.Bitmap "$out\preview.png"
function Colours($q) { $c = @{}; for ($x = $q.L + 2; $x -lt $q.Right - 2; $x += 3) { for ($z = $q.T + 2; $z -lt $q.B - 2; $z += 3) { $c[$i.GetPixel($x, $z).ToArgb()] = 1 } }; $c.Count }
$cb = Colours $r; $cp = Colours $v; $i.Dispose()
Write-Host "colours: bar $cb, preview $cp"
Check 'neither is blank' ($cb -gt 40 -and $cp -gt 40)
[W]::Move($last, $y); [W]::Down(); Start-Sleep -Milliseconds 80; [W]::Up(); Start-Sleep 2
Check 'a click minimizes the program in front' ([W]::IsIconic($cm))
[W]::Move($last + 60, $y); Start-Sleep 1; [W]::Move($last, $y); Start-Sleep 2
$v = Rect (Panel)
[W]::Move([int](($v.L + $v.Right) / 2), $v.B - 40); Start-Sleep 1
Check 'the preview stays while the pointer is on it' ([W]::IsWindowVisible((Panel)))
[W]::Down(); [W]::Up(); Start-Sleep 2
Check 'a click on the preview brings the window back' (![W]::IsIconic($cm) -and [W]::GetForegroundWindow() -eq $cm)
Check 'and closes the preview' (![W]::IsWindowVisible((Panel)))
# Drag the newest app to the far left.
[W]::Move($last, $y); [W]::Down()
for ($x = $last; $x -gt $r.L + 70; $x -= 6) { [W]::Move($x, $y); Start-Sleep -Milliseconds 12 }
Shot 'dragging'
[W]::Up(); Start-Sleep 1
$order = "$(Get-Content $ini -ErrorAction SilentlyContinue | Select-String '^order=')"
Write-Host $order
Check 'dragging changes the order and keeps it' ($order -match '^order=[^|]*charmap\.exe\|')
[W]::mouse_event(0x800, 0, 0, 120, [UIntPtr]::Zero); Start-Sleep 1
Check 'survives the wheel' (!$app.HasExited)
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
