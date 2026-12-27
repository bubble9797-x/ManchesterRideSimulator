# Measures real frame times with Unreal's CSV profiler. Each preset gets its own disposable profile.
# Example: Tools\Measure-Performance.ps1 -Presets 0,1,2,3 -Width 1920 -Height 1080
[CmdletBinding()]
param([int[]]$Presets=@(0,1,2,3),[int]$Width=1920,[int]$Height=1080,[int]$Frames=900,
	[string]$Start='53.48099,-2.2370',[string]$Weather='1',[string[]]$Extra=@())
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/..").Path
$engine=if($env:MR_UE_ROOT){$env:MR_UE_ROOT}else{'C:\Program Files\Epic Games\UE_5.5'}
$editor="$engine\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
$names='Low','Medium','High','Ultra','Custom'
$csvDir="$root\Saved\Profiling\CSV"
foreach($preset in $Presets){
	$user=Join-Path $env:TEMP "MRPerf-$([guid]::NewGuid().ToString('N'))"
	$log="$root\Saved\perf-$preset.log"
	$from=Get-Date
	$arguments=@("`"$root\ManchesterRide.uproject`"",'-game','-NoMenu','-unattended','-nosplash','-nosound','-windowed',"-ResX=$Width","-ResY=$Height",
		"-UserDir=$user","-abslog=`"$log`"","-StartLatLon=$Start","-ShotWeather=$Weather","-MRPerf=$preset","-MRPerfFrames=$Frames",'-novsync')+$Extra
	$p=Start-Process $editor -ArgumentList $arguments -PassThru -WindowStyle Hidden
	if(!$p.WaitForExit(170000)){Stop-Process -Id $p.Id; Write-Warning "$($names[$preset]) timed out"; continue}
	$csv=Get-ChildItem "$user","$csvDir" -Recurse -Filter *.csv -ErrorAction SilentlyContinue | Where-Object {$_.LastWriteTime -gt $from} | Sort-Object LastWriteTime | Select-Object -Last 1
	if(!$csv){Write-Warning "$($names[$preset]): no capture, see $log"; continue}
	$rows=Import-Csv $csv.FullName | Where-Object {$_.FrameTime -as [double]}
	$sorted=@($rows | ForEach-Object {[double]$_.FrameTime} | Sort-Object)
	function Get-Mean($column){ $v=@($rows | ForEach-Object {$_.$column -as [double]} | Where-Object {$null -ne $_}); if($v.Count){[math]::Round(($v | Measure-Object -Average).Average,2)} }
	$mean=($sorted | Measure-Object -Average).Average
	$text=Get-Content $log | Select-String 'MRPerf:' | Select-Object -Last 1
	[pscustomobject]@{Preset=$names[$preset];Frames=$sorted.Count;AvgFps=[math]::Round(1000/$mean,1)
		Low1Fps=[math]::Round(1000/$sorted[[int]($sorted.Count*.99)-1],1);P50ms=[math]::Round($sorted[[int]($sorted.Count/2)],2)
		P99ms=[math]::Round($sorted[[int]($sorted.Count*.99)-1],2);GameMs=Get-Mean 'GameThreadTime';RenderMs=Get-Mean 'RenderThreadTime'
		GpuMs=Get-Mean 'GPUTime';Memory=if($text){($text.Line -split 'MRPerf:')[1].Trim()}}
}