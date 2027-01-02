#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace sim {

bool Simulation::tryShiftBalloon(Organism& org, int dx, int dy) {
    if (dx == 0 && dy == 0) return true;
    auto& grid = planetoid_.grid;
    // Collect all living pixels belonging to this balloon (body + attached string)
    std::vector<ParticleHandle> all;
    all.reserve(org.body.size());
    for (ParticleHandle h : org.body) {
        if (const auto* p = particles_.get(h); p && p->lifeId == org.id) all.push_back(h);
    }
    if (all.empty()) return false;
    // Verify every destination cell is in bounds and either empty, free gas, or occupied by this same balloon
    for (ParticleHandle h : all) {
        const auto* p = particles_.get(h);
        const int nx = p->x() + dx, ny = p->y() + dy;
        if (!grid.inBounds(nx, ny)) return false;
        if (const ParticleHandle occ = grid.at(nx, ny)) {
            const auto* q = particles_.get(occ);
            if (!q) return false;
            if (q->lifeId != org.id && !isFreeGas(*q)) return false;
        }
    }
    // Preserve planetoid layer ownership while tethered so moving planetoids never leave chunks behind!
    int targetOwner = -1;
    if (org.balloonTethered && !org.balloonString.empty()) {
        if (const auto* rp = particles_.get(org.balloonString.front())) targetOwner = rp->owner;
    }
    // 1. Remove all balloon pixels from old positions (recording old cells for displaced gas)
    struct OldPos { ParticleHandle h; int ox, oy; };
    std::vector<OldPos> moved;
    moved.reserve(all.size());
    for (ParticleHandle h : all) {
        auto* p = particles_.get(h);
        moved.push_back({h, p->x(), p->y()});
        grid.remove(*p, h);
    }
    // 2. Displace any free gas sitting at destination cells
    std::vector<ParticleHandle> displacedGas;
    for (const auto& mp : moved) {
        const int nx = mp.ox + dx, ny = mp.oy + dy;
        if (const ParticleHandle occ = grid.at(nx, ny)) {
            if (auto* q = particles_.get(occ); q && isFreeGas(*q)) {
                grid.remove(*q, occ);
                displacedGas.push_back(occ);
            }
        }
    }
    // 3. Re-insert balloon pixels at shifted coordinates
    for (const auto& mp : moved) {
        auto* p = particles_.get(mp.h);
        const int nx = mp.ox + dx, ny = mp.oy + dy;
        p->place(nx, ny, -1, nullptr);
        if (!grid.insert(*p, mp.h, targetOwner)) {
            p->place(mp.ox, mp.oy, -1, nullptr);
            grid.insert(*p, mp.h, targetOwner);
        }
        grid.disturb(p->x(), p->y(), p->owner);
    }
    // 4. Put displaced gas into vacated cells
    std::size_t gi = 0;
    for (const auto& mp : moved) {
        if (gi >= displacedGas.size()) break;
        if (!grid.at(mp.ox, mp.oy)) {
            auto* gq = particles_.get(displacedGas[gi]);
            if (gq) {
                gq->place(mp.ox, mp.oy, -1, nullptr);
                if (!grid.insert(*gq, displacedGas[gi], targetOwner)) particles_.destroy(displacedGas[gi]);
                else grid.disturb(mp.ox, mp.oy, gq->owner);
            }
            ++gi;
        }
    }
    while (gi < displacedGas.size()) particles_.destroy(displacedGas[gi++]);
    ++visualRevision_;
    return true;
}

void Simulation::popBalloonLayer(Organism& org) {
    if (!org.alive || org.balloonPopCooldown > 0) return;

    // Compute balloon body center for pressure burst & cargo release
    double sumX = 0.0, sumY = 0.0;
    int bodyCnt = 0;
    for (ParticleHandle h : org.body) {
        if (const auto* p = particles_.get(h); p && p->lifeId == org.id && p->aux0 >= 1) {
            sumX += p->x(); sumY += p->y(); ++bodyCnt;
        }
    }
    if (bodyCnt == 0 && !org.body.empty()) {
        if (const auto* p = particles_.get(org.body.back())) { sumX = p->x(); sumY = p->y(); bodyCnt = 1; }
    }
    const int cx = bodyCnt > 0 ? int(std::lround(sumX / bodyCnt)) : 0;
    const int cy = bodyCnt > 0 ? int(std::lround(sumY / bodyCnt)) : 0;

    // BTD Multi-Life Demotion: Yellow (3) -> Green (2) -> Blue (1) -> Red (0)!
    if (org.colorVariant > 0) {
        --org.colorVariant;
        org.balloonPopCooldown = 24;
        int aliveBody = 0;
        for (ParticleHandle h : org.body) {
            if (auto* p = particles_.get(h); p && p->lifeId == org.id) {
                p->aux1 = org.colorVariant;
                if (p->aux0 >= 1) ++aliveBody;
            }
        }
        org.balloonBodyExpected = aliveBody;
        if (planetoid_.grid.inBounds(cx, cy)) pressure_.addPressure(cx, cy, 3.5f);
        // Gentle rebound kick away from impact
        org.balloonVx = -org.balloonVx * 0.65f + float(int(rng_() % 21U) - 10) * 0.03f;
        org.balloonVy = -org.balloonVy * 0.65f + float(int(rng_() % 21U) - 10) * 0.03f;
        ++visualRevision_;
        return;
    }

    // Final Red Pop! Kill organism, emit pressure burst, 85% of body pixels disappear cleanly
    // and only 15% turn into powder (25% Plastic, 50% BalloonSpore, 25% Glitter), plus a
    // ~22% chance to drop 1 parasite PlastSpore tracked in Migration View!
    org.alive = false;
    {
        const std::uint64_t deathBody = exclusiveBodyAt(cx, cy);
        if (deathBody != 0) {
            const std::uint64_t key = (deathBody << 8) | static_cast<std::uint64_t>(SpeciesId::Balloon);
            if (lastDeaths_.find(key) == lastDeaths_.end() || lastDeaths_[key].tick != tickCount_) {
                lastDeaths_[key] = {tickCount_, "Popped"};
            }
        }
    }
    if (planetoid_.grid.inBounds(cx, cy)) pressure_.addPressure(cx, cy, 6.0f);
    const std::uint64_t fromB = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(cx, cy);
    for (ParticleHandle h : org.body) {
        auto* p = particles_.get(h);
        if (!p || p->lifeId != org.id) continue;
        const bool isBody = (p->aux0 >= 1);
        p->lifeId = 0;
        p->lifeSpecies = 0;
        p->aux0 = p->aux1 = 0;
        if (!isBody || (rng_() % 100U) >= 15U) {
            // Remaining dangling string and 85% of membrane pixels disappear cleanly on pop
            eraseAt(p->x(), p->y());
            continue;
        }
        const unsigned r100 = rng_() % 100U;
        const Material nextMat = (r100 < 25U) ? Material::Plastic
                               : ((r100 < 75U) ? Material::BalloonSpore : Material::Glitter);
        p->material = nextMat;
        p->mass = defaultParticleMass(nextMat);
        p->vx = float(int(rng_() % 21U) - 10) * 0.10f;
        p->vy = float(int(rng_() % 21U) - 10) * 0.10f;
        planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, nextMat);
        planetoid_.grid.disturb(p->x(), p->y(), p->owner);
        scheduleUnfused(h, *p);
        if (nextMat == Material::BalloonSpore && fromB != 0) {
            seedOrigins_[h] = {fromB, tickCount_, 0, 0};
        }
    }
    // ~22% chance to drop 1 parasite PlastSpore on final Red pop (tracked as a star in Migration View!)
    if ((rng_() % 100U) < 22U) {
        bool placedParasite = false;
        for (int rad = 0; rad <= 4 && !placedParasite; ++rad) {
            for (int dy = -rad; dy <= rad && !placedParasite; ++dy) {
                for (int dx = -rad; dx <= rad && !placedParasite; ++dx) {
                    if (rad > 0 && std::abs(dx) != rad && std::abs(dy) != rad) continue;
                    const int wx = cx + dx, wy = cy + dy;
                    if (!planetoid_.grid.inBounds(wx, wy)) continue;
                    if (planetoid_.grid.at(wx, wy)) {
                        const auto* oq = particles_.get(planetoid_.grid.at(wx, wy));
                        if (!oq || !isFreeGas(*oq)) continue;
                        displaceFreeGasAt(wx, wy, Material::PlastSpore);
                        if (planetoid_.grid.at(wx, wy)) continue;
                    }
                    if (spawn(Material::PlastSpore, wx, wy)) {
                        const ParticleHandle ph = planetoid_.grid.at(wx, wy);
                        const int evIdx = recordEvolutionEvent(EvolutionEventKind::Parasite, wx, wy,
                                                               SpeciesId::Balloon, SpeciesId::Plastivore, false);
                        if (ph != 0) {
                            seedOrigins_[ph] = {fromB, tickCount_, 0, 0, evIdx};
                        }
                        placedParasite = true;
                    }
                }
            }
        }
    }
    // Release all carried cargo (Helium & hitchhiking seeds/spores!) around the burst center
    for (Material cm : org.balloonCargo) {
        bool placed = false;
        for (int rad = 0; rad <= 5 && !placed; ++rad) {
            for (int dy = -rad; dy <= rad && !placed; ++dy) {
                for (int dx = -rad; dx <= rad && !placed; ++dx) {
                    if (rad > 0 && std::abs(dx) != rad && std::abs(dy) != rad) continue;
                    const int wx = cx + dx, wy = cy + dy;
                    if (!planetoid_.grid.inBounds(wx, wy)) continue;
                    if (planetoid_.grid.at(wx, wy)) {
                        if (isGas(cm)) continue;
                        const auto* oq = particles_.get(planetoid_.grid.at(wx, wy));
                        if (!oq || !isFreeGas(*oq)) continue;
                        displaceFreeGasAt(wx, wy, cm);
                        if (planetoid_.grid.at(wx, wy)) continue;
                    }
                    if (spawn(cm, wx, wy)) {
                        const ParticleHandle ch = planetoid_.grid.at(wx, wy);
                        if (isSeedMaterial(cm) && fromB != 0 && ch != 0) {
                            seedOrigins_[ch] = {fromB, tickCount_, 0, 0};
                        }
                        placed = true;
                    }
                }
            }
        }
    }
    org.body.clear();
    org.bodyOffsets.clear();
    org.waveOffsets.clear();
    org.balloonString.clear();
    org.balloonCargo.clear();
    ++visualRevision_;
}

void Simulation::stepBalloon(Organism& org) {
    if (!org.alive || org.body.empty()) return;
    if (org.balloonPopCooldown > 0) --org.balloonPopCooldown;

    // 1. Check balloon body integrity:
    //    - If a balloon still hasn't finished inflating by age 360, abort it so jammed half-built spikes
    //      never linger and distort the landscape!
    //    - Once built, any lost pixel triggers BTD multi-layer pop; if sliced into 2+ disconnected pieces,
    //      shredded below 20 pixels, or stretched into a distorted ribbon (>12 px span), pop it fatally!
    if (!org.balloonBulbBuilt && org.age > 900) {
        killOrganism(org, true, "Obstructed");
        return;
    }
    int liveBody = 0;
    double sumX = 0.0, sumY = 0.0;
    float maxBulbTemp = -999.0f;
    int minBX = 999999, maxBX = -999999, minBY = 999999, maxBY = -999999;
    std::vector<Cell> bodyCells;
    bodyCells.reserve(org.body.size());
    for (ParticleHandle h : org.body) {
        if (const auto* p = particles_.get(h); p && p->lifeId == org.id && p->aux0 >= 1) {
            sumX += p->x(); sumY += p->y(); ++liveBody;
            maxBulbTemp = std::max(maxBulbTemp, p->temperature);
            minBX = std::min(minBX, p->x()); maxBX = std::max(maxBX, p->x());
            minBY = std::min(minBY, p->y()); maxBY = std::max(maxBY, p->y());
            bodyCells.push_back({p->x(), p->y()});
        }
    }
    if (liveBody > 0 && maxBulbTemp > 110.0f) {
        const std::uint64_t deathBody = exclusiveBodyAt(int(std::lround(sumX / liveBody)), int(std::lround(sumY / liveBody)));
        if (deathBody != 0) {
            lastDeaths_[(deathBody << 8) | static_cast<std::uint64_t>(SpeciesId::Balloon)] = {tickCount_, "Overheated"};
        }
        org.colorVariant = 0;
        org.balloonPopCooldown = 0;
        popBalloonLayer(org);
        return;
    }
    if (org.balloonBulbBuilt || liveBody >= 6) {
        bool fragmented = org.balloonBulbBuilt
            ? ((liveBody < 20) || (maxBX - minBX > 12) || (maxBY - minBY > 12))
            : ((maxBX - minBX > 12) || (maxBY - minBY > 12));
        if (!fragmented && liveBody >= 2) {
            // 8-connected BFS across bulb pixels to detect any slice splitting the balloon (even while growing!)
            std::vector<std::uint8_t> vis(bodyCells.size(), 0);
            std::vector<std::size_t> q;
            q.reserve(bodyCells.size());
            vis[0] = 1;
            q.push_back(0);
            std::size_t head = 0;
            while (head < q.size()) {
                const Cell c = bodyCells[q[head++]];
                for (std::size_t j = 0; j < bodyCells.size(); ++j) {
                    if (vis[j]) continue;
                    if (std::abs(bodyCells[j].x - c.x) <= 1 && std::abs(bodyCells[j].y - c.y) <= 1) {
                        vis[j] = 1;
                        q.push_back(j);
                    }
                }
            }
            if (q.size() < bodyCells.size()) fragmented = true;
        }
        if (fragmented) {
            if (org.balloonBulbBuilt) {
                org.colorVariant = 0;
                org.balloonPopCooldown = 0;
                popBalloonLayer(org);
            } else {
                killOrganism(org, true, "Fragmented");
            }
            return;
        }
        if (org.balloonBulbBuilt && liveBody < org.balloonBodyExpected) {
            popBalloonLayer(org);
            return;
        }
    }
    if (liveBody == 0) {
        if (org.balloonBulbBuilt) { popBalloonLayer(org); return; }
        return;
    }
    const float bx = float(sumX / liveBody);
    const float by = float(sumY / liveBody);
    const int ibx = int(std::lround(bx)), iby = int(std::lround(by));

    // Helper: snap tether string at index `breakIdx` (erase everything below `breakIdx`, keep above attached!)
    auto snapStringAt = [&](std::size_t breakIdx) {
        for (std::size_t i = 0; i <= breakIdx && i < org.balloonString.size(); ++i) {
            const ParticleHandle sh = org.balloonString[i];
            if (auto* sp = particles_.get(sh); sp && sp->lifeId == org.id) {
                sp->lifeId = 0;
                sp->lifeSpecies = 0;
                eraseAt(sp->x(), sp->y());
            }
        }
        if (breakIdx + 1 < org.balloonString.size()) {
            org.balloonString.erase(org.balloonString.begin(), org.balloonString.begin() + static_cast<std::ptrdiff_t>(breakIdx + 1));
        } else {
            org.balloonString.clear();
        }
        // Prune erased string handles from org.body & transfer surviving pixels to free-space layer (-1)
        std::erase_if(org.body, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || p->lifeId != org.id;
        });
        for (ParticleHandle h : org.body) {
            if (auto* p = particles_.get(h); p && p->lifeId == org.id && p->owner != -1) {
                planetoid_.grid.transfer(*p, h, -1);
            }
        }
        org.balloonTethered = false;
        org.mature = true;
        // Initial buoyant escape velocity radially outward!
        const FieldSample g = gravityAt(bx, by);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            org.balloonVx = (-g.x / gm) * 0.45f;
            org.balloonVy = (-g.y / gm) * 0.45f;
        }
    };

    // 2. Tethered behavior: sync layer ownership, string integrity check, wind snap, gas->Helium uptake, hitchhiking seeds, wind sway
    if (org.balloonTethered) {
        int rootOwner = -1;
        if (!org.balloonString.empty()) {
            if (const auto* rp = particles_.get(org.balloonString.front()); rp && rp->lifeId == org.id) {
                rootOwner = rp->owner;
                for (ParticleHandle h : org.body) {
                    if (auto* bp = particles_.get(h); bp && bp->lifeId == org.id && bp->owner != rootOwner) {
                        planetoid_.grid.transfer(*bp, h, rootOwner);
                    }
                }
            }
        }
        // 2a. Check if root is still near ground (radius 2 so substrate consumption never snaps its own tether!)
        bool rootOk = false;
        if (!org.balloonString.empty()) {
            if (const auto* rp = particles_.get(org.balloonString[0]); rp && rp->lifeId == org.id) {
                for (int dy = -2; dy <= 2 && !rootOk; ++dy) {
                    for (int dx = -2; dx <= 2 && !rootOk; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = rp->x() + dx, ny = rp->y() + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->lifeId == 0 && isTreeGround(q->material))
                            rootOk = true;
                    }
                }
            }
        }
        if (!rootOk && org.balloonBulbBuilt) {
            snapStringAt(0);
        } else {
            // 2b. Walk string bottom-to-top checking for any broken/missing segment!
            for (std::size_t i = 0; i < org.balloonString.size(); ++i) {
                const auto* pA = particles_.get(org.balloonString[i]);
                if (!pA || pA->lifeId != org.id) {
                    if (org.balloonBulbBuilt) snapStringAt(i);
                    break;
                }
                if (i + 1 < org.balloonString.size()) {
                    const auto* pB = particles_.get(org.balloonString[i + 1]);
                    if (!pB || pB->lifeId != org.id ||
                        (pA->x() - pB->x()) * (pA->x() - pB->x()) + (pA->y() - pB->y()) * (pA->y() - pB->y()) > 6) {
                        if (org.balloonBulbBuilt) snapStringAt(i);
                        break;
                    }
                }
            }
        }

        if (org.balloonTethered && org.balloonBulbBuilt) {
            // 2c. Only a strong blast / gale snaps the tether string (so gentle-to-moderate winds bend & sway it!)
            const auto pr = pressure_.sample(ibx, iby);
            const float windSpd = std::hypot(pr.vx, pr.vy);
            if (windSpd > 5.2f || std::abs(pr.p) > 22.0f) {
                const std::size_t breakAt = org.balloonString.empty() ? 0 : (rng_() % org.balloonString.size());
                snapStringAt(breakAt);
            } else {
                // 2d. Absorb nearby non-H2 gas into cargo (12 slots total) & slowly convert absorbed gases into Helium!
                if (((org.age + int(org.id)) % 40) == 0 && org.balloonCargo.size() < 12) {
                    bool got = false;
                    for (int dy = -12; dy <= 12 && !got; dy += 2) {
                        for (int dx = -12; dx <= 12 && !got; dx += 2) {
                            const int nx = ibx + dx, ny = iby + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                            if (!nh) continue;
                            const auto* q = particles_.get(nh);
                            if (q && isGas(q->material) && q->membraneId == 0 && q->material != Material::Hydrogen) {
                                const Material gm = q->material;
                                if (eraseAt(nx, ny)) {
                                    org.balloonCargo.push_back(gm);
                                    got = true;
                                }
                            }
                        }
                    }
                }
                if (((org.age + int(org.id)) % 64) == 0) {
                    for (Material& cm : org.balloonCargo) {
                        if (isGas(cm) && cm != Material::Helium) { cm = Material::Helium; break; }
                    }
                }
                // 2e. 0.37.3 Boosted chance while rooted (~2/3 over tether lifetime) to pack neighboring seeds/spores as cargo!
                //     Cap hitchhiking seeds at 4 so 8 dedicated Helium slots always remain for release on pop!
                if (((org.age + int(org.id)) % 96) == 0 && (rng_() % 100U) < 36U && !org.balloonString.empty()) {
                    int seedCount = 0;
                    for (Material cm : org.balloonCargo) if (isSeedMaterial(cm)) ++seedCount;
                    if (seedCount < 4) {
                        if (const auto* rp = particles_.get(org.balloonString[0])) {
                            std::vector<Material> nearbySeeds;
                            for (const auto& other : organisms_) {
                                if (!other.alive || other.id == org.id || other.species == SpeciesId::Balloon || other.body.empty()) continue;
                                const auto* orp = particles_.get(other.body[0]);
                                if (!orp) continue;
                                const int ddx = orp->x() - rp->x(), ddy = orp->y() - rp->y();
                                if (ddx * ddx + ddy * ddy <= 32 * 32) {
                                    const Material sm = speciesSpec(other.species).seedMaterial;
                                    if (sm != Material{}) nearbySeeds.push_back(sm);
                                }
                            }
                            if (!nearbySeeds.empty()) {
                                const Material pickSeed = nearbySeeds[rng_() % nearbySeeds.size()];
                                if (org.balloonCargo.size() < 12) {
                                    org.balloonCargo.push_back(pickSeed);
                                } else {
                                    // Displace a single Helium slot only while seedCount < 4
                                    for (Material& cm : org.balloonCargo) {
                                        if (cm == Material::Helium) { cm = pickSeed; break; }
                                    }
                                }
                            }
                        }
                    }
                }
                // 2f. Organic kelp-like traveling sine-wave + parabolic wind-lean sway & powder-shaking!
                //     Every string segment ripples smoothly from the anchored root up to the bulb,
                //     curving gracefully with wind (up to +-4 px) without any fixed hinge kink!
                if (((org.age + int(org.id)) % 10) == 0 && org.balloonString.size() >= 3) {
                    const FieldSample g = gravityAt(bx, by);
                    float ux = 0.0f, uy = -1.0f;
                    if (g.strength > 0.0f) {
                        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                        ux = -g.x / gm; uy = -g.y / gm;
                    }
                    const float tx = -uy, ty = ux;
                    const float windTang = pr.vx * tx + pr.vy * ty;
                    const std::size_t nStr = org.balloonString.size();
                    if (org.waveOffsets.size() < nStr) org.waveOffsets.resize(nStr, 0);

                    // Compute smooth per-segment step (-1, 0, or +1 along tangent)
                    std::vector<int> segStep(nStr, 0);
                    bool anyMove = false;
                    for (std::size_t si = 1; si < nStr; ++si) {
                        const float frac = float(si) / float(nStr - 1);
                        const float wave = std::sin(float(org.age) * 0.085f + float(org.id) * 1.7f - frac * 2.7f) * (1.75f * frac);
                        const float lean = std::clamp(windTang * 2.4f, -3.5f, 3.5f) * (frac * frac);
                        const int targetOff = std::clamp(int(std::lround(wave + lean)), -4, 4);
                        const int d = std::clamp(targetOff - int(org.waveOffsets[si]), -1, 1);
                        segStep[si] = d;
                        if (d != 0) anyMove = true;
                    }
                    const int bulbStep = segStep[nStr - 1];
                    if (anyMove) {
                        // Build list of (handle, sdx, sdy, isBulb) moves
                        struct SwayMv { ParticleHandle h; int ox, oy, dx, dy; };
                        std::vector<SwayMv> mvs;
                        mvs.reserve(org.body.size());
                        for (std::size_t si = 1; si < nStr; ++si) {
                            if (segStep[si] == 0) continue;
                            const auto* p = particles_.get(org.balloonString[si]);
                            if (!p || p->lifeId != org.id) continue;
                            const int dx = int(std::lround(tx * float(segStep[si])));
                            const int dy = int(std::lround(ty * float(segStep[si])));
                            if (dx != 0 || dy != 0) mvs.push_back({org.balloonString[si], p->x(), p->y(), dx, dy});
                        }
                        if (bulbStep != 0) {
                            const int bdx = int(std::lround(tx * float(bulbStep)));
                            const int bdy = int(std::lround(ty * float(bulbStep)));
                            if (bdx != 0 || bdy != 0) {
                                for (ParticleHandle h : org.body) {
                                    const auto* p = particles_.get(h);
                                    if (p && p->lifeId == org.id && p->aux0 >= 1) {
                                        mvs.push_back({h, p->x(), p->y(), bdx, bdy});
                                    }
                                }
                            }
                        }

                        bool canSway = !mvs.empty();
                        // Verify adjacent string segments stay connected (d^2 <= 5) after applying segStep!
                        for (std::size_t si = 0; si + 1 < nStr && canSway; ++si) {
                            const auto* pA = particles_.get(org.balloonString[si]);
                            const auto* pB = particles_.get(org.balloonString[si + 1]);
                            if (!pA || !pB) { canSway = false; break; }
                            const int ax = pA->x() + int(std::lround(tx * float(segStep[si])));
                            const int ay = pA->y() + int(std::lround(ty * float(segStep[si])));
                            const int bx2 = pB->x() + int(std::lround(tx * float(segStep[si + 1])));
                            const int by2 = pB->y() + int(std::lround(ty * float(segStep[si + 1])));
                            if ((bx2 - ax) * (bx2 - ax) + (by2 - ay) * (by2 - ay) > 5) canSway = false;
                        }
                        // Check destination cells & collect up to 6 loose powder/liquid blockers to shake off!
                        std::vector<ParticleHandle> looseBlockers;
                        for (const auto& mv : mvs) {
                            if (!canSway) break;
                            const int nx = mv.ox + mv.dx, ny = mv.oy + mv.dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) { canSway = false; break; }
                            if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                                const auto* q = particles_.get(occ);
                                if (!q) { canSway = false; break; }
                                if (q->lifeId == org.id || isFreeGas(*q)) continue;
                                if (!isSolid(q->material) && q->solidGroup == 0 && q->membraneId == 0 && q->lifeId == 0 && looseBlockers.size() < 6) {
                                    if (std::find(looseBlockers.begin(), looseBlockers.end(), occ) == looseBlockers.end())
                                        looseBlockers.push_back(occ);
                                } else {
                                    canSway = false;
                                    break;
                                }
                            }
                        }
                        // Verify no two moving pixels share a destination cell and no moving pixel lands on a stationary pixel of this balloon!
                        std::vector<std::uint64_t> destKeys;
                        if (canSway) {
                            destKeys.reserve(mvs.size());
                            for (const auto& mv : mvs) {
                                const int nx = mv.ox + mv.dx, ny = mv.oy + mv.dy;
                                destKeys.push_back((std::uint64_t(std::uint32_t(nx)) << 32) | std::uint32_t(ny));
                                if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                                    const auto* q = particles_.get(occ);
                                    if (q && q->lifeId == org.id) {
                                        bool occMoving = false;
                                        for (const auto& o2 : mvs) { if (o2.h == occ) { occMoving = true; break; } }
                                        if (!occMoving) { canSway = false; break; }
                                    }
                                }
                            }
                            if (canSway) {
                                std::sort(destKeys.begin(), destKeys.end());
                                if (std::adjacent_find(destKeys.begin(), destKeys.end()) != destKeys.end()) canSway = false;
                            }
                        }
                        if (canSway && !looseBlockers.empty()) {
                            const int upX = std::clamp(int(std::lround(ux)), -1, 1);
                            const int upY = std::clamp(int(std::lround(uy)), -1, 1);
                            const int sgnX = int(std::lround(tx * float(bulbStep != 0 ? bulbStep : 1)));
                            const int sgnY = int(std::lround(ty * float(bulbStep != 0 ? bulbStep : 1)));
                            const std::array<Cell, 4> nudgeDirs{{
                                {sgnX, sgnY}, {sgnX + upX, sgnY + upY}, {upX, upY}, {-sgnX + upX, -sgnY + upY}
                            }};
                            for (ParticleHandle bh : looseBlockers) {
                                auto* bp = particles_.get(bh);
                                if (!bp) continue;
                                bool nudged = false;
                                for (Cell nd : nudgeDirs) {
                                    if (nd.x == 0 && nd.y == 0) continue;
                                    const int tx2 = bp->x() + nd.x, ty2 = bp->y() + nd.y;
                                    if (!planetoid_.grid.inBounds(tx2, ty2)) continue;
                                    const std::uint64_t tk = (std::uint64_t(std::uint32_t(tx2)) << 32) | std::uint32_t(ty2);
                                    if (std::binary_search(destKeys.begin(), destKeys.end(), tk)) continue;
                                    const ParticleHandle occ2 = planetoid_.grid.at(tx2, ty2);
                                    if (!occ2) {
                                        if (planetoid_.grid.move(*bp, bh, tx2, ty2)) {
                                            bp->vx += float(sgnX) * 0.45f;
                                            bp->vy += float(sgnY) * 0.45f;
                                            planetoid_.grid.disturb(tx2, ty2, bp->owner);
                                            nudged = true;
                                            break;
                                        }
                                    } else if (auto* q2 = particles_.get(occ2); q2 && isFreeGas(*q2)) {
                                        if (swapParticles(bh, occ2)) {
                                            bp->vx += float(sgnX) * 0.45f;
                                            bp->vy += float(sgnY) * 0.45f;
                                            planetoid_.grid.disturb(bp->x(), bp->y(), bp->owner);
                                            nudged = true;
                                            break;
                                        }
                                    }
                                }
                                if (!nudged) { canSway = false; break; }
                            }
                        }
                        if (canSway) {
                            for (const auto& mv : mvs) {
                                auto* p = particles_.get(mv.h);
                                planetoid_.grid.remove(*p, mv.h);
                            }
                            for (const auto& mv : mvs) {
                                auto* p = particles_.get(mv.h);
                                const int nx = mv.ox + mv.dx, ny = mv.oy + mv.dy;
                                if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                                    if (auto* q = particles_.get(occ); q && isFreeGas(*q)) eraseAt(nx, ny);
                                }
                                p->place(nx, ny, -1, nullptr);
                                if (!planetoid_.grid.insert(*p, mv.h, rootOwner)) {
                                    p->place(mv.ox, mv.oy, -1, nullptr);
                                    planetoid_.grid.insert(*p, mv.h, rootOwner);
                                }
                                planetoid_.grid.disturb(p->x(), p->y(), p->owner);
                            }
                            for (std::size_t si = 1; si < nStr; ++si) {
                                org.waveOffsets[si] = static_cast<std::int8_t>(int(org.waveOffsets[si]) + segStep[si]);
                            }
                            org.balloonSwayOffset = int(org.waveOffsets[nStr - 1]);
                            ++visualRevision_;
                        }
                    }
                }
            }
            return;
        }
        if (org.balloonTethered) return;
    }

    // 3. Free-floating interplanetary flight (same soap-bubble seeking algo, with BTD speed by color!)
    //    Red(0)=0.52, Blue(1)=0.70, Green(2)=0.90, Yellow(3)=1.15 px/tick
    static constexpr float BtdSpeed[4] = {0.52f, 0.70f, 0.90f, 1.15f};
    const float maxSpd = BtdSpeed[org.colorVariant & 3U];
    const float spdScale = maxSpd / 0.68f;

    const auto pr = pressure_.sample(ibx, iby);
    org.balloonVx += pr.vx * 0.14f;
    org.balloonVy += pr.vy * 0.14f;

    bool foreignPlanet = false;
    const FieldSample g = gravityAt(bx, by);
    if (g.strength > 0.0f) {
        int o = field().owner(ibx, iby);
        if (o < 0 || o >= int(field().grids.size())) {
            float bestD2 = 1e18f;
            for (int gi = 0; gi < int(field().grids.size()); ++gi) {
                const auto& gg = field().grids[gi];
                const float dx = bx - float(gg.center.x), dy = by - float(gg.center.y);
                const float boxR = std::max(gg.inner(), float(gg.rail.range)) + 16.0f;
                if (std::max(std::abs(dx), std::abs(dy)) <= boxR) {
                    const float d2 = dx * dx + dy * dy;
                    if (d2 < bestD2) { bestD2 = d2; o = gi; }
                }
            }
        }
        const std::uint64_t currentBody = (o >= 0 && o < int(field().grids.size())) ? field().grids[o].body : 0ULL;
        foreignPlanet = (currentBody != 0ULL && currentBody != org.originBody);
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        const float gx = g.x / gm, gy = g.y / gm;
        const float sway = 0.014f * std::sin(float(org.age + int(org.id * 17U)) * 0.07f);
        if (foreignPlanet) {
            const auto& fg = field().grids[o];
            const float bodyVx = fg.velocity.x * 0.001f;
            const float bodyVy = fg.velocity.y * 0.001f;
            org.balloonVx += gx * 0.042f - gy * sway + (bodyVx - org.balloonVx) * 0.14f;
            org.balloonVy += gy * 0.042f + gx * sway + (bodyVy - org.balloonVy) * 0.14f;
        } else {
            org.balloonVx += -gx * 0.018f * spdScale + gy * sway;
            org.balloonVy += -gy * 0.018f * spdScale - gx * sway;
        }
        org.balloonVx *= 0.965f;
        org.balloonVy *= 0.965f;
    } else if (natural_) {
        org.balloonWander += float(int(rng_() % 21U) - 10) * 0.014f +
                             0.020f * std::sin(float(org.age) * 0.035f + float(org.id) * 2.1f);
        org.balloonVx += std::cos(org.balloonWander) * 0.009f * spdScale;
        org.balloonVy += std::sin(org.balloonWander) * 0.009f * spdScale;

        float bestScore = 0.0f, pullX = 0.0f, pullY = 0.0f;
        bool nearHomeOuter = false;
        for (const auto& gg : field().grids) {
            if (gg.body == 0ULL) continue;
            const Vec2 pos = gg.origin();
            const float dx = pos.x - bx, dy = pos.y - by;
            const float dist = std::max(16.0f, std::hypot(dx, dy));
            if (gg.body == org.originBody) {
                if (dist < gg.outer()) {
                    nearHomeOuter = true;
                    const float esc = 0.010f * (1.0f - dist / std::max(1.0f, gg.outer()));
                    org.balloonVx -= (dx / dist) * (0.006f + esc) * spdScale;
                    org.balloonVy -= (dy / dist) * (0.006f + esc) * spdScale;
                }
                continue;
            }
            // 0.39.4 Never target stars (deflect gently away if drifting near one!)
            if (isStarGravityGrid(gg)) {
                if (dist < gg.outer() * 0.75f) {
                    org.balloonVx -= (dx / dist) * 0.012f * spdScale;
                    org.balloonVy -= (dy / dist) * 0.012f * spdScale;
                }
                continue;
            }
            const float score = (gg.mass() + 1500.0f) / (dist * dist);
            if (score > bestScore) { bestScore = score; pullX = dx / dist; pullY = dy / dist; }
        }
        if (bestScore > 0.0f) {
            org.balloonVx += pullX * 0.009f * spdScale;
            org.balloonVy += pullY * 0.009f * spdScale;
        }
        if (!nearHomeOuter) {
            const Vec2 acc = debrisAcceleration(bx, by);
            org.balloonVx += acc.x * 0.16f;
            org.balloonVy += acc.y * 0.16f;
        }
        org.balloonVx *= 0.986f;
        org.balloonVy *= 0.986f;
        const float spd = std::hypot(org.balloonVx, org.balloonVy);
        if (spd > maxSpd) {
            org.balloonVx *= (maxSpd / spd);
            org.balloonVy *= (maxSpd / spd);
        }
    }

    org.balloonVx = std::clamp(org.balloonVx, -1.8f, 1.8f);
    org.balloonVy = std::clamp(org.balloonVy, -1.8f, 1.8f);
    org.balloonCarryX += org.balloonVx;
    org.balloonCarryY += org.balloonVy;
    const int stepX = std::clamp(int(org.balloonCarryX), -1, 1);
    const int stepY = std::clamp(int(org.balloonCarryY), -1, 1);
    if (stepX != 0 || stepY != 0) {
        if (tryShiftBalloon(org, stepX, stepY)) {
            org.balloonCarryX -= float(stepX);
            org.balloonCarryY -= float(stepY);
            org.balloonBobOffset = 0;
        } else {
            bool slid = false;
            if (stepX != 0 && tryShiftBalloon(org, stepX, 0)) {
                org.balloonCarryX -= float(stepX); org.balloonVy *= 0.45f; slid = true;
            } else if (stepY != 0 && tryShiftBalloon(org, 0, stepY)) {
                org.balloonCarryY -= float(stepY); org.balloonVx *= 0.45f; slid = true;
            }
            if (slid) {
                org.balloonBobOffset = 0;
            } else {
                if (foreignPlanet || std::hypot(org.balloonVx, org.balloonVy) > 0.75f || ++org.balloonBobOffset >= 4) {
                    // Impact on a foreign planetoid, hard collision, or wedged against solid matter pops a BTD layer!
                    org.balloonBobOffset = 0;
                    popBalloonLayer(org);
                } else {
                    org.balloonVx = -org.balloonVx * 0.45f;
                    org.balloonVy = -org.balloonVy * 0.45f;
                }
            }
        }
    }
}


} // namespace sim
