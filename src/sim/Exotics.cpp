#include "Simulation.hpp"
#include "Movement.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_set>

namespace sim {
using namespace movement;

float Simulation::globalChroniteMultiplier() const {
    const double t = double(tickCount_);
    const double sign = (gcmSeed_ & 1U) ? 1.0 : -1.0;
    const double p2 = 13500.0 + double((gcmSeed_ >> 1) % 3600U);
    const double sign2 = (gcmSeed_ & 4U) ? 1.0 : -1.0;
    const double u = sign  * 0.78 * std::sin(t * (6.28318530718 / 24000.0))
                   + sign2 * 0.22 * std::sin(t * (6.28318530718 / p2));
    return float(std::pow(5.0, std::clamp(u, -1.0, 1.0)));
}

float Simulation::chroniteScaleOf(ParticleHandle h) const {
    const auto* p = particles_.get(h);
    if (!p || p->material != Material::Chronite) return 1.0f;
    return p->aux0 > 0 ? float(p->aux0) * 0.01f : chroniteDefaultScale_;
}

bool Simulation::chroniteUseGcmOf(ParticleHandle h) const {
    const auto* p = particles_.get(h);
    if (!p || p->material != Material::Chronite) return false;
    return (p->aux1 & 1) != 0;
}

bool Simulation::chroniteRadiationOnlyOf(ParticleHandle h) const {
    const auto* p = particles_.get(h);
    if (!p || p->material != Material::Chronite) return false;
    return (p->aux1 & 2) != 0;
}

bool Simulation::setChroniteScaleAt(int x, int y, float s) {
    const float clamped = std::clamp(s, 0.01f, 10000.0f);
    const int encoded = std::clamp(int(std::lround(clamped * 100.0f)), 1, 1000000);
    bool updated = false;
    // Update the target Chronite pixel and any directly clumped Chronite pixels within radius 4.
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            if (dx * dx + dy * dy > 16) continue;
            const int nx = x + dx, ny = y + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (auto* p = particles_.get(planetoid_.grid.at(nx, ny)); p && p->material == Material::Chronite) {
                p->aux0 = encoded;
                updated = true;
            }
        }
    }
    if (updated) refreshChroniteFields();
    return updated;
}

bool Simulation::setChroniteUseGcmAt(int x, int y, bool useGcm) {
    bool updated = false;
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            if (dx * dx + dy * dy > 16) continue;
            const int nx = x + dx, ny = y + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (auto* p = particles_.get(planetoid_.grid.at(nx, ny)); p && p->material == Material::Chronite) {
                p->aux1 = (p->aux1 & ~1) | (useGcm ? 1 : 0);
                updated = true;
            }
        }
    }
    if (updated) refreshChroniteFields();
    return updated;
}

bool Simulation::setChroniteRadiationOnlyAt(int x, int y, bool radOnly) {
    bool updated = false;
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            if (dx * dx + dy * dy > 16) continue;
            const int nx = x + dx, ny = y + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (auto* p = particles_.get(planetoid_.grid.at(nx, ny)); p && p->material == Material::Chronite) {
                p->aux1 = (p->aux1 & ~2) | (radOnly ? 2 : 0);
                updated = true;
            }
        }
    }
    if (updated) refreshChroniteFields();
    return updated;
}

void Simulation::refreshChroniteFields() {
    chroniteFields_.clear();
    if (chroniteHandles_.empty()) return;
    const float gcm = globalChroniteMultiplier();
    bool prune = false;
    for (ParticleHandle h : chroniteHandles_) {
        const auto* p = particles_.get(h);
        if (!p || p->material != Material::Chronite) { prune = true; continue; }
        const float baseSc = p->aux0 > 0 ? float(p->aux0) * 0.01f : chroniteDefaultScale_;
        const bool useGcm = (p->aux1 & 1) != 0;
        const bool radOnly = (p->aux1 & 2) != 0;
        const float effSc = useGcm ? std::clamp(baseSc * gcm, 0.01f, 10000.0f) : baseSc;
        chroniteFields_.push_back({p->x(), p->y(), ChroniteFieldRadius, effSc, baseSc, useGcm, radOnly, h});
    }
    if (prune) {
        std::erase_if(chroniteHandles_, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || p->material != Material::Chronite;
        });
    }
}

void Simulation::updateBrimstone() {
    if (brimstoneHandles_.empty()) return;
    bool prune = false;
    // 4-state coordinated machine per Brimstone pixel, packed into aux1:
    //   bits  0..1 : state (0=Dormant, 1=Heating, 2=Erupting, 3=Cooling recovery >=450C)
    //   bits  2..9 : randomized target-temp multiplier % (75..130)
    //   bits 10..17: randomized heat-rate multiplier %   (70..135)
    //   bits 18..25: randomized pressure multiplier %    (70..140)
    //   bits 26..30: randomized pressure pulse interval  (10..18 ticks)
    static constexpr int BaseHeatingDuration = 255; // +50% richer magma buildup
    static constexpr int BaseEruptDuration = 54;
    static constexpr int BaseCoolDuration = 420;
    static constexpr int CoordRadius2 = 16 * 16;

    auto rollProfile = [&]() -> std::pair<std::int32_t, int> {
        const std::uint32_t targetPct = 75U + (rng_() % 56U);  // 0.75x .. 1.30x
        const std::uint32_t ratePct   = 70U + (rng_() % 66U);  // 0.70x .. 1.35x
        const std::uint32_t pressPct  = 70U + (rng_() % 71U);  // 0.70x .. 1.40x
        const std::uint32_t pulseStep = 10U + (rng_() % 9U);   // 10 .. 18 ticks
        const std::uint32_t packed = 1U | (targetPct << 2) | (ratePct << 10) |
                                     (pressPct << 18) | (pulseStep << 26);
        const int heatDur = std::max(80, int(std::lround(
            float(BaseHeatingDuration) * (0.70f + float(rng_() % 61U) * 0.01f))));
        return {static_cast<std::int32_t>(packed), heatDur};
    };

    struct WakeEvent { int x, y; std::int32_t aux1; int heatDur; };
    std::vector<WakeEvent> newlyWoken;
    for (ParticleHandle h : brimstoneHandles_) {
        auto* p = particles_.get(h);
        if (!p || p->material != Material::Brimstone) { prune = true; continue; }
        --p->aux0;
        const int state = p->aux1 & 3;
        if (state == 0) {
            if (p->aux0 <= 0) {
                const auto [packed, heatDur] = rollProfile();
                p->aux1 = packed;
                p->aux0 = heatDur;
                newlyWoken.push_back({p->x(), p->y(), packed, heatDur});
                thermalActive_ = true;
                planetoid_.grid.markThermalDirty(p->x(), p->y(), p->owner);
            }
        } else if (state == 1) {
            thermalActive_ = true;
            if ((tickCount_ & 3ULL) == 0ULL) {
                planetoid_.grid.markThermalDirty(p->x(), p->y(), p->owner);
            }
            if (p->aux0 <= 0) {
                p->aux1 = (p->aux1 & ~3) | 2;
                p->aux0 = std::max(24, int(std::lround(
                    float(BaseEruptDuration) * (0.65f + float(rng_() % 71U) * 0.01f))));
            }
        } else if (state == 2) {
            // State 2: Erupting — emit focused randomized pressure pulses while hot!
            thermalActive_ = true;
            if ((tickCount_ & 3ULL) == 0ULL) {
                planetoid_.grid.markThermalDirty(p->x(), p->y(), p->owner);
            }
            const int pulseStep = std::clamp((p->aux1 >> 26) & 0x1F, 8, 24);
            const int pressPct = (p->aux1 >> 18) & 0xFF;
            const float effPress = brimstonePressureStrength_ * (pressPct > 0 ? float(pressPct) * 0.01f : 1.0f);
            if (effPress > 0.0f && p->temperature >= 1200.0f && (p->aux0 % pulseStep) == 0) {
                pressure_.addPressure(p->x(), p->y(), effPress);
            }
            if (p->aux0 <= 0) {
                // Transition to subtle post-eruption recovery cooling (floor 450 C, reclaims ~33% of heat).
                p->aux1 = (p->aux1 & ~3) | 3;
                p->aux0 = BaseCoolDuration + int(rng_() % 61U) - 20;
            }
        } else {
            // State 3: Subtle post-eruption cooling recovery (stops at 450 C floor so it never looks cold).
            thermalActive_ = true;
            if ((tickCount_ & 3ULL) == 0ULL) {
                planetoid_.grid.markThermalDirty(p->x(), p->y(), p->owner);
            }
            if (p->aux0 <= 0) {
                p->aux1 = 0;
                const int lo = std::max(60, int(std::lround(float(brimstonePressureInterval_) * 0.65f)));
                const int span = std::max(1, int(std::lround(float(brimstonePressureInterval_) * 0.85f)));
                p->aux0 = lo + int(rng_() % static_cast<unsigned>(span));
            }
        }
    }

    // Coordinate awakening: any dormant Brimstone within 16 px of a waking Brimstone wakes in sync
    // with the same randomized eruption profile!
    if (!newlyWoken.empty()) {
        for (ParticleHandle h : brimstoneHandles_) {
            auto* p = particles_.get(h);
            if (!p || p->material != Material::Brimstone || (p->aux1 & 3) != 0) continue;
            const int px = p->x(), py = p->y();
            for (const WakeEvent& w : newlyWoken) {
                const int dx = px - w.x, dy = py - w.y;
                if (dx * dx + dy * dy <= CoordRadius2) {
                    p->aux1 = w.aux1;
                    p->aux0 = w.heatDur;
                    planetoid_.grid.markThermalDirty(px, py, p->owner);
                    break;
                }
            }
        }
    }

    if (prune) {
        std::erase_if(brimstoneHandles_, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || p->material != Material::Brimstone;
        });
    }
}

bool Simulation::fissionPlutonium(ParticleHandle h) {
    auto* matter = particles_.get(h);
    if (!matter || !matter->alive || !isPlutonium(matter->material)) return false;

    const int px = matter->x(), py = matter->y();
    const float origMass = matter->mass;
    const float hotT = std::min(MaxTemperature, std::max(matter->temperature, 20.0f) + 1400.0f);

    if (matter->lifeId != 0) detachFromOrganism(h, *matter);
    if (matter->membraneId != 0) detachFromMembrane(h, *matter);
    if (matter->solidGroup != 0) {
        detachFromSolidGroup(h, *matter);
        scheduleUnfused(h, *matter);
    }

    // 1. Blast pressure & intense thermal splash into the local 3x3 neighborhood.
    pressure_.addPressure(px, py, 75.0f);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const float inv = 1.0f / std::hypot(float(dx), float(dy));
            pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                  py + dy * PressureGrid::CellSize,
                                  float(dx) * inv * 14.0f, float(dy) * inv * 14.0f);
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (auto* nq = particles_.get(planetoid_.grid.at(nx, ny))) {
                nq->temperature = std::min(MaxTemperature, nq->temperature + 350.0f);
                planetoid_.grid.markThermalDirty(nx, ny, nq->owner);
            }
        }
    }

    // 2. Choose decay product(s): 65% Iron; 35% split into two lighter elements a + b == 94
    //    conserving total mass and excluding brems, photon, neutron, special elements, strangelet, and antimatter.
    auto isExcludedFissionProduct = [](int id) -> bool {
        return id <= 0 || id >= materialId(Material::Plutonium) ||
               id == PhotonElementId || id == NeutronElementId || id == SparkElementId ||
               id == materialId(Material::Fire) ||
               id == materialId(Material::Bremsstrahlite) ||
               id == materialId(Material::Adamantite) ||
               id == materialId(Material::Grail) ||
               id == materialId(Material::Chronite) ||
               id == materialId(Material::Strangelet) ||
               id == materialId(Material::BlackHole) ||
               id == materialId(Material::WhiteHole) ||
               id == materialId(Material::VacuumSeed) ||
               id == materialId(Material::Antisand) ||
               id == materialId(Material::Antiwater) ||
               id == materialId(Material::Antihydrogen);
    };

    auto registerProduct = [&](ParticleHandle ph, Particle& prod, Material mat, float mass) {
        prod.material = mat;
        prod.mass = mass;
        prod.temperature = hotT;
        prod.aux0 = 0;
        prod.aux1 = 0;
        prod.countdown = -1;
        prod.pendingReaction = RxNone;
        if (isGas(mat)) {
            initGasState(prod);
        } else if (mat == Material::CosmicDust) {
            prod.aux0 = std::uniform_int_distribution<int>(1, 12600)(radiationRng_);
            radioactiveHandles_.push_back(ph);
        } else if (mat == Material::Brimstone) {
            prod.aux0 = std::max(60, brimstonePressureInterval_ / 2 +
                                     int(rng_() % static_cast<unsigned>(std::max(1, brimstonePressureInterval_))));
            brimstoneHandles_.push_back(ph);
        } else if (mat == Material::Sponge) {
            prod.aux0 = 0;
            prod.aux1 = spongeCapacity_;
        } else if (mat == Material::Phosphor) {
            prod.aux0 = int(std::lround(phosphorWavelength_));
            prod.aux1 = int(std::lround(phosphorWeight_));
        } else if (mat == Material::Bomb || mat == Material::Nova ||
                   mat == Material::Quake || mat == Material::Frost) {
            prod.countdown = 0;
            prod.aux0 = 0;
        }
        if (surfaceTensionProperties(mat).enabled) {
            hasMembraneLiquid_ = true;
            membraneLiquidPool_.push_back(ph);
        }
        planetoid_.grid.layer(prod.owner).replace(prod.local.x, prod.local.y, ph, mat);
        planetoid_.grid.disturb(prod.x(), prod.y(), prod.owner);
        planetoid_.grid.markThermalDirty(prod.x(), prod.y(), prod.owner);
        scheduleUnfused(ph, prod);
    };

    bool didSplit = false;
    if ((rng_() % 100U) < 35U) {
        // Find an open or free-gas neighbor cell within radius 2 for the second fission daughter.
        int bx = -1, by = -1;
        static constexpr Cell offsets[12] = {
            {1,0},{-1,0},{0,1},{0,-1},{1,1},{-1,1},{1,-1},{-1,-1},{2,0},{-2,0},{0,2},{0,-2}
        };
        const int start = int(rng_() % 12U);
        for (int k = 0; k < 12; ++k) {
            const Cell d = offsets[(start + k) % 12];
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) { bx = nx; by = ny; break; }
            if (const auto* nq = particles_.get(nh); nq && isFreeGas(*nq)) {
                bx = nx; by = ny; break;
            }
        }
        if (bx >= 0) {
            static const std::vector<std::pair<Material, Material>> kFissionPairs = [&]() {
                std::vector<std::pair<Material, Material>> pairs;
                const int target = materialId(Material::Plutonium); // 94
                for (int a = 1; a <= target / 2; ++a) {
                    const int b = target - a;
                    if (isExcludedFissionProduct(a) || isExcludedFissionProduct(b)) continue;
                    pairs.emplace_back(static_cast<Material>(a), static_cast<Material>(b));
                }
                return pairs;
            }();
            if (!kFissionPairs.empty()) {
                auto [matA, matB] = kFissionPairs[rng_() % kFissionPairs.size()];
                if ((rng_() & 1U) != 0U) std::swap(matA, matB);
                if (planetoid_.grid.at(bx, by)) displaceFreeGasAt(bx, by, matB);
                if (!planetoid_.grid.at(bx, by) && spawn(matB, bx, by)) {
                    const ParticleHandle bh = planetoid_.grid.at(bx, by);
                    // Re-fetch `matter` pointer after spawn() in case ParticlePool reallocated!
                    matter = particles_.get(h);
                    auto* prodB = particles_.get(bh);
                    if (matter && prodB) {
                        const float da = std::max(0.05f, defaultParticleMass(matA));
                        const float db = std::max(0.05f, defaultParticleMass(matB));
                        const float massA = origMass * (da / (da + db));
                        const float massB = origMass - massA;
                        registerProduct(h, *matter, matA, massA);
                        prodB->mass = massB;
                        prodB->temperature = hotT;
                        const float dvx = float(bx - px), dvy = float(by - py);
                        const float dlen = std::max(1.0f, std::hypot(dvx, dvy));
                        prodB->vx = (dvx / dlen) * 1.4f;
                        prodB->vy = (dvy / dlen) * 1.4f;
                        planetoid_.grid.markThermalDirty(bx, by, prodB->owner);
                        didSplit = true;
                    }
                }
            }
        }
    }
    if (!didSplit) {
        matter = particles_.get(h);
        if (matter) registerProduct(h, *matter, Material::Iron, origMass);
    }

    // 3. Emit 2-4 fast neutrons in spread random directions (to drive supercritical chain reactions!).
    const int nCount = 2 + int(radiationRng_() % 3U);
    const double nSpeed = settings_.photonSpeed * 0.65;
    const double baseAng = (double(radiationRng_()) / 4294967296.0) * 2.0 * std::numbers::pi;
    for (int i = 0; i < nCount; ++i) {
        const double jitter = ((double(radiationRng_()) / 4294967296.0) - 0.5) * 0.65;
        const double ang = baseAng + (2.0 * std::numbers::pi * double(i)) / double(nCount) + jitter;
        const double vx = std::cos(ang) * nSpeed;
        const double vy = std::sin(ang) * nSpeed;
        const int sx = px + int(std::lround(std::cos(ang)));
        const int sy = py + int(std::lround(std::sin(ang)));
        const int ex = planetoid_.grid.inBounds(sx, sy) ? sx : px;
        const int ey = planetoid_.grid.inBounds(sx, sy) ? sy : py;
        spawnNeutron(ex, ey, vx, vy);
    }

    thermalActive_ = true;
    ++thermalRevision_;
    ++visualRevision_;
    recordHistory(exclusiveBodyAt(px, py), HistoryCategory::Hazard,
                  "plutonium:fission", "Plutonium fission event",
                  float(px), float(py), 300, "Plutonium chain reaction");
    return true;
}

void Simulation::updatePlutonium() {
    if (plutoniumHandles_.empty()) return;
    bool prune = false;
    const std::size_t count = plutoniumHandles_.size();
    for (std::size_t i = 0; i < count; ++i) {
        const ParticleHandle h = plutoniumHandles_[i];
        const auto* p = particles_.get(h);
        if (!p || !p->alive || !isPlutonium(p->material)) {
            prune = true;
            continue;
        }
        const float pMag = std::abs(pressure_.sample(p->x(), p->y()).p);
        if (pMag >= 14.0f) {
            const float prob = std::clamp((pMag - 14.0f) * 0.0008f, 0.0005f, 0.03f);
            const float roll = float(rng_() & 0xFFFFFFU) / float(0x1000000U);
            if (roll < prob) {
                if (fissionPlutonium(h)) prune = true;
            }
        }
    }
    if (prune) {
        std::erase_if(plutoniumHandles_, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || !p->alive || !isPlutonium(p->material);
        });
    }
}

int Simulation::sampleWeightedNeutronDelta(int maxRange) {
    const int r = std::clamp(std::abs(maxRange), 1, 50);
    // Harmonic weighting (1/k) strongly favors offsets closer to 0 while covering the full +-r range.
    double total = 0.0;
    for (int k = 1; k <= r; ++k) total += 1.0 / double(k);
    std::uniform_real_distribution<double> unit(0.0, 1.0);
    double pick = unit(radiationRng_) * total;
    int mag = r;
    for (int k = 1; k <= r; ++k) {
        pick -= 1.0 / double(k);
        if (pick <= 0.0) { mag = k; break; }
    }
    return (unit(radiationRng_) < 0.5) ? -mag : mag;
}

bool Simulation::spawnConfiguredNeutron(int x, int y, double vx, double vy) {
    const int delta = neutronDispenserFixed_
        ? (neutronDispenserValue_ == 0 ? 1 : std::clamp(neutronDispenserValue_, -50, 50))
        : sampleWeightedNeutronDelta(neutronDispenserValue_);
    return spawnNeutron(x, y, vx, vy, delta, std::clamp(neutronDispenserCharges_, 1, 100));
}

bool Simulation::decayNeutronium(ParticleHandle h) {
    auto* p = particles_.get(h);
    if (!p || !p->alive || p->material != Material::Neutronium) return false;
    const int px = p->x(), py = p->y();
    const int cfg = p->aux0;
    const bool hasCfg = (cfg & 0x10000) != 0;
    const int baseCharges = hasCfg ? std::clamp(cfg & 0xFF, 0, 100) : neutroniumCharges_;
    const bool fixed = hasCfg ? ((cfg & 0x100) != 0) : neutroniumFixed_;
    const int val = hasCfg ? (((cfg >> 9) & 0x7F) - 64) : neutroniumValue_;

    if (p->lifeId != 0) detachFromOrganism(h, *p);
    if (p->membraneId != 0) detachFromMembrane(h, *p);
    if (p->solidGroup != 0) detachFromSolidGroup(h, *p);
    eraseAt(px, py);

    // Pure neutron burst: 15-25 high-charge neutrons (20-50 default), ZERO pressure and ZERO heat!
    const int nCount = 15 + int(radiationRng_() % 11U);
    const double nSpeed = settings_.photonSpeed * 0.62;
    const double baseAng = (double(radiationRng_()) / 4294967296.0) * 2.0 * std::numbers::pi;
    for (int i = 0; i < nCount; ++i) {
        const double jitter = ((double(radiationRng_()) / 4294967296.0) - 0.5) * 0.35;
        const double ang = baseAng + (2.0 * std::numbers::pi * double(i)) / double(nCount) + jitter;
        const int delta = fixed
            ? (val == 0 ? 1 : std::clamp(val, -50, 50))
            : sampleWeightedNeutronDelta(val == 0 ? 15 : val);
        const int nCharges = (baseCharges > 0) ? baseCharges : (20 + int(radiationRng_() % 31U));
        spawnNeutron(px, py, std::cos(ang) * nSpeed, std::sin(ang) * nSpeed, delta, nCharges);
    }

    ++visualRevision_;
    recordHistory(exclusiveBodyAt(px, py), HistoryCategory::Hazard,
                  "neutronium:decay", "Neutronium neutron burst",
                  float(px), float(py), 300, "Neutronium decay burst");
    return true;
}

void Simulation::updateNeutronium() {
    if (neutroniumHandles_.empty()) return;
    bool prune = false;
    const std::size_t count = neutroniumHandles_.size();
    const bool decayAbsorb = (tickCount_ % 24ULL) == 0ULL;
    const bool checkCatalyst = (tickCount_ % 4ULL) == 0ULL;
    for (std::size_t i = 0; i < count; ++i) {
        const ParticleHandle h = neutroniumHandles_[i];
        auto* p = particles_.get(h);
        if (!p || !p->alive || p->material != Material::Neutronium) {
            prune = true;
            continue;
        }
        if (p->solidGroup == 0) {
            // Unfused Neutronium powder is unstable and rapidly decays into a burst of neutrons!
            if (p->countdown < 0) {
                p->countdown = 1 + int(rng_() % 4U);
            } else if (--p->countdown <= 0) {
                if (decayNeutronium(h)) prune = true;
            }
            continue;
        }
        // Fused Neutronium is stable unless overloaded by absorbed neutrons or catalyzed by nearby Platinum.
        p->countdown = -1;
        if (p->aux1 >= 5) {
            detachFromSolidGroup(h, *p);
            scheduleUnfused(h, *p);
            p->countdown = 1 + int(rng_() % 3U);
            continue;
        }
        if (decayAbsorb && p->aux1 > 0) --p->aux1;
        if (checkCatalyst) {
            const int px = p->x(), py = p->y();
            bool nearPt = false;
            for (int dy = -2; dy <= 2 && !nearPt; ++dy) {
                for (int dx = -2; dx <= 2 && !nearPt; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = px + dx, ny = py + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        q && (q->material == Material::Platinum || q->material == Material::MoltenPlatinum)) {
                        nearPt = true;
                    }
                }
            }
            if (nearPt) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
                p->countdown = 1 + int(rng_() % 4U);
            }
        }
    }
    if (prune) {
        std::erase_if(neutroniumHandles_, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || !p->alive || p->material != Material::Neutronium;
        });
    }
}


void Simulation::updateStrangelets() {
    if (strangeletHandles_.empty()) return;
    static constexpr float TargetDensity = 1000.0f;
    static constexpr Cell Dirs4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    static constexpr Cell Dirs8[8] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};
    std::vector<ParticleHandle> newlyConverted;
    bool prune = false;
    const std::size_t count = strangeletHandles_.size();

    auto countStrange8 = [&](int cx, int cy, ParticleHandle ignore) {
        int n = 0;
        for (Cell d : Dirs8) {
            const int nx = cx + d.x, ny = cy + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh || nh == ignore) continue;
            const auto* q = particles_.get(nh);
            if (q && q->material == Material::Strangelet) ++n;
        }
        return n;
    };

    auto isTouchingNormal = [&](int cx, int cy) {
        for (Cell d : Dirs4) {
            const int nx = cx + d.x, ny = cy + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) continue;
            const auto* q = particles_.get(nh);
            if (q && q->material != Material::Strangelet &&
                q->material != Material::Adamantite &&
                q->material != Material::Grail &&
                q->material != Material::Chronite) return true;
        }
        return false;
    };

    for (std::size_t idx = 0; idx < count; ++idx) {
        const ParticleHandle h = strangeletHandles_[idx];
        auto* p = particles_.get(h);
        if (!p || p->material != Material::Strangelet) { prune = true; continue; }

        int px = p->x(), py = p->y();

        // 1. Contagious conversion of adjacent normal matter (preserving original mass & body lineage).
        bool touchingNormal = false;
        for (Cell d : Dirs4) {
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) continue;
            auto* q = particles_.get(nh);
            if (!q || q->material == Material::Strangelet ||
                q->material == Material::Adamantite ||
                q->material == Material::Grail ||
                q->material == Material::Chronite ||
                q->material == Material::VacuumSeed) continue;
            touchingNormal = true;
            if ((rng_() % 4U) != 0U) continue; // ~25%/tick per contact for a crisp visible contagion wave

            // Cleanly detach from organisms, membranes, phosphor, or non-strangelet solid clusters.
            if (q->lifeId != 0) detachFromOrganism(nh, *q);
            if (q->membraneId != 0) detachFromMembrane(nh, *q);
            if (q->solidGroup != 0) detachFromSolidGroup(nh, *q);
            if (q->material == Material::Phosphor) phosphorEnergy_.erase(nh);
            if (isSeedMaterial(q->material)) seedOrigins_.erase(nh);

            // Preserve q->mass (no mass creation!) and q->body (gravicenter lineage!).
            // Leave newly converted low-density Strangelets unfused while they coalesce and pack tightly.
            q->material = Material::Strangelet;
            q->countdown = -1;
            q->aux0 = 0;
            q->aux1 = 0;
            q->pendingReaction = RxNone;
            planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, nh, Material::Strangelet);
            planetoid_.grid.disturb(nx, ny, q->owner);
            scheduleUnfused(nh, *q);
            newlyConverted.push_back(nh);
            ++visualRevision_;
            const std::uint64_t sBid = exclusiveBodyAt(nx, ny);
            const auto stIt = (sBid != 0ULL) ? bodyHistoryState_.find(sBid) : bodyHistoryState_.end();
            const bool alreadyConsumed = (stIt != bodyHistoryState_.end() && stIt->second.strangeletConsumed);
            if (!alreadyConsumed) {
                recordHistory(sBid, HistoryCategory::Hazard, "strangelet",
                              "Strangelet outbreak converting matter", float(nx), float(ny),
                              400, "Strangelet outbreak");
            }

            // Release a moderately high-energy photon (green to near-UV: 340..540 nm).
            if (settings_.radiationEnabled) {
                const double angle = (double(radiationRng_()) / 4294967296.0) * 2.0 * std::numbers::pi;
                const double wl = 340.0 + (double(radiationRng_()) / 4294967296.0) * 200.0;
                const double spd = double(settings_.photonSpeed);
                spawnPhoton(nx, ny, std::cos(angle) * spd, std::sin(angle) * spd, wl, 1.0);
            }
        }

        // 2. Coalesce nearby low-density Strangelets up to target density (1000/px), conserving mass.
        p = particles_.get(h);
        if (!p || p->material != Material::Strangelet) { prune = true; continue; }
        const bool lowDensity = (p->mass < TargetDensity - 1e-3f);
        bool sawLowDensityNeighbor = false;
        if (lowDensity) {
            ParticleHandle bestNeighbor = 0;
            for (Cell d : Dirs4) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || nh == h) continue;
                const auto* q = particles_.get(nh);
                if (q && q->material == Material::Strangelet && q->mass > 0.0f && q->mass < TargetDensity - 1e-3f &&
                    !isTouchingNormal(nx, ny)) {
                    bestNeighbor = nh;
                    sawLowDensityNeighbor = true;
                    break;
                }
            }
            if (!bestNeighbor) {
                for (int dy = -2; dy <= 2 && !bestNeighbor; ++dy) {
                    for (int dx = -2; dx <= 2 && !bestNeighbor; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                        if (!nh || nh == h) continue;
                        const auto* q = particles_.get(nh);
                        if (q && q->material == Material::Strangelet && q->mass > 0.0f && q->mass < TargetDensity - 1e-3f &&
                            !isTouchingNormal(nx, ny)) {
                            bestNeighbor = nh;
                            sawLowDensityNeighbor = true;
                        }
                    }
                }
            }
            if (bestNeighbor && !touchingNormal && (rng_() % 3U) == 0U) {
                auto* q = particles_.get(bestNeighbor);
                if (q && q->material == Material::Strangelet) {
                    Particle* receiver = (p->mass >= q->mass) ? p : q;
                    Particle* donor    = (p->mass >= q->mass) ? q : p;
                    const float room = std::max(0.0f, TargetDensity - receiver->mass);
                    if (donor->mass <= room + 1e-4f) {
                        receiver->mass = std::min(TargetDensity, receiver->mass + donor->mass);
                        if (receiver->body == 0 && donor->body != 0) receiver->body = donor->body;
                        eraseAt(donor->x(), donor->y());
                        prune = true;
                        if (donor == p) continue;
                    } else {
                        receiver->mass = TargetDensity;
                        donor->mass -= room;
                        if (receiver->body == 0 && donor->body != 0) receiver->body = donor->body;
                    }
                    ++visualRevision_;
                }
            }
        }

        // 3. Surface-tension compaction (sintering) so Strangelets pack into dense nuggets rather than
        //    coral/dendritic arms: a protruding Strangelet hops into an adjacent pocket with strictly more
        //    Strangelet neighbors before locking into its fused SolidCluster.
        p = particles_.get(h);
        if (!p || p->material != Material::Strangelet) { prune = true; continue; }
        px = p->x(); py = p->y();
        const int curN8 = countStrange8(px, py, h);
        if (!touchingNormal && curN8 >= 1 && curN8 <= 4 && (rng_() % 3U) == 0U) {
            int bestN8 = curN8;
            Cell bestStep{0, 0};
            for (Cell d : Dirs8) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle th = planetoid_.grid.at(nx, ny);
                if (th) {
                    const auto* tq = particles_.get(th);
                    if (!tq || !isFreeGas(*tq)) continue;
                }
                const int candN8 = countStrange8(nx, ny, h);
                if (candN8 > bestN8) {
                    bestN8 = candN8;
                    bestStep = d;
                }
            }
            if (bestStep.x != 0 || bestStep.y != 0) {
                if (p->solidGroup != 0) detachFromSolidGroup(h, *p);
                const int nx = px + bestStep.x, ny = py + bestStep.y;
                if (const ParticleHandle gh = planetoid_.grid.at(nx, ny)) {
                    if (auto* gp = particles_.get(gh); gp && isFreeGas(*gp)) {
                        displaceFreeGasAt(nx, ny, Material::Strangelet);
                    }
                }
                if (planetoid_.grid.move(*p, h, nx, ny)) {
                    px = nx; py = ny;
                    p->aux0 = 0;
                    ++visualRevision_;
                    continue;
                }
            }
        }

        // 4. Fuse compacted Strangelets together: full-density Strangelets fuse immediately once settled
        //    in a dense spot; isolated low-density remainders fuse after 8 ticks with no other low-density
        //    coalescence partners nearby.
        if (sawLowDensityNeighbor) {
            p->aux0 = 0;
            if (p->solidGroup != 0) detachFromSolidGroup(h, *p);
            continue;
        }
        const bool readyToFuse = !lowDensity || (++p->aux0 >= 8);
        if (!readyToFuse) continue;

        if (p->solidGroup == 0) {
            fuseExisting(px, py);
        }
        if (p->solidGroup != 0) {
            for (Cell d : Dirs4) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) continue;
                auto* q = particles_.get(nh);
                if (!q || q->material != Material::Strangelet || q->solidGroup == 0 ||
                    q->solidGroup == p->solidGroup || q->owner != p->owner) continue;
                auto* cA = findSolidCluster(p->solidGroup);
                auto* cB = findSolidCluster(q->solidGroup);
                if (cA && cB && int(cA->members.size() + cB->members.size()) <= MaxSolidClusterSize) {
                    const std::uint32_t keepId = cA->id, dropId = cB->id;
                    for (ParticleHandle mh : cB->members) {
                        if (auto* mp = particles_.get(mh)) {
                            mp->solidGroup = keepId;
                            cA->members.push_back(mh);
                        }
                    }
                    cA->asleep = false;
                    cA->quietTicks = 0;
                    std::erase_if(solidClusters_, [&](const SolidCluster& c) { return c.id == dropId; });
                }
            }
        }
    }

    if (!newlyConverted.empty()) {
        strangeletHandles_.insert(strangeletHandles_.end(), newlyConverted.begin(), newlyConverted.end());
    }
    if (prune) {
        std::erase_if(strangeletHandles_, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || p->material != Material::Strangelet;
        });
    }

    // Proactively unfuse non-strangelet solid clusters on planetoids actively being consumed
    // (>= 12 strangelets on that planetoid) so rock/plant shells crumble cleanly into the core.
    if (!solidClusters_.empty() && (tickCount_ & 3ULL) == 0ULL && !field().grids.empty()) {
        std::vector<int> strangePerOwner(field().grids.size(), 0);
        for (ParticleHandle h : strangeletHandles_) {
            if (const auto* p = particles_.get(h); p && p->owner >= 0 && p->owner < int(strangePerOwner.size())) {
                ++strangePerOwner[p->owner];
            }
        }
        for (int oi = 0; oi < int(strangePerOwner.size()); ++oi) {
            if (strangePerOwner[oi] >= 12) unfusePlanetoidSolids(oi);
        }
    }
}

void Simulation::unfusePlanetoidSolids(int ownerId) {
    if (ownerId < 0 || solidClusters_.empty()) return;
    bool any = false;
    for (auto& c : solidClusters_) {
        if (c.owner != ownerId || c.members.empty()) continue;
        bool isStrangeOrSing = false;
        for (ParticleHandle h : c.members) {
            if (const auto* p = particles_.get(h)) {
                if (p->material == Material::Strangelet || p->material == Material::BlackHole || p->material == Material::WhiteHole) {
                    isStrangeOrSing = true;
                    break;
                }
            }
        }
        if (isStrangeOrSing) continue;
        for (ParticleHandle h : c.members) {
            if (auto* p = particles_.get(h)) {
                p->solidGroup = 0;
                p->blockedTicks = 0;
                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                scheduleUnfused(h, *p);
            }
        }
        c.members.clear();
        any = true;
    }
    if (any) {
        std::erase_if(solidClusters_, [](const SolidCluster& c) { return c.members.empty(); });
        scheduleDirty_ = true;
        ++visualRevision_;
    }
}

bool Simulation::spawnBlackHole(int x, int y, float mass, bool spaghettify) {
    const float savedMass = defaultBlackHoleMass_;
    const bool savedSpagh = defaultBlackHoleSpaghettify_;
    defaultBlackHoleMass_ = std::clamp(mass, 100.0f, 1e7f);
    defaultBlackHoleSpaghettify_ = spaghettify;
    const bool ok = spawn(Material::BlackHole, x, y);
    defaultBlackHoleMass_ = savedMass;
    defaultBlackHoleSpaghettify_ = savedSpagh;
    return ok;
}

bool Simulation::spawnWhiteHole(int x, int y, float mass) {
    const float savedMass = defaultWhiteHoleMass_;
    defaultWhiteHoleMass_ = std::clamp(std::abs(mass), 100.0f, 1e7f);
    const bool ok = spawn(Material::WhiteHole, x, y);
    defaultWhiteHoleMass_ = savedMass;
    return ok;
}

bool Simulation::isInsideWhiteHoleHorizon(int x, int y) const {
    if (whiteHoleHandles_.empty()) return false;
    for (const auto& g : field().grids) {
        if (!g.isWhiteHole) continue;
        const float eh = g.eventHorizonRadius();
        const float dx = float(x) + 0.5f - g.origin().x;
        const float dy = float(y) + 0.5f - g.origin().y;
        if (dx * dx + dy * dy <= eh * eh) return true;
    }
    return false;
}

std::uint64_t Simulation::singularityBodyAt(float wx, float wy, bool* outIsWhite) const {
    std::uint64_t bestBody = 0;
    float bestD2 = 1e30f;
    bool bestWhite = false;
    for (const auto& g : field().grids) {
        if (!g.isBlackHole && !g.isWhiteHole) continue;
        const float hitR = std::max(g.eventHorizonRadius() + 4.0f, 8.0f);
        const float dx = wx - g.origin().x, dy = wy - g.origin().y;
        const float d2 = dx * dx + dy * dy;
        if (d2 <= hitR * hitR && d2 < bestD2) {
            bestD2 = d2;
            bestBody = g.body;
            bestWhite = g.isWhiteHole;
        }
    }
    if (outIsWhite) *outIsWhite = bestWhite;
    return bestBody;
}

bool Simulation::linkWormhole(std::uint64_t bhBody, std::uint64_t whBody) {
    GravityGrid* bh = nullptr;
    GravityGrid* wh = nullptr;
    for (auto& g : planetoid_.field.grids) {
        if (g.body == bhBody && g.isBlackHole) bh = &g;
        if (g.body == whBody && g.isWhiteHole) wh = &g;
    }
    if (!bh || !wh) return false;
    // Unlink any previous partners cleanly.
    if (bh->linkedBody != 0 && bh->linkedBody != wh->body) unlinkWormhole(bh->body);
    if (wh->linkedBody != 0 && wh->linkedBody != bh->body) unlinkWormhole(wh->body);
    bh->linkedBody = wh->body;
    wh->linkedBody = bh->body;
    return true;
}

bool Simulation::linkWormholeByName(std::uint64_t bodyId, const std::string& partnerName) {
    auto norm = [](const std::string& s) {
        std::size_t a = 0, b = s.size();
        while (a < b && std::isspace(static_cast<unsigned char>(s[a]))) ++a;
        while (b > a && std::isspace(static_cast<unsigned char>(s[b - 1]))) --b;
        std::string out;
        for (std::size_t i = a; i < b; ++i) out.push_back(char(std::tolower(static_cast<unsigned char>(s[i]))));
        return out;
    };
    const std::string target = norm(partnerName);
    if (target.empty()) {
        unlinkWormhole(bodyId);
        return true;
    }
    GravityGrid* self = nullptr;
    for (auto& g : planetoid_.field.grids) {
        if (g.body == bodyId && (g.isBlackHole || g.isWhiteHole)) { self = &g; break; }
    }
    if (!self) return false;
    for (auto& g : planetoid_.field.grids) {
        if (g.body == bodyId) continue;
        if (self->isBlackHole && !g.isWhiteHole) continue;
        if (self->isWhiteHole && !g.isBlackHole) continue;
        if (norm(g.name) == target || norm(g.alternateName) == target) {
            return self->isBlackHole ? linkWormhole(self->body, g.body) : linkWormhole(g.body, self->body);
        }
    }
    return false;
}

void Simulation::unlinkWormhole(std::uint64_t bodyId) {
    for (auto& g : planetoid_.field.grids) {
        if (g.body == bodyId) g.linkedBody = 0;
        else if (g.linkedBody == bodyId) g.linkedBody = 0;
    }
}

bool Simulation::setBlackHoleSpaghettify(std::uint64_t bodyId, bool enabled) {
    for (auto& g : planetoid_.field.grids) {
        if (g.body == bodyId && g.isBlackHole) {
            g.spaghettify = enabled;
            for (ParticleHandle h : blackHoleHandles_) {
                if (auto* p = particles_.get(h); p && p->body == bodyId) p->aux0 = enabled ? 1 : 0;
            }
            return true;
        }
    }
    return false;
}

bool Simulation::spawnVacuumSeed(int x, int y, float maxRadius, bool unlimited, std::uint32_t forcedLaws) {
    const float savedR = defaultVacuumRange_;
    const bool savedU = defaultVacuumUnlimited_;
    defaultVacuumRange_ = std::clamp(maxRadius, 20.0f, 4000.0f);
    defaultVacuumUnlimited_ = unlimited;
    const bool ok = spawn(Material::VacuumSeed, x, y);
    defaultVacuumRange_ = savedR;
    defaultVacuumUnlimited_ = savedU;
    if (ok && forcedLaws != 0 && !vacuumFields_.empty()) {
        vacuumFields_.back().laws = forcedLaws;
        if (forcedLaws & VacuumPhotonShift) vacuumFields_.back().photonRedshift = false;
    }
    return ok;
}

std::uint32_t Simulation::vacuumLawsAt(float wx, float wy, const VacuumField** outField) const {
    if (vacuumFields_.empty()) return 0;
    std::uint32_t combined = 0;
    const VacuumField* matched = nullptr;
    for (const auto& vf : vacuumFields_) {
        const float dx = wx - (float(vf.x) + 0.5f);
        const float dy = wy - (float(vf.y) + 0.5f);
        if (dx * dx + dy * dy <= vf.radius * vf.radius) {
            combined |= vf.laws;
            if (!matched) matched = &vf;
        }
    }
    if (outField) *outField = matched;
    return combined;
}

void Simulation::applyVacuumGravity(FieldSample& s, float wx, float wy) const {
    if (vacuumFields_.empty() || s.strength <= 0.0f) return;
    const VacuumField* vf = nullptr;
    const std::uint32_t vl = vacuumLawsAt(wx, wy, &vf);
    if (vl == 0) return;
    if (vl & (VacuumZeroGravity | VacuumGameOfLife)) {
        s.x = 0.0f; s.y = 0.0f; s.strength = 0.0f;
        return;
    }
    if (vl & VacuumInvertedGravity) {
        s.x = -s.x; s.y = -s.y; s.potential = -s.potential;
    } else if (vl & VacuumVortexGravity) {
        // Outward-swirling vortex so packed planets peel and spiral!
        float nx = -s.y * 0.92f - s.x * 0.35f;
        float ny =  s.x * 0.92f - s.y * 0.35f;
        const float len = std::hypot(nx, ny);
        if (len > 1e-4f) { s.x = nx / len; s.y = ny / len; }
    } else if (vl & VacuumSquareGravity) {
        // Snap gravity to the nearest cardinal axis -> round planets collapse into squares!
        if (std::abs(s.x) >= std::abs(s.y)) {
            s.x = (s.x >= 0.0f) ? 1.0f : -1.0f;
            s.y = 0.0f;
        } else {
            s.x = 0.0f;
            s.y = (s.y >= 0.0f) ? 1.0f : -1.0f;
        }
    } else if (vl & VacuumQuadrupoleGravity) {
        // Pull inward along one axis, push outward along the perpendicular -> dumbbells/rings!
        if (vf && vf->quadRotate) s.x = -s.x;
        else s.y = -s.y;
    } else if (vl & VacuumSpringGravity) {
        // Positive radial exponent: gravity grows stronger farther from center (clamped)!
        const float mult = std::clamp(std::pow(std::max(1.0f, s.distance) / 28.0f, 1.35f), 0.15f, 3.5f);
        s.strength = std::min(4.5f, s.strength * mult);
    } else if (vl & VacuumCheckerGravity) {
        // 16x16 checkerboard gravity sign flip -> floating polka-dot droplets!
        const bool flip = (((int(std::floor(wx)) >> 4) ^ (int(std::floor(wy)) >> 4)) & 1) != 0;
        if (flip) { s.x = -s.x; s.y = -s.y; s.potential = -s.potential; }
    }
}

std::string Simulation::vacuumLawsLabel(std::uint32_t laws) {
    std::string out;
    auto add = [&](const char* s) {
        if (!out.empty()) out += ", ";
        out += s;
    };
    if (laws & VacuumLiquefyTerrain)    add("Liquefy");
    if (laws & VacuumSolidifyFluids)    add("Solidify");
    if (laws & VacuumInvertedGravity)   add("Anti-Grav");
    if (laws & VacuumVortexGravity)     add("Vortex");
    if (laws & VacuumSquareGravity)     add("Square-Grav");
    if (laws & VacuumQuadrupoleGravity) add("Quadrupole");
    if (laws & VacuumSpringGravity)     add("Spring-Grav");
    if (laws & VacuumAntiBuoyancy)      add("Anti-Buoy");
    if (laws & VacuumAxisConstrain)     add("Axis-Lock");
    if (laws & VacuumScrambledPhases)   add("Phase-Scramble");
    if (laws & VacuumInvertedHeat)      add("Maxwell-Heat");
    if (laws & VacuumElementRemap)      add("Elem-Remap");
    if (laws & VacuumSlowMo)            add("Slow-Mo");
    if (laws & VacuumFastMo)            add("Fast-Mo");
    if (laws & VacuumPhotonShift)       add("Light-Shift");
    if (laws & VacuumSnowglobe)         add("Snowglobe");
    if (laws & VacuumLiquidLight)       add("Liquid-Light");
    if (laws & VacuumSelfRepel)         add("Self-Repel");
    if (laws & VacuumHeatDiode)         add("Heat-Diode");
    if (laws & VacuumCheckerGravity)    add("Checker-Grav");
    if (laws & VacuumPopcorn)           add("Popcorn");
    if (laws & VacuumElementDrift)      add("Elem-Drift");
    if (laws & VacuumZeroGravity)       add("Zero-G");
    if (laws & VacuumGameOfLife)        add("Game-Of-Life");
    if (laws & VacuumInvertColors)      add("Invert-Colors");
    if (laws & VacuumCirclePixels)      add("Circle-Pixels");
    if (laws & VacuumRainbow)           add("Rainbow-Tint");
    if (laws & VacuumTurbulence)        add("Turbulence");
    if (laws & VacuumSpontaneousLife)   add("Auto-Garden");
    if (laws & VacuumColorSort)         add("Color-Sort");
    return out.empty() ? "None" : out;
}

void Simulation::updateVacuumFields() {
    if (vacuumFields_.empty()) return;
    bool anyScrambled = false;
    bool anyInvHeat = false;
    bool prune = false;
    for (auto& vf : vacuumFields_) {
        const auto* p = particles_.get(vf.handle);
        if (!p || p->material != Material::VacuumSeed) {
            planetoid_.grid.wakeField({vf.x, vf.y}, std::min(vf.radius + 16.0f, 512.0f));
            prune = true;
            continue;
        }
        vf.x = p->x();
        vf.y = p->y();
        const float prevR = vf.radius;
        if (vf.radius < vf.maxRadius) {
            vf.radius = std::min(vf.maxRadius, vf.radius + 2.4f);
            if ((tickCount_ & 3ULL) == 0ULL) {
                planetoid_.grid.wakeField({vf.x, vf.y}, std::min(vf.radius + 8.0f, 640.0f));
            }
        }
        if (vf.laws & VacuumScrambledPhases) anyScrambled = true;
        if (vf.laws & (VacuumInvertedHeat | VacuumHeatDiode)) anyInvHeat = true;

        // Wavefront Element Remap: transmute matching pixels inside the bubble using vf.remapTable!
        if (vf.laws & VacuumElementRemap) {
            const float rMax = vf.radius;
            const int probes = (vf.radius > prevR + 0.1f) ? 96 : 40;
            for (int k = 0; k < probes; ++k) {
                const float ang = float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi);
                const float u = float(double(rng_()) / 4294967296.0);
                // Bias samples toward the expanding wavefront when growing, else uniform over the disk.
                const float rad = (vf.radius > prevR + 0.1f && (k & 1) == 0)
                    ? (prevR + u * (rMax - prevR))
                    : (std::sqrt(u) * rMax);
                const int sx = vf.x + int(std::lround(std::cos(ang) * rad));
                const int sy = vf.y + int(std::lround(std::sin(ang) * rad));
                if (!planetoid_.grid.inBounds(sx, sy)) continue;
                const ParticleHandle sh = planetoid_.grid.at(sx, sy);
                if (!sh || sh == vf.handle) continue;
                auto* q = particles_.get(sh);
                if (!q) continue;
                Material mapped{};
                for (const auto& pair : vf.remapTable) {
                    if (pair.first == q->material) { mapped = pair.second; break; }
                }
                if (mapped == Material{}) continue;
                if (q->lifeId != 0) detachFromOrganism(sh, *q);
                if (q->membraneId != 0) detachFromMembrane(sh, *q);
                if (q->solidGroup != 0 && (!isFuseable(mapped) || isGas(mapped))) detachFromSolidGroup(sh, *q);
                q->material = mapped;
                q->mass = defaultParticleMass(mapped);
                if (isGas(mapped)) initGasState(*q);
                else if (mapped == Material::CosmicDust) {
                    q->aux0 = std::uniform_int_distribution<int>(1, 4200)(radiationRng_);
                    radioactiveHandles_.push_back(sh);
                } else if (mapped == Material::Strangelet) {
                    strangeletHandles_.push_back(sh);
                } else if (mapped == Material::Bremsstrahlite) {
                    q->countdown = std::uniform_int_distribution<int>(100, 300)(radiationRng_);
                    q->aux0 = std::uniform_int_distribution<int>(40, 120)(radiationRng_);
                    radioactiveHandles_.push_back(sh);
                }
                planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, sh, mapped);
                planetoid_.grid.disturb(sx, sy, q->owner);
                ++visualRevision_;
            }
        }

        // Unstable Element Drift: elements randomly decay (-1) or ascend (+1) element IDs over time,
        // skipping Adamantite, Grail, Chronite, Photon, Neutron, singularities, and VacuumSeed.
        if (vf.laws & VacuumElementDrift) {
            const int stepDir = vf.driftUp ? 1 : -1;
            auto nextValidId = [&](int cur) -> int {
                int id = cur + stepDir;
                while (id >= 1 && id < MaterialCount) {
                    if (id != PhotonElementId && id != NeutronElementId && id != SparkElementId) {
                        const Material m = static_cast<Material>(id);
                        if (m != Material::Adamantite && m != Material::Grail && m != Material::Chronite &&
                            m != Material::BlackHole && m != Material::WhiteHole && m != Material::VacuumSeed) {
                            return id;
                        }
                    }
                    id += stepDir;
                }
                return cur;
            };
            for (int k = 0; k < 48; ++k) {
                const float ang = float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi);
                const float rad = std::sqrt(float(double(rng_()) / 4294967296.0)) * vf.radius;
                const int sx = vf.x + int(std::lround(std::cos(ang) * rad));
                const int sy = vf.y + int(std::lround(std::sin(ang) * rad));
                if (!planetoid_.grid.inBounds(sx, sy)) continue;
                const ParticleHandle sh = planetoid_.grid.at(sx, sy);
                if (!sh || sh == vf.handle) continue;
                auto* q = particles_.get(sh);
                if (!q) continue;
                const int curId = materialId(q->material);
                if (curId < 1 || curId >= MaterialCount ||
                    q->material == Material::Adamantite || q->material == Material::Grail ||
                    q->material == Material::Chronite || q->material == Material::BlackHole ||
                    q->material == Material::WhiteHole || q->material == Material::VacuumSeed) continue;
                const int nid = nextValidId(curId);
                if (nid == curId) continue;
                const Material target = static_cast<Material>(nid);
                if (q->lifeId != 0) detachFromOrganism(sh, *q);
                if (q->membraneId != 0) detachFromMembrane(sh, *q);
                if (q->solidGroup != 0 && (!isFuseable(target) || isGas(target))) detachFromSolidGroup(sh, *q);
                q->material = target;
                q->mass = defaultParticleMass(target);
                if (isGas(target)) initGasState(*q);
                else if (target == Material::CosmicDust) {
                    q->aux0 = std::uniform_int_distribution<int>(1, 4200)(radiationRng_);
                    radioactiveHandles_.push_back(sh);
                } else if (target == Material::Strangelet) {
                    strangeletHandles_.push_back(sh);
                }
                planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, sh, target);
                planetoid_.grid.disturb(sx, sy, q->owner);
                ++visualRevision_;
            }
        }

        // Conway's Game of Life (B3/S23) on non-gas matter inside the bubble (capped to 80px radius for 60 FPS)!
        if ((vf.laws & VacuumGameOfLife) && (tickCount_ % 10ULL) == 0ULL) {
            const int lim = std::min(80, int(std::floor(vf.radius)));
            const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
            const int x0 = std::max(1, vf.x - lim), x1 = std::min(w - 2, vf.x + lim);
            const int y0 = std::max(1, vf.y - lim), y1 = std::min(h - 2, vf.y + lim);
            const int bw = x1 - x0 + 1, bh = y1 - y0 + 1;
            if (bw > 2 && bh > 2) {
                std::vector<Material> snap(static_cast<std::size_t>(bw * bh), Material{});
                const float r2 = float(lim * lim);
                for (int yy = y0; yy <= y1; ++yy) {
                    for (int xx = x0; xx <= x1; ++xx) {
                        const float ddx = float(xx - vf.x), ddy = float(yy - vf.y);
                        if (ddx * ddx + ddy * ddy > r2) continue;
                        const ParticleHandle ch = planetoid_.grid.at(xx, yy);
                        if (!ch) continue;
                        if (const auto* qp = particles_.get(ch); qp && !isFreeGas(*qp)) {
                            snap[static_cast<std::size_t>((yy - y0) * bw + (xx - x0))] = qp->material;
                        }
                    }
                }
                for (int yy = y0 + 1; yy < y1; ++yy) {
                    for (int xx = x0 + 1; xx < x1; ++xx) {
                        const float ddx = float(xx - vf.x), ddy = float(yy - vf.y);
                        if (ddx * ddx + ddy * ddy > r2) continue;
                        const Material cur = snap[static_cast<std::size_t>((yy - y0) * bw + (xx - x0))];
                        if (cur == Material::VacuumSeed || cur == Material::Adamantite || cur == Material::Grail ||
                            cur == Material::BlackHole || cur == Material::WhiteHole) continue;
                        int neighbors = 0;
                        Material parentMat{};
                        for (int dy = -1; dy <= 1; ++dy) {
                            for (int dx = -1; dx <= 1; ++dx) {
                                if (dx == 0 && dy == 0) continue;
                                const Material nm = snap[static_cast<std::size_t>((yy + dy - y0) * bw + (xx + dx - x0))];
                                if (nm != Material{}) {
                                    ++neighbors;
                                    if (nm != Material::VacuumSeed && nm != Material::BlackHole && nm != Material::WhiteHole)
                                        parentMat = nm;
                                }
                            }
                        }
                        if (cur != Material{}) {
                            if (neighbors < 2 || neighbors > 3) {
                                eraseAt(xx, yy, false);
                            }
                        } else if (neighbors == 3 && parentMat != Material{}) {
                            displaceFreeGasAt(xx, yy, parentMat);
                            spawn(parentMat, xx, yy);
                        }
                    }
                }
                ++visualRevision_;
            }
        }

        // Chaotic miniature hurricane pressure gusts inside the bubble!
        if ((vf.laws & VacuumTurbulence) && (tickCount_ & 1ULL) == 0ULL) {
            for (int k = 0; k < 6; ++k) {
                const float ang = float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi);
                const float rad = std::sqrt(float(double(rng_()) / 4294967296.0)) * vf.radius;
                const int gx = vf.x + int(std::lround(std::cos(ang) * rad));
                const int gy = vf.y + int(std::lround(std::sin(ang) * rad));
                if (!planetoid_.grid.inBounds(gx, gy)) continue;
                const float wa = float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi);
                pressure_.addVelocity(gx, gy, std::cos(wa) * 3.2f, std::sin(wa) * 3.2f);
                pressure_.addPressure(gx, gy, (k & 1) ? 4.0f : -4.0f);
            }
        }

        // Spontaneous Abiogenesis Garden: random flowers/mushrooms/glitter sprout on surfaces!
        if ((vf.laws & VacuumSpontaneousLife) && (tickCount_ % 12ULL) == 0ULL) {
            static constexpr Material wildSeeds[] = {
                Material::RedFlowerSeed, Material::OrangeFlowerSeed, Material::YellowFlowerSeed,
                Material::GreenFlowerSeed, Material::BlueFlowerSeed, Material::PurpleFlowerSeed,
                Material::Spore, Material::GrassSeed, Material::Glitter
            };
            for (int k = 0; k < 4; ++k) {
                const float ang = float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi);
                const float rad = std::sqrt(float(double(rng_()) / 4294967296.0)) * vf.radius;
                const int sx = vf.x + int(std::lround(std::cos(ang) * rad));
                const int sy = vf.y + int(std::lround(std::sin(ang) * rad));
                if (!planetoid_.grid.inBounds(sx, sy) || planetoid_.grid.at(sx, sy) != 0) continue;
                // Only sprout adjacent to a non-gas surface pixel
                bool nearSurface = false;
                for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                    if (const auto* qp = particles_.get(planetoid_.grid.at(sx + d.x, sy + d.y));
                        qp && !isFreeGas(*qp) && qp->material != Material::VacuumSeed) {
                        nearSurface = true; break;
                    }
                }
                if (nearSurface) {
                    spawn(wildSeeds[rng_() % std::size(wildSeeds)], sx, sy);
                }
            }
        }

        // Color-Sort: comb-sort pixels along the seed's random axis (sortDx, sortDy)
        // so mixed terrain rapidly organizes into crisp rainbow/luminance bands!
        if (vf.laws & VacuumColorSort) {
            static constexpr int CombSteps[5] = {8, 4, 2, 1, 1};
            const int step = CombSteps[tickCount_ % 5ULL];
            const int ox = vf.sortDx * step;
            const int oy = vf.sortDy * step;
            const float rMax = vf.radius;
            const float rMax2 = rMax * rMax;
            const auto& handles = particles_.activeHandles();
            const std::size_t nHandles = handles.size();
            const std::size_t stride = (nHandles > 12000) ? 4 : 1;
            const std::size_t start = static_cast<std::size_t>(tickCount_ % stride);
            int swaps = 0;
            for (std::size_t idx = start; idx < nHandles && swaps < 2000; idx += stride) {
                const ParticleHandle h1 = handles[idx];
                if (!h1 || h1 == vf.handle) continue;
                const auto* a = particles_.get(h1);
                if (!a) continue;
                const int sx = a->x(), sy = a->y();
                const float adx = float(sx - vf.x), ady = float(sy - vf.y);
                if (adx * adx + ady * ady > rMax2) continue;
                if (isSolid(a->material) || a->solidGroup != 0 || isFreeGas(*a) ||
                    a->lifeId != 0 || a->membraneId != 0 ||
                    a->material == Material::BlackHole || a->material == Material::WhiteHole ||
                    a->material == Material::VacuumSeed) continue;
                const int nx = sx + ox, ny = sy + oy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const float ndx = float(nx - vf.x), ndy = float(ny - vf.y);
                if (ndx * ndx + ndy * ndy > rMax2) continue;
                const ParticleHandle h2 = planetoid_.grid.at(nx, ny);
                if (!h2 || h2 == h1 || h2 == vf.handle) continue;
                const auto* b = particles_.get(h2);
                if (!b || a->material == b->material) continue;
                if (isSolid(b->material) || b->solidGroup != 0 || isFreeGas(*b) ||
                    b->lifeId != 0 || b->membraneId != 0 ||
                    b->material == Material::BlackHole || b->material == Material::WhiteHole ||
                    b->material == Material::VacuumSeed) continue;
                if (materialColorSortKey(a->material) > materialColorSortKey(b->material)) {
                    if (swapParticles(h1, h2)) ++swaps;
                }
            }
            if (swaps > 0) ++visualRevision_;
        }
    }
    if (prune) {
        std::erase_if(vacuumFields_, [&](const VacuumField& vf) {
            const auto* p = particles_.get(vf.handle);
            return !p || p->material != Material::VacuumSeed;
        });
    }
    if ((anyScrambled || anyInvHeat) && (tickCount_ % 8ULL) == 0ULL) {
        thermalActive_ = true;
        ++thermalRevision_;
    }
}

void Simulation::updateSingularities() {
    if (blackHoleHandles_.empty() && whiteHoleHandles_.empty()) return;
    static constexpr Cell Dirs8[8] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}};

    // 1. Merge adjacent/touching BlackHole pixels (unbounded density) and touching WhiteHole pixels.
    auto mergeSingularityList = [&](std::vector<ParticleHandle>& list, Material mat) {
        bool prune = false;
        for (std::size_t i = 0; i < list.size(); ++i) {
            const ParticleHandle h = list[i];
            auto* p = particles_.get(h);
            if (!p || p->material != mat) { prune = true; continue; }
            const int px = p->x(), py = p->y();
            for (Cell d : Dirs8) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || nh == h) continue;
                auto* q = particles_.get(nh);
                if (!q || q->material != mat) continue;
                Particle* receiver = (p->mass >= q->mass) ? p : q;
                Particle* donor    = (p->mass >= q->mass) ? q : p;
                receiver->mass += donor->mass;
                if (receiver->body == 0 && donor->body != 0) receiver->body = donor->body;
                eraseAt(donor->x(), donor->y());
                prune = true;
                discoveryPending_ = true;
                ++visualRevision_;
                if (donor == p) break;
            }
        }
        if (prune) {
            std::erase_if(list, [&](ParticleHandle h) {
                const auto* p = particles_.get(h);
                return !p || p->material != mat;
            });
        }
    };
    mergeSingularityList(blackHoleHandles_, Material::BlackHole);
    mergeSingularityList(whiteHoleHandles_, Material::WhiteHole);

    auto& grids = planetoid_.field.grids;
    // Map each singularity grid to its primary singularity particle handle.
    auto findSingularityHandle = [&](const GravityGrid& g, Material mat) -> ParticleHandle {
        const auto& list = (mat == Material::BlackHole) ? blackHoleHandles_ : whiteHoleHandles_;
        ParticleHandle best = 0;
        float bestD2 = 1e30f;
        for (ParticleHandle h : list) {
            const auto* p = particles_.get(h);
            if (!p || p->material != mat) continue;
            if (p->body == g.body) return h;
            const float dx = float(p->x() - g.center.x), dy = float(p->y() - g.center.y);
            const float d2 = dx * dx + dy * dy;
            if (d2 < bestD2 && d2 <= 25.0f) { bestD2 = d2; best = h; }
        }
        return best;
    };

    // 2. Black Hole event horizon consumption, wormhole teleportation, proactive unfusing, & spaghettification!
    for (int gi = 0; gi < int(grids.size()); ++gi) {
        auto& g = grids[gi];
        if (!g.isBlackHole) continue;
        const ParticleHandle bhHandle = findSingularityHandle(g, Material::BlackHole);
        auto* bh = particles_.get(bhHandle);
        if (!bh) continue;

        const float eh = g.eventHorizonRadius();
        const int ehCeil = int(std::ceil(eh));
        const float eh2 = eh * eh;
        const int cx = g.center.x, cy = g.center.y;

        // Check if linked to a live White Hole.
        const GravityGrid* linkedWh = nullptr;
        if (g.linkedBody != 0) {
            for (const auto& og : grids) {
                if (og.body == g.linkedBody && og.isWhiteHole) { linkedWh = &og; break; }
            }
            if (!linkedWh) g.linkedBody = 0;
        }

        // 2a. Consume or wormhole-teleport matter inside the Black Hole's event horizon.
        for (int dy = -ehCeil; dy <= ehCeil; ++dy) {
            for (int dx = -ehCeil; dx <= ehCeil; ++dx) {
                if (float(dx * dx + dy * dy) > eh2) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || nh == bhHandle) continue;
                auto* q = particles_.get(nh);
                if (!q) continue;
                if (q->material == Material::BlackHole) {
                    // Merge another Black Hole that fell inside the event horizon!
                    bh->mass += q->mass;
                    eraseAt(nx, ny);
                    discoveryPending_ = true;
                    continue;
                }
                if (q->material == Material::WhiteHole || q->material == Material::Adamantite ||
                    q->material == Material::Grail || q->material == Material::Chronite ||
                    q->material == Material::VacuumSeed) continue;

                if (linkedWh) {
                    // Teleport out of the linked White Hole's event horizon!
                    const float whEh = linkedWh->eventHorizonRadius();
                    const float baseAng = (dx == 0 && dy == 0)
                        ? float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi)
                        : std::atan2(float(dy), float(dx));
                    int outX = -1, outY = -1;
                    float outAng = baseAng;
                    for (int attempt = 0; attempt < 12; ++attempt) {
                        const float ang = baseAng + float(attempt) * 0.52f;
                        const float rOut = whEh + 1.6f + float(attempt % 3);
                        const int tx = int(std::lround(linkedWh->origin().x + std::cos(ang) * rOut));
                        const int ty = int(std::lround(linkedWh->origin().y + std::sin(ang) * rOut));
                        if (planetoid_.grid.inBounds(tx, ty) && planetoid_.grid.at(tx, ty) == 0) {
                            outX = tx; outY = ty; outAng = ang;
                            break;
                        }
                    }
                    if (outX >= 0) {
                        if (q->lifeId != 0) detachFromOrganism(nh, *q);
                        if (q->membraneId != 0) detachFromMembrane(nh, *q);
                        if (q->solidGroup != 0) detachFromSolidGroup(nh, *q);
                        planetoid_.grid.remove(*q, nh);
                        q->place(outX, outY, -1, nullptr);
                        if (planetoid_.grid.insert(*q, nh, -1)) {
                            q->body = 0;
                            q->vx = std::cos(outAng) * 2.2f;
                            q->vy = std::sin(outAng) * 2.2f;
                            q->blockedTicks = 0;
                            planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                            scheduleUnfused(nh, *q);
                            ++visualRevision_;
                        } else {
                            // Fallback if insertion failed
                            particles_.destroy(nh);
                        }
                    }
                } else {
                    // Absorb into Black Hole mass (unbounded density) with inelastic momentum conservation!
                    float qvx = q->vx, qvy = q->vy;
                    if (q->owner >= 0 && q->owner < int(grids.size())) {
                        qvx += float(grids[q->owner].velocity.x) * 0.001f;
                        qvy += float(grids[q->owner].velocity.y) * 0.001f;
                    }
                    const float dm = std::max(0.0f, q->mass);
                    const float oldM = std::max(1.0f, bh->mass);
                    const float newM = oldM + dm;
                    const float keep = oldM / newM;
                    const float add  = dm / newM;
                    g.velocity.x = int(std::lround(float(g.velocity.x) * keep + qvx * 1000.0f * add));
                    g.velocity.y = int(std::lround(float(g.velocity.y) * keep + qvy * 1000.0f * add));
                    g.impulse.x = g.impulse.x * keep + qvx * add;
                    g.impulse.y = g.impulse.y * keep + qvy * add;
                    bh->mass = newM;
                    g.naturalMass = std::max(g.naturalMass, newM);
                    eraseAt(nx, ny, false);
                    ++visualRevision_;
                }
            }
        }

        // 2b. Animals entering the Black Hole's event horizon are consumed or wormhole-teleported!
        for (auto& a : animals_) {
            if (!a.alive) continue;
            float awx = a.localX, awy = a.localY;
            if (a.owner >= 0 && a.owner < int(grids.size())) {
                awx += float(grids[a.owner].local->offset.x);
                awy += float(grids[a.owner].local->offset.y);
            }
            const float adx = awx - g.origin().x, ady = awy - g.origin().y;
            if (adx * adx + ady * ady > eh2) continue;
            if (linkedWh) {
                const float whEh = linkedWh->eventHorizonRadius();
                const float ang = std::atan2(ady, adx);
                a.owner = -1;
                a.localX = std::clamp(linkedWh->origin().x + std::cos(ang) * (whEh + 3.0f), 4.0f, float(planetoid_.grid.width() - 4));
                a.localY = std::clamp(linkedWh->origin().y + std::sin(ang) * (whEh + 3.0f), 4.0f, float(planetoid_.grid.height() - 4));
                a.vx = std::cos(ang) * 2.0f;
                a.vy = std::sin(ang) * 2.0f;
                a.airborne = true;
            } else {
                bh->mass += float(a.adult ? 18 : 6);
                g.naturalMass = std::max(g.naturalMass, bh->mass);
                a.alive = false;
            }
        }

        // 2c. Proactively unfuse solid clusters inside the Black Hole's inner() gravity radius
        //     and apply an active inward tidal pull so nearby powder/liquid visibly streams
        //     into the event horizon instead of just getting carved away.
        const float inR = g.inner();
        const float inR2 = inR * inR;
        if ((tickCount_ & 3ULL) == 0ULL) {
            planetoid_.grid.wakeField(g.center, inR);
        }
        if (!solidClusters_.empty() && (tickCount_ & 3ULL) == 0ULL) {
            bool unfusedAny = false;
            for (auto& c : solidClusters_) {
                if (c.members.empty()) continue;
                const auto* p0 = particles_.get(c.members[0]);
                if (!p0 || p0->material == Material::Strangelet) continue;
                const float ddx = float(p0->x() - cx), ddy = float(p0->y() - cy);
                if (ddx * ddx + ddy * ddy > inR2) continue;
                for (ParticleHandle mh : c.members) {
                    if (auto* mp = particles_.get(mh)) {
                        mp->solidGroup = 0;
                        mp->blockedTicks = 0;
                        planetoid_.grid.layer(mp->owner).disturb(mp->local.x, mp->local.y);
                        scheduleUnfused(mh, *mp);
                    }
                }
                c.members.clear();
                unfusedAny = true;
            }
            if (unfusedAny) {
                std::erase_if(solidClusters_, [](const SolidCluster& c) { return c.members.empty(); });
                scheduleDirty_ = true;
                ++visualRevision_;
            }
        }
        // 2d. Inward gravitational streaming pull + Spaghettification (when enabled) on matter within inner() radius.
        if (inR > eh + 1.0f) {
            const float pullBase = 0.24f + 0.14f * std::min(4.0f, g.rail.strength);
            for (int probe = 0; probe < 72; ++probe) {
                const float ang = float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi);
                const float u = float(double(rng_()) / 4294967296.0);
                const float rad = eh + 0.5f + u * (inR - eh - 0.5f);
                const int px = int(std::lround(g.origin().x + std::cos(ang) * rad));
                const int py = int(std::lround(g.origin().y + std::sin(ang) * rad));
                if (!planetoid_.grid.inBounds(px, py)) continue;
                const ParticleHandle ph = planetoid_.grid.at(px, py);
                if (!ph || ph == bhHandle) continue;
                auto* q = particles_.get(ph);
                if (!q || isSolid(q->material) || q->material == Material::BlackHole ||
                    q->material == Material::WhiteHole || q->membraneId != 0) continue;
                if (g.spaghettify && !isFreeGas(*q) &&
                    q->material != Material::Spaghetti &&
                    q->material != Material::Strangelet &&
                    q->material != Material::Adamantite &&
                    q->material != Material::Grail &&
                    q->material != Material::Chronite &&
                    q->material != Material::VacuumSeed) {
                    if (q->lifeId != 0) detachFromOrganism(ph, *q);
                    if (q->solidGroup != 0) detachFromSolidGroup(ph, *q);
                    if (q->material == Material::Phosphor) phosphorEnergy_.erase(ph);
                    if (isSeedMaterial(q->material)) seedOrigins_.erase(ph);
                    q->material = Material::Spaghetti;
                    q->mass = defaultParticleMass(Material::Spaghetti);
                    q->countdown = -1;
                    q->aux0 = 0;
                    q->aux1 = 0;
                    q->pendingReaction = RxNone;
                    planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, ph, Material::Spaghetti);
                    scheduleUnfused(ph, *q);
                    ++visualRevision_;
                    const std::uint64_t vicBody = (q->body != 0 && q->body != g.body) ? q->body : exclusiveBodyAt(px, py);
                    if (vicBody != 0 && vicBody != g.body) {
                        recordHistory(vicBody, HistoryCategory::Hazard, "blackhole",
                                      "Black hole tidal interaction", float(px), float(py),
                                      240, "Black hole interaction");
                    }
                }
                if (q->solidGroup != 0) continue;
                const float dx = g.origin().x - (float(px) + 0.5f);
                const float dy = g.origin().y - (float(py) + 0.5f);
                const float d = std::hypot(dx, dy);
                if (d < 0.5f) continue;
                const float falloff = 1.0f - (d / inR) * 0.65f;
                const float pull = pullBase * falloff;
                q->vx = std::clamp(q->vx + (dx / d) * pull, -3.5f, 3.5f);
                q->vy = std::clamp(q->vy + (dy / d) * pull, -3.5f, 3.5f);
                q->motionX = std::clamp(q->motionX + (dx / d) * pull * 1.6f, -3.0f, 3.0f);
                q->motionY = std::clamp(q->motionY + (dy / d) * pull * 1.6f, -3.0f, 3.0f);
                q->blockedTicks = 0;
                planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
            }
        }
    }

    // 3. White Hole event horizon exclusion: gently eject any non-singularity matter inside its horizon.
    for (const auto& g : grids) {
        if (!g.isWhiteHole) continue;
        const float eh = g.eventHorizonRadius();
        const int ehCeil = int(std::ceil(eh));
        const float eh2 = eh * eh;
        const int cx = g.center.x, cy = g.center.y;
        for (int dy = -ehCeil; dy <= ehCeil; ++dy) {
            for (int dx = -ehCeil; dx <= ehCeil; ++dx) {
                if (float(dx * dx + dy * dy) > eh2) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) continue;
                auto* q = particles_.get(nh);
                if (!q || q->material == Material::WhiteHole || q->material == Material::BlackHole) continue;
                const float ang = (dx == 0 && dy == 0)
                    ? float((double(rng_()) / 4294967296.0) * 2.0 * std::numbers::pi)
                    : std::atan2(float(dy), float(dx));
                for (int rOff = 1; rOff <= 4; ++rOff) {
                    const int tx = int(std::lround(g.origin().x + std::cos(ang) * (eh + float(rOff))));
                    const int ty = int(std::lround(g.origin().y + std::sin(ang) * (eh + float(rOff))));
                    if (planetoid_.grid.inBounds(tx, ty) && planetoid_.grid.at(tx, ty) == 0) {
                        if (q->solidGroup != 0) detachFromSolidGroup(nh, *q);
                        planetoid_.grid.remove(*q, nh);
                        q->place(tx, ty, -1, nullptr);
                        if (planetoid_.grid.insert(*q, nh, -1)) {
                            q->vx = std::cos(ang) * 1.8f;
                            q->vy = std::sin(ang) * 1.8f;
                            planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                            scheduleUnfused(nh, *q);
                            ++visualRevision_;
                        } else {
                            particles_.destroy(nh);
                        }
                        break;
                    }
                }
            }
        }
    }
}

float Simulation::starstuffTargetTemp(int componentSize) {
    if (componentSize <= 0) return 450.0f;
    if (componentSize < 30) {
        return 450.0f + 1050.0f * std::pow(float(componentSize) / 30.0f, 0.7f);
    }
    // Continuous stellar main-sequence curve:
    //  30 px (tiny red-orange dwarf)  -> 1500 C
    //  60 px (warm orange star)       -> 2350 C
    //  90 px (golden-yellow star)     -> 3030 C
    // 150 px (bright yellow-white)    -> 4260 C
    // 260 px (crisp white star)       -> 6250 C
    // 450+ px (blue-white giant)      -> 9100..9500 C
    const float excess = float(componentSize - 30) / 30.0f;
    return std::min(9500.0f, 1500.0f + 850.0f * std::pow(excess, 0.85f));
}

void Simulation::triggerSupernova(const std::vector<ParticleHandle>& starPixels) {
    if (starPixels.empty()) return;
    double sumX = 0.0, sumY = 0.0;
    int aliveCount = 0;
    struct StarPixelSnap {
        ParticleHandle h;
        int x, y;
        int stage;
    };
    std::vector<StarPixelSnap> snaps;
    snaps.reserve(starPixels.size());
    for (ParticleHandle h : starPixels) {
        const auto* p = particles_.get(h);
        if (!p || !p->alive || p->material != Material::Starstuff) continue;
        sumX += double(p->x());
        sumY += double(p->y());
        ++aliveCount;
        snaps.push_back({h, p->x(), p->y(), p->aux1});
    }
    if (aliveCount == 0) return;
    const float cx = float(sumX / aliveCount);
    const float cy = float(sumY / aliveCount);
    const int icx = int(std::lround(cx));
    const int icy = int(std::lround(cy));

    // 1. Massive shockwave pressure + dazzling blue-white flash + cosmic history record.
    const float sizeScale = std::clamp(float(aliveCount) / 80.0f, 0.5f, 8.0f);
    const float blastP = std::min(1400.0f, 420.0f + float(aliveCount) * 3.5f);
    pressure_.addPressure(icx, icy, blastP);
    for (int dy = -10; dy <= 10; dy += 2) {
        for (int dx = -10; dx <= 10; dx += 2) {
            if (dx == 0 && dy == 0) continue;
            const float d = std::hypot(float(dx), float(dy));
            if (d > 10.5f) continue;
            const int px = icx + dx, py = icy + dy;
            if (!planetoid_.grid.inBounds(px, py)) continue;
            pressure_.addPressure(px, py, blastP * 0.55f);
            pressure_.addVelocity(px, py, (float(dx) / d) * (95.0f + 22.0f * sizeScale),
                                          (float(dy) / d) * (95.0f + 22.0f * sizeScale));
        }
    }
    if (explosiveFlashes_.size() < 320) {
        explosiveFlashes_.push_back({cx + 0.5f, cy + 0.5f, 0, 42,
                                     std::min(220.0f, 75.0f + std::sqrt(float(aliveCount)) * 9.0f), 1});
    }
    recordHistory(exclusiveBodyAt(icx, icy), HistoryCategory::Cosmic, "supernova",
                  "Supernova explosion!", cx, cy, 300, "Supernova explosions");

    // 2. Apocalyptic radial burst of Gamma rays (+50% stronger!), X-rays, UV, visible flash,
    //    and heavy Neutrons, emitted from the outer photosphere rim with a slightly slower primary
    //    wavefront (~0.62x speed) so the blazing shell visibly sweeps across the system!
    //    0.39.4: Dying Scarabs on the star absorb part of the radiation burst (up to 45%)!
    const float starRadius = std::sqrt(float(aliveCount) / std::numbers::pi_v<float>);
    const float emitR = starRadius + 3.5f;
    std::vector<std::size_t> supernovaScarabs;
    for (std::size_t ai = 0; ai < animals_.size(); ++ai) {
        const auto& a = animals_[ai];
        if (!a.alive || a.species != SpeciesId::Scarab) continue;
        float ax = 0.0f, ay = 0.0f;
        animalWorldPos(a, ax, ay);
        const float d2 = (ax - float(cx)) * (ax - float(cx)) + (ay - float(cy)) * (ay - float(cy));
        if (d2 <= (starRadius + 48.0f) * (starRadius + 48.0f)) supernovaScarabs.push_back(ai);
    }
    const float scarabAbsorbFrac = std::min(0.45f, float(supernovaScarabs.size()) * 0.06f);
    const int baseBurst = std::clamp(int(std::lround(2100.0f + float(aliveCount) * 27.0f)), 2100, 13500);
    const int photonBurst = std::max(400, int(std::lround(float(baseBurst) * (1.0f - scarabAbsorbFrac))));
    const float speed = std::max(4.0f, float(settings_.photonSpeed));
    const float phase = float(rng_() % 360U) * 0.017453f;
    const double gammaBaseWt = 1.70 + 0.45 * double(sizeScale);
    for (int i = 0; i < photonBurst && photons_.size() < MaxPhotonPixels; ++i) {
        const float ang = phase + (2.0f * std::numbers::pi_v<float> * float(i)) / float(photonBurst)
                        + (float(int(rng_() % 11U) - 5) * 0.0008f);
        const double ux = std::cos(ang), uy = std::sin(ang);
        const int ex = int(std::lround(cx + ux * emitR));
        const int ey = int(std::lround(cy + uy * emitR));
        // Primary wavefront sweeps smoothly at ~0.58..0.72x photonSpeed so the expanding ring is dramatic & legible.
        const double waveSpeed = double(speed) * (0.58 + 0.14 * (double(rng_() % 100U) / 100.0));
        const double vx = ux * waveSpeed;
        const double vy = uy * waveSpeed;
        const unsigned roll = rng_() % 100U;
        double wl = 220.0;
        double wt = 24.0;
        if (roll < 54U) {
            // Fierce Gamma-ray wavefront (< 0.01 nm, white) — vaporizes nearby planets!
            wl = 0.0045 + 0.0050 * (double(rng_() % 1000U) / 1000.0);
            wt = gammaBaseWt;
        } else if (roll < 80U) {
            // Blinding X-ray shell (0.15..5.0 nm, neon green)
            wl = 0.15 + 4.85 * (double(rng_() % 1000U) / 1000.0);
            wt = 11.0 + 4.0 * double(sizeScale);
        } else if (roll < 93U) {
            // Intense UV (50..300 nm, magenta)
            wl = 50.0 + 250.0 * (double(rng_() % 1000U) / 1000.0);
            wt = 48.0 + 14.0 * double(sizeScale);
        } else {
            // Dazzling blue-white visible flash (420..560 nm)
            wl = 420.0 + 140.0 * (double(rng_() % 1000U) / 1000.0);
            wt = 64.0;
        }
        spawnPhoton(ex, ey, vx, vy, wl, wt);
    }
    const int neutronBurst = std::clamp(240 + aliveCount * 4, 240, 1400);
    for (int i = 0; i < neutronBurst && photons_.size() < MaxPhotonPixels; ++i) {
        const float ang = phase + 0.02f + (2.0f * std::numbers::pi_v<float> * float(i)) / float(neutronBurst);
        const double ux = std::cos(ang), uy = std::sin(ang);
        const int ex = int(std::lround(cx + ux * emitR));
        const int ey = int(std::lround(cy + uy * emitR));
        const double nSpeed = double(speed) * (0.52 + 0.16 * (double(rng_() % 100U) / 100.0));
        const double vx = ux * nSpeed;
        const double vy = uy * nSpeed;
        int delta = int(rng_() % 19U) - 9;
        if (delta == 0) delta = (rng_() & 1U) ? 1 : -1;
        const int charges = 10 + int(rng_() % 15U);
        spawnNeutron(ex, ey, vx, vy, delta, charges);
    }

    // 3. Nucleosynthesis ejecta: transform each Starstuff pixel into stage-biased elements
    //    plus extra outward-flung ejecta pixels so mass is roughly conserved into an expanding nebula!
    auto pickEjectaMat = [&](int stage) -> Material {
        const unsigned r = rng_() % 100U;
        switch (static_cast<StarFuel>(stage)) {
            case StarFuel::Pure:
            case StarFuel::Hydrogen:
                if (r < 42U) return Material::Hydrogen;
                if (r < 72U) return Material::Helium;
                if (r < 86U) return Material::Oxygen;
                if (r < 95U) return Material::Carbon;
                return Material::Steam;
            case StarFuel::Helium:
            case StarFuel::Carbon:
                if (r < 28U) return Material::Helium;
                if (r < 56U) return Material::Carbon;
                if (r < 76U) return Material::Oxygen;
                if (r < 88U) return Material::Nitrogen;
                if (r < 95U) return Material::Sulfur;
                return Material::Methane;
            case StarFuel::Oxygen:
            case StarFuel::Silicon:
                if (r < 16U) return Material::Oxygen;
                if (r < 34U) return Material::GaseousRock;
                if (r < 48U) return Material::GaseousQuartz;
                if (r < 60U) return Material::GaseousSulfur;
                if (r < 72U) return Material::GaseousIron;
                if (r < 82U) return Material::GaseousMercury;
                if (r < 90U) return Material::GaseousGallium;
                if (r < 96U) return Material::MoltenPhosphor;
                return Material::GaseousGold;
            case StarFuel::Iron:
            default:
                // Exciting r-process heavy-element & exotic nucleosynthesis!
                if (r < 18U) return Material::GaseousGold;
                if (r < 34U) return Material::GaseousPlatinum;
                if (r < 48U) return Material::GaseousPlutonium;
                if (r < 60U) return Material::GaseousLead;
                if (r < 70U) return Material::GaseousIron;
                if (r < 78U) return Material::GaseousMercury;
                if (r < 88U) return Material::GaseousGallium;
                if (r < 90U) return Material::Iridium;
                if (r < 92U) return Material::Osmium;
                if (r < 95U) return Material::Calorite;
                if (r < 98U) return Material::Bremsstrahlite;
                return Material::Glitter;
        }
    };

    const float starMassPerPx = defaultParticleMass(Material::Starstuff);
    const int maxExtraTotal = std::min(700, aliveCount * 4);
    int extraSpawned = 0;

    // Sort star pixels from outer rim inward so homologous outward dispersal never self-blocks!
    std::sort(snaps.begin(), snaps.end(), [&](const StarPixelSnap& a, const StarPixelSnap& b) {
        const float da = (float(a.x) - cx) * (float(a.x) - cx) + (float(a.y) - cy) * (float(a.y) - cy);
        const float db = (float(b.x) - cx) * (float(b.x) - cx) + (float(b.y) - cy) * (float(b.y) - cy);
        return da > db;
    });

    for (const auto& s : snaps) {
        auto* p = particles_.get(s.h);
        if (!p || !p->alive || p->material != Material::Starstuff) continue;
        float dx = float(s.x) - cx;
        float dy = float(s.y) - cy;
        float dist = std::hypot(dx, dy);
        if (dist < 0.25f) {
            const float a = float(rng_() % 360U) * 0.017453f;
            dx = std::cos(a); dy = std::sin(a); dist = 1.0f;
        }
        const float ux = dx / dist, uy = dy / dist;
        const Material primaryMat = pickEjectaMat(s.stage);
        // Smooth radial escape velocity: gases coast via Gas.cpp ballistic velocity (0.985/tick decay
        // -> 300-600+ px expanding supernova ring), while non-gas debris flies outward via advanceDebris!
        const float ejSpeed = isGas(primaryMat)
            ? (4.2f + float(rng_() % 22U) * 0.14f + std::min(3.0f, sizeScale * 0.5f))
            : (2.8f + float(rng_() % 22U) * 0.12f + std::min(2.0f, sizeScale * 0.35f));
        const float ejectTemp = 5400.0f + float(rng_() % 3800U);

        planetoid_.grid.remove(*p, s.h);
        int placeX = s.x, placeY = s.y;
        const int expandBase = int(std::lround(dist * 2.4f + 5.0f));
        for (int rOff = expandBase; rOff <= expandBase + 36; rOff += 2) {
            const int tx = int(std::lround(cx + ux * float(rOff)));
            const int ty = int(std::lround(cy + uy * float(rOff)));
            if (planetoid_.grid.inBounds(tx, ty) && planetoid_.grid.at(tx, ty) == 0) {
                placeX = tx; placeY = ty;
                break;
            }
        }
        p->material = primaryMat;
        p->mass = defaultParticleMass(primaryMat);
        p->body = 0; // Sever lineage from the destroyed star's GravityGrid so its name/body never survives!
        p->aux0 = 0;
        p->aux1 = 0;
        p->countdown = 0;
        p->temperature = std::min(MaxTemperature, ejectTemp);
        p->carryX = p->carryY = p->motionX = p->motionY = 0.0f;
        p->vx = ux * ejSpeed;
        p->vy = uy * ejSpeed;
        p->place(placeX, placeY, -1, nullptr);
        if (isGas(primaryMat)) initGasState(*p);
        if (!planetoid_.grid.insert(*p, s.h, -1)) {
            particles_.destroy(s.h);
            continue;
        }
        if (primaryMat == Material::Plutonium || primaryMat == Material::GaseousPlutonium) plutoniumHandles_.push_back(s.h);
        else if (primaryMat == Material::Bremsstrahlite) {
            p->countdown = 120 + int(rng_() % 180U);
            p->aux0 = 50 + int(rng_() % 60U);
            radioactiveHandles_.push_back(s.h);
        }
        planetoid_.grid.disturb(placeX, placeY, -1);
        planetoid_.grid.markThermalDirty(placeX, placeY, -1);
        scheduleUnfused(s.h, *p);

        // Roughly conserve the dense Starstuff mass (34.0) by spawning extra outward-flung ejecta pixels
        // across the expanding shock shell (heavier metals need 0 extra; lighter ones spawn 2-4).
        float remMass = starMassPerPx - p->mass;
        int extrasForThis = 0;
        while (remMass > 2.0f && extrasForThis < 4 && extraSpawned < maxExtraTotal) {
            const Material em = pickEjectaMat(s.stage);
            const float emMass = defaultParticleMass(em);
            const float spreadAng = std::atan2(uy, ux) + (float(int(rng_() % 61U) - 30) * 0.017453f);
            bool placed = false;
            for (int rOff = expandBase + 6; rOff <= expandBase + 46; rOff += 3) {
                const int tx = int(std::lround(cx + std::cos(spreadAng) * float(rOff)));
                const int ty = int(std::lround(cy + std::sin(spreadAng) * float(rOff)));
                if (!planetoid_.grid.inBounds(tx, ty) || planetoid_.grid.at(tx, ty) != 0) continue;
                if (spawn(em, tx, ty)) {
                    const ParticleHandle eh = planetoid_.grid.at(tx, ty);
                    if (auto* ep = particles_.get(eh)) {
                        if (ep->owner != -1) planetoid_.grid.transfer(*ep, eh, -1);
                        ep->body = 0;
                        ep->temperature = std::min(MaxTemperature, 5000.0f + float(rng_() % 3800U));
                        const float extraSpd = isGas(em)
                            ? (4.8f + float(rng_() % 20U) * 0.14f + std::min(3.0f, sizeScale * 0.5f))
                            : (3.2f + float(rng_() % 20U) * 0.12f + std::min(2.0f, sizeScale * 0.35f));
                        ep->vx = std::cos(spreadAng) * extraSpd;
                        ep->vy = std::sin(spreadAng) * extraSpd;
                        planetoid_.grid.markThermalDirty(tx, ty, ep->owner);
                        scheduleUnfused(eh, *ep);
                    }
                    ++extrasForThis;
                    ++extraSpawned;
                    placed = true;
                    break;
                }
            }
            if (!placed) break;
            remMass -= std::max(4.0f, emMass);
        }
    }
    // 0.39.4 Kill Scarabs caught in the supernova after the star itself is destroyed so their bodies
    // (which absorbed part of the radiation burst above) turn into Gold!
    for (std::size_t ai : supernovaScarabs) {
        if (ai < animals_.size() && animals_[ai].alive) {
            killAnimal(animals_[ai], "Supernova radiation shield");
        }
    }
    // Zero out the exploding star's old GravityGrid immediately and sever body lineage
    // on all particles that belonged to it so the destroyed star's gravity field & name NEVER survive!
    std::vector<std::uint64_t> deadBodyIds;
    for (auto& g : planetoid_.field.grids) {
        if (g.natural() && std::hypot(float(g.center.x) - cx, float(g.center.y) - cy) < std::max(70.0f, starRadius * 3.0f)) {
            g.rail.strength = 0.0f;
            g.stop();
            if (g.body != 0) deadBodyIds.push_back(g.body);
        }
    }
    if (!deadBodyIds.empty()) {
        for (auto& slot : particles_.slots()) {
            if (!slot.alive || slot.body == 0) continue;
            for (std::uint64_t bid : deadBodyIds) {
                if (slot.body == bid) { slot.body = 0; break; }
            }
        }
    }
    ++thermalRevision_;
    thermalActive_ = true;
    ++visualRevision_;
}

void Simulation::updateStarstuff() {
    if (starstuffHandles_.empty()) return;
    const bool doBfs = ((tickCount_ & 15ULL) == 0ULL);
    const bool doStep = ((tickCount_ & 3ULL) == 0ULL);
    if (!doBfs && !doStep) return;

    constexpr Cell Dirs4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    std::vector<std::vector<ParticleHandle>> pendingSupernovas;

    if (doBfs) {
        // Prune dead / transmuted entries once every 16 ticks.
        std::erase_if(starstuffHandles_, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || !p->alive || p->material != Material::Starstuff;
        });
        if (starstuffHandles_.empty()) return;

        // Connected-component BFS over Starstuff pixels (8-connected) so un-accreted
        // clouds or split fragments reflect their own component size, not gravicenter mass.
        std::unordered_set<ParticleHandle> visited;
        visited.reserve(starstuffHandles_.size() * 2U);
        std::vector<ParticleHandle> queue;
        queue.reserve(256);

        for (ParticleHandle startH : starstuffHandles_) {
            if (visited.count(startH)) continue;
            const auto* sp = particles_.get(startH);
            if (!sp || !sp->alive || sp->material != Material::Starstuff) continue;

            queue.clear();
            queue.push_back(startH);
            visited.insert(startH);
            for (std::size_t qi = 0; qi < queue.size(); ++qi) {
                const auto* cp = particles_.get(queue[qi]);
                if (!cp) continue;
                const int cx = cp->x(), cy = cp->y();
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = cx + dx, ny = cy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                        if (!nh || visited.count(nh)) continue;
                        const auto* np = particles_.get(nh);
                        if (np && np->alive && np->material == Material::Starstuff) {
                            visited.insert(nh);
                            queue.push_back(nh);
                        }
                    }
                }
            }

            const int totalPx = int(queue.size());
            // Loose stray Starstuff (< 15 px) slowly decays into CosmicDust after ~900 ticks (~15 s),
            // slow enough that pouring fresh Starstuff into a star never decays mid-stream!
            if (totalPx < 15) {
                for (ParticleHandle ch : queue) {
                    auto* cp = particles_.get(ch);
                    if (!cp || !cp->alive || cp->material != Material::Starstuff) continue;
                    cp->countdown += 16;
                    if (cp->countdown >= 900) {
                        cp->material = Material::CosmicDust;
                        cp->mass = defaultParticleMass(Material::CosmicDust);
                        cp->aux0 = 1 + int(rng_() % 12600U);
                        cp->aux1 = 0;
                        cp->countdown = 0;
                        radioactiveHandles_.push_back(ch);
                        planetoid_.grid.layer(cp->owner).replace(cp->local.x, cp->local.y, ch, Material::CosmicDust);
                        planetoid_.grid.disturb(cp->x(), cp->y(), cp->owner);
                        ++visualRevision_;
                    } else {
                        cp->aux0 = int(std::lround(starstuffTargetTemp(totalPx)));
                    }
                }
                continue;
            }

            // Compute weighted effective heat size (H=1.0 -> He=0.78 -> C=0.58 -> O=0.38 -> Si=0.18 -> Fe=0.0)
            // and count Iron ash pixels for supernova collapse check.
            float effSize = 0.0f;
            int ironPx = 0;
            for (ParticleHandle ch : queue) {
                auto* cp = particles_.get(ch);
                if (!cp || !cp->alive) continue;
                cp->countdown = 0; // safely part of a star
                effSize += starFuelHeatWeight(cp->aux1);
                if (cp->aux1 == static_cast<int>(StarFuel::Iron)) ++ironPx;
            }

            // Core-collapse Supernova trigger: star >= 30 px and >= 35% dead Iron core (at least 12 Iron px)!
            if (totalPx >= 30 && ironPx >= 12 && (float(ironPx) / float(totalPx)) >= 0.35f) {
                pendingSupernovas.push_back(queue);
                continue;
            }

            const float targetF = starstuffTargetTemp(int(std::lround(effSize)));
            const int targetC = int(std::lround(targetF));

            // 0.39.3 Progressive stellar nucleosynthesis (H -> He -> C -> O -> Si -> Fe):
            // 10x slower with uniform per-stage duration (~5,000-13,000 ticks/stage depending on star temp),
            // faster in the interior core than on the outer surface!
            const float tempFactor = std::clamp((targetF - 1000.0f) / 3000.0f, 0.35f, 2.5f);
            const float baseBurnProb = 0.0012f * tempFactor; // ~0.12%..0.30% per 16 ticks (~5k-13k ticks/stage)
            for (ParticleHandle ch : queue) {
                auto* cp = particles_.get(ch);
                if (!cp || !cp->alive) continue;
                cp->aux0 = targetC;
                if (cp->aux1 >= static_cast<int>(StarFuel::Hydrogen) &&
                    cp->aux1 < static_cast<int>(StarFuel::Iron)) {
                    // Interior pixels (4 cardinal Starstuff neighbors) fuse ~2x faster than surface pixels.
                    int starNeighbors = 0;
                    const int px = cp->x(), py = cp->y();
                    for (Cell d : Dirs4) {
                        const int nx = px + d.x, ny = py + d.y;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* nq = particles_.get(planetoid_.grid.at(nx, ny));
                            nq && nq->material == Material::Starstuff) ++starNeighbors;
                    }
                    const float coreMult = (starNeighbors == 4) ? 1.8f : 0.65f;
                    const unsigned thresh = static_cast<unsigned>(std::clamp(baseBurnProb * coreMult * 100000.0f, 1.0f, 95000.0f));
                    if ((rng_() % 100000U) < thresh) {
                        cp->aux1 += 1;
                        ++visualRevision_;
                    }
                }
            }
        }
    }

    // Detonate any stars whose Iron core exceeded the collapse threshold!
    for (const auto& starPx : pendingSupernovas) {
        triggerSupernova(starPx);
    }

    if (doStep) {
        bool anyHeated = false;
        const std::size_t count = starstuffHandles_.size();
        for (std::size_t i = 0; i < count; ++i) {
            const ParticleHandle h = starstuffHandles_[i];
            auto* p = particles_.get(h);
            if (!p || !p->alive || p->material != Material::Starstuff) continue;

            // 1. Smooth thermal relaxation toward connected-component target temperature.
            const float target = (p->aux0 > 0) ? float(p->aux0) : 1500.0f;
            const float diff = target - p->temperature;
            if (std::abs(diff) > 1.5f) {
                p->temperature = std::clamp(p->temperature + diff * 0.14f, MinTemperature, MaxTemperature);
                planetoid_.grid.markThermalDirty(p->x(), p->y(), p->owner);
                anyHeated = true;
            }

            // 2. Surface accretion / stoking (0.39.3): adjacent non-Starstuff matter is absorbed and
            //    converted into Starstuff (<fuel>) at 1:20 (5%) for gases and 1:10 (10%) for solids/liquids,
            //    so stray asteroids don't prematurely trigger supernovas while intentional stoking still works!
            const int px = p->x(), py = p->y();
            for (Cell d : Dirs4) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) continue;
                auto* q = particles_.get(nh);
                if (!q || !q->alive || q->material == Material::Starstuff) continue;
                if (isSolid(q->material) || q->material == Material::BlackHole ||
                    q->material == Material::WhiteHole || q->material == Material::VacuumSeed ||
                    q->material == Material::Strangelet || q->material == Material::Chronite ||
                    q->material == Material::Lightning || q->material == Material::Coral ||
                    q->material == Material::CoralFragment || isAntimatter(q->material)) continue;

                // Gentle per-4-tick uptake chance so fuel streams smoothly into the star surface
                if ((rng_() % 100U) >= 45U) continue;
                const Material qMat = q->material;
                const StarFuel fuel = materialToStarFuel(qMat);
                const unsigned convertPct = isGas(qMat) ? 5U : 10U; // 1:20 for gases, 1:10 for solids/liquids/dust

                if (q->lifeId != 0) detachFromOrganism(nh, *q);
                if (q->membraneId != 0) detachFromMembrane(nh, *q);
                if (q->solidGroup != 0) detachFromSolidGroup(nh, *q);

                if ((rng_() % 100U) < convertPct) {
                    q->material = Material::Starstuff;
                    q->mass = defaultParticleMass(Material::Starstuff);
                    q->aux0 = p->aux0;
                    q->aux1 = static_cast<int>(fuel);
                    q->countdown = 0;
                    q->temperature = p->temperature;
                    q->compressed = false;
                    planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, nh, Material::Starstuff);
                    planetoid_.grid.disturb(nx, ny, q->owner);
                    planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                    starstuffHandles_.push_back(nh);
                    ++visualRevision_;
                } else {
                    eraseAt(nx, ny);
                }
                break; // at most 1 neighbor absorbed per star pixel per 4 ticks
            }

            // 3. Liquid-like circular onion-shell stratification:
            //    Check all 8 neighbors and flow into whichever lighter-shell Starstuff neighbor
            //    has the strictly smallest radial distance r^2 to the star's center, flattening
            //    any bumps into smooth concentric round liquid shells (Iron core -> Si -> O -> C -> He -> H)!
            const int myRank = starFuelShellRank(p->aux1);
            if (myRank > 1) {
                float cx = 0.0f, cy = 0.0f;
                bool hasCenter = false;
                if (p->owner >= 0 && p->owner < int(planetoid_.field.grids.size())) {
                    const auto& g = planetoid_.field.grids[static_cast<std::size_t>(p->owner)];
                    cx = g.position().x;
                    cy = g.position().y;
                    hasCenter = true;
                } else {
                    const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
                    if (g.strength > 0.01f) {
                        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                        cx = float(px) + (g.x / gm) * 8.0f;
                        cy = float(py) + (g.y / gm) * 8.0f;
                        hasCenter = true;
                    }
                }
                if (hasCenter) {
                    const float myR2 = (float(px) - cx) * (float(px) - cx) + (float(py) - cy) * (float(py) - cy);
                    float bestR2 = myR2 - 0.05f;
                    ParticleHandle bestH = 0;
                    for (int dy = -1; dy <= 1; ++dy) {
                        for (int dx = -1; dx <= 1; ++dx) {
                            if (dx == 0 && dy == 0) continue;
                            const int tx = px + dx, ty = py + dy;
                            if (!planetoid_.grid.inBounds(tx, ty)) continue;
                            const ParticleHandle th = planetoid_.grid.at(tx, ty);
                            if (!th || th == h) continue;
                            const auto* tq = particles_.get(th);
                            if (!tq || !tq->alive || tq->material != Material::Starstuff) continue;
                            if (starFuelShellRank(tq->aux1) >= myRank) continue;
                            const float r2 = (float(tx) - cx) * (float(tx) - cx) + (float(ty) - cy) * (float(ty) - cy);
                            if (r2 < bestR2) {
                                bestR2 = r2;
                                bestH = th;
                            }
                        }
                    }
                    if (bestH) {
                        swapParticles(h, bestH);
                        ++visualRevision_;
                    }
                }
            }
        }
        if (anyHeated) {
            ++thermalRevision_;
            thermalActive_ = true;
        }
    }
}

} // namespace sim
