# Crashes Explorer again and again, with and without WinGlass, and writes down how Windows recovers.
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
  [DllImport("user32.dll")] public static extern bool IsHungAppWindow(IntPtr h);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern IntPtr FindWindowEx(IntPtr p, IntPtr a, string c, string t);
  [DllImport("user32.dll", CharSet = CharSet.Unicode)] public static extern int GetWindowText(IntPtr h, System.Text.StringBuilder b, int n);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint p);
  public static string Trays() { string s = ""; IntPtr h = IntPtr.Zero; while ((h = FindWindowEx(IntPtr.Zero, h, "Shell_TrayWnd", null)) != IntPtr.Zero) { var b = new System.Text.StringBuilder(64); GetWindowText(h, b, 64); uint p; GetWindowThreadProcessId(h, out p); s += "[" + h + " pid " + p + (IsWindowVisible(h) ? " shown" : " hidden") + (IsHungAppWindow(h) ? " HUNG" : "") + " '" + b + "'] "; } return s; }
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
function Check($name, $ok) { Write-Host ("{0}  {1}" -f $(if ($ok) { 'ok  ' } else { 'FAIL' }), $name); if (!$ok) { $script:fails += $name } }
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


function Kept { try { (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Explorer\StuckRects3').Settings[8] } catch { 'none' } }
$began = Get-Date
$bad = 0
function Say($t) { Write-Host "stress $t"; if ($t -match "-1 s$|NOT |left behind|wrongly|crash:") { $script:bad++ } }
function State { "$([W]::Trays()) answer: $([W]::Ask()) kept: $(Kept) explorers: $((Get-Process explorer -ErrorAction SilentlyContinue | ForEach-Object { $_.Id }) -join ',')" }
$base = [W]::Ask(); $kept0 = Kept; Say "start: $(State)"
# Seconds until Windows answers as at the start and goes on doing so for two seconds; -1 for never.
function Settle($most) {
  $since = $null; $t0 = Get-Date
  while (((Get-Date) - $t0).TotalSeconds -lt $most) {
    if ([W]::Ask() -eq $base) { if (!$since) { $since = Get-Date } elseif (((Get-Date) - $since).TotalSeconds -ge 2) { return [Math]::Round(($since - $t0).TotalSeconds, 1) } } else { $since = $null }
    Start-Sleep -Milliseconds 200
  }
  -1
}
foreach ($round in 1..5) {
  Get-Process explorer | Stop-Process -Force
  $s = Settle 12; Say "without WinGlass, round $round`: settled after $s s"; if ($s -lt 0) { Say (State) }
  Start-Sleep 2
}
Setup 'replace=1', 'tray=0'
$app = Start-Process $exe -PassThru; Start-Sleep 4; Say "hidden: $(State)"
Stop-Process $app -Force; Start-Sleep 1; Say "ended 1 s ago: $(State)"; Start-Sleep 4; Say "ended 5 s ago: $(State) ini $((Get-Content $ini) -join ',')"
foreach ($tray in 1, 0) {
  foreach ($round in 1..5) {
    Setup 'stats=0', 'claude=0', "tray=$tray"
    $app = Start-Process $exe -PassThru; Start-Sleep 4
    Get-Process explorer | Stop-Process -Force
    $s = Settle 12; Say "tray=$tray, round $round`: settled after $s s"; if ($s -lt 0) { Say (State) }
    Stop-Process $app -Force; Start-Sleep 1
    $s2 = Settle 8; Say "   after WinGlass ended: $s2 s"; if ($s2 -lt 0) { Say (State) }
    Setup 'replace=1', "tray=$tray"
    $app = Start-Process $exe -PassThru; Start-Sleep 4
    if (Tray) { Say "   NOT HIDDEN: $(State)" }
    if ((Kept) -ne $kept0) { Say "   written down wrongly: $(State)" }
    if ($round % 2) {
      Get-Process explorer | Stop-Process -Force; Start-Sleep 8
      if (Tray) { Say "   NOT HIDDEN after a crash: $(State)" }
    }
    Stop-Process $app -Force; Start-Sleep 3
    if ([W]::Ask() -ne $base -or (Kept) -ne $kept0) { Say "   left behind: $(State)" }
    if (!(Tray)) { Say "   NOT BACK: $(State)" }
  }
}
# Both at once: only the watcher is left, and there is no taskbar when it wakes up.
Setup 'replace=1'; $app = Start-Process $exe -PassThru; Start-Sleep 5
Get-Process explorer | Stop-Process -Force; Stop-Process $app -Force; $s = Settle 15; Say "both crashed together: settled after $s s"
Say "end: $(State)"
Get-WinEvent -FilterHashtable @{ LogName = 'Application'; StartTime = $began; ProviderName = 'Application Error' } -ErrorAction SilentlyContinue | ForEach-Object { Say "crash: $(($_.Message -split "`n" | Select-Object -First 5) -join ' ')" }
if ($bad) { Write-Host "stress failed: $bad"; exit 1 }
