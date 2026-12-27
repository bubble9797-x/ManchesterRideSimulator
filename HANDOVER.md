# Handover

Updated 27 December 2026. Branch `ride/offline-city-overhaul`, draft pull request 2. Production is Build 14
and has not been touched. No Build 15 exists.

## Where things are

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