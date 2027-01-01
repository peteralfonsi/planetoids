#include "Simulation.hpp"
#include "Movement.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

#ifdef SIM_PROFILE
#include "Profile.hpp"
#endif

namespace sim {
using namespace movement;

bool Simulation::powderCooling(const Particle& grain) const {
    // Give an ejected grain one extra interval to spread before another lift.
    const auto interval = static_cast<unsigned>(settings_.powderSwapInterval);
    const auto wait = grain.displacedPowder ? 2 * interval : interval;
    return grain.lastPowderSwap != 0 && tickCount_ - grain.lastPowderSwap < wait;
}

bool Simulation::tryDensitySort(ParticleHandle handle, Particle& particle, const FieldSample& gravity, const ChunkGrid* fastLayer, bool& hasOpenNeighbor, bool& canSleepBuried) {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Density);
#endif
    hasOpenNeighbor = false;
    canSleepBuried = false;
    // Debug solids are pinned obstacles, not mobile material, and must not be
    // exchanged with powder or liquid by the density sorter.
    if (isSolid(particle.material) || particle.solidGroup != 0) return false;
    if (!vacuumFields_.empty() &&
        (vacuumLawsAt(float(particle.x()), float(particle.y())) & VacuumColorSort)) return false;

    const float ownRadius = gravity.potential;
    const MaterialProperties ownProperties = properties(particle.material);

    // Porous pumice has an explicit outward buoyancy step in water. Ordinary
    // density sorting is intentionally gradual and may not find an upward
    // route when the grains are mixed in a compact pool near the center.
    if (particle.material==Material::Pumice) {
        const int ox=int(std::lround(-gravity.x)),oy=int(std::lround(-gravity.y));
        if((ox||oy) && gravity.strength>0) {
            const auto water=planetoid_.grid.at(particle.x()+ox,particle.y()+oy);
            const auto* other=particles_.get(water);
            if(other && other->material==Material::Water && properties(other->material).density>ownProperties.density)
                return swapParticles(handle,water);
        }
    }
    // 0.37.4 Core-Eater produced Rust slowly bubbles/upwells radially outward through denser
    // rock/metal (Iron, Basalt, Granite, Sandstone, Soil) to reach the surface for RedFlowers!
    if (particle.material == Material::Rust && gravity.strength > 0.01f) {
        const float gm = std::max(1e-4f, std::hypot(gravity.x, gravity.y));
        const float ux = -gravity.x / gm, uy = -gravity.y / gm;
        const int ox = std::clamp(int(std::lround(ux)), -1, 1);
        const int oy = std::clamp(int(std::lround(uy)), -1, 1);
        const int tx = -oy, ty = ox;
        const std::array<Cell, 3> upDirs{{
            {ox, oy},
            {std::clamp(ox + tx, -1, 1), std::clamp(oy + ty, -1, 1)},
            {std::clamp(ox - tx, -1, 1), std::clamp(oy - ty, -1, 1)}
        }};
        ParticleHandle swapTarget = 0;
        for (Cell d : upDirs) {
            if (d.x == 0 && d.y == 0) continue;
            const int nx = particle.x() + d.x, ny = particle.y() + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle oh = planetoid_.grid.at(nx, ny);
            if (!oh) continue;
            const auto* other = particles_.get(oh);
            if (!other || other->solidGroup != 0 || other->lifeId != 0 || other->membraneId != 0) continue;
            if (isSolid(other->material) || isFreeGas(*other) || isLiquidLike(*other)) continue;
            if (properties(other->material).density > ownProperties.density + 0.02f) {
                swapTarget = oh;
                break;
            }
        }
        if (swapTarget) {
            if (((tickCount_ + particle.visualSeed) & 7U) == 0U) {
                return swapParticles(handle, swapTarget);
            }
            // Keep awake until upwelling completes (sleeps normally once it reaches the surface!).
            hasOpenNeighbor = true;
            return false;
        }
    }

    const bool selfLiquid = isLiquidLike(particle);
    const bool isClay = !selfLiquid && particle.material == Material::Clay;
    const bool selfPowderCool = !selfLiquid && powderCooling(particle);
    const bool selfCooling = isClay || selfPowderCool;
    bool touchesLighterLiquid = false, touchesLighterPowder = false, skippedCooling = false;
    bool allPowderNeighbors = true;
    float bestDrive = 0.0f;
    std::uint32_t bestTie = UINT32_MAX;
    ParticleHandle bestOtherHandle = 0;

    const int px = particle.x(), py = particle.y();
    const auto& ownLayer = planetoid_.grid.layer(particle.owner);
    const auto slice = ownLayer.interiorSlice(particle.local.x, particle.local.y, 1);
    const int lx = particle.local.x, ly = particle.local.y;
    bool checkedSingle = (fastLayer != nullptr);

    for (std::size_t i = 0; i < NeighborOffsets.size(); ++i) {
        const int dx = NeighborOffsets[i][0];
        const int dy = NeighborOffsets[i][1];
        const int nx = px + dx;
        const int ny = py + dy;
        ParticleHandle otherHandle = 0;
        Material m = Material{};
        if (slice.materials) {
            const int idx = slice.center + (dy << 6) + dx;
            m = slice.materials[idx];
            if (m != Material{}) otherHandle = slice.cells[idx];
        } else {
            m = ownLayer.materialAt(lx + dx, ly + dy);
            if (m != Material{}) otherHandle = ownLayer.at(lx + dx, ly + dy);
        }
        if (m != Material{}) {
            if (isLiquid(m) || isSolid(m) || isGas(m)) allPowderNeighbors = false;
            if (isGas(m)) hasOpenNeighbor = true;
            if (m == particle.material || isSolid(m) ||
                properties(m).density == ownProperties.density) continue;
            if (selfCooling && !isLiquid(m) && !isGas(m)) {
                if (selfPowderCool) skippedCooling = true;
                continue;
            }
            if (otherHandle == 0 || otherHandle == handle) continue;
        } else {
            if (!checkedSingle) {
                fastLayer = planetoid_.grid.singleLayer(px, py, 1, particle.owner);
                checkedSingle = true;
            }
            if (fastLayer) {
                allPowderNeighbors = false;
                hasOpenNeighbor = true;
                continue;
            }
            otherHandle = planetoid_.grid.at(nx, ny);
            if (otherHandle == 0 || otherHandle == handle) {
                allPowderNeighbors = false;
                hasOpenNeighbor = true;
                continue;
            }
        }

        Particle* other = particles_.get(otherHandle);
        if (!other) { allPowderNeighbors = false; hasOpenNeighbor = true; continue; }
        if (isFreeGas(*other)) hasOpenNeighbor = true;
        if (isLiquidLike(*other) || isSolid(other->material) || isFreeGas(*other)) allPowderNeighbors = false;
        if (other->material == particle.material || isSolid(other->material) || other->solidGroup != 0 ||
            other->membraneId != 0 || (other->lifeId != 0 && static_cast<SpeciesId>(other->lifeSpecies) == SpeciesId::Balloon)) continue;

        const MaterialProperties otherProperties = properties(other->material);
        if (ownProperties.density==otherProperties.density) continue;
        const bool invertBuoy = !vacuumFields_.empty() &&
            (vacuumLawsAt(particle.x() + 0.5f, particle.y() + 0.5f) & VacuumAntiBuoyancy) != 0;
        const float densityDifference = invertBuoy
            ? (otherProperties.density - ownProperties.density)
            : (ownProperties.density - otherProperties.density);
        const auto& light = densityDifference > 0 ? *other : particle;
        // 1-px living organisms (e.g. underwater Kelp shoots, Yeast) never density-swap with
        // liquids or powders, but DO sink freely through uncompressed gas so they never float in mid-air!
        if ((particle.lifeId != 0 || other->lifeId != 0) && !isFreeGas(light)) continue;
        if (isFreeGas(light)) {
            // Powders and liquids sink freely through uncompressed gases without delay or cooldown.
        } else if (isLiquidLike(light)) {
            const auto& heavy = densityDifference > 0 ? particle : *other;
            // Either side may initiate entry, but each new water neighbor
            // must respect the same grain's settling interval.
            if (heavy.material==Material::Sand && light.material==Material::Water &&
                tickCount_<heavy.nextWaterSink) continue;
            if (light.blockedTicks < settings_.liquidDelay) continue;
            if (heavy.material == Material::Clay) {
                const auto g = materialGravity(heavy.x(), heavy.y(), planetoid_,heavy.material);
                // Apply the same support rule whichever particle initiated
                // sorting. A liquid alongside a tower cannot peel off its wall.
                if (light.x() != heavy.x() + std::round(g.x) || light.y() != heavy.y() + std::round(g.y)) continue;
                if (clayBraced(heavy.x(), heavy.y(), {g.x, g.y})) continue;
            }
        } else if (particle.material == Material::Clay || other->material == Material::Clay ||
                   powderCooling(particle) || powderCooling(*other)) {
            if (powderCooling(particle) || powderCooling(*other)) skippedCooling = true;
            // Cohesive clay rests on other powders regardless of grid angle.
            // It can still fall into empty cells and displace liquids.
            continue;
        }
        if (!isLiquidLike(light) && !isFreeGas(light)) {
            const float resist = std::max(ownProperties.stratificationResistance, otherProperties.stratificationResistance);
            if (densityDifference > 0 && densityDifference * 2.5f * std::max(1.0f, gravity.strength) > resist)
                touchesLighterPowder = true;
            if (std::abs(densityDifference) * 1.5f * gravity.strength <= resist) continue;
        }
        const float radialDifference = ownRadius - materialPotential(nx, ny, planetoid_, isFreeGas(light) ? particle.material : other->material);
        const float drive = densityDifference * radialDifference;
        const bool liquids = isLiquidLike(particle) && isLiquidLike(*other);
        if (liquids && densityDifference > 0) touchesLighterLiquid = true;
        if (isFreeGas(light)) {
            if (drive <= 0.0f) continue;
        } else if (!isLiquidLike(light)) {
            if (!powderExchangeAllowed(ownProperties, otherProperties, radialDifference,
                                       nx - particle.x(), ny - particle.y(), settings_.powderFriction)) continue;
        } else {
            const bool seedInLiquid = !liquids && (isSeedMaterial(particle.material) || isSeedMaterial(other->material));
            if (drive <= ((liquids || seedInLiquid) ? 0.0f : std::min(0.35f, std::max(ownProperties.stratificationResistance,
                                                                                      otherProperties.stratificationResistance)))) {
                continue;
            }
        }

        const std::uint32_t tie = tieBreakKey(particle.visualSeed, static_cast<int>(i));
        if (drive > bestDrive + 0.0001f ||
            (std::abs(drive - bestDrive) <= 0.0001f && tie < bestTie)) {
            bestDrive = drive;
            bestTie = tie;
            bestOtherHandle = otherHandle;
        }
    }

    if (bestOtherHandle) {
        auto* other = particles_.get(bestOtherHandle);
        const bool sinking = ownProperties.density > properties(other->material).density;
        auto& light = sinking ? *other : particle;
        auto& heavy = sinking ? particle : *other;
        const auto lightHandle = sinking ? bestOtherHandle : handle;
        const auto heavyHandle = sinking ? handle : bestOtherHandle;
        const int dx = light.x() - heavy.x(), dy = light.y() - heavy.y();
        if (heavy.material==Material::Sand && light.material==Material::Water)
            heavy.nextWaterSink=tickCount_+3;
        if (isFreeGas(light)) return swapParticles(handle, bestOtherHandle);
        if (!isLiquidLike(light)) {
            light.lastPowderSwap = heavy.lastPowderSwap = tickCount_;
            light.displacedPowder = true;
            heavy.displacedPowder = false;
        }
        // Let a supported bed absorb an impact sideways. Underwater the
        // chain may return a liquid particle to the sinking grain's path.
        if ((isLiquidLike(light) || light.blockedTicks) &&
            tryTangentialSearch(lightHandle, light, SearchMode::Displace)) {
            const auto displaced = planetoid_.grid.at(heavy.x() + dx, heavy.y() + dy);
            if (displaced) return swapParticles(heavyHandle, displaced);
            heavy.motionX = heavy.motionY = 0;
            return tryMove(heavyHandle, heavy, dx, dy);
        }
        return swapParticles(handle, bestOtherHandle);
    }

    // Under a powder cover, a stepped interface can be stable in all
    // eight directions. Probe every other tick once the swap cooldown expires.
    if (!isLiquidLike(particle) && touchesLighterPowder && particle.blockedTicks &&
        tickCount_ % 2 == 0 && allPowderNeighbors)
        return tryTangentialSearch(handle, particle, SearchMode::Sort);

    // A sloping interface can be locally stable even when oil farther along
    // it is deeper than this water. Only the denser side initiates a search.
    if (particle.blockedTicks >= settings_.liquidDelay && touchesLighterLiquid &&
        tryTangentialSearch(handle, particle, SearchMode::Sort)) return true;

    canSleepBuried = !hasOpenNeighbor && !touchesLighterLiquid && !skippedCooling &&
                     (isLiquidLike(particle) ? !touchesLighterPowder : (!touchesLighterPowder || (tickCount_ % 2 == 0)));
    return false;
}

bool Simulation::swapParticles(ParticleHandle first, ParticleHandle second) {
    auto* a = particles_.get(first);
    auto* b = particles_.get(second);
    if (!a || !b || a == b) return false;
    planetoid_.grid.exchange(*a,first,*b,second);
    a->motionX = a->motionY = b->motionX = b->motionY = 0.0f;
    return true;
}

} // namespace sim
