# Friends and ride-outs with three real game clients on a throwaway loopback relay. Uses the menus themselves.
# -Check Rooms runs player servers instead: Anna hosts, Ben joins, Cat stays on the main server.
# -Check Fights runs Heroes & Villains between the three on a player server.
# -Check Duels runs Drive By between Anna and Ben in the server's own place for it, with Cat in free roam.
# -Check Duels -Long plays that match to the end and into the next one, about three minutes.
# -Check Return cuts their connections, and then kills and restarts the relay. About three minutes.
# Anna and Ben become friends, ride out and fall out. Cat is a stranger who must learn nothing about it.
param([ValidateRange(1024,65535)][int]$Port=19483,[string]$Pictures='',[ValidateSet('Friends','Rooms','Fights','Duels','Return')][string]$Check='Friends',[switch]$Long)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
$ue=if($env:MR_UE_ROOT){$env:MR_UE_ROOT}else{'C:\Program Files\Epic Games\UE_5.5'}
$editor=(Resolve-Path "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe").Path
$project=(Resolve-Path "$root\ManchesterRide.uproject").Path
$go=if(Get-Command go.exe -ErrorAction SilentlyContinue){'go.exe'}else{"$env:ProgramFiles\Go\bin\go.exe"}
$dir=(New-Item -ItemType Directory -Path (Join-Path $env:TEMP ('MRQA-Friends-'+[guid]::NewGuid().ToString('N')))).FullName
$data=(New-Item -ItemType Directory -Path "$dir\data").FullName
"server-ip=127.0.0.1" | Set-Content -Encoding ASCII "$data\server.properties"
Push-Location "$root\Server"
try { & $go build -trimpath -o "$dir\relay.exe" .; if($LASTEXITCODE){throw 'Relay build failed'} } finally { Pop-Location }
function Start-Relay {
$relay=[Diagnostics.Process]::new()
$relay.StartInfo.FileName="$dir\relay.exe"
$relay.StartInfo.Arguments="-port $Port -dir ""$data"""
$relay.StartInfo.WorkingDirectory=$dir
$relay.StartInfo.UseShellExecute=$false
$relay.StartInfo.CreateNoWindow=$true
$relay.StartInfo.RedirectStandardInput=$true
$relay.StartInfo.RedirectStandardOutput=$true
$null=$relay.Start()
$relay
}
$relay=Start-Relay
$stdout=$relay.StandardOutput.ReadToEndAsync()
$clients=@()
try {
    Start-Sleep -Milliseconds 950
    if($relay.HasExited){throw 'Loopback relay failed to start'}
    if((Get-NetUDPEndpoint -OwningProcess $relay.Id -LocalPort $Port).LocalAddress -ne '127.0.0.1'){throw 'Expected loopback binding'}
    Write-Host "Disposable test output $dir"
    foreach($role in 'Cat','Anna','Ben') {
        # Only Ben draws, for the pictures. The others run the same menus without a screen.
        $screen=if($role -eq 'Ben'){@('-RenderOffscreen','-ForceRes','-windowed','-ResX=1920','-ResY=1080')}else{@('-nullrhi')}
        $options=@("`"$project`"",'-game','-NoMenu',"-MR${Check}Check=$role","-Server=127.0.0.1:$Port","`"-UserDir=$dir\$role`"","`"-abslog=$dir\$role.log`"",
            '-nosound','-unattended','-nosplash',$(if($Long){'-MRDuelsLong'}else{'-MRShort'}),'"-ExecCmds=t.MaxFPS 20"')+$screen
        $process=Start-Process -FilePath $editor -ArgumentList $options -PassThru -WindowStyle Hidden
        $null=$process.Handle
        $clients+=$process
        Start-Sleep -Seconds 8
    }
    $until=(Get-Date).AddSeconds(420)
    if($Check -eq 'Return'){
        $wait={param($Roles) foreach($r in $Roles){ while(!(Select-String -Path "$dir\$r.log" -Quiet -SimpleMatch "ReturnCheck READY $r")){ if((Get-Date) -gt $until -or !($clients | Where-Object {!$_.HasExited})){throw "$r never got ready"}; Start-Sleep -Milliseconds 500 } } }
        & $wait @('Cat')
        $relay.StandardInput.WriteLine('kick Cat testing')
        & $wait @('Anna','Ben')
        $relay.Kill(); $null=$relay.WaitForExit(8000) # as in a crash: nobody is told
        $stdout.Result | Set-Content "$dir\relay-1.log"
        Start-Sleep -Seconds 3
        $relay=Start-Relay
        $stdout=$relay.StandardOutput.ReadToEndAsync()
    }
    foreach($c in $clients){ if(!$c.WaitForExit([Math]::Max(1000,[int]($until-(Get-Date)).TotalMilliseconds))){throw 'A client did not finish'} }
} finally {
    foreach($c in $clients){ if(!$c.HasExited){$c.Kill()} }
    if(!$relay.HasExited) {
        $relay.StandardInput.WriteLine('stop')
        if(!$relay.WaitForExit(8000)){$relay.Kill()}
    }
    $stdout.Result | Set-Content "$dir\relay.log"
}
$checks=@(Select-String -Path "$dir\Anna.log","$dir\Ben.log","$dir\Cat.log" -Pattern "${Check}Check (PASS|FAIL).*" | ForEach-Object {$_.Matches[0].Value})
$checks | ForEach-Object {Write-Host $_}
if($Pictures){ New-Item -ItemType Directory -Force $Pictures | Out-Null; Get-ChildItem "$dir\Ben\Saved\$Check-*.png" | Copy-Item -Destination $Pictures }
$saved=if(Test-Path "$data\friends.json"){Get-Content -Raw "$data\friends.json"}
if($saved -match 'hash|salt|token|127\.0\.0\.1'){throw 'friends.json holds more than names'}
if(Select-String -Path "$dir\*.log" -Quiet -Pattern 'Fatal error|Ensure condition failed'){throw "A client reported an engine failure. See $dir"}
if(@($checks | Where-Object {$_ -match 'FAIL'}).Count -or $checks.Count -ne @{Friends=19;Rooms=16;Fights=14;Return=12;Duels=$(if($Long){16}else{13})}[$Check]){throw "$Check checks incomplete or failed ($($checks.Count) reported). See $dir"}
Write-Host "PASS $Check with three clients ($($checks.Count) checks)"
