# Build 22, 30 December 2026

Smooth motorways, open bridges and canopies. Asked for by the owner: fix the bumps and the bridges, then release. Game source `27acf375`.
File and hash are in `HANDOVER.md`. It contains Builds 20 and 21, which were never released.

What was wrong:

- Bridge approaches in the map data start at up to 1 in 5. The game now works out a line of its own for motorways, at most 8% steep and rounded.
- Every petrol station roof, car port and canopy was a solid block since Build 19: a rule for buildings under bridges also caught them.
- Buildings were solid across car park ramps and other raised service roads that run into them.
- A square planted trees on paths that belong to the square next door, and paved over streets that go down into an underpass.
- A street of the next square that passes under a bridge was only half known here, so an approach could be a solid wall across it.

| Test, same places as for Build 21 | Build 21 | Build 22 |
|---|---|---|
| Motorways, four samples, 91 km | 147 places | 46 places, 1 of 40 cm or more (42 cm), 0 real holes |
| Raised ordinary roads, one twelfth of the county | 41 places | 17 places, 13 of them in one car park building in Sale |
| Underpasses, one twelfth | 18 places | 12 places |
| Kerbs, 72 rides and 12 times parked | pass | pass, longest a wheel hung 0.25 s |
| Motorway traffic at Worsley | 5 cars, check wants 6 | 5 of 5 checks, 6 cars, none touching |

**The three road checks still fail**, as they want no places at all. They also report 16 readings without a surface on the car park ramp at
53.42358,-2.32306, one in an underpass, and two at 53.58599,-2.15822 where the probe shows road.

| Test | Observed result |
|---|---|
| `Tools/Test-OfflineOverhaul.ps1` | All pass: 26,960 and 26,964 simulation checks, Heroes 23, Garage 13, City 8, Phone 82 rendered, relay 11 |
| Menu check, and the relay with `allow-player-teleport=false` | 44 pass, 11 pass |
| Go tests and vet | pass |
| Time to build the same 37 map squares | 109 s, 112 s before |
| M6 slip road bridge near North Ashton | 0 places in the way, 4 in Build 21 |
| Game unpacked from the installer | All 21,136 map cell sizes and the other map files match, responsive for 30 samples, exit 0, real profile unchanged |
| Two of those games on a throwaway relay 1.6.0 | Both joined free roam as 0.22.0 and left cleanly. No keys were pressed |
| Upgrade | Installers 4, 5, 6 and 9 to 21 each become Build 22 with matching files and player files kept |
| Relay 1.6.0 on a copy of the live data | Offers Build 22 to builds 1 to 21. Full download with the Build 3 protocol matched. All accounts kept |

Not tested: riding the motorways in the packaged game (the sweeps exist only in editor builds), the other 11 twelfths of raised roads and underpasses, frame times, the setup window itself, two PCs over the internet.

# Build 21 candidate, 30 December 2026, not released, replaced by Build 22

Motorways, kerbs and floating road parts. Reported by the owner: things blocking the motorway, floating roads and kerbs, and the bike floating at kerbs.
Game source `cd268478`. File and hash are in `HANDOVER.md`.

What was wrong:

- A road is built by one map square only. The square next door did not know it was there and put bridge ends, walls, lamp posts, trees and kerbs on it.
- Bridge approaches were solid walls down to the ground, also where a street passes under them, and had parapets across the lanes that join them.
- Carriageways and slip roads that run into each other lay at different heights. The lower one now rises to the higher one.
- The bike stayed level when one wheel lost the ground, so it hung over the edge until it was moved.

| Test | Observed result |
|---|---|
| Motorways, same two samples before and after (51 km, 52 squares) | Places with a step or obstacle: 558 before, 97 now. Of 40 cm and more: 218 before, 2 now. Without a road surface: 20 before, 0 now |
| Motorways, all four samples (91 km) | 147 places, 103 of them 10 to 14 cm. **The check still fails**, as it wants none |
| Kerbs, 72 rides and 12 times parked in Ancoats | All 4 checks pass. Longest a wheel hung: 0.25 s. Before: it stayed up for 2 to 4 s |
| Raised roads, one twelfth of the county | 41 places, 45 before. 16 readings without a surface, 13 before, all on one car park ramp at 53.42358,-2.32306 |
| Underpasses, one twelfth | 18 places, 18 before |
| Motorway traffic beside the M6 | 5 of 5. 14 cars at once, none touching. At Worsley and on the M56 only 5 cars were in sight, and the check wants 6 |
| Pictures at seven motorway places | looked at: no walls across lanes, no floating kerbs |
| `Tools/Test-OfflineOverhaul.ps1` | All pass: 26,960 and 26,964 simulation checks, Heroes 23, Garage 13, City 8, Phone 82 rendered, relay 11 |
| Menu check, and the relay with `allow-player-teleport=false` | 44 pass, 11 pass |
| Go tests and vet | pass |
| Game unpacked from the installer | All 21,136 map cell sizes and the other map files match, responsive for 30 samples, exit 0, real profile unchanged |
| Two of those games on a throwaway relay 1.6.0 | Both joined free roam as 0.21.0 and left cleanly. No keys were pressed |
| Upgrade | Installers 4, 5, 6 and 9 to 20 each become Build 21 with matching files and player files kept |
| Relay 1.6.0 on a copy of the live data | Offers Build 21 to builds 1 to 20. Full download with the Build 3 protocol matched. All 8 accounts kept |

Left: the slip road under the M6 at 53.50664,-2.66460 has a bridge about 1.5 m above one side of it. Embankments start with short steep ramps, which are felt as bumps at speed.
The check now accepts a road surface up to 1.9 m below the middle at the edge of a wide carriageway, as it reported 8 holes where there was road.

Not tested: riding the motorways in the packaged game (the sweeps exist only in editor builds), the other 11 twelfths of raised roads and underpasses, frame times, the setup window itself, the live server, two PCs over the internet.
# Build 20 candidate, 29 December 2026, not released

Multiplayer fast travel, the garage on both maps, real tram stops and platforms. Game source `af5c5e1a`. File and hash are in `HANDOVER.md`.

| Test | Observed result |
|---|---|
| `Tools/Test-OfflineOverhaul.ps1` | All pass: 26,808 and 26,812 simulation checks, Heroes 23, Garage 13, City 8, Phone 82 rendered, relay 11 |
| Relay with `allow-player-teleport=false` | 11 pass |
| Menu check | First run 42 of 44: up and down from the first row. Then 44 of 44 three times. The menu follows a moving mouse, which is the likely cause but was not proven |
| Go tests and vet, both transit scripts with `--check` | pass |
| Game unpacked from the installer | All 21,136 map cell sizes and the other map files match, responsive for 30 samples, exit 0, real profile unchanged |
| Two of those games on a throwaway relay 1.6.0 | Both joined free roam as 0.20.0 and left cleanly. No keys were pressed |
| Upgrade | Installers 4, 5, 6 and 9 to 19 each become Build 20 with matching files and player files kept |
| Relay 1.6.0 on a copy of the live data | Offers Build 20 to builds 1 to 19. Full download with the Build 3 protocol matched. All 8 accounts kept |

Not tested: fast travel inside the packaged game (the checks exist only in editor builds), the setup window itself, the live server, two PCs over the internet, frame times, installers 7 and 8 (not on this PC).

# Build 19, released 29 December 2026

Bridges and underpasses, motorway traffic, reconnecting, safer saves and relay 1.6.0. Game source `eb44f858`. Files and hashes are in `HANDOVER.md`.

| Test | Observed result |
|---|---|
| `Tools/Test-OfflineOverhaul.ps1` | All pass: 26,807 and 26,811 simulation checks, Heroes 23, Garage 13, City 8, Phone 82 rendered |
| Three game clients on a throwaway relay, same source before the version number | Friends 19, player servers 16, online fights 14, Drive By 13 and a full match 16, reconnecting 12 |
| Rides and traffic, same source before the version number | Motorway traffic 5. Chapel Street, Eccles Old Road and Store Street both ways 5 each |
| Map tests, Go tests and vet, Windows relay test | pass |
| Things in the way, `-MRSunkCheck` | does not pass: 23 places on 1,328 sunk roads; 13 on 529 raised roads in one twelfth of the county. See `HANDOVER.md` |
| Packaged game | All 21,147 map files identical, responsive for 30 samples, exit 0, real profile unchanged. Pictures at five places |
| Two packaged games on relay 1.6.0 | Joined Drive By through the menus. The relay was killed and started again 25 s later: both came back to the match by themselves. Then free roam and friends |
| Two Build 18 games on relay 1.6.0 | Joined free roam and Drive By. After the relay restarted they did not come back, as expected of Build 18 |
| Upgrade | Installers 4, 5, 6 and 9 to 18 each become Build 19 with matching files and player files kept |
| Relay 1.6.0 on a copy of the live data | Offers Build 19 to builds 1 to 18. Full download with the Build 3 protocol matched. All 8 accounts, identity and settings kept, and backed up at the start. Relay 1.5.0 reads the data afterwards |

Live checks after the release at 00:35:

| Check | Result |
|---|---|
| Checksum on `main` and `ride/windows-update` | both match the installer |
| Live relay | offers Build 19 to builds 1 to 18; full Build 3 protocol download matched |
| Public Playit address, from the hosting PC | right offer for builds 3 to 6 and 9 to 18 |
| Accounts, identity, operators, bans, whitelist, settings | unchanged, 8 accounts. First daily backup made. About 4 seconds of downtime |

Not tested: two PCs over the internet, a physical controller, sound by ear, a signed-in rider on the live server, installers 7 and 8 (not on this PC).
# Build 18, released 28 December 2026

Drive By between riders. Game source `d943cee6`. Files and hashes are in `HANDOVER.md`.

| Test | Observed result |
|---|---|
| `Tools/Test-OfflineOverhaul.ps1` | All pass: 26,800 and 26,804 simulation checks, Heroes 23, Garage 13, City 8, Phone 82 rendered. Run just before the last small change; Phone was repeated after it |
| Three game clients on a throwaway relay | Drive By 13 on the final source. Full match to ten and into the next one 16, player servers 16, online fights 14, friends 19, just before the last small change |
| Menu check | 44 pass |
| Go tests and vet, Windows relay test | pass |
| Packaged game | Map cells and files matched, responsive for 30 samples, exit 0, real profile unchanged |
| Upgrade | Installers 4, 5, 6 and 9 to 17 each become Build 18 with matching files and player files kept |
| Relay 1.5.0 on a copy of the live data | Offers Build 18 to builds 1 to 17. Full download with the Build 3 protocol matched. All 8 accounts, identity and settings kept; adds only `game-modes`. Relay 1.4.0 reads the data afterwards |
| Two packaged games on relay 1.5.0 | Joined Drive By through the menus, went back to free roam, then became friends |

The packaged game and the relay rehearsal failed once while both upgrade runs were using the disk, and passed when run alone.

Live checks after the release at 15:09:

| Check | Result |
|---|---|
| Checksum on `main` and `ride/windows-update` | both match the installer |
| Live relay | offers Build 18 to builds 1 to 17; full Build 3 protocol download matched |
| Public Playit address, from the hosting PC | right offer for builds 3, 4, 5, 6, 9, 15, 16 and 17 |
| Accounts, identity, operators, bans, whitelist | unchanged, 8 accounts. Existing settings kept, `game-modes=true` added. About 4 seconds of downtime |

Not tested: Drive By over a real internet connection or at speed between people, a physical controller, sound by ear, a signed-in rider on the live server, installers 7 and 8 (not on this PC).
# Build 17, released 28 December 2026

Game source `fdb59c73`, which contains the released Build 16. Files and hashes are in `HANDOVER.md`.

| Test | Observed result |
|---|---|
| `Tools/Test-OfflineOverhaul.ps1` | All pass: 26,787 and 26,791 simulation checks, Heroes 23, Garage 13, City 8, Phone 82 rendered |
| Three game clients on a throwaway relay | Player servers 16, online fights 14, friends 19 |
| Packaged game | Cell names and sizes matched, responsive for 30 samples, exit 0, real profile unchanged |
| Upgrade | Installers 4, 5, 6 and 9 to 16 each become Build 17 with matching files and player files kept |
| Relay 1.4.0 on a copy of the live data | Offers Build 17 to builds 1 to 16. Full download with the Build 3 protocol matched. Accounts, identity and existing settings kept. Relay 1.3.0 reads the data afterwards |
| Phone browser | `-MRWebCheck` 5, and a picture of the real browser on the phone over the game. Run before the merge |

Live checks after the release at 10:23:

| Check | Result |
|---|---|
| Checksum on `main` and `ride/windows-update` | both match the installer |
| Live relay | offers Build 17 to builds 1 to 16; full Build 3 protocol download matched |
| Public Playit address, from the hosting PC | right offer for builds 3, 4, 9, 15 and 16 |
| Accounts, identity, operators, bans, whitelist | unchanged, 8 accounts. Existing settings kept, two added. About 3 seconds of downtime |

Not tested: a signed-in rider on the live server, the historical Build 3 game itself, a physical controller, sound by ear, two PCs over the internet, installers 7 and 8 (not on this PC).

# Build 16, released 27 December 2026

Rider Down and solo Run Over shipped to the Windows updater. See [HANDOVER.md](HANDOVER.md) for the exact installer, source, backup and rollback. The next changed installer needs Build 17 or higher.

| Test | Observed result |
|---|---|
| UE 5.5.4 | Shipping compiled. Editor captures covered live falls, automatic recovery, enlarged prompts with reduced motion, simulated respawn and solo retry. |
| Packaged game | Signed in to an isolated 1.3.0 relay. The initial benchmark run timed out. A normal headless run stayed connected until test shutdown after 45 seconds. |
| Installer payload comparison | Hashed each of 21,182 files in each archive. Only the Shipping executable differed, and its SHA-256 matched the compiled file. |
| Map and browser | 21,136 cell names and sizes matched. Other map and browser file hashes matched after verifying three JSON files against their Git blobs with original line endings. |
| Windows installer | 21,185 files on fresh extraction. A temporary Build 15 installation upgraded with matching game files, preserved test save, mod and notes, and zero obsolete files. |
| Publisher | Both public checksum URLs matched the exact installer. The live disk copy also matched. |
| Production | Local offers for build numbers 1 through 15 matched. The full Build 3 protocol download matched SHA-256. Playit returned the right offer for 3 and 15 from the host. |
| Server state | Six server account, settings and identity files matched the backup after activation. The process stayed running. |

The protocol checks do not run a historical Build 3 installation. No external connection, signed-in production user, physical controller or rendered Shipping session was tested for this release. The hosting PC has a history of Wi-Fi interruptions while rendering, so the packaged session ran with graphics disabled.

# Build 15, released 27 December 2026

Branch `ride/menus-friends`, draft pull request 3, game source `4338c3a7`. Live since 21:14 on 27 December.
Exact files, release steps and rollback are in `HANDOVER.md`.

## What was tested

| Test | Result |
|---|---|
| Simulation, guard off / on | 5,531 / 5,535 checks, 0 failures |
| Damage, stunts, street, city, phone | 1, 1, 1, 8 and 77 pass |
| Go tests and vet | pass |
| Menus with simulated keys, controller buttons and mouse | 45 checks pass |
| Pictures of every menu page at 1080p | 34 pages, viewed. Map also viewed at 3440 x 1440 |
| Relay session in Unreal; native host and join | 9 checks pass; pass |
| Protocol clients: login, stunts, voice, update transfer | pass |
| Friends with three editor clients | 19 checks pass, including privacy seen by a stranger |
| Friends with two packaged Shipping clients | request sent and accepted through the menus, stored by the relay |
| Packaged game: map files, launch, real profile untouched | pass |
| Offers to builds 1 to 14 by the new relay | pass, right size and SHA-256 |
| Full download with the Build 3 protocol | pass, SHA-256 matches |
| Real upgrades from installers 4, 5, 6, 9 to 14 | every game file matches a fresh install, player files kept |
| Relay swap and rollback on a copy of live data | all 8 accounts kept both ways |

The upgrade test runs the installer's own update code on temporary copies (`Tools/installer/test_upgrade.ps1`).
The real installer was also run silently into a temporary folder. Two copies of that installed game became friends on a
throwaway relay, and the uninstaller then removed everything. Medium at 1080p in Piccadilly averages 58.4 fps, the same as before.

## Release

| Check on the live service | Result |
|---|---|
| Checksum records on `main` and `ride/windows-update` | both match the installer |
| Live relay offers to builds 1 to 14; full Build 3 protocol download | pass |
| Offers to builds 3 and 14 through the public Playit address | pass |
| Packaged Build 15 game, graphics off, at its built-in public address | server answers in about half a second, 4 of 4 |
| Accounts, server identity, settings, operators | unchanged, 8 accounts |

Build 15 first went live at 21:00 and was withdrawn at 21:08, because the packaged game got no replies through Playit.
Build 14 did the same. While either game renders on the hosting PC, that PC loses its internet connection: pings to
other sites fail too, and return when the game closes. Loopback keeps working and the CPU is about 25% busy.
The PC uses a USB Wi-Fi adapter. The same files went back live at 21:14. Nobody was connected at any point.

## Not tested

- A signed-in rider on the live server with Build 15. No test account was made there
- A physical controller, and sound by ear
- The game from the Build 3 installer: that file is not on this PC. Only its protocol was tested
- Playit from another internet connection
- Friends with more than three riders

## Earlier notes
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

### Packaged browser companion check

Used the existing 922dcb04 Shipping stage with disposable user directories. No source changes or rebuild. The harness started RideBrowser.exe with the game's window handle and process ID, the same arguments MRPhone::OpenBrowser passes. It did not go through the in-game phone.

- Passed: companion self-test from the stage, rejection of a mismatched process ID, three opens owned by and centred on the game window, focus taken on open, focus returned to the game after two closes, and the companion exiting when the game closed. Game exit code 0. Owner save hash unchanged.
- Not tested: opening the phone with P, the Web menu click, typing and key leakage, the Return button, the system-browser fallback, controller use, display scaling other than 100%, and other window sizes. These need desktop input.
- Launching with -windowed -ResX=1280 -ResY=720 on a new profile gave a 1920x1080 window. GameUserSettings.ini recorded 1280x720 with FullscreenMode=1 (borderless). Cause not investigated. Confirm the real window size before any benchmark.
- Without -unattended, the packaged game stops at an Unreal warning that AMD driver 22.20.27.09 has known D3D12 issues (24.3.1 or later recommended).
- The companion ignores -UserDir and always stores its profile in LocalAppData/ManchesterRide/Browser.

### Overhaul phase 1: baseline

Before any source change: 5,305 simulation checks, test_traffic.mjs, make_trams.mjs --check, test_geo.mjs, Go vet and Go tests (cached result) passed. Tests/SimTests/build_and_run.bat failed where NoDefaultCurrentDirectoryInExePath is set, so it now runs .\SimTests.exe.

### Overhaul phase 2, part 1: signals, crossings and traffic

Status: implemented with stated limitation. Phase 2 as a whole is not finished.

- Data: Tools/geo_pipeline/make_signals.mjs writes Content/GeoData/signals.bin. 6,628 stop lines, 2,765 junctions (1,132 two-phase), 13,589 crossings (5,759 controlled).
- Code: Sim/SignalPlan.h (timing and the stop decision), World/MRSignals (loader), World/MRGeoWorld (posts, lit lenses, stop lines, studs), World/MRCityPool (cars, pedestrians), Tools/city_material.py (M_MRCity).
- Faults found by testing and fixed: cars braked too weakly for the planned stop; amber decisions reversed part-way through braking; short roads hid a red light; distant cars re-checked too rarely and could skip the braking window; cars could appear at speed in front of a red light. Traffic, pedestrians and trams were drawn nearly black in the editor build because the engine shape material ignores colours when instanced.
- Test: UnrealEditor-Cmd ManchesterRide.uproject -game -NoMenu -MRCityCheck -nullrhi -benchmark -benchmarkseconds=131 -fps=20 -StartLatLon=lat,lon -UserDir=(disposable). Use a start point with stop lines within 185 m. Add -MRCityShot and -ViewCam for pictures.
- Final build, four central locations: 28 of 28 checks passed. 203 stops at red, 172 passes on green, 0 red lights run, 118 pedestrian crossings, 0 against a green light. Traffic is random, so this is a sample, not proof.
- Regression: 5,327 simulation, 51 offline and 9 local relay checks, test_signals, test_traffic, test_geo and the tram check passed. Owner save hash unchanged.
- Seen in screenshots at two junctions: red and green lenses, stop line, crossing studs, vehicle colours. Night, rain and other districts not viewed.
- Limits: phases, timings and junction grouping are inferred, not real Manchester timings. A crossing without a signal nearby is drawn as a zebra, because the map data here has no crossing type. No red or green man lamps. Some posts are left out where there is no room (20 in one two-location run). At busy junctions up to 21 of 24 cars were held at once. Pedestrians still jump between pavements at road junctions.
- Not done: Shipping build, frame time measurement, and any check in a packaged game.

### Overhaul phase 2, part 2: signs and nameplates

Status: implemented with stated limitation.

- Data: Tools/geo_pipeline/make_signs.mjs writes Content/GeoData/signs.bin (109,083 signs: 83,976 nameplates, 12,347 speed limit, 8,515 no entry, 4,245 give way). Two runs gave identical files.
- Code: World/MRSigns (loader), World/MRGeoWorld (posts, plates, give-way markings, a pool of up to 32 text components near the camera).
- Checks on the final build: 32 of 32 city checks at four locations, 51 offline, 9 local relay, 5,327 simulation, and the signs, signals, traffic, geo and tram data tests. Owner save hash unchanged.
- Seen in screenshots: one of each sign type with lettering, and give-way lines and triangle. Lettering was changed afterwards to follow the camera instead of the bike. That change passed the checks but was not viewed in the free camera.
- Limits: names, limits, one-way streets and give-way points come from OSM, but exact sign positions are worked out from the junctions. 1,026 of 4,641 tagged give-way points were skipped because the road that gives way was unclear. No warning, direction, parking or bus signs. Signs can hide each other at tight corners. No frame time measurement.
- No data for bus lanes, box junctions or tram platforms in the shipped cells. Raw OSM data is not in this checkout, so these need a new download or invented placement.
- Older fault found, not fixed: make_routes.mjs drops roads that loop back to their own junction (for example Bollin Square), so the sat-nav and traffic never use them. Fixing it means rebuilding routes.bin, signals.bin and signs.bin together.

### Overhaul phase 2, part 3 — 27 December 2026

- Fixed the above loop loss in Tools/geo_pipeline/make_routes.mjs. Rebuilt Content/GeoData/routes.bin and signals.bin. Regenerated signs.bin matched the original SHA-256. Candidate inputs are supported in make_signals, make_signs and test_signs (see pipeline README).
- test_loops failed against b83b12c7 as expected, then verified the full Bollin Square shape, 674 loops (140 directed), and identical bytes for all original nodes, points, edges and deck records. Graph now contains 406,814 edges. test_traffic, test_geo, make_trams --check, test_signals and test_signs passed. Tightened sign tolerance to zero unmatched signs.
- UE 5.5 editor game, existing binary, isolated UserDir, null RHI. First invocation split coordinates and logged an Entry load error. Repeat with "-StartLatLon=53.48099,-2.2370" and the part 1 flags passed 8/8, exit 0 (Saved/loop-piccadilly.log). No manual loop navigation, rendered or Shipping test this pass.
- Added pbf_to_tiles.mjs --transport. Download resumed after timeout. Saved/greater-manchester-latest.osm.pbf parsed to Saved/transport.geojson, 754 unique IDs with finite coordinates. 206 platform polygons, 2 platform lines, 208 stop nodes, 338 bus candidates, no matching box junctions. Local scratch only. Verify upstream checksum before using in shipped content.
- Next: project platform features via geo.mjs, match only those near the pilot tracks, and inspect alignment before rendering. Check bus tags for lane direction and exclusions. No production changes.

### Overhaul phase 2, part 4 — transport, 27 December 2026

- Implemented with limitations. Verified Geofabrik source MD5 4f63699f98844d347320b497a5672ec2. Tools/geo_pipeline/make_transit.mjs generates Content/GeoData/transit.json for MRGeoWorld. Four pilot platforms, 147 cm minimum sampled track clearance, and 275 cell matches on 184 explicitly sided bus lane ways. No changes to the source cells.
- make_trams.mjs and tram_routes.json now supply two stops each way. Sim/TramSchedule.h and World/MRTramRoute.cpp retain single-stop support. First rendered regression failed Piccadilly visibility (50/51). Corrected startup phase in World/MRCityPool.cpp. Kept the original test.
- Tools/build_editor.bat passed UE 5.5.4 Development. Tests/SimTests/build_and_run.bat 5,330 passed including three new tests in SimTests.cpp. Both generators passed --check. Final -MROfflineCheck rendered 51/51 (Saved/transit-retest.log), -MRCityCheck null RHI at 53.48099,-2.2370 8/8 (Saved/transit-postfix.log), both exit 0 with separate disposable UserDir. Inspected overhead City12 captures at Piccadilly and Chinatown before the timing correction.
- Remaining city work includes bus lane routing and lettering, platform passenger behaviour, ramp access and physical collision verification, junction boxes, expanded tram coverage, pedestrian transitions, landmark and district detail. No packaged build, live multiplayer test, deployment or push this pass. Subsequent master phases remain open per docs/OVERHAUL-NEXT.md.

### Lane routing and rider service, 27 December 2026

- 70836d7f updates make_transit.mjs, transit.json, TrafficRules, MRCityPool and SimTests. Imported 471 lane reservations, filtered spawns and routing and adjusted pedestrian turns. 5,336 simulation checks and 8 city checks passed. The graph test counted 406,814 edges.
- bba8e017 updates MRLocalSystems, MRSaveGame, RideCondition, MRRideVehicle, MRHUD and MRServiceStops. Five recovery regions, independent jacket cleaning, four mapped service areas and a walking speed correction. See docs/SERVICE.md and docs/SERVICE-TESTS.md. Editor tests passed twice at 57/57. Server go test -count=1 ./... passed.
- Win64 Shipping compiled and BuildCookRun archived to Saved/ServiceQA/Windows. Verified 21,136 cell names and sizes, SHA-256 for 8 other geographic files and 6 browser files, and staged vs archived shipping executable. First launch harness counted an earlier window and failed to close the eventual game window. Closed that test process via its main window. Updated Tools/Test-StagedCity.ps1 to skip the splash and wait for the game title.
- Source branch pushed and draft PR #2 opened against ride/windows-update. No production deployment, release, updater changes or merge. Check the packaged garage interaction and actual traffic clearance, complete remaining work in docs/OVERHAUL-NEXT.md, then test the new client and server together before rollout.
- Diagnosed the earlier window as the RX 570 driver warning. No driver changes made. The archive passed 30 consecutive responsive game window samples, exit 0 and unchanged profile hash after dismissing the warning. Repeated successfully with -unattended in the harness. All five staged Pak and IoStore file hashes matched the archive. Normal interactive launches may still show the driver warning.

### 27 December 2026 | Drive By, living city and measurements

- Drive By rebuilt as an isolated mode with its own rules, input, save and trainer rows. Sim/PlayMode.h decides what each mode allows.
- Radio stations, storms, stamina, box junctions, street-level building kits, loose bike parts, injury posture and pedestrian reactions added.
- First measured frame times: docs/PERFORMANCE.md. Street detail was slimmed after its first version cost 650 MB in dense terraces.
- The native host and client test passes for the first time after its join address was corrected.
- Requirement by requirement state: MASTER_CHECKLIST.md. Known issues and next steps: docs/OVERHAUL-NEXT.md.

### 29 December 2026 | Multiplayer fast travel and the garage on the map

- Implemented and verified in the editor build. Online, the game finds a clear road, sends the relay's own `/tp <lat> <lon>`, and moves only when the relay answers. The relay's setting and match rules decide, so relay 1.6.0 works unchanged. Hosted native sessions travel directly and refuse during a competition. That native path was compiled, not run.
- Final checks: relay 11 of 11 with teleports on, 11 of 11 with `allow-player-teleport=false` (`Tools/server/test_editor_relay.ps1 -NoTravel`), offline 82 of 82, menus 44 of 44, garage 13 of 13, 26,812 simulation checks, Go tests. Owner save hash unchanged.
- The first map tag covered the city centre and broke clicking there; the menu check caught it. The tag now stands above its spot.
- Not done: packaged build, live relay, two riders travelling together.

### 29 December 2026 | Real tram stops and platforms

- Status: implemented with stated limitation. Geofabrik extract of the owner's approved download, 50.1 MB, MD5 f1bfc6e412244203df30f7e398c5c8f1 matches the published one. Kept in Tools/geo_pipeline/data/pbf (not in Git).
- transit.json: 152 platforms (was 4, those four are byte-identical), 208 tram stops, bus lanes and reservations unchanged. tram_lines.json: 180 stops at mapped places instead of one every 900 m; tracks unchanged. 140 platforms have a tram stop within 40 m of their middle. Both scripts pass --check.
- Left out: 33 platforms beside a bridge or tunnel, 12 too far from a line, 8 too tight, 1 under a road. 29 mapped stops are not on one of the 23 lines.
- Waiting passengers no longer stand through a low station roof (seen at Victoria, fixed and seen again).
- Checks: city 31 of 32 at four places. "pedestrians use crossings" fails at 53.40466,-2.33856, a suburb with two signal heads, and fails the same with the old tram data. Offline 82 of 82. Pictures of Weaste and Victoria. Owner save hash unchanged.
- Not done: packaged build, frame times.
