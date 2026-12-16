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

bool Simulation::tryTangentialSearch(ParticleHandle handle, Particle& particle, SearchMode mode) {
#ifdef SIM_PROFILE
    profile::Scope scope(mode == SearchMode::Sort ? profile::Sort :
                         mode == SearchMode::Displace ? profile::Displace : profile::Surface);
#endif
    const bool sorting = mode == SearchMode::Sort;
    const bool displacing = mode == SearchMode::Displace;
    const bool powder = !isLiquid(particle.material);
    // Powder pressure has its own short reach, independent of liquid tuning.
    constexpr int powderReach = 12;
    const int maxDistance = powder ? (sorting ? settings_.powderSearchDistance : powderReach) : settings_.liquidSearchDistance;
    if (maxDistance <= 0) return false;

    // A buried liquid can transmit displacement to an exposed neighbor.
    // Only ordinary surface flow requires air at the starting particle.
    const auto& grid = planetoid_.grid;
    const int x = particle.x(), y = particle.y();
    const auto canDisplaceInto = [&](int px, int py) {
        if (!grid.inBounds(px, py)) return false;
        const auto h = grid.at(px, py);
        if (!h) return true;
        const auto* p = powder ? particles_.get(h) : nullptr;
        return p && isLiquid(p->material);
    };
    if (mode == SearchMode::Surface && std::none_of(NeighborOffsets.begin(), NeighborOffsets.end(), [&](auto offset) {
        return canDisplaceInto(x + offset[0], y + offset[1]);
    })) return false;

    auto& failed = sorting ? particle.failedSort : particle.failedSurface;
    const bool cacheable = !powder && !displacing;
    if (cacheable && grid.unchanged(x,y,maxDistance+3,failed,!sorting && particle.vacancyOnly)) return false;

    // A swap can extend a chain that stopped at a different material.
    // Otherwise a failed surface search needs a vacancy or field change.
    bool materialBoundary = false;
    struct Cell { int x, y; };
    struct Path {
        std::size_t chainSize = 0;
        std::array<ParticleHandle, MaxLiquidSearchDistance + 1> chainHandles{};
        std::array<Cell, MaxLiquidSearchDistance + 1> chainCells{};
        Cell destination{};
    };
    Path best;
    int bestDistance = maxDistance + 1;
    const auto local = radialSample(x, y, planetoid_);
    const float radius = local.distance;
    const float height = materialGravity(x,y,planetoid_,particle.material).potential;
    if (radius < 1 || !local.strength) return false;
    // Follow the local tangent in a combined field. The true potential,
    // not the probe circle, decides whether an exit is downhill.
    const auto center = field().grids.empty() && !field().tool.sign ? planetoid_.gravityCenter
        : Vec2{x + 0.5f + radius * local.x, y + 0.5f + radius * local.y};
    const auto lighterNeighbor = [&](ParticleHandle h) {
        const auto* other = particles_.get(h);
        if (!other || other->material == Material::Clay || isSolid(other->material) ||
            isLiquid(other->material) != isLiquid(particle.material)) return false;
        const auto own = properties(particle.material);
        const auto target = properties(other->material);
        if (target.density >= own.density) return false;
        if (!powder) return true;
        // Near the core, gravity turns appreciably across a short exchange.
        // Discount paths that flatten out at the destination so a barely
        // downhill arc cannot keep carrying grains around the center.
        const auto g = materialGravity(other->x(), other->y(), planetoid_,other->material);
        const float exitDrop = g.x * (other->x() - x) + g.y * (other->y() - y);
        return !powderCooling(*other) &&
               powderExchangeAllowed(own, target, std::lerp(height - g.potential, exitDrop, settings_.powderExitWeight / 100.0f),
                                     other->x() - x, other->y() - y, settings_.powderFriction);
    };
    // Rotate a continuous probe by a one-cell chord. Rounding only for grid
    // reads preserves shallow slopes that otherwise turn into straight facets.
    const float cosine = 1.0f - 0.5f / (radius * radius);
    const float sine = std::sqrt(1.0f - cosine * cosine);
    const int firstSide = (tieBreakKey(particle.visualSeed, 91) & 1U) ? 1 : -1;
    // A second pass just below the surface can bridge shallow dips where
    // rounding the arc would otherwise break a connected chain.
    for (int pass = 0; pass < 4; ++pass) {
        const int side = (pass % 2 == 0) ? firstSide : -firstSide;
        const bool submerged = pass >= 2;
        if (pass == 2 && (radius < 3 || best.chainSize)) break;
        Path path;
        path.chainHandles[0] = handle;
        path.chainCells[0] = {x, y};
        path.chainSize = 1;
        bool corridor = false;
        float dx = x + 0.5f - center.x, dy = y + 0.5f - center.y;
        Cell previous{x, y};
        bool probed = false;
        // Both directions are covered, so stop after roughly half a circle.
        const float scale = submerged ? 1.0f - 0.85f / radius : 1.0f;
        for (int distance = 1; distance < bestDistance && distance <= 3.2f * radius; ++distance) {
            const float oldX = dx;
            dx = cosine * dx - side * sine * dy;
            dy = cosine * dy + side * sine * oldX;
            const int nx = static_cast<int>(std::floor(center.x + dx * scale));
            const int ny = static_cast<int>(std::floor(center.y + dy * scale));
            if (!grid.inBounds(nx, ny) || (nx == x && ny == y)) break;
            if (nx == previous.x && ny == previous.y) continue;
            if (std::abs(nx - previous.x) > 1 || std::abs(ny - previous.y) > 1) break;
            const auto prior = previous;
            previous = {nx, ny};
            const auto next = grid.at(nx, ny);
            if (next && !(powder && canDisplaceInto(nx, ny))) {
                const auto* other = particles_.get(next);
                if (sorting && lighterNeighbor(next) &&
                    materialGravity(nx,ny,planetoid_,particle.material).potential < height) {
                    path.destination = previous;
                    best = path;
                    bestDistance = distance;
                    break;
                }
                if (corridor) break;
                if (!other || other->material != particle.material) {
                    materialBoundary = true;
                    break;
                }
                if (sorting && powder && powderCooling(*other)) break;
                path.chainHandles[path.chainSize] = next;
                path.chainCells[path.chainSize++] = previous;
            } else if (submerged || sorting) {
                break;
            } else if (!corridor) {
                corridor = true;
                path.destination = previous;
            }

            // Compare with the original surface height, not the rounded
            // probe cell. A chain leaves a hole at its starting position.
            // Require more headroom for an empty corridor because its first
            // step may go slightly uphill and cause back-and-forth motion.
            // Impact pressure can push sideways to nearly level cells.
            // Allow for sub-cell variation as the circular arc crosses pixels.
            const float levelTolerance = powder ? 1.45f : 0.65f;
            float lowest = displacing ? height + levelTolerance : height - (corridor ? 0.25f : 0.01f);
            bool found = corridor && materialGravity(path.destination.x,path.destination.y,planetoid_,particle.material).potential < lowest;
            for (const auto& offset : NeighborOffsets) {
                const int ex = nx + offset[0], ey = ny + offset[1];
                // Overlapping 3x3 probes already rejected these exits.
                // Entering an empty corridor can only tighten the cutoff.
                if (probed && std::abs(ex-prior.x)<=1 && std::abs(ey-prior.y)<=1) continue;
                if (sorting) {
                    if (!lighterNeighbor(grid.at(ex, ey))) continue;
                } else if (!canDisplaceInto(ex, ey)) continue;
                const float r = materialGravity(ex,ey,planetoid_,particle.material).potential;
                if (r >= lowest) continue;
                lowest = r;
                if (!corridor) path.destination = {ex, ey};
                found = true;
            }
            probed = true;
            // A distant lower exit only advances the chain to the first
            // vacancy. An uphill step there can immediately drain back.
            if (found) {
                if (corridor && mode == SearchMode::Surface) {
                    const auto dest = path.destination;
                    const auto fall = radialSample(dest.x, dest.y, planetoid_);
                    if (fall.potential >= height) {
                        const int fx = dest.x + int(std::round(fall.x));
                        const int fy = dest.y + int(std::round(fall.y));
                        if (!canDisplaceInto(fx,fy) || potentialAt(fx,fy,planetoid_) >= height)
                            break;
                    }
                }
                best = path;
                bestDistance = distance;
                break;
            }
        }
    }
    if (!best.chainSize) {
        if (cacheable) {
            failed = grid.revision();
            if (!sorting) particle.vacancyOnly = !materialBoundary;
        }
        return false;
    }

    // Shift the chain into the vacancy or exchange its members one at a
    // time with the lighter particle. That particle travels back along the
    // same connected path, potentially crossing several cells in this tick.
    const auto displaced = grid.at(best.destination.x, best.destination.y);
    if (sorting && powder) {
        auto* light = particles_.get(displaced);
        light->lastPowderSwap = tickCount_;
        light->displacedPowder = true;
        for (std::size_t i = 0; i < best.chainSize; ++i) {
            auto* heavy = particles_.get(best.chainHandles[i]);
            heavy->lastPowderSwap = tickCount_;
            heavy->displacedPowder = false;
        }
    }
    for (std::size_t reverse = best.chainSize; reverse > 0; --reverse) {
        const std::size_t index = reverse - 1;
        if (displaced) {
            if (!swapParticles(best.chainHandles[index], displaced)) return false;
            continue;
        }
        const Cell to = (index + 1 < best.chainSize)
            ? best.chainCells[index + 1]
            : best.destination;
        Particle* moving = particles_.get(best.chainHandles[index]);
        if (!moving || !planetoid_.grid.move(*moving, best.chainHandles[index], to.x, to.y)) {
            return false;
        }
        moving->motionX = moving->motionY = 0.0f;
    }
    return true;
}

} // namespace sim
