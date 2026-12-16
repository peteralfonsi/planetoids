# The gravity model in 0.10.5

**Why the S demo has mild tides.** Each planet produces a finite-range field whose strength falls linearly with distance. Consider two water grains on the line toward the sand planet, separated by L cells and both inside its field on the same side of its center. The nearer grain feels S·L/R more pull than the farther grain, where S is the sand field's strength and R its range. That difference stays constant as the pair approaches. For Newtonian gravity outside a spherical mass, the pull is GM/r² and the difference across a short span is approximately 2GM·L/r³. Halving the separation from the planet would make the Newtonian stretching about eight times stronger. Planetoids lacks that close-range increase in radial stretching.

## Orbits and debris

Press **O** for a moon at a separation of 210 cells. The solid inner circle has radius **I = 0.75R** for natural bodies and **I = R** for GRAIL. It controls capture and suppression. The dashed outer circle has radius **4I**. A pair uses the larger I for both directions so two natural bodies exert equal and opposite forces.

For **I ≤ r < 4I**, acceleration toward a body of measured mass M is **a = GMf/r²**, where **G = 0.00288 × (drift percentage / 20)**. The taper **f = t²(3 − 2t)** uses **t = clamp((4I − r)/(0.4I), 0, 1)**. For stable orbits, stay inside 3.6I and outside I. Circular speed relative to a natural primary is **√(Gf(M + m)/r)** for satellite mass m. A prescribed primary uses m = 0 in this formula. The editor adds the clockwise tangent to the primary's velocity.

Each tick applies half the orbital acceleration, translates the grids, then applies the other half at their new positions. Fractional remainders enter the distance calculation. Each axis can move at most one cell per tick. Inside I, **a = GM(3 − 2r/I)/I²**. This linear continuation matches the inverse-square value and slope at I, keeps acceleration finite at close range and uses the same pair radius in both directions. Coincident centers have zero directional pull.

Free grains inherit the velocity of a departing grid. They take one acceleration step per tick under outer gravity and brushes, coast in empty space and resume normal material behavior on capture. A blocked grain loses its flight velocity. Gravity view scales free-space arrows by 1,000 for visibility. See [Orbits.cpp](src/Orbits.cpp).

Material movement uses the same sampled field and potential. Anar negates both direction and potential locally while keeping positive density; source masses remain positive. Its free-flight acceleration is also reversed. Other grains retain ordinary attraction. See [Movement.hpp](src/Movement.hpp) and [Types.hpp](src/Types.hpp).

## Sources and fields

The simulator groups mobile grains into concentrations and represents each qualifying planet by one source near its mass-weighted center. Discovery uses 16 × 16 bins and connectivity checks, normally every 12 ticks in a changing world. One water pixel has unit mass. Each material pixel starts with mass equal to its initial density and retains that mass across phase changes; the current material density still governs buoyancy. The default formation threshold is 1,000, and a lighter candidate inside an established larger natural planet's range is suppressed. Adamantite and GRAIL pixels contribute no material mass. GRAIL supplies its own prescribed source.

For a natural body of measured mass M, the target strength is **S_target = min(4, M/2500)**. Changes in mass normally bring the current strength S to its target over 72 ticks. The field range in cells is **R = clamp(round(160√S), 32, R_max)**, with R_max defaulting to 384. At equilibrium, masses above 10,000 therefore share the same strength and range.

At distance r inside R, a source contributes **g = S(1 − r/R) u**, with u pointing toward the center. Its potential is **Φ = −S(R − r)²/(2R)**. Both vanish at and beyond R. At the exact center the source contributes zero directional force. Overlapping fields add as vectors and their potentials add as scalars. The gravity brush uses the same profile with signed strength ±(1.5 + 0.32b) and range 24 + 5b for brush radius b. The gravity overlay shows the world field.

## What a falling grain feels

In a freely drifting natural grid, let c be its center and E(x) the summed field from other planetoids at grain position x. With drift enabled, the grain samples **g_local(x) = g_self(x) + k[E(x) − E(c)]**, plus any active brush. For nonzero center pull, **k = clamp(0.6|E(c)|, 0.25, 1)**. Subtracting the shared pull leaves the tide, and k further softens it. Blocked grids and grids in sustained contact use the full world field. Powder support, liquid flow and occupied cells also influence how quickly the visible outline responds.

Each body carries a sparse grid aligned to whole world cells. The grid translates using its integrated velocity. Fractional steps accumulate. Unobstructed grains inherit the full grid step inside 65% of R. Across the outer 35% their share fades smoothly to zero. A grain's grid ownership can change independently of its body identity.

## Contact and merger

PUSH adds velocity in the drag direction, scaled by brush radius. PUSH and gravity brushes leave persistent velocity. STOP clears it. At merger the survivor inherits their mass-weighted average. Grains in moving grids sample a 24-tick blend from the former fields to the survivor's field. The gravity overlay and bulk drift use the merged source immediately.

Overlapping gravity circles alone do not merge bodies. The simulation checks center separation and counts shared particle edges (10 by default to establish contact). Once contact links the bodies, mutual orbital kicks stop. During two-body compression the grid adds an inward speed of **0.30·min(1, |pull|)** at default drift until handoff. A pair normally needs 60 ticks of sustained contact before its centers converge toward the combined center of mass. Groups of three or more use a shorter delay.

For N grains, the combined material's estimated radius is **a = √(N/π)** cells, the radius of a filled disk with that area. Each center must come within **max(2, pa)** cells of the combined center, where p is the **Merge radius** setting divided by 100 (default 1, maximum 2). This uses the occupied area estimate rather than the much larger gravity range R.

Implementation: [field sampling and moving frames](src/Gravity.cpp), [discovery, drift and mergers](src/SelfGravity.cpp), [grid transport](src/Translation.cpp).
