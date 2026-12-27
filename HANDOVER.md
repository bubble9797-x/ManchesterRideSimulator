# Handover

Updated 27 December 2026. Branch `ride/menus-friends`, draft pull request 3 (stacked on pull request 2,
`ride/offline-city-overhaul`). Production is Build 14 and has not been touched.

## Build 15 candidate

| | |
|---|---|
| Game source | `4338c3a7`. Later commits change tests and documents only |
| Installer | `ManchesterRide-Setup-15.exe`, 0.15.0, 489,389,199 bytes |
| Installer SHA-256 | `E54C5C4FDB53010C84CF27EF1DDBA789B7348566B81DD5F471337147A53ADFF0` |
| Relay | 1.3.0, 4,129,792 bytes, SHA-256 `941793E757CC84BEC4D1C4400402703EE3D4BAF36541871E9DCAAD582F224ED2` |
| Frozen private copies | `Saved/Deploy15` (not in Git). Never rebuild these. A changed installer needs Build 16 |

Evidence is at the top of `PROGRESS.md`.

## Release steps, only after the owner approves

1. Fast-forward `ride/windows-update` to this branch plus one commit adding `updates/15.sha256` from `Saved/Deploy15`.
   The branch is a direct descendant, so nothing is rewritten. The workflow copies the record to `main` for Build 3.
2. Wait for the workflow, then run `Tools/server/test_update_compatibility.ps1 -Installer <frozen installer>`.
3. Ask riders to pause. Type `stop` in the live relay's console window. It runs from the `outputs` folder outside this
   repository, with data in `%LOCALAPPDATA%/ManchesterRideServer` and UDP 127.0.0.1:9010 behind Playit.
4. Copy the whole data folder again. A first backup with the old relay EXE is in the folder `MR-Backup-Before15` beside this
   checkout, but players may have changed things since.
5. Replace only the relay EXE. Copy the installer into `updates` as `.tmp`, check its hash, clear the read-only flag,
   set its modified time to now and rename it to `ManchesterRide-Setup-15.exe`.
6. Start the relay from Explorer so it keeps its own console. The log must say it offers 0.15.0 (build 15).
7. Run the compatibility test again with `-CheckRelay -DownloadBuild3 -Port 9010`. Then join with an updated game.

**Rollback:** `update off` in the console stops the offer at once. Then `stop`, move `ManchesterRide-Setup-15.exe` out of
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

Drive By stays offline. Do not weaken tests, merge to main, publish, or touch production without the owner's approval.