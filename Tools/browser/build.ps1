param([string]$Package,[switch]$Test)
$ErrorActionPreference='Stop'
$root=(Resolve-Path "$PSScriptRoot\..\..").Path
$dir=Join-Path $root 'Binaries\Win64\MRWeb'
New-Item -ItemType Directory -Force $dir | Out-Null
$version='1.0.3537.50'
if(!$Package) {
    $Package=Join-Path $root "Intermediate\webview2-$version.nupkg"
    New-Item -ItemType Directory -Path "$root\Intermediate" -Force |Out-Null
    if(!(Test-Path $Package)){
        Invoke-WebRequest "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$version/microsoft.web.webview2.$version.nupkg" -OutFile $Package
    }
}
if((Get-FileHash -LiteralPath $Package -Algorithm SHA256).Hash -ne '5EA526BBD728ADDA0DA4D31219267E96460494A427E4894C4E09D9F320F4B9AA'){throw 'WebView2 package digest mismatch'}
Add-Type -AssemblyName System.IO.Compression.FileSystem
$archive=[IO.Compression.ZipFile]::OpenRead((Resolve-Path $Package))
try {
    foreach($name in @('lib/net462/Microsoft.Web.WebView2.Core.dll','lib/net462/Microsoft.Web.WebView2.WinForms.dll','runtimes/win-x64/native/WebView2Loader.dll','LICENSE.txt','NOTICE.txt')){
        $entry=$archive.GetEntry($name)
        [IO.Compression.ZipFileExtensions]::ExtractToFile($entry,(Join-Path $dir $entry.Name),$true)
    }
} finally {$archive.Dispose()}
$exe=Join-Path $dir 'RideBrowser.exe'
& "$env:windir\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /target:winexe /platform:x64 /optimize+ "/out:$exe" "/reference:$dir\Microsoft.Web.WebView2.Core.dll" "/reference:$dir\Microsoft.Web.WebView2.WinForms.dll" /reference:System.Windows.Forms.dll /reference:System.Drawing.dll "$PSScriptRoot\RideBrowser.cs"
if($LASTEXITCODE){throw 'WebView2 helper failed to compile'}
if($Test) {
    $sandbox=Join-Path $env:TEMP ('MCRWeb-'+[guid]::NewGuid().ToString('N'))
    New-Item -ItemType Directory -Path $sandbox|Out-Null
    $process=Start-Process -FilePath $exe -WorkingDirectory $sandbox -ArgumentList '--self-test' -PassThru -WindowStyle Hidden
    if(!$process.WaitForExit(35000)){throw 'Browser test timed out'}
    Get-Content "$sandbox\test.txt"
    if($process.ExitCode -ne 0){throw 'Browser test failed'}
}
