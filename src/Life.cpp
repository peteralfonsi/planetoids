#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <unordered_set>

namespace sim {

namespace {

bool hasMaterialWithinRadius(const WorldGrid& grid, const ParticlePool& pool,
                             const std::vector<ParticleHandle>& body,
                             Material matA, Material matB, int radius) {
    const int r2Max = radius * radius;
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > r2Max) continue;
                const int nx = px + dx, ny = py + dy;
                if (!grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = grid.at(nx, ny);
                if (!nh) continue;
                const auto* q = pool.get(nh);
                if (!q) continue;
                if ((matA != Material{} && q->material == matA) ||
                    (matB != Material{} && q->material == matB)) {
                    return true;
                }
            }
        }
    }
    return false;
}

bool hasGroundWithinRadius(const WorldGrid& grid, const ParticlePool& pool,
                           const std::vector<ParticleHandle>& body, int radius) {
    const int r2Max = radius * radius;
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > r2Max) continue;
                const int nx = px + dx, ny = py + dy;
                if (!grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = grid.at(nx, ny);
                if (!nh) continue;
                const auto* q = pool.get(nh);
                if (q && isTreeGround(q->material)) return true;
            }
        }
    }
    return false;
}

bool hasOpenOrGasNeighbor(const WorldGrid& grid, const ParticlePool& pool,
                          const std::vector<ParticleHandle>& body) {
    constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (Cell d : dirs) {
            const int nx = px + d.x, ny = py + d.y;
            if (!grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = grid.at(nx, ny);
            if (!nh) return true;
            const auto* q = pool.get(nh);
            if (q && isFreeGas(*q)) return true;
        }
    }
    return false;
}

bool hasAnyGasWithinRadius(const WorldGrid& grid, const ParticlePool& pool,
                           const std::vector<ParticleHandle>& body, int radius) {
    const int r2 = radius * radius;
    for (ParticleHandle h : body) {
        const auto* p = pool.get(h);
        if (!p) continue;
        const int px = p->x(), py = p->y();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > r2) continue;
                const int nx = px + dx, ny = py + dy;
                if (!grid.inBounds(nx, ny)) continue;
                const auto* q = pool.get(grid.at(nx, ny));
                if (q && isFreeGas(*q)) return true;
            }
        }
    }
    return false;
}

} // namespace

Simulation::Organism* Simulation::findOrganism(std::uint32_t id) {
    if (id == 0) return nullptr;
    for (auto& o : organisms_) {
        if (o.alive && o.id == id) return &o;
    }
    return nullptr;
}

const Simulation::Organism* Simulation::findOrganism(std::uint32_t id) const {
    if (id == 0) return nullptr;
    for (const auto& o : organisms_) {
        if (o.alive && o.id == id) return &o;
    }
    return nullptr;
}

std::optional<OrganismInspectInfo> Simulation::inspectOrganism(std::uint32_t id) const {
    const auto* o = findOrganism(id);
    if (!o) return std::nullopt;
    OrganismInspectInfo info{};
    info.id = o->id;
    info.species = o->species;
    info.bodyCount = int(o->body.size());
    info.maxHeight = o->maxHeight;
    info.age = o->age;
    info.maxAge = o->maxAge;
    info.growTimer = o->growTimer;
    info.reproTimer = o->reproTimer;
    info.mature = o->mature;
    info.reqTimers = o->reqTimers;
    info.reqMet = o->reqMet;
    const auto spec = speciesSpec(o->species);
    info.hungerTimer = o->hungerTimer;
    info.maxHungerTicks = o->photosynth ? 3000 : spec.metabolism.maxHungerTicks;
    info.feedBonusTicks = o->photosynth ? 720 : spec.metabolism.feedBonusTicks;
    info.excreteTimer = o->excreteTimer;
    info.photonEnergyBank = o->photonEnergyBank;
    info.photosynth = o->photosynth;
    info.usesLight = o->photosynth ||
        o->species == SpeciesId::BlackDaisy || o->species == SpeciesId::WhiteDaisy ||
        o->species == SpeciesId::PitcherPod || o->species == SpeciesId::Plastivore ||
        o->species == SpeciesId::RedFlower || o->species == SpeciesId::YellowFlower ||
        o->species == SpeciesId::GreenFlower || o->species == SpeciesId::PurpleFlower;
    info.hasFed = o->hasFed;
    info.mutationChance = o->mutationChance;
    return info;
}

int Simulation::recordEvolutionEvent(EvolutionEventKind kind, int wx, int wy,
                                     SpeciesId fromSp, SpeciesId toSp, bool alreadyGerminated) {
    if (toSp == SpeciesId::None) return -1;
    EvolutionEvent ev{};
    ev.kind = kind;
    ev.fromSpecies = fromSp;
    ev.toSpecies = toSp;
    ev.createdTick = tickCount_;
    ev.germinateTick = alreadyGerminated ? tickCount_ : 0;
    const std::uint64_t b = exclusiveBodyAt(wx, wy);
    if (b != 0) {
        ev.body = b;
        for (const auto& g : planetoid_.field.grids) {
            if (g.body == b) {
                ev.relX = float(wx) - float(g.center.x);
                ev.relY = float(wy) - float(g.center.y);
                break;
            }
        }
    } else {
        ev.body = 0;
        ev.relX = float(wx);
        ev.relY = float(wy);
    }
    const int idx = int(evolutionEvents_.size());
    evolutionEvents_.push_back(ev);
    if (tickCount_ > 10ULL && ev.body != 0ULL) {
        if (kind == EvolutionEventKind::Mutation && fromSp != SpeciesId::None && toSp != SpeciesId::None) {
            recordHistory(ev.body, HistoryCategory::Life, "evo",
                          std::string(speciesSpec(toSp).name) + " evolved from " + speciesSpec(fromSp).name,
                          float(wx), float(wy));
        } else if (kind == EvolutionEventKind::Abiogenesis && toSp != SpeciesId::None) {
            recordHistory(ev.body, HistoryCategory::Life, "evo",
                          std::string("Abiogenesis: ") + speciesSpec(toSp).name,
                          float(wx), float(wy));
        }
    }
    return idx;
}

void Simulation::recordPlayerDispense(int wx, int wy, Material mat, SpeciesId directSpecies) {
    const SpeciesId sp = (directSpecies != SpeciesId::None) ? directSpecies : seedTargetSpecies(mat);
    if (sp == SpeciesId::None) return;
    const bool alreadyGerm = (directSpecies != SpeciesId::None);
    // Deduplicate rapid brush-stroke dabs of the same species within 18 px & 30 ticks
    const std::uint64_t b = exclusiveBodyAt(wx, wy);
    float rx = float(wx), ry = float(wy);
    if (b != 0) {
        for (const auto& g : planetoid_.field.grids) {
            if (g.body == b) { rx = float(wx) - float(g.center.x); ry = float(wy) - float(g.center.y); break; }
        }
    }
    int evIdx = -1;
    for (int i = int(evolutionEvents_.size()) - 1; i >= 0; --i) {
        const auto& e = evolutionEvents_[i];
        if (tickCount_ - e.createdTick > 30ULL) break;
        if (e.kind == EvolutionEventKind::PlayerDispensed && e.toSpecies == sp && e.body == b &&
            std::hypot(e.relX - rx, e.relY - ry) < 18.0f) {
            evIdx = i;
            break;
        }
    }
    if (evIdx < 0) {
        evIdx = recordEvolutionEvent(EvolutionEventKind::PlayerDispensed, wx, wy, SpeciesId::None, sp, alreadyGerm);
    }
    // If the player dispensed seeds/spores, link nearby unlinked seeds of `mat` to this star so germination fills it in!
    if (!alreadyGerm && evIdx >= 0 && mat != Material{}) {
        for (int dy = -6; dy <= 6; ++dy) {
            for (int dx = -6; dx <= 6; ++dx) {
                const int nx = wx + dx, ny = wy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle h = planetoid_.grid.at(nx, ny);
                if (!h) continue;
                const auto* q = particles_.get(h);
                if (q && q->lifeId == 0 && q->material == mat && seedOrigins_.find(h) == seedOrigins_.end()) {
                    seedOrigins_[h] = {b, tickCount_, 0, 0, evIdx};
                }
            }
        }
    }
}

bool Simulation::tryConsumeNearbyGlitter(Organism& org, int radius) {
    if (!org.alive || org.body.empty() || org.species == SpeciesId::Balloon) return false;
    const auto spec = speciesSpec(org.species);
    const int r2 = radius * radius;
    const std::array<ParticleHandle, 2> anchors{org.body.front(), org.body.back()};
    for (std::size_t ai = 0; ai < anchors.size(); ++ai) {
        if (ai == 1 && anchors[1] == anchors[0]) break;
        const auto* ap = particles_.get(anchors[ai]);
        if (!ap) continue;
        const int ax = ap->x(), ay = ap->y();
        for (int dy = -radius; dy <= radius; ++dy) {
            for (int dx = -radius; dx <= radius; ++dx) {
                if (dx * dx + dy * dy > r2) continue;
                const int nx = ax + dx, ny = ay + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle gh = planetoid_.grid.at(nx, ny);
                if (!gh) continue;
                const auto* gq = particles_.get(gh);
                if (gq && gq->lifeId == 0 && gq->solidGroup == 0 && gq->membraneId == 0 &&
                    gq->material == Material::Glitter) {
                    if (eraseAt(nx, ny)) {
                        org.mutationChance = static_cast<std::uint8_t>(std::min<int>(50, int(org.mutationChance) + 10));
                        if (spec.metabolism.enabled && spec.metabolism.maxHungerTicks > 0) {
                            org.hasFed = true; org.hungerTimer = std::min(spec.metabolism.maxHungerTicks,
                                                       org.hungerTimer + std::max(240, spec.metabolism.feedBonusTicks));
                        }
                        if (org.species == SpeciesId::Yeast) {
                            org.sugarFuel = std::min(20, org.sugarFuel + 8);
                        }
                        ++visualRevision_;
                        return true;
                    }
                }
            }
        }
    }
    return false;
}

void Simulation::creditOrganismPhoton(int wx, int wy, float energy, bool reflected) {
    if (energy <= 0.0f) return;
    // Fast O(1) path: direct hit on any living organism pixel (Leaf, Petal, Fungus, etc.)
    std::uint32_t directId = 0;
    if (planetoid_.grid.inBounds(wx, wy)) {
        if (const auto* hp = particles_.get(planetoid_.grid.at(wx, wy)); hp && hp->lifeId != 0) {
            directId = hp->lifeId;
            if (auto* org = findOrganism(directId); org && org->alive) {
                const bool wantsReflected = (org->species == SpeciesId::WhiteDaisy);
                const bool wantsAbsorbed = (org->species == SpeciesId::Plastivore ||
                                            org->species == SpeciesId::BlackDaisy ||
                                            org->species == SpeciesId::WhiteDaisy ||
                                            org->species == SpeciesId::PitcherPod ||
                                            org->species == SpeciesId::RedFlower ||
                                            org->species == SpeciesId::YellowFlower ||
                                            org->species == SpeciesId::GreenFlower ||
                                            org->species == SpeciesId::PurpleFlower ||
                                            org->photosynth);
                if (reflected ? wantsReflected : wantsAbsorbed) {
                    org->photonEnergyBank = std::min(20.0f, org->photonEnergyBank + energy);
                }
            }
        }
    }
    if (reflected) return;
    // Splash credit within 3 px of absorbed photons for 1-px Plastivores and newly-sprouted light plants
    for (auto& org : organisms_) {
        if (!org.alive || org.id == directId || org.body.empty()) continue;
        const bool needsLight = (org.species == SpeciesId::Plastivore ||
                                 org.species == SpeciesId::BlackDaisy ||
                                 org.species == SpeciesId::WhiteDaisy ||
                                 org.species == SpeciesId::PitcherPod ||
                                 org.species == SpeciesId::RedFlower ||
                                 org.species == SpeciesId::YellowFlower ||
                                 org.species == SpeciesId::GreenFlower ||
                                 org.species == SpeciesId::PurpleFlower ||
                                 org.photosynth);
        if (!needsLight) continue;
        const auto* p = particles_.get(org.body[0]);
        if (!p) continue;
        const int dx = p->x() - wx, dy = p->y() - wy;
        if (dx * dx + dy * dy <= 9) {
            org.photonEnergyBank = std::min(20.0f, org.photonEnergyBank + energy);
        }
    }
}

std::optional<SeedInspectInfo> Simulation::inspectSeed(int x, int y) const {
    if (!planetoid_.grid.inBounds(x, y)) return std::nullopt;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    const auto* p = particles_.get(h);
    if (!p || p->lifeId != 0 || !isSeedMaterial(p->material)) return std::nullopt;

    SeedInspectInfo info{};
    info.seedMaterial = p->material;
    info.temperature = p->temperature;
    info.progressChecks = p->aux0;

    auto addCrit = [&](const char* lbl, bool met) {
        if (info.criterionCount < info.criteria.size()) {
            info.criteria[info.criterionCount++] = {lbl, met};
        }
    };
    auto hasNear = [&](int rad, auto pred) -> bool {
        const int r2 = rad * rad;
        for (int dy = -rad; dy <= rad; ++dy) {
            for (int dx = -rad; dx <= rad; ++dx) {
                if (dx * dx + dy * dy > r2 || (dx == 0 && dy == 0)) continue;
                const int nx = x + dx, ny = y + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (q && pred(*q)) return true;
            }
        }
        return false;
    };

    const Material m = p->material;
    if (m == Material::GrassSeed) {
        info.targetSpecies = SpeciesId::Grass;
        addCrit("Temp (-5..50 C)", p->temperature >= -5.0f && p->temperature <= 50.0f);
        addCrit("Near Soil/Clay/Rock", hasNear(2, [](const Particle& q) { return isGrassRootGround(q.material); }));
        addCrit("Atmo (O2/CO2)", hasNear(10, [](const Particle& q) { return q.material == Material::Oxygen || q.material == Material::CO2; }));
        addCrit("No Grass (2 px)", !hasNear(2, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Grass;
        }));
    } else if (m == Material::TreeSeed) {
        info.targetSpecies = SpeciesId::Tree;
        addCrit("Temp (-30..50 C)", p->temperature >= -30.0f && p->temperature <= 50.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Atmo (O2/CO2)", hasNear(12, [](const Particle& q) { return q.material == Material::Oxygen || q.material == Material::CO2; }));
        addCrit("No Living Tree (5 px)", !hasNear(5, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Tree;
        }));
    } else if (m == Material::KelpSeed) {
        info.targetSpecies = SpeciesId::Kelp;
        addCrit("Temp (-5..45 C)", p->temperature >= -5.0f && p->temperature <= 45.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("In Water/Brine", hasNear(2, [](const Particle& q) { return q.material == Material::Water || q.material == Material::Brine; }));
        addCrit("No Kelp (2 px)", !hasNear(2, [](const Particle& q) { return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Kelp; }));
    } else if (m == Material::Spore) {
        info.targetSpecies = SpeciesId::Mushroom;
        addCrit("Temp (-20..50 C)", p->temperature >= -20.0f && p->temperature <= 50.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Atmo (O2/CO2)", hasNear(12, [](const Particle& q) { return q.material == Material::Oxygen || q.material == Material::CO2; }));
        addCrit("No Mushroom (4 px)", !hasNear(4, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Mushroom;
        }));
    } else if (m == Material::MossSeed) {
        info.targetSpecies = SpeciesId::Moss;
        addCrit("Temp (-15..50 C)", p->temperature >= -15.0f && p->temperature <= 50.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Atmo (O2/CO2)", hasNear(10, [](const Particle& q) { return q.material == Material::Oxygen || q.material == Material::CO2; }));
        addCrit("No Moss (4 px)", !hasNear(4, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Moss;
        }));
    } else if (m == Material::MoldSpore) {
        info.targetSpecies = SpeciesId::Mold;
        addCrit("Temp (-50..80 C)", p->temperature >= -50.0f && p->temperature <= 80.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Any atmosphere", hasNear(12, [](const Particle& q) { return isFreeGas(q); }));
        addCrit("No Mold (2 px)", !hasNear(2, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Mold;
        }));
    } else if (m == Material::YeastSpore) {
        info.targetSpecies = SpeciesId::Yeast;
        addCrit("Temp (2..46 C)", p->temperature >= 2.0f && p->temperature <= 46.0f);
        addCrit("Near Soil/Rot", hasNear(2, [](const Particle& q) { return q.material == Material::Soil || q.material == Material::Rot; }));
        int eth = 0;
        for (int dy = -5; dy <= 5; ++dy)
            for (int dx = -5; dx <= 5; ++dx)
                if (dx * dx + dy * dy <= 25 && planetoid_.grid.inBounds(x + dx, y + dy))
                    if (const auto* q = particles_.get(planetoid_.grid.at(x + dx, y + dy)); q && q->material == Material::Ethanol) ++eth;
        addCrit("Low Ethanol (<=6)", eth <= 6);
    } else if (m == Material::MethanSpore) {
        info.targetSpecies = SpeciesId::Methanogen;
        addCrit("Temp (-75..50 C)", p->temperature >= -75.0f && p->temperature <= 50.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Near CO2 or H2", hasNear(12, [](const Particle& q) { return q.material == Material::CO2 || q.material == Material::Hydrogen; }));
    } else if (m == Material::ThermoSpore) {
        info.targetSpecies = SpeciesId::Thermophile;
        addCrit("Temp (25..220 C)", p->temperature >= 25.0f && p->temperature <= 220.0f);
        addCrit("Near Sulfur", hasNear(4, [](const Particle& q) { return q.material == Material::Sulfur; }));
        addCrit("Near O2 or H2", hasNear(12, [](const Particle& q) { return q.material == Material::Oxygen || q.material == Material::Hydrogen; }));
    } else if (m == Material::SerpSpore) {
        info.targetSpecies = SpeciesId::Serpentinizer;
        addCrit("Temp (2..145 C)", p->temperature >= 2.0f && p->temperature <= 145.0f);
        addCrit("Near Basalt/Olivine", hasNear(2, [](const Particle& q) { return q.material == Material::Basalt || q.material == Material::Olivine; }));
        addCrit("Near Water/Brine", hasNear(8, [](const Particle& q) { return q.material == Material::Water || q.material == Material::Brine; }));
    } else if (m == Material::CarbSpore) {
        info.targetSpecies = SpeciesId::Carbonate;
        addCrit("Temp (10..180 C)", p->temperature >= 10.0f && p->temperature <= 180.0f);
        addCrit("Near Basalt/Olivine", hasNear(2, [](const Particle& q) { return q.material == Material::Basalt || q.material == Material::Olivine; }));
        addCrit("Near CO2", hasNear(12, [](const Particle& q) { return q.material == Material::CO2; }));
    } else if (m == Material::CryoSpore) {
        info.targetSpecies = SpeciesId::CryoLichen;
        addCrit("Temp (-140..120 C)", p->temperature >= -140.0f && p->temperature <= 120.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Near N2 or NH3", hasNear(12, [](const Particle& q) { return q.material == Material::Nitrogen || q.material == Material::Ammonia; }));
    } else if (m == Material::BurrowerEgg) {
        info.targetSpecies = SpeciesId::Burrower;
        addCrit("Temp (-25..70 C)", p->temperature >= -25.0f && p->temperature <= 70.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
    } else if (m == Material::VineSeed) {
        info.targetSpecies = SpeciesId::DeepVine;
        addCrit("Temp (-70..90 C)", p->temperature >= -70.0f && p->temperature <= 90.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Any atmosphere", hasNear(14, [](const Particle& q) { return isFreeGas(q); }));
    } else if (m == Material::CoreSpore) {
        info.targetSpecies = SpeciesId::CoreEater;
        addCrit("Temp (-40..420 C)", p->temperature >= -40.0f && p->temperature <= 420.0f);
        addCrit("Near Metal/Rock", hasNear(2, [](const Particle& q) { return isCoreMetal(q.material) || isTreeGround(q.material); }));
    } else if (m == Material::BlackDaisySeed || m == Material::WhiteDaisySeed ||
               m == Material::RedFlowerSeed || m == Material::OrangeFlowerSeed ||
               m == Material::YellowFlowerSeed || m == Material::GreenFlowerSeed ||
               m == Material::BlueFlowerSeed || m == Material::PurpleFlowerSeed) {
        if (m == Material::BlackDaisySeed)        { info.targetSpecies = SpeciesId::BlackDaisy;   addCrit("Temp (-30..80 C)", p->temperature >= -30.0f && p->temperature <= 80.0f); }
        else if (m == Material::WhiteDaisySeed)   { info.targetSpecies = SpeciesId::WhiteDaisy;   addCrit("Temp (-30..80 C)", p->temperature >= -30.0f && p->temperature <= 80.0f); }
        else if (m == Material::RedFlowerSeed)    { info.targetSpecies = SpeciesId::RedFlower;    addCrit("Temp (-20..65 C)", p->temperature >= -20.0f && p->temperature <= 65.0f); }
        else if (m == Material::OrangeFlowerSeed) { info.targetSpecies = SpeciesId::OrangeFlower; addCrit("Temp (-15..55 C)", p->temperature >= -15.0f && p->temperature <= 55.0f); }
        else if (m == Material::YellowFlowerSeed) { info.targetSpecies = SpeciesId::YellowFlower; addCrit("Temp (10..120 C)", p->temperature >= 10.0f && p->temperature <= 120.0f); }
        else if (m == Material::GreenFlowerSeed)  { info.targetSpecies = SpeciesId::GreenFlower;  addCrit("Temp (-20..65 C)", p->temperature >= -20.0f && p->temperature <= 65.0f); }
        else if (m == Material::BlueFlowerSeed)   { info.targetSpecies = SpeciesId::BlueFlower;   addCrit("Temp (-20..50 C)", p->temperature >= -20.0f && p->temperature <= 50.0f); }
        else                                      { info.targetSpecies = SpeciesId::PurpleFlower; addCrit("Temp (-110..25 C)", p->temperature >= -110.0f && p->temperature <= 25.0f); }
        if (m == Material::PurpleFlowerSeed) {
            addCrit("Near Ground/Ice/NH3", hasNear(2, [](const Particle& q) {
                return isTreeGround(q.material) || q.material == Material::Ice || q.material == Material::SolidAmmonia;
            }));
            addCrit("Atmo or Ammonia", hasNear(12, [](const Particle& q) {
                return isFreeGas(q) || q.material == Material::LiquidAmmonia || q.material == Material::SolidAmmonia;
            }));
        } else if (m == Material::YellowFlowerSeed) {
            addCrit("Near Ground/Sulfur", hasNear(2, [](const Particle& q) { return isTreeGround(q.material) || q.material == Material::Sulfur; }));
            addCrit("Any atmosphere", hasNear(12, [](const Particle& q) { return isFreeGas(q); }));
        } else if (m == Material::OrangeFlowerSeed) {
            addCrit("Near Methane (18 px)", hasNear(18, [](const Particle& q) {
                return q.lifeId == 0 && q.membraneId == 0 && q.material == Material::Methane;
            }));
            addCrit("Any atmosphere", hasNear(12, [](const Particle& q) { return isFreeGas(q); }));
        } else {
            addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
            addCrit("Any atmosphere", hasNear(12, [](const Particle& q) { return isFreeGas(q); }));
        }
        addCrit("No Flower (4 px)", !hasNear(4, [](const Particle& q) {
            const auto sp = static_cast<SpeciesId>(q.lifeSpecies);
            return q.lifeId != 0 && (sp == SpeciesId::BlackDaisy || sp == SpeciesId::WhiteDaisy || isRainbowFlower(sp));
        }));
    } else if (m == Material::PodSeed) {
        info.targetSpecies = SpeciesId::PitcherPod;
        addCrit("Temp (-15..60 C)", p->temperature >= -15.0f && p->temperature <= 60.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Any atmosphere", hasNear(12, [](const Particle& q) { return isFreeGas(q); }));
        addCrit("No PitcherPod (5 px)", !hasNear(5, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::PitcherPod;
        }));
    } else if (m == Material::FleshSeed) {
        info.targetSpecies = SpeciesId::Fleshflower;
        addCrit("Temp (-10..52 C)", p->temperature >= -10.0f && p->temperature <= 52.0f);
        addCrit("Near Soil/Rock", hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }));
        addCrit("Atmo (O2)", hasNear(12, [](const Particle& q) { return q.material == Material::Oxygen; }));
        addCrit("No Fleshflower (7 px)", !hasNear(7, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Fleshflower;
        }));
    } else if (m == Material::BalloonSpore) {
        info.targetSpecies = SpeciesId::Balloon;
        bool exposed = false;
        for (int dy = -1; dy <= 1 && !exposed; ++dy) {
            for (int dx = -1; dx <= 1 && !exposed; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = x + dx, ny = y + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) { exposed = true; break; }
                if (const auto* nq = particles_.get(nh); nq && isFreeGas(*nq)) { exposed = true; break; }
            }
        }
        addCrit("Temp (-40..110 C)", p->temperature >= -40.0f && p->temperature <= 110.0f);
        addCrit("Surface Organic", exposed && hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }) &&
                                   hasNear(4, [](const Particle& q) { return q.lifeId == 0 && isBalloonOrganic(q.material); }));
        addCrit("Non-H2 atmosphere", hasNear(14, [](const Particle& q) { return isGas(q.material) && q.membraneId == 0 && q.material != Material::Hydrogen; }));
        addCrit("No Balloon (10 px)", !hasNear(10, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Balloon;
        }));
    } else if (m == Material::PlastSpore) {
        info.targetSpecies = SpeciesId::Plastivore;
        addCrit("Temp (-30..75 C)", p->temperature >= -30.0f && p->temperature <= 75.0f);
        addCrit("Near Plastic/Soap (4 px)", hasNear(4, [](const Particle& q) {
            return q.lifeId == 0 && q.membraneId == 0 && (q.material == Material::Plastic || q.material == Material::Soap);
        }));
        addCrit("No Plastivore (3 px)", !hasNear(3, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Plastivore;
        }));
    }

    info.allMet = (info.criterionCount > 0);
    for (std::uint8_t i = 0; i < info.criterionCount; ++i) {
        if (!info.criteria[i].met) { info.allMet = false; break; }
    }
    return info;
}

std::uint64_t Simulation::exclusiveBodyAt(int x, int y) const {
    const auto& grids = planetoid_.field.grids;
    std::uint64_t match = 0;
    for (const auto& g : grids) {
        if (g.body == 0) continue;
        const float dx = float(x) - float(g.center.x);
        const float dy = float(y) - float(g.center.y);
        const float r = g.inner();
        if (dx * dx + dy * dy <= r * r) {
            if (match != 0) return 0; // Ambiguous overlap
            match = g.body;
        }
    }
    return match;
}

void Simulation::recordBodyLifeHistory() {
    const auto& grids = planetoid_.field.grids;
    if (grids.empty()) return;
    if (organisms_.empty() && animals_.empty() && bodyLifeHistory_.empty()) return;

    // Count organisms exclusively inside each body's first gravity radius (g.inner())
    // and NOT inside any other body's first gravity radius.
    std::vector<BodyLifeSample> perGrid(grids.size());
    for (auto& s : perGrid) s.tick = tickCount_;

    for (const auto& org : organisms_) {
        if (!org.alive || org.body.empty()) continue;
        const auto* rp = particles_.get(org.body[0]);
        if (!rp) continue;
        const float ox = float(rp->x()) + 0.5f;
        const float oy = float(rp->y()) + 0.5f;
        int matchIdx = -1;
        for (std::size_t gi = 0; gi < grids.size(); ++gi) {
            const float dx = ox - float(grids[gi].center.x);
            const float dy = oy - float(grids[gi].center.y);
            const float rIn = grids[gi].inner();
            if (dx * dx + dy * dy <= rIn * rIn) {
                if (matchIdx < 0) {
                    matchIdx = int(gi);
                } else {
                    matchIdx = -2; // Inside >1 body's first gravity radius -> exclude!
                    break;
                }
            }
        }
        if (matchIdx >= 0) {
            const auto spIdx = static_cast<std::size_t>(org.species);
            if (spIdx < perGrid[matchIdx].counts.size() && perGrid[matchIdx].counts[spIdx] < 65535U) {
                ++perGrid[matchIdx].counts[spIdx];
            }
        }
    }
    for (const auto& a : animals_) {
        if (!a.alive) continue;
        float ax = 0.0f, ay = 0.0f;
        animalWorldPos(a, ax, ay);
        int matchIdx = -1;
        for (std::size_t gi = 0; gi < grids.size(); ++gi) {
            const float dx = ax - float(grids[gi].center.x);
            const float dy = ay - float(grids[gi].center.y);
            const float rIn = grids[gi].inner();
            if (dx * dx + dy * dy <= rIn * rIn) {
                if (matchIdx < 0) matchIdx = int(gi);
                else { matchIdx = -2; break; }
            }
        }
        if (matchIdx >= 0) {
            const auto spIdx = static_cast<std::size_t>(a.species);
            if (spIdx < perGrid[matchIdx].counts.size() && perGrid[matchIdx].counts[spIdx] < 65535U) {
                ++perGrid[matchIdx].counts[spIdx];
            }
        }
    }

    for (std::size_t gi = 0; gi < grids.size(); ++gi) {
        const std::uint64_t bid = grids[gi].body;
        if (bid == 0ULL) continue;
        bool anyAlive = false;
        for (auto c : perGrid[gi].counts) if (c > 0) { anyAlive = true; break; }
        auto it = bodyLifeHistory_.find(bid);
        if (!anyAlive && it == bodyLifeHistory_.end()) continue;
        auto& vec = (it != bodyLifeHistory_.end()) ? it->second : bodyLifeHistory_[bid];
        if (vec.size() >= 1200) {
            // Decimate 2x so long multi-hour runs retain full history cleanly
            std::size_t w = 0;
            for (std::size_t r = 0; r < vec.size(); r += 2) vec[w++] = vec[r];
            vec.resize(w);
        }
        vec.push_back(perGrid[gi]);
    }

    // Check active migrations (both germinated and pending ungerminated) for extinction or lost seeds!
    for (auto& ev : migrations_) {
        if (ev.extinct()) continue;
        int toIdx = -1;
        for (std::size_t gi = 0; gi < grids.size(); ++gi) {
            if (grids[gi].body == ev.toBody) { toIdx = int(gi); break; }
        }
        if (toIdx < 0) {
            // Destination body was destroyed or merged into another body!
            ev.extinctTick = tickCount_;
            ev.lastDeathTick = tickCount_;
            ev.lastDeathCause = "World lost";
            continue;
        }
        if (!ev.germinated()) {
            // Expire pending (dashed) arrival if no live seed for (fromBody, toBody, species) remains.
            if (tickCount_ > ev.arriveTick + 90ULL) {
                bool stillHasSeed = false;
                for (const auto& [sh, info] : seedOrigins_) {
                    if (info.originBody != ev.fromBody || info.arrivedBody != ev.toBody) continue;
                    const auto* sp = particles_.get(sh);
                    if (sp && sp->alive && sp->lifeId == 0 && seedTargetSpecies(sp->material) == ev.species) {
                        stillHasSeed = true;
                        break;
                    }
                }
                if (!stillHasSeed) {
                    ev.extinctTick = tickCount_;
                    ev.lastDeathTick = tickCount_;
                    ev.lastDeathCause = "Seed lost";
                }
            }
            continue;
        }
        const auto spIdx = static_cast<std::size_t>(ev.species);
        if (spIdx < perGrid[toIdx].counts.size() && perGrid[toIdx].counts[spIdx] > 0) continue;
        // Zero living organisms on toBody — check if any dormant seeds/spores of this species remain on toBody!
        const Material sm = speciesSpec(ev.species).seedMaterial;
        bool hasSpore = false;
        if (sm != Material{}) {
            const float cx = float(grids[toIdx].center.x), cy = float(grids[toIdx].center.y);
            const float rIn2 = grids[toIdx].inner() * grids[toIdx].inner();
            for (const auto& p : particles_.slots()) {
                if (!p.alive || p.material != sm || p.lifeId != 0) continue;
                const float dx = float(p.x()) + 0.5f - cx, dy = float(p.y()) + 0.5f - cy;
                if (dx * dx + dy * dy <= rIn2 && exclusiveBodyAt(p.x(), p.y()) == ev.toBody) {
                    hasSpore = true;
                    break;
                }
            }
        }
        if (!hasSpore) {
            ev.extinctTick = tickCount_;
            const std::uint64_t key = (ev.toBody << 8) | static_cast<std::uint64_t>(ev.species);
            if (auto dit = lastDeaths_.find(key); dit != lastDeaths_.end()) {
                ev.lastDeathTick = dit->second.tick;
                ev.lastDeathCause = dit->second.cause;
            } else {
                ev.lastDeathTick = tickCount_;
                ev.lastDeathCause = "Unknown";
            }
        }
    }
}

void Simulation::addLocalBioHeat(int cx, int cy, int radius, float deltaC, float minCap, float maxCap) {
    if (deltaC == 0.0f) return;
    const int r2 = radius * radius;
    bool changed = false;
    for (int dy = -radius; dy <= radius; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
            if (dx * dx + dy * dy > r2) continue;
            const int nx = cx + dx, ny = cy + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q) continue;
            const float nextT = (deltaC > 0.0f)
                ? std::min(maxCap, std::max(q->temperature, q->temperature + deltaC))
                : std::max(minCap, std::min(q->temperature, q->temperature + deltaC));
            if (nextT != q->temperature) {
                q->temperature = std::clamp(nextT, MinTemperature, MaxTemperature);
                changed = true;
            }
        }
    }
    if (changed) {
        thermalActive_ = true;
        ++thermalRevision_;
    }
}

void Simulation::killOrganism(Organism& org, bool stressDeath, const char* cause) {
    if (!org.alive) return;
    // Record last death tick & cause for this (body, species) so Migration View can report extinction cause!
    {
        std::uint64_t deathBody = org.originBody;
        if (!org.body.empty()) {
            if (const auto* rp = particles_.get(org.body[0])) {
                const std::uint64_t eb = exclusiveBodyAt(rp->x(), rp->y());
                if (eb != 0) deathBody = eb;
            }
        }
        if (deathBody != 0) {
            const std::uint64_t key = (deathBody << 8) | static_cast<std::uint64_t>(org.species);
            const char* cStr = cause ? cause : (stressDeath ? "Environmental stress" : "Old age");
            lastDeaths_[key] = {tickCount_, cStr};
        }
    }
    if (org.species == SpeciesId::Balloon) {
        org.colorVariant = 0; // Final lethal pop
        org.balloonPopCooldown = 0;
        popBalloonLayer(org);
        return;
    }
    org.alive = false;
    const auto spec = speciesSpec(org.species);
    const bool isMold = (org.species == SpeciesId::Mold);
    const bool isMicrobe = isPanspermiaMicrobe(org.species);
    const bool isYeast = (org.species == SpeciesId::Yeast);
    const bool isBurrower = (org.species == SpeciesId::Burrower);
    for (ParticleHandle h : org.body) {
        auto* p = particles_.get(h);
        if (!p || p->lifeId != org.id) continue;
        p->lifeId = 0;
        p->lifeSpecies = 0;
        if (org.species == SpeciesId::Plastivore && stressDeath && cause && std::strcmp(cause, "Starvation") == 0 &&
            (rng_() % 3U) == 0U) {
            // ~33% chance on starvation: go dormant in place as a PlastSpore for future Plastic/Soap cleanup!
            const int px = p->x(), py = p->y();
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            p->material = Material::PlastSpore;
            p->mass = defaultParticleMass(Material::PlastSpore);
            p->aux0 = p->aux1 = 0;
            p->pendingReaction = RxNone;
            p->countdown = -1;
            p->vx = p->vy = 0.0f;
            p->blockedTicks = 0;
            planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::PlastSpore);
            const std::uint64_t fromB = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(px, py);
            if (fromB != 0) seedOrigins_[h] = {fromB, tickCount_, 0, 0};
            planetoid_.grid.disturb(px, py, p->owner);
            continue;
        }
        if (isMicrobe) {
            const int px = p->x(), py = p->y();
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            if (stressDeath && spec.seedMaterial != Material{} && (rng_() % 4U) == 0U) {
                // 25% chance under stress: convert into hardy panspermia spore + upward escape pressure burst!
                p->material = spec.seedMaterial;
                p->mass = defaultParticleMass(spec.seedMaterial);
                p->aux0 = p->aux1 = 0;
                p->pendingReaction = RxNone;
                p->countdown = -1;
                planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, spec.seedMaterial);
                const std::uint64_t fromB = (org.originBody != 0) ? org.originBody : exclusiveBodyAt(px, py);
                if (fromB != 0) seedOrigins_[h] = {fromB, tickCount_, 0, 0};
                float ux = 0.0f, uy = -1.0f;
                const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
                if (g.strength > 0.0f) {
                    const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                    ux = -g.x / gm;
                    uy = -g.y / gm;
                }
                const float tx = -uy, ty = ux;
                const float spread = float(int(rng_() % 101U) - 50) * 0.01f;
                float vx = ux + tx * spread, vy = uy + ty * spread;
                const float vm = std::max(1e-4f, std::hypot(vx, vy));
                vx /= vm; vy /= vm;
                p->vx = std::clamp(vx * 3.0f, -3.2f, 3.2f);
                p->vy = std::clamp(vy * 3.0f, -3.2f, 3.2f);
                p->blockedTicks = 0;
                pressure_.addPressure(px, py, 8.0f);
                pressure_.addVelocity(px, py, vx * 6.0f, vy * 6.0f);
            } else {
                // Normal microbe death: turns straight into Rot (Yeast: 1-3 px capped at 3 based on anaerobic count).
                p->material = Material::Rot;
                p->mass = defaultParticleMass(Material::Rot);
                p->aux0 = p->aux1 = 0;
                p->pendingReaction = RxNone;
                p->countdown = -1;
                planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Rot);
                int extraRot = isYeast ? std::clamp(org.anaerobicCount / 4, 0, 2) : 0;
                constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                for (Cell d : dirs) {
                    if (extraRot <= 0) break;
                    const int nx = px + d.x, ny = py + d.y;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const ParticleHandle nh = planetoid_.grid.at(nx, ny)) {
                        const auto* q = particles_.get(nh);
                        if (!q || !isFreeGas(*q)) continue;
                        displaceFreeGasAt(nx, ny, Material::Rot);
                        if (planetoid_.grid.at(nx, ny)) continue;
                    }
                    if (spawn(Material::Rot, nx, ny)) --extraRot;
                }
            }
        } else if (isBurrower) {
            p->material = Material::Rot;
            p->mass = defaultParticleMass(Material::Rot);
            p->aux0 = p->aux1 = 0;
            planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Rot);
        } else if (isMold) {
            p->aux1 = 0;
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            // Mold death: pixels converted to Fungus during soil-eating turn directly into Rot;
            // remaining host rock/soil pixels revert 90% to host material, 10% to Rot.
            if (p->material == Material::Fungus || (rng_() % 10U) == 0U) {
                p->material = Material::Rot;
                p->mass = defaultParticleMass(Material::Rot);
                planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Rot);
            }
        } else if (org.species == SpeciesId::Fleshflower && p->material == Material::FlowerPetal) {
            // Fleshflower bloom dies directly into Meat (while its Leaf stem stays Leaf)!
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            p->material = Material::Meat;
            p->mass = defaultParticleMass(Material::Meat);
            p->aux0 = p->aux1 = 0;
            planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Meat);
            triggerReaction(h, RxLeafRot, 2400 + int(rng_() % 2401U));
        } else if (p->material == Material::Leaf || p->material == Material::Fungus ||
                   p->material == Material::BlackPetal || p->material == Material::WhitePetal ||
                   p->material == Material::FlowerPetal) {
            // Dead leaves and fungi immediately unfuse so they detach/fall off dead plants & mushrooms!
            if (p->solidGroup != 0) {
                detachFromSolidGroup(h, *p);
                scheduleUnfused(h, *p);
            }
            const int decay = 600 + int(rng_() % 601U);
            triggerReaction(h, RxLeafRot, decay);
        }
        planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
    }
    org.body.clear();
    org.bodyOffsets.clear();
    org.waveOffsets.clear();
    ++visualRevision_;
}

void Simulation::detachFromOrganism(ParticleHandle handle, Particle& particle) {
    const std::uint32_t lid = particle.lifeId;
    if (lid == 0) return;
    particle.lifeId = 0;
    particle.lifeSpecies = 0;
    auto* org = findOrganism(lid);
    if (!org) return;
    const auto spec = speciesSpec(org->species);
    if (spec.dieOnBodyDisruption) {
        killOrganism(*org, false, "Body disrupted");
    } else {
        std::erase(org->body, handle);
        if (org->body.empty()) org->alive = false;
    }
}

bool Simulation::consumeRootSubstrate(const Organism& org) {
    if (org.body.empty()) return false;
    const auto* rootP = particles_.get(org.body[0]);
    if (!rootP) return false;
    const int rx = rootP->x(), ry = rootP->y();

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(rx) + 0.5f, float(ry) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    const int upX = int(std::lround(ux)), upY = int(std::lround(uy));
    const int downX = -upX, downY = -upY;
    const bool grassOnlySoil = (org.species == SpeciesId::Grass);
    const bool balloonOrganic = (org.species == SpeciesId::Balloon);

    // Count ground neighbors directly supporting the root so we never uproot ourselves.
    int rootGroundCount = 0;
    for (int dy = -1; dy <= 1; ++dy) {
        for (int dx = -1; dx <= 1; ++dx) {
            if (dx == 0 && dy == 0) continue;
            const int nx = rx + dx, ny = ry + dy;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
            if (!q || q->lifeId != 0) continue;
            if (grassOnlySoil ? isGrassRootGround(q->material) : isTreeGround(q->material))
                ++rootGroundCount;
        }
    }

    auto isSurfaceExposed = [&](int wx, int wy) {
        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
        for (Cell d : dirs) {
            const int nx = wx + d.x, ny = wy + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) return true;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) return true;
            const auto* q = particles_.get(nh);
            if (!q || isFreeGas(*q) || q->material == Material::Water || q->material == Material::Brine) return true;
        }
        return false;
    };

    std::vector<Cell> tier0, tier1, tier2, tier3;
    for (int dy = -7; dy <= 7; ++dy) {
        for (int dx = -7; dx <= 7; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 == 0 || d2 > 49) continue;
            // Never hollow out the cell directly underneath our own root!
            if (dx == downX && dy == downY) continue;
            const bool adjRoot = (std::abs(dx) <= 1 && std::abs(dy) <= 1);
            if (adjRoot && rootGroundCount <= 2) continue;

            const int wx = rx + dx, wy = ry + dy;
            if (!planetoid_.grid.inBounds(wx, wy)) continue;
            const auto* q = particles_.get(planetoid_.grid.at(wx, wy));
            if (!q || q->lifeId != 0 || q->solidGroup != 0) continue;
            if (balloonOrganic) {
                if (!isBalloonOrganic(q->material)) continue;
            } else if (!isTreeGround(q->material)) {
                continue;
            }
            const bool isSoil = (q->material == Material::Soil || q->material == Material::Rot);
            if (grassOnlySoil && !isGrassRootGround(q->material)) continue;

            // Never consume a ground pixel touching ANY living organism above/beside it
            // so dense forests don't undermine neighboring trunks!
            bool supportsLife = false;
            for (int sy = -1; sy <= 1 && !supportsLife; ++sy) {
                for (int sx = -1; sx <= 1 && !supportsLife; ++sx) {
                    if (sx == 0 && sy == 0) continue;
                    const int ax = wx + sx, ay = wy + sy;
                    if (!planetoid_.grid.inBounds(ax, ay)) continue;
                    if (const auto* np = particles_.get(planetoid_.grid.at(ax, ay)); np && np->lifeId != 0)
                        supportsLife = true;
                }
            }
            if (supportsLife) continue;

            const bool surface = isSurfaceExposed(wx, wy);
            const float inward = -(float(dx) * ux + float(dy) * uy);
            if (surface && !adjRoot && isSoil) tier0.push_back({wx, wy});
            else if (surface) tier1.push_back({wx, wy});
            else if (!adjRoot && inward <= 2.5f) tier2.push_back({wx, wy});
            else tier3.push_back({wx, wy});
        }
    }

    const auto* pool = !tier0.empty() ? &tier0 : !tier1.empty() ? &tier1 : !tier2.empty() ? &tier2 : !tier3.empty() ? &tier3 : nullptr;
    if (!pool) return false;
    const Cell pick = (*pool)[rng_() % pool->size()];
    return eraseAt(pick.x, pick.y);
}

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
        if (consumeSubstrate) {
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
            if (consumeSubstrate) {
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
            if (consumeSubstrate) {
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
                if (consumeSubstrate) {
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

bool Simulation::spawnOrganism(SpeciesId species, int x, int y, bool fullGrown) {
    if (isAnimalSpecies(species)) return spawnAnimal(species, x, y, fullGrown);
    const auto spec = speciesSpec(species);
    if (spec.id == SpeciesId::None) return false;
    if (!planetoid_.grid.inBounds(x, y)) return false;

    ParticleHandle rootH = 0;
    Particle* root = nullptr;
    if (const ParticleHandle occ = planetoid_.grid.at(x, y)) {
        auto* oq = particles_.get(occ);
        const bool okWater = (species == SpeciesId::Kelp) && oq && (oq->material == Material::Water || oq->material == Material::Brine);
        const bool okInfectGround = (species == SpeciesId::Moss || species == SpeciesId::Mold ||
            species == SpeciesId::Burrower || species == SpeciesId::CoreEater) &&
            oq && oq->lifeId == 0 && oq->solidGroup == 0 && isTreeGround(oq->material);
        if (okInfectGround) {
            rootH = occ;
            root = oq;
            if (species != SpeciesId::Mold) {
                root->material = spec.primaryMaterial;
                root->mass = defaultParticleMass(spec.primaryMaterial);
                planetoid_.grid.layer(root->owner).replace(root->local.x, root->local.y, rootH, spec.primaryMaterial);
            }
            planetoid_.grid.disturb(x, y, root->owner);
        } else {
            if (!oq || (!isFreeGas(*oq) && !okWater)) return false;
            if (okWater) {
                eraseAt(x, y);
            } else {
                displaceFreeGasAt(x, y, spec.primaryMaterial);
            }
            if (planetoid_.grid.at(x, y)) return false;
        }
    }
    if (!root) {
        Material spawnMat = spec.primaryMaterial;
        if (species == SpeciesId::Mold) {
            // Adopt adjacent rock/soil material if placed right on a surface!
            for (int dy = -1; dy <= 1 && spawnMat == spec.primaryMaterial; ++dy) {
                for (int dx = -1; dx <= 1 && spawnMat == spec.primaryMaterial; ++dx) {
                    if (dx == 0 && dy == 0) continue;
                    const int nx = x + dx, ny = y + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && isTreeGround(q->material))
                        spawnMat = q->material;
                }
            }
        }
        if (!spawn(spawnMat, x, y)) return false;
        rootH = planetoid_.grid.at(x, y);
        root = particles_.get(rootH);
        if (!root) return false;
    }

    auto planetFloraScale = [&](int px, int py) -> float {
        const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
        if (g.strength <= 0.0f || g.distance <= 75.0f) return 1.0f;
        return std::clamp(1.0f + (g.distance - 75.0f) / 150.0f, 1.0f, 1.65f);
    };
    const float floraScale = planetFloraScale(x, y);

    // Soft lateral repulsion bias: if neighboring living plants crowd one tangential side within 6 px,
    // lean away from them so adjacent plants spread into distinct silhouettes.
    auto awayLeanDir = [&]() -> int {
        float ux = 0.0f, uy = -1.0f;
        const FieldSample g = gravityAt(float(x) + 0.5f, float(y) + 0.5f);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            ux = -g.x / gm; uy = -g.y / gm;
        }
        const float tx = -uy, ty = ux;
        int posCnt = 0, negCnt = 0;
        for (int dy = -6; dy <= 6; ++dy) {
            for (int dx = -6; dx <= 6; ++dx) {
                if (dx * dx + dy * dy > 36 || (dx == 0 && dy == 0)) continue;
                const int nx = x + dx, ny = y + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->lifeId != 0) {
                    const float lat = float(dx) * tx + float(dy) * ty;
                    if (lat > 0.5f) ++posCnt;
                    else if (lat < -0.5f) ++negCnt;
                }
            }
        }
        if (posCnt > negCnt + 1) return -1;
        if (negCnt > posCnt + 1) return 1;
        return 0;
    };
    const int crowdLean = awayLeanDir();

    Organism org{};
    org.id = nextOrganismId_++;
    if (nextOrganismId_ == 0) nextOrganismId_ = 1;
    org.species = species;
    org.atmoOvershoot = static_cast<std::uint8_t>(4U + (rng_() % 8U)); // 4-11 px past atmosphere edge
    if (spec.lifespanMax > 0 && spec.lifespanMax >= spec.lifespanMin) {
        org.maxAge = spec.lifespanMin + int(rng_() % static_cast<unsigned>(spec.lifespanMax - spec.lifespanMin + 1));
    }
    if (spec.reproduces && spec.reproMaxTicks >= spec.reproMinTicks) {
        org.reproTimer = spec.reproMinTicks + int(rng_() % static_cast<unsigned>(spec.reproMaxTicks - spec.reproMinTicks + 1));
    }
    if (species == SpeciesId::Tree) {
        org.maxHeight = std::min(38, std::max(9, int(std::lround(float(9 + int(rng_() % 22U)) * floraScale))));
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(rng_() % 4U);
        org.leanDir = (crowdLean != 0) ? crowdLean : ((rng_() & 1U) ? 1 : -1);
        org.growTimer = 28 + int(rng_() % 28U);
    } else if (species == SpeciesId::Kelp) {
        org.maxHeight = 12 + int(rng_() % 53U); // 12-64 px tall
        org.trunkHeight = 0;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U); // 0=olive, 1=ocean-teal, 2=amber-kelp
        org.growTimer = 22 + int(rng_() % 22U);
        org.waveTimer = 18 + int(rng_() % 12U);
        root->aux1 = org.colorVariant;
    } else if (species == SpeciesId::Mushroom) {
        const unsigned roll = rng_() % 100U;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U);
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        root->aux0 = 0;
        if (roll < 45U) {
            org.canopyStyle = 1; // 2-4 px mini mushroom
            org.maxHeight = std::max(2, int(std::lround(float(2 + int(rng_() % 3U)) * floraScale)));
            org.growTimer = 32 + int(rng_() % 30U);
        } else if (roll < 88U) {
            org.canopyStyle = 2; // 6-12 px large toadstool
            org.maxHeight = std::max(6, int(std::lround(float(6 + int(rng_() % 7U)) * floraScale)));
            org.growTimer = 26 + int(rng_() % 26U);
        } else {
            org.canopyStyle = 3; // Rare 20-30 px huge mushroom!
            org.maxHeight = std::min(42, int(std::lround(float(20 + int(rng_() % 11U)) * floraScale)));
            org.growTimer = 20 + int(rng_() % 20U);
        }
        root->aux1 = org.colorVariant;
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.65f);
    } else if (species == SpeciesId::Moss) {
        org.maxHeight = 12 + int(rng_() % 17U); // 12-28 px varied subsurface root-curtain
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U); // 0=emerald, 1=sphagnum, 2=russet-peat
        org.growTimer = 40 + int(rng_() % 40U);
        root->aux1 = org.colorVariant;
    } else if (species == SpeciesId::Mold) {
        org.maxHeight = 4 + int(rng_() % 5U); // 4-8 px semicircular colony radius/depth
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 6U); // 6 fun moldy colors!
        org.growTimer = 30 + int(rng_() % 30U);
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.65f);
        root->aux1 = org.colorVariant;
    } else if (species == SpeciesId::Yeast || species == SpeciesId::Methanogen ||
               species == SpeciesId::Thermophile || species == SpeciesId::Serpentinizer ||
               species == SpeciesId::Carbonate || species == SpeciesId::CryoLichen ||
               species == SpeciesId::Plastivore ||
               species == SpeciesId::CoreEater) {
        org.maxHeight = 1;
        org.mature = true;
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.52f);
        org.sugarFuel = (species == SpeciesId::Yeast) ? 2 : 0;
        org.anaerobicCount = 0;
        org.moving = false;
        org.moveStateTimer = spec.moveRestMin + int(rng_() % static_cast<unsigned>(std::max(1, spec.moveRestMax - spec.moveRestMin + 1)));
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::BlackDaisy || species == SpeciesId::WhiteDaisy ||
               isRainbowFlower(species) || species == SpeciesId::PitcherPod ||
               species == SpeciesId::Fleshflower) {
        org.maxHeight = (species == SpeciesId::PitcherPod || species == SpeciesId::Fleshflower) ? (5 + int(rng_() % 3U)) : (4 + int(rng_() % 4U));
        org.trunkHeight = 0;
        org.canopyStyle = (species == SpeciesId::Fleshflower) ? 0
                        : ((species == SpeciesId::PitcherPod) ? 2 : static_cast<std::uint8_t>(rng_() % 3U)); // Cup/pitcher shape!
        org.colorVariant = isRainbowFlower(species) ? static_cast<std::uint8_t>(rainbowFlowerColorIndex(species))
                                                    : ((species == SpeciesId::Fleshflower) ? 7
                                                       : ((species == SpeciesId::PitcherPod) ? 6 : static_cast<std::uint8_t>(rng_() % 4U)));
        org.leanDir = (crowdLean != 0) ? crowdLean
                    : ((species == SpeciesId::Fleshflower) ? ((rng_() & 1U) ? 1 : -1)
                                                           : ((rng_() % 3U == 0U) ? 0 : ((rng_() & 1U) ? 1 : -1)));
        org.growTimer = 16 + int(rng_() % 16U);
        if (species == SpeciesId::Fleshflower) {
            org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.72f);
            org.excreteTimer = 220 + int(rng_() % 180U);
        } else if (isRainbowFlower(species)) {
            org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.65f);
        } else {
            org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.70f);
            org.photonEnergyBank = 0.25f;
        }
    } else if (species == SpeciesId::Burrower) {
        org.maxHeight = 4 + int(rng_() % 3U); // Grows 2 -> 4-6 px long as it tunnels!
        org.mature = true;
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.52f);
        org.sugarFuel = 0;
        org.moving = true;
        org.moveStepCooldown = 6;
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::DeepVine) {
        org.maxHeight = 35 + int(rng_() % 31U); // 35-65 px deep geothermal taproot
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(3U + (rng_() % 5U)); // 3-7 px surface vine spread
        org.growTimer = 24 + int(rng_() % 22U);
    } else {
        org.maxHeight = 3 + int(rng_() % 4U); // 3-6 px tall
        org.growTimer = 45 + int(rng_() % 55U);
    }
    if (species == SpeciesId::Grass || species == SpeciesId::Tree || species == SpeciesId::Moss) {
        org.photosynth = photosynthesisEnabled(species);
        if (org.photosynth) {
            org.hungerTimer = 3000;
            org.photonEnergyBank = 0.25f;
            org.excreteTimer = 70 + int(rng_() % 60U);
            org.excreteCredits = 0;
        }
    }
    org.alive = true;
    for (std::uint8_t i = 0; i < spec.requirementCount; ++i) {
        org.reqTimers[i] = spec.requirements[i].maxTicks;
        org.reqMet[i] = true;
    }
    root->lifeId = org.id;
    root->lifeSpecies = static_cast<std::uint8_t>(species);
    root->pendingReaction = RxNone;
    root->countdown = -1;
    org.body.push_back(rootH);
    org.bodyOffsets.push_back({0, 0});
    org.waveOffsets.push_back(0);
    if (species == SpeciesId::Balloon) {
        org.maxHeight = 14 + int(rng_() % 19U); // 14-32 px tether string length!
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 4U); // 0=Red, 1=Blue, 2=Green, 3=Yellow
        org.balloonTethered = true;
        org.balloonBulbBuilt = false;
        org.balloonBodyExpected = 0;
        org.balloonWander = float(rng_() % 360U) * (3.14159265f / 180.0f);
        org.growTimer = 16 + int(rng_() % 16U);
        org.originBody = exclusiveBodyAt(x, y);
        root->aux0 = 0;
        root->aux1 = org.colorVariant;
        org.balloonString.push_back(rootH);
    }

    if (fullGrown) {
        int guard = 0;
        while (!org.mature && ++guard < 160) {
            if (!growOrganismStep(org, false)) break;
        }
        org.mature = true;
    }
    organisms_.push_back(std::move(org));
    ++visualRevision_;
    return true;
}

bool Simulation::sproutFromSeed(ParticleHandle seedHandle, SpeciesId species) {
    auto* p = particles_.get(seedHandle);
    if (!p || p->lifeId != 0) return false;
    const auto spec = speciesSpec(species);
    if (spec.id == SpeciesId::None) return false;

    const int px = p->x(), py = p->y();
    SeedOriginInfo originInfo{};
    if (auto it = seedOrigins_.find(seedHandle); it != seedOrigins_.end()) {
        originInfo = it->second;
        seedOrigins_.erase(it);
    }
    const std::uint64_t fromBody = originInfo.originBody;
    const std::uint64_t toBody = exclusiveBodyAt(px, py);
    // Stamp germination on any linked Mutation / Abiogenesis / PlayerDispensed evolution star!
    if (originInfo.evolutionEventIdx >= 0 &&
        originInfo.evolutionEventIdx < int(evolutionEvents_.size())) {
        auto& ev = evolutionEvents_[originInfo.evolutionEventIdx];
        if (!ev.germinated()) {
            ev.germinateTick = tickCount_;
            if (toBody != 0) {
                ev.body = toBody;
                for (const auto& g : planetoid_.field.grids) {
                    if (g.body == toBody) {
                        ev.relX = float(px) - float(g.center.x);
                        ev.relY = float(py) - float(g.center.y);
                        break;
                    }
                }
            }
        }
    }
    if (fromBody != 0 && toBody != 0 && fromBody != toBody) {
        const std::uint64_t arrTick = (originInfo.arriveTick != 0) ? originInfo.arriveTick : tickCount_;
        // Check if `species` is ALREADY alive on `toBody` first so we never double-record
        // or upgrade a stale pending arrival for an already-established species!
        bool alreadyPresent = false;
        for (const auto& existing : organisms_) {
            if (!existing.alive || existing.species != species || existing.body.empty()) continue;
            if (const auto* erp = particles_.get(existing.body[0])) {
                if (exclusiveBodyAt(erp->x(), erp->y()) == toBody) {
                    alreadyPresent = true;
                    break;
                }
            }
        }
        if (!alreadyPresent) {
            bool upgraded = false;
            for (auto& ev : migrations_) {
                if (!ev.germinated() && !ev.extinct() && ev.fromBody == fromBody && ev.toBody == toBody && ev.species == species) {
                    ev.germinateTick = tickCount_;
                    if (ev.arriveTick == 0) ev.arriveTick = arrTick;
                    upgraded = true;
                    break;
                }
            }
            if (!upgraded) {
                migrations_.push_back(MigrationEvent{fromBody, toBody, species, originInfo.releaseTick, arrTick, tickCount_, 0, 0, {}});
            }
            if (tickCount_ > 10ULL) {
                recordHistory(toBody, HistoryCategory::Life,
                              "germ:" + std::to_string(static_cast<int>(species)),
                              std::string(speciesSpec(species).name) + " arrived from " + bodyNameForId(fromBody),
                              float(px), float(py));
            }
        }
    } else if (toBody != 0 && tickCount_ > 10ULL) {
        // Check if this species is newly germinating on a body where it wasn't already present!
        bool alreadyPresent = false;
        for (const auto& existing : organisms_) {
            if (!existing.alive || existing.species != species || existing.body.empty()) continue;
            if (const auto* erp = particles_.get(existing.body[0])) {
                if (exclusiveBodyAt(erp->x(), erp->y()) == toBody) { alreadyPresent = true; break; }
            }
        }
        if (!alreadyPresent) {
            recordHistory(toBody, HistoryCategory::Life,
                          "germ:" + std::to_string(static_cast<int>(species)),
                          std::string(speciesSpec(species).name) + " germinated",
                          float(px), float(py));
        }
    }
    const FieldSample gRoot = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
    const float floraScale = (gRoot.strength > 0.0f && gRoot.distance > 75.0f)
        ? std::clamp(1.0f + (gRoot.distance - 75.0f) / 150.0f, 1.0f, 1.65f)
        : 1.0f;
    int crowdLean = 0;
    {
        float ux = 0.0f, uy = -1.0f;
        if (gRoot.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(gRoot.x, gRoot.y));
            ux = -gRoot.x / gm; uy = -gRoot.y / gm;
        }
        const float tx = -uy, ty = ux;
        int posCnt = 0, negCnt = 0;
        for (int dy = -6; dy <= 6; ++dy) {
            for (int dx = -6; dx <= 6; ++dx) {
                if (dx * dx + dy * dy > 36 || (dx == 0 && dy == 0)) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->lifeId != 0) {
                    const float lat = float(dx) * tx + float(dy) * ty;
                    if (lat > 0.5f) ++posCnt;
                    else if (lat < -0.5f) ++negCnt;
                }
            }
        }
        if (posCnt > negCnt + 1) crowdLean = -1;
        else if (negCnt > posCnt + 1) crowdLean = 1;
    }

    Organism org{};
    org.id = nextOrganismId_++;
    if (nextOrganismId_ == 0) nextOrganismId_ = 1;
    org.species = species;
    org.originBody = (toBody != 0) ? toBody : fromBody;
    org.atmoOvershoot = static_cast<std::uint8_t>(4U + (rng_() % 8U)); // 4-11 px past atmosphere edge
    if (spec.lifespanMax > 0 && spec.lifespanMax >= spec.lifespanMin) {
        org.maxAge = spec.lifespanMin + int(rng_() % static_cast<unsigned>(spec.lifespanMax - spec.lifespanMin + 1));
    }
    if (spec.reproduces && spec.reproMaxTicks >= spec.reproMinTicks) {
        org.reproTimer = spec.reproMinTicks + int(rng_() % static_cast<unsigned>(spec.reproMaxTicks - spec.reproMinTicks + 1));
    }
    p->aux0 = 0;
    p->aux1 = 0;
    Material rootMat = spec.primaryMaterial;
    if (species == SpeciesId::Tree) {
        org.maxHeight = std::min(38, std::max(9, int(std::lround(float(9 + int(rng_() % 22U)) * floraScale))));
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(rng_() % 4U);
        org.leanDir = (crowdLean != 0) ? crowdLean : ((rng_() & 1U) ? 1 : -1);
        org.growTimer = 28 + int(rng_() % 28U);
    } else if (species == SpeciesId::Kelp) {
        org.maxHeight = 12 + int(rng_() % 53U); // 12-64 px tall
        org.trunkHeight = 0;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U); // 0=olive, 1=ocean-teal, 2=amber-kelp
        org.growTimer = 22 + int(rng_() % 22U);
        org.waveTimer = 18 + int(rng_() % 12U);
        p->aux1 = org.colorVariant;
    } else if (species == SpeciesId::Mushroom) {
        const unsigned roll = rng_() % 100U;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U);
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        p->aux0 = 0;
        if (roll < 45U) {
            org.canopyStyle = 1; // 2-4 px mini mushroom
            org.maxHeight = std::max(2, int(std::lround(float(2 + int(rng_() % 3U)) * floraScale)));
            org.growTimer = 32 + int(rng_() % 30U);
        } else if (roll < 88U) {
            org.canopyStyle = 2; // 6-12 px large toadstool
            org.maxHeight = std::max(6, int(std::lround(float(6 + int(rng_() % 7U)) * floraScale)));
            org.growTimer = 26 + int(rng_() % 26U);
        } else {
            org.canopyStyle = 3; // Rare 20-30 px huge mushroom!
            org.maxHeight = std::min(42, int(std::lround(float(20 + int(rng_() % 11U)) * floraScale)));
            org.growTimer = 20 + int(rng_() % 20U);
        }
        p->aux1 = org.colorVariant;
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.65f);
    } else if (species == SpeciesId::Moss) {
        org.maxHeight = 12 + int(rng_() % 17U);
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 3U);
        org.growTimer = 40 + int(rng_() % 40U);
        p->aux1 = org.colorVariant;
    } else if (species == SpeciesId::Mold) {
        org.maxHeight = 4 + int(rng_() % 5U); // 4-8 px semicircular colony
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 6U);
        org.growTimer = 30 + int(rng_() % 30U);
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.65f);
        p->aux1 = org.colorVariant;
        // Adopt the adjacent rock/soil material so Mold starts impregnated as "Mold (<ROCK>)"!
        for (int dy = -1; dy <= 1 && rootMat == spec.primaryMaterial; ++dy) {
            for (int dx = -1; dx <= 1 && rootMat == spec.primaryMaterial; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && isTreeGround(q->material))
                    rootMat = q->material;
            }
        }
    } else if (species == SpeciesId::Yeast || species == SpeciesId::Methanogen ||
               species == SpeciesId::Thermophile || species == SpeciesId::Serpentinizer ||
               species == SpeciesId::Carbonate || species == SpeciesId::CryoLichen ||
               species == SpeciesId::Plastivore ||
               species == SpeciesId::CoreEater) {
        org.maxHeight = 1;
        org.mature = true;
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.52f);
        org.sugarFuel = (species == SpeciesId::Yeast) ? 2 : 0;
        org.anaerobicCount = 0;
        org.moving = false;
        org.moveStateTimer = spec.moveRestMin + int(rng_() % static_cast<unsigned>(std::max(1, spec.moveRestMax - spec.moveRestMin + 1)));
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::BlackDaisy || species == SpeciesId::WhiteDaisy ||
               isRainbowFlower(species) || species == SpeciesId::PitcherPod ||
               species == SpeciesId::Fleshflower) {
        org.maxHeight = (species == SpeciesId::PitcherPod || species == SpeciesId::Fleshflower) ? (5 + int(rng_() % 3U)) : (4 + int(rng_() % 4U));
        org.trunkHeight = 0;
        org.canopyStyle = (species == SpeciesId::Fleshflower) ? 0
                        : ((species == SpeciesId::PitcherPod) ? 2 : static_cast<std::uint8_t>(rng_() % 3U)); // Cup/pitcher shape!
        org.colorVariant = isRainbowFlower(species) ? static_cast<std::uint8_t>(rainbowFlowerColorIndex(species))
                                                    : ((species == SpeciesId::Fleshflower) ? 7
                                                       : ((species == SpeciesId::PitcherPod) ? 6 : static_cast<std::uint8_t>(rng_() % 4U)));
        org.leanDir = (crowdLean != 0) ? crowdLean
                    : ((species == SpeciesId::Fleshflower) ? ((rng_() & 1U) ? 1 : -1)
                                                           : ((rng_() % 3U == 0U) ? 0 : ((rng_() & 1U) ? 1 : -1)));
        org.growTimer = 16 + int(rng_() % 16U);
        if (species == SpeciesId::Fleshflower) {
            org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.72f);
            org.excreteTimer = 220 + int(rng_() % 180U);
        } else if (isRainbowFlower(species)) {
            org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.65f);
        } else {
            org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.70f);
            org.photonEnergyBank = 0.25f;
        }
    } else if (species == SpeciesId::Burrower) {
        org.maxHeight = 4 + int(rng_() % 3U); // Grows 2 -> 4-6 px long as it tunnels!
        org.mature = true;
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.52f);
        org.sugarFuel = 0;
        org.moving = true;
        org.moveStepCooldown = 6;
        org.moveDir = (rng_() & 1U) ? 1 : -1;
    } else if (species == SpeciesId::DeepVine) {
        org.maxHeight = 35 + int(rng_() % 31U); // 35-65 px deep geothermal taproot
        org.trunkHeight = 0;
        org.canopyStyle = static_cast<std::uint8_t>(3U + (rng_() % 5U)); // 3-7 px surface vine spread
        org.growTimer = 24 + int(rng_() % 22U);
    } else {
        org.maxHeight = 3 + int(rng_() % 4U); // 3-6 px tall
        org.growTimer = 45 + int(rng_() % 55U);
    }
    if (species == SpeciesId::Grass || species == SpeciesId::Tree || species == SpeciesId::Moss) {
        org.photosynth = photosynthesisEnabled(species);
        if (org.photosynth) {
            org.hungerTimer = 3000;
            org.photonEnergyBank = 0.25f;
            org.excreteTimer = 70 + int(rng_() % 60U);
            org.excreteCredits = 0;
        }
    }
    org.alive = true;
    for (std::uint8_t i = 0; i < spec.requirementCount; ++i) {
        org.reqTimers[i] = spec.requirements[i].maxTicks;
        org.reqMet[i] = true;
    }
    p->material = rootMat;
    p->mass = defaultParticleMass(rootMat);
    p->lifeId = org.id;
    p->lifeSpecies = static_cast<std::uint8_t>(species);
    p->pendingReaction = RxNone;
    p->countdown = -1;
    planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, seedHandle, rootMat);
    planetoid_.grid.disturb(px, py, p->owner);
    org.body.push_back(seedHandle);
    org.bodyOffsets.push_back({0, 0});
    org.waveOffsets.push_back(0);
    if (species == SpeciesId::Balloon) {
        org.maxHeight = 14 + int(rng_() % 19U); // 14-32 px tether string length!
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 4U); // 0=Red, 1=Blue, 2=Green, 3=Yellow
        org.balloonTethered = true;
        org.balloonBulbBuilt = false;
        org.balloonBodyExpected = 0;
        org.balloonWander = float(rng_() % 360U) * (3.14159265f / 180.0f);
        org.growTimer = 16 + int(rng_() % 16U);
        p->aux0 = 0;
        p->aux1 = org.colorVariant;
        org.balloonString.push_back(seedHandle);
    }
    organisms_.push_back(std::move(org));
    ++visualRevision_;
    return true;
}

bool Simulation::reproduceOrganismStep(Organism& org) {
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

void Simulation::waveKelpStep(Organism& org) {
    if (org.body.size() < 3) return;
    const auto* rootP = particles_.get(org.body[0]);
    if (!rootP) return;
    if (org.waveOffsets.size() < org.body.size()) org.waveOffsets.resize(org.body.size(), 0);

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(rootP->x()) + 0.5f, float(rootP->y()) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    const float tx = -uy, ty = ux;
    const int txStep = (std::abs(tx) >= std::abs(ty)) ? (tx >= 0.0f ? 1 : -1) : 0;
    const int tyStep = (txStep == 0) ? (ty >= 0.0f ? 1 : -1) : 0;

    const float phase = float(org.age) * 0.09f + float(org.id) * 1.9f;
    bool movedAny = false;
    // Collect ordered main-stalk indices (aux0 == 0) so lateral blades (aux0 == 1) always
    // sway atomically with their parent stalk segment and never detach or shear off!
    std::vector<std::size_t> stalkIdx;
    stalkIdx.reserve(org.body.size());
    for (std::size_t bi = 0; bi < org.body.size(); ++bi) {
        if (const auto* bp = particles_.get(org.body[bi]); bp && bp->lifeId == org.id && bp->aux0 == 0) {
            stalkIdx.push_back(bi);
        }
    }
    auto isSwappableWater = [&](int cx, int cy, ParticleHandle& outH) -> bool {
        if (!planetoid_.grid.inBounds(cx, cy)) return false;
        const ParticleHandle wh = planetoid_.grid.at(cx, cy);
        if (!wh) return false;
        const auto* wp = particles_.get(wh);
        if (!wp || (wp->material != Material::Water && wp->material != Material::Brine) ||
            wp->solidGroup != 0 || wp->lifeId != 0 || wp->membraneId != 0) return false;
        outH = wh;
        return true;
    };
    // Keep root (0) and lower base (1) anchored; gently sway upper stalk (+ attached blade) by +-1 px in water.
    for (std::size_t si = 2; si < stalkIdx.size(); ++si) {
        const std::size_t bi = stalkIdx[si];
        const ParticleHandle bh = org.body[bi];
        auto* p = particles_.get(bh);
        if (!p || p->lifeId != org.id) continue;
        const float w = std::sin(phase - float(si) * 0.6f);
        const int want = (w > 0.42f) ? 1 : ((w < -0.42f) ? -1 : 0);
        const int cur = org.waveOffsets[bi];
        if (want == cur) continue;
        const int step = (want > cur) ? 1 : -1;
        const int nextShift = cur + step;
        const std::size_t prevBi = stalkIdx[si - 1];
        if (std::abs(nextShift - int(org.waveOffsets[prevBi])) > 1) continue;
        if (si + 1 < stalkIdx.size() && std::abs(nextShift - int(org.waveOffsets[stalkIdx[si + 1]])) > 1) continue;

        const int dx = step * txStep;
        const int dy = step * tyStep;
        const int nx = p->x() + dx;
        const int ny = p->y() + dy;
        // Guarantee strict 8-connectivity to both prev and next stalk segments!
        if (const auto* prevP = particles_.get(org.body[prevBi])) {
            if (std::abs(nx - prevP->x()) > 1 || std::abs(ny - prevP->y()) > 1) continue;
        }
        if (si + 1 < stalkIdx.size()) {
            if (const auto* nextP = particles_.get(org.body[stalkIdx[si + 1]])) {
                if (std::abs(nx - nextP->x()) > 1 || std::abs(ny - nextP->y()) > 1) continue;
            }
        }

        // Ensure swaying never fuses into a neighboring different organism!
        auto touchesOtherOrg = [&](int cx, int cy) -> bool {
            constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
            for (Cell d : dirs) {
                const int ox = cx + d.x, oy = cy + d.y;
                if (!planetoid_.grid.inBounds(ox, oy)) continue;
                if (const auto* oq = particles_.get(planetoid_.grid.at(ox, oy));
                    oq && oq->lifeId != 0 && oq->lifeId != org.id) return true;
            }
            return false;
        };
        if (touchesOtherOrg(nx, ny)) continue;

        // Check if this stalk segment has an attached lateral blade right after it in org.body
        const bool hasBlade = (bi + 1 < org.body.size()) &&
            particles_.get(org.body[bi + 1]) &&
            particles_.get(org.body[bi + 1])->lifeId == org.id &&
            particles_.get(org.body[bi + 1])->aux0 == 1;

        if (!hasBlade) {
            ParticleHandle wh = 0;
            if (!isSwappableWater(nx, ny, wh)) continue;
            if (swapParticles(bh, wh)) {
                if (bi < org.bodyOffsets.size()) org.bodyOffsets[bi] = {p->x() - rootP->x(), p->y() - rootP->y()};
                org.waveOffsets[bi] = static_cast<std::int8_t>(nextShift);
                planetoid_.grid.disturb(p->x(), p->y(), p->owner);
                movedAny = true;
            }
        } else {
            const std::size_t bbi = bi + 1;
            const ParticleHandle bbh = org.body[bbi];
            auto* bp = particles_.get(bbh);
            if (!bp) continue;
            const int bnx = bp->x() + dx;
            const int bny = bp->y() + dy;
            if (touchesOtherOrg(bnx, bny)) continue;
            // Determine if stalk moves into blade's cell (move blade first) or blade moves into stalk's cell (move stalk first)
            const bool stalkIntoBlade = (nx == bp->x() && ny == bp->y());
            const bool bladeIntoStalk = (bnx == p->x() && bny == p->y());
            if (stalkIntoBlade) {
                ParticleHandle wh = 0;
                if (!isSwappableWater(bnx, bny, wh)) continue;
                if (swapParticles(bbh, wh) && swapParticles(bh, wh)) {
                    if (bi < org.bodyOffsets.size()) org.bodyOffsets[bi] = {p->x() - rootP->x(), p->y() - rootP->y()};
                    if (bbi < org.bodyOffsets.size()) org.bodyOffsets[bbi] = {bp->x() - rootP->x(), bp->y() - rootP->y()};
                    org.waveOffsets[bi] = static_cast<std::int8_t>(nextShift);
                    org.waveOffsets[bbi] = static_cast<std::int8_t>(nextShift);
                    planetoid_.grid.disturb(p->x(), p->y(), p->owner);
                    planetoid_.grid.disturb(bp->x(), bp->y(), bp->owner);
                    movedAny = true;
                }
            } else if (bladeIntoStalk) {
                ParticleHandle wh = 0;
                if (!isSwappableWater(nx, ny, wh)) continue;
                if (swapParticles(bh, wh) && swapParticles(bbh, wh)) {
                    if (bi < org.bodyOffsets.size()) org.bodyOffsets[bi] = {p->x() - rootP->x(), p->y() - rootP->y()};
                    if (bbi < org.bodyOffsets.size()) org.bodyOffsets[bbi] = {bp->x() - rootP->x(), bp->y() - rootP->y()};
                    org.waveOffsets[bi] = static_cast<std::int8_t>(nextShift);
                    org.waveOffsets[bbi] = static_cast<std::int8_t>(nextShift);
                    planetoid_.grid.disturb(p->x(), p->y(), p->owner);
                    planetoid_.grid.disturb(bp->x(), bp->y(), bp->owner);
                    movedAny = true;
                }
            } else {
                ParticleHandle wh1 = 0, wh2 = 0;
                if (!isSwappableWater(nx, ny, wh1) || !isSwappableWater(bnx, bny, wh2)) continue;
                if (swapParticles(bh, wh1) && swapParticles(bbh, wh2)) {
                    if (bi < org.bodyOffsets.size()) org.bodyOffsets[bi] = {p->x() - rootP->x(), p->y() - rootP->y()};
                    if (bbi < org.bodyOffsets.size()) org.bodyOffsets[bbi] = {bp->x() - rootP->x(), bp->y() - rootP->y()};
                    org.waveOffsets[bi] = static_cast<std::int8_t>(nextShift);
                    org.waveOffsets[bbi] = static_cast<std::int8_t>(nextShift);
                    planetoid_.grid.disturb(p->x(), p->y(), p->owner);
                    planetoid_.grid.disturb(bp->x(), bp->y(), bp->owner);
                    movedAny = true;
                }
            }
        }
    }
    if (movedAny) ++visualRevision_;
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

void Simulation::updateLife() {
    if ((tickCount_ & 31ULL) == 0ULL && !seedOrigins_.empty()) {
        checkSeedArrivals();
    }
    if (organisms_.empty()) return;

    const int ReqCheckStride = (organisms_.size() > 120) ? 8 : 4;
    for (std::size_t oi = 0; oi < organisms_.size(); ++oi) {
        auto& org = organisms_[oi];
        if (!org.alive) continue;
        ++org.age;
        if (org.grazedCooldown > 0) --org.grazedCooldown;
        if (org.photonEnergyBank > 0.0f) {
            org.photonEnergyBank = std::max(0.0f, org.photonEnergyBank - 0.0005f);
        }
        if (org.maxAge > 0 && org.age >= org.maxAge) {
            if (org.species == SpeciesId::Balloon && org.balloonTethered && org.balloonBulbBuilt) {
                // Tethered balloon reached maturity age: release into space for panspermia, with a flight lifespan!
                org.maxAge = org.age + 9000 + int(rng_() % 5000U);
                // Let stepBalloon snap it cleanly at the root by clearing root ground tie via a release flag:
                if (!org.balloonString.empty()) {
                    for (ParticleHandle sh : org.balloonString) {
                        if (auto* sp = particles_.get(sh); sp && sp->lifeId == org.id) {
                            sp->lifeId = 0; sp->lifeSpecies = 0; sp->aux0 = sp->aux1 = 0;
                            eraseAt(sp->x(), sp->y());
                        }
                    }
                    org.balloonString.clear();
                    std::erase_if(org.body, [&](ParticleHandle h) {
                        const auto* p = particles_.get(h);
                        return !p || p->lifeId != org.id;
                    });
                    for (ParticleHandle h : org.body) {
                        if (auto* bp = particles_.get(h); bp && bp->lifeId == org.id && bp->owner != -1) {
                            planetoid_.grid.transfer(*bp, h, -1);
                        }
                    }
                    org.balloonTethered = false;
                    org.mature = true;
                }
            } else {
                killOrganism(org, false, "Old age");
                continue;
            }
        }
        const auto spec = speciesSpec(org.species);

        // 1. Body integrity check: verify every body pixel is alive, belongs to `org`,
        //    has a valid body material (primary, secondary, or any ground for Mold), shares one fused SolidCluster,
        //    and has NOT been distorted relative to the root (e.g. by a planetary impact).
        //    For resilient ground-embedded colonies (dieOnBodyDisruption == false, e.g. Moss & Mold),
        //    prune individually damaged/detached pixels instead of killing the entire colony!
        bool disrupted = org.body.empty();
        std::uint32_t expectedGroup = 0;
        const Particle* rootP = disrupted ? nullptr : particles_.get(org.body[0]);
        if (!rootP && spec.dieOnBodyDisruption) disrupted = true;
        if (!spec.dieOnBodyDisruption) {
            // Flexible unfused organisms (Burrower & Balloon) don't use SolidCluster or rigid bodyOffsets;
            // ground-embedded colonies (Moss, Mold, DeepVine) check solidGroup & bodyOffsets.
            const bool isWorm = (org.species == SpeciesId::Burrower || org.species == SpeciesId::Balloon);
            if (!isWorm && org.body.size() >= 2 && rootP) expectedGroup = rootP->solidGroup;
            std::size_t write = 0;
            for (std::size_t bi = 0; bi < org.body.size(); ++bi) {
                const ParticleHandle h = org.body[bi];
                auto* p = particles_.get(h);
                const bool validMat = p && (org.species == SpeciesId::Mold
                    ? (isTreeGround(p->material) || p->material == Material::Fungus)
                    : (p->material == spec.primaryMaterial ||
                       (spec.secondaryMaterial != Material{} && p->material == spec.secondaryMaterial)));
                const bool intactOffset = isWorm || !rootP || bi >= org.bodyOffsets.size() ||
                    (p && p->x() - rootP->x() == org.bodyOffsets[bi].x &&
                     p->y() - rootP->y() == org.bodyOffsets[bi].y);
                const bool intactGroup = isWorm || (org.body.size() < 2) ||
                    (p && expectedGroup != 0 && p->solidGroup == expectedGroup);
                if (p && p->lifeId == org.id && validMat && intactOffset && intactGroup) {
                    org.body[write] = h;
                    if (write < org.bodyOffsets.size() && bi < org.bodyOffsets.size())
                        org.bodyOffsets[write] = org.bodyOffsets[bi];
                    if (write < org.waveOffsets.size() && bi < org.waveOffsets.size())
                        org.waveOffsets[write] = org.waveOffsets[bi];
                    ++write;
                } else if (p && p->lifeId == org.id) {
                    // Detach sheared/blasted pixel cleanly so it falls as normal rock/leaf/plastic!
                    p->lifeId = 0;
                    p->lifeSpecies = 0;
                    if (org.species == SpeciesId::Mold) p->aux1 = 0;
                    if (org.species == SpeciesId::Balloon) { p->aux0 = p->aux1 = 0; scheduleUnfused(h, *p); }
                    if (p->solidGroup != 0) {
                        detachFromSolidGroup(h, *p);
                        scheduleUnfused(h, *p);
                    }
                    planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                    ++visualRevision_;
                }
            }
            org.body.resize(write);
            if (org.bodyOffsets.size() > write) org.bodyOffsets.resize(write);
            if (org.waveOffsets.size() > write) org.waveOffsets.resize(write);
            if (org.body.empty()) disrupted = true;
            else rootP = particles_.get(org.body[0]);
        } else {
            for (std::size_t bi = 0; !disrupted && bi < org.body.size(); ++bi) {
                const ParticleHandle h = org.body[bi];
                const auto* p = particles_.get(h);
                const bool validMat = p && (org.species == SpeciesId::Mold
                    ? (isTreeGround(p->material) || p->material == Material::Fungus)
                    : (p->material == spec.primaryMaterial ||
                       (spec.secondaryMaterial != Material{} && p->material == spec.secondaryMaterial)));
                if (!p || p->lifeId != org.id || !validMat) {
                    disrupted = true;
                    break;
                }
                if (bi < org.bodyOffsets.size()) {
                    if (p->x() - rootP->x() != org.bodyOffsets[bi].x ||
                        p->y() - rootP->y() != org.bodyOffsets[bi].y) {
                        disrupted = true;
                        break;
                    }
                }
                if (org.body.size() >= 2 && org.species != SpeciesId::Kelp) {
                    if (p->solidGroup == 0) { disrupted = true; break; }
                    if (expectedGroup == 0) expectedGroup = p->solidGroup;
                    else if (p->solidGroup != expectedGroup) { disrupted = true; break; }
                } else if (org.species == SpeciesId::Kelp && org.body.size() >= 2) {
                    // Flexible swaying Kelp can temporarily become 8-connected (diagonal) during waveKelpStep,
                    // which causes 4-connected SolidCluster splits when grazed — allow multiple intact fused
                    // segments as long as every pixel is still fused, intact, and at its exact bodyOffset!
                    if (p->solidGroup == 0) { disrupted = true; break; }
                }
            }
        }
        if (disrupted) {
            killOrganism(org, false, "Body disrupted");
            continue;
        }

        // 2. Evaluate species requirements every ReqCheckStride ticks (staggered by org.id).
        const bool inSanctuary = !sanctuaryFields_.empty() && rootP && inActiveSanctuary(rootP->x(), rootP->y());
        if (inSanctuary) {
            if (spec.metabolism.enabled) {
                org.hungerTimer = std::max(org.hungerTimer, spec.metabolism.maxHungerTicks);
                org.hasFed = true;
            } else if (org.photosynth) {
                org.hungerTimer = std::max(org.hungerTimer, 3000);
                org.hasFed = true;
            }
        }
        bool allMet = true;
        if (((org.age + int(org.id)) % ReqCheckStride) == 0) {
            for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                const auto& req = spec.requirements[ri];
                bool met = true;
                const bool liftedBySanctuary = inSanctuary &&
                    req.kind != RequirementKind::RootContact &&
                    req.kind != RequirementKind::NearbyGround;
                if (!liftedBySanctuary) switch (req.kind) {
                    case RequirementKind::TemperatureRange: {
                        if (req.tempMode == TempCheckMode::BodyAverage) {
                            double sumT = 0.0;
                            int cnt = 0;
                            for (ParticleHandle h : org.body) {
                                if (const auto* p = particles_.get(h)) { sumT += p->temperature; ++cnt; }
                            }
                            const double avgT = cnt > 0 ? (sumT / double(cnt)) : 20.0;
                            met = (avgT >= req.minTemp && avgT <= req.maxTemp);
                        } else {
                            for (ParticleHandle h : org.body) {
                                const auto* p = particles_.get(h);
                                if (!p || p->temperature < req.minTemp || p->temperature > req.maxTemp) {
                                    met = false;
                                    break;
                                }
                            }
                        }
                        break;
                    }
                    case RequirementKind::NearbyMaterial:
                        met = hasMaterialWithinRadius(planetoid_.grid, particles_, org.body,
                                                      req.matA, req.matB, req.radius);
                        break;
                    case RequirementKind::NearbyGround:
                        met = hasGroundWithinRadius(planetoid_.grid, particles_, org.body, req.radius);
                        break;
                    case RequirementKind::RootContact: {
                        // For upright plants (Grass, Tree, Kelp, Mushroom): original root pixel (body[0])
                        // must remain in contact with ground (8-connected neighbor).
                        // For ground-embedded colonies (Moss, Mold): ANY body pixel touching non-self
                        // ground keeps the patch/colony rooted (so Moss doesn't eat its own root!).
                        met = false;
                        const bool embedded = (org.species == SpeciesId::Moss || org.species == SpeciesId::Mold || org.species == SpeciesId::DeepVine);
                        auto checkAnchor = [&](const Particle* ap) {
                            if (!ap) return;
                            const int rpx = ap->x(), rpy = ap->y();
                            for (int dy = -1; dy <= 1 && !met; ++dy) {
                                for (int dx = -1; dx <= 1 && !met; ++dx) {
                                    if (dx == 0 && dy == 0) continue;
                                    const int nx = rpx + dx, ny = rpy + dy;
                                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                    if (!q) continue;
                                    if (embedded && q->lifeId == org.id) continue;
                                    if (req.matA != Material{}) {
                                        if (q->material == req.matA || (req.matA == Material::Soil && isGrassRootGround(q->material))) met = true;
                                    } else if (isTreeGround(q->material) ||
                                               (org.species == SpeciesId::PurpleFlower && (q->material == Material::Ice || q->material == Material::SolidAmmonia)) ||
                                               (org.species == SpeciesId::YellowFlower && q->material == Material::Sulfur)) {
                                        met = true;
                                    }
                                }
                            }
                        };
                        if (embedded) {
                            for (ParticleHandle h : org.body) {
                                checkAnchor(particles_.get(h));
                                if (met) break;
                            }
                        } else {
                            checkAnchor(rootP);
                        }
                        break;
                    }
                    case RequirementKind::NotSubmerged:
                        met = hasOpenOrGasNeighbor(planetoid_.grid, particles_, org.body);
                        break;
                    case RequirementKind::NearbyAnyGas:
                        met = hasAnyGasWithinRadius(planetoid_.grid, particles_, org.body, req.radius);
                        break;
                    case RequirementKind::NearbyNonH2Gas: {
                        // Balloons in open space between worlds don't suffocate in vacuum; on a planetoid
                        // they require some gas other than pure Hydrogen (helium sinks in hydrogen!).
                        if (org.species == SpeciesId::Balloon && !org.balloonTethered) {
                            const auto* bp0 = org.body.empty() ? nullptr : particles_.get(org.body.back());
                            if (bp0 && gravityAt(float(bp0->x()) + 0.5f, float(bp0->y()) + 0.5f).strength <= 0.0f) {
                                met = true;
                                break;
                            }
                        }
                        met = false;
                        const int r2 = req.radius * req.radius;
                        const std::size_t stepIdx = std::max<std::size_t>(1, org.body.size() / 4);
                        for (std::size_t bi = 0; bi < org.body.size() && !met; bi += stepIdx) {
                            const auto* bp = particles_.get(org.body[bi]);
                            if (!bp) continue;
                            const int bpx = bp->x(), bpy = bp->y();
                            for (int dy = -req.radius; dy <= req.radius && !met; ++dy) {
                                for (int dx = -req.radius; dx <= req.radius && !met; ++dx) {
                                    if (dx * dx + dy * dy > r2) continue;
                                    const int nx = bpx + dx, ny = bpy + dy;
                                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                    if (q && isGas(q->material) && q->membraneId == 0 && q->material != Material::Hydrogen) met = true;
                                }
                            }
                        }
                        break;
                    }
                    case RequirementKind::MaxNearbyMaterial: {
                        int count = 0;
                        const int r2 = req.radius * req.radius;
                        for (ParticleHandle h : org.body) {
                            const auto* bp = particles_.get(h);
                            if (!bp) continue;
                            const int bpx = bp->x(), bpy = bp->y();
                            for (int dy = -req.radius; dy <= req.radius && count <= req.maxCount; ++dy) {
                                for (int dx = -req.radius; dx <= req.radius && count <= req.maxCount; ++dx) {
                                    if (dx * dx + dy * dy > r2) continue;
                                    const int nx = bpx + dx, ny = bpy + dy;
                                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                    if (q && q->material == req.matA) ++count;
                                }
                            }
                        }
                        met = (count <= req.maxCount);
                        break;
                    }
                    case RequirementKind::NotBuriedInNonSoil: {
                        met = false;
                        constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                        for (ParticleHandle h : org.body) {
                            const auto* bp = particles_.get(h);
                            if (!bp) continue;
                            for (Cell d : dirs) {
                                const int nx = bp->x() + d.x, ny = bp->y() + d.y;
                                if (!planetoid_.grid.inBounds(nx, ny)) { met = true; break; }
                                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                                if (!nh) { met = true; break; }
                                const auto* q = particles_.get(nh);
                                if (!q || isFreeGas(*q) || isLiquidLike(*q) ||
                                    q->material == Material::Soil || q->material == Material::Rot) {
                                    met = true;
                                    break;
                                }
                            }
                            if (met) break;
                        }
                        break;
                    }
                    case RequirementKind::None:
                        break;
                }
                org.reqMet[ri] = met;
                if (met) {
                    org.reqTimers[ri] = req.maxTicks;
                } else {
                    org.reqTimers[ri] = std::max(0, org.reqTimers[ri] - ReqCheckStride);
                    allMet = false;
                    if (org.reqTimers[ri] <= 0) {
                        killOrganism(org, true, req.label);
                        break;
                    }
                }
            }
            if (!org.alive) continue;
        } else {
            for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                if (!org.reqMet[ri]) { allMet = false; break; }
            }
        }

        // 3. Species growth behavior when all requirements are met.
        if (allMet && !org.mature) {
            if (--org.growTimer <= 0) {
                org.growTimer = (org.species == SpeciesId::Kelp || org.species == SpeciesId::BlackDaisy ||
                                 org.species == SpeciesId::WhiteDaisy || isRainbowFlower(org.species) ||
                                 org.species == SpeciesId::PitcherPod || org.species == SpeciesId::Fleshflower ||
                                 org.species == SpeciesId::Balloon)
                    ? (20 + int(rng_() % 20U))
                    : (org.species == SpeciesId::Tree || org.species == SpeciesId::Mushroom)
                    ? (20 + int(rng_() % 20U))
                    : (50 + int(rng_() % 50U));
                if (!growOrganismStep(org) && org.body.size() == 1 &&
                    (org.species == SpeciesId::Grass || org.species == SpeciesId::Tree ||
                     org.species == SpeciesId::Kelp || org.species == SpeciesId::Mushroom ||
                     org.species == SpeciesId::BlackDaisy || org.species == SpeciesId::WhiteDaisy ||
                     isRainbowFlower(org.species) || org.species == SpeciesId::PitcherPod ||
                     org.species == SpeciesId::Fleshflower || org.species == SpeciesId::Balloon)) {
                    // 0.35.2 Shallowly buried 1-px shoot slowly pushes upward through 1-3 px of loose powder!
                    const ParticleHandle rootH = org.body[0];
                    if (const auto* rp = particles_.get(rootH); rp && rp->solidGroup == 0) {
                        const int rx = rp->x(), ry = rp->y();
                        const FieldSample g = gravityAt(float(rx) + 0.5f, float(ry) + 0.5f);
                        if (g.strength > 0.01f) {
                            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                            const int ux = std::clamp(int(std::lround(-g.x / gm)), -1, 1);
                            const int uy = std::clamp(int(std::lround(-g.y / gm)), -1, 1);
                            if (ux != 0 || uy != 0) {
                                const int ax = rx + ux, ay = ry + uy;
                                if (planetoid_.grid.inBounds(ax, ay)) {
                                    const ParticleHandle ah = planetoid_.grid.at(ax, ay);
                                    const auto* aq = ah ? particles_.get(ah) : nullptr;
                                    if (aq && aq->lifeId == 0 && aq->solidGroup == 0 && aq->membraneId == 0 &&
                                        !isSolid(aq->material) && !isLiquid(aq->material) && !isGas(aq->material)) {
                                        const bool wantWater = (org.species == SpeciesId::Kelp);
                                        bool openAbove = false;
                                        for (int step = 2; step <= 4; ++step) {
                                            const int ex = rx + ux * step, ey = ry + uy * step;
                                            if (!planetoid_.grid.inBounds(ex, ey)) break;
                                            const ParticleHandle eh = planetoid_.grid.at(ex, ey);
                                            if (!eh) { if (!wantWater) openAbove = true; break; }
                                            const auto* eq = particles_.get(eh);
                                            if (!eq) break;
                                            if (wantWater && (eq->material == Material::Water || eq->material == Material::Brine)) {
                                                openAbove = true; break;
                                            }
                                            if (!wantWater && isFreeGas(*eq)) { openAbove = true; break; }
                                            if (isSolid(eq->material) || eq->solidGroup != 0) break;
                                        }
                                        if (openAbove) {
                                            // Ensure swapping rootH to (ax, ay) preserves RootContact so the shoot
                                            // never steps off valid substrate onto Ash/Rot/Sand/Seeds and uproots!
                                            auto validRootMat = [&](Material m) {
                                                if (org.species == SpeciesId::Grass) return isGrassRootGround(m);
                                                if (org.species == SpeciesId::PurpleFlower)
                                                    return isTreeGround(m) || m == Material::Ice || m == Material::SolidAmmonia;
                                                if (org.species == SpeciesId::YellowFlower)
                                                    return isTreeGround(m) || m == Material::Sulfur;
                                                return isTreeGround(m);
                                            };
                                            bool rootedAfter = validRootMat(aq->material); // aq moves to (rx, ry), adjacent to (ax, ay)
                                            for (int dy = -1; dy <= 1 && !rootedAfter; ++dy) {
                                                for (int dx = -1; dx <= 1 && !rootedAfter; ++dx) {
                                                    if (dx == 0 && dy == 0) continue;
                                                    const int nx = ax + dx, ny = ay + dy;
                                                    if ((nx == rx && ny == ry) || !planetoid_.grid.inBounds(nx, ny)) continue;
                                                    const auto* nq = particles_.get(planetoid_.grid.at(nx, ny));
                                                    if (nq && validRootMat(nq->material)) rootedAfter = true;
                                                }
                                            }
                                            if (rootedAfter) {
                                                swapParticles(rootH, ah);
                                                org.mature = false;
                                                org.trunkDone = false;
                                                planetoid_.grid.disturb(ax, ay, rp->owner);
                                                ++visualRevision_;
                                            }
                                        }
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // 3b. Mutagenic Glitter uptake (0.29.2): non-Balloon organisms have a chance to consume
        //     nearby Glitter instead of their normal diet, raising mutationChance by +10% (max 50%).
        if (org.species != SpeciesId::Balloon && ((org.age + int(org.id * 13U)) % 64) == 0 && (rng_() % 100U) < 45U) {
            tryConsumeNearbyGlitter(org, 7);
        }

        // 4. Kelp waving + O2 bubbles + desalination, Moss moisture-sponging rock weathering,
        //    Deep-Root Vine heat piping, Burrower tunneling, Core-Eater drilling, & microbe locomotion.
        if (org.species == SpeciesId::Kelp && org.body.size() >= 3) {
            if (--org.waveTimer <= 0) {
                org.waveTimer = 16 + int(rng_() % 10U);
                waveKelpStep(org);
            }
            // Periodic rising O2 bubbles from upper frond + Brine->Water desalination / Slurry->Soil filtering!
            if (((org.age + int(org.id * 11U)) % 72) == 0) {
                if ((org.mature || org.body.size() >= 6) && (rng_() % 100U) < 35U) {
                    if (const auto* tip = particles_.get(org.body.back())) {
                        const FieldSample g = gravityAt(float(tip->x()) + 0.5f, float(tip->y()) + 0.5f);
                        float ux = 0.0f, uy = -1.0f;
                        if (g.strength > 0.0f) {
                            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                            ux = -g.x / gm; uy = -g.y / gm;
                        }
                        const int bx = tip->x() + int(std::lround(ux));
                        const int by = tip->y() + int(std::lround(uy));
                        if (planetoid_.grid.inBounds(bx, by)) {
                            const ParticleHandle bh = planetoid_.grid.at(bx, by);
                            if (!bh) {
                                spawn(Material::Oxygen, bx, by);
                            } else if (auto* bq = particles_.get(bh);
                                       bq && bq->lifeId == 0 && bq->membraneId == 0 && bq->solidGroup == 0 &&
                                       (bq->material == Material::Water || bq->material == Material::Brine)) {
                                bq->material = Material::Oxygen;
                                bq->mass = defaultParticleMass(Material::Oxygen);
                                planetoid_.grid.layer(bq->owner).replace(bq->local.x, bq->local.y, bh, Material::Oxygen);
                                planetoid_.grid.disturb(bx, by, bq->owner);
                                pressure_.addVelocity(bx, by, ux * 1.4f, uy * 1.4f);
                                ++visualRevision_;
                            }
                        }
                    }
                }
                const auto* sampleP = particles_.get(org.body[rng_() % org.body.size()]);
                if (sampleP) {
                    bool didFilter = false;
                    for (int dy = -3; dy <= 3 && !didFilter; ++dy) {
                        for (int dx = -3; dx <= 3 && !didFilter; ++dx) {
                            if (dx * dx + dy * dy > 9) continue;
                            const int nx = sampleP->x() + dx, ny = sampleP->y() + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                            if (!nh) continue;
                            if (auto* nq = particles_.get(nh);
                                nq && nq->lifeId == 0 && nq->membraneId == 0 && nq->solidGroup == 0) {
                                if (nq->material == Material::Slurry) {
                                    nq->material = Material::Soil;
                                    nq->mass = defaultParticleMass(Material::Soil);
                                    planetoid_.grid.layer(nq->owner).replace(nq->local.x, nq->local.y, nh, Material::Soil);
                                    planetoid_.grid.disturb(nx, ny, nq->owner);
                                    ++visualRevision_;
                                    didFilter = true;
                                } else if (nq->material == Material::Brine) {
                                    nq->material = Material::Water;
                                    nq->mass = defaultParticleMass(Material::Water);
                                    planetoid_.grid.layer(nq->owner).replace(nq->local.x, nq->local.y, nh, Material::Water);
                                    planetoid_.grid.disturb(nx, ny, nq->owner);
                                    ++visualRevision_;
                                    didFilter = true;
                                }
                            }
                        }
                    }
                }
            }
        } else if (org.species == SpeciesId::Moss && ((org.age + int(org.id * 9U)) % 48) == 0) {
            // Moisture sponge: 1 Water/Steam pixel banks 6 rock-weathering charges so even tiny moisture
            // slowly weathers underlying rock into fertile Soil!
            if (org.sugarFuel <= 1 && !org.body.empty()) {
                const auto* sp = particles_.get(org.body[rng_() % org.body.size()]);
                if (sp) {
                    bool drank = false;
                    for (int dy = -6; dy <= 6 && !drank; ++dy) {
                        for (int dx = -6; dx <= 6 && !drank; ++dx) {
                            if (dx * dx + dy * dy > 36) continue;
                            const int nx = sp->x() + dx, ny = sp->y() + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                            if (!nh) continue;
                            const auto* nq = particles_.get(nh);
                            if (nq && nq->lifeId == 0 && nq->membraneId == 0 && nq->solidGroup == 0 &&
                                (nq->material == Material::Water || nq->material == Material::Steam)) {
                                if (eraseAt(nx, ny)) {
                                    org.sugarFuel += 6;
                                    drank = true;
                                }
                            }
                        }
                    }
                }
            }
            if (org.sugarFuel > 0 && !org.body.empty()) {
                constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                auto isWeatherableRock = [](Material m) {
                    return m == Material::Basalt || m == Material::Granite || m == Material::Olivine ||
                           m == Material::Sandstone || m == Material::Pumice || m == Material::Quartz;
                };
                bool weathered = false;
                for (std::size_t tries = 0; tries < std::min<std::size_t>(org.body.size(), 6) && !weathered; ++tries) {
                    const auto* bp = particles_.get(org.body[rng_() % org.body.size()]);
                    if (!bp) continue;
                    for (Cell d : dirs) {
                        const int nx = bp->x() + d.x, ny = bp->y() + d.y;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                        if (!nh) continue;
                        if (auto* nq = particles_.get(nh);
                            nq && nq->lifeId == 0 && nq->solidGroup == 0 && isWeatherableRock(nq->material)) {
                            nq->material = Material::Soil;
                            nq->mass = defaultParticleMass(Material::Soil);
                            planetoid_.grid.layer(nq->owner).replace(nq->local.x, nq->local.y, nh, Material::Soil);
                            planetoid_.grid.disturb(nx, ny, nq->owner);
                            --org.sugarFuel;
                            ++visualRevision_;
                            weathered = true;
                            break;
                        }
                    }
                }
            }
        } else if (org.species == SpeciesId::DeepVine) {
            stepDeepVineHeatPipe(org);
        } else if (org.species == SpeciesId::BlackDaisy || org.species == SpeciesId::WhiteDaisy) {
            // Fast energy-conserving thermal equalization between the entire daisy body and the
            // radius-2 soil/rock reservoir beneath its root so photon heat spikes/chills drain
            // immediately into the ground without cooking or freezing the flower!
            if (((org.age + int(org.id)) & 1) == 0 && !org.body.empty()) {
                if (auto* rp = particles_.get(org.body[0])) {
                    const FieldSample g = gravityAt(float(rp->x()) + 0.5f, float(rp->y()) + 0.5f);
                    int gx = rp->x(), gy = rp->y() + 1;
                    if (g.strength > 0.0f) {
                        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                        gx = rp->x() + int(std::lround(g.x / gm));
                        gy = rp->y() + int(std::lround(g.y / gm));
                    }
                    double bodyTempSum = 0.0, bodyCapSum = 0.0;
                    for (ParticleHandle bh : org.body) {
                        if (auto* bp = particles_.get(bh)) {
                            const double cb = heatCapacity(*bp);
                            bodyTempSum += double(bp->temperature) * cb;
                            bodyCapSum += cb;
                        }
                    }
                    double gTempSum = 0.0, gCapSum = 0.0;
                    std::array<Particle*, 25> gCells{};
                    int gCount = 0;
                    for (int dy = -2; dy <= 2; ++dy) {
                        for (int dx = -2; dx <= 2; ++dx) {
                            if (dx * dx + dy * dy > 5) continue;
                            const int wx = gx + dx, wy = gy + dy;
                            if (!planetoid_.grid.inBounds(wx, wy)) continue;
                            if (auto* gp = particles_.get(planetoid_.grid.at(wx, wy));
                                gp && gp->lifeId == 0 && isTreeGround(gp->material) && gCount < 25) {
                                const double cg = heatCapacity(*gp);
                                gTempSum += double(gp->temperature) * cg;
                                gCapSum += cg;
                                gCells[gCount++] = gp;
                            }
                        }
                    }
                    if (bodyCapSum > 0.0 && gCapSum > 0.0) {
                        const double avgBodyT = bodyTempSum / bodyCapSum;
                        const double avgGroundT = gTempSum / gCapSum;
                        const double eqT = (bodyTempSum + gTempSum) / (bodyCapSum + gCapSum);
                        const double frac = 0.65;
                        const double dTground = (eqT - avgGroundT) * frac;
                        const double dTbody   = (eqT - avgBodyT) * frac;
                        if (std::abs(dTbody) > 0.005 || std::abs(dTground) > 0.005) {
                            for (int gi = 0; gi < gCount; ++gi) {
                                auto* gp = gCells[gi];
                                gp->temperature = std::clamp(float(double(gp->temperature) + dTground), MinTemperature, MaxTemperature);
                                planetoid_.grid.markThermalDirty(gp->x(), gp->y(), gp->owner);
                            }
                            for (ParticleHandle bh : org.body) {
                                if (auto* bp = particles_.get(bh)) {
                                    // Pull every body pixel toward eqT so no isolated hot/cold petal lingers
                                    const double nextT = double(bp->temperature) + (eqT - double(bp->temperature)) * frac;
                                    bp->temperature = std::clamp(float(nextT), MinTemperature, MaxTemperature);
                                    planetoid_.grid.markThermalDirty(bp->x(), bp->y(), bp->owner);
                                }
                            }
                            thermalActive_ = true;
                            ++thermalRevision_;
                        }
                    }
                }
            }
        } else if (org.species == SpeciesId::Burrower) {
            stepBurrower(org);
            if (!org.alive) continue;
        } else if (org.species == SpeciesId::CoreEater) {
            stepCoreEater(org);
            if (!org.alive) continue;
        } else if (org.species == SpeciesId::Balloon) {
            stepBalloon(org);
            if (!org.alive) continue;
        } else if (spec.isMobile) {
            stepMicrobeMovement(org);
        }

        // 5. Reproduction (seed dispersal via pressure puffs / Mold colony implantation),
        //    gated on maturity, satisfied requirements, and actual feeding (`hasFed`) so NO
        //    metabolizing species can ever zombie-reproduce without eating its required food!
        if (org.mature && allMet && spec.reproduces) {
            const bool needsFood = (spec.metabolism.enabled || org.photosynth);
            const bool fedOk = !needsFood
                || (org.hasFed && (spec.metabolism.enabled
                    ? (org.hungerTimer > int(float(spec.metabolism.maxHungerTicks) * 0.65f))
                    : (org.hungerTimer > 600)));
            if (fedOk && --org.reproTimer <= 0) {
                org.reproTimer = spec.reproMinTicks +
                    int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                reproduceOrganismStep(org);
            }
        }

        // 6. Species metabolism: Yeast, warming/cooling microbes, or optional Leaf Photosynthesis (CO2 -> O2).
        if (org.species == SpeciesId::Yeast) {
            stepYeastMetabolism(org);
            if (!org.alive) continue;
        } else if (org.species == SpeciesId::Methanogen || org.species == SpeciesId::Thermophile ||
                   org.species == SpeciesId::Serpentinizer || org.species == SpeciesId::Carbonate ||
                   org.species == SpeciesId::CryoLichen || org.species == SpeciesId::Plastivore) {
            stepTerraformMicrobe(org);
            if (!org.alive) continue;
        } else if (isRainbowFlower(org.species)) {
            stepRainbowFlowerMetabolism(org);
            if (!org.alive) continue;
        } else if (org.species == SpeciesId::Mushroom || org.species == SpeciesId::Mold) {
            stepDecomposerMetabolism(org);
            if (!org.alive) continue;
        } else if (org.species == SpeciesId::Fleshflower) {
            // Fleshflower (0.30.2): breathes O2 -> CO2; when mature, draws any Metal or Rust (radius 16)
            // to sporadically drop Meat onto the ground beneath its drooping inverted bloom!
            const int maxH = spec.metabolism.maxHungerTicks;
            if (--org.hungerTimer <= 0) {
                killOrganism(org, true, "O2 starvation");
                continue;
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
                continue;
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
                continue;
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

    std::erase_if(organisms_, [](const Organism& o) { return !o.alive; });
}

} // namespace sim
