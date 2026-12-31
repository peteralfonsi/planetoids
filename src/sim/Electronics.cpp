#include "Simulation.hpp"
#include "Movement.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_set>

namespace sim {
using namespace movement;

bool Simulation::spawnLightningBolt(int x, int y, int brushRadius, float targetX, float targetY, float intensity, bool noPressure, std::uint32_t sourceSolidGroup) {
    if (!planetoid_.grid.inBounds(x, y)) return false;

    auto randF = [&](float lo, float hi) {
        const float u = float(rng_() & 0xFFFFFFU) / float(0x1000000U);
        return lo + (hi - lo) * u;
    };
    const bool miniArc = (brushRadius <= 0);
    const float len = miniArc ? randF(7.0f, 13.0f) : std::clamp(22.0f + float(brushRadius) * 4.5f, 24.0f, 160.0f);
    auto isConductor = [](Material m) {
        return m == Material::Iron || m == Material::Gold || m == Material::Platinum ||
               m == Material::Lead || m == Material::Mercury || m == Material::Brine ||
               m == Material::Chaff || m == Material::Osmium || m == Material::Iridium ||
               m == Material::MoltenIron || m == Material::MoltenGold || m == Material::MoltenLead;
    };

    float dirX = 0.0f, dirY = 1.0f;
    float boltLen = len;
    if (targetX >= 0.0f && targetY >= 0.0f) {
        const float dx = targetX - float(x), dy = targetY - float(y);
        const float d = std::hypot(dx, dy);
        if (d > 1.0f) { dirX = dx / d; dirY = dy / d; boltLen = std::min(d, 220.0f); }
    } else {
        const FieldSample g = gravityAt(float(x) + 0.5f, float(y) + 0.5f);
        bool hasDir = false;
        if (g.strength > 0.01f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            dirX = g.x / gm;
            dirY = g.y / gm;
            hasDir = true;
            // Scan ahead in a +-42 deg cone for metallic conductors (natural lightning rod attraction!)
            float bestScore = 1e18f;
            float bestTX = 0.0f, bestTY = 0.0f;
            bool foundCond = false;
            const int scanR = int(std::min(len * 1.15f, 140.0f));
            for (int r = 6; r <= scanR; r += 4) {
                for (int aIdx = -5; aIdx <= 5; ++aIdx) {
                    const float off = float(aIdx) * 0.145f;
                    const float c = std::cos(off), s = std::sin(off);
                    const float rx = dirX * c - dirY * s;
                    const float ry = dirX * s + dirY * c;
                    const int sx = x + int(std::lround(rx * float(r)));
                    const int sy = y + int(std::lround(ry * float(r)));
                    if (!planetoid_.grid.inBounds(sx, sy)) continue;
                    const auto* q = particles_.get(planetoid_.grid.at(sx, sy));
                    if (q && isConductor(q->material)) {
                        const float score = float(r) * (1.0f + std::abs(off) * 0.5f);
                        if (score < bestScore) {
                            bestScore = score;
                            bestTX = float(sx);
                            bestTY = float(sy);
                            foundCond = true;
                        }
                    }
                }
            }
            if (foundCond) {
                const float dx = bestTX - float(x), dy = bestTY - float(y);
                const float d = std::max(1.0f, std::hypot(dx, dy));
                dirX = dx / d; dirY = dy / d;
                boltLen = std::max(boltLen, d + 4.0f);
            } else {
                const float jitter = randF(-0.24f, 0.24f);
                const float c = std::cos(jitter), s = std::sin(jitter);
                const float nx = dirX * c - dirY * s;
                const float ny = dirX * s + dirY * c;
                dirX = nx; dirY = ny;
            }
        }
        if (!hasDir) {
            // Zero-G space: aim toward nearest non-gas matter within reach, or random 360 deg heading.
            const float ang = randF(0.0f, 2.0f * std::numbers::pi_v<float>);
            dirX = std::cos(ang); dirY = std::sin(ang);
            float bestD2 = len * len;
            for (int aIdx = 0; aIdx < 24; ++aIdx) {
                const float a = (2.0f * std::numbers::pi_v<float> * float(aIdx)) / 24.0f;
                const float ax = std::cos(a), ay = std::sin(a);
                for (int r = 8; r <= int(len); r += 6) {
                    const int sx = x + int(std::lround(ax * float(r)));
                    const int sy = y + int(std::lround(ay * float(r)));
                    if (!planetoid_.grid.inBounds(sx, sy)) break;
                    const auto* q = particles_.get(planetoid_.grid.at(sx, sy));
                    if (q && !isFreeGas(*q) && q->material != Material::Lightning) {
                        const float d2 = float(r * r);
                        if (d2 < bestD2) { bestD2 = d2; dirX = ax; dirY = ay; }
                        break;
                    }
                }
            }
        }
    }

    LightningBolt bolt;
    bolt.intensity = std::clamp(intensity, 0.1f, 2.0f);
    bolt.noPressure = noPressure;
    bolt.sourceSolidGroup = sourceSolidGroup;
    bolt.leaderSteps = miniArc ? 2 : std::clamp(3 + int(boltLen / 50.0f), 3, 5);
    bolt.maxAge = miniArc ? 7 : (bolt.leaderSteps + 10);

    // Helper: build a jagged polyline branch and optionally spawn sub-branches recursively.
    auto buildBranch = [&](auto&& self, float sx, float sy, float bx, float by,
                           float branchLen, std::uint8_t depth, int startStep) -> void {
        const float segLen = miniArc ? randF(2.5f, 4.0f)
                           : (depth == 0) ? randF(4.8f, 7.2f)
                           : (depth == 1) ? randF(4.0f, 6.2f)
                                          : randF(3.2f, 4.8f);
        const int numSegs = std::clamp(int(std::round(branchLen / segLen)), 2, 26);
        const float goalX = sx + bx * branchLen;
        const float goalY = sy + by * branchLen;
        float cx = sx, cy = sy;
        float zigSign = (rng_() & 1U) ? 1.0f : -1.0f;
        int forksMade = 0;
        const int maxForks = miniArc ? (depth == 0 ? 1 : 0)
                           : (depth == 0) ? std::clamp(2 + int(branchLen / 28.0f), 2, 5)
                           : (depth == 1) ? 2 : 0;

        for (int i = 0; i < numSegs; ++i) {
            const float tNext = float(i + 1) / float(numSegs);
            const float remX = goalX - cx, remY = goalY - cy;
            const float remD = std::max(1.0f, std::hypot(remX, remY));
            const float stepD = remD / float(numSegs - i);
            const float hx = remX / remD, hy = remY / remD;
            const float px = -hy, py = hx; // perpendicular

            // Sharp alternating zigzag kinks (tapering off at final tip so main bolt hits target cleanly)
            const float kinkScale = (i + 1 == numSegs) ? 0.15f : 1.0f;
            const float amp = (miniArc ? randF(0.9f, 2.0f) : ((depth == 0) ? randF(2.2f, 5.2f) : randF(1.6f, 3.8f))) * kinkScale;
            if ((rng_() % 100U) < 68U) zigSign = -zigSign;
            const float nx = cx + hx * stepD + px * (zigSign * amp);
            const float ny = cy + hy * stepD + py * (zigSign * amp);

            const int stepIdx = std::clamp(
                startStep + int(std::floor(tNext * float(bolt.leaderSteps - startStep) * 0.99f)),
                startStep, bolt.leaderSteps - 1);
            bolt.segments.push_back({cx, cy, nx, ny, depth, static_cast<std::uint8_t>(stepIdx), true});

            // Spawn forks off interior vertices
            if (depth < 2 && forksMade < maxForks && i >= 1 && i < numSegs - 1) {
                const float fracAlong = float(i) / float(numSegs);
                const unsigned forkChance = (depth == 0) ? 38U : 32U;
                if (fracAlong >= 0.15f && fracAlong <= 0.82f && (rng_() % 100U) < forkChance) {
                    const float side = (forksMade & 1) ? 1.0f : -1.0f;
                    const float forkAng = side * randF(0.42f, 0.85f);
                    const float fc = std::cos(forkAng), fs = std::sin(forkAng);
                    const float fdx = hx * fc - hy * fs;
                    const float fdy = hx * fs + hy * fc;
                    const float fLen = miniArc ? randF(4.0f, 7.0f)
                        : (depth == 0)
                        ? std::max(10.0f, branchLen * (1.0f - fracAlong) * randF(0.38f, 0.65f))
                        : randF(7.0f, 15.0f);
                    self(self, nx, ny, fdx, fdy, fLen, static_cast<std::uint8_t>(depth + 1), stepIdx);
                    ++forksMade;
                }
            }
            cx = nx; cy = ny;
        }
    };

    buildBranch(buildBranch, float(x) + 0.5f, float(y) + 0.5f, dirX, dirY, boltLen, 0, 0);
    lightningBolts_.push_back(std::move(bolt));
    ++visualRevision_;
    return true;
}

void Simulation::updateLightning() {
    if (lightningBolts_.empty() && lightningHandles_.empty()) return;

    // 1. Advance stepped-leader bolts from source -> tips, rasterizing Material::Lightning pixels
    //    and applying heat + pressure + fulgurite + atmosphere-checked ignition on matter contact!
    for (auto& bolt : lightningBolts_) {
        if (bolt.age < bolt.leaderSteps) {
            for (std::size_t si = 0; si < bolt.segments.size(); ++si) {
                auto& seg = bolt.segments[si];
                if (!seg.active || int(seg.step) != bolt.age) continue;
                const float dx = seg.x1 - seg.x0, dy = seg.y1 - seg.y0;
                const int steps = std::max(1, int(std::ceil(std::max(std::abs(dx), std::abs(dy)))));
                bool hitSolid = false;
                for (int s = 0; s <= steps; ++s) {
                    const float u = float(s) / float(steps);
                    const int px = int(std::floor(seg.x0 + dx * u));
                    const int py = int(std::floor(seg.y0 + dy * u));
                    if (!planetoid_.grid.inBounds(px, py)) break;

                    const ParticleHandle occ = planetoid_.grid.at(px, py);
                    if (occ) {
                        auto* q = particles_.get(occ);
                        if (q && q->material == Material::Lightning) continue;
                        if (q && !isFreeGas(*q)) {
                            const bool isMini = (bolt.leaderSteps <= 2);
                            const float inten = bolt.intensity;
                            // Matter strike: intense heat (wakes & auto-ignites flammables in O2!)
                            // + thunderclap pressure + Sand -> Glass fulgurite!
                            if (q->material != Material::Cryolite) {
                                const float baseT = isMini ? 380.0f : (seg.depth == 0 ? 850.0f : 420.0f);
                                const float addT = baseT * (0.45f + 0.55f * inten);
                                q->temperature = std::min(MaxTemperature, q->temperature + addT);
                                planetoid_.grid.markThermalDirty(px, py, q->owner);
                                planetoid_.grid.disturb(px, py, q->owner);
                            }
                            if (!isMini && q->material == Material::Sand && q->lifeId == 0 && (rng_() % 100U) < static_cast<unsigned>(45.0f * inten)) {
                                q->material = Material::Glass;
                                q->mass = defaultParticleMass(Material::Glass);
                                planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, occ, Material::Glass);
                                planetoid_.grid.disturb(px, py, q->owner);
                            }
                            const float splashHeat = (isMini ? 110.0f : ((seg.depth == 0) ? 280.0f : 140.0f)) * (0.40f + 0.60f * inten);
                            for (int ndy = -1; ndy <= 1; ++ndy) {
                                for (int ndx = -1; ndx <= 1; ++ndx) {
                                    if (ndx == 0 && ndy == 0) continue;
                                    const int nx = px + ndx, ny = py + ndy;
                                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                    if (auto* nq = particles_.get(planetoid_.grid.at(nx, ny));
                                        nq && nq->material != Material::Cryolite && nq->material != Material::Lightning) {
                                        nq->temperature = std::min(MaxTemperature, nq->temperature + splashHeat);
                                        planetoid_.grid.markThermalDirty(nx, ny, nq->owner);
                                        planetoid_.grid.disturb(nx, ny, nq->owner);
                                    }
                                }
                            }
                            const float blastP = (isMini ? 6.0f : ((seg.depth == 0) ? 34.0f : 14.0f)) * (inten * inten * 0.7f + inten * 0.3f);
                            if (!bolt.noPressure) pressure_.addPressure(px, py, blastP);
                            if (seg.depth == 0) {
                                if (!isMini && !bolt.noPressure) {
                                    const float velMag = 8.0f * inten * inten;
                                    for (int ndy = -1; ndy <= 1; ++ndy) {
                                        for (int ndx = -1; ndx <= 1; ++ndx) {
                                            if (ndx == 0 && ndy == 0) continue;
                                            const float inv = 1.0f / std::hypot(float(ndx), float(ndy));
                                            pressure_.addVelocity(px + ndx * PressureGrid::CellSize,
                                                                  py + ndy * PressureGrid::CellSize,
                                                                  float(ndx) * inv * velMag, float(ndy) * inv * velMag);
                                        }
                                    }
                                }
                                if (!bolt.hasImpact) {
                                    bolt.hasImpact = true;
                                    bolt.impactX = float(px) + 0.5f;
                                    bolt.impactY = float(py) + 0.5f;
                                }
                            }
                            thermalActive_ = true;
                            ++thermalRevision_;
                            // Lightning striking a conductive element injects an electrical Spark pulse
                            // (skipping recently-fired TeslaCoil pixels AND the firing coil's own fused cluster
                            // so a coil's own arc can never re-spark its wire into an infinite feedback loop!).
                            const bool sameCluster = (bolt.sourceSolidGroup != 0 && q->solidGroup == bolt.sourceSolidGroup);
                            if (!sameCluster && isConductive(q->material) && q->sparkCooldown == 0 &&
                                !(q->material == Material::TeslaCoil && q->aux1 > 0)) {
                                injectSpark(px, py, std::clamp(45.0f + 55.0f * inten, 30.0f, 120.0f));
                            }
                            // Clip cleanly at the surface so lightning never renders inside solid ground!
                            if (s == 0) {
                                seg.active = false;
                            } else {
                                seg.x1 = float(px) + 0.5f;
                                seg.y1 = float(py) + 0.5f;
                            }
                            hitSolid = true;
                            break;
                        }
                        if (q && isFreeGas(*q)) {
                            // 0.37.3 Atmospheric lightning Haber-Bosch: N2 + H2 zapped by lightning -> Ammonia!
                            if ((q->material == Material::Nitrogen || q->material == Material::Hydrogen) &&
                                (rng_() % 100U) < 35U) {
                                const Material partnerMat = (q->material == Material::Nitrogen)
                                    ? Material::Hydrogen : Material::Nitrogen;
                                ParticleHandle partnerH = 0;
                                for (int ndy = -2; ndy <= 2 && !partnerH; ++ndy) {
                                    for (int ndx = -2; ndx <= 2 && !partnerH; ++ndx) {
                                        if (ndx == 0 && ndy == 0) continue;
                                        const int nx = px + ndx, ny = py + ndy;
                                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                                        const auto* nq = nh ? particles_.get(nh) : nullptr;
                                        if (nq && nq->material == partnerMat && isFreeGas(*nq)) partnerH = nh;
                                    }
                                }
                                if (partnerH) {
                                    if (auto* pq = particles_.get(partnerH)) {
                                        q->material = Material::Ammonia;
                                        q->mass = defaultParticleMass(Material::Ammonia);
                                        planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, occ, Material::Ammonia);
                                        planetoid_.grid.disturb(px, py, q->owner);
                                        pq->material = Material::Ammonia;
                                        pq->mass = defaultParticleMass(Material::Ammonia);
                                        planetoid_.grid.layer(pq->owner).replace(pq->local.x, pq->local.y, partnerH, Material::Ammonia);
                                        planetoid_.grid.disturb(pq->x(), pq->y(), pq->owner);
                                        ++visualRevision_;
                                    }
                                }
                            }
                            displaceFreeGasAt(px, py, Material::Lightning);
                        }
                    }
                    if (!planetoid_.grid.at(px, py) && spawn(Material::Lightning, px, py)) {
                        if (auto* lp = particles_.get(planetoid_.grid.at(px, py))) {
                            lp->aux0 = seg.depth;
                            lp->countdown = (seg.depth == 0) ? (8 + int(rng_() % 4U)) : (5 + int(rng_() % 4U));
                        }
                    }
                }
                if (hitSolid) {
                    if (seg.depth == 0) {
                        // All segments pushed after a depth-0 segment are downstream trunk segments
                        // or forks branching beyond this point — deactivate all of them!
                        for (std::size_t j = si + 1; j < bolt.segments.size(); ++j) {
                            bolt.segments[j].active = false;
                        }
                        break;
                    } else {
                        // Deactivate child sub-branches / continuation of this fork (higher depth or same fork)
                        const std::uint8_t hitDepth = seg.depth;
                        for (std::size_t j = si + 1; j < bolt.segments.size(); ++j) {
                            if (bolt.segments[j].depth < hitDepth) break;
                            bolt.segments[j].active = false;
                        }
                    }
                }
            }
        }
        ++bolt.age;
    }
    std::erase_if(lightningBolts_, [](const LightningBolt& b) { return b.age >= b.maxAge; });

    // 2. Count down Material::Lightning pixels and decay cleanly into nothing!
    if (!lightningHandles_.empty()) {
        bool prune = false;
        const std::size_t count = lightningHandles_.size();
        for (std::size_t i = 0; i < count; ++i) {
            const ParticleHandle h = lightningHandles_[i];
            auto* p = particles_.get(h);
            if (!p || !p->alive || p->material != Material::Lightning) {
                prune = true;
                continue;
            }
            if (--p->countdown <= 0) {
                eraseAt(p->x(), p->y());
                prune = true;
                ++visualRevision_;
            }
        }
        if (prune) {
            std::erase_if(lightningHandles_, [&](ParticleHandle h) {
                const auto* p = particles_.get(h);
                return !p || !p->alive || p->material != Material::Lightning;
            });
        }
    }
}

bool Simulation::triggerExplosiveBySpark(ParticleHandle handle, Particle& particle) {
    const Material m = particle.material;
    if (m != Material::Nova && m != Material::Quake && m != Material::Frost &&
        m != Material::Flashbang && m != Material::Fireworks && m != Material::ChaffBomb &&
        m != Material::Cluster && m != Material::Thermite && m != Material::Nitroglycerin &&
        m != Material::Fuse) return false;
    if (particle.solidGroup != 0) {
        detachFromSolidGroup(handle, particle);
    }
    const int px = particle.x(), py = particle.y();
    if (m == Material::Nova) {
        if (particle.aux0 == 0) {
            updateNova(handle, particle, true);
            scheduleUnfused(handle, particle);
            planetoid_.grid.disturb(px, py, particle.owner);
            return true;
        }
        return false;
    }
    if (m == Material::Quake) {
        if (particle.aux0 == 0) {
            updateQuake(handle, particle, true);
            scheduleUnfused(handle, particle);
            planetoid_.grid.disturb(px, py, particle.owner);
            return true;
        }
        return false;
    }
    if (m == Material::Frost) {
        if (particle.aux0 == 0) {
            updateFrost(handle, particle, true);
            scheduleUnfused(handle, particle);
            planetoid_.grid.disturb(px, py, particle.owner);
            return true;
        }
        return false;
    }
    if (m == Material::Flashbang) {
        return updateFlashbang(handle, particle, true);
    }
    if (m == Material::Fireworks) {
        if (particle.aux1 == 0) {
            const bool ok = updateFireworks(handle, particle, true);
            if (ok) scheduleUnfused(handle, particle);
            return ok;
        }
        return false;
    }
    if (m == Material::ChaffBomb) {
        return updateChaffBomb(handle, particle, true);
    }
    if (m == Material::Cluster) {
        if (particle.aux1 == 0) {
            const bool ok = updateCluster(handle, particle, true);
            if (ok) scheduleUnfused(handle, particle);
            return ok;
        }
        return false;
    }
    if (m == Material::Thermite) {
        particle.temperature = std::max(particle.temperature, 620.0f);
        planetoid_.grid.markThermalDirty(px, py, particle.owner);
        planetoid_.grid.disturb(px, py, particle.owner);
        scheduleUnfused(handle, particle);
        thermalActive_ = true;
        ++thermalRevision_;
        return true;
    }
    if (m == Material::Nitroglycerin) {
        particle.temperature = std::max(particle.temperature, 420.0f);
        pressure_.addPressure(px, py, 24.0f);
        planetoid_.grid.markThermalDirty(px, py, particle.owner);
        planetoid_.grid.disturb(px, py, particle.owner);
        scheduleUnfused(handle, particle);
        thermalActive_ = true;
        ++thermalRevision_;
        return true;
    }
    if (m == Material::Fuse) {
        particle.temperature = std::max(particle.temperature, 420.0f);
        planetoid_.grid.markThermalDirty(px, py, particle.owner);
        planetoid_.grid.disturb(px, py, particle.owner);
        scheduleUnfused(handle, particle);
        thermalActive_ = true;
        ++thermalRevision_;
        return true;
    }
    return false;
}

namespace {
inline bool isSparkTrackedParticle(const Particle& p) {
    return p.sparkStrength > 0.0f || p.sparkCooldown > 0 ||
           (p.material == Material::Platinum && p.aux1 > 0) ||
           (isElectronicsMaterial(p.material) && p.material != Material::Sanctuary && p.aux1 > 0);
}
} // namespace

bool Simulation::injectSpark(int x, int y, float strength) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    if (!h) return false;
    auto* p = particles_.get(h);
    if (!p) return false;
    if (triggerExplosiveBySpark(h, *p)) return true;
    if (p->material == Material::Switch && p->aux0 == 0) return false;
    if (!isConductive(p->material) || p->sparkCooldown > 0) return false;
    const float useStrength = (strength > 0.0f) ? strength : sparkDefaultStrength_;
    if (p->sparkStrength >= useStrength) return false;
    const bool wasTracked = isSparkTrackedParticle(*p);
    p->sparkStrength = useStrength;
    if (!wasTracked) activeSparkHandles_.push_back(h);
    ++visualRevision_;
    return true;
}

Simulation::EmitterConfig Simulation::emitterConfigAt(int x, int y) const {
    if (!planetoid_.grid.inBounds(x, y)) return defaultEmitterConfig_;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    if (auto it = emitterConfigs_.find(h); it != emitterConfigs_.end()) return it->second;
    return defaultEmitterConfig_;
}

namespace {
template <typename Grid, typename Particles, typename Fn>
void forEachConnectedMaterial(const Grid& grid, Particles& particles,
                              ParticleHandle startH, Material wantMat, Fn&& fn) {
    std::vector<ParticleHandle> q;
    std::unordered_set<ParticleHandle> seen;
    q.push_back(startH);
    seen.insert(startH);
    for (std::size_t qi = 0; qi < q.size() && q.size() < 512; ++qi) {
        auto* cp = particles.get(q[qi]);
        if (!cp || cp->material != wantMat) continue;
        fn(q[qi], *cp);
        const int cx = cp->x(), cy = cp->y();
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = grid.at(nx, ny);
                if (!nh || seen.count(nh)) continue;
                if (const auto* nq = particles.get(nh); nq && nq->material == wantMat) {
                    seen.insert(nh);
                    q.push_back(nh);
                }
            }
        }
    }
}
} // namespace

bool Simulation::setEmitterConfigAt(int x, int y, const EmitterConfig& c) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    const auto* p = particles_.get(h);
    if (!p || p->material != Material::Emitter) return false;
    EmitterConfig clean = c;
    clean.wavelength = std::clamp(c.wavelength, 0.1f, 50000.0f);
    clean.packets = std::clamp(c.packets, 0.1f, 1e6f);
    // Apply to the 8-connected component of Emitter pixels so separate emitters on the same fused chunk stay independent.
    forEachConnectedMaterial(planetoid_.grid, particles_, h, Material::Emitter,
                             [&](ParticleHandle mh, Particle&) { emitterConfigs_[mh] = clean; });
    return true;
}

bool Simulation::linkEmitterToSolar(int ex, int ey, int sx, int sy) {
    if (!planetoid_.grid.inBounds(ex, ey) || !planetoid_.grid.inBounds(sx, sy)) return false;
    const ParticleHandle eh = planetoid_.grid.at(ex, ey);
    const ParticleHandle sh = planetoid_.grid.at(sx, sy);
    const auto* ep = particles_.get(eh);
    const auto* sp = particles_.get(sh);
    if (!ep || ep->material != Material::Emitter || !sp || sp->material != Material::SolarCell) return false;
    EmitterConfig cfg = emitterConfigAt(ex, ey);
    cfg.trackSolar = true;
    cfg.targetSolar = sh;
    return setEmitterConfigAt(ex, ey, cfg);
}

Simulation::TempSensorConfig Simulation::tempSensorConfigAt(int x, int y) const {
    if (!planetoid_.grid.inBounds(x, y)) return defaultTempSensorConfig_;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    if (auto it = tempSensorConfigs_.find(h); it != tempSensorConfigs_.end()) return it->second;
    return defaultTempSensorConfig_;
}

bool Simulation::setTempSensorConfigAt(int x, int y, const TempSensorConfig& c) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    const auto* p = particles_.get(h);
    if (!p || p->material != Material::TempSensor) return false;
    TempSensorConfig clean = c;
    clean.threshold = std::clamp(c.threshold, -273.0f, 9000.0f);
    forEachConnectedMaterial(planetoid_.grid, particles_, h, Material::TempSensor,
                             [&](ParticleHandle mh, Particle&) { tempSensorConfigs_[mh] = clean; });
    return true;
}

bool Simulation::setBeaconRepelAt(int x, int y, bool r) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    auto* p = particles_.get(h);
    if (!p || p->material != Material::Beacon) return false;
    // Immediately update any active BeaconPulses near this Beacon so toggling Attract <-> Repel
    // takes effect right away without waiting for the old 120-tick pulse to expire!
    for (auto& bp : beaconPulses_) {
        const float dx = bp.x - (float(x) + 0.5f), dy = bp.y - (float(y) + 0.5f);
        if (dx * dx + dy * dy <= 16.0f * 16.0f) bp.repel = r;
    }
    forEachConnectedMaterial(planetoid_.grid, particles_, h, Material::Beacon,
                             [&](ParticleHandle, Particle& mp) { mp.aux0 = r ? 1 : 0; });
    return true;
}

bool Simulation::setPeltierCoolAt(int x, int y, bool c) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    auto* p = particles_.get(h);
    if (!p || p->material != Material::Peltier) return false;
    forEachConnectedMaterial(planetoid_.grid, particles_, h, Material::Peltier,
                             [&](ParticleHandle, Particle& mp) { mp.aux0 = c ? 1 : 0; });
    return true;
}

bool Simulation::setThrusterAngleAt(int x, int y, int deg) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    auto* p = particles_.get(h);
    if (!p || p->material != Material::Thruster) return false;
    const int clean = (deg < 0) ? -1 : ((deg % 360 + 360) % 360);
    forEachConnectedMaterial(planetoid_.grid, particles_, h, Material::Thruster,
                             [&](ParticleHandle, Particle& mp) { mp.aux0 = clean; });
    return true;
}

bool Simulation::inActiveSanctuary(int x, int y) const {
    if (sanctuaryFields_.empty()) return false;
    const float fx = float(x) + 0.5f, fy = float(y) + 0.5f;
    for (const auto& sf : sanctuaryFields_) {
        if (sf.power <= 0) continue;
        const float dx = fx - sf.x, dy = fy - sf.y;
        if (dx * dx + dy * dy <= sf.radius * sf.radius) return true;
    }
    return false;
}

bool Simulation::toggleSwitchAt(int x, int y) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle startH = planetoid_.grid.at(x, y);
    const auto* sp = particles_.get(startH);
    if (!sp || sp->material != Material::Switch) return false;
    const int newState = (sp->aux0 == 0) ? 1 : 0;
    std::vector<ParticleHandle> q;
    std::unordered_set<ParticleHandle> seen;
    q.push_back(startH);
    seen.insert(startH);
    for (std::size_t qi = 0; qi < q.size() && q.size() < 512; ++qi) {
        auto* cp = particles_.get(q[qi]);
        if (!cp || cp->material != Material::Switch) continue;
        cp->aux0 = newState;
        planetoid_.grid.layer(cp->owner).disturb(cp->local.x, cp->local.y);
        const int cx = cp->x(), cy = cp->y();
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || seen.count(nh)) continue;
                if (const auto* nq = particles_.get(nh); nq && nq->material == Material::Switch) {
                    seen.insert(nh);
                    q.push_back(nh);
                }
            }
        }
    }
    ++visualRevision_;
    return true;
}

bool Simulation::chargePhosphorAt(int x, int y, double energy) {
    if (!planetoid_.grid.inBounds(x, y) || energy <= 0.0) return false;
    const ParticleHandle startH = planetoid_.grid.at(x, y);
    const auto* sp = particles_.get(startH);
    if (!sp || sp->material != Material::Phosphor) return false;
    forEachConnectedMaterial(planetoid_.grid, particles_, startH, Material::Phosphor,
                             [&](ParticleHandle ph, Particle&) { phosphorEnergy_[ph] += energy; });
    ++visualRevision_;
    return true;
}

bool Simulation::setBatteryPhaseAt(int x, int y, int phase) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle startH = planetoid_.grid.at(x, y);
    const auto* sp = particles_.get(startH);
    if (!sp || sp->material != Material::Battery) return false;
    const int clean = ((phase % 90) + 90) % 90;
    forEachConnectedMaterial(planetoid_.grid, particles_, startH, Material::Battery,
                             [&](ParticleHandle, Particle& bp) { bp.aux0 = clean; });
    return true;
}

void Simulation::updateSparks() {
    if (activeSparkHandles_.empty() && batteryHandles_.empty() &&
        pressurePlateHandles_.empty() && tempSensorHandles_.empty() &&
        sanctuaryHandles_.empty() && beaconPulses_.empty()) return;

    // 0a. Sanctuary power decay & merged SanctuaryField rebuild (one clean green circle per block!)
    if (!sanctuaryHandles_.empty()) {
        sanctuaryFields_.clear();
        bool pruneSanc = false;
        struct SancAccum { float sx, sy; int cnt; int maxPower; std::uint32_t grp; };
        std::vector<SancAccum> groups;
        for (ParticleHandle sh : sanctuaryHandles_) {
            auto* sp = particles_.get(sh);
            if (!sp || sp->material != Material::Sanctuary) { pruneSanc = true; continue; }
            if (sp->aux1 > 0) --sp->aux1;
            if (sp->aux1 <= 0) continue;
            const float px = float(sp->x()) + 0.5f, py = float(sp->y()) + 0.5f;
            bool merged = false;
            for (auto& g : groups) {
                const bool sameGrp = (sp->solidGroup != 0 && g.grp == sp->solidGroup);
                const float gx = g.sx / float(g.cnt), gy = g.sy / float(g.cnt);
                const float d2 = (px - gx) * (px - gx) + (py - gy) * (py - gy);
                if (sameGrp || d2 <= 14.0f * 14.0f) {
                    g.sx += px; g.sy += py; ++g.cnt;
                    g.maxPower = std::max(g.maxPower, sp->aux1);
                    merged = true;
                    break;
                }
            }
            if (!merged) groups.push_back({px, py, 1, sp->aux1, sp->solidGroup});
        }
        for (const auto& g : groups) {
            sanctuaryFields_.push_back({g.sx / float(g.cnt), g.sy / float(g.cnt), 48.0f, g.maxPower});
        }
        if (pruneSanc) {
            std::erase_if(sanctuaryHandles_, [&](ParticleHandle h) {
                const auto* p = particles_.get(h);
                return !p || p->material != Material::Sanctuary;
            });
        }
    } else {
        sanctuaryFields_.clear();
    }

    // 0. Decay active animal Beacon pulses
    if (!beaconPulses_.empty()) {
        for (auto& bp : beaconPulses_) --bp.ttl;
        std::erase_if(beaconPulses_, [](const BeaconPulse& bp) { return bp.ttl <= 0; });
    }

    // 0b. PressurePlate sensing (every 4 ticks): triggers on nearby living animals, blast pressure,
    //     or falling/moving non-gas debris landing on it!
    if (!pressurePlateHandles_.empty() && (tickCount_ & 3ULL) == 0ULL) {
        bool prunePP = false;
        const std::size_t ppCount = pressurePlateHandles_.size();
        for (std::size_t i = 0; i < ppCount; ++i) {
            const ParticleHandle ph = pressurePlateHandles_[i];
            auto* pp = particles_.get(ph);
            if (!pp || pp->material != Material::PressurePlate) { prunePP = true; continue; }
            if (pp->aux1 > 0 || pp->sparkCooldown > 0) continue;
            const int px = pp->x(), py = pp->y();
            bool triggered = (std::abs(pressure_.sample(px, py).p) >= 4.0f);
            if (!triggered && !animals_.empty()) {
                for (const auto& a : animals_) {
                    if (!a.alive) continue;
                    float ax = 0.0f, ay = 0.0f;
                    animalWorldPos(a, ax, ay);
                    const float dx = ax - (float(px) + 0.5f), dy = ay - (float(py) + 0.5f);
                    if (dx * dx + dy * dy <= 3.8f * 3.8f) { triggered = true; break; }
                }
            }
            if (!triggered) {
                for (int dy = -1; dy <= 1 && !triggered; ++dy) {
                    for (int dx = -1; dx <= 1 && !triggered; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (!q || isFreeGas(*q) || isElectronicsMaterial(q->material) || q->lifeId != 0) continue;
                        if (q->blockedTicks <= 2 || std::hypot(q->vx, q->vy) >= 0.2f) {
                            triggered = true;
                        }
                    }
                }
            }
            if (triggered) {
                injectSpark(px, py, 100.0f);
                for (int dy = -3; dy <= 3; ++dy) {
                    for (int dx = -3; dx <= 3; ++dx) {
                        if (dx * dx + dy * dy > 9) continue;
                        const int cx = px + dx, cy = py + dy;
                        if (!planetoid_.grid.inBounds(cx, cy)) continue;
                        const ParticleHandle ch = planetoid_.grid.at(cx, cy);
                        if (auto* cq = particles_.get(ch); cq && cq->material == Material::PressurePlate) {
                            const bool wasT = (cq->sparkStrength > 0.0f || cq->sparkCooldown > 0 || cq->aux1 > 0);
                            cq->aux1 = std::max(cq->aux1, 28);
                            if (!wasT) activeSparkHandles_.push_back(ch);
                        }
                    }
                }
            }
        }
        if (prunePP) {
            std::erase_if(pressurePlateHandles_, [&](ParticleHandle h) {
                const auto* p = particles_.get(h);
                return !p || p->material != Material::PressurePlate;
            });
        }
    }

    // 0c. TempSensor (Thermostat) sensing (every 16 ticks): pulses Spark when temperature crosses threshold!
    if (!tempSensorHandles_.empty() && (tickCount_ & 15ULL) == 0ULL) {
        bool pruneTS = false;
        const std::size_t tsCount = tempSensorHandles_.size();
        for (std::size_t i = 0; i < tsCount; ++i) {
            const ParticleHandle th = tempSensorHandles_[i];
            auto* tp = particles_.get(th);
            if (!tp || tp->material != Material::TempSensor) {
                pruneTS = true;
                tempSensorConfigs_.erase(th);
                continue;
            }
            if (tp->aux1 > 0 || tp->sparkCooldown > 0) continue;
            const auto it = tempSensorConfigs_.find(th);
            const TempSensorConfig cfg = (it != tempSensorConfigs_.end()) ? it->second : defaultTempSensorConfig_;
            const bool trig = cfg.triggerBelow ? (tp->temperature < cfg.threshold) : (tp->temperature > cfg.threshold);
            if (trig) {
                const int tx = tp->x(), ty = tp->y();
                injectSpark(tx, ty, 100.0f);
                for (int dy = -3; dy <= 3; ++dy) {
                    for (int dx = -3; dx <= 3; ++dx) {
                        if (dx * dx + dy * dy > 9) continue;
                        const int cx = tx + dx, cy = ty + dy;
                        if (!planetoid_.grid.inBounds(cx, cy)) continue;
                        const ParticleHandle ch = planetoid_.grid.at(cx, cy);
                        if (auto* cq = particles_.get(ch); cq && cq->material == Material::TempSensor) {
                            const bool wasT = (cq->sparkStrength > 0.0f || cq->sparkCooldown > 0 || cq->aux1 > 0);
                            cq->aux1 = std::max(cq->aux1, 45);
                            if (!wasT) activeSparkHandles_.push_back(ch);
                        }
                    }
                }
            }
        }
        if (pruneTS) {
            std::erase_if(tempSensorHandles_, [&](ParticleHandle h) {
                const auto* p = particles_.get(h);
                return !p || p->material != Material::TempSensor;
            });
        }
    }

    // 1. Periodic Battery pulsing (every 90 ticks, with optional aux0 phase offset): sends a 100-strength Spark into adjacent conductors.
    if (!batteryHandles_.empty()) {
        bool pruneBatt = false;
        const std::size_t bCount = batteryHandles_.size();
        for (std::size_t i = 0; i < bCount; ++i) {
            const ParticleHandle bh = batteryHandles_[i];
            auto* bp = particles_.get(bh);
            if (!bp || bp->material != Material::Battery) { pruneBatt = true; continue; }
            const std::uint64_t phaseOff = static_cast<std::uint64_t>(std::max(0, bp->aux0));
            if (((tickCount_ + phaseOff) % 90ULL) != 1ULL) continue;
            const int bx = bp->x(), by = bp->y();
            bool pulsed = false;
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = bx + dx, ny = by + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                    if (!nh) continue;
                    auto* nq = particles_.get(nh);
                    if (!nq || nq->material == Material::Battery) continue;
                    if (!canSparkConduct(Material::Battery, nq->material)) continue;
                    if (nq->sparkCooldown > 0) continue;
                    const float distScale = (dx != 0 && dy != 0) ? 1.414f : 1.0f;
                    const float nextS = 100.0f - sparkResistance(nq->material) * distScale;
                    if (nextS > 0.0f && nextS > nq->sparkStrength) {
                        const bool wasTracked = isSparkTrackedParticle(*nq);
                        nq->sparkStrength = nextS;
                        if (!wasTracked) activeSparkHandles_.push_back(nh);
                        pulsed = true;
                    }
                }
            }
            if (pulsed) {
                const bool wasTracked = isSparkTrackedParticle(*bp);
                bp->sparkCooldown = 11;
                if (!wasTracked) activeSparkHandles_.push_back(bh);
                ++visualRevision_;
            }
        }
        if (pruneBatt) {
            std::erase_if(batteryHandles_, [&](ParticleHandle h) {
                const auto* p = particles_.get(h);
                return !p || p->material != Material::Battery;
            });
        }
    }

    if (activeSparkHandles_.empty()) return;

    // 2. Synchronous pass 1: decrement cooldowns, snapshot all currently-firing spark pixels,
    //    apply mild Joule heating (proportional to resistance), and transition them into
    //    a 3-tick refractory cooldown so the wave moves strictly forward without bouncing back!
    struct FiringSpark {
        ParticleHandle h;
        int x, y;
        Material mat;
        float strength;
    };
    std::vector<FiringSpark> firing;
    firing.reserve(activeSparkHandles_.size());

    const std::size_t activeCount = activeSparkHandles_.size();
    std::vector<ParticleHandle> repeaterFires;
    for (std::size_t i = 0; i < activeCount; ++i) {
        const ParticleHandle h = activeSparkHandles_[i];
        auto* p = particles_.get(h);
        if (!p) continue;
        if ((isElectronicsMaterial(p->material) && p->material != Material::Sanctuary) && p->aux1 > 0) --p->aux1;
        if (p->material == Material::Platinum && p->aux1 > 0) --p->aux1;
        if (p->sparkCooldown > 0) --p->sparkCooldown;
        if (p->sparkStrength > 0.0f) {
            const float res = sparkResistance(p->material);
            if (res <= 0.0f) {
                p->sparkStrength = 0.0f;
                continue;
            }
            const int px = p->x(), py = p->y();
            float outStrength = p->sparkStrength;
            // Repeater boosts any incoming Spark back up to full 100 strength (with 24-tick cooldown)!
            if (p->material == Material::Repeater && p->aux1 <= 0) {
                outStrength = std::max(outStrength, 100.0f);
                p->aux1 = 24;
            }
            firing.push_back({h, px, py, p->material, outStrength});
            // Mild Joule heating proportional to material resistance (P = I^2 * R, constant I).
            if (p->material != Material::Cryolite) {
                p->temperature = std::min(MaxTemperature, p->temperature + 1.2f * res);
                planetoid_.grid.markThermalDirty(px, py, p->owner);
                thermalActive_ = true;
                ++thermalRevision_;
            }
            p->sparkStrength = 0.0f;
            p->sparkCooldown = 11;
        }
    }

    // 3. Synchronous pass 2: propagate wavefront outward to 8-connected conductive neighbors
    //    (Euclidean resistance scaling -> circular/octagonal expanding wave in bulk metal!)
    //    and trigger TeslaCoil lightning arcs when Spark reaches an exposed coil tip!
    // Collect & shuffle firing TeslaCoil indices so any exposed face/corner can discharge first
    // instead of always the same pixel in insertion order.
    std::vector<std::size_t> teslaIndices;
    for (std::size_t fi = 0; fi < firing.size(); ++fi) {
        if (firing[fi].mat == Material::TeslaCoil) teslaIndices.push_back(fi);
    }
    for (std::size_t i = teslaIndices.size(); i > 1; --i) {
        std::swap(teslaIndices[i - 1], teslaIndices[rng_() % i]);
    }
    for (std::size_t fi : teslaIndices) {
        const auto& f = firing[fi];
        auto* cp = particles_.get(f.h);
        if (!cp || cp->aux1 > 0 || lightningBolts_.size() >= 24) continue;
        // Collect all open/free-gas 8-neighbors and compute outward normal away from coil/ground
        float outX = 0.0f, outY = 0.0f;
        Cell openCells[8]{};
        int openCount = 0;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = f.x + dx, ny = f.y + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle occ = planetoid_.grid.at(nx, ny);
                const auto* oq = occ ? particles_.get(occ) : nullptr;
                if (!oq || isFreeGas(*oq)) {
                    outX += float(dx);
                    outY += float(dy);
                    openCells[openCount++] = {nx, ny};
                }
            }
        }
        if (openCount <= 0) continue;
        const float om = std::hypot(outX, outY);
        if (om > 0.1f) { outX /= om; outY /= om; }
        else {
            const float ang = float(rng_() % 360U) * 0.0174532925f;
            outX = std::cos(ang); outY = std::sin(ang);
        }
        // Wide random angular spread across the open outward hemisphere (wider on exposed tips/corners!)
        const float maxSpread = (openCount >= 5) ? 1.85f : 1.18f; // ~106 deg on tips, ~68 deg on flat faces
        const float uRand = (float(rng_() & 0xFFFFU) / 32768.0f) - 1.0f; // [-1, 1]
        const float jitter = uRand * maxSpread;
        const float jc = std::cos(jitter), js = std::sin(jitter);
        const float aimX = outX * jc - outY * js;
        const float aimY = outX * js + outY * jc;
        // Launch 1 px into open air along chosen aim direction (falling back to a random open neighbor)
        int startX = openCells[rng_() % static_cast<unsigned>(openCount)].x;
        int startY = openCells[rng_() % static_cast<unsigned>(openCount)].y;
        const int lx = f.x + int(std::lround(aimX));
        const int ly = f.y + int(std::lround(aimY));
        if (planetoid_.grid.inBounds(lx, ly)) {
            const auto* lq = particles_.get(planetoid_.grid.at(lx, ly));
            if (!lq || isFreeGas(*lq)) { startX = lx; startY = ly; }
        }
        const int boltRad = std::clamp(2 + int(f.strength / 30.0f), 2, 6);
        const float boltInt = std::clamp(0.45f + f.strength * 0.004f, 0.45f, 0.90f);
        const float reach = 28.0f + float(boltRad) * 5.0f;
        const float tx = float(startX) + aimX * reach;
        const float ty = float(startY) + aimY * reach;
        bool inFirstRadius = false;
        for (const auto& g : planetoid_.field.grids) {
            if (g.isBlackHole || g.isWhiteHole) continue;
            const auto o = g.origin();
            const float dx = float(f.x) + 0.5f - o.x, dy = float(f.y) + 0.5f - o.y;
            if (dx * dx + dy * dy <= g.inner() * g.inner()) { inFirstRadius = true; break; }
        }
        spawnLightningBolt(startX, startY, boltRad, tx, ty, boltInt, !inFirstRadius, cp->solidGroup);
        // Put this coil pixel and its immediate coil neighbors on brief discharge cooldown
        // so a single pulse fires clean dramatic arcs rather than overlapping per-pixel spam.
        for (int dy = -3; dy <= 3; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                if (dx * dx + dy * dy > 9) continue;
                const int cx = f.x + dx, cy = f.y + dy;
                if (!planetoid_.grid.inBounds(cx, cy)) continue;
                const ParticleHandle ch = planetoid_.grid.at(cx, cy);
                if (auto* cq = particles_.get(ch); cq && cq->material == Material::TeslaCoil) {
                    const bool wasT = (cq->sparkStrength > 0.0f || cq->sparkCooldown > 0 || cq->aux1 > 0);
                    cq->aux1 = std::max(cq->aux1, 22);
                    if (!wasT) activeSparkHandles_.push_back(ch);
                }
            }
        }
    }

    // Helper to collect a connected component of a given material (up to 512 px) for whole-component spark effects.
    auto collectComponent = [&](ParticleHandle startH, Material wantMat, std::vector<ParticleHandle>& out) {
        out.clear();
        std::unordered_set<ParticleHandle> seen;
        out.push_back(startH);
        seen.insert(startH);
        for (std::size_t qi = 0; qi < out.size() && out.size() < 512; ++qi) {
            const auto* cp = particles_.get(out[qi]);
            if (!cp || cp->material != wantMat) continue;
            const int cx = cp->x(), cy = cp->y();
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = cx + dx, ny = cy + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                    if (!nh || seen.count(nh)) continue;
                    if (const auto* nq = particles_.get(nh); nq && nq->material == wantMat) {
                        seen.insert(nh);
                        out.push_back(nh);
                    }
                }
            }
        }
    };
    std::vector<ParticleHandle> compBuf;

    for (const auto& f : firing) {
        const auto* fp = particles_.get(f.h);
        const bool fpFused = (fp && fp->solidGroup != 0);
        const bool switchDisabledSrc = (f.mat == Material::Switch && fp && fp->aux0 == 0);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = f.x + dx, ny = f.y + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) continue;
                auto* nq = particles_.get(nh);
                if (!nq) continue;
                // 0.36.3 Switch ON/OFF control: fused Iron enables Switch (green), fused Rust disables Switch (red)!
                if (nq->material == Material::Switch) {
                    if (f.mat == Material::Iron && fpFused && nq->aux0 == 0) {
                        collectComponent(nh, Material::Switch, compBuf);
                        for (ParticleHandle sh : compBuf)
                            if (auto* sp = particles_.get(sh)) {
                                sp->aux0 = 1;
                                planetoid_.grid.layer(sp->owner).disturb(sp->local.x, sp->local.y);
                            }
                        ++visualRevision_;
                        continue;
                    }
                    if (f.mat == Material::Rust && fpFused && nq->aux0 != 0) {
                        collectComponent(nh, Material::Switch, compBuf);
                        for (ParticleHandle sh : compBuf)
                            if (auto* sp = particles_.get(sh)) {
                                sp->aux0 = 0;
                                planetoid_.grid.layer(sp->owner).disturb(sp->local.x, sp->local.y);
                            }
                        ++visualRevision_;
                        continue;
                    }
                }
                // 0.36.3 Spark-Material interactions (whole connected component for Sponge/Platinum/Phosphor/Brimstone, puff for Chaff):
                if (nq->material == Material::Sponge && nq->aux0 > 0) {
                    collectComponent(nh, Material::Sponge, compBuf);
                    for (ParticleHandle sh : compBuf) {
                        auto* sp = particles_.get(sh);
                        if (!sp || sp->material != Material::Sponge || sp->aux0 <= 0) continue;
                        const Material stored = (sp->phaseOrigin != Material{}) ? sp->phaseOrigin : Material::Water;
                        const int sx = sp->x(), sy = sp->y();
                        for (int rad = 1; rad <= 2 && sp->aux0 > 0; ++rad) {
                            for (int sdy = -rad; sdy <= rad && sp->aux0 > 0; ++sdy) {
                                for (int sdx = -rad; sdx <= rad && sp->aux0 > 0; ++sdx) {
                                    if (sdx == 0 && sdy == 0) continue;
                                    const int tx = sx + sdx, ty = sy + sdy;
                                    if (!planetoid_.grid.inBounds(tx, ty)) continue;
                                    const ParticleHandle occ = planetoid_.grid.at(tx, ty);
                                    if (occ) {
                                        const auto* oq = particles_.get(occ);
                                        if (!oq || !isFreeGas(*oq)) continue;
                                        displaceFreeGasAt(tx, ty, stored);
                                        if (planetoid_.grid.at(tx, ty)) continue;
                                    }
                                    if (spawn(stored, tx, ty)) {
                                        --sp->aux0;
                                        sp->mass = std::max(0.6f, sp->mass - 0.5f);
                                    }
                                }
                            }
                        }
                        if (sp->aux0 <= 0) { sp->aux0 = 0; sp->phaseOrigin = {}; }
                        planetoid_.grid.layer(sp->owner).disturb(sp->local.x, sp->local.y);
                    }
                    ++visualRevision_;
                    continue;
                }
                if (nq->material == Material::Phosphor) {
                    collectComponent(nh, Material::Phosphor, compBuf);
                    bool dumpedAny = false;
                    for (ParticleHandle phH : compBuf) {
                        auto* pp = particles_.get(phH);
                        if (!pp || pp->material != Material::Phosphor) continue;
                        auto it = phosphorEnergy_.find(phH);
                        if (it == phosphorEnergy_.end() || it->second <= 1e-12) continue;
                        const double emitWl = pp->aux0 > 0 ? double(pp->aux0) : phosphorWavelength_;
                        const double emitWeight = pp->aux1 > 0 ? double(pp->aux1) : phosphorWeight_;
                        const double needed = emitWeight * (PhotonEnergyWavelength / emitWl);
                        const int px0 = pp->x(), py0 = pp->y();
                        int emitted = 0;
                        while (it->second >= needed * 0.5 && emitted < 24 && photons_.size() < MaxPhotonPixels) {
                            const double ang = double(rng_() % 62832U) / 10000.0;
                            const double wEmit = std::min(emitWeight, it->second / (PhotonEnergyWavelength / emitWl));
                            if (wEmit <= 1e-6) break;
                            if (spawnPhoton(px0, py0,
                                            std::cos(ang) * settings_.photonSpeed,
                                            std::sin(ang) * settings_.photonSpeed,
                                            emitWl, wEmit)) {
                                it->second = std::max(0.0, it->second - needed);
                                ++emitted;
                                dumpedAny = true;
                            } else break;
                        }
                        if (it->second < 1e-12) phosphorEnergy_.erase(it);
                    }
                    if (dumpedAny) ++visualRevision_;
                    continue;
                }
                if (nq->material == Material::Brimstone && (nq->aux1 & 3) != 1 && (nq->aux1 & 3) != 2) {
                    collectComponent(nh, Material::Brimstone, compBuf);
                    const std::int32_t packed = static_cast<std::int32_t>(
                        1U | (105U << 2) | (120U << 10) | (115U << 18) | (12U << 26));
                    for (ParticleHandle bh : compBuf) {
                        if (auto* bp = particles_.get(bh); bp && bp->material == Material::Brimstone) {
                            bp->aux1 = packed;
                            bp->aux0 = 240;
                            planetoid_.grid.markThermalDirty(bp->x(), bp->y(), bp->owner);
                        }
                    }
                    thermalActive_ = true;
                    ++thermalRevision_;
                    continue;
                }
                if (nq->material == Material::Platinum && nq->aux1 <= 12) {
                    collectComponent(nh, Material::Platinum, compBuf);
                    for (ParticleHandle pth : compBuf) {
                        if (auto* ptp = particles_.get(pth); ptp && ptp->material == Material::Platinum) {
                            const bool wasT = (ptp->sparkStrength > 0.0f || ptp->sparkCooldown > 0 || ptp->aux1 > 0);
                            ptp->aux1 = 28; // > inter-spark cooldown (7 ticks)
                            if (!wasT) activeSparkHandles_.push_back(pth);
                            planetoid_.grid.disturb(ptp->x(), ptp->y(), ptp->owner);
                            scheduleUnfused(pth, *ptp);
                        }
                    }
                }
                if (nq->material == Material::Chaff) {
                    pressure_.addPressure(nx, ny, 7.5f);
                    const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
                    nq->vx = std::clamp(nq->vx + float(dx) * inv * 1.4f, -3.0f, 3.0f);
                    nq->vy = std::clamp(nq->vy + float(dy) * inv * 1.4f, -3.0f, 3.0f);
                    nq->blockedTicks = 0;
                    planetoid_.grid.disturb(nx, ny, nq->owner);
                    scheduleUnfused(nh, *nq);
                }
                // 0.36.1: Spark (including from insulated Conduit!) sets off triggerable explosives!
                if (triggerExplosiveBySpark(nh, *nq)) continue;
                if (switchDisabledSrc || (nq->material == Material::Switch && nq->aux0 == 0)) continue;
                if (nq->sparkCooldown > 0) continue;
                if (!canSparkConduct(f.mat, nq->material)) continue;
                const float distScale = (dx != 0 && dy != 0) ? 1.414f : 1.0f;
                const float nextS = f.strength - sparkResistance(nq->material) * distScale;
                if (nextS > 0.0f && nextS > nq->sparkStrength) {
                    const bool wasTracked = isSparkTrackedParticle(*nq);
                    nq->sparkStrength = nextS;
                    if (!wasTracked) activeSparkHandles_.push_back(nh);
                }
            }
        }
    }

    // 3b. Active doodad effects when sparked: Electrode, Beacon, Emitter, Peltier, Thruster, Repeater!
    for (const auto& f : firing) {
        auto* cp = particles_.get(f.h);
        if (!cp) continue;
        if (f.mat == Material::Electrode && cp->aux1 <= 0) {
            // Find nearest un-cooled Electrode within 6..64 px with clear gas/empty line of sight!
            ParticleHandle bestH = 0;
            int bestD2 = 64 * 64 + 1;
            int bestX = 0, bestY = 0;
            bool pruneEl = false;
            for (ParticleHandle eh : electrodeHandles_) {
                const auto* ep = particles_.get(eh);
                if (!ep || ep->material != Material::Electrode) { pruneEl = true; continue; }
                if (eh == f.h || ep->aux1 > 0) continue;
                if (cp->solidGroup != 0 && ep->solidGroup == cp->solidGroup) continue;
                const int dx = ep->x() - f.x, dy = ep->y() - f.y;
                const int d2 = dx * dx + dy * dy;
                if (d2 < 36 || d2 >= bestD2) continue;
                // Quick line-of-sight check (must not pass through solid non-gas rock!)
                const int steps = std::max(2, int(std::ceil(std::sqrt(float(d2)))));
                bool clear = true;
                for (int s = 2; s < steps - 1; ++s) {
                    const int sx = f.x + int(std::lround(float(dx) * float(s) / float(steps)));
                    const int sy = f.y + int(std::lround(float(dy) * float(s) / float(steps)));
                    if (!planetoid_.grid.inBounds(sx, sy)) { clear = false; break; }
                    if (const auto* sq = particles_.get(planetoid_.grid.at(sx, sy)); sq && !isFreeGas(*sq)) {
                        clear = false; break;
                    }
                }
                if (clear) { bestD2 = d2; bestH = eh; bestX = ep->x(); bestY = ep->y(); }
            }
            if (pruneEl) {
                std::erase_if(electrodeHandles_, [&](ParticleHandle h) {
                    const auto* p = particles_.get(h);
                    return !p || p->material != Material::Electrode;
                });
            }
            if (bestH) {
                const float d = std::sqrt(float(bestD2));
                const int steps = std::max(3, int(std::ceil(d)));
                const float perpX = -float(bestY - f.y) / d, perpY = float(bestX - f.x) / d;
                for (int s = 1; s < steps; ++s) {
                    const float frac = float(s) / float(steps);
                    const float j = (float(int(rng_() % 5U) - 2) * 0.55f) * std::sin(frac * 3.14159265f);
                    const int ax = f.x + int(std::lround(float(bestX - f.x) * frac + perpX * j));
                    const int ay = f.y + int(std::lround(float(bestY - f.y) * frac + perpY * j));
                    if (!planetoid_.grid.inBounds(ax, ay)) continue;
                    const ParticleHandle occ = planetoid_.grid.at(ax, ay);
                    if (occ) {
                        const auto* oq = particles_.get(occ);
                        if (!oq || !isFreeGas(*oq)) continue;
                        displaceFreeGasAt(ax, ay, Material::Plasma);
                    }
                    if (!planetoid_.grid.at(ax, ay) && spawn(Material::Plasma, ax, ay)) {
                        if (auto* pp = particles_.get(planetoid_.grid.at(ax, ay))) {
                            pp->countdown = 12 + int(rng_() % 10U);
                            pp->aux0 = pp->countdown;
                        }
                    }
                }
                pressure_.addPressure((f.x + bestX) / 2, (f.y + bestY) / 2, 10.0f);
                // Put both electrode neighborhoods on 18-tick cooldown and relay spark to target!
                auto coolElectrode = [&](int cx0, int cy0) {
                    for (int dy = -3; dy <= 3; ++dy)
                        for (int dx = -3; dx <= 3; ++dx)
                            if (dx * dx + dy * dy <= 9 && planetoid_.grid.inBounds(cx0 + dx, cy0 + dy)) {
                                const ParticleHandle ch = planetoid_.grid.at(cx0 + dx, cy0 + dy);
                                if (auto* cq = particles_.get(ch); cq && cq->material == Material::Electrode) {
                                    const bool wasT = (cq->sparkStrength > 0.0f || cq->sparkCooldown > 0 || cq->aux1 > 0);
                                    cq->aux1 = std::max(cq->aux1, 18);
                                    if (!wasT) activeSparkHandles_.push_back(ch);
                                }
                            }
                };
                coolElectrode(f.x, f.y);
                coolElectrode(bestX, bestY);
                if (f.strength > 18.0f) injectSpark(bestX, bestY, f.strength - 15.0f);
            }
        } else if (f.mat == Material::Beacon && cp->aux1 <= 0) {
            if (beaconPulses_.size() < 32) {
                beaconPulses_.push_back({float(f.x) + 0.5f, float(f.y) + 0.5f, cp->aux0 != 0, 120});
            }
            for (int dy = -3; dy <= 3; ++dy)
                for (int dx = -3; dx <= 3; ++dx)
                    if (dx * dx + dy * dy <= 9 && planetoid_.grid.inBounds(f.x + dx, f.y + dy)) {
                        const ParticleHandle ch = planetoid_.grid.at(f.x + dx, f.y + dy);
                        if (auto* cq = particles_.get(ch); cq && cq->material == Material::Beacon) {
                            const bool wasT = (cq->sparkStrength > 0.0f || cq->sparkCooldown > 0 || cq->aux1 > 0);
                            cq->aux1 = std::max(cq->aux1, 30);
                            if (!wasT) activeSparkHandles_.push_back(ch);
                        }
                    }
        } else if (f.mat == Material::Emitter && cp->aux1 <= 0) {
            auto cfgIt = emitterConfigs_.find(f.h);
            EmitterConfig cfg = (cfgIt != emitterConfigs_.end()) ? cfgIt->second : defaultEmitterConfig_;
            float aimX = std::cos(cfg.angleDeg * 0.0174532925f);
            float aimY = std::sin(cfg.angleDeg * 0.0174532925f);
            if (cfg.trackSolar) {
                const Particle* targetP = cfg.targetSolar ? particles_.get(cfg.targetSolar) : nullptr;
                if (!targetP || targetP->material != Material::SolarCell) {
                    // Auto-lock onto nearest distant SolarCell (preferring one on another planetoid!)
                    const std::uint64_t myBody = exclusiveBodyAt(f.x, f.y);
                    ParticleHandle bestDiffH = 0, bestAnyH = 0;
                    float bestDiffD2 = 1e18f, bestAnyD2 = 1e18f;
                    bool pruneSol = false;
                    for (ParticleHandle sh : solarCellHandles_) {
                        const auto* sp = particles_.get(sh);
                        if (!sp || sp->material != Material::SolarCell) { pruneSol = true; continue; }
                        const float dx = float(sp->x() - f.x), dy = float(sp->y() - f.y);
                        const float d2 = dx * dx + dy * dy;
                        if (d2 < 144.0f) continue; // at least 12 px away
                        if (d2 < bestAnyD2) { bestAnyD2 = d2; bestAnyH = sh; }
                        const std::uint64_t sb = exclusiveBodyAt(sp->x(), sp->y());
                        if (sb != myBody && d2 < bestDiffD2) { bestDiffD2 = d2; bestDiffH = sh; }
                    }
                    if (pruneSol) {
                        std::erase_if(solarCellHandles_, [&](ParticleHandle h) {
                            const auto* p = particles_.get(h);
                            return !p || p->material != Material::SolarCell;
                        });
                    }
                    cfg.targetSolar = bestDiffH ? bestDiffH : bestAnyH;
                    emitterConfigs_[f.h] = cfg;
                    targetP = cfg.targetSolar ? particles_.get(cfg.targetSolar) : nullptr;
                }
                if (targetP && targetP->material == Material::SolarCell) {
                    const float dx = float(targetP->x() - f.x), dy = float(targetP->y() - f.y);
                    const float dm = std::hypot(dx, dy);
                    if (dm > 0.5f) { aimX = dx / dm; aimY = dy / dm; }
                }
            }
            // Step launch point just outside Emitter body along aim direction
            int lx = f.x, ly = f.y;
            for (int step = 1; step <= 6; ++step) {
                const int cx = f.x + int(std::lround(aimX * float(step)));
                const int cy = f.y + int(std::lround(aimY * float(step)));
                if (!planetoid_.grid.inBounds(cx, cy)) break;
                lx = cx; ly = cy;
                const auto* lq = particles_.get(planetoid_.grid.at(cx, cy));
                if (!lq || lq->material != Material::Emitter) break;
            }
            const double baseAng = std::atan2(double(aimY), double(aimX));
            if (cfg.neutronMode) {
                const double nSpeed = double(settings_.photonSpeed) * 0.62;
                for (int k = 0; k < 2; ++k) {
                    const double spread = (double(int(rng_() % 41U) - 20) / 1000.0); // +-1.1 deg
                    spawnConfiguredNeutron(lx, ly, std::cos(baseAng + spread) * nSpeed, std::sin(baseAng + spread) * nSpeed);
                }
            } else {
                const double pSpeed = double(settings_.photonSpeed);
                for (int k = 0; k < 4; ++k) {
                    const double spread = (double(int(rng_() % 31U) - 15) / 1000.0); // +-0.85 deg
                    spawnPhoton(lx, ly, std::cos(baseAng + spread) * pSpeed, std::sin(baseAng + spread) * pSpeed,
                                double(cfg.wavelength), double(cfg.packets));
                }
            }
            for (int dy = -3; dy <= 3; ++dy)
                for (int dx = -3; dx <= 3; ++dx)
                    if (dx * dx + dy * dy <= 9 && planetoid_.grid.inBounds(f.x + dx, f.y + dy)) {
                        const ParticleHandle ch = planetoid_.grid.at(f.x + dx, f.y + dy);
                        if (auto* cq = particles_.get(ch); cq && cq->material == Material::Emitter) {
                            const bool wasT = (cq->sparkStrength > 0.0f || cq->sparkCooldown > 0 || cq->aux1 > 0);
                            cq->aux1 = std::max(cq->aux1, 18);
                            if (!wasT) activeSparkHandles_.push_back(ch);
                        }
                    }
        } else if (f.mat == Material::Peltier) {
            const bool coolMode = (cp->aux0 != 0);
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dx = -1; dx <= 1; ++dx) {
                    const int nx = f.x + dx, ny = f.y + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->material != Material::Cryolite && q->material != Material::Calorite) {
                        if (coolMode) q->temperature = std::max(-240.0f, q->temperature - 80.0f);
                        else q->temperature = std::min(1400.0f, q->temperature + 180.0f);
                        planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                        planetoid_.grid.disturb(nx, ny, q->owner);
                    }
                }
            }
            thermalActive_ = true;
            ++thermalRevision_;
        } else if (f.mat == Material::Thruster && cp->aux1 <= 0) {
            float jx = 0.0f, jy = -1.0f;
            if (cp->aux0 >= 0) {
                const float rad = float(cp->aux0) * 0.0174532925f;
                jx = std::cos(rad); jy = std::sin(rad);
            } else {
                // Auto outward away from surrounding solid matter (or -gravity)
                float ox = 0.0f, oy = 0.0f;
                for (int dy = -1; dy <= 1; ++dy)
                    for (int dx = -1; dx <= 1; ++dx)
                        if ((dx || dy) && planetoid_.grid.inBounds(f.x + dx, f.y + dy)) {
                            const auto* oq = particles_.get(planetoid_.grid.at(f.x + dx, f.y + dy));
                            if (!oq || isFreeGas(*oq)) { ox += float(dx); oy += float(dy); }
                        }
                const float om = std::hypot(ox, oy);
                if (om > 0.1f) { jx = ox / om; jy = oy / om; }
                else {
                    const FieldSample g = gravityAt(float(f.x) + 0.5f, float(f.y) + 0.5f);
                    const float gm = std::hypot(g.x, g.y);
                    if (gm > 1e-4f) { jx = -g.x / gm; jy = -g.y / gm; }
                }
            }
            for (int step = 1; step <= 6; ++step) {
                const int ex = f.x + int(std::lround(jx * float(step)));
                const int ey = f.y + int(std::lround(jy * float(step)));
                if (!planetoid_.grid.inBounds(ex, ey)) break;
                pressure_.addPressure(ex, ey, 26.0f / float(step));
                pressure_.addVelocity(ex, ey, jx * 16.0f, jy * 16.0f);
            }
            // Reaction recoil on fused cluster so thrusters can propel fused ships/asteroids!
            if (cp->solidGroup != 0) {
                if (auto* sc = findSolidCluster(cp->solidGroup)) {
                    sc->vx = std::clamp(sc->vx - jx * 0.35f, -2.5f, 2.5f);
                    sc->vy = std::clamp(sc->vy - jy * 0.35f, -2.5f, 2.5f);
                    sc->asleep = false;
                    sc->quietTicks = 0;
                }
            }
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    if (dx * dx + dy * dy <= 4 && planetoid_.grid.inBounds(f.x + dx, f.y + dy)) {
                        const ParticleHandle ch = planetoid_.grid.at(f.x + dx, f.y + dy);
                        if (auto* cq = particles_.get(ch); cq && cq->material == Material::Thruster) {
                            const bool wasT = (cq->sparkStrength > 0.0f || cq->sparkCooldown > 0 || cq->aux1 > 0);
                            cq->aux1 = std::max(cq->aux1, 10);
                            if (!wasT) activeSparkHandles_.push_back(ch);
                        }
                    }
        } else if (f.mat == Material::Sanctuary) {
            collectComponent(f.h, Material::Sanctuary, compBuf);
            for (ParticleHandle sh : compBuf) {
                if (auto* sp = particles_.get(sh); sp && sp->material == Material::Sanctuary) {
                    sp->aux1 = SanctuaryMaxPower;
                }
            }
            ++visualRevision_;
        }
    }

    if (!firing.empty()) ++visualRevision_;

    // 4. Prune finished handles so idle scenes return immediately on line 1.
    std::erase_if(activeSparkHandles_, [&](ParticleHandle h) {
        const auto* p = particles_.get(h);
        if (!p) return true;
        return p->sparkStrength <= 0.0f && p->sparkCooldown == 0 &&
               !(p->material == Material::Platinum && p->aux1 > 0) &&
               !(isElectronicsMaterial(p->material) && p->material != Material::Sanctuary && p->aux1 > 0);
    });
}


} // namespace sim
