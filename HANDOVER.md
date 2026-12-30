# Handover

Updated 30 December 2026. Branch `ride/menus-friends`, draft pull request 3.

## Build 22

Version 22 / 0.22.0. Builds 20 and 21 plus smooth motorways, open bridges and canopies. Relay 1.6.0 is unchanged, so only the installer is
offered. The owner approved the release on 30 December 2026. Use Build 23 or later for any changed installer.

State: its checksum is public on `main` and `ride/windows-update`, and the installer is in the live `updates` folder. The running relay offers
Build 19 until someone types `update push` in its window, or `/update push` in the game as an operator. The live data from before the release
is in `MR-Backup-Before22` beside the checkout. To go back: `update off`, then move the Build 22 installer out of `updates`.

Frozen in `Saved/Deploy22` (not in Git), built from `27acf375`. Do not rebuild it:

- `ManchesterRide-Setup-22.exe`, 491,677,960 bytes, SHA-256 `370CF57CA3F719B197DB10120E98C10FBFD136322B7BA9943F61BFE7E5785AF9`

How motorways work now: `FMRRouteGraph::Even` in `World/MRRouter.cpp` gives them a line of at most 8% that only rises, when the road network
loads. `EvenOut` in `BuildCell` cuts each motorway into plain and raised pieces along it, and `EvenPieces` hands over the neighbours'.
The map files are unchanged. `-MRProbe` with `-MRSunkCheck` prints the ground, the road and what stands there at each place it reports.

Known problems in it:

- The junction of First Street and the Mancunian Way, 53.47005,-2.24640, is untidy: the map has 60 short cycle track pieces there on a hump.
- 46 small bumps in the 91 km of motorway looked at. The highest, 42 cm, is at a fork on the M60 at 53.43600,-2.31300.
- Car park ramps inside buildings, such as 53.42362,-2.32308 in Sale, still have walls in the way.

## Build 21 candidate, not released, replaced by Build 22

Version 21 / 0.21.0. Build 20 plus clear motorways and no floating at kerbs. Relay 1.6.0 is unchanged, so only the installer would be
offered. A release needs the owner's approval.

Frozen candidate in `Saved/Deploy21` (not in Git), built from `cd268478`. Do not rebuild it:

- `ManchesterRide-Setup-21.exe`, 491,651,434 bytes, SHA-256 `32CAC2A9F95BA47D425533E12A94F57AE39467D33E1C3FFAEA491F555DC9BD8E`
- Its checksum is not published and the live server does not hold it. Evidence is at the top of `PROGRESS.md`.

How the roads work now, all in `World/MRGeoWorld.cpp`:

- A cell asks the road network (`FMRRouteGraph::Wait`) for the roads of the cells next door. `Street` holds roads on the ground,
  `Passing` those with heights of their own. Kerbs, lamps, trees, signs and walls keep off both.
- `FBody::Bed` limits how far a road leans towards falling ground. `Level` with `Agree` makes motorways that meet join level.
- `CityPool` repeats the lean rule for traffic and, near the player, measures the road that was built. Change both together.

Known problems in it: a bridge over the M6 slip road at 53.50664,-2.66460 is too low on one side, and embankments start with short
steep ramps. The raised roads and underpasses below are as in Build 19.

## Build 20 candidate, not released, replaced by Build 21

Version 20 / 0.20.0. Relay 1.6.0 is unchanged, so only the installer would be offered. A release needs the owner's approval.

Frozen candidate in `Saved/Deploy20` (not in Git), built from `af5c5e1a`. Do not rebuild it:

- `ManchesterRide-Setup-20.exe`, 491,655,554 bytes, SHA-256 `4E95A4203521CD318FF18E83153AAAB59F27C2A325BAB74B9DE929E926A82A25`
- Its checksum is not published and the live server does not hold it. Evidence is at the top of `PROGRESS.md`.
- Leave the mouse still while `-MRMenuCheck` runs: moving it changes the selected row.

## Build 19 is live on Windows

Released 29 December 2026 at 00:35 with the owner's approval. Use Build 20 or later for any changed installer.

Version 19 / 0.19.0, relay 1.6.0. Two real Build 18 games joined Drive By on relay 1.6.0. The relay makes a `backups` folder in the data folder and adds no settings.

Frozen candidate in `Saved/Deploy19` (not in Git), built from `eb44f858`. Do not rebuild it:

- `ManchesterRide-Setup-19.exe`, 491,640,628 bytes, SHA-256 `5136C7A116CC99047B8FC270DC3656C3BC20D27B3C1DDB534EC34D6D382C833F`
- `ManchesterServer.exe` 1.6.0, 4,235,264 bytes, SHA-256 `D26936EE07CBBAD0159997282DF05E6F25D3C27F0FEC9629780628118ACDDB68`
- `rehearse.ps1` repeats the relay swap and rollback on a copy of the live data

- Checksum published in `ed573033` on `ride/windows-update` and mirrored to `main` for Build 3. Never change it.
- Backup of the relay 1.5.0 EXE and all live data: `MR-Backup-Before19` beside this checkout.
- **Rollback:** `update off` in the relay console stops the offer. Then `stop`, move `ManchesterRide-Setup-19.exe` out of the live
  `updates` folder, put the 1.5.0 EXE back and start it. Keep the current data folder.
- **Next time, push the source first and the checksum on its own.** GitHub compares only the first 300 changed files with the
  mirror's path filter. The Build 19 push held thousands of map files, so the mirror did not start until a second push.

Known problems in it:

- Bridges, underpasses and earthworks come from `Tools/geo_pipeline/raise_bridges.mjs`. Its rules and the in-game sweep are
  in `Tools/geo_pipeline/README.md`.
- The sweep still reports places, so it does not pass. All underpasses (1,328 roads, 24 km): 23 places, mostly footpaths, tracks
  and car park ramps; about seven are small streets. Travis Street 53.47620,-2.22747 is the worst: the railway starts 4 m
  after the junction, so its ramp is too steep. One twelfth of the raised roads (529 roads, 13 km): 13 places, mostly car
  park decks that the map draws inside their building.
- Raised slip roads and paths by First Street, 53.47005,-2.24640, are untidy: pieces of parapet stand around the junction.
- `-MROfflineCheck` with `-nullrhi` always fails "phone case and first-person view". Run it with `-MRPhoneShot -windowed`.

## Build 18

Released 28 December 2026 at 15:09 with the owner's approval. Use Build 19 or later for any changed installer.

Drive By between riders. Version 18 / 0.18.0, relay 1.5.0. The rules are in `Server/drive.go`, the game's side in
`Core/MRDriveOnline.cpp` and `Net/MRDuels.cpp`. Swap the relay before offering the installer: Build 17 works with relay 1.5.0
and is not shown Drive By servers. The relay adds `game-modes` to `server.properties`; false closes its own two places.

Frozen candidate in `Saved/Deploy18` (not in Git), built from `d943cee6`. Do not rebuild it:

- `ManchesterRide-Setup-18.exe`, 489,571,725 bytes, SHA-256 `3664F3C98E4CFF2EABFA5DAE607950692B33CEF56D3BEB62E54DC6D8105532AB`
- `ManchesterServer.exe` 1.5.0, 4,213,760 bytes, SHA-256 `4E490AA1294409FE1A0C27B380F54289492219E896D3AA71214FD21B9EBF194D`
- `rehearse.ps1` repeats the relay swap and rollback on a copy of the live data

- Checksum published in `453728a6` on `ride/windows-update` and mirrored to `main` for Build 3. Never change it.
- Backup of the relay 1.4.0 EXE and all live data: `MR-Backup-Before18` beside this checkout.
- **Rollback:** `update off` in the relay console stops the offer. Then `stop`, move `ManchesterRide-Setup-18.exe` out of the live
  `updates` folder, put the 1.4.0 EXE back and start it. Keep the current data folder.

## Build 17

Released 28 December 2026 at 10:23 with the owner's approval. Use Build 18 or later for any changed installer.

- What changed: top of `CHANGELOG.md`. Version 17 / 0.17.0 in `Net/MRVersion.h`, relay 1.4.0 in `Server/commands.go`.
- It contains the released Build 16: branch `ride/recovery-ui-16` is merged here.
- Player servers and online Heroes & Villains need relay 1.4.0 on the live PC. Swap the relay first, then offer the installer.
- Players on Builds 15 and 16 can use relay 1.4.0. They do not see player servers.
- Before calling a build number free, check `updates` on `ride/windows-update` and the live server's updates folder. Other
  tools release from this repository too.
- Frozen candidate in `Saved/Deploy17` (not in Git), built from `fdb59c73`. Do not rebuild it:
  - `ManchesterRide-Setup-17.exe`, 489,556,542 bytes, SHA-256 `0DC224E87CCA15CF7D5AB2AF44DE1FE30820E686EF1A098E4C90FBC97B25A006`
  - `ManchesterServer.exe` 1.4.0, 4,185,088 bytes, SHA-256 `85D6456585FDA283EABF6B6B2B71C40F376CB526BF7D0187199ED2EFFC35FDF6`
  - `rehearse.ps1` repeats the relay swap and rollback on a copy of the live data
- Checksum published in `adaa6f91` on `ride/windows-update` and mirrored to `main` for Build 3. Never change it.
- Backup of the relay 1.3.0 EXE and all live data: `MR-Backup-Before17` beside this checkout.
- **Rollback:** `update off` in the relay console stops the offer. Then `stop`, move `ManchesterRide-Setup-17.exe` out of the live
  `updates` folder, put the 1.3.0 EXE back and start it. Keep the current data folder. Build 17 players can still join, without
  player servers.
- Relay 1.4.0 adds two lines to `server.properties`: `player-servers` and `player-servers-max`. Relay 1.3.0 ignores them.
- Vehicle shapes: `Vehicles/MRVehicleMeshBuilder.cpp` and `Vehicles/MRVehicleModels.inl`. Tram lines and rail bridge heights are
  generated by `Tools/geo_pipeline/make_tram_lines.mjs` and `add_rail_decks.mjs`; both have `--check`.
- Side-view pictures of vehicles: `-MRCityCheck -NoMenu -NoRider -ShotTour=<file>`, format at the top of `Core/MRShotTour.cpp`.
- `-MRWebCheck` opens the real browser on the phone. It takes keyboard focus.

## Build 16

Released on 27 December 2026 at 22:49 local time. Branch `ride/recovery-ui-16`, [PR 4](https://github.com/bubble9797-x/ManchesterRideSimulator/pull/4) on `ride/menus-friends`. **Use Build 17 or later for any changed installer.**

| Item | Value |
|---|---|
| UE 5.5.4 Win64 Shipping game | `7a96b46a` on `74338136`, version 0.16.0 |
| Installer | `Saved/Deploy16/ManchesterRide-Setup-16.exe`, 493,167,523 bytes |
| SHA-256 | `E8770912E59706D39252A56E4416A17406417DBFCA910855B407751A5585B5E7` |
| Publisher records | `5223524a` on `ride/windows-update` and `4767f490` on `main` via [legacy mirror](https://github.com/bubble9797-x/ManchesterRideSimulator/actions/runs/52183575498) |
| Relay | 1.3.0, unchanged. Loaded with `update push` while running. |

Rider Down and the solo Run Over screen are drawn in `Source/ManchesterRide/Core/MRRecoveryView.cpp`. The release came from an isolated worktree. It uses Build 15 cooked assets and the new Shipping client. The shared checkout may still report 15 and contain additional uncommitted changes alongside the same UI edits. Compare those edits before integrating. Keep both published checksum records immutable. Follow [the Windows release procedure](docs/DEDICATED_SERVER.md) for the next build and get approval from the owner before deploying.

The private backup is under `%LOCALAPPDATA%/MR-Backup-Before16-*`. To withdraw 16, run `update off` on the relay console, move only the Build 16 installer outside the live updates folder, confirm 15 is the newest remaining installer, then run `update push` and `update status`. Check the offer for an older client. Keep player data and the relay executable in place. Anyone who installed 16 keeps it until they choose another version.

## Earlier release notes

## Build 15

| | |
|---|---|
| Game source | `4338c3a7`. Later commits change tests and documents only |
| Installer | `ManchesterRide-Setup-15.exe`, 0.15.0, 489,389,199 bytes |
| Installer SHA-256 | `E54C5C4FDB53010C84CF27EF1DDBA789B7348566B81DD5F471337147A53ADFF0` |
| Relay | 1.3.0, 4,129,792 bytes, SHA-256 `941793E757CC84BEC4D1C4400402703EE3D4BAF36541871E9DCAAD582F224ED2` |
| Frozen private copies | `Saved/Deploy15` (not in Git). Never rebuild these. Superseded by Build 16 |

Build 15 evidence is in `PROGRESS.md`.

## Build 15 deployment history

- Build 15 and relay 1.3.0 went live on 27 December 2026 with the owner's approval. Checks are in `PROGRESS.md`.
- The relay runs from the `outputs` folder outside this repository, with data in `%LOCALAPPDATA%/ManchesterRideServer`
  and UDP 127.0.0.1:9010 behind Playit. It has its own console window.
- Backups are in `MR-Backup-Before15` beside this checkout: the old relay EXE, and data copies in `data`, `at-release`
  and `at-release-2` (newest).
- **Hosting PC problem, not caused by Build 15:** its internet connection drops while the game renders on it, so other
  riders lose the server. Seen with Builds 14 and 15. Try a network cable, or another USB port away from USB 3 devices.
  To test sign-in through Playit on that PC, run the game with `-nullrhi`.

**Historical Build 15 rollback** `update off` in the console stops the offer at once. Then `stop`, move `ManchesterRide-Setup-15.exe` out of
`updates`, put the old relay EXE back and start it. Keep the current data folder: the old relay ignores `friends.json`.
Do not restore old accounts over newer ones. Players already on Build 15 can still join, without friends. Do not
change or delete a published checksum.

`Saved/Deploy15/rehearse.ps1` rehearses the swap and rollback on a temporary copy of the live data.

## Where things are

- Menus: `docs/MENUS.md`. Friends and server: `docs/DEDICATED_SERVER.md`
- State of every requirement: `MASTER_CHECKLIST.md`
- Evidence and commands: `docs/OVERHAUL-TESTS.md`
- Speed and memory: `docs/PERFORMANCE.md`
- Known issues and next steps: `docs/OVERHAUL-NEXT.md`
- How each system works and how to extend it: `docs/OVERHAUL.md`, `docs/SERVICE.md`

## Practical notes

- `M:` must map to this folder (`subst`). Build with `Tools\build_editor.bat`.
- Close the game before building; it locks the DLL.
- Screenshots: `-MRCityCheck -MRCityShot` with `-ViewCam=lat,lon,height,yaw,pitch`, `-StartLatLon=`, `-ShotWeather=0..6`,
  and always a fresh `-UserDir`. Add `-MRDriveShot` for Drive By.
- `-MRLogKits` logs a `-ViewCam` for fire escapes and murals. `-MRShotHurt` injures the rider. `-WallCrashTest=13` crashes at
  25 m/s from 13 s, then every 10 s. `-ViewCam` uses compass bearings and moves the bike to 2 m below the camera.
- Other sessions may run the editor from this folder. If linking fails on a locked DLL, find out whose process it is and wait.
- More picture options: `-MRShotWear` (wrecked bike), `-MRShotFoot` (walking), `-MRShotFirst` (first person), `-ShotHour=22`. `-MRLogKits` also lists towers, shopfronts and bus stands.
- `-MRCrashProbe` stages a crash beside a pedestrian for five seconds in every ten; the log counts who stops to look.
- `-MRPedestrianProbe` sends an imaginary rider at pedestrians. `-MRNoFronts` leaves out street-level building detail.
- Left uncommitted on purpose: `Build/Windows/FileOpenOrder/*.log` (written by the engine), `CLAUDE_MASTER_PROMPT.md`, `work/`.
- A backup of the starting state is in the sibling folder `Ride-backup-20261227-claude`.

## Rules that still apply

Guns only work in solo Drive By and on Drive By servers, never in free roam. Do not weaken tests, merge to main, publish, or touch production without the owner's approval.