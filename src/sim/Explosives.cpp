#include "Simulation.hpp"
#include "Movement.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <unordered_set>

namespace sim {
using namespace movement;

void Simulation::detonateBomb(ParticleHandle handle, Particle& particle) {
    const int px = particle.x(), py = particle.y();
    recordHistory(exclusiveBodyAt(px, py), HistoryCategory::Hazard, "explosive",
                  "Bomb detonation", float(px), float(py), 180, "Explosive detonations", "Bomb");
    // Inject a sharp overpressure spike and outward radial velocity burst.
    pressure_.addPressure(px, py, 95.0f);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
            pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                  py + dy * PressureGrid::CellSize,
                                  dx * inv * 6.5f, dy * inv * 6.5f);
        }
    }
    // Heat nearby terrain and chain-trigger neighboring Bomb pixels.
    for (int dy = -3; dy <= 3; ++dy) {
        for (int dx = -3; dx <= 3; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int d2 = dx * dx + dy * dy;
            if (d2 > 10) continue;
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q || q->material == Material::Cryolite) continue;
            if (q->material == Material::Bomb) {
                if (d2 <= 8) {
                    q->temperature = std::max(q->temperature, 400.0f);
                    planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                    planetoid_.grid.disturb(nx, ny, q->owner);
                }
            } else {
                const float falloff = 1.0f / (1.0f + 0.25f * float(d2));
                q->temperature = std::min(MaxTemperature, q->temperature + 450.0f * falloff);
                thermalActive_ = true;
                ++thermalRevision_;
            }
        }
    }
    // Release a burst of hot Fire (~60% of detonating pixels); erase the rest.
    if ((rng_() % 100U) < 60U) {
        particle.material = Material::Fire;
        particle.temperature = std::max(particle.temperature, 2600.0f);
        particle.motionX = particle.motionY = 0.0f;
        particle.blockedTicks = 0;
        initGasState(particle);
        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Fire);
        planetoid_.grid.disturb(px, py, particle.owner);
        thermalActive_ = true;
        ++thermalRevision_;
        ++visualRevision_;
    } else {
        eraseAt(px, py);
        ++visualRevision_;
    }
}

bool Simulation::updateNova(ParticleHandle handle, Particle& particle, bool forceTrigger) {
    const int px = particle.x(), py = particle.y();
    // 0.36.1: Idle Nova does not go off on plain contact; requires Fire/heat, Spark, or pressure.
    if (particle.aux0 == 0) {
        bool trigger = forceTrigger || particle.temperature >= 400.0f || std::abs(pressure_.sample(px, py).p) >= 16.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && (q->material == Material::Fire || q->material == Material::Plasma || q->material == Material::Lava)) {
                    trigger = true;
                    break;
                }
            }
        }
        if (!trigger) return false;
        particle.aux0 = 1;
        particle.countdown = 42 + static_cast<int>(rng_() % 12U);
        // Chain-arm neighboring idle Nova pixels so clusters implode together.
        for (int dy = -5; dy <= 5; ++dy) {
            for (int dx = -5; dx <= 5; ++dx) {
                if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 25) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && q->material == Material::Nova && q->aux0 == 0) {
                    q->aux0 = 1;
                    q->countdown = 39 + static_cast<int>(rng_() % 12U);
                    planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                    planetoid_.grid.disturb(nx, ny, q->owner);
                }
            }
        }
    }

    // Stage 1: Implosion pinch — intense negative pressure and inward suction.
    if (particle.countdown > 0) {
        --particle.countdown;
        planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
        pressure_.addPressure(px, py, -24.0f);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
                pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                      py + dy * PressureGrid::CellSize,
                                      -dx * inv * 2.6f, -dy * inv * 2.6f);
            }
        }
        particle.temperature = std::min(MaxTemperature, particle.temperature + 110.0f);
        planetoid_.grid.markThermalDirty(px, py, particle.owner);
        thermalActive_ = true;
        ++thermalRevision_;
        ++visualRevision_;
        return true;
    }

    // Stage 2: Plasma Rebound — massive positive shockwave, Plasma + Fire, and light flash.
    pressure_.addPressure(px, py, 165.0f);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
            pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                  py + dy * PressureGrid::CellSize,
                                  dx * inv * 9.5f, dy * inv * 9.5f);
        }
    }
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 18) continue;
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q || q->material == Material::Cryolite) continue;
            if (q->material == Material::Nova && q->aux0 == 0) {
                q->aux0 = 1;
                q->countdown = 2;
                planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                planetoid_.grid.disturb(nx, ny, q->owner);
            } else if (q->material != Material::Nova) {
                const float falloff = 1.0f / (1.0f + 0.22f * float(d2));
                q->temperature = std::min(MaxTemperature, q->temperature + 1200.0f * falloff);
                thermalActive_ = true;
                ++thermalRevision_;
            }
        }
    }
    // Emit a crisp flash of violet/blue-white photons outward.
    const int flashPhotons = 2 + static_cast<int>(rng_() % 2U);
    for (int i = 0; i < flashPhotons; ++i) {
        const double angle = (double(rng_()) / double(UINT32_MAX)) * 2.0 * std::numbers::pi;
        const double wavelength = 400.0 + (double(rng_() % 120U)); // vivid violet -> blue-white
        spawnPhoton(px, py, std::cos(angle) * settings_.photonSpeed,
                    std::sin(angle) * settings_.photonSpeed, wavelength, 2.5);
    }
    // Convert ~50% into Plasma, ~30% into hot Fire, erase ~20% for a clean core cavity.
    const unsigned roll = rng_() % 100U;
    if (roll < 80U) {
        const Material next = roll < 50U ? Material::Plasma : Material::Fire;
        particle.material = next;
        particle.temperature = std::max(particle.temperature, next == Material::Plasma ? 9000.0f : 3500.0f);
        particle.motionX = particle.motionY = 0.0f;
        particle.vx = particle.vy = particle.carryX = particle.carryY = 0.0f;
        particle.blockedTicks = 0;
        initGasState(particle);
        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, next);
        planetoid_.grid.disturb(px, py, particle.owner);
        thermalActive_ = true;
        ++thermalRevision_;
        ++visualRevision_;
    } else {
        eraseAt(px, py);
        ++visualRevision_;
    }
    return true;
}

bool Simulation::updateQuake(ParticleHandle handle, Particle& particle, bool forceTrigger) {
    const int px = particle.x(), py = particle.y();
    // 0.36.1: Idle Quake does not go off on plain contact; requires Fire/heat, Spark, or pressure.
    if (particle.aux0 == 0) {
        bool trigger = forceTrigger || particle.temperature >= 300.0f || std::abs(pressure_.sample(px, py).p) >= 16.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && (q->material == Material::Fire || q->material == Material::Plasma || q->material == Material::Lava)) {
                    trigger = true;
                    break;
                }
            }
        }
        if (!trigger) return false;
        particle.aux0 = 1;
        particle.countdown = 38 + static_cast<int>(rng_() % 12U);
        for (int dy = -5; dy <= 5; ++dy) {
            for (int dx = -5; dx <= 5; ++dx) {
                if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 25) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && q->material == Material::Quake && q->aux0 == 0) {
                    q->aux0 = 1;
                    q->countdown = 36 + static_cast<int>(rng_() % 12U);
                    planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                }
            }
        }
        return true;
    }

    const FieldSample gSample = gravityAt(px + 0.5f, py + 0.5f);
    float gx = 0.0f, gy = 1.0f;
    if (gSample.strength > 0.0f) {
        const float mag = std::hypot(gSample.x, gSample.y);
        if (mag > 1e-4f) {
            gx = gSample.x / mag;
            gy = gSample.y / mag;
        }
    }

    if (particle.countdown > 0) {
        --particle.countdown;
        planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
        if ((particle.countdown & 7) == 0) pressure_.addPressure(px, py, 2.5f);
        // Active burrowing every 2 ticks: drill straight down through crust, bypassing
        // rock stratificationResistance and powderSwapInterval.
        if ((particle.countdown & 1) == 0) {
            const int sx = std::clamp(int(std::lround(gx)), -1, 1);
            const int sy = std::clamp(int(std::lround(gy)), -1, 1);
            // Try primary gravity step, then two adjacent flanking steps.
            Cell tries[3] = {{sx, sy}, {sx, 0}, {0, sy}};
            if (sx == 0) { tries[1] = {1, sy}; tries[2] = {-1, sy}; }
            else if (sy == 0) { tries[1] = {sx, 1}; tries[2] = {sx, -1}; }
            else if (rng_() & 1U) std::swap(tries[1], tries[2]);

            for (Cell step : tries) {
                if (step.x == 0 && step.y == 0) continue;
                const int tx = px + step.x, ty = py + step.y;
                if (!planetoid_.grid.inBounds(tx, ty)) continue;
                const ParticleHandle th = planetoid_.grid.at(tx, ty);
                if (!th) {
                    planetoid_.grid.move(particle, handle, tx, ty);
                    particle.blockedTicks = 0;
                    ++visualRevision_;
                    break;
                }
                auto* q = particles_.get(th);
                if (!q || isSolid(q->material) || q->material == Material::Quake) continue;
                // Swap downward through rock, sand, soil, water, or gas!
                planetoid_.grid.exchange(particle, handle, *q, th);
                particle.blockedTicks = 0;
                q->blockedTicks = 0;
                ++visualRevision_;
                break;
            }
        }
        return true;
    }

    // Seismic detonation: massive subterranean shockwave + upward anti-gravity crust heave!
    pressure_.addPressure(px, py, 240.0f);
    for (int dy = -2; dy <= 2; ++dy) {
        for (int dx = -2; dx <= 2; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const float d = std::hypot(float(dx), float(dy));
            const float scale = (d <= 1.5f) ? 12.0f : 6.5f;
            pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                  py + dy * PressureGrid::CellSize,
                                  (dx / d) * scale, (dy / d) * scale);
        }
    }
    for (int dy = -9; dy <= 9; ++dy) {
        for (int dx = -9; dx <= 9; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 82) continue;
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q || isSolid(q->material)) continue;
            if (q->material == Material::Quake && q->aux0 == 0) {
                q->aux0 = 1;
                q->countdown = 2;
            } else if (!isFreeGas(*q)) {
                const float d = std::sqrt(float(d2));
                const float falloff = 1.0f / (1.0f + 0.14f * d);
                // Combine radial blast with anti-gravity upward heave so the overlying
                // crust erupts dramatically off the surface.
                const float kvx = ((dx / d) * 2.8f - gx * 1.4f) * falloff;
                const float kvy = ((dy / d) * 2.8f - gy * 1.4f) * falloff;
                q->vx = std::clamp(q->vx + kvx, -3.5f, 3.5f);
                q->vy = std::clamp(q->vy + kvy, -3.5f, 3.5f);
                q->blockedTicks = 0;
                planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                planetoid_.grid.disturb(nx, ny, q->owner);
            }
        }
    }
    const unsigned roll = rng_() % 100U;
    if (roll < 75U) {
        const Material next = roll < 25U ? Material::Fire : Material::Smoke;
        particle.material = next;
        particle.compressed = false;
        initGasState(particle);
        particle.temperature = std::max(particle.temperature, 700.0f);
        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, next);
        planetoid_.grid.disturb(px, py, particle.owner);
    } else {
        eraseAt(px, py);
    }
    ++visualRevision_;
    return true;
}

bool Simulation::updateFrost(ParticleHandle handle, Particle& particle, bool forceTrigger) {
    const int px = particle.x(), py = particle.y();
    // 0.36.1: Idle Frost does not go off on contact or Fire; requires cold (< -50 C), Spark, or pressure!
    if (particle.aux0 == 0) {
        const bool trigger = forceTrigger || particle.temperature < -50.0f || std::abs(pressure_.sample(px, py).p) >= 16.0f;
        if (!trigger) return false;
        particle.aux0 = 1;
        particle.countdown = 28 + static_cast<int>(rng_() % 10U);
        // Chain-arm neighboring idle Frost pixels so clusters cryo-implode together.
        for (int dy = -5; dy <= 5; ++dy) {
            for (int dx = -5; dx <= 5; ++dx) {
                if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 25) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && q->material == Material::Frost && q->aux0 == 0) {
                    q->aux0 = 1;
                    q->countdown = 26 + static_cast<int>(rng_() % 10U);
                    planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                    planetoid_.grid.disturb(nx, ny, q->owner);
                }
            }
        }
    }

    // Stage 1: Cryo-Implosion — negative suction pinch + chilling frost halo.
    if (particle.countdown > 0) {
        --particle.countdown;
        planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
        pressure_.addPressure(px, py, -20.0f);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
                pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                      py + dy * PressureGrid::CellSize,
                                      -dx * inv * 2.2f, -dy * inv * 2.2f);
            }
        }
        particle.temperature = std::max(MinTemperature, particle.temperature - 25.0f);
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 == 0 || d2 > 5) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && q->material != Material::Frost && q->material != Material::Calorite) {
                    q->temperature = std::max(MinTemperature, q->temperature - 45.0f);
                    planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                }
            }
        }
        planetoid_.grid.markThermalDirty(px, py, particle.owner);
        thermalActive_ = true;
        ++thermalRevision_;
        ++visualRevision_;
        return true;
    }

    // Stage 2: Flash-Freeze Shatter — sharp positive shockwave + deep cryo-quench!
    pressure_.addPressure(px, py, 155.0f);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
            pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                  py + dy * PressureGrid::CellSize,
                                  dx * inv * 8.5f, dy * inv * 8.5f);
        }
    }
    for (int dy = -10; dy <= 10; ++dy) {
        for (int dx = -10; dx <= 10; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 104) continue;
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q || q->material == Material::Calorite) continue;
            if (q->material == Material::Frost && q->aux0 == 0) {
                q->aux0 = 1;
                q->countdown = 2;
                planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                planetoid_.grid.disturb(nx, ny, q->owner);
            } else if (q->material != Material::Frost) {
                const float falloff = 1.0f / (1.0f + 0.08f * float(d2));
                const float chill = 1800.0f * falloff;
                q->temperature = std::max(MinTemperature, q->temperature - chill);
                planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                if (!isSolid(q->material) && !isFreeGas(*q) && d2 <= 49) {
                    const float d = std::sqrt(float(d2));
                    const float kick = 2.0f / (1.0f + 0.25f * d);
                    q->vx = std::clamp(q->vx + (dx / d) * kick, -3.0f, 3.0f);
                    q->vy = std::clamp(q->vy + (dy / d) * kick, -3.0f, 3.0f);
                    q->blockedTicks = 0;
                    planetoid_.grid.layer(q->owner).disturb(q->local.x, q->local.y);
                    planetoid_.grid.disturb(nx, ny, q->owner);
                }
                thermalActive_ = true;
                ++thermalRevision_;
            }
        }
    }
    // Emit a crisp flash of ice-blue photons outward.
    const int flashPhotons = 2 + static_cast<int>(rng_() % 2U);
    for (int i = 0; i < flashPhotons; ++i) {
        const double angle = (double(rng_()) / double(UINT32_MAX)) * 2.0 * std::numbers::pi;
        const double wavelength = 455.0 + (double(rng_() % 40U)); // crisp ice-blue
        spawnPhoton(px, py, std::cos(angle) * settings_.photonSpeed,
                    std::sin(angle) * settings_.photonSpeed, wavelength, 1.2);
    }
    // Convert ~45% into frigid Ice, ~35% into cryo Nitrogen/CO2 mist, erase ~20% for a clean shattered crater.
    const unsigned roll = rng_() % 100U;
    if (roll < 80U) {
        const Material next = roll < 45U ? Material::Ice : (roll < 65U ? Material::Nitrogen : Material::CO2);
        particle.material = next;
        particle.compressed = false;
        particle.temperature = (next == Material::Ice) ? -240.0f : -180.0f;
        particle.motionX = particle.motionY = 0.0f;
        particle.vx = particle.vy = particle.carryX = particle.carryY = 0.0f;
        particle.blockedTicks = 0;
        if (isGas(next)) initGasState(particle);
        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, next);
        planetoid_.grid.disturb(px, py, particle.owner);
        planetoid_.grid.markThermalDirty(px, py, particle.owner);
        thermalActive_ = true;
        ++thermalRevision_;
    } else {
        eraseAt(px, py);
    }
    ++visualRevision_;
    return true;
}

bool Simulation::updateDest(ParticleHandle handle, Particle& particle) {
    const int px = particle.x(), py = particle.y();
    auto isIndestructible = [](Material m) {
        return isSolid(m) || m == Material::BlackHole || m == Material::WhiteHole || m == Material::VacuumSeed;
    };
    auto pushDestFlash = [&](float x, float y, float radius, int maxAge) {
        if (explosiveFlashes_.size() < 320) {
            explosiveFlashes_.push_back({x, y, 0, maxAge, radius, 0});
        }
    };

    if (particle.aux1 == 0) {
        // Signature DEST behavior: attracted to high pressure!
        const float pR = pressure_.sample(px + 8, py).p;
        const float pL = pressure_.sample(px - 8, py).p;
        const float pD = pressure_.sample(px, py + 8).p;
        const float pU = pressure_.sample(px, py - 8).p;
        const float gpx = pR - pL, gpy = pD - pU;
        const float gpm = std::hypot(gpx, gpy);
        if (gpm > 1.2f) {
            const float pull = std::min(1.8f, gpm * 0.08f);
            particle.motionX += (gpx / gpm) * pull;
            particle.motionY += (gpy / gpm) * pull;
            const int sx = (particle.motionX >= 1.0f) ? 1 : (particle.motionX <= -1.0f ? -1 : 0);
            const int sy = (particle.motionY >= 1.0f) ? 1 : (particle.motionY <= -1.0f ? -1 : 0);
            if ((sx || sy) && tryMove(handle, particle, sx, sy)) {
                particle.motionX -= float(sx);
                particle.motionY -= float(sy);
            }
        }
        bool trigger = particle.temperature >= 260.0f || std::abs(pressure_.sample(px, py).p) >= 22.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && !isFreeGas(*q) && q->material != Material::Dest && !isIndestructible(q->material)) {
                    trigger = true;
                    break;
                }
            }
        }
        if (!trigger) return false;
        particle.aux1 = 1;
        particle.countdown = 16 + int(rng_() % 14U);
        pushDestFlash(float(px) + 0.5f, float(py) + 0.5f, 38.0f, 15);
        recordHistory(exclusiveBodyAt(px, py), HistoryCategory::Hazard, "explosive",
                      "DEST detonation", float(px), float(py), 180, "Explosive detonations", "DEST");
    }

    // Active DEST: releases massive pressure & intense heat, erodes neighbors, tunnels inward along gravity!
    pressure_.addPressure(px, py, 72.0f);
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
            pressure_.addVelocity(px + dx * PressureGrid::CellSize,
                                  py + dy * PressureGrid::CellSize,
                                  dx * inv * 4.5f, dy * inv * 4.5f);
        }
    }
    if ((particle.countdown & 1) == 0) {
        pushDestFlash(float(px) + 0.5f, float(py) + 0.5f, 34.0f + float(rng_() % 21U), 14);
    }

    // Vaporize / superheat surrounding matter within radius 4!
    for (int dy = -4; dy <= 4; ++dy) {
        for (int dx = -4; dx <= 4; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 16) continue;
            const int nx = px + dx, ny = py + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            auto* q = particles_.get(nh);
            if (!q || q->material == Material::Dest || isIndestructible(q->material)) continue;
            if (d2 <= 5 && q->solidGroup != 0) detachFromSolidGroup(nh, *q);
            if (d2 <= 2 && (rng_() % 100U) < 72U) {
                if ((rng_() % 100U) < 35U) {
                    q->material = Material::Plasma;
                    q->temperature = std::max(q->temperature, 6200.0f);
                    initGasState(*q);
                    planetoid_.grid.layer(q->owner).replace(q->local.x, q->local.y, nh, Material::Plasma);
                    planetoid_.grid.disturb(nx, ny, q->owner);
                } else {
                    eraseAt(nx, ny);
                }
            } else {
                q->temperature = std::min(MaxTemperature, q->temperature + 3800.0f / (1.0f + 0.25f * float(d2)));
                planetoid_.grid.markThermalDirty(nx, ny, q->owner);
            }
        }
    }
    thermalActive_ = true;
    ++thermalRevision_;
    ++visualRevision_;

    // Tunnel inward along local gravity (or into a non-indestructible neighbor in zero-G).
    const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
    int stepX = 0, stepY = 0;
    if (g.strength > 0.02f) {
        stepX = (std::abs(g.x) > 0.35f) ? (g.x > 0.0f ? 1 : -1) : 0;
        stepY = (std::abs(g.y) > 0.35f) ? (g.y > 0.0f ? 1 : -1) : 0;
        if (stepX == 0 && stepY == 0) {
            if (std::abs(g.x) >= std::abs(g.y)) stepX = g.x >= 0.0f ? 1 : -1;
            else stepY = g.y >= 0.0f ? 1 : -1;
        }
    } else {
        // In zero-G, burrow toward adjacent matter if any; otherwise pick a random direction.
        const Cell dirs[4] = {{1,0}, {-1,0}, {0,1}, {0,-1}};
        bool foundTarget = false;
        for (Cell d : dirs) {
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const auto* nq = particles_.get(planetoid_.grid.at(nx, ny));
            if (nq && !isFreeGas(*nq) && nq->material != Material::Dest && !isIndestructible(nq->material)) {
                stepX = d.x; stepY = d.y; foundTarget = true; break;
            }
        }
        if (!foundTarget) {
            const Cell d = dirs[rng_() & 3U];
            stepX = d.x; stepY = d.y;
        }
    }
    const int tx = px + stepX, ty = py + stepY;
    if (planetoid_.grid.inBounds(tx, ty)) {
        const ParticleHandle th = planetoid_.grid.at(tx, ty);
        const auto* tq = particles_.get(th);
        if (!tq) {
            tryMove(handle, particle, stepX, stepY);
        } else if (!isIndestructible(tq->material) && tq->material != Material::Dest) {
            eraseAt(tx, ty);
            tryMove(handle, particle, stepX, stepY);
        }
    }

    --particle.countdown;
    if (particle.countdown <= 0) {
        const int fx = particle.x(), fy = particle.y();
        pressure_.addPressure(fx, fy, 140.0f);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
                pressure_.addVelocity(fx + dx * PressureGrid::CellSize,
                                      fy + dy * PressureGrid::CellSize,
                                      dx * inv * 8.5f, dy * inv * 8.5f);
            }
        }
        for (int dy = -5; dy <= 5; ++dy) {
            for (int dx = -5; dx <= 5; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 == 0 || d2 > 25) continue;
                const int nx = fx + dx, ny = fy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && !isIndestructible(q->material)) {
                    q->temperature = std::min(MaxTemperature, q->temperature + 5500.0f / (1.0f + 0.22f * float(d2)));
                    planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                }
            }
        }
        pushDestFlash(float(fx) + 0.5f, float(fy) + 0.5f, 70.0f, 22);
        if ((rng_() % 100U) < 55U) {
            particle.material = Material::Plasma;
            particle.temperature = 8500.0f;
            particle.aux1 = 0;
            particle.countdown = -1;
            initGasState(particle);
            planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Plasma);
            planetoid_.grid.disturb(fx, fy, particle.owner);
        } else {
            eraseAt(fx, fy);
        }
    }
    return true;
}

bool Simulation::updateFireworks(ParticleHandle handle, Particle& particle, bool forceTrigger) {
    const int px = particle.x(), py = particle.y();
    auto stepThroughGas = [&](ParticleHandle h, Particle& cur, int sx, int sy) -> bool {
        const int nx = cur.x() + sx, ny = cur.y() + sy;
        if (!planetoid_.grid.inBounds(nx, ny)) return false;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) return tryMove(h, cur, sx, sy);
        if (const auto* q = particles_.get(nh); q && isFreeGas(*q)) {
            return swapParticles(h, nh);
        }
        return false;
    };

    if (particle.aux1 == 0) {
        // Dormant orange powder: ignites on Fire, Plasma, Lava, heat >= 220 C, or Spark.
        bool ignite = forceTrigger || particle.temperature >= 220.0f;
        if (!ignite) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (!q) continue;
                if (q->material == Material::Fire || q->material == Material::Plasma ||
                    q->material == Material::Lava) {
                    ignite = true;
                    break;
                }
            }
        }
        if (!ignite) return false;
        const int baseRise = 26 + int(rng_() % 16U);
        particle.aux1 = 1; // Lit rocket!
        particle.countdown = baseRise;
        particle.aux0 = int(rng_() % 27U) - 13; // subtle lateral spread
        particle.temperature = std::max(particle.temperature, 340.0f);
        hasActiveFireworks_ = true;
        // Launch nearby dormant fireworks within a ~5 px neighborhood simultaneously-ish (without cascading)!
        for (int dy = -5; dy <= 5; ++dy) {
            for (int dx = -5; dx <= 5; ++dx) {
                if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 25) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                auto* nq = particles_.get(nh);
                if (!nq || nq->material != Material::Fireworks || nq->aux1 != 0) continue;
                if (nq->solidGroup != 0) detachFromSolidGroup(nh, *nq);
                nq->aux1 = 1;
                nq->countdown = std::max(18, baseRise + int(rng_() % 9U) - 4);
                nq->aux0 = int(rng_() % 27U) - 13;
                nq->temperature = std::max(nq->temperature, 340.0f);
                planetoid_.grid.layer(nq->owner).disturb(nq->local.x, nq->local.y);
            }
        }
        ++visualRevision_;
        return true;
    }

    hasActiveFireworks_ = true;

    if (particle.aux1 == 1) {
        // Stage 1: Skyrocketing upward against local gravity, slowing near apogee!
        const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
        float ux = 0.0f, uy = -1.0f;
        if (g.strength > 0.02f) {
            ux = -g.x;
            uy = -g.y;
        }
        const float tx = -uy, ty = ux;
        const float wobble = float(particle.aux0) * 0.025f;
        const float thrust = (particle.countdown <= 6) ? (0.45f + 0.18f * float(particle.countdown)) : 1.65f;
        particle.motionX += ux * thrust + tx * wobble;
        particle.motionY += uy * thrust + ty * wobble;
        Particle* cur = &particle;
        bool moved = false;
        for (int step = 0; step < 2; ++step) {
            const int sx = (cur->motionX >= 1.0f) ? 1 : (cur->motionX <= -1.0f ? -1 : 0);
            const int sy = (cur->motionY >= 1.0f) ? 1 : (cur->motionY <= -1.0f ? -1 : 0);
            if (!sx && !sy) break;
            const int oldX = cur->x(), oldY = cur->y();
            if (stepThroughGas(handle, *cur, sx, sy)) {
                cur->motionX -= float(sx);
                cur->motionY -= float(sy);
                moved = true;
                if ((rng_() % 100U) < 35U && planetoid_.grid.inBounds(oldX, oldY) && !planetoid_.grid.at(oldX, oldY)) {
                    if (spawn((rng_() % 3U) == 0U ? Material::Fire : Material::Smoke, oldX, oldY)) {
                        setTemperature(oldX, oldY, 260.0f);
                    }
                    cur = particles_.get(handle);
                    if (!cur) return true;
                }
            } else {
                break;
            }
        }
        --cur->countdown;
        if (cur->countdown <= 0 || (!moved && cur->countdown < 18)) {
            // Stage 3: Brief dramatic hang/pause at apogee before popping!
            cur->aux1 = 3;
            cur->countdown = 7 + int(rng_() % 5U); // 7..11 tick apex hang
            cur->motionX = cur->motionY = 0.0f;
            ++visualRevision_;
        }
        return true;
    }

    if (particle.aux1 == 3) {
        // Stage 3: Brief apogee pause -> BIG vibrant rainbow pop!
        --particle.countdown;
        if (particle.countdown > 0) return true;
        const int bx = particle.x(), by = particle.y();
        const float origMass = std::max(0.05f, particle.mass);
        pressure_.addPressure(bx, by, 14.0f);
        const int emberCount = 18 + int(rng_() % 7U); // 18..24 lush rainbow embers!
        const float emberMass = origMass / float(emberCount);
        const int baseHue = int(rng_() % 360U);
        const bool multiHue = (rng_() % 3U) != 0U;
        if (explosiveFlashes_.size() < 320) {
            explosiveFlashes_.push_back({float(bx) + 0.5f, float(by) + 0.5f, 0, 14, 24.0f, 2,
                                         static_cast<std::uint16_t>(baseHue)});
        }
        recordHistory(exclusiveBodyAt(bx, by), HistoryCategory::Hazard, "explosive",
                      "Fireworks burst", float(bx), float(by), 180, "Explosive detonations", "Fireworks");
        int spawned = 1;
        for (int i = 1; i < emberCount; ++i) {
            const float ang = (2.0f * std::numbers::pi_v<float> * float(i)) / float(emberCount) +
                              float(rng_() % 20U) * 0.015f;
            const float spd = 1.85f + float(rng_() % 165U) * 0.01f;
            int ex = bx, ey = by;
            bool placed = false;
            for (int r = 1; r <= 4; ++r) {
                const int cx = bx + int(std::lround(std::cos(ang) * float(r)));
                const int cy = by + int(std::lround(std::sin(ang) * float(r)));
                if (!planetoid_.grid.inBounds(cx, cy)) break;
                if (!planetoid_.grid.at(cx, cy)) { ex = cx; ey = cy; placed = true; break; }
            }
            if (!placed) continue;
            if (spawn(Material::Fireworks, ex, ey)) {
                if (auto* ep = particles_.get(planetoid_.grid.at(ex, ey))) {
                    ep->aux1 = 2; // Rainbow ember
                    ep->aux0 = multiHue ? ((baseHue + i * 31) % 360) : ((baseHue + int(rng_() % 28U)) % 360);
                    ep->mass = emberMass;
                    ep->temperature = 360.0f;
                    ep->vx = std::cos(ang) * spd;
                    ep->vy = std::sin(ang) * spd;
                    ep->countdown = 50 + int(rng_() % 48U);
                    ++spawned;
                }
            }
        }
        if (auto* cur = particles_.get(handle)) {
            cur->aux1 = 2;
            cur->aux0 = baseHue;
            cur->mass = origMass / float(std::max(1, spawned));
            cur->temperature = 360.0f;
            cur->vx = float(int(rng_() % 240U) - 120) * 0.01f;
            cur->vy = float(int(rng_() % 240U) - 120) * 0.01f;
            cur->countdown = 52 + int(rng_() % 44U);
        }
        ++visualRevision_;
        return true;
    }

    // aux1 == 2: Rainbow ember drifting ballistically, decaying gently into Smoke!
    const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
    particle.vx = particle.vx * 0.968f + g.x * 0.048f;
    particle.vy = particle.vy * 0.968f + g.y * 0.048f;
    particle.motionX += particle.vx;
    particle.motionY += particle.vy;
    for (int step = 0; step < 3; ++step) {
        const int sx = (particle.motionX >= 1.0f) ? 1 : (particle.motionX <= -1.0f ? -1 : 0);
        const int sy = (particle.motionY >= 1.0f) ? 1 : (particle.motionY <= -1.0f ? -1 : 0);
        if (!sx && !sy) break;
        if (stepThroughGas(handle, particle, sx, sy)) {
            particle.motionX -= float(sx);
            particle.motionY -= float(sy);
        } else {
            particle.vx *= -0.3f;
            particle.vy *= -0.3f;
            particle.motionX = particle.motionY = 0.0f;
            break;
        }
    }
    --particle.countdown;
    if (particle.countdown <= 0) {
        const int ex = particle.x(), ey = particle.y();
        if ((rng_() % 100U) < 40U) {
            particle.material = Material::Smoke;
            particle.aux0 = 0;
            particle.aux1 = 0;
            particle.countdown = -1;
            particle.temperature = 140.0f;
            initGasState(particle);
            planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Smoke);
            planetoid_.grid.disturb(ex, ey, particle.owner);
        } else {
            eraseAt(ex, ey);
        }
        ++visualRevision_;
    }
    return true;
}

bool Simulation::updateChaffBomb(ParticleHandle handle, Particle& particle, bool forceTrigger) {
    const int px = particle.x(), py = particle.y();
    bool trigger = forceTrigger || particle.temperature >= 250.0f || std::abs(pressure_.sample(px, py).p) >= 18.0f;
    if (!trigger) {
        for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (q && (q->material == Material::Fire || q->material == Material::Plasma || q->material == Material::Lava)) {
                trigger = true;
                break;
            }
        }
    }
    if (!trigger) return false;

    // Collect the entire connected component of ChaffBomb pixels (8-neighbors, up to 512)
    // so the whole charge detonates simultaneously in one big synchronized cloud!
    recordHistory(exclusiveBodyAt(px, py), HistoryCategory::Hazard, "explosive",
                  "Chaff Bomb burst", float(px), float(py), 180, "Explosive detonations", "Chaff Bomb");
    struct ChaffSeed { ParticleHandle h; int x, y; float mass; };
    std::vector<ChaffSeed> comp;
    comp.reserve(64);
    std::vector<ParticleHandle> queue;
    queue.push_back(handle);
    std::unordered_map<ParticleHandle, bool> seen;
    seen.emplace(handle, true);
    for (std::size_t qi = 0; qi < queue.size() && comp.size() < 512; ++qi) {
        const ParticleHandle ch = queue[qi];
        auto* cp = particles_.get(ch);
        if (!cp || cp->material != Material::ChaffBomb) continue;
        if (cp->solidGroup != 0) detachFromSolidGroup(ch, *cp);
        const int cx = cp->x(), cy = cp->y();
        comp.push_back({ch, cx, cy, std::max(0.1f, cp->mass)});
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = cx + dx, ny = cy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || seen.count(nh)) continue;
                const auto* nq = particles_.get(nh);
                if (nq && nq->material == Material::ChaffBomb) {
                    seen.emplace(nh, true);
                    queue.push_back(nh);
                }
            }
        }
    }

    auto tryPlaceChaff = [&](int cx, int cy, float vx, float vy, std::vector<ParticleHandle>& out) -> bool {
        if (!planetoid_.grid.inBounds(cx, cy)) return false;
        const ParticleHandle existing = planetoid_.grid.at(cx, cy);
        if (existing) {
            const auto* eq = particles_.get(existing);
            if (!eq || !isFreeGas(*eq)) return false;
            bool nudged = false;
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}, Cell{1,1}, Cell{-1,-1}, Cell{1,-1}, Cell{-1,1}}) {
                const int gx = cx + d.x, gy = cy + d.y;
                if (planetoid_.grid.inBounds(gx, gy) && !planetoid_.grid.at(gx, gy)) {
                    auto* mq = particles_.get(existing);
                    if (mq && tryMove(existing, *mq, d.x, d.y)) { nudged = true; break; }
                }
            }
            if (!nudged) return false;
        }
        if (spawn(Material::Chaff, cx, cy)) {
            const ParticleHandle ch = planetoid_.grid.at(cx, cy);
            if (auto* cp = particles_.get(ch)) {
                cp->temperature = 45.0f;
                cp->vx = vx;
                cp->vy = vy;
                out.push_back(ch);
                return true;
            }
        }
        return false;
    };

    // High pressure, low heat, mass-conserving burst of 15 ultra-light reflective Chaff pixels per charge!
    static constexpr int TargetPieces = 15;
    for (const ChaffSeed& seed : comp) {
        pressure_.addPressure(seed.x, seed.y, 76.0f);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
                pressure_.addVelocity(seed.x + dx * PressureGrid::CellSize,
                                      seed.y + dy * PressureGrid::CellSize,
                                      dx * inv * 5.2f, dy * inv * 5.2f);
            }
        }
        std::vector<ParticleHandle> spawnedChaff;
        spawnedChaff.reserve(TargetPieces);
        spawnedChaff.push_back(seed.h);
        const float phase = float(rng_() % 100U) * 0.0628f;
        for (int i = 1; i < TargetPieces; ++i) {
            const float ang = phase + (2.0f * std::numbers::pi_v<float> * float(i)) / float(TargetPieces) +
                              float(rng_() % 25U) * 0.012f;
            const float spd = 1.6f + float(rng_() % 200U) * 0.01f;
            const float ca = std::cos(ang), sa = std::sin(ang);
            bool placed = false;
            for (int r = 1; r <= 18 && !placed; ++r) {
                const int bx = seed.x + int(std::lround(ca * float(r)));
                const int by = seed.y + int(std::lround(sa * float(r)));
                if (tryPlaceChaff(bx, by, ca * spd, sa * spd, spawnedChaff)) { placed = true; break; }
                if (r >= 2) {
                    const int ox = int(std::lround(-sa)), oy = int(std::lround(ca));
                    if (tryPlaceChaff(bx + ox, by + oy, ca * spd, sa * spd, spawnedChaff)) { placed = true; break; }
                    if (tryPlaceChaff(bx - ox, by - oy, ca * spd, sa * spd, spawnedChaff)) { placed = true; break; }
                }
            }
        }
        const float pieceMass = seed.mass / float(std::max<std::size_t>(1, spawnedChaff.size()));
        for (ParticleHandle ch : spawnedChaff) {
            if (auto* cp = particles_.get(ch)) cp->mass = pieceMass;
        }
        if (auto* self = particles_.get(seed.h)) {
            self->material = Material::Chaff;
            self->temperature = 45.0f;
            self->mass = pieceMass;
            self->blockedTicks = 0;
            planetoid_.grid.layer(self->owner).replace(self->local.x, self->local.y, seed.h, Material::Chaff);
            planetoid_.grid.disturb(seed.x, seed.y, self->owner);
        }
    }
    ++visualRevision_;
    return true;
}

bool Simulation::updateChaff(ParticleHandle handle, Particle& particle) {
    // At high temperature (>= 500 C), Chaff foil sinters/merges with neighboring Chaff
    // to reconsolidate back into normal-density Iron!
    if (particle.temperature < 500.0f) return false;
    const int px = particle.x(), py = particle.y();
    if (particle.mass < 0.95f) {
        for (int dy = -3; dy <= 3 && particle.mass < 0.98f; ++dy) {
            for (int dx = -3; dx <= 3 && particle.mass < 0.98f; ++dx) {
                if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 10) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || nh == handle) continue;
                auto* q = particles_.get(nh);
                if (!q || q->material != Material::Chaff) continue;
                const float combined = particle.mass + q->mass;
                const float avgT = (particle.temperature * particle.mass + q->temperature * q->mass) /
                                   std::max(0.001f, combined);
                particle.mass = combined;
                particle.temperature = avgT;
                eraseAt(nx, ny);
            }
        }
    }
    if (particle.mass >= 0.95f) {
        particle.material = Material::Iron;
        particle.mass = std::max(1.0f, particle.mass);
        particle.blockedTicks = 0;
        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Iron);
        planetoid_.grid.disturb(px, py, particle.owner);
        ++visualRevision_;
        return true;
    }
    return false;
}

bool Simulation::updateCluster(ParticleHandle handle, Particle& particle, bool forceTrigger) {
    const int px = particle.x(), py = particle.y();
    auto stepThroughGas = [&](ParticleHandle h, Particle& cur, int sx, int sy) -> bool {
        const int nx = cur.x() + sx, ny = cur.y() + sy;
        if (!planetoid_.grid.inBounds(nx, ny)) return false;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh) return tryMove(h, cur, sx, sy);
        if (const auto* q = particles_.get(nh); q && isFreeGas(*q)) {
            return swapParticles(h, nh);
        }
        return false;
    };

    if (particle.aux1 == 0) {
        // Stage 0 (Dormant): ignites on Fire/Plasma/Lava/heat/pressure/Spark -> launches skyward!
        bool trigger = forceTrigger || particle.temperature >= 240.0f || std::abs(pressure_.sample(px, py).p) >= 18.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && (q->material == Material::Fire || q->material == Material::Plasma ||
                          q->material == Material::Lava ||
                          (q->material == Material::Cluster && q->aux1 == 1))) {
                    trigger = true;
                    break;
                }
            }
        }
        if (!trigger) return false;
        particle.aux1 = 1; // Stage 1: Rocket launch before splitting!
        particle.aux0 = int(rng_() % 29U) - 14; // slight lateral spread
        particle.countdown = 22 + int(rng_() % 18U);
        particle.temperature = std::max(particle.temperature, 320.0f);
        ++visualRevision_;
        return true;
    }

    if (particle.aux1 == 1) {
        // Stage 1: Shoot upward against local gravity to gain altitude before splitting!
        Particle* cur = &particle;
        const FieldSample g = gravityAt(float(cur->x()) + 0.5f, float(cur->y()) + 0.5f);
        float ux = 0.0f, uy = -1.0f;
        if (g.strength > 0.02f) {
            ux = -g.x;
            uy = -g.y;
        } else {
            const float ang = float(cur->visualSeed % 360U) * (std::numbers::pi_v<float> / 180.0f);
            ux = std::cos(ang);
            uy = std::sin(ang);
        }
        const float tx = -uy, ty = ux;
        const float wobble = float(cur->aux0) * 0.028f;
        cur->motionX += ux * 1.85f + tx * wobble;
        cur->motionY += uy * 1.85f + ty * wobble;
        bool moved = false;
        for (int step = 0; step < 3; ++step) {
            const int sx = (cur->motionX >= 1.0f) ? 1 : (cur->motionX <= -1.0f ? -1 : 0);
            const int sy = (cur->motionY >= 1.0f) ? 1 : (cur->motionY <= -1.0f ? -1 : 0);
            if (!sx && !sy) break;
            const int oldX = cur->x(), oldY = cur->y();
            if (stepThroughGas(handle, *cur, sx, sy)) {
                cur->motionX -= float(sx);
                cur->motionY -= float(sy);
                moved = true;
                if ((rng_() % 100U) < 40U && planetoid_.grid.inBounds(oldX, oldY) && !planetoid_.grid.at(oldX, oldY)) {
                    if (spawn((rng_() % 3U) == 0U ? Material::Fire : Material::Smoke, oldX, oldY)) {
                        setTemperature(oldX, oldY, 260.0f);
                    }
                    cur = particles_.get(handle);
                    if (!cur) return true;
                }
            } else {
                break;
            }
        }
        --cur->countdown;
        if (cur->countdown <= 0 || (!moved && cur->countdown < 14)) {
            // Apogee reached: pop open into 7 armed mini-bomblets fanning out!
            const int bx = cur->x(), by = cur->y();
            const float origMass = std::max(0.1f, cur->mass);
            pressure_.addPressure(bx, by, 24.0f);
            recordHistory(exclusiveBodyAt(bx, by), HistoryCategory::Hazard, "explosive",
                          "Cluster bomb burst", float(bx), float(by), 180, "Explosive detonations", "Cluster");
            const float upAng = std::atan2(uy, ux);
            static constexpr int SubCount = 7;
            for (int i = 0; i < SubCount; ++i) {
                const float ang = (g.strength > 0.02f)
                    ? (upAng + (-1.25f + 2.50f * float(i) / float(SubCount - 1)))
                    : (2.0f * std::numbers::pi_v<float> * float(i) / float(SubCount));
                const float spd = 2.2f + float(rng_() % 160U) * 0.01f;
                for (int r = 1; r <= 4; ++r) {
                    const int cx = bx + int(std::lround(std::cos(ang) * float(r)));
                    const int cy = by + int(std::lround(std::sin(ang) * float(r)));
                    if (!planetoid_.grid.inBounds(cx, cy)) break;
                    if (!planetoid_.grid.at(cx, cy)) {
                        if (spawn(Material::Cluster, cx, cy)) {
                            if (auto* bp = particles_.get(planetoid_.grid.at(cx, cy))) {
                                bp->aux1 = 2; // Stage 2: Armed bomblet
                                bp->aux0 = 0; // Flight ticks
                                bp->mass = origMass / float(SubCount);
                                bp->temperature = 380.0f;
                                bp->vx = std::cos(ang) * spd;
                                bp->vy = std::sin(ang) * spd;
                                bp->countdown = 45 + int(rng_() % 36U);
                            }
                        }
                        break;
                    }
                }
            }
            if (auto* self = particles_.get(handle)) {
                self->material = Material::Fire;
                self->temperature = 1400.0f;
                self->aux1 = 0;
                self->countdown = -1;
                initGasState(*self);
                planetoid_.grid.layer(self->owner).replace(self->local.x, self->local.y, handle, Material::Fire);
                planetoid_.grid.disturb(bx, by, self->owner);
            }
            thermalActive_ = true;
            ++visualRevision_;
        }
        return true;
    }

    // Stage 2 (aux1 == 2): Armed bomblet arcing ballistically under gravity; detonates on impact or fuse expiry!
    Particle* cur = &particle;
    ++cur->aux0;
    const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
    if (g.strength > 0.02f) {
        cur->vx += g.x * 0.14f;
        cur->vy += g.y * 0.14f;
    } else if (natural_) {
        const Vec2 a = debrisAcceleration(float(px) + 0.5f, float(py) + 0.5f);
        cur->vx += a.x * 4.0f;
        cur->vy += a.y * 4.0f;
    }
    cur->motionX += cur->vx;
    cur->motionY += cur->vy;
    bool hit = false;
    for (int step = 0; step < 4; ++step) {
        const int sx = (cur->motionX >= 1.0f) ? 1 : (cur->motionX <= -1.0f ? -1 : 0);
        const int sy = (cur->motionY >= 1.0f) ? 1 : (cur->motionY <= -1.0f ? -1 : 0);
        if (!sx && !sy) break;
        const int nx = cur->x() + sx, ny = cur->y() + sy;
        if (!planetoid_.grid.inBounds(nx, ny)) { hit = true; break; }
        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
        if (q && !isFreeGas(*q) && q->material != Material::Cluster) {
            if (cur->aux0 >= 8) { hit = true; break; }
        }
        const int oldX = cur->x(), oldY = cur->y();
        if (stepThroughGas(handle, *cur, sx, sy)) {
            cur->motionX -= float(sx);
            cur->motionY -= float(sy);
            if ((rng_() % 100U) < 25U && planetoid_.grid.inBounds(oldX, oldY) && !planetoid_.grid.at(oldX, oldY)) {
                spawn(Material::Smoke, oldX, oldY);
                cur = particles_.get(handle);
                if (!cur) return true;
            }
        } else {
            if (cur->aux0 >= 8) hit = true;
            break;
        }
    }
    --cur->countdown;
    if (hit || cur->countdown <= 0) {
        const int fx = cur->x(), fy = cur->y();
        pressure_.addPressure(fx, fy, 48.0f);
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const float inv = (dx != 0 && dy != 0) ? 0.7071f : 1.0f;
                pressure_.addVelocity(fx + dx * PressureGrid::CellSize,
                                      fy + dy * PressureGrid::CellSize,
                                      dx * inv * 4.5f, dy * inv * 4.5f);
            }
        }
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 == 0 || d2 > 5) continue;
                const int nx = fx + dx, ny = fy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (auto* q = particles_.get(planetoid_.grid.at(nx, ny))) {
                    q->temperature = std::min(MaxTemperature, q->temperature + 520.0f / (1.0f + 0.3f * float(d2)));
                    planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                }
            }
        }
        thermalActive_ = true;
        ++thermalRevision_;
        if ((rng_() % 100U) < 60U) {
            cur->material = Material::Fire;
            cur->temperature = 2100.0f;
            cur->aux0 = 0;
            cur->aux1 = 0;
            cur->countdown = -1;
            initGasState(*cur);
            planetoid_.grid.layer(cur->owner).replace(cur->local.x, cur->local.y, handle, Material::Fire);
            planetoid_.grid.disturb(fx, fy, cur->owner);
        } else {
            eraseAt(fx, fy);
        }
        ++visualRevision_;
    }
    return true;
}

bool Simulation::updateFlashbang(ParticleHandle handle, Particle& particle, bool forceTrigger) {
    const int px = particle.x(), py = particle.y();
    bool trigger = forceTrigger || particle.temperature >= 220.0f || std::abs(pressure_.sample(px, py).p) >= 16.0f;
    if (!trigger) {
        for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (q && (q->material == Material::Fire || q->material == Material::Plasma || q->material == Material::Lava)) {
                trigger = true;
                break;
            }
        }
    }
    if (!trigger) return false;

    // Low pressure & modest heat, but unleashes a blinding radial burst of visible + UV photons!
    pressure_.addPressure(px, py, 12.0f);
    recordHistory(exclusiveBodyAt(px, py), HistoryCategory::Hazard, "explosive",
                  "Flashbang detonation", float(px), float(py), 180, "Explosive detonations", "Flashbang");
    if (explosiveFlashes_.size() < 320) {
        explosiveFlashes_.push_back({float(px) + 0.5f, float(py) + 0.5f, 0, 18, 44.0f, 1});
    }
    static constexpr int PhotonCount = 40;
    const float phase = float(rng_() % 100U) * 0.001f;
    for (int i = 0; i < PhotonCount && photons_.size() < MaxPhotonPixels; ++i) {
        const float ang = phase + (2.0f * std::numbers::pi_v<float> * float(i)) / float(PhotonCount);
        const double vx = std::cos(ang) * 6.0;
        const double vy = std::sin(ang) * 6.0;
        // Alternating intense blue-white visible (460 nm) and UV (270 nm) packets!
        const double wl = (i & 1) ? 270.0 : 460.0;
        const double wt = (i & 1) ? 28.0 : 36.0;
        spawnPhoton(px, py, vx, vy, wl, wt);
    }
    if ((rng_() % 100U) < 40U) {
        particle.material = Material::Smoke;
        particle.temperature = 180.0f;
        initGasState(particle);
        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Smoke);
        planetoid_.grid.disturb(px, py, particle.owner);
    } else {
        eraseAt(px, py);
    }
    ++visualRevision_;
    return true;
}


} // namespace sim
