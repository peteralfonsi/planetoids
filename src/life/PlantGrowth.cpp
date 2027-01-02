#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace sim {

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
        if (consumeSubstrate && org.species != SpeciesId::FlareCoral) {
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
        // Soft repulsion: prefer canopy cells not touching another living organism.
        std::vector<Cand> clearCands;
        clearCands.reserve(cands.size());
        for (const auto& c : cands) {
            bool foreign = false;
            for (int dy = -1; dy <= 1 && !foreign; ++dy) {
                for (int dx = -1; dx <= 1 && !foreign; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = c.x + dx, ny = c.y + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        q && q->lifeId != 0 && q->lifeId != org.id)
                        foreign = true;
                }
            }
            if (!foreign) clearCands.push_back(c);
        }
        const auto& pool = (!clearCands.empty() && clearCands.size() < cands.size() && (rng_() % 100U) < 85U) ? clearCands : cands;
        const Cand pick = pool[rng_() % pool.size()];
        return addOrganismPixel(pick.x, pick.y, pick.mat, rootOwner);
    }

    // --- KELP GROWTH: tall, straight 1-px aquatic frond growing upward into Water/Brine ---
    if (org.species == SpeciesId::FlareCoral) {
        // 7-10 px alien branching coral growing directly off Starstuff without consuming it!
        // Uses 4-connected frontier growth so it works cleanly at ANY angle (including 45-deg star edges)
        // while keeping crisp 1-px-wide coral branches/antlers via self4 == 1 & self8 <= 2!
        const int hMax = std::clamp(org.maxHeight, 7, 10);
        const int maxPixels = hMax * 2 + 2; // ~16-22 px lush branching coral
        if (int(org.body.size()) >= maxPixels) {
            org.mature = true;
            return false;
        }
        const auto* rootP = particles_.get(org.body[0]);
        if (!rootP) return false;
        const int rootX = rootP->x(), rootY = rootP->y();
        const int rootOwner = rootP->owner;
        float ux = 0.0f, uy = -1.0f;
        const FieldSample g = gravityAt(float(rootX) + 0.5f, float(rootY) + 0.5f);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            ux = -g.x / gm;
            uy = -g.y / gm;
        }
        const float tx = -uy, ty = ux;
        const float maxSide = float(hMax) * 0.72f;
        const bool stemPhase = (org.body.size() < 3);

        constexpr Cell dirs4[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        struct CoralCand { int x, y; float up; float score; };
        std::vector<CoralCand> cands;
        cands.reserve(24);

        for (ParticleHandle bh : org.body) {
            const auto* bp = particles_.get(bh);
            if (!bp) continue;
            for (Cell d : dirs4) {
                const int wx = bp->x() + d.x, wy = bp->y() + d.y;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                // Deduplicate against cands already collected
                bool dup = false;
                for (const auto& c : cands) { if (c.x == wx && c.y == wy) { dup = true; break; } }
                if (dup) continue;
                const ParticleHandle existing = planetoid_.grid.at(wx, wy);
                if (existing) {
                    const auto* ep = particles_.get(existing);
                    if (!ep || ep->lifeId == org.id || !isFreeGas(*ep)) continue;
                }
                const float rx = float(wx - rootX), ry = float(wy - rootY);
                const float up = rx * ux + ry * uy;
                const float side = rx * tx + ry * ty;
                if (up < 0.35f || up > float(hMax) + 0.6f || std::abs(side) > maxSide) continue;

                // Count 4-connected and 8-connected neighbors belonging to this coral (and check Starstuff/foreign)
                int self4 = 0, self8 = 0;
                bool touchesForeign = false, touchesStar = false;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = wx + dx, ny = wy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (!q) continue;
                        if (q->lifeId == org.id) {
                            ++self8;
                            if (dx == 0 || dy == 0) ++self4;
                        } else if (q->lifeId != 0) {
                            touchesForeign = true;
                        } else if (q->material == Material::Starstuff) {
                            touchesStar = true;
                        }
                    }
                }
                // Crisp branching coral: exactly 1 orthogonal parent, at most 2 8-neighbors (no solid blobs!)
                if (self4 != 1 || self8 > 2 || touchesForeign) continue;
                if (touchesStar && org.body.size() >= 2) continue;

                float score = 0.0f;
                if (stemPhase) {
                    // Build a clean 2-px stem straight outward from the star surface
                    score = up * 3.0f - std::abs(side) * 2.5f;
                } else {
                    // Sculpt 2-3 spreading coral antlers/polyps with natural asymmetry
                    const float targetSpread = std::min(maxSide, up * 0.48f);
                    const float branchFit = -std::abs(std::abs(side) - targetSpread) * 0.65f;
                    const float centerTine = (std::abs(side) < 0.8f && up >= 3.0f) ? 0.9f : 0.0f;
                    const float leanBias = (side * float(org.leanDir) > 0.0f) ? 0.25f : 0.0f;
                    const float jitter = float(int(rng_() % 100U)) * 0.025f;
                    score = up * 0.55f + std::max(branchFit, centerTine) + leanBias + jitter;
                }
                cands.push_back({wx, wy, up, score});
            }
        }

        if (cands.empty()) {
            if (int(org.body.size()) >= 4) org.mature = true;
            return false;
        }
        std::sort(cands.begin(), cands.end(), [](const CoralCand& a, const CoralCand& b) {
            return a.score > b.score;
        });
        const std::size_t pickIdx = (stemPhase || cands.size() == 1) ? 0U : (rng_() % std::min<std::size_t>(2U, cands.size()));
        const CoralCand pick = cands[pickIdx];
        if (addOrganismPixel(pick.x, pick.y, Material::Coral, rootOwner)) {
            if (auto* np = particles_.get(org.body.back())) {
                np->aux0 = std::clamp(int(std::lround((pick.up / float(hMax)) * 4.0f)), 0, 4);
                np->temperature = rootP->temperature;
            }
            if (int(org.body.size()) >= maxPixels) org.mature = true;
            return true;
        }
        return false;
    }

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
            // Mass-balance: Kelp consumes 1 root substrate pixel per 3 frond pixels grown.
            if (consumeSubstrate && org.species != SpeciesId::FlareCoral) {
                if (org.growthFuel == 0) {
                    if (!consumeRootSubstrate(org)) return false;
                    org.growthFuel = 3;
                }
                --org.growthFuel;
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
                if (stepX != 0) bridged = addOrganismPixel(nearX + stepX, nearY, Material::Leaf, rootOwner, true, 0, org.colorVariant);
                if (!bridged && stepY != 0) bridged = addOrganismPixel(nearX, nearY + stepY, Material::Leaf, rootOwner, true, 0, org.colorVariant);
            }
            if (is4AdjToBody(gx, gy) && addOrganismPixel(gx, gy, Material::Leaf, rootOwner, true, 0, org.colorVariant)) {
                org.trunkHeight = stepH;
                // Add occasional 1-px lateral kelp blades every 3rd height step for a lush frond silhouette!
                if (stepH >= 3 && (stepH % 3) == 0) {
                    const float tx = -uy, ty = ux;
                    const int side = ((stepH / 3) & 1) ? 1 : -1;
                    const int bx = gx + int(std::lround(tx * float(side)));
                    const int by = gy + int(std::lround(ty * float(side)));
                    addOrganismPixel(bx, by, Material::Leaf, rootOwner, true, 1, org.colorVariant);
                }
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

        const float fullCapRad = (org.canopyStyle == 1) ? ((org.maxHeight >= 4) ? 2.1f : 1.45f)
                               : (org.canopyStyle == 3) ? ((org.maxHeight >= 25) ? 6.5f : 5.8f)
                                                        : ((org.maxHeight >= 9) ? 4.2f : 3.2f);
        const float fullCapH   = (org.canopyStyle == 1) ? ((org.maxHeight >= 3) ? 1.2f : 0.4f)
                               : (org.canopyStyle == 3) ? ((org.maxHeight >= 25) ? 4.4f : 3.8f)
                                                        : ((org.maxHeight >= 8) ? 3.2f : 2.3f);

        // Helper: grow the mushroom cap smoothly outward from the center at a given scale (0.45..1.0),
        // placing innermost cells first (no holes or random blotches!).
        auto growCapAtScale = [&](int stemH, float capScale, int maxPixels) -> bool {
            const float capRad = std::max(1.25f, fullCapRad * capScale);
            const float capH   = std::max(0.45f, fullCapH * capScale);
            const float baseH  = float(stemH) - 0.35f;
            const float topH   = float(stemH) + capH + 0.35f;
            const int capOriginX = rx + int(std::lround(ux * float(stemH)));
            const int capOriginY = ry + int(std::lround(uy * float(stemH)));

            struct CapCand { int x, y; float normR2; float absT; float dh; bool foreign; };
            std::vector<CapCand> cands;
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
                    const float dh = std::max(0.0f, h - float(stemH));
                    const float normR2 = (t * t) / (capRad * capRad) + (dh * dh) / ((capH + 0.6f) * (capH + 0.6f));
                    if (normR2 > 1.05f) continue;
                    bool foreign = false;
                    for (int fdy = -1; fdy <= 1 && !foreign; ++fdy) {
                        for (int fdx = -1; fdx <= 1 && !foreign; ++fdx) {
                            if (fdx == 0 && fdy == 0) continue;
                            const int nx = wx + fdx, ny = wy + fdy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                q && q->lifeId != 0 && q->lifeId != org.id)
                                foreign = true;
                        }
                    }
                    cands.push_back({wx, wy, normR2, std::abs(t), dh, foreign});
                }
            }
            if (cands.empty()) return false;
            // Sort strictly center-out so the cap unfurls cleanly from the middle without holes!
            std::sort(cands.begin(), cands.end(), [](const CapCand& a, const CapCand& b) {
                if (a.foreign != b.foreign) return !a.foreign;
                const int ringA = int(a.normR2 * 8.0f), ringB = int(b.normR2 * 8.0f);
                if (ringA != ringB) return ringA < ringB;
                if (std::abs(a.absT - b.absT) > 0.25f) return a.absT < b.absT;
                return a.dh < b.dh;
            });
            int placed = 0;
            for (const auto& c : cands) {
                if (placed >= maxPixels) break;
                if (addOrganismPixel(c.x, c.y, Material::Fungus, rootOwner, false, 1, org.colorVariant))
                    ++placed;
            }
            return placed > 0;
        };

        // Helper: lift all existing cap pixels (aux0 == 1) upward by (ddx, ddy) when the stalk elongates!
        auto tryLiftCap = [&](int ddx, int ddy) -> bool {
            if (ddx == 0 && ddy == 0) return true;
            std::vector<std::size_t> capIdx;
            std::unordered_set<ParticleHandle> capSet;
            for (std::size_t i = 0; i < org.body.size(); ++i) {
                if (const auto* p = particles_.get(org.body[i]); p && p->lifeId == org.id && p->aux0 == 1) {
                    capIdx.push_back(i);
                    capSet.insert(org.body[i]);
                }
            }
            if (capIdx.empty()) return true;
            for (std::size_t i : capIdx) {
                const auto* p = particles_.get(org.body[i]);
                const int nx = p->x() + ddx, ny = p->y() + ddy;
                if (!planetoid_.grid.inBounds(nx, ny)) return false;
                const ParticleHandle occ = planetoid_.grid.at(nx, ny);
                if (occ && !capSet.count(occ)) {
                    const auto* oq = particles_.get(occ);
                    if (!oq || !isFreeGas(*oq)) return false;
                }
            }
            struct CapMove { std::size_t bodyIdx; ParticleHandle h; int nx, ny; };
            std::vector<CapMove> moves;
            moves.reserve(capIdx.size());
            for (std::size_t i : capIdx) {
                auto* p = particles_.get(org.body[i]);
                moves.push_back({i, org.body[i], p->x() + ddx, p->y() + ddy});
                planetoid_.grid.remove(*p, org.body[i]);
            }
            for (const auto& m : moves) {
                if (const ParticleHandle occ = planetoid_.grid.at(m.nx, m.ny)) {
                    if (const auto* oq = particles_.get(occ); oq && isFreeGas(*oq))
                        displaceFreeGasAt(m.nx, m.ny, Material::Fungus);
                }
                auto* p = particles_.get(m.h);
                p->place(m.nx, m.ny, -1, nullptr);
                if (!planetoid_.grid.insert(*p, m.h, rootOwner)) {
                    p->place(m.nx, m.ny, -1, nullptr);
                    planetoid_.grid.insert(*p, m.h, -1);
                }
                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                if (m.bodyIdx < org.bodyOffsets.size()) org.bodyOffsets[m.bodyIdx] = {m.nx - rx, m.ny - ry};
            }
            ++visualRevision_;
            return true;
        };

        // Phase A: grow pale stalk upward (aux0 = 0), forming a small button cap early (once height >= 2)
        // and lifting the cap cleanly upward with the stalk as it elongates!
        while (!org.trunkDone && org.trunkHeight < targetStem) {
            const int oldStem = org.trunkHeight;
            const int stepH = oldStem + 1;
            const int oldTopX = rx + int(std::lround(ux * float(oldStem)));
            const int oldTopY = ry + int(std::lround(uy * float(oldStem)));
            const int gx = rx + int(std::lround(ux * float(stepH)));
            const int gy = ry + int(std::lround(uy * float(stepH)));
            // Allow extending past the atmosphere by up to `atmoOvershoot` px, then cap early so it fits!
            if (stepH >= 2 && !hasAtmoNear(gx, gy, int(org.atmoOvershoot))) {
                org.trunkDone = true;
                break;
            }
            const int ddx = gx - oldTopX, ddy = gy - oldTopY;
            if (!tryLiftCap(ddx, ddy)) {
                org.trunkDone = true;
                break;
            }
            if (planetoid_.grid.inBounds(gx, gy)) {
                if (const auto* existing = particles_.get(planetoid_.grid.at(gx, gy));
                    existing && existing->lifeId == org.id && existing->aux0 == 0) {
                    org.trunkHeight = stepH;
                    continue;
                }
            }
            if (!is4AdjToBody(gx, gy)) {
                int bestD2 = 1e9, nearX = rx, nearY = ry;
                for (ParticleHandle bh : org.body) {
                    const auto* bp = particles_.get(bh);
                    if (!bp || bp->aux0 != 0) continue;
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
                    if (org.canopyStyle == 3 && stepH <= 5) {
                        const int fx = gx - int(std::lround(tx * float(org.leanDir)));
                        const int fy = gy - int(std::lround(ty * float(org.leanDir)));
                        if (is4AdjToBody(fx, fy)) addOrganismPixel(fx, fy, Material::Fungus, rootOwner, false, 0, org.colorVariant);
                    }
                }
                // Start forming a neat button cap early once stalk >= 2 px, expanding smoothly as it rises!
                if (org.canopyStyle >= 2 && stepH >= 2) {
                    const float frac = std::clamp(0.42f + 0.48f * (float(stepH) / float(std::max(1, targetStem))), 0.42f, 0.90f);
                    growCapAtScale(stepH, frac, 1);
                }
                return true;
            }
            // Roll back cap lift if the new stalk pixel couldn't be placed (e.g. out of substrate)
            // so the cap is never left disconnected above the stalk!
            tryLiftCap(-ddx, -ddy);
            org.trunkDone = true;
            break;
        }
        if (org.trunkHeight >= targetStem) org.trunkDone = true;

        // Phase B: smoothly finish expanding the full mushroom dome from the center outward!
        const int actualStem = std::max(1, org.trunkHeight);
        if (!growCapAtScale(actualStem, 1.0f, 1)) {
            org.mature = true;
            return false;
        }
        return true;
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

        // Require an actual geothermal heat gradient (>= 8 C warmer underground than at surface)
        // before DeepVine can grow, so it only thrives on worlds with warm interiors and cool surfaces!
        float maxDeepTemp = root->temperature;
        for (ParticleHandle bh : org.body) {
            if (const auto* bp = particles_.get(bh); bp && bp->material == Material::Wood) {
                maxDeepTemp = std::max(maxDeepTemp, bp->temperature);
            }
        }
        for (int step = 4; step <= 18; step += 2) {
            const int sx = rx - int(std::lround(ux * float(step)));
            const int sy = ry - int(std::lround(uy * float(step)));
            if (!planetoid_.grid.inBounds(sx, sy)) continue;
            if (const auto* sq = particles_.get(planetoid_.grid.at(sx, sy))) {
                if (sq->material == Material::Calorite || sq->material == Material::Lava) {
                    maxDeepTemp = std::max(maxDeepTemp, root->temperature + 50.0f);
                } else {
                    maxDeepTemp = std::max(maxDeepTemp, sq->temperature);
                }
            }
        }
        if (maxDeepTemp - root->temperature < 8.0f) {
            return false;
        }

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

    // --- MOSS GROWTH: organic variable-depth root-curtain (1..6 px deep) replacing surface soil/rock with Leaf ---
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

        const float patchRad = 2.8f + float(org.maxHeight) * 0.24f;
        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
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
                const float latSigned = rdx * tx + rdy * ty;
                const float lat = std::abs(latSigned);
                // Varied subsurface root-curtain pockets: deeper (up to 6 px) in soft soil/sand/clay pockets,
                // shallower (1.5-3.8 px) along solid rock ridges for a lush, organic silhouette!
                const float pocketWave = 0.5f + 0.5f * std::sin(latSigned * 0.85f + float(org.id) * 1.37f);
                const bool softSub = (q->material == Material::Soil || q->material == Material::Rot ||
                                      q->material == Material::Sand || q->material == Material::Clay);
                const float maxDepth = 1.6f + pocketWave * (softSub ? 4.4f : 2.4f);
                if (inward > maxDepth || inward < -1.5f || lat > patchRad) continue;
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
        qp->aux1 = org.colorVariant;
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
        // Mold occasionally weeps rare Water droplets onto the surface (helping Pitcher Pods!).
        if ((rng_() % 100U) < 12U) {
            for (Cell d : dirs) {
                const int sx = qp->x() + d.x, sy = qp->y() + d.y;
                if (!planetoid_.grid.inBounds(sx, sy)) continue;
                const ParticleHandle sh = planetoid_.grid.at(sx, sy);
                if (!sh || (particles_.get(sh) && isFreeGas(*particles_.get(sh)))) {
                    if (sh) displaceFreeGasAt(sx, sy, Material::Water);
                    if (!planetoid_.grid.at(sx, sy) && spawn(Material::Water, sx, sy)) break;
                }
            }
        }
        ++visualRevision_;
        return true;
    }

    // --- BALLOON (0.29.0): tethered oblong plastic bulb (4-5px wide x 6-7px tall) + extending string ---
    if (org.species == SpeciesId::Balloon) {
        if (!org.balloonTethered || org.balloonString.empty()) {
            org.mature = true;
            return false;
        }
        const auto* root = particles_.get(org.balloonString.front());
        const auto* neck = particles_.get(org.balloonString.back());
        if (!root || !neck) return false;
        const int rx = root->x(), ry = root->y();
        const int nx0 = neck->x(), ny0 = neck->y();
        const int rootOwner = root->owner;
        float ux = 0.0f, uy = -1.0f;
        const FieldSample g = gravityAt(float(rx) + 0.5f, float(ry) + 0.5f);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            ux = -g.x / gm;
            uy = -g.y / gm;
        }
        const float tx = -uy, ty = ux;

        auto extendStringStep = [&]() -> bool {
            if (int(org.balloonString.size()) >= org.maxHeight) return false;
            if (consumeSubstrate && org.species != SpeciesId::FlareCoral) {
                if (org.growthFuel == 0) {
                    if (!consumeRootSubstrate(org)) return false;
                    org.growthFuel = 4;
                }
                --org.growthFuel;
            }
            const int stepX = std::clamp(int(std::lround(ux)), -1, 1);
            const int stepY = std::clamp(int(std::lround(uy)), -1, 1);
            if (stepX == 0 && stepY == 0) return false;
            const int oldRootX = rx, oldRootY = ry;
            if (!tryShiftBalloon(org, stepX, stepY)) return false;
            if (!planetoid_.grid.inBounds(oldRootX, oldRootY)) return true;
            if (const ParticleHandle occ = planetoid_.grid.at(oldRootX, oldRootY)) {
                const auto* oq = particles_.get(occ);
                if (oq && isFreeGas(*oq)) {
                    displaceFreeGasAt(oldRootX, oldRootY, Material::Plastic);
                    if (planetoid_.grid.at(oldRootX, oldRootY)) eraseAt(oldRootX, oldRootY);
                }
            }
            if (!planetoid_.grid.at(oldRootX, oldRootY) && spawn(Material::Plastic, oldRootX, oldRootY)) {
                const ParticleHandle sh = planetoid_.grid.at(oldRootX, oldRootY);
                if (auto* sp = particles_.get(sh)) {
                    if (sp->owner != rootOwner) planetoid_.grid.transfer(*sp, sh, rootOwner);
                    sp->lifeId = org.id;
                    sp->lifeSpecies = static_cast<std::uint8_t>(SpeciesId::Balloon);
                    sp->aux0 = 0; // String pixel
                    sp->aux1 = org.colorVariant;
                    sp->pendingReaction = RxNone;
                    sp->countdown = -1;
                    org.balloonString.insert(org.balloonString.begin(), sh);
                    org.body.insert(org.body.begin(), sh);
                    org.bodyOffsets.insert(org.bodyOffsets.begin(), {0, 0});
                    org.waveOffsets.insert(org.waveOffsets.begin(), 0);
                    ++visualRevision_;
                }
            }
            return true;
        };

        // Stage 0: Extend an initial ~7 px string stalk upward BEFORE inflating the bulb so the
        // teardrop rises clear of grass, flowers, and low vegetation instead of deforming in tight quarters.
        const int minClearString = std::min(7, org.maxHeight);
        if (!org.balloonBulbBuilt && int(org.balloonString.size()) < minClearString) {
            if (extendStringStep()) return true;
            killOrganism(org, true, "Obstructed");
            return false;
        }

        // Stage A: Inflate a smooth, rounded party-balloon teardrop (7-8x9 px) through nested
        // scales in spiral order so it stays teardrop-shaped throughout growth!
        if (!org.balloonBulbBuilt) {
            // Pre-check the FULL final teardrop (sc = 1.0) for non-gas obstacles: if tight quarters
            // block >= 2 cells, try climbing higher on the string first; if unable to clear, abort cleanly!
            {
                const float uCenter = 5.4f;
                const float ryFull = 4.1f;
                const float rxFull = 3.65f;
                const float cx = float(nx0) + ux * uCenter;
                const float cy = float(ny0) + uy * uCenter;
                const int rad = int(std::ceil(std::max(ryFull, rxFull))) + 2;
                int fullBlocked = 0;
                for (int wy = int(std::floor(cy)) - rad; wy <= int(std::ceil(cy)) + rad; ++wy) {
                    for (int wx = int(std::floor(cx)) - rad; wx <= int(std::ceil(cx)) + rad; ++wx) {
                        if (!planetoid_.grid.inBounds(wx, wy)) { ++fullBlocked; continue; }
                        const float ddx = float(wx - nx0), ddy = float(wy - ny0);
                        const float du = ddx * ux + ddy * uy;
                        const float dt = ddx * tx + ddy * ty;
                        const bool inKnot = (du >= 0.6f && du <= 1.55f && std::abs(dt) <= 0.65f);
                        bool inOval = false;
                        if (du >= 1.25f && du <= uCenter + ryFull + 0.4f) {
                            float rxEff = rxFull;
                            if (du < uCenter) {
                                const float frac = std::clamp((du - 1.25f) / std::max(0.5f, uCenter - 1.25f), 0.0f, 1.0f);
                                rxEff = rxFull * (0.58f + 0.42f * std::sqrt(frac));
                            }
                            const float nu = (du - uCenter) / ryFull;
                            const float nt = dt / std::max(0.5f, rxEff);
                            inOval = (nu * nu + nt * nt <= 1.0f);
                        }
                        if (!inKnot && !inOval) continue;
                        if (const ParticleHandle occ = planetoid_.grid.at(wx, wy)) {
                            const auto* oq = particles_.get(occ);
                            if (oq && oq->lifeId == org.id) continue;
                            if (!oq || !isGas(oq->material) || oq->membraneId != 0) ++fullBlocked;
                        }
                    }
                }
                if (fullBlocked >= 2) {
                    if (extendStringStep()) return true;
                    killOrganism(org, true, "Obstructed");
                    return false;
                }
            }

            static constexpr float Scales[] = {0.44f, 0.62f, 0.78f, 0.90f, 1.0f};
            struct Cand { int wx, wy; float rNorm; float ang; std::uint8_t shade; };
            std::vector<Cand> cands;
            cands.reserve(56);
            bool foundStage = false;
            bool isFinalStage = false;
            for (int si = 0; si < 5; ++si) {
                const float sc = Scales[si];
                const float uCenter = 1.0f + 4.4f * sc;
                const float ry = 4.1f * sc;
                const float rxMax = 3.65f * sc;
                const float cx = float(nx0) + ux * uCenter;
                const float cy = float(ny0) + uy * uCenter;
                const int rad = int(std::ceil(std::max(ry, rxMax))) + 2;
                const int minX = int(std::floor(cx)) - rad, maxX = int(std::ceil(cx)) + rad;
                const int minY = int(std::floor(cy)) - rad, maxY = int(std::ceil(cy)) + rad;
                cands.clear();
                for (int wy = minY; wy <= maxY; ++wy) {
                    for (int wx = minX; wx <= maxX; ++wx) {
                        if (!planetoid_.grid.inBounds(wx, wy)) continue;
                        const float ddx = float(wx - nx0), ddy = float(wy - ny0);
                        const float du = ddx * ux + ddy * uy;
                        const float dt = ddx * tx + ddy * ty;
                        const bool inKnot = (du >= 0.6f && du <= 1.55f && std::abs(dt) <= 0.65f);
                        bool inOval = false;
                        float r2 = 0.0f;
                        if (du >= 1.25f && du <= uCenter + ry + 0.4f) {
                            float rxEff = rxMax;
                            if (du < uCenter) {
                                const float frac = std::clamp((du - 1.25f) / std::max(0.5f, uCenter - 1.25f), 0.0f, 1.0f);
                                rxEff = rxMax * (0.58f + 0.42f * std::sqrt(frac));
                            }
                            const float nu = (du - uCenter) / std::max(0.5f, ry);
                            const float nt = dt / std::max(0.5f, rxEff);
                            r2 = nu * nu + nt * nt;
                            inOval = (r2 <= 1.0f);
                        }
                        if (!inKnot && !inOval) continue;
                        if (const ParticleHandle occ = planetoid_.grid.at(wx, wy)) {
                            const auto* oq = particles_.get(occ);
                            if (oq && oq->lifeId == org.id) continue;
                            if (!oq || !isGas(oq->material) || oq->membraneId != 0) continue;
                        }
                        std::uint8_t shade = 1;
                        if (sc >= 0.78f && inOval) {
                            if (du > uCenter + 0.5f && du < uCenter + 2.6f && dt < -0.5f && dt > -2.4f) shade = 2;
                            else if ((du < uCenter - 0.8f || dt > 1.8f) && r2 > 0.60f) shade = 3;
                        }
                        cands.push_back({wx, wy, std::sqrt(r2), std::atan2(dt, du - uCenter), shade});
                    }
                }
                if (!cands.empty()) {
                    foundStage = true;
                    isFinalStage = (si == 4);
                    break;
                }
            }
            // Spiral outward around the teardrop center!
            std::sort(cands.begin(), cands.end(), [](const Cand& a, const Cand& b) {
                const int ra = int(a.rNorm * 3.0f), rb = int(b.rNorm * 3.0f);
                if (ra != rb) return ra < rb;
                return a.ang < b.ang;
            });
            int placed = 0;
            bool anyRemaining = !isFinalStage;
            auto is8AdjToBalloon = [&](int cx, int cy) -> bool {
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = cx + dx, ny = cy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->lifeId == org.id)
                            return true;
                    }
                }
                return false;
            };
            for (const auto& c : cands) {
                const int wx = c.wx, wy = c.wy;
                if (!is8AdjToBalloon(wx, wy)) continue; // Never spawn disconnected balloon chunks while growing!
                if (const ParticleHandle occ = planetoid_.grid.at(wx, wy)) {
                    const auto* oq = particles_.get(occ);
                    if (oq && oq->lifeId == org.id) continue;
                    if (!oq || !isGas(oq->material) || oq->membraneId != 0) continue;
                    if (isFreeGas(*oq)) displaceFreeGasAt(wx, wy, Material::Plastic);
                    if (planetoid_.grid.at(wx, wy)) eraseAt(wx, wy);
                }
                if (placed >= 6) { anyRemaining = true; break; }
                if (consumeSubstrate && org.species != SpeciesId::FlareCoral) {
                    if (org.growthFuel == 0) {
                        if (!consumeRootSubstrate(org)) { anyRemaining = true; break; }
                        org.growthFuel = 8; // 1 organic fuels 8 bulb pixels (matches reduced pop drop mass)
                    }
                    --org.growthFuel;
                }
                if (spawn(Material::Plastic, wx, wy)) {
                    const ParticleHandle nh = planetoid_.grid.at(wx, wy);
                    if (auto* np = particles_.get(nh)) {
                        if (np->owner != rootOwner) planetoid_.grid.transfer(*np, nh, rootOwner);
                        np->lifeId = org.id;
                        np->lifeSpecies = static_cast<std::uint8_t>(SpeciesId::Balloon);
                        np->aux0 = c.shade; // 1=body, 2=glossy highlight, 3=soft shading
                        np->aux1 = org.colorVariant;
                        np->pendingReaction = RxNone;
                        np->countdown = -1;
                        org.body.push_back(nh);
                        org.bodyOffsets.push_back({wx - rx, wy - ry});
                        org.waveOffsets.push_back(0);
                        ++org.balloonBodyExpected;
                        ++placed;
                    }
                }
            }
            if ((!foundStage || !anyRemaining) && org.balloonBodyExpected >= 36) {
                org.balloonBulbBuilt = true;
            }
            if (placed > 0) ++visualRevision_;
            return placed > 0;
        }

        // Stage B: Extend the tethered plastic string upward up to org.maxHeight.
        if (int(org.balloonString.size()) >= org.maxHeight) {
            org.mature = true;
            return false;
        }
        return extendStringStep();
    }

    // --- FLOWERS, PITCHER PODS, & FLESHFLOWERS: 3-7 px radial stem + blossom / pod / drooping bell ---
    if (org.species == SpeciesId::BlackDaisy || org.species == SpeciesId::WhiteDaisy ||
        isRainbowFlower(org.species) || org.species == SpeciesId::PitcherPod ||
        org.species == SpeciesId::Fleshflower) {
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
        const auto spec = speciesSpec(org.species);
        const Material petalMat = spec.secondaryMaterial;

        auto is4AdjToOrg = [&](int wx, int wy) -> bool {
            constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
            for (Cell d : dirs) {
                const int nx = wx + d.x, ny = wy + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->lifeId == org.id) return true;
            }
            return false;
        };

        auto placeDaisyCell = [&](int wx, int wy, Material mat) -> bool {
            if (!planetoid_.grid.inBounds(wx, wy)) return false;
            if (!is4AdjToOrg(wx, wy)) return false;
            const ParticleHandle occ = planetoid_.grid.at(wx, wy);
            if (occ) {
                const auto* oq = particles_.get(occ);
                if (!oq || !isFreeGas(*oq)) return false;
                displaceFreeGasAt(wx, wy, mat);
                if (planetoid_.grid.at(wx, wy)) return false;
            }
            if (org.species == SpeciesId::Fleshflower && consumeSubstrate) {
                if (org.growthFuel == 0) {
                    if (!consumeRootSubstrate(org)) return false;
                    org.growthFuel = 3;
                }
                --org.growthFuel;
            }
            if (!spawn(mat, wx, wy)) return false;
            const ParticleHandle nh = planetoid_.grid.at(wx, wy);
            auto* np = particles_.get(nh);
            if (!np) return false;
            if (np->owner != rootOwner) planetoid_.grid.transfer(*np, nh, rootOwner);
            np->lifeId = org.id;
            np->lifeSpecies = static_cast<std::uint8_t>(org.species);
            np->visualSeed = (np->visualSeed & ~3U) | (org.colorVariant & 3U);
            if (mat == Material::FlowerPetal) {
                np->aux1 = (org.species == SpeciesId::Fleshflower) ? 7
                         : (org.species == SpeciesId::PitcherPod) ? 6
                         : rainbowFlowerColorIndex(org.species);
            }
            np->pendingReaction = RxNone;
            np->countdown = -1;
            org.body.push_back(nh);
            org.bodyOffsets.push_back({wx - rx, wy - ry});
            org.waveOffsets.push_back(0);
            if (org.body.size() == 2) fuseExisting(rx, ry);
            fuseExisting(wx, wy);
            planetoid_.grid.disturb(wx, wy, np->owner);
            ++visualRevision_;
            return true;
        };

        // Phase 1: Grow 4-7 px stem cleanly along arbitrary 360-degree radial gravity vector (ux, uy)
        if (org.trunkHeight + 1 < org.maxHeight) {
            const float leanSlope = float(org.leanDir) * 0.16f;
            const int targetStep = org.trunkHeight + 1;
            const float targetX = float(rx) + ux * float(targetStep) + tx * (leanSlope * float(targetStep));
            const float targetY = float(ry) + uy * float(targetStep) + ty * (leanSlope * float(targetStep));
            const auto* tip = particles_.get(org.body.back());
            if (!tip) return false;
            const int cx = tip->x(), cy = tip->y();
            const int gx = int(std::lround(targetX)), gy = int(std::lround(targetY));
            const int ddx = gx - cx, ddy = gy - cy;
            bool grew = false;
            if (std::abs(ddx) + std::abs(ddy) <= 1) {
                grew = placeDaisyCell(gx, gy, Material::Leaf);
            } else {
                // Bridge diagonal step with an intermediate 4-connected stem pixel so angled stems never stall!
                const int bx = (std::abs(ddx) >= std::abs(ddy)) ? (cx + (ddx > 0 ? 1 : -1)) : cx;
                const int by = (std::abs(ddx) >= std::abs(ddy)) ? cy : (cy + (ddy > 0 ? 1 : -1));
                if (placeDaisyCell(bx, by, Material::Leaf)) grew = true;
                if (placeDaisyCell(gx, gy, Material::Leaf)) grew = true;
            }
            if (!grew) {
                // Fallback: try best 4-neighbor pointing radially outward
                constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                int bestIdx = -1; float bestDot = -2.0f;
                for (int i = 0; i < 4; ++i) {
                    const float dot = float(dirs[i].x) * ux + float(dirs[i].y) * uy;
                    if (dot > bestDot) { bestDot = dot; bestIdx = i; }
                }
                if (bestIdx >= 0) grew = placeDaisyCell(cx + dirs[bestIdx].x, cy + dirs[bestIdx].y, Material::Leaf);
            }
            if (!grew) return false;
            ++org.trunkHeight;
            return true;
        }
        // Phase 2: Bloom head (droopy shepherd's-crook + inverted hanging bell for Fleshflower!)
        const auto* top = particles_.get(org.body[std::min<std::size_t>(org.trunkHeight, org.body.size() - 1)]);
        if (!top) return false;
        if (org.species == SpeciesId::Fleshflower) {
            const float dir = (org.leanDir >= 0) ? 1.0f : -1.0f;
            const float axf = float(top->x()), ayf = float(top->y());
            struct ArchOff { float u, t; Material mat; };
            // Arching stem crook (Leaf) curving over, then hanging inverted fleshy bell (FlowerPetal) pointing DOWN!
            const std::vector<ArchOff> crook = {
                {1.0f, 0.0f, Material::Leaf}, {1.0f, dir * 1.0f, Material::Leaf},
                {1.0f, dir * 2.0f, Material::Leaf}, {0.0f, dir * 2.0f, Material::Leaf},
                {0.0f, dir * 3.0f, Material::Leaf},
                // Inverted hanging fleshy bell widening downward (u = -1..-3)!
                {-1.0f, dir * 2.0f, Material::FlowerPetal}, {-1.0f, dir * 3.0f, Material::FlowerPetal}, {-1.0f, dir * 4.0f, Material::FlowerPetal},
                {-2.0f, dir * 1.5f, Material::FlowerPetal}, {-2.0f, dir * 2.0f, Material::FlowerPetal}, {-2.0f, dir * 3.0f, Material::FlowerPetal}, {-2.0f, dir * 4.0f, Material::FlowerPetal}, {-2.0f, dir * 4.5f, Material::FlowerPetal},
                {-3.0f, dir * 2.0f, Material::FlowerPetal}, {-3.0f, dir * 3.0f, Material::FlowerPetal}, {-3.0f, dir * 4.0f, Material::FlowerPetal}
            };
            auto placeArchCell = [&](int wx, int wy, Material mat) -> bool {
                if (placeDaisyCell(wx, wy, mat)) return true;
                // Bridge diagonal rounding steps at angled gravities so the arch never stalls!
                constexpr Cell diagDirs[4] = {{1,1},{1,-1},{-1,1},{-1,-1}};
                for (Cell dd : diagDirs) {
                    const int sx = wx + dd.x, sy = wy + dd.y;
                    if (!planetoid_.grid.inBounds(sx, sy)) continue;
                    const auto* sq = particles_.get(planetoid_.grid.at(sx, sy));
                    if (!sq || sq->lifeId != org.id) continue;
                    if (placeDaisyCell(wx + dd.x, wy, mat) || placeDaisyCell(wx, wy + dd.y, mat)) {
                        placeDaisyCell(wx, wy, mat);
                        return true;
                    }
                }
                return false;
            };
            int placedThisTick = 0;
            for (const auto& off : crook) {
                const int wx = int(std::lround(axf + ux * off.u + tx * off.t));
                const int wy = int(std::lround(ayf + uy * off.u + ty * off.t));
                if (placeArchCell(wx, wy, off.mat)) {
                    if (++placedThisTick >= 3) break;
                }
            }
            if (placedThisTick == 0) {
                // If blocked before blooming on this side, try arching & blooming on the OTHER side!
                int petalCount = 0;
                for (ParticleHandle bh : org.body) {
                    if (const auto* bp = particles_.get(bh); bp && bp->material == Material::FlowerPetal) ++petalCount;
                }
                if (petalCount == 0 && org.canopyStyle == 0) {
                    org.leanDir = -org.leanDir;
                    org.canopyStyle = 1; // Remember we already tried flipping sides once
                    return true;
                }
                org.mature = true;
            }
            return placedThisTick > 0;
        }
        const float hxf = float(top->x()) + ux * 1.1f;
        const float hyf = float(top->y()) + uy * 1.1f;
        struct Offset { float u, t; bool isCenter; };
        const std::vector<Offset> pattern = (org.species == SpeciesId::PitcherPod)
            ? std::vector<Offset>{ // Plump pitcher mortar bulb with a small top dimple (19 px)
                {0,0,true}, {0,1,false}, {0,-1,false}, {0,2,false}, {0,-2,false},
                {1,0,false}, {1,1,false}, {1,-1,false}, {1,2,false}, {1,-2,false},
                {2,0,false}, {2,1,false}, {2,-1,false}, {2,2,false}, {2,-2,false},
                {3,1,false}, {3,-1,false}, {3,2,false}, {3,-2,false}
              }
            : (org.canopyStyle == 0)
            ? std::vector<Offset>{ // Full 5x5 radial daisy (13 px: center + inner ring + 4 outer petal tips!)
                {0,0,true}, {1,0,false}, {0,1,false}, {0,-1,false}, {-0.6f,0.9f,false}, {-0.6f,-0.9f,false},
                {1,1,false}, {1,-1,false}, {2,0,false}, {0,2,false}, {0,-2,false}, {1.6f,1.4f,false}, {1.6f,-1.4f,false}
              }
            : (org.canopyStyle == 1)
            ? std::vector<Offset>{ // Wide saucer blossom (12 px)
                {0,0,true}, {0,1,false}, {0,-1,false}, {1,0,false}, {1,1,false}, {1,-1,false},
                {0,2,false}, {0,-2,false}, {1,2,false}, {1,-2,false}, {2,1,false}, {2,-1,false}
              }
            : std::vector<Offset>{ // Tall tulip/cup flower (11 px)
                {0,0,true}, {1,0,false}, {0,1,false}, {0,-1,false}, {1,1,false}, {1,-1,false},
                {2,0,false}, {2,1,false}, {2,-1,false}, {1,2,false}, {1,-2,false}
              };
        int placedThisTick = 0;
        for (const auto& off : pattern) {
            const int wx = int(std::lround(hxf + ux * off.u + tx * off.t));
            const int wy = int(std::lround(hyf + uy * off.u + ty * off.t));
            if (placeDaisyCell(wx, wy, petalMat)) {
                if (++placedThisTick >= 3) break; // Bloom 3 petals per tick so full flower opens smoothly!
            }
        }
        if (placedThisTick == 0) org.mature = true;
        return placedThisTick > 0;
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
    // Soft repulsion: try steps not touching another living organism first, then fall back.
    auto touchesForeignLife = [&](int wx, int wy) -> bool {
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = wx + dx, ny = wy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                    q && q->lifeId != 0 && q->lifeId != org.id)
                    return true;
            }
        }
        return false;
    };
    for (int pass = 0; pass < 2; ++pass) {
        for (Cell d : order) {
            const int wx = tipX + d.x, wy = tipY + d.y;
            if (pass == 0 && touchesForeignLife(wx, wy)) continue;
            if (addOrganismPixel(wx, wy, spec.primaryMaterial, tipOwner)) {
                if (int(org.body.size()) >= org.maxHeight) org.mature = true;
                return true;
            }
        }
    }
    return false;
}


} // namespace sim
