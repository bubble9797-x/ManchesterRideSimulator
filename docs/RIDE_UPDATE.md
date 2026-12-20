# Manchester Ride update

The Windows standalone simulation suite passed 4,722 checks with MSVC 14.44. The tests cover model lookup, burnouts, drive-away and jumps for all 166 requested bikes. They check guard clearance on flat ground and 8% grades in both directions, including wheelies with the stand input held. Rider pose, spark rendering, paint, the packaged game and connected phone detection still need in-game validation.

Run Tests\SimTests\build_and_run.bat for the simulator. Run go test ./... in Server for the two-rider state relay test. This tests the state bytes before encryption. Live multiplayer still needs two clients.

## Build on Windows

Extract to a short path such as C:\Ride. Use UE 5.5.4 at the standard Epic Games location or set MR_UE_ROOT to its installation folder, VS 2022 C++ tools with MSVC 14.44.35207, Windows SDK, .NET Framework and a free M: drive. Close the editor. Run Build-Windows.cmd from the project root. It builds the editor, imports the included texture sources, regenerates the materials including M_MRSurface, cooks Win64 Shipping and runs the installer builder. The expected output is Saved\Installer\ManchesterRide-Setup.exe. The source ZIP omits Git LFS placeholders. If using the patch in a clone, run git lfs pull first. Rebuild materials even if old assets already exist.

## Riding

* Hold Left Shift and Down while moving forward on a dirt bike or supermoto to reach the rear scrape guard. Release or press X to lower the front. A trace checks the surface under the guard for sparks.
* Hold F or click and hold the left stick to stand. Combine with Left Shift for a standing wheelie.
* Hold Space for up to 0.55 seconds and release to jump. Use Up and Down for pitch in the air.
* Hold W and S together near rest on a powered dirt bike or motorcycle for a burnout. Release S to move off.
* F8 opens Windows Bluetooth settings. Pair and connect through Windows. The local speed display checks every four seconds for an active classic Bluetooth phone connection. Paired but disconnected phones and BLE-only devices may not show. There is no CarPlay projection, phone content or media control.

## Garage

The 166 requested names appear once each among 543 vehicles. New entries reuse handling profiles and procedural geometry. The paint shader varies stripe angle, offset, spacing and accent colour by catalogue position. These are stylised game liveries. The roster is in Source/ManchesterRide/Sim/Roster.inl.

## PlayFlow

Use the Linux x86-64 ZIP. The optional Tools/server/playflow/server.properties file can sit next to the executable or in the directory selected by -dir. For a free playtest, select the Free plan, Small, Frankfurt if available or another European region, and a session of at most one hour. Check the dashboard shows no charge before launch. Select ManchesterServer as the executable and expose internal UDP 9010. Use the allocated public host and external UDP port in Multiplayer. Run matching clients. The existing Go relay handles accounts and rider state. It writes identity, accounts and logs beside the executable by default. For durable hosting, configure a writable persistent directory and pass -dir followed by that path. Verify persistence before relying on saved accounts. No private identity or accounts are bundled.

To rebuild from Server with Go 1.24 or newer on Linux, run CGO_ENABLED=0 GOOS=linux GOARCH=amd64 go build -trimpath -o ManchesterServer . and zip that executable at the archive root.
