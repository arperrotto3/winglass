# A small program with an icon in the notification area. Writes down what happens to it.
param([string]$log)
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
$n = New-Object System.Windows.Forms.NotifyIcon
$n.Icon = [System.Drawing.SystemIcons]::Information
$n.Text = 'Test icon one'
$n.Visible = $true
$n.add_MouseClick({ param($s, $e) Add-Content $log "$($e.Button)" })
$n.add_MouseDoubleClick({ param($s, $e) Add-Content $log 'Double' })
$t = New-Object System.Windows.Forms.Timer; $t.Interval = 12000
$t.add_Tick({ $n.Text = 'Test icon two' }); $t.Start()
Set-Content $log 'ready'
[System.Windows.Forms.Application]::Run()
