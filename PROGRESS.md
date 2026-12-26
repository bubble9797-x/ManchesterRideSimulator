# Build 9 development handoff

## Completed

- Inspected Build 6â€“8 history and previous packages. Build 9 is version 0.9.0 on ride/windows-update.
- Added 30 poses/variations, blends, vehicle restrictions, quick slots, wheel, saved preferences, local and relay scoring and reliable changes. See README and CHANGELOG.
- Reference notes for visual silhouettes only. The attached clip shows an e-moto side hang. TikTok short link could not be opened. Public references included [FMX](https://www.redbull.com/gb-en/fmx-trick-list-dictionary), [MTB](https://www.redbull.com/gb-en/syzmon-godziek-extension-man), [electric dirt bike](https://www.youtube.com/watch?v=HjUwK_FVsaY), [BMX](https://www.youtube.com/watch?v=v-dxQNxdMrU) and [scooter](https://www.youtube.com/watch?v=E4cQL8I8__8). No footage imported.

## Changed files

- Core/MRHUD, MRPlayerController, MRSaveGame and Input/MRInputConfig for controls, slots and scoring.
- Vehicles/MRStunts, MRStuntTests, MRRideVehicle, MRRiderBuilder and Sim/TrickTracker for motion and gesture transitions.
- Net/MRServerClient and MRVersion, Server/server.go, stunts.go, stunts_test.go, stunt_catalog.go for transport and scoring.
- Tests/SimTests/SimTests.cpp and Tools/server/linktest.cpp, test_windows_server.ps1. Regenerate Server/stunt_catalog.go from SimTests.exe stunt-catalog and gofmt after catalogue changes. Keep stylePoints and MRStunts::List IDs aligned.
- README, CHANGELOG, DISCORD_ANNOUNCEMENT, PROGRESS and updates/9.sha256.

## Verified

- UE 5.5.4 Windows Editor and Shipping compiled. Unreal automation ManchesterRide.Stunts.Catalogue passed 129,177 samples across 543 models and three heights at three blend weights. Max full-pose IK error at Superman hand and stand foot targets rounded to 0.000 cm. This tests solver targets, not visible mesh contact.
- 5,280 simulation checks passed. Go tests passed. Two standalone protocol peers saw selection, 135 points and cancel. Voice, movement, Drive By, account and key persistence, live notices and update fixture downloads passed.
- Two headless packaged clients joined one isolated server as 0.9.0. Reused cooked Windows content with refreshed Shipping executable. Installer passed SHA-256, trailer, 21,171 ZIP entry checks and byte comparison of embedded game binary. Windows relay ZIP created separately.

## Current work and deployment

Production binary and full data backup taken under local app data in MR-Backup-Before9. Source def02d88 pushed to ride/windows-update, draft PR #1. Hosted checksum verified. Windows production relay restarted and verified on loopback UDP 9010 with the explicit 16-player limit. Settings, server identity, accounts and permissions matched the backup before registering one disposable smoke account. Shipping 0.9.0 joined. Build 1 protocol client received all 486,331,300 bytes in 195 seconds with matching SHA-256. Installer extraction code ran in a fresh temp directory and the extracted game ran headless for 12 seconds. Playit agent running, off-site reachability untested. No release or merge. Discord draft prepared only.

## Remaining and known issues

Visual QA of all rider and camera combinations, physical controller testing, load/memory soak, public tunnel test and interactive installer wizard remain. No live menu animation previews. Session HUD shows leading score, not a ranked roster. Relay validates reported movement but cannot establish independently simulated physics. Scores are configured in source. Abrupt packet loss or transitions near landing may affect timing. Existing cooked map geometry can clip. No Discord publisher connected.


## Local audit after Build 12

- World/MRGeoWorld and MRRouter now filter invalid geometry, retain vertex colours, initialise normals, release place labels with cells, discard obsolete work and validate route ranges and costs.
- Core/MRPlayerController, Core/MRGameInstance and Net/MRServerClient cover wheel selection, input isolation, scoring, garage search, resolution and shadows, plus reconnect state and stale voice playback.
- Vehicles/MRRideVehicle uses a 30 Hz ring buffer and keeps relay position separate from replay playback. Sim/TrickTracker clears unfinished gestures on crashes and respawns. Tests/SimTests adds two regression checks.
- Win64 Shipping linked locally. All 5,282 simulation checks passed. Go tests and vet passed. Windows loopback clients passed state, voice, pose cancellation, persistence and update transfer with matching test SHA-256. Unreal Stunts.Catalogue passed for 543 models and 129,177 samples.
- Earlier hardware ride after the mesh fix logged both scrape and spark at 6 s and no bad triangles through 552 simulated seconds. It then stopped with DXGI_ERROR_DEVICE_RESET. Windows later reported RX 570 code 22. This run predates the final replay and preset edits.
- Remaining checks include hardware graphics stability, visual comparisons, manual wheel selection and two real clients during replay. No packaging, publishing or production changes in this pass.
- Final Editor build passed. Verified 75% Low and 50% Lowest in headless mode. Two D3D11 software runs asserted in QueuedThreadPoolWrapper at exit. After adding an editor-only standalone shader drain, a 16-second software run exited 0, with scrape and spark at 6 s, 15 Chaos bodies, 14 joints and no bad triangle warnings. This does not resolve the separate D3D12 reset. Cold shader caches may delay editor exit. Shipping linked before this editor-only change.


## 26 December 2026 | Local overhaul preview

Source 922dcb04. Win64 Shipping staged and launched with an isolated profile. Passed 5,305 simulation, 51 offline and nine relay checks. Changes span Source/ManchesterRide, Content, Tools, tests and docs. See docs/OVERHAUL.md for implementation, docs/OVERHAUL-TESTS.md for evidence and docs/OVERHAUL-NEXT.md for remaining work. Next test packaged phone and browser focus and native host isolation. Production unchanged.
