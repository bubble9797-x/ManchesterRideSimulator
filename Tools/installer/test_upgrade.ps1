# Unpacks older installers into a temporary folder and updates each with the update code inside the new installer.
# It never starts the game and writes nothing to the registry, the desktop or a real installation.
# Needs about 6 GB free. Windows PowerShell 5.1, because the installer is a .NET Framework program.
[CmdletBinding()]
param([Parameter(Mandatory)][string]$Installer,[string[]]$Older=@(),[string]$Keep)
$ErrorActionPreference='Stop'
$Installer=(Resolve-Path -LiteralPath $Installer).Path
if(Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Uninstall\ManchesterRide' -ErrorAction SilentlyContinue){
    throw 'The game is installed on this PC. The update code would change its version entry, so run this on another account.'
}
$assembly=[Reflection.Assembly]::LoadFrom($Installer)
$any=[Reflection.BindingFlags]'Public,NonPublic,Static,Instance'
$jobType=$assembly.GetType('InstallJob')
function Get-Payload([string]$Path){
    $arguments=[object[]]@($Path,[long]0,[long]0)
    if(!$assembly.GetType('Payload').GetMethod('Find',$any).Invoke($null,$arguments)){throw "No payload in $Path"}
    @{Path=$Path;Offset=$arguments[1];Length=$arguments[2];Build=$assembly.GetType('Payload').GetField('Build',$any).GetValue($null)}
}
function Invoke-Job($Payload,[string]$Dir,[switch]$Update){
    New-Item -ItemType Directory -Force $Dir | Out-Null
    $job=[Activator]::CreateInstance($jobType,$true)
    foreach($pair in @{Self=$Payload.Path;Dir=$Dir;Offset=$Payload.Offset;Length=$Payload.Length;Updating=[bool]$Update}.GetEnumerator()){
        $jobType.GetField($pair.Key,$any).SetValue($job,$pair.Value)
    }
    $name=if($Update){'Run'}else{'Extract'}
    $null=$jobType.GetMethod($name,$any).Invoke($job,[object[]]@($null))
}
function Get-Hashes([string]$Dir){
    $map=@{}
    foreach($file in [IO.Directory]::EnumerateFiles($Dir,'*','AllDirectories')){
        $sha=[Security.Cryptography.SHA256]::Create(); $stream=[IO.File]::OpenRead($file)
        try{$map[$file.Substring($Dir.Length+1)]=[BitConverter]::ToString($sha.ComputeHash($stream))}finally{$stream.Dispose();$sha.Dispose()}
    }
    $map
}
$work=(New-Item -ItemType Directory "$env:TEMP\MRQA-Upgrade-$([guid]::NewGuid().ToString('N'))").FullName
$new=Get-Payload $Installer
try{
    $fresh="$work\fresh"
    Invoke-Job $new $fresh
    $want=Get-Hashes $fresh
    Write-Host "PASS fresh Build $($new.Build): $($want.Count) files"
    if($Keep){ if(Test-Path $Keep){throw "$Keep already exists"}; Copy-Item $fresh $Keep -Recurse }
    foreach($path in $Older){
        $old=Get-Payload (Resolve-Path -LiteralPath $path).Path
        $dir="$work\old$($old.Build)"
        Invoke-Job $old $dir
        # Things a player may have in the folder. The update must leave them alone.
        $player=@{'ManchesterRide\Saved\SaveGames\Profile.sav'='profile';'ManchesterRide\Mods\mine.pak'='mod';'notes.txt'='notes'}
        foreach($entry in $player.GetEnumerator()){
            New-Item -ItemType Directory -Force (Split-Path "$dir\$($entry.Key)") | Out-Null
            [IO.File]::WriteAllText("$dir\$($entry.Key)",$entry.Value)
        }
        Invoke-Job $new $dir -Update
        $got=Get-Hashes $dir
        $wrong=@($want.Keys | Where-Object {$_ -ne 'mr_install.txt' -and $got[$_] -ne $want[$_]})
        if($wrong.Count){throw "Build $($old.Build): $($wrong.Count) files differ after the update, first $($wrong[0])"}
        foreach($entry in $player.GetEnumerator()){
            if([IO.File]::ReadAllText("$dir\$($entry.Key)") -ne $entry.Value){throw "Build $($old.Build): $($entry.Key) was changed"}
        }
        if(Get-ChildItem $dir -Force -Filter '.mr-update-*'){throw "Build $($old.Build): work folder left behind"}
        $extra=@($got.Keys | Where-Object {!$want.ContainsKey($_) -and !$player.ContainsKey($_)})
        $containers=@($extra | Where-Object {$_ -match '\.(pak|ucas|utoc|sig)$'})
        if($containers.Count){throw "Build $($old.Build): old game data would still load: $($containers -join ', ')"}
        Write-Host "PASS Build $($old.Build) to $($new.Build): all files match, player files kept, $($extra.Count) unused old files left$(if($extra.Count){" ($(($extra | Select-Object -First 3) -join ', '))"})"
        Remove-Item -LiteralPath $dir -Recurse -Force
    }
}finally{ if((Split-Path $work -Leaf) -like 'MRQA-Upgrade-*'){Remove-Item -LiteralPath $work -Recurse -Force} }
