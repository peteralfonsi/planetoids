#include "Simulation.hpp"
#include "Movement.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <numbers>

#ifdef SIM_PROFILE
#include "Profile.hpp"
#endif

namespace sim {
using namespace movement;

Simulation::Simulation(int width, int height)
    : planetoid_(width, height),
      pressure_(width, height),
      rng_(0xC0A1E5CEU) {
    setPhotosynthesisEnabled(SpeciesId::Grass, true);
    setPhotosynthesisEnabled(SpeciesId::Tree, true);
    setPhotosynthesisEnabled(SpeciesId::Moss, true);
    seedDemo();
}

void Simulation::registerRadioactive(ParticleHandle handle) {
    auto* radioactive = particles_.get(handle);
    if (!radioactive || radioactive->material != Material::Bremsstrahlite) return;
    if (radioactive->countdown > 0) return;
    radioactive->aux0 = std::uniform_int_distribution<int>(40, 120)(radiationRng_);
    radioactive->countdown = std::uniform_int_distribution<int>(100, 300)(radiationRng_);
    radioactiveHandles_.push_back(handle);
}

bool Simulation::spawn(Material material, int x, int y, std::uint32_t seed, Material origin) {
    if (!planetoid_.grid.inBounds(x, y) || planetoid_.grid.at(x, y) != 0) return false;
    if (material == Material::Grail) return addSource({{x,y}, {x,y}, 0, 160, 1});
    if (seed == 0) seed = rng_();

    const ParticleHandle handle = particles_.create(material, x, y, seed);
    const int owner = isSolid(material) ? -1 : field().owner(x,y);
    if (!planetoid_.grid.insert(*particles_.get(handle),handle,owner)) {
        particles_.destroy(handle);
        return false;
    }
    if((material==Material::Lava || material==Material::GaseousRock) && origin!=Material{}) {
        auto* p=particles_.get(handle);
        p->phaseOrigin=origin;
        if(material==Material::Lava)
            p->temperature=std::min(MaxTemperature,std::max(p->temperature,thermalProperties(origin).heatPoint+100));
    }
    if(material==Material::Bremsstrahlite) {
        auto* radioactive=particles_.get(handle);
        radioactive->aux0=std::uniform_int_distribution<int>(40,120)(radiationRng_);
        radioactive->countdown=std::uniform_int_distribution<int>(100,300)(radiationRng_);
        radioactiveHandles_.push_back(handle);
    } else if (material == Material::Sponge) {
        auto* sp = particles_.get(handle);
        sp->aux0 = 0;
        sp->aux1 = spongeCapacity_;
    } else if (material == Material::Phosphor) {
        auto* ph = particles_.get(handle);
        ph->aux0 = int(std::lround(phosphorWavelength_));
        ph->aux1 = int(std::lround(phosphorWeight_));
    } else if (material == Material::Chronite) {
        auto* ch = particles_.get(handle);
        ch->aux0 = std::clamp(int(std::lround(chroniteDefaultScale_ * 100.0f)), 1, 1000000);
        ch->aux1 = chroniteDefaultUseGcm_ ? 1 : 0;
        chroniteHandles_.push_back(handle);
        refreshChroniteFields();
    }
    if (isSeedMaterial(material)) {
        const std::uint64_t bodyId = exclusiveBodyAt(x, y);
        if (bodyId != 0) seedOrigins_[handle] = {bodyId, tickCount_, 0, 0};
    }
    if (isGas(material)) initGasState(*particles_.get(handle));
    if (material == Material::Lava) hasLava_ = true;
    if (surfaceTensionProperties(material).enabled) {
        hasMembraneLiquid_ = true;
        membraneLiquidPool_.push_back(handle);
    }
    if (!isSolid(material)) {
        const auto* sp = particles_.get(handle);
        if (scheduledChunks_.empty() || particleCount() <= 15000) {
            scheduled_.push_back(handle);
            scheduleDirty_ = true;
        } else {
            // O(1) append on large worlds so spawning sparks/fire/brushes never
            // triggers a full 200k-particle scheduled_ rebuild.
            const std::size_t b = scheduled_.size();
            scheduled_.push_back(handle);
            if (!scheduledChunks_.empty() && scheduledChunks_.back().end == b &&
                !scheduledChunks_.back().pureGas && !scheduledChunks_.back().settledPowder &&
                scheduledChunks_.back().owner == sp->owner &&
                (scheduledChunks_.back().end - scheduledChunks_.back().begin) < 256) {
                scheduledChunks_.back().end = b + 1;
                if (isGas(material)) scheduledChunks_.back().hasGas = true;
            } else {
                scheduledChunks_.push_back({b, b + 1, sp->owner, sp->local.x & ~63, sp->local.y & ~63,
                                            sp->x() & ~63, sp->y() & ~63, false, isGas(material), false, -1});
            }
        }
    }
    if(particles_.get(handle)->temperature!=AmbientTemperature) thermalActive_=true;
    return true;
}

bool Simulation::mixPair(int x, int y, int nx, int ny) {
    if (std::abs(x - nx) > 1 || std::abs(y - ny) > 1) return false;
    const auto a = planetoid_.grid.at(x, y), b = planetoid_.grid.at(nx, ny);
    auto* first = particles_.get(a);
    auto* second = particles_.get(b);
    if (!first || !second || a == b || isSolid(first->material) ||
        isSolid(second->material) || first->solidGroup != 0 || second->solidGroup != 0 || !swapParticles(a, b)) return false;
    first->blockedTicks = second->blockedTicks = 0;
    return true;
}

std::size_t Simulation::eraseConnected(int x,int y) {
    const auto* start=particles_.get(planetoid_.grid.at(x,y));
    if(!start) return 0;
    const auto material=start->material;
    std::vector<Cell> pending{{x,y}};
    std::size_t erased=0;
    while(!pending.empty()) {
        const auto c=pending.back(); pending.pop_back();
        const auto* p=particles_.get(planetoid_.grid.at(c.x,c.y));
        if(!p || p->material!=material) continue;
        if(!eraseAt(c.x,c.y)) continue;
        ++erased;
        pending.push_back({c.x-1,c.y}); pending.push_back({c.x+1,c.y});
        pending.push_back({c.x,c.y-1}); pending.push_back({c.x,c.y+1});
    }
    return erased;
}

bool Simulation::eraseAt(int x, int y) {
    const ParticleHandle handle = planetoid_.grid.at(x, y);
    if (handle == 0) return false;
    auto* p = particles_.get(handle);
    if (p->solidGroup != 0) detachFromSolidGroup(handle, *p);
    if (p->membraneId != 0) detachFromMembrane(handle, *p);
    if (p->lifeId != 0) detachFromOrganism(handle, *p);
    if (p->material == Material::Phosphor) phosphorEnergy_.erase(handle);
    if (isSeedMaterial(p->material)) seedOrigins_.erase(handle);
    planetoid_.grid.remove(*p,handle);
    if (p->material == Material::Grail) {
        particles_.destroy(handle);
        auto& grids = planetoid_.field.grids;
        for (auto h : particles_.activeHandles()) {
            auto* grain = particles_.get(h);
            if (grain && grain->owner >= 0 && grids[grain->owner].anchor == handle)
                planetoid_.grid.transfer(*grain,h,-1);
        }
        std::erase_if(grids, [&](const auto& g) { return g.anchor == handle; });
        planetoid_.grid.reindex();
        for (auto h : particles_.activeHandles()) {
            if (auto* grain = particles_.get(h); grain && grain->frame)
                for (int i = 0; i < int(grids.size()); ++i)
                    if (&grids[i].local->offset == grain->frame) grain->owner = i;
        }
        refreshOwners();
        fieldChanged_ = true;
        return true;
    }
    if (natural_ && !isSolid(p->material) && !isFreeGas(*p) && particleCount() <= 50000)
        discoveryPending_ = true;
    if (!isFreeGas(*p)) scheduleDirty_ = true;
    return particles_.destroy(handle);
}

void Simulation::clear() {
    photons_.clear(); photonTrails_.clear(); radioactiveHandles_.clear(); chroniteHandles_.clear(); chroniteFields_.clear();
    phosphorEnergy_.clear();
    pressure_.clear();
    for (ParticleHandle handle : particles_.activeHandles()) {
        if (Particle* particle = particles_.get(handle)) {
            planetoid_.grid.remove(*particle,handle);
            particles_.destroy(handle);
        }
    }
    particles_.compactActiveList();
    pushedBody_ = 0;
    nextBody_ = 1;
    scheduled_.clear();
    scheduledChunks_.clear();
    solidClusters_.clear();
    nextSolidGroup_ = 1;
    membranes_.clear();
    membraneLiquidPool_.clear();
    nextMembraneId_ = 1;
    hasMembraneLiquid_ = false;
    organisms_.clear();
    animals_.clear();
    nextOrganismId_ = 1;
    bodyLifeHistory_.clear();
    seedOrigins_.clear();
    migrations_.clear();
    evolutionEvents_.clear();
    lastDeaths_.clear();
    scheduleDirty_ = false;
    thermalActive_=false;
    hasLava_=false;
    lastPhaseRevision_=0;
    setRails({});
    ++tickCount_;
    clearTick_ = tickCount_;
}

void Simulation::seedCenter() {
    clear();
    const Cell c{int(planetoid_.gravityCenter.x), int(planetoid_.gravityCenter.y)};
    addSource({c, c, 0, 384, 1.5f});
}

void Simulation::seedDemo(bool allMaterials) {
    seedCenter();
    rng_.seed(0xC0A1E5CEU);
    std::uniform_real_distribution<float> angleDistribution(0.0f, 6.28318530718f);
    std::uniform_real_distribution<float> radiusDistribution(105.0f, 218.0f);
    std::uniform_int_distribution<int> typeDistribution(0, 99);

    // A mixed annular cloud makes both radial drift and density sorting visible.
    for (int i = 0; i < 6200; ++i) {
        const float angle = angleDistribution(rng_);
        const float radius = radiusDistribution(rng_);
        const int x = static_cast<int>(std::lround(planetoid_.gravityCenter.x + std::cos(angle) * radius));
        const int y = static_cast<int>(std::lround(planetoid_.gravityCenter.y + std::sin(angle) * radius));
        constexpr Material mix[] = {Material::Iron, Material::Sand, Material::Water, Material::Oil};
        const int roll = typeDistribution(rng_);
        const Material material = allMaterials ? mix[roll / 25]
                                               : (roll < 72 ? Material::Sand : Material::Water);
        spawn(material, x, y, rng_());
    }
}

bool Simulation::tryMove(ParticleHandle handle, Particle& particle, int dx, int dy) {
    if ((dx == 0 && dy == 0) || isSolid(particle.material)) return false;
    const int fromX = static_cast<int>(particle.x());
    const int fromY = static_cast<int>(particle.y());
    const int toX = fromX + dx;
    const int toY = fromY + dy;

    if (!planetoid_.grid.move(particle,handle,toX,toY)) return false;
    particle.blockedTicks = 0;
    return true;
}

void Simulation::detonateBomb(ParticleHandle handle, Particle& particle) {
    const int px = particle.x(), py = particle.y();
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

bool Simulation::updateNova(ParticleHandle handle, Particle& particle) {
    const int px = particle.x(), py = particle.y();
    // Idle Nova arms on contact with any non-gas, non-Nova particle or high heat.
    if (particle.aux0 == 0) {
        bool trigger = particle.temperature >= 400.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && !isFreeGas(*q) && q->material != Material::Nova) {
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

bool Simulation::updateQuake(ParticleHandle handle, Particle& particle) {
    const int px = particle.x(), py = particle.y();
    // Idle Quake charge arms on contact with non-gas matter or heat, then actively
    // drills deep into the crust along local gravity before unleashing a seismic heave.
    if (particle.aux0 == 0) {
        bool trigger = particle.temperature >= 300.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && !isFreeGas(*q) && q->material != Material::Quake) {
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

bool Simulation::updateFrost(ParticleHandle handle, Particle& particle) {
    const int px = particle.x(), py = particle.y();
    // Idle Frost arms on contact with any non-gas, non-Frost particle or high heat.
    if (particle.aux0 == 0) {
        bool trigger = particle.temperature >= 250.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && !isFreeGas(*q) && q->material != Material::Frost) {
                    trigger = true;
                    break;
                }
            }
        }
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

void Simulation::updateComets() {
    auto& grids = planetoid_.field.grids;
    bool anyComet = false;
    for (const auto& g : grids) {
        if (g.isComet && g.natural()) { anyComet = true; break; }
    }
    if (!anyComet) return;

    const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
    for (std::size_t gi = 0; gi < grids.size(); ++gi) {
        auto& g = grids[gi];
        if (!g.isComet || !g.natural()) continue;
        // Retire comet tag if it merged into a planet or evaporated below core mass.
        if (g.mass() < 250.f || g.mass() > 6000.f) {
            g.isComet = false;
            continue;
        }
        if (((tickCount_ + g.body) & 3ULL) != 0ULL) continue;

        const float vx = g.velocity.x * 0.001f;
        const float vy = g.velocity.y * 0.001f;
        const float spd = std::hypot(vx, vy);

        // Check proximity to other natural bodies (hot/large planets boost outgassing & sweep the tail).
        float awayX = 0.f, awayY = 0.f;
        bool nearBody = false;
        float bestDist = 1e9f;
        for (std::size_t oi = 0; oi < grids.size(); ++oi) {
            if (oi == gi || !grids[oi].natural() || grids[oi].isComet) continue;
            const float dx = float(g.center.x - grids[oi].center.x);
            const float dy = float(g.center.y - grids[oi].center.y);
            const float dist = std::hypot(dx, dy);
            if (dist > 1.f && dist < grids[oi].outer() && dist < bestDist) {
                bestDist = dist;
                awayX = dx / dist;
                awayY = dy / dist;
                nearBody = true;
            }
        }
        if (spd < 0.25f && !nearBody) continue;

        // Blend opposite-velocity trail with away-from-planet radiation sweep.
        float tx = (spd >= 0.25f) ? (-vx / spd) : 0.f;
        float ty = (spd >= 0.25f) ? (-vy / spd) : 0.f;
        if (nearBody) {
            tx += awayX * 0.45f;
            ty += awayY * 0.45f;
        }
        const float tmag = std::hypot(tx, ty);
        if (tmag < 1e-3f) continue;
        tx /= tmag;
        ty /= tmag;
        const float perpX = -ty, perpY = tx;

        const int emitCount = (spd > 1.2f || nearBody) ? 2 : 1;
        for (int e = 0; e < emitCount; ++e) {
            const float back = 9.0f + float(rng_() % 6U);
            const float side = float(int(rng_() % 11U) - 5);
            const int sx = int(std::lround(g.center.x + tx * back + perpX * side));
            const int sy = int(std::lround(g.center.y + ty * back + perpY * side));
            if (sx <= 1 || sy <= 1 || sx >= w - 2 || sy >= h - 2) continue;
            if (planetoid_.grid.at(sx, sy)) continue;

            const unsigned roll = rng_() % 100U;
            const Material gasMat = roll < 55U ? Material::Oxygen : (roll < 85U ? Material::CO2 : Material::Methane);
            if (spawn(gasMat, sx, sy)) {
                if (auto* p = particles_.get(planetoid_.grid.at(sx, sy))) {
                    p->pendingReaction = RxCometTailDecay; // ephemeral comet tail: dissipates cleanly via reaction system
                    p->countdown = 75 + static_cast<int>(rng_() % 45U);
                    p->vx = std::clamp(tx * (1.2f + 0.4f * spd) + perpX * (side * 0.08f), -3.0f, 3.0f);
                    p->vy = std::clamp(ty * (1.2f + 0.4f * spd) + perpY * (side * 0.08f), -3.0f, 3.0f);
                }
            }
        }
        // Subtle icy-cyan shimmer photon trailing the coma.
        if (((tickCount_ + g.body) & 15ULL) == 0ULL) {
            const float spread = (float(int(rng_() % 41) - 20)) * 0.025f;
            const float c = std::cos(spread), s = std::sin(spread);
            const float pxDir = tx * c - ty * s;
            const float pyDir = tx * s + ty * c;
            spawnPhoton(g.center.x + tx * 6.f, g.center.y + ty * 6.f,
                        pxDir * settings_.photonSpeed, pyDir * settings_.photonSpeed,
                        475.0 + double(rng_() % 35U), 0.12);
        }
    }
}

void Simulation::applyPressureToMatter() {
    if (settings_.pressureCoupling <= 0 || pressure_.blastCells().empty()) return;
    const float scale = settings_.pressureCoupling * 0.01f;
    bool wokeAny = false;
    auto accelerateParticle = [&](Particle& p, float ax, float ay) {
        if (ax * ax + ay * ay < 0.0016f) return;
        const int px = p.x(), py = p.y();
        auto& lay = planetoid_.grid.layer(p.owner);
        if (lay.sleeping(p.local.x, p.local.y)) {
            wokeAny = true;
            lay.disturb(p.local.x, p.local.y);
            planetoid_.grid.disturb(px, py, p.owner);
        }
        p.vx = std::clamp(p.vx + ax, -3.2f, 3.2f);
        p.vy = std::clamp(p.vy + ay, -3.2f, 3.2f);
    };

    for (const auto& b : pressure_.blastCells()) {
        const int x0 = b.gx * PressureGrid::CellSize;
        const int y0 = b.gy * PressureGrid::CellSize;
        const float speed = std::hypot(b.vx, b.vy);
        if (b.hasMatter && speed >= 0.55f) {
            const float excess = speed - 0.55f;
            const float ramp = std::min(1.0f, excess / 1.5f);
            const float baseAccel = excess * (0.14f + 0.24f * ramp) * scale;
            const float ux = b.vx / speed, uy = b.vy / speed;
            const bool gentleWind = (speed < 1.8f);
            for (int wy = y0; wy < y0 + PressureGrid::CellSize; ++wy) {
                for (int wx = x0; wx < x0 + PressureGrid::CellSize; ++wx) {
                    if (!planetoid_.grid.inBounds(wx, wy)) continue;
                    const ParticleHandle h = planetoid_.grid.at(wx, wy);
                    if (!h) continue;
                    auto* p = particles_.get(h);
                    if (!p || isSolid(p->material) || isFreeGas(*p) || p->solidGroup != 0) continue;
                    // Don't wake/nudge deeply buried rock under gentle wind; only real shockwaves move buried rock.
                    if (gentleWind && !isLiquidLike(*p) && p->blockedTicks >= 2 &&
                        planetoid_.grid.layer(p->owner).cardinallyOccupied(p->local.x, p->local.y)) continue;
                    const float invMass = 1.0f / std::sqrt(std::max(0.25f, p->mass));
                    const float accel = baseAccel * invMass;
                    accelerateParticle(*p, ux * accel, uy * accel);
                }
            }
        }
        // Smooth radial pressure-gradient acceleration for blasts and +/-PRESS tools.
        if (std::abs(b.p) >= 16.0f) {
            const float cx = x0 + PressureGrid::CellSize * 0.5f;
            const float cy = y0 + PressureGrid::CellSize * 0.5f;
            const float pushSign = b.p > 0.0f ? 1.0f : -1.0f;
            const float pExcess = std::abs(b.p) - 16.0f;
            const float pRamp = std::min(1.0f, pExcess / 32.0f);
            const float pAccel = std::min(2.4f, pExcess * (0.018f + 0.030f * pRamp)) * scale;
            constexpr Cell dirs[5] = {{0,0},{1,0},{-1,0},{0,1},{0,-1}};
            for (Cell d : dirs) {
                if ((d.x != 0 || d.y != 0) && !pressure_.coarseCellHasMatter(b.gx + d.x, b.gy + d.y)) continue;
                if (d.x == 0 && d.y == 0 && !b.hasMatter) continue;
                const int nx0 = (b.gx + d.x) * PressureGrid::CellSize;
                const int ny0 = (b.gy + d.y) * PressureGrid::CellSize;
                for (int wy = ny0; wy < ny0 + PressureGrid::CellSize; ++wy) {
                    for (int wx = nx0; wx < nx0 + PressureGrid::CellSize; ++wx) {
                        if (!planetoid_.grid.inBounds(wx, wy)) continue;
                        const ParticleHandle h = planetoid_.grid.at(wx, wy);
                        if (!h) continue;
                        auto* p = particles_.get(h);
                        if (!p || isSolid(p->material) || isFreeGas(*p) || p->solidGroup != 0) continue;
                        const float rx = (wx + 0.5f) - cx, ry = (wy + 0.5f) - cy;
                        const float dist = std::hypot(rx, ry);
                        if (dist < 0.5f) continue;
                        const float invMass = 1.0f / std::sqrt(std::max(0.25f, p->mass));
                        const float falloff = 1.0f / std::max(1.0f, dist * 0.25f);
                        const float f = (pAccel * invMass * falloff) / dist;
                        accelerateParticle(*p, rx * f * pushSign, ry * f * pushSign);
                    }
                }
            }
        }
    }
    if (wokeAny) scheduleDirty_ = true;
}

void Simulation::updateMaterial(ParticleHandle handle, Particle& particle) {
    if (isSolid(particle.material) || particle.solidGroup != 0 || particle.membraneId != 0 ||
        (particle.lifeId != 0 && static_cast<SpeciesId>(particle.lifeSpecies) == SpeciesId::Balloon)) return;
    if (isFreeGas(particle)) {
        updateGas(handle, particle);
        return;
    }
    if (particle.compressed && shouldDecompressGas(particle)) {
        particle.compressed = false;
        particle.blockedTicks = 0;
        planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
        ++visualRevision_;
        updateGas(handle, particle);
        return;
    }
    if (particle.material == Material::Bomb) {
        const int bx = particle.x(), by = particle.y();
        bool trigger = particle.temperature >= 300.0f;
        if (!trigger) {
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = bx + d.x, ny = by + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && !isFreeGas(*q) && q->material != Material::Bomb) {
                    trigger = true;
                    break;
                }
            }
        }
        if (trigger) {
            detonateBomb(handle, particle);
            return;
        }
    }
    if (particle.material == Material::Nova && updateNova(handle, particle)) return;
    if (particle.material == Material::Quake && updateQuake(handle, particle)) return;
    if (particle.material == Material::Frost && updateFrost(handle, particle)) return;
    // Ultra-fast skip for deeply buried, cool, non-volatile rock/powder grains
    // enclosed by non-gas neighbors whose 8-neighbor tile is unchanged (avoids
    // scanning reaction rules on tens of thousands of sleeping-core rock pixels
    // during big surface blasts).
    if (scheduled_.size() > 20000 && !isLiquidLike(particle) && particle.pendingReaction < 0 &&
        particle.blockedTicks >= 4 && particle.vx == 0.0f && particle.vy == 0.0f &&
        particle.failedSort != 0 && particle.temperature < 150.0f &&
        particle.material != Material::Platinum && particle.material != Material::Thermite &&
        particle.material != Material::Sponge && particle.material != Material::Salt &&
        particle.material != Material::Leaf && particle.material != Material::Fungus &&
        particle.material != Material::Rot && particle.material != Material::Fuse &&
        particle.material != Material::Bomb && !isSeedMaterial(particle.material) &&
        planetoid_.grid.layer(particle.owner).cardinallyEnclosed(particle.local.x, particle.local.y)) {
        const int px = particle.x(), py = particle.y();
        if (!planetoid_.field.tool.sign && !pressure_.chunkHasBlast(px >> 6, py >> 6)) {
            const bool tileInterior = ((px & 7) >= 1 && (px & 7) <= 6 && (py & 7) >= 1 && (py & 7) <= 6);
            const bool tileClean = tileInterior
                ? planetoid_.grid.tileUnchanged(px, py, particle.failedSort)
                : planetoid_.grid.tilesUnchanged(px, py, 1, particle.failedSort);
            if (tileClean) return;
        }
    }
    if (particle.pendingReaction >= 0 || materialHasActiveReactions(particle.material)) {
        if (stepParticleReactions(handle, particle)) {
            const Particle* after = particles_.get(handle);
            if (!after || isFreeGas(*after)) return;
        }
    }
    if (natural_ && particle.owner<0) {
        advanceDebris(handle,particle);
        return;
    }
    auto& ownLayer = planetoid_.grid.layer(particle.owner);
    // Fast skip for buried, supported powder grains that had no open neighbors
    // and failed to sort on their last check (excluding cooling pairs).
    if (!isLiquidLike(particle) && particle.blockedTicks >= 2 &&
        particle.vx == 0.0f && particle.vy == 0.0f && particle.failedSort != 0) {
        const int px = particle.x(), py = particle.y();
        if (!planetoid_.field.tool.sign && !pressure_.chunkHasBlast(px >> 6, py >> 6)) {
            // Fast single-tile lookup only when strictly interior to the 8x8 tile;
            // on tile-boundary pixels, check the 1-cell halo so erasing an adjacent
            // tile immediately wakes boundary grains!
            const bool tileInterior = ((px & 7) >= 1 && (px & 7) <= 6 && (py & 7) >= 1 && (py & 7) <= 6);
            const bool tileClean = tileInterior
                ? planetoid_.grid.tileUnchanged(px, py, particle.failedSort)
                : planetoid_.grid.tilesUnchanged(px, py, 1, particle.failedSort);
            if (particle.blockedTicks >= 4 && tileClean)
                return;
            const std::uint32_t mask = tileClean ? 3U : 1U;
            if (((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & mask) != 0) {
                if (particle.blockedTicks < MaxDelay) ++particle.blockedTicks;
                return;
            }
        }
    }
    // In massive active scenes (>30k scheduled particles), throttle supported,
    // non-ballistic powder and liquid grains BEFORE the 9-cell surrounded() L3
    // lookup, while leaving falling/ballistic grains and normal scenes untouched.
    const int minBlocked = isLiquidLike(particle) ? 1 : 2;
    if (scheduled_.size() > 30000 &&
        particle.blockedTicks >= minBlocked && particle.vx == 0.0f && particle.vy == 0.0f) {
        const std::uint32_t mask = (!isLiquidLike(particle) && scheduled_.size() > 60000 && particle.blockedTicks >= 6) ? 7U
            : (particle.blockedTicks >= 3 ? 3U : 1U);
        if (((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & mask) != 0) {
            return;
        }
    }
    const bool packed = (particle.vx == 0.0f && particle.vy == 0.0f) &&
                        ownLayer.surrounded(particle.local.x, particle.local.y, particle.material);
    if (packed && particle.blockedTicks == MaxDelay &&
        ((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & 3U) != 0) {
        return;
    }

    auto gravity = materialGravity(particle.x(), particle.y(), planetoid_,particle.material);
    // Smooth ballistic coasting for powders & liquids accelerated by wind or blasts.
    if (particle.vx != 0.0f || particle.vy != 0.0f) {
        ownLayer.disturb(particle.local.x, particle.local.y);
        particle.vx *= 0.90f;
        particle.vy *= 0.90f;
        if (gravity.strength > 0.0f && gravity.distance >= 1.0f &&
            particle.vx * particle.vx + particle.vy * particle.vy > 0.09f) {
            const float gPull = 0.055f * std::min(gravity.strength, 1.5f);
            particle.vx += gravity.x * gPull;
            particle.vy += gravity.y * gPull;
        }
        particle.carryX += particle.vx;
        particle.carryY += particle.vy;
        const int stepX = std::clamp(int(particle.carryX), -3, 3);
        const int stepY = std::clamp(int(particle.carryY), -3, 3);
        particle.carryX -= float(stepX);
        particle.carryY -= float(stepY);
        const int steps = std::max(std::abs(stepX), std::abs(stepY));
        bool blocked = false;
        int curX = 0, curY = 0;
        for (int s = 1; s <= steps; ++s) {
            const int tx = (stepX * s + (stepX > 0 ? steps / 2 : -steps / 2)) / steps;
            const int ty = (stepY * s + (stepY > 0 ? steps / 2 : -steps / 2)) / steps;
            const int dx = tx - curX, dy = ty - curY;
            curX = tx; curY = ty;
            if (dx == 0 && dy == 0) continue;
            const int wx = particle.x() + dx, wy = particle.y() + dy;
            if (!planetoid_.grid.inBounds(wx, wy)) { blocked = true; break; }
            const ParticleHandle target = planetoid_.grid.at(wx, wy);
            if (!target) {
                if (!tryMove(handle, particle, dx, dy)) { blocked = true; break; }
            } else if (auto* q = particles_.get(target); q && isFreeGas(*q)) {
                if (!swapParticles(handle, target)) { blocked = true; break; }
            } else {
                blocked = true;
                break;
            }
        }
        if (blocked) {
            // Landed against non-gas matter: hand off cleanly to normal powder/liquid physics.
            particle.vx = particle.vy = particle.carryX = particle.carryY = 0.0f;
        } else {
            const float vMag = std::hypot(particle.vx, particle.vy);
            if (vMag < 0.08f) {
                particle.vx = particle.vy = particle.carryX = particle.carryY = 0.0f;
            } else if (vMag >= 0.22f) {
                return;
            }
        }
    }
    if (gravity.strength == 0) return;
    // Track support through grains as well as liquid. A passing grain
    // cannot support a drop until it is itself supported. Keep counting
    // independently of the slider so live changes preserve contact age.
    const int gx = static_cast<int>(std::round(gravity.x));
    const int gy = static_cast<int>(std::round(gravity.y));
    const int nx = particle.x() + gx;
    const int ny = particle.y() + gy;
    ParticleHandle belowHandle = ownLayer.at(particle.local.x + gx, particle.local.y + gy);
    if (!belowHandle) {
        if (particle.owner >= 0 && field().grids.size() == 1) {
            if (planetoid_.grid.free.occupiedCount()) belowHandle = planetoid_.grid.free.at(nx, ny);
        } else {
            belowHandle = planetoid_.grid.at(nx, ny);
        }
    }
    const auto* below = particles_.get(belowHandle);
    const bool braced = particle.material == Material::Clay && (!below || isLiquidLike(*below)) &&
                        clayBraced(particle.x(), particle.y(), {gravity.x, gravity.y});
    // Oppositely-gravitating matter (e.g. an Anar inner ring pushing outward
    // against a Basalt shell) forms a self-supporting arch even with a hollow center.
    const bool opposingSupport = below && !isFreeGas(*below) &&
        repelledByGravity(below->material) != repelledByGravity(particle.material);
    if (braced || opposingSupport || gravity.distance < 1 || (below && (isSolid(below->material) || below->solidGroup != 0))) {
        particle.blockedTicks = MaxDelay;
    } else if (!below || !below->blockedTicks) {
        particle.blockedTicks = 0;
    } else if (particle.blockedTicks < MaxDelay) {
        ++particle.blockedTicks;
    }
    const ChunkGrid* fastLayer1 = nullptr;
    bool hasOpenNeighbor = true;
    bool canSleepBuried = false;
    if (!packed) {
        if (tryDensitySort(handle, particle, gravity, fastLayer1, hasOpenNeighbor, canSleepBuried)) return;
    } else {
        hasOpenNeighbor = false;
        canSleepBuried = true;
    }

    const MaterialProperties materialProperties = properties(particle.material);
    if (gravity.distance < 1.0f) return;

    const float speed = materialProperties.driftRate * std::min(gravity.strength, 2.0f);
    // Decorrelate the grid directions of unsupported drops as a cloud
    // contracts. Keep the true field for support, sorting and surface flow.
    if (isLiquidLike(particle) && !particle.blockedTicks && particle.owner>=0 &&
        field().grids[particle.owner].natural()) {
        const auto noise = tieBreakKey(particle.visualSeed,tickCount_);
        // Half-width is 0.66 radians for water and 0.33 for oil.
        const float angle = ((noise>>16)/65536.f-.5f)*13.2f*materialProperties.fallDispersion;
        const float c = std::cos(angle), s = std::sin(angle);
        const float x = gravity.x*c-gravity.y*s, y = gravity.x*s+gravity.y*c;
        gravity.x = x;
        gravity.y = y;
    }
    particle.motionX = std::clamp(particle.motionX + gravity.x * speed,
                                  -1.75f, 1.75f);
    particle.motionY = std::clamp(particle.motionY + gravity.y * speed,
                                  -1.75f, 1.75f);

    // Preserve support age and fractional movement even in the bulk.
    // No density exchange, adjacent move or surface exit can start here.
    if (packed) {
        if (!isLiquidLike(particle) && particle.blockedTicks >= 2)
            particle.failedSort = planetoid_.grid.revision();
        return;
    }
    if (!hasOpenNeighbor && !isLiquidLike(particle)) {
        if (canSleepBuried && particle.blockedTicks >= 2 && !powderCooling(particle))
            particle.failedSort = planetoid_.grid.revision();
        else
            particle.failedSort = 0;
        return;
    }
    if (!isLiquidLike(particle)) particle.failedSort = 0;
    const int desiredX = std::abs(particle.motionX) >= 1.0f ? (particle.motionX > 0.0f ? 1 : -1) : 0;
    const int desiredY = std::abs(particle.motionY) >= 1.0f ? (particle.motionY > 0.0f ? 1 : -1) : 0;
    if (desiredX == 0 && desiredY == 0) return;

    // Check repose before axis fallbacks can bypass it on a shallow slope.
    if ((below || braced) && !isLiquidLike(particle)) {
        tryPowderFallback(handle, particle, gravity, fastLayer1);
        return;
    }

    // Rotate occasional free steps one grid direction either side of the
    // intended path. Consume the original step so sideways motion does not
    // build up in the fractional gravity accumulator.
    if (materialProperties.fallDispersion > 0 && !below &&
        desiredX * gravity.x + desiredY * gravity.y > 0.7f &&
        !planetoid_.grid.at(particle.x() + desiredX, particle.y() + desiredY)) {
        const auto noise = tieBreakKey(particle.visualSeed, static_cast<std::uint32_t>(tickCount_));
        const float roll = static_cast<float>(noise >> 8) / (1U << 24);
        if (roll < materialProperties.fallDispersion) {
            const int side = (noise & 1) ? 1 : -1;
            const int dx = std::clamp(desiredX - side * desiredY, -1, 1);
            const int dy = std::clamp(desiredY + side * desiredX, -1, 1);
            if (dx * gravity.x + dy * gravity.y > 0.5f && tryMove(handle, particle, dx, dy)) {
                particle.motionX -= desiredX;
                particle.motionY -= desiredY;
                return;
            }
        }
    }

    if (desiredX != 0 && desiredY != 0 && tryMove(handle, particle, desiredX, desiredY)) {
        particle.motionX -= static_cast<float>(desiredX);
        particle.motionY -= static_cast<float>(desiredY);
        return;
    }

    const bool xFirst = std::abs(particle.motionX) >= std::abs(particle.motionY);
    const std::array<std::array<int, 2>, 2> axisMoves = xFirst
        ? std::array<std::array<int, 2>, 2>{{{{desiredX, 0}}, {{0, desiredY}}}}
        : std::array<std::array<int, 2>, 2>{{{{0, desiredY}}, {{desiredX, 0}}}};

    for (const auto& move : axisMoves) {
        const int dx = move[0];
        const int dy = move[1];
        if (dx == 0 && dy == 0) continue;
        if (tryMove(handle, particle, dx, dy)) {
            particle.motionX -= static_cast<float>(dx);
            particle.motionY -= static_cast<float>(dy);
            return;
        }
    }

    if (isLiquidLike(particle)) {
        // A packed falling stream can drain around the drop ahead before
        // support propagates back up the column. Always gain inward distance.
        if (!particle.blockedTicks && below && below->material == particle.material &&
            settings_.liquidSearchDistance > 0 &&
            std::none_of(NeighborOffsets.begin(), NeighborOffsets.end(), [&](auto d) {
                const auto* p = particles_.get(planetoid_.grid.at(particle.x() + d[0], particle.y() + d[1]));
                return p && p->material != particle.material;
            })) {
            const int side = tieBreakKey(particle.visualSeed, tickCount_) & 1 ? 1 : -1;
            for (int sign : {side, -side}) {
                const int dx = std::lround((gravity.x - sign * gravity.y) * 0.7071f);
                const int dy = std::lround((gravity.y + sign * gravity.x) * 0.7071f);
                if (dx * gravity.x + dy * gravity.y > 0.55f && tryMove(handle, particle, dx, dy)) {
                    particle.motionX = particle.motionY = 0;
                    return;
                }
            }
        }
        if (particle.blockedTicks >= settings_.liquidDelay) tryTangentialSearch(handle, particle);
    } else {
        tryPowderFallback(handle, particle, gravity, fastLayer1);
    }
}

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
    return p->aux1 != 0;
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
                p->aux1 = useGcm ? 1 : 0;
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
        const bool useGcm = (p->aux1 != 0);
        const float effSc = useGcm ? std::clamp(baseSc * gcm, 0.01f, 10000.0f) : baseSc;
        chroniteFields_.push_back({p->x(), p->y(), ChroniteFieldRadius, effSc, baseSc, useGcm, h});
    }
    if (prune) {
        std::erase_if(chroniteHandles_, [&](ParticleHandle h) {
            const auto* p = particles_.get(h);
            return !p || p->material != Material::Chronite;
        });
    }
}

void Simulation::step() {
    using Clock=std::chrono::steady_clock;
    timings_={};
    const auto tickStart=profilingEnabled_ ? Clock::now() : Clock::time_point{};
    auto timed=[&](TimingCategory category,auto&& action) {
        if(!profilingEnabled_) { action(); return; }
        const auto start=Clock::now();
        action();
        timings_.ms[static_cast<std::size_t>(category)]+=std::chrono::duration<double,std::milli>(Clock::now()-start).count();
    };
    thermalMilliseconds_=phaseMilliseconds_=0;
    if(thermalActive_) {
        const auto thermalStart=std::chrono::steady_clock::now();
#ifdef SIM_PROFILE
        profile::change(profile::Conduction);
#endif
        timed(TimingCategory::Conduction,[&]{ conductHeatScheduled(); });
        const auto phaseStart=std::chrono::steady_clock::now();
        thermalMilliseconds_=std::chrono::duration<double,std::milli>(phaseStart-thermalStart).count();
#ifdef SIM_PROFILE
        profile::change(profile::Phases);
#endif
        timed(TimingCategory::PhaseChanges,[&]{ updatePhases(); });
        phaseMilliseconds_=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-phaseStart).count();
#ifdef SIM_PROFILE
        profile::change(profile::Other);
#endif
    }
    timed(TimingCategory::Radiation,[&]{ advanceRadiation(); });
    timed(TimingCategory::Pressure,[&]{
        if (planetoid_.grid.gasCount() > 0 || pressure_.allocatedChunkCount() > 0) {
            pressure_.step(particles_);
            applyPressureToMatter();
        }
    });
    const auto center = planetoid_.gravityCenter;
    if (natural_) {
        const std::uint64_t discoveryInterval = (particleCount() > 100000) ? 64
            : ((particleCount() > 60000) ? 48 : ((scheduled_.size() > 40000 && field().grids.size() <= 1) ? 24 : 12));
        const bool matterMoved = sampledRevision_ != planetoid_.grid.matterRevision();
        const bool gasPoll = gasCountCache_ > 0 && (tickCount_ % 128 == 0);
        if (discoveryPending_ || settings_ != previousSettings_ ||
            (tickCount_ % discoveryInterval == 0 && (tracking_ || matterMoved)) || gasPoll)
            timed(TimingCategory::Sources,[&]{ updateSources(); });
        timed(TimingCategory::Sources,[&]{ advanceSources(); });
        timed(TimingCategory::NBody,[&]{ orbitalKick(); });
        timed(TimingCategory::Sources,[&]{ updateDrift(); });
    }
    timed(TimingCategory::Transport,[&]{ advanceRails(); });
    // Grid contacts are checked every tick, independently of the slower
    // source-discovery/merger sampling. Apply phase changes in this tick too.
    timed(TimingCategory::Transport,[&]{ if(heatGridContacts()) updatePhases(); });
    if (natural_) timed(TimingCategory::NBody,[&]{ orbitalKick(); });
#ifdef SIM_PROFILE
    profile::change(profile::Schedule);
#endif
    const auto scheduleStart=profilingEnabled_ ? Clock::now() : Clock::time_point{};
    const bool wake = fieldChanged_ || settings_ != previousSettings_ || center.x != previousCenter_.x ||
                      center.y != previousCenter_.y;
    fieldChanged_ = false;
    previousCenter_ = center;
    previousSettings_ = settings_;
    // Include the final neighbor probe and the submerged arc's offset.
    // Periodically re-bucket active chunks (every 60 ticks) so particles that
    // moved across chunks or boiled into gas stay cache-local and pureGas flags
    // stay up to date.
    const int reach = std::max(settings_.liquidSearchDistance, 12) + 3;
    const std::uint64_t rebucketPeriod = scheduled_.size() > 60000 ? 120 : 60;
    const std::uint64_t sinceClear = tickCount_ >= clearTick_ ? (tickCount_ - clearTick_) : 0;
    const bool earlySettleRebucket = (sinceClear == 6 || sinceClear == 24) && scheduled_.size() > 30000;
    const bool periodicRebucket = earlySettleRebucket ||
        (scheduled_.size() > 15000 && (tickCount_ % rebucketPeriod == 0));
    bool wokeAny = false;
    const bool sleepChanged = planetoid_.grid.updateSleep(reach, wake, &wokeAny);
    const bool coalescedSleep = sleepChanged && (!wokeAny) &&
        (particleCount() <= 40000 || tickCount_ - lastSleepRebuild_ >= 24);
    if (wokeAny || coalescedSleep || scheduleDirty_ || periodicRebucket) {
        if (sleepChanged) lastSleepRebuild_ = tickCount_;
        scheduleDirty_ = false;
        scheduled_.clear();
        scheduledChunks_.clear();
        const bool partitionSettled = particleCount() > 30000;
        std::vector<ParticleHandle> settledBuf;
        std::array<std::vector<ParticleHandle>, 4> gasBufs;
        const std::size_t curGas = planetoid_.grid.gasCount();
        const int buildGasBuckets = (curGas > 28000) ? 4 : ((curGas > 20000) ? 3 : 2);
        auto collect = [&](const ChunkGrid& layer, int ownerId) {
            layer.regions([&](const ChunkGrid::Region& r) {
                if (r.asleep && r.gasCount == 0) return;
                const std::size_t begin = scheduled_.size();
                const bool gasOnly = r.asleep;
                bool hasTimedGas = false;
                settledBuf.clear();
                for (int b = 0; b < buildGasBuckets; ++b) gasBufs[b].clear();
                r.each([&](int, int, ParticleHandle h) {
                    const auto* p = particles_.get(h);
                    if (isSolid(p->material) || p->solidGroup != 0 || p->membraneId != 0 ||
                        (p->lifeId != 0 && static_cast<SpeciesId>(p->lifeSpecies) == SpeciesId::Balloon)) return;
                    if (isFreeGas(*p)) {
                        const bool timedGas = p->countdown >= 0 ||
                            p->material == Material::Fire || p->material == Material::Smoke ||
                            p->material == Material::Plasma;
                        if (!timedGas) {
                            gasBufs[p->visualSeed % static_cast<unsigned>(buildGasBuckets)].push_back(h);
                            return;
                        }
                        hasTimedGas = true;
                        scheduled_.push_back(h);
                        return;
                    }
                    if (gasOnly) return;
                    if (partitionSettled && !planetoid_.field.tool.sign && !isLiquidLike(*p) &&
                        p->pendingReaction < 0 &&
                        p->material != Material::Platinum && p->material != Material::Thermite &&
                        p->blockedTicks >= 4 && p->failedSort != 0 &&
                        p->vx == 0.0f && p->vy == 0.0f &&
                        planetoid_.grid.tilesUnchanged(p->x(), p->y(), 1, p->failedSort)) {
                        settledBuf.push_back(h);
                        return;
                    }
                    scheduled_.push_back(h);
                });
                const int wx = r.x + layer.offset.x, wy = r.y + layer.offset.y;
                if (scheduled_.size() > begin) {
                    scheduledChunks_.push_back({begin, scheduled_.size(), ownerId, r.x, r.y,
                                                wx, wy, false, hasTimedGas, false, -1});
                }
                for (int b = 0; b < buildGasBuckets; ++b) {
                    if (gasBufs[b].empty()) continue;
                    const std::size_t gb = scheduled_.size();
                    scheduled_.insert(scheduled_.end(), gasBufs[b].begin(), gasBufs[b].end());
                    scheduledChunks_.push_back({gb, scheduled_.size(), ownerId, r.x, r.y,
                                                wx, wy, true, true, false, static_cast<std::int8_t>(b)});
                }
                if (!settledBuf.empty()) {
                    const std::size_t sBegin = scheduled_.size();
                    scheduled_.insert(scheduled_.end(), settledBuf.begin(), settledBuf.end());
                    scheduledChunks_.push_back({sBegin, scheduled_.size(), ownerId, r.x, r.y,
                                                wx, wy, false, false, true, -1});
                }
            });
        };
        collect(planetoid_.grid.free, -1);
        for (int gi = 0; gi < int(field().grids.size()); ++gi) collect(*field().grids[gi].local, gi);
    }
    // Precompute per-grid exclusive radius and nearby overlapping grids so
    // field probes ignore distant bodies even while another body is blending.
    auto& sources = planetoid_.field.grids;
    if (!sources.empty() && !scheduled_.empty()) {
        const int nSources = int(sources.size());
        std::vector<int> extent(nSources);
        for (int i = 0; i < nSources; ++i) {
            const auto& g = sources[i];
            int r = g.rail.range + 1;
            if (g.blendLeft) {
                for (const auto& f : g.priorFields)
                    r = std::max(r, std::max(std::abs(f.offset.x), std::abs(f.offset.y)) + f.range + 1);
            }
            extent[i] = r;
        }
        const int probePad = std::max(settings_.liquidSearchDistance, 12) + 8;
        for (int i = 0; i < nSources; ++i) {
            auto& g = sources[i];
            g.nearby.clear();
            float radius = g.blendLeft ? 0.f : (nSources == 1 ? float(g.rail.range) : g.inner());
            const int ownReach = g.rail.range + probePad;
            for (int j = 0; j < nSources; ++j) {
                if (i == j) { g.nearby.push_back(j); continue; }
                const auto& other = sources[j];
                const int distance = std::max(std::abs(g.center.x - other.center.x),
                                              std::abs(g.center.y - other.center.y));
                if (distance <= ownReach + extent[j]) g.nearby.push_back(j);
                if (radius > 0.f) radius = std::min(radius, float(distance - extent[j]));
            }
            g.exclusiveRadius = radius;
        }
    }
    auto& active = scheduled_;
#ifdef SIM_PROFILE
    profile::change(profile::Shuffle);
#endif
    // Shuffle chunk order and particles within each chunk using SplitMix64.
    // Randomizing both levels avoids scan-order bias while keeping each chunk's
    // cell/material arrays and particle slots hot in L1/L2 cache.
    std::uint64_t shuffleState = (std::uint64_t(rng_()) << 32) | rng_();
    auto nextRand32 = [&]() -> std::uint32_t {
        shuffleState += 0x9e3779b97f4a7c15ULL;
        std::uint64_t z = shuffleState;
        z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
        z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
        return static_cast<std::uint32_t>((z ^ (z >> 31)) >> 32);
    };
    gasCountCache_ = planetoid_.grid.gasCount();
    const int gasStride = (gasCountCache_ > 40000) ? 5 : ((gasCountCache_ > 26000) ? 4 : ((gasCountCache_ > 16000) ? 3 : ((gasCountCache_ > 10000) ? 2 : 1)));
    activeGasStride_ = gasStride;

    for (std::size_t i = scheduledChunks_.size(); i > 1; --i) {
        const std::size_t j = (static_cast<std::uint64_t>(nextRand32()) * i) >> 32;
        std::swap(scheduledChunks_[i - 1], scheduledChunks_[j]);
    }
    auto skipChunkThisTick = [&](std::size_t ci, const ScheduledChunk& chunk) -> bool {
        if (chunk.settledPowder) {
            if (scheduled_.size() <= 15000) return false;
            const std::uint64_t mask = (scheduled_.size() > 50000) ? 15U : 7U;
            if (((ci + tickCount_) & mask) == 0) return false;
            return !pressure_.chunkHasBlast(chunk.wx >> 6, chunk.wy >> 6);
        }
        if (chunk.pureGas && chunk.gasParity >= 0) {
            if (gasStride <= 1) return false;
            const std::int8_t activeSlot = static_cast<std::int8_t>(tickCount_ % static_cast<std::uint64_t>(gasStride));
            if ((chunk.gasParity % gasStride) == activeSlot) return false;
            return !pressure_.chunkHasBlast(chunk.wx >> 6, chunk.wy >> 6);
        }
        // In large scenes (>15k scheduled particles), chunks that have had zero
        // non-gas movement for 8+ ticks (and have no gas) only need a 1-in-4
        // verification pass while counting down to full sleep; any move resets
        // quiet to 0 immediately.
        if (scheduled_.size() > 15000 && !chunk.hasGas &&
            chunk.owner >= -1 && chunk.owner < int(field().grids.size())) {
            const int q = planetoid_.grid.layer(chunk.owner).chunkQuiet(chunk.lx, chunk.ly);
            if (planetoid_.grid.layer(chunk.owner).sleeping(chunk.lx, chunk.ly)) return true;
            if (q >= 8 && (((ci + tickCount_) & 3U) != 0) &&
                !pressure_.chunkHasBlast(chunk.wx >> 6, chunk.wy >> 6)) {
                return true;
            }
        }
        return false;
    };
    // Evaluate per-chunk skip mask ONCE per tick instead of repeating chunkQuiet/sleeping
    // lookups in both the shuffle pass and the material step pass.
    static std::vector<std::uint8_t> chunkSkip;
    chunkSkip.resize(scheduledChunks_.size());
    for (std::size_t ci = 0; ci < scheduledChunks_.size(); ++ci) {
        chunkSkip[ci] = skipChunkThisTick(ci, scheduledChunks_[ci]) ? 1U : 0U;
    }
    const bool shuffleParticles = (scheduled_.size() <= 30000) || ((tickCount_ & 3U) == 0);
    if (shuffleParticles) {
        for (std::size_t ci = 0; ci < scheduledChunks_.size(); ++ci) {
            if (chunkSkip[ci]) continue;
            const auto& chunk = scheduledChunks_[ci];
            if (chunk.settledPowder || (chunk.pureGas && scheduled_.size() > 20000)) continue;
            const std::size_t len = chunk.end - chunk.begin;
            for (std::size_t i = len; i > 1; --i) {
                const std::size_t j = (static_cast<std::uint64_t>(nextRand32()) * i) >> 32;
                std::swap(active[chunk.begin + i - 1], active[chunk.begin + j]);
            }
        }
    }
#ifdef SIM_PROFILE
    profile::change(profile::Other);
#endif

    if(profilingEnabled_) timings_.ms[static_cast<std::size_t>(TimingCategory::Scheduling)] +=
        std::chrono::duration<double,std::milli>(Clock::now()-scheduleStart).count();

    // Process one randomized chunk at a time so chunk and pool accesses stay
    // cache-local across multi-planet scenes. When profiling, measure the full
    // loop once and sample 1/16 particles for category shares to avoid ~100k+
    // per-particle clock syscalls inflating "Other".
    const auto matLoopStart = profilingEnabled_ ? Clock::now() : Clock::time_point{};
    std::array<double, 4> sampleMs{}; // 0=Powder, 1=Liquid, 2=Gas, 3=Debris
    for (std::size_t ci = 0; ci < scheduledChunks_.size(); ++ci) {
        const auto& chunk = scheduledChunks_[ci];
        if (chunkSkip[ci]) continue;
        inPureGasChunk_ = chunk.pureGas && gasStride > 1 && !pressure_.chunkHasBlast(chunk.wx >> 6, chunk.wy >> 6);
        for (std::size_t i = chunk.begin; i < chunk.end; ++i) {
            const ParticleHandle handle = active[i];
            Particle* particle = particles_.get(handle);
            if (!particle) continue;
            planetoid_.materialFrame = particle->owner;
            if (profilingEnabled_ && ((i - chunk.begin) & 15U) == 0U) {
                const int bucket = (natural_ && particle->owner < 0) ? 3
                    : isFreeGas(*particle) ? 2
                    : isLiquidLike(*particle) ? 1 : 0;
                const auto t0 = Clock::now();
                updateMaterial(handle, *particle);
                const double weight = static_cast<double>(std::min<std::size_t>(16, chunk.end - i));
                sampleMs[bucket] += std::chrono::duration<double, std::milli>(Clock::now() - t0).count() * weight;
            } else {
                updateMaterial(handle, *particle);
            }
        }
    }
    inPureGasChunk_ = false;
    if (profilingEnabled_) {
        const double matTotal = std::chrono::duration<double, std::milli>(Clock::now() - matLoopStart).count();
        const double sampleSum = sampleMs[0] + sampleMs[1] + sampleMs[2] + sampleMs[3];
        if (sampleSum > 0.0) {
            const double norm = matTotal / sampleSum;
            timings_.ms[static_cast<std::size_t>(TimingCategory::Powder)] += sampleMs[0] * norm;
            timings_.ms[static_cast<std::size_t>(TimingCategory::Liquid)] += sampleMs[1] * norm;
            timings_.ms[static_cast<std::size_t>(TimingCategory::Gas)] += sampleMs[2] * norm;
            timings_.ms[static_cast<std::size_t>(TimingCategory::Debris)] += sampleMs[3] * norm;
        }
    }

    if (!chroniteHandles_.empty()) refreshChroniteFields();
    planetoid_.materialFrame = -1;
    updateComets();
    if (!solidClusters_.empty()) timed(TimingCategory::Solids, [&]{ updateSolids(); });
    if (!organisms_.empty()) timed(TimingCategory::Life, [&]{ updateLife(); });
    if (!animals_.empty()) timed(TimingCategory::Life, [&]{ updateAnimals(); });
    if ((tickCount_ % BodyLifeSampleInterval) == 0ULL) recordBodyLifeHistory();
    if (!membranes_.empty() || hasMembraneLiquid_) updateMembranes();
    if (!debrisSteps_.empty()) timed(TimingCategory::Debris,[&]{ moveDebris(); });
    const bool ownersDue = (particleCount() > 120000) ? ((tickCount_ % 3ULL) == 0ULL)
        : ((particleCount() <= 60000) || ((tickCount_ & 1ULL) == 0ULL));
    if (!active.empty() && ownersDue)
        timed(TimingCategory::Ownership,[&]{ refreshOwners(true); });
    for(auto& g:sources) { g.exclusiveRadius=0; g.nearby.clear(); }
    ++tickCount_;
    if (tickCount_ % 120 == 0 && particles_.activeHandles().size() > particleCount()) {
        particles_.compactActiveList();
        std::vector<ParticleHandle> compactedHandles;
        compactedHandles.reserve(scheduled_.size());
        std::vector<ScheduledChunk> compacted;
        compacted.reserve(scheduledChunks_.size());
        for (const auto& chunk : scheduledChunks_) {
            const std::size_t chunkBegin = compactedHandles.size();
            for (std::size_t i = chunk.begin; i < chunk.end; ++i)
                if (particles_.get(scheduled_[i])) compactedHandles.push_back(scheduled_[i]);
            if (compactedHandles.size() > chunkBegin)
                compacted.push_back({chunkBegin, compactedHandles.size(), chunk.owner, chunk.lx, chunk.ly, chunk.wx, chunk.wy, chunk.pureGas, chunk.hasGas, chunk.settledPowder, chunk.gasParity});
        }
        scheduled_.swap(compactedHandles);
        scheduledChunks_.swap(compacted);
    }
    if(profilingEnabled_) {
        timings_.total=std::chrono::duration<double,std::milli>(Clock::now()-tickStart).count();
        double recorded=0;
        for(double ms:timings_.ms) recorded+=ms;
        timings_.ms[static_cast<std::size_t>(TimingCategory::Other)]=std::max(0.0,timings_.total-recorded);
    }
}

} // namespace sim
