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

bool hasAnyGasWithinRadius(const WorldGrid& grid, const ParticlePool& pool,
                           const std::vector<ParticleHandle>& body, int radius) {
    const int r2 = radius * radius;
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > r2) continue;
                const int nx = px + dx, ny = py + dy;
                if (!grid.inBounds(nx, ny)) continue;
                const auto* q = pool.get(grid.at(nx, ny));
                if (q && isFreeGas(*q)) return true;
            }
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
    info.maxAge = o->maxAge;
    info.growTimer = o->growTimer;
    info.reproTimer = o->reproTimer;
    info.mature = o->mature;
    info.reqTimers = o->reqTimers;
    info.reqMet = o->reqMet;
    info.hungerTimer = o->hungerTimer;
    info.maxHungerTicks = o->photosynth ? 1800 : speciesSpec(o->species).metabolism.maxHungerTicks;
    info.excreteTimer = o->excreteTimer;
    info.photosynth = o->photosynth;
    return info;
}

void Simulation::addLocalBioHeat(int cx, int cy, int radius, float deltaC, float minCap, float maxCap) {
    if (deltaC == 0.0f) return;
    const int r2 = radius * radius;
    bool changed = false;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy > r2) continue;
            const int nx = cx + dx, ny = cy + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q) continue;
            const float nextT = (deltaC > 0.0f)
                ? std::min(maxCap, std::max(q->temperature, q->temperature + deltaC))
                : std::max(minCap, std::min(q->temperature, q->temperature + deltaC));
            if (nextT != q->temperature) {
                q->temperature = std::clamp(nextT, MinTemperature, MaxTemperature);
                changed = true;
            }
        }
    }
    if (changed) {
        thermalActive_ = true;
        ++thermalRevision_;
    }
}

void Simulation::killOrganism(Organism& org, bool stressDeath) {
    if (!org.alive) return;
    org.alive = false;
    const auto spec = speciesSpec(org.species);
    const bool isMold = (org.species == SpeciesId::Mold);
    const bool isMicrobe = isPanspermiaMicrobe(org.species);
    const bool isYeast = (org.species == SpeciesId::Yeast);
    const bool isBurrower = (org.species == SpeciesId::Burrower);
    for (ParticleHandle h : org.body) {
        auto* p = particles_.get(h);
        if (!p || p->lifeId != org.id) continue;
        p->lifeId = 0;
        p->lifeSpecies = 0;
        if (isMicrobe) {
            const int px = p->x(), py = p->y();
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            if (stressDeath && spec.seedMaterial != Material{} && (rng_() % 4U) == 0U) {
                // 25% chance under stress: convert into hardy panspermia spore + upward escape pressure burst!
                p->material = spec.seedMaterial;
                p->mass = defaultParticleMass(spec.seedMaterial);
                p->aux0 = p->aux1 = 0;
                p->pendingReaction = RxNone;
                p->countdown = -1;
                planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, spec.seedMaterial);
                float ux = 0.0f, uy = -1.0f;
                const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
                if (g.strength > 0.0f) {
                    const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                    ux = -g.x / gm;
                    uy = -g.y / gm;
                }
                const float tx = -uy, ty = ux;
                const float spread = float(int(rng_() % 101U) - 50) * 0.01f;
                float vx = ux + tx * spread, vy = uy + ty * spread;
                const float vm = std::max(1e-4f, std::hypot(vx, vy));
                vx /= vm; vy /= vm;
                p->vx = std::clamp(vx * 3.0f, -3.2f, 3.2f);
                p->vy = std::clamp(vy * 3.0f, -3.2f, 3.2f);
                p->blockedTicks = 0;
                pressure_.addPressure(px, py, 8.0f);
                pressure_.addVelocity(px, py, vx * 6.0f, vy * 6.0f);
            } else {
                // Normal microbe death: turns straight into Rot (Yeast: 1-3 px capped at 3 based on anaerobic count).
                p->material = Material::Rot;
                p->mass = defaultParticleMass(Material::Rot);
                p->aux0 = p->aux1 = 0;
                p->pendingReaction = RxNone;
                p->countdown = -1;
                planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Rot);
                int extraRot = isYeast ? std::clamp(org.anaerobicCount / 4, 0, 2) : 0;
                constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                for (Cell d : dirs) {
                    if (extraRot <= 0) break;
                    const int nx = px + d.x, ny = py + d.y;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const ParticleHandle nh = planetoid_.grid.at(nx, ny)) {
                        const auto* q = particles_.get(nh);
                        if (!q || !isFreeGas(*q)) continue;
                        displaceFreeGasAt(nx, ny, Material::Rot);
                        if (planetoid_.grid.at(nx, ny)) continue;
                    }
                    if (spawn(Material::Rot, nx, ny)) --extraRot;
                }
            }
        } else if (isBurrower) {
            p->material = Material::Rot;
            p->mass = defaultParticleMass(Material::Rot);
            p->aux0 = p->aux1 = 0;
            planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Rot);
        } else if (isMold) {
            p->aux1 = 0;
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            // Mold death: 90% turns back into its underlying rock/soil, 10% turns into Rot!
            if ((rng_() % 10U) == 0U) {
                p->material = Material::Rot;
                p->mass = defaultParticleMass(Material::Rot);
                planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Rot);
            }
        } else if (p->material == Material::Leaf || p->material == Material::Fungus) {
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

bool Simulation::consumeRootSubstrate(const Organism& org) {
    if (org.body.empty()) return false;
    const auto* rootP = particles_.get(org.body[0]);
    if (!rootP) return false;
    const int rx = rootP->x(), ry = rootP->y();

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(rx) + 0.5f, float(ry) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    const int upX = int(std::lround(ux)), upY = int(std::lround(uy));
    const int downX = -upX, downY = -upY;
    const bool grassOnlySoil = (org.species == SpeciesId::Grass);

    // Count ground neighbors directly supporting the root so we never uproot ourselves.
    int rootGroundCount = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int nx = rx + dx, ny = ry + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q || q->lifeId != 0) continue;
            if (grassOnlySoil ? (q->material == Material::Soil || q->material == Material::Rot) : isTreeGround(q->material))
                ++rootGroundCount;
        }
    }

    auto isSurfaceExposed = [&](int wx, int wy) {
        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (Cell d : dirs) {
            const int nx = wx + d.x, ny = wy + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) return true;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) return true;
            const auto* q = particles_.get(nh);
            if (!q || isFreeGas(*q) || q->material == Material::Water || q->material == Material::Brine) return true;
        }
        return false;
    };

    std::vector<Cell> tier0, tier1, tier2, tier3;
    for (int dy = -7; dy <= 7; ++dy) {
        for (int dx = -7; dx <= 7; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 49) continue;
            // Never hollow out the cell directly underneath our own root!
            if (dx == downX && dy == downY) continue;
            const bool adjRoot = (std::abs(dx) <= 1 && std::abs(dy) <= 1);
            if (adjRoot && rootGroundCount <= 2) continue;

            const int wx = rx + dx, wy = ry + dy;
            if (!planetoid_.grid.inBounds(wx, wy)) continue;
            const auto* q = particles_.get(planetoid_.grid.at(wx, wy));
            if (!q || q->lifeId != 0 || q->solidGroup != 0 || !isTreeGround(q->material)) continue;
            const bool isSoil = (q->material == Material::Soil || q->material == Material::Rot);
            if (grassOnlySoil && !isSoil) continue;

            // Never consume a ground pixel touching ANY living organism above/beside it
            // so dense forests don't undermine neighboring trunks!
            bool supportsLife = false;
            for (int sy = -1; sy <= 1 && !supportsLife; ++sy) {
                for (int sx = -1; sx <= 1 && !supportsLife; ++sx) {
                    if (sx == 0 && sy == 0) continue;
                    const int ax = wx + sx, ay = wy + sy;
                    if (!planetoid_.grid.inBounds(ax, ay)) continue;
                    if (const auto* np = particles_.get(planetoid_.grid.at(ax, ay)); np && np->lifeId != 0)
                        supportsLife = true;
                }
            }
            if (supportsLife) continue;

            const bool surface = isSurfaceExposed(wx, wy);
            const float inward = -(float(dx) * ux + float(dy) * uy);
            if (surface && !adjRoot && isSoil) tier0.push_back({wx, wy});
            else if (surface) tier1.push_back({wx, wy});
            else if (!adjRoot && inward <= 2.5f) tier2.push_back({wx, wy});
            else tier3.push_back({wx, wy});
        }
    }

    const auto* pool = !tier0.empty() ? &tier0 : !tier1.empty() ? &tier1 : !tier2.empty() ? &tier2 : !tier3.empty() ? &tier3 : nullptr;
    if (!pool) return false;
    const Cell pick = (*pool)[rng_() % pool->size()];
    return eraseAt(pick.x, pick.y);
}

bool Simulation::growOrganismStep(Organism& org, bool consumeSubstrate) {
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
        if (consumeSubstrate) {
            // 1 consumed root-area substrate grain fuels 3 pixels of growth (matched by ~34% Leaf/Fungus -> Rot decay).
            if (org.growthFuel == 0) {
                if (!consumeRootSubstrate(org)) return false;
                org.growthFuel = 3;
            }
            --org.growthFuel;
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

    // --- DEEP-ROOT VINE GROWTH: downward woody taproot seeking heat + surface leafy vine ---
    if (org.species == SpeciesId::DeepVine) {
        if (int(org.body.size()) >= MaxSolidClusterSize - 4) {
            org.mature = true;
            return false;
        }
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

        // Phase A: extend woody taproot downward toward heat sources (up to org.maxHeight px deep).
        if (org.trunkHeight < org.maxHeight && ((org.body.size() & 1U) == 1U || org.trunkHeight < 10)) {
            // Find deepest Wood pixel in body to continue taproot from.
            const Particle* deepP = root;
            float bestDepth = -1e9f;
            for (ParticleHandle bh : org.body) {
                const auto* bp = particles_.get(bh);
                if (!bp || bp->material != Material::Wood) continue;
                const float d = -(float(bp->x() - rx) * ux + float(bp->y() - ry) * uy);
                if (d > bestDepth) { bestDepth = d; deepP = bp; }
            }
            const int dx0 = deepP->x(), dy0 = deepP->y();
            // Sense heat within a wide radius (18 px) around taproot tip to steer toward Lava/Calorite/hot rock!
            float heatBias = 0.0f;
            float maxHeat = 40.0f;
            for (int sy = -18; sy <= 18; sy += 3) {
                for (int sx = -18; sx <= 18; sx += 3) {
                    const int hx = dx0 + sx, hy = dy0 + sy;
                    if (!planetoid_.grid.inBounds(hx, hy)) continue;
                    const auto* hq = particles_.get(planetoid_.grid.at(hx, hy));
                    if (!hq) continue;
                    const float hScore = (hq->material == Material::Calorite || hq->material == Material::Lava)
                        ? 600.0f : hq->temperature;
                    if (hScore > maxHeat) {
                        maxHeat = hScore;
                        const float lat = float(sx) * tx + float(sy) * ty;
                        heatBias = (lat > 0.5f) ? 1.0f : ((lat < -0.5f) ? -1.0f : 0.0f);
                    }
                }
            }
            // Strictly 4-connected steps so every taproot pixel always fuses cleanly into the same SolidCluster!
            const Cell inMain = (std::abs(ux) >= std::abs(uy))
                ? Cell{ux >= 0.0f ? -1 : 1, 0}
                : Cell{0, uy >= 0.0f ? -1 : 1};
            const Cell latPos = (inMain.x != 0) ? Cell{0, ty >= 0.0f ? 1 : -1} : Cell{tx >= 0.0f ? 1 : -1, 0};
            const Cell latNeg = {-latPos.x, -latPos.y};
            const Cell biasDir = (heatBias > 0.0f) ? latPos : (heatBias < 0.0f ? latNeg : ((rng_() & 1U) ? latPos : latNeg));
            const Cell otherDir = {-biasDir.x, -biasDir.y};
            // Alternate inward & heat-biased lateral steps when heat is off-axis so the root angles smoothly toward heat!
            const bool steerSide = (heatBias != 0.0f) && ((org.trunkHeight % 3) == 1);
            const std::array<Cell, 3> rootTries = steerSide
                ? std::array<Cell, 3>{biasDir, inMain, otherDir}
                : std::array<Cell, 3>{inMain, biasDir, otherDir};

            bool grewRoot = false;
            for (Cell d : rootTries) {
                if (d.x == 0 && d.y == 0) continue;
                const int nx = dx0 + d.x, ny = dy0 + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) {
                    // Cross small underground cavities/caves instead of giving up!
                    if (addOrganismPixel(nx, ny, Material::Wood, rootOwner, false)) {
                        ++org.trunkHeight;
                        grewRoot = true;
                        break;
                    }
                } else if (auto* qp = particles_.get(nh); qp && qp->lifeId == 0 && !isSolid(qp->material) &&
                           qp->material != Material::Lava && qp->material != Material::Calorite) {
                    if (isFreeGas(*qp)) {
                        if (addOrganismPixel(nx, ny, Material::Wood, rootOwner, false)) {
                            ++org.trunkHeight;
                            grewRoot = true;
                            break;
                        }
                    } else if (qp->solidGroup == 0 && (isPowderMaterial(qp->material) || isLiquidLike(*qp))) {
                        if (qp->owner != rootOwner) planetoid_.grid.transfer(*qp, nh, rootOwner);
                        qp->material = Material::Wood;
                        qp->mass = defaultParticleMass(Material::Wood);
                        qp->lifeId = org.id;
                        qp->lifeSpecies = static_cast<std::uint8_t>(SpeciesId::DeepVine);
                        qp->pendingReaction = RxNone;
                        qp->countdown = -1;
                        planetoid_.grid.layer(qp->owner).replace(qp->local.x, qp->local.y, nh, Material::Wood);
                        planetoid_.grid.disturb(nx, ny, qp->owner);
                        org.body.push_back(nh);
                        org.bodyOffsets.push_back({nx - rx, ny - ry});
                        org.waveOffsets.push_back(0);
                        if (org.body.size() == 2) fuseExisting(rx, ry);
                        fuseExisting(nx, ny);
                        ++org.trunkHeight;
                        ++visualRevision_;
                        grewRoot = true;
                        break;
                    }
                }
            }
            if (grewRoot) return true;
            org.trunkHeight = org.maxHeight; // Reached Lava/Calorite/solid barrier: taproot complete!
        }

        // Phase B: grow surface leafy vine (3-7 px spread, <= 4 px above root).
        const float vineW = float(std::clamp(int(org.canopyStyle), 3, 7));
        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        std::vector<Cell> cands;
        for (ParticleHandle bh : org.body) {
            const auto* bp = particles_.get(bh);
            if (!bp) continue;
            for (Cell d : dirs) {
                const int wx = bp->x() + d.x, wy = bp->y() + d.y;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const ParticleHandle occ = planetoid_.grid.at(wx, wy);
                if (occ) {
                    const auto* oq = particles_.get(occ);
                    if (!oq || !isFreeGas(*oq)) continue;
                }
                const float rdx = float(wx - rx), rdy = float(wy - ry);
                const float h = rdx * ux + rdy * uy;
                const float lat = std::abs(rdx * tx + rdy * ty);
                if (h < -0.5f || h > 4.2f || lat > vineW) continue;
                cands.push_back({wx, wy});
            }
        }
        if (!cands.empty()) {
            const Cell pick = cands[rng_() % cands.size()];
            return addOrganismPixel(pick.x, pick.y, Material::Leaf, rootOwner);
        }
        if (org.trunkHeight >= org.maxHeight) org.mature = true;
        return false;
    }

    // --- MOSS GROWTH: shallow carpet (<= 2 px deep) replacing surface soil/rock with Leaf ---
    if (org.species == SpeciesId::Moss) {
        if (int(org.body.size()) >= org.maxHeight) {
            org.mature = true;
            return false;
        }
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

        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        auto isNearSurface = [&](int wx, int wy) {
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    if (dx * dx + dy * dy > 4) continue;
                    const int nx = wx + dx, ny = wy + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) return true;
                    const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                    if (!nh) return true;
                    if (const auto* q = particles_.get(nh); q && isFreeGas(*q)) return true;
                }
            }
            return false;
        };

        const float patchRad = 2.5f + float(org.maxHeight) * 0.22f;
        std::vector<ParticleHandle> cands;
        for (ParticleHandle bh : org.body) {
            const auto* bp = particles_.get(bh);
            if (!bp) continue;
            for (Cell d : dirs) {
                const int wx = bp->x() + d.x, wy = bp->y() + d.y;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const ParticleHandle nh = planetoid_.grid.at(wx, wy);
                if (!nh) continue;
                const auto* q = particles_.get(nh);
                if (!q || q->lifeId != 0 || q->solidGroup != 0 || !isTreeGround(q->material)) continue;
                const float rdx = float(wx - rx), rdy = float(wy - ry);
                const float inward = -(rdx * ux + rdy * uy);
                const float lat = std::abs(rdx * tx + rdy * ty);
                if (inward > 2.15f || inward < -1.5f || lat > patchRad) continue;
                if (!isNearSurface(wx, wy)) continue;
                if (std::find(cands.begin(), cands.end(), nh) == cands.end()) cands.push_back(nh);
            }
        }
        if (cands.empty()) {
            org.mature = true;
            return false;
        }
        const ParticleHandle pickH = cands[rng_() % cands.size()];
        auto* qp = particles_.get(pickH);
        if (!qp) return false;
        if (qp->owner != rootOwner) planetoid_.grid.transfer(*qp, pickH, rootOwner);
        qp->material = Material::Leaf;
        qp->mass = defaultParticleMass(Material::Leaf);
        qp->lifeId = org.id;
        qp->lifeSpecies = static_cast<std::uint8_t>(SpeciesId::Moss);
        qp->pendingReaction = RxNone;
        qp->countdown = -1;
        planetoid_.grid.layer(qp->owner).replace(qp->local.x, qp->local.y, pickH, Material::Leaf);
        planetoid_.grid.disturb(qp->x(), qp->y(), qp->owner);
        org.body.push_back(pickH);
        org.bodyOffsets.push_back({qp->x() - rx, qp->y() - ry});
        org.waveOffsets.push_back(0);
        if (org.body.size() == 2) fuseExisting(rx, ry);
        fuseExisting(qp->x(), qp->y());
        if (int(org.body.size()) >= org.maxHeight) org.mature = true;
        ++visualRevision_;
        return true;
    }

    // --- MOLD GROWTH: semicircular colony (<= 8 px deep) impregnating host rock/soil in-place ---
    if (org.species == SpeciesId::Mold) {
        if (int(org.body.size()) >= MaxSolidClusterSize - 4) {
            org.mature = true;
            return false;
        }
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

        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        const float rad = float(std::clamp(org.maxHeight, 3, 8));
        const float rad2 = (rad + 0.35f) * (rad + 0.35f);
        std::vector<ParticleHandle> cands;
        for (ParticleHandle bh : org.body) {
            const auto* bp = particles_.get(bh);
            if (!bp) continue;
            for (Cell d : dirs) {
                const int wx = bp->x() + d.x, wy = bp->y() + d.y;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const ParticleHandle nh = planetoid_.grid.at(wx, wy);
                if (!nh) continue;
                const auto* q = particles_.get(nh);
                if (!q || q->lifeId != 0 || q->solidGroup != 0 || !isTreeGround(q->material)) continue;
                const float rdx = float(wx - rx), rdy = float(wy - ry);
                const float inward = -(rdx * ux + rdy * uy);
                const float lat = rdx * tx + rdy * ty;
                if (inward < -1.2f || inward > 8.2f) continue;
                const float jitter = ((q->visualSeed & 3U) == 0U) ? 0.55f : 0.0f;
                if (inward * inward + lat * lat > rad2 + jitter) continue;
                if (std::find(cands.begin(), cands.end(), nh) == cands.end()) cands.push_back(nh);
            }
        }
        if (cands.empty()) {
            org.mature = true;
            return false;
        }
        const ParticleHandle pickH = cands[rng_() % cands.size()];
        auto* qp = particles_.get(pickH);
        if (!qp) return false;
        if (qp->owner != rootOwner) planetoid_.grid.transfer(*qp, pickH, rootOwner);
        // Keep the host rock/soil Material intact so hoverover shows "Mold (<ROCK>)"!
        qp->lifeId = org.id;
        qp->lifeSpecies = static_cast<std::uint8_t>(SpeciesId::Mold);
        qp->aux1 = org.colorVariant;
        qp->pendingReaction = RxNone;
        qp->countdown = -1;
        planetoid_.grid.disturb(qp->x(), qp->y(), qp->owner);
        org.body.push_back(pickH);
        org.bodyOffsets.push_back({qp->x() - rx, qp->y() - ry});
        org.waveOffsets.push_back(0);
        if (org.body.size() == 2) fuseExisting(rx, ry);
        fuseExisting(qp->x(), qp->y());
        ++visualRevision_;
        return true;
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

    ParticleHandle rootH = 0;
    Particle* root = nullptr;
    if (const ParticleHandle occ = planetoid_.grid.at(x, y)) {
        auto* oq = particles_.get(occ);
        const bool okWater = (species == SpeciesId::Kelp) && oq && (oq->material == Material::Water || oq->material == Material::Brine);
        const bool okInfectGround = (species == SpeciesId::Moss || species == SpeciesId::Mold ||
            species == SpeciesId::Burrower || species == SpeciesId::CoreEater) &&
            oq && oq->lifeId == 0 && oq->solidGroup == 0 && isTreeGround(oq->material);
        if (okInfectGround) {
            rootH = occ;
            root = oq;
            if (species != SpeciesId::Mold) {
                root->material = spec.primaryMaterial;
                root->mass = defaultParticleMass(spec.primaryMaterial);
                planetoid_.grid.layer(root->owner).replace(root->local.x, root->local.y, rootH, spec.primaryMaterial);
            }
            planetoid_.grid.disturb(x, y, root->owner);
        } else {
            if (!oq || (!isFreeGas(*oq) && !okWater)) return false;
            if (okWater) {
                eraseAt(x, y);
            } else {
                displaceFreeGasAt(x, y, spec.primaryMaterial);
            }
            if (planetoid_.grid.at(x, y)) return false;
        }
    }
    if (!root) {
        Material spawnMat = spec.primaryMaterial;
        if (species == SpeciesId::Mold) {
            // Adopt adjacent rock/soil material if placed right on a surface!
            for (int dy = -1; dy <= 1 && spawnMat == spec.primaryMaterial; ++dy) {
                for (int dx = -1; dx <= 1 && spawnMat == spec.primaryMaterial; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = x + dx, ny = y + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && isTreeGround(q->material))
                        spawnMat = q->material;
                }
            }
        }
        if (!spawn(spawnMat, x, y)) return false;
        rootH = planetoid_.grid.at(x, y);
        root = particles_.get(rootH);
        if (!root) return false;
    }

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
    if (spec.lifespanMax > 0 && spec.lifespanMax >= spec.lifespanMin) {
        org.maxAge = spec.lifespanMin + int(rng_() % static_cast<unsigned>(spec.lifespanMax - spec.lifespanMin + 1));
    }
    if (spec.reproduces && spec.reproMaxTicks >= spec.reproMinTicks) {
        org.reproTimer = spec.reproMinTicks + int(rng_() % static_cast<unsigned>(spec.reproMaxTicks - spec.reproMinTicks + 1));
    }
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
    } else if (species == SpeciesId::Moss) {
        org.maxHeight = 5 + int(rng_() % 10U); // 5-14 px shallow patch (<= 2 px deep)
        org.growTimer = 40 + int(rng_() % 40U);
    } else if (species == SpeciesId::Mold) {
        org.maxHeight = 4 + int(rng_() % 5U); // 4-8 px semicircular colony radius/depth
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 6U); // 6 fun moldy colors!
        org.growTimer = 30 + int(rng_() % 30U);
        root->aux1 = org.colorVariant;
    } else if (species == SpeciesId::Yeast || species == SpeciesId::Methanogen ||
               species == SpeciesId::Thermophile || species == SpeciesId::Serpentinizer ||
               species == SpeciesId::Carbonate || species == SpeciesId::CryoLichen ||
               species == SpeciesId::CoreEater) {
        org.maxHeight = 1;
        org.mature = true;
        org.hungerTimer = spec.metabolism.maxHungerTicks;
        org.sugarFuel = 12;
        org.anaerobicCount = 0;
        org.moving = false;
        org.moveStateTimer = spec.moveRestMin + int(rng_() % static_cast<unsigned>(std::max(1, spec.moveRestMax - spec.moveRestMin + 1)));
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::Burrower) {
        org.maxHeight = 4 + int(rng_() % 3U); // Grows 2 -> 4-6 px long as it tunnels!
        org.mature = true;
        org.hungerTimer = spec.metabolism.maxHungerTicks;
        org.sugarFuel = 0;
        org.moving = true;
        org.moveStepCooldown = 6;
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::DeepVine) {
        org.maxHeight = 35 + int(rng_() % 31U); // 35-65 px deep geothermal taproot
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(3U + (rng_() % 5U)); // 3-7 px surface vine spread
        org.growTimer = 24 + int(rng_() % 22U);
    } else {
        org.maxHeight = 3 + int(rng_() % 4U); // 3-6 px tall
        org.growTimer = 45 + int(rng_() % 55U);
    }
    if (species == SpeciesId::Grass || species == SpeciesId::Tree || species == SpeciesId::Moss) {
        org.photosynth = photosynthesisEnabled(species);
        if (org.photosynth) {
            org.hungerTimer = 1800;
            org.excreteTimer = 70 + int(rng_() % 60U);
            org.excreteCredits = 0;
        }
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
            if (!growOrganismStep(org, false)) break;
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
    if (spec.lifespanMax > 0 && spec.lifespanMax >= spec.lifespanMin) {
        org.maxAge = spec.lifespanMin + int(rng_() % static_cast<unsigned>(spec.lifespanMax - spec.lifespanMin + 1));
    }
    if (spec.reproduces && spec.reproMaxTicks >= spec.reproMinTicks) {
        org.reproTimer = spec.reproMinTicks + int(rng_() % static_cast<unsigned>(spec.reproMaxTicks - spec.reproMinTicks + 1));
    }
    p->aux0 = 0;
    p->aux1 = 0;
    Material rootMat = spec.primaryMaterial;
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
    } else if (species == SpeciesId::Moss) {
        org.maxHeight = 5 + int(rng_() % 10U);
        org.growTimer = 40 + int(rng_() % 40U);
    } else if (species == SpeciesId::Mold) {
        org.maxHeight = 4 + int(rng_() % 5U); // 4-8 px semicircular colony
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 6U);
        org.growTimer = 30 + int(rng_() % 30U);
        p->aux1 = org.colorVariant;
        // Adopt the adjacent rock/soil material so Mold starts impregnated as "Mold (<ROCK>)"!
        for (int dy = -1; dy <= 1 && rootMat == spec.primaryMaterial; ++dy) {
            for (int dx = -1; dx <= 1 && rootMat == spec.primaryMaterial; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && isTreeGround(q->material))
                    rootMat = q->material;
            }
        }
    } else if (species == SpeciesId::Yeast || species == SpeciesId::Methanogen ||
               species == SpeciesId::Thermophile || species == SpeciesId::Serpentinizer ||
               species == SpeciesId::Carbonate || species == SpeciesId::CryoLichen ||
               species == SpeciesId::CoreEater) {
        org.maxHeight = 1;
        org.mature = true;
        org.hungerTimer = spec.metabolism.maxHungerTicks;
        org.sugarFuel = 12;
        org.anaerobicCount = 0;
        org.moving = false;
        org.moveStateTimer = spec.moveRestMin + int(rng_() % static_cast<unsigned>(std::max(1, spec.moveRestMax - spec.moveRestMin + 1)));
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::Burrower) {
        org.maxHeight = 4 + int(rng_() % 3U); // Grows 2 -> 4-6 px long as it tunnels!
        org.mature = true;
        org.hungerTimer = spec.metabolism.maxHungerTicks;
        org.sugarFuel = 0;
        org.moving = true;
        org.moveStepCooldown = 6;
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::DeepVine) {
        org.maxHeight = 35 + int(rng_() % 31U); // 35-65 px deep geothermal taproot
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(3U + (rng_() % 5U)); // 3-7 px surface vine spread
        org.growTimer = 24 + int(rng_() % 22U);
    } else {
        org.maxHeight = 3 + int(rng_() % 4U); // 3-6 px tall
        org.growTimer = 45 + int(rng_() % 55U);
    }
    if (species == SpeciesId::Grass || species == SpeciesId::Tree || species == SpeciesId::Moss) {
        org.photosynth = photosynthesisEnabled(species);
        if (org.photosynth) {
            org.hungerTimer = 1800;
            org.excreteTimer = 70 + int(rng_() % 60U);
            org.excreteCredits = 0;
        }
    }
    org.alive = true;
    for (std::uint8_t i = 0; i < spec.requirementCount; ++i) {
        org.reqTimers[i] = spec.requirements[i].maxTicks;
        org.reqMet[i] = true;
    }
    p->material = rootMat;
    p->mass = defaultParticleMass(rootMat);
    p->lifeId = org.id;
    p->lifeSpecies = static_cast<std::uint8_t>(species);
    p->pendingReaction = RxNone;
    p->countdown = -1;
    planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, seedHandle, rootMat);
    planetoid_.grid.disturb(px, py, p->owner);
    org.body.push_back(seedHandle);
    org.bodyOffsets.push_back({0, 0});
    org.waveOffsets.push_back(0);
    organisms_.push_back(std::move(org));
    ++visualRevision_;
    return true;
}

bool Simulation::reproduceOrganismStep(Organism& org) {
    if (org.body.empty()) return false;
    const auto spec = speciesSpec(org.species);
    if (!spec.reproduces || spec.seedMaterial == Material{}) return false;
    const auto* rootP = particles_.get(org.body[0]);
    if (!rootP) return false;

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(rootP->x()) + 0.5f, float(rootP->y()) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    const float tx = -uy, ty = ux;

    // Special Mold behavior: 50% of the time, implant a MoldSpore directly into rock/soil
    // 3-5 px outward from the colony's outer edge to seed a brand-new colony!
    if (org.species == SpeciesId::Mold && (rng_() % 100U) < 50U) {
        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        // Pick a perimeter pixel that touches non-Mold ground.
        std::vector<ParticleHandle> edge;
        for (ParticleHandle bh : org.body) {
            const auto* bp = particles_.get(bh);
            if (!bp) continue;
            for (Cell d : dirs) {
                const int nx = bp->x() + d.x, ny = bp->y() + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && q->lifeId == 0 && isTreeGround(q->material)) {
                    edge.push_back(bh);
                    break;
                }
            }
        }
        if (!edge.empty()) {
            const auto* src = particles_.get(edge[rng_() % edge.size()]);
            if (src) {
                const float rdx = float(src->x() - rootP->x()), rdy = float(src->y() - rootP->y());
                const float latSign = ((rdx * tx + rdy * ty) >= 0.0f) ? 1.0f : -1.0f;
                const float dist = 3.0f + float(rng_() % 3U); // 3-5 px beyond edge
                int ix = src->x() + int(std::lround(tx * latSign * dist));
                int iy = src->y() + int(std::lround(ty * latSign * dist));
                // Follow planetoid curvature inward by up to 2 px if the tangent stepped into air!
                for (int inStep = 0; inStep <= 2; ++inStep) {
                    const int cx = ix - int(std::lround(ux * float(inStep)));
                    const int cy = iy - int(std::lround(uy * float(inStep)));
                    if (!planetoid_.grid.inBounds(cx, cy)) continue;
                    if (const auto* cp = particles_.get(planetoid_.grid.at(cx, cy)); cp && isTreeGround(cp->material)) {
                        ix = cx; iy = cy;
                        break;
                    }
                }
                if (planetoid_.grid.inBounds(ix, iy)) {
                    const ParticleHandle th = planetoid_.grid.at(ix, iy);
                    if (auto* tp = particles_.get(th); tp && tp->lifeId == 0 && tp->solidGroup == 0 && isTreeGround(tp->material)) {
                        bool clear = true;
                        for (int dy = -1; dy <= 1 && clear; ++dy) {
                            for (int dx = -1; dx <= 1 && clear; ++dx) {
                                const int nx = ix + dx, ny = iy + dy;
                                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                if (q && (q->material == Material::MoldSpore ||
                                    (q->lifeId != 0 && static_cast<SpeciesId>(q->lifeSpecies) == SpeciesId::Mold)))
                                    clear = false;
                            }
                        }
                        if (clear) {
                            tp->material = Material::MoldSpore;
                            tp->mass = defaultParticleMass(Material::MoldSpore);
                            tp->aux0 = tp->aux1 = 0;
                            planetoid_.grid.layer(tp->owner).replace(tp->local.x, tp->local.y, th, Material::MoldSpore);
                            planetoid_.grid.disturb(ix, iy, tp->owner);
                            ++visualRevision_;
                            return true;
                        }
                    }
                }
            }
        }
    }

    // Choose a surface/outer launch pixel on the organism's body.
    std::vector<ParticleHandle> launchers;
    constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
    const bool isKelp = (org.species == SpeciesId::Kelp);
    auto isLaunchOpen = [&](int wx, int wy) {
        if (!planetoid_.grid.inBounds(wx, wy)) return false;
        const ParticleHandle nh = planetoid_.grid.at(wx, wy);
        if (!nh) return !isKelp;
        const auto* q = particles_.get(nh);
        if (!q) return !isKelp;
        if (isKelp) return (q->material == Material::Water || q->material == Material::Brine) && q->solidGroup == 0 && q->lifeId == 0;
        return isFreeGas(*q);
    };

    for (std::size_t i = 0; i < org.body.size(); ++i) {
        const ParticleHandle bh = org.body[i];
        const auto* bp = particles_.get(bh);
        if (!bp) continue;
        if (org.species == SpeciesId::Tree && bp->material != Material::Leaf && org.body.size() > 3) continue;
        if (org.species == SpeciesId::Mushroom && bp->aux0 != 1 && org.body.size() > 2) continue;
        if ((org.species == SpeciesId::Grass || org.species == SpeciesId::Kelp) && i < org.body.size() / 2) continue;
        for (Cell d : dirs) {
            if (isLaunchOpen(bp->x() + d.x, bp->y() + d.y)) {
                launchers.push_back(bh);
                break;
            }
        }
    }
    if (launchers.empty()) return false;
    const auto* lp = particles_.get(launchers[rng_() % launchers.size()]);
    if (!lp) return false;
    const int lx0 = lp->x(), ly0 = lp->y();

    // Local seed crowding cap: skip if >= 3 seeds of this species are already within radius 6.
    int nearbySeeds = 0;
    for (int dy = -6; dy <= 6; ++dy) {
        for (int dx = -6; dx <= 6; ++dx) {
            if (dx * dx + dy * dy > 36) continue;
            const int nx = lx0 + dx, ny = ly0 + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->material == spec.seedMaterial) {
                if (++nearbySeeds >= 3) return false;
            }
        }
    }

    // Pick an open/gas (or water for Kelp) neighbor cell to emit the seed into.
    std::array<Cell, 4> openDirs{};
    int openCount = 0;
    for (Cell d : dirs) {
        if (isLaunchOpen(lx0 + d.x, ly0 + d.y)) openDirs[openCount++] = d;
    }
    if (openCount == 0) return false;
    const Cell pickD = openDirs[rng_() % static_cast<unsigned>(openCount)];
    const int sx = lx0 + pickD.x, sy = ly0 + pickD.y;

    if (planetoid_.grid.at(sx, sy)) {
        if (isKelp) eraseAt(sx, sy);
        else displaceFreeGasAt(sx, sy, spec.seedMaterial);
        if (planetoid_.grid.at(sx, sy)) return false;
    }
    if (!spawn(spec.seedMaterial, sx, sy)) return false;
    const ParticleHandle sh = planetoid_.grid.at(sx, sy);
    auto* sp = particles_.get(sh);
    if (!sp) return false;

    // Launch seed with an upward + randomized tangential kick and a gentle pressure puff!
    // For ground-hugging patches/colonies (Moss & Mold), bias tangential spread outward so
    // dispersed seeds arc cleanly past the parent colony instead of landing right back on top of it.
    float spread = (float(int(rng_() % 201U) - 100) / 100.0f) * 1.1f;
    if (org.species == SpeciesId::Moss || org.species == SpeciesId::Mold) {
        const float dirSign = (rng_() & 1U) ? 1.0f : -1.0f;
        spread = dirSign * (0.65f + float(rng_() % 75U) / 100.0f);
    }
    float vx = ux * 0.9f + tx * spread;
    float vy = uy * 0.9f + ty * spread;
    const float vm = std::max(1e-4f, std::hypot(vx, vy));
    vx /= vm;
    vy /= vm;
    sp->vx = std::clamp(vx * spec.puffSpeed, -3.0f, 3.0f);
    sp->vy = std::clamp(vy * spec.puffSpeed, -3.0f, 3.0f);
    sp->blockedTicks = 0;

    if (spec.puffPressure > 0.0f) {
        pressure_.addPressure(sx, sy, spec.puffPressure);
        pressure_.addVelocity(sx, sy, vx * spec.puffPressure * 0.7f, vy * spec.puffPressure * 0.7f);
    }
    planetoid_.grid.disturb(sx, sy, sp->owner);
    ++visualRevision_;
    return true;
}

void Simulation::stepMicrobeMovement(Organism& org) {
    if (org.body.size() != 1) return;
    const auto spec = speciesSpec(org.species);
    if (!spec.isMobile) return;
    const ParticleHandle h = org.body[0];
    auto* p = particles_.get(h);
    if (!p || p->lifeId != org.id || p->solidGroup != 0) return;

    if (--org.moveStateTimer <= 0) {
        org.moving = !org.moving;
        if (org.moving) {
            org.moveDir = (rng_() & 1U) ? 1 : -1;
            org.moveStateTimer = spec.moveBurstMin + int(rng_() % static_cast<unsigned>(std::max(1, spec.moveBurstMax - spec.moveBurstMin + 1)));
            org.moveStepCooldown = 2;
        } else {
            org.moveStateTimer = spec.moveRestMin + int(rng_() % static_cast<unsigned>(std::max(1, spec.moveRestMax - spec.moveRestMin + 1)));
        }
        return;
    }
    if (!org.moving || --org.moveStepCooldown > 0) return;
    org.moveStepCooldown = 6 + int(rng_() % 5U);

    const int px = p->x(), py = p->y();
    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    const float tx = -uy * float(org.moveDir), ty = ux * float(org.moveDir);
    const int txStep = std::clamp(int(std::lround(tx)), -1, 1);
    const int tyStep = std::clamp(int(std::lround(ty)), -1, 1);
    const int uxStep = std::clamp(int(std::lround(ux)), -1, 1);
    const int uyStep = std::clamp(int(std::lround(uy)), -1, 1);
    if (txStep == 0 && tyStep == 0) return;

    auto isSwimLiquid = [](Material m) {
        return m == Material::Water || m == Material::Brine || m == Material::Ethanol;
    };
    auto touchesGround = [&](int cx, int cy) {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                // Only non-living ground/solid counts as support (never another microbe or plant!).
                if (q && q->lifeId == 0 && !isFreeGas(*q) && !isSwimLiquid(q->material)) return true;
            }
        }
        return false;
    };
    auto inLiquid = [&](int cx, int cy) {
        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (Cell d : dirs) {
            const int nx = cx + d.x, ny = cy + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (q && isSwimLiquid(q->material)) return true;
        }
        return false;
    };
    // If airborne (not touching non-living ground and not in liquid), let gravity pull it back down!
    if (!touchesGround(px, py) && !inLiquid(px, py)) return;

    const std::array<Cell, 3> tries{{
        {txStep, tyStep},
        {std::clamp(txStep + uxStep, -1, 1), std::clamp(tyStep + uyStep, -1, 1)},
        {std::clamp(txStep - uxStep, -1, 1), std::clamp(tyStep - uyStep, -1, 1)}
    }};
    for (Cell d : tries) {
        if (d.x == 0 && d.y == 0) continue;
        const int nx = px + d.x, ny = py + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) continue;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) {
            if (!touchesGround(nx, ny)) continue;
            if (planetoid_.grid.move(*p, h, nx, ny)) {
                planetoid_.grid.disturb(nx, ny, p->owner);
                ++visualRevision_;
                return;
            }
        } else if (auto* q = particles_.get(nh); q && q->lifeId == 0 && q->membraneId == 0 && q->solidGroup == 0) {
            const bool swim = isSwimLiquid(q->material);
            if (!swim && !isFreeGas(*q)) continue;
            if (!swim && !touchesGround(nx, ny)) continue;
            if (swapParticles(h, nh)) {
                planetoid_.grid.disturb(p->x(), p->y(), p->owner);
                ++visualRevision_;
                return;
            }
        }
    }
    // Blocked in chosen direction: reverse next wiggle!
    org.moveDir = -org.moveDir;
}

void Simulation::stepYeastMetabolism(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    const int maxH = spec.metabolism.maxHungerTicks;
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true);
        return;
    }
    const auto* p = particles_.get(org.body[0]);
    if (!p) return;
    const int px = p->x(), py = p->y();

    // 1. Occasionally eat 1 Soil/Rot pixel within radius 3 to gain +15 sugar units
    //    (checked every 48 ticks when low so anaerobic ethanol production stays well-paced).
    if (org.sugarFuel <= 2 && ((org.age + int(org.id)) % 48) == 0) {
        bool ateSoil = false;
        for (int dy = -3; dy <= 3 && !ateSoil; ++dy) {
            for (int dx = -3; dx <= 3 && !ateSoil; ++dx) {
                if (dx * dx + dy * dy > 9 || (dx == 0 && dy == 0)) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && q->lifeId == 0 && q->solidGroup == 0 &&
                    (q->material == Material::Soil || q->material == Material::Rot)) {
                    if (eraseAt(nx, ny)) {
                        org.sugarFuel += 15;
                        ateSoil = true;
                    }
                }
            }
        }
    }

    // 2. Respiration every 12 ticks (~50% chance -> brisk ~24-tick cycle; prefers aerobic O2 -> CO2 over anaerobic -> CO2 + Ethanol).
    if (((org.age + int(org.id)) % 12) != 0 || org.sugarFuel <= 0) return;
    if ((rng_() % 100U) >= 50U) return;

    // Aerobic search: large radius 14 px because O2 may be only a trace gas!
    ParticleHandle o2Handle = 0;
    for (int r = 1; r <= 14 && !o2Handle; r += 2) {
        for (int dy = -r; dy <= r && !o2Handle; ++dy) {
            for (int dx = -r; dx <= r && !o2Handle; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > r * r || d2 <= (r - 2) * (r - 2)) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) continue;
                const auto* q = particles_.get(nh);
                if (q && q->material == Material::Oxygen && q->lifeId == 0 && q->membraneId == 0) {
                    o2Handle = nh;
                }
            }
        }
    }

    if (o2Handle) {
        // Aerobic respiration: 1 sugar + O2 -> CO2 (exact 1:1 gas replacement!)
        if (auto* o2 = particles_.get(o2Handle)) {
            --org.sugarFuel;
            o2->material = Material::CO2;
            o2->mass = defaultParticleMass(Material::CO2);
            planetoid_.grid.layer(o2->owner).replace(o2->local.x, o2->local.y, o2Handle, Material::CO2);
            planetoid_.grid.disturb(o2->x(), o2->y(), o2->owner);
            org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
            ++visualRevision_;
        }
    } else if (org.sugarFuel >= 6) {
        // Anaerobic fermentation (no O2 nearby): 6 sugar -> CO2 + Ethanol!
        org.sugarFuel -= 6;
        ++org.anaerobicCount;
        org.hungerTimer = std::min(maxH, org.hungerTimer + 420);
        // Spawn 1 CO2 and 1 Ethanol in nearby open cells (radius 2).
        bool spawnedCO2 = false, spawnedEth = false;
        for (int r = 1; r <= 2 && (!spawnedCO2 || !spawnedEth); ++r) {
            for (int dy = -r; dy <= r && (!spawnedCO2 || !spawnedEth); ++dy) {
                for (int dx = -r; dx <= r && (!spawnedCO2 || !spawnedEth); ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int nx = px + dx, ny = py + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (planetoid_.grid.at(nx, ny)) continue;
                    if (!spawnedCO2) {
                        if (spawn(Material::CO2, nx, ny)) spawnedCO2 = true;
                    } else if (!spawnedEth) {
                        if (spawn(Material::Ethanol, nx, ny)) spawnedEth = true;
                    }
                }
            }
        }
    }
}

void Simulation::stepTerraformMicrobe(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    const int maxH = spec.metabolism.maxHungerTicks;
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true);
        return;
    }
    const auto* p = particles_.get(org.body[0]);
    if (!p) return;
    const int px = p->x(), py = p->y();

    // Thermophile eats Sulfur within radius 4 to refill fuel.
    if (org.species == SpeciesId::Thermophile && org.sugarFuel <= 2 && ((org.age + int(org.id)) % 24) == 0) {
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                if (dx * dx + dy * dy > 16 || (dx == 0 && dy == 0)) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && q->lifeId == 0 && q->solidGroup == 0 && q->material == Material::Sulfur) {
                    if (eraseAt(nx, ny)) { org.sugarFuel += 12; break; }
                }
            }
            if (org.sugarFuel > 2) break;
        }
    }

    if (((org.age + int(org.id)) % 16) != 0) return;
    if ((rng_() % 100U) >= 45U) return;

    auto findMat = [&](Material mA, Material mB, int maxR) -> ParticleHandle {
        const int step = maxR >= 10 ? 2 : 1;
        for (int r = 1; r <= maxR; r += step) {
            const int r2 = r * r;
            const int prev2 = (r - step) > 0 ? (r - step) * (r - step) : 0;
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > r2 || d2 <= prev2 || (dx == 0 && dy == 0)) continue;
                    const int nx = px + dx, ny = py + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                    if (!nh) continue;
                    const auto* q = particles_.get(nh);
                    if (q && q->lifeId == 0 && q->membraneId == 0 && q->solidGroup == 0 &&
                        (q->material == mA || (mB != Material{} && q->material == mB)))
                        return nh;
                }
            }
        }
        return 0;
    };

    auto replaceMat = [&](ParticleHandle h, Material nextMat) {
        if (auto* q = particles_.get(h)) {
            q->material = nextMat;
            q->mass = defaultParticleMass(nextMat);
            planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, h, nextMat);
            planetoid_.grid.disturb(q->x(), q->y(), q->owner);
            ++visualRevision_;
        }
    };

    if (org.species == SpeciesId::Methanogen) {
        // CO2 + H2 -> Methane + Water + Heat (thaws iceballs; wider H2 radius since light H2 stratifies higher!)
        const ParticleHandle hCO2 = findMat(Material::CO2, {}, 14);
        const ParticleHandle hH2  = hCO2 ? findMat(Material::Hydrogen, {}, 18) : 0;
        if (hCO2 && hH2) {
            replaceMat(hCO2, Material::Methane);
            if ((rng_() & 1U) == 0U) replaceMat(hH2, Material::Water);
            else if (const auto* hp = particles_.get(hH2)) eraseAt(hp->x(), hp->y());
            addLocalBioHeat(px, py, 3, 18.0f, -80.0f, 120.0f);
            org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::Thermophile) {
        // Sulfur fuel + O2/H2 -> SulfuricAcid/Steam + Heat (volcanic warmer!)
        if (org.sugarFuel > 0) {
            const ParticleHandle hGas = findMat(Material::Oxygen, Material::Hydrogen, 14);
            if (hGas) {
                --org.sugarFuel;
                const bool wasH2 = particles_.get(hGas) && particles_.get(hGas)->material == Material::Hydrogen;
                const Material outMat = (!wasH2 && (rng_() % 100U) < 60U) ? Material::SulfuricAcid : Material::Steam;
                replaceMat(hGas, outMat);
                if (outMat == Material::SulfuricAcid) {
                    if (auto* ap = particles_.get(hGas)) ap->aux1 = 4;
                }
                addLocalBioHeat(px, py, 3, 24.0f, 0.0f, 260.0f);
                org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
            }
        }
    } else if (org.species == SpeciesId::Serpentinizer) {
        // Olivine/Basalt + Water/Brine -> Clay/Sandstone + H2 + Heat!
        const ParticleHandle hRock = findMat(Material::Olivine, Material::Basalt, 4);
        const ParticleHandle hWat  = hRock ? findMat(Material::Water, Material::Brine, 8) : 0;
        if (hRock && hWat) {
            replaceMat(hRock, (rng_() % 100U < 55U) ? Material::Clay : Material::Sandstone);
            if (rng_() % 100U < 60U) replaceMat(hWat, Material::Hydrogen);
            else if (const auto* wp = particles_.get(hWat)) eraseAt(wp->x(), wp->y());
            addLocalBioHeat(px, py, 3, 14.0f, 0.0f, 160.0f);
            org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::Carbonate) {
        // CO2 + Basalt/Olivine -> Sandstone + Cooling!
        const ParticleHandle hCO2  = findMat(Material::CO2, {}, 14);
        const ParticleHandle hRock = hCO2 ? findMat(Material::Basalt, Material::Olivine, 4) : 0;
        if (hCO2 && hRock) {
            if (const auto* cp = particles_.get(hCO2)) eraseAt(cp->x(), cp->y());
            replaceMat(hRock, Material::Sandstone);
            addLocalBioHeat(px, py, 3, -18.0f, -10.0f, 220.0f);
            org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::CryoLichen) {
        // N2/NH3 -> Ice/Sand + Cooling!
        const ParticleHandle hGas = findMat(Material::Nitrogen, Material::Ammonia, 14);
        if (hGas) {
            if (const auto* gp = particles_.get(hGas)) eraseAt(gp->x(), gp->y());
            // Excrete Ice (65%) or Sand (35%) into a nearby open cell
            const Material exMat = (rng_() % 100U < 65U) ? Material::Ice : Material::Sand;
            for (int r = 1; r <= 2; ++r) {
                bool placed = false;
                for (int dy = -r; dy <= r && !placed; ++dy) {
                    for (int dx = -r; dx <= r && !placed; ++dx) {
                        if (std::abs(dx) != r && std::abs(dy) != r) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny) || planetoid_.grid.at(nx, ny)) continue;
                        if (spawn(exMat, nx, ny)) {
                            if (exMat == Material::Ice) setTemperature(nx, ny, -15.0f);
                            placed = true;
                        }
                    }
                }
                if (placed) break;
            }
            addLocalBioHeat(px, py, 3, -22.0f, -120.0f, 150.0f);
            org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    }
}

void Simulation::stepBurrower(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true);
        return;
    }
    if (--org.moveStepCooldown > 0) return;
    org.moveStepCooldown = 9 + int(rng_() % 6U);

    auto* head = particles_.get(org.body[0]);
    if (!head || head->lifeId != org.id) return;
    const int hx = head->x(), hy = head->y();

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(hx) + 0.5f, float(hy) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    const float tx = -uy * float(org.moveDir), ty = ux * float(org.moveDir);
    const int txS = std::clamp(int(std::lround(tx)), -1, 1);
    const int tyS = std::clamp(int(std::lround(ty)), -1, 1);
    const int inX = std::clamp(int(std::lround(-ux)), -1, 1);
    const int inY = std::clamp(int(std::lround(-uy)), -1, 1);

    // Check if head is exposed to open air/gas (surface): if so, dive inward!
    bool atSurface = false;
    constexpr Cell dirs4[4] = {{1,0},{-1,0},{0,1},{0,-1}};
    for (Cell d : dirs4) {
        const int nx = hx + d.x, ny = hy + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) { atSurface = true; break; }
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) { atSurface = true; break; }
        if (const auto* q = particles_.get(nh); q && isFreeGas(*q)) { atSurface = true; break; }
    }

    // Build preferred tunnel directions (gentle subterranean weaving, diving in if at surface).
    std::array<Cell, 4> candDirs{};
    if (atSurface) {
        candDirs = {Cell{inX, inY}, Cell{txS, tyS}, Cell{std::clamp(txS + inX, -1, 1), std::clamp(tyS + inY, -1, 1)}, Cell{-txS, -tyS}};
    } else if ((rng_() % 100U) < 18U) {
        const int vSign = (rng_() & 1U) ? 1 : -1;
        candDirs = {Cell{vSign * inX, vSign * inY}, Cell{txS, tyS}, Cell{-vSign * inX, -vSign * inY}, Cell{-txS, -tyS}};
    } else {
        candDirs = {Cell{txS, tyS}, Cell{std::clamp(txS + inX, -1, 1), std::clamp(tyS + inY, -1, 1)}, Cell{inX, inY}, Cell{-inX, -inY}};
    }

    int targetX = -1, targetY = -1;
    bool ateRock = false;
    Material eatenMat{};
    for (Cell d : candDirs) {
        if (d.x == 0 && d.y == 0) continue;
        const int nx = hx + d.x, ny = hy + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) continue;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) {
            // Only move into empty cell if it's still near ground (don't crawl off into space!)
            bool nearG = false;
            for (Cell g2 : dirs4) {
                if (const auto* q = particles_.get(planetoid_.grid.at(nx + g2.x, ny + g2.y));
                    q && q->lifeId == 0 && isTreeGround(q->material)) { nearG = true; break; }
            }
            if (!nearG) continue;
            targetX = nx; targetY = ny; break;
        }
        const auto* q = particles_.get(nh);
        if (!q || q->lifeId != 0 || q->solidGroup != 0 || q->membraneId != 0) continue;
        if (isTreeGround(q->material)) {
            targetX = nx; targetY = ny; ateRock = true; eatenMat = q->material; break;
        }
        if (isFreeGas(*q)) {
            displaceFreeGasAt(nx, ny, Material::Fungus);
            if (!planetoid_.grid.at(nx, ny)) { targetX = nx; targetY = ny; break; }
        }
    }

    if (targetX < 0) {
        org.moveDir = -org.moveDir;
        return;
    }

    if (ateRock) {
        if (!eraseAt(targetX, targetY)) return;
        ++org.sugarFuel;
        org.hungerTimer = std::min(spec.metabolism.maxHungerTicks, org.hungerTimer + spec.metabolism.feedBonusTicks);
    }

    // Record current chain positions, then pull head -> tail forward 1 step!
    std::vector<Cell> prevPos;
    prevPos.reserve(org.body.size());
    for (ParticleHandle bh : org.body) {
        if (const auto* bp = particles_.get(bh)) prevPos.push_back({bp->x(), bp->y()});
        else return;
    }
    const Cell oldTail = prevPos.back();

    for (std::size_t i = 0; i < org.body.size(); ++i) {
        auto* bp = particles_.get(org.body[i]);
        if (!bp) break;
        const int dstX = (i == 0) ? targetX : prevPos[i - 1].x;
        const int dstY = (i == 0) ? targetY : prevPos[i - 1].y;
        planetoid_.grid.move(*bp, org.body[i], dstX, dstY);
        planetoid_.grid.disturb(dstX, dstY, bp->owner);
    }

    // At vacated tail cell:
    // - Grow longer (up to 4-6 px) if fed
    // - Otherwise: 35% leave open tunnel (fusing adjacent walls/ceiling so the cave stays up!),
    //   and among filled rock, only 50% converts to Soil while 50% stays the original rock type!
    if (!planetoid_.grid.at(oldTail.x, oldTail.y)) {
        if (int(org.body.size()) < org.maxHeight && org.sugarFuel >= 4) {
            if (spawn(Material::Fungus, oldTail.x, oldTail.y)) {
                const ParticleHandle nh = planetoid_.grid.at(oldTail.x, oldTail.y);
                if (auto* np = particles_.get(nh)) {
                    np->lifeId = org.id;
                    np->lifeSpecies = static_cast<std::uint8_t>(SpeciesId::Burrower);
                    np->pendingReaction = RxNone;
                    np->countdown = -1;
                    org.body.push_back(nh);
                    org.bodyOffsets.push_back({0, 0});
                    org.waveOffsets.push_back(0);
                    org.sugarFuel -= 4;
                }
            }
        } else if (ateRock) {
            const unsigned roll = rng_() % 100U;
            if (roll < 35U) {
                // Leave an open cave tunnel and fuse surrounding roof/wall rock so the tunnel stays up!
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int wx = oldTail.x + dx, wy = oldTail.y + dy;
                        if (!planetoid_.grid.inBounds(wx, wy)) continue;
                        const auto* wq = particles_.get(planetoid_.grid.at(wx, wy));
                        if (wq && wq->lifeId == 0 && wq->solidGroup == 0 && isTreeGround(wq->material))
                            fuseExisting(wx, wy);
                    }
                }
            } else {
                // 50% convert to fertile Soil, 50% leave original rock type in place!
                const Material dropMat = ((rng_() & 1U) == 0U) ? Material::Soil : eatenMat;
                spawn(dropMat, oldTail.x, oldTail.y);
            }
        }
    }
    ++visualRevision_;
}

void Simulation::stepDeepVineHeatPipe(Organism& org) {
    if (org.body.size() < 4 || ((org.age + int(org.id)) % 8) != 0) return;
    Particle* hottest = nullptr;
    Particle* coolestLeaf = nullptr;
    for (ParticleHandle bh : org.body) {
        auto* p = particles_.get(bh);
        if (!p) continue;
        if (!hottest || p->temperature > hottest->temperature) hottest = p;
        if (p->material == Material::Leaf && (!coolestLeaf || p->temperature < coolestLeaf->temperature))
            coolestLeaf = p;
    }
    if (!hottest || !coolestLeaf || hottest == coolestLeaf) return;
    const float diff = hottest->temperature - coolestLeaf->temperature;
    if (diff <= 3.0f) return;
    const float transfer = diff * 0.28f;
    hottest->temperature = std::max(MinTemperature, hottest->temperature - transfer * 0.5f);
    coolestLeaf->temperature = std::min(MaxTemperature, coolestLeaf->temperature + transfer);
    // Gently radiate piped warmth to immediate surface neighbors around the leaf.
    addLocalBioHeat(coolestLeaf->x(), coolestLeaf->y(), 2, std::min(6.0f, transfer * 0.35f), -75.0f, 80.0f);
    thermalActive_ = true;
    ++thermalRevision_;
}

void Simulation::stepCoreEater(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true);
        return;
    }
    if (--org.moveStepCooldown > 0) return;
    org.moveStepCooldown = 8 + int(rng_() % 5U);

    const ParticleHandle h = org.body[0];
    auto* p = particles_.get(h);
    if (!p || p->lifeId != org.id) return;
    const int px = p->x(), py = p->y();

    // 1. Check 8-connected neighbors for heavy core metals!
    std::vector<ParticleHandle> metals;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) continue;
            const auto* q = particles_.get(nh);
            if (q && q->lifeId == 0 && q->solidGroup == 0 && isCoreMetal(q->material))
                metals.push_back(nh);
        }
    }
    if (!metals.empty()) {
        // Digest 1 adjacent metal pixel into lighter Sandstone/Soil + heat!
        if ((rng_() % 100U) < 40U) {
            const ParticleHandle mh = metals[rng_() % metals.size()];
            if (auto* mp = particles_.get(mh)) {
                const Material outMat = (rng_() % 100U < 60U) ? Material::Sandstone : Material::Soil;
                mp->material = outMat;
                mp->mass = defaultParticleMass(outMat);
                planetoid_.grid.layer(mp->owner).replace(mp->local.x, mp->local.y, mh, outMat);
                planetoid_.grid.disturb(mp->x(), mp->y(), mp->owner);
                addLocalBioHeat(px, py, 3, 28.0f, -20.0f, 450.0f);
                org.hungerTimer = std::min(spec.metabolism.maxHungerTicks, org.hungerTimer + spec.metabolism.feedBonusTicks);
                ++visualRevision_;
            }
        }
        return;
    }

    // 2. Not touching metal yet: actively drill downward along gravity through rock/soil!
    const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
    if (g.strength <= 0.0f) return;
    const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
    const float gx = g.x / gm, gy = g.y / gm;
    const int dx0 = std::clamp(int(std::lround(gx)), -1, 1);
    const int dy0 = std::clamp(int(std::lround(gy)), -1, 1);
    const int txS = std::clamp(int(std::lround(-gy)), -1, 1);
    const int tyS = std::clamp(int(std::lround(gx)), -1, 1);
    const std::array<Cell, 3> drillTries{{
        {dx0, dy0},
        {std::clamp(dx0 + txS, -1, 1), std::clamp(dy0 + tyS, -1, 1)},
        {std::clamp(dx0 - txS, -1, 1), std::clamp(dy0 - tyS, -1, 1)}
    }};
    for (Cell d : drillTries) {
        if (d.x == 0 && d.y == 0) continue;
        const int nx = px + d.x, ny = py + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) continue;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) {
            if (planetoid_.grid.move(*p, h, nx, ny)) {
                planetoid_.grid.disturb(nx, ny, p->owner);
                ++visualRevision_;
                return;
            }
        } else if (auto* q = particles_.get(nh); q && q->lifeId == 0 && q->solidGroup == 0 &&
                   q->membraneId == 0 && !isSolid(q->material)) {
            if (swapParticles(h, nh)) {
                planetoid_.grid.disturb(p->x(), p->y(), p->owner);
                ++visualRevision_;
                return;
            }
        }
    }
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
        if (org.maxAge > 0 && org.age >= org.maxAge) {
            killOrganism(org);
            continue;
        }
        const auto spec = speciesSpec(org.species);

        // 1. Body integrity check: verify every body pixel is alive, belongs to `org`,
        //    has a valid body material (primary, secondary, or any ground for Mold), shares one fused SolidCluster,
        //    and has NOT been distorted relative to the root (e.g. by a planetary impact).
        //    For resilient ground-embedded colonies (dieOnBodyDisruption == false, e.g. Moss & Mold),
        //    prune individually damaged/detached pixels instead of killing the entire colony!
        bool disrupted = org.body.empty();
        std::uint32_t expectedGroup = 0;
        const Particle* rootP = disrupted ? nullptr : particles_.get(org.body[0]);
        if (!rootP && spec.dieOnBodyDisruption) disrupted = true;
        if (!spec.dieOnBodyDisruption) {
            // Flexible unfused worms (Burrower) don't use SolidCluster or rigid bodyOffsets;
            // ground-embedded colonies (Moss, Mold, DeepVine) check solidGroup & bodyOffsets.
            const bool isWorm = (org.species == SpeciesId::Burrower);
            if (!isWorm && org.body.size() >= 2 && rootP) expectedGroup = rootP->solidGroup;
            std::size_t write = 0;
            for (std::size_t bi = 0; bi < org.body.size(); ++bi) {
                const ParticleHandle h = org.body[bi];
                auto* p = particles_.get(h);
                const bool validMat = p && (org.species == SpeciesId::Mold
                    ? isTreeGround(p->material)
                    : (p->material == spec.primaryMaterial ||
                       (spec.secondaryMaterial != Material{} && p->material == spec.secondaryMaterial)));
                const bool intactOffset = isWorm || !rootP || bi >= org.bodyOffsets.size() ||
                    (p && p->x() - rootP->x() == org.bodyOffsets[bi].x &&
                     p->y() - rootP->y() == org.bodyOffsets[bi].y);
                const bool intactGroup = isWorm || (org.body.size() < 2) ||
                    (p && expectedGroup != 0 && p->solidGroup == expectedGroup);
                if (p && p->lifeId == org.id && validMat && intactOffset && intactGroup) {
                    org.body[write] = h;
                    if (write < org.bodyOffsets.size() && bi < org.bodyOffsets.size())
                        org.bodyOffsets[write] = org.bodyOffsets[bi];
                    if (write < org.waveOffsets.size() && bi < org.waveOffsets.size())
                        org.waveOffsets[write] = org.waveOffsets[bi];
                    ++write;
                } else if (p && p->lifeId == org.id) {
                    // Detach sheared/blasted pixel cleanly so it falls as normal rock/leaf!
                    p->lifeId = 0;
                    p->lifeSpecies = 0;
                    if (org.species == SpeciesId::Mold) p->aux1 = 0;
                    if (p->solidGroup != 0) {
                        detachFromSolidGroup(h, *p);
                        scheduleUnfused(h, *p);
                    }
                    planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                    ++visualRevision_;
                }
            }
            org.body.resize(write);
            if (org.bodyOffsets.size() > write) org.bodyOffsets.resize(write);
            if (org.waveOffsets.size() > write) org.waveOffsets.resize(write);
            if (org.body.empty()) disrupted = true;
            else rootP = particles_.get(org.body[0]);
        } else {
            for (std::size_t bi = 0; !disrupted && bi < org.body.size(); ++bi) {
                const ParticleHandle h = org.body[bi];
                const auto* p = particles_.get(h);
                const bool validMat = p && (org.species == SpeciesId::Mold
                    ? isTreeGround(p->material)
                    : (p->material == spec.primaryMaterial ||
                       (spec.secondaryMaterial != Material{} && p->material == spec.secondaryMaterial)));
                if (!p || p->lifeId != org.id || !validMat) {
                    disrupted = true;
                    break;
                }
                if (bi < org.bodyOffsets.size()) {
                    if (p->x() - rootP->x() != org.bodyOffsets[bi].x ||
                        p->y() - rootP->y() != org.bodyOffsets[bi].y) {
                        disrupted = true;
                        break;
                    }
                }
                if (org.body.size() >= 2) {
                    if (p->solidGroup == 0) { disrupted = true; break; }
                    if (expectedGroup == 0) expectedGroup = p->solidGroup;
                    else if (p->solidGroup != expectedGroup) { disrupted = true; break; }
                }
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
                        // For upright plants (Grass, Tree, Kelp, Mushroom): original root pixel (body[0])
                        // must remain in contact with ground (8-connected neighbor).
                        // For ground-embedded colonies (Moss, Mold): ANY body pixel touching non-self
                        // ground keeps the patch/colony rooted (so Moss doesn't eat its own root!).
                        met = false;
                        const bool embedded = (org.species == SpeciesId::Moss || org.species == SpeciesId::Mold || org.species == SpeciesId::DeepVine);
                        auto checkAnchor = [&](const Particle* ap) {
                            if (!ap) return;
                            const int rpx = ap->x(), rpy = ap->y();
                            for (int dy = -1; dy <= 1 && !met; ++dy) {
                                for (int dx = -1; dx <= 1 && !met; ++dx) {
                                    if (dx == 0 && dy == 0) continue;
                                    const int nx = rpx + dx, ny = rpy + dy;
                                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                    if (!q) continue;
                                    if (embedded && q->lifeId == org.id) continue;
                                    if (req.matA != Material{}) {
                                        if (q->material == req.matA || (req.matA == Material::Soil && q->material == Material::Rot)) met = true;
                                    } else if (isTreeGround(q->material)) {
                                        met = true;
                                    }
                                }
                            }
                        };
                        if (embedded) {
                            for (ParticleHandle h : org.body) {
                                checkAnchor(particles_.get(h));
                                if (met) break;
                            }
                        } else {
                            checkAnchor(rootP);
                        }
                        break;
                    }
                    case RequirementKind::NotSubmerged:
                        met = hasOpenOrGasNeighbor(planetoid_.grid, particles_, org.body);
                        break;
                    case RequirementKind::NearbyAnyGas:
                        met = hasAnyGasWithinRadius(planetoid_.grid, particles_, org.body, req.radius);
                        break;
                    case RequirementKind::MaxNearbyMaterial: {
                        int count = 0;
                        const int r2 = req.radius * req.radius;
                        for (ParticleHandle h : org.body) {
                            const auto* bp = particles_.get(h);
                            if (!bp) continue;
                            const int bpx = bp->x(), bpy = bp->y();
                            for (int dy = -req.radius; dy <= req.radius && count <= req.maxCount; ++dy) {
                                for (int dx = -req.radius; dx <= req.radius && count <= req.maxCount; ++dx) {
                                    if (dx * dx + dy * dy > r2) continue;
                                    const int nx = bpx + dx, ny = bpy + dy;
                                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                    if (q && q->material == req.matA) ++count;
                                }
                            }
                        }
                        met = (count <= req.maxCount);
                        break;
                    }
                    case RequirementKind::NotBuriedInNonSoil: {
                        met = false;
                        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                        for (ParticleHandle h : org.body) {
                            const auto* bp = particles_.get(h);
                            if (!bp) continue;
                            for (Cell d : dirs) {
                                const int nx = bp->x() + d.x, ny = bp->y() + d.y;
                                if (!planetoid_.grid.inBounds(nx, ny)) { met = true; break; }
                                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                                if (!nh) { met = true; break; }
                                const auto* q = particles_.get(nh);
                                if (!q || isFreeGas(*q) || isLiquidLike(*q) ||
                                    q->material == Material::Soil || q->material == Material::Rot) {
                                    met = true;
                                    break;
                                }
                            }
                            if (met) break;
                        }
                        break;
                    }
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
                        killOrganism(org, true);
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

        // 4. Kelp waving, Deep-Root Vine heat piping, Burrower tunneling, Core-Eater drilling, & microbe locomotion.
        if (org.species == SpeciesId::Kelp && org.body.size() >= 3) {
            if (--org.waveTimer <= 0) {
                org.waveTimer = 16 + int(rng_() % 10U);
                waveKelpStep(org);
            }
        } else if (org.species == SpeciesId::DeepVine) {
            stepDeepVineHeatPipe(org);
        } else if (org.species == SpeciesId::Burrower) {
            stepBurrower(org);
            if (!org.alive) continue;
        } else if (org.species == SpeciesId::CoreEater) {
            stepCoreEater(org);
            if (!org.alive) continue;
        } else if (spec.isMobile) {
            stepMicrobeMovement(org);
        }

        // 5. Reproduction (seed dispersal via pressure puffs / Mold colony implantation),
        //    gated on maturity, satisfied requirements, and metabolism (always met when no metabolism).
        if (org.mature && allMet && spec.reproduces) {
            const bool fedOk = (!spec.metabolism.enabled && !org.photosynth) || (org.hungerTimer > 600);
            if (fedOk && --org.reproTimer <= 0) {
                org.reproTimer = spec.reproMinTicks +
                    int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                reproduceOrganismStep(org);
            }
        }

        // 6. Species metabolism: Yeast, warming/cooling microbes, or optional Leaf Photosynthesis (CO2 -> O2).
        if (org.species == SpeciesId::Yeast) {
            stepYeastMetabolism(org);
            if (!org.alive) continue;
        } else if (org.species == SpeciesId::Methanogen || org.species == SpeciesId::Thermophile ||
                   org.species == SpeciesId::Serpentinizer || org.species == SpeciesId::Carbonate ||
                   org.species == SpeciesId::CryoLichen) {
            stepTerraformMicrobe(org);
            if (!org.alive) continue;
        } else if (org.photosynth) {
            constexpr int PhotosynthMaxHunger = 1800;
            if (--org.hungerTimer <= 0) {
                killOrganism(org);
                continue;
            }
            // Slow CO2 uptake at leaves (~22% chance every 24 ticks -> ~1 CO2 every ~110 ticks)
            if (((org.age + int(org.id)) % 24) == 0 && org.excreteCredits < 3 && (rng_() % 100U) < 22U) {
                std::vector<ParticleHandle> leaves;
                for (ParticleHandle bh : org.body) {
                    if (const auto* bp = particles_.get(bh); bp && bp->material == Material::Leaf)
                        leaves.push_back(bh);
                }
                if (!leaves.empty()) {
                    const auto* lp = particles_.get(leaves[rng_() % leaves.size()]);
                    if (lp) {
                        const int lx = lp->x(), ly = lp->y();
                        bool ate = false;
                        for (int dy = -4; dy <= 4 && !ate; ++dy) {
                            for (int dx = -4; dx <= 4 && !ate; ++dx) {
                                if (dx * dx + dy * dy > 16) continue;
                                const int nx = lx + dx, ny = ly + dy;
                                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                                if (!nh) continue;
                                const auto* q = particles_.get(nh);
                                if (q && q->material == Material::CO2 && q->lifeId == 0 && q->membraneId == 0) {
                                    if (eraseAt(nx, ny)) {
                                        org.hungerTimer = std::min(PhotosynthMaxHunger, org.hungerTimer + 480);
                                        ++org.excreteCredits;
                                        ate = true;
                                    }
                                }
                            }
                        }
                    }
                }
            }
            // Release 1 O2 at a leaf per consumed CO2 (exact 1:1 particle balance).
            if (org.excreteCredits > 0 && --org.excreteTimer <= 0) {
                org.excreteTimer = 55 + int(rng_() % 55U);
                std::vector<ParticleHandle> leaves;
                for (ParticleHandle bh : org.body) {
                    if (const auto* bp = particles_.get(bh); bp && bp->material == Material::Leaf)
                        leaves.push_back(bh);
                }
                if (!leaves.empty()) {
                    const auto* lp = particles_.get(leaves[rng_() % leaves.size()]);
                    if (lp) {
                        const int lx = lp->x(), ly = lp->y();
                        constexpr Cell dirs[4] = {{0,-1},{1,0},{-1,0},{0,1}};
                        bool released = false;
                        for (int r = 1; r <= 2 && !released; ++r) {
                            for (Cell d : dirs) {
                                const int ex = lx + d.x * r, ey = ly + d.y * r;
                                if (!planetoid_.grid.inBounds(ex, ey) || planetoid_.grid.at(ex, ey)) continue;
                                if (spawn(Material::Oxygen, ex, ey)) {
                                    --org.excreteCredits;
                                    released = true;
                                    break;
                                }
                            }
                        }
                    }
                }
            }
        }
    }

    std::erase_if(organisms_, [](const Organism& o) { return !o.alive; });
}

} // namespace sim
