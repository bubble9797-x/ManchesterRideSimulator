# Windows development checkpoint | 26 December 2026

Runtime source 922dcb04 on ride/offline-city-overhaul. Windows 10, Ryzen 3 2300X, Radeon RX 570, Unreal 5.5.4, MSVC 14.44.35207. Production remains on Build 14. No installer, new build ID, public release or production server change.

## Results

- C++ simulation suite passed 5,305 checks with zero failures. Covers a catalogue of 543 vehicles. This is logic coverage, not visual inspection of each model.
- Node route comparison preserved geometry, cost, classification and direction across 405,466 edges. Flags include 2,372 roundabout edges, 155,651 speed entries and 6,487 deck heights. Two tram chains have 78 and 77 points and cover approximately 1,090 and 1,111 metres. Service timing is fictional.
- Unreal Editor Development built. The final scripted game run exited cleanly with 51 passing offline checks including the wet ground material and gradual drying. Used -game -NoMenu -MROfflineCheck -benchmark -benchmarkseconds=32 -fps=30 -nosound. The Custom preset had 85% screen percentage.
- Go tests and vet passed. Nine additional Unreal checks used an isolated local UDP relay. Covered login, clearing active overrides, blocking offline features during an online session, disconnect and dismissal after a failed login with no saved token. No live or multi-person network test.
- WebView2 runtime 159.0.4402.78 with a pinned Microsoft SDK. Tested a local page, HTTPS policy, tab creation and removal and saving and removing an origin bookmark. Game-to-browser focus and input, authenticated Apple playback, media controls, audio and Bluetooth remain unverified.
- Win64 Shipping compiled and BuildCookRun completed staging with exit 0. See STAGED.txt in the portable handover for the separate launch check.

## Measurement limits

Frames 155 through 921 took 18.985 wall-clock seconds in the Editor log, about 40.35 processed frames per second over that interval. This run used a fixed simulation step. It does not measure display FPS. The requested 1280 by 720 window differed from an earlier 1920 by 1080 capture. Do a controlled run at confirmed resolution and record GPU times, frame percentiles, memory and VRAM before drawing performance conclusions. No RTX 3060 test.

See OVERHAUL-NEXT.md for outstanding validation and scope.

The staged executable opened a responsive window with a disposable user directory. The harness requested normal window closure after 80 seconds and observed exit 0. The original profile hash was unchanged. Peak sampled process working set was 1,911,586,816 bytes. Checked 21,136 cell files by count and matched SHA-256 for the route graph, tram JSON, terrain, manifest and browser companion files. The launch used -NoMenu and -nosound. It did not exercise all game modes.
