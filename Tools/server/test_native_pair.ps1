# Native Unreal listen host and client, independent of the standalone Go relay.
[CmdletBinding()]
param([ValidateRange(1024,65535)][int]$Port=19582)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$engine=if($env:MR_UE_ROOT){$env:MR_UE_ROOT}else{'C:\Program Files\Epic Games\UE_5.5'}
$editor=(Resolve-Path "$engine/Engine/Binaries/Win64/UnrealEditor-Cmd.exe").Path
$dir=New-Item -ItemType Directory -Path "$env:TEMP/MRQA-Native-$([guid]::NewGuid().ToString('N'))"
Write-Host "Native test logs $dir"
function Start-RideInstance([string]$Role,[string]$Destination,[int]$Seconds) {
    $profile=New-Item -ItemType Directory -Path "$dir/$Role"
    $opts=@("`"$root\ManchesterRide.uproject`"",$Destination,'-game','-NoMenu','-nullrhi',
        '-nosound','-nosplash','-unattended','-multihome=127.0.0.1',"-seconds=$Seconds",
        "`"-UserDir=$profile`"","`"-abslog=$dir\$Role.log`"",'"-ExecCmds=t.MaxFPS 25"')
    if($Role -eq 'host'){$opts+="-port=$Port"}
    Start-Process -FilePath $editor -ArgumentList $opts -WindowStyle Hidden -PassThru
}
$listen=Start-RideInstance 'host' '/Engine/Maps/Entry?listen' 65
$timer=[Diagnostics.Stopwatch]::StartNew()
while(!$listen.HasExited -and $timer.Elapsed.TotalSeconds -lt 90) {
    if((Test-Path "$dir/host.log") -and (Select-String -Quiet -Path "$dir/host.log" -Pattern "listening on port $Port")){break}
    Start-Sleep -Milliseconds 500
}
if($listen.HasExited -or $timer.Elapsed.TotalSeconds -ge 90){throw "Listen host unavailable. See $dir/host.log"}
$endpoint=Get-NetUDPEndpoint -OwningProcess $listen.Id -LocalPort $Port
if($endpoint.LocalAddress -ne '127.0.0.1'){throw 'Expected loopback binding'}
# The game adds its protocol version to every join; a bare address is refused by design.
$ini=Select-String -Path "$root/Config/DefaultGame.ini" -Pattern '^ProtocolVersion=(\d+)$'
if(!$ini){throw 'Protocol version not found in DefaultGame.ini'}
$peer=Start-RideInstance 'peer' "127.0.0.1:$Port`?ver=$($ini.Matches[0].Groups[1].Value)" 16
if(!$peer.WaitForExit(100000) -or !$listen.WaitForExit(100000)){throw 'Native session timed out'}
if($peer.ExitCode -or $listen.ExitCode){throw 'Native instance failed'}
$spawns=@(Select-String -Path "$dir/host.log" -Pattern 'Spawning player ')
if($spawns.Count -lt 2 -or !(Select-String -Path "$dir/host.log" -Quiet -Pattern 'Join succeeded') -or
    !(Select-String -Path "$dir/peer.log" -Quiet -Pattern 'Welcomed by server') -or
    (Select-String -Path "$dir/peer.log","$dir/host.log" -Quiet -Pattern ': Error:|Fatal error|Ensure condition failed|Network Failure:')) {
    throw "Native session checks failed. See $dir"
}
Write-Host "PASS Unreal listen host, peer welcome, $($spawns.Count) spawns and normal shutdown"
