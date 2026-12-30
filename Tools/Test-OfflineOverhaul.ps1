# Run after Tools/build_editor.bat. No production server or browser account required.
# Checks that need no GPU run two at a time. Rendered and relay checks run alone, so the
# graphics card and frame pacing are never shared. Every check runs even if one fails.
[CmdletBinding()]
param([switch]$SkipRelay,[ValidateRange(1,4)][int]$Parallel=2)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
$engine=if($env:MR_UE_ROOT){$env:MR_UE_ROOT}else{'C:\Program Files\Epic Games\UE_5.5'}
$editor=(Resolve-Path "$engine/Engine/Binaries/Win64/UnrealEditor-Cmd.exe").Path
$project=(Resolve-Path "$root/ManchesterRide.uproject").Path
$out=(New-Item -ItemType Directory -Path "$root/Saved/OfflineQA-$([guid]::NewGuid().ToString('N'))").FullName
$failed=New-Object Collections.Generic.List[string]
Write-Host "QA evidence $out"

function Start-RideCheck([string]$Name,[string[]]$Options,[string]$Success,[int]$Minimum) {
    $userDir=(New-Item -ItemType Directory -Path "$env:TEMP/MRQA-$([guid]::NewGuid().ToString('N'))").FullName
    $log=Join-Path $out "$Name.log"
    $arguments=@($project,'-unattended','-nosound','-nosplash',"-UserDir=$userDir","-abslog=$log")+$Options |
        ForEach-Object { if($_ -match '\s'){"`"$_`""}else{$_} }
    $process=Start-Process -FilePath $editor -ArgumentList $arguments -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput "$out/$Name-stdout.log" -RedirectStandardError "$out/$Name-stderr.log"
    $null=$process.Handle # keeps ExitCode readable
    @{Name=$Name;Process=$process;Log=$log;Success=$Success;Minimum=$Minimum;UserDir=$userDir}
}
function Complete-RideCheck($Check) {
    if(!$Check.Process.WaitForExit(600000)) {
        $Check.Process.Kill()
        $failed.Add($Check.Name)
        Write-Warning "$($Check.Name) timed out. See $($Check.Log)"
        return
    }
    $code=$Check.Process.ExitCode
    $passed=@(Select-String -LiteralPath $Check.Log -Pattern $Check.Success)
    $errors=@(Select-String -LiteralPath $Check.Log -Pattern 'Check FAIL|Result=\{Fail|Fatal error:|: Error:|Ensure condition failed')
    if($Check.Name -eq 'Phone' -and (Test-Path "$($Check.UserDir)/Saved/PhoneQA.png")) {
        Copy-Item -LiteralPath "$($Check.UserDir)/Saved/PhoneQA.png" -Destination "$out/PhoneQA.png"
    }
    if($code -ne 0 -or $errors.Count -or $passed.Count -lt $Check.Minimum) {
        $errors | Select-Object -First 8 | ForEach-Object {Write-Warning $_.Line}
        Write-Warning "$($Check.Name) failed, exit $code with $($passed.Count) successful checks. See $($Check.Log)"
        $failed.Add($Check.Name)
        return
    }
    Write-Host "PASS $($Check.Name) ($($passed.Count))"
}

# Both simulation variants compile into their own folder.
$oldFlag=$env:MR_TEST_OFFLINE; $oldOut=$env:MR_TEST_OUT
$sims=foreach($flag in 0,1) {
    $env:MR_TEST_OFFLINE=$flag; $env:MR_TEST_OUT="out$flag"
    $process=Start-Process -FilePath $env:ComSpec -ArgumentList "/c `"`"$root\Tests\SimTests\build_and_run.bat`"`"" -PassThru -WindowStyle Hidden `
        -RedirectStandardOutput "$out/Sim$flag.log" -RedirectStandardError "$out/Sim$flag-stderr.log"
    $null=$process.Handle
    @{Flag=$flag;Process=$process}
}
$env:MR_TEST_OFFLINE=$oldFlag; $env:MR_TEST_OUT=$oldOut
foreach($sim in $sims) {
    $sim.Process.WaitForExit()
    Write-Host "SINGLE_PLAYER_OFFLINE=$($sim.Flag): $(Get-Content "$out/Sim$($sim.Flag).log" -Tail 1)"
    if($sim.Process.ExitCode){$failed.Add("Sim$($sim.Flag)")}
}

$common=@('-game','-NoMenu','-benchmark')
$headless=@(
    foreach($group in 'Damage','Stunts') {
        ,@($group,@('-nullrhi',"-ExecCmds=Automation RunTests ManchesterRide.$group.Catalogue;Quit",'-TestExit=Automation Test Queue Empty'),"Result=\{Success\}.*ManchesterRide\.$group\.Catalogue",1)
    }
    foreach($test in 'Models.Individual','World.TramLines') {
        ,@($test,@('-nullrhi',"-ExecCmds=Automation RunTests ManchesterRide.$test;Quit",'-TestExit=Automation Test Queue Empty'),"Result=\{Success\}.*ManchesterRide\.$([regex]::Escape($test))",1)
    }
    ,@('Heroes',($common+@('-nullrhi','-MRHeroCheck','-benchmarkseconds=24','-fps=30')),'HeroCheck PASS',23)
    ,@('Garage',($common+@('-nullrhi','-MRGarageCheck','-benchmarkseconds=140','-fps=30')),'GarageCheck PASS',13)
    ,@('Street',($common+@('-nullrhi','-MRCityCheck','-MRStreetCheck','-StartLatLon=53.485864,-2.229647','-benchmarkseconds=30','-fps=30')),'StreetCheck PASS',1)
    ,@('City',($common+@('-nullrhi','-MRCityCheck','-StartLatLon=53.48099,-2.2370','-benchmarkseconds=131','-fps=20')),'CityCheck PASS',8)
)
$running=New-Object Collections.Generic.List[object]
foreach($job in $headless) {
    while($running.Count -ge $Parallel) {
        $done=$running | Where-Object {$_.Process.HasExited} | Select-Object -First 1
        if($done){Complete-RideCheck $done;$null=$running.Remove($done)}else{Start-Sleep -Milliseconds 250}
    }
    $running.Add((Start-RideCheck $job[0] $job[1] $job[2] $job[3]))
}
foreach($check in $running){Complete-RideCheck $check}

Complete-RideCheck (Start-RideCheck 'Phone' ($common+@('-MROfflineCheck','-MRPhoneShot','-windowed','-ResX=1280','-ResY=720','-benchmarkseconds=32','-fps=30')) 'OfflineCheck PASS' 82)
if(!$SkipRelay) {
    try { & "$PSScriptRoot/server/test_editor_relay.ps1" }
    catch { Write-Warning $_; $failed.Add('Relay') }
}
if($failed.Count){throw "Failed: $($failed -join ', '). Evidence in $out"}
Write-Host 'PASS all offline checks'
