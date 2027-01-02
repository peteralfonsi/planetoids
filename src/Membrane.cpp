#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <vector>

namespace sim {

namespace {

// Build the closed 1-px-thick circular ring of integer offsets for radius `r`.
std::vector<Cell> makeRingOffsets(int r) {
    std::vector<Cell> out;
    const float rMin = float(r) - 0.55f;
    const float rMax = float(r) + 0.55f;
    const float rMin2 = rMin * rMin;
    const float rMax2 = rMax * rMax;
    for (int dy = -r - 1; dy <= r + 1; ++dy) {
        for (int dx = -r - 1; dx <= r + 1; ++dx) {
            const float d2 = float(dx * dx + dy * dy);
            if (d2 >= rMin2 && d2 <= rMax2) out.push_back({dx, dy});
        }
    }
    return out;
}

} // namespace

void Simulation::detachFromMembrane(ParticleHandle handle, Particle& particle) {
    const std::uint32_t mid = particle.membraneId;
    if (mid == 0) return;
    particle.membraneId = 0;
    particle.membraneShell = false;
    for (auto& m : membranes_) {
        if (m.id != mid) continue;
        auto eraseFrom = [&](std::vector<ParticleHandle>& vec) {
            for (std::size_t i = 0; i < vec.size(); ++i) {
                if (vec[i] == handle) {
                    vec[i] = vec.back();
                    vec.pop_back();
                    return;
                }
            }
        };
        eraseFrom(m.shell);
        eraseFrom(m.cargo);
        break;
    }
}

void Simulation::popMembrane(Membrane& m) {
    const int cx = int(std::lround(m.cx));
    const int cy = int(std::lround(m.cy));
    if (planetoid_.grid.inBounds(cx, cy)) {
        pressure_.addPressure(cx, cy, 4.5f);
    }
    auto releaseList = [&](std::vector<ParticleHandle>& list, bool isShell) {
        for (ParticleHandle h : list) {
            auto* p = particles_.get(h);
            if (!p || p->membraneId != m.id) continue;
            p->membraneId = 0;
            p->membraneShell = false;
            p->blockedTicks = 0;
            if (isShell) {
                if ((m.ephemeral && (rng_() % 100U) < 95U) ||
                    (!m.ephemeral && m.popKeepPct < 100U && (rng_() % 100U) >= m.popKeepPct)) {
                    eraseAt(p->x(), p->y());
                    continue;
                }
                const float dx = float(p->x()) - m.cx;
                const float dy = float(p->y()) - m.cy;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                p->vx = std::clamp(m.vx + (dx / d) * 0.35f, -2.0f, 2.0f);
                p->vy = std::clamp(m.vy + (dy / d) * 0.35f, -2.0f, 2.0f);
            } else {
                p->vx = std::clamp(m.vx * 0.6f, -2.0f, 2.0f);
                p->vy = std::clamp(m.vy * 0.6f, -2.0f, 2.0f);
            }
            if (natural_ && !field().grids.empty()) {
                const int targetOwner = field().owner(p->x(), p->y());
                if (targetOwner != p->owner) planetoid_.grid.transfer(*p, h, targetOwner);
            }
            planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
            planetoid_.grid.disturb(p->x(), p->y(), p->owner);
            scheduleUnfused(h, *p);
        }
        list.clear();
    };
    // Strictly conserve soap mass on pop: discard any temporary ellipse-stretch pixels first.
    if (m.conservedShellMass > 0 && m.shell.size() > m.conservedShellMass) {
        while (m.shell.size() > m.conservedShellMass) {
            const ParticleHandle h = m.shell.back();
            m.shell.pop_back();
            if (auto* p = particles_.get(h)) {
                planetoid_.grid.remove(*p, h);
                particles_.destroy(h);
            }
        }
    }
    releaseList(m.shell, true);
    releaseList(m.cargo, false);
    ++visualRevision_;
}

bool Simulation::spawnBubble(int cx, int cy, int radius, Material material) {
    const auto st = surfaceTensionProperties(material);
    if (!st.enabled) return false;
    const int r = std::clamp(radius, 3, 18);
    auto& grid = planetoid_.grid;
    if (!grid.inBounds(cx - r - 1, cy - r - 1) || !grid.inBounds(cx + r + 1, cy + r + 1)) return false;

    const auto ring = makeRingOffsets(r);
    if (ring.empty()) return false;

    // Ensure the ring perimeter is mostly clear (non-gas obstacles cannot be overwritten).
    int blocked = 0;
    for (Cell d : ring) {
        const ParticleHandle h = grid.at(cx + d.x, cy + d.y);
        if (!h) continue;
        const auto* p = particles_.get(h);
        if (p && !isFreeGas(*p) && p->material != material) ++blocked;
    }
    if (blocked * 4 > int(ring.size())) return false;

    Membrane m;
    m.id = nextMembraneId_++;
    if (nextMembraneId_ == 0) nextMembraneId_ = 1;
    m.material = material;
    m.cx = float(cx);
    m.cy = float(cy);
    m.radius = r;
    m.wanderAngle = float(rng_() % 360U) * (std::numbers::pi_v<float> / 180.0f);
    {
        const int o = field().owner(cx, cy);
        m.originBody = (o >= 0 && o < int(field().grids.size())) ? field().grids[o].body : 0ULL;
    }

    // 1. Place shell pixels on the free layer (owner = -1) so bubbles glide across planetoids.
    for (Cell d : ring) {
        const int wx = cx + d.x, wy = cy + d.y;
        const ParticleHandle existing = grid.at(wx, wy);
        ParticleHandle h = 0;
        if (existing) {
            auto* q = particles_.get(existing);
            if (!q) continue;
            if (q->material == material && q->membraneId == 0) {
                if (q->owner != -1) grid.transfer(*q, existing, -1);
                h = existing;
            } else if (isFreeGas(*q)) {
                displaceFreeGasAt(wx, wy, material);
                if (!grid.at(wx, wy)) {
                    const std::uint32_t seed = rng_();
                    h = particles_.create(material, wx, wy, seed);
                    auto* p = particles_.get(h);
                    p->place(wx, wy, -1, nullptr);
                    if (!grid.insert(*p, h, -1)) { particles_.destroy(h); h = 0; }
                }
            } else {
                continue;
            }
        } else {
            const std::uint32_t seed = rng_();
            h = particles_.create(material, wx, wy, seed);
            auto* p = particles_.get(h);
            p->place(wx, wy, -1, nullptr);
            if (!grid.insert(*p, h, -1)) { particles_.destroy(h); h = 0; }
        }
        if (h) {
            if (auto* p = particles_.get(h)) {
                p->membraneId = m.id;
                p->membraneShell = true;
                m.shell.push_back(h);
            }
        }
    }
    if (m.shell.size() < 8) {
        popMembrane(m);
        return false;
    }
    m.initialShellCount = m.shell.size();
    m.conservedShellMass = m.shell.size();

    // 2. Capture any interior particles (strictly inside ring) as zero-G cargo!
    const float innerR2 = (float(r) - 0.6f) * (float(r) - 0.6f);
    for (int dy = -r + 1; dy <= r - 1; ++dy) {
        for (int dx = -r + 1; dx <= r - 1; ++dx) {
            if (float(dx * dx + dy * dy) >= innerR2) continue;
            const int wx = cx + dx, wy = cy + dy;
            const ParticleHandle h = grid.at(wx, wy);
            if (!h) continue;
            auto* p = particles_.get(h);
            if (!p || isSolid(p->material) || p->solidGroup != 0 || p->membraneId != 0) continue;
            if (p->owner != -1) grid.transfer(*p, h, -1);
            p->membraneId = m.id;
            p->membraneShell = false;
            p->vx = p->vy = p->motionX = p->motionY = 0.0f;
            m.cargo.push_back(h);
        }
    }

    // 3. Give newly blown bubble a gentle buoyant float off local gravity (or gentle drift in space).
    const FieldSample g = gravityAt(m.cx, m.cy);
    if (g.strength > 0.0f && st.buoyant) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        const float ux = -g.x / gm, uy = -g.y / gm;
        const float tang = float(int(rng_() % 21U) - 10) * 0.018f;
        m.vx = ux * 0.24f - uy * tang;
        m.vy = uy * 0.24f + ux * tang;
    } else {
        const float ang = (float(rng_() % 360U)) * (std::numbers::pi_v<float> / 180.0f);
        m.vx = std::cos(ang) * 0.14f;
        m.vy = std::sin(ang) * 0.14f;
    }

    hasMembraneLiquid_ = true;
    membranes_.push_back(std::move(m));
    ++visualRevision_;
    return true;
}

bool Simulation::tryShiftMembrane(Membrane& m, int dx, int dy) {
    if (dx == 0 && dy == 0) return false;
    auto& grid = planetoid_.grid;

    struct Entry { ParticleHandle h; int ox, oy, nx, ny; };
    std::vector<Entry> moves;
    moves.reserve(m.shell.size() + m.cargo.size());

    auto collectAndCheck = [&](const std::vector<ParticleHandle>& list) -> bool {
        for (ParticleHandle h : list) {
            const auto* p = particles_.get(h);
            if (!p) continue;
            const int ox = p->x(), oy = p->y();
            const int nx = ox + dx, ny = oy + dy;
            if (!grid.inBounds(nx, ny)) return false;
            const ParticleHandle th = grid.at(nx, ny);
            if (th) {
                const auto* q = particles_.get(th);
                if (!q) return false;
                const bool passable = (q->membraneId == m.id) || isFreeGas(*q) ||
                                      (q->material == m.material && q->membraneId == 0);
                if (!passable) return false;
            }
            moves.push_back({h, ox, oy, nx, ny});
        }
        return true;
    };

    if (!collectAndCheck(m.shell) || !collectAndCheck(m.cargo)) return false;
    if (moves.empty()) return false;

    // 1. Vacate all participating cells.
    for (const auto& e : moves) {
        if (auto* p = particles_.get(e.h)) grid.remove(*p, e.h);
    }

    // 2. Remove any free gas at destination cells.
    struct Displaced { ParticleHandle h; int oldOwner; };
    std::vector<Displaced> displaced;
    for (const auto& e : moves) {
        const ParticleHandle th = grid.at(e.nx, e.ny);
        if (th) {
            if (auto* q = particles_.get(th)) {
                displaced.push_back({th, q->owner});
                grid.remove(*q, th);
            }
        }
    }

    // 3. Re-insert shell + cargo at shifted positions in free layer (-1).
    for (const auto& e : moves) {
        if (auto* p = particles_.get(e.h)) {
            p->place(e.nx, e.ny, -1, nullptr);
            if (!grid.insert(*p, e.h, -1)) {
                // Fallback: restore at original cell if anything unexpected occurred
                p->place(e.ox, e.oy, -1, nullptr);
                grid.insert(*p, e.h, -1);
            }
        }
    }

    // 4. Relocate displaced particles into newly vacated trailing cells; NEVER leave any
    //    displaced particle orphaned off the grid (which would throw "Missing layer cell").
    std::size_t di = 0;
    for (const auto& e : moves) {
        if (di >= displaced.size()) break;
        if (grid.at(e.ox, e.oy) != 0) continue;
        if (auto* q = particles_.get(displaced[di].h)) {
            q->place(e.ox, e.oy, -1, nullptr);
            if (!grid.insert(*q, displaced[di].h, displaced[di].oldOwner)) {
                q->place(e.ox, e.oy, -1, nullptr);
                if (!grid.insert(*q, displaced[di].h, -1)) continue;
            }
            grid.layer(q->owner).disturb(q->local.x, q->local.y);
            ++di;
        } else {
            ++di;
        }
    }
    while (di < displaced.size()) {
        const ParticleHandle dh = displaced[di++].h;
        auto* q = particles_.get(dh);
        if (!q) continue;
        bool placed = false;
        const int bx = int(std::lround(m.cx)), by = int(std::lround(m.cy));
        for (int r = m.radius + 1; r <= m.radius + 4 && !placed; ++r) {
            for (int dy = -r; dy <= r && !placed; ++dy) {
                for (int dx = -r; dx <= r && !placed; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int wx = bx + dx, wy = by + dy;
                    if (!grid.inBounds(wx, wy) || grid.at(wx, wy)) continue;
                    q->place(wx, wy, -1, nullptr);
                    if (grid.insert(*q, dh, -1)) {
                        grid.layer(q->owner).disturb(q->local.x, q->local.y);
                        placed = true;
                    }
                }
            }
        }
        if (!placed) particles_.destroy(dh);
    }

    m.cx += float(dx);
    m.cy += float(dy);
    ++visualRevision_;
    return true;
}

void Simulation::reshapeMembrane(Membrane& m) {
    const std::size_t n = m.shell.size();
    if (n < 12) return;
    const std::size_t baseMass = m.conservedShellMass > 0 ? m.conservedShellMass : n;
    auto& grid = planetoid_.grid;

    const float rx = std::max(3.0f, float(m.radius) * m.aspect);
    const float ry = std::max(3.0f, float(m.radius) / m.aspect);
    const float ca = std::cos(m.squishAngle);
    const float sa = std::sin(m.squishAngle);
    const int lim = int(std::ceil(std::max(rx, ry))) + 1;
    const int cx = int(std::lround(m.cx));
    const int cy = int(std::lround(m.cy));

    // Try a few Euclidean shell thicknesses to find a strictly watertight (every cell
    // has >=2 8-connected neighbors!) closed elliptical ring closest to `baseMass` (±6 pixels).
    // Comparing against `baseMass` (original circular perimeter) ensures bubbles can NEVER
    // drift in pixel count and get stuck as stretched ellipses.
    std::vector<Cell> bestRing;
    int bestDiff = 9999;
    const float invRx2 = 1.0f / (rx * rx);
    const float invRy2 = 1.0f / (ry * ry);
    for (float halfThick : {0.58f, 0.52f, 0.64f, 0.70f}) {
        std::vector<Cell> cand;
        cand.reserve(baseMass + 8);
        for (int dy = -lim; dy <= lim; ++dy) {
            for (int dx = -lim; dx <= lim; ++dx) {
                const float lx = float(dx) * ca + float(dy) * sa;
                const float ly = -float(dx) * sa + float(dy) * ca;
                const float f = lx * lx * invRx2 + ly * ly * invRy2 - 1.0f;
                const float grad = 2.0f * std::hypot(lx * invRx2, ly * invRy2);
                if (grad > 1e-4f && std::abs(f) / grad <= halfThick) {
                    cand.push_back({cx + dx, cy + dy});
                }
            }
        }
        // Verify candidate ring is strictly watertight (every cell has >= 2 8-connected neighbors).
        bool watertight = cand.size() >= 12;
        if (watertight) {
            for (std::size_t i = 0; i < cand.size(); ++i) {
                int adj = 0;
                for (std::size_t j = 0; j < cand.size(); ++j) {
                    if (i != j && std::abs(cand[i].x - cand[j].x) <= 1 && std::abs(cand[i].y - cand[j].y) <= 1) {
                        if (++adj >= 2) break;
                    }
                }
                if (adj < 2) { watertight = false; break; }
            }
        }
        if (!watertight) continue;
        const int diff = std::abs(int(cand.size()) - int(baseMass));
        if (diff < bestDiff) {
            bestDiff = diff;
            bestRing = std::move(cand);
            if (diff == 0) break;
        }
    }
    if (bestRing.size() < 12 || bestDiff > 6) return;

    // Check all enclosed cargo against the new ellipse. If any cargo pixels sit on/outside
    // the new inner boundary, squish them into open interior cells of the new ellipse so
    // cargo-carrying bubbles still wobble freely whenever there is room inside!
    const float innerRx = std::max(1.5f, rx - 0.70f);
    const float innerRy = std::max(1.5f, ry - 0.70f);
    const float invInnerRx2 = 1.0f / (innerRx * innerRx);
    const float invInnerRy2 = 1.0f / (innerRy * innerRy);
    auto inBestRing = [&](int x, int y) {
        for (Cell rCell : bestRing) {
            if (rCell.x == x && rCell.y == y) return true;
        }
        return false;
    };

    struct CargoMove { ParticleHandle h; int ox, oy, nx, ny; };
    std::vector<CargoMove> cargoMoves;
    for (ParticleHandle ch : m.cargo) {
        const auto* cp = particles_.get(ch);
        if (!cp) continue;
        const int px = cp->x(), py = cp->y();
        const float dx = float(px - cx);
        const float dy = float(py - cy);
        const float lx = dx * ca + dy * sa;
        const float ly = -dx * sa + dy * ca;
        if (lx * lx * invInnerRx2 + ly * ly * invInnerRy2 >= 1.0f || inBestRing(px, py)) {
            cargoMoves.push_back({ch, px, py, px, py});
        }
    }

    if (!cargoMoves.empty()) {
        std::vector<Cell> openInterior;
        for (int dy = -lim + 1; dy <= lim - 1; ++dy) {
            for (int dx = -lim + 1; dx <= lim - 1; ++dx) {
                const float lx = float(dx) * ca + float(dy) * sa;
                const float ly = -float(dx) * sa + float(dy) * ca;
                if (lx * lx * invInnerRx2 + ly * ly * invInnerRy2 >= 1.0f) continue;
                const int wx = cx + dx, wy = cy + dy;
                if (!grid.inBounds(wx, wy) || inBestRing(wx, wy)) continue;
                const ParticleHandle occ = grid.at(wx, wy);
                if (occ) {
                    const auto* q = particles_.get(occ);
                    // Only empty cells, free gas, or our own shell cells (which are about to vacate) are open.
                    if (!q) continue;
                    const bool vacatingShell = (q->membraneId == m.id && q->membraneShell);
                    if (!vacatingShell && !isFreeGas(*q)) continue;
                }
                openInterior.push_back({wx, wy});
            }
        }
        // If there genuinely isn't enough room inside the deformed ellipse for the cargo, skip this wobble.
        if (openInterior.size() < cargoMoves.size()) return;
        for (auto& cm : cargoMoves) {
            std::size_t bestIdx = 0;
            int bestD2 = 1e9;
            for (std::size_t i = 0; i < openInterior.size(); ++i) {
                const int d2 = (openInterior[i].x - cm.ox) * (openInterior[i].x - cm.ox) +
                               (openInterior[i].y - cm.oy) * (openInterior[i].y - cm.oy);
                if (d2 < bestD2) { bestD2 = d2; bestIdx = i; }
            }
            cm.nx = openInterior[bestIdx].x;
            cm.ny = openInterior[bestIdx].y;
            openInterior[bestIdx] = openInterior.back();
            openInterior.pop_back();
        }
    }

    auto isMovingCargo = [&](ParticleHandle h) {
        for (const auto& cm : cargoMoves) if (cm.h == h) return true;
        return false;
    };

    // Verify all destination ring cells are in bounds and unobstructed.
    // 0.37.3 If loose external powder/liquid rests on a destination cell, plan to push it 1-2 px
    // outward away from the bubble center so powder never freezes a wiggling bubble elongated!
    struct PowderPush { ParticleHandle h; int ox, oy, nx, ny; float pushX, pushY; };
    std::vector<PowderPush> powderPushes;
    auto pushDstTaken = [&](int x, int y) {
        for (const auto& pp : powderPushes) if (pp.nx == x && pp.ny == y) return true;
        return false;
    };
    for (Cell dst : bestRing) {
        if (!grid.inBounds(dst.x, dst.y)) return;
        const ParticleHandle occ = grid.at(dst.x, dst.y);
        if (occ) {
            const auto* q = particles_.get(occ);
            if (!q) return;
            if (q->membraneId == m.id) {
                if (!q->membraneShell && !isMovingCargo(occ)) return;
                continue;
            }
            if (isFreeGas(*q)) continue;
            // Loose external powder/liquid: try pushing 1-2 px radially outward off the membrane!
            if (q->membraneId == 0 && q->solidGroup == 0 && q->lifeId == 0 && !isSolid(q->material)) {
                const float rdx = float(dst.x - cx), rdy = float(dst.y - cy);
                const float rlen = std::max(1.0f, std::hypot(rdx, rdy));
                const float ux = rdx / rlen, uy = rdy / rlen;
                const int ox1 = std::clamp(int(std::lround(ux)), -1, 1);
                const int oy1 = std::clamp(int(std::lround(uy)), -1, 1);
                const int tx1 = -oy1, ty1 = ox1;
                const std::array<Cell, 7> tries{{
                    {dst.x + ox1, dst.y + oy1},
                    {dst.x + ox1 + tx1, dst.y + oy1 + ty1},
                    {dst.x + ox1 - tx1, dst.y + oy1 - ty1},
                    {dst.x + ox1 * 2, dst.y + oy1 * 2},
                    {dst.x + tx1, dst.y + ty1},
                    {dst.x - tx1, dst.y - ty1},
                    {dst.x + ox1 * 2 + tx1, dst.y + oy1 * 2 + ty1}
                }};
                bool foundPush = false;
                for (Cell cand : tries) {
                    if (!grid.inBounds(cand.x, cand.y) || inBestRing(cand.x, cand.y) || pushDstTaken(cand.x, cand.y)) continue;
                    const ParticleHandle ch = grid.at(cand.x, cand.y);
                    if (ch) {
                        const auto* cq = particles_.get(ch);
                        if (!cq || !isFreeGas(*cq)) continue;
                    }
                    powderPushes.push_back({occ, dst.x, dst.y, cand.x, cand.y, ux, uy});
                    foundPush = true;
                    break;
                }
                if (foundPush) continue;
            }
            return;
        }
    }

    // 0b. Push any loose external powder/liquid off the destination ring first!
    for (const auto& pp : powderPushes) {
        auto* q = particles_.get(pp.h);
        if (!q || q->x() != pp.ox || q->y() != pp.oy) continue;
        if (const ParticleHandle ch = grid.at(pp.nx, pp.ny)) {
            if (auto* cq = particles_.get(ch); cq && isFreeGas(*cq)) {
                displaceFreeGasAt(pp.nx, pp.ny, q->material);
            }
        }
        if (!grid.at(pp.nx, pp.ny) && grid.move(*q, pp.h, pp.nx, pp.ny)) {
            q->vx += pp.pushX * 0.45f;
            q->vy += pp.pushY * 0.45f;
            q->blockedTicks = 0;
            q->failedSort = 0;
            grid.disturb(pp.nx, pp.ny, q->owner);
            scheduleUnfused(pp.h, *q);
        } else {
            return;
        }
    }

    // 1. Vacate all current shell cells AND any rim cargo cells that are squishing inward.
    std::vector<Cell> oldCells;
    oldCells.reserve(n + cargoMoves.size());
    for (ParticleHandle h : m.shell) {
        if (auto* p = particles_.get(h)) {
            oldCells.push_back({p->x(), p->y()});
            grid.remove(*p, h);
        }
    }
    for (const auto& cm : cargoMoves) {
        if (auto* cp = particles_.get(cm.h)) {
            oldCells.push_back({cm.ox, cm.oy});
            grid.remove(*cp, cm.h);
        }
    }
    // 2. Collect free gas on destination ring cells and cargo-move destinations.
    struct Displaced { ParticleHandle h; int oldOwner; };
    std::vector<Displaced> displaced;
    for (Cell dst : bestRing) {
        const ParticleHandle occ = grid.at(dst.x, dst.y);
        if (occ) {
            if (auto* q = particles_.get(occ)) {
                displaced.push_back({occ, q->owner});
                grid.remove(*q, occ);
            }
        }
    }
    for (const auto& cm : cargoMoves) {
        const ParticleHandle occ = grid.at(cm.nx, cm.ny);
        if (occ) {
            if (auto* q = particles_.get(occ)) {
                displaced.push_back({occ, q->owner});
                grid.remove(*q, occ);
            }
        }
    }
    // 2b. Re-insert squished rim cargo cleanly inside the new ellipse.
    for (const auto& cm : cargoMoves) {
        if (auto* cp = particles_.get(cm.h)) {
            cp->place(cm.nx, cm.ny, -1, nullptr);
            if (grid.insert(*cp, cm.h, -1)) {
                grid.layer(cp->owner).disturb(cp->local.x, cp->local.y);
            } else {
                cp->place(cm.ox, cm.oy, -1, nullptr);
                if (!grid.insert(*cp, cm.h, -1)) particles_.destroy(cm.h);
            }
        }
    }
    // 3. Populate the new watertight elliptical ring, reusing existing shell handles.
    //    NEVER release surplus shell pixels into the world (that caused soap duplication trails!):
    //    temporary stretch pixels are destroyed when the bubble relaxes back toward a circle.
    std::vector<ParticleHandle> newShell;
    newShell.reserve(bestRing.size());
    const std::size_t reuse = std::min(m.shell.size(), bestRing.size());
    for (std::size_t i = 0; i < reuse; ++i) {
        const ParticleHandle h = m.shell[i];
        auto* p = particles_.get(h);
        if (!p) continue;
        p->place(bestRing[i].x, bestRing[i].y, -1, nullptr);
        if (grid.insert(*p, h, -1)) {
            newShell.push_back(h);
            grid.layer(p->owner).disturb(p->local.x, p->local.y);
        } else {
            particles_.destroy(h);
        }
    }
    // Destroy surplus temporary stretch pixels cleanly (zero soap shedding/duplication!).
    for (std::size_t i = reuse; i < m.shell.size(); ++i) {
        particles_.destroy(m.shell[i]);
    }
    // Create temporary thin-film pixels only for the stretched perimeter (strictly bounded by baseMass + 6).
    for (std::size_t i = reuse; i < bestRing.size(); ++i) {
        const ParticleHandle h = particles_.create(m.material, bestRing[i].x, bestRing[i].y, rng_());
        auto* p = particles_.get(h);
        p->place(bestRing[i].x, bestRing[i].y, -1, nullptr);
        if (grid.insert(*p, h, -1)) {
            p->membraneId = m.id;
            p->membraneShell = true;
            newShell.push_back(h);
            grid.layer(p->owner).disturb(p->local.x, p->local.y);
        } else {
            particles_.destroy(h);
        }
    }
    m.shell = std::move(newShell);
    m.initialShellCount = m.shell.size();

    // 4. Relocate displaced free gas into vacated old cells; destroy if truly no room.
    std::size_t di = 0;
    for (Cell oc : oldCells) {
        if (di >= displaced.size()) break;
        if (grid.at(oc.x, oc.y) != 0) continue;
        if (auto* q = particles_.get(displaced[di].h)) {
            q->place(oc.x, oc.y, -1, nullptr);
            if (!grid.insert(*q, displaced[di].h, displaced[di].oldOwner)) {
                q->place(oc.x, oc.y, -1, nullptr);
                if (!grid.insert(*q, displaced[di].h, -1)) continue;
            }
            grid.layer(q->owner).disturb(q->local.x, q->local.y);
            ++di;
        } else {
            ++di;
        }
    }
    while (di < displaced.size()) {
        particles_.destroy(displaced[di++].h);
    }
    ++visualRevision_;
}

std::vector<Simulation::MembraneRenderInfo> Simulation::membraneRenderList() const {
    std::vector<MembraneRenderInfo> out;
    out.reserve(membranes_.size());
    for (const auto& m : membranes_) {
        if (m.shell.empty()) continue;
        out.push_back({
            m.cx, m.cy,
            std::max(2.5f, float(m.radius) * m.aspect),
            std::max(2.5f, float(m.radius) / m.aspect),
            m.squishAngle, m.age, m.id, m.material
        });
    }
    return out;
}

void Simulation::tryNucleateMembranes() {
    if (membranes_.size() >= 64 || membraneLiquidPool_.empty()) return;
    auto& grid = planetoid_.grid;

    // Lazily prune dead or phase-changed entries from membraneLiquidPool_.
    if ((tickCount_ % 128ULL) == 0ULL) {
        std::size_t write = 0;
        for (ParticleHandle h : membraneLiquidPool_) {
            const auto* p = particles_.get(h);
            if (p && surfaceTensionProperties(p->material).enabled)
                membraneLiquidPool_[write++] = h;
        }
        membraneLiquidPool_.resize(write);
        if (membraneLiquidPool_.empty()) { hasMembraneLiquid_ = false; return; }
    }

    // Sample directly from surface-tension liquid pixels (O(1) regardless of world size!).
    const int samples = std::min<int>(int(membraneLiquidPool_.size()), 24);
    int created = 0;
    for (int s = 0; s < samples && created < 2; ++s) {
        const ParticleHandle h = membraneLiquidPool_[rng_() % membraneLiquidPool_.size()];
        const auto* p = particles_.get(h);
        if (!p || p->membraneId != 0 || p->solidGroup != 0) continue;
        const auto st = surfaceTensionProperties(p->material);
        if (!st.enabled) continue;

        const int px = p->x(), py = p->y();
        // Check if this liquid pixel is on a surface (touching vacuum/gas) or airborne/scattered!
        Cell openDir{0, 0};
        int emptyNeighbors = 0;
        for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
            const int nx = px + d.x, ny = py + d.y;
            if (!grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = grid.at(nx, ny);
            const auto* nq = nh ? particles_.get(nh) : nullptr;
            if (!nh || (nq && isFreeGas(*nq))) {
                ++emptyNeighbors;
                if (openDir.x == 0 && openDir.y == 0) openDir = d;
            }
        }
        if (emptyNeighbors == 0) continue;

        const auto pr = pressure_.sample(px, py);
        const float windMag = std::hypot(pr.vx, pr.vy) + std::abs(pr.p) * 0.28f;
        const bool airborne = (p->vx * p->vx + p->vy * p->vy > 0.04f) || (emptyNeighbors >= 3);
        // Scattered/airborne soap (e.g. blown by wind or biological seed-puff pressure bursts)
        // forms bubbles MUCH more readily than calm ground pools!
        const int chance = airborne
            ? (260 + int(std::min(300.0f, windMag * 110.0f)))
            : (int(st.spontaneousPerMille) + int(std::min(220.0f, windMag * 65.0f)));
        if (int(rng_() % 1000U) >= chance) continue;

        // Measure local puddle depth inward from the surface along gravity (or opposite openDir)
        // so shallow calm pools mostly form small bubbles, while deep pools or wind form larger ones.
        float dirX = float(openDir.x), dirY = float(openDir.y);
        const FieldSample g = gravityAt(float(px), float(py));
        if (g.strength > 0.0f && st.buoyant) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            dirX = -g.x / gm;
            dirY = -g.y / gm;
        }
        int depth = 1;
        for (int step = 1; step <= 12; ++step) {
            const int ix = px - int(std::lround(dirX * float(step)));
            const int iy = py - int(std::lround(dirY * float(step)));
            if (!grid.inBounds(ix, iy)) break;
            const auto* iq = particles_.get(grid.at(ix, iy));
            if (iq && iq->material == p->material && iq->membraneId == 0) ++depth;
            else break;
        }

        // Pick a diverse target bubble radius scaled by puddle depth, wind, and surface tension strength.
        const int minR = std::max(4, st.minRadius - 1);
        const int strengthMaxR = std::max(minR, int(std::lround(float(st.maxRadius) * std::clamp(st.strength, 0.5f, 1.8f))));
        const int depthCapR = std::clamp(3 + depth + int(windMag * 4.0f), minR, strengthMaxR);
        // Bias toward medium-small bubbles with occasional big ones when depth or wind permits.
        const float u = float(rng_() % 1000U) / 1000.0f;
        int r = std::clamp(minR + int(std::lround(float(depthCapR - minR) * u * u)), minR, depthCapR);
        auto ring = makeRingOffsets(r);

        // Thin-film abiotic bubbles need only 10% of their ring perimeter in Soap pixels
        // (~90% fewer pixels than a full solid ring), and 90% of the shell evaporates on pop.
        auto neededForRing = [](std::size_t ringSz) -> std::size_t {
            return std::max<std::size_t>(1, (ringSz + 5U) / 10U);
        };
        std::size_t needSoap = neededForRing(ring.size());

        // Gather nearby free Soap pixels within radius 14!
        std::vector<ParticleHandle> poolSoap;
        poolSoap.reserve(needSoap + 4);
        for (int dy = -14; dy <= 14 && poolSoap.size() < needSoap; ++dy) {
            for (int dx = -14; dx <= 14 && poolSoap.size() < needSoap; ++dx) {
                if (dx * dx + dy * dy > 196) continue;
                const int wx = px + dx, wy = py + dy;
                if (!grid.inBounds(wx, wy)) continue;
                const ParticleHandle sh = grid.at(wx, wy);
                if (!sh) continue;
                const auto* sp = particles_.get(sh);
                if (sp && sp->material == p->material && sp->membraneId == 0 && sp->solidGroup == 0)
                    poolSoap.push_back(sh);
            }
        }
        // If the local soap puddle is tiny, downsize the bubble to fit the available soap!
        while (r > 4 && poolSoap.size() < needSoap) {
            --r;
            ring = makeRingOffsets(r);
            needSoap = neededForRing(ring.size());
        }
        if (poolSoap.size() < needSoap) continue;
        poolSoap.resize(needSoap);

        // Place bubble center cleanly off the surface (r + 3) so it doesn't scoop up its own soap pool!
        const int cx = px + int(std::lround(dirX * float(r + 3)));
        const int cy = py + int(std::lround(dirY * float(r + 3)));
        if (!grid.inBounds(cx - r - 1, cy - r - 1) || !grid.inBounds(cx + r + 1, cy + r + 1)) continue;

        // Verify the target ring is unobstructed by ANY non-gas particle (preventing insert collisions!).
        bool clear = true;
        for (Cell d : ring) {
            const ParticleHandle th = grid.at(cx + d.x, cy + d.y);
            if (!th) continue;
            const auto* tq = particles_.get(th);
            if (tq && !isFreeGas(*tq)) { clear = false; break; }
        }
        if (!clear) continue;

        // Pull the gathered Soap pixels into the closed ring and fill the remaining 90% thin film!
        const float srcTemp = p->temperature;
        Membrane m;
        m.id = nextMembraneId_++;
        if (nextMembraneId_ == 0) nextMembraneId_ = 1;
        m.material = p->material;
        m.cx = float(cx);
        m.cy = float(cy);
        m.radius = r;
        m.popKeepPct = 10; // 90% of thin-film shell evaporates on pop, matching the 10% consumed at formation
        m.wanderAngle = float(rng_() % 360U) * (std::numbers::pi_v<float> / 180.0f);
        {
            int o = field().owner(px, py);
            if (o < 0) o = field().owner(cx, cy);
            if (o < 0) {
                float bestD2 = 1e18f;
                for (int gi = 0; gi < int(field().grids.size()); ++gi) {
                    const auto& gg = field().grids[gi];
                    const float dx = float(cx) - float(gg.center.x);
                    const float dy = float(cy) - float(gg.center.y);
                    const float boxR = std::max(gg.inner(), float(gg.rail.range)) + 16.0f;
                    if (std::max(std::abs(dx), std::abs(dy)) <= boxR) {
                        const float d2 = dx * dx + dy * dy;
                        if (d2 < bestD2) { bestD2 = d2; o = gi; }
                    }
                }
            }
            m.originBody = (o >= 0 && o < int(field().grids.size())) ? field().grids[o].body : 0ULL;
        }

        // Remove gathered soap from their old cells first.
        for (ParticleHandle sh : poolSoap) {
            if (auto* sp = particles_.get(sh)) grid.remove(*sp, sh);
        }
        std::size_t idx = 0;
        for (Cell d : ring) {
            const int wx = cx + d.x, wy = cy + d.y;
            displaceFreeGasAt(wx, wy, m.material);
            ParticleHandle sh = 0;
            if (idx < poolSoap.size()) {
                sh = poolSoap[idx++];
            } else {
                const std::uint32_t seed = rng_();
                sh = particles_.create(m.material, wx, wy, seed);
                if (auto* np = particles_.get(sh)) np->temperature = srcTemp;
            }
            auto* sp = particles_.get(sh);
            if (!sp) continue;
            sp->place(wx, wy, -1, nullptr);
            if (grid.insert(*sp, sh, -1)) {
                sp->membraneId = m.id;
                sp->membraneShell = true;
                m.shell.push_back(sh);
            } else {
                if (idx <= poolSoap.size()) {
                    sp->place(px, py, -1, nullptr);
                    if (!grid.insert(*sp, sh, -1)) particles_.destroy(sh);
                } else {
                    particles_.destroy(sh);
                }
            }
        }
        if (m.shell.size() < 8) {
            popMembrane(m);
            continue;
        }
        m.initialShellCount = m.shell.size();
        m.conservedShellMass = m.shell.size();

        // Capture any interior particles caught inside the newly formed bubble as zero-G cargo!
        const float innerR2 = (float(r) - 0.6f) * (float(r) - 0.6f);
        for (int dy = -r + 1; dy <= r - 1; ++dy) {
            for (int dx = -r + 1; dx <= r - 1; ++dx) {
                if (float(dx * dx + dy * dy) >= innerR2) continue;
                const int wx = cx + dx, wy = cy + dy;
                const ParticleHandle ih = grid.at(wx, wy);
                if (!ih) continue;
                auto* ip = particles_.get(ih);
                // Never capture our own membrane liquid (Soap) as cargo when nucleating off a pool!
                if (!ip || isSolid(ip->material) || ip->solidGroup != 0 || ip->membraneId != 0 || ip->material == m.material) continue;
                if (ip->owner != -1) grid.transfer(*ip, ih, -1);
                ip->membraneId = m.id;
                ip->membraneShell = false;
                ip->vx = ip->vy = ip->motionX = ip->motionY = 0.0f;
                m.cargo.push_back(ih);
            }
        }
        // Scoop up 1-4 nearby loose powder grains or non-soap liquid droplets (radius 12)
        // into the bubble's interior as zero-G cargo so bubbles organically transport material!
        if (m.cargo.size() < 4 && (rng_() % 100U) < 70U) {
            const int want = 1 + int(rng_() % 4U);
            int scooped = 0;
            // Collect candidate interior slots near the bubble center.
            std::vector<Cell> slots;
            const int innerLim = std::max(1, r - 2);
            for (int sy = -innerLim; sy <= innerLim; ++sy) {
                for (int sx = -innerLim; sx <= innerLim; ++sx) {
                    if (sx * sx + sy * sy > innerLim * innerLim) continue;
                    const int tx = cx + sx, ty = cy + sy;
                    if (!grid.inBounds(tx, ty)) continue;
                    const ParticleHandle occ = grid.at(tx, ty);
                    if (!occ) {
                        slots.push_back({tx, ty});
                    } else if (const auto* oq = particles_.get(occ); oq && isFreeGas(*oq)) {
                        slots.push_back({tx, ty});
                    }
                }
            }
            for (int dist = 1; dist <= 12 && scooped < want && !slots.empty(); ++dist) {
                for (int dy = -dist; dy <= dist && scooped < want && !slots.empty(); ++dy) {
                    for (int dx = -dist; dx <= dist && scooped < want && !slots.empty(); ++dx) {
                        if (std::abs(dx) != dist && std::abs(dy) != dist) continue;
                        if (dx * dx + dy * dy > 144) continue;
                        const int gx = px + dx, gy = py + dy;
                        if (!grid.inBounds(gx, gy)) continue;
                        const ParticleHandle gh = grid.at(gx, gy);
                        if (!gh) continue;
                        auto* gp = particles_.get(gh);
                        if (!gp || gp->solidGroup != 0 || gp->membraneId != 0) continue;
                        const bool eligible = isPowderMaterial(gp->material) ||
                                              (isLiquid(gp->material) && gp->material != m.material);
                        if (!eligible) continue;
                        const std::size_t si = rng_() % slots.size();
                        const Cell dst = slots[si];
                        slots[si] = slots.back();
                        slots.pop_back();
                        displaceFreeGasAt(dst.x, dst.y, gp->material);
                        if (grid.at(dst.x, dst.y)) continue;
                        grid.remove(*gp, gh);
                        gp->place(dst.x, dst.y, -1, nullptr);
                        if (grid.insert(*gp, gh, -1)) {
                            gp->membraneId = m.id;
                            gp->membraneShell = false;
                            gp->vx = gp->vy = gp->motionX = gp->motionY = 0.0f;
                            m.cargo.push_back(gh);
                            ++scooped;
                        } else {
                            gp->place(gx, gy, -1, nullptr);
                            if (!grid.insert(*gp, gh, -1)) particles_.destroy(gh);
                        }
                    }
                }
            }
        }
        m.vx = dirX * 0.28f + pr.vx * 0.25f;
        m.vy = dirY * 0.28f + pr.vy * 0.25f;
        membranes_.push_back(std::move(m));
        ++visualRevision_;
        ++created;
    }
}

bool Simulation::launchBioBubble(int cx, int cy, float vx, float vy, std::uint64_t originBody,
                                 const std::vector<Material>& cargoMats, float tempC) {
    if (membranes_.size() >= 64) return false;
    auto& grid = planetoid_.grid;
    const int r = 4;
    const auto ring = makeRingOffsets(r);
    // Verify clear launch volume for the soap ring (allow empty or free gas).
    for (Cell off : ring) {
        const int wx = cx + off.x, wy = cy + off.y;
        if (!grid.inBounds(wx, wy)) return false;
        if (const ParticleHandle occ = grid.at(wx, wy)) {
            const auto* q = particles_.get(occ);
            if (!q || !isFreeGas(*q)) return false;
        }
    }
    Membrane m{};
    m.id = nextMembraneId_++;
    if (nextMembraneId_ == 0) nextMembraneId_ = 1;
    m.material = Material::Soap;
    m.cx = float(cx);
    m.cy = float(cy);
    m.radius = r;
    m.vx = vx;
    m.vy = vy;
    m.squishAngle = std::atan2(vy, vx);
    m.aspect = 1.14f; // Launch stretch along cannon trajectory!
    m.wanderAngle = m.squishAngle;
    m.originBody = originBody;
    m.ephemeral = true;

    // Spawn the watertight Soap shell ring
    for (Cell off : ring) {
        const int wx = cx + off.x, wy = cy + off.y;
        displaceFreeGasAt(wx, wy, Material::Soap);
        if (grid.at(wx, wy)) continue;
        if (!spawn(Material::Soap, wx, wy)) continue;
        const ParticleHandle sh = grid.at(wx, wy);
        if (auto* sp = particles_.get(sh)) {
            if (sp->owner != -1) grid.transfer(*sp, sh, -1);
            sp->membraneId = m.id;
            sp->membraneShell = true;
            sp->temperature = std::clamp(tempC, -5.0f, 80.0f);
            sp->vx = sp->vy = sp->motionX = sp->motionY = 0.0f;
            m.shell.push_back(sh);
        }
    }
    if (m.shell.size() < 12) {
        popMembrane(m);
        return false;
    }
    m.initialShellCount = m.shell.size();
    m.conservedShellMass = m.shell.size();

    // Load seeds/spores inside the bubble as zero-G cargo (stamped with originBody!)
    constexpr Cell cargoSlots[5] = {{0, 0}, {1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    int slotIdx = 0;
    for (Material cm : cargoMats) {
        if (slotIdx >= 5) break;
        const int wx = cx + cargoSlots[slotIdx].x;
        const int wy = cy + cargoSlots[slotIdx].y;
        ++slotIdx;
        if (!grid.inBounds(wx, wy)) continue;
        if (const ParticleHandle occ = grid.at(wx, wy)) {
            const auto* q = particles_.get(occ);
            if (!q || !isFreeGas(*q)) continue;
            displaceFreeGasAt(wx, wy, cm);
            if (grid.at(wx, wy)) continue;
        }
        if (spawn(cm, wx, wy)) {
            const ParticleHandle ch = grid.at(wx, wy);
            if (auto* cp = particles_.get(ch)) {
                if (cp->owner != -1) grid.transfer(*cp, ch, -1);
                cp->membraneId = m.id;
                cp->membraneShell = false;
                cp->temperature = tempC;
                cp->vx = cp->vy = cp->motionX = cp->motionY = 0.0f;
                if (isSeedMaterial(cm) && originBody != 0) seedOrigins_[ch] = {originBody, tickCount_, 0, 0};
                m.cargo.push_back(ch);
            }
        }
    }
    hasMembraneLiquid_ = true;
    membranes_.push_back(std::move(m));
    ++visualRevision_;
    return true;
}

void Simulation::updateMembranes() {
    if (hasMembraneLiquid_ && (tickCount_ % 16ULL) == 0ULL) {
        tryNucleateMembranes();
    }
    if (membranes_.empty()) return;

    for (std::size_t mi = 0; mi < membranes_.size(); ++mi) {
        auto& m = membranes_[mi];
        ++m.age;
        const auto st = surfaceTensionProperties(m.material);

        // 1. Validate shell & cargo handles, and run reactions on any reactive enclosed cargo!
        std::size_t wShell = 0;
        for (ParticleHandle h : m.shell) {
            auto* p = particles_.get(h);
            if (p && p->material == m.material && p->membraneId == m.id && p->membraneShell) {
                m.shell[wShell++] = h;
            }
        }
        m.shell.resize(wShell);

        std::size_t wCargo = 0;
        for (ParticleHandle h : m.cargo) {
            auto* p = particles_.get(h);
            if (!p || p->membraneId != m.id || p->membraneShell) continue;
            m.cargo[wCargo++] = h;
        }
        m.cargo.resize(wCargo);

        // Run reactions on any reactive enclosed cargo (e.g. Fire/Nitroglycerin inside a bubble!)
        {
            const auto cargoSnap = m.cargo;
            for (ParticleHandle h : cargoSnap) {
                if (auto* p = particles_.get(h); p && (p->pendingReaction >= 0 || materialHasActiveReactions(p->material))) {
                    stepParticleReactions(h, *p);
                }
            }
        }

        // 2. Pop cleanly if ANY pixel is lost OR any shell pixel has < 2 8-connected shell neighbors (open gap!).
        bool shellBroken = (m.shell.size() < m.initialShellCount || m.shell.size() < 8);
        if (!shellBroken && (m.age & 3) == 0) {
            for (ParticleHandle h : m.shell) {
                const auto* p = particles_.get(h);
                if (!p) { shellBroken = true; break; }
                int adj = 0;
                const int sx = p->x(), sy = p->y();
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        if (!planetoid_.grid.inBounds(sx + dx, sy + dy)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(sx + dx, sy + dy));
                        if (q && q->membraneId == m.id && q->membraneShell) ++adj;
                    }
                }
                if (adj < 2) { shellBroken = true; break; }
            }
        }
        if (shellBroken) {
            popMembrane(m);
            continue;
        }

        const int cx = int(std::lround(m.cx));
        const int cy = int(std::lround(m.cy));
        const auto prC = pressure_.sample(cx, cy);
        float peakP = std::abs(prC.p);
        for (Cell d : {Cell{m.radius, 0}, Cell{-m.radius, 0}, Cell{0, m.radius}, Cell{0, -m.radius}}) {
            if (planetoid_.grid.inBounds(cx + d.x, cy + d.y)) {
                peakP = std::max(peakP, std::abs(pressure_.sample(cx + d.x, cy + d.y).p));
            }
        }
        if (peakP >= st.popPressure * st.strength) {
            popMembrane(m);
            continue;
        }

        // 2b. Frequent, gentle harmonic ellipse wobble for ~all bubbles (bounded aspect so
        //     rx/ry stays in ~[0.70, 1.42] — visibly squishy, never extreme or stuck!).
        const float windSpd = std::hypot(prC.vx, prC.vy);
        if (windSpd > 0.20f) {
            m.squishAngle = std::atan2(prC.vy, prC.vx);
        } else if (std::hypot(m.vx, m.vy) > 0.10f && (m.age % 12) == 0) {
            m.squishAngle = std::atan2(m.vy, m.vx);
        }
        const float ambientWobble = 0.14f * std::sin(float(m.age) * 0.13f + float(m.id) * 1.7f);
        const float windStretch = std::min(0.10f, windSpd * 0.05f);
        const float targetAspect = std::clamp(1.0f + ambientWobble + windStretch, 0.85f, 1.18f);
        m.aspectVel += (targetAspect - m.aspect) * 0.12f;
        m.aspectVel *= 0.86f;
        m.aspect = std::clamp(m.aspect + m.aspectVel, 0.84f, 1.19f);
        if ((m.age % 3) == 0 && m.radius >= 4) {
            reshapeMembrane(m);
        }

        // 3. Airflow, buoyancy & interplanetary float physics!
        m.vx += prC.vx * 0.14f;
        m.vy += prC.vy * 0.14f;

        bool foreignPlanet = false;
        bool inOpenSpace = false;
        if (st.buoyant) {
            const FieldSample g = gravityAt(m.cx, m.cy);
            if (g.strength > 0.0f) {
                // Find the body whose gravity well contains this bubble using Chebyshev box distance
                // matching GravityGrid::rail.range (a square, so diagonal corners reach sqrt(2)*range!).
                int o = field().owner(cx, cy);
                if (o < 0 || o >= int(field().grids.size())) {
                    float bestD2 = 1e18f;
                    for (int gi = 0; gi < int(field().grids.size()); ++gi) {
                        const auto& gg = field().grids[gi];
                        const float dx = m.cx - float(gg.center.x);
                        const float dy = m.cy - float(gg.center.y);
                        const float boxR = std::max(gg.inner(), float(gg.rail.range)) + 16.0f;
                        if (std::max(std::abs(dx), std::abs(dy)) <= boxR) {
                            const float d2 = dx * dx + dy * dy;
                            if (d2 < bestD2) { bestD2 = d2; o = gi; }
                        }
                    }
                }
                const std::uint64_t currentBody =
                    (o >= 0 && o < int(field().grids.size())) ? field().grids[o].body : 0ULL;
                // Any bubble entering a planetoid other than its origin (including open-space bubbles
                // with originBody == 0) settles downward and lands cleanly instead of bouncing!
                foreignPlanet = (currentBody != 0ULL && currentBody != m.originBody);
                const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                const float gx = g.x / gm, gy = g.y / gm;
                const float sway = 0.012f * std::sin(float(m.age + int(m.id * 17U)) * 0.07f);
                if (foreignPlanet) {
                    // On a planetoid OTHER than its planet of origin: no longer buoyant —
                    // match a fraction of the foreign body's orbital motion and settle firmly
                    // downward so cargo bubbles reliably land and pop on orbiting moons!
                    const auto& fg = field().grids[o];
                    const float bodyVx = fg.velocity.x * 0.001f;
                    const float bodyVy = fg.velocity.y * 0.001f;
                    m.vx += gx * 0.042f - gy * sway + (bodyVx - m.vx) * 0.14f;
                    m.vy += gy * 0.042f + gx * sway + (bodyVy - m.vy) * 0.14f;
                } else {
                    // On its home planetoid (or open-space bubble): buoyant upward float with playful sway!
                    m.vx += -gx * 0.016f + gy * sway;
                    m.vy += -gy * 0.016f - gx * sway;
                }
                m.vx *= 0.965f;
                m.vy *= 0.965f;
            } else if (natural_) {
                inOpenSpace = true;
                // In interplanetary space: smooth, lazy meandering with a gentle tendency
                // to drift toward planetoids OTHER than the bubble's planet of origin.
                m.wanderAngle += float(int(rng_() % 21U) - 10) * 0.014f +
                                 0.020f * std::sin(float(m.age) * 0.035f + float(m.id) * 2.1f);
                m.vx += std::cos(m.wanderAngle) * 0.009f;
                m.vy += std::sin(m.wanderAngle) * 0.009f;

                // Soft short-range bubble-bubble repulsion so bubbles flow around each other
                // in space instead of clumping together into traffic jams.
                for (const auto& other : membranes_) {
                    if (other.id == m.id || other.shell.empty()) continue;
                    const float dx = m.cx - other.cx;
                    const float dy = m.cy - other.cy;
                    const float minSep = float(m.radius + other.radius + 5);
                    const float d2 = dx * dx + dy * dy;
                    if (d2 > 0.25f && d2 < minSep * minSep) {
                        const float d = std::sqrt(d2);
                        const float push = 0.024f * (1.0f - d / minSep);
                        m.vx += (dx / d) * push;
                        m.vy += (dy / d) * push;
                    }
                }

                // Subtle steering pull toward the nearest foreign planetoid, plus a gentle
                // outward push while still inside our home planetoid's outer gravity shell
                // so bubbles cleanly escape instead of oscillating at the inner() boundary!
                float bestScore = 0.0f;
                float pullX = 0.0f, pullY = 0.0f;
                bool nearHomeOuter = false;
                for (const auto& gg : field().grids) {
                    if (gg.body == 0ULL) continue;
                    const Vec2 pos = gg.origin();
                    const float dx = pos.x - m.cx;
                    const float dy = pos.y - m.cy;
                    const float dist = std::max(16.0f, std::hypot(dx, dy));
                    if (gg.body == m.originBody) {
                        if (dist < gg.outer()) {
                            nearHomeOuter = true;
                            const float esc = 0.010f * (1.0f - dist / std::max(1.0f, gg.outer()));
                            m.vx -= (dx / dist) * (0.005f + esc);
                            m.vy -= (dy / dist) * (0.005f + esc);
                        }
                        continue;
                    }
                    // 0.39.4 Never target stars (deflect gently away if drifting near one!)
                    if (isStarGravityGrid(gg)) {
                        if (dist < gg.outer() * 0.75f) {
                            m.vx -= (dx / dist) * 0.012f;
                            m.vy -= (dy / dist) * 0.012f;
                        }
                        continue;
                    }
                    const float score = (gg.mass() + 1500.0f) / (dist * dist);
                    if (score > bestScore) {
                        bestScore = score;
                        pullX = dx / dist;
                        pullY = dy / dist;
                    }
                }
                if (bestScore > 0.0f) {
                    m.vx += pullX * 0.007f;
                    m.vy += pullY * 0.007f;
                }

                // Only apply outer-shell gravitational pull when clear of home planetoid's outer shell,
                // so home gravity never pulls an escaping bubble back into the inner() boundary!
                if (!nearHomeOuter) {
                    const Vec2 acc = debrisAcceleration(m.cx, m.cy);
                    m.vx += acc.x * 0.16f;
                    m.vy += acc.y * 0.16f;
                }
                m.vx *= 0.986f;
                m.vy *= 0.986f;
                const float spd = std::hypot(m.vx, m.vy);
                if (spd > 0.68f) {
                    m.vx *= (0.68f / spd);
                    m.vy *= (0.68f / spd);
                }
            }
        } else {
            // Non-buoyant membranes (e.g. future heavy phospholipid cells) respond gently to gravity.
            const FieldSample g = gravityAt(m.cx, m.cy);
            if (g.strength > 0.0f) {
                const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                m.vx += (g.x / gm) * 0.03f;
                m.vy += (g.y / gm) * 0.03f;
                m.vx *= 0.94f;
                m.vy *= 0.94f;
            }
        }

        m.vx = std::clamp(m.vx, -1.8f, 1.8f);
        m.vy = std::clamp(m.vy, -1.8f, 1.8f);
        m.carryX += m.vx;
        m.carryY += m.vy;

        const int stepX = std::clamp(int(m.carryX), -1, 1);
        const int stepY = std::clamp(int(m.carryY), -1, 1);
        if (stepX != 0 || stepY != 0) {
            if (tryShiftMembrane(m, stepX, stepY)) {
                m.carryX -= float(stepX);
                m.carryY -= float(stepY);
            } else {
                // On a foreign planetoid, pop cleanly on first contact with ground/life instead of
                // bouncing/scraping across organisms or blocking moving planets!
                if (foreignPlanet && m.age > 25) {
                    popMembrane(m);
                    continue;
                }
                // Try sliding along X or Y individually before bouncing.
                bool slid = false;
                if (stepX != 0 && tryShiftMembrane(m, stepX, 0)) {
                    m.carryX -= float(stepX);
                    m.vy *= 0.45f;
                    slid = true;
                } else if (stepY != 0 && tryShiftMembrane(m, 0, stepY)) {
                    m.carryY -= float(stepY);
                    m.vx *= 0.45f;
                    slid = true;
                }
                if (!slid) {
                    const float impactSpd = std::hypot(m.vx, m.vy);
                    if (impactSpd > 1.35f * st.strength) {
                        popMembrane(m);
                        continue;
                    }
                    // Check if we collided with another bubble in space — if so, reroll BOTH
                    // bubbles onto fresh random headings pointing away from each other so they
                    // never get stuck pushing into one another!
                    Membrane* hitBubble = nullptr;
                    float bestDist2 = 1e9f;
                    for (auto& other : membranes_) {
                        if (other.id == m.id || other.shell.empty()) continue;
                        const float dx = m.cx - other.cx;
                        const float dy = m.cy - other.cy;
                        const float touch = float(m.radius + other.radius + 4);
                        const float d2 = dx * dx + dy * dy;
                        if (d2 <= touch * touch && d2 < bestDist2) {
                            bestDist2 = d2;
                            hitBubble = &other;
                        }
                    }
                    if (hitBubble) {
                        const float away = std::atan2(m.cy - hitBubble->cy, m.cx - hitBubble->cx);
                        const float spread1 = float(int(rng_() % 201U) - 100) * 0.012f; // ±1.2 rad
                        const float spread2 = float(int(rng_() % 201U) - 100) * 0.012f;
                        m.wanderAngle = away + spread1;
                        hitBubble->wanderAngle = away + std::numbers::pi_v<float> + spread2;
                        m.vx = std::cos(m.wanderAngle) * 0.36f;
                        m.vy = std::sin(m.wanderAngle) * 0.36f;
                        hitBubble->vx = std::cos(hitBubble->wanderAngle) * 0.36f;
                        hitBubble->vy = std::sin(hitBubble->wanderAngle) * 0.36f;
                        m.squishAngle = away;
                        m.aspectVel -= 0.12f;
                    } else if (inOpenSpace) {
                        // Collided with an asteroid or obstacle in space: pick a fresh random heading!
                        m.wanderAngle = float(rng_() % 360U) * (std::numbers::pi_v<float> / 180.0f);
                        m.vx = std::cos(m.wanderAngle) * 0.32f;
                        m.vy = std::sin(m.wanderAngle) * 0.32f;
                        m.squishAngle = m.wanderAngle;
                        m.aspectVel -= 0.12f;
                    } else if (m.age < 30) {
                        const float tmp = m.vx;
                        m.vx = -m.vy * 0.7f + float(int(rng_() % 9U) - 4) * 0.04f;
                        m.vy =  tmp * 0.7f + float(int(rng_() % 9U) - 4) * 0.04f;
                    } else {
                        m.squishAngle = std::atan2(m.vy, m.vx);
                        m.aspectVel -= 0.14f;
                        m.vx = -m.vx * 0.65f + float(int(rng_() % 11U) - 5) * 0.02f;
                        m.vy = -m.vy * 0.65f + float(int(rng_() % 11U) - 5) * 0.02f;
                    }
                    m.carryX = m.carryY = 0.0f;
                }
            }
        }
    }

    // Compact popped membranes.
    membranes_.erase(
        std::remove_if(membranes_.begin(), membranes_.end(),
                       [](const Membrane& m) { return m.shell.empty(); }),
        membranes_.end());
}

} // namespace sim
