# Overnight progress

## Completed

- Build 6 adds a 30-second local replay buffer on F9, one-hand/no-hand/knee-knock/seat-stand trick inputs on 1/2/3/F, saved frame/rim/plastic bike colours, sticker and plate design fields, timed waypoint routes with personal bests, multiplayer waypoint sharing, venue pins on the full map, and steering-wheel mode using the standard steering-wheel/gamepad axes with speed-sensitive motorcycle steering.
- Editor build and 4,909 simulation checks pass. Replay and wheel hardware still require physical playtests.

- Read the Windows handover and applied the supplied patch on `ride/windows-update`.
- Passed 4,722 MSVC simulation checks, including all 166 requested bikes, wheelies, guard contact, jumps and burnouts.
- Built and tested the Windows relay with two protocol clients, account persistence, operator state and live `/getupdate` transfers.
- Installed Playit.gg, linked the agent, and verified the existing public UDP endpoint against the local server identity.
- Added Windows 10 relay packaging, Playit setup documentation, publisher-verified in-game updates and rollback-safe installer updates.
- Compiled Unreal Engine 5.5.4 editor and Win64 Shipping targets, regenerated materials, cooked and staged the game, and produced `Saved/Installer/ManchesterRide-Setup.exe`.
- Ran the packaged installer in a clean directory. Version 0.3.0 installed successfully, the Shipping executable remained alive for 12 seconds, and silent uninstall succeeded after stopping the test process.
- Ran a visual smoke test of the cooked Shipping package. The Sur-Ron Light Bee X, rider, map, speed HUD and procedural environment rendered successfully.
- Copied the installer to `outputs/ManchesterRide-Setup.exe` and refreshed the output checksums.
- Re-ran the Playit UDP handshake through `scooter-invoked.tun.ply.gg:38420` and matched the local server identity.
- Rebuilt the Linux x86-64 relay with Go 1.27.5, ran `go test ./...`, and produced refreshed ZIP and executable-bit-preserving TAR.GZ packages.
- Confirmed scrape wheelies are implemented in simulation (`bRearFender`, rear-guard contact angle and sustained-wheelie clamping) and rendering (ground trace plus animated spark trail).

## Remaining

- A second-machine external multiplayer test and Bluetooth phone hardware test remain unavailable in this environment.
- An AMD D3D12 driver warning appeared on this PC during visual smoke testing; it was dismissed without changing game settings.
- The pull request remains open as a draft for owner review. No merge, paid service, or release has been performed.
- A full Unreal Linux game build is not available on this Windows host: the Epic UE 5.5.4 installation has no HostLinux SDK/toolchain and WSL is not installed. The Windows game and Linux/Windows server packages are available.
- WSL setup was initiated and Windows installed the required optional components, but a reboot is required before a Linux distribution can be installed or used. No unattended reboot was performed.
- Implemented and editor-compiled client-only `.pak` mod mounting, a safe `MRMap Mods/...` custom-map command, mouse menu navigation, expanded map streaming radius, and a local G-to-dismount/WASD walking mode.
- Rebuilt the Win64 Shipping target and cooked/staged the game successfully after these changes. The installer was regenerated; a full walking/networked multiplayer playtest remains outstanding.
- Created game build 4 / version 0.4.0, regenerated the Windows installer, published `updates/4.sha256` on the update branch, and staged the installer in the running Windows server's update directory.
- Verified the live server rejects a build-1 client before login with `LoginNeedUpdate` and advertises build 4 (0.4.0); declining the client update now always disconnects instead of joining.
- Build 5 (0.5.0) adds residential infill, a western circuit (world XY -3059200, -268800 cm), an eastern dirt loop and skate ramps (2163200, -755200 cm), temporary tyre marks, local helmet-coloured rear guard bands/slashes, menu styling, and Lowest graphics (50% resolution). A seated and standing wheelie with at least half a second in each stance earns 250 extra points.
- 4,909 simulation checks passed including 185 rear-guard models on level ground. Remaining checks include rough-road scrapes, multiplayer wall impacts, pattern previews, street clearance, ramp access, circuit seams and performance on low-end hardware. Hard wall impacts compress the local bike and suppress rider ejection. Other crash types retain ragdolls.

## Build 7 / Drive By

Completed
- Added a dedicated server menu option for opt-in third-person pulse tag on the current two-wheeler catalogue. Competitors share one first-to-ten round. Returned scores, shields, membership changes, camera and upper-body gestures are connected to the relay.
- Added zero as the default uncapped rider setting in relay 1.2.0. Explicit positive limits are preserved. Added ping pages, nearby movement priority, distant map updates and roster scrolling.
- Built UE 5.5.4 Win64 Editor and Shipping and cooked the Windows game. After the final HUD and proximity voice adjustments, rebuilt both targets and refreshed the packaged executable. A headless packaged client logged into an isolated local server as 0.7.0.
- 4,909 simulation checks passed. Go tests and vet passed. Tests covered 32 login admissions, a positive cap, 512 ping entries, scoring, shields, participant exclusion, invalid states, round reset and update frequency.
- Two standalone clients exchanged pose and score events on loopback. Relay integration tests also passed for voice, accounts, reconnects and update fixtures. A separate local load test reached 20 simultaneous protocol clients exchanging movement and voice.
- Checked the build 7 installer trailer and SHA-256, verified all 21,177 archive entries and matched the included Shipping binary to the compiled game. An older test client received the full 486,316,723 bytes from an isolated relay and confirmed the hash. The setup program itself has not been run.

Remaining
- Test the rendered gesture, camera, menu controls and multiplayer feel across real networks. The relay has no city collision data, so the client checks street visibility. No drivable car is present in the catalogue.
- Check the live relay is clear or get restart approval. Existing hosts need max-players=0. The 65,535 nonzero protocol IDs do not establish practical capacity.
- Keep the live update on build 6 until the rollout is approved and the publisher record is verified.

## Build 8 / crash physics, scrape recovery and east park

- Added an Unreal Chaos rig built in C++ at crash time from the live procedural rider pose. Fifteen capsules, fourteen constraints, an initial drive that relaxes, contact-based cosmetic marks and a torso-follow camera. The previous particle model remains a fallback if physics cannot start.
- Holding just the wheelie button reaches the guard on 185 rear-fender models. Fixed brake recovery. Passed 5,279 simulation checks.
- Replaced the oval with a roughly 1.07 km banked circuit, four 280 m progression lanes, staging paths and a retained skate area. The hub remains at the Dirt Park pin. The longer part extends west.
- Editor game test flags -NoMenu -Vehicle=dirt_lemx_surron_lightbeex -RideCheck -CrashTest=11. In a headless local run, 16 consecutive quarter-second samples showed both scrape and sparks. Front pitch returned to zero without a reset. Two triggered falls separated rider and bike, with impact marks and camera pivot tracking. All 1,440 probes on six straight sections hit dirt. Chaos reported bad triangles on some streamed meshes. These probes do not cover all map geometry.
- Compiled UE 5.5.4 Win64 Editor and Shipping. The packaged client joined a local relay as 0.8.0 and remained running during a 12-second forced crash smoke test.
- Remaining checks include rendered motion and marks, real multiplayer crashes, all jump landings and berm seams. This is an original procedural physics implementation. No third-party animation data was used. No live rollout or release.
