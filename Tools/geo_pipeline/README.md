# Geo pipeline: OpenStreetMap → game cells

Plain Node.js (≥ 18). No npm packages.

| Step | Command | Output |
|---|---|---|
| 1. Boundary | `node fetch_osm.mjs --boundary` | `data/raw/boundary.json` (OSM relation 88084) |
| 2. Download | `node fetch_osm.mjs --bbox S,W,N,E` or `--all [--tile 3000]` | `data/raw/tile_*.json` (cached; re-runs skip existing tiles) |
| 3. Process | `node process_osm.mjs --install [--cell 256]` | `../../Content/GeoData/cell_X_Y.json` + `manifest.json` |
| 2b. Full county (fast) | `node pbf_to_tiles.mjs` after downloading the Geofabrik extract (below) | `data/raw/tile_pbf_*.json` (same format as step 2) |
| 2c. Terrain | `node fetch_terrain.mjs` | `../../Content/GeoData/terrain.bin` (16 m grid, int16 dm) |
| 3b. Road graph | `node make_routes.mjs` | `../../Content/GeoData/routes.bin` (including closed roads) |
| 4. Signals | `node make_signals.mjs` (after step 3b) | `../../Content/GeoData/signals.bin` (stop lines, junction phases, crossings) |
| Test | `node test_signals.mjs` | signals.bin against routes.bin |
| 5. Signs | `node --max-old-space-size=4096 make_signs.mjs` (after step 4) | `../../Content/GeoData/signs.bin` (nameplates, give way, speed limits, no entry) |
| Test | `node test_signs.mjs` | signs.bin against routes.bin |
| Test | `node test_geo.mjs` | projection checks |
| Test | `node test_terrain.mjs` | heights vs published spot heights |
| Test | `node --max-old-space-size=4096 test_ground.mjs --cells 3000` | no-phasing checks (port of MRGeoWorld ground/road/building rules) |

**Projection:** Transverse Mercator (WGS84) centred on Manchester Town Hall,
identical to `Source/ManchesterRide/Sim/GeoProjection.cpp`. Output is in Unreal cm,
+X east, +Y south.

**What processing does:** de-duplicates features that cross tile edges; drops
features outside the county boundary; classifies roads (motorway → steps) with
widths, lanes, oneway, roundabouts, bridges, tunnels and layers; maps OSM
`surface` to the game's 8 physics surfaces; gives buildings heights (from
`height` or `building:levels`, otherwise UK-typical defaults by type) plus style,
roof and material; classifies land use (parks, woodland, water, industrial, car
parks…); flags landmarks; splits everything into 256 m cells.

**Validation report** (in `manifest.json`, printed after processing): boundary
area against the official 1,276 km², extent, road km, motorway refs found,
building counts.

**Full county (what the game ships with):**

```bash
curl -L -o data/pbf/greater-manchester-latest.osm.pbf https://download.geofabrik.de/europe/united-kingdom/england/greater-manchester-latest.osm.pbf
node pbf_to_tiles.mjs
node fetch_terrain.mjs
node --max-old-space-size=10000 process_osm.mjs --install
```

About 5 minutes in total. `process_osm.mjs` keeps `terrain.bin` and replaces the cells.
Run `fetch_terrain.mjs` before processing: bridge deck heights come from it.
(`fetch_osm.mjs --all` still works but makes ~200 Overpass requests and takes hours.)

Licence: OSM data © OpenStreetMap contributors, ODbL 1.0. `data/raw` is a download
cache and isn't committed.

### Testing a candidate graph

From this directory, use fresh paths in a scratch directory. Keep the original
graph for the second argument of test_loops only when comparing the original
pre-loop graph with the same cells. Otherwise omit that argument.

```sh
node make_routes.mjs --output=../../Saved/candidate.bin
node test_loops.mjs ../../Saved/candidate.bin
node test_traffic.mjs ../../Saved/candidate.bin
node make_signals.mjs --routes=../../Saved/candidate.bin --output=../../Saved/signals.bin
node test_signals.mjs ../../Saved/signals.bin ../../Saved/candidate.bin
node --max-old-space-size=4096 make_signs.mjs --signals=../../Saved/signals.bin --output=../../Saved/signs.bin
node test_signs.mjs ../../Saved/signs.bin ../../Saved/candidate.bin
```

Install all three validated binaries together in Content/GeoData. The loop
test uses Bollin Square in the Greater Manchester cells as a regression case.

### Transport survey

Run `node pbf_to_tiles.mjs ../../Saved/greater-manchester-latest.osm.pbf --transport ../../Saved/transport.geojson`
with a fresh output path. This mode leaves the raw tiles alone. It exports
OSM nodes and ways in longitude/latitude order, excluding relations. Bus
tags include negative and directional values, so filter them and match the
source geometry to shipped roads before placing lanes.

Run `node add_rail_decks.mjs` (rail bridge heights), `node make_trams.mjs`, `node make_transit.mjs ../../Saved/transport.geojson`
and `node make_tram_lines.mjs` (tram services over the whole county). The first and last take `--check`.
Append `--check` to either command to compare against committed data without writing.
The overlay selects explicit left/right lanes by OSM way and cell, checks direction
and allows 75 cm positional drift. It skips bridge and tunnel roads. Platform rings
near the pilot tracks are adjusted for the game tram width, sampled at most 25 cm
apart, and rejected below 135 cm clearance. Inspect the resulting mesh and both
stop positions visually when changing route geometry. Stops are measured along
each directed track in cm and the service timings are fictional.

Regenerate transit.json after changing routes.bin or the road cells. The importer
matches directed segments and reserves a side only for fully matched edges.
MRCityPool checks geometry before using edge IDs. Mixed or ambiguous edges
can retain markings without routing restrictions. No time-of-day rules are inferred.

### Street furniture and traffic calming

Use the same Greater Manchester OSM PBF as the other layers. From the project root,
choose an unused intermediate filename. The transport export refuses to overwrite it.

~~~powershell
node Tools/geo_pipeline/pbf_to_tiles.mjs Saved/greater-manchester-latest.osm.pbf --transport Saved/roadsQA.geojson
node Tools/geo_pipeline/make_street_details.mjs Saved/roadsQA.geojson
node Tools/geo_pipeline/make_street_details.mjs Saved/roadsQA.geojson --check
~~~

The final file stores only projected centimetre coordinates and numeric classes
for point features in available cells. Keep the version and class order in sync
with FStreetDetails in MRGeoWorld.cpp. The source is © OpenStreetMap contributors
under ODbL 1.0. Preserve the attribution and provide the derived data on distribution.

At stream time each 256 m cell selects its own points. Posts need 35 cm road
clearance. Ironwork needs space inside the road and has no collision. Raised
asphalt uses the existing ground collision layer, skips bridges and tunnels and
requires a centreline within 80 cm. Shapes and heights are game approximations.
The imported point count is an upper bound, not the number visible in game.
Use -MRCityCheck -MRStreetCheck -NoMenu -StartLatLon=53.485864,-2.229647
with a fresh -UserDir and run at least 25 game seconds for the Sherratt Street probe.
