# Future Performance Ideas

Notes from the **0.16.1–0.16.2** liquid profiling pass (`./build-06/planetoid-profile --liquid-scenarios`).
These ideas were intentionally deferred because they involve behavioral or visual tradeoffs rather than pure no-brainer speedups.

## 1. Cap or gate `SearchMode::Displace` in dense mixed liquids

- **Where:** `src/Density.cpp` (`tryDensitySort`, calling `tryTangentialSearch(..., SearchMode::Displace)`) and `src/Flow.cpp`.
- **Observed cost (0.16.1):** `Mixed liquids` (18k particles of Water/Oil/Lava/MoltenIron) still spends **~0.73 ms mean** and **~2.7 ms worst tick** in `Displace`.
- **Why:** Every density swap tries to displace the lighter liquid sideways into air up to full `settings_.liquidSearchDistance` (default 24 cells), even when the swap is buried deep inside a liquid body with no air nearby. Because `Displace` is not cached (`cacheable = !powder && !displacing`), thousands of swaps per tick repeat full 4-pass searches.
- **Options:**
  - Cap `Displace` search distance separately (e.g., 8–12 cells instead of `liquidSearchDistance`).
  - Skip `Displace` when the lighter particle's chunk (or immediate 3×3 / 5×5 neighborhood) has no nearby air or when the lighter particle is far below the surface.
- **Tradeoff:** Deep density swaps may produce slightly less lateral splashing/bulging on the surface, though ordinary surface leveling (`SearchMode::Surface`) still smooths out the surface afterward.

## 2. Skip per-tick gravity/support work for deep `packed` interior particles

- **Where:** `src/Simulation.cpp` (`updateMaterial`) and `src/ChunkGrid.cpp`.
- **Observed cost (0.16.1):** In `Deep ocean` (28.7k particles), ~20k completely surrounded interior water particles still execute `materialGravity`, `grid.at(nx, ny)`, and `motionX/Y` clamping every tick (`Other` ~1.7 ms, `Field` ~0.8 ms).
- **Why:** Even when `packed == true` (all 8 neighbors are same-density non-solid particles in the same layer), `updateMaterial` still samples gravity and checks `below->blockedTicks` so an opening cavity underneath can propagate `blockedTicks = 0` upward one cell per tick.
- **Options:**
  - Skip `materialGravity` and `below` checks for `packed` particles with `blockedTicks == MaxDelay` on chunks that have no recent vacancy (`!changed` or staggered every 2–4 ticks), waking immediately when a vacancy touches the chunk.
  - Or cache the gravity direction per 8×8 / 16×16 tile for `packed` interior cells when only checking `below`.
- **Tradeoff:** If a sudden cavity opens beneath a deep ocean, the upward propagation of `blockedTicks = 0` through the deep interior could lag by a few ticks (or follow a coarser gravity direction until near the cavity).

## 3. Faster liquid settling vs. search cost

- **Where:** `src/Types.hpp` (`liquidSearchDistance`, default 24; `liquidDelay`, default 1) and `src/Flow.cpp` (`tryTangentialSearch`).
- **Why liquid settles slowly on broad plateaus:**
  - A liquid surface pixel can only see downhill vacancies within `liquidSearchDistance` cells along the local tangent, and each successful search shifts the chain by 1 cell per tick.
  - `liquidDelay` is already `1` tick (the minimum that still prevents unsupported mid-air drops from running surface flow / sorting).
- **Options:**
  - Increase default `liquidSearchDistance` (e.g., 24 → 32 or 40) now that `Flow.cpp` is ~2.5× faster after 0.16.1.
  - Allow a successful surface chain to shift by 2 cells when the downhill exit has another empty cell beyond it, or use a coarser stride (every 2 cells) beyond distance 16.
- **Tradeoff:** Larger search distance increases worst-case cost on unsettled surfaces and widens the chunk wake radius (`reach = max(liquidSearchDistance, 12) + 3`). Coarser probing beyond distance 16 could occasionally miss 1-cell cracks.

## 4. Coarse / cached gravity field evaluation for large worlds

- **Where:** `src/Gravity.cpp` (`GravityField::sample` and `GravityField::potential`).
- **Observed cost (0.16.1):** `Field` is still **~0.6–0.9 ms/tick** in `Impact melt`, `Deep ocean`, and `Mixed liquids` (and scales linearly with the number of overlapping gravity grids).
- **Options:**
  - Pre-filter active grids per 64×64 world bucket (similar to `WorldGrid::buckets_`) so `sample()` / `potential()` only iterate grids whose `rail.range` actually intersects the chunk.
  - Bilinearly interpolate a 4×4 or 8×8 cell potential/gravity cache per chunk when fields are static.
- **Tradeoff:** Bucket pre-filtering for gravity is nearly exact (just extra bookkeeping on grid movement/range changes). Interpolation is an approximation that could slightly soften sharp behavior very close to a gravicenter core (`r < 8`), so core cells would still need exact evaluation.
