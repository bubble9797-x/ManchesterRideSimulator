# Known issues and remaining work

Updated 27 December 2026. `MASTER_CHECKLIST.md` lists every requirement and its state.

## Needs the owner

1. **Apple Music**: sign in on the phone's web page with your own account, then check playback with the phone closed.
2. **A real controller, headphones and a person riding**: sound balance, vibration and feel have not been judged by anyone.
3. **Target PC**: run `Tools/Measure-Performance.ps1` on the Ryzen 5 5600G / RTX 3060.
4. **Release**: Build 15 has not been built, numbered or approved.

## Known issues

- Water edges are jagged where canals and ponds cross the coarse ground grid.
- Traffic, pedestrians and trams are simple shapes and have no collision. Trams run on one central section with an invented timetable.
- Box junctions, a few manholes, shopfronts, bays, balconies and murals are placed by rule, not surveyed. District boundaries are approximate.
- The browser opens in its own window rather than on the phone screen, because Unreal 5.5's embedded browser runs without a sandbox here.
- Cars cannot be ridden.
- Handlebars and wheels do not visibly bend. Clinics and garages are map pins without buildings.
- Bus interchanges have shelters but no station layout. Towpaths have no furniture.
- AMD driver 22.20.27.09 on the test PC has known D3D12 faults, and an earlier long run ended in a device reset. Update it before long tests.

## Not yet checked by eye

Fire escapes, murals, corner shops, umbrellas, people on tram platforms, a part falling off in a real
crash, injured posture, Drive By in first person, and wet cobbles.

## Next engineering steps

1. Shipping client from this commit, then a staged check with a disposable profile.
2. Windows and Linux servers, installer, checksum files, and update tests from Build 3 upward.
3. Long ride for memory growth, and measurements in rain and at night.
4. Smooth water edges in BuildCell.