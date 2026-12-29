# Two copies of the packaged game on a throwaway loopback relay. Key presses go only to those two windows:
# Both join Drive By, the relay is killed and started again and both must come back to the match. They leave it, then Anna asks Ben to be friends through the menus and Ben accepts. The relay's own file is the evidence.
param([string]$Game='Saved\Package\Windows',[string]$Relay='Saved\Server\windows\ManchesterServer.exe',
    [ValidateRange(1024,65535)][int]$Port=19484,[string]$Pictures='')
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
if(![IO.Path]::IsPathRooted($Game)){$Game=Join-Path $root $Game}
if(![IO.Path]::IsPathRooted($Relay)){$Relay=Join-Path $root $Relay}
$exe=(Resolve-Path "$Game\ManchesterRide\Binaries\Win64\ManchesterRide-Win64-Shipping.exe").Path
Add-Type -ReferencedAssemblies System.Drawing @'
using System; using System.Drawing; using System.Runtime.InteropServices; using System.Threading;
public static class MRKeys {
  [DllImport("user32.dll")] static extern bool PostMessage(IntPtr w, uint m, IntPtr a, IntPtr b);
  [DllImport("user32.dll")] static extern uint MapVirtualKey(uint c, uint t);
  [DllImport("user32.dll")] static extern bool PrintWindow(IntPtr w, IntPtr dc, uint f);
  [DllImport("user32.dll")] static extern bool GetClientRect(IntPtr w, out R r);
  struct R { public int L, T, Rt, B; }
  // Two games share one graphics card here, so a key is held long enough to span several slow frames.
  public static void Press(IntPtr w, int vk) {
    long scan = MapVirtualKey((uint)vk, 0), extra = vk >= 0x25 && vk <= 0x28 ? 1L << 24 : 0;
    PostMessage(w, 0x100, (IntPtr)vk, (IntPtr)(1 | scan << 16 | extra)); Thread.Sleep(400);
    PostMessage(w, 0x101, (IntPtr)vk, (IntPtr)(1 | scan << 16 | extra | 3L << 30)); Thread.Sleep(600);
  }
  public static void Save(IntPtr w, string path) {
    R r; GetClientRect(w, out r); using (var b = new Bitmap(Math.Max(1, r.Rt), Math.Max(1, r.B))) {
      using (var g = Graphics.FromImage(b)) { var dc = g.GetHdc(); PrintWindow(w, dc, 3); g.ReleaseHdc(dc); } b.Save(path); }
  }
}
'@
$dir=(New-Item -ItemType Directory "$env:TEMP\MRQA-Packaged-$([guid]::NewGuid().ToString('N'))").FullName
$data=(New-Item -ItemType Directory "$dir\data").FullName
'server-ip=127.0.0.1' | Set-Content -Encoding ASCII "$data\server.properties"
Copy-Item $Relay "$dir\relay.exe"
function Start-TestRelay {
    $p=[Diagnostics.Process]::new()
    $p.StartInfo.FileName="$dir\relay.exe"; $p.StartInfo.Arguments="-port $Port -dir ""$data"""
    $p.StartInfo.UseShellExecute=$false; $p.StartInfo.CreateNoWindow=$true
    $p.StartInfo.RedirectStandardInput=$true; $p.StartInfo.RedirectStandardOutput=$true
    $null=$p.Start(); $p
}
$server=Start-TestRelay; $text=$server.StandardOutput.ReadToEndAsync()
$games=@{}
function Send($Who,[int[]]$Keys){ $games[$Who].Refresh(); foreach($k in $Keys){[MRKeys]::Press($games[$Who].MainWindowHandle,$k)} }
function Save-Picture($Who,$Name){ if($Pictures){ New-Item -ItemType Directory -Force $Pictures | Out-Null; [MRKeys]::Save($games[$Who].MainWindowHandle,(Join-Path $Pictures "$Name.png")) } }
function Get-Social { if(Test-Path "$data\friends.json"){Get-Content -Raw "$data\friends.json"}else{''} }
$enter=0x0D; $escape=0x1B; $down=0x28; $tab=0x09
try{
    Start-Sleep 1
    if($server.HasExited){throw 'Loopback relay failed to start'}
    if((Get-NetUDPEndpoint -OwningProcess $server.Id -LocalPort $Port).LocalAddress -ne '127.0.0.1'){throw 'Expected loopback binding'}
    foreach($who in 'Anna','Ben'){
        $games[$who]=Start-Process -FilePath $exe -PassThru -ArgumentList '-NoMenu',"-Server=127.0.0.1:$Port","-ServerLogin=${who}:test-$who-pass",'-ServerRegister',
            "`"-UserDir=$dir\$who`"",'-nosound','-unattended','-nosplash','-windowed','-ResX=1280','-ResY=720'
        $null=$games[$who].Handle
    }
    $watch=[Diagnostics.Stopwatch]::StartNew()
    while($watch.Elapsed.TotalSeconds -lt 120){
        Start-Sleep 1
        $names=if(Test-Path "$data\accounts.json"){Get-Content -Raw "$data\accounts.json"}else{''}
        if($names -match 'Anna' -and $names -match 'Ben'){break}
    }
    if($names -notmatch 'Anna' -or $names -notmatch 'Ben'){throw "Packaged clients did not log in. See $dir"}
    Write-Host 'PASS two packaged clients registered and joined'
    Start-Sleep 12
    # Home, Drive By, Play online. The relay says who is where.
    function Get-Riders { $server.StandardInput.WriteLine('status'); Start-Sleep 2
        $line=Select-String -LiteralPath "$data\logs\latest.log" -Pattern 'Drive By[^:]*: (\d+)/\d+ riders' | Select-Object -Last 1; if($line){[int]$line.Matches[0].Groups[1].Value}else{-1} }
    foreach($who in 'Anna','Ben'){ Send $who @($escape,$down,$enter,$enter) }
    Start-Sleep 6
    Save-Picture 'Anna' 'Packaged-0-DriveBy'
    if(($n=Get-Riders) -ne 2){throw "Expected both riders in Drive By, found $n. See $dir"}
    Write-Host 'PASS both packaged games joined the Drive By match'
    # The relay dies without a goodbye and starts again half a minute later.
    $server.Kill(); $null=$server.WaitForExit(5000); $text.Result | Set-Content "$dir\relay-before.log"
    Start-Sleep 25
    Save-Picture 'Anna' 'Packaged-0-Returning'
    $server=Start-TestRelay; $text=$server.StandardOutput.ReadToEndAsync()
    $watch=[Diagnostics.Stopwatch]::StartNew(); $n=0
    while($watch.Elapsed.TotalSeconds -lt 90 -and $n -ne 2){ Start-Sleep 1; $n=Get-Riders }
    if($n -ne 2){throw "Expected both riders back in Drive By after the relay restarted, found $n. See $dir"}
    Write-Host "PASS both came back to the match by themselves, $([int]$watch.Elapsed.TotalSeconds) s after the relay restarted"
    Start-Sleep 5
    # Home, Drive By, Leave the match
    foreach($who in 'Anna','Ben'){ Send $who @($escape,$down,$enter,$down,$enter) }
    Start-Sleep 4
    if(($n=Get-Riders) -ne 0){throw "Expected Drive By to be empty, found $n. See $dir"}
    Write-Host 'PASS both went back to free roam'
    # Home, Multiplayer, Friends, Add a friend, "Ben"
    Send 'Anna' @($escape,$down,$down,$down,$enter,$down,$down,$down,$enter,$enter,0x42,0x45,0x4E)
    Save-Picture 'Anna' 'Packaged-1-AddFriend'
    Send 'Anna' @($enter); Start-Sleep 1
    if((Get-Social) -notmatch 'Anna'){throw "The request did not reach the relay. See $dir"}
    Write-Host 'PASS packaged menu sent a friend request'
    # Home, Multiplayer, Friends, Requests, Anna, Accept
    Send 'Ben' @($escape,$down,$down,$down,$enter,$down,$down,$down,$enter,$tab)
    Save-Picture 'Ben' 'Packaged-2-Request'
    Send 'Ben' @($enter,$enter); Start-Sleep 1
    Save-Picture 'Ben' 'Packaged-3-Accepted'
    $social=Get-Social | ConvertFrom-Json
    $social | ConvertTo-Json -Depth 6 -Compress | Write-Host
    $pair=@($social.friends)
    if($pair.Count -ne 1 -or $pair[0].a -notin 'Anna','Ben' -or $pair[0].b -notin 'Anna','Ben' -or @($social.requests).Count){throw "The friendship was not stored. See $dir"}
    Write-Host 'PASS packaged menu accepted it and the relay stored the friendship'
}finally{
    foreach($g in $games.Values){ if(!$g.HasExited){ $null=$g.CloseMainWindow(); if(!$g.WaitForExit(20000)){$g.Kill()} } }
    if(!$server.HasExited){ $server.StandardInput.WriteLine('stop'); if(!$server.WaitForExit(8000)){$server.Kill()} }
    $text.Result | Set-Content "$dir\relay.log"
}
Write-Host "PASS packaged friends test. Output $dir"
