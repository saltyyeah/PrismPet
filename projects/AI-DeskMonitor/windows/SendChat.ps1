param([string]$Device,[ValidateRange(1,3)][int]$Chats=1,[switch]$TestLink)
$ErrorActionPreference='Stop'
$base=$env:CODEX_HOME
if(!$base){$base=Join-Path $HOME '.codex'}
if(!$Device){$Device=Read-Host 'Enter the ESP32 IPv4 address'}
$ip=[Net.IPAddress]::Parse($Device.Trim())
if($ip.AddressFamily -ne [Net.Sockets.AddressFamily]::InterNetwork){throw 'Use an IPv4 address'}
$udp=New-Object Net.Sockets.UdpClient
$udp.Connect($ip,42817)
$udp.Client.ReceiveTimeout=450
function Send-Desk([string]$packet,[string]$expected){
 try{
  $bytes=[Text.Encoding]::UTF8.GetBytes($packet)
  [void]$udp.Send($bytes,$bytes.Length)
  $peer=New-Object Net.IPEndPoint([Net.IPAddress]::Any,0)
  $ack=$udp.Receive([ref]$peer)
  return ([Text.Encoding]::ASCII.GetString($ack) -eq $expected)
 }catch{return $false}
}
function Format-Desk($list,$quota,$timeNow){
 $pct=-1;$mins=0;$stale=0
 if($quota -and $quota.reset -gt $timeNow){
   $pct=[int][Math]::Round([double]$quota.left)
   $mins=[int][Math]::Ceiling(($quota.reset-$timeNow)/60)
   if(($timeNow-$quota.at) -gt 180){$stale=1}
 }
 $packet="DS1`n$pct $mins $stale`n"
 foreach($row in $list){
   $title=([string]$row.Title -replace '[\p{Cc}\p{Cf}]',' ').Trim()
   if(!$title){$title='ChatGPT'}
   if($title.Length -gt 76){$title=$title.Substring(0,75)+'…'}
   $status=$row.Status.Split(' ')[0]
   $flag=@{Working='W';Checking='C';Idle='I';Ended='E';Hidden='H'}[$status]
   if(!$flag){$flag='U'}
   $secs=0
   if($row.Status -match ' (\d+)'){$secs=[int]$Matches[1]}
   $packet+="$flag`t$secs`t$title`n"
 }
 return $packet
}
$linked=$false
for($i=0;$i -lt 4;$i++){if(Send-Desk 'DESK?' 'DESK!'){$linked=$true;break}}
if(!$linked){throw 'No reply. Check the IP, Wi-Fi, client isolation and UDP 42817.'}
Write-Host 'ESP32 connected' -ForegroundColor Green
if($TestLink){
 $demo=@([pscustomobject]@{Title='Data analysis';Status='Working 63s'},[pscustomobject]@{Title='Example 2';Status='Ended 7.8s'},[pscustomobject]@{Title='Example 3';Status='Idle'})
 $payload=Format-Desk $demo ([pscustomobject]@{left=82;reset=65000;at=5000}) 5000
 if(!(Send-Desk $payload 'OK')){throw 'Test failed'}
 $udp.Close()
 Write-Host 'Test passed with simulated quota data.'
 exit
}

$Once=$false
$stopPattern='^(停止|停止生成|停止流式传输|停止输出|停止生成回复|停止回答|停止响应|停止回复|停止生成回答|停止生成回复|停止回覆|停止產生|Stop|Stop generating|Stop responding|Stop response)(\s*[（(].*)?$'
$readyPattern='^(发送|发送消息|发送提示|傳送|傳送訊息|语音模式|使用语音模式|启动语音模式|开始语音对话|开启语音模式|听写|聽寫|Send|Send message|Send prompt|Voice mode|Start voice mode|Use voice mode|Dictate)(\s*[（(].*)?$'
function Get-Indicator([string]$label,[string]$id) {
    if ($id -eq 'stop-button' -or $label.Trim() -match $stopPattern) {return 'Busy'}
    if ($id -eq 'send-button' -or $label.Trim() -match $readyPattern) {return 'Ready'}
    return 'Unknown'
}
$clocks=@{}
function Measure-Chat([string]$key,[string]$sig,[long]$ms){
  if(!$clocks.ContainsKey($key)){$clocks[$key]=@{started=-1;ended=-1;quiet=-1;lastBusy=-1;duration=0}}
  $c=$clocks[$key]
  if($sig -eq 'Busy'){
    if($c.started -lt 0){$c.started=$ms}
    $c.lastBusy=$ms
    $c.ended=-1
    $c.quiet=-1
    return ('Working {0}s' -f [math]::Floor(($ms-$c.started)/1000))
  }
  if($sig -ne 'Ready'){
    $c.quiet=-1
    if($ms-$c.lastBusy -gt 5000){$clocks.Remove($key)}
    return $sig
  }
  if($c.started -ge 0){
    if($c.quiet -lt 0){$c.quiet=$ms}
    if($ms-$c.quiet -lt 1500){return 'Checking'}
    $c.duration=[math]::Round(($c.quiet-$c.started)/1000,1)
    $c.started=-1
    $c.ended=$ms
  }
  if($c.ended -ge 0 -and $ms-$c.ended -lt 8000){return ('Ended {0}s' -f $c.duration)}
  return 'Idle'
}

$targets=@()
if($Chats -gt 0){
 try{
  Add-Type -AssemblyName UIAutomationClient -ErrorAction Stop
  Add-Type -AssemblyName UIAutomationTypes -ErrorAction Stop
  if(!('ChatPick' -as [type])){
    Add-Type -TypeDefinition 'using System; using System.Runtime.InteropServices; public static class ChatPick { [DllImport("user32.dll")] public static extern IntPtr GetForegroundWindow(); }' -ErrorAction Stop
  }
  $buttons=[System.Windows.Automation.PropertyCondition]::new([System.Windows.Automation.AutomationElement]::ControlTypeProperty,[System.Windows.Automation.ControlType]::Button)
  for($i=1;$i -le $Chats;$i++){
    for($count=5;$count -gt 0;$count--){
      Write-Host ("Focus chat window {0} of {1}. Selecting in {2}s." -f $i,$Chats,$count)
      Start-Sleep -Seconds 1
    }
    $handle=[ChatPick]::GetForegroundWindow()
    if($handle -eq [IntPtr]::Zero){continue}
    $win=[System.Windows.Automation.AutomationElement]::FromHandle($handle)
    $owner=$win.Current.ProcessId
    $app=Get-Process -Id $owner -ErrorAction Stop
    if($app.ProcessName -match '^(WindowsTerminal|powershell|pwsh|conhost|cmd)$'){Write-Warning 'Skipping terminal';continue}
    if(@($targets | ForEach-Object {$_.handle}) -notcontains $handle){
      $targets+=@([pscustomobject]@{handle=$handle;owner=$owner;num=$i})
    }
  }
 }catch{Write-Warning 'Window selection failed. Restart the script.'}
}
if(!$targets.Count){throw 'No selection. Restart the script.'}
$timer=[Diagnostics.Stopwatch]::StartNew()
function Read-Chats {
 foreach($target in $targets){
   $key=[string]$target.handle
   $title='Window unavailable'
   $sig='Unreadable'
   try{
     $w=[System.Windows.Automation.AutomationElement]::FromHandle($target.handle)
     $info=$w.Current
     if($info.ProcessId -ne $target.owner){throw 'Window closed'}
     $title=$info.Name -replace '[\p{Cc}\p{Cf}]',' '
     $n=0
     $sig='Unknown'
     try{
       if($info.IsOffscreen){$sig='Hidden'}
       else{
         foreach($b in $w.FindAll([System.Windows.Automation.TreeScope]::Descendants,$buttons)){
           $bi=$b.Current
           if($bi.IsOffscreen){continue}
           $n++
           $kind=Get-Indicator ([string]$bi.Name) ([string]$bi.AutomationId)
           if($kind -eq 'Busy'){$sig='Busy';break}
           if($kind -eq 'Ready'){$sig='Ready'}
         }
       }
     }catch{$sig='Unreadable'}

   }catch{$sig='Unreadable'}
   $status=Measure-Chat $key $sig $timer.ElapsedMilliseconds
   [pscustomobject]@{Window=$target.num;Status=$status;Title=$title}
 }
}

$fetchQuota={
 param($root)
 $ErrorActionPreference='Stop'
 function Get-Week($bucket,$source,$when){
   if(!$bucket){return}
   foreach($w in @($bucket.primary,$bucket.secondary)){
     if(!$w){continue}
     $mins=$w.windowDurationMins
     if(!$mins){$mins=$w.window_minutes}
     $used=$w.usedPercent
     if($null -eq $used){$used=$w.used_percent}
     $reset=$w.resetsAt
     if(!$reset){$reset=$w.resets_at}
     $utc=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
     if($mins -ne 10080 -or $null -eq $used -or $used -lt 0 -or $used -gt 100 -or $reset -le $utc -or $reset -gt ($utc+605100)){continue}
     return [pscustomobject]@{left=[math]::Round(100.0-[double]$used,1);reset=[long]$reset;source=$source;at=[long]$when}
   }
 }
 function Read-Reply($proc,$id){
$timer=[Diagnostics.Stopwatch]::StartNew()
   while($timer.ElapsedMilliseconds -lt 9000){
     $line=$proc.StandardOutput.ReadLineAsync()
     if(!$line.Wait([int](9001-$timer.ElapsedMilliseconds)) -or !$line.Result){break}
     $obj=ConvertFrom-Json -InputObject $line.Result
     if($obj.id -eq $id -and !$obj.method){
       if($obj.error){throw 'RPC error'}
       return $obj.result
     }
   }
   throw 'No response'
 }
 function Request-Limits($exe){
   $proc=New-Object Diagnostics.Process
   $si=$proc.StartInfo
   $si.FileName=$exe
   $si.Arguments='app-server'
   $si.UseShellExecute=$false
   $si.CreateNoWindow=$true
   $si.RedirectStandardInput=$true
   $si.RedirectStandardOutput=$true
   $si.RedirectStandardError=$true
   $si.StandardOutputEncoding=[Text.Encoding]::UTF8
   try {
     [void]$proc.Start()
     $discard=$proc.StandardError.BaseStream.CopyToAsync([IO.Stream]::Null)
     $proc.StandardInput.WriteLine('{"id":1,"method":"initialize","params":{"clientInfo":{"name":"plan_status","title":"Plan Status","version":"1.0.0"}}}')
     $null=Read-Reply $proc 1
     $proc.StandardInput.WriteLine('{"method":"initialized"}')
     $proc.StandardInput.WriteLine('{"id":2,"method":"account/rateLimits/read"}')
     $answer=Read-Reply $proc 2
     $bucket=$answer.rateLimitsByLimitId.codex
     if(!$bucket){$bucket=$answer.rateLimits}
     if($bucket.limitId -and $bucket.limitId -ne 'codex'){return}
     Get-Week $bucket 'Account' ([DateTimeOffset]::UtcNow.ToUnixTimeSeconds())
   } finally {
     try{$proc.StandardInput.Close();if(!$proc.WaitForExit(1200)){$proc.Kill()}}catch{}
     $proc.Dispose()
   }
 }
 $why='Codex CLI not found'
 $paths=@()
 try{
   $paths+=@(Get-AppxPackage -Name 'OpenAI.Codex*' -ErrorAction Stop | ForEach-Object {Join-Path $_.InstallLocation 'app\resources\codex.exe'})
 }catch{}
 $paths+=@(Get-Command codex.exe -CommandType Application -ErrorAction SilentlyContinue | Select-Object -First 1 -ExpandProperty Source)
 foreach($exe in ($paths|Select-Object -Unique)){
   if(!(Test-Path -LiteralPath $exe -PathType Leaf)){continue}
   try{
     $q=Request-Limits $exe
     if($q){return $q}
     $why='No weekly quota reported'
     break
   }catch{$why='Account query failed'}
 }
 return [pscustomobject]@{reason=$why}
}
$worker=$null
$nextQuery=0
$week=$null
$note='Checking'
try{
do {
  $now=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
  if(!$worker -and $now -ge $nextQuery){
    $worker=[PowerShell]::Create()
    [void]$worker.AddScript($fetchQuota.ToString()).AddArgument($base)
    $pending=$worker.BeginInvoke()
  }
  if($worker -and ($Once -or $pending.IsCompleted)){
    try{
      $answer=$worker.EndInvoke($pending) | Select-Object -Last 1
      if($answer.reset -and (!$week -or $answer.at -ge $week.at)){$week=$answer;$note=''}
      elseif($answer.reason){$note=$answer.reason}
      else{$note='No update'}
    }catch{$note='Query failed'}
    $worker.Dispose()
    $worker=$null
    $now=[DateTimeOffset]::UtcNow.ToUnixTimeSeconds()
    $nextQuery=$now+120
    if($week -and $week.reset -gt $now){$nextQuery=[math]::Min([long]$nextQuery,[long]$week.reset)}
  }
  if($week -and $week.reset -le $now){$week=$null;$note='Reset reached. Waiting for update.'}
  $chatRows=@(Read-Chats)
  if(!$linked){$linked=Send-Desk 'DESK?' 'DESK!'}
  if($linked){$linked=Send-Desk (Format-Desk $chatRows $week $now) 'OK'}
  Clear-Host
  if($linked){Write-Host "ESP32 $Device  Synced   Ctrl+C to exit" -ForegroundColor Green}
  else{Write-Host 'Waiting for display...' -ForegroundColor Yellow}
  if($week){
    $span=[TimeSpan]::FromSeconds($week.reset-$now)
    $local=[DateTimeOffset]::FromUnixTimeSeconds($week.reset).LocalDateTime
    $seen=[DateTimeOffset]::FromUnixTimeSeconds($week.at).LocalDateTime
    Write-Host ('Weekly remaining {0}%   Reset {1:MM-dd HH:mm}   {2}d {3}h {4}m left' -f $week.left,$local,$span.Days,$span.Hours,$span.Minutes) -ForegroundColor Green
    Write-Host ('{0}  {1:MM-dd HH:mm}  {2}' -f $week.source,$seen,$note) -ForegroundColor DarkGray
  }else{Write-Host "Weekly remaining --   $note" -ForegroundColor Yellow}
  Write-Host 'Selected chat windows' -ForegroundColor Cyan
  if($chatRows.Count){$chatRows | Format-Table Window,Status,Title -AutoSize -Wrap | Out-Host}
  else{Write-Host 'No chat selected'}
  Start-Sleep -Milliseconds 750
}while($true)
}finally{$udp.Close();if($worker){$worker.Dispose()}}
