# Manchester Riding Simulator

## Build 19

Released 29 December 2026 (0.19.0, relay 1.6.0). Bridges and underpasses at their real heights, traffic on the motorways,
reconnecting after a lost connection and safer saves. See `CHANGELOG.md`.

## Build 18

Released 28 December 2026 (0.18.0, relay 1.5.0). Drive By between riders, on the main server or one you host, apart from free
roam. See `CHANGELOG.md`.

## Build 17

Released 28 December 2026 (0.17.0, relay 1.4.0).

New vehicles, countryside, trams, a personal garage, Heroes & Villains and servers hosted from the game. See `CHANGELOG.md`.

## Build 16

Version 0.16.0 uses relay 1.3.0. Rider Down shows the live recovery timer and your respawn key. Run Over shows solo results and your retry control. Both use the existing menu motion settings.

For updates, use only the installer matching the published checksum. See the [Windows update procedure](docs/DEDICATED_SERVER.md).
See [the service guide](docs/SERVICE.md), [street data import](Tools/geo_pipeline/README.md)
and [outstanding work](docs/OVERHAUL-NEXT.md).

On Windows with UE 5.5.4 installed, run `Tools\build_editor.bat` from the repository root.
Open ManchesterRide.uproject and play in standalone mode. For regression testing,
run `.\Tools\Test-OfflineOverhaul.ps1` in PowerShell. It needs MSVC, Unreal and Go
and creates disposable local profiles. Use `-SkipRelay` to omit the loopback server.
Use `Tools\package_game.bat` for Shipping and
`.\Tools\Test-StagedCity.ps1 -Archive Saved\Package\Windows -Launch` to verify that build.

Park and press **P** for the phone. **N** and **L** control the selected radio or send
system media commands. Apple Music opens externally. **F5** opens the offline trainer
with drift, balance and landing options. **Rider condition & repairs** shows side wear
and routes to a service stop. Repairs restore the original mesh and handling.

**Menus** are explained in [docs/MENUS.md](docs/MENUS.md). **Friends and ride-outs** are under Multiplayer once you are signed in
to the Manchester server; see [the server guide](docs/DEDICATED_SERVER.md).

## Build 9 · Tricks & Stunts

Hold **B** or the controller **View / Back** button. Point with the mouse or right stick and release to select. Pick **Next page** and reopen to browse the next ten poses. Tap the wheel binding with the stick centred to cancel. Hold **1–6** for one hand, no hands, knee knock, seat stand, bar stand or Superman. Release the key to return to riding.

Open **Controls → Tricks & Stunts** to change bindings, switch the freestyle display and scoring on or off, or change each favourite with left/right. Camera and replay remain on C and F9. Their former shared controller shortcut now opens the wheel, which includes camera on pages 1 and 3 and replay on page 2.

The relay scores sustained movement once per selection. Alternate tricks within four seconds for a variety bonus and up to 5×. Local scores are estimates. The relay validates time, distance, vehicle, crash and airborne flags from reported movement, so scores may differ. Server session scores remain active when the local display is hidden.

See [changes](CHANGELOG.md) and [test coverage](PROGRESS.md). The client and Windows relay packages are separate. For a self-hosted relay, preserve your data directory and replace the binary when stopped. Put the approved installer in its updates directory.


See [the ride update](docs/RIDE_UPDATE.md) for the Windows build, PlayFlow server, controls and verification status.

An open-world multiplayer riding simulator set in Greater Manchester, built in Unreal
Engine 5: e-scooters, e-bikes, BMX, mountain, road and downhill bikes, dirt bikes
and motorcycles. **Every vehicle is free.** Wheelies are easy, physics is convincing,
and friends join through Playit.gg.

> **Status:** early development. See [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md)
> for exactly what works and what has been verified. It compiles and runs in UE 5.5.4,
> and riding at Piccadilly Gardens has been checked on screen
> ([day](docs/screenshot_piccadilly_day.png), [night](docs/screenshot_piccadilly_night.png),
> [vehicles](docs/screenshot_vehicles.png)). The whole county's roads, buildings, areas and
> real terrain are imported, with windowed faÃ§ades, road markings, street furniture and trees.
> Traffic, pedestrians and trams are simple shapes.
> Vehicle names are real models; their handling is modelled per type.

## Quick start

1. Install Unreal Engine **5.5** (Epic Games Launcher â†’ Unreal Engine â†’ Library â†’ +)
   and the **Visual Studio 2022** C++ build tools with a Windows SDK (UE 5.5 can't
   use the VS 2026 compiler).
2. Run `Tools\build_editor.bat`. If `Content\GeoData\routes.bin` is missing, run `node Tools\geo_pipeline\make_routes.mjs` (map waypoints need it).
   If `Content\MR\Materials` is missing (or has no `M_MRRider`), run
   `Tools\make_materials.bat` once, with the editor closed. It builds **ManchesterRideEditor Win64 Development**
   from drive `M:` (a `subst` mapping that keeps MSVC paths under 260 characters)
   with MSVC 14.44 pinned.
3. Open `M:\ManchesterRide.uproject` in UE 5.5 and press Play. You spawn at Piccadilly Gardens on a hardtail
   eMTB. The main menu has the Garage (543 free vehicles), Rider (character editor),
   Multiplayer and the test district.

Optional photoreal map (Google 3D tiles via Cesium ion, your own free token):
[docs/PHOTOREAL_MAP.md](docs/PHOTOREAL_MAP.md).

Controls: [docs/CONTROLS.md](docs/CONTROLS.md). Multiplayer setup:
[docs/PLAYIT_NETWORKING.md](docs/PLAYIT_NETWORKING.md).

## Tests that run without Unreal

```bash
powershell -ExecutionPolicy Bypass -File Tests/SimTests/build_and_run_gcc.ps1
```

```bash
node Tools/geo_pipeline/test_geo.mjs
```

The first builds the riding physics with g++ (CLion's bundled MinGW works) and runs
4,722 checks over all 543 vehicles. `Tests/SimTests/build_and_run.bat` does the same with MSVC. The second
validates the map projection.

## Rebuilding the map

The whole county is already in `Content/GeoData`. To refresh it from newer
OpenStreetMap data, see [Tools/geo_pipeline/README.md](Tools/geo_pipeline/README.md)
(about 5 minutes). Map checks:

```bash
node Tools/geo_pipeline/test_terrain.mjs
```

```bash
node --max-old-space-size=4096 Tools/geo_pipeline/test_ground.mjs --cells 3000
```

## Documentation

- [docs/ARCHITECTURE.md](docs/ARCHITECTURE.md): code layout, physics model, networking model, world pipeline
- [docs/PLAYIT_NETWORKING.md](docs/PLAYIT_NETWORKING.md): Playit compatibility findings, hosting and joining, errors, test plan
- [docs/CONTROLS.md](docs/CONTROLS.md)
- [docs/DEPENDENCIES.md](docs/DEPENDENCIES.md)
- [TODO.md](TODO.md) and [DEVELOPMENT_STATUS.md](DEVELOPMENT_STATUS.md)

Map data Â© OpenStreetMap contributors, ODbL.


## 26 December 2026 | Local overhaul preview

[Architecture](docs/OVERHAUL.md) | [Build and resume](docs/OVERHAUL-HANDOVER.md) | [Results](docs/OVERHAUL-TESTS.md) | [Known gaps](docs/OVERHAUL-NEXT.md)
