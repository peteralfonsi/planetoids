#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_set>

namespace sim {

bool Simulation::reproduceOrganismStep(Organism& org, float flareAimX, float flareAimY, bool hasFlareAim) {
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

    // 0.29.2 Glitter mutagenesis: roll mutationChance (0..50%, Balloons excluded) to emit a closely-related mutant seed!
    Material emitSeedMat = spec.seedMaterial;
    SpeciesId mutatedToSp = SpeciesId::None;
    if (org.species != SpeciesId::Balloon && org.mutationChance > 0 && int(rng_() % 100U) < int(org.mutationChance)) {
        const auto neigh = mutationNeighbors(org.species);
        if (!neigh.empty()) {
            const SpeciesId pickSp = neigh[rng_() % neigh.size()];
            const Material mSeed = speciesSpec(pickSp).seedMaterial;
            if (mSeed != Material{}) {
                emitSeedMat = mSeed;
                mutatedToSp = pickSp;
            }
        }
    }

    // 0.39.0 Flare Coral: rare dramatic solar-flare jet of Plasma + Helium + Coral Fragments
    // (+ 25% chance of a rare heavy element), launched at high escape velocity to clear the star's gravity!
    if (org.species == SpeciesId::FlareCoral) {
        const auto* tipP = particles_.get(org.body.back());
        if (!tipP) return false;
        const int bx = tipP->x(), by = tipP->y();
        const float starTemp = std::max(2500.0f, tipP->temperature);
        const float normalAng = std::atan2(uy, ux);
        float baseAng = normalAng;
        if (hasFlareAim) {
            float dAng = std::atan2(flareAimY, flareAimX) - normalAng;
            while (dAng >  std::numbers::pi_v<float>) dAng -= 2.0f * std::numbers::pi_v<float>;
            while (dAng < -std::numbers::pi_v<float>) dAng += 2.0f * std::numbers::pi_v<float>;
            baseAng = normalAng + std::clamp(dAng, -0.96f, 0.96f); // clamp within +-55 deg of outward normal
        }
        const std::uint64_t fromB = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(bx, by);

        auto launchJetParticle = [&](Material mat, float spd, float tempC, float spreadRad, bool isSeed) {
            const float ang = baseAng + (float(int(rng_() % 201U) - 100) * 0.01f) * spreadRad;
            const float jx = std::cos(ang), jy = std::sin(ang);
            for (int step = 2; step <= 8; ++step) {
                const int sx = bx + int(std::lround(jx * float(step)));
                const int sy = by + int(std::lround(jy * float(step)));
                if (!planetoid_.grid.inBounds(sx, sy) || planetoid_.grid.at(sx, sy) != 0) continue;
                if (spawn(mat, sx, sy)) {
                    const ParticleHandle sh = planetoid_.grid.at(sx, sy);
                    if (auto* sp = particles_.get(sh)) {
                        sp->body = 0;
                        sp->temperature = std::min(MaxTemperature, tempC);
                        sp->vx = jx * spd;
                        sp->vy = jy * spd;
                        planetoid_.grid.markThermalDirty(sx, sy, sp->owner);
                        scheduleUnfused(sh, *sp);
                        if (isSeed && fromB != 0) seedOrigins_[sh] = {fromB, tickCount_, 0, 0};
                    }
                    return true;
                }
            }
            return false;
        };

        // Violent outward solar-flare jet: 7-11 Plasma + 5-8 Helium + 1-2 Coral Fragments + 25% rare heavy element!
        // Launched well past escape velocity so the prominence & seeds clear the star's gravity well cleanly!
        const int nPlasma = 7 + int(rng_() % 5U);
        const int nHelium = 5 + int(rng_() % 4U);
        const int nSeeds  = hasFlareAim ? int(rng_() % 2U) : (1 + int(rng_() % 2U));
        for (int i = 0; i < nPlasma; ++i)
            launchJetParticle(Material::Plasma, 18.0f + float(rng_() % 60U) * 0.10f, std::max(7500.0f, starTemp * 1.4f), 0.22f, false);
        for (int i = 0; i < nHelium; ++i)
            launchJetParticle(Material::Helium, 15.0f + float(rng_() % 50U) * 0.10f, std::max(4000.0f, starTemp), 0.28f, false);
        for (int i = 0; i < nSeeds; ++i)
            launchJetParticle(emitSeedMat, 14.5f + float(rng_() % 35U) * 0.10f, starTemp, 0.20f, true);
        if ((rng_() % 100U) < 25U) {
            constexpr Material rares[] = {
                Material::Gold, Material::Platinum, Material::Gallium,
                Material::Lead, Material::Iridium, Material::Phosphor
            };
            const Material rm = rares[rng_() % std::size(rares)];
            launchJetParticle(rm, 13.5f + float(rng_() % 30U) * 0.10f, std::min(2400.0f, starTemp), 0.18f, false);
        }

        // 0.39.6 Direct flare-cone scorch: vaporize up to 3 Astrophage caught in the blazing plasma jet!
        if (!animals_.empty()) {
            const float jx = std::cos(baseAng), jy = std::sin(baseAng);
            int scorched = 0;
            for (auto& an : animals_) {
                if (scorched >= 3) break;
                if (!an.alive || an.species != SpeciesId::Astrophage) continue;
                float ax = 0.0f, ay = 0.0f;
                animalWorldPos(an, ax, ay);
                const float dx = ax - (float(bx) + 0.5f), dy = ay - (float(by) + 0.5f);
                const float d2 = dx * dx + dy * dy;
                if (d2 > 54.0f * 54.0f) continue;
                const float d = std::max(1.0f, std::sqrt(d2));
                if ((dx * jx + dy * jy) / d >= 0.84f) { // within ~32 deg cone of the plasma jet
                    killAnimal(an, "Vaporized by Flare Coral");
                    ++scorched;
                }
            }
        }

        if (explosiveFlashes_.size() < 320) {
            explosiveFlashes_.push_back({float(bx) + 0.5f, float(by) + 0.5f, 0, 18, 28.0f, 2, 330}); // blazing pink-gold flare!
        }
        ++visualRevision_;
        return true;
    }

    // Special Pitcher-Pod behavior: violently launch a Soap bubble into space packed with
    // its own PodSeed (or mutated seed!) + ~55% chance of 1-2 hitchhiking seeds/spores from nearby species!
    // Preferentially consumes 1 nearby Soap pixel (radius 26 px) before falling back to Water/Brine;
    // grants 3 bubble-launch charges, or falls back to a local seed puff when completely dry.
    if (org.species == SpeciesId::PitcherPod) {
        if (org.excreteCredits <= 0) {
            ParticleHandle soapH = 0, waterH = 0;
            int soapX = 0, soapY = 0, bestSoapD2 = 26 * 26 + 1;
            int waterX = 0, waterY = 0, bestWaterD2 = 26 * 26 + 1;
            for (int dy = -26; dy <= 26; dy += 2) {
                for (int dx = -26; dx <= 26; dx += 2) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > 26 * 26) continue;
                    const int wx = rootP->x() + dx, wy = rootP->y() + dy;
                    if (!planetoid_.grid.inBounds(wx, wy)) continue;
                    const ParticleHandle wh = planetoid_.grid.at(wx, wy);
                    if (!wh) continue;
                    const auto* wq = particles_.get(wh);
                    if (!wq || wq->lifeId != 0 || wq->solidGroup != 0 || wq->membraneId != 0) continue;
                    if (wq->material == Material::Soap && d2 < bestSoapD2) {
                        bestSoapD2 = d2;
                        soapH = wh;
                        soapX = wx;
                        soapY = wy;
                    } else if ((wq->material == Material::Water || wq->material == Material::Brine) &&
                               d2 < bestWaterD2) {
                        bestWaterD2 = d2;
                        waterH = wh;
                        waterX = wx;
                        waterY = wy;
                    }
                }
            }
            const bool consumed = soapH ? eraseAt(soapX, soapY) : (waterH && eraseAt(waterX, waterY));
            if (consumed) {
                org.excreteCredits = 3; // 1 Soap (preferred) or Water/Brine droplet fuels 3 bio-bubble launches!
            }
        }
        if (org.excreteCredits > 0) {
            const auto* tipP = particles_.get(org.body.back());
            const int bx0 = tipP ? tipP->x() : rootP->x();
            const int by0 = tipP ? tipP->y() : rootP->y();
            const int launchX = bx0 + int(std::lround(ux * 7.5f));
            const int launchY = by0 + int(std::lround(uy * 7.5f));
            const std::uint64_t parentBody = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(rootP->x(), rootP->y());
            std::vector<Material> cargo;
            cargo.push_back(emitSeedMat);
            if (mutatedToSp != SpeciesId::None) {
                recordEvolutionEvent(EvolutionEventKind::Mutation, bx0, by0, org.species, mutatedToSp, false);
            }
            // 0.37.3 ~2/3 (67%) cross-pollination hitchhiker chance: pack 1-2 seeds from nearby living organisms!
            if ((rng_() % 100U) < 67U) {
                std::vector<Material> nearbySeeds;
                for (const auto& other : organisms_) {
                    if (!other.alive || other.id == org.id || other.species == SpeciesId::PitcherPod || other.body.empty()) continue;
                    const auto* orp = particles_.get(other.body[0]);
                    if (!orp) continue;
                    const int ddx = orp->x() - rootP->x(), ddy = orp->y() - rootP->y();
                    if (ddx * ddx + ddy * ddy <= 36 * 36) {
                        const Material sm = speciesSpec(other.species).seedMaterial;
                        if (sm != Material{}) nearbySeeds.push_back(sm);
                    }
                }
                if (!nearbySeeds.empty()) {
                    cargo.push_back(nearbySeeds[rng_() % nearbySeeds.size()]);
                    if (nearbySeeds.size() >= 2 && (rng_() % 2U) == 0U) {
                        cargo.push_back(nearbySeeds[rng_() % nearbySeeds.size()]);
                    }
                }
            }
            const float spread = (float(int(rng_() % 121U) - 60) / 100.0f) * 0.55f;
            float vx = ux + tx * spread;
            float vy = uy + ty * spread;
            const float vm = std::max(1e-4f, std::hypot(vx, vy));
            vx = (vx / vm) * 1.15f;
            vy = (vy / vm) * 1.15f;
            if (launchBioBubble(launchX, launchY, vx, vy, parentBody, cargo, rootP->temperature)) {
                --org.excreteCredits;
                pressure_.addPressure(bx0, by0, spec.puffPressure);
                pressure_.addVelocity(bx0, by0, vx * 4.0f, vy * 4.0f);
                return true;
            }
        }
        // Fallback to normal seed puff if dry, bubble cap reached, or obstructed
    }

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

    // Subterranean implantation for CoreEater (and Burrower fallback when surrounded by packed rock):
    // CoreEaters live embedded deep inside solid rock/metal cores with zero open air/gas neighbors,
    // so they implant a CoreSpore directly into an adjacent unfused waste/rock pixel (preferring Rust/Sandstone).
    if (org.species == SpeciesId::CoreEater) {
        const int cx = rootP->x(), cy = rootP->y();
        int nearbySpores = 0, nearbyEaters = 0;
        for (int dy = -8; dy <= 8; ++dy) {
            for (int dx = -8; dx <= 8; ++dx) {
                if (dx * dx + dy * dy > 64) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny))) {
                    if (q->material == spec.seedMaterial) ++nearbySpores;
                    else if (q->lifeId != 0 && static_cast<SpeciesId>(q->lifeSpecies) == SpeciesId::CoreEater) ++nearbyEaters;
                }
            }
        }
        if (nearbySpores >= 3 || nearbyEaters >= 5) return false;
        std::vector<ParticleHandle> preferredWaste;
        std::vector<ParticleHandle> fallbackRock;
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                const auto* q = nh ? particles_.get(nh) : nullptr;
                if (!q || q->lifeId != 0 || q->solidGroup != 0 || q->membraneId != 0) continue;
                if (q->material == Material::Rust || q->material == Material::Sandstone || q->material == Material::Soil)
                    preferredWaste.push_back(nh);
                else if (isTreeGround(q->material))
                    fallbackRock.push_back(nh);
            }
        }
        auto& pool = !preferredWaste.empty() ? preferredWaste : fallbackRock;
        if (pool.empty()) return false;
        const ParticleHandle th = pool[rng_() % pool.size()];
        auto* tp = particles_.get(th);
        if (!tp) return false;
        const int sx = tp->x(), sy = tp->y();
        tp->material = emitSeedMat;
        tp->mass = defaultParticleMass(emitSeedMat);
        tp->aux0 = tp->aux1 = 0;
        tp->pendingReaction = RxNone;
        tp->countdown = -1;
        planetoid_.grid.layer(tp->owner).replace(tp->local.x, tp->local.y, th, emitSeedMat);
        planetoid_.grid.disturb(sx, sy, tp->owner);
        const std::uint64_t parentBody = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(cx, cy);
        int mutEvIdx = -1;
        if (mutatedToSp != SpeciesId::None) {
            mutEvIdx = recordEvolutionEvent(EvolutionEventKind::Mutation, sx, sy, org.species, mutatedToSp, false);
        }
        if (parentBody != 0 || mutEvIdx >= 0) seedOrigins_[th] = {parentBody, tickCount_, 0, 0, mutEvIdx};
        ++visualRevision_;
        return true;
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
    if (launchers.empty()) {
        // Subterranean Burrower fallback: when tunneling through packed soil/rock with no open cave
        // neighbor, implant a BurrowerEgg directly into an adjacent unfused soil/rock pixel!
        if (org.species == SpeciesId::Burrower) {
            const auto* tp0 = particles_.get(org.body.back());
            if (!tp0) return false;
            const int tx0 = tp0->x(), ty0 = tp0->y();
            // 0.36.2 Living-Burrower crowding cap: prevent exponential population explosions on Eden!
            const std::uint64_t hereBody = exclusiveBodyAt(tx0, ty0);
            int worldBurrowers = 0, nearBurrowers = 0;
            for (const auto& o : organisms_) {
                if (!o.alive || o.species != SpeciesId::Burrower || o.body.empty()) continue;
                const auto* op = particles_.get(o.body[0]);
                if (!op) continue;
                const int ddx = op->x() - tx0, ddy = op->y() - ty0;
                if (ddx * ddx + ddy * ddy <= 18 * 18) ++nearBurrowers;
                if (hereBody != 0 ? (exclusiveBodyAt(op->x(), op->y()) == hereBody)
                                  : (ddx * ddx + ddy * ddy <= 80 * 80)) {
                    ++worldBurrowers;
                }
            }
            if (nearBurrowers >= 2 || worldBurrowers >= 10) return false;
            int nearbyEggs = 0;
            for (int dy = -6; dy <= 6; ++dy) {
                for (int dx = -6; dx <= 6; ++dx) {
                    if (dx * dx + dy * dy > 36) continue;
                    const int nx = tx0 + dx, ny = ty0 + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->material == spec.seedMaterial) {
                        if (++nearbyEggs >= 3) return false;
                    }
                }
            }
            std::vector<ParticleHandle> cands;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = tx0 + dx, ny = ty0 + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                    const auto* q = nh ? particles_.get(nh) : nullptr;
                    if (q && q->lifeId == 0 && q->solidGroup == 0 && q->membraneId == 0 && isTreeGround(q->material))
                        cands.push_back(nh);
                }
            }
            if (cands.empty()) return false;
            const ParticleHandle th = cands[rng_() % cands.size()];
            auto* tp = particles_.get(th);
            if (!tp) return false;
            const int sx = tp->x(), sy = tp->y();
            tp->material = emitSeedMat;
            tp->mass = defaultParticleMass(emitSeedMat);
            tp->aux0 = tp->aux1 = 0;
            tp->pendingReaction = RxNone;
            tp->countdown = -1;
            planetoid_.grid.layer(tp->owner).replace(tp->local.x, tp->local.y, th, emitSeedMat);
            planetoid_.grid.disturb(sx, sy, tp->owner);
            const std::uint64_t parentBody = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(rootP->x(), rootP->y());
            int mutEvIdx = -1;
            if (mutatedToSp != SpeciesId::None) {
                mutEvIdx = recordEvolutionEvent(EvolutionEventKind::Mutation, sx, sy, org.species, mutatedToSp, false);
            }
            if (parentBody != 0 || mutEvIdx >= 0) seedOrigins_[th] = {parentBody, tickCount_, 0, 0, mutEvIdx};
            ++visualRevision_;
            return true;
        }
        return false;
    }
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
        else displaceFreeGasAt(sx, sy, emitSeedMat);
        if (planetoid_.grid.at(sx, sy)) return false;
    }
    if (!spawn(emitSeedMat, sx, sy)) return false;
    const ParticleHandle sh = planetoid_.grid.at(sx, sy);
    auto* sp = particles_.get(sh);
    if (!sp) return false;
    const std::uint64_t parentBody = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(rootP->x(), rootP->y());
    int mutEvIdx = -1;
    if (mutatedToSp != SpeciesId::None) {
        mutEvIdx = recordEvolutionEvent(EvolutionEventKind::Mutation, sx, sy, org.species, mutatedToSp, false);
    }
    if (parentBody != 0 || mutEvIdx >= 0) seedOrigins_[sh] = {parentBody, tickCount_, 0, 0, mutEvIdx};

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


void Simulation::checkSeedArrivals() {
    // 0.37.4 Precompute present (body << 8 | species) set once so arrival check is O(1) instead of O(organisms)!
    std::unordered_set<std::uint64_t> presentBodySpecies;
    presentBodySpecies.reserve(organisms_.size());
    for (const auto& existing : organisms_) {
        if (!existing.alive || existing.body.empty()) continue;
        if (const auto* erp = particles_.get(existing.body[0])) {
            const std::uint64_t b = exclusiveBodyAt(erp->x(), erp->y());
            if (b != 0ULL) presentBodySpecies.insert((b << 8) | static_cast<std::uint64_t>(existing.species));
        }
    }
    for (auto it = seedOrigins_.begin(); it != seedOrigins_.end(); ) {
        const auto* p = particles_.get(it->first);
        if (!p || !p->alive || p->lifeId != 0 || !isSeedMaterial(p->material)) {
            it = seedOrigins_.erase(it);
            continue;
        }
        auto& info = it->second;
        if (info.originBody != 0) {
            const std::uint64_t curBody = exclusiveBodyAt(p->x(), p->y());
            if (curBody == 0) {
                // Seed left its previous landing body (e.g. blasted back into space) -> allow tracking a new landing!
                info.arrivedBody = 0;
            } else if (info.arrivedBody == 0 && curBody != info.originBody) {
                const std::uint64_t toBody = curBody;
                info.arrivedBody = toBody;
                info.arriveTick = tickCount_;
                const SpeciesId sp = seedTargetSpecies(p->material);
                if (sp != SpeciesId::None) {
                    const bool alreadyPresent =
                        presentBodySpecies.count((toBody << 8) | static_cast<std::uint64_t>(sp)) > 0;
                    bool pendingExists = false;
                    for (const auto& ev : migrations_) {
                        if (!ev.germinated() && !ev.extinct() && ev.fromBody == info.originBody && ev.toBody == toBody && ev.species == sp) {
                            pendingExists = true;
                            break;
                        }
                    }
                    if (!alreadyPresent && !pendingExists) {
                        migrations_.push_back(MigrationEvent{info.originBody, toBody, sp, info.releaseTick, tickCount_, 0, 0, 0, {}});
                    }
                }
            }
        }
        ++it;
    }
}


} // namespace sim
