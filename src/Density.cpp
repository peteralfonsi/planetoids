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

bool Simulation::tryDensitySort(ParticleHandle handle, Particle& particle, float ownRadius) {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Density);
#endif
    // Debug solids are pinned obstacles, not mobile material, and must not be
    // exchanged with powder or liquid by the density sorter.
    if (isSolid(particle.material)) return false;

    const MaterialProperties ownProperties = properties(particle.material);

    // Porous pumice has an explicit outward buoyancy step in water. Ordinary
    // density sorting is intentionally gradual and may not find an upward
    // route when the grains are mixed in a compact pool near the center.
    if (particle.material==Material::Pumice) {
        const auto g=materialGravity(particle.x(),particle.y(),planetoid_,particle.material);
        const int ox=int(std::lround(-g.x)),oy=int(std::lround(-g.y));
        if((ox||oy) && g.strength>0) {
            const auto water=planetoid_.grid.at(particle.x()+ox,particle.y()+oy);
            const auto* other=particles_.get(water);
            if(other && other->material==Material::Water && properties(other->material).density>ownProperties.density)
                return swapParticles(handle,water);
        }
    }


    bool touchesLighterLiquid = false, touchesLighterPowder = false;
    bool allPowderNeighbors = true;
    float bestDrive = 0.0f;
    std::uint32_t bestTie = UINT32_MAX;
    ParticleHandle bestOtherHandle = 0;

    const int px = particle.x(), py = particle.y();
    const ChunkGrid* fastLayer = planetoid_.grid.singleLayer(px, py, 1, particle.owner);
    const int fastOx = fastLayer ? fastLayer->offset.x : 0;
    const int fastOy = fastLayer ? fastLayer->offset.y : 0;

    for (std::size_t i = 0; i < NeighborOffsets.size(); ++i) {
        const int nx = px + NeighborOffsets[i][0];
        const int ny = py + NeighborOffsets[i][1];
        ParticleHandle otherHandle = 0;
        if (fastLayer) {
            const Material m = fastLayer->materialAt(nx - fastOx, ny - fastOy);
            if (m == Material{} || isLiquid(m) || isSolid(m) || isGas(m)) allPowderNeighbors = false;
            if (m == Material{} || m == particle.material || isSolid(m) ||
                properties(m).density == ownProperties.density) continue;
            otherHandle = fastLayer->at(nx - fastOx, ny - fastOy);
            if (otherHandle == 0 || otherHandle == handle) continue;
        } else {
            otherHandle = planetoid_.grid.at(nx, ny);
            if (otherHandle == 0 || otherHandle == handle) { allPowderNeighbors = false; continue; }
        }

        Particle* other = particles_.get(otherHandle);
        if (!other) { allPowderNeighbors = false; continue; }
        if (isLiquid(other->material) || isSolid(other->material) || isGas(other->material)) allPowderNeighbors = false;
        if (other->material == particle.material || isSolid(other->material)) continue;

        const MaterialProperties otherProperties = properties(other->material);
        if (ownProperties.density==otherProperties.density) continue;
        const float densityDifference = ownProperties.density - otherProperties.density;
        const auto& light = densityDifference > 0 ? *other : particle;
        if (isGas(light.material)) {
            // Powders and liquids sink freely through gases without delay or powder cooldown.
        } else if (isLiquid(light.material)) {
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
            // Cohesive clay rests on other powders regardless of grid angle.
            // It can still fall into empty cells and displace liquids.
            continue;
        }
        if (!isLiquid(light.material) && !isGas(light.material) && densityDifference > 0) touchesLighterPowder = true;
        const float otherRadius = materialPotential(nx,ny,planetoid_,isGas(light.material) ? particle.material : other->material);
        const float radialDifference = ownRadius - otherRadius;
        const float drive = densityDifference * radialDifference;
        const bool liquids = isLiquid(particle.material) && isLiquid(other->material);
        if (liquids && densityDifference > 0) touchesLighterLiquid = true;
        if (isGas(light.material)) {
            if (drive <= 0.0f) continue;
        } else if (!isLiquid(light.material)) {
            if (!powderExchangeAllowed(ownProperties, otherProperties, radialDifference,
                                       nx - particle.x(), ny - particle.y(), settings_.powderFriction)) continue;
        } else if (drive <= (liquids ? 0.0f : std::max(ownProperties.stratificationResistance,
                                                       otherProperties.stratificationResistance))) {
            continue;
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
        if (isGas(light.material)) return swapParticles(handle, bestOtherHandle);
        if (!isLiquid(light.material)) {
            light.lastPowderSwap = heavy.lastPowderSwap = tickCount_;
            light.displacedPowder = true;
            heavy.displacedPowder = false;
        }
        // Let a supported bed absorb an impact sideways. Underwater the
        // chain may return a liquid particle to the sinking grain's path.
        if ((isLiquid(light.material) || light.blockedTicks) &&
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
    if (!isLiquid(particle.material) && touchesLighterPowder && particle.blockedTicks &&
        tickCount_ % 2 == 0 && allPowderNeighbors)
        return tryTangentialSearch(handle, particle, SearchMode::Sort);

    // A sloping interface can be locally stable even when oil farther along
    // it is deeper than this water. Only the denser side initiates a search.
    return particle.blockedTicks >= settings_.liquidDelay && touchesLighterLiquid &&
           tryTangentialSearch(handle, particle, SearchMode::Sort);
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
