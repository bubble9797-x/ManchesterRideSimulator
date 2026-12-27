# Handover

## Build 16 is live on Windows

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

Drive By stays offline. Do not weaken tests, merge to main, publish, or touch production without the owner's approval.