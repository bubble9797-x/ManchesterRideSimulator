# Changelog

## 0.22.0, Build 22 (30 December 2026)

- Motorways are smooth to ride. They climb gently to bridges and embankments instead of starting with a short steep ramp, and lanes that run beside another carriageway no longer have a step along the edge.
- The bridge over the M6 slip road near North Ashton no longer hangs over the lane, and the walls of raised motorways keep out of the roads beside them.
- Petrol station roofs, car ports and other canopies are open again, so you can ride under them. Since Build 19 each one had been a solid block.
- Buildings leave an opening, or stop at the roof, where a road on a ramp or a bridge runs into them.
- Streets blend into the raised roads they join instead of ending at a ledge.
- Trees no longer stand on paths that cross from one map square into the next, and pavements stop where a road goes down into an underpass.

## 0.21.0, Build 21 (not released on its own, part of Build 22)

- Motorways are far clearer to ride. Bridge ends, parapets, walls, lamp posts and trees no longer stand in the lanes, and where two carriageways or a slip road meet they join level instead of with a wall or a drop. Some short steep bumps are left.
- Roads that cross from one map square into the next know about each other, so a bridge or slip road no longer stops or floats at the border.
- Kerbs, pavements and the edges of roads follow the ground and the road beside them instead of hanging in the air.
- The bike no longer hangs in the air when you ride on or off a kerb or park across one. One wheel can drop over an edge, and the bike tips with it.
- Traffic drives on the road surface that is really there.

## 0.20.0, Build 20 (not released on its own, part of Build 22)

- Fast travel to your waypoint works in multiplayer free roam: T on the map, or Fast travel in Map & activities. It lands on a clear road near the marker. Matches and timed routes still refuse it, and a server with `allow-player-teleport=false` does too. No server update is needed.
- Your garage is marked on both maps, and Map & activities has a row that sets a waypoint to it.
- Trams stop at the real stops across the county, at 152 mapped platforms instead of four, with people waiting on them.

## 0.19.0, Build 19 (29 December 2026)

- Bridges have room under them. Roads and railways climb to them on banks and ramps, and underpasses and tunnels go under the street with lit, walled ramps. No road is under water any more.
- Motorways have three lanes of moving traffic, and the sat-nav uses them for motorbikes. Bicycles, scooters and dirt bikes are still kept off.
- Whole windows on every building, and heights that vary from house to house and street to street.
- A dropped connection brings you back to the server you were on, with its password, also when the server restarts. If you were the host, your server opens again. A kick does not bring you back.
- Saves are checked, written safely and backed up. A damaged save is put aside and the backup is used.
- New riders start with a name like Rider123 instead of the name of their Windows account.
- `/tp` is off during matches except for operators, and riders who blocked each other cannot use it to find each other.
- Heroes & Villains starts from zero when everyone has left.
- Private messages stay out of the server log. Wrong passwords no longer lock out the real owner. Accounts are backed up every day for two weeks. Needs relay 1.6.0.
- Grass is matt in dry weather, and number plates clear the back wheel.

## 0.18.0, Build 18 (28 December 2026)

- Drive By with other riders: a game type of its own on the Manchester server, apart from free roam. Everyone stays on the bike and plays for themselves, first to ten. Needs relay 1.5.0.
- The server always has a place open for Drive By and one for Heroes & Villains, so neither needs a host. Riders can also host Drive By on their own server, with a password.
- Every gun is open to everyone online, and the parts from the gun bench work there. The server checks aim, range, rate and charge of each shot, keeps the shields and counts the score.
- Solo Drive By is unchanged. The trainer, slow motion and the NPC gun stay out of matches between riders.

## 0.17.0, Build 17 (28 December 2026)

- New MR// logo in the game, splash screen, icons and installer.
- Every vehicle has its own model. Dirt bikes, scooters and road motorbikes have shaped frames, tanks, seats, fairings and mudguards.
- Workshop: motor, suspension, tyres, brakes, lighter parts and gearing. Pedal bikes take four electric conversion kits, which show on the bike.
- Get off the bike anywhere outside Drive By, with walking, sprinting and jumping animation.
- Your own three-floor garage on Faraday Street, with a ramp, stairs, a door and 24 bays.
- Heroes & Villains: ten original characters, three against three, solo or between riders on a player server.
- Host a server from inside the game. It appears in everyone's server browser and needs no other program. Needs relay 1.4.0.
- Drive By gun bench with parts for each gun, and a gun that spawns people. That gun also works in solo Heroes & Villains.
- Injuries with blood, broken bones and lost limbs after hard crashes, and a physics ragdoll. Settings has Off, Blood and Full.
- Self-destruct, in More or by holding K.
- Traffic can be switched off without losing the chosen amount.
- The phone has a launcher with widgets and a dock. Its browser sits on the phone's screen, with tabs, and no longer closes the game's window.
- New riding display in the style of the menus.
- The whole county is built up: homes and shops on main roads, gardens, bus and cycle lanes, lamps, hedgerows, moorland, trams on 23 lines and rail viaducts.
- Bigger dirt park with trails, jumps and ramps. A memorial and a poster to find.


## 0.16.0, Build 16 (27 December 2026)

- Rider Down keeps the fall in view, shows how long until automatic recovery and displays the current manual respawn binding. Recovery timing is unchanged.
- Run Over shows the wave, points, personal best and retry prompt at the end of a solo Drive By run.
- Prompts respect the text size setting. Turn off menu movement or camera effects to skip the entrance animation.
- Uses the existing Windows relay 1.3.0. No new account data, map or vehicle assets.

## 0.15.0, Build 15 (27 December 2026)

- Redesigned every menu: new home, garage, rider, map, controls, multiplayer, more and settings pages with icons, live previews, sections, search and colour swatches. Mouse, keyboard and controller all work everywhere.
- Added a zoomable county map to the menus, menu text size, a menu movement switch, and key rebinding that swaps clashing keys.
- Added friends on the Manchester server: requests by name or from the rider list, online status, notices, blocking, and ride-outs with a shared meeting point. Needs relay 1.3.0. See docs/DEDICATED_SERVER.md.
- Rebuilt Drive By as its own solo mode: drones, six energy tools with unlocks, a tool wheel, optional slow motion and separate progress, controls and trainer options. Nothing from it stays loaded in other modes.
- Added four radio stations with three tracks each and news bulletins, helmet and bike-speaker sound, and N to skip.
- Added thunderstorms with lightning (can be turned off), steam from street covers, clearer storm daylight and brighter street lights.
- Added rider stamina, landmark discovery for the teleport list and more accessibility settings.
- Added street-level building detail: bay windows, doors, garden walls, bins and chimneys on houses, shopfronts, warehouse loading bays, fire escapes and painted walls, balconies, tower canopies, stone cornices and moored narrowboats.
- Added yellow box junctions, clean UK asphalt, and edge lines that stop at side roads. Mapped footways no longer cover the road.
- Cars wait for a clear exit before entering a junction. Pedestrians step aside from a fast rider, stop to look at a crash, use umbrellas in rain and wait on tram platforms.
- Mirrors, plate, indicators and screen now come off a badly damaged motorcycle, and the headlight dims and fails. Repair restores them. An injured rider hunches, nurses a hurt arm when stopped and limps on foot.
- Fixed getting off the bike: walking was blocked by the ground, S did nothing and there was no way to turn. The rider now walks with moving arms and legs, climbs kerbs, follows slopes and limps when hurt.
- Smoothed the edges of canals, ponds and grass. Canals have stone banks, bollards, lifebuoys, benches and mileposts.
- Groups of bus stops now have long stands with marked bays.
- Motorcycle handlebars and wheels bend when damaged, tyres wear separately and lose grip, and a failed headlight no longer glows.
- Office towers standing in squares now have their entrance canopies. In first person, the Drive By tool no longer covers the view.
- Added Tools/Measure-Performance.ps1 for repeatable frame-time measurements.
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
