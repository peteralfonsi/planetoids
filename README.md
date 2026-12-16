# Planetoids 0.15.3

A C++20 + raylib sandbox for experimenting with powder and liquid movement under radial gravity. Open **Scenarios** in the sidebar to load Accretion, Orbit, Flyby, Sand + Water, Four Materials, or a randomized Planetoids system. The generator prints its seed for replay. Press `1` to see the gravity field.

See the [changelog](CHANGELOG.md) for release history.

See [The gravity model](GRAVITY.md) for the field equations, tides and collision rules.

## What is implemented

- A 10,240 × 10,240 viewer grid with 160 × 160 chunks. Headless scenes default to 512 × 512 for comparison with earlier builds.
- 64 x 64 chunks, allocated only when a particle is placed in them.
- A persistent particle pool with generation-counted handles.
- Per-particle visual seeds and fractional movement remainders.
- Sand, iron, clay and slurry powders, water and oil liquids, and sparkling Adamantite obstacles.
- Gold, olivine, basalt, granite, sandstone, pumice, quartz, anti-gravity Anar and soil powders.
- A stationary center for the original demos and multiple integer-aligned moving gravity grids for the flyby.
- Deterministic pairwise density sorting between mobile materials.
- Bounded tangent-following search for liquid when inward movement is blocked.
- raylib viewer with pan, zoom, placement, erasure, pause, stepping, gravity overlay, and live debug settings.
- Navy starfield with zoom-independent parallax glints, subtle animated liquid accents, and a hoverable Controls reference.
- Two self-gravitating rings on startup.

Choose **Tools → PUSH** and left-drag from a natural gravicenter. Press **1** to locate it. The brush locks onto the nearest center it covers until release. Larger brushes give stronger pushes.

Choose **Tools → METEORS**, then drag from within the outer 10% of the world toward the desired trajectory to launch a shower. Shift-click its tile to set the number of meteors (default 3). They are spaced across the swipe direction; crowded edges or the 32-body limit may leave room for fewer than requested. Iridium, osmium and lead make the dense meteor cores, with occasional metallic, rocky or sulfur flecks. Most meteors start with 1,000–2,000 mass and each begins as a self-gravitating body, moving at a randomly chosen 0.25–3 cells per tick, with lower speeds more common.

Rare meteor flecks may include **cryolite**, a blue-white powder also available in the palette. It remains at −273.15 °C and continuously removes heat from touching matter, including when it absorbs photons or receives impact heat. Its cooling rate follows the Heat conductivity setting; the removed energy is intentionally discarded.

## Orbits

Gravity view draws a fading trail in each center's color. It keeps 7,200 ticks of world positions across view changes. Toggle **Gravity trails** in **D** to hide or show the history.

Choose **Orbit** in the Scenarios drawer to load a water planet and clay moon. Press **1** for gravity view. The solid circle bounds capture and formation suppression. The dashed circle bounds orbital influence. **Tools → STOP** clears a center's velocity. Gravity can accelerate it again.

**Shift-click a natural center** to pause and inspect its mass, radii, motion and five largest material contributions. Click its name, type and press Enter. Pick a color or drag the velocity sliders in cells per tick. Names and colors stay with the body through motion and pass to the largest contributor's successor at merger.

For a circular orbit, put a smaller body between the two circles of a larger one. Shift-click the smaller center, click the primary's name to cycle eligible bodies, then choose **Orbit clockwise**. Esc or X closes the editor. Try the middle of the band, away from the tapered outer edge. Other bodies, changes of mass and contact can disrupt an orbit.

## Temperature

Each particle starts at 20 °C and retains its temperature as it moves. Temperatures range from −273.15 °C to 9726.85 °C. Select **Tools → HEAT** or **COOL** and hold the brush over matter. It also works while paused, without advancing simulation time. Larger diameters apply a faster temperature change. The hover readout shows temperature. Press **6** for temperature view and its legend. The continuous color scale devotes 60% of its range to temperatures from −100 °C to 200 °C.

When two planetoid grids press into each other, touching particles heat immediately and continue heating while their surfaces converge. Each shared edge receives game energy `0.5 × impact heating × reduced mass × closing speed²`, split evenly between its two particles. This intentionally tunable game scale is not a physical unit conversion. Set **Impact heating** in D to zero to turn it off; the default is 1,500. Unbound particles and particles on the same grid do not cause impact heating.

Touching pixels conduct heat through shared edges. Particle mass and material specific heat determine the energy needed to change temperature. Each particle keeps its mass through phase changes; density still controls buoyancy and material movement. Conductivity values approximate room-temperature materials. The **Heat conductivity** setting in D is the direct game-time coefficient, from 0 to 0.5 with a default of 0.05. Brush diameters range from 1 to 100 cells. The **Heat interval** setting defaults to five ticks and can be adjusted from 1 to 60. Each chunk transfers heat on a staggered tick using that interval’s equivalent transfer. Boundary pairs are assigned to the chunk containing the left or upper pixel, so each is processed once. Moving pixels can cross between schedules, so this is an approximation to updating every tick. Empty space does not conduct heat. The **Frozen** and **Molten** selectors on the right of the palette let you dispense available variants, and persist across categories. Water freezes to ice below 0 °C. Rocks melt to lava, which retains its original composition. Lava that spends fewer than 90 ticks within 50 °C of its freezing point becomes obsidian on cooling; slower cooling restores its source rock. Sand melts into molten glass, which cools to glass. Soil heats into carbon, and most other powders have their own molten variants. Adamantite and GRAIL remain stable throughout the temperature range. Phase changes preserve particle temperature and do not model latent heat.

## Self-gravity

Choose **Accretion** for a sand ring and a water ring in open space. Choose **Planetoids** for ten widely spaced worlds with mountain ranges, exposed rock seams and oceans. Each planet has a 20% chance of a moon. A separate roll gives 10% deep ocean worlds with fully submerged cores, 15% island worlds with exposed peaks and 75% ordinary terrain. Planet names and random names are enabled by default. Press N or toggle **Names** in settings to hide labels. Disable **Random names** in **D** to use alphabetical names. Switching back preserves manual edits. The scenario seed is printed in the launch console so the randomized layout can be reproduced. Use **1** to see the centers, their masses and field boundaries. Press **C** for empty space with no central pull. Paint a thick brush stroke of sand or water, then add another nearby. Placing a GRAIL in open space adds a separate prescribed field.

Open **D** to tune formation mass (default 1,000 water pixels), maximum particle field radius (384 cells) and drift (20% by default). Drift scales orbital acceleration and contact compression. At zero, existing velocity still carries bodies. The natural inner radius is 75% of the particle field radius. The outer radius is four times the inner radius.

Every 12 ticks in a changing world, the simulation groups matter into 16 × 16 bins, then checks connected material when a group could contain multiple planets. Sparse fringe bins contribute mass without joining regions. The 32 heaviest qualifying concentrations generate fields. Adamantite and GRAIL pixels never contribute to these totals. Erasure triggers discovery on the next tick.

Grains remember their body independently of their moving grid. When two bodies approach, each field follows its own material until a broad contact persists and the centers converge. A split can produce a second field. A cut that removes a core lets its center follow the surviving fragment immediately. A body that no longer meets the formation threshold loses its field.

Fresh deposits inside an established planet's visible gravity radius cannot form an independent center when they are lighter than that host. Heavier deposits, or deposits outside the radius, can still seed a new body. This rule is unconditional; there is no separate formation slider.

Centers linked by broad, sustained contacts converge on a shared center of mass. Contact can narrow after it starts, but a physical gap breaks the link. Groups of three or more stop pulling each other’s grids immediately and use one third of the configured center step interval after the merger delay, rounded down to at least one tick. The final consolidation distance scales with the number of grains in the group.

Five settings in **D** control the response.

| Setting | Default | Effect |
| --- | ---: | --- |
| Mass response | 72 ticks | Time for the pull to reach a new target after feeding or partial loss. Gravity view shows measured mass immediately. |
| Center step interval | 6 ticks | Time between one-cell corrections toward the measured center, independent of bulk drift. |
| Min contact | 10 edges | Required shared cell edges between established bodies. |
| Merger delay | 60 ticks | Sustained contact before convergence begins. The centers must also be close relative to their material extent. |
| Merge radius | 100% | Each center must be within this percentage of the combined material’s estimated radius from its center of mass (two-cell minimum). |

Discovery and contact are sampled approximations. Thin structures can be missed. Both zones accelerate natural bodies using a shared pair radius. Sustained contact adds a temporary compression term. In a freely falling natural grid, grain motion and density checks subtract the external pull at the center. The residual pull stretches the planet, with distant tides softened to compensate for the linear force law. When a grid is blocked, its grains immediately feel the combined field. At liquid impact only obstructed rows stay behind when possible. Unobstructed streams keep moving around the contact point. Mutual grid drift stops at the ownership handoff, while the centers continue to attract individual grains. Gravity arrows show the world field.

At normal zoom, the viewer draws a moving natural grid using its accumulated fractional drift. Physics, collisions and painting stay on integer cells. Pausing, painting and chunk view show the exact grid positions.

A blocked translation pauses the body while grains can still flow around obstacles. Changed worlds still need a periodic particle scan. Large mergers can wake all layers.

Run `ctest --test-dir build-06 -R 'self_gravity|persistence|grid_stress|local-grids|^gravity$' -V` for the formation, merger, wall, grid lifetime and transfer tests.

## GRAIL

Choose **Special → GRAIL** and click an empty cell. Each press places one electric-blue gravicenter, independent of brush size. It is a solid pinned to its own moving grid. Adamantite stays fixed to the world. The original demos and the flyby use the same editable pixels.

**Shift-click** a GRAIL to edit it. The simulation pauses while the editor is open. Esc or the X closes it and restores the previous play state. One water pixel has mass 1. The mass slider runs from 250 to 10,000. Peak gravity strength is mass divided by 2,500, and range scales with the square root of the ratio of current to initial mass. A placed source starts at mass 2,500 and radius 160. The default ring source starts at mass 3,750 and radius 384. The two flyby sources start at masses 2,800 and 2,500 with radii 166 and 152. In self-gravity scenes, GRAIL and natural fields can coexist.

X and Y velocities are in cells per tick, with positive X rightward and positive Y downward. Changing velocity replaces a preset rail with constant motion from the current position. Mass-only edits preserve the preset path. A GRAIL cannot move through another GRAIL, Adamantite or the world boundary. Erase a GRAIL to remove its field. Erasing the last one leaves a gravity-free scene until you add another source or use a tool.

## Flyby

Choose **Flyby** in the Scenarios drawer to load or replay the encounter and fit the camera to it. If paused, press Space to run. Iron and sand rings collapse around two moving centers. The centers travel for 960 ticks (16 seconds at 60 ticks per second) and stop at the opposite ends of their rails. They pass 64 cells apart at tick 480. Dust starts outside both fields. Some lies in the path of the moving fields and some remains free.

Press `1` for gravity view. The circles show each field’s range, the straight lines mark the rails and the arrows show combined gravity. Arrow length and brightness increase with strength. Arrows use the dominant source’s color. Use `7` for normal view or `0` for chunks. No center interaction is required.

Select **Tools → PGRV** to attract particles or **Tools → NGRV** to repel them. Hold the left mouse button over the world. Brush radius controls both strength and reach. The tools temporarily add to the field and never own particles. Release to remove the force. Adamantite always stays fixed.

### Motion and transfers

Each center owns a sparse grid of 64 × 64 chunks. Free dust and Adamantite occupy the universal grid. Every particle lives in exactly one layer. A coarse world index lists which layers to consult for a universal cell, so brushes and material rules can query all of them at once.

An unobstructed planet moves by changing one integer offset. Occupancy masks check 64 cells at a time for contact. A blocked rigid row can stay in place by changing its local coordinates. Sparse grains at the rim move independently. Complex contacts involving an anchor exchange, the world boundary or interacting partially coupled grains can still require a full ordered pass over that planet.

Every tick, each rail rounds its position once. Within 65% of the influence radius, unobstructed grains share the entire translation. In the outer 35%, a smooth curve reduces inherited motion to zero at the rim. Each grain accumulates fractions of a step and moves only in whole cells. Gravity itself still acts throughout the field. A blocked row can stay behind. When the back of a packed row touches another grid’s material, the row can also stay in place to avoid opening an internal gap. Local gravity continues to move the grains. Earlier rails have priority for contested empty cells.

The pull from a rail falls linearly to zero at its range. Overlapping pulls add as vectors. Density sorting and slope checks use the corresponding combined potential. At the end of a tick a grain outside all ranges becomes free, and an unowned grain inside a field joins the strongest source. An existing owner gets an 8% preference to reduce repeated transfers at boundaries. Changing owners preserves the grain’s world position and handle. In self-gravity scenes, free debris retains velocity until capture or obstruction.

Run `ctest --test-dir build-06 -R '^gravity$' -V` for translation, collision, capture, release, transfer, cursor force and full flyby checks.

## Sleeping chunks

A chunk sleeps after 90 ticks with no cell changes in or near it. The sidebar reports how many allocated chunks are asleep. The simulation skips sleeping particles during shuffling and movement. Adamantite never needs a movement update, even in an active chunk.

Painting, erasing, mixing and particle movement wake affected chunks on the next tick. The wake range includes nearby chunks within reach of a curved search. Each layer sleeps independently. A change in relative position wakes nearby chunks within reach of another field or the gravity brush. Translating an isolated planet or changing its rail speed preserves local sleep. Source strength and position changes wake chunks reached by the affected field. Source creation, removal or simulation setting changes can wake all layers. Run `ctest --test-dir build-06 -R chunk-sleep -V` to check cross-boundary support removal, distant sleeping chunks and edits in the expanded world.

After 300 consecutive empty ticks (five seconds at 60 ticks per second), a chunk releases its cell storage and becomes untracked. Re-entering it allocates a fresh chunk. Occupied chunks retain their cells while asleep.

## Falling and settling

Press `D` and scroll the [DEBUG] settings with the wheel or scrollbar. Gold notches mark the starting values. **Restore to defaults** resets all six sliders and turns liquid blobs back on without changing the scene. Simulation changes apply when you step or resume, survive demo resets, and revert to defaults when the viewer restarts.

| Setting | Default | Range | Zero |
| --- | --- | --- | --- |
| Liquid search distance | 24 cells | 0–64 | Disable extended searches |
| Liquid delay | 1 tick | 0–12 | Skip the support check |
| Powder swap interval | 2 ticks | 0–12 | Allow repeated swaps in a tick |
| Powder friction | 40% | 0–100% | Use only the materials’ own resistance |
| Powder search | 3 cells | 0–12 | Disable curved sorting of buried powders |
| Powder exit weight | 15% | 0–100% | Use only the total inward drop along a curved exchange |

The first tick of support counts toward the liquid delay. At 1, a drop can respond immediately on contact with a supported surface. Falling grains and unsupported liquid do not provide support. Free inward motion resets the counter. Adamantite and the central dead zone count immediately.

The powder interval applies to sinking grains. A lighter grain displaced by a powder exchange waits twice that interval before exchanging again. Free fall and exchanges with liquid keep their own timing.

Water attempts a sideways deviation on 10% of eligible free steps and oil on 5%. Powders fall without this dispersion. The alternate step must still move inward. In a packed falling stream a drop can also drain diagonally around one of its own kind before the stream reaches a supported surface.

Run `ctest --test-dir build-06 -R motion -V` to check the first 150 ticks of both demos, an oil halo and a dense oil drop. The test measures outward motion, nearly sideways steps and jumps beyond a radius of 70 cells. It also tracks penetration and settling for a pour of 200 iron grains onto sand.

## Powder slopes

Each powder has a `reposeDegrees` value in `src/Types.hpp`. When a grain is blocked, it estimates the surface slope from nearby grains and solid cells relative to local gravity. Above its threshold it can slide one cell toward the lower side. A nearly level step can carry it over a pixel-wide ledge. These thresholds are tuning values. Grid orientation, curvature and pile size affect the final slope.

| Powder | Repose setting | Behavior |
| --- | ---: | --- |
| Slurry | 9° | Spreads into a low, wide mound |
| Sand | 30° | Forms a moderate slope |
| Iron | 38° | Holds a steeper slope |
| Clay | 90° | Holds a supported column and falls if its base is removed |

Narrow tips with little surrounding support can shed grains downhill even when the average slope looks flat. Clay resists density exchanges with all other powders, including iron. It can still move through liquid and fall into gaps. Clay has no structural bonds. Slurry uses powder movement. Neither uses the liquid search distance. Run `ctest --test-dir build-06 -R powder-repose -V` to compare identical starting columns on shelves rotated 0°, 22.5° and 45° around the gravity center.

When a heavy grain presses into a supported powder bed, a row of the lighter material can shift sideways toward air or liquid before the two grains swap. This search reaches up to 12 steps independently of the liquid distance setting. The displaced liquid can travel back along the row in one tick.

Run `ctest --test-dir build-06 -R powder-contacts -V` to check narrow spikes, slurry contacting a clay pillar on sand, and iron entering dry and submerged sand.

Clay can brace the exposed side of a tilted column. Grains can still drop into internal gaps, and unsupported clay can sink through liquid below it. Water or oil touching the side of a supported tower cannot pull its grains diagonally out of place. Sand can fill narrow downhill grooves between opposing walls and roll off thin overhangs. Before stepping uphill it checks for a way onward and avoids undoing compaction.

With the default settings at a buried powder boundary, a denser grain can follow a short arc of up to three steps through its own material every other tick to find lighter grains farther inward. The search gives 15% weight to the downhill slope at the destination, discouraging sideways creep where gravity turns sharply near the core. Both direct and curved powder exchanges require enough inward drop per cell of straight-line displacement. Sand sinking through slurry needs a drop of more than 0.7 cells per cell traveled. Iron sinking through sand needs more than 0.4. This allows tilted boundaries to persist while steeper inversions settle. Clay stays out of these exchanges. Run `ctest --test-dir build-06 -R 'settling|surface-motion' -V` to check the iron boundary, water column, sand pits and falling dispersion.

Run `ctest --test-dir build-06 -R clay-towers -V` for dry drops, flooding, sinking and sand surface checks.

## Liquid movement

When gravity-directed movement fails, exposed water and oil particles search both ways around the gravity center. The probe follows a circular arc, keeping fractional coordinates between grid reads. This prevents small changes in direction from disappearing on shallow slopes. The approach draws on [The Powder Toy’s gravity-relative liquid search](https://github.com/The-Powder-Toy/The-Powder-Toy/blob/master/src/simulation/Simulation.cpp#L3096-L3187).

A probe can follow the same liquid, then an empty corridor. Other materials block it. An opening counts as downhill relative to the starting particle. The shorter successful route wins. If both directions fail, the probe retries just under the surface through connected liquid. This helps water flow around shallow dips in large pools. A connected chain shifts one cell per particle toward the opening. In an empty corridor the chain advances only into the first empty cell, even if the opening is farther away.

Press `D` to adjust the search range from 0 (off) to 64 steps. The default is 24. Closing the panel leaves the simulation paused. Press Space to resume.

## Impacts

When a denser particle sinks into liquid, the liquid first looks for room to move sideways along the curve. A connected row can shift into a nearby opening at roughly the same radius. If the liquid has no such route, the two particles swap as before. Setting the search range to zero disables sideways displacement along with the other extended searches.

Run `ctest --test-dir build-06 -R liquid-impact -V` to measure the oil plume from sand and water entering the right edge of a layered disk.

## Liquid layers

Water and oil exchange whenever the heavier water can move inward. When immediate neighbors are already in order, water touching oil searches around the interface for deeper oil. A successful search shifts water along a continuous chain and carries the oil back through successive swaps. One oil particle can move several cells in one tick. The search uses the same distance setting as surface flow.

Run `ctest --test-dir build-06 -R liquid-layers -V` to drop a column of sand through a layered disk and check that oil covers the water again.

## Circle regression test

Run `ctest --test-dir build-06 -R liquid-shape -V` after building. The test starts with a 96 × 96 square of water centered on gravity. At ticks 180 and 240 all cells more than one pixel inside the equal-area circle must be filled and all cells more than one pixel outside must be empty. It also checks particle count. Large off-center pools can take much longer to settle.

## Controls

Choose **Powders**, **Liquids** or **Special** on the left and click a material along the bottom. Each category remembers its last selection. The numbers are stable material IDs. The wheel scrolls the strip only when the tiles overflow.

| Category | Materials |
| --- | --- |
| Powders | Sand 1, Iron 5, Clay 6, Slurry 7, Gold 9, Olivine 10, Basalt 11, Granite 12, Sandstone 13, Pumice 14, Quartz 15, Anar 16, Soil 17 |
| Liquids | Water 2, Oil 4 |
| Special | Adamantite 3, GRAIL 8 |

Choose **Tools → Mix** and drag through a pile to shuffle neighboring grains inside the brush. Mix works while paused, leaves empty cells and Adamantite in place, and preserves particle counts. Click a material or category to return to painting.

Anar has positive material density but moves opposite the sampled gravitational field. Pumice is lighter than water and rises to its outer surface; it remains denser than oil.

- Left mouse: place selected material or mix
- Right mouse: erase
- Drag to paint or erase continuously, even when the pointer moves several cells between frames.
- Shift-click GRAIL to edit mass and velocity. Shift-drag elsewhere to pan.
- Mouse wheel: zoom toward cursor
- Shift + wheel over the world shrinks the brush on scroll up and enlarges it on scroll down. `[` shrinks and `]` enlarges.
- Open settings with `D` and click **Liquid blobs** to toggle the soft edges. They are on by default and affect only rendering.
- In settings, toggle **Stars** to hide the normal-view parallax starfield and drifting clouds.
- `P`: toggle frame timings
- Escape closes the debug panel. Use the window close button to quit.
- `Space`: pause / resume
- `.`: advance one simulation tick while paused
- `7` selects normal view. `0` toggles chunk view. The lower-left indicator flashes when you switch.
- Chunk view draws the universal grid in white with a heavier world border. Purple means untracked in the universal grid, even when a planet is passing through. Cyan, amber, green and pink outlines follow allocated local chunks, cycling by planet. Gray shading marks sleeping chunks in each layer.
- `1` or `G` toggles gravity view.
- `D`: open / close debug settings (opening pauses)
- In settings, use Up/Down to select a row and Left/Right or `-` / `+` to adjust it. You can also drag the sliders.
- Click **Scenarios** above the view indicator to reveal the scene strip. Selecting one replaces the current scene; Esc closes the strip.
- `C` clears to self-gravitating space.

## Build on macOS

Requirements for the viewer:

- Xcode Command Line Tools (Clang and macOS SDK)
- CMake 3.22 or newer
- Git (CMake FetchContent downloads raylib 6.2 on first viewer configure)

Build the viewer and tests:

```sh
cmake -S . -B build-06 -DCMAKE_BUILD_TYPE=Release
cmake --build build-06 -j
ctest --test-dir build-06 --output-on-failure
./build-06/planetoid-prototype
```

Build only the simulation and tests (no raylib download required):

```sh
cmake -S . -B build-headless -DCMAKE_BUILD_TYPE=Release -DPLANETOID_BUILD_VIEWER=OFF
cmake --build build-headless -j
ctest --test-dir build-headless --output-on-failure
```

The viewer build uses raylib 6.2, pinned in `CMakeLists.txt`.

The viewer loads Jersey 10 from the adjacent `assets` directory. CMake copies the font and its [SIL Open Font License](assets/Jersey10-OFL.txt) when linking the viewer.

## Profiling

Use a Release build and run these commands separately with the viewer closed. Both programs also build with the viewer disabled. Substitute `build-headless` if needed.

```sh
./build-06/planetoid-bench
./build-06/planetoid-profile
./build-06/planetoid-profile --planetoids
```

Run `./build-06/local-grids --bench` separately for three moving sand disks up to roughly a million grains. Each disk settles before timing starts. The test measures 400 ticks of clear travel, checks local storage revisions and requires an empty material update list throughout. Rendering and initial settling are excluded.

Both standard benchmarks sample 120 ticks per scene and print mean, 95th percentile and maximum milliseconds per tick. The default run includes water falling into oil and a mixed disk. The other seven scenes cover the falling demo, the mixed cloud during and after collapse, a square of water before and after settling, sand entering that water, and a full 512 × 512 grid of sleeping Adamantite. Compare runs on the same machine. The tests have no hardware-dependent timing thresholds.

Both programs also accept one of these options.

- `--accretion` drops six clay clumps around a settled clay planet, reporting the initial and remaining center counts.
- `--settled` measures two layered planets with about 23,000 particles and prints how many particles are still scheduled.
- `--compare` holds gravity and particle positions fixed at initialization and compares water against water and oil, both layered and initially out of equilibrium.
- `--liquids` measures three consecutive 120-tick windows of a self-gravitating pour and a mixed disk. The window names describe the intended stages, not contact detection.
- `--large` doubles the disk radii for a pour of roughly 58,000 particles.
- `--thermal [interval]` profiles a mixed planet through melting, freezing and cooling. For example, `./build-06/planetoid-profile --thermal 1` selects a one-tick heat interval.
- `--planetoids [seed]` reports generation time and measures the first 120 ticks and ticks 721–840. Use `./build-06/planetoid-bench --planetoids 1` for a larger system with 50,843 grains and 12 centers. Substitute the seed printed by the viewer to profile another system.

Use **bench** for total cost. **Profile** adds timers that slow the simulation, so use its phase columns to locate expensive work. Each column reports mean milliseconds per tick, with a second row for the slowest tick. Sources covers material grouping and drift. Transport measures grid motion. Owners measures membership transfers between grids. Field measures gravity sampling. Schedule covers sleep and update list maintenance. Density covers neighbor checks and direct exchanges. Surface, Sort and Displace cover the three kinds of curved liquid search. Powder covers fallback motion. Other includes ordinary movement and particle traversal. Nested searches are charged only to their own phase.

Press **P** for smoothed frame timings. Simulation total includes every physics tick and heat brush work in that frame. The exclusive rows split that time into powder, liquid, free debris, conduction, phase changes, N-body gravity, sources and merging, grid transport, ownership, sleep and scheduling, and other work. Powder and liquid include their density checks, surface searches and field sampling. Debris includes its own gravity sampling. Source timing includes ownership work performed during discovery. Other includes brush application, unclassified work and timing overhead. Rendering and presentation are listed separately. Detailed timing is enabled only while the panel is open and adds overhead, especially with many particles. Paused frames report zero simulation work.

## Known limitations

- Flyby centers follow prescribed paths unless edited. They can be blocked but do not respond dynamically to collision forces. Relative field motion and gravity tools wake nearby chunks. Changes to source strength may wake all layers.
- Adamantite is an immovable obstacle. Connected solid clusters are still planned.
- Density sorting uses local swaps and bounded liquid searches. Thin layers can still trap isolated droplets.
- Liquid tangent search is heuristic. It can follow a contiguous liquid run or empty corridor, but it still needs an inward vacancy within the configured range and may fail in fully packed or enclosed configurations.
- Sleeping uses a quiet-time threshold. A grain that would move only after a very long delay may wait for a nearby change.
- Orbital motion is limited to one cell per axis per tick. Free dust coasts until capture or obstruction.
- At normal zoom the viewer caches textures by chunk identity and revision. Translation reuses the texture. Adamantite sparkles and liquid fringe settings invalidate only relevant tiles. At distant zoom levels several cells share a pixel. That overview still scans the particle list to rebuild a viewport texture and omits the liquid fringe.

## Architecture

`ParticlePool` owns stable particle records. `ChunkGrid` is a sparse rectangular array of lazily allocated 64 x 64 chunks storing particle handles. `WorldGrid` resolves universal reads, writes and wakeups across the free layer and the local grids in `GravityField`. `Gravity.cpp` handles rails and transfers. `SelfGravity.cpp` groups matter and computes bulk drift. `Translation.cpp` handles transport and contact resolution. `Simulation` owns the shared particle pool and adjustable `SimulationSettings`. The simulation library is independent of raylib and can be tested headlessly. `Simulation.cpp` handles scheduling and free motion. `Powder.cpp`, `Density.cpp` and `Flow.cpp` handle powder slopes, material exchanges and curved searches respectively. `Movement.hpp` provides shared radial geometry.

## Radiation

L toggles blackbody emission; the settings menu also controls emission, infrared visibility, photon speed, mean packet energy, and the wavelength of painted photons. The Radiation palette paints photon packets into a separate global layer. Radiation continues to travel and interact when emission is off. The Radiation sigma slider is in units of 10⁻¹⁹ game-energy per kelvin⁴ per tick.

An exposed matter pixel emits a photon pixel stochastically with expected energy σT⁴ per tick. Its wavelength follows Planck's photon-number spectrum, and it represents a number of photon packets shown in the hover readout. A photon pixel carries packet count × 10000 / wavelength (nm) game-energy units. The Packet @ 1500C slider sets mean photon-pixel energy in thousandths of a game-energy unit at 1500°C; at other temperatures, packets per photon pixel scale with the square root of absolute temperature. Lower settings produce more photon pixels without changing the expected energy radiated. If the one-photon-pixel-per-source-per-tick limit is reached, the bundle increases to carry the requested flux. Matter absorption converts energy using particle mass × material specific heat. If a cell reaches the temperature ceiling, any unabsorbed packets continue forward with their remaining energy. The world caps simultaneous photon pixels at 100,000; emission resumes as slots free up, and emitters take turns starting in a randomized order. Emission that cannot be placed does not remove heat. Multiple photon pixels may share a cell and pass through each other. Temperature view shows up to 120 ticks of their paths. Infrared is hidden by default except in temperature view; ultraviolet is shown as magenta.

Shift-click the SET TEMP tile to enter a target in Celsius; its brush sets the temperature of matter it touches, including while paused. Shift-click PHOTON 24 to configure the wavelength in nanometers (down to 0.001 nm) and the number of photons represented by each painted packet. Its hover readout shows the equivalent temperature rise for one standard water pixel absorbing the whole photon pixel. Press Enter or Apply to save, or Escape to cancel.

Bremsstrahlite emits independently of the blackbody toggle every 40–120 ticks. Shift-click BREMS in Radiation to set its base packet count. Its wavelength is sampled uniformly in log wavelength between 380 nm and 0.005 nm; the result is approximately 32.37% UV, 61.47% X-ray, and 6.17% gamma photons. The default bundle contains 1 packet, or 8 for ultraviolet emissions. Each grain emits 100–300 photons in total, including blackbody emissions, then becomes inert and gray-green and stops emitting. These nuclear emissions do not cool the source.

When the world viewport is wider than 5,000 cells, zoom in to dispense material or photons. Tools and erasing remain available.

In normal view, matter above 525°C glows from dull red toward white as temperature rises. At 5,000°C the aura reaches the former maximum size and intensity, and hotter material blooms further. Nearby hot pixels are grouped for the aura, and the effect is visual only.
