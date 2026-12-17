# Planetoids 0.19.11

Planetoids is a pixel-based simulation toy inspired by The Powder Toy. Paint matter into space, let it form self-gravitating worlds, set up orbits, and watch heat, light, and collisions change them. It is an experimental C++20 project: the physics are deliberately tuned for an interesting sandbox rather than a faithful physical simulation.

The application starts with the randomized **Planetoids** scenario. Open **Scenarios** in the sidebar to try the other scenes, including **Accretion**, **Orbit**, **Flyby**, **Sand + Water**, and **Four Materials**. See the [changelog](CHANGELOG.md) for release history.

## Build and run

The viewer needs a C++20 compiler, CMake 3.22 or newer, and Git. On macOS, install the Xcode Command Line Tools. The first viewer configuration downloads the pinned raylib 6.2 dependency via CMake FetchContent, so it also needs internet access.

```sh
cmake -S . -B build-06 -DCMAKE_BUILD_TYPE=Release
cmake --build build-06 -j
./build-06/planetoid-prototype
```

Run the tests with:

```sh
ctest --test-dir build-06 --output-on-failure
```

For a headless simulation and test build without downloading raylib:

```sh
cmake -S . -B build-headless -DCMAKE_BUILD_TYPE=Release -DPLANETOID_BUILD_VIEWER=OFF
cmake --build build-headless -j
ctest --test-dir build-headless --output-on-failure
```

The viewer loads the bundled Jersey 10 font from `assets`; CMake copies the assets beside the executable when it is built. Build directories are ignored by Git.

## Controls

Select a category on the left, then an element or tool from the bottom strip. Scroll the strip if its contents do not fit. The **Frozen** and **Molten** selectors show available variants and remain selected when switching categories. Hover over **CONTROLS** in the sidebar for an in-game reference.

| Input | Action |
| --- | --- |
| Left drag / right drag | Paint or use the selected tool / erase |
| Shift + right click | Erase connected particles of the selected particle's material |
| Shift + drag / Arrow keys | Pan the camera |
| Wheel | Zoom |
| Shift + wheel, `[` / `]` | Change brush diameter |
| `B` | Cycle circle, square, and sparse brushes |
| Space / `.` | Pause or resume / advance one tick while paused |
| `0` / `1` / `2` / `6` / `7` | Chunk / gravity / pressure / temperature / normal view |
| `G` | Toggle gravity view |
| `S` / `P` | Settings / frame timings |
| `L` / `N` / `E` | Toggle blackbody radiation / planet labels / world border |
| `C` | Clear to empty self-gravitating space |
| Esc | Close the open menu or editor |

Shift-click a natural gravicenter or GRAIL to inspect and edit it. Shift-click the **SET TEMP**, **PHOTON**, **BREMS**, or **METEORS** palette tile to configure that item. The top-right hover readout identifies matter and photons under the cursor.

Material and photon painting is disabled when the visible world is wider than 5,000 cells, to prevent accidental huge deposits. Tools and erasing remain available. The app targets 60 simulation ticks per second, but may run more slowly when the simulation or renderer is overloaded.

## Matter and tools

The palette contains powders, liquids, gases, radioactive elements, special elements, and tools. Powder behavior varies by density and angle of repose: sand forms slopes, clay can hold steep columns, and slurry spreads more readily. Water and oil flow and separate by density. The selection also includes iron, gold, olivine, basalt, granite, sandstone, pumice, quartz, soil, carbon, glass, obsidian, and their available phase variants. Anar is repelled by gravity. Adamantite is a sparkling obstacle pinned to the world; GRAIL is a configurable gravicenter pinned to its own grid.

- **HEAT** and **COOL** change the temperature of matter under the brush, including while paused; larger brushes apply heat faster. **SET TEMP** sets a configured temperature directly.
- **MIX** shuffles neighboring mobile particles. **PGRV** and **NGRV** temporarily add attractive or repulsive gravity while held.
- **PUSH** applies motion by dragging from a natural gravicenter; brush size affects the strength. **STOP** clears the velocity of centers under the brush. **PLANET** places a randomly generated planetoid, sometimes with a moon when there is space.
- **METEORS** launches a spaced shower in the swipe direction from anywhere in the world, with outer meteors angled slightly outward. Shift-click the tile to set the count, which defaults to three. Space or the limit on tracked bodies may reduce the number placed.

Meteors are irregular, predominantly iridium, osmium, or lead, with occasional other flecks. Most start around 1,000–2,000 mass and their initial speeds range from 0.5 to 3 cells per tick, skewed toward slower speeds. Rare **cryolite** flecks are also available as a powder: they stay at −273.15 °C and continuously remove heat from touching matter. Cryolite also absorbs photons and discards impact heat without warming.

## Gravity and planetoids

Natural gravicenters form around sufficiently concentrated matter; the default formation threshold is 1,000 mass, with one ordinary water pixel equal to one mass unit. A particle retains its mass through phase changes, while its current material density controls buoyancy and sorting. Lighter new concentrations inside a larger existing source's inner radius are suppressed. GRAIL supplies a prescribed source; Adamantite and GRAIL do not contribute ordinary material mass.

Bodies have integer-aligned local grids, persistent names and colors, and velocities. The inner gravity region controls nearby material behavior and capture; a larger outer region supports orbital motion. Shift-click a natural center to inspect its mass, radii, velocity, leading material contributions, and kill list; edit its name, color, and velocity there. The **Orbit clockwise** action is available for an eligible smaller body in a larger body's outer region. The gravity view displays fields and optional center trails. Orbits are affected by other bodies, changes in mass, encounters, and the approximations in the model.

GRAIL can be shift-clicked to edit its mass and velocity. The **Flyby** scenario demonstrates prescribed moving GRAIL sources, while **Orbit** and **Accretion** demonstrate natural bodies. The randomized Planetoids scenario creates varied worlds and may add moons; its seed is printed to the launch console.

## Temperature and radiation

Matter stores temperature in Celsius, clamped between **−273.15 °C and 9,726.85 °C**. Most particles dispense at 20 °C; elements such as ice, lava, and cryolite have appropriate starting temperatures. Touching particles conduct heat according to their conductivity, conserved mass, and specific heat. The settings menu controls the conductivity scale and heat interval. The temperature view uses a color scale with extra resolution around habitable temperatures.

Materials change phase at their defined thresholds. For example, water freezes to ice; sand melts into molten glass and cools to glass; and several rocks melt into lava that remembers its source. Rapidly cooled lava can become obsidian. Soil heats into carbon. Phase changes preserve particle mass and temperature and do not model latent heat. Cryolite is an intentional energy sink, not an energy-conserving material.

Contact between particles on different planetoid grids produces impact heat as their surfaces move together. The effect occurs on contact, can continue during compression, and scales with the square of the closing speed. The **Impact heating** setting controls its strength; ordinary falling particles do not independently generate impact heat.

Blackbody radiation is enabled by default and can be toggled with `L`. Exposed matter can emit photon pixels carrying bundled photon packets. Emission approximates a temperature-dependent blackbody spectrum and a tunable Stefan–Boltzmann heat flux. Photon pixels travel through a separate, overlapping radiation layer; matter can absorb, transmit, or scatter them. Infrared is hidden in normal view and shown in temperature view. Photon trails are visible in temperature view. Hot matter also has a visual red-to-white glow in normal view.

The settings panel displays **Radiate** and **Show IR** toggles, but their click handlers are currently missing. Use `L` to toggle blackbody emission and temperature view to see infrared photons.

**PHOTON** can be painted and configured by shift-clicking its tile. Its hover readout includes wavelength, packet count, and the equivalent temperature rise if its energy were absorbed by one standard water pixel. **BREMS**, in Radioactive, emits energetic photons on its own schedule, independently of the blackbody toggle. Its packet count is configurable; each grain eventually becomes inert after 100–300 successful emissions, including blackbody emissions.

## Settings and profiling

Press `S` for settings. The menu includes visual toggles and controls for gravity formation and merging, powder and liquid behavior, conduction, radiation, and impact heating. Gold notches mark default slider values; **Restore to defaults** resets the settings and visual toggles. Opening settings pauses the simulation, and closing it leaves the simulation paused.

Press `P` for frame timings. The panel separates simulation total into powder, liquid, free debris, conduction, phase changes, radiation, gravity, source management, grid transport, ownership, scheduling, and other work. It also shows pixel preparation, texture upload, drawing, and presentation. Detailed timing itself adds overhead.

The headless benchmark programs measure simulation ticks rather than viewer rendering:

```sh
./build-06/planetoid-bench --planetoids 1
./build-06/planetoid-profile --thermal 5
./build-06/planetoid-profile --settled
```

They report mean, 95th percentile, and maximum tick times; the instrumented `planetoid-profile` adds phase timings and overhead. Other supported scenarios include `--accretion`, `--compare`, `--liquids`, and `--large`. The Planetoids benchmark accepts a seed, and the thermal benchmark accepts a heat interval. Compare timings on the same machine and build configuration.

## Implementation overview

The viewer world is **10,240 × 10,240 cells**. Matter uses a persistent particle pool with generation-counted handles. Each particle occupies one cell in either the universal layer or a planetoid's local layer. A world index resolves occupancy across layers. Local grids use sparse **64 × 64** chunks, allocating storage as needed; quiet chunks sleep and long-empty chunks are released. This allows settled regions to skip movement updates and lets an unobstructed planetoid translate by changing a grid offset.

The viewer runs fixed simulation ticks and accumulates fractional motion while keeping collision and occupancy coordinates on the integer grid. Powder movement uses material-specific repose and density rules. Liquids use local movement and bounded searches along the gravity tangent. Moving grids check for collisions; fast meteors sweep through intermediate cells rather than skipping directly to their destination. Contacts can hold back and displace particles, while heat can melt them. There is no separate explosion or fragmentation solver.

Natural-source discovery groups matter into coarse spatial bins, uses connectivity checks to separate substantial concentrations, and tracks body identity separately from grid ownership. Centers follow their material, respond gradually to mass changes, and merge or disappear as concentrations change. Rigid grid motion, material redistribution, gravity-field blending, and sampled discovery are approximations, so transient artifacts and imperfect settling remain possible. The [gravity notes](GRAVITY.md) document the underlying equations as of 0.10.5; some controls and implementation details have evolved since then.

Conduction processes shared cell edges on staggered chunk schedules; the default interval is five ticks, with each scheduled exchange scaled to cover that interval. Radiation samples exposed emitters and follows photon paths through intersected cells. A photon pixel's packet count and wavelength determine its energy; multiple photon pixels can occupy one cell. The simulation caps live photon pixels at 100,000, and rendering may sample or simplify effects at high counts or distant zooms. Neither conductivity values nor the game's energy units are intended as a complete physical model.

Key source files:

- [`src/Types.hpp`](src/Types.hpp) and [`src/ParticlePool.*`](src/) define materials, thermal properties, particle state, and handles.
- [`src/ChunkGrid.*`](src/), [`src/WorldGrid.*`](src/), and [`src/Translation.cpp`](src/Translation.cpp) handle storage, occupancy, and grid movement.
- [`src/Gravity.cpp`](src/Gravity.cpp), [`src/Orbits.cpp`](src/Orbits.cpp), and [`src/SelfGravity.cpp`](src/SelfGravity.cpp) implement fields, orbital motion, and source discovery.
- [`src/Powder.cpp`](src/Powder.cpp), [`src/Density.cpp`](src/Density.cpp), and [`src/Flow.cpp`](src/Flow.cpp) implement material movement and sorting.
- [`src/Thermal.cpp`](src/Thermal.cpp) and [`src/Radiation.cpp`](src/Radiation.cpp) implement heat, phase changes, and photons.
- [`src/Planetoids.cpp`](src/Planetoids.cpp), [`src/Meteor.cpp`](src/Meteor.cpp), and [`src/main.cpp`](src/main.cpp) provide generation and the viewer.

The automated tests in [`tests/`](tests/) cover movement, gravity, collisions, temperature, radiation, and generated scenarios. The simulation library can be built and tested without the viewer.
