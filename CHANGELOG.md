# Changelog

## Unreleased — offline city branch

- Added directional motorcycle wear, deforming body panels and fittings, and a repair path that restores original geometry. Heavy damage can show mist and fluid drops. Effect intensity also controls these visuals.
- Added offline drift under power and stunt balance and landing assistance to the trainer. Overrides clear on multiplayer entry.
- Added a phone case, camera blend and right-hand pose. Phone notifications share the footer. The screen still uses the HUD and the browser runs in its own window.
- Added a streamed street detail layer for speed humps, bumps, cushions, bollards, drain grates and manhole covers.

- Added four raised platform footprints along the central tram shuttle and two scheduled stops per direction. Existing one-stop data remains readable.
- Added red bus lanes with white boundaries. On 471 matched route edges, traffic accounts for lane reservations at spawn and when choosing its next road. Pedestrians now approach corners before crossing.
- Added separate recovery timers for five estimated impact regions. Jacket dirt persists until washed, independently of healing. Fixed repeated application of the walking penalty when trainer support is compiled out.
- Added four fictional solo service stops. Use Rider condition & repairs to route to the nearest green G, then park within 35 metres for a repair and wash. Mobile repair remains available.

- Restored 674 closed road sections to the routing and traffic graph, including Bollin Square. All existing road edge IDs are preserved.

## 0.9.0 · Build 9

- Added 30 procedural tricks with blended IK targets, category restrictions, steering and body rotations, a three-page wheel and six saved quick slots.
- Added optional local freestyle scoring, personal best, session count, relay points and session leader score. Fixed direct switches losing the previous held wheelie gesture.
- Added reliable stunt change messages, late-join state and cancellation. The regular movement packet size is unchanged.
- Moved camera and replay off the same controller input. Both are available in the wheel and through rebinding.
- Added catalogue pose tests, a simulation regression test, relay validation tests and a two-peer transfer test for selection, scoring and cancellation.

## Build 8

Chaos rider crashes with impact marks and follow camera, sustained fender scrapes with brake recovery, expanded dirt circuit and progression lanes.

## Build 7

Optional Drive By pulse tag, proximity traffic prioritisation, map updates for distant riders, scrolling roster and paged pings. New relays support an uncapped default while explicit existing limits remain intact.


## 26 December 2026 | Local overhaul preview

Since 36958f19, tightened offline restrictions and parking, fixed missed crash samples, added component damage and repairs, updated traffic and walkers, introduced a short tram service, added trainer shortcuts, phone apps and optional Windows browser support, free camera, photo controls, adjustable gravity, storms and wet roads. See docs/OVERHAUL-TESTS.md.

Added working traffic lights at mapped signals, with stop lines, controlled crossings, cars that queue at red and pedestrians who use crossings. Traffic, pedestrians and trams now show their colours.

Added street nameplates, speed limit, no-entry and give-way signs, with give-way road markings.
