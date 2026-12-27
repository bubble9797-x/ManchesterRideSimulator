# Performance measurements

Measured on 27 December 2026 with `Tools/Measure-Performance.ps1`, which uses Unreal's CSV profiler.

**These are not results for the target PC.** The target is a Ryzen 5 5600G with an RTX 3060 12 GB. The
test PC is a Ryzen 3 2300X with a Radeon RX 570 4 GB and 16 GB of RAM, on Windows 10. No frame rate
is claimed for the target.

## Method

Unreal Editor Development build run as a game, 1920x1080, vertical sync and frame cap off, sound off,
cloudy weather. Traffic and pedestrians at 100%. After loading and a 12-second wait, 900 frames are
recorded while a camera turns and drifts along the street. Each run uses a new profile. A Shipping
build normally runs faster than this, but has not been measured.

## Presets, near Piccadilly Gardens

| Preset | Average fps | Median frame | 99th percentile frame | Game thread | GPU | RAM (peak) |
|---|---|---|---|---|---|---|
| Low | 100.9 | 9.8 ms | 13.5 ms | 3.8 ms | 8.6 ms | 3.5 GB (3.9) |
| Medium | 58.4 | 17.1 ms | 20.6 ms | 3.6 ms | 15.8 ms | 3.5 GB (4.2) |
| High | 31.4 | 31.1 ms | 46.1 ms | 4.9 ms | 30.0 ms | 3.7 GB (4.5) |
| Ultra | 21.3 | 45.7 ms | 65.3 ms | 5.4 ms | 44.7 ms | 4.1 GB (5.3) |

The graphics card is the limit at every preset. Riding, traffic, pedestrians and trams together stay
under 5.5 ms of game thread time. These four runs were made before the street detail below was
slimmed down. On this PC, Medium is the sensible choice.

## Cost of the street-level building detail

Medium, in the densest terraces measured (53.4500, -2.2290). `-MRNoFronts` leaves the detail out.

| | Average fps | 99th percentile frame | RAM (peak) |
|---|---|---|---|
| Without detail | 57.4–58.2 | 23.4–25.2 ms | 3.1–3.2 GB (3.5) |
| First version | 56.5 | 39.0 ms | 3.8 GB (4.4) |
| Final version | 57.2 | 23.5 ms | 3.5 GB (4.1) |

The first version cost too much memory. Hidden faces were removed, the limit per cell was cut from
2,600 to 1,800 boxes, and dense estates now mix detailed and simple houses. One run each, so small
differences in fps mean nothing. The final version later gained front faces missing from some
boxes in the measured build. That moves faces rather than adding any.

## After the canal, bus stand and walking work

Medium, later on 27 December 2026, one run per row.

| Place | Average fps | 99th percentile frame | RAM (peak) |
|---|---|---|---|
| Piccadilly Gardens, run 1 | not recorded | 20.8 ms | 3.7 GB (4.4) |
| Piccadilly Gardens, run 2 | 58.4 | 20.4 ms | 4.0 GB (4.8) |
| Castlefield canals | 52.7 | 21.9 ms | 3.7 GB (4.5) |

Speed at Piccadilly Gardens matches the earlier 58.4 fps. Memory reads 0.2 to 0.5 GB higher than the
earlier 3.5 GB, but two identical runs differed by 0.3 GB, so the real cost is not known. Castlefield
was not measured before the change.

## Not measured

- Total video memory in use. Unreal reported 222 MB of streamed textures; meshes and render targets are extra.
- Long rides, heavy rain, night, Drive By, multiplayer, and the Shipping build.
- Loading time.

## World Partition, HLOD and Nanite

Assessed and not used. All three work on levels and meshes prepared in the editor. This city is built
on the player's PC from 21,136 map files, in 256 m cells on worker threads, and only cells near the
rider exist. That already does World Partition's job. Nanite and HLOD would need every cell baked to
static meshes, which would add several gigabytes to a 486 MB installer and would mean re-baking after every map
change. If distant views become the limit, bake simplified far cells first.