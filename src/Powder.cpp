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

// A diagonal brace can hold up the exposed edge of a tilted column.
// If there is more clay across the gap, let the grain fill it instead.
bool Simulation::clayBraced(int x, int y, Vec2 g) const {
    const int downX = static_cast<int>(std::round(g.x));
    const int downY = static_cast<int>(std::round(g.y));
    auto clay = [&](int px, int py) {
        const auto* p = particles_.get(planetoid_.grid.at(px, py));
        return p && p->material == Material::Clay;
    };
    for (auto [dx, dy] : NeighborOffsets) {
        if (dx * g.x + dy * g.y < 0.95f) continue;
        const auto* base = particles_.get(planetoid_.grid.at(x + dx, y + dy));
        if (!base || base->material != Material::Clay || !base->blockedTicks) continue;
        const int sideX = downX - dx, sideY = downY - dy;
        if (!clay(x + downX + sideX, y + downY + sideY) &&
            !clay(x + downX + 2 * sideX, y + downY + 2 * sideY)) return true;
    }
    return false;
}

bool Simulation::tryPowderFallback(ParticleHandle handle, Particle& particle, const FieldSample& g, const ChunkGrid*) {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Powder);
#endif
    // Seeds, spores, and living 1-px organisms stick where they land instead of sliding down 45-degree slopes,
    // EXCEPT CoralFragments resting on Coral roll/tumble off the coral canopy so they don't get stuck on top!
    if (particle.material == Material::CoralFragment && particle.lifeId == 0) {
        const int px = particle.x(), py = particle.y();
        const int downX = int(std::round(g.x)), downY = int(std::round(g.y));
        bool onCoral = false;
        for (int dy = -1; dy <= 1 && !onCoral; ++dy) {
            for (int dx = -1; dx <= 1 && !onCoral; ++dx) {
                if (dx == 0 && dy == 0) continue;
                if (dx * downX + dy * downY < 0) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                    q && (q->material == Material::Coral ||
                          (q->material == Material::Starstuff && dx != 0 && dy != 0)))
                    onCoral = true;
            }
        }
        if (!onCoral) return false;
        const int tx = -downY, ty = downX;
        const int s = ((particle.visualSeed + static_cast<std::uint32_t>(tickCount_)) & 1U) ? 1 : -1;
        const Cell tries[4] = {
            {downX + s * tx, downY + s * ty},
            {downX - s * tx, downY - s * ty},
            {s * tx, s * ty},
            {-s * tx, -s * ty}
        };
        for (Cell d : tries) {
            const int sx = std::clamp(d.x, -1, 1), sy = std::clamp(d.y, -1, 1);
            if (sx == 0 && sy == 0) continue;
            const int nx = px + sx, ny = py + sy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle th = planetoid_.grid.at(nx, ny);
            if (!th) return tryMove(handle, particle, sx, sy);
            if (const auto* tq = particles_.get(th); tq && isFreeGas(*tq)) return swapParticles(handle, th);
        }
        return false;
    }
    if (isSeedMaterial(particle.material) || particle.lifeId != 0) return false;
    const auto& grid = planetoid_.grid;
    const auto& ownLayer = planetoid_.grid.layer(particle.owner);
    const int ownOx = ownLayer.offset.x, ownOy = ownLayer.offset.y;
    const int px = particle.x(), py = particle.y();
    const ChunkGrid* fastLayer = grid.singleLayer(px, py, 4, particle.owner);
    const auto cellEmpty = [&](int x, int y) {
        const Material om = ownLayer.materialAt(x - ownOx, y - ownOy);
        if (om != Material{}) {
            if (!isGas(om)) return false;
            const auto* p = particles_.get(ownLayer.at(x - ownOx, y - ownOy));
            return p && isFreeGas(*p);
        }
        if (fastLayer) return true;
        const auto h = grid.at(x, y);
        if (!h) return true;
        const auto* p = particles_.get(h);
        return p && isFreeGas(*p);
    };
    const auto moveInto = [&](int dx, int dy) {
        const auto target = grid.at(px + dx, py + dy);
        if (!target) return tryMove(handle, particle, dx, dy);
        const auto* q = particles_.get(target);
        if (q && isFreeGas(*q)) return swapParticles(handle, target);
        return false;
    };
    // Skip the slope estimate for buried grains.
    if (std::none_of(NeighborOffsets.begin(), NeighborOffsets.end(), [&](auto offset) {
        return cellEmpty(px + offset[0], py + offset[1]);
    })) return false;

    const float hereRadius = g.potential;
    const float angle = properties(particle.material).reposeDegrees;
    const auto solid = [&](int x, int y) {
        const Material om = ownLayer.materialAt(x - ownOx, y - ownOy);
        if (om != Material{}) return !isLiquid(om) && !isGas(om);
        if (fastLayer) return false;
        const auto* p = particles_.get(grid.at(x, y));
        return p && !isLiquid(p->material) && !isGas(p->material);
    };
    // Test a groove from either direction. Ignore the grain itself when
    // counting the walls that would remain if it left the cell.
    auto groove = [&](int x, int y, int dx, int dy, float drop) {
        if (drop < 0.05f) return false;
        const bool horizontal = solid(x - 1, y) && solid(x + 1, y);
        const bool vertical = solid(x, y - 1) && solid(x, y + 1);
        if (particle.material == Material::Clay)
            return drop >= 0.5f && horizontal && vertical && (!dx || !dy);
        if (!((dy && horizontal) || (dx && vertical))) return false;
        if (!dx || !dy || drop >= 0.5f) return true;
        if (drop < 0.25f) return false;
        return horizontal ? (solid(x, y - 1) || solid(x, y + 1))
                          : (solid(x - 1, y) || solid(x + 1, y));
    };
    const bool sand = particle.material == Material::Sand;
    const auto contacts = [&](int x, int y) {
        return solid(x - 1, y) + solid(x + 1, y) + solid(x, y - 1) + solid(x, y + 1);
    };
    if (particle.blockedTicks && (sand || particle.material == Material::Clay)) {
        for (auto [dx, dy] : NeighborOffsets) {
            const int x = px + dx, y = py + dy;
            if (!grid.inBounds(x, y) || !cellEmpty(x, y)) continue;
            const float drop = hereRadius - materialPotential(x, y, planetoid_, particle.material);
            const bool overhang = sand && drop > 0.5f && contacts(particle.x(), particle.y()) <= 1 &&
                                  contacts(x, y) - (!dx || !dy) >= 2;
            if ((overhang || groove(x, y, dx, dy, drop)) &&
                moveInto(dx, dy)) {
                particle.motionX = particle.motionY = 0;
                return true;
            }
        }
    }
    // Estimate the inward surface normal from the center of mass of nearby
    // supporting grains. A disk averages over the grid's one-cell steps.
    int sx = 0, sy = 0, neighbors = 0;
    for (int y = -3; y <= 3; ++y) {
        for (int x = -3; x <= 3; ++x) {
            if (x * x + y * y > 10 || !solid(particle.x() + x, particle.y() + y)) continue;
            ++neighbors;
            sx += x;
            sy += y;
        }
    }
    // A narrow tip can look level when the two sides cancel. With fewer
    // than 14 filled cells in this 37-cell disk, let it fall to either side
    // if it can lose height. This leaves broad clay columns intact.
    const bool narrow = particle.blockedTicks && neighbors < 14;
    if (!narrow && angle >= 90) return false;
    const float normal = sx * g.x + sy * g.y;
    const float lateral = sx * g.y - sy * g.x;
    if (!narrow && std::abs(lateral) <= normal * std::tan(angle * std::numbers::pi_v<float> / 180.0f)) return false;
    float bestScore = -1.0e9f;
    std::uint32_t bestTie = UINT32_MAX;
    int bestDx = 0;
    int bestDy = 0;

    for (std::size_t i = 0; i < NeighborOffsets.size(); ++i) {
        const int dx = NeighborOffsets[i][0];
        const int dy = NeighborOffsets[i][1];
        const int nx = px + dx;
        const int ny = py + dy;
        if (!grid.inBounds(nx, ny) || !cellEmpty(nx, ny)) continue;

        const float stepLength = (dx && dy) ? 1.41421356f : 1.0f;
        const float radialGain = hereRadius - materialPotential(nx, ny, planetoid_, particle.material);
        const float normalizedGain = radialGain / stepLength;
        // A shallow slope includes nearly level grid steps. Allow those
        // only towards the downhill side, never directly up the pile.
        if (narrow) {
            if (normalizedGain < 0.2f) continue;
        } else if (normalizedGain < -0.45f || (dx * g.y - dy * g.x) * lateral >= 0) continue;

        // Do not climb back out of a groove that the compaction rule
        // would immediately refill on the next update.
        if (sand && radialGain <= 0) {
            if (groove(particle.x(), particle.y(), dx, dy, -radialGain)) continue;
            // Reverse the overhang test too, excluding the departing grain.
            if (radialGain < -0.5f && contacts(particle.x(), particle.y()) >= 2 &&
                contacts(nx, ny) - (!dx || !dy) <= 1) continue;
            // Reject dead ends. Diagonal ledges need a fraction of a cell
            // of tolerance to follow a curved surface on the square grid.
            const float exitLimit = hereRadius + (dx && dy ? 0.45f : 0.0f);
            if (std::none_of(NeighborOffsets.begin(), NeighborOffsets.end(), [&](auto d) {
                const int cx = nx + d[0], cy = ny + d[1];
                return grid.inBounds(cx, cy) && cellEmpty(cx, cy) &&
                       materialPotential(cx, cy, planetoid_, particle.material) < exitLimit;
            })) continue;
        }

        const std::uint32_t tie = tieBreakKey(particle.visualSeed, static_cast<int>(i));
        if (normalizedGain > bestScore + 0.0001f ||
            (std::abs(normalizedGain - bestScore) <= 0.0001f && tie < bestTie)) {
            bestScore = normalizedGain;
            bestTie = tie;
            bestDx = dx;
            bestDy = dy;
        }
    }

    if (bestDx == 0 && bestDy == 0) {
        // 0.33.2 Canopy Sifting: loose powders resting on living plant pixels occasionally
        // sift down through 1-3 plant pixels into open space below so debris falls off canopies!
        if (!organisms_.empty() && particle.lifeId == 0 && particle.solidGroup == 0 &&
            ((tickCount_ + static_cast<std::uint64_t>(handle)) & 15U) == 0U) {
            const int gx = (std::abs(g.x) > 0.35f) ? (g.x > 0.0f ? 1 : -1) : 0;
            const int gy = (std::abs(g.y) > 0.35f) ? (g.y > 0.0f ? 1 : -1) : 0;
            if (gx != 0 || gy != 0) {
                const int bx = px + gx, by = py + gy;
                if (grid.inBounds(bx, by)) {
                    const auto* bq = particles_.get(grid.at(bx, by));
                    if (bq && bq->lifeId != 0) {
                        const auto sp = static_cast<SpeciesId>(bq->lifeSpecies);
                        if (sp != SpeciesId::Balloon && sp != SpeciesId::Kelp) {
                            for (int step = 2; step <= 4; ++step) {
                                const int ex = px + gx * step, ey = py + gy * step;
                                if (!grid.inBounds(ex, ey)) break;
                                const ParticleHandle eh = grid.at(ex, ey);
                                const auto* eq = eh ? particles_.get(eh) : nullptr;
                                if (eq && eq->lifeId != 0) continue;
                                if (eq && !isFreeGas(*eq)) break;
                                if (materialPotential(ex, ey, planetoid_, particle.material) < hereRadius - 0.5f) {
                                    if (eh) {
                                        if (swapParticles(handle, eh)) {
                                            particle.motionX = particle.motionY = 0.0f;
                                            return true;
                                        }
                                    } else if (planetoid_.grid.move(particle, handle, ex, ey)) {
                                        particle.motionX = particle.motionY = 0.0f;
                                        return true;
                                    }
                                }
                                break;
                            }
                        }
                    }
                }
            }
        }
        return false;
    }
    if (!moveInto(bestDx, bestDy)) return false;
    particle.motionX = particle.motionY = 0.0f;
    return true;
}

} // namespace sim
