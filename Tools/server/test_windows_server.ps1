param([int]$Port=19071)
$ErrorActionPreference="Stop"
# Use only disposable accounts on an isolated loopback relay. No installer is run.
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$testRoot = Join-Path $root 'Saved\Server\test'
New-Item -ItemType Directory -Force $testRoot | Out-Null
$dir=Join-Path $testRoot ("win-test-"+[guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory $dir | Out-Null
$exe=(Resolve-Path "$root\Saved\Server\windows\ManchesterServer.exe").Path
$client=(Resolve-Path "$testRoot\linktest.exe").Path
$pw=[guid]::NewGuid().ToString('N')
function New-TestProgram($file,$arguments){
 $p=[Diagnostics.Process]::new()
 $p.StartInfo.FileName=$file
 $p.StartInfo.WorkingDirectory=$dir
 $p.StartInfo.Arguments=$arguments
 $p.StartInfo.UseShellExecute=$false
 $p.StartInfo.CreateNoWindow=$true
 $p.StartInfo.RedirectStandardInput=$true
 $p.StartInfo.RedirectStandardOutput=$true
 $p.StartInfo.EnvironmentVariables["LOCALAPPDATA"]=$dir
 $null=$p.Start()
 return $p
}
function Start-TestRelay {
 $script:srv=New-TestProgram $exe "-port $Port"
 Start-Sleep -Milliseconds 900
 if($srv.HasExited){throw $srv.StandardOutput.ReadToEnd()}
 $script:data=Join-Path $dir "ManchesterRideServer"
 if(!(Select-String '^server-ip=127\.0\.0\.1$' "$data/server.properties" -Quiet)){throw 'wrong address'}
}
function Stop-TestRelay {
 if($srv -and !$srv.HasExited){$srv.StandardInput.WriteLine('stop'); if(!$srv.WaitForExit(7500)){throw 'timeout'}}
 if($srv.ExitCode -ne 0){throw 'unclean shutdown'}
}
function Read-TestClient($clientProcess){
 if(!$clientProcess.WaitForExit(16000)){throw 'timeout'}
 $msg=$clientProcess.StandardOutput.ReadToEnd()
 $msg -split "`n" | Where-Object {$_ -match 'done:|^login result|^downloaded|^FAILED:'} | ForEach-Object {Write-Host $_}
 if($clientProcess.ExitCode){throw "failed client $($clientProcess.ExitCode)"}
 return $msg
}
try {
 Start-TestRelay
 $one=New-TestProgram $client "127.0.0.1 $Port RiderOne $pw register 4"
 $two=New-TestProgram $client "127.0.0.1 $Port RiderTwo $pw register 4"
 foreach($c in $one,$two){
  $msg=Read-TestClient $c
  if($msg -notmatch 'got [1-9][0-9]* ride states, [1-9][0-9]* voice packets'){throw 'missing ride or voice packets'}
 }
 $peer=New-TestProgram $client "127.0.0.1 $Port RiderTwo $pw login 7 --drive-peer"
 Start-Sleep -Milliseconds 900
 $tagger=New-TestProgram $client "127.0.0.1 $Port RiderOne $pw login 4 --drive-tag"
 if((Read-TestClient $tagger) -notmatch 'joined=1 tag=1' -or (Read-TestClient $peer) -notmatch 'joined=1 tag=1 focus=1'){throw 'drive by exchange failed'}
 "PASS Drive By opt-in, pose and confirmed tag"
 $a=New-TestProgram $client "127.0.0.1 $Port StyleOne $pw register 5 --style"
 $b=New-TestProgram $client "127.0.0.1 $Port StyleTwo $pw register 5 --style"
 foreach($peer in $a,$b){$null=Read-TestClient $peer}
 "PASS two peers see Superman, 135 relay points and cancellation"
 $identity=(Get-FileHash "$data/server-identity.key").Hash
 $srv.StandardInput.WriteLine('op RiderOne')
 Start-Sleep -Milliseconds 350
 Stop-TestRelay
 Start-TestRelay
 if((Get-FileHash "$data/server-identity.key").Hash -ne $identity){throw 'identity changed'}
 $msg=Read-TestClient (New-TestProgram $client "127.0.0.1 $Port RiderOne $pw login 1 /status")
 if($msg -notmatch 'name RiderOne op 1'){throw 'operator persistence failed'}
 "PASS account login and operator and server key persistence"
 $live=New-TestProgram $client "127.0.0.1 $Port RiderOne $pw login 10 --wait-for-update"
 Start-Sleep -Milliseconds 1400
 # Generate a non-executable in-memory fixture with a valid update trailer.
 $bytes = New-Object byte[] 316141
 $tail = $bytes.Length - 88
 [Text.Encoding]::ASCII.GetBytes('MRVER001').CopyTo($bytes,$tail)
 [BitConverter]::GetBytes([uint32]3).CopyTo($bytes,$tail+8)
 [Text.Encoding]::ASCII.GetBytes('0.3.0').CopyTo($bytes,$tail+12)
 [Text.Encoding]::ASCII.GetBytes('MRPAYLD2').CopyTo($bytes,$tail+64)
 [BitConverter]::GetBytes([uint64]1024).CopyTo($bytes,$tail+72)
 [BitConverter]::GetBytes([uint64]($tail-1024)).CopyTo($bytes,$tail+80)
 [IO.File]::WriteAllBytes("$data/updates/Test.exe",$bytes)
 $srv.StandardInput.WriteLine('update push')
 Start-Sleep -Milliseconds 700
 $msg=Read-TestClient $live
 if($msg -notmatch 'requesting /getupdate' -or $msg -notmatch 'sha256 MATCHES'){throw 'live transfer failed'}
 'PASS live update notice and /getupdate without disconnect'
 $msg=Read-TestClient (New-TestProgram $client "127.0.0.1 $Port RiderTwo $pw login 8")
 if($msg -notmatch 'sha256 MATCHES'){throw 'bad update'}
 "PASS update transfer from server console to game protocol client"
} finally {Stop-TestRelay}
