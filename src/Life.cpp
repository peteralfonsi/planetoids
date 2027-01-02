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

std::vector<Simulation::CoralAura> Simulation::flareCoralAuras() const {
    std::vector<CoralAura> out;
    for (const auto& org : organisms_) {
        if (!org.alive || org.species != SpeciesId::FlareCoral || org.body.empty()) continue;
        float sx = 0.0f, sy = 0.0f;
        int cnt = 0;
        for (ParticleHandle h : org.body) {
            if (const auto* p = particles_.get(h)) { sx += float(p->x()) + 0.5f; sy += float(p->y()) + 0.5f; ++cnt; }
        }
        if (cnt > 0) out.push_back({sx / float(cnt), sy / float(cnt), org.id});
    }
    return out;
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
    info.usesLight = o->photosynth || spec.usesLight;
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

void Simulation::rebuildLightOrgCache() {
    const int cols = (planetoid_.grid.width() + 63) >> 6;
    const int rows = (planetoid_.grid.height() + 63) >> 6;
    if (cols != lightOrgCols_ || rows != lightOrgRows_ ||
        lightOrgChunkMask_.size() != static_cast<std::size_t>(cols * rows)) {
        lightOrgCols_ = cols;
        lightOrgRows_ = rows;
        lightOrgChunkMask_.assign(static_cast<std::size_t>(cols * rows), 0U);
        lightOrgTouchedChunks_.clear();
    } else {
        for (std::uint32_t idx : lightOrgTouchedChunks_) lightOrgChunkMask_[idx] = 0U;
        lightOrgTouchedChunks_.clear();
    }
    lightOrgCache_.clear();
    for (std::size_t i = 0; i < organisms_.size(); ++i) {
        const auto& org = organisms_[i];
        if (!org.alive || org.body.empty()) continue;
        if (!(speciesSpec(org.species).absorbsPhotons || org.photosynth)) continue;
        const auto* p = particles_.get(org.body[0]);
        if (!p) continue;
        const int ox = p->x(), oy = p->y();
        lightOrgCache_.push_back({i, ox, oy});
        const int cx0 = std::max(0, (ox - 3) >> 6);
        const int cy0 = std::max(0, (oy - 3) >> 6);
        const int cx1 = std::min(cols - 1, (ox + 3) >> 6);
        const int cy1 = std::min(rows - 1, (oy + 3) >> 6);
        for (int cy = cy0; cy <= cy1; ++cy) {
            for (int cx = cx0; cx <= cx1; ++cx) {
                const std::uint32_t cidx = static_cast<std::uint32_t>(cy * cols + cx);
                if (lightOrgChunkMask_[cidx] == 0U) {
                    lightOrgChunkMask_[cidx] = 1U;
                    lightOrgTouchedChunks_.push_back(cidx);
                }
            }
        }
    }
}

void Simulation::creditOrganismPhoton(int wx, int wy, float energy, bool reflected) {
    if (energy <= 0.0f) return;
    // Fast O(1) path: direct hit on any living organism pixel (Leaf, Petal, Fungus, etc.)
    std::uint32_t directId = 0;
    if (planetoid_.grid.inBounds(wx, wy)) {
        if (const auto* hp = particles_.get(planetoid_.grid.at(wx, wy)); hp && hp->lifeId != 0) {
            directId = hp->lifeId;
            if (auto* org = findOrganism(directId); org && org->alive) {
                const auto spec = speciesSpec(org->species);
                const bool wantsReflected = spec.reflectsPhotons;
                const bool wantsAbsorbed = spec.absorbsPhotons || org->photosynth;
                if (reflected ? wantsReflected : wantsAbsorbed) {
                    org->photonEnergyBank = std::min(20.0f, org->photonEnergyBank + energy);
                }
            }
        }
    }
    if (reflected || lightOrgCache_.empty()) return;
    // O(1) L1-resident chunk mask rejection: skips 99%+ of photon absorptions (stars, rocks, gas clouds)!
    const int cx = wx >> 6, cy = wy >> 6;
    if (cx < 0 || cx >= lightOrgCols_ || cy < 0 || cy >= lightOrgRows_) return;
    if (lightOrgChunkMask_[static_cast<std::size_t>(cy * lightOrgCols_ + cx)] == 0U) return;
    // Splash credit within 3 px of absorbed photons for 1-px Plastivores and newly-sprouted light plants
    for (const auto& entry : lightOrgCache_) {
        const int dx = entry.x - wx, dy = entry.y - wy;
        if (dx * dx + dy * dy <= 9) {
            auto& org = organisms_[entry.orgIdx];
            if (org.alive && org.id != directId) {
                org.photonEnergyBank = std::min(20.0f, org.photonEnergyBank + energy);
            }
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
    } else if (m == Material::CoralFragment) {
        info.targetSpecies = SpeciesId::FlareCoral;
        addCrit("Temp (800..9999 C)", p->temperature >= 800.0f && p->temperature <= 9999.0f);
        addCrit("Touching Starstuff", hasNear(1, [](const Particle& q) { return q.material == Material::Starstuff; }));
        addCrit("No Flare Coral (4 px)", !hasNear(4, [](const Particle& q) {
            return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::FlareCoral;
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
        if (org.species == SpeciesId::FlareCoral) {
            // Flare Coral vanishes cleanly on death so dead tissue never stokes the host star into supernova!
            const int px = p->x(), py = p->y();
            if (p->solidGroup != 0) detachFromSolidGroup(h, *p);
            eraseAt(px, py);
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
    if (species == SpeciesId::FlareCoral) {
        org.maxHeight = 7 + int(rng_() % 4U); // 7-10 px branching alien coral
        org.trunkHeight = 0;
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 6U);
        org.growTimer = 24 + int(rng_() % 20U);
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.75f);
        root->aux0 = 0;
    } else if (species == SpeciesId::Tree) {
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
    if (species == SpeciesId::FlareCoral) {
        org.maxHeight = 7 + int(rng_() % 4U); // 7-10 px branching alien coral
        org.trunkHeight = 0;
        org.leanDir = (rng_() & 1U) ? 1 : -1;
        org.colorVariant = static_cast<std::uint8_t>(rng_() % 6U);
        org.growTimer = 24 + int(rng_() % 20U);
        org.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.75f);
        p->aux0 = 0;
    } else if (species == SpeciesId::Tree) {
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
                        const bool embedded = spec.isEmbeddedGround;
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
                                               (org.species == SpeciesId::Tree && q->material == Material::Rot) ||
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
                            if (!met && (org.species == SpeciesId::Tree || org.species == SpeciesId::FlareCoral) && org.body.size() >= 2) {
                                checkAnchor(particles_.get(org.body[1]));
                            }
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
                    : (org.species == SpeciesId::Tree || org.species == SpeciesId::Mushroom ||
                       org.species == SpeciesId::FlareCoral)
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
        if (org.species == SpeciesId::FlareCoral && org.waveTimer > 0) --org.waveTimer;
        if (org.species == SpeciesId::FlareCoral && allMet && org.body.size() >= 4 &&
            org.waveTimer <= 0 && ((org.age + int(org.id)) & 3) == 0) {
            // Nearby Plasma within 5 px immediately triggers a Flare Coral eruption!
            bool nearPlasma = false;
            const std::size_t stride = (org.body.size() > 8) ? 2U : 1U;
            for (std::size_t bi = 0; bi < org.body.size() && !nearPlasma; bi += stride) {
                const auto* bp = particles_.get(org.body[bi]);
                if (!bp) continue;
                const int bx = bp->x(), by = bp->y();
                for (int dy = -5; dy <= 5 && !nearPlasma; ++dy) {
                    for (int dx = -5; dx <= 5 && !nearPlasma; ++dx) {
                        if (dx * dx + dy * dy > 25) continue;
                        const int nx = bx + dx, ny = by + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                            q && q->material == Material::Plasma) {
                            nearPlasma = true;
                        }
                    }
                }
            }
            if (nearPlasma) {
                org.waveTimer = 120; // refractory cooldown so its own flare plasma won't re-trigger it
                org.reproTimer = spec.reproMinTicks +
                    int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                reproduceOrganismStep(org);
            } else if (((org.age + int(org.id)) & 15) == 0 && !animals_.empty()) {
                // 0.39.6 Proactive anti-Astrophage defense: if a swarm (>= 5) of Astrophage is
                // hovering near the star, Flare Coral proactively flares toward them to cull the swarm!
                const auto* tipP = particles_.get(org.body.back());
                if (tipP) {
                    const float tx0 = float(tipP->x()) + 0.5f, ty0 = float(tipP->y()) + 0.5f;
                    float ux = 0.0f, uy = -1.0f;
                    const FieldSample g = gravityAt(tx0, ty0);
                    if (g.strength > 0.0f) {
                        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                        ux = -g.x / gm;
                        uy = -g.y / gm;
                    }
                    int nearAstro = 0, frontAstro = 0;
                    float sumX = 0.0f, sumY = 0.0f;
                    for (const auto& an : animals_) {
                        if (!an.alive || an.species != SpeciesId::Astrophage) continue;
                        float ax = 0.0f, ay = 0.0f;
                        animalWorldPos(an, ax, ay);
                        const float dx = ax - tx0, dy = ay - ty0;
                        const float d2 = dx * dx + dy * dy;
                        if (d2 > 85.0f * 85.0f) continue;
                        ++nearAstro;
                        const float d = std::max(1.0f, std::sqrt(d2));
                        if ((dx * ux + dy * uy) / d > 0.15f) {
                            ++frontAstro;
                            sumX += dx / d;
                            sumY += dy / d;
                        }
                    }
                    if (nearAstro >= 5 && frontAstro >= 2) {
                        org.waveTimer = 260 + int(rng_() % 120U);
                        const float am = std::max(1e-4f, std::hypot(sumX, sumY));
                        reproduceOrganismStep(org, sumX / am, sumY / am, true);
                    }
                }
            }
        }
        if (org.mature && allMet && spec.reproduces) {
            const bool needsFood = (spec.metabolism.enabled || org.photosynth);
            const bool fedOk = !needsFood
                || (org.hasFed && (spec.metabolism.enabled
                    ? (org.hungerTimer > int(float(spec.metabolism.maxHungerTicks) * 0.65f))
                    : (org.hungerTimer > 600)));
            if (fedOk && --org.reproTimer <= 0) {
                org.reproTimer = spec.reproMinTicks +
                    int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                if (org.species == SpeciesId::FlareCoral) org.waveTimer = 120;
                reproduceOrganismStep(org);
            }
        }

        // 6. Species metabolism: Yeast, warming/cooling microbes, or optional Leaf Photosynthesis (CO2 -> O2).
        // 6. Species metabolism (src/life/Metabolism.cpp).
        stepOrganismMetabolism(org, spec, allMet);
        if (!org.alive) continue;
    }

    std::erase_if(organisms_, [](const Organism& o) { return !o.alive; });
}

} // namespace sim
