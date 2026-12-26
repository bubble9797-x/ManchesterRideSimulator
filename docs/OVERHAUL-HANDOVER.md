## Start here

Local branch ride/offline-city-overhaul. Last external baseline a8318d6d, prior Claude snapshot 36958f19. This is a local development checkpoint. Production Build 14 and the public branch were left alone. Never publish this snapshot as Build 14. The original brief, earlier evidence and assets belong to the owner.

Extract the full ZIP to a NEW folder such as C:\MR. Open C:\MR\Ride in Claude Code. The changes are already included. Do not apply another patch. The portable export omits the engine, build outputs, live data, credentials and Git history. It blanks the Android file server token. Existing files in a modified project should be merged separately. The smaller changes ZIP only applies to a fresh copy of the exact 36958f19 export.

On Windows use UE 5.5.4, VS 2022 C++ Build Tools with MSVC 14.44.35207, a Windows SDK, Node 18+, Go 1.24+ and Git LFS. From Ride in PowerShell run

~~~powershell
.\Tests\SimTests\build_and_run.bat
node Tools/geo_pipeline/test_traffic.mjs Content/GeoData/routes.bin
node Tools/geo_pipeline/make_trams.mjs --check
# Optional browser with Edge WebView2 Runtime. First build fetches the pinned official SDK from NuGet.
pwsh -File Tools/browser/build.ps1 -Test
# Verify M: is free or points at this exact project before using build_editor.bat.
.\Tools\build_editor.bat
pwsh -File Tools/server/test_editor_relay.ps1
$qa = Join-Path $env:TEMP ('MRQA-' + [guid]::NewGuid())
$ue = 'C:\Program Files\Epic Games\UE_5.5'
& "$ue\Engine\Binaries\Win64\UnrealEditor-Cmd.exe" M:\ManchesterRide.uproject -game -NoMenu -MROfflineCheck -unattended -nosound -windowed -ResX=1280 -ResY=720 -benchmark -benchmarkseconds=32 -fps=30 "-UserDir=$qa" "-abslog=$qa.log"
Select-String -Path "$qa.log" -Pattern 'OfflineCheck (PASS|FAIL)|Error:|LogExit: Exiting'
~~~

Use a new test directory every run. The checks edit a temporary rider profile. Read TESTS.md before interpreting results. If M: is already used elsewhere, leave it alone and run UE Build.bat with the absolute project path from a short location. Quote "-CompilerVersion=14.44.35207" in PowerShell.

The full project includes all game assets. On another PC keep a clean copy or make a new local Git baseline with LFS before editing. Return a patch or changed files with paths, actual binary assets, test results and a list of deletions. Never send Saved, Intermediate, server accounts, tokens, or personal data. On the original checkout preserve the unrelated FileOpenOrder logs and untracked work folder.
