# Planetoids changelog

## 0.39 Solar Ecosystems

### 0.39.6
- **Astrophage** (`src/Life.hpp`, `src/Simulation.hpp`, `src/Animals.cpp`, `src/AnimalSprites.hpp`, `src/Palette.hpp`, `src/ui/HoverCard.hpp`, `src/Planetoids.cpp`, `tests/life.cpp`):
  - Added **Astrophage** (`SpeciesId::Astrophage`, `ASTROPHAGE` in Life tab), a spacefaring solar microbe (`3` obsidian-crimson Petrova palettes, pulsing red core, cap `24` per star-planet system) inspired by *Project Hail Mary*.
  - **Solar Radiation Absorption & Stifling**: Orbits stars in staggered corona shells, intercepting incoming solar radiation via a fast O(1) 16×16 spatial-hash pass (`updateAstrophagePhotons()`) that visibly dims/stifles solar output in large swarms and fills its dedicated **Light Energy Bank** (`0..100`, shown in the Life hover card).
  - **Red-Photon Propulsion & CO2 Mitosis**: Propels itself through space by firing real visible red exhaust photons (`652 nm`) opposite its thrust vector from its Light Energy Bank, periodically migrates to nearby `CO2`-bearing planets, consumes `CO2` to divide, and flies back to the star to recharge.
  - Seeded starter clusters (`3–4` Astrophage) around ~20% of orbiting micro-stars in **Ecosystems**.
- **Flare Coral Proactive Anti-Astrophage Defense** (`src/Life.cpp`, `src/life/Reproduction.cpp`):
  - When a swarm (`>= 5`) of Astrophage hovers near a star, **Flare Corals** proactively aim and erupt violent `Plasma` + `Helium` solar-flare jets toward the swarm, vaporizing Astrophage caught in the flare cone and plasma stream to keep blooms in check.
  - Added Check 116 to `tests/life.cpp` verifying solar stifling, `652 nm` red-photon drive + CO2 mitosis, and proactive Flare Coral defense.

### 0.39.5
- **Ecosystems & Post-Supernova Performance Pass** (`src/Life.cpp`, `src/Simulation.hpp`, `src/Radiation.cpp`, `src/Simulation.cpp`, `src/Solids.cpp`, `src/ui/WorldOverlays.hpp`, `src/ui/PhotonRenderer.hpp`, `src/SelfGravity.cpp`):
  - Replaced the O(photons × organisms) scan in `creditOrganismPhoton()` with an O(1) per-64×64-chunk `lightOrgChunkMask_`, eliminating major Radiation spikes on populated worlds.
  - Parallelized cross-chunk photon raymarching in `runVacuumSlice()` across all CPU threads (lowering parallel threshold `2048 → 1024`, with zero additional photon consolidation).
  - Optimized buried-solid thermal checks, settled-crust reaction/powder throttling, sleeping static cluster cadence (`1-in-16`), and draw-prep row/bounds hoisting (no row striding).
  - Fixed `GravityGrid` erasure/reindexing to remap `animals_[i].owner`, and updated `CoralFragment` to tumble off 45° `Starstuff` corners so it germinates reliably.

### 0.39.4
- **Solar Scarabs** (`src/Life.hpp`, `src/Simulation.hpp`, `src/Animals.cpp`, `src/AnimalSprites.hpp`, `src/sim/Exotics.cpp`, `src/Palette.hpp`, `src/ui/HoverCard.hpp`, `src/Planetoids.cpp`):
  - Added **Scarab** (`SpeciesId::Scarab`, `SCARAB` in Life tab), a golden solar beetle infestation (`3` metallic gold palettes, 6-legged scuttle + special golden wing-flutter animation) that scuttles on `Starstuff`, absorbs solar radiation and re-emits lower-frequency red/IR light, and preferentially consumes the heaviest stoked `Starstuff` (`Silicon > Oxygen > Carbon > Helium`) from within its star to breed (capped at 7 per star).
  - **Colony-Level Star Steering (`updateScarabSteering`)**: Swarms of `>= 2` Scarabs sense nearby free-floating gas clouds (`H2`, `He`, `N2`, `O2` — explicitly ignoring planets, planetary atmospheres, asteroids, rings, and `CosmicDust`), flutter their golden wings together, propel the star toward the cloud while avoiding planet corridors, and log a `Hazard` Chronicle entry (`"Scarab swarm steering star toward gas cloud"`).
  - **Jumping Ship**: When a nearby star (`<= 1400 px`) has more stoked `Starstuff`, some Scarabs (capped so not all abandon the host star) fly slowly across space (`0.36 px/tick`) to colonize it and help prevent unintended supernovas.
  - **Supernova Radiation Shield & Gold Death**: Dying Scarabs caught in a supernova absorb up to 45% of its radiation burst and turn into `Gold` pixels once the star is destroyed (also turning into `Gold` on normal death away from stars, while vanishing cleanly on normal star-surface death).
  - Seeded `2–3` Scarabs onto ~25% of orbiting micro-stars in **Ecosystems**, and added Checks 114–115 (including a 10-layout randomized steering/ship-jumping fuzz test) to `tests/life.cpp`.
- **Pitcher-Pod & Balloon Star Avoidance** (`src/Membrane.cpp`, `src/life/Balloons.cpp`): Prevented Pitcher-Pod soap bubbles and Balloons from targeting stars, gently deflecting them away if they drift near a star's outer shell.

### 0.39.3
- **Stellar Longevity & Asteroid Clearance** (`src/sim/Exotics.cpp`, `src/Planetoids.cpp`):
  - Extended stoked-starstuff fusion (`H → He → C → O → Si → Fe`) by **10×** with uniform per-stage duration (~`5k–13k` ticks/stage depending on star temperature), giving stars much longer lifespans and leaving ample time for future Scarab grazing.
  - Lowered `Starstuff` surface accretion conversion ratios to **1:20 (5%) for gases** and **1:10 (10%) for solids/liquids** (keeping full supernova ejecta output untouched), so stray asteroids or escaped planetary gas no longer cause premature supernovas while intentional stoking or consuming a planet still triggers dramatic core collapse.
  - Updated `sprinkleAsteroidsAndComets()` to keep asteroids and comets well outside the orbital/gravitational influence of stars and star-hosting worlds (`>= max(680..840, outer + 240)` px).

### 0.39.2
- **Solar Moth** (`src/Life.hpp`, `src/Simulation.hpp`, `src/Animals.cpp`, `src/AnimalSprites.hpp`, `src/Palette.hpp`, `src/ui/HoverCard.hpp`, `src/Planetoids.cpp`):
  - Added **Solar Moth** (`SpeciesId::SolarMoth`, `SOLAR MOTH` in Life tab), a luminous 3-variant spacefaring moth drawn to stars to charge up on bursts of visible starlight (`380–750 nm`), then flying back to nearby planets to roost and reproduce.
  - Ultra-tolerant (`-273..6500 °C`, never freezes in deep space, vanishes cleanly on death so dead moths never stoke stars), ignored by predators (Bears/Walruses), and strictly capped at `1–2` per star/planet system.
  - Added 3 celestial wing palettes (`Solar Luna Gold`, `Dawn Rose-Gold`, `Corona Gold-Cyan`) with 4-frame animated wingbeats, hover-card flight phase display (`Seeking Sun` / `Charging at Sun` / `Returning to Planet` / `Planet Roosting`), ~35% seeding on orbiting micro-stars in **Ecosystems**, and Check 113 in `tests/life.cpp`.

### 0.39.1
- **Camera Lock onto Moving Gravicenters** (`src/BodyEditor.hpp`, `src/main.cpp`, `src/Palette.hpp`):
  - Added a `FOLLOW` / `LOCKED` toggle button to the shift-click body overview header (`BodyEditor`) that locks `camera.target` smoothly onto a gravicenter's sub-pixel position (`GravityGrid::position()`) every frame.
  - Exits automatically on any panning input (Shift + drag, arrow keys, Chronicle jump, scenario load, or if the tracked body disappears/merges), while preserving lock when zooming in or out (centered on the followed body).
  - Added a subtle top-center HUD banner (`FOLLOWING: <Name> (pan to unlock)`) while camera lock is active.

### 0.39.0
- **Flare Coral** (`src/Types.hpp`, `src/Life.hpp`, `src/Life.cpp`, `src/life/PlantGrowth.cpp`, `src/life/Metabolism.cpp`, `src/life/Reproduction.cpp`, `src/Reactions.cpp`, `src/ChunkRenderer.hpp`, `src/ui/WorldOverlays.hpp`, `src/Palette.hpp`, `src/Planetoids.cpp`):
  - Added **Flare Coral** (`Material::Coral` + `Material::CoralFragment` seed in Life & Seeds tabs), a 7–10 px alien branching coral that roots directly on `Starstuff` (`800–9999 °C`) without consuming it.
  - Renders with a vibrant yellow-at-root to pink-at-tips gradient (6 per-colony palettes), pixel pulsation, and a soft pulsing pink-gold aura (`drawCoralAuras`).
  - Subsists on small thermal sips from its host star, vanishes cleanly on death (never stoking the star into supernova), and erupts (naturally or immediately when `Plasma` comes within 5 px) in violent solar-flare jets of `Plasma`, `Helium`, `CoralFragment` seeds (which roll off corals onto `Starstuff`), and a 25% chance of rare heavy elements launched at escape velocity clear of the star's gravity well.
  - Seeded `CoralFragment`s onto ~35% of orbiting micro-stars in **Ecosystems**, and added Check 112 to `tests/life.cpp`.

## 0.38 Stars & Stellar Physics

### 0.38.2
- **Scenarios & Worldgen Polish** (`src/ui/DebugAndMenus.hpp`, `src/Planetoids.cpp`, `src/Simulation.hpp`, `src/main.cpp`):
  - Made **Ecosystems** the default scenario on boot.
  - Reset the tick counter to `0` (`resetTickCount()`) whenever loading a scenario.
  - Extracted `sprinkleAsteroidsAndComets()` and added planetary dust rings (~20% of worlds in `Ecosystems` with biome-matched ring materials, plus ringed frontier worlds in `Eden`), free-floating fused asteroids, and wandering comets to both **Ecosystems** and **Eden** (with `Calorite` 5× rarer and `Cryolite` 2× rarer across both scenarios).
  - Reordered and curated the Scenarios drawer into the **3-row** panel layout: `Ecosystems → Eden → Planetoids → Volcanic World → Daisyworld → Sun + Chronite → Mechanisms` (hiding legacy/sandbox scenarios from the UI while keeping them intact in code).

### 0.38.1
- **Stellar Fueling, Onion-Shell Nucleosynthesis & Supernova** (`src/Types.hpp`, `src/sim/Exotics.cpp`, `src/ChunkRenderer.hpp`, `src/main.cpp`, `src/ElementDescriptions.hpp`):
  - Feeding matter onto a `Starstuff` star absorbs and converts it into a fuel-tagged variant (`Starstuff (Hydrogen)`, `Starstuff (Helium)`, `Starstuff (Carbon)`, `Starstuff (Oxygen)`, `Starstuff (Silicon)`, `Starstuff (Iron)`) displayed in the hoverover readout (~1:4 conversion for gases, ~1:3 liquids, ~1:2 rocks/powders, ~3:4 heavy metals).
  - Fueled pixels progressively fuse along `Hydrogen → Helium → Carbon → Oxygen → Silicon → Iron` (faster in hotter stars and interior cores), contributing progressively less heat weight (`1.00 → 0.78 → 0.58 → 0.38 → 0.18 → 0.00`) while sinking into concentric onion-shell density layers with a visually dark charcoal-crimson `Starstuff (Iron)` core.
  - **Core-Collapse Supernova**: when a star (`≥ 30 px`) reaches `≥ 35%` `Starstuff (Iron)` core ash, it violently detonates with a shockwave, dazzling flash, radial burst of Gamma rays, X-rays, UV, visible light, and Neutrons, and roughly mass-conserving hot ejecta biased by shell stage (up to `Gold`, `Lead`, `Platinum`, `Iridium`, `Osmium`, and `Plutonium` from the Iron core).
  - **Cosmic Dust Recycling**: loose stray `Starstuff` (`< 15 px`) decays into `CosmicDust` after ~900 ticks (slow enough not to interrupt pouring), while `CosmicDust` falling onto a star converts back into regular `Starstuff`.

### 0.38.0
- **Starstuff & Orbiting Micro-Stars** (`src/Types.hpp`, `src/sim/Exotics.cpp`, `src/ChunkRenderer.hpp`, `src/Palette.hpp`, `src/ElementDescriptions.hpp`, `src/Planetoids.cpp`):
  - Added `Starstuff` (in **Radioactive**), a dense (`34.0`) non-boiling liquid stellar plasma that naturally settles into circular micro-stars (`~30 px` = `~1020` mass, right at the gravicenter formation threshold).
  - Connected-component BFS (`updateStarstuff()`) continuously scales each star's equilibrium temperature by its connected pixel count (not gravicenter), spanning red-orange dwarfs (`30 px → 1500 °C`), orange-yellow suns (`60–90 px → 2350–3030 °C`), crisp white stars (`260 px → 6250 °C`), and blue-white giants (`450+ px → 9100–9500 °C`), with temperature-driven color ramping and sparse Neutronium-style flare pulsation.
  - Updated the **Ecosystems** scenario so ~80% of tree/grass-based (and Daisy) worlds spawn an orbiting micro-star (median `~66 px / 2500 °C`, right-skewed tail up to `~115 px / 3570 °C`, placed farther out at `520–685 px` without competing normal moons) verified over 50,000 ticks for orbital stability, gentle thermal equilibrium (`22–26 °C`), and healthy Tree/Grass starlight banks.

## 0.37 Mechanisms, Biosphere & Performance

### 0.37.8
- **Unified Material Registry & Single-Source Seed Mapping** (`src/Types.hpp`, `src/Life.hpp`, `src/Thermal.cpp`, `src/Radiation.cpp`):
  - Added compile-time O(1) `MaterialRegistry` (`materialMeta(Material)`) in `Types.hpp` unifying phase, physics, thermal, optical, fracture, electrical, and hazard traits with `static_assert` invariants (`validateMaterialRegistry()`), replacing duplicated local lookup tables in `Thermal.cpp` and `Radiation.cpp`.
  - Replaced the hand-maintained `seedTargetSpecies()` switch in `Life.hpp` with a compile-time `SeedToSpeciesTable` derived directly from `SpeciesSpec::seedMaterial`, guarded by `static_assert(validateSeedMapping())` so `isSeedMaterial()` and `SpeciesSpec` can never drift out of sync.
- **Life & UI Modular Splits** (`CMakeLists.txt`, `src/Life.cpp`, `src/life/`, `src/main.cpp`, `src/ui/`):
  - Extracted `src/life/Metabolism.cpp` (942 lines) and `src/life/Reproduction.cpp` (464 lines), trimming `Life.cpp` (`2,939 → 2,274` lines) and `Microbes.cpp` (`1,220 → 505` lines).
  - Extracted `src/ui/DebugAndMenus.hpp` (`DebugPanel`, `sidebar`, `ScenarioMenu`), `src/ui/PhotonRenderer.hpp` (`drawPhotonsAndTrails`), and `src/ui/HoverCard.hpp` (`drawLifeInspectorCard`), trimming `main.cpp` (`2,614 → 1,872` lines).

### 0.37.7
- **Centralized Species & Material Metadata** (`src/Life.hpp`, `src/Life.cpp`, `src/Types.hpp`, `src/Solids.cpp`, `src/Radiation.cpp`, `src/Simulation.cpp`):
  - Added declarative `usesLight`, `absorbsPhotons`, `reflectsPhotons`, and `isEmbeddedGround` flags to `SpeciesSpec`, replacing scattered per-species whitelists in `inspectOrganism()`, `creditOrganismPhoton()`, and root-contact checks.
  - Centralized `isFuseableExplosive(Material)`, `isHazardElement(Material)`, and `hazardElementName(Material)` in `Types.hpp`, removing duplicated hazard/explosive whitelists across `Solids.cpp`, `Radiation.cpp`, and `Simulation.cpp`.
- **Modular Subdirectory Refactor** (`CMakeLists.txt`, `src/sim/`, `src/life/`, `src/ui/`):
  - Split `Simulation.cpp` (5,835 → 1,496 lines) into `src/sim/Explosives.cpp`, `src/sim/Electronics.cpp`, and `src/sim/Exotics.cpp`.
  - Split `Life.cpp` (6,347 → 2,939 lines) into `src/life/PlantGrowth.cpp`, `src/life/Microbes.cpp`, and `src/life/Balloons.cpp`.
  - Extracted `drawBlackbodyAuras()` and `drawGasAuras()` from `main.cpp` into `src/ui/WorldOverlays.hpp`.
  - Kept all core flat data structures (`ParticlePool`, `ChunkGrid`, `Simulation`, `Organism`/`Animal` structs) unchanged for zero-overhead performance.
- **Test Coverage & Brems Benchmark** (`tests/reactions.cpp`, `tests/life.cpp`, `tests/benchmark.cpp`):
  - Added Check 57 (`MoltenPlutonium`/`GaseousPlutonium` phase transitions, `Iron + Soil/Brine → Rust`, `Iron` Haber-Bosch, deep-buried `Rot → Oil/Plastic`) and Check 111 (`RedFlower` 1000 nm IR absorption via `SpeciesSpec`, `YellowFlower` `SulfuricAcid → Sulfur/Phosphor`).
  - Added `--brems` benchmark mode to `planetoid-bench` (67.9k-particle hot Brems cloud + 5 nearby planetoids).

### 0.37.6
- **Molten & Gaseous Plutonium** (`src/Types.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`, `src/Palette.hpp`):
  - Added `MoltenPlutonium` (melts at `640 °C`, density `3.20`) and `GaseousPlutonium` (boils at `3228 °C`, density `0.36`) with green-teal liquid/vapor visuals, phase-menu support, and full fission/neutron-capture continuity across all three phases.
- **Hot Brems Gas Cloud Radiation & Drawing Benchmaxxing** (`src/Radiation.cpp`, `src/ChunkGrid.hpp`, `src/main.cpp`):
  - Parallelized transparent-gas transmission (`80–97%`) and scattering inside `runVacuumSlice()` across all CPU cores (using lock-free `chunkMaterials()` reads and exact `(forcedX, forcedY)` absorption handoff so optical depth is 100% preserved), lowering the parallel threshold from `16k → 2k` photons (**~70% faster** radiation in hot Brems clouds).
  - Added energy-conserving temperature-tiered packet consolidation: **IR** (`< 2500 K`) consolidates gently above `45k` photons, **Visible** (`2500–5500 K`) above `90k`, and **UV+ / Brems** (`≥ 5500 K`) has **zero** consolidation so high-energy wavefronts stay smooth and full-resolution.
  - Rewrote `drawBlackbodyAuras()` to scan only visible `hotThermal` chunks (via `r.rows` bitmasks, zero parity flicker) instead of all 250k+ particle slots.
  - Tightened Normal-view sub-UV photon culling (`zoom < 0.55`), never strided UV+/X-ray/gamma or Neutron draws, switched non-UV storm striding to a stable `p.id` hash, and added hysteresis + EMA smoothing to `nonUvStride`, `softGlow`, and `maxUvGlows` to eliminate threshold-chatter flickering.

### 0.37.5
- **Element Physical Properties Strip** (`src/Palette.hpp`, `src/main.cpp`):
  - Added a right-aligned programmatic physical properties readout in the dispense description bar (`density`, `freezing/melting/boiling point` — plus `charring`, `calcining`, `rupture`, `breakdown`, and `ionizing` labels where appropriate), respecting active phase checkboxes and showing parenthetical target names only for distinct materials.

### 0.37.4
- **Long-Run Ecosystems TPS & Overview Rendering Pass** (`src/Solids.cpp`, `src/Simulation.cpp`, `src/History.cpp`, `src/Life.cpp`, `src/Thermal.cpp`, `src/WorldPixels.hpp`, `src/main.cpp`):
  - Eliminated 12 ms `Other` spikes by staggering `updatePlanetaryHistory()` to 1 planetoid every 30 ticks on multi-body worlds (every 180 ticks on 1–2 body worlds) with stride-2 sampling on large bodies (`> 12k` cells).
  - Optimized `updateSolids()` by reusing thread-local buffers and fast-skipping truly sleeping static clusters (`> 64` clusters) on 7 of 8 ticks instead of running reaction scans on every living plant pixel every tick.
  - Throttled settled cool powder/liquid reactions (`1-in-4` on `> 60k` scheduled), raised settled-powder throttle on `> 100k` scheduled worlds, scaled `heatInterval` to `12` above `200k` particles, precomputed O(1) `(body, species)` sets in `checkSeedArrivals()`, and raised `ReqCheckStride` `4 → 8` above 120 organisms.
  - Skipped redundant overview `rasterize()` shading once a pixel is opaque, density-scaled `drawGasAuras()` radius/opacity at extreme zoom-out so stray deep-space gas stays constrained, and slowed liquid shimmer cadence `5 Hz → 3 Hz`.
- **Closed Red Flower + Core-Eater Loop & Photon Bank Fixes** (`src/Density.cpp`, `src/Types.hpp`, `src/Reactions.hpp`, `src/Reactions.cpp`, `src/Life.cpp`):
  - Lowered `Rust` density to `1.48` (below rock `1.80`, above `Soil` `1.45` so it never uproots `Grass`) with buoyant outward upwelling through denser rock/metal so Core-Eater `Rust` reaches the surface, added `Iron + Soil → Rust` (`RxIronRustSoil`), and tightened `RedFlower` search radius to `20 px`.
  - Fixed `creditOrganismPhoton()` missing `RedFlower`, `YellowFlower`, and `PurpleFlower` (and `inspectOrganism()` missing `PitcherPod`/`Plastivore`), and added gentle continuous `photonEnergyBank` decay (`-0.0005 / tick`).

### 0.37.3
- **Ecosystem Tuning & Closed Loops** (`src/Life.hpp`, `src/Life.cpp`, `src/Animals.cpp`, `src/Types.hpp`, `src/Reactions.hpp`, `src/Reactions.cpp`, `src/Simulation.cpp`, `src/Planetoids.cpp`, `src/Membrane.cpp`):
  - **Burrower**: reduced cave deletion `15% → 3%` (fusing walls only on delete), reduced `Soil` conversion to `30%`, added outer-crust depth bias (`> 9 px` steers outward) and smooth traversal through existing fused tunnels, and tuned reproduction to ~1 egg/lifetime.
  - **Core-Eater**: slowed metabolism, raised `Rust` waste share `50% → 70%`, and tuned reproduction to ~1–1.5 spores/lifetime.
  - **Iron / Rust**: raised `Iron` `stratificationResistance` (`0.28 → 5.0`) at density `3.30` (matching `Plutonium`), and added `Iron + Fog`, `Iron + Brine`, and slow dry `Iron + O2 → Rust`.
  - **Orange Flower & Deep `Rot`**: `OrangeFlower` now also eats `Oil + O2 → CO2 + Water`; deeply buried `Rot` (`≥ 2` rock px radially outward) stays awake through its countdown and diagenetically converts to `50% Oil`, `15% Plastic`, `35% Soil`.
  - **Purple Flower & Ammonia**: `PurpleFlower` now consumes any-phase `Ammonia` with a soft IR gate and **cools** gently (`≥ -76 °C`); added `Iron`-catalyzed Haber-Bosch and atmospheric `Lightning` `N2 + H2 → Ammonia`.
  - **Yellow Flower & Sulfur**: flipped `YellowFlower` to consume `SulfuricAcid`/`GaseousAcid` (soft IR gate) → `Sulfur + O2` + buoyant `Phosphor` (`density 1.15`, spawned near tip); `SulfurCaldera` and hot sulfur worlds now spawn preexisting `SulfuricAcid` lakes.
  - **Trees, Grass & Bears**: soft-gated photosynthesis (slow dark baseline, faster in starlight/IR), boosted `Tree` hardiness/replacement, and fixed a bug where hungry Bears (`< 35%` hunger) aborted hunts—widening Bear scent/hunt radii, boosting `chaseSpeed`, and granting an immediate bite on kills.
  - **Panspermia & Bubbles**: bumped Pitcher Pod bubble and Balloon hitchhiker seed pickup chances to ~2/3, and updated bubble membrane wiggle in `Membrane.cpp` to push loose external powder/liquid 1–2 px outward so powder no longer freezes bubbles elongated.
- **Hoverover Metabolism UI** (`src/Life.hpp`, `src/Life.cpp`, `src/main.cpp`):
  - Upgraded animal and organism hoverover cards with a dedicated **Metabolism** section showing diet/hunger bonus, a color-coded **Hunger** bar, and a **Light / IR bank** bar for phototrophic species.

### 0.37.2
- **Subtle Liquid Color Drift** (`src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/main.cpp`):
  - Added gentle animated color drift within each liquid's palette to suggest subtle motion even at rest (behind a `Liq flow` toggle in Settings, default ON), and bumped `Mushroom` fallback `Soil+CO2` diet bonus `+380 → +520`.

### 0.37.1
- **Clean Rising Mushroom Cap Growth** (`src/Life.cpp`):
  - Reworked `Mushroom` growth so caps grow symmetrically center-out as a rising button cap (`growCapAtScale` + `tryLiftCap` with rollback guard) instead of filling cap pixels randomly after the stalk finishes.

### 0.37.0
- **Procedural Ancient Mechanisms (`src/Mechanisms.hpp`, `src/Mechanisms.cpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Palette.hpp`, `src/ElementDescriptions.hpp`, `src/main.cpp`)**:
  - Added a standalone, reefbuilder-ready `MechanismPlan` generator (`generateMechanismPlan` / `stampMechanismPlan`) producing **14 compact, spindly 3px-wide multi-stage Rube Goldberg contraptions**: `OpticalPlasmaRelay`, `BlackbodyDelayBridge` (Brimstone-heated `Sand` thermal-delay bead glowing into a `SolarCell` + `TempSensor`), `ThermalFlipFlop` (hysteresis `Switch` oscillator with `Iron`/`Rust` control buses), `OpticalPinballTriangle`, `ArcPressureTrigger` (plasma-arc shockwave tripping a `PressurePlate`), `PhosphorCapacitor`, `BrimstoneVolcanoClock`, `SwitchAlternator`, `ChaffShockRelay`, `SpongeCryoCondenser`, `PlatinumSanctuaryCrown`, `NeutronTransmuter`, `TeslaTrident`, and `PyroSignalPod`.
  - Added staggered per-battery phase offsets (`aux0`), a deep-space **`MECHANISMS`** showcase scenario (16 contraptions, no planetoids), and a **`MECHANISM`** placement tool (overwrites solid pixels).
- **Electronics & Spark Fixes & QoL** (`src/Simulation.hpp`, `src/Simulation.cpp`, `src/Reactions.cpp`, `src/Brush.hpp`):
  - Fixed infinite runaway spark loops caused by duplicate handles in `activeSparkHandles_` (unified via `isSparkTrackedParticle()`) and `TeslaCoil` lightning bolts re-sparking their own fused cluster (`sourceSolidGroup`), and nudged `sparkCooldown` `7 → 11` ticks.
  - Extended sparked `Platinum` catalysis range **4×** (up to `20 px` using near-ring + strided sampling).
  - Scoped in-world Electronics config setters (`Emitter`, `TempSensor`, `Beacon`, `Peltier`, `Thruster`) to the 8-connected component of that material instead of the entire fused `SolidCluster`, so multiple emitters on the same fused craft can aim independently.
  - Painting `Conduit` now overwrites existing matter in the brush (except singularities/Grail/VacuumSeed), and painting `Repeater` overwrites `Conduit`.
- **Fused Solids Self-Gravity Stability** (`src/Solids.cpp`, `tests/solids.cpp`):
  - Added a Newton's 3rd Law / combined-assembly potential guard in `tryShiftSolidCluster()`, 2D obtuse-angle oscillation damping, and a topple energy guard so touching fused chunks forming a gravicenter settle cleanly without jostling; added a 20-trial self-gravity fuzz test (`tests/solids.cpp`).
- **Biosphere Fixes** (`src/Life.cpp`, `tests/life.cpp`):
  - Fixed `Balloon`s dying right as they finished inflating by raising the unbuilt-bulb timeout from `360 → 900` ticks (accounting for the Stage 0 stalk) and lowering completion threshold `40 → 36` px.
  - Fixed `Methanogen` (and `Thermophile` / `Serpentinizer`) cooking themselves and their spores by clamping `addLocalBioHeat` caps safely below their germination/survival limits (`120°C → 46°C`, `260°C → 210°C`, `160°C → 138°C`).
- **Neutronium Transmutation & Performance Fixes** (`src/Simulation.cpp`, `src/Thermal.cpp`, `src/ChunkGrid.cpp`, `src/Reactions.cpp`, `src/Radiation.cpp`, `src/Translation.cpp`, `src/Brush.hpp`):
  - Eliminated per-tick full 200k-particle schedule rebuilds from `eraseAt()`, melting solids (`Thermal.cpp`), and gas-only deep-space chunk wakes (`ChunkGrid.cpp`) — **18× faster** `Sleep / schedule` in `Ecosystems`.
  - Sped up late-game (200k-tick) `Powder` time by running settled dormant seed/spore checks every 32 ticks with alternating-parity stride-2 atmosphere scans on large worlds (`> 15k` scheduled).
  - Stopped exponential `ChaffBomb → 15× Chaff → ChaffBomb` particle/mass multiplication under heavy `Neutronium` blasts (`Fireworks`/`Cluster`/`ChaffBomb` transmutation probability `0.50 → 0.015`, `Chaff → ChaffBomb` `0.0`), deferred `refreshChroniteFields()` out of the per-neutron loop, and pre-filtered overlapping grids per chunk in `Translation.cpp`.
  - Fixed right-click erasing failing on particles and spiking lag when `Photon`/`Neutron` was selected (`Brush.hpp` now always erases particles and clears photons/neutrons in a single O(photons) `erasePhotonsInRadius()` pass).

## 0.36 Electronics & Spark

### 0.36.4
- **TPS Readout & Frame Pacing** (`src/main.cpp`, `src/Palette.hpp`):
  - Added a live `TPS` counter right-aligned next to `FPS` in the sidebar.
  - Removed `FLAG_VSYNC_HINT` (keeping `SetTargetFPS(60)`), added ±`1.5 ms` frame-time snapping around `1×`/`2×` `FixedStep`, and raised the 2nd catch-up step budget from `55%` to `75%` of `FixedStep` to eliminate 0/2-tick judder and sudden half-speed cliffs.

### 0.36.3
- **`Sanctuary` (`ID 111`, `Electronics`)** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Life.cpp`, `src/Animals.cpp`, `src/Reactions.cpp`, `src/main.cpp`):
  - Powered life-support dome that projects a visible green boundary circle (`r = 48 px`); lifts temperature, atmosphere, and hunger/metabolism requirements for plants, seeds, and animals inside it (keeping `RootContact` / ground requirements and material thermal limits).
  - Runs for `1800` ticks (`20×` Battery cycle) per incoming `Spark`, flickering visibly during the final `900` ticks before shutting off; melts/shatters into `Platinum`.
- **`Switch` (`ID 112`, `Electronics`)** (`src/Types.hpp`, `src/Simulation.cpp`, `src/WorldPixels.hpp`, `src/main.cpp`):
  - `Conduit`-only signal gate that glows **green (`ON`)** or **red (`OFF`)**. A `Spark` arriving from **fused `Iron`** enables the whole connected `Switch` component; a `Spark` from **fused `Rust`** (now conductive) disables it; Shift-clicking in the world also toggles it manually.
- **5 New Spark-Material Interactions** (`src/Simulation.cpp`, `src/Reactions.cpp`, `src/WorldPixels.hpp`):
  - **`Sponge`** (whole connected component): immediately releases all absorbed liquid when sparked.
  - **`Platinum`** (whole connected component): electrically boosted for `28` ticks (`>` inter-spark cooldown), extending catalysis range (`+3 px`, up to `5 px`) and multiplying low-probability reaction rates `6×`.
  - **`Phosphor`** (whole connected component): immediately dumps all stored photon energy in a single burst when sparked.
  - **`Brimstone`** (whole connected component): immediately triggers an active volcanic eruption phase when sparked.
  - **`Chaff`**: puffs outward with a small pressure burst and radial kick when sparked.

### 0.36.2
- **9 New Electrical Doodads & Interplanetary Solar Relays** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`, `src/Animals.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/ElementDescriptions.hpp`, `src/main.cpp`):
  - **`Electrode` (`102`)**: Arcs a sizzling stream of hot `Plasma` to the nearest clear-LOS `Electrode` within `6–64 px` when sparked, relaying current across the gap.
  - **`Pressure Plate` (`103`)**: Emits a `100`-strength `Spark` pulse when stepped on by animals or hit by falling debris or blast pressure.
  - **`Beacon` (`104`)**: Animal attractor/repulsor (Shift-click in dispenser or world to toggle `ATTRACT` / `REPEL`); emits a `60 px` steering pulse when sparked.
  - **`Emitter` (`105`)**: Triggered `Photon` or `Neutron` beam emitter (Shift-click in dispenser or world to choose Photon/Neutron, angle, wavelength, or **`TRACK SOLAR`** auto-tracking!). Can also be directly linked to a specific orbiting `Solar Cell` with the **`LINK`** tool for live-tracking interplanetary relays.
  - **`Solar Cell` (`106`)**: Photovoltaic panel that absorbs incoming visible/UV `Photon`s (`< 780 nm`) and converts them into `100`-strength `Spark` pulses.
  - **`Temp Sensor` (`107`)**: Thermostat (Shift-click in dispenser or world to set threshold `T °C` and `ABOVE > T` / `BELOW < T`) that pulses `Spark` when its temperature crosses the threshold.
  - **`Peltier` (`108`)**: Electric thermal coil (Shift-click in dispenser or world to toggle `HEAT` / `COOL`) that strongly heats (`+180 °C`) or cools (`-80 °C`) its 3×3 neighborhood when sparked.
  - **`Thruster` (`109`)**: Electric directional pressure/wind jet (Shift-click for `AUTO` outward or fixed angle `0..359°`) that blows a 6-px plume and imparts reaction recoil to fused craft.
  - **`Repeater` (`110`)**: Signal amplifier that restores any incoming `Spark` back to full `100` strength after a 2-tick delay with a 24-tick anti-loop cooldown.
- **Burrower Population & Karst Balance** (`src/Life.hpp`, `src/Life.cpp`, `src/Reactions.cpp`):
  - Slowed `Burrower` reproduction (`2400–4000` ticks), added living-Burrower crowding caps (`<= 10` per planetoid, no hatching within `10 px` of another Burrower), and reduced permanent cave rock deletion from `35%` to `15%` (skipping large existing cavities) so Burrowers carve natural caves without hollowing out Eden.

### 0.36.1
- **Spark-Detonated Explosives** (`src/Simulation.hpp`, `src/Simulation.cpp`):
  - `Spark` (including current carried by insulated `Conduit` wires!) now triggers/ignites all non-contact explosives: `Nova`, `Quake`, `Frost`, `Flashbang`, `Fireworks`, `Chaff Bomb`, `Cluster`, `Thermite`, `Nitroglycerin`, and `Fuse`.
- **Triggered `Nova`, `Quake`, `Frost`, & `Flashbang`** (`src/Simulation.cpp`, `src/Types.hpp`, `src/ElementDescriptions.hpp`):
  - `Nova`, `Quake`, `Frost`, and `Flashbang` no longer detonate on plain matter contact:
    - `Nova`, `Quake`, and `Flashbang` require `Fire`/`Plasma`/`Lava`/high heat, `Spark`, or blast pressure (`|p| >= 16`).
    - `Frost` now dispenses at room temperature (`20 °C`), ignores `Fire`/heat, and detonates only on deep cold (`< -50 °C`), `Spark`, or blast pressure (`|p| >= 16`).

### 0.36.0
- **Spark & Electronics System** (`src/Types.hpp`, `src/ParticlePool.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Solids.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/Brush.hpp`, `src/WorldPixels.hpp`, `src/ElementDescriptions.hpp`, `src/main.cpp`):
  - Added a new **`Electronics`** category in the palette containing **`Spark` (`98`)**, **`Conduit` (`99`)**, **`Tesla Coil` (`100`)**, and **`Battery` (`101`)**.
  - **Directional Finite-Strength `Spark`**: Placed over conductive materials (does nothing on insulators/empty space) with Shift-click tunable strength (`10–500`, default `100`). Propagates synchronously across 8-connected neighbors with a 3-tick refractory cooldown (forming clean directional pulses in wires and expanding circular/octagonal rings in bulk metal without looping forever), subtracting material resistance (`0.5` Conduit, `1.0` Gold/Platinum/TeslaCoil/Battery, `2.0` Iron/Mercury/Gallium, `2.5` Lead/Iridium/Osmium, `3.5` Brine/Acid/Carbon/Chaff, scaled by `1.414` on diagonals) until reaching `0`. Imparts mild Joule heating proportional to resistance, renders with a strength-fading yellow tint + additive glow, and displays `"Spark (<Material>)"` on hoverover.
  - **`Conduit` (`99`)**: Low-resistance (`0.5`) insulated wire that conducts `Spark` only to itself and other `Electronics` elements (never shorting into adjacent `Iron`/`Gold`/`Brine`). Breaks/melts into `Iron`/`MoltenIron`.
  - **`Tesla Coil` (`100`)**: High-durability (`fractureStrength = 220`, melts at `1800 °C` into `MoltenIron`) coil that discharges branching `Lightning` bolts outward when energized by `Spark` (and lightning striking any conductor also injects a `Spark` pulse).
  - **`Battery` (`101`)**: Power cell that periodically pulses `100`-strength `Spark` into adjacent conductors every `90` ticks; melts/shatters into `SulfuricAcid`.
  - **Non-Sticky Default-Fused Placement**: Selecting `Conduit`, `Tesla Coil`, or `Battery` automatically enables `FUSED` (uncheck to place as powder) and automatically clears `FUSED` when switching to any other element.

## 0.35 Lightning & Weather

### 0.35.3
- **Volcanic & Pyrocumulus Smoke/Soot Lightning** (`src/Gas.cpp`, `src/Reactions.cpp`):
  - Large, dense, hot or turbulent `Smoke` and airborne `Soot` plumes (from volcanic eruptions, large forest fires, or atmosphere-burning events — boosted by nearby `Steam`/`Fog`/`Fire`/`Lava`/`Pumice`) now accumulate triboelectric charge and discharge branching `Lightning` bolts (`intensity 0.42–0.55`).
  - Tuned with a high plume-density threshold (`ashDensity >= 11` across a 12-px stride-2 neighborhood) and activity/heat gating so small wisps of smoke or cold settled soot piles do not trigger lightning.
- **Element Descriptions** (`src/ElementDescriptions.hpp`, `src/Palette.hpp`):
  - Added centralized `neutronDescription()` and `Material::Lightning` tooltip descriptions.

### 0.35.2
- **`Ecosystems` Scenario Gravity Fix** (`src/Planetoids.cpp`):
  - Fixed `seedEcosystems` calling `clear()` instead of `clearSpace()`, which left the scenario in legacy fixed-rail gravity mode (missing outer gravity radii and broken moon gravity wells).
- **Shallowly Buried Seeds & Shoots Push Upward** (`src/Reactions.cpp`, `src/Life.cpp`):
  - Seeds and 1-px newly-sprouted surface plants buried under `1–3 px` of loose unfused soil/rock/sand (with open air/gas — or `Water`/`Brine` for `Kelp` — within `4 px` radially outward) now slowly swap upward pixel-by-pixel to break through to the surface and grow instead of getting stuck underground.

### 0.35.1
- **Fog & Clouds (`ID 97`, `Gases`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/Simulation.hpp`, `src/Gas.cpp`, `src/Reactions.cpp`):
  - Added `Material::Fog` (`97`) in the `Gases` menu: a soft luminous white-silver gas (`density = 0.095`) that freezes into `Ice` at `0 °C` and boils into `Steam` at `100 °C`.
  - **Cloudlike Clumping & Altitude**: Medium-range cohesion (`r = 2..6`), soft cumulus horizon-flattening, reduced wiggle, and gentle cloud-base buoyancy let diffuse `Fog` coalesce into distinct puffy cumulus clouds hovering `~8–12 px` above planetary terrain while drifting naturally with wind.
  - **Rain Cascades & Cloud Lightning**: Clouds slowly condense into falling `Water` raindrops; each condensing droplet excites neighboring `Fog` within `4 px` so rain showers cascade across a cloud. Thick stormclouds (`cloudFog >= 12`) periodically emit small branching `Lightning` bolts downward.
  - **Natural Formation**: Exposed warm surface `Water` (`>= 14 °C`) gently evaporates into `Fog` (strictly humidity-capped so oceans stay stable), and cooling `Steam` (`100–114 °C`) can billow into `Fog` clouds.

### 0.35.0
- **Lightning (`ID 96`, `Explosives`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Reactions.cpp`, `src/main.cpp`):
  - Added `Material::Lightning` (`96`) in the `Explosives` menu: instead of filling the brush, clicking or holding generates a jagged, branching fractal bolt from the brush center scaled by brush size, attracting naturally toward nearby metallic conductors (`Iron`, `Gold`, `Platinum`, `Lead`, `Mercury`, `Brine`, `Chaff`).
  - **Stepped-Leader Growth & Return-Stroke Glow**: Bolts propagate progressively from source to tips over `3–5` ticks with a 3-layer additive electric blue-cyan-white glow, return-stroke surge, and impact flare; `Lightning` pixels decay cleanly into nothing after a brief countdown.
  - **Impact Physics & Ignition**: Strikes impart strong local heat (`+850 °C` direct, `+280 °C` 3×3 splash) and thunderclap pressure, vitrify `Sand` into `Glass` (fulgurites), and ignite flammable materials (`Wood`, `Leaf`, `Oil`, `Hydrogen`, `Methane`, etc.) when an appropriate oxidizing atmosphere is present.
  - **Piezoelectric `Quartz`**: Updated high-pressure `Quartz` sparking to emit tiny crackling `Lightning` mini-arcs instead of plain `Fire`.

## 0.34 Nuclear Physics

### 0.34.2
- **Neutronium (`ID 95`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/Brush.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`):
  - Added `Neutronium` (`95`) to the `Radioactive` menu: an ultra-dense (`85.0 > Osmium`), high-stratification-resistance (`100.0`), pulsing blue-white powder dispensed fused by default.
  - **Fused Stability & Clean Neutron Burst**: Stable while fused (including if broken into smaller fused chunks). When shattered into loose powder by low-moderate pressure (`fractureStrength = 30`), `MoltenGallium`, nearby `Platinum` catalyst, or `>= 5` passing neutrons in a short window, it cleanly decays into `15–25` high-charge neutrons (default `20–50` charges, weighted random `-15..+15` offset) with **zero heat and zero pressure** — pure transmutation without blast destruction.
  - Neutrons pass straight through `Neutronium` without transmuting or being screened (so the planet below still gets transmuted), while still counting toward destabilizing nearby `Neutronium`; neutrons have only a `0.1%` chance to transmute another element into `Neutronium`.
- **Shift-Click Menus for `Neutron` & `Neutronium`** (`src/ToolEditor.hpp`, `src/Palette.hpp`):
  - Shift-click either `Neutron` or `Neutronium` in the `Radioactive` strip to tune neutron charges (`1–100`, or `0 = 20–50` for Neutronium) and pick between `RANDOM +-R` (`1–50`, weighted toward 0) or `FIXED OFFSET` (`-50..+50`, non-zero).

### 0.34.1
- **Lead Radiation & Neutron Shielding** (`src/Radiation.cpp`):
  - `Lead` (and `MoltenLead`) now absorbs 100% of incoming neutrons without transmuting, and cleanly absorbs X-ray/gamma-ray photons (`<= 10 nm`) with attenuated thermal load for building reactor containment and radiation bunkers.
- **Carbon Neutron Reflector & Moderator** (`src/Radiation.cpp`):
  - `Carbon` now reflects 85% of incoming neutrons off the local surface normal without transmuting while moderating (slowing) fast neutrons — enabling criticality assemblies around `Plutonium` cores.
- **Limestone Reactions & Planet Geology** (`src/Reactions.hpp`, `src/Reactions.cpp`, `src/Planetoids.cpp`):
  - Added standalone thermal calcination (`>= 825 °C -> CO2 / Sand`) and vigorous `SulfuricAcid + Limestone -> CO2 / Water` neutralization fizz.
  - Added `Limestone` as a procedural planetoid base rock, stripe rock, mineral fleck, and boulder type.
- **Quartz Piezoelectric Sparking** (`src/Reactions.cpp`):
  - Under high pressure (`|p| >= 16`), `Quartz` emits small brief `Fire` sparks into adjacent open/gas cells, enabling pressure-triggered igniters.

### 0.34.0
- **Plutonium (`ID 94`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`):
  - Added `Plutonium` (`94`) to the `Radioactive` menu: a fissile teal-blue-green powder with Iron-like density (`3.50`) and high stratification resistance (`100.0`) so it stays where placed on surfaces; fuseable.
  - **Neutron-Induced Fission**: Absorbing a neutron triggers nuclear fission instead of transmutation — releasing `2–4` fast neutrons, intense local heat (`+1400 °C` core, `+350 °C` neighborhood splash), and a strong blast pressure wave (`+75`).
  - **Mass-Conserving Decay Products**: Decays into `Iron` (`65%`) or splits (`35%`) into two random lighter elements whose IDs sum to `94` (`a + b == 94`), strictly conserving total mass and excluding `Bremsstrahlite`, `Photon`, `Neutron`, `Fire`, all `Special` elements, `Strangelet`, and antimatter.
  - **High-Pressure Spontaneous Fission**: Under high pressure (`>= 14.0`), `Plutonium` has a low pressure-scaled chance per tick to spontaneously fission and ignite a supercritical chain reaction without an initial neutron.

## 0.33 Planetary Chronicle & Simulation Polish

### 0.33.2
- **Surface Cleanliness & Plant Percolation** (`src/Flow.cpp`, `src/Powder.cpp`, `src/Reactions.cpp`, `src/Life.cpp`):
  - Liquids (`Ethanol`, `Soap`, `Water`, etc.) occasionally percolate across 1–3 living plant pixels toward downhill open cells or adjacent matching liquid, and loose powders resting on living canopies gently sift through to the ground below.
  - `Yeast` (`Ethanol`, output cut by 50%) and `Green Flower` (`Soap`) deposit directly into an existing nearby pool (`>= 4` px within `10` px) when one is available, keeping pools consolidated instead of speckling the surface.
  - `Pitcher Pods` now preferentially consume nearby `Soap` over `Water`/`Brine` when launching bubbles; abiotic `Soap` bubbles now form using only 10% of their ring perimeter (~90% fewer pixels) and evaporate 90% of their shell on pop; `Plastivores` starving after finishing cleanup have a ~33% chance to go dormant in place as a `PlastSpore`; all seeds/spores now sink cleanly through `Water`.
  - Accelerated organic decay (`Leaf`, `Fungus`, `FlowerPetal` rot `220–460` ticks, `Wood` `2200–4000` ticks, `Rot -> Soil` `450–850` ticks) and added crowded-seed senescence (only on planetoids when `>= 2` other seeds of the exact same material sit within `5` px; isolated soil seeds and space-drifting seeds stay dormant forever).
  - Reduced `Balloon` pop debris from `33%` to `15%` (~3–4 px per popped balloon) with a `25% Plastic / 50% Balloon Spore / 25% Glitter` split and halved bulb organic growth cost (`growthFuel = 8`).
- **Distinct Plant Silhouettes & Spacing** (`src/Reactions.cpp`, `src/Life.cpp`):
  - Widened germination spacing for `Grass` (`2` px), `Tree` (`5` px), `Mushroom` (`4` px), `Moss` (`4` px), `Mold` (`2` px), `Flowers`/`Daisies` (`4` px), and `Pitcher Pod` (`5` px), synced with the seed inspector tooltip.
  - Added a soft growth repulsion bias so adjacent plants lean away from neighbors and tree canopies, mushroom caps, and grass blades prefer uncrowded cells when available.
- **Larger, Richer `Eden` & Sunken Lake Basins** (`src/Planetoids.cpp`):
  - Scaled `Eden` on wide maps up to `50–75k` mass (`r = 68–78`) with stronger surface topography, guaranteed boulders, caves, quartz crystals, optional tufa towers, and richer interior mineral veins.
  - Reworked worldgen `Soap` lakes, `Ethanol` pools, and starter liquid basins to carve constant-radius depressions with ~`1.6` px dry rim freeboard on dry land so lakes stay neatly inside their basins instead of sloshing across the surface.

### 0.33.1
- **Calmer Universe Tuning** (`src/Radiation.cpp`, `src/Simulation.cpp`):
  - Reduced `Cosmic Dust` radiation emission (both visible photons and neutrons) by **3×**.
  - Reduced neutron transmutation probabilities into hazardous elements: `Strangelet` **10×** lower (`0.05%`), `Bremsstrahlite` **5×** lower (`0.4%`), `Cryolite` & `Calorite` **3×** lower (`1.67%`).
- **Visual & UI Polish** (`src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/WorldPixels.hpp`, `src/main.cpp`):
  - Updated `Cosmic Dust` to a deep slate-blue-gray base (similar to deep space yet clearly visible) with occasional slow rainbow sparkles and no motion-glow.
  - Restricted radiation photon glow auras to Normal (`7`) and Temperature (`6`) views only.
  - Restyled `Cluster` to majority orange with occasional red flecks; toned down in-world `Brimstone` sparkliness.
  - Renamed `ANTI-H2` → `ANTIHYDROGEN` and `BLN SPORE` → `BALLOON SPORE`.
  - Calmed aggressively sparkly sidebar swatches (`Nova`, `Quake`, `Thermite`, `Chaff Bomb`, `Antiwater`, `Antihydrogen`, `Chaff`, `Brimstone`) and gave `Glitter` & `Balloon Spore` larger multicolored sub-rectangle swatches.

### 0.33.0
- **Planetary History Ledger & Global Chronicle View (`H`)** (`src/History.cpp`, `src/ChroniclePanel.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`, `src/Life.cpp`, `src/Animals.cpp`, `src/SelfGravity.cpp`, `src/main.cpp`):
  - Tracks per-planetoid deep-time history across 4 categories (**Life**, **Climate**, **Cosmic**, **Hazard**) with automatic time-window bundling:
    - **Life**: New species germinations, migration arrivals (`from <Origin>`), evolution/abiogenesis, species extinctions with exact cause (`Starvation`, `Overheating`, `Hunted`, etc.), and automatic **Mass Extinction** headlines (`>= 3` species lost within `400` ticks).
    - **Climate**: 11-tier phase-aligned temperature regime swings (from `Cryogenic < -78 °C` through `Temperate 0–35 °C`, `Incandescent 525–1200 °C`, `Molten`, to `Vaporized > 2800 °C`, with hysteresis & dwell to prevent boundary spam), ocean formation/freezing/boiling, atmosphere composition shifts, and volcanic eruptions.
    - **Cosmic**: Body formation from debris, impacts/collisions, mergers/absorptions, and orbital capture/escape.
    - **Hazards**: Hazardous/significant elements introduced (placed or neutron-transmuted: `Bremsstrahlite`, `Cryolite`, `Calorite`, `Brimstone`, `Chronite`, `Strangelet`, `BlackHole`, `WhiteHole`, `VacuumSeed`), bundled explosive detonations, bundled high-energy X-ray/gamma photon absorptions (`<= 1.0 nm`), strangelet outbreaks, antimatter annihilations, black hole tidal interactions, and false vacuum engulfment.
  - Added toggleable **Chronicle Drawer (`H` hotkey or sidebar button)** with category filter pills (`ALL`, `LIFE`, `CLIMATE`, `COSMIC`, `HAZARD`), per-world filtering (click any world name in the feed), live text search, and click-to-pan camera jump.
- **Migration Tracker Accuracy Fixes** (`src/Life.cpp`, `src/Animals.cpp`):
  - Prevented stale pending (dashed) arrivals from upgrading into duplicate active migrations when a species is already established on the destination body.
  - Automatically expires lost/destroyed pending seeds (`Seed lost`) and marks migrations to destroyed/merged bodies extinct (`World lost`), resets `arrivedBody` if a seed is blasted back into space, and checks existing animal populations before logging duplicate animal migrations.

## 0.32 Planetary Geology & Deep Time

### 0.32.2
- **Volcanic Fertility Loop** (`src/Reactions.hpp`, `src/Reactions.cpp`):
  - **`Lava` (`>= 1200 °C`) + `Steam` → `Soot`** (`RxVolcanicAsh`, `7‰`): Mass-conserving volcanic ash puffs (transforms the `Lava` pixel into `Soot` with a gentle pressure puff).
  - **`Soot` + `Water` (`<= 95 °C`) → `Soil`** (`RxSootFertilize`, `40‰`, balanced alongside `RxWaterSootSlurry` at `35‰`): Rain and water weather volcanic ash into fertile `Soil`, closing the loop between volcanism and ecosystems.

### 0.32.1
- **New Explosives & Reflective Chaff** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`, `src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/WorldPixels.hpp`, `src/main.cpp`):
  - **`DEST 88`** (`Explosives`): Powder Toy's iconic hyper-destructive crimson powder; attracted up pressure gradients toward high pressure, tunnels inward along local gravity releasing extreme heat & pressure while eroding matter, and renders with signature 4-pointed red-orange-yellow cross beams.
  - **`FIREWORKS 89`** (`Explosives`): Orange pyrotechnic powder that rockets skyward against gravity when lit, then bursts into a hot-but-harmless shower of vivid rainbow embers that decay into `Smoke`.
  - **`CHAFF BOMB 90`** (`Explosives`) & **`CHAFF 91`** (`Powders`): Low-heat, high-pressure burst that scatters 15 mass-conserving ultra-light (`1/15` mass, `density = 0.14`) shimmering metallic foil strips; `Chaff` flutters slowly in atmospheres, scatters/reflects incoming photons (`85%`), and sinters/reconsolidates with neighboring `Chaff` back into normal-density `Iron` at high temperatures (`>= 500 °C`).
  - **`CLUSTER 92`** (`Explosives`): Pops open on ignition to launch 7 armed mini-bomblets outward in a radial arc that each detonate on impact or fuse expiry.
  - **`FLASHBANG 93`** (`Explosives`): Low-pressure photobomb that unleashes a blinding 40-photon radial burst of intense visible + UV light with an expanding white-cyan flash ring.

### 0.32.0
- **Brimstone (`BRIMSTONE 87`, `Radioactive`)** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Thermal.cpp`, `src/Radiation.cpp`, `src/Palette.hpp`, `src/ElementDescriptions.hpp`):
  - Subsurface volcanic ore (`density = 1.85`, `stratificationResistance = 100.0`, high fused `fractureStrength = 180.0`, graphite-bronze with pulsing amber veins) that stays where placed in the crust; worldgen pockets spawn fused so eruptions blast out molten lava without ejecting the `Brimstone` vein itself.
  - Normally dormant (`20 °C`); sporadically wakes in coordinated pockets (synchronizing nearby `Brimstone` within `16 px`) with randomized eruption profiles (target `2400–4160 °C`, `45–88 °C/tick`, `180–330` tick magma buildup, randomized pressure pulse strength/interval), followed by a subtle post-eruption recovery cooling phase (clamped at `>= 450 °C` so it reclaims ~33% of eruption heat without ever looking cold) before returning to dormancy (`~8,500` ticks).
  - Tuned `Lava` density (`1.35 → 1.65`) and `Olivine` density (`1.80 → 2.20`) so magma rises through dense `Olivine` without passively overturning solid `Basalt`/`Granite` crusts.
- **Volcanic Outgassing Reactions** (`src/Reactions.hpp`, `src/Reactions.cpp`):
  - `Lava` (`>= 1250 °C`) + `Limestone` → `CO2` & `Lava` (`>= 1500 °C`) + `Granite` → trace `CO2`.
  - `Lava` (`>= 1220 °C`) + `Clay` / `Slurry` → `Steam`.
  - `Lava` (`>= 1400 °C`) + `Basalt` → `GaseousSulfur` (condenses into renewable yellow `Sulfur` deposits on cool volcanic slopes).
  - `Lava` (`1150–1380 °C`) + `Steam` → frothy buoyant `Pumice`.
- **Emergent Greenhouse Effect & Chronite `Radiation only` Toggle** (`src/Radiation.cpp`, `src/Simulation.hpp`, `src/Thermal.cpp`, `src/Reactions.cpp`, `src/ToolEditor.hpp`):
  - `CO2`, `Methane`, and `Steam` selectively absorb outgoing thermal infrared (`>= 2000 nm`) while remaining transparent to visible starlight.
  - Added `"Radiation only (normal cond/rx)"` toggle to Chronite's Shift-click menu.
- **Neighborhood Radiative Cooling, Trapped Subsurface Pressure, & Search View (`3`)** (`src/Radiation.cpp`, `src/PressureGrid.cpp`, `src/Views.hpp`, `src/main.cpp`):
  - Added optional `Surface cool radius` (`0–8`, default `0`) and `Trapped sub-pressure` (default OFF, with rigid moving-planetoid pressure advection) in the `S` settings menu.
  - Added **Search View (`3` hotkey)** with quick-filter pills (`Fused`, `Living`, `Rad`), live text search for any element name with clickable narrowing chips, live match pixel count, dimmed non-matching background, and pulsing highlight rings for sparse matches.
- **`VOLCANIC WORLD` Scenario** (`src/Planetoids.cpp`, `src/main.cpp`):
  - Non-Chronite ~75k-mass temperate ocean world (`Vulcan`) with 3 staggered shallow `Brimstone` magma pockets that erupt episodically while keeping oceans and surface habitable over 20,000+ ticks, plus an orbiting volcanic moon (`Cinder`) on wide maps.

## 0.31 Whimsical Interplanetary Space

### 0.31.8
- **False Vacuum Decay Law Selector, GoL Override, & Color-Sort** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Density.cpp`, `src/ToolEditor.hpp`, `src/Palette.hpp`, `src/main.cpp`):
  - Expanded the Shift-click dispenser menu for `VACUUM SEED 86` with a 3-column checklist of all **30 Vacuum Laws** plus a `CLEAR (RAND)` button.
  - Leaving all checkboxes unchecked keeps spawns fully randomized as before; checking specific laws applies that exact combination on spawn while keeping internal sub-parameters (remap tables, heat diode direction, drift direction, color-sort axis, etc.) randomized.
  - **`Game-Of-Life`** now cleanly overrides gravity, falling, solid-cluster drift, and debris motion inside the bubble so cellular automata patterns evolve undisturbed.
  - **`Color-Sort`** (`VacuumColorSort`): Pixels inside the bubble sort themselves by perceptual color (dark neutrals → rainbow HSV hue → light neutrals) along a per-seed random 8-way axis, pausing normal density stratification inside the bubble so crisp color bands form.

### 0.31.7
- **8 More False Vacuum Decay Laws** (`src/Simulation.hpp`, `src/Simulation.cpp`, `src/Orbits.cpp`, `src/main.cpp`):
  - **`Elem-Drift`**: Unstable elements stochastically decay (`-1`) or ascend (`+1`) element IDs over time (skipping `Adamantite`, `Grail`, `Chronite`, singularities, and `VacuumSeed`).
  - **`Zero-G`**: Turns gravity completely off inside the bubble (both inner and outer radii).
  - **`Game-Of-Life`**: Runs Conway's Game of Life (`B3/S23`) on non-gas matter inside the bubble every 10 ticks!
  - **`Invert-Colors`** *(visual-only)*: Hardware-inverts every pixel inside the bubble, including the deep-space background!
  - **`Circle-Pixels`** *(visual-only)*: Renders pixels inside the bubble as crisp round circles!
  - **`Rainbow-Tint`** *(visual-only)*: Cycling psychedelic HSV rainbow overlay inside the bubble.
  - **`Turbulence`**: Miniature hurricane pressure gusts and whirlwinds inside the bubble.
  - **`Auto-Garden`**: Spontaneous abiogenesis sprouting random flowers, mushrooms, and glitter on surfaces inside the bubble.

### 0.31.6
- **Expanded False Vacuum Decay Laws** (`src/Simulation.hpp`, `src/Simulation.cpp`, `src/Density.cpp`, `src/Thermal.cpp`, `src/Radiation.cpp`):
  - **Outward-swirling `Vortex`**: Vortex gravity now includes an outward radial swirl (`-0.35`) so tightly packed planets visibly peel and spiral.
  - **Shape-warping Gravity Laws**: Added **`Square-Grav`** (both radii), **`Quadrupole`**, **`Spring-Grav`** (both radii), and **`Checker-Grav`** (16×16 checkerboard gravity sign flip into floating polka-dot droplets).
  - **Motion & Buoyancy Laws**: Added **`Axis-Lock`**, **`Anti-Buoy`**, **`Self-Repel`**, and **`Popcorn`** (super-elastic bouncing off surfaces).
  - **Wavefront `Elem-Remap`**: Per-seed 10-element transmutation table (sources biased toward planet-forming rocks/metals/liquids/gases → truly random non-indestructible target elements) as the bubble sweeps over them.
  - **Thermodynamics, Time-Warp, & Optics**: Added **`Maxwell-Heat`** (inverted heat conduction), **`Heat-Diode`** (heat flows only in one cardinal direction), **`Slow-Mo`** (`0.25×`), **`Fast-Mo`** (`3.0×`), **`Self-Repel`** (short-range ~3 px powder/liquid repulsion into sparse lattices), **`Liquid-Light`** (photons clamp to `>= 630 nm` red and pool like a glowing liquid on surfaces without being absorbed), **`Snowglobe`** (reflective optical bubble wall), **`Spring-Grav`** across both gravity radii, and capped **`Light-Shift`** blueshifting at **`1.5 nm`** (low X-ray).

### 0.31.5
- **False Vacuum Decay (`VACUUM SEED 86`, `Special`)** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Thermal.cpp`, `src/Radiation.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/Brush.hpp`, `src/main.cpp`):
  - **Expanding Vacuum Bubble**: Rapidly expands (`2.4 px/tick`) a round, shimmery crimson-red overlay (feathered over the outer `~20 px` into transparent, with pulsing internal ripples) up to its configured range (`120 px` default, Shift-click dispenser menu for custom range `20–4000 px` or **Unlimited**). The seed pixel stays intact; deleting it immediately removes the bubble and restores normal physics.
  - **Drastic Local Physics Rewrites (zero overhead when inactive)**: Each seed randomly rolls 2–3 non-conflicting Vacuum Laws (shown on hover):
    - `Liquefy` (powders flow like liquids) / `Solidify` (liquids pile like powders)
    - `Anti-Grav` (gravity flips upward) / `Vortex-Grav` (gravity rotates 90° into a swirling carousel)
    - `Phase-Scramble` (per-seed scrambled melting/boiling/freezing points and exotic phase products)
    - `Light-Shift` (photons sharply blueshift or redshift as they cross the bubble)

### 0.31.4
- **Antimatter (`ANTISAND 83`, `ANTIWATER 84`, `ANTI-H2 85`) & Anti-Planetoids** (`src/Types.hpp`, `src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Solids.cpp`, `src/Radiation.cpp`, `src/Planetoids.cpp`, `src/main.cpp`):
  - **3 Antimatter Elements (`Radioactive` category)**: `Antisand` (inverted cobalt-indigo powder with magenta-white shimmer), `Antiwater` (inverted burnt-amber liquid with eerie bright glints), and `Antihydrogen` (inverted hot-magenta buoyant gas). All obey normal gravity, flow, gas, and fusing physics and coexist stably with each other.
  - **Matter–Antimatter Annihilation**: Any antimatter pixel touching any normal-matter pixel (powder, liquid, gas, fused solid, or organism — no 1:1 element match required) annihilates both pixels with a localized pressure burst and emits **2 low-energy gamma rays (`9.8 pm`) in exact opposite directions**.
  - **Anti-Planetoids & Anti-Asteroids**: Generated planetoids/moons have a **1%** chance of forming as Anti-Planetoids (`Antisand`, `Antiwater`, `Antihydrogen`), while drifting asteroids have a **5%** chance of being fused `Antisand` Anti-Asteroids.

### 0.31.3
- **Black Holes (`BLACK HOLE 81`), White Holes (`WHITE HOLE 82`), & Wormhole Linking** (`src/Types.hpp`, `src/Gravity.hpp`, `src/Gravity.cpp`, `src/Orbits.cpp`, `src/SelfGravity.cpp`, `src/Radiation.cpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/Brush.hpp`, `src/main.cpp`):
  - **Black Holes**: Unbounded-density singularities (`1000` default mass; Shift-click dispenser to set mass & toggle **Spaghettification**, ON by default) that always form gravicenters, merge with adjacent/incoming Black Holes, render with a blocky dark event horizon (`~1/3` of `inner()` radius) that consumes falling matter & light (adding matter mass to the singularity), and proactively unfuse nearby solids.
  - **Spaghettification & `Spaghetti` (`SPAGHETTI 80`)**: When Spaghettification is enabled on a Black Hole, non-gas matter within its `inner()` gravity radius turns into golden organic `Spaghetti` — edible by herbivores (`Critter`, `Hog`, `Bird`), chars into `Carbon` at `260 °C`, and eventually rots into `Rot`.
  - **White Holes**: Negative-mass singularities (`-1000` default mass; Shift-click dispenser to set mass) that always form gravicenters, repel matter, planetoids, and light, merge with touching White Holes, and render with a bright blocky event horizon that blocks placement and ejects intruding matter.
  - **Gravitational Lensing**: Black Holes bend passing photons & neutrons inward (capturing or wormhole-teleporting those hitting the event horizon) and White Holes deflect photons & neutrons outward within their `outer()` gravity radius.
  - **Wormhole Linking (`LINK` tool & Shift-click partner menu)**: Click a Black Hole then a White Hole with the new `LINK` tool (or Shift-click either in the world and type its partner's name) to link them so matter, animals, photons, and neutrons entering the Black Hole's event horizon emerge from the linked White Hole's event horizon!
- **Proactive Solid Unfusing**: Planetoids actively being consumed by Strangelets (`>= 12` Strangelets on that body) or inside a Black Hole's `inner()` radius proactively unfuse their remaining solid clusters so terrain crumbles smoothly into the core.

### 0.31.2
- **New Radioactive Element — `Strangelet` (`STRANGELET 79`)** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/SelfGravity.cpp`, `src/Radiation.cpp`, `src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/main.cpp`):
  - **Contagious strange matter**: Neon-green element with a permanent additive neon-green glowing aura and no blackbody radiation. Appears at the end of the `Radioactive` palette (`79`, right after `NEUTRON 78`).
  - **Mass-conserving conversion & coalescing**: Dispenses at target density `1000/px` and automatically fuses with adjacent Strangelets. Contacted normal matter converts into Strangelet at its **original density/mass** (releasing a green–near-UV `340–540 nm` photon per conversion), and nearby low-density Strangelets coalesce up to `1000/px` without creating mass.
  - **100k Gravicenter rule**: Standalone Strangelets do not form new gravicenters below `100,000` mass, while existing gravicenters below `100,000` are preserved intact even if fully consumed and compressed into a tiny Strangelet core.
  - **Neutron transmutation**: Neutrons skip `NeutronElementId = 78` and have a `0.5%` chance of transmuting matter into a Strangelet (preserving mass).

### 0.31.1
- **Neutrons & Cosmic Dust Radioactivity** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`, `src/main.cpp`):
  - **Neutrons (`NeutronElementId = 78`)**: New radiation-grid particle moving slower than photons (`0.62×` photon speed), rendered in bright cyan (`#24F4FF`) with a UV/X-ray/gamma-sized `16×16` glow aura.
  - **Charged Alchemical Transmutation**: Each Neutron rolls a fixed element-ID offset (`±1`: 55%, `±2`: 23%, `±3`: 12%, `±4`: 6%, `±5`: 4%) and `5–20` charges at creation. On each matter interaction (`94%` solids/liquids/powders, `28%` gases), it applies that same offset — clamped to `[1, 77]`, skipping `PhotonElementId = 24` and negative-ID seeds/spores/phases, sparing indestructible `Adamantite`/`Grail`/`Chronite`, and preserving temperature — consuming one charge per hit before being absorbed.
  - **Exotic Target Downweighting**: Transmutations into `Grail`/`Adamantite` (`0%`), `Chronite` (`1%`), `Bremsstrahlite` (`2%`), `Cryolite`/`Calorite` (`5%`), and `Bomb`/`Nova`/`Frost` (`50%`) are downweighted (consuming a charge without transmuting on a miss).
  - **Radioactive `Cosmic Dust`**: Registered as a gentle radioactive emitter (`1600–4400` tick cadence; `90%` visible rainbow photons at `410–680 nm`, `10%` cyan Neutrons) and moved to the `Radioactive` palette category.
- **Negative Seed/Spore IDs & Numerically Ordered Menus** (`src/Types.hpp`, `src/Palette.hpp`):
  - Reassigned all 27 seed & spore materials to negative IDs (`-65..-91`), compacted all non-seed elements into `1..77`, hid negative numbers in the dispenser UI, and ordered every palette tab in ascending element-number order.

### 0.31.0
- **New Element — `Cosmic Dust` (`COSM DUST`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/WorldPixels.hpp`, `src/ChunkRenderer.hpp`, `src/Planetoids.cpp`):
  - Ethereal light powder (`density = 0.68`, melts at `1600 °C` into `MoltenGlass`) forming the foundation of the interplanetary ecosystem.
  - **Dynamic shimmer visuals**: Silvery-gray with slow, occasional rainbow sparkles when at rest (like Chronite's pulse), blooming into vivid directional rainbow hues (angle → hue, speed → glow intensity) when drifting or swept into motion.
  - **Nebula cloud worldgen**: Sprinkled in wispy, gently drifting diffuse clouds across open interplanetary space in `Living Planetoids`, `Eden`, and `Ecosystems`.

## 0.30 Animals & Ecosystems

### 0.30.5
- **Space Cryobiosis & Blast-Flung Animal Panspermia** (`src/Animals.cpp`, `src/AnimalSprites.hpp`, `src/Life.hpp`, `src/Simulation.hpp`):
  - **Tougher blast survival**: Raised animal instant-disruption threshold (`22 → 75` pressure, `6.5 → 18` wind) and increased launch speed cap (`2.4 → 4.5 px/tick`) so strong explosions and pressure bursts can hurl intact animals into space instead of killing them.
  - **`Frozen` state in space**: Animals exiting every planetoid's first gravity radius have a **50% chance** (or **100%** when lifted by a Balloon) to enter `AnimalState::Frozen` (frosty icy-blue tint), pausing aging, hunger, metabolism, and all requirements indefinitely while drifting through space.
  - **Atmospheric thawing & Migration tracking**: When a frozen animal re-enters a planetoid's first gravity radius with a gas atmosphere, it thaws out and resumes normal life (and logs a cross-planet migration arrow in Migration View!).
- **Balloon String Tangling (`Tangled`)**: Walking/flying past a tethered `Balloon` string has a **25% chance** to tangle the animal in the string, snapping the string below it so the Balloon lifts the animal straight into space (with a **100% freeze chance** upon exiting the first gravity radius) and sails it toward other planetoids!

### 0.30.4
- **Multicolored Songbirds — `Bird` (`BIRD`)** (`src/Life.hpp`, `src/Animals.cpp`, `src/AnimalSprites.hpp`, `src/Palette.hpp`, `src/main.cpp`):
  - **5 vibrant plumage colors**: Cardinal red, bluejay blue, canary gold, emerald parakeet, and robin slate-orange (`2×2` baby chick / `3×3` adult songbird) with walking, flapping-wing flight, and pecking 3× chunky sprites.
  - **Walk / Fly / Roost cycle**: Alternates smoothly between foraging on the ground, taking wing in altitude-tethered flight (`Flying`), and perching cozily inside living `Tree` canopies (`Roosting`).
  - **Seed preference & flight-fleeing**: Eats `Leaf` pixels, but strongly prefers loose **Seeds** (granting 1.5× hunger bonus); immediately takes wing to fly away (`Fleeing`) whenever a Bear approaches. Breathes `O2 -> CO2`, excretes `Soil`/`Water`, and drops `Meat`/`Bone`/`Water` on death.

### 0.30.3
- **Aquatic Animal — `Fish`** (`src/Life.hpp`, `src/Animals.cpp`, `src/AnimalSprites.hpp`, `src/Palette.hpp`):
  - Strictly aquatic swimmer (must stay in `Water` or `Brine`; flops helplessly and suffocates if beached) that weaves through underwater `Kelp` forests, grazes living `Kelp` (and loose underwater `Leaf`), flees nearby `Walrus`es, and drops `Meat`/`Bone`/`Water` on death.
  - **5 tropical color palettes** (clownfish orange, tropical blue, sunburst yellow, coral pink, reef green) × **3 individual size scales** (`0.82×`, `1.0×`, `1.22×`) in the 3× chunky square sprite style.
- **Amphibious Diver — `Walrus`**:
  - Chunky tusked marine mammal (`3×4` baby / `4×6` adult, 3 coat variants) that lounges near shorelines (`Water`/`Brine` attraction when roaming on land), breathes `O2 -> CO2` with a generous diving breath timer, **dives freely downward underwater** to chase and hunt **only `Fish`** (peaceful toward terrestrial animals like Critters), and eats `Meat` on land or underwater.

### 0.30.2
- **New Plant — `Fleshflower` (`FLESHFLWR` / `FleshSeed`)** (`src/Life.hpp`, `src/Life.cpp`, `src/Reactions.cpp`, `src/Types.hpp`, `src/Palette.hpp`, `src/WorldPixels.hpp`, `src/ChunkRenderer.hpp`):
  - **Drooping inverted-bloom morphology**: Grows a tall leaning `Leaf` stem (`5–7 px`, consuming root Soil/rock) that curves into a shepherd's-crook arch and hangs a downward-pointing marbled crimson-flesh bell bloom (`FlowerPetal`, `aux1 = 7`), visually distinct from all upright flowers.
  - **Heterotrophic respiration (`O2 -> CO2`) & Metal-to-Meat metabolism**: Unlike other plants, breathes in `Oxygen` and exhales `CO2`; when mature, draws any metal or `Rust` within a large radius (`16 px`) to sporadically drop fresh `Meat` pixels onto the ground beneath its hanging bloom.
  - **Dual death drops**: Dies into both `Meat` (from its fleshy petals, with natural spoilage to `Rot`) and `Leaf` (from its arching stem).
- **Plant & Flower Flammability** (`src/Reactions.hpp`, `src/Reactions.cpp`): All flower petals (`FlowerPetal`, `BlackPetal`, `WhitePetal`) and `Leaf` (grass/moss/foliage) now burn readily like tree `Wood`; `Fungus` (mushrooms) is flammable too, at a slower/cooler damp burn rate.
- **Chunky 3× Animal Sprites & Smooth 60 Hz Motion** (`src/AnimalSprites.hpp`, `src/Animals.cpp`, `src/SelfGravity.cpp`): Redesigned Critter, Hog, Bear, and Bee onto a uniform 3× square sub-pixel grid with steady head height, smoothed moving-planetoid walking (60 Hz continuous micro-stepping, grid-recenter animal sync, 45° orientation smoothing), and full-footprint overhead jump collision.

### 0.30.1
- **Full-Footprint Collision & Stutter Fix** (`src/Animals.cpp`, `src/AnimalSprites.hpp`): Animals now only pass through **living** plant pixels (`lifeId != 0`), never dead `Leaf`/`Fungus`/`Wood` rubble piles; movement validates the animal's actual `length × height` footprint so heads never clip into walls; removed conditional 45° sub-pixel snap stutter.
- **Hog (`3×4` baby / `4×9` adult)**: Tusked omnivore eating `Leaf`, `Fungus`, and fallen `Meat`/`Bone` (never hunts); high robustness (`200`), retaliates when attacked (`85%`), and nearby Hogs rally to defend their herd (`75%`).
- **Bear (`4×5` baby / `5×11` adult)**: Fast apex carnivore that hunts smaller animals (Critters, Hogs, Bees) via lunge-hops (victims flash red on hit, using hunger as HP with `attack - robustness`), eats only fallen `Meat`/`Bone` off the ground, and gives up if a fight drags on or wounds it badly. Uninvolved Critters proactively flee nearby Bears.
- **Bee (`1×1` flying pollinator)**: Tiny fluttering pollinator that flies over planetoids, nuzzles living plants (25% chance to nibble 1 px), independently picks up a virtual seed (10% chance) to drop as a real seed pixel elsewhere, breathes `O2 -> CO2`, and dies into `Rot`.

### 0.30.0
- **First Animal — `Critter` ("John Mammal")** (`src/Animals.cpp`, `src/AnimalSprites.hpp`, `src/Life.hpp`, `src/Simulation.hpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/main.cpp`):
  - Entity-overlay herbivore that walks smoothly along curved planetoids, **passes through sessile foliage** (`Leaf`, `FlowerPetal`, `Fungus`), **jumps over ledges and gaps**, and runs per-tick blast/hazard/burial physics for instant disruption response.
  - **Baby (`1×2`) & Adult (`2×4`) stages**: Dispensed from the `Life` palette as a Baby by default; **Shift-click** any animal tile to toggle **Baby / Adult**.
  - **Cute 4× pixel-art sprites**: Procedural `16×8` (adult) and `8×4` (baby) sprites in 3 warm mammalian fur coats with round pink-lined ears, sparkling eyes, pink nose, fluffy bobtail, 4-frame bouncy walk cycle, jump pose, and head-dip grazing pose, rotated cleanly to local gravity.
  - **Sustainable grazing, respiration & mass balance**: Seeks and eats loose `Leaf`/`Fungus` or non-lethally nibbles outer plant pixels (triggering regrowth + 480-tick plant grazing cooldown so grazers spread out); breathes `O2 -> CO2`; well-fed adults excrete excess food as **80% `Soil` / 20% `Water`** and birth new babies.
  - **New Materials (`Meat`, `Bone`, `Limestone`)**: On death, footprint pixels drop **60% `Meat`**, **20% `Bone`**, **20% `Water`**. `Meat` chars into `Carbon` (`>= 280 °C`), and `Bone` calcines into `Limestone` (`>= 650 °C`).

## 0.29 Balloon Panspermia

### 0.29.5
- **Moss Overhaul (Varied Root-Curtains, 3 Palettes & Moisture-Sponging Rock Weathering)**: Moss now grows organic `1..6 px` deep subsurface root-curtain pockets (deeper in soft soil/sand/clay than rock) in 3 distinct palettes (emerald/olive, blue-green sphagnum, russet-tip peat), and sponges tiny amounts of `Water`/`Steam` (1 droplet = 6 charges) to slowly weather adjacent rock (`Basalt`/`Granite`/`Olivine`/`Sandstone`/`Pumice`/`Quartz`) into fertile `Soil`.
- **Kelp Overhaul (Lateral Blades, 3 Palettes, Rising O2 Bubbles & Desalination)**: Kelp now grows alternating 1-px lateral blades in 3 aquatic palettes (olive, ocean-teal, amber), periodically releases rising `Oxygen` bubbles from its upper frond, and desalinates `Brine -> Water` or filters `Slurry -> Soil`.
- **Serpentinizer Hydrothermal Plumes**: Serpentinizers now prefer hugging the seafloor `Olivine`/`Basalt` + `Water`/`Brine` interface and trace up to `10 px` radially upward so their `Hydrogen` plumes escape rock shelves and bubble up through oceans to feed surface `Methanogen`s.
- **Green Flower Crystalline Blooms & Acid/Solar-Brine Detox**: Green Flowers now render with crystalline frost-mint petal highlights, drop visible falling `Salt` snow, detoxify `Chlorine`/`SulfuricAcid` chemically into `O2`/`Water + Salt` (with rare `Soap`), and perform **endothermic solar desalination** of `Brine + Light -> Water + Salt` (gated on absorbed photon energy to prevent a dark `Brine <-> Water+Salt` perpetual-motion loop).

### 0.29.4
- **Endothermic Photon Energy & Generalist IR Upkeep**: Photosynthetic `CO2 -> O2` (`Grass`, `Tree`, `Moss`) now requires absorbed IR+ photon energy (`photonEnergyBank`) to fix carbon, and generalist light-lovers (`PitcherPod`, `BlackDaisy`, `WhiteDaisy`) require regular IR/starlight upkeep (`WhiteDaisy` is credited on reflected photons too).
- **Decomposer Niche (`Mushroom` & `Mold`) & Methane-Sink `OrangeFlower`**: `Mushroom` and `Mold` now decompose `Wood`/`Rot` into `Soil` (+ `CO2` for Mushrooms, rare `Water` for Mold instead of `Soap`), with a slower fallback (`Soil+CO2` for Mushrooms; converting a host body pixel to `Fungus` for Mold, which rots on death). `OrangeFlower` is now a methane sink (`Methane + O2 -> CO2 + Water`, plus rare `Glue`).
- **Mass-Balanced Plants & Water-Gated Pitcher Bubbles**: `Kelp` now consumes root substrate to grow; `PitcherPod` consumes nearby `Water`/`Brine` to launch soap bubbles (falling back to local seed puffs when dry); `GrassSeed` and `TreeSeed` no longer rot from crowding and can root in `Soil`, `Rot`, `Clay`, or `Sandstone`, with extended photosynthetic hunger (`3000` ticks).
- **Balloon Balance, Helium Fix & Parasite Drops**: `Balloon` sprouting and growth now require organic carbon (`Soil`, `Rot`, `Methane`, `Ethanol`, `Oil`) and `-40..110 C` (popping immediately above `110 C`); `balloonCargo` expanded to 12 slots with hitchhikers capped at 4 so `Helium` is reliably released on pop; final Red pop converts only 33% of membrane pixels (`55% Plastic / 22% Glitter / 23% BalloonSpore`) with a ~22% chance to drop a parasite `PlastSpore` tracked as a star in Migration View.
- **DeepVine Heat Gradient**: `DeepVine` now requires a `>= 8 C` thermal gradient between its deep roots and surface before growing.

### 0.29.3
- **New `ECOSYSTEMS` Scenario**: High-count (22 planetoids + optional moons, spaced outside non-orbiting outer gravity radii) inter-ecosystem panspermia sandbox featuring a randomized subset of the 14 verified self-sustaining `EcosystemArchetype` worlds alongside matching barren habitable worlds, plus Pitcher Pods on 1 randomized world and Balloons on 1 randomized world to carry hitchhikers between worlds.
- **Plastivore Microbe**: Phototrophic plastic/soap-eating microbe (`PlastSpore`, `SpeciesId::Plastivore`) that converts `Plastic` or loose `Soap` + absorbed photon energy (IR+) into `Soil` + random `O2`/`CO2`/`Methane`, wired into the microbe mutation clique.
- **Migration View Extinction Lines & Causes**: Extinct colonies (0 organisms and 0 spores remaining) now render as dotted lines with last-death tick and specific cause of death in the hover tooltip.
- **Zombie Reproduction Fix, Soap-Bubble Contact Fix, Balloon Lifespan & Plastic Sinking**: Universal `hasFed` reproduction gate prevents any metabolizing species from reproducing without eating; arriving soap bubbles pop cleanly on moving-planet contact; balloons have a two-phase tethered/flight lifespan; `Plastic` sinks cleanly in `Water`.

### 0.29.2
- **Disrupted Balloon connectivity check**: Balloons sliced into 2+ disconnected pieces (or reduced below 14 bulb pixels) now pop immediately instead of hovering alive in fragments.
- **Mutagenic Glitter & Evolution Graph**: Non-Balloon organisms can consume nearby `Glitter` (substituting for food/metabolism) to gain `+10%` mutation chance per grain (up to `50%`; always starts at `0%` for new organisms). When reproducing, mutated seeds transition along the bidirectional species family graph (`DeepVine <-> Tree <-> Grass <-> Flowers`, `Grass <-> Kelp <-> Moss <-> Mold <-> Mushroom`, `Mold <-> Yeast <-> Microbes`, `CoreEater <-> Burrower`; Balloons unaffected).
- **Evolution, Abiogenesis & Player-Dispense Stars**: Migration View (`SHOW MIGRATIONS`) now renders star icons (tracked relative to local planetoids, hollow while dormant and solid once germinated, with species-colored rims/fills and date tooltips) for glitter-induced mutations, `Plastic -> Balloon` abiogenesis, and player-dispensed seeds/organisms.
- **Ecosystem Archetype Catalog & 2x Spaced Eden**: Doubled Eden to 22 planetoids spaced strictly outside non-orbiting outer gravity radii, and added 14 simulation-verified randomized `EcosystemArchetype` planetoid generators.

### 0.29.1
- **Leading-edge moving-planet balloon fix**: Tethered `Balloon` pixels now inherit full rigid planetoid translation (`weight = 1`) even when tall strings extend past `0.65 * range`, preventing leading-edge balloons from lagging behind and getting crushed/overwritten by their own moving planetoid.
- **Young balloon survival fix**: Compressed surface atmosphere gas is now treated as passable/displaceable during balloon inflation (instead of triggering the solid-obstacle abort), and balloon sway now verifies powder-shrug destinations don't overlap balloon moves.
- **Eden long-run biodiversity (competitive suppression)**: When rarer specialist seeds or specialist species are present on a planetoid, the 4 low-requirement generalists (`BlackDaisy`, `WhiteDaisy`, `PitcherPod`, `Balloon`) yield germination priority to rarer spores and self-limit per planetoid so diverse ecosystems flourish over 100k+ ticks (while `Daisyworld` remains unaffected).

### 0.29.0

- **Balloon Species (`BalloonSpore`), `Plastic`, & `Glitter`** (`src/Types.hpp`, `src/Life.hpp`, `src/Life.cpp`, `src/Radiation.cpp`, `src/Reactions.cpp`, `src/Palette.hpp`, `src/WorldPixels.hpp`, `src/ChunkRenderer.hpp`, `src/Planetoids.cpp`):
  - Added **`Plastic`** (glossy pearlescent bluish-white powder, soil-like density `1.48`, high stratification resistance `3.8`), **`Glitter`** (twinkling multicolored powder), and **`BalloonSpore`**.
  - **Photolysis:** High-energy photons above IR (`wavelength < 700 nm`) striking free `Plastic` have a **33%** chance to convert it directly into a `BalloonSpore` instead of heating up.
  - **Balloon lifecycle:** Sprouts in any non-Hydrogen atmosphere into a solid-colored oblong buoyant bulb (random BTD color: **Red**, **Blue**, **Green**, or **Yellow**) tethered to the ground by an extending `Plastic` string (`14–32 px`). While rooted, it absorbs surface substrate to grow, draws in gases (converting them into `Helium` cargo), occasionally packs neighboring seeds/spores as hitchhiker cargo, and sways gently with wind.
  - **String snap & interplanetary flight:** Breaking the string anywhere (or strong wind) erases the string below the break and releases the balloon + upper string to float off and seek foreign planetoids using the interplanetary soap-bubble algorithm, with BTD speed scaling (**Yellow** fastest → **Red** slowest).
  - **BTD Multi-Layer Popping:** Disrupting or landing hard on a balloon demotes **Yellow → Green → Blue → Red**; popping a **Red** balloon releases all carried cargo (`Helium` + hitchhiker seeds) and converts its body ~33% `Plastic`, ~33% `Glitter`, and ~33% `BalloonSpore`.
  - Seeded `BalloonSpore` into `EDEN` and `LIVING PLANETOIDS`, and toned down `PitcherPod`'s top U-shape to a subtle mortar dimple.

## 0.28 Daisyworld & Biosphere Tuning

### 0.28.9

- **Ethanol Pools & ~90% Starter Deposits** (`src/Planetoids.cpp`):
  - Added a new procedural `ethanolPools` terrain feature (shallow rim basins filled with Ethanol, ~14% on temperate rocky worlds — rarer than Soap Lakes).
  - In `LIVING PLANETOIDS` and `EDEN`, worldgen-seeded species now have a ~90% chance of getting a small starter deposit of their required material (shallow `Ethanol` pools for Blue Flowers, surface `Rust` for Red Flowers, `Sulfur` for Yellow Flowers/Thermophiles, `SolidAmmonia`/`LiquidAmmonia` for Purple Flowers).
- **Distinct U-Shaped Pitcher Pod Silhouette** (`src/Life.cpp`):
  - Upgraded `PitcherPod` to a taller stalk (`5–7 px`) topped by a wider, hollow **U-shaped pitcher mortar bulb** (`21 px` with flared lip tips) so it stands out immediately from daisies and rainbow flowers.

### 0.28.8

- **Life View Migration Visualization (`SHOW MIGRATIONS`)** (`src/Life.cpp`, `src/main.cpp`):
  - Added a `SHOW MIGRATIONS` checkbox on the left sidebar in Life View (`9`) that renders curved, species-colored arrows with arrowheads and species pills from source planetoid to destination planetoid.
  - Filtered migration logging in `sproutFromSeed()` to record only the **first introduction** of a species to a planetoid (and any subsequent reintroduction after local extinction on that body).
- **Eden & Ephemeral Soap Polish** (`src/Planetoids.cpp`, `src/Membrane.cpp`):
  - Hardcoded central Eden's name to `"Eden"` and locked its terrain to `TerrestrialDry` with small scenic oceans (`deep = false`, `rockRadiusFraction = 1.0`, `seaFraction = 0.86..0.91`, `r = 52..60`).
  - Increased ephemeral Pitcher-Pod bubble soap dissipation on pop from `85%` to **`95%`**.

### 0.28.7

- **New Randomized `EDEN` Scenario** (`src/Planetoids.cpp`, `src/Simulation.hpp`, `src/main.cpp`):
  - Added **EDEN** to the Scenarios menu: generates a large, procedurally sculpted central **Eden** planetoid (temperate soil continents, water basins, soap lakes, orbiting barren stepping-stone moon) seeded with a rich, stable closed-loop biosphere that always includes **Pitcher Pods** alongside Trees, Grass, Kelp, Yeast, Blue & Orange Flowers, Black & White Daisies, Moss, Mold, Mushrooms, and Burrowers.
  - Surrounds Eden with **barren procedural frontier worlds** of varied habitable biomes (Temperate Soil/Ocean, Frozen Ammonia, Volcanic Sulfur, Rusty Iron-Oxide, Chlorine, and Wildcard worlds) waiting to be colonized via Pitcher-Pod bubble-cannon panspermia.

### 0.28.6

- **6 Rainbow Flowers + `Rust` Material** (`src/Types.hpp`, `src/Life.hpp`, `src/Life.cpp`, `src/Reactions.hpp`, `src/Reactions.cpp`, `src/Palette.hpp`, `src/WorldPixels.hpp`, `src/ChunkRenderer.hpp`, `src/ElementDescriptions.hpp`):
  - Added **`Rust`** (reddish-orange oxidized iron powder), shifted `Iron` to a grayer-brown tone, updated `CoreEater` to digest core metals into **50% `Rust` / 50% stone**, and added slow `Iron + Water → Rust` and `Iron + Chlorine → Rust` corrosion reactions.
  - Added 6 green-stemmed **Rainbow Flower** species (`RedFlower`, `OrangeFlower`, `YellowFlower`, `GreenFlower`, `BlueFlower`, `PurpleFlower`) with shared `FlowerPetal` rendering and darkened `BlackDaisy` petals so Purple stands out cleanly.
  - Each flower slowly consumes a color-matching trace resource with a ~10% rare whimsical byproduct:
    - **Red**: `Rust → O₂` (+ `Iron`), rare **`Thermite`**
    - **Orange**: dead `Wood`/`Rot → Methane + Soil`, rare **`Glue`**
    - **Yellow**: `Sulfur → O₂ + Phosphor`, rare **`Gold`**
    - **Green**: `Chlorine → Salt + O₂`, rare **`Soap`**
    - **Blue**: `Ethanol → O₂ + Water`, rare **`Gallium`**
    - **Purple**: `Ammonia` (`-110..25 °C`) → `N₂ + H₂` + gentle warmth, rare **`Anar`**
- **Pitcher-Pod Bubble-Cannon Plant (`PodSeed`) & Interplanetary Soap-Bubble Fixes** (`src/Types.hpp`, `src/Life.hpp`, `src/Life.cpp`, `src/Membrane.cpp`, `src/Reactions.cpp`, `src/Palette.hpp`, `src/Planetoids.cpp`):
  - Added **Pitcher Pod** (`PodSeed`, `SpeciesId::PitcherPod`): a bulbous magenta-cupped launcher plant that violently fires ephemeral Soap bubbles into space packed with its own `PodSeed` plus a ~33% chance of 1–2 hitchhiking seeds/spores from nearby organisms (cross-pollination panspermia).
  - Fixed two soap-bubble boundary traps in `src/Membrane.cpp` that pinned bubbles at the home `inner()` boundary and at foreign planetoids' `rail.range` (`1.33× inner()`) boundary — bubbles now cruise cleanly across space and reliably land on foreign worlds.
  - Tuned `OrangeFlowerSeed` to stay dormant until dead `Wood`/`Rot` is within `14 px`, lowered `Rust` density to `1.52`, added radius-8 metal-homing to `CoreEater` (and dialed down its heating to `+10 °C` radius 2 so it doesn't overheat small biospheres), and widened Rainbow Flower trace search radii to `20–28 px`.
- **Inter-Planetoid Migration Tracking** (`src/Life.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Life.cpp`):
  - Seeds and spores now track their originating planetoid (`originBodyId`); whenever one germinates exclusively inside a different planetoid's inner gravity radius, a `MigrationEvent` (`fromBody`, `toBody`, `species`, `tick`) is logged on `Simulation::migrations()` for the upcoming Life View migration diagram.
- **Living Planetoids `66%` Seeding Rate** (`src/Planetoids.cpp`):
  - Raised `LIVING PLANETOIDS` life seeding rate from `38%` to `66%` and wove all 6 Rainbow Flowers into matching volcanic, cryo-ammonia, temperate soil, chlorine, and rusty worlds.

### 0.28.5

- **Life View Seed & Spore Germination Inspector** (`src/Life.hpp`, `src/Life.cpp`, `src/Simulation.hpp`, `src/main.cpp`):
  - Hovering over any seed or spore in Life View (`9`) now displays a live germination criteria card (`OK` / `NO` checklist for temperature, substrate, atmosphere/water, spacing, etc., plus current temperature and `Germinating` / `Dormant` status).
- **Per-Planetoid Species History Chart** (`src/Life.hpp`, `src/Life.cpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/BodyEditor.hpp`):
  - Samples species populations on every planetoid every `120` ticks, attributing an organism to a body strictly when its root pixel lies within that body's inner gravity radius and not within any other body's inner gravity radius.
  - Added an interactive `LIFE` tab in the Shift-click planetoid editor with multi-species colored time-series curves, mouse-wheel zoom, left-drag pan, `RESET` view, clickable species legend toggles, and hover crosshair tooltips.
- **Daisyworld Orbit & Hitbox Polish** (`src/Planetoids.cpp`, `src/main.cpp`):
  - Switched the central Daisyworld planet's core from Osmium to Iron so `pOuter` stays comfortably inside the world bounds (keeping all 4 distant suns strictly outside both planet and moon outer gravity radii), restored the two moons to the same circular orbit 180° apart (`rMoon = 16`) with exact `1/√(1 - frac)` circular speed.
  - Enlarged the Shift-click hitbox for the planetoid Gravity + Life overview (`26 px`, vs `5 px` for off-pixel Chronite snap) so it is easy to open even when Chronite sits in the core.
- **Thermophile Zombie-Spore Fix & Living Planetoids Placement Pass** (`src/Reactions.cpp`, `src/Life.cpp`, `src/Planetoids.cpp`):
  - Fixed `ThermoSpore` germinating on Sulfur-free rock and `Thermophile`/`Yeast` spawning with `12` free phantom fuel (`1`/`3` now; `Burrower` starts at `52%` hunger), eliminating zombie-spore propagation without Sulfur.
  - Tightened `LIVING PLANETOIDS` guild-to-world matching (checking soil, mafic rock, temperature bounds, and sulfur) and added an atmosphere gas top-up pass right after guild selection so seeded ecosystems always have the gases they need to thrive.

### 0.28.4

- **Global Chronite Multiplier (`GCM`)** (`src/Simulation.hpp`, `src/Simulation.cpp`, `src/ToolEditor.hpp`, `src/main.cpp`):
  - Added a predictable, seed-based slow meandering `GCM` cycle (`0.2× .. 5.0×` in log space, ~24,000-tick primary period) that starts at `1.00×`.
  - Added a `Multiply by GCM (global cycle)` checkbox to both the Chronite dispenser and in-world Chronite Shift-click menus.
  - Thermal View labels now show `eff (GCM=...)` for GCM-enabled Chronite fields, and a live `GCM` readout + log-scale bar appears on the left sidebar above `SHOW ISOTHERMS` whenever Chronite is present.
- **True 4-Sun + 2-Moon `DAISYWORLD` Scenario** (`src/Planetoids.cpp`, `src/main.cpp`):
  - Replaced the single orbiting sun with **4 equally spaced distant stationary suns** (strictly outside both planet and sun gravity radii, no Grail needed) whose Chronite is modulated by `GCM`, calibrated for `~20 °C` equilibrium at `GCM = 1.0×`.
  - Added **2 opposite moons** in the same circular orbit around the central planet — one seeded with Black & White Daisies and one completely sterile control twin — plus a polar Soap Lake on the main planet.

### 0.28.3

- **Isotherm Contour Overlay (`SHOW ISOTHERMS`)** (`src/main.cpp`):
  - Added a `SHOW ISOTHERMS` checkbox on the left sidebar right above `SCENARIOS`, active in both Normal and Temperature views.
  - Draws smooth, high-contrast dotted black + white contour lines with spaced `°C` labels at piecewise intervals: every `10 °C` across `-100..100 °C`, every `50 °C` below `-100 °C` and across `100..1000 °C`, and every `250 °C` above `1000 °C`.
- **Randomized Daisyworld Patch Distribution** (`src/Planetoids.cpp`):
  - `DAISYWORLD` now distributes Black & White Daisy seeds randomly with gentle patch clumping (instead of alternating 1-by-1) so distinct hot/cold spots emerge visibly right away.

### 0.28.2

- **New Scenarios: `DAISYWORLD` & `SUN + CHRONITE`** (`src/Planetoids.cpp`, `src/Simulation.hpp`, `src/main.cpp`):
  - Added geocentric **DAISYWORLD** (central heavy soil-crusted planet with Chronite `300x` + alternating Black & White Daisy seeds, orbited by a calibrated 4-Calorite mini-star that stabilizes around `~25 °C`).
  - Added **SUN + CHRONITE** (same geocentric planet + orbiting mini-star layout with a scenic northern ocean basin, sterile for custom climate/biosphere experiments).
- **Living Planetoids 10k-Tick Ecosystem Longevity Tuning** (`src/Planetoids.cpp`):
  - Calibrated the central mini-star to 4 Calorite lamps with a single cleanly-spaced orbiting Daisyworld (preventing `126 °C` overheating & sibling-moon orbital collisions).
  - Gated volcanic `Thermophile` guild seeding on `t.temp >= 24 °C` when triggered by surface sulfur deposits, pushing 10,000-tick seeded ecosystem survival past `85%`.

### 0.28.1

- **Living Planetoids Scenario** (`src/Planetoids.cpp`, `src/Simulation.hpp`, `src/main.cpp`):
  - Added **LIVING PLANETOIDS** to the Scenarios menu: biases worldgen toward habitable atmospheres, soil crusts, water oceans, soap lakes (`45%`), surface sulfur deposits (`35%`), and Chronite-accelerated climates (`200x`), including a central **Goldilocks Mini-Star** orbited by a Chronite Daisyworld and a sterile twin moon.
  - Automatically seeds ~38% of planetoids with environment-matched ecological guilds (Daisyworld, Temperate Forest + C-O₂-Soil Loop, Oceanic Kelp Reef, Volcanic/Geothermal, Cryo-Thaw), leaving the rest sterile for organic panspermia.
- **Bigger, Gravity-Aligned Daisies & Stronger Albedo Impact** (`src/Life.cpp`, `src/Life.hpp`, `src/Types.hpp`, `src/Radiation.cpp`, `src/Reactions.cpp`):
  - Upgraded `BlackDaisy` and `WhiteDaisy` to **4–7 px radial stems** (4-connected at any 360° gravity angle) topped by **11–15 px blossoms** rotated into the local gravity frame.
  - Widened survival ranges (`BlackDaisy`: `-30..48 °C`, `WhiteDaisy`: `5..85 °C`), boosted `BlackPetal` photon absorption (`4.5×`), `WhitePetal` scattering (`0.95`) + radiative emission (`6×`), and radius-2 ground thermal coupling (`frac = 0.40`) for dramatic `20–50 °C` climate swings.
- **More Soap Lakes & Mold Bio-Soap** (`src/Planetoids.cpp`, `src/Life.cpp`):
  - Raised Soap Lake frequency to `32%` (2–4 larger basins) on temperate worlds and raised Mold soap droplet secretion to `38%`.

### 0.28.0

- **Daisyworld Species (`BlackDaisy` & `WhiteDaisy`)** (`src/Types.hpp`, `src/Life.hpp`, `src/Life.cpp`, `src/Radiation.cpp`, `src/Reactions.cpp`, `src/Palette.hpp`, `src/ElementDescriptions.hpp`):
  - Added `Material::BlackPetal`, `Material::WhitePetal`, `Material::BlackDaisySeed`, `Material::WhiteDaisySeed`, and `SpeciesId::BlackDaisy` / `SpeciesId::WhiteDaisy` with 3 multi-pixel blossom styles (5–7 px flower heads on 2–4 px green stems, subtle per-flower color variations) and aggressive seed-burst dispersal.
  - **Physical Albedo Feedback:** `WhitePetal` diffusely reflects ~85% of incoming photons back out into space, while `BlackPetal` absorbs incoming radiation; both couple heat aggressively with the soil/rock beneath their roots.
- **Ecological & Panspermia Tuning** (`src/Life.cpp`, `src/Reactions.cpp`, `src/Membrane.cpp`):
  - **Fixed microbe zombie-reproduction loophole:** Newly hatched metabolic microbes now start at 52% hunger and must actually feed (`>65%`) before reproducing, preventing infinite reproduction on zero-food worlds.
  - **Fixed Core-Eater self-cooking & entombment:** Capped Core-Eater bio-heat at `390 °C` (below its `420 °C` tolerance) and added tangential roaming around sandstone waste.
  - **Soap-bubble orbital touchdown & seed-puff agitation:** Foreign-planet bubbles now settle firmly (`0.042f`) and blend toward the foreign body's orbital velocity so cargo bubbles reliably land on orbiting moons; pressure bursts from biological seed puffs now strongly agitate nearby soap into launching bubbles.
  - **Mold soap secretion:** Growing Mold colonies occasionally secrete `Soap` droplets onto the surface to promote panspermia.
  - **Slower seed decay & dead wood → rot:** Extended spacing-crowded seed bank persistence (`120` checks ≈ 960 ticks) and added slow dead-wood decay (`3600–6600` ticks → `Rot` → `Soil`).
- **Planetary Features** (`src/Planetoids.cpp`):
  - Added standalone **Soap Lakes** (~14% of temperate worlds) and **Surface Sulfur Deposits** (~20% of rocky worlds) to planetoid generation.

## 0.27 Parallel Engine

### 0.27.3 (Step D: Parallel Radiation Emission & Unified ThreadPool)

- **Parallel `emitRadiation()`** (`src/Radiation.cpp`): Pre-filters due chunks and runs the read-only emission scan concurrently across the shared 6-lane `ThreadPool` (when `>= 6` chunks are due), buffering per-lane `PendingEmit` records and committing photon spawns, temperature cooling, and dirty/hot flags sequentially on the main thread.
- **Unified `ThreadPool` in `advanceRadiation()`** (`src/Radiation.cpp`): Replaced the duplicate `PhotonVacuumPool` with `sim::threadPool()`, unifying all parallel simulation & rendering passes onto one shared 6-lane pool.
- **Concurrency & Invariant Unit Tests (Steps A–D)** (`tests/reactions.cpp`, Tests 33–36): Added dedicated tests for `ThreadPool::parallelFor` coverage, parallel `PressureGrid::step()` 4-way radial symmetry, parallel 4-color `conductHeatScheduled()` thermal energy conservation & cross-seam diffusion, and parallel `emitRadiation()` / `advanceRadiation()` energy conservation & photon speed invariants.

### 0.27.2 (Step C: Parallel 4-Color Checkerboard Conduction)

- **Parallel `conductHeatScheduled()`** (`src/Thermal.cpp`): Partitions single-layer due chunks into 4 disjoint checkerboard colors (`(cx&1) | ((cy&1)<<1)`) and runs each color concurrently across the shared 6-lane `ThreadPool`, deferring thermal-dirty edge marks to the main thread and handling multi-layer seam chunks single-threaded. Made `thermalPairCoefficient()` completely lock-free/race-free.

### 0.27.1 (Step B: Parallel PressureGrid Stencil)

- **Parallel `PressureGrid::step()`** (`src/PressureGrid.cpp`): Dispatches the double-buffered wave & velocity stencil across the shared 6-lane `ThreadPool` when `>= 12` pressure chunks are active (100% bit-identical to single-threaded).

### 0.27.0 (Step A: Parallel Chunk & Overview Renderer)

- **Shared ThreadPool** (`src/ThreadPool.hpp`): Lightweight persistent 6-lane thread pool (5 workers + caller thread) shared across upcoming parallel passes.
- **Parallel `ChunkRenderer::prepare()`** (`src/ChunkRenderer.hpp`): Rasterizes dirty/animated 64×64 chunk tiles concurrently across 6 lanes before GPU upload.
- **Parallel chunk-culled overview `rasterize()`** (`src/WorldPixels.hpp`): When zoomed out (`stride > 1`), partitions output rows across 6 lanes, skips off-screen and pure-gas chunks via `Region::materials`, and avoids scanning all `activeHandles()`.
- **Catch-up hysteresis guard** (`src/main.cpp`): Only runs a 2nd fixed-step catch-up tick when the first step took `< 55%` of the frame budget, preventing 50+ fps scenes from dipping into a 2-step 30–40 fps sawtooth.

## 0.26 Chronite

### 0.26.2

- **Big-Boom Performance & Rendering Pass** (`src/Reactions.cpp`, `src/Gas.cpp`, `src/PressureGrid.hpp`, `src/PressureGrid.cpp`, `src/Simulation.cpp`, `src/Flow.cpp`, `src/ChunkGrid.hpp`, `src/main.cpp`):
  - **1-pass reaction neighbor cache & `singleLayer` fast-path**: `stepParticleReactions()` now scans the 8 radius-1 neighbors once per particle and uses `ChunkGrid::materialAt()` before `particles_.get()`, slashing `Fire` (15 rules) and burning `Thermite` (`heatRadius`) overhead during huge explosions.
  - **Matter-aware pressure blasts**: `BlastCell` tracks `hasMatter` so `applyPressureToMatter()` skips vacuum/gas-only blast cells and avoids waking deeply buried rock under gentle wind (`speed < 1.8`).
  - **Massive-explosion gas & powder throttling**: Added early `lowBlast` skip before reactions, 2× blast-stride with compensated wind impulse in huge gas clouds (`>16k` gas), 2× `Smoke` movement striding, 2-point lateral crowding, and early buried-`tileClean` rock skip before reaction scans.
  - **Faster rendering**: Exposed `ChunkGrid::Region::materials` so `drawGasAuras()` skips non-gas pixels without `pool.get()` cache misses, caps aura grid cells at `1600`, uses 2-row sampling when zoomed out, and splits photon pixel/trail loops with O(constant) striding.
- **Supersonic Photon Fix & Energy-Prioritized Photon Renderer** (`src/Simulation.hpp`, `src/Radiation.cpp`, `src/main.cpp`):
  - Shrunk `Photon` from `104` → `48` bytes (sparse `photonTrails_` side map), added L1 `chunkOwner` table, O(removed) backwards swap-pop, and 6-thread parallel vacuum/sparse-cloud pass (`4.16×` faster radiation on 402k in-flight photons, zero `batchDiv` stutter).
  - Overhauled photon rendering: always draws 100% of on-screen non-IR photons (Normal view) and all on-screen photons (Temperature view) at close/medium zoom, prioritizes UV+ when zoomed out, prioritizes highest-energy trails first, and uses textured `blackbodyAura` quads instead of 36-triangle `DrawCircleGradient`.
- **Multi-Body Settled-Powder & Asteroid Tuning** (`src/WorldGrid.hpp`, `src/Simulation.cpp`, `src/Flow.cpp`, `src/Planetoids.cpp`):
  - Added local `tilesUnchanged()` so distant orbiting moons no longer globally invalidate buried-powder partitioning or isolated liquid caches (`17.18 → 9.55 ms` on seed `1942664159`, `5.46 → 3.70 ms` on seed `3`).
  - Made `Bremsstrahlite` asteroids, planet cores, and planet flecks 5× rarer.

### 0.26.1

- **Temperature View Color Scale** (`src/WorldPixels.hpp`, `src/main.cpp`):
  - Reworked `TemperatureScale` with piecewise spacing (`40%` of the bar dedicated to `0..100 °C`) and stretched yellow/orange color bands so habitable temperatures (`20 °C` teal-green vs `40 °C` bright green vs `60 °C` yellow-green) are clearly distinguishable at a glance.
  - Anchored `0 °C` in the cyan-blue band and `100 °C` in the orange-yellow band, and added a `50 °C` tick mark on the Temperature View legend.
- **Photon Cap & Chronite Radiation Packing** (`src/Simulation.hpp`, `src/Radiation.cpp`):
  - Raised `MaxPhotonPixels` from `100,000` to `500,000` and packed high Chronite multipliers primarily into photon packet `weight` (preserving exact power and Planck spectrum without starving the photon cap).

### 0.26.0

- **Chronite (`CHRONITE` in Special)** (`src/Types.hpp`, `src/Simulation.hpp`, `src/Simulation.cpp`, `src/Radiation.cpp`, `src/Thermal.cpp`, `src/Reactions.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/main.cpp`):
  - New time-warping powder with Soil-like density (`1.65`) and extreme stratification resistance (`99.0`) so it stays put even inside dense planetoid cores without swapping places.
  - Projects a wide `150`-px radius field (comparable to a 25k-mass planet's inner gravity radius) that scales **thermal radiation emission** (preserving exact Planck wavelength spectrum), **heat conduction** (using the exact unconditionally-stable exponential formula), and **reaction rates / countdowns**, while leaving movement, gravity, pressure, solids, and life physics untouched.
  - Default multiplier calibrated to **`250x`** (configurable `0.01x`–`10,000x` via Shift-click in the Special palette or Shift-click directly on placed Chronite in the world), so a `20 °C` unheated world radiates down to freezing quickly unless warmed by a star or Calorite.
  - Pulsates slowly from bright blue → deep blue → purple; in **Temperature View**, renders a matching pulsating field circle and displays the multiplier label next to the Chronite.

## 0.25 Mobile Organisms

### 0.25.1

- **Terraformer Microbes** (`src/Life.hpp`, `src/Life.cpp`, `src/Reactions.cpp`, `src/Types.hpp`, `src/Palette.hpp`):
  - **Methanogen** (`METHANOGEN` / `METHAN SPORE`): cold-hardy (`-80..55 °C`) warmer; converts `CO2 + H2 → Methane + Water + Heat`.
  - **Thermophile** (`THERMOPHILE` / `THERMO SPORE`): volcanic sulfur-breather (`20..240 °C`); eats `Sulfur + O2/H2 → SulfuricAcid/Steam + Heat`.
  - **Serpentinizer** (`SERPENT` / `SERP SPORE`): rock-weathering warmer (`0..150 °C`); reacts `Olivine/Basalt + Water/Brine → Clay/Sandstone + H2 + Heat`.
  - **Carbonate-Sinker** (`CARBONATE` / `CARB SPORE`): cooling microbe (`5..190 °C`); scrubs `CO2 + Basalt/Olivine → Sandstone + Cooling`.
  - **Cryo-Lichen** (`CRYO-LICH` / `CRYO SPORE`): chilling microbe (`-150..130 °C`); uses `N2/NH3 → Ice/Sand + Cooling`.
  - All microbes share the 25% stress-triggered panspermia spore + escape pressure burst mechanic.
- **Subterranean & Geothermal Terraformers**:
  - **Burrower** (`BURROWER` / `BURROW EGG`): multi-pixel (`2–6 px`) flexible tunneling lithoworm that eats rock/sand, grows longer as it feeds, fuses tunnel walls/roofs so caves stay open, and converts 50% of deposited rock to fertile `Soil` while leaving 50% as its original rock type.
  - **Deep-Root Vine** (`DEEP VINE` / `VINE SEED`): surface vine that tunnels a deep woody taproot (`35–65 px`) steered toward underground heat (`Lava`/`Calorite`/hot rock) and actively pipes warmth upward to its surface leaves.
  - **Core-Eater** (`CORE-EATER` / `CORE SPORE`): extreme (`-40..420 °C`) downward-drilling microbe that burrows straight through rock mantles to heavy metal cores (`Iron`/`Gold`/`Lead`/`Iridium`/`Osmium`/`Mercury`) and digests them into lighter `Sandstone`/`Soil` + heat.

### 0.25.0

- **Reusable Mobile Microbe Locomotion** (`src/Life.hpp`, `src/Life.cpp`, `src/Powder.cpp`):
  - Added `SpeciesSpec::isMobile` and `Simulation::stepMicrobeMovement()`: single-cell microbes alternate between resting inert and wiggling along surface ground or swimming through liquids in a chosen direction.
- **Yeast & Panspermia Spores** (`YEAST` in Life, `YEAST SPORE` in Seeds):
  - 1-pixel mobile microbe (`0..48 °C`, `MaxNearbyMaterial` toxicity limit of `<= 6` `Ethanol` within radius `5` over a 600-tick timer, and 90-tick `NotBuriedInNonSoil` requirement) that eats occasional `Soil`/`Rot` pixels (`1` soil → `20` sugar fuel) to run dual respiration:
    - **Aerobic (preferred)**: consumes `1` sugar + `O2` within a wide `14`-px radius → `CO2` (closing the `CO2 ↔ O2` plant cycle!).
    - **Anaerobic (fallback when no `O2`)**: consumes `6` sugar (`~3` reactions per soil) → `CO2` + `Ethanol`.
  - On death, turns directly into `1–3` pixels of `Rot` (capped at 3 based on anaerobic activity); under environmental stress (cold, heat, ethanol toxicity, or starvation), has a **25% chance** to convert into a hardy **`YeastSpore`** with an upward escape pressure burst for interplanetary panspermia.
  - `YeastSpore` survives vacuum and extreme cold (`-180 °C` → `Ice`, `140 °C` → `Carbon`, destroyed by fire), and wakes back into living `Yeast` when conditions become favorable again.
- **Ethanol** (`ETHANOL` in Liquids, `FrozenEthanol`, `GaseousEthanol`):
  - Light-blue flammable liquid (`density 0.79`, freezes at `-114 °C`, boils at `78 °C`) with liquid and vapor combustion reactions (`RxEthanolFireBurn`, `RxEthanolAutoIgnite`, `RxGasEthanolBurn`).

## 0.24 Life

### 0.24.5

- **Balanced Root Substrate Consumption (1:3 Growth & Decay)** (`src/Life.cpp`, `src/Reactions.cpp`):
  - Growing plants (`Grass`, `Tree`, `Kelp`, `Mushroom`) now consume 1 soil/rock pixel from a wider `radius 7` root area to fuel **3 pixels of growth** (`Moss` and `Mold` already replace/impregnate 1:1), and dead `Leaf`/`Fungus` pixels have a matching **34% chance** to decay into `Rot` (66% vanish), preserving long-term soil mass balance without carving craters under forests.
  - Prioritizes surface-exposed soil/rock away from direct root supports and skips any cell touching a living plant, preventing ground-collapse uprooting.
- **Optional `CO2 → O2` Leaf Photosynthesis (Shift-click)** (`src/Life.hpp`, `src/Life.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/main.cpp`):
  - Shift-clicking `GRASS`, `TREE`, `MOSS` (or `GRASS SEED`, `TREE SEED`, `MOSS SEED`) opens a checkbox option to enable **Photosynthesis (`CO2 -> O2`)**.
  - Slowly consumes nearby `CO2` at leaves and excretes `O2` at leaves on a strict 1:1 particle balance, with a long `1800`-tick (~30s) starvation reserve and inspector readout.
- **Inert Bremsstrahlite flecks fix** (`src/Simulation.hpp`, `src/Simulation.cpp`, `src/Planetoids.cpp`):
  - Planetoid fleck generation stamped `Material::Bremsstrahlite` in-place without initializing `countdown`/`aux0` or registering the handle in `radioactiveHandles_`. Added `Simulation::registerRadioactive()` and wired it into `Planetoids.cpp` so spawned Bremsstrahlite flecks immediately emit photons.

### 0.24.4

- **Reproduction & Lifespans** (`src/Life.hpp`, `src/Life.cpp`, `src/Simulation.hpp`, `src/main.cpp`):
  - Mature organisms whose requirements (and future metabolism gate) are satisfied periodically disperse seeds/spores via gentle **pressure puffs** (`PressureGrid::addPressure`/`addVelocity` + outward velocity kick), capped by local seed crowding.
  - Added long per-species **lifespans** (`4,500–18,000` ticks depending on species) so old plants naturally senesce, rot, and cycle back into soil/rock; updated the Organism Inspector to show `Age / MaxAge` and next seed timer.
- **Moss** (`MOSS` in Life, `MOSS SEED` in Seeds):
  - Shallow velvety green carpet (`<= 2 px` deep within surface soil/rock) that replaces host soil/rock pixels with `Leaf`, tolerates `-15..45 °C` in `O2`/`CO2` atmospheres, and disperses `MossSeed` in pressure puffs.
- **Mold** (`MOLD` in Life, `MOLD SPORE` in Seeds):
  - Semicircular colonies extending up to `8 px` down from the surface in 6 distinct fun moldy colors, keeping the underlying rock/soil material intact (`Mold (<ROCK>)` hoverover).
  - Tolerates extreme temperatures (`-50..80 °C`) and **any gas atmosphere** (`RequirementKind::NearbyAnyGas`).
  - On death, each pixel has a **90% chance** to revert to its original rock/soil type and a **10% chance** to turn into `Rot`.
  - Reproduces both via pressure bursts of `MoldSpore` and by directly implanting a `MoldSpore` 2–4 px away in neighboring rock/soil to seed a new colony.

### 0.24.3

- **Kelp** (`src/Life.hpp`, `src/Life.cpp`, `src/Reactions.cpp`, `src/Types.hpp`, `src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/WorldPixels.hpp`):
  - Added **Kelp** (`KELP` in Life, `KELP SEED` in Seeds): tall, straight aquatic plant (`12–64 px`) made of yellowish-green `Leaf` that roots on underwater soil, sand, clay, slurry, or rock (`-5..45 °C`, submerged in `Water` or `Brine`, 30-tick `RootContact`).
  - `KelpSeed` sinks through both `Water` and `Brine`, sticks where it lands (`89°` repose), requires at least 2 px spacing from other living Kelp (rotting if crowded), grows 1 px at a time upward into water (stopping at least 2 px below the water surface), and gently waves upper frond segments back and forth by ±1 px in water currents (conserving water via swaps).
- **Mushrooms & Fungus** (`src/Life.hpp`, `src/Life.cpp`, `src/Reactions.hpp`, `src/Reactions.cpp`, `src/Types.hpp`, `src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/WorldPixels.hpp`):
  - Added **Mushroom** (`MUSHROOM` in Life, `SPORE` in Seeds) and **Fungus** (`FUNGUS` in Organics): hardy fungi (`-30..50 °C`, `O2`/`CO2` atmosphere, 30-tick `RootContact` on soil/sand/rock) that grow into 2–4 px mini mushrooms, 6–12 px large toadstools, or rare 20–30 px huge mushrooms in red-spotted, woodland brown, and golden amber cap variants.
  - Raised base Tree height distribution to `9–30 px` (up from `6–15 px`, with proportionally thicker lower trunks); trees and mushrooms subtly scale up in height (up to 1.65×) on larger planetoids whose local surface radius exceeds 75 px (unchanged below 75 px).
  - Non-living `Fungus` unfuses immediately on death, burns gently in oxygen, and decays into `Rot`.
- **Underwater 1-px root stability** (`src/Density.cpp`):
  - Protected 1-pixel living organisms (`lifeId != 0`) from density-swapping so newly sprouted underwater kelp shoots and 1-px mushrooms stay anchored to their ground.

### 0.24.2

- **Tree spacing, cluster isolation & sticky seeds** (`src/Solids.cpp`, `src/Reactions.cpp`, `src/Types.hpp`, `tests/life.cpp`):
  - Fixed `fuseExisting()` merging adjacent separate living organisms into a single `SolidCluster` (which had stalled densely packed tree shoots at 1–2 px).
  - Dead `Leaf` pixels now immediately unfuse upon organism death (detaching from dead trunks), any geometric distortion of a living organism's body (e.g. sheared by a planetary impact) instakills it, and uprooted plants (root pixel no longer touching ground) die after a 30-tick timer.
  - Required `TreeSeed` to have **no `Wood` within 2 pixels** to sprout (decaying into `Rot` if shaded by nearby `Wood` for too long), naturally spacing forests.
  - Raised `GrassSeed` and `TreeSeed` angle of repose to `89°` (`friction = 0.98`) so seeds stay planted where they land.
- **Gentle `Leaf` flammability, `Rot → Soil` decomposition & `Life` profiler timer** (`src/Reactions.*`, `src/Simulation.*`, `src/main.cpp`):
  - Tuned `Leaf` combustion in `Oxygen` (`RxLeafFireBurn`) to match `Wood`'s moderate burn pace so sparks don't explosively wipe out an entire forest.
  - Added `RxRotToSoil` so `Rot` eventually decomposes into `Soil` (`900–1600` ticks), closing the organic nutrient cycle.
  - Added a **`Life`** timing category to the `P` frame-time profiler panel.

### 0.24.1

- **Grass & Seed tuning** (`src/Life.hpp`, `src/Life.cpp`, `src/Solids.cpp`, `src/Types.hpp`, `src/Reactions.cpp`, `src/main.cpp`):
  - Raised Grass temperature grace timer from `30` → **`90` ticks** and added configurable `TempCheckMode` (`AllPixels` vs `BodyAverage`, using `BodyAverage` for Grass & Trees so stray infrared photons don't kill plants).
  - Kept rooted living plants from sliding diagonally down slopes, toppling, or self-fracturing canopies in `updateSolids()` (they still fall straight down if ground disappears underneath them and die if shattered).
  - Made `GrassSeed` and `TreeSeed` sticky (`reposeDegrees = 78°`, like Clay), added a crowding rot timer so seeds boxed in by living plants decay into `Rot`, and made selecting the **Seeds** tab automatically switch the brush to `SPARSE` (restoring the previous shape when leaving **Seeds**).
- **New Species: `Tree` (`TREE`, `TREE SEED`)** (`src/Life.hpp`, `src/Life.cpp`, `src/Types.hpp`, `src/Palette.hpp`, `src/Reactions.cpp`, `tests/life.cpp`):
  - Hardy woody plant (`-30..50 °C` 90-tick body-average temp, `O2`/`CO2` within `12 px`, and `Soil`, `Sand`, `Clay`, `Slurry`, or any Rock within `2 px`).
  - Grows from a wooden shoot into `6–15 px` tall trees across 4 diverse crown styles (classic round ball, wide oak with side boughs, tall tapered pine, and gnarled leaning crown), rearranging lower leaf pixels into wood as the trunk rises.

### 0.24.0

- **Modular Life System & First Species: `Grass`** (`src/Life.hpp`, `src/Life.cpp`, `src/Types.hpp`, `src/Reactions.*`, `src/Simulation.*`, `tests/life.cpp`):
  - Designed a modular, species-driven Life engine (`SpeciesSpec`, `RequirementSpec`, `MetabolismSpec`, `Organism`, `OrganismInspectInfo`) where living organisms are built from real physical particles (`Particle::lifeId`, `Particle::lifeSpecies`) held together as fused solid clusters and automatically die if their body is disrupted or erased.
  - Added **Organics** (`Wood`, `Leaf`, `Rot`), **Life** (`GRASS`), and **Seeds** (`GRASS SEED`) tabs to the palette.
  - Added `Leaf` (green, flammable; non-living `Leaf` decays after a long countdown into diverse-colored `Rot`, which chars into `Carbon` at 320 °C) and `GrassSeed` (germinates into a living `Grass` sprout when near `Soil` within 2 px, `O2`/`CO2` within 10 px, and in `-5..50 °C`).
  - Implemented `Grass`: grows upward pixel-by-pixel (with slight natural skew) to an individual max height of `3–6 px` while its 3 requirements are met (`-5..50 °C` 30-tick timer, `O2`/`CO2` within 10 px 300-tick timer, `Soil` within 2 px 300-tick timer).
- **Life View (`9`), Pixel Hoverover & Organism Inspector** (`src/Views.hpp`, `src/WorldPixels.hpp`, `src/ChunkRenderer.hpp`, `src/main.cpp`):
  - Added **Life View (`9`)**, rendering non-living matter in dimmed grayscale and living organisms in vivid species-specific colors.
  - Pixel hoverover displays `[Species] ([Material])` (e.g. `Grass (LEAF) 20.0 C`).
  - Added an **Organism Inspector** popup showing body size, age, requirement timer bars, metabolism, and growth state — triggered by Shift-clicking any living organism in any view, or simply hovering over it in Life View (`9`).

## 0.23 UI pass

### 0.23.1

- **`Salt` + `Ice` eutectic fix & stripe tuning** (`src/Reactions.cpp`, `src/Planetoids.cpp`, `tests/reactions.cpp`, `tests/benchmark.cpp`):
  - Added `minTemp = -20 °C` (the brine eutectic point) to `RxSaltIce` so `Salt` on cold iceball worlds no longer melts `Ice` into `Brine` only for it to refreeze into `Ice` on the next tick in an endless chunk-waking loop.
  - Reduced `Salt` stripe slot probability (`8% → 3%` per slot, ~14% of planetoids instead of 34%) so `Salt` stripes are genuinely moderate-to-rare, and slowed `Salt + Water → Brine` dissolution slightly (`80 → 35` per mille) for smoother behavior.
  - Expanded `--planetoids` benchmark output to report `gas`, `sched`, `solids`, `transport`, and `owners` alongside the existing categories.

### 0.23.0

- **3-row element palette & centralized mouseover descriptions** (`src/Palette.hpp`, `src/ElementDescriptions.hpp`):
  - Expanded the bottom element/tool palette from 2 rows to **3 rows** (keeping column-major number ordering: top → middle → bottom per column) so significantly more elements are visible without scrolling.
  - Added an `18 px` description bar right above the 3 rows inside the non-viewport bottom UI strip that displays brief interaction/behavior tooltips in small font when hovering any element, Photon, or tool.
  - Centralized all element, Photon, and tool mouseover descriptions in a single easy-to-edit header: `src/ElementDescriptions.hpp`.

## 0.22 Surface tension & membranes

### 0.22.5

- **`Sleep / schedule` & `Draw + input` performance optimizations** (`src/ChunkGrid.cpp`, `src/Membrane.cpp`, `src/Simulation.cpp`, `src/main.cpp`):
  - Prevented empty chunks waking up or already-scheduled gas drifting into sleeping chunks from triggering full 150k-particle `scheduled_` rebuilds, and removed `scheduleDirty_ = true` / per-tick `disturb()` triggers from floating bubbles (using O(1) `scheduleUnfused()` on pop).
  - Cached the per-chunk skip mask once per tick instead of repeating `chunkQuiet`/`sleeping` lookups twice, and throttled intra-chunk Fisher-Yates shuffles to 1-in-4 ticks on large scenes (chunk order remains randomized every tick).
  - Replaced per-frame `std::unordered_map` allocations in `drawGasAuras()` and `drawBlackbodyAuras()` with flat reusable 2D viewport grids, added chunk-level culling (`r.gasCount == 0` and off-screen chunk skipping) to `drawGasAuras()`, and eliminated per-frame `selectedTrail` vector allocations in Normal view.
- **New elements & mechanics (`Glue`, `Sponge`, `Phosphor`, `Fuse`, `Mirror`, `Mercury`, `Salt`, `Brine`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/Reactions.*`, `src/Radiation.cpp`, `src/Thermal.cpp`, `src/ToolEditor.hpp`, `src/Brush.hpp`, `src/Planetoids.cpp`, `tests/reactions.cpp`):
  - **`Glue` (`GLUE`):** Saturated golden-yellow liquid that fuses loose powders/solids within radius 2 (4 charges, vanishes at 0, never wastes charges on already-fused solids); converts into `Oil` at `100 °C`.
  - **`Sponge` (`SPONGE`):** Yellowish-brown porous powder/solid that absorbs adjacent liquids (`Water`, `Brine`, `Oil`, `Acid`, `Soap`, `Glue`, `Mercury`) up to a shift-click configurable capacity (`1–40`, default `15`), gains mass, and squeezes them back out when heated `>= 100 °C` or hit by blast pressure.
  - **`Phosphor` (`PHOSPHOR`):** Tunable glowing crystal in **Radioactive** (shift-click to configure emission wavelength, default `530 nm` green, and packet count, default `25`); absorbs any lower-energy photons (`wavelength > target`) and immediately emits at the configured wavelength/weight once enough energy accumulates.
  - **`Mirror` (`MIRROR`):** Specular directional optical reflector (98% reflectivity across the local 5×5 surface normal) that bounces photon beams directionally.
  - **`Fuse` (`FUSE`):** Slow, steady-burning fuseable solid in **Explosives** that burns pixel-by-pixel to ignite explosives on a predictable delay.
  - **`Mercury` (`MERCURY`):** High-density (`8.0`) liquid metal with high thermal conductivity (`-39 °C` freeze / `357 °C` boil) and a 5% planetoid core chance.
  - **`Salt` (`SALT`) & `Brine` (`BRINE`):** `Salt` dissolves in `Water` and melts `Ice` into denser, `-20 °C`-freezing `Brine`, which precipitates `Salt` crystals when boiled into `Steam`; added moderate-to-rare `Salt` stripes, `Salt` boulders/crystals, and 10% `Brine` water replacement in planet generation.
  - **Photon `BEAM 10°` mode:** Added an `ISOTROPIC` / `BEAM 10 deg` toggle to the Photon shift-click modal that fires photons in a 10°-wide cone aimed toward the nearest planetoid.

### 0.22.4

- **Bubble-bubble separation & wider cargo pickup** (`src/Membrane.cpp`, `tests/membranes.cpp`):
  - Added gentle short-range bubble-bubble repulsion in open space and randomized heading rerolls (`wanderAngle` + separation kick) for both bubbles on collision so colliding bubbles in space never get stuck pushing against each other.
  - Extended spontaneous nucleation cargo scooping to radius `12 px` (70% chance, `1–4` particles) for both loose powders and non-soap liquids, even for splashed/airborne bubbles near a surface.
- **Rarer `Bremsstrahlite` asteroids** (`src/Planetoids.cpp`):
  - Reduced `Bremsstrahlite` asteroid spawn frequency by 5× (~0.33% per asteroid) so they remain a rare treat.

### 0.22.3

- **Origin-aware buoyancy & meandering interplanetary transport** (`src/Membrane.cpp`, `src/Simulation.hpp`, `tests/membranes.cpp`):
  - Membranes now record the persistent `GravityGrid::body` ID of the planetoid where they formed (`originBody`).
  - Bubbles remain buoyant on their home planetoid (floating upward into space), but are **not buoyant** inside any *other* planetoid's gravity radius — instead they gently descend onto the foreign world and pop softly on touchdown to deliver their cargo.
  - In interplanetary space, bubbles now follow a smooth, lazy meandering curve (`wanderAngle`) with a subtle homing bias toward planetoids other than their planet of origin.
  - Cargo-carrying bubbles now squish rim cargo inward into open interior cells during `reshapeMembrane()` so they continue to oscillate smoothly whenever there is room inside, only skipping a wobble if the interior is packed too full to fit.

### 0.22.2

- **Fixed `Missing layer cell` crash when soap falls onto surfaces** (`src/Membrane.cpp`, `tests/membranes.cpp`):
  - Fixed displaced particles in `tryShiftMembrane()` and `reshapeMembrane()` being left alive off-grid when all vacated trailing cells were occupied by other pixels of the same moving bubble; any leftover displaced particle is now safely placed in a nearby open cell or destroyed cleanly.
  - Prevented `tryNucleateMembranes()` from placing a new ring over occupied non-gas cells.
- **Restored frequent, bounded, mass-conserving ellipse wobble** (`src/Membrane.cpp`, `src/Simulation.hpp`):
  - Updated `reshapeMembrane()` to use Euclidean signed-distance bands with strict watertight (`adj >= 2`) verification against `conservedShellMass` so ~all bubbles (`radius >= 4`) wobble gently (`rx/ry` bounded in `[0.70, 1.42]`) and can never drift into extreme stretched ellipses or get stuck stretched.
  - Eliminated soap duplication / trailing soap droplets: temporary perimeter-stretch pixels are cleanly destroyed when a bubble relaxes back toward a circle (or pops) instead of being shed behind as free `Soap`.
- **Prevented gas cargo from escaping bubbles** (`src/ParticlePool.hpp`, `src/Membrane.cpp`, `src/Density.cpp`, `src/Powder.cpp`, `src/WorldPixels.hpp`, `src/main.cpp`):
  - Excluded enclosed membrane cargo (`membraneId != 0`) from `isFreeGas()` and density-swap checks so external gases/powders can never swap with or displace gas trapped inside a bubble, while keeping gas-aura rendering intact.
  - Verified all enclosed cargo stays strictly inside the deformed ellipse during `reshapeMembrane()` so wobbling never extrudes rim cargo outside the shell.
- **Higher `Soap` thermal inertia & ground-grain cargo scooping** (`src/Types.hpp`, `src/Membrane.cpp`):
  - Increased `Soap`'s specific heat (`3.6 → 12.0`) and boiling point (`105°C → 180°C`) so low-energy ambient radiation doesn't accidentally boil and pop bubbles.
  - Bubbles nucleating low near a planet surface now occasionally (~45%) scoop up `1–3` loose powder grains from the ground as zero-G cargo to carry into space.

### 0.22.1

- **Strict hole-popping & clean pool nucleation** (`src/Membrane.cpp`, `tests/membranes.cpp`):
  - Bubbles now pop immediately back into normal liquid `Soap` if even 1 shell pixel is lost OR if any shell pixel has fewer than 2 8-connected shell neighbors (catching any gap/breach).
  - Prevented nucleating bubbles from capturing same-material `Soap` from their parent pool as interior cargo, lifted nucleated centers cleanly off the pool (`r + 3`), and let newly launched bubbles glide past stray loose `Soap` droplets instead of getting stuck right after takeoff.
  - Added local puddle-depth probing in `tryNucleateMembranes()` (shallow calm pools form small `4–6 px` bubbles; deeper pools or wind unlock larger bubbles) and made scattered/airborne `Soap` (e.g. blown by wind) much more likely to form bubbles than calm ground pools.
- **Squishy ellipse wobble** (`src/Membrane.cpp`, `src/Simulation.hpp`):
  - Added a harmonic spring-damper ellipse wobble (`aspect`, `aspectVel`, `squishAngle`) + watertight `reshapeMembrane()` so bubbles gently breathe between circle and ellipse, stretch along wind/airflow, and squish-jiggle when bouncing off surfaces without ever opening gaps in the ring.

### 0.22.0

- **Generic Surface Tension & Enclosed Membrane System** (`src/Membrane.cpp`, `src/Types.hpp`, `src/ParticlePool.*`, `src/Simulation.*`, `src/Thermal.cpp`, `tests/membranes.cpp`):
  - Added `SurfaceTensionProperties` (`enabled`, `strength`, `minRadius`, `maxRadius`, `canEncloseEmpty`, `buoyant`, `popPressure`, `spontaneousPerMille`) to support both empty/partially-filled bubbles (like `Soap`) and future full-interior membranes (like phospholipid macrobacteria).
  - Active membranes move as coherent thin-shell rings (`Particle::membraneId` + `membraneShell`), respond smoothly to airflow/wind and buoyancy, glide across space between planets, bounce softly on gentle contact, and pop cleanly under strong blast pressure, high-speed impact, or shell loss/boiling.
  - **Zero-gravity enclosed cargo:** Materials enclosed inside a membrane (`membraneId != 0, !membraneShell`) do not experience gravity and travel atomically with the bubble (while still running thermal/chemical reactions!), returning immediately to gravity when the bubble pops.
  - **Spontaneous bubble nucleation:** Pools of inert liquid `Soap` occasionally nucleate diverse-sized bubbles automatically (mass-conserving by gathering nearby liquid soap, boosted by wind/pressure ripples), with zero CPU overhead in worlds without surface-tension liquids.
- **New element: `SOAP` (Liquids, with `FrozenSoap` & `GaseousSoap`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/main.cpp`):
  - Yellowish-white liquid with occasional iridescent rainbow shimmers.
  - **Shift-click `SOAP`** opens a dispenser modal to toggle between **LIQUID** and **BUBBLE** dispensing modes and adjust **Bubble radius** (`4–16 px`).

## 0.21 Reactions

### 0.21.6

- **Fixed `PLANET` tool moons falling straight down** (`src/Planetoids.cpp`, `tests/solids.cpp`):
  - Updated `Simulation::placePlanetoid()` to place rolled moons outside `hostInner + estMoonInner + 45 px` and at a safe orbital radius where circular orbital speed stays below `1.0 cell/tick` (matching `seedPlanetoids()`), with evenly spaced angles so `orbit(g, *host)` reliably gives every moon its orbital velocity.
- **Fixed hovering fused solids & improved solid-heavy planetary impacts** (`src/Solids.cpp`, `src/Thermal.cpp`, `tests/solids.cpp`):
  - Prevented unsupported fused clusters (`supportCount == 0`) from sleeping in mid-air while under gravity or drifting, woke sleeping clusters immediately on owner transfer (`desiredOwner != c.owner`), and switched sleeping-cluster wake checks from single-tile `tileUnchanged()` to full 1-cell halo `unchanged(..., 1, ...)`.
  - Added impact-shattering in `Simulation::heatGridContacts()`: fused pixels receiving `≥ 220°C` of direct planetary-impact heating now shatter cleanly back into loose rubble instead of forming rigid hovering slivers over lava craters.

### 0.21.5

- **Cooler Wood combustion** (`src/Reactions.cpp`):
  - Toned down `Wood` burning temperatures (`1250°C → 700°C` for burning wood, `1100°C → 650°C` for consumed oxygen, `1200°C → 750°C` for sustaining fire) so wood fires burn like a cozy campfire rather than melting rock.
- **Universal free-gas displacement when painting** (`src/Simulation.hpp`, `src/Solids.cpp`, `src/Brush.hpp`):
  - Extracted `Simulation::displaceFreeGasAt(x, y, incoming)` and hooked it into `Brush::stroke()` so painting `Fire`, powders, liquids, explosives, fused solids, or different gases inside an atmosphere smoothly displaces existing free gas (moving it to a nearby empty cell or erasing it if packed).
- **3× more asteroids, mostly stationary** (`src/Planetoids.cpp`):
  - Increased worldgen free-floating asteroids to `48–84` per `Planetoids` scene (3×), with `70%` starting stationary and `30%` given a gentle initial drift.

### 0.21.4

- **Reaction tuning & new Ammonia combustion** (`src/Reactions.hpp`, `src/Reactions.cpp`, `tests/reactions.cpp`):
  - Added **`Ammonia + Oxygen` combustion** in **any state** (gas, liquid, or solid via `ReagentMatch::AnyAmmonia` & `AnyOxygen`) ignited by `Fire`/`Plasma`, producing **`Nitrogen` + `Water`** plus heat.
  - Toned down `Hydrogen + Oxygen → Steam` exothermic heat (`1800°C → 950°C`) and pressure pulse (`6.0/4.0 → 2.5/1.5`).
  - Extended `MoltenGallium` embrittlement reach (`radius 1 → 2`, `chance 95 → 120`) so it penetrates further into fused structures.
  - Extended `SulfuricAcid` corrosion reach (`radius 1 → 2`) and added a generic `swapWithReagent1Pct` (`35%`) rule option so acid swaps into dissolved victims instead of stalling in a sand basin.
  - Slowed Platinum rock-cycling speed by 3× (`15 → 5` per mille).
- **Free-floating Asteroids at worldgen** (`src/Planetoids.cpp`):
  - `seedPlanetoids()` now populates open space outside planetoid gravity radii with `16–28` drifting fused asteroids (`2.2–5.2 px` radius): 50% rocky types and 50% eclectic materials (all powders, frozen liquids/gases spawned at appropriate cold temperatures, and fuseable explosives like `Thermite`).

### 0.21.3

- **New element: `ACID` (`SulfuricAcid`, Liquids, with `FrozenAcid` & `GaseousAcid`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/Reactions.*`):
  - Formed by burning `Sulfur + Hydrogen` (`Fire`/`Plasma`) or via `Platinum` catalysis (`Platinum + Sulfur + Hydrogen → SulfuricAcid + Water` without fire).
  - Slowly corrodes `Wood` (`→ Carbon`), `Iron`/`Lead`/`Gallium` (`→ Soil/Hydrogen`), rocks & `Clay` (`→ Sand/CO2`), `Soil`/`Slurry` (`→ CO2/Water`), `Ice` (`→ Water`), and `Oil` (`→ Carbon/Smoke`), while `Glass`, `Quartz`, `Obsidian`, `Sulfur`, and noble metals resist it.
  - Each acid pixel tracks a finite 4-reaction charge (`decrementCharge` in `ReactionOutcome`) and reverts back into `Sulfur` when exhausted.
- **Expanded combustion, slurry, weathering, catalysis & embrittlement** (`src/Reactions.*`, `tests/reactions.cpp`):
  - **Combustion:** `Methane + Oxygen` (fast burn → 50% `CO2` / 50% `Steam` + pressure), slow `Carbon`/`Soot` ember burn (`→ CO2`), and `Sulfur + Oxygen` (fire or `≥ 250°C` auto-ignition → `Smoke`).
  - **Slurry & Weathering:** `Clay + Water → Slurry`, hot `Sand`/`Soil` (`≥ 80°C`) `+ Water → Slurry`, `Soot + Water → Slurry`, `Chlorine + Iron → Soil` rust corrosion, and slow mineral carbonation (`CO2 + Water + Basalt/Olivine → Sandstone`).
  - **Platinum Catalysis:** Rock-cycle wheel (`Sandstone → Granite → Basalt → Olivine → Pumice → Sandstone`), Sabatier (`CO2 + H2 → Methane + Water`), Haber-Bosch (`N2 + H2 → Ammonia`), hot Steam splitting (`≥ 400°C → H2 + O2`), and Alchemy (`≥ 300°C`: `Lead → Gold`).
  - **Gallium Embrittlement:** `MoltenGallium` touching any fused solid (`ReagentMatch::AnyFusedSolid`) detaches it back into loose powder (`ReactionOutcomeKind::DetachFused`).
- **Tufa towers upgrade** (`src/Planetoids.cpp`):
  - Made clay tufa towers taller (`8–18 px`), wider (`5–7 px` rooted bases tapering smoothly), more frequent (`8–16` per tufa world), and placed them last (after mix passes, caves, boulders, and crystals) so they settle cleanly without getting jolted apart.

### 0.21.2

- **Planetary rings (`5% → 15%`) with orbiting ring boulders** (`src/Planetoids.cpp`, `src/Solids.cpp`, `src/Simulation.hpp`):
  - Raised planetary ring frequency from `5%` to `15%` and populated rings with both sparse orbiting dust and `6–18` orbiting fused rocky/icy boulders (`1.8–3.6 px` radius).
  - Updated free-space fused solid clusters (`natural_ && owner < 0`) in `Solids.cpp` to follow the orbital `debrisAcceleration()` field without artificial drag so ring boulders and space asteroids orbit smoothly alongside ring dust.
- **Obsidian 70/30 melting** (`src/Thermal.cpp`, `tests/reactions.cpp`):
  - `Obsidian` now melts above `1400°C` into **`Lava` (70%, `Basalt` origin)** or **`MoltenGlass` (30%)**.
- **Gallium density tuning** (`src/Types.hpp`, `tests/reactions.cpp`):
  - Lowered `Gallium` (`5.91 → 1.65`) and `MoltenGallium` (`6.10 → 1.70`) densities to sit between `Soil` (`1.45`) and rock (`1.80+`), so low-melting-point gallium forms visible shimmering surface pools instead of sinking to the core.

### 0.21.1

- **Fixed `NITRO` detonating on contact** (`src/Types.hpp`, `tests/reactions.cpp`):
  - Fixed an off-by-one `MaterialCount` upper bound (`52 → 53`) that caused `Thermal.cpp`'s `thermalCoefficient_` lookup for the highest-ID material (`Nitroglycerin = 52`) to read out of bounds on contact with another particle, spiking its temperature and immediately triggering thermal detonation. `Nitroglycerin` now sits calmly on planets until ignited by `Fire`, `Plasma`, or heat (`≥ 210°C`).
- **Reusable `Fire`/`Plasma` flammable burn template** (`src/Reactions.hpp`, `src/Reactions.cpp`, `tests/reactions.cpp`):
  - Added `PrimaryMatch::FireOrPlasma` (automatically indexed under both `Fire` and `Plasma`) and a reusable `makeFlammableBurnRule()` template so `Oil`, `Wood`, and `Hydrogen + Oxygen` (plus future flammable elements) all ignite consistently from either `Fire` or `Plasma`.
- **Thermite settling & tunneling burn** (`src/Types.hpp`, `src/Reactions.hpp`, `src/Reactions.cpp`, `src/ChunkRenderer.hpp`, `src/Palette.hpp`):
  - Tuned `Thermite` density (`3.40 → 2.90`) and `stratificationResistance` (`0.15 → 2.50`) so unignited Thermite rests cleanly on rock instead of sinking readily.
  - Added a generic `PendingTickEffect` exothermic-countdown phase to `ReactionRule`: igniting `Thermite` arms the entire connected mass in the same tick, then burns incandescently for `45–70` ticks while boring/tunneling downward through rock and emitting sparks before turning into white-hot `MoltenIron`.
- **Fixed `Fire`/`Smoke`/`Plasma` freezing in sleeping chunks** (`src/Simulation.cpp`, `tests/reactions.cpp`):
  - Marked chunk slices containing timed gases (`Fire`, `Smoke`, `Plasma`) with `hasGas = true` in `Simulation::step()` so `skipChunkThisTick()` never skips them when their underlying chunk sleeps in large scenes (`>15k` scheduled).
- **Fixed `Invalid contact rebase` crash on local-grid edge** (`src/Translation.cpp`, `tests/solids.cpp`):
  - When `Simulation::translateContact()` rebases a planetoid's local grid and a stationary edge particle (such as a broken fused-solid fragment on the local grid boundary) falls outside `layer.inBounds()`, it now cleanly hands off to the free layer (`world.free`) at the same world coordinate instead of throwing `std::logic_error("Invalid contact rebase")`.

### 0.21.0

- **Generic table-driven Reaction System** (`src/Reactions.hpp`, `src/Reactions.cpp`, `src/Simulation.*`, `src/Gas.cpp`, `src/Solids.cpp`, `tests/reactions.cpp`):
  - Implemented a declarative `ReactionRule` table with O(1) material dispatch (`materialHasActiveReactions()`, zero overhead for non-reactive materials), supporting 1-, 2-, and 3-participant (catalytic) reactions, configurable circular neighborhood radii (`1–4`), temperature thresholds, per-tick probabilities, delayed/countdown transformations (`Particle::pendingReaction`), chain propagation (`chainSpread` + `chainDepth`), fused-solid detachment, and an event-trigger API (`Simulation::triggerReaction(handle, reactionId, delayTicks)`) for future life/event hooks.
  - Unified all existing countdown transformations (`Fire`, `Smoke`, `Plasma`, and ephemeral comet tails) into the reaction system.
  - Added sparse-gas combustion (`Fire + Hydrogen + Oxygen` within radius 3 → `Fire` decaying into **`Steam`** rather than smoke).
- **New elements** (`src/Types.hpp`, `src/Palette.hpp`, `src/Reactions.cpp`):
  - **`WOOD`** (Powders, fuseable): burns at a medium pace in the presence of `Oxygen` (radius 4) into **75% CO2 / 25% Steam**, spontaneously ignites in `Oxygen` above `320°C`, and pyrolyzes into `Carbon` above `500°C` in the absence of oxygen.
  - **`PLATINUM`** (Powders, rock-like density `2.75`, with molten/gaseous phases): catalyzes `Oil + Oxygen → CO2 + CO2` without being consumed.
  - **`NITRO`** (`Nitroglycerin`, Explosives, green liquid): burns rapidly across connected pools over multiple ticks when ignited by `Fire`/`Plasma` or heat (`≥ 210°C`) without needing oxygen, releasing medium heat, medium pressure, and abundant `Fire`.
- **Element tweaks** (`src/Palette.hpp`, `src/Types.hpp`, `src/Reactions.cpp`, `src/Simulation.cpp`):
  - **`OIL`**: recolored from olive-green to black crude oil; now burns slowly when ignited by `Fire` in the presence of `Oxygen`.
  - **`THERMITE`**: now behaves as a normal (fuseable!) powder until ignited by `Fire`/`Plasma` or heat (`≥ 550°C`), at which point the entire connected mass detonates within ~1 tick into superheated `MoltenIron` + `Fire` without needing oxygen.
  - **`FIRE`**: now decays into `Smoke` **50% of the time** and vanishes the other 50% (unless carrying a reaction-specific decay like Steam or Wood CO2/Steam).

## 0.20 Fused solids

### 0.20.5

- **Fixed 8×8 tile-seam overhangs after underground erasure** (`src/Simulation.cpp`, `tests/solids.cpp`):
  - Restricted the single-tile `tileUnchanged()` early-out in `Simulation::updateMaterial()` to strictly interior tile cells (`1..6`), using full 1-cell neighborhood `unchanged(px, py, 1, ...)` on tile-boundary cells and during `settledPowder` classification, and marked `scheduleDirty_ = true` in `Simulation::eraseAt()` so settled roofs collapse smoothly into carved underground cavities without stair-stepped 8×8 ledges.
- **Fixed fused chunks lagging behind moving moons at startup** (`src/Solids.cpp`, `tests/solids.cpp`):
  - `updateSolids()` now actively syncs each solid cluster's `owner` with `field().owner(comX, comY)` via `planetoid_.grid.transfer()`, and `tryShiftSolidCluster()` preserves each member's real `oldOwner` during interlocked multi-cluster shifts so fused boulders/crystals on orbiting moons never get stranded in the free layer (`owner = -1`) or stretch trailing moon rock into elongated tails.
- **50% larger boulders & crystals** (`src/Planetoids.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`):
  - Scaled worldgen boulders (`2.2–6.2 px` radius), worldgen quartz crystals (`12–18 px` spires, `7 px` wide rooted base tapering to tip, `7–12 px` side-prongs), and manual `BOULDER` (default `5`, slider `2–8`) / `CRYSTAL` (default `14`, slider `6–22`) tools up by ~50%.

### 0.20.4

- **Boulder & Crystal worldgen tuning** (`src/Planetoids.cpp`):
  - Raised boulder chance on non-ocean, non-molten worlds from `30% → 50%`, broadened boulder size range (`1.5–5.2 px` radius, from cobbles to monoliths), and scaled boulder frequency on selected worlds randomly from `1×` to `3×` the previous count (`6–54` boulders).
  - Skewed both boulders (`55% → 78%`) and quartz crystals (`75% → 88%`) more strongly toward the surface.
- **Manual `BOULDER` & `CRYSTAL` tools with Shift-click editor** (`src/Simulation.hpp`, `src/Planetoids.cpp`, `src/Palette.hpp`, `src/ToolEditor.hpp`, `src/main.cpp`, `tests/solids.cpp`):
  - Added **BOULDER** and **CRYSTAL** to **Tools** (`Simulation::spawnBoulder()` and `Simulation::spawnCrystal()`), orienting crystals radially outward against local gravity and applying natural size/shape noise.
  - Shift-clicking **BOULDER** or **CRYSTAL** opens a configuration modal with a text input to type any fuseable element name (or leave blank for random selection from a sensible list) plus a draggable **Size** slider (`2–6` radius for boulders, `5–16` height for crystals).

### 0.20.3

- **Fused-solid polish & bugfixes** (`src/Solids.cpp`, `src/Simulation.hpp`, `src/Types.hpp`, `tests/solids.cpp`):
  - Fixed 1-pixel rapid oscillation between mutually touching self-gravitating fused chunks by tracking consecutive reversal shifts (`oscCount`) and damping reversals so coalesced chunks settle cleanly and sleep.
  - Fixed large multi-cluster fused blobs (`>128 px`) deadlocking each other in mid-air by group-shifting mutually-interlocked clusters together (up to 16 clusters atomically).
  - Excluded current explosives (`Bomb`, `Nova`, `Quake`, `Thermite`, `Frost`) from fusing via `isFuseable()`, and made `spawnFused()` automatically displace (or erase) free gas when painting fused solids inside an atmosphere.
  - Fixed missing `below->solidGroup != 0` support propagation in `Simulation::updateMaterial()` (which had caused radial cones of `blockedTicks = 0` powders above cave roofs, boulders, and crystals).
- **10-seed Fuzz-Chaos benchmaxxing & keep-awake bugfixes (`--fuzz-10`: `16.26 ms → 11.20 ms`, −31.1%, `61.5 → 89.3 FPS`; max tick `92.0 → 51.7 ms`, −43.8%; `--planetoids 1` settled: `5.97 ms / 167 FPS`)** (`src/WorldGrid.*`, `src/ChunkGrid.*`, `src/SelfGravity.cpp`, `src/Meteor.cpp`, `src/Simulation.cpp`, `src/Gas.cpp`, `src/Flow.cpp`, `src/Thermal.cpp`, `src/Radiation.cpp`, `tests/benchmark.cpp`):
  - **Killed global keep-awake bugs:**
    - `SelfGravity.cpp` & `Meteor.cpp`: Replaced global `fieldChanged_ = true` wakes on source creation/merge/meteor/comet spawn with local `world.wakeField(g.center, g.outer())`, stopped `advanceSources()` from running full-world `refreshOwners(false)` + `scheduleDirty_ = true` on every 1-px center correction (now uses `refreshOwners(true)`), and ignored `<4 px` `rail.range` jitter.
    - `WorldGrid.cpp`: Switched `translated()` and `wakeInteractions()` between planetoid grids from `rail.range` to `inner()` so safely orbiting moons no longer keep themselves and their hosts permanently awake or wipe `fieldRevision_` search caches across all 15 planets every tick.
  - **Unified gas-slice & sleep scheduling:** Separated free gas from mixed surface chunks directly into O(1)-skippable per-particle parity slices (2/3/4-way above 12k/20k/28k gas), lowered `SleepTicks` from `90` → `60`, coalesced sleep-only `buildSchedule()` rebuilds (every 24 ticks above 40k particles), and skipped particle shuffling on `settledPowder` and large `pureGas` slices.
  - **Powder, liquid, thermal, radiation & ownership scaling:** Moved heavy-load supported-powder throttling ahead of `ownLayer.surrounded()` (1-in-8 above 60k scheduled), tightened `Flow.cpp` `maxDistance` under heavy load (`8–10`), scaled `conductHeatScheduled()` (`interval >= 8` above 100k, energy-conserving), `updatePhases()` (`3`-tick cadence above 120k), `emitRadiation()` (`32`-tick cold stride above 120k), and `refreshOwners(true)` (`2`/`3`-tick cadence above 60k/120k).

### 0.20.2

- **Solid-based planetary generation features** (`src/Planetoids.cpp`, `tests/planetoids_scenario.cpp`):
  - **Caves** (30% on non-ocean, non-molten worlds with `radius >= 22`): Carves 3–9 compact elliptical underground chambers (`7–9 × 5–7` cells) crowned by a 2-pixel-thick fused solid arch roof resting on both rock walls, with a 40% chance of a small ceiling stalactite; kept free of atmosphere gas in ~90% of worlds.
  - **Boulders** (30% on non-ocean, non-molten worlds): Places 6–18 compact rounded fused rock/metal boulders (`Basalt`, `Granite`, `Olivine`, `Sandstone`, `Iron`, `Obsidian`) interspersed both on the surface (~55%) and embedded subsurface (~45%).
  - **Quartz crystals** (10% on non-ocean, non-molten worlds): Places 6–18 chunky, canted fused `Quartz` crystal spires (`5 px` wide rooted base tapering to a tip, tilted `12°–32°` off radial, with a 75% chance of 1–2 angled side-prongs), biased ~75% toward the surface and ~25% subsurface.
  - Updated `placePlanetoid()` to preserve fused `solidGroup` membership when copying generated worlds into the live simulation, and expanded `tests/planetoids_scenario.cpp` to verify generated fused solids and quartz crystals.

### 0.20.1

- **Solids profiler section** (`src/Simulation.hpp`, `src/Simulation.cpp`, `src/main.cpp`): Added `TimingCategory::Solids` and a dedicated **Solids** row in the `P` frame timings panel right below **Gas**.
- **Fixed 90° toppling on flat ground & in liquids** (`src/Solids.cpp`, `tests/solids.cpp`): Updated `tryToppleSolidCluster()` to try a 0–2 cell anti-gravity corner lift so overhanging bottom edges clear flat terrain when pivoting, and allowed toppling clusters to displace less-dense liquids in addition to free gas. Added a flat-ground + gas-atmosphere toppling regression test in `tests/solids.cpp`.
- **Easier fracture & harder diagonal sliding** (`src/Types.hpp`, `src/Solids.cpp`): Lowered material `fractureStrength()` by ~30–35% (`22`–`95`), lowered blast fracture/shatter thresholds (`0.55×` / `1.05×`), tightened `BalanceMargin` to `1.2 px`, added an overhang-length cantilever fracture check (`> 6.5 px` past support), removed pure-sideways sliding, and restricted diagonal ledge-sliding to small pebbles/boulders (`<= 16 px`) so larger structures topple or fracture instead.

### 0.20.0

- **Fused Solids (`SolidCluster` system)** (`src/Solids.cpp`, `src/Types.hpp`, `src/ParticlePool.hpp`, `src/Simulation.*`, `src/Thermal.cpp`, `src/Density.cpp`, `src/Flow.cpp`):
  - Added per-particle `solidGroup` membership so **any powder** can exist as a movable, coherent, destructible fused solid (up to `MaxSolidClusterSize = 128` connected pixels per cluster; mixed materials weld together at creation time, while colliding clusters stay distinct).
  - **Physics, buoyancy & sleep**: Clusters accelerate under local gravity, move atomically while displacing free gas and less-dense liquids (so fused `Pumice`/`Ice` floats on `Water` while fused `Iron`/`Basalt` sinks), ride along on moving planetoid local grids at zero extra cost, and sleep when settled.
  - **Balance, 90° toppling & overhang fracture**: When supported, clusters evaluate their mass-weighted center of mass against their gravity-tangent support span (with a `1.6 px` cantilever margin for tree canopies, eaves, and crystal overhangs). Unbalanced clusters first attempt a **90° topple** around the support edge pivot, then a diagonal **slide off the ledge**, and finally **fracture** the overhanging section into a separate falling fused chunk (or loose powder for tiny fragments).
  - **Destructibility & splitting**: Added material-specific `fractureStrength()` (`Glass`/`Ice` brittle, `Sandstone`/`Clay` medium, `Basalt`/`Granite` tough, `Iron`/`Gold`/`Iridium` strongest). Moderate blasts fracture clusters into smaller chunks and toss them; heavy blasts shatter hit pixels back into loose powder. Erasing or melting through a cluster automatically splits disconnected pieces via 4-neighbor BFS.
- **UI & crisp solid visuals** (`src/Palette.hpp`, `src/Brush.hpp`, `src/ChunkRenderer.hpp`, `src/main.cpp`):
  - Added **FUSED** as a 4th mutually-exclusive checkbox in the bottom-right phase selector (`FROZEN`, `MOLTEN`, `GASEOUS`, `FUSED`) to paint any powder directly as a fused solid.
  - Appended ` (fused)` to the cursor hover readout and added subtle edge-bevel shading in `ChunkRenderer.hpp` so fused structures read cleanly as solid next to loose powder.
- **Tests** (`tests/solids.cpp`): Added 7 unit tests covering mixed-material welding & 128-pixel cap, balanced overhangs, coherent falling, 90° toppling, pinned cantilever fracture, mid-bridge cutting/splitting, and `Bomb` shattering.

## 0.19 Planetary diversity

### 0.19.13

- **Comets (`COMET` tool + worldgen visitors)** (`src/Gravity.hpp`, `src/Meteor.cpp`, `src/Simulation.*`, `src/Planetoids.cpp`, `src/Palette.hpp`, `src/main.cpp`):
  - Added `Simulation::spawnComet()`: creates an irregular icy/dusty comet nucleus (`Ice`, `DryIce`, `SolidMethane`, `SolidAmmonia`, and rocky dust wrapped around a small dense refractory core) named `Comet A–Z` with an icy cyan trail/label.
  - Added `Simulation::updateComets()`: active comets in flight or passing near planetoids continuously outgas a softly glowing, ephemeral coma and swept-back `Oxygen`/`CO2`/`Methane` tail (dissipating cleanly into vacuum after ~75–120 ticks so comets never litter permanent gas chunks across the map) plus subtle ice-blue shimmer photons.
  - **Steady-state & rendering perf hotfix** (`src/ChunkRenderer.hpp`, `src/ChunkGrid.cpp`, `src/Gas.cpp`, `src/Simulation.cpp`): skipped `ChunkRenderer::prepare()` cold-chunk temperature scans when `!r.hotThermal && glowSignature == 0`, switched `spawn()` O(1) schedule append to trigger above 15k live particles, stopped `ChunkGrid::updateSleep()` from forcing schedule rebuilds when gas exits an asleep chunk, and extended smooth per-particle gas interleaving to 3-way above 28k gas (`--planetoids-20`: `12.57 ms → 11.31 ms`, `88.4 FPS`).
  - Added the **COMET** tool in **Tools** (swipe to launch on a trajectory, or click to place stationary) and added 1–2 wandering worldgen comets to the **Planetoids** scenario.
- **FROST cryo-implosion explosive** (`src/Types.hpp`, `src/Palette.hpp`, `src/ChunkRenderer.hpp`, `src/Simulation.*`):
  - Added **FROST** (ID 49) to **Explosives**: the cryo mirror of **NOVA**—arms on contact or heat, pulls nearby matter inward with a chilling `-20` negative-pressure implosion halo, then detonates with a `+155` shattering shockwave, ice-blue photon flash, and deep flash-freeze aura (`r <= 10`) that quenches lava/water into jagged `Ice`/`Obsidian` craters and cold `Nitrogen`/`CO2` cryo-fog.
- **Tuned QUAKE active burrowing & seismic heave** (`src/Simulation.cpp`):
  - Fixed **QUAKE** failing to sink into high-`stratificationResistance` rock: armed charges now actively burrow every 2 ticks along local gravity by swapping through crust (bypassing rock stratification/swap intervals) over a `38–50` tick fuse before unleashing a `+240` subterranean shockwave and anti-gravity upward crust heave (`r = 9`).
- **Fixed buried-liquid sloshing in solid mantles** (`src/Flow.cpp`):
  - Tightened `canDisplaceInto()` so lighter powders are only treated as displaceable by denser liquids when the powder itself touches open air or free gas (preserving floating `Pumice`/`Ice` islands on oceans while stopping buried `MoltenGallium` in `Olivine`, `MoltenLead` in rock, and `LiquidCO2` in bulk `Ice` from endlessly sloshing through solid interiors).
- **Tests** (`tests/pressure.cpp`): Added unit coverage for `Quake` active burrowing depth, `FROST` cryo-implosion & flash-freezing, and `Comet` spawning & tail outgassing.

### 0.19.12

- **Smooth gas motion & tighter gas-giant compression** (`src/Types.hpp`, `src/Gas.cpp`, `src/Simulation.*`, `src/Gravity.cpp`, `src/Thermal.cpp`, `src/main.cpp`):
  - Replaced chunk-level 1-in-4 gas striding (which caused entire 64×64 regions of gas to freeze for several ticks and jump in lockstep) with pre-partitioned 2-parity per-particle interleaving (`visualSeed & 1`) on large gas clouds (`>12k` gas pixels): 50% of every region advances smoothly every tick at 60 FPS with zero lockstep stutter and zero skipped-particle cache misses.
  - Added `isGasGiantGas()` (`Hydrogen`, `Helium`, `Methane`, `Ammonia`, `Nitrogen`) and restricted deep-atmosphere compression (`canCompressGas()` / `shouldDecompressGas()` / `" (compressed)"` tooltip) strictly to gas-giant-forming gases, preventing `Steam` (boiled ocean worlds) or rock vapors (`Sandstone`, etc.) from ever compressing. Raised compression thresholds (`mass >= 22,000`, `rc = min(0.48 * sqrt(m), 0.58 * inner)`, `>= 3` neighbors, `T < 400 + depthFrac * 300`).
- **Two new explosives (`Quake` & `Thermite`)** (`src/Types.hpp`, `src/Palette.hpp`, `src/Simulation.*`, `tests/pressure.cpp`):
  - **QUAKE** (ID 47, crimson-amber): burrowing seismic charge that arms on contact with non-gases or heat, sinks into crust during a 30–40 tick rumbling fuse, and detonates with a massive `+210` pressure shockwave, outward velocity ring, and direct crust ballistic heave.
  - **THERMITE** (ID 48, sparkly rust-orange): high-temperature (`2,650 °C`) incendiary breach that burns downward through rock and metal for 75–105 ticks, spitting `Fire` sparks and leaving white-hot `MoltenIron` puddles behind.
- **Benchmaxx chaos stress-test suite & cross-system optimizations (`--benchmaxx`: `13.65 ms → 10.79 ms`, −21.0%, `73.3 → 92.7 FPS`)** (`tests/benchmark.cpp`, `src/Simulation.cpp`, `src/Flow.cpp`, `src/Gravity.cpp`, `src/PressureGrid.hpp`, `src/Thermal.cpp`, `src/SelfGravity.cpp`):
  - Added `--benchmaxx` with 4 chaos scenes: `Chaos Bombing` (227k particles w/ Quake, Nova, Thermite, Bomb: `26.64 → 18.84 ms`, −29.3%), `GasGiant Bomb` (57k: `10.62 → 8.65 ms`, −18.5%), `Ocean Collision` (44k: `7.71 → 7.18 ms`, −6.9%), and `Thermite Inferno` (38k + Bremsstrahlite: `9.62 → 8.47 ms`, −12.0%).
  - Stopped `applyPressureToMatter()`, `updateNova()`, and `updateQuake()` from dirtying the chunk schedule when chunks are already awake, gated `eraseAt()` discovery pings to non-gas on `<= 50k` worlds, and added O(1) schedule append in `Simulation::spawn()` on `>30k` worlds.
  - Added sqrt-free monotonic `d2` exit comparison and compressed-mantle `SearchMode::Sort` cap in `Flow.cpp`, extended `GravityField::sample()` solo-body 1-`sqrt` fast-path to isolated multi-planet bodies, replaced `std::unordered_map` in `SelfGravity.cpp` `concentrations()` with a zero-allocation `thread_local` flat bin array, added `!anyWave_` fast-return in `PressureGrid::sample()`, and lowered `updatePhases()` 30 Hz cadence threshold to `>25k` particles.
  - `--planetoids-20` steady state improved to `10.18 ms` (`98.2 FPS`) even with smooth 2-parity gas enabled.

### 0.19.11

- **Planetary generator & floating-powder tweaks** (`src/Planetoids.cpp`, `src/Flow.cpp`):
  - Cut generated atmosphere volume by ~50% (thinner envelope `10–22 px` and tapered density `38% → 8%`).
  - Applied a quadratic skew (`40k + 60k * u^2`) to the `40–100k` giant mass tier so the heaviest `70–100k` worlds are proportionally rarer.
  - Updated `canDisplaceInto()` in `src/Flow.cpp` so liquids flow freely underneath less-dense floating powders (such as `Pumice` islands or `Ice` on `Water`, excluding `Clay`) instead of locking into rigid shapes.
- **20-seed `Planetoids` steady-state optimization (−51.2% mean frame time: `22.38 ms → 10.92 ms`, `44.7 → 91.6 FPS`, `max 71.5 → 52.5 ms`)**:
  - Added `--planetoids-20 [seeds] [warmup]` to `tests/benchmark.cpp`.
  - **Powder & chunk sleep (`9.08 ms → 2.77 ms`, −69.5%)** (`src/ChunkGrid.*`, `src/WorldGrid.*`, `src/Density.cpp`, `src/SelfGravity.cpp`, `src/Simulation.*`):
    - Decoupled gas moves/swaps (`ChunkGrid::move`, `ChunkGrid::replace`, `WorldGrid::disturb`) from non-gas chunk sleep so settled rock/liquid chunks sleep underneath moving atmospheres, scheduling only free gas from asleep gas chunks.
    - Fixed `Clay` incorrectly setting `skippedCooling` in `Density.cpp`, skipped futile `tryTangentialSearch` / `materialPotential` calls on high-`stratificationResistance` rock boundaries, removed spurious global `invalidateSearches()` from `WorldGrid::reindex()` and isolated `WorldGrid::translated()`, and fixed spurious 60-tick `wakeField()` loops on tiny gas-mass fluctuations in `SelfGravity.cpp`.
    - Partitioned deeply buried, tile-unchanged settled powders (`settledPowder`) inside awake chunks so they don't burn L3 cache misses every tick on large `>40k` worlds (instantly waking on blasts).
  - **Owners, Sources, Radiation, Phases & Gas** (`src/Gravity.cpp`, `src/Radiation.cpp`, `src/Thermal.cpp`, `src/Gas.cpp`, `src/Simulation.cpp`):
    - Added chunk-level interior skip for isolated planets (`nearby.size() == 1`) in `refreshOwners()` (`2.27 ms → 0.40 ms`, −82.5%).
    - Added `WorldGrid::matterRevision_` and scaled source discovery cadence for `>60k` / `>100k` scenes (`2.02 ms → 0.56 ms`, −72.2%).
    - Added `ChunkGrid::Chunk::hotThermal` tracking with energy-conserving 16-tick cold-chunk emission striding in `emitRadiation()` (`1.99 ms → 0.72 ms`, −63.8%).
    - Added isolated-planet radial gravity / `gridAt` fast-paths in `Gas.cpp` and 2-tick `updatePhases()` cadence on `>50k`-particle worlds (`0.67 ms → 0.36 ms`, −47.0%).

### 0.19.10

- **Formalized planetary diversity distribution table** (`src/Planetoids.cpp`, `tests/planetoids_scenario.cpp`):
  - **Top-level & mass tiers**: Structured with a top-level gas-giant branch (`0%` for now) and five non-gas-giant primary mass tiers (`1–4k`: 10%, `4–10k`: 25%, `10–25k`: 30%, `25–40k`: 15%, `40–100k`: 20%) with tier-scaled atmosphere probabilities (`20%` → `95%`) and moon probabilities (`0%` → `50%`, supporting 1–3 moons on larger worlds). Moons iterate through the same recipe table with a `40%` (`1–4k`) / `60%` (`4–10k`) mass distribution and a hard check ensuring moons never outweigh their primary.
  - **Two-pass atmospheres**: 50% single primary gas / 50% 2–4 primary gases weighted from `Oxygen` (60), `CO2` (30), `Nitrogen` (30), `Hydrogen` (20), and `Helium` (10), followed by a 50% trace-gas pass over non-plasma, non-normally-solid gases (skipping duplicates).
  - **Temperature regimes & equilibrium phase resolution**: 60% standard (`20°C`), 20% iceball (`-225°C` to `-5°C`, from barely frozen water down to solid nitrogen), 10% hot (`45°C–92°C`), and 10% molten (`1350°C–2050°C`), automatically settling particles into their equilibrium phase at spawn.
  - **Terrain, liquids, rock materials & cores**: `Barren`, `TerrestrialDry`, `TerrestrialWet`, and `Ocean` (excluded on `1–4k` worlds); liquids split `80% Water` / `10% Oil` / `10% LiquidAmmonia` (automatically adjusting world temperature to `[-66°C, -42°C]` for ammonia oceans); 5% long-tail random materials for base rock and stripes, 30% random-crap flecks plus a 30% chance of 20%-density `Clay` flecks; cores split `70% None` / `15% Iron & Gold` / `5% Heavy Meteor (Lead/Iridium/Osmium)` / `5% Anar Shellworld` / `5% Random Heavy`.
  - **Additional surface & orbital features**: 10% clay tufa towers (up to 10 px tall, non-ocean), 20% floating `Pumice` islands (ocean only), 5% `Cryolite` and 5% `Calorite` deposits (independent, can co-occur), 20% dramatic clay-supported mountains (non-ocean), and 5% sparse orbiting rock/ice dust rings in the outer gravity radius.
  - Updated `placePlanetoid()` to generate directly from the 0.19.10 recipe table (including moons, temperatures, and orbiting dust rings) and expanded `tests/planetoids_scenario.cpp` to verify all diversity regimes.

### 0.19.9

- **Bremsstrahlite Meltdown stress test & 53.4% overall speedup (`30.28 ms → 14.12 ms`, `33.0 → 70.8 FPS`, max tick `61.0 ms → 22.0 ms`)**:
  - Added `--brems-meltdown [ticks]` to `tests/benchmark.cpp`: collides three ~50k-mass powder bodies (72,939 particles, one seeded with 1% `Bremsstrahlite` flakes) and measures the merged boiling cauldron of powder, lava, rock vapor (~43k gas), and ~75k–93k live photons.
  - **Gas (`10.82 ms → 3.55 ms`, −67%)** (`src/WorldGrid.*`, `src/ChunkGrid.*`, `src/Gas.cpp`, `src/Simulation.*`):
    - Added dedicated `WorldGrid::moveGas()` and `WorldGrid::exchangeGas()` fast-paths (skipping cross-layer `disturb()` and `noteActivity()`), kept `gasCount > 0` chunks awake directly in `ChunkGrid::updateSleep()`, added a fast same-chunk path in `ChunkGrid::move()`, and inlined 1-body radial gravity in `Gas.cpp`.
    - Added periodic 60-tick chunk re-bucketing and chunk-level pure-gas striding (with per-chunk `PressureGrid::chunkHasBlast()` guards and compensated step scaling) for massive gas clouds (`>12k` / `>28k` gas pixels), skipping shuffle, update, and ownership passes on strided calm chunks.
  - **Radiation (`5.92 ms → 2.13 ms`, −64%)** (`src/Radiation.cpp`, `src/ChunkGrid.hpp`, `src/WorldGrid.hpp`):
    - Added a 4096-entry precomputed Planck photon-number quantile LUT and 1024-entry unit-circle table in `emitRadiation()`, direct temperature updates (eliminating redundant `WorldGrid::at()`), and energy-conserving batched emission for huge photon populations (`>25k` / `>50k`).
    - Added `WorldGrid::bucketEmpty()` and empty-chunk vacuum fast-paths, `ChunkGrid::Cursor` / single-chunk `rows[]` bitmask DDA raymarching, opaque material RNG short-circuit, and scaled multi-batch photon stepping for `>25k–70k` live photons.
  - **Thermal, Pressure, Transport, Sources & High-Load Powder/Liquid** (`src/Thermal.cpp`, `src/PressureGrid.*`, `src/Translation.cpp`, `src/SelfGravity.cpp`, `src/Gravity.cpp`, `src/Flow.cpp`, `src/Simulation.cpp`):
    - Removed redundant global `invalidateSearches()` in `updatePhases()` (local `disturb()` already invalidates affected tiles) and skipped redundant interior `markThermalDirty()` calls in `conductHeatScheduled()`.
    - Optimized `PressureGrid::step()` with calm-world skip, 5-tick coarse occupancy refresh during waves, cached 4-neighbor chunk pointers, and per-chunk `stepped`/`maxAbs` tracking; inlined `PressureGrid::sample()`.
    - Let free gas ride rigidly with moving frames in `tryTranslation()` (`transport`: `1.15 ms → 0.005 ms`), excluded free gas from `separate()` 8-neighbor BFS in `SelfGravity.cpp` (eliminating 40+ ms discovery spikes), added solo-body fast-paths in `GravityField::sample()` / `refreshOwners()`, and added high-load (`>30k` awake) throttling for deeply supported powder/liquid grains.

### 0.19.8

- **Fix `Occupied transfer destination` crash during multi-planet pileups** (`src/WorldGrid.cpp`):
  - Updated `WorldGrid::reindex()` to index every actually occupied local chunk (plus a 1-chunk margin) in addition to `rail.range + 128`, and updated `WorldGrid::insert()` / `WorldGrid::move()` to register the particle's bucket on the fly so stretched/ejected material can never become invisible to `WorldGrid::at()`.
  - Added out-of-local-bounds clamping (falling back to the free layer) and defensive nearest-empty-cell relocation inside `WorldGrid::transfer()` so chaotic multi-body merges never abort with `Occupied transfer destination`.
- **12-planet collision bonanza test & multi-body perf** (`tests/collision_bonanza.cpp`, `tests/benchmark.cpp`, `src/Gravity.cpp`, `src/Powder.cpp`, `src/WorldGrid.hpp`):
  - Added a 3-seed `collision-bonanza` unit test (dropping 12 planets via `placePlanetoid()` while actively stepping and merging) and `--collision-bonanza` benchmark.
  - Added a 16k-entry 4×4 coarse multi-body gravity cache in `GravityField::sample()` / `GravityField::potential()`, `d2` early-out in `GravityField::owner()`, `ownLayer`-first lookups in `Powder.cpp`, and finer `8×8` change tiles in `WorldGrid` (+3–4 FPS on the heaviest 54k–76k-particle 12-planet pileups; 43–101 FPS on 7/10 seeds).
- **Planet generator tweak** (`src/Planetoids.cpp`): Excluded `Quartz` from being selected as a planet's main base rock (still available for stripes and flecks).

### 0.19.7

- **Powder coexistence via `stratificationResistance`** (`src/Types.hpp`, `src/Density.cpp`):
  - Raised `stratificationResistance` on consolidated rocks, minerals, ices, soil, and metals so differing-density powders embedded in rock (stripes, flecks, permafrost, veins) coexist stably without separating out, while loose `Sand`/`Iron`/`Slurry`/`Pumice` retain their classic settling behavior.
  - Updated powder-vs-liquid buoyancy checks in `src/Density.cpp` to use only the liquid's `stratificationResistance` so powders still sink/float normally in Water, Oil, and Lava.
- **Plug-and-play planet generation machinery** (`src/Planetoids.cpp`):
  - Refactored `seedPlanetoids()` into modular `PlanetRecipe` + `buildPlanet()` components (`ReliefSpec`, `StripeSpec`, `CoreSpec`, `CrustSpec`, `OceanSpec`, `FleckRule`, and `postFeature` hooks) ready for future planet archetypes.
  - **Randomized symmetry & stripe styles**: Replaced the fixed 3-way relief/stripe symmetry with randomized primary/secondary lobe counts (`1–6`), fold symmetries (`2–6`), and four stripe styles (`Symmetric`, `Asymmetric`, `Patchy` lenticular pockets, and `Layered` strata).
  - **Specialized optional cores (`CoreSpec`)**: Supports `None` (rock reaches the center), `Metallic` (`Iron`/`Gold` plus rarer heavy-meteor `Lead`/`Iridium`/`Osmium` variants), `Single`, and `HollowAnar` (shellworlds with an optional nested cavity core).
  - **Mineral/metal/exotic flecks**: Added 1–3 pixel flecks of varied materials (`Quartz`, `Olivine`, `Iron`, `Carbon`, `Sulfur`, `Obsidian`, `Glass`, `Clay`, `Sand`, `Pumice`, `Gold`, `Gallium`, `Ice`, `Lead`, and rare `Iridium`/`Osmium`/`Bremsstrahlite`) interspersed within rock layers.
  - **Updated mix-pass distribution**: Made `0` mixing passes rarer (~7% vs 20%) and raised the maximum from `4` up to `9` passes.

### 0.19.6

- **Powder collision perf (−60% `tryPowderFallback`, −35% `tryDensitySort`, −24% total awake powder time)** (`src/Simulation.cpp`, `src/Density.cpp`, `src/Powder.cpp`, `src/ChunkGrid.hpp`, `src/WorldGrid.hpp`):
  - Passed precomputed `FieldSample` into `tryDensitySort()` and `tryPowderFallback()` (eliminating duplicate gravity evaluations) and made `singleLayer()` lazy inside `tryDensitySort()`.
  - Added `ChunkGrid::interiorSlice()` so `tryDensitySort()` reads all 8 local neighbors directly from the chunk's L1-cached material/cell arrays before ever falling back to `WorldGrid::at()`, and skips `tryPowderFallback()` / `tryMove()` when a grain has no open neighbor.
  - Added tile-aware buried-powder throttling (`failedSort` cache + adaptive 1-in-4 / 1-in-2 tick refresh for fully buried, supported interior grains while keeping surface, falling, cooling, and air/liquid-adjacent grains at 100% every-tick responsiveness).
  - Added `--powder-collisions` (2-body and 3-body mixed-rock collision stress tests) to `tests/benchmark.cpp`.
- **Ignore free gas for liquid vacancy caches** (`src/WorldGrid.hpp`, `src/WorldGrid.cpp`): Free-gas moves/inserts/removals no longer invalidate liquid `vacancy` / `material` change tiles, preventing moving atmospheres from constantly invalidating liquid surface-flow caches on oceans and gas giant mantles.
- **Fix patchy gas rendering at intermediate zoom** (`src/main.cpp`): Replaced the region-dropping `stride` cap in `drawGasAuras()` (which punched dark holes when visible regions exceeded 1,800) with adaptive region coarsening and wider overlapping aura radii so gas envelopes render smoothly at every zoom level.

### 0.19.5

- **Compressed supercritical gas mantles** (`src/ParticlePool.hpp`, `src/Gas.cpp`, `src/Simulation.cpp`, `src/Flow.cpp`, `src/Density.cpp`, `src/Powder.cpp`, `src/PressureGrid.cpp`, `src/Thermal.cpp`):
  - Added a `compressed` state on gas particles (not directly dispensable; displayed as `"<Gas> (compressed)"` in the hoverover, e.g. `"Hydrogen (compressed)"`).
  - Inside massive gas-dominated bodies (`mass >= 15,000`), deep gas below `~60%` of the atmosphere radius condenses into a dense liquid-behaving supercritical mantle that settles, sorts by density, sleeps when quiet, and detonates incoming `BOMB`/`NOVA` explosives on contact.
  - Heating compressed gas past its depth-dependent boiling point (`650–1050 °C`) or blasting it outside the compression deck immediately decompresses it back into free gas.
- **Gas giant visuals & generation** (`src/WorldPixels.hpp`, `src/ChunkRenderer.hpp`, `src/main.cpp`, `src/Planetoids.cpp`):
  - Compressed gas renders as a dense, opaque, richer-toned fluid with smooth liquid edge-blending and no aura flicker, wrapped in a fluffy glowing outer gas atmosphere.
  - Updated `seedGasGiant()` to generate a pre-stratified compressed mantle (~60% radius) surrounded by a diffuse outer atmosphere, improving Gas Giant simulation performance while preserving 30k–80k total mass.

### 0.19.4

- **Gas giants & gas collapse** (`src/Types.hpp`, `src/ParticlePool.cpp`, `src/SelfGravity.cpp`, `src/Gravity.hpp`):
  - Game-scaled gas pixel mass (`defaultParticleMass`: `0.60–1.10` mass/pixel, e.g. Hydrogen `0.60`, Helium `0.70`, CO2 `1.00`) while keeping low buoyancy densities (`0.01–0.26`) for stratification and gentle gravity pull. This also gives gases proper thermal inertia so hot smoke no longer flash-freezes into dry ice after emitting a single photon.
  - Updated self-gravity collapseability: bodies form when non-gas mass `>= formationMass` (`1,000` default) **or** combined gas + non-gas mass `>= max(5,000, 5 * formationMass)`.
  - Replaced the pure-gas special case with `gasDominated` (`> 75%` gas by mass): gas giants use their full center of mass (so rim debris cannot yank the gravicenter) and place planet labels outside the bulk of their atmosphere (ignoring isolated outer wisps).
- **New `GAS GIANT` scenario** (`src/Planetoids.cpp`, `src/main.cpp`): Added a selectable `GAS GIANT` scenario in the Scenarios menu featuring a randomized 30k–80k-mass Hydrogen/Helium/trace-gas giant with a small solid core and 2–4 orbiting 1k–5k-mass moons.
- **Gas giant performance** (`src/Gas.cpp`, `src/ChunkGrid.hpp`, `src/Radiation.cpp`): Optimized `updateGas()` by eliding no-op identical-material gas swaps, linearizing buoyancy potential differences, alternating deep-interior cardinally-occupied gas updates, and skipping `cardinallyEnclosed()` on pure-gas chunks in `emitRadiation()` (`21.5 ms → 16.9 ms` on an 80k-pixel gas giant + 3 moons).
- **Tuning & settings** (`src/Thermal.cpp`, `src/Gas.cpp`, `src/main.cpp`):
  - Raised the scheduled conduction deadband default to `0.05 °C` (`50 mC`) and exposed it as **Heat min diff** in Settings.
  - Reduced free-space gas Brownian motion from `5×` down to `3×` (matching the outer-gravity-radius level).
  - Raised the default raylib trace log level to `LOG_WARNING`.

### 0.19.3

- **Steady-state Radiation perf** (`src/Radiation.cpp`, `src/ChunkGrid.*`): Rewrote `emitRadiation()` to iterate occupied chunks directly with a 64-bit interior-enclosure bitmask on gas-free chunks (skipping ~95% of buried pixels in ~60 cycles/chunk without touching the particle pool), precompute the ambient `20 °C` emission threshold, and use a single-call uniform RNG sampler.
- **Steady-state Pressure perf** (`src/Simulation.cpp`, `src/WorldGrid.*`): Track per-chunk gas counts and skip `PressureGrid::step()` + `applyPressureToMatter()` completely (`0.000 ms`) when no gas particles and no active pressure chunks exist.
- **Steady-state Conduction perf** (`src/Thermal.cpp`, `src/ChunkGrid.*`, `src/WorldGrid.*`): Added per-chunk `thermalQuiet` tracking and a `1e-3 °C` conduction deadband (preventing micro-degree ambient IR emission ripples from waking entire worlds) so `conductHeatScheduled()` skips thermally uniform chunks, waking them automatically on any temperature write, grid edit, or touching planetoid contact.

### 0.19.2

- **Sources/Merging perf** (`src/SelfGravity.cpp`): Replaced `std::map` bin lookups and `std::unordered_set<ParticleHandle>` membership sets with flat `std::unordered_map<uint32_t, Moment>` (sorted seed keys for exact determinism), contiguous `particles_.slots()` iteration, move semantics on `Moment`, flat `uint8_t` slot bitsets, and fast-skipping gas-only passes when no gas is present.
- **Profiler "Other" perf** (`src/Simulation.cpp`): Sample per-particle `updateMaterial()` timings at 1/16 stride when `P` timings are enabled instead of calling `steady_clock::now()` twice per particle (~16× fewer clock syscalls per tick).
- **Draw + Input perf** (`src/main.cpp`): Switched `drawGasAuras()` and `drawBlackbodyAuras()` to iterate contiguous `particles().slots()`, reuse static containers (zero per-frame heap allocations), use a precomputed base-color table for gas auras instead of calling `grain()` per pixel, and tighten the gas aura quad budget (`3500 → 1800`) with slightly wider spacing.

### 0.19.1

- Add **`CALORITE`** (element 46, Radioactive): a dense ember-crimson radiogenic mineral (the warm counterpart to `CRYOLITE`) that dispenses at `1600 °C`, never melts, and gently self-heats back toward `1600 °C` during conduction — keeping planetary cores molten and sustaining subsurface liquid oceans under icy crusts.
- Move `CRYOLITE` (29) and `CALORITE` (46) into **Radioactive**, reorder **Radioactive** by element number (`BREMS 23`, `PHOTON 24`, `CRYOLITE 29`, `CALORITE 46`), and drop the hardcoded `24` from the photon hoverover readout.
- Fix gravity-repelled `ANAR` rising through gas atmospheres (`src/Density.cpp` now evaluates gas neighbors in the moving particle's own gravity potential).
- Fix octagonal liquid faceting on hollow `ANAR` shellworlds (`src/Simulation.cpp`): oppositely-gravitating adjacent matter (`Anar` pushing outward against a `Basalt` shell) now provides mutual support (`blockedTicks = MaxDelay`), allowing support to propagate into surface oceans so tangential liquid flow circularizes them cleanly.
- Add a hollow `ANAR`+`BASALT` shellworld circularization test to `tests/liquid_shape.cpp`, an `ANAR`-through-`STEAM` test to `tests/materials.cpp`, and a `CALORITE` self-heating/ice-melting test to `tests/thermal.cpp`.

### 0.19.0

- Add a gaseous phase variant (`Gaseous*`) for every liquid/meltable element with realistic boiling points, preserving rock provenance across `Lava ↔ GaseousRock`.
- Add liquid and solid phase variants (`Liquid*`, `Solid*`, `Dry Ice`) for all main character gases (`Oxygen`, `Nitrogen`, `Hydrogen`, `CO2`, `Helium`, `Ammonia`, `Methane`, `Chlorine`) using realistic melting/boiling points, densities, and thermal properties.
- Add four new base elements:
  - **`AMMONIA`** (42, Gases — deep blue-purple)
  - **`METHANE`** (43, Gases — desaturated orange)
  - **`CHLORINE`** (44, Gases — heavy green gas)
  - **`GALLIUM`** (45, Powders — silver-green with rare bright green sparkles, melts at `29.8 °C`)
- Add a **`GASEOUS`** checkbox beside **`FROZEN`** and **`MOLTEN`** in the dispense strip (mutually exclusive: 0 or 1 active at a time), and make all three checkboxes work cleanly across powders, liquids, and gases.
- Expand `tests/phase_changes.cpp` and `tests/tool_editor.cpp` with full 3-phase round-trip and checkbox tests.

## 0.18 Pressure and explosions

### 0.18.9

- Add **`NOVA`** (element 41, Explosives): a shimmering indigo-violet two-stage explosive that arms on contact with non-gases (or heat ≥ 400 °C), chain-arming neighboring `NOVA` pixels.
  - **Stage 1 (Implosion):** Pinches down over ~45 ticks with intense negative pressure and inward suction while brightening toward cyan-white.
  - **Stage 2 (Plasma Rebound):** Rebounds into a massive positive shockwave, heating nearby terrain, erupting in purple `PLASMA` and hot `FIRE`, and releasing a visible flash of blue-violet photons.
- Add `NOVA` calm/implosion/rebound/photon tests to `tests/pressure.cpp`.

### 0.18.8

- Fix two blast-coasting bugs in `src/Simulation.cpp` that could leave water stuck in steep shapes with horizontal flow disabled after bombing a shallow sea:
  1. Stopped `applyPressureToMatter()` from zeroing `blockedTicks` on immovable bedrock pixels (only actual movement clears `blockedTicks`).
  2. Fixed an infinite coasting loop in `updateMaterial()` where gravity inside the coasting block continuously pumped `vx/vy` back above the early-return threshold after hitting rock/water, preventing particles from ever handing off back to normal `blockedTicks` and `tryTangentialSearch()` surface flow.
- Add a 10-seed shallow-sea bombing regression test in `tests/pressure.cpp` verifying zero Water pixels remain permanently stuck with `blockedTicks == 0`.

### 0.18.7

- Fix a schedule-compaction corruption bug in `Simulation::step()` (`tickCount_ % 120 == 0`): `scheduledChunks_` had been shuffled out of order before compacting `scheduled_` in-place, causing later chunks to overwrite earlier chunks' handles (leaving entire awake chunks of gas, water, or soil frozen until a chunk sleep transition rebuilt `scheduled_`, while duplicating other chunks). Compaction now writes into a separate buffer before swapping.
- Add a deterministic multi-seed regression test in `tests/pressure.cpp` covering erasure/bombing across `tickCount % 120 == 0` with multiple awake chunks.

### 0.18.6

- Allow liquids (`src/Flow.cpp`) and powders (`src/Powder.cpp`) to displace gas pixels during lateral surface flow and slope repose instead of treating gas as a solid obstacle — fixing unnatural vertical water shelves next to steam clouds and craters.
- Mark the particle schedule dirty when `updateSources()` reindexes or transfers particles between grids (`src/SelfGravity.cpp`), and mark `PLASMA` as animated in `ChunkRenderer.hpp`.
- Add a 120-tick ocean-bomb gas-freeze check (`sleepingGas == 0` and no open-air gas stuck for 12+ ticks) and a water-under-steam leveling test to `tests/pressure.cpp`.

### 0.18.5

- Make pressure-to-matter coupling smooth and flowy: lowered the coupling onset threshold (`|v| ≥ 0.55`, `|p| ≥ 16`) with a continuous ramp from zero, and switched blasted/wind-pushed powders and liquids to smooth ballistic momentum coasting (`p.vx, p.vy` with gravity curvature and gentle drag) instead of abrupt per-tick jumps and stops.
- Keep chunks containing active gas (`src/Gas.cpp`) or coasting powders/liquids (`src/Simulation.cpp`) awake so steam, fire, plasma, and airborne ejecta never freeze in mid-air waiting for a neighboring chunk event.
- Add smooth-coasting and ocean-bomb sleeping-gas checks to `tests/pressure.cpp`.

### 0.18.4

- Separate indestructible walls (`Adamantite` / `Grail`) from movable powders and liquids in `PressureGrid` so pressure injected by `PRESS +` / `PRESS -` / `WIND` or explosives survives inside non-solid terrain (with attenuation) instead of being zeroed out, enabling subsurface pressure gradients and stronger outward cratering.
- Fix a chunk-waking bug in `applyPressureToMatter()` and `detonateBomb()` where `WorldGrid::disturb(..., owner)` excluded the particle's own layer, which could leave blasted soil or gas asleep in mid-air until another event woke the chunk.
- Boost `BOMB` blast strength, direct heat release to nearby terrain, and `FIRE` yield (~60% of detonating pixels), and move `BOMB` into a new **Explosives** palette category underneath **Gases**.
- Add airless-world bombing (heating, ejecta, and fallback with zero stuck-in-air soil) and subsurface `+PRESS` blast tests to `tests/pressure.cpp`.

### 0.18.3

- Couple strong pressure/airflow blasts to powders and liquids (`applyPressureToMatter()`), waking impacted chunks and launching exposed surface matter into craters and ejecta while keeping calm scenes at zero cost. Added an adjustable **Pressure coupling** (`0–500%`, default `100%`) slider in Settings.
- Add **`BOMB`** (element 39, Powders): a whitish-yellow explosive powder that detonates on contact with non-gases (and chain-detonates neighboring Bomb pixels), releasing a strong pressure wave and a burst of hot Fire.
- Add **`PLASMA`** (element 40, Gases): a bright purple high-energy gas that forms when `FIRE` exceeds `7000 °C` and vanishes cleanly when its noisy countdown expires.
- Increase `FIRE`'s specific heat (`1.2 → 35.0`) and conductivity (`0.08 → 0.45`) so fire packs real thermal mass and heats/boils/melts adjacent matter.
- Add pressure-to-matter coupling, Bomb detonation, Plasma lifecycle, and Fire heat-capacity checks to `tests/pressure.cpp`.

### 0.18.2

- Exclude gases from grid-contact impact heating (`src/Thermal.cpp`) and from solid-body contact edge counting (`src/SelfGravity.cpp`), and let non-gas moving bodies displace gas cleanly (`src/Translation.cpp`). Fast meteors no longer superheat an entire inner-radius swathe of atmosphere, and slower impactors retain their velocity through thick atmospheres to release full impact heat on solid contact.
- Boost gas Brownian motion outside inner gravity radii (`3×`, up to 3-cell glides) to combat atmospheric shell banding, and further outside all gravity radii (`5×`, up to 4-cell glides) for rapid dispersal in open space.
- Add atmosphere-impact and free-space dispersal regression tests to `tests/gases.cpp`.

### 0.18.1

- Show the hovered coarse cell's pressure (`P`) and airflow speed (`|v|`) in the top-right hover readout while in Pressure view (`2`).
- Add **`PRESS +`**, **`PRESS -`**, and **`WIND`** tools to the **Tools** palette for injecting positive pressure, negative pressure (suction), and directional airflow velocity by dragging (also usable while paused).

### 0.18.0

- Add a sparse 8×8-cell coarse pressure and velocity grid (`src/PressureGrid.*`), aligned to 64×64 world chunks so empty vacuum chunks allocate zero storage and cost zero CPU.
- Implement vacuum-native pressure wave propagation: waves persist and travel through gas, reflect off solid/liquid walls, and vent cleanly into open vacuum (auto-releasing quiet chunks).
- Couple coarse airflow velocity `(vx, vy)` to gas particle motion and inject positive pressure pulses when liquids boil into gas (Water → Steam) to drive rising plumes.
- Add **Pressure view** (hotkey `2`) showing positive/negative pressure heatmaps and airflow vectors, plus a **Pressure** row in the `P` frame timings panel and unit tests in `tests/pressure.cpp`.

## 0.17 Gases

### 0.17.3

- Anchor natural gravicenter positions to their non-gas core when solid/liquid matter is present, and retain existing gas-heavy light bodies when their core + inner-radius gas stays above `formationMass` — eliminating core jitter and spurious disappearing/renaming after boiling ocean worlds.
- Add an O(1) lateral crowding-gradient push and tangential streaming persistence in `src/Gas.cpp` so localized gas blobs wrap rapidly around large planets.
- Rework gas rendering into translucent low-opacity core pixels paired with density-weighted, color-averaged radial auras (rendering purely as smooth translucent auras when zoomed out).
- Add core-stability and 25k-planet lateral wrap-around tests to `tests/gases.cpp`.

### 0.17.2

- Switch gas Brownian motion to a 64-direction isotropic unit-circle table with overdamped inertia and gentler `sqrt`-scaled inward gravity, eliminating octagonal/square atmosphere faceting, letting dropped gas drift down like a cloud, and giving taller, airier atmospheres even on heavy worlds.
- Add 2–3 cell multi-step diffusion through gas neighbors (never tunneling through solids or liquids) and stronger diffusive mixing so new gases (like Nitrogen into Oxygen) intermix and circularize smoothly.
- Allow solid/liquid surfaces covered by gas atmospheres to emit blackbody radiation normally (photons still interact with gas transmission/scattering/absorption afterward).
- Add atmosphere packing density, gas-gas diffusion, and emission-through-atmosphere checks to `tests/gases.cpp`.

### 0.17.1

- Keep hot ordinary gases (such as Steam) gravitationally bound instead of giving them vacuum antigravity, preventing boiled steam from forming an artificial ring outside the inner gravity radius.
- Add tangential flow and livelier diffusion when gases are crowded so large gas clouds (like Oxygen) circularize smoothly into atmospheres instead of clumping like jello.
- Make gas-gas density stratification probabilistic (~8–22% swap chance plus gentle diffusive mixing) for softer, blurrier atmospheric layers.
- Make Steam more blueish, anchor planet labels to the non-gas silhouette (falling back to gas only for pure-gas bodies), and unconditionally count gas inside a body's inner gravity radius onto its mass.

### 0.17.0

- Add a **Gases** palette category below Liquids with **Steam**, **Oxygen**, **Nitrogen**, **Hydrogen**, **CO2**, **Helium**, **Fire**, and **Smoke**, plus **Soot** powder.
- Add O(1) buoyant, diffusive, stratifying gas simulation (`src/Gas.cpp`) with thermal lift for hot gases, free sinking of powders and liquids through gases, and soft radial blur auras in Normal view.
- Add Water boiling at 100 °C into Steam (and Steam condensing back to Water below 100 °C, conserving mass).
- Give Fire a noisy per-pixel countdown that shifts its color from yellow → orange → red before turning into Smoke; give Smoke a noisy countdown that decays into 95% CO2 and 5% Soot.
- Add a **Gas** category to the `P` frame timings breakdown.

## 0.16 UI and performance

### 0.16.5

- Speed up radiation, heat conduction, and phase changes with zero behavioral changes:
  - Remove the per-tick `photonCells_` `unordered_multimap` rebuild (which freed and reallocated up to 100k heap nodes every tick solely for hover/erase queries), and cull buried particles via `ChunkGrid::cardinallyEnclosed` before `sqrt` / RNG draws in `emitRadiation`.
  - Read right/down neighbors directly from chunk cells in `conductHeatScheduled` instead of calling `WorldGrid::at` for every interior interface.
  - Skip `updatePhases` completely when `thermalRevision_` is unchanged and no lava exists, and scan `ParticlePool::slots()` linearly with a precomputed `ThermalProperties` lookup table when active.
  - Add `--radiation-stress` (100k-particle half-9,500 °C planetoid) to `planetoid-bench` / `planetoid-profile`.

### 0.16.4

- Cut Planetoids scenario startup tick times by ~31–34% (e.g., 12.0 → 8.2 ms on a 50k-particle world) with zero behavioral changes:
  - Randomize active particle updates by shuffling chunk order and shuffling particles within each chunk, eliminating cross-planet L1/L2 cache thrashing while keeping scan-order bias zero.
  - Track `ChunkGrid::occupiedCount()` so empty free-layer chunks waiting for release are skipped immediately, check the particle's own layer first for the cell below, and check `uniformNeighborhood` before `singleLayer`.
  - Inline the single-source exclusive gravity fast path in `radialSample` and `potentialAt`.

### 0.16.3

- Speed up post-impact mixed powder/liquid craters and multi-planet scenes:
  - Compute `exclusiveRadius` and a per-grid `nearby` overlapping-sources list individually per body, so one merging meteor no longer disables fast single-source gravity probes across all distant planets.
  - Pre-filter density-sorting neighbors and powder slope checks via L1-resident chunk materials (`ChunkGrid::materialAt`), eliminate a redundant 8-neighbor scan in `tryDensitySort`, skip guaranteed-noop powder-cover `Sort` searches on molten liquid droplets surrounded by powder, and switch `Powder.cpp` height probes to scalar `materialPotential`.
  - Add `--impact-mixed` to `planetoid-bench` / `planetoid-profile`.

### 0.16.2

- Replace `std::shuffle(..., rng_)` in the per-tick particle update pass with a faster SplitMix64 Fisher-Yates shuffle, cutting shuffle overhead by ~8× on large scenes while preserving deterministic seeds.
- Document deferred tradeoff-based performance and liquid-settling ideas in `PERF_IDEAS.md`.

### 0.16.1

- Speed up liquid simulation, density sorting, and gravity probes with zero behavioral changes (19–40% faster across impact-melt, deep-ocean, liquid-spiral, and mixed-liquid benchmarks):
  - Inline hot `ParticlePool::get`, `ChunkGrid::at` / `inBounds` / `materialAt`, and `GravityGrid::at` lookups, and store chunk cell handles inline instead of behind an extra heap indirection.
  - Add a scalar `GravityField::potential` path with squared-distance range culling before `sqrt`, and hoist single-source gravity potential inside tangential liquid searches.
  - Add single-layer chunk fast paths (`WorldGrid::singleLayer` and `ChunkGrid::uniformNeighborhood`) so pure-material neighborhoods skip density sorting and liquid tangential searches read L1-resident chunk materials directly.
  - Avoid unnecessary stack zero-initialization and full-array copies in `tryTangentialSearch`, and add `--liquid-scenarios` to `planetoid-bench` / `planetoid-profile`.

### 0.16.0

- Shrink palette element boxes (88 × 20 with compact text) and lay them out in 2 column-major rows (top-left, bottom-left, next column…) so many more elements are visible without scrolling.
- Rename the Radiation category to Radioactive and move it above Special.
- Add arrow-key camera panning.
- Add a toggleable thin white world border (enabled by default), toggled with `E` or the Border switch in Settings.
- Change the Settings hotkey from `D` to `S`, and move Planetoids to the first entry in the Scenarios list.

## 0.15 Impact Heating and Meteors

### 0.15.4

- Allow the METEORS tool to launch from anywhere in the world, fix quick swipes or edge-adjacent drags sometimes failing to launch, and clamp canvas-edge starts into the world.
- Space meteors further apart (150 cells) and fan outer meteors slightly outward so mutual gravity tends to pull showers back toward parallel motion rather than immediate mutual capture.
- Raise the minimum meteor launch speed from 0.25 to 0.5 cells per tick (0.5–3 range) and name meteors with random letters (e.g., Meteor A, Meteor Q) instead of sequential numbers.

### 0.15.3

- Give meteors irregular, elongated outlines while retaining their approximate mass, and soften iridium and glass sparkles.
- Add cryolite, a rare blue-white meteor fleck and powder that stays at absolute zero and steadily draws heat from neighboring matter.

### 0.15.2

- Keep gravicenters with their surviving mass after high-speed impacts, retire centers whose matter has transferred into another body, and prevent isolated dense dust grains from linking a dispersed cloud into a false source.
- Reduce typical meteor mass to roughly 1,000–2,000, retaining occasional larger examples and respecting the configured formation threshold.

### 0.15.1 (a special treat for chat!)

- Add a configurable METEORS tool: swipe near the world edge to launch a spaced shower of small self-gravitating bodies at 0.25–3 cells per tick. Fast bodies sweep each intervening cell for collisions.
- Add heavy iridium, osmium and lead powders, with animated metallic sparkles, plus sulfur flecks for future reactions. Each has a molten state.
- Preserve swipe direction when Push reaches its speed limit.

### 0.15.0

- Heat contacting particles on distinct planetoid grids immediately, with continued heating while their relative motion presses them together. Heat scales with the square of the closing speed and can be tuned or disabled in settings.
- Apply resulting phase changes in the same tick; loose particles and grains on the same grid do not produce impact heat.

## 0.14 Blackbody radiation

### 0.14.15

- Render blackbody auras using a shared radial texture and cache the quantized glow colors used for hot particles, reducing per-frame rendering work.

### 0.14.14

- Show a photon pixel's energy as its equivalent temperature increase for one standard water pixel in the hover readout.
- Assign PHOTON the reserved element number 24 and allow fractional photon wavelengths down to 0.001 nm in its editor.

### 0.14.13

- Reach the former maximum glow size and brightness at 5,000°C, with a larger and brighter bloom above that temperature.

### 0.14.12

- Add a normal-view incandescent glow beginning at 525°C, with temperature-based red-to-white color and a brighter, larger aura for hotter matter.
- Group nearby hot pixels for rendering and cache quantized surface colors to limit rendering cost.

### 0.14.11

- Prevent material and photon dispensing when the viewport is wider than 5,000 world cells; tools and erasing still work.
- Give bremsstrahlite a per-grain countdown of 100–300 successful emissions (including blackbody), after which it becomes inert and gray-green.
- Reduce its default bundle to one packet, with eight times the configured amount for UV.

### 0.14.10

- Preserve each particle's mass across melting and freezing, while keeping the current material density for buoyancy. Use conserved mass for gravity, conduction and radiation heat capacity.
- Correct the doubled orbital velocity inherited by particles released from moving planetoid grids, including while the source remains intact.
- Add a heated olivine moon reproduction with radiation on and off, plus phase-mass, thermal-energy and released-velocity checks.

### 0.14.9

- Move BREMS into the Radiation category alongside PHOTON. Set its default bundle to five packets and use four times that setting for UV emissions.
- Show wavelengths below 1 nm in picometers with a red hover readout.

### 0.14.8

- Sample bremsstrahlite wavelengths uniformly in log wavelength and reduce its default bundle to 10 packets.

### 0.14.7

- Limit bremsstrahlite emissions to wavelengths of 0.005 nm or longer, while continuing to sample uniformly in frequency.

### 0.14.6

- Let unabsorbed photon energy continue through matter when a cell reaches the temperature ceiling, preventing repeated reversals and trapping in liquids.
- Account for the temperature change actually representable by each particle when deducting absorbed energy.

### 0.14.5

- Raise default radiation sigma to 250,000; format large settings with commas and show packet energy in ordinary units.
- Prioritize high-frequency photon trails and distinguish UV, X-ray, and gamma photons with bright colored glows.
- Add light-green bremsstrahlite powder, which emits independently of temperature on a random 40–120 tick schedule; shift-click its palette tile to configure packet count.

### 0.14.4

- Raise the global limit on simulated photon pixels from 50,000 to 100,000. Each pixel can represent a bundle of many photons.
- Scale packets per pixel with the square root of absolute temperature, calibrated to the prior settings at 1500°C; preserve expected heat flux and wavelength distribution.

### 0.14.3

- Add a SET TEMP brush with a shift-click numeric editor, including while paused.
- Add a shift-click photon editor for wavelength and photons per packet; painted photons can use infrared wavelengths up to 100,000 nm.
- Add statistical checks of the blackbody photon spectrum and average emitted energy, including the low-energy limit.

### 0.14.2

- Increase default radiation strength, average packet energy, and the photon energy constant by 1,000×. The expected packet count stays the same while each packet transfers more heat.
- Rotate emission order to avoid favoring one side of a body when the 50,000-packet budget is full, and clarify photon bundle and overlap counts on hover.
- Test radiative heating between bodies and the relationship between emission rate and packet energy.
- Reduce photon rendering work at distant zooms and high packet counts, while continuing to simulate every packet.

### 0.14.1

- Let photon packets overlap and pass through each other; show bundle weight and packet count on hover.
- Add glowing photon auras and 120-tick trails in temperature view; halve default photon speed.
- Increase default packet frequency tenfold without increasing expected heat loss, with a Packet energy control for tuning. Adjust the photon energy unit so the represented bundle counts remain convenient.

### 0.14.0

- Add a global photon layer, a Radiation palette, wavelength colors, straight-line motion and interactions with matter, including absorption, scattering and transmission.
- Add toggleable blackbody emission with a configurable Stefan–Boltzmann strength, photon speed and brush wavelength; photon packets preserve the sampled spectrum while carrying adjustable energy.
- Show infrared in temperature view and optionally elsewhere, and profile radiation separately.

## 0.13 Temperature

### 0.13.7

- Start with the randomized Planetoids scenario.


### 0.13.6

- Keep phase-change and changing-source wakeups local to affected chunks and gravity fields. Distant planets can stay asleep while one planet melts or refreezes.
- Let palette-category clicks close the Scenarios strip and select the category. Prevent pointer input passing through the timing panel and move the hover readout below it.
- Add a regression for a distant sleeping planet during melting and source-strength changes, plus field expansion reaching that planet.

### 0.13.5

- Expand the P timing panel with exclusive frame totals for powder, liquid, debris, heat, phase changes, N-body gravity, sources, transport, ownership, scheduling and other work.
- Collect detailed per-particle timings only while the timing panel is open.

### 0.13.4

- Profile heat conduction and phase changes separately, and add a mixed-material melting and freezing benchmark.
- Add a Heat interval setting, default five ticks. Chunks process different ticks and transfer the equivalent of the interval in heat.
- Cache material-pair conductivity coefficients and skip unchanged temperature updates. In a local 12,853-particle profile, mean conduction fell from 0.58–0.75 ms/tick to 0.07–0.08 ms/tick across melting and cooling windows.

### 0.13.3

- Heat and cool while paused at the same time-based rate, and increase maximum brush diameter to 100.
- Give −100 to 200 °C more of the continuous temperature spectrum and add a temperature legend.
- Assign negative internal IDs to generic phase variants and add persistent Frozen and Molten palette selectors.

### 0.13.2

- Add ice, carbon, glass, obsidian, lava and distinct molten or frozen material states, with temperature-driven transitions and material-specific update logic.
- Lava remembers its source rock and becomes obsidian after rapid cooling. Phase changes preserve particles and wake their chunks.
- Replace the conductivity percentage and separate time multiplier with one direct coefficient, defaulting to 0.05. Add equation comments to thermal and gravity code.

### 0.13.1

- Place HEAT and COOL first in Tools and halve their temperature change per tick.
- Add temperature view on 6, with a logarithmic color scale from violet at absolute zero through red to magenta at the upper limit.

### 0.13.0

- Add per-particle temperatures between −273.15 °C and 9726.85 °C, displayed in the hover readout.
- Add HEAT and COOL brushes and a conductivity scale in settings.
- Conduct heat between touching particles using material conductivity, density and specific heat. Add thermal conservation and boundary tests.

## 0.12 Quality of Life

### 0.12.1

- Enable planet name labels and random names by default. Restore to defaults enables both settings.

### 0.12.0

- Show the material and coordinates under the cursor.
- Brush size now represents diameter, with a cell-aligned preview. Added square and sparse brushes, selectable with B or the sidebar.
- Shift-right-click removes connected particles of the same material using four-way connectivity.

## 0.11 The Liveliness Update

### 0.11.9

- Correct quartz glint color, exchange sand and sandstone colors, and enlarge planetoid labels.
- Add a Planetoid placement tool and an inspectable kill list recording merged bodies and configured orbital relationships.

### 0.11.8

- Continue natural-grid transport through contacts with mobile debris, while retaining stops for pinned solids and world boundaries.
- Link contacting natural bodies with a narrower interface to start consolidation sooner.
- Set both natural bodies' velocities for a clockwise orbit around a stationary center of mass.

- Prevent surface droplets from repeatedly climbing toward a distant opening and draining back. A level or uphill first step now requires a clear downhill continuation. On Planetoids seed 1, scheduled grains fell from 45,818 to 1,096 at tick 840 and mean settled simulation time fell from 12.42 to 0.77 ms/tick.

- Skip distant field and ownership checks in isolated regions, skip redundant sorting inside equal-density rock and speed up connectivity checks for dense bodies.
- Allow a seed after `--planetoids` in both benchmark programs. On seed 1 in a local Release build, mean simulation time fell from 27.97 to 14.27 ms/tick at startup and from 24.00 to 12.42 ms/tick after settling. Settled p95 fell from 32.78 to 18.98 ms/tick. These timings exclude rendering.

- Remove the fixed grid fallback from Planetoids. Crowded systems can expand their random layout and camera framing.

- Generate island worlds with exposed peaks (15%) and fully submerged ocean worlds (10%). Deep oceans surround a small rocky core and keep a continuous water surface through the initial Mix passes.

### 0.11.7

- Move gravity mass labels to the left of each center.
- Add optional random names built from weighted syllables. Manual names survive toggling and the largest contributor passes its name on at merger.
- Replace mirrored clouds with seamless, repeating pixel clouds.
- Give each generated planet a 10% chance of a deep ocean around a rocky core.

### 0.11.6

- Allow occasional planets around 50,000 mass and roll a 20% moon chance independently for each planet.
- Apply zero to four random Mix passes to each generated body to soften the edges of rock seams.
- Toggle natural planet and moon names with N or Names in settings. Labels start hidden.

### 0.11.5

- Scatter planets across the starting view with minimum spacing and room for the moon’s orbit.
- Give the drifting clouds crisp pixel edges and six opacity levels.

### 0.11.4

- Added drifting violet and blue clouds to the Stars setting, increased star density and gave one in four stars a four-point glint.
- Spread ten planets across a wider area with varied sizes, mountainous coastlines, ocean basins, uneven soil, folded rock seams and occasional small metal cores. Pumice remains available in the palette only.
- Half of generated systems get a rocky moon in a clockwise orbit. The parent and moon share the orbital motion. Added checks for spacing and circular velocity across several seeds.
- Made the scenario strip scrollable in narrow windows.

### 0.11.3

- Added a Scenarios drawer with Accretion, Orbit, Flyby, Sand + Water, Four Materials and randomized Planetoids scenes. Each generated system prints its seed for replay; scenario hotkeys were removed.
- Replaced the long sidebar hint list with a hoverable Controls reference.
- Added tests for deterministic generation, body separation, material variety and mass accounting.
- Added a fixed-seed ten-body scenario to the profiling executable.

### 0.11.2

- Added Gold, Olivine, Basalt, Granite, Sandstone, Pumice, Quartz, Anar and Soil as powder materials with stable IDs 9–17.
- Anar responds opposite to gravity with positive density. Pumice rises through water according to its lower density.
- Added tests for Anar's field response and submerged pumice buoyancy.

### 0.11.1

- Added bounded deterministic lateral wandering for unbound particles using changing offsets rather than accumulated acceleration.
- Chunks count distinct active handles and can keep sparse local motion scheduled while restricting conservative neighbor wakeups.
- Water and oil accents animate on a slow visual clock, including cached tiles, without advancing physics.

### 0.11.0

- Changed the normal-view background to deep navy and added zoom-independent parallax stars with occasional four-point glints. Stars are enabled by default and can be toggled in **D**.
- Added subtle water and oil accent animation while preserving pixel alpha and liquid edge blending.
- Added pixel-rendering checks for liquid animation and unchanged simulation revision.

## 0.10 The Orbital Mechanics Update

### 0.10.5

- Double the outer orbital radius to four times the inner radius. Gravity tapers across the final 10% of the outer radius.

### 0.10.4

- Draw fading paths in gravity view and add a Gravity trails toggle to settings. The history spans 7,200 simulation ticks.
- Give each sand grain a settling interval in water so neighboring liquid pixels cannot repeatedly accelerate the same grain in one tick.

### 0.10.3

- Continue orbital acceleration smoothly across the inner circle using the same pair radius for both bodies. Add a low-speed reversal test in the moon demo.

- Shift-click a natural center to rename it, pick a color, inspect material masses, edit velocity or set a clockwise orbit. Merged bodies inherit the largest contributor's name and color.
- Show GRAIL mass in gravity view and suppress lighter candidates inside a GRAIL's inner circle.

### 0.10.2

- Free grains inherit launch velocity, coast across empty space and respond to orbital gravity until capture. Bound grains use the existing material rules.

### 0.10.1

- Add STOP and persistent PUSH and gravity brush motion. Press O for a water planet with a clay moon and 1 for both gravity circles.

### 0.10.0

- Integrate orbital motion with two half kicks per tick and fractional positions. Use inverse-square acceleration in the outer zone and the existing close approach and contact rules inside.

## 0.9: The Planetoid Update

### 0.09.8

- Add PUSH to Tools. Drag from a natural center to push its grid. Brush size controls the impulse.
- Let natural bodies coast after PUSH, PGRV and NGRV. Combine remaining tool velocities by mass at merger.
- Let clear powder rows continue moving during partial planet contact. Blend particle gravity and potential across 24 ticks at merger.

### 0.09.7

- Add a Merge radius slider for centers in sustained contact. It ranges from 1% to 200% of the combined material's estimated radius and defaults to 100%.

- Keep unobstructed material moving faster during sustained contact between two self-gravitating bodies. Water starts spreading earlier in the sand and water demo.

### 0.09.6

- Apply the same formation rule to previously bound fragments that split off inside a larger body's field.

- Replace the unreliable Nearby formation slider with a deterministic rule: a fresh candidate lighter than an established host cannot form a gravicenter inside that host's gravity radius.
- Speed up consolidation once three or more gravicenters are already in sustained contact, with a wider convergence tolerance to avoid stuck fragments.
- Add regression coverage for small deposits inside massive hosts.

### 0.09.5

- Extended Nearby formation to cover deposits halfway into the visible gravity field. Slider edits no longer trigger extra discovery or wake sleeping chunks.
- Replaced exclusive pairs with groups of centers in sustained physical contact. Embedded centers now converge together and tolerate small changes in contact width.
- Added regression tests for half-range deposits, slider changes on sleeping planets and a six-center clay merger.

### 0.09.4

- Raise the formation threshold for fresh deposits near larger planets. Adjust **Nearby formation** in settings or set it to zero to disable.
- Let unobstructed liquid rows continue around first contact until the grid handoff. Pinned obstacles still stop bulk movement.
- Added a clay accretion benchmark, tests for clumps and rings, and checks for water compression and spread through impact in S.

### 0.09.3

- Restore the full pull on material when grid travel is blocked. Stop contact partners from driving each other’s grids during the handoff, so water can continue flowing before the centers merge.
- Vary the direction of unsupported liquid drops during collapse to reduce the temporary eight-pointed pattern.
- Test the early water shape and track water movement through contact in the S demo.

### 0.09.2

- Keep material in its own natural core while gravity fields overlap. Subtract shared acceleration from local movement and potential comparisons to reduce distortion during free fall.
- Smooth normal-zoom motion using the grid’s fractional drift for drawing. Simulation cells retain integer coordinates.
- Test the S demo for a filled water core, gradual tidal stretching, stable ownership and smooth approach before merger.

### 0.09.1

- Natural centers track their material across grid changes. Gravity strength adjusts gradually, and unsupported centers follow surviving fragments or disappear.
- Require sustained material contact and convergence before combining established centers. Added controls for response time, center correction, contact width and merger delay.
- Skip redundant work inside packed material and reuse failed liquid searches until relevant conditions change.
- Limit catch-up ticks to keep the viewer responsive. P shows time per tick as well as total frame simulation time.
- Added persistence and cache tests, water and oil benchmarks, a layered two-planet scene and separate timings for gravity, transport, scheduling and searches.

### 0.09.0

- Added material-generated gravity to startup and cleared worlds. Press S for the sand and water merger demo. R, M and F retain their original GRAIL scenarios.
- Added mass-weighted centers, integer grid drift, splitting and merging. Adamantite stays fixed and contributes no gravity.
- Added formation mass, radius cap and drift controls to settings and mass labels in gravity view.
- Added self-gravity tests and expanded 0.08 coverage with repeated rail replacement, source deletion, overlapping moving grids, mass edits, pinned walls and occupancy checks across layers.

## 0.8: The Gravity Grid Update

### 0.08.6

- Cached visible chunk textures at normal zoom. Moving a planet reuses unchanged textures, including sleeping chunks. The overview keeps the downsampled viewport renderer.
- Added colored local boundaries to chunk view alongside the white universal grid.
- Added a headless travel benchmark for settled disks of up to about one million grains and tests for texture reuse and invalidation.

### 0.08.5

- Made sleep independent per grid. Settled chunks can stay asleep through integer translation and rail speed edits.
- Wake nearby chunks for relative field motion, gravity tools and material edits. Isolated rim dust can move without waking the core.

### 0.08.4

- Added row occupancy masks for contact detection across misaligned grids. Blocked rigid rows can stay behind while the rest of the planet moves.
- Preserved fractional pickup at the rim, packed boundary checks and world positions during ownership changes. Added regression coverage for adjacent blocked rows.

### 0.08.3

- Moved captured particles into sparse chunks owned by each gravity grid. Free particles and Adamantite stay in universal chunks.
- Added a shared world lookup for brushes, material interactions and collisions. An unobstructed planet can translate by changing its integer origin.

### 0.08.2

- Changed the GRAIL mass scale to water-pixel units. One previous mass unit equals 2,500 water pixels. Existing demo strengths and ranges are unchanged.
- Reduced gaps at packed boundaries between moving and stationary grids. Added slow-pass tests in water and sand at −0.040 cells per tick.
- Added a blue glow to GRAIL and softened the water palette.

### 0.08.1

- Gradually couple dust to moving grids across the outer 35% of each sphere of influence. Inner grains continue moving in lockstep.
- Added electric-blue GRAIL pixels under Special and used them for the demo centers. Shift-click to edit mass and X/Y velocity. Mass affects both strength and range.
- Added coverage for gradual capture, solid anchors, editing, removal and single-pixel placement. Chunk view continues to show universal storage.

### 0.08.0

- Added integer-aligned moving gravity grids with overlapping forces, free dust, capture and transfers. Adamantite remains fixed to the world.
- Added the two-ring flyby on `F`. The centers follow opposite rails and pass 64 cells apart.
- Added gravity view on `1` with force arrows, centers, ranges and rail paths. `G` also selects this view.
- Added PGRV and NGRV under Tools. Hold to attract or repel and adjust brush size to change strength and reach.
- Tested packed grid translation, collisions, escape, capture, return transfers, tool behavior and the full encounter.

## 0.07: The Fabric of Spacetime Update

### 0.07.2

- Added gold default markers to the settings sliders and a Restore to defaults button for all six sliders and liquid blobs.
- Release chunk storage after 300 consecutive empty ticks. Occupied chunks stay allocated even while asleep.
- Tint untracked chunks purple in chunk view, including chunks whose storage was released.

### 0.07.1

- Expanded the viewer world to 10,240 × 10,240 cells. Limited the texture to the viewport and sleep checks to allocated chunks.
- Added chunk view on `0` and normal view on `7`. The current view flashes in the lower left. Chunk view marks sleeping chunks, grid lines and the world border.
- Added powder friction, search distance and exit weight to the scrollable debug settings. Removed the liquid search readout from the sidebar.
- Moved Mix to the bottom strip under Tools.

### 0.07.0

- Expanded the viewer from 512 × 512 to 1024 × 1024. Kept the original default dimensions for headless comparisons.
- Excluded Adamantite from movement updates and put quiet chunks to sleep after 90 ticks. Nearby edits and motion wake them. The sidebar shows the sleeping count.
- Reused the world texture between edits and sparkle frames.
- Added a full Adamantite benchmark and tests for wake-up across chunk boundaries and large-world edits.
- Split powder movement, density sorting and curved flow into separate source files.

## 0.06: The Powder Update

### 0.06.10

- Reduced late sideways smoothing of buried powders by accounting for the direction of gravity at the end of a curved exchange.
- Checked eligible powder boundaries every two ticks instead of four. Kept the swap cooldown and the friction setting from 0.06.9.
- Added settling-time limits and tightened the asymmetry check for the iron pour.

### 0.06.9

- Doubled the minimum inward drop per cell for powder exchanges from 0.20 to 0.40. Iron still sinks through sand while retaining more of the pour’s original shape. Sand and slurry already require 0.70.
- Extended the iron pour test to 800 ticks to measure how much stays on the entry side. The stacked-layer check now allows an uneven fringe while limiting eightfold bias and the fraction of iron left near the surface.

### 0.06.8

- Applied granular friction to both direct and curved powder exchanges. Shallow buried layers can retain their slopes while steeper density inversions still settle.
- Added regression checks for off-center sand and iron cores and an inverted sand–slurry pair. Kept the iron faceting test and the 0.07 world and performance changes.

### 0.06.7

- Added a Mix brush to the wider sidebar. It shuffles neighboring mobile particles, including while paused.
- Made liquid halos more transparent and capped their combined opacity at 42%. Occupied pixels remain opaque.
- Added checks for mixing around pinned solids and liquid transparency.

### 0.06.6

- Reduced eight-sided patterns at buried powder boundaries with short curved exchanges.
- Let unsupported streams drain diagonally around drops of the same liquid away from material boundaries.
- Added regression tests for iron settling through sand and water columns draining toward the center.

### 0.06.5

- Prevented sand from repeatedly climbing out of a groove it just filled. Improved settling into diagonal notches and under thin overhangs.
- Added slight sideways dispersion during inward free fall, stronger in water than oil. Powder free fall is unchanged.
- Added tests for a south-pole pit, a diagonal notch and spread over a 60-cell drop.

### 0.06.4

- Reduced trapped air in dropped clay towers by limiting diagonal bracing at internal gaps.
- Prevented liquid from pulling grains sideways out of supported clay. Unsupported clay still sinks.
- Let sand fill narrow downhill grooves that the surrounding slope can hide.
- Added tests for dropped and flooded towers, clay sinking through water and sand indentations.

### 0.06.3

- Let poorly supported powder tips collapse downhill and improved support for tilted clay columns.
- Stopped clay from swapping through other powders. It can still fall and displace liquid.
- Gave displaced powder a sideways escape route through the bed and doubled its wait before another powder exchange.
- Raised slurry’s repose setting from 6° to 9°.
- Added regression tests for narrow spikes, clay and slurry on sand, and dry and submerged iron pours.

### 0.06.2

- Added a per-material angle of repose. Blocked grains use a local slope estimate to decide when and where to slide.
- Added light-gray Clay (6) for steep columns and brown Slurry (7) for shallow piles in Powders.
- Added tests for pile height, spread and stability at three orientations relative to the grid.

### 0.06.1

- Reduced the liquid delay from five ticks to one. Falling powder now passes along support only once supported itself.
- Reduced the minimum interval between powder swaps from three ticks to two.
- Added both timing sliders to settings and marked them and liquid search distance with [DEBUG].

### 0.06.0

- Delayed lateral liquid flow and density displacement until the liquid has support for five ticks. Freely falling liquid no longer supports the rest of its cloud.
- Limited each grain to one powder exchange every three ticks so iron sinks gradually through sand.
- Added motion regression tests for both halo demos, two pure oil drops and an iron pour.

## 0.05: UI Update 1

### 0.05.2

- Strengthened liquid edges. The effect starts enabled and its toggle moved from B to the debug settings panel (D).
- Darkened Adamantite to steel blue and added pale yellow highlights to its sparkle.
- Filled gaps between cursor samples for continuous painting and erasing.
- Increased material label size from 18 to 24 and widened the tiles to fit.

### 0.05.1

- Reversed Shift + wheel brush sizing. Zoom and bracket controls are unchanged.
- Halved the bottom strip and tile heights, narrowed the tiles and switched to Jersey 10.

### 0.05.0

- Replaced number shortcuts with a category sidebar and a bottom strip of textured material tiles. IDs stay visible. The strip scrolls when it overflows.
- Renamed pinned solid to Adamantite and gave it a silver finish with animated glints.
- Switched the interface to DotGothic16. Escape closes settings and leaves the app running.
- Added Shift + wheel for brush size alongside `[` and `]`.
- Added soft liquid edges, toggled with `B`. Simulation rules are unchanged.
- Added live frame timings (`P`), six headless benchmark scenes, per-phase profiling and a rendering test.

## 0.04: The Density Update

### 0.04.2

- Let lighter liquid move sideways before swapping with an incoming grain or denser liquid. This reduces the oil plume above an impact.
- Added right-edge sand and water impact tests that measure peak oil height, plume size and penetration.

### 0.04.1

- Let water and oil exchange along a connected liquid path so oil can cover the surface again after sand breaks through it. Liquid pairs now respond to shallow density gradients.
- Added a sand impact test that checks oil coverage, water depth and material counts.
- Darkened iron to brown with subtle metallic highlights.

### 0.04.0

- Reduced octagonal water surfaces by carrying fractional positions along curved searches and measuring downhill openings from the starting particle. Buried liquid skips the search.
- Renamed powder to sand (`1`) and liquid to water (`2`). Added yellow-green oil (`4`) and reddish metallic iron powder (`5`). Pinned solid stays on `3`.
- Added a mixed cloud (`M`) to try all four mobile materials. Iron sinks through sand, and oil floats above water. `R` still resets the original demo.
- Added headless tests for circular settling and density ordering across all four materials.

## 0.03: Liquid Improvements

- Added a curved search for blocked liquid. Particles look clockwise and counterclockwise for a route toward the gravity center. A successful search moves a particle or shifts a connected row of liquid one cell along the path. Pools can still get stuck if no opening is within reach.
- Added pinned solids (`3`) for drawing basins and obstacles. They block powder and liquid and stay fixed during density swaps.
- Added a debug panel (`D`) to adjust liquid search distance from 0 to 64 cells. The default is 24. Zero disables the search. Opening the panel pauses the simulation, and closing it leaves it paused.
- Added Shift + left-drag panning so panning works without a middle mouse button.

## 0.02: Movement Improvements

- Carried fractional gravity displacement across ticks, reducing the eight-pointed star pattern that appeared as the demo ring collapsed.
- Made density swaps deterministic so denser powder settled beneath liquid more reliably.
- Revised how blocked liquid moves and removed random uphill steps. Large pools could still settle with flat sides or concave patches, especially after adding liquid on one side.

## 0.01: Init Commit

- Introduced the first playable sandbox with powder and liquid falling toward a fixed gravity center on a 2D grid.
- Included a ring of mixed powder and liquid to demonstrate collapse and density separation. The grid strongly influenced the result, often leaving an octagonal liquid surface.
