#include "Simulation.hpp"
#include "Movement.hpp"

#include <algorithm>
#include <cmath>
#include <chrono>
#include <numbers>
#include <unordered_set>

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
    if (material != Material::WhiteHole && material != Material::BlackHole && isInsideWhiteHoleHorizon(x, y)) return false;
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
    } else if (material == Material::CosmicDust) {
        auto* dust = particles_.get(handle);
        dust->aux0 = std::uniform_int_distribution<int>(1, 12600)(radiationRng_);
        radioactiveHandles_.push_back(handle);
    } else if (material == Material::Strangelet) {
        strangeletHandles_.push_back(handle);
    } else if (material == Material::BlackHole) {
        auto* bh = particles_.get(handle);
        bh->mass = defaultBlackHoleMass_;
        bh->aux0 = defaultBlackHoleSpaghettify_ ? 1 : 0;
        blackHoleHandles_.push_back(handle);
        discoveryPending_ = true;
    } else if (material == Material::WhiteHole) {
        auto* wh = particles_.get(handle);
        wh->mass = defaultWhiteHoleMass_;
        whiteHoleHandles_.push_back(handle);
        discoveryPending_ = true;
    } else if (material == Material::VacuumSeed) {
        VacuumField vf;
        vf.handle = handle;
        vf.x = x; vf.y = y;
        vf.radius = 2.0f;
        vf.unlimited = defaultVacuumUnlimited_;
        vf.maxRadius = vf.unlimited
            ? std::hypot(float(planetoid_.grid.width()), float(planetoid_.grid.height()))
            : defaultVacuumRange_;
        vf.seed = rng_();
        vf.quadRotate = (rng_() & 1U) != 0U;
        vf.constrainLiquids = (rng_() & 1U) != 0U;
        vf.constrainTangential = (rng_() & 1U) != 0U;
        vf.photonRedshift = (rng_() & 1U) != 0U;
        vf.driftUp = (rng_() & 1U) != 0U;
        vf.heatDir = static_cast<std::uint8_t>(rng_() % 4U);
        static constexpr std::int8_t SortAxes[8][2] = {
            {1, 0}, {-1, 0}, {0, 1}, {0, -1}, {1, 1}, {1, -1}, {-1, 1}, {-1, -1}
        };
        const auto& sa = SortAxes[rng_() & 7U];
        vf.sortDx = sa[0];
        vf.sortDy = sa[1];

        // Build 10-element remap table: sources biased toward planet-forming elements,
        // targets truly random across all non-indestructible positive elements for maximum chaos!
        static constexpr Material planetForming[] = {
            Material::Basalt, Material::Granite, Material::Olivine, Material::Sandstone,
            Material::Sand, Material::Soil, Material::Clay, Material::Iron,
            Material::Water, Material::Ice, Material::Oxygen, Material::Nitrogen,
            Material::CO2, Material::Hydrogen, Material::Sulfur, Material::Quartz,
            Material::Limestone, Material::Lava, Material::Pumice, Material::Salt
        };
        std::array<Material, std::size(planetForming)> srcPool{};
        for (std::size_t i = 0; i < srcPool.size(); ++i) srcPool[i] = planetForming[i];
        auto pickRandomTarget = [&](Material avoid) -> Material {
            for (int tries = 0; tries < 32; ++tries) {
                const int id = 1 + int(rng_() % static_cast<unsigned>(MaterialCount - 1));
                if (id == PhotonElementId || id == NeutronElementId || id == SparkElementId) continue;
                const Material m = static_cast<Material>(id);
                if (m == avoid || m == Material::Adamantite || m == Material::Grail ||
                    m == Material::BlackHole || m == Material::WhiteHole ||
                    m == Material::VacuumSeed) continue;
                return m;
            }
            return Material::Gold;
        };
        for (std::size_t i = 0; i < 10; ++i) {
            const std::size_t j = i + (rng_() % (srcPool.size() - i));
            std::swap(srcPool[i], srcPool[j]);
            vf.remapTable[i] = {srcPool[i], pickRandomTarget(srcPool[i])};
        }

        // If user selected explicit laws in the Shift-click dispenser menu, use those;
        // otherwise (0) roll 2-4 non-conflicting Vacuum Laws randomly as before!
        if (defaultVacuumLaws_ != 0U) {
            vf.laws = defaultVacuumLaws_;
        } else {
            const int gravRoll = int(rng_() % 9U);
            if (gravRoll == 0) vf.laws |= VacuumInvertedGravity;
            else if (gravRoll == 1) vf.laws |= VacuumVortexGravity;
            else if (gravRoll == 2) vf.laws |= VacuumSquareGravity;
            else if (gravRoll == 3) vf.laws |= VacuumQuadrupoleGravity;
            else if (gravRoll == 4) vf.laws |= VacuumSpringGravity;
            else if (gravRoll == 5) vf.laws |= VacuumCheckerGravity;
            else if (gravRoll == 6) vf.laws |= VacuumZeroGravity;

            const int stateRoll = int(rng_() % 9U);
            if (stateRoll == 0) vf.laws |= VacuumLiquefyTerrain;
            else if (stateRoll == 1) vf.laws |= VacuumSolidifyFluids;
            else if (stateRoll == 2) vf.laws |= VacuumAxisConstrain;
            else if (stateRoll == 3) vf.laws |= VacuumAntiBuoyancy;
            else if (stateRoll == 4) vf.laws |= VacuumSelfRepel;
            else if (stateRoll == 5) vf.laws |= VacuumPopcorn;
            else if (stateRoll == 6) vf.laws |= VacuumGameOfLife;

            if ((rng_() % 100U) < 25U) vf.laws |= VacuumScrambledPhases;
            const int heatRoll = int(rng_() % 6U);
            if (heatRoll == 0) vf.laws |= VacuumInvertedHeat;
            else if (heatRoll == 1) vf.laws |= VacuumHeatDiode;

            const int elemRoll = int(rng_() % 5U);
            if (elemRoll == 0) vf.laws |= VacuumElementRemap;
            else if (elemRoll == 1) vf.laws |= VacuumElementDrift;

            const int timeRoll = int(rng_() % 6U);
            if (timeRoll == 0) vf.laws |= VacuumSlowMo;
            else if (timeRoll == 1) vf.laws |= VacuumFastMo;

            const int optRoll = int(rng_() % 6U);
            if (optRoll == 0) vf.laws |= VacuumPhotonShift;
            else if (optRoll == 1) vf.laws |= VacuumLiquidLight;
            if ((rng_() % 100U) < 20U) vf.laws |= VacuumSnowglobe;

            const int visRoll = int(rng_() % 7U);
            if (visRoll == 0) vf.laws |= VacuumInvertColors;
            else if (visRoll == 1) vf.laws |= VacuumCirclePixels;
            else if (visRoll == 2) vf.laws |= VacuumRainbow;

            if ((rng_() % 100U) < 20U) vf.laws |= VacuumTurbulence;
            if ((rng_() % 100U) < 18U) vf.laws |= VacuumSpontaneousLife;
            if ((rng_() % 100U) < 20U) vf.laws |= VacuumColorSort;

            // Ensure 2+ active laws so every bubble feels dramatic!
            if (std::popcount(vf.laws) < 2) {
                if (!(vf.laws & (VacuumInvertedGravity | VacuumVortexGravity | VacuumSquareGravity |
                                 VacuumQuadrupoleGravity | VacuumSpringGravity | VacuumCheckerGravity | VacuumZeroGravity)))
                    vf.laws |= VacuumVortexGravity;
                if (std::popcount(vf.laws) < 2) vf.laws |= VacuumElementDrift;
            }
        }
        vacuumFields_.push_back(vf);
        planetoid_.grid.wakeField({x, y}, 32.0f);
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
        ch->aux1 = (chroniteDefaultUseGcm_ ? 1 : 0) | (chroniteDefaultRadiationOnly_ ? 2 : 0);
        chroniteHandles_.push_back(handle);
        refreshChroniteFields();
    } else if (material == Material::Brimstone) {
        auto* th = particles_.get(handle);
        // Start dormant (aux1=0) with a randomized dormancy timer; coordinates with nearby Brimstone on wake!
        th->aux1 = 0;
        th->aux0 = std::max(60, brimstonePressureInterval_ / 2 + int(rng_() % static_cast<unsigned>(std::max(1, brimstonePressureInterval_))));
        brimstoneHandles_.push_back(handle);
    } else if (isPlutonium(material)) {
        plutoniumHandles_.push_back(handle);
    } else if (material == Material::Neutronium) {
        if (auto* np = particles_.get(handle)) {
            const int ch = std::clamp(neutroniumCharges_, 0, 100);
            const int val = neutroniumFixed_
                ? (neutroniumValue_ == 0 ? 1 : std::clamp(neutroniumValue_, -50, 50))
                : std::clamp(std::abs(neutroniumValue_), 1, 50);
            np->aux0 = (ch & 0xFF) | (neutroniumFixed_ ? 0x100 : 0) | (((val + 64) & 0x7F) << 9) | 0x10000;
            np->aux1 = 0; // recent neutron passage count
        }
        neutroniumHandles_.push_back(handle);
    } else if (material == Material::Lightning) {
        if (auto* lp = particles_.get(handle)) {
            lp->countdown = 8 + int(rng_() % 5U);
            lp->aux0 = 0;
        }
        lightningHandles_.push_back(handle);
    } else if (material == Material::Battery) {
        batteryHandles_.push_back(handle);
    } else if (material == Material::Electrode) {
        electrodeHandles_.push_back(handle);
    } else if (material == Material::PressurePlate) {
        pressurePlateHandles_.push_back(handle);
    } else if (material == Material::SolarCell) {
        solarCellHandles_.push_back(handle);
    } else if (material == Material::TempSensor) {
        tempSensorHandles_.push_back(handle);
        tempSensorConfigs_[handle] = defaultTempSensorConfig_;
    } else if (material == Material::Emitter) {
        emitterConfigs_[handle] = defaultEmitterConfig_;
    } else if (material == Material::Beacon) {
        if (auto* bp = particles_.get(handle)) bp->aux0 = defaultBeaconRepel_ ? 1 : 0;
    } else if (material == Material::Peltier) {
        if (auto* pp = particles_.get(handle)) pp->aux0 = defaultPeltierCool_ ? 1 : 0;
    } else if (material == Material::Thruster) {
        if (auto* tp = particles_.get(handle)) tp->aux0 = defaultThrusterAngle_;
    } else if (material == Material::Sanctuary) {
        if (auto* sp = particles_.get(handle)) sp->aux1 = 0; // starts unpowered until sparked
        sanctuaryHandles_.push_back(handle);
    } else if (material == Material::Switch) {
        if (auto* sw = particles_.get(handle)) sw->aux0 = 0; // starts OFF (red)
    } else if (material == Material::Chaff) {
        if (auto* cf = particles_.get(handle)) cf->mass = 1.0f / 15.0f;
    }
    if (tickCount_ > 5ULL &&
        (material == Material::Bremsstrahlite || material == Material::Cryolite ||
         material == Material::Calorite || material == Material::Brimstone ||
         material == Material::Plutonium || material == Material::Neutronium ||
         material == Material::Chronite || material == Material::Strangelet ||
         material == Material::BlackHole || material == Material::WhiteHole ||
         material == Material::VacuumSeed)) {
        const std::uint64_t bid = exclusiveBodyAt(x, y);
        const char* hname =
            material == Material::Bremsstrahlite ? "Bremsstrahlite" :
            material == Material::Cryolite       ? "Cryolite" :
            material == Material::Calorite       ? "Calorite" :
            material == Material::Brimstone      ? "Brimstone" :
            material == Material::Plutonium      ? "Plutonium" :
            material == Material::Neutronium     ? "Neutronium" :
            material == Material::Chronite       ? "Chronite" :
            material == Material::Strangelet     ? "Strangelet" :
            material == Material::BlackHole      ? "Black Hole" :
            material == Material::WhiteHole      ? "White Hole" : "False Vacuum Seed";
        recordHistory(bid, HistoryCategory::Hazard,
                      "hazard:" + std::to_string(static_cast<int>(material)),
                      std::string(hname) + " introduced",
                      float(x), float(y), 300, std::string(hname) + " introduced");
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
    if (!isSolid(material) && material != Material::BlackHole && material != Material::WhiteHole && material != Material::VacuumSeed) {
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

bool Simulation::eraseAt(int x, int y, bool triggerDiscovery) {
    const ParticleHandle handle = planetoid_.grid.at(x, y);
    if (handle == 0) return false;
    auto* p = particles_.get(handle);
    if (p->solidGroup != 0) detachFromSolidGroup(handle, *p);
    if (p->membraneId != 0) detachFromMembrane(handle, *p);
    if (p->lifeId != 0) detachFromOrganism(handle, *p);
    if (p->material == Material::Phosphor) phosphorEnergy_.erase(handle);
    if (p->material == Material::VacuumSeed) {
        for (const auto& vf : vacuumFields_) {
            if (vf.handle == handle) {
                planetoid_.grid.wakeField({vf.x, vf.y}, std::min(vf.radius + 16.0f, 512.0f));
                ++thermalRevision_;
                break;
            }
        }
        std::erase_if(vacuumFields_, [&](const VacuumField& vf) { return vf.handle == handle; });
    }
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
    if (natural_ && triggerDiscovery && !isSolid(p->material) && !isFreeGas(*p) && particleCount() <= 50000)
        discoveryPending_ = true;
    // Dead handles in scheduled_ are skipped in O(1) by particles_.get(h) and pruned
    // on periodicRebucket; never force a full 200k-particle rebuild on large worlds!
    if (!isFreeGas(*p) && particleCount() <= 15000) scheduleDirty_ = true;
    return particles_.destroy(handle);
}

void Simulation::clear() {
    photons_.clear(); photonTrails_.clear(); radioactiveHandles_.clear(); strangeletHandles_.clear(); blackHoleHandles_.clear(); whiteHoleHandles_.clear(); chroniteHandles_.clear(); brimstoneHandles_.clear(); plutoniumHandles_.clear(); neutroniumHandles_.clear(); lightningHandles_.clear(); lightningBolts_.clear(); activeSparkHandles_.clear(); batteryHandles_.clear(); electrodeHandles_.clear(); pressurePlateHandles_.clear(); solarCellHandles_.clear(); tempSensorHandles_.clear(); sanctuaryHandles_.clear(); sanctuaryFields_.clear(); beaconPulses_.clear(); emitterConfigs_.clear(); tempSensorConfigs_.clear(); chroniteFields_.clear(); vacuumFields_.clear(); explosiveFlashes_.clear();
    phosphorEnergy_.clear();
    pressure_.clear();
    setSurfaceCoolingRadius(0);
    setTrappedSubsurfacePressure(0);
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
    history_.clear();
    bodyHistoryState_.clear();
    bodyNameCache_.clear();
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
                        if (!p || isSolid(p->material) || isFreeGas(*p)) continue;
                        if (p->solidGroup != 0) {
                            // Extreme trapped subsurface pressure can fracture a fused crust lid (Venus resurfacing!).
                            if (settings_.trappedSubsurfacePressure &&
                                std::abs(b.p) >= std::max(75.0f, fractureStrength(p->material)) &&
                                (rng_() % 20U) == 0U) {
                                detachFromSolidGroup(h, *p);
                                p->blockedTicks = 0;
                                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                                scheduleUnfused(h, *p);
                                wokeAny = true;
                            } else {
                                continue;
                            }
                        }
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

bool Simulation::tryAnnihilate(ParticleHandle handle, Particle& particle) {
    if (!isAntimatter(particle.material)) return false;
    const int px = particle.x(), py = particle.y();
    static constexpr Cell Dirs4[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (Cell d : Dirs4) {
        const int nx = px + d.x, ny = py + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) continue;
        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
        if (!nh || nh == handle) continue;
        const auto* q = particles_.get(nh);
        if (!q || isAntimatter(q->material) ||
            q->material == Material::Adamantite ||
            q->material == Material::Grail ||
            q->material == Material::Chronite ||
            q->material == Material::BlackHole ||
            q->material == Material::WhiteHole ||
            q->material == Material::VacuumSeed) continue;
        // Annihilate the matter-antimatter pair into a strong pressure burst, local heat,
        // and 2 opposite 1-packet gamma rays!
        recordHistory(exclusiveBodyAt(px, py), HistoryCategory::Hazard, "antimatter",
                      "Antimatter annihilation", float(px), float(py), 180, "Antimatter annihilation");
        pressure_.addPressure(px, py, 42.0f);
        for (int pdy = -1; pdy <= 1; ++pdy) {
            for (int pdx = -1; pdx <= 1; ++pdx) {
                if (pdx == 0 && pdy == 0) continue;
                const float inv = (pdx != 0 && pdy != 0) ? 0.7071f : 1.0f;
                pressure_.addVelocity(px + pdx * PressureGrid::CellSize,
                                      py + pdy * PressureGrid::CellSize,
                                      pdx * inv * 2.8f, pdy * inv * 2.8f);
            }
        }
        for (int hdy = -2; hdy <= 2; ++hdy) {
            for (int hdx = -2; hdx <= 2; ++hdx) {
                const int d2 = hdx * hdx + hdy * hdy;
                if (d2 == 0 || d2 > 5) continue;
                const int hx = px + hdx, hy = py + hdy;
                if (!planetoid_.grid.inBounds(hx, hy)) continue;
                const ParticleHandle hh = planetoid_.grid.at(hx, hy);
                if (!hh || hh == handle || hh == nh) continue;
                if (auto* hp = particles_.get(hh); hp && hp->material != Material::Cryolite) {
                    const float addC = 220.0f / (1.0f + 0.5f * float(d2));
                    hp->temperature = std::min(MaxTemperature, hp->temperature + addC);
                    thermalActive_ = true;
                    ++thermalRevision_;
                    planetoid_.grid.markThermalDirty(hx, hy, hp->owner);
                    if (hp->temperature > 150.0f) {
                        planetoid_.grid.layer(hp->owner).setHotThermal(hp->local.x, hp->local.y, true);
                    }
                }
            }
        }
        if (settings_.radiationEnabled) {
            const double ang = (double(radiationRng_()) / 4294967296.0) * 2.0 * std::numbers::pi;
            const double spd = double(settings_.photonSpeed);
            constexpr double gammaWl = 0.0098; // 9.8 pm (low-energy gamma edge)
            constexpr double gammaWeight = 1.0; // 1 standard photon packet
            const double vx = std::cos(ang) * spd, vy = std::sin(ang) * spd;
            spawnPhoton(px, py,  vx,  vy, gammaWl, gammaWeight);
            spawnPhoton(px, py, -vx, -vy, gammaWl, gammaWeight);
        }
        eraseAt(nx, ny, false);
        eraseAt(px, py, false);
        ++visualRevision_;
        return true;
    }
    return false;
}

void Simulation::updateMaterial(ParticleHandle handle, Particle& particle) {
    if (isSolid(particle.material) || particle.material == Material::BlackHole || particle.material == Material::WhiteHole ||
        particle.material == Material::Lightning ||
        particle.material == Material::VacuumSeed ||
        particle.solidGroup != 0 || particle.membraneId != 0 ||
        (particle.lifeId != 0 && static_cast<SpeciesId>(particle.lifeSpecies) == SpeciesId::Balloon)) return;
    if (isAntimatter(particle.material) && tryAnnihilate(handle, particle)) return;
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
    if (particle.material == Material::Dest && updateDest(handle, particle)) return;
    if (particle.material == Material::Fireworks && updateFireworks(handle, particle)) return;
    if (particle.material == Material::ChaffBomb && updateChaffBomb(handle, particle)) return;
    if (particle.material == Material::Chaff && updateChaff(handle, particle)) return;
    if (particle.material == Material::Cluster && updateCluster(handle, particle)) return;
    if (particle.material == Material::Flashbang && updateFlashbang(handle, particle)) return;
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
        // 0.37.4 On large scenes (>60k scheduled), throttle reaction rule scans on settled, cool,
        // non-volatile powders/liquids (1-in-4 ticks) so Iron/Water/Sulfur/Salt don't burn Powder TPS.
        bool skipRx = false;
        if (scheduled_.size() > 60000 && particle.pendingReaction < 0 &&
            particle.blockedTicks >= 4 && particle.vx == 0.0f && particle.vy == 0.0f &&
            particle.temperature < 150.0f && !isSeedMaterial(particle.material) &&
            particle.material != Material::Rot && particle.material != Material::Platinum &&
            particle.material != Material::Sponge && particle.material != Material::Quartz &&
            particle.material != Material::Thermite && particle.material != Material::Fuse &&
            particle.material != Material::Bomb) {
            skipRx = (((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & 3U) != 0U);
        }
        if (!skipRx && stepParticleReactions(handle, particle)) {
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
        const std::uint32_t mask = (!isLiquidLike(particle) && scheduled_.size() > 100000 && particle.blockedTicks >= 8 && particle.failedSort != 0) ? 15U
            : (!isLiquidLike(particle) && scheduled_.size() > 60000 && particle.blockedTicks >= 6) ? 7U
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
    std::uint32_t vLaws = 0;
    const VacuumField* vField = nullptr;
    if (!vacuumFields_.empty()) {
        vLaws = vacuumLawsAt(particle.x() + 0.5f, particle.y() + 0.5f, &vField);
        if ((vLaws & VacuumGameOfLife) && !isFreeGas(particle)) return;
        if (vLaws & VacuumSlowMo) {
            if (((tickCount_ + particle.visualSeed) & 3U) != 0U) return;
        }
        if (vLaws != 0) applyVacuumGravity(gravity, particle.x() + 0.5f, particle.y() + 0.5f);
        if (vLaws & VacuumFastMo) gravity.strength = std::min(5.0f, gravity.strength * 1.6f);
    }
    const bool effectiveLiquid = (vLaws & VacuumLiquefyTerrain) ? true
                               : (vLaws & VacuumSolidifyFluids) ? false
                               : isLiquidLike(particle);
    if ((vLaws & VacuumSelfRepel) && ((tickCount_ + particle.visualSeed) & 1U) == 0U) {
        // Short-range (~3 px) mutual repulsion among powders & liquids -> sparse lattice/foam!
        float rx = 0.0f, ry = 0.0f;
        const int px = particle.x(), py = particle.y();
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 == 0 || d2 > 5) continue;
                const ParticleHandle nh = planetoid_.grid.at(px + dx, py + dy);
                if (!nh) continue;
                const auto* q = particles_.get(nh);
                if (q && !isFreeGas(*q)) {
                    const float inv = 1.0f / float(d2);
                    rx -= float(dx) * inv;
                    ry -= float(dy) * inv;
                }
            }
        }
        const float rMag = std::hypot(rx, ry);
        if (rMag > 0.25f) {
            const int sx = std::clamp(int(std::lround(rx / rMag)), -1, 1);
            const int sy = std::clamp(int(std::lround(ry / rMag)), -1, 1);
            if ((sx != 0 || sy != 0) && tryMove(handle, particle, sx, sy)) {
                particle.motionX = particle.motionY = 0.0f;
                return;
            }
        }
    }
    if ((vLaws & VacuumAxisConstrain) && vField && gravity.strength > 0.0f) {
        const bool applies = vField->constrainLiquids ? isLiquidLike(particle) : !isLiquidLike(particle);
        if (applies) {
            if (vField->constrainTangential) {
                // Constrain to move purely tangentially (perpendicular to local gravity)
                const float tx = -gravity.y, ty = gravity.x;
                const float sign = ((particle.visualSeed & 1U) != 0U) ? 1.0f : -1.0f;
                gravity.x = tx * sign;
                gravity.y = ty * sign;
            } else {
                // Constrain to move purely radially (suppress tangential spread)
                particle.motionX *= std::abs(gravity.x);
                particle.motionY *= std::abs(gravity.y);
            }
        }
    }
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
            if (vLaws & VacuumPopcorn) {
                // Super-elastic popcorn bounce off surfaces!
                const float jx = (float(int(rng_() % 101U) - 50)) * 0.008f;
                const float jy = (float(int(rng_() % 101U) - 50)) * 0.008f;
                particle.vx = std::clamp(-particle.vx * 0.85f + jx, -2.5f, 2.5f);
                particle.vy = std::clamp(-particle.vy * 0.85f + jy, -2.5f, 2.5f);
                particle.carryX = particle.carryY = 0.0f;
            } else {
                // Landed against non-gas matter: hand off cleanly to normal powder/liquid physics.
                particle.vx = particle.vy = particle.carryX = particle.carryY = 0.0f;
            }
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
    if ((below || braced) && (vLaws & VacuumPopcorn) && ((tickCount_ + particle.visualSeed) % 5U) == 0U) {
        const float jitter = (float(int(rng_() % 101U) - 50)) * 0.012f;
        const float tx = -gravity.y, ty = gravity.x;
        particle.vx = std::clamp(-gravity.x * 1.45f + tx * jitter, -2.5f, 2.5f);
        particle.vy = std::clamp(-gravity.y * 1.45f + ty * jitter, -2.5f, 2.5f);
        particle.blockedTicks = 0;
        ownLayer.disturb(particle.local.x, particle.local.y);
        return;
    }
    if ((below || braced) && !effectiveLiquid) {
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

    if (effectiveLiquid) {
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
    if (!vacuumFields_.empty()) updateVacuumFields();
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
        if (settings_.trappedSubsurfacePressure) {
            for (auto& g : planetoid_.field.grids) {
                const int dgx = g.pressureCarryX / PressureGrid::CellSize;
                const int dgy = g.pressureCarryY / PressureGrid::CellSize;
                if (dgx != 0 || dgy != 0) {
                    const int oldCx = g.center.x - dgx * PressureGrid::CellSize;
                    const int oldCy = g.center.y - dgy * PressureGrid::CellSize;
                    pressure_.shiftConfinedRegion(oldCx, oldCy, int(std::ceil(g.inner())), dgx, dgy);
                    g.pressureCarryX -= dgx * PressureGrid::CellSize;
                    g.pressureCarryY -= dgy * PressureGrid::CellSize;
                }
            }
        }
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
                    if (isSolid(p->material) || p->material == Material::BlackHole || p->material == Material::WhiteHole ||
                        p->material == Material::VacuumSeed ||
                        p->solidGroup != 0 || p->membraneId != 0 ||
                        (p->lifeId != 0 && static_cast<SpeciesId>(p->lifeSpecies) == SpeciesId::Balloon)) return;
                    if (isFreeGas(*p)) {
                        const bool timedGas = p->countdown >= 0 ||
                            p->material == Material::Fire || p->material == Material::Smoke ||
                            p->material == Material::Plasma || p->material == Material::Antihydrogen;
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
            const std::uint64_t mask = (scheduled_.size() > 100000) ? 31U : ((scheduled_.size() > 50000) ? 15U : 7U);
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
    hasActiveFireworks_ = false;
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
    if (!brimstoneHandles_.empty()) updateBrimstone();
    if (!plutoniumHandles_.empty()) updatePlutonium();
    if (!neutroniumHandles_.empty()) updateNeutronium();
    if (!lightningBolts_.empty() || !lightningHandles_.empty()) updateLightning();
    if (!activeSparkHandles_.empty() || !batteryHandles_.empty() ||
        !pressurePlateHandles_.empty() || !tempSensorHandles_.empty() ||
        !sanctuaryHandles_.empty() || !beaconPulses_.empty()) updateSparks();
    if (!explosiveFlashes_.empty()) {
        for (auto& f : explosiveFlashes_) ++f.age;
        std::erase_if(explosiveFlashes_, [](const ExplosiveFlash& f) { return f.age >= f.maxAge; });
    }
    planetoid_.materialFrame = -1;
    updateComets();
    if (!strangeletHandles_.empty()) updateStrangelets();
    if (!blackHoleHandles_.empty() || !whiteHoleHandles_.empty()) updateSingularities();
    if (!solidClusters_.empty()) timed(TimingCategory::Solids, [&]{ updateSolids(); });
    if (!organisms_.empty()) timed(TimingCategory::Life, [&]{ updateLife(); });
    if (!animals_.empty()) timed(TimingCategory::Life, [&]{ updateAnimals(); });
    if ((tickCount_ % BodyLifeSampleInterval) == 0ULL) recordBodyLifeHistory();
    // 0.37.4 Planetary history (temp/atmo/extinctions): every 180 ticks on 1-2 body worlds,
    // or staggered 1 body every 30 ticks on multi-body worlds (~300-600t per body, zero spike!).
    if (planetoid_.field.grids.size() <= 2) {
        if ((tickCount_ % 180ULL) == 0ULL) updatePlanetaryHistory();
    } else if ((tickCount_ % 30ULL) == 0ULL) {
        updatePlanetaryHistory();
    }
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
