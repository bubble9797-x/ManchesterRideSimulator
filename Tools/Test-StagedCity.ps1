param([string]$Archive = 'Saved\ServiceQA\Windows', [switch]$Launch)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
if (![IO.Path]::IsPathRooted($Archive)) { $Archive = Join-Path $root $Archive }
$game = Join-Path $Archive 'ManchesterRide'
$exe = Join-Path $game 'Binaries\Win64\ManchesterRide-Win64-Shipping.exe'
if (!(Test-Path -LiteralPath $exe)) { throw "Missing $exe" }
foreach ($dir in 'Content\GeoData','Binaries\Win64\MRWeb') {
    $source = Join-Path $root $dir
    $staged = Join-Path $game $dir
    $files = Get-ChildItem -LiteralPath $source -File
    $expected = $files | Where-Object Name -Like 'cell_*.json'
    if ($dir -eq 'Content\GeoData') {
        $cells = Get-ChildItem -LiteralPath $staged -Filter 'cell_*.json' -File
        if (!$expected -or (Compare-Object $expected $cells -Property Name,Length)) {
            throw 'Staged map cell names or sizes differ'
        }
        Write-Output "$($cells.Count) cell names and sizes matched"
    }
    foreach ($file in $files | Where-Object Name -NotLike 'cell_*.json') {
        $target = Join-Path $staged $file.Name
        if ((Get-FileHash -LiteralPath $target).Hash -ne (Get-FileHash -LiteralPath $file.FullName).Hash) {
            throw "Staged file differs from $($file.Name)"
        }
        Write-Output "SHA256 matched $($file.Name)"
    }
}
if (!$Launch) { return }
$profilePath = Join-Path $env:LOCALAPPDATA 'ManchesterRide\Saved\SaveGames\Profile.sav'
$before = if (Test-Path $profilePath) { (Get-FileHash $profilePath).Hash }
$testDir = Join-Path $env:TEMP "MR-stage-$([guid]::NewGuid())"
$argsList = "-NoMenu -unattended -nosplash -nosound -windowed -ResX=1280 -ResY=720 -UserDir=`"$testDir`""
$gameProcess = Start-Process -FilePath $exe -WorkingDirectory (Split-Path $exe) -ArgumentList $argsList -PassThru -WindowStyle Hidden
$watch = [Diagnostics.Stopwatch]::StartNew()
$ready = 0
while (!$gameProcess.HasExited -and $watch.Elapsed.TotalSeconds -lt 120) {
    Start-Sleep -Seconds 1
    $gameProcess.Refresh()
    if ($gameProcess.MainWindowTitle.Trim() -eq 'ManchesterRide' -and $gameProcess.Responding) { $ready++ } else { $ready = 0 }
    if ($ready -ge 30) { break }
}
if (!$gameProcess.HasExited) {
    if (!$gameProcess.CloseMainWindow() -or !$gameProcess.WaitForExit(30000)) {
        throw "Normal close failed for test PID $($gameProcess.Id)"
    }
}
$after = if (Test-Path $profilePath) { (Get-FileHash $profilePath).Hash }
if ($before -ne $after) { throw 'Live profile changed' }
if ($ready -lt 30 -or $gameProcess.ExitCode -ne 0) { throw "Launch check failed. Exit $($gameProcess.ExitCode)" }
Write-Output "Responsive for 30 samples, exit 0, profile unchanged. Test directory $testDir"
