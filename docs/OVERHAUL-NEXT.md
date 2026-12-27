# Known issues and remaining work

Updated 27 December 2026. `MASTER_CHECKLIST.md` lists every requirement and its state.

## Needs the owner

1. **Apple Music**: sign in on the phone's web page with your own account, then check playback with the phone closed.
2. **A real controller, headphones and a person riding**: sound balance, vibration and feel have not been judged by anyone.
3. **Target PC**: run `Tools/Measure-Performance.ps1` on the Ryzen 5 5600G / RTX 3060.
4. **Release**: Build 15 has not been built, numbered or approved.

## Known issues

- Canal edging leaves gaps at bridges, basins and wherever a road or building is close. Where a mapped towpath is drawn over the water's edge, the stone sits within the path.
- Traffic, pedestrians and trams are simple shapes and have no collision. Trams run on one central section with an invented timetable.
- Box junctions, a few manholes, shopfronts, bays, balconies and murals are placed by rule, not surveyed. District boundaries are approximate.
- The browser opens in its own window rather than on the phone screen, because Unreal 5.5's embedded browser runs without a sandbox here.
- Cars cannot be ridden.
- Bars and wheels bend on motorcycles only. Clinics and garages are map pins without buildings.
- Bus stands have an invented layout, and buses do not pull in to the marked bays.
- On foot, the bike is hidden and comes back wherever the rider remounts.
- AMD driver 22.20.27.09 on the test PC has known D3D12 faults, and an earlier long run ended in a device reset. Update it before long tests.

## Not yet checked by eye

A corner shop on a terrace, the Tyres row in the condition menu, and the Drive By pose while moving.

## Next engineering steps

1. Shipping client from the release commit. A private package of 36b74ae4 passed the staged check.
2. Windows and Linux servers, installer, checksum files, and update tests from Build 3 upward.
3. Long ride for memory growth, and measurements in rain and at night.
4. Cooperative use of the bus bays, if wanted.