# Known issues and remaining work

Updated 30 December 2026. `MASTER_CHECKLIST.md` lists every requirement and its state.

## Needs the owner

1. **Apple Music**: sign in on the phone's web page with your own account, then check playback with the phone closed.
2. **A real controller, headphones and a person riding**: sound balance, vibration and feel have not been judged by anyone.
3. **Target PC**: run `Tools/Measure-Performance.ps1` on the Ryzen 5 5600G / RTX 3060.
4. **Release**: type `update push` in the relay window to offer Build 22. The release after it needs your approval. See `HANDOVER.md`.

## Known issues

- Canal edging leaves gaps at bridges, basins and wherever a road or building is close. Where a mapped towpath is drawn over the water's edge, the stone sits within the path.
- Traffic, pedestrians and trams are simple shapes and have no collision. Trams run on 23 mapped lines with an invented timetable.
- Box junctions, a few manholes, shopfronts, bays, balconies and murals are placed by rule, not surveyed. District boundaries are approximate.
- The phone browser is a separate borderless window that sits on the phone's screen, because Unreal 5.5's embedded browser runs without a sandbox here.
- 108 inner map cells have no mapped data. They get grass, bushes and trees.
- A blocked rider is still visible on the road.
- Heroes & Villains uses ten original characters. Marvel, DC, Invincible and The Boys characters need their owners' permission.
- Cars cannot be ridden.
- Bars and wheels bend on motorcycles only. Clinics and repair garages are map pins without buildings. Your own garage is a real building.
- Bus stands have an invented layout, and buses do not pull in to the marked bays.
- On foot, the bike is hidden and comes back wherever the rider remounts.
- AMD driver 22.20.27.09 on the test PC has known D3D12 faults, and an earlier long run ended in a device reset. Update it before long tests.

## Not yet checked by eye

A corner shop on a terrace, the Tyres row in the condition menu, and the Drive By pose while moving.

## Next engineering steps

1. For the next release, the steps in `docs/DEDICATED_SERVER.md`, after approval.
2. A Linux build of relay 1.4.0, if anyone hosts on Linux.
3. Long ride for memory growth, and measurements in rain and at night.
4. Cooperative use of the bus bays, if wanted.