#include "Simulation.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

namespace {

bool hasMaterialWithinRadius(const WorldGrid& grid, const ParticlePool& pool,
                             const std::vector<ParticleHandle>& body,
                             Material matA, Material matB, int radius) {
    const int r2Max = radius * radius;
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > r2Max) continue;
                const int nx = px + dx, ny = py + dy;
                if (!grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = grid.at(nx, ny);
                if (!nh) continue;
                const auto* q = pool.get(nh);
                if (!q) continue;
                if ((matA != Material{} && q->material == matA) ||
                    (matB != Material{} && q->material == matB)) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool hasGroundWithinRadius(const WorldGrid& grid, const ParticlePool& pool,
                           const std::vector<ParticleHandle>& body, int radius) {
    const int r2Max = radius * radius;
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > r2Max) continue;
                const int nx = px + dx, ny = py + dy;
                if (!grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = grid.at(nx, ny);
                if (!nh) continue;
                const auto* q = pool.get(nh);
                if (q && isTreeGround(q->material)) return true;
            }
        }
    }
    return false;
}

bool hasOpenOrGasNeighbor(const WorldGrid& grid, const ParticlePool& pool,
                          const std::vector<ParticleHandle>& body) {
    constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (Cell d : dirs) {
            const int nx = px + d.x, ny = py + d.y;
            if (!grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = grid.at(nx, ny);
            if (!nh) return true;
            const auto* q = pool.get(nh);
            if (q && isFreeGas(*q)) return true;
        }
    }
    return false;
}

} // namespace

Simulation::Organism* Simulation::findOrganism(std::uint32_t id) {
    if (id == 0) return nullptr;
    for (auto& o : organisms_) {
        if (o.alive && o.id == id) return &o;
    }
    return nullptr;
}

const Simulation::Organism* Simulation::findOrganism(std::uint32_t id) const {
    if (id == 0) return nullptr;
    for (const auto& o : organisms_) {
        if (o.alive && o.id == id) return &o;
    }
    return nullptr;
}

std::optional<OrganismInspectInfo> Simulation::inspectOrganism(std::uint32_t id) const {
    const auto* o = findOrganism(id);
    if (!o) return std::nullopt;
    OrganismInspectInfo info{};
    info.id = o->id;
    info.species = o->species;
    info.bodyCount = int(o->body.size());
    info.maxHeight = o->maxHeight;
    info.age = o->age;
    info.growTimer = o->growTimer;
    info.mature = o->mature;
    info.reqTimers = o->reqTimers;
    info.reqMet = o->reqMet;
    info.hungerTimer = o->hungerTimer;
    info.excreteTimer = o->excreteTimer;
    return info;
}

void Simulation::killOrganism(Organism& org) {
    if (!org.alive) return;
    org.alive = false;
    for (ParticleHandle h : org.body) {
        auto* p = particles_.get(h);
        if (!p || p->lifeId != org.id) continue;
        p->lifeId = 0;
        p->lifeSpecies = 0;
        if (p->material == Material::Leaf || p->material == Material::Fungus) {
            // Dead leaves and fungi immediately unfuse so they detach/fall off dead plants & mushrooms!
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            const int decay = 600 + int(rng_() % 601U);
            triggerReaction(h, RxLeafRot, decay);
        }
        planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
    }
    org.body.clear();
    org.bodyOffsets.clear();
    org.waveOffsets.clear();
    ++visualRevision_;
}

void Simulation::detachFromOrganism(ParticleHandle handle, Particle& particle) {
    const std::uint32_t lid = particle.lifeId;
    if (lid == 0) return;
    particle.lifeId = 0;
    particle.lifeSpecies = 0;
    auto* org = findOrganism(lid);
    if (!org) return;
    const auto spec = speciesSpec(org->species);
    if (spec.dieOnBodyDisruption) {
        killOrganism(*org);
    } else {
        std::erase(org->body, handle);
        if (org->body.empty()) org->alive = false;
    }
}

bool Simulation::growOrganismStep(Organism& org) {
    if (org.body.empty()) return false;
    const auto spec = speciesSpec(org.species);

    auto isWaterLiquid = [](Material m) {
        return m == Material::Water || m == Material::Brine;
    };

    // Helper: add a new pixel belonging to `org` and fused to its cluster.
    auto addOrganismPixel = [&](int nx, int ny, Material mat, int targetOwner,
                                bool requireWater = false, int aux0 = 0, int aux1 = 0) -> bool {
        if (!planetoid_.grid.inBounds(nx, ny)) return false;
        if (int(org.body.size()) >= MaxSolidClusterSize - 2) return false;
        const ParticleHandle occ = planetoid_.grid.at(nx, ny);
        if (requireWater) {
            if (!occ) return false;
            auto* oq = particles_.get(occ);
            if (!oq || !isWaterLiquid(oq->material) || oq->solidGroup != 0 || oq->lifeId != 0 || oq->membraneId != 0)
                return false;
            // Displace the water pixel to a nearby open/gas cell if possible, otherwise replace it.
            bool displaced = false;
            for (int r = 1; r <= 2 && !displaced; ++r) {
                for (int dy = -r; dy <= r && !displaced; ++dy) {
                    for (int dx = -r; dx <= r && !displaced; ++dx) {
                        if (std::abs(dx) != r && std::abs(dy) != r) continue;
                        const int tx = nx + dx, ty = ny + dy;
                        if (!planetoid_.grid.inBounds(tx, ty)) continue;
                        const ParticleHandle th = planetoid_.grid.at(tx, ty);
                        if (!th) {
                            planetoid_.grid.move(*oq, occ, tx, ty);
                            displaced = true;
                        } else if (auto* tq = particles_.get(th); tq && isFreeGas(*tq)) {
                            swapParticles(occ, th);
                            displaced = true;
                        }
                    }
                }
            }
            if (!displaced) eraseAt(nx, ny);
            if (planetoid_.grid.at(nx, ny)) return false;
        } else if (occ) {
            auto* oq = particles_.get(occ);
            if (!oq) return false;
            // Allow rearranging an existing Leaf of this SAME tree into Wood as the trunk grows up!
            if (oq->lifeId == org.id && oq->material == Material::Leaf && mat == Material::Wood) {
                oq->material = Material::Wood;
                oq->mass = defaultParticleMass(Material::Wood);
                planetoid_.grid.layer(oq->owner).replace(oq->local.x, oq->local.y, occ, Material::Wood);
                planetoid_.grid.disturb(nx, ny, oq->owner);
                ++visualRevision_;
                return true;
            }
            if (!isFreeGas(*oq)) return false;
            displaceFreeGasAt(nx, ny, mat);
            if (planetoid_.grid.at(nx, ny)) return false;
        }
        if (!spawn(mat, nx, ny)) return false;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        auto* np = particles_.get(nh);
        if (!np) return false;
        if (np->owner != targetOwner) planetoid_.grid.transfer(*np, nh, targetOwner);
        np->lifeId = org.id;
        np->lifeSpecies = static_cast<std::uint8_t>(org.species);
        np->aux0 = aux0;
        np->aux1 = aux1;
        np->pendingReaction = RxNone;
        np->countdown = -1;
        org.body.push_back(nh);
        if (const auto* rootP = particles_.get(org.body[0])) {
            org.bodyOffsets.push_back({nx - rootP->x(), ny - rootP->y()});
        } else {
            org.bodyOffsets.push_back({0, 0});
        }
        org.waveOffsets.push_back(0);
        if (org.body.size() == 2) {
            if (const auto* root = particles_.get(org.body[0])) fuseExisting(root->x(), root->y());
        }
        fuseExisting(nx, ny);
        ++visualRevision_;
        return true;
    };

    auto hasAtmoNear = [&](int cx, int cy, int rad) -> bool {
        const int r2 = rad * rad;
        for (int dy = -rad; dy <= rad; ++dy) {
            for (int dx = -rad; dx <= rad; ++dx) {
                if (dx * dx + dy * dy > r2) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && (q->material == Material::Oxygen || q->material == Material::CO2)) return true;
            }
        }
        return false;
    };

    // --- TREE GROWTH: wooden shoot -> rising trunk (rearranging leaves if needed) -> diverse leafy crown ---
    if (org.species == SpeciesId::Tree) {
        const auto* root = particles_.get(org.body[0]);
        if (!root) return false;
        const int rx = root->x(), ry = root->y();
        const int rootOwner = root->owner;

        // Compute local "up" unit vector (ux, uy) and tangent (tx, ty) relative to gravity at root.
        float ux = 0.0f, uy = -1.0f;
        const FieldSample g = gravityAt(float(rx) + 0.5f, float(ry) + 0.5f);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            ux = -g.x / gm;
            uy = -g.y / gm;
        }
        const float tx = -uy, ty = ux;

        // Target trunk height is ~55-72% of maxHeight (leaving upper portion for the leafy crown).
        const int targetTrunk = std::clamp(
            org.canopyStyle == 2 ? (org.maxHeight - 2) : int(std::lround(float(org.maxHeight) * 0.62f)),
            3, std::max(3, org.maxHeight - 2));
        const int crownRad = org.maxHeight >= 18 ? 5 : (org.maxHeight >= 13 ? 4 : (org.maxHeight >= 9 ? 3 : 2));

        // Phase A: grow wooden trunk upward pixel-by-pixel (starting from root -> targetTrunk).
        while (!org.trunkDone && org.trunkHeight < targetTrunk) {
            const int stepH = org.trunkHeight + 1;
            const float lean = (org.canopyStyle == 3) ? (float(org.leanDir) * float(stepH) * 0.24f) : 0.0f;
            const int gx = rx + int(std::lround(ux * float(stepH) + tx * lean));
            const int gy = ry + int(std::lround(uy * float(stepH) + ty * lean));
            // Allow extending past the atmosphere by up to `atmoOvershoot` px, then crown early so leaves fit!
            if (stepH >= 3 && !hasAtmoNear(gx, gy, int(org.atmoOvershoot))) {
                org.trunkDone = true;
                break;
            }
            // On diagonal slopes (e.g. 45 deg), consecutive stepH values can round to the
            // same integer cell (lround(0.707*1) == lround(0.707*2) == 1). Skip already-placed
            // Wood cells of this same tree instead of treating them as a ceiling obstacle!
            if (planetoid_.grid.inBounds(gx, gy)) {
                if (const auto* existing = particles_.get(planetoid_.grid.at(gx, gy));
                    existing && existing->lifeId == org.id && existing->material == Material::Wood) {
                    org.trunkHeight = stepH;
                    continue;
                }
            }
            auto is4AdjToBody = [&](int qx, int qy) {
                constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                for (Cell d : dirs) {
                    if (!planetoid_.grid.inBounds(qx + d.x, qy + d.y)) continue;
                    const auto* q = particles_.get(planetoid_.grid.at(qx + d.x, qy + d.y));
                    if (q && q->lifeId == org.id) return true;
                }
                return false;
            };
            // On angled planetoid slopes (e.g. 45 deg), (gx, gy) is often diagonal from the
            // previous trunk pixel. Bridge through an orthogonal intermediate cell (gx, py)
            // or (px, gy) so the trunk stays strictly 4-connected at EVERY angle around a planet!
            if (!is4AdjToBody(gx, gy)) {
                int bestD2 = 1e9, nearX = rx, nearY = ry;
                for (ParticleHandle bh : org.body) {
                    const auto* bp = particles_.get(bh);
                    if (!bp) continue;
                    const int d2 = (bp->x() - gx) * (bp->x() - gx) + (bp->y() - gy) * (bp->y() - gy);
                    if (d2 < bestD2) { bestD2 = d2; nearX = bp->x(); nearY = bp->y(); }
                }
                const int stepX = (gx > nearX) ? 1 : ((gx < nearX) ? -1 : 0);
                const int stepY = (gy > nearY) ? 1 : ((gy < nearY) ? -1 : 0);
                bool bridged = false;
                if (stepX != 0) bridged = addOrganismPixel(nearX + stepX, nearY, Material::Wood, rootOwner);
                if (!bridged && stepY != 0) bridged = addOrganismPixel(nearX, nearY + stepY, Material::Wood, rootOwner);
            }
            if (is4AdjToBody(gx, gy) && addOrganismPixel(gx, gy, Material::Wood, rootOwner)) {
                org.trunkHeight = stepH;
                // Tall trees (>= 11 px) thicken their lower trunk by 1 px for a sturdy base.
                if (org.maxHeight >= 11 && stepH <= std::min(7, targetTrunk / 3 + 1)) {
                    const int sx = gx + int(std::lround(tx * float(org.leanDir)));
                    const int sy = gy + int(std::lround(ty * float(org.leanDir)));
                    if (is4AdjToBody(sx, sy)) addOrganismPixel(sx, sy, Material::Wood, rootOwner);
                }
                // Put out early baby leaves once trunk reaches >= 3 px!
                if (org.trunkHeight >= 3) {
                    const int lx = gx + int(std::lround(tx * float((stepH & 1) ? 1 : -1)));
                    const int ly = gy + int(std::lround(ty * float((stepH & 1) ? 1 : -1)));
                    if (is4AdjToBody(lx, ly)) addOrganismPixel(lx, ly, Material::Leaf, rootOwner);
                }
                return true;
            }
            // Trunk blocked by ceiling/obstacle: transition to canopy growth right at actual trunkHeight!
            org.trunkDone = true;
            break;
        }
        if (org.trunkHeight >= targetTrunk) org.trunkDone = true;

        // Phase B: grow canopy leaves (and occasional upper wood branches for wide oaks)
        // centered on the actual achieved trunk height so early-stopped trunks still get full crowns!
        const int actualTrunk = std::max(1, org.trunkHeight);
        const float topLean = (org.canopyStyle == 3) ? (float(org.leanDir) * float(actualTrunk) * 0.24f) : 0.0f;
        const float crownH = (org.canopyStyle == 2)
            ? float(actualTrunk) * 0.85f
            : float(actualTrunk) + float(crownRad) * 0.45f;
        const float crownCX = float(rx) + ux * crownH + tx * topLean;
        const float crownCY = float(ry) + uy * crownH + ty * topLean;

        // Collect all target canopy cells that are 4-adjacent to the current organism body.
        struct Cand { int x, y; Material mat; };
        std::vector<Cand> cands;
        const int lim = actualTrunk + crownRad + 4;
        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (int dy = -lim; dy <= lim; ++dy) {
            for (int dx = -lim; dx <= lim; ++dx) {
                const int wx = rx + dx, wy = ry + dy;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const ParticleHandle occ = planetoid_.grid.at(wx, wy);
                if (occ) {
                    const auto* oq = particles_.get(occ);
                    if (!oq || !isFreeGas(*oq)) continue;
                }
                // Height along trunk axis `h` and signed lateral offset `lat`
                const float h = float(dx) * ux + float(dy) * uy;
                const float lat = float(dx) * tx + float(dy) * ty - topLean;
                bool inside = false;
                Material wantMat = Material::Leaf;
                if (org.canopyStyle == 0) {
                    // Classic round leafy ball at top of trunk
                    const float cdx = float(wx) - crownCX, cdy = float(wy) - crownCY;
                    inside = (cdx * cdx + cdy * cdy) <= float(crownRad * crownRad) + 0.6f;
                } else if (org.canopyStyle == 1) {
                    // Wide oak / umbrella canopy (wider laterally, slightly flatter vertically)
                    const float rxW = float(crownRad) * 1.35f;
                    const float ryH = std::max(1.8f, float(crownRad) * 0.85f);
                    const float dh = h - crownH;
                    inside = (lat * lat) / (rxW * rxW) + (dh * dh) / (ryH * ryH) <= 1.05f;
                    if (inside && std::abs(h - float(targetTrunk)) <= 0.7f && std::abs(lat) <= 2.2f) {
                        wantMat = Material::Wood; // short spreading oak boughs!
                    }
                } else if (org.canopyStyle == 2) {
                    // Tall pine / conifer: tapered triangle from 35% height up to maxHeight
                    const float baseH = std::max(2.0f, float(org.maxHeight) * 0.32f);
                    if (h >= baseH && h <= float(org.maxHeight) + 0.5f) {
                        const float frac = (h - baseH) / std::max(1.0f, float(org.maxHeight) - baseH);
                        const float maxW = (1.0f - frac) * (float(crownRad) + 0.8f) + 0.45f;
                        inside = std::abs(lat) <= maxW;
                    }
                } else {
                    // Gnarled / asymmetric crown shifted slightly toward leanDir
                    const float cdx = float(wx) - (crownCX + tx * float(org.leanDir) * 0.9f);
                    const float cdy = float(wy) - (crownCY + ty * float(org.leanDir) * 0.9f);
                    inside = (cdx * cdx + cdy * cdy) <= float(crownRad * crownRad) + 0.8f;
                }
                if (!inside) continue;

                bool adj = false;
                for (Cell d : dirs) {
                    if (!planetoid_.grid.inBounds(wx + d.x, wy + d.y)) continue;
                    const auto* q = particles_.get(planetoid_.grid.at(wx + d.x, wy + d.y));
                    if (q && q->lifeId == org.id) { adj = true; break; }
                }
                if (adj) cands.push_back({wx, wy, wantMat});
            }
        }
        if (cands.empty()) {
            org.mature = true;
            return false;
        }
        const Cand pick = cands[rng_() % cands.size()];
        return addOrganismPixel(pick.x, pick.y, pick.mat, rootOwner);
    }

    // --- KELP GROWTH: tall, straight 1-px aquatic frond growing upward into Water/Brine ---
    if (org.species == SpeciesId::Kelp) {
        const auto* root = particles_.get(org.body[0]);
        if (!root) return false;
        const int rx = root->x(), ry = root->y();
        const int rootOwner = root->owner;

        float ux = 0.0f, uy = -1.0f;
        const FieldSample g = gravityAt(float(rx) + 0.5f, float(ry) + 0.5f);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            ux = -g.x / gm;
            uy = -g.y / gm;
        }
        auto is4AdjToBody = [&](int qx, int qy) {
            constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
            for (Cell d : dirs) {
                if (!planetoid_.grid.inBounds(qx + d.x, qy + d.y)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(qx + d.x, qy + d.y));
                if (q && q->lifeId == org.id) return true;
            }
            return false;
        };

        while (org.trunkHeight + 1 < org.maxHeight) {
            const int stepH = org.trunkHeight + 1;
            const int gx = rx + int(std::lround(ux * float(stepH)));
            const int gy = ry + int(std::lround(uy * float(stepH)));
            if (planetoid_.grid.inBounds(gx, gy)) {
                if (const auto* existing = particles_.get(planetoid_.grid.at(gx, gy));
                    existing && existing->lifeId == org.id) {
                    org.trunkHeight = stepH;
                    continue;
                }
            }
            // Keep kelp submerged beneath the water surface (require at least 2 px of Water/Brine above the next tip).
            bool hasWaterHeadroom = true;
            for (int hd = 1; hd <= 2; ++hd) {
                const int hx = gx + int(std::lround(ux * float(hd)));
                const int hy = gy + int(std::lround(uy * float(hd)));
                if (!planetoid_.grid.inBounds(hx, hy)) { hasWaterHeadroom = false; break; }
                const auto* hq = particles_.get(planetoid_.grid.at(hx, hy));
                if (!hq || (!isWaterLiquid(hq->material) && hq->lifeId != org.id)) {
                    hasWaterHeadroom = false;
                    break;
                }
            }
            if (!hasWaterHeadroom) {
                org.mature = true;
                return false;
            }
            // Bridge diagonally on angled planetoid seafloors so the frond stays 4-connected.
            if (!is4AdjToBody(gx, gy)) {
                int bestD2 = 1e9, nearX = rx, nearY = ry;
                for (ParticleHandle bh : org.body) {
                    const auto* bp = particles_.get(bh);
                    if (!bp) continue;
                    const int d2 = (bp->x() - gx) * (bp->x() - gx) + (bp->y() - gy) * (bp->y() - gy);
                    if (d2 < bestD2) { bestD2 = d2; nearX = bp->x(); nearY = bp->y(); }
                }
                const int stepX = (gx > nearX) ? 1 : ((gx < nearX) ? -1 : 0);
                const int stepY = (gy > nearY) ? 1 : ((gy < nearY) ? -1 : 0);
                bool bridged = false;
                if (stepX != 0) bridged = addOrganismPixel(nearX + stepX, nearY, Material::Leaf, rootOwner, true);
                if (!bridged && stepY != 0) bridged = addOrganismPixel(nearX, nearY + stepY, Material::Leaf, rootOwner, true);
            }
            if (is4AdjToBody(gx, gy) && addOrganismPixel(gx, gy, Material::Leaf, rootOwner, true)) {
                org.trunkHeight = stepH;
                if (org.trunkHeight + 1 >= org.maxHeight) org.mature = true;
                return true;
            }
            // Reached water surface or obstacle: stop growing.
            org.mature = true;
            return false;
        }
        org.mature = true;
        return false;
    }

    // --- MUSHROOM GROWTH: mini (2-4 px), large (6-12 px), or rare huge (20-30 px) dome toadstool ---
    if (org.species == SpeciesId::Mushroom) {
        const auto* root = particles_.get(org.body[0]);
        if (!root) return false;
        const int rx = root->x(), ry = root->y();
        const int rootOwner = root->owner;

        float ux = 0.0f, uy = -1.0f;
        const FieldSample g = gravityAt(float(rx) + 0.5f, float(ry) + 0.5f);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            ux = -g.x / gm;
            uy = -g.y / gm;
        }
        const float tx = -uy, ty = ux;

        auto is4AdjToBody = [&](int qx, int qy) {
            constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
            for (Cell d : dirs) {
                if (!planetoid_.grid.inBounds(qx + d.x, qy + d.y)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(qx + d.x, qy + d.y));
                if (q && q->lifeId == org.id) return true;
            }
            return false;
        };

        const int targetStem = (org.canopyStyle == 1)
            ? std::max(1, org.maxHeight - 1)
            : (org.canopyStyle == 3)
            ? std::max(12, int(std::lround(float(org.maxHeight) * 0.64f)))
            : std::max(3, int(std::lround(float(org.maxHeight) * 0.58f)));

        // Phase A: grow pale stalk upward (aux0 = 0).
        while (!org.trunkDone && org.trunkHeight < targetStem) {
            const int stepH = org.trunkHeight + 1;
            const int gx = rx + int(std::lround(ux * float(stepH)));
            const int gy = ry + int(std::lround(uy * float(stepH)));
            // Allow extending past the atmosphere by up to `atmoOvershoot` px, then cap early so it fits!
            if (stepH >= 2 && !hasAtmoNear(gx, gy, int(org.atmoOvershoot))) {
                org.trunkDone = true;
                break;
            }
            if (planetoid_.grid.inBounds(gx, gy)) {
                if (const auto* existing = particles_.get(planetoid_.grid.at(gx, gy));
                    existing && existing->lifeId == org.id) {
                    org.trunkHeight = stepH;
                    continue;
                }
            }
            if (!is4AdjToBody(gx, gy)) {
                int bestD2 = 1e9, nearX = rx, nearY = ry;
                for (ParticleHandle bh : org.body) {
                    const auto* bp = particles_.get(bh);
                    if (!bp) continue;
                    const int d2 = (bp->x() - gx) * (bp->x() - gx) + (bp->y() - gy) * (bp->y() - gy);
                    if (d2 < bestD2) { bestD2 = d2; nearX = bp->x(); nearY = bp->y(); }
                }
                const int stepX = (gx > nearX) ? 1 : ((gx < nearX) ? -1 : 0);
                const int stepY = (gy > nearY) ? 1 : ((gy < nearY) ? -1 : 0);
                bool bridged = false;
                if (stepX != 0) bridged = addOrganismPixel(nearX + stepX, nearY, Material::Fungus, rootOwner, false, 0, org.colorVariant);
                if (!bridged && stepY != 0) bridged = addOrganismPixel(nearX, nearY + stepY, Material::Fungus, rootOwner, false, 0, org.colorVariant);
            }
            // Top pixel of a mini mushroom stem becomes the center of the cap (aux0 = 1) when stepH == targetStem!
            const int partAux0 = (org.canopyStyle == 1 && stepH == targetStem) ? 1 : 0;
            if (is4AdjToBody(gx, gy) && addOrganismPixel(gx, gy, Material::Fungus, rootOwner, false, partAux0, org.colorVariant)) {
                org.trunkHeight = stepH;
                // Large & huge mushrooms thicken their stalk for a sturdy classic base.
                if (org.canopyStyle >= 2 && org.maxHeight >= 7 && stepH <= targetStem - 1) {
                    const int sx = gx + int(std::lround(tx * float(org.leanDir)));
                    const int sy = gy + int(std::lround(ty * float(org.leanDir)));
                    if (is4AdjToBody(sx, sy)) addOrganismPixel(sx, sy, Material::Fungus, rootOwner, false, 0, org.colorVariant);
                    // Huge mushrooms add a flared 3-px-wide foot near the bottom.
                    if (org.canopyStyle == 3 && stepH <= 5) {
                        const int fx = gx - int(std::lround(tx * float(org.leanDir)));
                        const int fy = gy - int(std::lround(ty * float(org.leanDir)));
                        if (is4AdjToBody(fx, fy)) addOrganismPixel(fx, fy, Material::Fungus, rootOwner, false, 0, org.colorVariant);
                    }
                }
                return true;
            }
            org.trunkDone = true;
            break;
        }
        if (org.trunkHeight >= targetStem) org.trunkDone = true;

        // Phase B: grow classic mushroom cap (aux0 = 1) centered at the actual stem top!
        const int actualStem = std::max(1, org.trunkHeight);
        const float capRad = (org.canopyStyle == 1) ? ((org.maxHeight >= 4) ? 2.1f : 1.45f)
                           : (org.canopyStyle == 3) ? ((org.maxHeight >= 25) ? 6.5f : 5.8f)
                                                    : ((org.maxHeight >= 9) ? 4.2f : 3.2f);
        const float capH   = (org.canopyStyle == 1) ? ((org.maxHeight >= 3) ? 1.2f : 0.4f)
                           : (org.canopyStyle == 3) ? ((org.maxHeight >= 25) ? 4.4f : 3.8f)
                                                    : ((org.maxHeight >= 8) ? 3.2f : 2.3f);
        const float baseH  = float(actualStem) - 0.35f;
        const float topH   = float(actualStem) + capH + 0.35f;

        const int capOriginX = rx + int(std::lround(ux * float(actualStem)));
        const int capOriginY = ry + int(std::lround(uy * float(actualStem)));
        std::vector<Cell> cands;
        const int lim = int(std::ceil(std::max(capRad, capH))) + 3;
        for (int dy = -lim; dy <= lim; ++dy) {
            for (int dx = -lim; dx <= lim; ++dx) {
                const int wx = capOriginX + dx, wy = capOriginY + dy;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const ParticleHandle occ = planetoid_.grid.at(wx, wy);
                if (occ) {
                    const auto* oq = particles_.get(occ);
                    if (!oq || !isFreeGas(*oq)) continue;
                }
                if (!is4AdjToBody(wx, wy)) continue;
                const float rdx = float(wx - rx), rdy = float(wy - ry);
                const float h = rdx * ux + rdy * uy;
                const float t = rdx * tx + rdy * ty;
                if (h < baseH || h > topH) continue;
                const float dh = std::max(0.0f, h - float(actualStem));
                const float normR2 = (t * t) / (capRad * capRad) + (dh * dh) / ((capH + 0.6f) * (capH + 0.6f));
                if (normR2 <= 1.05f) cands.push_back({wx, wy});
            }
        }
        if (cands.empty()) {
            org.mature = true;
            return false;
        }
        const Cell pick = cands[rng_() % cands.size()];
        return addOrganismPixel(pick.x, pick.y, Material::Fungus, rootOwner, false, 1, org.colorVariant);
    }

    // --- GRASS GROWTH: 1 pixel upward with slight playful skew ---
    const auto* tip = particles_.get(org.body.back());
    if (!tip) return false;
    const int tipX = tip->x(), tipY = tip->y();
    const int tipOwner = tip->owner;

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(tipX) + 0.5f, float(tipY) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    Cell upMain{0, -1};
    Cell upAlt1{1, 0}, upAlt2{-1, 0};
    if (std::abs(ux) >= std::abs(uy)) {
        upMain = {ux >= 0.0f ? 1 : -1, 0};
        upAlt1 = {0, uy >= 0.0f ? 1 : -1};
        upAlt2 = {0, uy >= 0.0f ? -1 : 1};
    } else {
        upMain = {0, uy >= 0.0f ? 1 : -1};
        upAlt1 = {ux >= 0.0f ? 1 : -1, 0};
        upAlt2 = {ux >= 0.0f ? -1 : 1, 0};
    }
    std::array<Cell, 3> order{upMain, upAlt1, upAlt2};
    if ((rng_() % 100U) < 22U) {
        std::swap(order[0], (rng_() & 1U) ? order[1] : order[2]);
    }
    for (Cell d : order) {
        if (addOrganismPixel(tipX + d.x, tipY + d.y, spec.primaryMaterial, tipOwner)) {
            if (int(org.body.size()) >= org.maxHeight) org.mature = true;
            return true;
        }
    }
    return false;
}

bool Simulation::spawnOrganism(SpeciesId species, int x, int y, bool fullGrown) {
    const auto spec = speciesSpec(species);
    if (spec.id == SpeciesId::None) return false;
    if (!planetoid_.grid.inBounds(x, y)) return false;
    if (const ParticleHandle occ = planetoid_.grid.at(x, y)) {
        const auto* oq = particles_.get(occ);
        const bool okWater = (species == SpeciesId::Kelp) && oq && (oq->material == Material::Water || oq->material == Material::Brine);
        if (!oq || (!isFreeGas(*oq) && !okWater)) return false;
        if (okWater) {
            eraseAt(x, y);
        } else {
            displaceFreeGasAt(x, y, spec.primaryMaterial);
        }
        if (planetoid_.grid.at(x, y)) return false;
    }
    if (!spawn(spec.primaryMaterial, x, y)) return false;
    const ParticleHandle rootH = planetoid_.grid.at(x, y);
    auto* root = particles_.get(rootH);
    if (!root) return false;

    auto planetFloraScale = [&](int px, int py) -> float {
        const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
        if (g.strength <= 0.0f || g.distance <= 75.0f) return 1.0f;
        return std::clamp(1.0f + (g.distance - 75.0f) / 150.0f, 1.0f, 1.65f);
    };
    const float floraScale = planetFloraScale(x, y);

    Organism org{};
    org.id = nextOrganismId_++;
    if (nextOrganismId_ == 0) nextOrganismId_ = 1;
    org.species = species;
    org.atmoOvershoot = static_cast<std::uint8_t>(4U + (rng_() % 8U)); // 4-11 px past atmosphere edge
    if (species == SpeciesId::Tree) {
        org.maxHeight = std::min(38, std::max(9, int(std::lround(float(9 + int(rng_() % 22U)) * floraScale))));
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(rng_() % 4U);
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        org.growTimer = 28 + int(rng_() % 28U);
    } else if (species == SpeciesId::Kelp) {
        org.maxHeight = 12 + int(rng_() % 53U); // 12-64 px tall
        org.trunkHeight = 0;
        org.growTimer = 22 + int(rng_() % 22U);
        org.waveTimer = 18 + int(rng_() % 12U);
    } else if (species == SpeciesId::Mushroom) {
        const unsigned roll = rng_() % 100U;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U);
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        root->aux0 = 0;
        if (roll < 45U) {
            org.canopyStyle = 1; // 2-4 px mini mushroom
            org.maxHeight = std::max(2, int(std::lround(float(2 + int(rng_() % 3U)) * floraScale)));
            org.growTimer = 32 + int(rng_() % 30U);
        } else if (roll < 88U) {
            org.canopyStyle = 2; // 6-12 px large toadstool
            org.maxHeight = std::max(6, int(std::lround(float(6 + int(rng_() % 7U)) * floraScale)));
            org.growTimer = 26 + int(rng_() % 26U);
        } else {
            org.canopyStyle = 3; // Rare 20-30 px huge mushroom!
            org.maxHeight = std::min(42, int(std::lround(float(20 + int(rng_() % 11U)) * floraScale)));
            org.growTimer = 20 + int(rng_() % 20U);
        }
        root->aux1 = org.colorVariant;
    } else {
        org.maxHeight = 3 + int(rng_() % 4U); // 3-6 px tall
        org.growTimer = 45 + int(rng_() % 55U);
    }
    org.alive = true;
    for (std::uint8_t i = 0; i < spec.requirementCount; ++i) {
        org.reqTimers[i] = spec.requirements[i].maxTicks;
        org.reqMet[i] = true;
    }
    root->lifeId = org.id;
    root->lifeSpecies = static_cast<std::uint8_t>(species);
    root->pendingReaction = RxNone;
    root->countdown = -1;
    org.body.push_back(rootH);
    org.bodyOffsets.push_back({0, 0});
    org.waveOffsets.push_back(0);

    if (fullGrown) {
        int guard = 0;
        while (!org.mature && ++guard < 160) {
            if (!growOrganismStep(org)) break;
        }
        org.mature = true;
    }
    organisms_.push_back(std::move(org));
    ++visualRevision_;
    return true;
}

bool Simulation::sproutFromSeed(ParticleHandle seedHandle, SpeciesId species) {
    auto* p = particles_.get(seedHandle);
    if (!p || p->lifeId != 0) return false;
    const auto spec = speciesSpec(species);
    if (spec.id == SpeciesId::None) return false;

    const int px = p->x(), py = p->y();
    const FieldSample gRoot = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
    const float floraScale = (gRoot.strength > 0.0f && gRoot.distance > 75.0f)
        ? std::clamp(1.0f + (gRoot.distance - 75.0f) / 150.0f, 1.0f, 1.65f)
        : 1.0f;

    Organism org{};
    org.id = nextOrganismId_++;
    if (nextOrganismId_ == 0) nextOrganismId_ = 1;
    org.species = species;
    org.atmoOvershoot = static_cast<std::uint8_t>(4U + (rng_() % 8U)); // 4-11 px past atmosphere edge
    p->aux0 = 0;
    p->aux1 = 0;
    if (species == SpeciesId::Tree) {
        org.maxHeight = std::min(38, std::max(9, int(std::lround(float(9 + int(rng_() % 22U)) * floraScale))));
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(rng_() % 4U);
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        org.growTimer = 28 + int(rng_() % 28U);
    } else if (species == SpeciesId::Kelp) {
        org.maxHeight = 12 + int(rng_() % 53U); // 12-64 px tall
        org.trunkHeight = 0;
        org.growTimer = 22 + int(rng_() % 22U);
        org.waveTimer = 18 + int(rng_() % 12U);
    } else if (species == SpeciesId::Mushroom) {
        const unsigned roll = rng_() % 100U;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U);
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        p->aux0 = 0;
        if (roll < 45U) {
            org.canopyStyle = 1; // 2-4 px mini mushroom
            org.maxHeight = std::max(2, int(std::lround(float(2 + int(rng_() % 3U)) * floraScale)));
            org.growTimer = 32 + int(rng_() % 30U);
        } else if (roll < 88U) {
            org.canopyStyle = 2; // 6-12 px large toadstool
            org.maxHeight = std::max(6, int(std::lround(float(6 + int(rng_() % 7U)) * floraScale)));
            org.growTimer = 26 + int(rng_() % 26U);
        } else {
            org.canopyStyle = 3; // Rare 20-30 px huge mushroom!
            org.maxHeight = std::min(42, int(std::lround(float(20 + int(rng_() % 11U)) * floraScale)));
            org.growTimer = 20 + int(rng_() % 20U);
        }
        p->aux1 = org.colorVariant;
    } else {
        org.maxHeight = 3 + int(rng_() % 4U); // 3-6 px tall
        org.growTimer = 45 + int(rng_() % 55U);
    }
    org.alive = true;
    for (std::uint8_t i = 0; i < spec.requirementCount; ++i) {
        org.reqTimers[i] = spec.requirements[i].maxTicks;
        org.reqMet[i] = true;
    }
    p->material = spec.primaryMaterial;
    p->mass = defaultParticleMass(spec.primaryMaterial);
    p->lifeId = org.id;
    p->lifeSpecies = static_cast<std::uint8_t>(species);
    p->pendingReaction = RxNone;
    p->countdown = -1;
    planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, seedHandle, spec.primaryMaterial);
    planetoid_.grid.disturb(px, py, p->owner);
    org.body.push_back(seedHandle);
    org.bodyOffsets.push_back({0, 0});
    org.waveOffsets.push_back(0);
    organisms_.push_back(std::move(org));
    ++visualRevision_;
    return true;
}

void Simulation::waveKelpStep(Organism& org) {
    if (org.body.size() < 3) return;
    const auto* rootP = particles_.get(org.body[0]);
    if (!rootP) return;
    if (org.waveOffsets.size() < org.body.size()) org.waveOffsets.resize(org.body.size(), 0);

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(rootP->x()) + 0.5f, float(rootP->y()) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    const float tx = -uy, ty = ux;
    const int txStep = (std::abs(tx) >= std::abs(ty)) ? (tx >= 0.0f ? 1 : -1) : 0;
    const int tyStep = (txStep == 0) ? (ty >= 0.0f ? 1 : -1) : 0;

    const float phase = float(org.age) * 0.09f + float(org.id) * 1.9f;
    bool movedAny = false;
    // Keep root (0) and lower base (1) anchored; gently sway upper frond segments by +-1 px in water.
    for (std::size_t bi = 2; bi < org.body.size(); ++bi) {
        const ParticleHandle bh = org.body[bi];
        auto* p = particles_.get(bh);
        if (!p || p->lifeId != org.id) continue;
        const float w = std::sin(phase - float(bi) * 0.6f);
        const int want = (w > 0.42f) ? 1 : ((w < -0.42f) ? -1 : 0);
        const int cur = org.waveOffsets[bi];
        if (want == cur) continue;
        const int step = (want > cur) ? 1 : -1;
        const int nextShift = cur + step;
        if (std::abs(nextShift - int(org.waveOffsets[bi - 1])) > 1) continue;
        if (bi + 1 < org.body.size() && std::abs(nextShift - int(org.waveOffsets[bi + 1])) > 1) continue;

        const int nx = p->x() + step * txStep;
        const int ny = p->y() + step * tyStep;
        if (!planetoid_.grid.inBounds(nx, ny)) continue;
        const ParticleHandle wh = planetoid_.grid.at(nx, ny);
        if (!wh) continue;
        const auto* wp = particles_.get(wh);
        if (!wp || (wp->material != Material::Water && wp->material != Material::Brine) ||
            wp->solidGroup != 0 || wp->lifeId != 0 || wp->membraneId != 0) continue;

        if (swapParticles(bh, wh)) {
            if (bi < org.bodyOffsets.size()) {
                org.bodyOffsets[bi] = {p->x() - rootP->x(), p->y() - rootP->y()};
            }
            org.waveOffsets[bi] = static_cast<std::int8_t>(nextShift);
            planetoid_.grid.disturb(p->x(), p->y(), p->owner);
            movedAny = true;
        }
    }
    if (movedAny) ++visualRevision_;
}

void Simulation::updateLife() {
    if (organisms_.empty()) return;

    constexpr int ReqCheckStride = 4;
    for (std::size_t oi = 0; oi < organisms_.size(); ++oi) {
        auto& org = organisms_[oi];
        if (!org.alive) continue;
        ++org.age;
        const auto spec = speciesSpec(org.species);

        // 1. Body integrity check: verify every body pixel is alive, belongs to `org`,
        //    has a valid body material (primary or secondary), shares one fused SolidCluster,
        //    and has NOT been distorted relative to the root (e.g. by a planetary impact).
        bool disrupted = org.body.empty();
        std::uint32_t expectedGroup = 0;
        const Particle* rootP = disrupted ? nullptr : particles_.get(org.body[0]);
        if (!rootP) disrupted = true;
        for (std::size_t bi = 0; !disrupted && bi < org.body.size(); ++bi) {
            const ParticleHandle h = org.body[bi];
            const auto* p = particles_.get(h);
            const bool validMat = p && (p->material == spec.primaryMaterial ||
                (spec.secondaryMaterial != Material{} && p->material == spec.secondaryMaterial));
            if (!p || p->lifeId != org.id || !validMat) {
                disrupted = true;
                break;
            }
            if (bi < org.bodyOffsets.size() && spec.dieOnBodyDisruption) {
                if (p->x() - rootP->x() != org.bodyOffsets[bi].x ||
                    p->y() - rootP->y() != org.bodyOffsets[bi].y) {
                    disrupted = true;
                    break;
                }
            }
            if (org.body.size() >= 2 && spec.dieOnBodyDisruption) {
                if (p->solidGroup == 0) { disrupted = true; break; }
                if (expectedGroup == 0) expectedGroup = p->solidGroup;
                else if (p->solidGroup != expectedGroup) { disrupted = true; break; }
            }
        }
        if (disrupted) {
            killOrganism(org);
            continue;
        }

        // 2. Evaluate species requirements every ReqCheckStride ticks (staggered by org.id).
        bool allMet = true;
        if (((org.age + int(org.id)) % ReqCheckStride) == 0) {
            for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                const auto& req = spec.requirements[ri];
                bool met = true;
                switch (req.kind) {
                    case RequirementKind::TemperatureRange: {
                        if (req.tempMode == TempCheckMode::BodyAverage) {
                            double sumT = 0.0;
                            int cnt = 0;
                            for (ParticleHandle h : org.body) {
                                if (const auto* p = particles_.get(h)) { sumT += p->temperature; ++cnt; }
                            }
                            const double avgT = cnt > 0 ? (sumT / double(cnt)) : 20.0;
                            met = (avgT >= req.minTemp && avgT <= req.maxTemp);
                        } else {
                            for (ParticleHandle h : org.body) {
                                const auto* p = particles_.get(h);
                                if (!p || p->temperature < req.minTemp || p->temperature > req.maxTemp) {
                                    met = false;
                                    break;
                                }
                            }
                        }
                        break;
                    }
                    case RequirementKind::NearbyMaterial:
                        met = hasMaterialWithinRadius(planetoid_.grid, particles_, org.body,
                                                      req.matA, req.matB, req.radius);
                        break;
                    case RequirementKind::NearbyGround:
                        met = hasGroundWithinRadius(planetoid_.grid, particles_, org.body, req.radius);
                        break;
                    case RequirementKind::RootContact: {
                        // Original root/shoot pixel (body[0]) must remain in contact with ground
                        // (8-connected neighbor); if uprooted, plant dies after 30 ticks!
                        met = false;
                        if (rootP) {
                            const int rpx = rootP->x(), rpy = rootP->y();
                            for (int dy = -1; dy <= 1 && !met; ++dy) {
                                for (int dx = -1; dx <= 1 && !met; ++dx) {
                                    if (dx == 0 && dy == 0) continue;
                                    const int nx = rpx + dx, ny = rpy + dy;
                                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                    if (!q) continue;
                                    if (req.matA != Material{}) {
                                        if (q->material == req.matA || (req.matA == Material::Soil && q->material == Material::Rot)) met = true;
                                    } else if (isTreeGround(q->material)) {
                                        met = true;
                                    }
                                }
                            }
                        }
                        break;
                    }
                    case RequirementKind::NotSubmerged:
                        met = hasOpenOrGasNeighbor(planetoid_.grid, particles_, org.body);
                        break;
                    case RequirementKind::None:
                        break;
                }
                org.reqMet[ri] = met;
                if (met) {
                    org.reqTimers[ri] = req.maxTicks;
                } else {
                    org.reqTimers[ri] = std::max(0, org.reqTimers[ri] - ReqCheckStride);
                    allMet = false;
                    if (org.reqTimers[ri] <= 0) {
                        killOrganism(org);
                        break;
                    }
                }
            }
            if (!org.alive) continue;
        } else {
            for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                if (!org.reqMet[ri]) { allMet = false; break; }
            }
        }

        // 3. Species growth behavior when all requirements are met.
        if (allMet && !org.mature) {
            if (--org.growTimer <= 0) {
                org.growTimer = (org.species == SpeciesId::Kelp)
                    ? (22 + int(rng_() % 22U))
                    : (org.species == SpeciesId::Tree || org.species == SpeciesId::Mushroom)
                    ? (28 + int(rng_() % 28U))
                    : (50 + int(rng_() % 50U));
                growOrganismStep(org);
            }
        }

        // 4. Kelp gentle swaying behavior in water currents.
        if (org.species == SpeciesId::Kelp && org.body.size() >= 3) {
            if (--org.waveTimer <= 0) {
                org.waveTimer = 16 + int(rng_() % 10U);
                waveKelpStep(org);
            }
        }
    }

    std::erase_if(organisms_, [](const Organism& o) { return !o.alive; });
}

} // namespace sim
