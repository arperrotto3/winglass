# Uses WinGlass on a real Windows desktop the way a person would: with the keyboard and the mouse.
param([string]$exe, [string]$out)
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @'
using System; using System.Runtime.InteropServices;
public static class W {
  public struct R { public int L, T, Right, B; }
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindow(string c, string t);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowEx(IntPtr p, IntPtr a, string c, string t);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr h, out R r);
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern bool SetProcessDPIAware();
  [DllImport("user32.dll")] public static extern bool IsIconic(IntPtr h);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow();
  [DllImport("user32.dll")] public static extern bool PostMessage(IntPtr h, uint m, IntPtr w, IntPtr l);
  [DllImport("user32.dll")] public static extern bool RegisterHotKey(IntPtr h, int id, uint mods, uint key);
  [DllImport("user32.dll")] public static extern bool UnregisterHotKey(IntPtr h, int id);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, int x, int y, int d, UIntPtr e);
  [DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, UIntPtr e);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern bool SystemParametersInfo(uint a, uint b, string c, uint d);
  public static void Move(int x, int y) { SetCursorPos(x, y); mouse_event(1, 1, 0, 0, UIntPtr.Zero); mouse_event(1, -1, 0, 0, UIntPtr.Zero); }
  public static void Down() { mouse_event(2, 0, 0, 0, UIntPtr.Zero); }
  public static void Up() { mouse_event(4, 0, 0, 0, UIntPtr.Zero); }
  public static void Right() { mouse_event(8, 0, 0, 0, UIntPtr.Zero); mouse_event(16, 0, 0, 0, UIntPtr.Zero); }
  public static void Key(byte k, bool down) { keybd_event(k, 0, down ? 0u : 2u, UIntPtr.Zero); }
}
'@
[W]::SetProcessDPIAware() | Out-Null
New-Item -ItemType Directory -Force $out, "$env:LOCALAPPDATA\WinGlass" | Out-Null
$ini = "$env:LOCALAPPDATA\WinGlass\winglass.ini"; $pinsFile = "$env:LOCALAPPDATA\WinGlass\pins.txt"
$fails = @()
# A condition in braces may take up to ten seconds to come true.
function Check($name, $ok) { if ($ok -is [scriptblock]) { $c = $ok; for ($k = 0; $k -lt 50 -and !($ok = & $c); $k++) { Start-Sleep -Milliseconds 200 } }; Write-Host ("{0}  {1}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $name); if (!$ok) { $script:fails += $name } }
function Panel { [W]::FindWindow('WinGlassPanel', 'WinGlass') }
function Prefs { [W]::FindWindow('WinGlassPanel', 'WinGlass settings') }
function Seen($h) { [W]::IsWindowVisible($h) }
function Front { [W]::GetForegroundWindow() }
function Rect($h) { $q = New-Object W+R; [W]::GetWindowRect($h, [ref]$q) | Out-Null; $q }
function Click($x, $y) { [W]::Move($x, $y); Start-Sleep -Milliseconds 80; [W]::Down(); Start-Sleep -Milliseconds 80; [W]::Up() }
function Keys($k) { [System.Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds 400 }
function Tap($k) { [W]::Key($k, $true); [W]::Key($k, $false) }
function Chord($mods, $k) { foreach ($m in $mods) { [W]::Key($m, $true) }; Tap $k; foreach ($m in $mods) { [W]::Key($m, $false) } }
function Hot { Chord @(0xA4) 0x20 } # the left Alt and the space bar
function Open-Panel { if (!(Seen (Panel))) { Hot }; for ($k = 0; $k -lt 25 -and !(Seen (Panel)); $k++) { Start-Sleep -Milliseconds 200 }; Start-Sleep -Milliseconds 700 }
function Charmap { @(Get-Process charmap -ErrorAction SilentlyContinue) }
function Taskbar { $h = [W]::FindWindow('Shell_TrayWnd', $null); $q = Rect $h; $a = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea; "$h $(Seen $h) $($q.L),$($q.T),$($q.Right),$($q.B) free $($a.Width)x$($a.Height) second $([W]::FindWindowEx([IntPtr]::Zero, $h, 'Shell_TrayWnd', $null))" }
function Shot($name) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds; $i = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  [System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size); $i.Save("$out\$name.png"); $i.Dispose()
}
function Colours($file, $q) {
  $i = New-Object System.Drawing.Bitmap "$out\$file.png"; $c = @{}; $r = $g = $b = $n = 0
  for ($x = $q.L + 4; $x -lt $q.Right - 4; $x += 5) { for ($z = $q.T + 4; $z -lt $q.B - 4; $z += 5) { $v = $i.GetPixel($x, $z); $c[$v.ToArgb()] = 1; $r += $v.R; $g += $v.G; $b += $v.B; $n++ } }
  $i.Dispose(); @{ count = $c.Count; r = [int]($r / $n); g = [int]($g / $n); b = [int]($b / $n) }
}
function Wait-Window($p) { for ($k = 0; $k -lt 200; $k++) { $p.Refresh(); if ($p.MainWindowHandle -ne [IntPtr]::Zero) { break }; Start-Sleep -Milliseconds 200 }; Start-Sleep 1; $p.MainWindowHandle }
function Begin($lines, $how = '--quiet') { Set-Content $ini (@('[winglass]') + $lines) -Encoding ascii; $script:app = if ($how) { Start-Process $exe -ArgumentList $how -PassThru } else { Start-Process $exe -PassThru }; Start-Sleep 5 }
function End { Stop-Process $script:app -ErrorAction SilentlyContinue; Start-Sleep 1 }

# --- it stays out of the way
$raw = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes($exe))
Check 'cannot watch the keyboard or press keys' (!($raw -match 'SetWindowsHookEx|SendInput|keybd_event|GetAsyncKeyState'))
Write-Host "size: $([int]((Get-Item $exe).Length / 1KB)) KB"
$before = Taskbar; Write-Host "taskbar: $before"
Begin @()
Check 'keeps running' (!$app.HasExited)
Check 'and shows nothing at first when Windows starts it' (!(Seen (Panel)))

# --- opening and closing
Hot; Check 'Alt+Space opens it' { Seen (Panel) }
Check 'with the keyboard' { (Front) -eq (Panel) }
Start-Sleep 8; Shot 'open'; $v = Rect (Panel); $s = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
$c = Colours 'open' $v; Write-Host "panel: $($v.Right - $v.L) x $($v.B - $v.T) on $($s.Width) x $($s.Height), $($c.count) colours"
Check 'in the middle of the screen' ([Math]::Abs(($v.L + $v.Right) / 2 - $s.Width / 2) -lt 3 -and [Math]::Abs(($v.T + $v.B) / 2 - $s.Height / 2) -lt 3)
Check 'fits on it' ($v.L -ge 0 -and $v.T -ge 0 -and $v.B -le $s.Height -and $v.Right -le $s.Width)
Check 'is not blank' ($c.count -gt 150)
Hot; Check 'Alt+Space closes it' { !(Seen (Panel)) }
Open-Panel; Keys '{ESC}'; Check 'Esc closes it' { !(Seen (Panel)) }
Open-Panel; Click 6 6; Check 'a click elsewhere closes it' { !(Seen (Panel)) }
$ok = 0; foreach ($k in 1..10) { Hot; Start-Sleep -Milliseconds 450; $a = Seen (Panel); Hot; Start-Sleep -Milliseconds 450; if ($a -and !(Seen (Panel))) { $ok++ } }
Check "ten times in a row ($ok)" ($ok -eq 10)
# How long from the keys to the window?
$ms = @(); foreach ($k in 1..7) { $t = [Diagnostics.Stopwatch]::StartNew(); Hot; while (!(Seen (Panel)) -and $t.ElapsedMilliseconds -lt 3000) { [Threading.Thread]::Sleep(0) }; $ms += $t.ElapsedMilliseconds; Start-Sleep -Milliseconds 500; Hot; Start-Sleep -Milliseconds 500 }
Write-Host "keys to window, ms: $($ms -join ' ')"
Check 'opens at once' (($ms | Sort-Object)[3] -lt 120)

# --- search
Open-Panel; Keys 'character m'; Shot 'search'; Keys '{ENTER}'
Check 'typing and Enter starts an app' { (Charmap).Count -eq 1 }
Check 'and closes the panel' { !(Seen (Panel)) }
$cm = Wait-Window (Charmap)[0]
Check 'the app is in front' { (Front) -eq $cm }
Charmap | Stop-Process; Start-Sleep 1
# Fast fingers: the first letter comes while Alt is still held.
[W]::Key(0xA4, $true); Tap 0x20; Start-Sleep -Milliseconds 250; Tap 0x43; [W]::Key(0xA4, $false); Start-Sleep -Milliseconds 100
foreach ($k in 0x48, 0x41, 0x52, 0x41, 0x43) { Tap $k; Start-Sleep -Milliseconds 30 }
Start-Sleep -Milliseconds 300; Tap 0x0D
Check 'typing before Alt is let go works' { (Charmap).Count -eq 1 }
$cm = Wait-Window (Charmap)[0]

# --- apps that are open
[W]::ShowWindow($cm, 6) | Out-Null; Start-Sleep 1
Open-Panel; Keys 'charac'; Shot 'running'; Keys '{ENTER}'
Check 'an app that is open comes back' { ![W]::IsIconic($cm) -and (Front) -eq $cm }
Check 'and is not started twice' ((Charmap).Count -eq 1)
Open-Panel; Keys 'charac'; [W]::Key(0xA0, $true); Tap 0x0D; Start-Sleep -Milliseconds 150; [W]::Key(0xA0, $false)
Check 'Shift+Enter starts another one' { (Charmap).Count -eq 2 }
Charmap | Stop-Process; Start-Sleep 1

# --- the mouse, pinning, categories
Set-Content $pinsFile '' -NoNewline; End; Begin @()
Open-Panel; Start-Sleep 4; Keys 'charac'; $v = Rect (Panel)
[W]::Move($v.L + 22 + 54, $v.T + 122 + 45); [W]::Right(); Start-Sleep 1; Keys '{DOWN}{DOWN}{ENTER}'
Check 'a right click pins an app' { "$(Get-Content $pinsFile)" -match 'charmap' }
Keys '{ESC}'; Start-Sleep -Milliseconds 500; Shot 'pinned'
Click ($v.L + 22 + 54) ($v.T + 122 + 30 + 45)
Check 'which then is the first one, and a click starts it' { (Charmap).Count -eq 1 }
Charmap | Stop-Process; Start-Sleep 1
Open-Panel; Click ($v.L + 22 + 756 / 7 * 6 + 54) ($v.T + 91); Start-Sleep 1; Shot 'utilities'
$c1 = Colours 'pinned' $v; Keys '{TAB}'; Start-Sleep 1; Shot 'all'; Check 'categories show something else' ((Get-FileHash "$out\utilities.png").Hash -ne (Get-FileHash "$out\all.png").Hash)
Keys '{ESC}'; Start-Sleep 1

# --- files
$file = "$([Environment]::GetFolderPath('MyDocuments'))\holiday zebra list.txt"
New-Item -ItemType Directory -Force (Split-Path $file) | Out-Null; Set-Content $file 'hello'; Start-Sleep 15
Open-Panel; Start-Sleep 3; Keys 'zebra'; Start-Sleep 1; Shot 'files'; Keys '{ENTER}'
function Zebra { @(Get-Process | Where-Object { $_.MainWindowTitle -match 'zebra' }) }
Check 'finds a file by its name and opens it' { (Zebra).Count -gt 0 }
Zebra | Stop-Process; Remove-Item $file; Start-Sleep 1

# --- started a second time by hand
$p2 = Start-Process $exe -PassThru
Check 'starting it again opens the one that runs' { (Seen (Panel)) -and $p2.HasExited -and @(Get-Process winglass).Count -eq 1 }
Start-Sleep 1

# --- settings
$v = Rect (Panel); Click ($v.Right - 44) ($v.T + 40)
Check 'the button in the corner opens the settings' { (Seen (Prefs)) -and !(Seen (Panel)) }
Start-Sleep 1; Shot 'settings'; $v = Rect (Prefs); $c = Colours 'settings' $v; Write-Host "settings: $($v.Right - $v.L) x $($v.B - $v.T), $($c.count) colours"
function Row($i) { $v.T + 66 + 42 * $i + 21 }
Click ($v.Right - 24 - 61 - 122) (Row 0); Start-Sleep 1; Shot 'settings-shortcut'; Keys '{ESC}'; Start-Sleep 1
Hot; Start-Sleep 1; $old = Seen (Panel); if ($old) { Hot } else { Keys '{ESC}' }
Chord @(0x11) 0x20; Check 'another shortcut can be chosen' { !$old -and (Seen (Panel)) }
Chord @(0x11) 0x20; Start-Sleep 1
Check 'and is kept' ("$(Get-Content $ini)" -match 'shortcut=1')
$run = 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run'
$p2 = Start-Process $exe -PassThru; Start-Sleep 2; $v = Rect (Panel); Click ($v.Right - 44) ($v.T + 40); Start-Sleep 1; $v = Rect (Prefs)
Click ($v.Right - 43) (Row 7); Check 'starts with Windows if wanted' { (Get-ItemProperty $run).WinGlass -match 'winglass.exe" --quiet' }
Click ($v.Right - 43) (Row 7); Check 'and not if not' { !(Get-ItemProperty $run).WinGlass }
[W]::Move($v.Right - 140, (Row 3)); [W]::Down(); [W]::Move($v.Right - 25, (Row 3)); Start-Sleep -Milliseconds 200; [W]::Up(); Start-Sleep 1
Check 'the slider is saved' ("$(Get-Content $ini)" -match 'size=1[34]\d')
Click ($v.Right - 84) ($v.T + 33); Check 'Quit ends it' { $app.HasExited }

# --- somebody else has the shortcut
[W]::RegisterHotKey([IntPtr]::Zero, 77, 1, 0x20) | Out-Null
Begin @(); Shot 'taken'
Check 'runs without its shortcut too' (!$app.HasExited)
[W]::UnregisterHotKey([IntPtr]::Zero, 77) | Out-Null; Start-Sleep 7
Hot; Check 'and takes it once it is free' { Seen (Panel) }
Hot; End

# --- the first start by hand, and the colours of the wallpaper
$w = New-Object System.Drawing.Bitmap 640, 400; [System.Drawing.Graphics]::FromImage($w).Clear([System.Drawing.Color]::FromArgb(230, 90, 20)); $w.Save("$out\orange.bmp", [System.Drawing.Imaging.ImageFormat]::Bmp)
[W]::SystemParametersInfo(20, 0, "$out\orange.bmp", 3) | Out-Null; Start-Sleep 2
Begin @() $null
Check 'started by hand it shows itself' { Seen (Panel) }
Shot 'orange'; $c = Colours 'orange' (Rect (Panel)); Write-Host "on orange: $($c.r) $($c.g) $($c.b)"
Check 'takes the colours of the wallpaper' ($c.r -gt $c.b + 10)

# --- at rest
Start-Sleep 20
function Rest { $app.Refresh(); $a = $app.TotalProcessorTime.TotalMilliseconds; Start-Sleep 15; $app.Refresh(); ($app.TotalProcessorTime.TotalMilliseconds - $a) / 150 }
$on = Rest; Keys '{ESC}'; Start-Sleep 2; $off = Rest
Write-Host ("at rest: {0:n2} % of one core while open, {1:n2} % closed, {2:n0} MB" -f $on, $off, ($app.PrivateMemorySize64 / 1MB))
Check 'does nothing at rest' ($on -lt 1.5 -and $off -lt .5)
$after = Taskbar; Write-Host "taskbar: $after"
Check 'the Windows taskbar was never touched' ($before -eq $after)
Check 'still running' (!$app.HasExited)
End
if ($fails) { Write-Host "`n$($fails.Count) failed: $($fails -join '; ')"; exit 1 }
Write-Host "`nall fine"
