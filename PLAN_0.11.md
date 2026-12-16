# Planetoids 0.11 · The liveliness update

Implementation handoff from 0.10.5. Work in the order below, with a playable build at each checkpoint. The values marked as starting points are tuning suggestions. Cosmic clouds and the Layer tool are stretch goals. Keep every change testable without the viewer where possible.

## Baseline

0.10.5 is source-only at handoff. Build it first and record the test results and timings. The dashed outer radius is now **4 × inner** for both natural sources and GRAIL. Account for this when laying out planets and measuring wakeups.

```sh
cmake --build build-06 -j6
ctest --test-dir build-06 -j5 --output-on-failure
```

Check the build exit status before running tests. Use the README's benchmark commands for comparisons. Record simulation, rasterization and upload time separately. Compare a settled ocean, orbit demo, sparse dust next to sleeping material, and the new ten-body scene at normal and far zoom. Use the same seeds, camera and tick counts. Keep particle movement, tool behavior, orbital integration and collision tests as baselines.

## 0.11.0 · Sky and liquid animation

- In `src/main.cpp`, draw the sky after clearing and before the world camera. Clip to the playable viewport. Add a **Starfield** toggle in D, on by default, with restore-default support. Show it only in normal view. Use the current flat background when disabled and in chunks/gravity. Check transparent empty pixels in both render paths.
- Start with deep navy (#0B1530), mostly tiny pale blue dots and a few larger four-pointed glints in ivory, peach, lavender and cyan. Use two or three tiled, seeded screen-space layers with different pan factors. Hash tile coordinates for stable placement, size, tint and flash phase. Keep sizes in screen pixels across zoom, avoid popping at tile edges, and draw only visible tiles. Give sparse glints short, staggered pulses. Optional clouds can use one slowly scrolling low-resolution noise texture at very low opacity.
- Give water and oil a subtle exchange of light and dark accents. Start with a small subset of seeds and a smoothly changing signed brightness offset with balanced phases. Use a visual clock independent of physics and simulation RNG. Keep material, occupancy, handles, visual seeds and chunk sleep intact.
- Share the color routine across `Palette.hpp`, `ChunkRenderer.hpp` and `WorldPixels.hpp`. Cached tiles currently flag Adamantite for animation. Avoid uploading every ocean tile at 24 Hz. Start with a separate slow liquid frame key (4–6 Hz) and animate only visible tiles with accents. If upload cost dominates, use a shader or sparse overlay. Keep liquid blob edges stable.
- Verify by panning, zooming across the renderer switch, pausing, toggling blobs, switching views and restoring defaults. Extend `tests/viewer_pixels.cpp` to check color variation, stable alpha and unchanged simulation revision. Verify sleeping water animates without scheduling it.

## 0.11.1 · Dust and local wakeups

1. In `Orbits.cpp`, add a tiny bounded, smooth lateral wander to unbound mobile grains in open space. Use visual seed and tick to interpolate between deterministic offsets, starting around ±0.5 cells over 30–90 ticks. Apply the **difference** of successive offsets to fractional travel. Accumulating random acceleration would eventually launch stationary dust. Keep stored ballistic velocity intact, use normal occupancy checks, and discard residual wiggle on capture. Ensure stationary dust reaches the movement path before the zero-velocity return. Keep solids, owned grains and body integrations out of this path.
2. In `ChunkGrid.cpp`, distinguish a chunk keeping itself awake from a change that invalidates a neighbor. Today `updateSleep` expands every changed flag by the whole search halo. Track distinct mobile handles active per chunk per tick, saturating at 10. Count movers and pending fractional motion, not total occupants. For 1–9 active grains, keep the local chunk scheduled and propagate actual changed bounds expanded by the relevant search reach. For 10+, unknown bounds, global edits or setting changes, retain conservative wakeups. A small moving patch beside a boundary must still wake reachable neighbors.
3. Audit `WorldGrid::disturb`, `wakeInteractions`, `Simulation::step` and both sides of transfers. Handle overlapping local grids, moving fields, vacancies and search invalidation. Keep render dirtiness separate from sleep. If visual jitter alone would repeatedly wake a dense planet, isolate that part in rendering.
4. Extend `tests/chunk_sleep.cpp` and `tests/orbits.cpp`. Cover one idle dust grain for 1,000 ticks, slow launched debris, capture, a lone twitching drop, 9 vs 10 movers, interior vs boundary edits and a long liquid search crossing a seam. Assert bounded wander, no secular drift, conservation, and distant sleeping chunks. Compare scheduled counts and timings to baseline.

## 0.11.2 · Materials

Append stable IDs after GRAIL (8). Before adding any, replace the nine-entry mass array in `BodyEditor.hpp` with a bound derived from the material enum. Audit all switches, array indices, category scrolling, tile text contrast, brush painting, erasing and contributor totals. Use `Types.hpp` for physics and `Palette.hpp` for names and colors. Keep new entries in Powders. Suggested starting values in water-pixel units follow.

| ID | Material | Density | Appearance and behavior |
|---|---|---:|---|
| 9 | Gold | 5.0 | Warm gold, metallic flecks, sinks below iron |
| 10 | Olivine | 1.80 | Olive green, granular |
| 11 | Basalt | 1.80 | Charcoal, angular piles |
| 12 | Granite | 1.80 | Medium gray with contrasting specks |
| 13 | Sandstone | 1.80 | Pale ochre, slightly crumbly |
| 14 | Pumice | 0.80 | Porous light gray, floats in water |
| 15 | Quartz | 1.80 | Ice blue-white, sparse glints weaker than Adamantite |
| 16 | Anar | 0.35 | Chalk white, accelerates away from gravity |
| 17 | Soil | 1.45 | Dark earthy brown, slightly cohesive |

- Start rock repose near sand's 30°. Check `Powder.cpp` for sand-specific surface behavior and `Density.cpp` for sand's water settling interval. Share relevant behavior by property. Equal-density grains should intermix without sorting. Check both initiators of density exchanges and `Flow.cpp` search paths.
- **Pumice needs a buoyancy test.** The current sorter assumes a lighter liquid or a powder bed. Handle a lighter powder below heavier water explicitly, with bounded upward swaps. Test submerged pumice rising, staying afloat, and settling in oil according to density.
- For Anar, use a material gravity-response sign with positive density. Apply it consistently to direction and potential probes in `Movement.hpp`, powder support and fallback, and free-flight acceleration. Avoid negative source masses. Check both sides of the planet, overlapping fields, tools and zero gravity. Keep the special response local to Anar.
- Test every new material in the viewer and simulation. Exercise the highest ID in the editor, mixed rock settling, gold sinking, quartz sparkle on sleeping tiles, and the existing sand-water regression.

## 0.11.3 · Scenarios and controls

- Replace the sidebar hotkey descriptions with a **CONTROLS** hover target and compact, viewport-clamped reference. List current painting, erasing, zoom, pan, brush, pause/step, view, editor, timing, settings and clear bindings. Keep status and view flash readable at 670 × 604.
- Put **Scenarios** just above the view indicator. Reuse the palette's horizontal strip, overflow scrolling and hover feedback. Selecting a material category restores its strip and selection. Prevent scenario clicks from painting. Esc closes the strip. Keep C as Clear and remove the scenario shortcuts S, O, F, R, M from input, hints and docs.
- Factor the existing scene loaders and their camera fits out of `main.cpp` into one dispatch table. Include Accretion, Orbit, Flyby, Sand & Water, Four Materials and Planetoids. Preserve pause state, reset strokes, camera, trails and modal state on load. Test repeated switching from paused and running scenes and after resizing.
- **Planetoids** should generate about ten natural planets. Put seeded generation in a simulation source file, register it in CMake, and give the UI a new seed on each selection. Log the seed for replay. Begin with a jittered 4 × 3 layout in the viewer's 10,240-square world. Reject overlapping inner circles with a margin and allow selected outer circles to overlap. Cap retries and provide a smaller-world fallback. Frame the generated bounds with padding.
- Build bodies from the inside out with a few distinct recipes. Try a gold/iron core under alternating basalt and olivine, a granite world with quartz veins and soil, and a sandstone island with water and pumice. Use low-frequency angular noise for coherent bands. Keep each body safely above formation mass, estimate masses from actual grain densities, then discover sources together. Give some modest tangential velocities and leave others quiet. Avoid instant collisions. Budget particle counts before increasing radii.
- For several fixed seeds, check reproducibility, bounds, source count, material variety, no initial contact, mass accounting and clean reload. Run a longer smoke test and compare frame costs with the baseline. Update scenario references in README and GRAVITY.md.

## Optional · Layer brush

Prototype a **LAYER** tool for equal-density rocks. Within the brush, bucket eligible grains by local gravitational potential using a common world frame. Sort into bands by material with stable seed-based variation at boundaries. Preserve each material count and handle by exchanging occupied positions through the grid API. Leave holes, liquids, solids and other densities untouched. Restrict to one owner per pass and skip ambiguous zero-field regions. Apply once per stroke region to avoid perpetual reshuffling. Test conservation, repeated strokes, tilted fields and layer seams. Defer if it destabilizes ordinary mixing.

## Handoff checks

For each checkpoint update CMake, window title, sidebar version, README and changelog. Run the full suite from the build that just linked, inspect the interactive viewer, and record performance and any deferred work. Preserve the user's no-Git workflow. The visual criteria need a manual pass even when the headless checks pass.
