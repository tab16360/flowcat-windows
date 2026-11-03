# Exercises write alerts, hourly trends and the LAN estimate against the installed service. Alert settings are restored afterwards.
param([string]$LanUrl='',[int64]$LanBytes=0)
$ErrorActionPreference='Stop'
$root=Split-Path $PSScriptRoot -Parent
$cli=Join-Path $root 'build\Release\FlowCatCli.exe'
$script:checks=0
function Check($value,[string]$message){if(-not $value){throw "FAIL: $message"};$script:checks++;"PASS: $message"}
function Request($body){
 $in=Join-Path $root 'build\alerts-request.json';$out=Join-Path $root 'build\alerts-response.json'
 ($body|ConvertTo-Json -Depth 6 -Compress)|Set-Content $in -Encoding ASCII
 & $cli --request-file $in --out $out|Out-Null
 Get-Content $out -Raw -Encoding UTF8|ConvertFrom-Json
}
function Alerts($key=''){$q=@{protocol=1;op='alerts'};if($key){$q.key=$key};Request $q}
function SetAlerts($change){$change.protocol=1;$change.op='alerts-set';Request $change}
$today=Get-Date -Format 'yyyy-MM-dd'
$before=Alerts
Check $before.ok 'alert settings are readable through the service pipe'
$original=$before.preferences
# A uniquely named PowerShell copy gives each run its own app key, so earlier runs' cooldowns never interfere.
$writer=Join-Path $env:TEMP ('flowcat-writer-'+[guid]::NewGuid().ToString('N').Substring(0,8)+'.exe');Copy-Item (Get-Process -Id $PID).Path $writer
$key=$writer.ToLowerInvariant()
$serial=0;foreach($a in $before.recent){if($a.id -gt $serial){$serial=$a.id}}
try {
 Check (SetAlerts @{enabled=$true;policy=@{sustainedMBps=0;hourlyGB=0.5;dailyGB=0}}).ok 'alerts can be enabled with an hourly budget'
 Check (-not (SetAlerts @{policy=@{sustainedMBps=3;hourlyGB=0.5;dailyGB=0}}).ok) 'thresholds outside the offered choices are rejected'
 Start-Sleep 3
 # 640 MB of write-through I/O crosses the 0.5 GB hourly budget. The writer waits for one process snapshot so its threads are attributed.
 $file=Join-Path $env:TEMP ('flowcat-alert-'+[guid]::NewGuid()+'.bin')
 $write='Start-Sleep 6;$b=New-Object byte[] (8MB);(New-Object Random 7).NextBytes($b);$s=New-Object IO.FileStream("'+$file+'",[IO.FileMode]::CreateNew,[IO.FileAccess]::Write,[IO.FileShare]::None,4096,[IO.FileOptions]::WriteThrough);try{for($i=0;$i -lt 80;$i++){$s.Write($b,0,$b.Length)};$s.Flush($true)}finally{$s.Dispose()}'
 & $writer -NoProfile -EncodedCommand ([Convert]::ToBase64String([Text.Encoding]::Unicode.GetBytes($write)));Remove-Item $file -Force
 $alert=$null
 for($i=0;$i -lt 20 -and -not $alert;$i++){Start-Sleep 1;$state=Alerts $key;$alert=$state.recent|Where-Object {$_.id -gt $serial -and $_.key -eq $key}|Select-Object -First 1}
 Check ($alert -and $alert.kind -eq 1 -and $alert.bytes -ge 500MB) 'hourly budget raises one alert for the writing process'
 Check (@($state.minutes).Count -ge 1) 'per-app minute curve is available for the alert window'
 Check (@($state.apps|Where-Object {$_.key -eq $key}).Count -eq 1) 'the writing process is listed for per-app settings'
 $summary=Request @{protocol=1;op='snapshot';summaryOnly=$true}
 Check (@($summary.alerts|Where-Object {$_.id -eq $alert.id}).Count -eq 1) 'tray summary carries the new alert for a notification'
 $again=$null;Start-Sleep 4;$state=Alerts;$again=@($state.recent|Where-Object {$_.id -gt $alert.id -and $_.key -eq $key})
 Check ($again.Count -eq 0) 'the same episode does not alert twice'
 SetAlerts @{key=$key;state='snoozed'}|Out-Null;$p=(Alerts).preferences
 Check ($p.snoozedUntil.$key -gt 0) 'pause 1 hour stores an expiry for the app'
 SetAlerts @{key=$key;state='ignored'}|Out-Null;$p=(Alerts).preferences
 Check ((@($p.ignored) -contains $key) -and -not $p.snoozedUntil.$key) 'mute replaces pause so the states never disagree'
 SetAlerts @{key=$key;override=@{sustainedMBps=5;hourlyGB=10;dailyGB=100}}|Out-Null;$p=(Alerts).preferences
 Check ($p.overrides.$key.hourlyGB -eq 10) 'custom thresholds are stored per app'
 SetAlerts @{key=$key;override=$null;state='active'}|Out-Null;$p=(Alerts).preferences
 Check (-not $p.overrides.$key -and -not (@($p.ignored) -contains $key)) 'clearing custom thresholds and resuming restores defaults'
} finally {
 Remove-Item $writer -Force -ErrorAction SilentlyContinue
 SetAlerts @{enabled=[bool]$original.enabled;policy=@{sustainedMBps=$original.policy.sustainedMBps;hourlyGB=$original.policy.hourlyGB;dailyGB=$original.policy.dailyGB}}|Out-Null
}
$after=(Alerts).preferences
Check ($after.enabled -eq $original.enabled -and $after.policy.hourlyGB -eq $original.policy.hourlyGB) 'original alert settings are restored'
$hours=Request @{protocol=1;op='snapshot';since=$today;until=$today;network='';trend=@{mode='hours';day=$today}}
$hour=(Get-Date).Hour
Check (@($hours.trend).Count -eq 24 -and $hours.trend[0].label -eq '00:00') 'today has 24 local hourly buckets'
Check ($hours.trend[$hour].net -and $hours.trend[$hour].disk -and $hours.trend[$hour].write -ge 500MB) 'the current hour holds both traffic and the test writes'
$week=Request @{protocol=1;op='snapshot';since=(Get-Date).AddDays(-6).ToString('yyyy-MM-dd');until=$today;network='';trend=@{mode='days'}}
Check (@($week.trend).Count -eq 7 -and $week.trend[6].net) 'seven-day trend returns one bar per day ending today'
Check ($hours.hasEstimate -and $hours.estimate.down -le $hours.physical.down -and $hours.estimate.up -le $hours.physical.up) 'LAN-excluded estimate never exceeds adapter totals'
if($LanUrl){
 $q=@{protocol=1;op='snapshot';since=$today;until=$today;network=''}
 $a=Request $q;$tmp=Join-Path $env:TEMP 'flowcat-lan.bin'
 Invoke-WebRequest $LanUrl -OutFile $tmp -UseBasicParsing;Remove-Item $tmp -Force;Start-Sleep 4
 $b=Request $q;$physical=$b.physical.down-$a.physical.down;$estimate=$b.estimate.down-$a.estimate.down
 "LAN download: adapter +$physical B, estimate +$estimate B, file $LanBytes B"
 Check ($physical -ge $LanBytes -and ($physical-$estimate) -ge 0.9*$LanBytes) 'a LAN download is counted in totals but excluded from the estimate'
}
"All $script:checks alert, trend and LAN checks passed."
