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
  public static void Right() { mouse_event(8, 0, 0, 0, UIntPtr.Zero); mouse_event(16, 0, 0, 0, UIntPtr.Zero); }
  [DllImport("user32.dll")] public static extern void keybd_event(byte k, byte s, uint f, UIntPtr e);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern bool SystemParametersInfo(uint a, uint b, string c, uint d);
  public static void Key(byte k, bool down) { keybd_event(k, 0, down ? 0u : 2u, UIntPtr.Zero); }
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
  [DllImport("user32.dll")] public static extern bool ShowWindow(IntPtr h, int c);
  public static void Win() { keybd_event(0x5B, 0, 0, UIntPtr.Zero); keybd_event(0x5B, 0, 2, UIntPtr.Zero); }
  public static void Up() { mouse_event(4, 0, 0, 0, UIntPtr.Zero); }
  [StructLayout(LayoutKind.Sequential)] public struct A { public int size; public IntPtr h; public uint cb, edge; public R rc; public IntPtr l; }
  [DllImport("shell32.dll")] public static extern IntPtr SHAppBarMessage(uint m, ref A d);
  public static string Ask() { A a = new A(); a.size = Marshal.SizeOf(a); IntPtr r = SHAppBarMessage(5, ref a); return r + " " + a.edge + " " + a.rc.L + "," + a.rc.T + "," + a.rc.Right + "," + a.rc.B + " state " + SHAppBarMessage(4, ref a); }
  public struct R { public int L, T, Right, B; }
}
'@
[W]::SetProcessDPIAware() | Out-Null
New-Item -ItemType Directory -Force $out | Out-Null
$ini = "$env:LOCALAPPDATA\WinGlass\winglass.ini"
$fails = @()
# A condition in braces may take up to ten seconds to come true.
function Check($name, $ok) { if ($ok -is [scriptblock]) { $c = $ok; for ($k = 0; $k -lt 50 -and !($ok = & $c); $k++) { Start-Sleep -Milliseconds 200 } }; Write-Host ("{0}  {1}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $name); if (!$ok) { $script:fails += $name } }
function Tray { $h = [W]::FindWindow('Shell_TrayWnd', $null); $h -ne [IntPtr]::Zero -and [W]::IsWindowVisible($h) }
function Bar { [W]::FindWindow('WinGlassBar', 'WinGlass') }
function Shot($name) {
  $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $i = New-Object System.Drawing.Bitmap $b.Width, $b.Height
  [System.Drawing.Graphics]::FromImage($i).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
  $i.Save("$out\$name.png")
}
function Rect($h) { $q = New-Object W+R; [W]::GetWindowRect($h, [ref]$q) | Out-Null; $q }
function Panel { [W]::FindWindow('WinGlassPreview', 'WinGlass preview') }
function StartMenu { [W]::FindWindow('WinGlassPanel', 'WinGlass Start') }
function Prefs { [W]::FindWindow('WinGlassPanel', 'WinGlass settings') }
function Seen($h) { [W]::IsWindowVisible($h) }
function Click { [W]::Down(); Start-Sleep -Milliseconds 80; [W]::Up() }
function Keys($k) { [System.Windows.Forms.SendKeys]::SendWait($k); Start-Sleep -Milliseconds 400 }
function Setup($lines) { Set-Content $ini (@('[winglass]') + $lines) -Encoding ascii }
function Colours($file, $q) {
  $i = New-Object System.Drawing.Bitmap "$out\$file.png"
  $c = @{}; $r = $g = $b = $n = 0
  for ($x = $q.L + 2; $x -lt $q.Right - 2; $x += 4) { for ($z = $q.T + 2; $z -lt $q.B - 2; $z += 4) { $v = $i.GetPixel($x, $z); $c[$v.ToArgb()] = 1; $r += $v.R; $g += $v.G; $b += $v.B; $n++ } }
  $i.Dispose()
  @{ count = $c.Count; r = [int]($r / $n); g = [int]($g / $n); b = [int]($b / $n) }
}
$pinsFile = "$env:LOCALAPPDATA\WinGlass\pins.txt"
New-Item -ItemType Directory -Force "$env:LOCALAPPDATA\WinGlass" | Out-Null

$p = Start-Process $exe -ArgumentList '--shot', "`"$out\drawing.png`"" -Wait -PassThru
Check "draws a picture (exit $($p.ExitCode))" ($p.ExitCode -eq 0)

Start-Process $exe -ArgumentList '--icons', "`"$out\icons.txt`"" -Wait
$ic = @(Get-Content "$out\icons.txt"); $ic | ForEach-Object { Write-Host "icon: $_" }
Check 'icons have clean edges' (@($ic | Where-Object { $_ -match 'bad=0' -and $_ -notmatch ' 0x0' }).Count -eq 4)

# What it reads. The Claude file is made up here, with the newest entry not at the end.
$claude = "$env:APPDATA\Claude"; New-Item -ItemType Directory -Force $claude | Out-Null
$ms = [DateTimeOffset]::UtcNow.ToUnixTimeMilliseconds()
Set-Content "$claude\plan-usage-history.json" "{`"v`":1,`"samples`":[{`"t`":$($ms - 9000000),`"u`":{`"fh`":3,`"sd`":9}},{`"t`":$($ms - 60000),`"u`":{`"fh`":42,`"sd`":18}},{`"t`":$($ms - 600000),`"u`":{`"fh`":30,`"sd`":17}}]}" -Encoding ascii
Start-Process $exe -ArgumentList '--probe', "`"$out\probe.txt`"" -Wait
$probe = Get-Content "$out\probe.txt"; Write-Host "readings: $probe"
Check 'reads the Claude limits' ($probe -match 'five=42 week=18')
Check 'reads the processor and memory' ($probe -match 'cpu=\d+ ram=[1-9]')

$hadTray = Tray
Write-Host "Windows taskbar present: $hadTray"
Setup 'stats=0', 'claude=0', 'tray=0'
$app = Start-Process $exe -PassThru
Start-Sleep 3
Check 'keeps running' (!$app.HasExited)
Check 'shows its bar' (Seen (Bar))
Check 'leaves the taskbar alone at first' ((Tray) -eq $hadTray)
function Others { (Get-Process | Where-Object { $_.MainWindowHandle -ne [IntPtr]::Zero -and $_.MainWindowTitle } | ForEach-Object { "$($_.ProcessName) '$($_.MainWindowTitle)'" }) -join ', ' }
Write-Host "open windows: $(Others)"
$r = Rect (Bar); $w1 = $r.Right - $r.L
# Test machines are slow at times. Waits for the window of a program, and tells what kept it if it took long.
function Open-App($what) {
  $cpu = @{}; Get-Process | ForEach-Object { $cpu[$_.Id] = $_.CPU }
  $t0 = Get-Date; $p = Start-Process $what -PassThru
  while (((Get-Date) - $t0).TotalSeconds -lt 60) { $p.Refresh(); if ($p.MainWindowHandle -ne [IntPtr]::Zero) { break }; Start-Sleep -Milliseconds 200 }
  $s = [Math]::Round(((Get-Date) - $t0).TotalSeconds, 1)
  if ($s -gt 2) { Write-Host "slow: $what took $s s; busy: $((Get-Process | ForEach-Object { [pscustomobject]@{ n = $_.ProcessName; c = [Math]::Round($_.CPU - [double]$cpu[$_.Id], 1) } } | Sort-Object c -Descending | Select-Object -First 6 | ForEach-Object { "$($_.n) $($_.c)" }) -join ', ')" }
  Start-Sleep 2
  $p
}
$n = Open-App charmap
$r = Rect (Bar); $w2 = $r.Right - $r.L
Check "grows when a program opens ($w1 -> $w2)" ($w2 -gt $w1)
Write-Host "open windows: $(Others)"
$n.Refresh(); $cm = $n.MainWindowHandle
# From the right: clock 86 + margin 8, quick settings 48, gap 8, then the newest app.
$y = [int](($r.T + $r.B) / 2); $last = $r.Right - 86 - 8 - 48 - 8 - 24

# --- previews
[W]::Move($last, $y); Start-Sleep 2
Check 'shows a preview on hover' { Seen (Panel) }
$v = Rect (Panel)
Check 'the preview has a picture and sits above the bar' (($v.B - $v.T) -gt 120 -and $v.B -lt $r.T)
Shot 'preview'
$cb = Colours 'preview' $r; $cp = Colours 'preview' $v
Check "neither is blank ($($cb.count), $($cp.count) colours)" ($cb.count -gt 40 -and $cp.count -gt 40)
Click; Start-Sleep 2
Check 'a click minimizes the program in front' { [W]::IsIconic($cm) }
# How long from letting go of the button until the window is there?
$ms = @()
foreach ($k in 1..8) {
  [W]::Down(); Start-Sleep -Milliseconds 40; $was = [W]::IsIconic($cm); $t = [Diagnostics.Stopwatch]::StartNew(); [W]::Up()
  while ([W]::IsIconic($cm) -eq $was -and $t.ElapsedMilliseconds -lt 3000) { [Threading.Thread]::Sleep(0) }
  $ms += $t.ElapsedMilliseconds; Start-Sleep -Milliseconds 700
}
Write-Host "click to window, ms: $($ms -join ' ')"
Check 'clicks act at once' ((($ms | Sort-Object)[4]) -lt 60)
[W]::Move($last + 60, $y); Start-Sleep 1; [W]::Move($last, $y); Start-Sleep 2
$v = Rect (Panel)
[W]::Move([int](($v.L + $v.Right) / 2), $v.B - 40); Start-Sleep 1
Check 'the preview stays while the pointer is on it' (Seen (Panel))
Click; Start-Sleep 2
Check 'a click on the preview brings the window back' { ![W]::IsIconic($cm) -and [W]::GetForegroundWindow() -eq $cm }
Check 'and closes the preview' (!(Seen (Panel)))

# --- pinning and dragging
[W]::Move($last, $y); [W]::Right(); Start-Sleep 1; Keys '{DOWN}{DOWN}{ENTER}'; Start-Sleep 1
Check 'pins an app from its menu' { "$(Get-Content $pinsFile -ErrorAction SilentlyContinue)" -match 'charmap' }
[W]::Move($last, $y); [W]::Down()
for ($x = $last; $x -gt $r.L + 70; $x -= 6) { [W]::Move($x, $y); Start-Sleep -Milliseconds 12 }
Shot 'dragging'
[W]::Up(); Start-Sleep 1
Check 'dragging changes the order and keeps it' ((Get-Content $pinsFile | Select-Object -First 1) -match 'charmap')
[W]::mouse_event(0x800, 0, 0, 120, [UIntPtr]::Zero); Start-Sleep 1
Stop-Process $n; Start-Sleep 2
$r = Rect (Bar)
Check 'a pinned app stays when it is closed' (($r.Right - $r.L) -eq $w2)

# --- the Start menu
[W]::Move($r.L + 32, $y); Click; Start-Sleep 3
Check 'the Start button opens our menu' { Seen (StartMenu) }
Check 'and it has the keyboard' ([W]::GetForegroundWindow() -eq (StartMenu))
Shot 'start'
$c = Colours 'start' (Rect (StartMenu)); Write-Host "Start menu: $($c.count) colours"
Check 'the menu is not blank' ($c.count -gt 100)
Keys 'character m'; Shot 'search'; Keys '{ENTER}'; Start-Sleep 3
$n = Get-Process charmap -ErrorAction SilentlyContinue
Check 'typing and Enter starts a program' ($null -ne $n)
Check 'and closes the menu' (!(Seen (StartMenu)))
[W]::Move($r.L + 32, $y); Click; Start-Sleep 1; $o = Seen (StartMenu); Keys '{ESC}'; Start-Sleep 1
Check 'Esc closes it' ($o -and !(Seen (StartMenu)))
[W]::Move($r.L + 32, $y); Click; Start-Sleep 1; [W]::Move(8, 8); Click; Start-Sleep 1
Check 'a click elsewhere closes it' { !(Seen (StartMenu)) }

# --- finding a file
$file = "$([Environment]::GetFolderPath('MyDocuments'))\holiday zebra list.txt"
New-Item -ItemType Directory -Force (Split-Path $file) | Out-Null; Set-Content $file 'hello'
# --- the panel with all apps
[W]::Move($r.L + 80, $y); Click; Start-Sleep 2
$apps = [W]::FindWindow('WinGlassPanel', 'WinGlass Apps')
Check 'the Apps button opens the large panel' { Seen $apps }
$v = Rect $apps; $sw = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds.Width
Check 'in the middle of the screen' ([Math]::Abs(($v.L + $v.Right) / 2 - $sw / 2) -lt 3 -and ($v.Right - $v.L) -gt 700)
Shot 'apps'
$c = Colours 'apps' $v; Write-Host "Apps panel: $($c.count) colours, $($v.Right - $v.L) x $($v.B - $v.T)"
Keys '{TAB}{TAB}{TAB}{TAB}{TAB}{TAB}'; Shot 'apps-utilities'
Get-Process charmap -ErrorAction SilentlyContinue | Stop-Process
Keys 'charac'; Keys '{ENTER}'; Start-Sleep 3
Check 'search and Enter start a program from there' { $null -ne (Get-Process charmap -ErrorAction SilentlyContinue) -and !(Seen $apps) }

[W]::Move($r.L + 80, $y); Click; Start-Sleep 4; Keys 'zebra'; Start-Sleep 2; Shot 'file-search'
Keys '{ENTER}'; Start-Sleep 4
$np = Get-Process | Where-Object { $_.MainWindowTitle -match 'zebra' }
Check 'finds a file by its name and opens it' ($null -ne $np)
$np | Stop-Process; Get-Process charmap -ErrorAction SilentlyContinue | Stop-Process; Remove-Item $file; Start-Sleep 1

# --- quick settings
$r = Rect (Bar)
[W]::Move($r.Right - 86 - 8 - 24, $y); Click; Start-Sleep 3
$q = [W]::FindWindow('WinGlassPanel', 'WinGlass quick settings')
Check 'our quick settings open' { Seen $q }
Shot 'quick'; $v = Rect $q; $c = Colours 'quick' $v; Write-Host "quick settings: $($v.Right - $v.L) x $($v.B - $v.T), $($c.count) colours"
Keys '{ESC}'; Start-Sleep 1
Check 'and close again' (!(Seen $q))

# --- Alt+Tab
function Front { [W]::GetForegroundWindow() }
$one = Open-App winver; $two = Open-App charmap
$one.Refresh(); $two.Refresh(); $h1 = $one.MainWindowHandle; $h2 = $two.MainWindowHandle
$sw = [W]::FindWindow('WinGlassPanel', 'WinGlass windows')
$start = (Front) -eq $h2
[W]::Key(0x12, $true); [W]::Key(9, $true); [W]::Key(9, $false); Start-Sleep -Milliseconds 30; [W]::Key(0x12, $false); Start-Sleep 1
Check 'a quick Alt+Tab goes to the window before' { $start -and (Front) -eq $h1 }
[W]::Key(0x12, $true); [W]::Key(9, $true); [W]::Key(9, $false); Start-Sleep 1
Check 'holding Alt shows the windows' { Seen $sw }
Check 'without taking the keyboard' ((Front) -eq $h1)
Shot 'alt-tab'; $v = Rect $sw; $c = Colours 'alt-tab' $v; Write-Host "Alt+Tab: $($v.Right - $v.L) x $($v.B - $v.T), $($c.count) colours"
[W]::Key(0x12, $false); Start-Sleep 1
Check 'letting go changes the window' { (Front) -eq $h2 -and !(Seen $sw) }
[W]::Key(0x12, $true); [W]::Key(9, $true); [W]::Key(9, $false); Start-Sleep -Milliseconds 500; [W]::Key(0x1B, $true); [W]::Key(0x1B, $false); Start-Sleep -Milliseconds 500; [W]::Key(0x12, $false); Start-Sleep 1
Check 'Esc stays where it was' ((Front) -eq $h2 -and !(Seen $sw))
Stop-Process $one, $two; Start-Sleep 1

# --- the Start menu of Windows, if that is wanted
Stop-Process $app; Start-Sleep 1
function WindowsStart { $h = [W]::GetForegroundWindow(); $p = 0; [W]::GetWindowThreadProcessId($h, [ref]$p) | Out-Null; (Get-Process -Id $p -ErrorAction SilentlyContinue).ProcessName }
foreach ($hide in 0, 1) {
  Setup 'stats=0', 'claude=0', 'tray=0', 'ownStart=0', "replace=$hide"
  $app = Start-Process $exe -PassThru; Start-Sleep 4
  $r = Rect (Bar); [W]::Move($r.L + 32, [int](($r.T + $r.B) / 2)); Click; Start-Sleep 3
  $who = WindowsStart; Write-Host "Start opens: $who (taskbar hidden: $hide)"
  Check "with ours switched off the button opens the one of Windows ($hide)" ($who -match 'StartMenu|SearchHost|SearchApp|ShellExperience' -and !(Seen (StartMenu)))
  Keys '{ESC}'; Start-Sleep 1; Stop-Process $app; Start-Sleep 3
}
Setup 'stats=0', 'claude=0', 'tray=0'
$app = Start-Process $exe -PassThru; Start-Sleep 4
$y = [int](((Rect (Bar)).T + (Rect (Bar)).B) / 2)

# --- settings
$r = Rect (Bar)
[W]::Move($r.Right - 40, $y); [W]::Right(); Start-Sleep 1; Keys '{DOWN}{ENTER}'; Start-Sleep 1
Check 'the settings open from the menu' (Seen (Prefs))
$v = Rect (Prefs); Shot 'settings'
$wide = $r.Right - $r.L
# Five full rows of 36 below the title (58), then switches in two columns; PC stats is the second.
[W]::Move($v.Right - 40, $v.T + 58 + 36 * 5 + 8 + 18); Click; Start-Sleep 5
$r = Rect (Bar)
Check "PC stats appear on the bar ($wide -> $($r.Right - $r.L))" (($r.Right - $r.L) -ge $wide + 80)
[W]::Move($v.L + 260, $v.T + 58 + 36 * 6 + 8 + 18); Click; Start-Sleep 3
$r2 = Rect (Bar)
Check 'and so does Claude' (($r2.Right - $r2.L) -ge $r.Right - $r.L + 80)
# The size slider is row 3; to its right end.
[W]::Move($v.Right - 100, $v.T + 58 + 36 * 2 + 18); [W]::Down(); [W]::Move($v.Right - 21, $v.T + 58 + 36 * 2 + 18)
$bh = Bar; $steps = @(); foreach ($k in 1..25) { $z = Rect (Bar); $steps += $z.B - $z.T; Start-Sleep -Milliseconds 12 }
[W]::Up(); Start-Sleep 2
Write-Host "size while dragging: $(($steps | Select-Object -Unique) -join ' ')"
Check 'the size changes smoothly' (@($steps | Select-Object -Unique).Count -ge 5)
Check 'without starting anew, and the settings stay open' ((Bar) -eq $bh -and (Seen (Prefs)))
$r3 = Rect (Bar)
Check "the size slider makes the bar bigger ($($r2.B - $r2.T) -> $($r3.B - $r3.T))" (($r3.B - $r3.T) -gt ($r2.B - $r2.T) + 10)
Check 'settings are saved' ("$(Get-Content $ini)" -match 'stats=1' -and "$(Get-Content $ini)" -match 'size=140')
Shot 'gauges'
Check 'still running' (!$app.HasExited)
Get-Process charmap -ErrorAction SilentlyContinue | Stop-Process
[W]::Move(5, 5); Start-Sleep 2
Stop-Process $app; Start-Sleep 1

# --- updating itself
$up = "$env:TEMP\winglass-update"; New-Item -ItemType Directory -Force $up | Out-Null
Copy-Item $exe "$up\winglass.exe" -Force; Copy-Item $exe "$up\next.bin" -Force; Add-Content "$up\next.bin" 'newer' -NoNewline
$want = (Get-FileHash "$up\next.bin").Hash
Setup 'stats=0', 'claude=0', 'tray=0'
$env:WINGLASS_TEST_UPDATE = "$env:WINDIR\System32\charmap.exe"
$app = Start-Process "$up\winglass.exe" -PassThru; Start-Sleep 8
$r = Rect (Bar); $y = [int](($r.T + $r.B) / 2)
[W]::Move($r.Right - 163, $y); Click; Start-Sleep 25
Get-Process charmap -ErrorAction SilentlyContinue | Stop-Process
Check 'refuses an update that is not WinGlass' (!$app.HasExited -and !(Test-Path "$up\winglass.new.exe") -and (Seen (Bar)))
Stop-Process $app; Start-Sleep 1
$env:WINGLASS_TEST_UPDATE = "$up\next.bin"
$app = Start-Process "$up\winglass.exe" -PassThru; Start-Sleep 8
Shot 'update'
[W]::Move($r.Right - 163, $y); Click; Start-Sleep 12
$new = Get-Process winglass -ErrorAction SilentlyContinue
Check 'installs a good one and starts it' ($app.HasExited -and @($new).Count -eq 1 -and (Seen (Bar)))
Check 'and it is the new file' ((Get-FileHash "$up\winglass.exe").Hash -eq $want)
Start-Sleep 8
Check 'and cleans up' (!(Test-Path "$up\winglass.old.exe") -and !(Test-Path "$up\winglass.new.exe"))
$new | Stop-Process; Start-Sleep 1; $env:WINGLASS_TEST_UPDATE = $null

# --- colours of the wallpaper, and the Windows key
$w = New-Object System.Drawing.Bitmap 640, 400; $gr = [System.Drawing.Graphics]::FromImage($w); $gr.Clear([System.Drawing.Color]::FromArgb(230, 90, 20)); $w.Save("$out\orange.bmp", [System.Drawing.Imaging.ImageFormat]::Bmp)
[W]::SystemParametersInfo(20, 0, "$out\orange.bmp", 3) | Out-Null; Start-Sleep 2
Setup 'winKey=1'
$app = Start-Process $exe -PassThru; Start-Sleep 5
Shot 'orange'
$c = Colours 'orange' (Rect (Bar)); Write-Host "bar on orange: $($c.r) $($c.g) $($c.b)"
Check 'takes the colour of the wallpaper' ($c.r -gt $c.b + 10)
[W]::Win(); Start-Sleep 2
Check 'the Windows key opens our menu' (Seen (StartMenu))
[W]::Win(); Start-Sleep 1
Check 'and closes it again' (!(Seen (StartMenu)))
function Frames { [int]((Get-Content $ini | Select-String '^frames=(\d+)').Matches[0].Groups[1].Value) }
function Rest($secs) {
  $app.Refresh(); $t0 = @{}; foreach ($t in $app.Threads) { $t0[$t.Id] = $t.TotalProcessorTime.TotalMilliseconds }
  $f0 = Frames; Start-Sleep $secs; $script:drawn = (Frames) - $f0; $app.Refresh(); $sum = 0; $all = @()
  foreach ($t in $app.Threads) { $d = $t.TotalProcessorTime.TotalMilliseconds - [double]$t0[$t.Id]; $sum += $d; if ($d -gt 0) { $all += [int]$d } }
  Write-Host "at rest, ms by thread in $secs s: $(($all | Sort-Object -Descending) -join ' ')"
  $sum / $secs / 10
}
Start-Sleep 6; $busy = Rest 20; $d1 = $drawn
Stop-Process $app; Start-Sleep 1
Setup 'stats=0', 'claude=0'
$app = Start-Process $exe -PassThru; Start-Sleep 25; $idle = Rest 20; $d2 = $drawn
$app.Refresh()
Write-Host ("at rest: {0:n2} % of one core with PC stats, {1:n2} % without, {2:n0} MB" -f $busy, $idle, ($app.PrivateMemorySize64 / 1MB))
Write-Host "at rest, pictures drawn in 20 s: $d1 with PC stats, $d2 without"
# A new number every two seconds may be drawn, each with a short movement. Without a graphics card that costs what it costs.
Check 'draws only when a number changes' ($d2 -le 2 -and $d1 -le 11 * 60)
Check 'is quiet at rest' ($busy -lt 12 -and $idle -lt 2)
Stop-Process $app; Start-Sleep 1

# Ends Explorer and tells after how many seconds its taskbar is back; -1 for never.
function CrashExplorer {
  $old = [W]::FindWindow('Shell_TrayWnd', $null)
  Get-Process explorer | Stop-Process -Force
  for ($i = 0; $i -lt 240; $i++) {
    Start-Sleep -Milliseconds 250
    $h = [W]::FindWindow('Shell_TrayWnd', $null)
    if ($h -ne [IntPtr]::Zero -and $h -ne $old -and [W]::IsWindowVisible($h)) { return $i / 4 }
    if ($i -eq 80 -and !(Get-Process explorer -ErrorAction SilentlyContinue)) { Write-Host 'Explorer did not start by itself'; Start-Process explorer }
  }
  Write-Host "Explorer processes: $(@(Get-Process explorer -ErrorAction SilentlyContinue).Count), window $h (old $old)"
  -1
}
$alone = -1
if ($hadTray) { $alone = CrashExplorer; Write-Host "Explorer alone is back after $alone s"; Start-Sleep 5 }

# --- the lists of networks and Bluetooth devices, with made-up ones
$env:WINGLASS_TEST_RADIOS = '1'; Setup 'stats=0', 'claude=0', 'tray=0'
$app = Start-Process $exe -PassThru; Start-Sleep 4
$r = Rect (Bar); $y = [int](($r.T + $r.B) / 2)
[W]::Move($r.Right - 86 - 8 - 24, $y); Click; Start-Sleep 2
$q = [W]::FindWindow('WinGlassPanel', 'WinGlass quick settings'); $v = Rect $q; $small = $v.B - $v.T
[W]::Move($v.L + 148, $v.T + 40); Click; Start-Sleep 2; $v = Rect $q; $list = $v.B - $v.T
Shot 'networks'
Check "the arrow opens the networks ($small -> $list)" ($list -gt $small + 150)
[W]::Move($v.L + 120, $v.T + 58 + 46 * 3 + 20); Click; Start-Sleep 1; $v = Rect $q; $field = $v.B - $v.T
Check 'a new network asks for its password' ($field -gt $list + 30)
Keys 'abc'; Keys '{ENTER}'; Start-Sleep 1; $v = Rect $q
Check 'and wants one that can be right' (($v.B - $v.T) -gt $field + 20)
Keys 'defghijk'; Shot 'password'; Keys '{ENTER}'; Start-Sleep 2; $v = Rect $q
Check 'and joins' ([Math]::Abs(($v.B - $v.T) - $list) -lt 4)
Keys '{ESC}'; Start-Sleep 1; $v = Rect $q
Check 'Esc goes back' ((Seen $q) -and [Math]::Abs(($v.B - $v.T) - $small) -lt 4)
[W]::Move($v.L + 307, $v.T + 40); Click; Start-Sleep 2; Shot 'bluetooth'; $v = Rect $q
Check 'and the other one the Bluetooth devices' (($v.B - $v.T) -gt $small + 50)
Stop-Process $app; $env:WINGLASS_TEST_RADIOS = $null; Start-Sleep 1

# --- windows of an administrator, with WinGlass as a normal program
$tm = Start-Process taskmgr -PassThru; $ad = Open-App charmap; Start-Sleep 2
$th = [W]::FindWindow('TaskManagerWindow', $null); if ($th -eq [IntPtr]::Zero) { $th = (Get-Process Taskmgr -ErrorAction SilentlyContinue | Select-Object -First 1).MainWindowHandle }
Setup 'stats=0', 'claude=0', 'tray=0'; Remove-Item $pinsFile -ErrorAction SilentlyContinue; Set-Content $pinsFile '' -NoNewline
runas /trustlevel:0x20000 "`"$exe`""; Start-Sleep 5
Write-Host "Task Manager window $th, WinGlass: $(@(Get-Process winglass -ErrorAction SilentlyContinue).Count)"
[W]::ShowWindow($th, 6) | Out-Null; Start-Sleep 1
Write-Host "minimized: $([W]::IsIconic($th))"
$sw = [W]::FindWindow('WinGlassPanel', 'WinGlass windows')
Start-Process winver; Start-Sleep 2
# Whichever place it has on the bar: try each icon until it comes up.
$r = Rect (Bar); $y = [int](($r.T + $r.B) / 2); $back = $false
for ($x = $r.L + 8 + 96 + 8 + 24; $x -lt $r.Right - 150 -and !$back; $x += 48) {
  $icon0 = [W]::IsIconic($th); [W]::Move($x, $y); Click; Start-Sleep 3
  if ($icon0 -and ![W]::IsIconic($th)) { $back = $true }
}
Shot 'administrator'
Check 'a minimized Task Manager comes back from the bar' $back
Get-Process Taskmgr, winver, charmap, winglass -ErrorAction SilentlyContinue | Stop-Process -Force; Start-Sleep 1

# --- icons of the notification area. The program with the icon is there before us.
$log = "$out\icon.txt"; $list = "$env:LOCALAPPDATA\WinGlass\trays.txt"
$ic = Start-Process pwsh -ArgumentList '-NoProfile', '-STA', '-File', "`"$PSScriptRoot\icon.ps1`"", '-log', "`"$log`"" -PassThru -WindowStyle Hidden
for ($i = 0; $i -lt 40 -and !(Test-Path $log); $i++) { Start-Sleep -Milliseconds 500 }
$before = [W]::Ask(); Write-Host "taskbar before: $before"
Setup 'stats=0', 'claude=0'
$app = Start-Process $exe -PassThru; Start-Sleep 6
$all = @(Get-Content $list); Write-Host "tray icons: $($all -join '; ')"
Check 'finds the icon of a program that was there first' ("$all" -match 'Test icon (one|two)')
$now = [W]::Ask(); Write-Host "taskbar now:    $now"
Check 'Windows still answers questions about its taskbar' ($now -eq $before)
Start-Sleep 9; $all = @(Get-Content $list)
Check 'follows changes' ("$all" -match 'Test icon two')
$r = Rect (Bar); $y = [int](($r.T + $r.B) / 2)
[W]::Move($r.Right - 163, $y); Click; Start-Sleep 1
$tp = [W]::FindWindow('WinGlassPanel', 'WinGlass tray icons')
Check 'the arrow opens the pop-up' (Seen $tp)
$v = Rect $tp; Shot 'tray'
$at = 0; for ($i = 0; $i -lt $all.Count; $i++) { if ($all[$i] -match 'Test icon') { $at = $i } }
$ix = $v.L + 12 + ($at % 6) * 46 + 23; $iy = $v.T + 6 + [Math]::Floor($at / 6) * 46 + 23
[W]::Move($ix, $iy); Click; Start-Sleep 1
[W]::Right(); Start-Sleep 1
Check 'the pop-up stays while the menu of an icon is open' (Seen $tp)
Shot 'tray-menu'
$mn = (Get-Content $log | Select-String '^Menu' | Select-Object -Last 1) -split ' '
if ($mn.Count -ge 5) { [W]::Move([int]$mn[1] + 30, [int]$mn[2] + [int]([int]$mn[4] / 2)); Click; Start-Sleep 1 }
Check 'and its choices work' ("$(Get-Content $log)" -match 'Chosen')
[W]::Move($ix, $iy); Start-Sleep -Milliseconds 300
$got = "$(Get-Content $log)"; Write-Host "icon heard: $got"
Check 'the program hears the clicks' ($got -match 'Left' -and $got -match 'Right')
[W]::mouse_event(0x20, 0, 0, 0, [UIntPtr]::Zero); [W]::mouse_event(0x40, 0, 0, 0, [UIntPtr]::Zero); Start-Sleep 1
if (!(Seen $tp)) { Write-Host 'the pop-up was closed' }
[W]::Move(8, 8); Click; Start-Sleep 1
Check 'a click elsewhere closes the pop-up' (!(Seen $tp))
$r2 = Rect (Bar)
Check 'middle click keeps it on the bar' (($r2.Right - $r2.L) -ge $r.Right - $r.L + 28)
if ($hadTray) {
  $s = CrashExplorer
  Check "the taskbar survives a crash of Explorer ($s s with us, $alone s without)" ($s -ge 0)
  Start-Sleep 3
  Check 'and so do we' (!$app.HasExited -and (Seen (Bar)))
  Check 'with the icon' ("$(Get-Content $list)" -match 'Test icon two')
}
Stop-Process $ic; Start-Sleep 2
Check 'an icon goes with its program' ("$(Get-Content $list)" -notmatch 'Test icon')
Stop-Process $app; Start-Sleep 1
Check 'after us Windows answers as before' ([W]::Ask() -eq $before)

if ($hadTray) {
  Setup 'replace=1'
  $app = Start-Process $exe -PassThru; Start-Sleep 4
  Check 'hides the taskbar when asked' (!(Tray))
  Shot 'replaced'
  Check 'and keeps it hidden' (!(Tray))
  Stop-Process $app -Force; Start-Sleep 3
  Check 'taskbar is back after a crash' (Tray)
  Check 'and does not hide itself from now on' ([W]::Ask() -eq $before)
}
Remove-Item $list, $ini, $pinsFile, "$claude\plan-usage-history.json" -ErrorAction SilentlyContinue
if ($fails) { Write-Host "failed: $($fails -join '; ')"; exit 1 }
