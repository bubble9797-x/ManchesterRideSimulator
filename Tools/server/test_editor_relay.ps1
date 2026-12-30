# -NoTravel: a relay with allow-player-teleport=false, which must refuse fast travel.
param([ValidateRange(1024,65535)][int]$Port=19481,[switch]$NoTravel)
$ErrorActionPreference="Stop"
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
$ue=if($env:MR_UE_ROOT){$env:MR_UE_ROOT}else{'C:\Program Files\Epic Games\UE_5.5'}
$editor=(Resolve-Path "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe").Path
$project=(Resolve-Path "$root\ManchesterRide.uproject").Path
$dir=Join-Path $env:TEMP ('MRQA-'+[guid]::NewGuid().ToString('N'))
$profile=Join-Path $dir 'client'
$data=Join-Path $dir 'data'
New-Item -ItemType Directory -Path $profile,$data | Out-Null
New-Item -ItemType File -Path "$profile\mr-relay-test.marker" | Out-Null
"server-ip=127.0.0.1",$(if($NoTravel){"allow-player-teleport=false"}else{"allow-player-teleport=true"}) | Set-Content -Encoding ASCII "$data\server.properties"
Push-Location "$root\Server"
try {
    & go build -trimpath -o "$dir\relay.exe" .
    if($LASTEXITCODE){throw 'Relay build failed'}
} finally { Pop-Location }
$relay=[Diagnostics.Process]::new()
$relay.StartInfo.FileName="$dir\relay.exe"
$relay.StartInfo.Arguments="-port $Port -dir ""$data"""
$relay.StartInfo.WorkingDirectory=$dir
$relay.StartInfo.UseShellExecute=$false
$relay.StartInfo.CreateNoWindow=$true
$relay.StartInfo.RedirectStandardInput=$true
$relay.StartInfo.RedirectStandardOutput=$true
$null=$relay.Start()
$stdout=$relay.StandardOutput.ReadToEndAsync()
try {
    Start-Sleep -Milliseconds 950
    if($relay.HasExited){throw 'Loopback relay failed to start'}
    $bound=Get-NetUDPEndpoint -OwningProcess $relay.Id -LocalPort $Port
    if($bound.LocalAddress -ne '127.0.0.1'){throw 'Expected loopback binding'}
    Write-Host "Disposable test output $dir"
    & $editor $project -game -NoMenu -MRRelayCheck $(if($NoTravel){"-MRNoTravel"}else{"-MRTravel"}) "-Server=127.0.0.1:$Port" "-UserDir=$profile" "-abslog=$dir\client.log" -nosound -unattended -nosplash -windowed -ResX=960 -ResY=540 -NoVsync -benchmark -benchmarkseconds=17 -fps=30 *> "$dir\stdout.log"
    $code=$LASTEXITCODE
    $checks=Select-String -Path "$dir\client.log" -Pattern 'RelayCheck (PASS|FAIL)'
    $checks | ForEach-Object {Write-Host $_.Line}
    if($code -or @($checks).Count -ne 11 -or ($checks.Line -match 'RelayCheck FAIL')){throw 'Unreal relay checks incomplete or failed'}
} finally {
    if(!$relay.HasExited) {
        $relay.StandardInput.WriteLine('stop')
        if(!$relay.WaitForExit(8000)){throw 'Relay shutdown timed out'}
    }
    $stdout.Result | Set-Content "$dir\relay.log"
    if($relay.ExitCode -ne 0){throw 'Loopback relay exited unexpectedly'}
}
Write-Host 'PASS Unreal loopback session and clean relay shutdown'
