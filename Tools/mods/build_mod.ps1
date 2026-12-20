param(
    [Parameter(Mandatory=$true)][string]$Source,
    [Parameter(Mandatory=$true)][string]$Output,
    [string]$EngineRoot = $env:MR_UE_ROOT,
    [string]$MountRoot = '../../../ManchesterRide/Content/Mods'
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'
if ([string]::IsNullOrWhiteSpace($EngineRoot)) { $EngineRoot = 'C:\Program Files\Epic Games\UE_5.5' }
$unrealPak = Join-Path $EngineRoot 'Engine\Binaries\Win64\UnrealPak.exe'
if (!(Test-Path -LiteralPath $unrealPak)) { throw "UnrealPak.exe not found: $unrealPak" }
$src = (Resolve-Path -LiteralPath $Source).Path
$out = [IO.Path]::GetFullPath($Output)
New-Item -ItemType Directory -Force -Path ([IO.Path]::GetDirectoryName($out)) | Out-Null

# UnrealPak accepts a response file.  Only the selected mod directory is packed;
# no executable code or files outside the source tree are included.
$files = Get-ChildItem -LiteralPath $src -Recurse -File | ForEach-Object {
    $rel = $_.FullName.Substring($src.Length).TrimStart('\').Replace('\','/')
    '"{0}" "{1}/{2}"' -f $_.FullName, $MountRoot.TrimEnd('/'), $rel
}
$rsp = Join-Path ([IO.Path]::GetTempPath()) ('mrmod-' + [guid]::NewGuid().ToString('N') + '.txt')
try {
    $files | Set-Content -LiteralPath $rsp -Encoding UTF8
    & $unrealPak $out (('-Create=' + $rsp)) '-compress'
    if ($LASTEXITCODE -ne 0) { throw "UnrealPak failed with exit code $LASTEXITCODE" }
    Write-Output "Built mod bundle: $out"
} finally {
    if (Test-Path -LiteralPath $rsp) { Remove-Item -LiteralPath $rsp -Force }
}
