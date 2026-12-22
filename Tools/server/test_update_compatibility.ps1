# Run before deployment with -Installer and again after "update push" with -CheckRelay.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string]$Installer,
    [switch]$CheckRelay,
    [switch]$DownloadBuild3,
    [ValidateRange(1,65535)][int]$Port=9010
)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot/../..").Path
$exe=Get-Item -LiteralPath $Installer
$stream=$exe.OpenRead()
try {
    $tail=[byte[]]::new(88)
    $null=$stream.Seek(-88,[IO.SeekOrigin]::End)
    if ($stream.Read($tail,0,88) -ne 88 -or
        [Text.Encoding]::ASCII.GetString($tail,0,8) -cne 'MRVER001' -or
        [Text.Encoding]::ASCII.GetString($tail,64,8) -cne 'MRPAYLD2' -or
        ([BitConverter]::ToUInt64($tail,72)+[BitConverter]::ToUInt64($tail,80)) -ne $exe.Length-88) {
        throw 'Invalid installer footer'
    }
    $build=[BitConverter]::ToUInt32($tail,8)
    $version=[Text.Encoding]::ASCII.GetString($tail,12,52).TrimEnd([char]0)
    $stream.Position=0
    $digest=(Get-FileHash -InputStream $stream -Algorithm SHA256).Hash
} finally { $stream.Dispose() }
$header=Get-Content "$root/Source/ManchesterRide/Net/MRVersion.h"
if ($header -cnotcontains "#define MR_GAME_BUILD $build" -or
    $header -cnotcontains "#define MR_GAME_VERSION `"$version`"") {
    throw 'Installer and current source version differ'
}
$expected="$build $($exe.Length) $digest"
foreach ($branch in 'main','ride/windows-update') {
    $url="https://raw.githubusercontent.com/bubble9797-x/ManchesterRideSimulator/$branch/updates/$build.sha256"
    $response=Invoke-WebRequest -Uri $url -UseBasicParsing -TimeoutSec 12
    $body=$response.Content
    if ($body -is [byte[]]) { $body=[Text.Encoding]::ASCII.GetString($body) }
    if ($response.StatusCode -ne 200 -or $response.RawContentLength -gt 128 -or $body.Trim() -cne $expected) {
        throw "Publisher record mismatch on $branch. Do not activate this installer."
    }
    "PASS $branch matches $expected"
}
if (!$CheckRelay -and !$DownloadBuild3) { return }
$client="$root/Saved/Server/test/linktest.exe"
function Test-Offer([int]$from,[string]$mode,[int]$timeout) {
    $result=& $client 127.0.0.1 $Port UpdateProbe ([guid]::NewGuid().ToString('N')) $mode $timeout $from
    if ($LASTEXITCODE -ne 0 -or $result -cnotcontains "manifest $expected" -or
        !($result -clike "  update $version build $build size *") -or
        ($mode -eq 'download' -and !($result -cmatch 'sha256 MATCHES'))) {
        throw "Build $from failed $mode check for Build $build"
    }
    "PASS Build $from received Build $build ($mode)"
}
if ($CheckRelay) {
    for ($from=1; $from -lt $build; $from++) { Test-Offer $from offer 12 }
}
if ($DownloadBuild3) { Test-Offer 3 download 600 }
