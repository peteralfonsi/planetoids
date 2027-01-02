#include "Simulation.hpp"

#include <algorithm>
#include <cmath>

namespace sim {

void Simulation::stepYeastMetabolism(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    const int maxH = spec.metabolism.maxHungerTicks;
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true, "Starvation");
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
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
            ++visualRevision_;
        }
    } else if (org.sugarFuel >= 6) {
        // Anaerobic fermentation (no O2 nearby): 6 sugar -> CO2 + 50% Ethanol (cut 50% in 0.33.2)!
        org.sugarFuel -= 6;
        ++org.anaerobicCount;
        org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + 420);
        // Spawn 1 CO2 and (50% of the time) 1 Ethanol; if a nearby Ethanol pool (>=4 px within 10 px)
        // exists, deposit Ethanol directly into that pool (~75%) so it pools cleanly!
        bool spawnedCO2 = false;
        bool spawnedEth = ((rng_() & 1U) != 0U); // 50% reduction in Yeast Ethanol output
        if (!spawnedEth && (rng_() % 100U) < 75U) {
            int poolPx = 0, candX = -1, candY = -1;
            for (int dy = -10; dy <= 10; ++dy) {
                for (int dx = -10; dx <= 10; ++dx) {
                    if (dx * dx + dy * dy > 100) continue;
                    const int nx = px + dx, ny = py + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                    if (q && q->material == Material::Ethanol) {
                        ++poolPx;
                        if (candX < 0) {
                            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                                const int ex = nx + d.x, ey = ny + d.y;
                                if (planetoid_.grid.inBounds(ex, ey) && !planetoid_.grid.at(ex, ey)) {
                                    candX = ex; candY = ey; break;
                                }
                            }
                        }
                    }
                }
            }
            if (poolPx >= 4 && candX >= 0 && spawn(Material::Ethanol, candX, candY)) {
                spawnedEth = true;
            }
        }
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
        killOrganism(org, true, "Starvation");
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
            addLocalBioHeat(px, py, 3, 18.0f, -80.0f, 46.0f);
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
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
                addLocalBioHeat(px, py, 3, 24.0f, 0.0f, 210.0f);
                org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
            }
        }
    } else if (org.species == SpeciesId::Serpentinizer) {
        // Olivine/Basalt + Water/Brine -> porous Clay/Sandstone + buoyant upward H2 plume + Heat!
        const ParticleHandle hRock = findMat(Material::Olivine, Material::Basalt, 4);
        const ParticleHandle hWat  = hRock ? findMat(Material::Water, Material::Brine, 8) : 0;
        if (hRock && hWat) {
            replaceMat(hRock, (rng_() % 100U < 55U) ? Material::Clay : Material::Sandstone);
            const auto* wp = particles_.get(hWat);
            const int wx0 = wp ? wp->x() : px, wy0 = wp ? wp->y() : py;
            if (rng_() % 100U < 70U) {
                // Trace radially upward (against gravity) up to 10 px so H2 escapes rock shelves and
                // visibly bubbles up through the ocean to feed surface Methanogens!
                float ux = 0.0f, uy = -1.0f;
                const FieldSample g = gravityAt(float(wx0) + 0.5f, float(wy0) + 0.5f);
                if (g.strength > 0.0f) {
                    const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                    ux = -g.x / gm; uy = -g.y / gm;
                }
                int emitX = wx0, emitY = wy0;
                for (int step = 1; step <= 10; ++step) {
                    const int cx = wx0 + int(std::lround(ux * float(step)));
                    const int cy = wy0 + int(std::lround(uy * float(step)));
                    if (!planetoid_.grid.inBounds(cx, cy)) break;
                    const ParticleHandle ch = planetoid_.grid.at(cx, cy);
                    if (!ch) { emitX = cx; emitY = cy; break; }
                    if (const auto* cq = particles_.get(ch);
                        cq && cq->lifeId == 0 && cq->membraneId == 0 &&
                        (cq->material == Material::Water || cq->material == Material::Brine || isFreeGas(*cq))) {
                        emitX = cx; emitY = cy;
                    }
                }
                if (emitX == wx0 && emitY == wy0) {
                    replaceMat(hWat, Material::Hydrogen);
                } else {
                    eraseAt(wx0, wy0);
                    if (const ParticleHandle eh = planetoid_.grid.at(emitX, emitY)) {
                        if (auto* ep = particles_.get(eh); ep && ep->lifeId == 0 && ep->membraneId == 0) {
                            if (ep->material == Material::Water || ep->material == Material::Brine) {
                                planetoid_.grid.move(*ep, eh, wx0, wy0);
                            } else if (isFreeGas(*ep)) {
                                displaceFreeGasAt(emitX, emitY, Material::Hydrogen);
                            }
                        }
                    }
                    if (!planetoid_.grid.at(emitX, emitY)) spawn(Material::Hydrogen, emitX, emitY);
                }
                pressure_.addVelocity(emitX, emitY, ux * 2.5f, uy * 2.5f);
            } else {
                eraseAt(wx0, wy0);
            }
            addLocalBioHeat(px, py, 3, 14.0f, 0.0f, 138.0f);
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::Carbonate) {
        // CO2 + Basalt/Olivine -> Sandstone + Cooling!
        const ParticleHandle hCO2  = findMat(Material::CO2, {}, 14);
        const ParticleHandle hRock = hCO2 ? findMat(Material::Basalt, Material::Olivine, 4) : 0;
        if (hCO2 && hRock) {
            if (const auto* cp = particles_.get(hCO2)) eraseAt(cp->x(), cp->y());
            replaceMat(hRock, Material::Sandstone);
            addLocalBioHeat(px, py, 3, -18.0f, -10.0f, 220.0f);
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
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
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::Plastivore) {
        // Phototrophic Plastic/Soap digestion: Plastic or Soap + absorbed photon energy (IR+ >= 0.25)
        // -> Soil + random O2 / CO2 / Methane!
        constexpr float MinPhotonCost = 0.25f;
        if (org.photonEnergyBank >= MinPhotonCost) {
            const ParticleHandle hPlast = findMat(Material::Plastic, Material::Soap, 6);
            if (hPlast) {
                org.photonEnergyBank = std::max(0.0f, org.photonEnergyBank - MinPhotonCost);
                replaceMat(hPlast, Material::Soil);
                // Emit 1 random gas pixel (O2, CO2, or Methane) into a nearby open cell!
                const unsigned r3 = rng_() % 3U;
                const Material outGas = (r3 == 0U) ? Material::Oxygen
                                      : ((r3 == 1U) ? Material::CO2 : Material::Methane);
                for (int r = 1; r <= 3; ++r) {
                    bool placed = false;
                    for (int dy = -r; dy <= r && !placed; ++dy) {
                        for (int dx = -r; dx <= r && !placed; ++dx) {
                            if (std::abs(dx) != r && std::abs(dy) != r) continue;
                            const int nx = px + dx, ny = py + dy;
                            if (!planetoid_.grid.inBounds(nx, ny) || planetoid_.grid.at(nx, ny)) continue;
                            if (spawn(outGas, nx, ny)) {
                                setTemperature(nx, ny, p->temperature);
                                placed = true;
                            }
                        }
                    }
                    if (placed) break;
                }
                org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
            }
        }
    }
}

void Simulation::stepRainbowFlowerMetabolism(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    const int maxH = spec.metabolism.maxHungerTicks;
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true, "Starvation");
        return;
    }
    // Slow consumption check (every 32 ticks, ~35% chance when unfed or hungry enough to benefit).
    if (org.hasFed && org.hungerTimer >= maxH - 360) return;
    if (((org.age + int(org.id)) % 32) != 0) return;
    if ((rng_() % 100U) >= 35U) return;

    const auto* root = particles_.get(org.body[0]);
    const auto* tip  = particles_.get(org.body.back());
    if (!root) return;
    const int rx = root->x(), ry = root->y();
    const int tx = tip ? tip->x() : rx, ty = tip ? tip->y() : ry;

    auto findTrace = [&](int cx, int cy, int maxR, auto pred) -> ParticleHandle {
        // Exact scan for r = 1..4, then stride-2 rings up to maxR for fast wide-radius foraging!
        for (int r = 1; r <= maxR; r += (r < 4 ? 1 : (r < 20 ? 2 : 3))) {
            const int r2 = r * r;
            const int prevR = (r <= 4) ? (r - 1) : ((r <= 20) ? (r - 2) : (r - 3));
            const int prev2 = prevR > 0 ? prevR * prevR : 0;
            const int stride = (r <= 6) ? 1 : ((r <= 20) ? 2 : 3);
            for (int dy = -r; dy <= r; dy += stride) {
                for (int dx = -r; dx <= r; dx += stride) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > r2 || d2 <= prev2 || (dx == 0 && dy == 0)) continue;
                    const int nx = cx + dx, ny = cy + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                    if (!nh) continue;
                    const auto* q = particles_.get(nh);
                    if (q && q->lifeId == 0 && q->membraneId == 0 && q->solidGroup == 0 && pred(*q))
                        return nh;
                }
            }
        }
        return 0;
    };

    auto spawnNearTip = [&](Material outMat, float setT = -999.0f) {
        for (int r = 1; r <= 3; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int nx = tx + dx, ny = ty + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (planetoid_.grid.at(nx, ny)) {
                        const auto* oq = particles_.get(planetoid_.grid.at(nx, ny));
                        if (!oq || !isFreeGas(*oq)) continue;
                        if (isGas(outMat)) continue;
                        displaceFreeGasAt(nx, ny, outMat);
                        if (planetoid_.grid.at(nx, ny)) continue;
                    }
                    if (spawn(outMat, nx, ny)) {
                        if (setT > -500.0f) setTemperature(nx, ny, setT);
                        return;
                    }
                }
            }
        }
    };

    auto replaceParticle = [&](ParticleHandle h, Material nextMat) {
        if (auto* q = particles_.get(h)) {
            q->material = nextMat;
            q->mass = defaultParticleMass(nextMat);
            planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, h, nextMat);
            planetoid_.grid.disturb(q->x(), q->y(), q->owner);
            ++visualRevision_;
        }
    };

    const bool rare = (rng_() % 10U) == 0U; // ~10% whimsical bonus byproduct!
    constexpr float FlowerLightCost = 0.02f;
    auto softLightGate = [&]() -> bool {
        if (!settings_.radiationEnabled || org.photonEnergyBank >= FlowerLightCost) {
            if (settings_.radiationEnabled) {
                org.photonEnergyBank = std::max(0.0f, org.photonEnergyBank - FlowerLightCost);
            }
            return true;
        }
        // Soft gate: still survives slowly in darkness (~30% baseline rate), thrives in IR/starlight!
        return (rng_() % 100U) < 30U;
    };

    if (org.species == SpeciesId::RedFlower) {
        // Consumes surface/soil Rust (radius 20 around root — upwelled from Core-Eaters!)
        // Soft IR/light gate -> Iron (60%, in-place at surface!) + Oxygen, 10% rare Thermite!
        if (!softLightGate()) return;
        const ParticleHandle h = findTrace(rx, ry, 20, [](const Particle& q) { return q.material == Material::Rust; });
        if (h) {
            if (rare) {
                replaceParticle(h, Material::Thermite);
            } else if ((rng_() % 100U) < 60U) {
                replaceParticle(h, Material::Iron);
                spawnNearTip(Material::Oxygen);
            } else {
                if (const auto* qp = particles_.get(h)) eraseAt(qp->x(), qp->y());
                spawnNearTip(Material::Oxygen);
            }
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::OrangeFlower) {
        // Hydrocarbon sink: consumes Methane + O2 (tip) OR Oil + O2 (root) -> CO2 + Water, 10% rare Glue!
        const ParticleHandle ch4 = findTrace(tx, ty, 24, [](const Particle& q) {
            return q.material == Material::Methane;
        });
        const ParticleHandle fuel = ch4 ? ch4 : findTrace(rx, ry, 24, [](const Particle& q) {
            return q.material == Material::Oil;
        });
        const ParticleHandle o2 = fuel ? findTrace(tx, ty, 24, [](const Particle& q) {
            return q.material == Material::Oxygen;
        }) : 0;
        if (fuel && o2) {
            if (rare) {
                if (const auto* oq = particles_.get(o2)) eraseAt(oq->x(), oq->y());
                replaceParticle(fuel, Material::Glue);
            } else {
                replaceParticle(fuel, Material::CO2);
                replaceParticle(o2, Material::Water);
            }
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::YellowFlower) {
        // 0.37.3 Acid-to-Sulfur producer (closes loop with Thermophile!):
        // Consumes SulfuricAcid or GaseousAcid (radius 26, soft IR gate) -> Sulfur + Oxygen + buoyant Phosphor (+ rare Gold)!
        if (!softLightGate()) return;
        const ParticleHandle h = findTrace(rx, ry, 26, [](const Particle& q) {
            return q.material == Material::SulfuricAcid || q.material == Material::GaseousAcid;
        });
        if (h) {
            if (rare) {
                replaceParticle(h, Material::Gold);
            } else {
                const unsigned roll = rng_() % 100U;
                if (roll < 65U) {
                    replaceParticle(h, Material::Sulfur);
                    spawnNearTip(Material::Oxygen);
                    if ((rng_() % 100U) < 35U) spawnNearTip(Material::Phosphor);
                } else {
                    if (const auto* qp = particles_.get(h)) eraseAt(qp->x(), qp->y());
                    spawnNearTip(Material::Phosphor);
                }
            }
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::GreenFlower) {
        // Helper: deposit rare Soap directly into a nearby existing Soap pool (>= 4 px within 10 px)
        // when one exists, so Soap accumulates cleanly in basins instead of speckling the surface.
        auto emitSoapOrPool = [&](ParticleHandle srcH) {
            if ((rng_() % 4U) != 0U) {
                int poolCnt = 0;
                int poolX = 0, poolY = 0;
                for (int dy = -10; dy <= 10; ++dy) {
                    for (int dx = -10; dx <= 10; ++dx) {
                        if (dx * dx + dy * dy > 100) continue;
                        const int nx = rx + dx, ny = ry + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                            q && q->lifeId == 0 && q->material == Material::Soap) {
                            ++poolCnt;
                            poolX = nx; poolY = ny;
                        }
                    }
                }
                if (poolCnt >= 4) {
                    constexpr Cell dirs[4] = {{0,-1},{1,0},{-1,0},{0,1}};
                    for (Cell d : dirs) {
                        const int txp = poolX + d.x, typ = poolY + d.y;
                        if (!planetoid_.grid.inBounds(txp, typ)) continue;
                        const ParticleHandle occ = planetoid_.grid.at(txp, typ);
                        if (occ) {
                            const auto* oq = particles_.get(occ);
                            if (!oq || !isFreeGas(*oq)) continue;
                            displaceFreeGasAt(txp, typ, Material::Soap);
                            if (planetoid_.grid.at(txp, typ)) continue;
                        }
                        if (const auto* qp = particles_.get(srcH)) {
                            const float t = qp->temperature;
                            eraseAt(qp->x(), qp->y());
                            if (spawn(Material::Soap, txp, typ)) {
                                if (auto* np = particles_.get(planetoid_.grid.at(txp, typ))) {
                                    np->temperature = t;
                                }
                                return;
                            }
                        }
                        break;
                    }
                }
            }
            replaceParticle(srcH, Material::Soap);
        };
        // Exothermic chemical detox: Chlorine/LiquidChlorine -> O2 + Salt, SulfuricAcid -> Water + Salt (+ rare Soap).
        const ParticleHandle hChem = findTrace(tx, ty, 28, [](const Particle& q) {
            return q.material == Material::Chlorine || q.material == Material::LiquidChlorine ||
                   q.material == Material::SulfuricAcid;
        });
        if (hChem) {
            const auto* qp = particles_.get(hChem);
            const bool isAcid = qp && (qp->material == Material::SulfuricAcid);
            if (rare) {
                emitSoapOrPool(hChem);
            } else {
                replaceParticle(hChem, isAcid ? Material::Water : Material::Oxygen);
                if ((rng_() % 100U) < 60U) spawnNearTip(Material::Salt); // Visible falling salt snow!
            }
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        } else {
            // Endothermic solar desalination: Brine + absorbed Light -> Water + Salt!
            // Requires photonEnergyBank so Salt+Water->Brine can never create a dark perpetual-motion loop!
            constexpr float BrineLightCost = 0.14f;
            if (!settings_.radiationEnabled || org.photonEnergyBank >= BrineLightCost) {
                const ParticleHandle hBrine = findTrace(tx, ty, 28, [](const Particle& q) {
                    return q.material == Material::Brine;
                });
                if (hBrine) {
                    if (settings_.radiationEnabled) {
                        org.photonEnergyBank = std::max(0.0f, org.photonEnergyBank - BrineLightCost);
                    }
                    if (rare) {
                        emitSoapOrPool(hBrine);
                    } else {
                        replaceParticle(hBrine, Material::Water);
                        if ((rng_() % 100U) < 60U) spawnNearTip(Material::Salt);
                    }
                    org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + 500);
                }
            }
        }
    } else if (org.species == SpeciesId::BlueFlower) {
        // Consumes Ethanol / GaseousEthanol (radius 20 around root) -> Oxygen + Water, 10% rare Gallium!
        const ParticleHandle h = findTrace(rx, ry, 20, [](const Particle& q) {
            return q.material == Material::Ethanol || q.material == Material::GaseousEthanol;
        });
        if (h) {
            if (rare) {
                replaceParticle(h, Material::Gallium);
            } else {
                replaceParticle(h, ((rng_() % 100U) < 65U) ? Material::Oxygen : Material::Water);
            }
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    } else if (org.species == SpeciesId::PurpleFlower) {
        // 0.37.3 Cryo-world endothermic bloom: consumes Ammonia in ANY phase (radius 20, soft IR gate)
        // -> N2 + H2 + gentle cooling (clamped >= -76 C, above Ammonia freezing point), 10% rare Anar!
        if (!softLightGate()) return;
        const ParticleHandle h = findTrace(rx, ry, 20, [](const Particle& q) {
            return q.material == Material::Ammonia || q.material == Material::LiquidAmmonia || q.material == Material::SolidAmmonia;
        });
        if (h) {
            if (rare) {
                replaceParticle(h, Material::Anar);
            } else {
                replaceParticle(h, ((rng_() & 1U) == 0U) ? Material::Nitrogen : Material::Hydrogen);
            }
            addLocalBioHeat(rx, ry, 3, -8.0f, -76.0f, 40.0f);
            org.hasFed = true; org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        }
    }
}

void Simulation::stepDecomposerMetabolism(Organism& org) {
    if (org.body.empty()) return;
    const auto spec = speciesSpec(org.species);
    const int maxH = spec.metabolism.maxHungerTicks;
    if (--org.hungerTimer <= 0) {
        killOrganism(org, true, "Starvation");
        return;
    }
    if (((org.age + int(org.id * 7U)) % 32) != 0) return;
    if (org.hasFed && org.hungerTimer >= maxH - 420) return;

    const auto* rootP = particles_.get(org.body[0]);
    const auto* tipP = particles_.get(org.body.back());
    if (!rootP) return;
    const int rx = rootP->x(), ry = rootP->y();
    const int tx = tipP ? tipP->x() : rx, ty = tipP ? tipP->y() : ry;

    auto findFree = [&](int cx, int cy, int rad, auto pred) -> ParticleHandle {
        const int r2 = rad * rad;
        ParticleHandle best = 0;
        int bestD2 = r2 + 1;
        for (int dy = -rad; dy <= rad; ++dy) {
            for (int dx = -rad; dx <= rad; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > r2 || d2 >= bestD2) continue;
                const int wx = cx + dx, wy = cy + dy;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const ParticleHandle h = planetoid_.grid.at(wx, wy);
                if (!h) continue;
                const auto* q = particles_.get(h);
                if (q && q->lifeId == 0 && q->solidGroup == 0 && q->membraneId == 0 && pred(*q)) {
                    best = h;
                    bestD2 = d2;
                }
            }
        }
        return best;
    };
    auto replaceWith = [&](ParticleHandle h, Material m) {
        if (auto* qp = particles_.get(h)) {
            qp->material = m;
            qp->mass = defaultParticleMass(m);
            qp->aux0 = qp->aux1 = 0;
            planetoid_.grid.layer(qp->owner).replace(qp->local.x, qp->local.y, h, m);
            planetoid_.grid.disturb(qp->x(), qp->y(), qp->owner);
            ++visualRevision_;
        }
    };
    auto weepNear = [&](int cx, int cy, Material m) {
        for (int r = 1; r <= 3; ++r) {
            for (int dy = -r; dy <= r; ++dy) {
                for (int dx = -r; dx <= r; ++dx) {
                    if (std::abs(dx) != r && std::abs(dy) != r) continue;
                    const int wx = cx + dx, wy = cy + dy;
                    if (!planetoid_.grid.inBounds(wx, wy)) continue;
                    const ParticleHandle h = planetoid_.grid.at(wx, wy);
                    if (!h || (particles_.get(h) && isFreeGas(*particles_.get(h)))) {
                        if (h) displaceFreeGasAt(wx, wy, m);
                        if (!planetoid_.grid.at(wx, wy) && spawn(m, wx, wy)) return;
                    }
                }
            }
        }
    };

    // Primary decomposer diet: Wood or Rot within 16 px of root -> Soil (+ CO2 for Mushroom, rare Water for Mold)
    const ParticleHandle organic = findFree(rx, ry, 16, [](const Particle& q) {
        return q.material == Material::Wood || q.material == Material::Rot;
    });
    if (organic) {
        replaceWith(organic, Material::Soil);
        if (org.species == SpeciesId::Mushroom) {
            if ((rng_() & 1U) == 0U) weepNear(tx, ty, Material::CO2);
        } else if (org.species == SpeciesId::Mold) {
            if ((rng_() % 100U) < 22U) weepNear(rx, ry, Material::Water);
        }
        org.hasFed = true;
        org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
        return;
    }

    // Slower fallback diet when Wood/Rot is absent (only kicks in below 65% fullness):
    if (org.hungerTimer > int(float(maxH) * 0.65f)) return;

    if (org.species == SpeciesId::Mushroom) {
        const ParticleHandle soil = findFree(rx, ry, 14, [](const Particle& q) { return q.material == Material::Soil; });
        const ParticleHandle co2 = soil ? findFree(tx, ty, 14, [](const Particle& q) { return q.material == Material::CO2; }) : 0;
        if (soil && co2) {
            if (const auto* cp = particles_.get(co2)) eraseAt(cp->x(), cp->y());
            if ((rng_() % 100U) < 35U) replaceWith(soil, Material::Sand);
            org.hasFed = true;
            org.hungerTimer = std::min(maxH, org.hungerTimer + 520);
        }
    } else if (org.species == SpeciesId::Mold) {
        // Mold fallback: convert one of its own non-Fungus host body pixels into Material::Fungus
        // (which will turn directly into Rot when the colony dies!).
        std::vector<ParticleHandle> hostCells;
        for (std::size_t i = (org.body.size() > 1 ? 1 : 0); i < org.body.size(); ++i) {
            if (const auto* bp = particles_.get(org.body[i]); bp && bp->material != Material::Fungus && isTreeGround(bp->material)) {
                hostCells.push_back(org.body[i]);
            }
        }
        if (!hostCells.empty()) {
            const ParticleHandle pick = hostCells[rng_() % hostCells.size()];
            if (auto* bp = particles_.get(pick)) {
                bp->material = Material::Fungus;
                bp->mass = defaultParticleMass(Material::Fungus);
                planetoid_.grid.layer(bp->owner).replace(bp->local.x, bp->local.y, pick, Material::Fungus);
                planetoid_.grid.disturb(bp->x(), bp->y(), bp->owner);
                if ((rng_() % 100U) < 10U) weepNear(bp->x(), bp->y(), Material::Water);
                ++visualRevision_;
                org.hasFed = true;
                org.hungerTimer = std::min(maxH, org.hungerTimer + 450);
            }
        }
    }
}


void Simulation::stepOrganismMetabolism(Organism& org, const SpeciesSpec& spec, bool allMet) {
    if (org.species == SpeciesId::Yeast) {
        stepYeastMetabolism(org);
        if (!org.alive) return;
    } else if (org.species == SpeciesId::Methanogen || org.species == SpeciesId::Thermophile ||
               org.species == SpeciesId::Serpentinizer || org.species == SpeciesId::Carbonate ||
               org.species == SpeciesId::CryoLichen || org.species == SpeciesId::Plastivore) {
        stepTerraformMicrobe(org);
        if (!org.alive) return;
    } else if (isRainbowFlower(org.species)) {
        stepRainbowFlowerMetabolism(org);
        if (!org.alive) return;
    } else if (org.species == SpeciesId::Mushroom || org.species == SpeciesId::Mold) {
        stepDecomposerMetabolism(org);
        if (!org.alive) return;
    } else if (org.species == SpeciesId::FlareCoral) {
        // Flare Coral (0.39.0): subsists on a small thermal sip from its Starstuff host (never consumes Starstuff!).
        const int maxH = spec.metabolism.maxHungerTicks;
        if (--org.hungerTimer <= 0) {
            killOrganism(org, true, "Thermal starvation");
            return;
        }
        if (!org.body.empty() && ((org.age + int(org.id * 7U)) % 32) == 0 && org.hungerTimer < maxH - 300) {
            if (const auto* rp = particles_.get(org.body[0])) {
                const int rx = rp->x(), ry = rp->y();
                bool sipped = false;
                for (int dy = -2; dy <= 2 && !sipped; ++dy) {
                    for (int dx = -2; dx <= 2 && !sipped; ++dx) {
                        const int nx = rx + dx, ny = ry + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (auto* sq = particles_.get(planetoid_.grid.at(nx, ny));
                            sq && sq->material == Material::Starstuff && sq->temperature >= 800.0f) {
                            sq->temperature = std::max(450.0f, sq->temperature - 15.0f);
                            planetoid_.grid.markThermalDirty(nx, ny, sq->owner);
                            org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
                            org.hasFed = true;
                            sipped = true;
                        }
                    }
                }
            }
        }
    } else if (org.species == SpeciesId::Fleshflower) {
        // Fleshflower (0.30.2): breathes O2 -> CO2; when mature, draws any Metal or Rust (radius 16)
        // to sporadically drop Meat onto the ground beneath its drooping inverted bloom!
        const int maxH = spec.metabolism.maxHungerTicks;
        if (--org.hungerTimer <= 0) {
            killOrganism(org, true, "O2 starvation");
            return;
        }
        if (!org.body.empty() && ((org.age + int(org.id * 5U)) % 24) == 0 && org.hungerTimer < maxH - 350) {
            const auto* bp = particles_.get(org.body[org.body.size() - 1]);
            if (bp) {
                const int bx = bp->x(), by = bp->y();
                bool breathed = false;
                for (int dy = -7; dy <= 7 && !breathed; ++dy) {
                    for (int dx = -7; dx <= 7 && !breathed; ++dx) {
                        if (dx * dx + dy * dy > 49) continue;
                        const int nx = bx + dx, ny = by + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                        auto* nq = particles_.get(nh);
                        if (nq && nq->material == Material::Oxygen && nq->membraneId == 0) {
                            nq->material = Material::CO2;
                            nq->mass = defaultParticleMass(Material::CO2);
                            planetoid_.grid.layer(nq->owner).replace(nq->local.x, nq->local.y, nh, Material::CO2);
                            planetoid_.grid.disturb(nx, ny, nq->owner);
                            org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
                            org.hasFed = true;
                            breathed = true;
                        }
                    }
                }
            }
        }
        if (org.mature && allMet && !org.body.empty() && --org.excreteTimer <= 0) {
            org.excreteTimer = 240 + int(rng_() % 200U);
            // Do not emit Meat until the flower has actually started blooming!
            const Particle* bloomTip = nullptr;
            int petalCount = 0;
            for (ParticleHandle bh : org.body) {
                if (const auto* bp = particles_.get(bh); bp && bp->material == Material::FlowerPetal) {
                    ++petalCount;
                    bloomTip = bp;
                }
            }
            const auto* root = particles_.get(org.body[0]);
            const auto* tip  = bloomTip;
            if (root && tip && petalCount >= 3) {
                auto isMetalOrRust = [](Material m) {
                    return m == Material::Iron || m == Material::Gold || m == Material::Lead ||
                           m == Material::Platinum || m == Material::Gallium || m == Material::Mercury ||
                           m == Material::Rust || m == Material::MoltenIron || m == Material::MoltenGold;
                };
                const int rx = root->x(), ry = root->y();
                int foundX = -1, foundY = -1;
                // Search large radius (16 px) around root for any metal or rust!
                for (int rad = 1; rad <= 16 && foundX < 0; ++rad) {
                    for (int tries = 0; tries < 24 && foundX < 0; ++tries) {
                        const float ang = float(rng_() % 360U) * 0.0174532925f;
                        const int mx = rx + int(std::lround(std::cos(ang) * float(rad)));
                        const int my = ry + int(std::lround(std::sin(ang) * float(rad)));
                        if (!planetoid_.grid.inBounds(mx, my)) continue;
                        const auto* mq = particles_.get(planetoid_.grid.at(mx, my));
                        if (mq && mq->lifeId == 0 && mq->membraneId == 0 && isMetalOrRust(mq->material)) {
                            foundX = mx; foundY = my;
                        }
                    }
                }
                if (foundX >= 0 && eraseAt(foundX, foundY)) {
                    // Drop 1-2 fresh Meat pixels from beneath the hanging bloom!
                    const int dropCount = 1 + int((rng_() % 100U) < 40U);
                    const int tx0 = tip->x(), ty0 = tip->y();
                    int dropped = 0;
                    for (int r = 1; r <= 3 && dropped < dropCount; ++r) {
                        for (int dy = -r; dy <= r && dropped < dropCount; ++dy) {
                            for (int dx = -r; dx <= r && dropped < dropCount; ++dx) {
                                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                                const int nx = tx0 + dx, ny = ty0 + dy;
                                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                                    const auto* oq = particles_.get(occ);
                                    if (!oq || !isFreeGas(*oq)) continue;
                                    displaceFreeGasAt(nx, ny, Material::Meat);
                                    if (planetoid_.grid.at(nx, ny)) continue;
                                }
                                if (spawn(Material::Meat, nx, ny)) {
                                    const ParticleHandle mh = planetoid_.grid.at(nx, ny);
                                    if (auto* mp = particles_.get(mh)) {
                                        mp->temperature = tip->temperature;
                                        triggerReaction(mh, RxLeafRot, 2400 + int(rng_() % 2401U));
                                    }
                                    ++dropped;
                                }
                            }
                        }
                    }
                }
            }
        }
    } else if (org.species == SpeciesId::BlackDaisy || org.species == SpeciesId::WhiteDaisy ||
               org.species == SpeciesId::PitcherPod) {
        const int maxH = spec.metabolism.maxHungerTicks;
        if (--org.hungerTimer <= 0) {
            killOrganism(org, true, "Light starvation");
            return;
        }
        if (((org.age + int(org.id * 5U)) % 16) == 0 && org.hungerTimer < maxH - 300) {
            constexpr float LightCost = 0.020f;
            if (!settings_.radiationEnabled || org.photonEnergyBank >= LightCost) {
                if (settings_.radiationEnabled) {
                    org.photonEnergyBank = std::max(0.0f, org.photonEnergyBank - LightCost);
                }
                org.hasFed = true;
                org.hungerTimer = std::min(maxH, org.hungerTimer + spec.metabolism.feedBonusTicks);
            }
        }
    } else if (org.photosynth) {
        constexpr int PhotosynthMaxHunger = 3000;
        constexpr float PhotosynthPhotonCost = 0.025f;
        // Young Tree saplings growing their initial Wood trunk have no Leaf pixels yet —
        // don't starve them of CO2/Light before their first leaf sprouts!
        bool hasAnyLeaf = (org.species != SpeciesId::Tree);
        if (!hasAnyLeaf) {
            for (ParticleHandle bh : org.body) {
                if (const auto* bp = particles_.get(bh); bp && bp->material == Material::Leaf) {
                    hasAnyLeaf = true;
                    break;
                }
            }
        }
        if (hasAnyLeaf && --org.hungerTimer <= 0) {
            killOrganism(org, true, "CO2/Light starvation");
            return;
        }
        // 0.37.3 Soft light gate: survives at steady baseline in relative darkness (14% chance, +480t),
        // thrives faster under starlight/IR (28% chance, +720t, consumes photonEnergyBank)!
        const bool lightReady = (!settings_.radiationEnabled || org.photonEnergyBank >= PhotosynthPhotonCost);
        const unsigned uptakePct = lightReady ? 28U : 14U;
        if (((org.age + int(org.id)) % 24) == 0 && org.excreteCredits < 3 && (rng_() % 100U) < uptakePct) {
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
                                    if (lightReady && settings_.radiationEnabled) {
                                        org.photonEnergyBank = std::max(0.0f, org.photonEnergyBank - PhotosynthPhotonCost);
                                    }
                                    org.hasFed = true;
                                    org.hungerTimer = std::min(PhotosynthMaxHunger, org.hungerTimer + (lightReady ? 720 : 480));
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

} // namespace sim
