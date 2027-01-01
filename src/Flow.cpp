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
    const bool powder = !isLiquidLike(particle);
    if (sorting && (particle.compressed || scheduled_.size() > 50000) &&
        ((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & 1U) != 0)
        return false;
    // Powder pressure has its own short reach, independent of liquid tuning.
    constexpr int powderReach = 12;
    int maxDistance = powder ? (sorting ? settings_.powderSearchDistance : powderReach)
        : (particle.compressed ? std::min(sorting ? 6 : 10, settings_.liquidSearchDistance) : settings_.liquidSearchDistance);
    if (!powder) {
        if (scheduled_.size() > 45000) maxDistance = std::min(maxDistance, 6);
        else if (scheduled_.size() > 25000) maxDistance = std::min(maxDistance, 8);
        else if (scheduled_.size() > 15000) maxDistance = std::min(maxDistance, 12);
        // Viscous molten rock (Lava) doesn't need 24-px superfluid tangential search reach!
        if (particle.material == Material::Lava) {
            maxDistance = std::min(maxDistance, scheduled_.size() > 15000 ? 6 : 10);
        }
    }
    if (maxDistance <= 0) return false;

    // A buried liquid can transmit displacement to an exposed neighbor.
    // Only ordinary surface flow requires air at the starting particle.
    const auto& grid = planetoid_.grid;
    const int x = particle.x(), y = particle.y();
    const ChunkGrid* fastLayer = grid.singleLayer(x, y, maxDistance + 3, particle.owner);
    const int fastOx = fastLayer ? fastLayer->offset.x : 0;
    const int fastOy = fastLayer ? fastLayer->offset.y : 0;
    const auto gridAt = [&](int px, int py) -> ParticleHandle {
        if (fastLayer) return fastLayer->at(px - fastOx, py - fastOy);
        return grid.at(px, py);
    };
    const float ownDensity = properties(particle.material).density;
    const auto isFloatingSurfacePowder = [&](int px, int py) -> bool {
        // Only treat a lighter powder as displaceable when it actually touches
        // open air or free gas (e.g., floating Pumice/Ice islands on an ocean).
        // Buried rock/ice surrounding a molten core or underground liquid pocket
        // must stay solid so liquids settle and sleep instead of sloshing.
        constexpr int dirs[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& d : dirs) {
            const int nx = px + d[0], ny = py + d[1];
            if (!grid.inBounds(nx, ny)) continue;
            if (fastLayer) {
                const Material nm = fastLayer->materialAt(nx - fastOx, ny - fastOy);
                if (nm == Material{}) return true;
                if (isGas(nm)) {
                    const auto* np = particles_.get(fastLayer->at(nx - fastOx, ny - fastOy));
                    if (np && !np->compressed) return true;
                }
            } else {
                const auto nh = gridAt(nx, ny);
                if (!nh) return true;
                const auto* np = particles_.get(nh);
                if (np && isFreeGas(*np)) return true;
            }
        }
        return false;
    };
    const auto canDisplaceInto = [&](int px, int py) {
        if (!grid.inBounds(px, py)) return false;
        if (fastLayer && !powder) {
            const Material m = fastLayer->materialAt(px - fastOx, py - fastOy);
            if (m == Material{}) return true;
            if (isGas(m)) {
                const auto* p = particles_.get(fastLayer->at(px - fastOx, py - fastOy));
                return p && !p->compressed;
            }
            if (!isLiquid(m) && !isSolid(m) && m != Material::Clay &&
                properties(m).density < ownDensity && isFloatingSurfacePowder(px, py)) {
                const auto* p = particles_.get(fastLayer->at(px - fastOx, py - fastOy));
                return p && p->solidGroup == 0 && p->membraneId == 0 &&
                       !(p->lifeId != 0 && static_cast<SpeciesId>(p->lifeSpecies) == SpeciesId::Balloon);
            }
            return false;
        }
        const auto h = gridAt(px, py);
        if (!h) return true;
        const auto* p = particles_.get(h);
        if (!p) return false;
        if (isFreeGas(*p)) return true;
        if (powder) return isLiquidLike(*p);
        return !isLiquidLike(*p) && !isSolid(p->material) && p->material != Material::Clay &&
               p->solidGroup == 0 && p->membraneId == 0 &&
               !(p->lifeId != 0 && static_cast<SpeciesId>(p->lifeSpecies) == SpeciesId::Balloon) &&
               properties(p->material).density < ownDensity &&
               isFloatingSurfacePowder(px, py);
    };
    if (mode == SearchMode::Surface && std::none_of(NeighborOffsets.begin(), NeighborOffsets.end(), [&](auto offset) {
        return canDisplaceInto(x + offset[0], y + offset[1]);
    })) return false;

    auto& failed = sorting ? particle.failedSort : particle.failedSurface;
    const bool cacheable = !powder && !displacing;
    if (cacheable) {
        const auto& gf = planetoid_.field;
        const bool isolatedGrid = !gf.tool.sign && particle.owner >= 0 &&
            particle.owner < int(gf.grids.size()) &&
            gf.grids[particle.owner].nearby.size() <= 1 && !gf.grids[particle.owner].blendLeft;
        const bool clean = isolatedGrid
            ? grid.tilesUnchanged(x, y, maxDistance + 3, failed, !sorting && particle.vacancyOnly)
            : grid.unchanged(x, y, maxDistance + 3, failed, !sorting && particle.vacancyOnly);
        if (clean) return false;
    }

    // A swap can extend a chain that stopped at a different material.
    // Otherwise a failed surface search needs a vacancy or field change.
    bool materialBoundary = false;
    struct Cell { int x, y; };
    struct Path {
        std::size_t chainSize = 0;
        std::array<ParticleHandle, MaxLiquidSearchDistance + 1> chainHandles;
        std::array<Cell, MaxLiquidSearchDistance + 1> chainCells;
        Cell destination{};
    };
    Path best;
    int bestDistance = maxDistance + 1;
    const auto local = radialSample(x, y, planetoid_);
    const float radius = local.distance;
    const bool repelled = repelledByGravity(particle.material);
    const float height = repelled ? -local.potential : local.potential;
    if (radius < 1 || !local.strength) return false;
    // Fast inline potential when a single gravity source governs the entire
    // search neighborhood (no tool, no field blending, exclusive or solo grid).
    const auto& gfield = planetoid_.field;
    const int frame = planetoid_.materialFrame;
    const GravityGrid* soloGrid = nullptr;
    if (!gfield.tool.sign && frame >= 0) {
        const auto& fg = gfield.grids[frame];
        if ((gfield.grids.size() == 1 && !fg.blendLeft) ||
            std::max(std::abs(x + 0.5f - fg.center.x), std::abs(y + 0.5f - fg.center.y)) + maxDistance + 3 < fg.exclusiveRadius)
            soloGrid = &fg;
    }
    const float soloOx = soloGrid ? soloGrid->origin().x : 0.f;
    const float soloOy = soloGrid ? soloGrid->origin().y : 0.f;
    const float soloRange = soloGrid ? float(soloGrid->rail.range) : 0.f;
    const float soloRange2 = soloRange * soloRange;
    const float soloStrength = soloGrid ? soloGrid->rail.strength : 0.f;
    const float soloInvRange = soloRange > 0 ? 1.f / soloRange : 0.f;
    const Vec2 soloFramePull = (soloGrid && soloGrid->natural()) ? soloGrid->framePull : Vec2{};
    const float soloCx = soloGrid ? float(soloGrid->center.x) : 0.f;
    const float soloCy = soloGrid ? float(soloGrid->center.y) : 0.f;
    // When governed by a single un-accelerated attractive source (99% of cases),
    // potential is strictly monotonically increasing with d^2 inside soloRange,
    // allowing sqrt-free d^2 comparisons in the 8-neighbor exit loop.
    const bool monoD2 = soloGrid && !repelled && soloRange > 0.f && soloStrength > 0.f &&
                        !soloFramePull.x && !soloFramePull.y;
    const auto potToD2 = [&](float pot) -> float {
        if (pot >= 0.f) return soloRange2;
        const float rem = std::sqrt(std::max(0.f, -2.f * pot * soloRange / soloStrength));
        const float r = std::max(0.f, soloRange - rem);
        return r * r;
    };
    const auto fastPotential = [&](int px, int py) -> float {
        if (soloGrid) {
            const float sx = px + 0.5f, sy = py + 0.5f;
            const float dx = soloOx - sx, dy = soloOy - sy;
            const float d2 = dx * dx + dy * dy;
            float pot = 0.f;
            if (!soloRange || d2 < soloRange2) {
                const float d = std::sqrt(d2);
                const float force = soloRange ? soloStrength * (1.f - d * soloInvRange) : soloStrength;
                pot = soloRange ? -0.5f * force * (soloRange - d) : d;
            }
            if (soloFramePull.x || soloFramePull.y)
                pot += soloFramePull.x * (sx - soloCx) + soloFramePull.y * (sy - soloCy);
            return repelled ? -pot : pot;
        }
        return materialPotential(px, py, planetoid_, particle.material);
    };
    // Follow the local tangent in a combined field. The true potential,
    // not the probe circle, decides whether an exit is downhill.
    const auto center = field().grids.empty() && !field().tool.sign ? planetoid_.gravityCenter
        : Vec2{x + 0.5f + radius * local.x, y + 0.5f + radius * local.y};
    const MaterialProperties ownProps = properties(particle.material);
    const auto lighterLiquidAt = [&](int px, int py) {
        const Material m = fastLayer->materialAt(px - fastOx, py - fastOy);
        if (m == Material{} || (!isLiquid(m) && !isGas(m))) return false;
        if (properties(m).density >= ownProps.density) return false;
        if (isGas(m)) {
            const auto* p = particles_.get(fastLayer->at(px - fastOx, py - fastOy));
            return p && p->compressed;
        }
        return true;
    };
    const auto lighterNeighbor = [&](ParticleHandle h) {
        const auto* other = particles_.get(h);
        if (!other || other->material == Material::Clay || isSolid(other->material) ||
            isLiquidLike(*other) != isLiquidLike(particle)) return false;
        const auto target = properties(other->material);
        if (target.density >= ownProps.density) return false;
        if (!powder) return true;
        // Near the core, gravity turns appreciably across a short exchange.
        // Discount paths that flatten out at the destination so a barely
        // downhill arc cannot keep carrying grains around the center.
        const auto g = materialGravity(other->x(), other->y(), planetoid_,other->material);
        const float exitDrop = g.x * (other->x() - x) + g.y * (other->y() - y);
        return !powderCooling(*other) &&
               powderExchangeAllowed(ownProps, target, std::lerp(height - g.potential, exitDrop, settings_.powderExitWeight / 100.0f),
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
            const auto next = gridAt(nx, ny);
            if (next && !canDisplaceInto(nx, ny)) {
                const auto* other = particles_.get(next);
                if (sorting && lighterNeighbor(next) &&
                    fastPotential(nx,ny) < height) {
                    path.destination = previous;
                    best.chainSize = path.chainSize;
                    best.destination = path.destination;
                    std::copy_n(path.chainHandles.data(), path.chainSize, best.chainHandles.data());
                    std::copy_n(path.chainCells.data(), path.chainSize, best.chainCells.data());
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
            bool found = corridor && fastPotential(path.destination.x,path.destination.y) < lowest;
            if (monoD2) {
                float lowestD2 = potToD2(lowest);
                for (const auto& offset : NeighborOffsets) {
                    const int ex = nx + offset[0], ey = ny + offset[1];
                    if (probed && std::abs(ex - prior.x) <= 1 && std::abs(ey - prior.y) <= 1) continue;
                    if (sorting) {
                        if (fastLayer && !powder) {
                            if (!lighterLiquidAt(ex, ey)) continue;
                        } else if (!lighterNeighbor(gridAt(ex, ey))) continue;
                    } else if (!canDisplaceInto(ex, ey)) continue;
                    const float ddx = soloOx - (ex + 0.5f), ddy = soloOy - (ey + 0.5f);
                    const float d2 = ddx * ddx + ddy * ddy;
                    if (d2 >= lowestD2) continue;
                    lowestD2 = d2;
                    if (!corridor) path.destination = {ex, ey};
                    found = true;
                }
            } else {
                for (const auto& offset : NeighborOffsets) {
                    const int ex = nx + offset[0], ey = ny + offset[1];
                    // Overlapping 3x3 probes already rejected these exits.
                    // Entering an empty corridor can only tighten the cutoff.
                    if (probed && std::abs(ex-prior.x)<=1 && std::abs(ey-prior.y)<=1) continue;
                    if (sorting) {
                        if (fastLayer && !powder) {
                            if (!lighterLiquidAt(ex, ey)) continue;
                        } else if (!lighterNeighbor(gridAt(ex, ey))) continue;
                    } else if (!canDisplaceInto(ex, ey)) continue;
                    const float r = fastPotential(ex,ey);
                    if (r >= lowest) continue;
                    lowest = r;
                    if (!corridor) path.destination = {ex, ey};
                    found = true;
                }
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
                best.chainSize = path.chainSize;
                best.destination = path.destination;
                std::copy_n(path.chainHandles.data(), path.chainSize, best.chainHandles.data());
                std::copy_n(path.chainCells.data(), path.chainSize, best.chainCells.data());
                bestDistance = distance;
                break;
            }
        }
    }
    if (!best.chainSize) {
        // 0.33.2 Plant Percolation: liquids trapped behind living plant stems (Grass, Flowers,
        // Trees, Mushrooms, Moss) occasionally percolate across 1-3 plant pixels when an open
        // cell on the other side lies downhill or joins a pool of the same liquid!
        if (!powder && !sorting && !organisms_.empty() &&
            ((tickCount_ + static_cast<std::uint64_t>(handle)) % 12U) == 0U) {
            const int px = particle.x(), py = particle.y();
            const FieldSample gNow = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
            if (gNow.strength > 0.01f) {
                const int gx = (std::abs(gNow.x) > 0.35f) ? (gNow.x > 0.0f ? 1 : -1) : 0;
                const int gy = (std::abs(gNow.y) > 0.35f) ? (gNow.y > 0.0f ? 1 : -1) : 0;
                const int tx1 = -gy, ty1 = gx;
                const Cell dirs[3] = {{gx, gy}, {tx1, ty1}, {-tx1, -ty1}};
                const float herePot = materialPotential(px, py, planetoid_, particle.material);
                for (Cell d : dirs) {
                    if (d.x == 0 && d.y == 0) continue;
                    const int ax = px + d.x, ay = py + d.y;
                    if (!grid.inBounds(ax, ay)) continue;
                    const auto* aq = particles_.get(grid.at(ax, ay));
                    if (!aq || aq->lifeId == 0) continue;
                    const auto sp = static_cast<SpeciesId>(aq->lifeSpecies);
                    if (sp == SpeciesId::Balloon || sp == SpeciesId::Kelp) continue;
                    for (int step = 2; step <= 4; ++step) {
                        const int ex = px + d.x * step, ey = py + d.y * step;
                        if (!grid.inBounds(ex, ey)) break;
                        const ParticleHandle eh = grid.at(ex, ey);
                        const auto* eq = eh ? particles_.get(eh) : nullptr;
                        if (eq && eq->lifeId != 0) continue; // still inside plant body
                        if (eq && !isFreeGas(*eq)) break;    // hit solid terrain/other liquid
                        const float destPot = materialPotential(ex, ey, planetoid_, particle.material);
                        bool touchesPool = false;
                        for (Cell nd : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                            const int qx = ex + nd.x, qy = ey + nd.y;
                            if (!grid.inBounds(qx, qy)) continue;
                            if (const auto* nq = particles_.get(grid.at(qx, qy));
                                nq && nq->material == particle.material && nq != &particle) {
                                touchesPool = true;
                                break;
                            }
                        }
                        if (destPot < herePot - 0.15f || (touchesPool && destPot <= herePot + 0.5f)) {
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
