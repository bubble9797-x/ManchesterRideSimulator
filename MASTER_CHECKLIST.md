# Master checklist

Every requirement in the original overhaul request, in its order. Updated 27 December 2026 on
`ride/offline-city-overhaul`.

| Mark | Meaning |
|---|---|
| `[ ]` | Not started |
| `[~]` | Partly done; the gap is stated |
| `[I]` | Implemented, not verified |
| `[V]` | Implemented and verified; the evidence is stated |
| `[B]` | Blocked; the reason is stated |

Evidence: **sim** = `Tests/SimTests`, **phone** = rendered offline check, **city** = city check,
**relay** = loopback relay check, **picture** = looked at in a rendered screenshot, **go** = Go and
Windows server tests, **pair** = native two-player test. A check proves what it asserts, not that a
feature looks good on every machine. "Verified" never means tested by a second person.

## 1. Manchester environment and living city

### Geographical data
- [V] Road layouts and intersections from OpenStreetMap: 405,466 route edges; geometry comparison (Node test, 26 Dec), picture
- [V] Roundabouts, alleys, slip roads, one-way streets: in the route graph with flags; Node test
- [V] UK left-hand traffic: sim (lane offsets), picture
- [~] Correct road widths and lane markings: tagged widths are used; untagged roads use class defaults. Edge lines stop at side roads (picture)
- [V] Double yellow lines: picture
- [V] Bus lanes: 471 matched edges, sim, picture
- [V] Box junctions: city, picture. Placement is inferred at signalled crossroads, not surveyed
- [V] Zebra crossings: picture
- [V] Pedestrian crossings and traffic lights: city (stops at red, none run, nobody crosses against green)
- [V] Cycle lanes: picture
- [V] Speed bumps: collision probe on Sherratt Street
- [V] Manholes and drainage grates: picture. A few manholes per central cell are invented
- [V] British road signs and street nameplates: city, picture
- [V] Metrolink tracks and overhead cables: picture
- [~] Tram stops and platforms: 152 mapped platforms, city, picture. None on viaducts, bridges or in tunnels
- [V] Data and licence limits respected: OSM attribution kept, public exteriors only

### Northern Quarter and Ancoats
- [V] Red-brick warehouses and mills: loading bays, hoists, stone bands; picture
- [V] Independent shops and cafés: fascias, glazing, awnings; picture. No real business names
- [V] Cobbled streets: picture
- [V] Rooftop chimneys, balconies and fire escapes: picture
- [V] Street art and urban decoration: abstract panels of our own on side walls; picture. They are raised flat shapes, and cover the windows behind them

### Deansgate, Spinningfields and Castlefield
- [V] Glass towers: picture
- [V] Commercial and luxury retail: canopies and fins on Spinningfields towers, including those in squares away from a road (picture)
- [V] Railway viaducts: brick piers from the bridge data; picture
- [V] Canals and narrowboats: picture. Water edges are jagged where the ground grid is coarse
- [V] Bridges and towpaths: mapped paths and decks; stone canal edges, mooring bollards, lifebuoys, benches and mileposts at invented positions (picture)

### Piccadilly and civic core
- [V] Shopping streets: shopfront kit; picture
- [V] Pedestrianised areas and squares: mapped paving; picture
- [V] Stone civic buildings: cornices and string courses; picture
- [V] Bus interchanges: where four or more stops lie together, long lettered stands with marked bays, as at Shudehill and Piccadilly Gardens (picture). The layout is invented, and buses do not pull in to the bays

### Suburbs and inner ring
- [V] Terraced houses, bay windows, garden walls, wheelie bins: picture (Moss Side)
- [I] Corner shops: about one in twenty terraced houses. The shopfront itself has been viewed, but not on a terrace corner
- [V] Tree-lined streets: mapped trees; picture

### Landmarks
- [V] Beetham Tower, Town Hall, Manchester Central: recognisable silhouettes; picture
- [V] Albert Square, Piccadilly Gardens, Piccadilly Station, Deansgate Square, Bridgewater Hall, Castlefield canals: built from footprints and roof kits (picture). Not compared with reference photographs
- [V] Every landmark has a road to arrive on: phone

### Atmosphere
- [V] Wet-road reflections, puddles and drying: phone, picture
- [V] Rain-slicked cobbles: shared wetness and lower grip (sim, picture on Castle Street at 20% wet)
- [V] Fog and storms with lightning: phone, picture
- [V] Steam from vents: phone, picture
- [V] Bus shelters, postboxes, bollards, telephone kiosks: picture
- [V] Street lighting and day/night cycle: picture
- [V] Overcast, drizzle, heavy rain, thunderstorm, sunny intervals: seven weather states with an automatic cycle

### Traffic
- [V] Hatchbacks, estates, vans, black cabs, double-decker buses: picture. Simple box models
- [V] Scheduled Metrolink trams: city, and a tram line test. 23 mapped lines, fictional timetable
- [V] Traffic light compliance: city, zero red lights run
- [V] Roundabout right of way: sim
- [V] Crossing awareness: city, zero unsafe crossings
- [V] Waiting for a clear exit before a junction: sim; 177 waits counted in a 70 s city run
- [V] Traffic density 0–100%: phone
- [V] Collision avoidance and distance-based spawning: city
- [V] No constant gridlock: city ("traffic flows on green")

### Pedestrians
- [V] On pavements and squares: city
- [V] At tram stops: waiting passengers on platforms; picture
- [V] Wait at crossings: city
- [V] React to nearby vehicles: probe run, 29 people stepped aside
- [V] Respond to events: umbrellas in rain (picture); 16 people stopped to look at a scripted crash, and walking rose from 1.28 to 1.56 m/s in heavy rain (counted in a 70 s city run)
- [V] Pooling, distant level of detail, distance-based updates: phone (pool limits)

## 2. Drive By
The mode is fictional: energy guns that drain a shield. Alone it is against drones, online against other riders. The owner
asked for the online part on 28 December 2026, which replaces the earlier "strictly single-player" rule.

- [V] Exclusive to its own mode: sim (rules table), phone (5 isolation checks), relay
- [V] Six tool classes with separate range, spread, cost and effect: sim
- [V] Responsive feedback: hit flash, break-up, reticle; picture
- [I] Sound design: synthesised cues; not listened to
- [V] Non-graphic effects: picture
- [V] Switching and radial menu: sim (cycling), picture (wheel)
- [V] Optional slow motion: sim, picture (focus drains)
- [V] Upper-body blend, IK and head tracking: picture
- [~] Speed-dependent adjustments: the arm draws in, the body tucks and the hand shakes more with speed (sim; not viewed while moving). First-person view of the tools: held low on the right (picture)
- [V] Central mode manager: `Sim/PlayMode.h`, sim, phone
- [V] Separate input, HUD, tools, trainer rows, progress and save: phone
- [V] Everything disabled at once on leaving: phone
- [V] Assets loaded only while the mode is on: spawned and destroyed with the mode; phone checks the actor, memory use not measured
- [V] Between riders, only in Drive By servers and never in free roam: three clients (13, full match 16), go. Old combat packets are still ignored
- [~] Online feel at speed and over a real internet connection: checked on one PC only
- [V] No trainer, slow motion, NPC gun or getting off the bike online: sim, three clients

## 3. Condition, recovery and damage

### Rider
- [V] Impact strength, direction, relative velocity, region, recovery progress: sim, phone
- [V] Dirt and scuffs on clothing: phone. A tint, not torn cloth
- [V] Injury animation: hunched torso, nursed arm, and a limp on foot (sim, phone, picture). Walking itself was blocked by the ground until this pass
- [V] Visual-effect intensity and accessibility settings: phone
- [V] Recovery over in-game hours, longer for worse injuries, saved between sessions: phone
- [V] Clinics: phone. Map pins without buildings
- [V] Trainer reset: phone

### Motorcycle
- [V] Deforming fairings, tank, guards, exhaust, screen, levers: automation across the catalogue, phone
- [V] Mirrors, plate, indicators and screen come off: sim, phone (loose parts appear and are restored)
- [V] The loose part thrown clear: picture and log, two scripted 25 m/s wall impacts through the normal crash code. It is a plain block, not the real part shape
- [V] Handlebars and wheels: wear affects handling; motorcycle bars bend on each side with the hands, levers and mirrors, and rims dent and buckle (sim, panel test, picture). Bicycle and scooter meshes do not bend
- [V] Suspension, steering, alignment, grip, brakes, engine wear: sim
- [V] Tyre condition: a separate value worn by distance, slides and burnouts, costing up to 18% of grip, saved and cleared by repair (sim, phone). The menu row has not been viewed
- [V] Smoke and fluid leaks: phone
- [V] Scraping sparks: earlier hardware run
- [V] Headlight dims and fails: beam and lens both go out (sim, picture)
- [V] Repair garages and complete repair: phone (geometry matches the original exactly). Fictional map pins

## 4. Trainer and cheat codes
- [V] F5, rebindable; keyboard, mouse and controller navigation: phone. No physical controller tried
- [V] `SINGLE_PLAYER_OFFLINE` compile-time and runtime guard: sim with both values, relay
- [V] Player: invincibility, stamina, ragdoll, recovery, reset, clean clothes, walk speed, jump: phone covers stamina, reset and codes; the others were read in code
- [V] Drive By category only in that mode, reset on leaving: phone
- [~] Vehicles: spawn motorcycles, repair, indestructible, grip, suspension, mass, drift, stunt help. **Cars cannot be ridden**: the simulation is for two wheels
- [V] World: clock, freeze, weather, traffic, pedestrians, trams: phone
- [V] Physics and camera: time scale, gravity, free camera, photo mode, field of view: phone
- [V] Teleport to 11 landmarks with validated arrival: phone
- [V] Typed codes, rebindable, with notices, ignored in text fields: phone

## 5. Smartphone and media
- [V] P key, raise and lower, first-person view, handset model, camera restore: phone
- [V] Mouse and controller input, surroundings visible, optional blur, rain on the screen: phone, picture (blur)
- [V] Stationary use only: sim rules, phone
- [V] Home screen with browser, Apple Music, radio, settings, map, vehicle; status bar, clock, themes: phone
- [V] Browser: address bar, tabs, history, refresh, bookmarks, saved session (WebView2 self-test)
- [~] Browser on the phone screen: since Build 17 its window sits exactly on the phone's screen (picture, and -MRWebCheck). It is still a separate window. Unreal 5.5's embedded browser runs without a sandbox on this machine, which the request rules out ("respect normal browser security protections")
- [B] Apple Music sign-in and playback: needs the owner to sign in with their own Apple account. **Not claimed to work**
- [B] Apple Music track title and volume control: the web player gives another program no supported way to read or set them. MusicKit needs a paid Apple developer identity
- [V] External-browser fallback: phone
- [V] Four fictional stations, three tracks each, announcements, switching: sim (audio signal), phone
- [I] Speaker position, helmet filter, separate volume, station fades: not listened to
- [V] P, N, L, F5; working with the phone closed; track notice; ignored while typing: phone
- [V] Playable without internet: every check here runs offline

## 6. Performance and architecture
- [V] CPU, GPU and memory measured: `Tools/Measure-Performance.ps1`, results in `docs/PERFORMANCE.md`
- [B] Target PC (Ryzen 5 5600G, RTX 3060): not available here. Measured on a slower PC
- [V] Instancing, pooling, asynchronous cell loading, distance-based AI, traffic detail levels
- [V] Texture streaming, shadow and reflection scaling, five presets including Custom
- [~] World Partition, HLOD, Nanite: assessed and not used. The city is generated at run time in 256 m cells, and these need meshes built in the editor. See `docs/PERFORMANCE.md`
- [~] Niagara scalability: effects are small procedural batches with their own intensity setting, not Niagara
- [~] Modules: separate files and classes with the simulation free of engine code, but one Unreal module

## 7. Settings and controls
- [V] Rebindable controls; phone, media, trainer keys: phone
- [V] Drive By controls and settings visible only in that mode
- [V] Traffic, pedestrians, weather, effects, damage, recovery, camera, radio, accessibility, graphics
- [V] Existing settings kept: additive save fields, legacy damage import (phone)

## 8. Testing
- [V] Mode isolation and transitions: phone, relay
- [V] Traffic, pedestrians and streaming: city
- [V] Collisions, repairs, persistence, save and load: sim, phone
- [V] Trainer, codes, phone camera, media keys: phone
- [V] Relay, voice, update transfer, combat rejection: go
- [V] Native host and join: pair
- [~] Browser interaction: companion self-test only, not driven from the phone by hand
- [B] Apple Music: see section 5
- [~] Update from Build 3 and later to Build 15: offers to builds 1 to 14, a full download with the Build 3 protocol and real upgrades from installers 4 to 14 pass on this PC. The public records match. The Build 3 game itself is not on this PC and was not run
- [V] Shipping package: commit ba6924a8 compiled, packaged and passed the staged launch check with a disposable profile. A private test package, not an installer

## 9. Deliverables
- [V] 1 Architecture document: `docs/ARCHITECTURE.md`, `docs/OVERHAUL.md`
- [V] 2 Source, 3 assets and configuration: this branch
- [V] 4 OSM pipeline: `Tools/geo_pipeline/README.md`
- [V] 5 Controls and settings: in game, `docs/CONTROLS.md`
- [V] 6 Changelog: `CHANGELOG.md`
- [V] 7 Benchmarks: `docs/PERFORMANCE.md`
- [V] 8 Known issues: `docs/OVERHAUL-NEXT.md`
- [V] 9 Build and run: `docs/OVERHAUL.md`
- [V] 10 Extension notes: `docs/OVERHAUL.md`, `docs/SERVICE.md`

## Release gate (Build 15)
- [V] Shipping client, server and installer built from 4338c3a7
- [V] Installer, update and checksum tests: all pass, including both public records and the live relay
- [V] Owner's approval to release, 27 December 2026

## Menus and friends (27 December 2026)
- [V] All menus redesigned to the V2 designs, every earlier setting kept: 45 checks, 34 pictures (`docs/MENUS.md`)
- [V] Friends, requests, blocking and ride-outs: Go tests, three editor clients, two packaged clients
- [B] Physical controller: simulated input only

## Build 17 request (27 December 2026)

- [V] Candidate packaged, upgraded from 11 older installers, relay swap and rollback rehearsed: `PROGRESS.md`
- [V] Released 28 December 2026 with the owner's approval; live offers checked from Build 3 up

- [V] Build 18, multiplayer Drive By: released 28 December 2026 with the owner's approval; live offers checked from builds 1 to 17
- [B] Build 18 between two PCs over the internet, and a signed-in rider on the live server: not tested
- [V] Build 19 candidate: packaged, upgraded from 13 older installers, relay swap and rollback rehearsed: `PROGRESS.md`
- [V] Build 19 released 29 December 2026 with the owner's approval; live offers checked from builds 1 to 18
- [B] Build 19 between two PCs over the internet, and a signed-in rider on the live server: not tested
- [V] Build 20 candidate: packaged, upgraded from 14 older installers, offered by relay 1.6.0 on a copy of the live data: `PROGRESS.md`
- [B] Build 20 release: not needed, Build 21 contains it
- [V] Build 21 candidate: packaged, upgraded from 15 older installers, offered by relay 1.6.0 on a copy of the live data: `PROGRESS.md`
- [B] Build 21 release: not needed, Build 22 contains it
- [V] Build 22: packaged, upgraded from 16 older installers, offered by relay 1.6.0 on a copy of the live data: `PROGRESS.md`
- [~] Motorways clear and joined level: 46 bumps in 91 km, 1 of 40 cm or more (147 in Build 21): `PROGRESS.md`
- [~] Bridges and underpasses on ordinary roads: 29 places in one twelfth of the county, 59 in Build 21; 13 are in one car park building: `PROGRESS.md`
- [V] Petrol station roofs, car ports and canopies can be ridden under: pictures
- [V] Bike does not hang in the air at kerbs: sim, 72 rides and 12 times parked in the editor build

Extra evidence words: **heroes**, **garage**, **models**, **park** = headless checks in `Tools/Test-OfflineOverhaul.ps1` or the
`-RideCheck` park run; **three clients** = `Tools/server/test_friends.ps1` on a throwaway relay.

- [V] Phone browser on the phone's screen, without closing the game's window: WebView2 self-test, `-MRWebCheck` (5), picture
- [V] Traffic can be switched off: phone
- [V] Drive By back in the menu, with gun parts: phone, heroes, picture
- [V] No blank areas: every mapped cell filled, 23 tram lines, rail viaducts, homes, shops, gardens, countryside; picture at sampled places, not every street
- [V] Riding display and menus in one style: menu check, 37 page pictures
- [V] Workshop parts and conversion kits: sim, models, picture
- [V] Dirt park with trails, jumps and ramps: park, picture
- [V] Each vehicle has its own model: models, picture of all 31
- [V] Memorial and poster: picture
- [V] Ragdoll, injuries, self-destruct: phone, picture
- [V] Heroes & Villains, solo and between riders: heroes, three clients (14). Original characters, not Marvel, DC, Invincible or The Boys
- [V] Host a server from the game: three clients (16)
- [V] NPC gun in Drive By and solo Heroes & Villains: heroes
- [V] Own garage with floors, ramp, stairs and door: garage, picture
- [V] Getting off, walking, sprinting, jumping; blocked in Drive By: phone, picture
- [V] New logo, phone launcher: picture