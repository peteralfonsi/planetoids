#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace sim {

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

    // Serpentinizers prefer to hug the seafloor Olivine/Basalt + Water/Brine hydrothermal boundary!
    if (org.species == SpeciesId::Serpentinizer && inLiquid(px, py)) {
        bool nearOlivine = false;
        for (int dy = -2; dy <= 2 && !nearOlivine; ++dy) {
            for (int dx = -2; dx <= 2 && !nearOlivine; ++dx) {
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                    q && q->lifeId == 0 && (q->material == Material::Olivine || q->material == Material::Basalt))
                    nearOlivine = true;
            }
        }
        if (nearOlivine && (rng_() % 100U) < 70U) return;
    }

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

void Simulation::stepBurrower(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true, "Starvation");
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

    // Check if head is exposed to open air/gas (surface), or already deep (> 9 px below surface).
    // 0.37.3 Keep Burrowers sculpting an outer soil crust instead of diving into planetary cores!
    bool atSurface = false;
    constexpr Cell dirs4[4] = {{1,0},{-1,0},{0,1},{0,-1}};
    for (Cell d : dirs4) {
        const int nx = hx + d.x, ny = hy + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) { atSurface = true; break; }
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) { atSurface = true; break; }
        if (const auto* q = particles_.get(nh); q && isFreeGas(*q)) { atSurface = true; break; }
    }
    bool tooDeep = false;
    if (!atSurface && g.strength > 0.01f) {
        bool sawSky = false;
        for (int step = 1; step <= 10; ++step) {
            const int sx = hx + int(std::lround(ux * float(step)));
            const int sy = hy + int(std::lround(uy * float(step)));
            if (!planetoid_.grid.inBounds(sx, sy)) { sawSky = true; break; }
            const ParticleHandle sh = planetoid_.grid.at(sx, sy);
            if (!sh) { sawSky = true; break; }
            if (const auto* sq = particles_.get(sh); sq && isFreeGas(*sq)) { sawSky = true; break; }
        }
        tooDeep = !sawSky;
    }

    // Build preferred tunnel directions (outer-crust weaving: dive in at surface, climb out if too deep).
    std::array<Cell, 4> candDirs{};
    if (atSurface) {
        candDirs = {Cell{inX, inY}, Cell{txS, tyS}, Cell{std::clamp(txS + inX, -1, 1), std::clamp(tyS + inY, -1, 1)}, Cell{-txS, -tyS}};
    } else if (tooDeep) {
        candDirs = {Cell{-inX, -inY}, Cell{std::clamp(txS - inX, -1, 1), std::clamp(tyS - inY, -1, 1)}, Cell{txS, tyS}, Cell{-txS, -tyS}};
    } else if ((rng_() % 100U) < 18U) {
        const int vSign = (rng_() & 1U) ? 1 : -1;
        candDirs = {Cell{vSign * inX, vSign * inY}, Cell{txS, tyS}, Cell{-vSign * inX, -vSign * inY}, Cell{-txS, -tyS}};
    } else {
        candDirs = {Cell{txS, tyS}, Cell{std::clamp(txS - inX, -1, 1), std::clamp(tyS - inY, -1, 1)}, Cell{-inX, -inY}, Cell{inX, inY}};
    }

    int targetX = -1, targetY = -1;
    bool ateRock = false;
    bool chewedFused = false;
    Material eatenMat{};
    auto tryDir = [&](Cell d, bool rockOnly, bool allowFused) -> bool {
        if (d.x == 0 && d.y == 0) return false;
        const int nx = hx + d.x, ny = hy + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) return false;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) {
            if (rockOnly) return false;
            // Only move into empty cell if it's still near ground (don't crawl off into space!)
            bool nearG = false;
            for (Cell g2 : dirs4) {
                if (const auto* q = particles_.get(planetoid_.grid.at(nx + g2.x, ny + g2.y));
                    q && q->lifeId == 0 && isTreeGround(q->material)) { nearG = true; break; }
            }
            if (!nearG) return false;
            targetX = nx; targetY = ny; return true;
        }
        const auto* q = particles_.get(nh);
        if (!q || q->lifeId != 0 || q->membraneId != 0) return false;
        if (q->solidGroup != 0) {
            if (!allowFused || !isTreeGround(q->material)) return false;
            targetX = nx; targetY = ny; ateRock = true; chewedFused = true; eatenMat = q->material; return true;
        }
        if (isTreeGround(q->material)) {
            targetX = nx; targetY = ny; ateRock = true; eatenMat = q->material; return true;
        }
        if (!rockOnly && isFreeGas(*q)) {
            displaceFreeGasAt(nx, ny, Material::Fungus);
            if (!planetoid_.grid.at(nx, ny)) { targetX = nx; targetY = ny; return true; }
        }
        return false;
    };

    constexpr Cell dirs8[8] = {{1,0},{-1,0},{0,1},{0,-1},{1,1},{1,-1},{-1,1},{-1,-1}};
    const unsigned start8 = rng_() % 8U;
    const bool hungry = (org.hungerTimer < int(float(spec.metabolism.maxHungerTicks) * 0.45f));
    const bool wellFed = (org.hungerTimer >= int(float(spec.metabolism.maxHungerTicks) * 0.70f));
    // 0.37.3 When well-fed, happily pass straight through existing open/fused tunnels without re-chewing!
    if (wellFed) {
        for (Cell d : candDirs) {
            if (tryDir(d, false, false)) break;
        }
    }
    // 1. Prefer chewing loose unfused rock in preferred directions, then any of the 8 neighbors.
    if (targetX < 0) {
        for (Cell d : candDirs) {
            if (tryDir(d, true, false)) break;
        }
    }
    if (targetX < 0) {
        for (unsigned k = 0; k < 8U; ++k) {
            if (tryDir(dirs8[(start8 + k) % 8U], true, false)) break;
        }
    }
    // 2. Otherwise allow traversing open tunnel/gas cells before resorting to chewing fused walls.
    if (targetX < 0) {
        for (Cell d : candDirs) {
            if (tryDir(d, false, false)) break;
        }
        if (targetX < 0) {
            for (unsigned k = 0; k < 8U; ++k) {
                if (tryDir(dirs8[(start8 + k) % 8U], false, false)) break;
            }
        }
    }
    // 3. Only chew through fused tunnel walls when genuinely hungry or completely boxed in!
    if (targetX < 0 && hungry) {
        for (Cell d : candDirs) {
            if (tryDir(d, true, true)) break;
        }
        if (targetX < 0) {
            for (unsigned k = 0; k < 8U; ++k) {
                if (tryDir(dirs8[(start8 + k) % 8U], true, true)) break;
            }
        }
    }
    // 4. Final fallback: if completely boxed in by fused rock even when full, chew out!
    if (targetX < 0) {
        for (Cell d : candDirs) {
            if (tryDir(d, true, true)) break;
        }
        if (targetX < 0) {
            for (unsigned k = 0; k < 8U; ++k) {
                if (tryDir(dirs8[(start8 + k) % 8U], true, true)) break;
            }
        }
    }

    if (targetX < 0) {
        org.moveDir = -org.moveDir;
        return;
    }

    if (ateRock) {
        if (chewedFused) {
            if (const ParticleHandle th = planetoid_.grid.at(targetX, targetY)) {
                if (auto* tq = particles_.get(th); tq && tq->solidGroup != 0) {
                    detachFromSolidGroup(th, *tq);
                }
            }
        }
        if (!eraseAt(targetX, targetY)) return;
        ++org.sugarFuel;
        org.hasFed = true; org.hungerTimer = std::min(spec.metabolism.maxHungerTicks, org.hungerTimer + spec.metabolism.feedBonusTicks);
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
            // 0.36.2 Tone down permanent rock deletion from 35% -> 15% and avoid carving into existing
            // large cavities (>= 3 empty neighbors) so Burrowers make natural karst caves without eating Eden!
            int emptyAdj = 0;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int wx = oldTail.x + dx, wy = oldTail.y + dy;
                    if (!planetoid_.grid.inBounds(wx, wy) || !planetoid_.grid.at(wx, wy)) ++emptyAdj;
                }
            }
            const unsigned roll = rng_() % 100U;
            if (roll < 3U && emptyAdj < 3) {
                // 0.37.3 Drastically reduced permanent cave deletion (15% -> 3%), fusing walls ONLY on delete!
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
                // 30% convert to fertile Soil, 70% leave original rock type in place!
                const Material dropMat = ((rng_() % 100U) < 30U) ? Material::Soil : eatenMat;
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
        killOrganism(org, true, "Starvation");
        return;
    }
    if (--org.moveStepCooldown > 0) return;
    org.moveStepCooldown = 14 + int(rng_() % 9U);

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
        // 0.37.3 Slower digestion (22% chance) with 70% Rust / 20% Sandstone / 10% Soil so Rust rises to RedFlowers!
        if ((rng_() % 100U) < 22U) {
            const ParticleHandle mh = metals[rng_() % metals.size()];
            if (auto* mp = particles_.get(mh)) {
                const unsigned roll = rng_() % 100U;
                const Material outMat = (roll < 70U) ? Material::Rust
                                      : ((roll < 90U) ? Material::Sandstone : Material::Soil);
                mp->material = outMat;
                mp->mass = defaultParticleMass(outMat);
                planetoid_.grid.layer(mp->owner).replace(mp->local.x, mp->local.y, mh, outMat);
                planetoid_.grid.disturb(mp->x(), mp->y(), mp->owner);
                addLocalBioHeat(px, py, 2, 10.0f, -20.0f, 220.0f);
                org.hasFed = true; org.hungerTimer = std::min(spec.metabolism.maxHungerTicks, org.hungerTimer + spec.metabolism.feedBonusTicks);
                ++visualRevision_;
            }
        }
        return;
    }

    // 2. Not touching metal yet: first sense nearest core metal within radius 8 so we tunnel
    //    straight out of Rust/Sandstone waste pockets toward remaining Iron/Gold/etc.; otherwise
    //    drill downward along gravity!
    float dirX = 0.0f, dirY = 0.0f;
    int bestM2 = 9999;
    for (int dy = -8; dy <= 8; ++dy) {
        for (int dx = -8; dx <= 8; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 64 || d2 >= bestM2) continue;
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                q && q->lifeId == 0 && q->solidGroup == 0 && isCoreMetal(q->material)) {
                bestM2 = d2;
                dirX = float(dx);
                dirY = float(dy);
            }
        }
    }
    if (bestM2 < 9999) {
        const float dm = std::max(1e-4f, std::hypot(dirX, dirY));
        dirX /= dm;
        dirY /= dm;
    } else {
        const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
        if (g.strength <= 0.0f) return;
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        dirX = g.x / gm;
        dirY = g.y / gm;
    }
    const int dx0 = std::clamp(int(std::lround(dirX)), -1, 1);
    const int dy0 = std::clamp(int(std::lround(dirY)), -1, 1);
    const int txS = std::clamp(int(std::lround(-dirY)), -1, 1);
    const int tyS = std::clamp(int(std::lround(dirX)), -1, 1);
    const int tangSign = (org.moveDir >= 0) ? 1 : -1;
    if ((rng_() % 16U) == 0U) org.moveDir = -org.moveDir;
    const std::array<Cell, 5> drillTries{{
        {dx0, dy0},
        {std::clamp(dx0 + tangSign * txS, -1, 1), std::clamp(dy0 + tangSign * tyS, -1, 1)},
        {std::clamp(dx0 - tangSign * txS, -1, 1), std::clamp(dy0 - tangSign * tyS, -1, 1)},
        {tangSign * txS, tangSign * tyS},
        {-tangSign * txS, -tangSign * tyS}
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


} // namespace sim
