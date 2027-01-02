#include "Simulation.hpp"
#include "Life.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace sim {

namespace {

// Strictly passable cells for animals: empty, free gas, seeds, water/brine/ethanol,
// and ONLY LIVING plant pixels (lifeId != 0). Non-living rubble (dead Leaf/Fungus/Wood) is solid!
inline bool isAnimalPassable(const Particle* p) {
    if (!p) return true;
    if (isFreeGas(*p)) return true;
    if (isSeedMaterial(p->material)) return true;
    if (p->material == Material::Water || p->material == Material::Brine || p->material == Material::Ethanol)
        return true;
    if (p->lifeId != 0) {
        switch (p->material) {
            case Material::Leaf:
            case Material::FlowerPetal:
            case Material::BlackPetal:
            case Material::WhitePetal:
            case Material::Fungus:
            case Material::Wood:
                return true;
            case Material::Plastic:
                // Tethered Balloon strings (aux0 == 0) are passable so animals can walk past & get tangled!
                return static_cast<SpeciesId>(p->lifeSpecies) == SpeciesId::Balloon && p->aux0 == 0;
            default:
                break;
        }
    }
    return false;
}

inline bool isSwimWater(const Particle* p) {
    return p && p->lifeId == 0 && p->membraneId == 0 &&
           (p->material == Material::Water || p->material == Material::Brine);
}

inline bool isInstantHazard(Material m) {
    return m == Material::Fire || m == Material::Lava || m == Material::Plasma ||
           m == Material::SulfuricAcid || m == Material::MoltenIron ||
           m == Material::MoltenGold || m == Material::MoltenGlass;
}

} // namespace

void Simulation::animalWorldPos(const Animal& a, float& wx, float& wy) const {
    if (a.owner >= 0 && a.owner < int(planetoid_.field.grids.size()) && planetoid_.field.grids[a.owner].local) {
        const Cell off = planetoid_.field.grids[a.owner].local->offset;
        wx = a.localX + float(off.x);
        wy = a.localY + float(off.y);
    } else {
        wx = a.localX;
        wy = a.localY;
    }
}

std::vector<Cell> Simulation::animalFootprintCells(const Animal& a) const {
    float wx = 0.0f, wy = 0.0f;
    animalWorldPos(a, wx, wy);
    const auto as = animalSpec(a.species);
    const int len = a.adult ? as.adultLen : as.babyLen;
    const int hgt = a.adult ? as.adultHgt : as.babyHgt;
    const float ux = a.ux, uy = a.uy;
    const float tx = -uy, ty = ux;
    std::vector<Cell> cells;
    cells.reserve(std::size_t(len * hgt));
    for (int h = 0; h < hgt; ++h) {
        for (int l = 0; l < len; ++l) {
            const float offT = float(l) - float(len - 1) * 0.5f;
            const float offU = float(h);
            const int cx = int(std::floor(wx + tx * offT + ux * offU));
            const int cy = int(std::floor(wy + ty * offT + uy * offU));
            if (!planetoid_.grid.inBounds(cx, cy)) continue;
            const Cell c{cx, cy};
            if (std::find(cells.begin(), cells.end(), c) == cells.end()) cells.push_back(c);
        }
    }
    return cells;
}

bool Simulation::spawnAnimal(SpeciesId species, int x, int y, bool adult) {
    if (!isAnimalSpecies(species) || !planetoid_.grid.inBounds(x, y)) return false;
    const auto spec = speciesSpec(species);
    Animal a{};
    a.id = nextOrganismId_++;
    a.species = species;
    a.adult = (species == SpeciesId::Astrophage) ? true : adult;
    a.facing = (rng_() & 1U) ? 1 : -1;
    a.variant = static_cast<std::uint8_t>(rng_() % ((species == SpeciesId::Fish || species == SpeciesId::Bird) ? 5U : 3U));

    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(x) + 0.5f, float(y) + 0.5f);
    if (g.strength > 0.0f) {
        const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
        ux = -g.x / gm;
        uy = -g.y / gm;
    }
    a.ux = ux;
    a.uy = uy;

    float sx = float(x) + 0.5f, sy = float(y) + 0.5f;
    for (int step = 0; step <= 5; ++step) {
        const int tx = int(std::floor(sx)), ty = int(std::floor(sy));
        if (!planetoid_.grid.inBounds(tx, ty)) break;
        if (isAnimalPassable(particles_.get(planetoid_.grid.at(tx, ty)))) break;
        sx += ux;
        sy += uy;
    }

    const int owner = field().owner(int(std::floor(sx)), int(std::floor(sy)));
    a.owner = owner;
    if (owner >= 0 && owner < int(planetoid_.field.grids.size()) && planetoid_.field.grids[owner].local) {
        const Cell off = planetoid_.field.grids[owner].local->offset;
        a.localX = sx - float(off.x);
        a.localY = sy - float(off.y);
    } else {
        a.localX = sx;
        a.localY = sy;
    }

    a.maxAge = spec.lifespanMin + int(rng_() % static_cast<unsigned>(std::max(1, spec.lifespanMax - spec.lifespanMin + 1)));
    a.growTimer = a.adult ? 0 : (1600 + int(rng_() % 401U));
    a.hungerTimer = int(float(spec.metabolism.maxHungerTicks) * 0.72f);
    a.reproTimer = spec.reproMinTicks + int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
    a.breathTimer = 140 + int(rng_() % 120U);
    a.excreteTimer = 180 + int(rng_() % 120U);
    a.wanderTimer = 90 + int(rng_() % 120U);
    if (species == SpeciesId::Astrophage) {
        a.astrophageEnergy = adult ? 55.0f : 35.0f;
        a.mothPhase = 0; // SeekingStar
        a.reproTimer = adult ? (240 + int(rng_() % 260U)) : (spec.reproMinTicks + int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1))));
    }
    a.originBody = exclusiveBodyAt(int(std::floor(sx)), int(std::floor(sy)));
    for (std::uint8_t i = 0; i < spec.requirementCount; ++i) {
        a.reqTimers[i] = spec.requirements[i].maxTicks;
        a.reqMet[i] = true;
    }
    animals_.push_back(a);
    ++visualRevision_;
    return true;
}

bool Simulation::nibbleOrganismPixel(std::uint32_t orgId, int wx, int wy) {
    Organism* org = findOrganism(orgId);
    if (!org || !org->alive || org->body.size() < 2) return false;
    if (org->grazedCooldown > 0) return false;

    // Always nibble the outermost/newest Leaf, Petal, or Fungus tip (highest index, never body[0] root!)
    std::size_t bestIdx = org->body.size();
    for (std::size_t i = org->body.size(); i-- > 1; ) {
        const auto* bp = particles_.get(org->body[i]);
        if (!bp || bp->lifeId != org->id) continue;
        if (bp->material != Material::Leaf && bp->material != Material::Fungus &&
            bp->material != Material::FlowerPetal && bp->material != Material::BlackPetal &&
            bp->material != Material::WhitePetal) continue;
        bestIdx = i;
        break;
    }
    (void)wx; (void)wy;
    if (bestIdx >= org->body.size()) return false;

    const ParticleHandle h = org->body[bestIdx];
    auto* p = particles_.get(h);
    if (!p) return false;
    const int px = p->x(), py = p->y();

    p->lifeId = 0;
    p->lifeSpecies = 0;
    if (p->solidGroup != 0) detachFromSolidGroup(h, *p);
    org->body.erase(org->body.begin() + static_cast<std::ptrdiff_t>(bestIdx));
    if (bestIdx < org->bodyOffsets.size())
        org->bodyOffsets.erase(org->bodyOffsets.begin() + static_cast<std::ptrdiff_t>(bestIdx));
    if (bestIdx < org->waveOffsets.size())
        org->waveOffsets.erase(org->waveOffsets.begin() + static_cast<std::ptrdiff_t>(bestIdx));
    eraseAt(px, py);

    org->mature = false;
    org->grazedCooldown = 480;
    ++visualRevision_;
    return true;
}

bool Simulation::isStarGravityGrid(const GravityGrid& g) const {
    if (!g.natural() || g.rail.strength <= 0.0f || g.isWhiteHole) return false;
    const Vec2 gp = g.position();
    const int cx = int(std::lround(gp.x)), cy = int(std::lround(gp.y));
    for (int dy = -2; dy <= 2; dy += 2) {
        for (int dx = -2; dx <= 2; dx += 2) {
            if (!planetoid_.grid.inBounds(cx + dx, cy + dy)) continue;
            if (const auto* q = particles_.get(planetoid_.grid.at(cx + dx, cy + dy));
                q && q->material == Material::Starstuff) {
                return true;
            }
        }
    }
    return false;
}

void Simulation::killAnimal(Animal& a, const char* cause) {
    if (!a.alive) return;
    a.alive = false;
    float wx = 0.0f, wy = 0.0f;
    animalWorldPos(a, wx, wy);
    const std::uint64_t deathBody = exclusiveBodyAt(int(std::floor(wx)), int(std::floor(wy)));
    if (deathBody != 0) {
        const std::uint64_t key = (deathBody << 8) | static_cast<std::uint64_t>(a.species);
        lastDeaths_[key] = {tickCount_, cause ? cause : "Died"};
    }

    const auto as = animalSpec(a.species);
    if (a.species == SpeciesId::Astrophage) {
        // 0.39.6 Astrophage is microscopic and vanishes cleanly on death (never stokes stars!).
        ++visualRevision_;
        return;
    }
    if (a.species == SpeciesId::Scarab) {
        // 0.39.4 Scarabs vanish cleanly if dying on a star (never stoking Starstuff!),
        // but turn into 1-2 Gold pixels if dying away from Starstuff (including in a supernova
        // after the star itself has been destroyed)!
        bool nearStar = false;
        const int ix = int(std::floor(wx)), iy = int(std::floor(wy));
        for (int dy = -24; dy <= 24 && !nearStar; dy += 4) {
            for (int dx = -24; dx <= 24 && !nearStar; dx += 4) {
                if (dx * dx + dy * dy > 24 * 24) continue;
                const int nx = ix + dx, ny = iy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->material == Material::Starstuff)
                    nearStar = true;
            }
        }
        if (!nearStar) {
            int dropped = 0;
            for (int r = 0; r <= 2 && dropped < 2; ++r) {
                for (int dy = -r; dy <= r && dropped < 2; ++dy) {
                    for (int dx = -r; dx <= r && dropped < 2; ++dx) {
                        if (r > 0 && std::abs(dx) != r && std::abs(dy) != r) continue;
                        const int nx = ix + dx, ny = iy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                            const auto* oq = particles_.get(occ);
                            if (!oq || !isFreeGas(*oq)) continue;
                            displaceFreeGasAt(nx, ny, Material::Gold);
                            if (planetoid_.grid.at(nx, ny)) continue;
                        }
                        if (spawn(Material::Gold, nx, ny)) {
                            setTemperature(nx, ny, std::clamp(a.temperature, MinTemperature, 900.0f));
                            ++dropped;
                        }
                    }
                }
            }
        }
        ++visualRevision_;
        return;
    }
    if (a.species == SpeciesId::SolarMoth) {
        // Vanish cleanly if near a star (never stoke Starstuff!), otherwise dissolve into 2-3 CosmicDust!
        bool nearStar = (a.temperature > 600.0f);
        const int ix = int(std::floor(wx)), iy = int(std::floor(wy));
        for (int dy = -32; dy <= 32 && !nearStar; dy += 4) {
            for (int dx = -32; dx <= 32 && !nearStar; dx += 4) {
                if (dx * dx + dy * dy > 32 * 32) continue;
                const int nx = ix + dx, ny = iy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->material == Material::Starstuff)
                    nearStar = true;
            }
        }
        if (!nearStar) {
            int dropped = 0;
            for (int r = 0; r <= 2 && dropped < 3; ++r) {
                for (int dy = -r; dy <= r && dropped < 3; ++dy) {
                    for (int dx = -r; dx <= r && dropped < 3; ++dx) {
                        if (r > 0 && std::abs(dx) != r && std::abs(dy) != r) continue;
                        const int nx = ix + dx, ny = iy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                            const auto* oq = particles_.get(occ);
                            if (!oq || !isFreeGas(*oq)) continue;
                            displaceFreeGasAt(nx, ny, Material::CosmicDust);
                            if (planetoid_.grid.at(nx, ny)) continue;
                        }
                        if (spawn(Material::CosmicDust, nx, ny)) {
                            setTemperature(nx, ny, std::clamp(a.temperature, MinTemperature, MaxTemperature));
                            ++dropped;
                        }
                    }
                }
            }
        }
        ++visualRevision_;
        return;
    }
    const auto cells = animalFootprintCells(a);
    const std::size_t maxDrops =
        (a.species == SpeciesId::Bee) ? 1U :
        (a.species == SpeciesId::Fish || a.species == SpeciesId::Bird) ? (a.adult ? 4U : 2U) :
        (a.species == SpeciesId::Critter) ? (a.adult ? 8U : 4U) :
        (a.species == SpeciesId::Hog || a.species == SpeciesId::Walrus) ? (a.adult ? 12U : 6U) :
        (a.adult ? 15U : 8U);
    const std::size_t stride = std::max<std::size_t>(1U, cells.size() / std::max<std::size_t>(1U, maxDrops));
    std::size_t droppedCount = 0;
    for (std::size_t ci = 0; ci < cells.size() && droppedCount < maxDrops; ci += stride) {
        const Cell& c = cells[ci];
        Material drop = Material::Rot;
        if (!as.diesToRot) {
            const unsigned r = rng_() % 100U;
            drop = (r < 60U) ? Material::Meat : ((r < 80U) ? Material::Bone : Material::Water);
        }
        bool placed = false;
        for (int rad = 0; rad <= 2 && !placed; ++rad) {
            for (int dy = -rad; dy <= rad && !placed; ++dy) {
                for (int dx = -rad; dx <= rad && !placed; ++dx) {
                    if (rad > 0 && std::abs(dx) != rad && std::abs(dy) != rad) continue;
                    const int nx = c.x + dx, ny = c.y + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                        const auto* oq = particles_.get(occ);
                        if (!oq) continue;
                        if (isFreeGas(*oq)) {
                            displaceFreeGasAt(nx, ny, drop);
                            if (planetoid_.grid.at(nx, ny)) continue;
                        } else if (isSwimWater(oq) && drop != Material::Water) {
                            // Underwater kill: displace/replace Water/Brine so dead Fish/Walruses drop Meat & Bone!
                            if (!eraseAt(nx, ny)) continue;
                        } else {
                            continue;
                        }
                    }
                    if (spawn(drop, nx, ny)) {
                        const ParticleHandle dh = planetoid_.grid.at(nx, ny);
                        if (auto* dp = particles_.get(dh)) {
                            dp->temperature = std::clamp(a.temperature, MinTemperature, MaxTemperature);
                            dp->vx = a.vx * 0.6f;
                            dp->vy = a.vy * 0.6f;
                            // Fresh Meat naturally spoils into Rot after 2400-4800 ticks if uneaten!
                            if (drop == Material::Meat) {
                                triggerReaction(dh, RxLeafRot, 2400 + int(rng_() % 2401U));
                            }
                        }
                        ++droppedCount;
                        placed = true;
                    }
                }
            }
        }
    }
    ++visualRevision_;
}

void Simulation::updateAstrophagePhotons() {
    if (animals_.empty() || photons_.empty()) return;
    struct AstroSlot {
        std::size_t idx;
        float x, y;
        int maxH;
    };
    thread_local std::vector<AstroSlot> slots;
    slots.clear();
    float minX = 1e9f, minY = 1e9f, maxX = -1e9f, maxY = -1e9f;
    const int maxH = speciesSpec(SpeciesId::Astrophage).metabolism.maxHungerTicks;
    for (std::size_t i = 0; i < animals_.size(); ++i) {
        const auto& a = animals_[i];
        if (!a.alive || a.species != SpeciesId::Astrophage) continue;
        float wx = 0.0f, wy = 0.0f;
        animalWorldPos(a, wx, wy);
        slots.push_back({i, wx, wy, maxH});
        if (wx < minX) minX = wx;
        if (wx > maxX) maxX = wx;
        if (wy < minY) minY = wy;
        if (wy > maxY) maxY = wy;
    }
    if (slots.empty()) return;

    // 16x16-cell spatial hash for O(1) photon-to-Astrophage capture!
    constexpr float CaptureR = 11.5f;
    constexpr float CaptureR2 = CaptureR * CaptureR;
    constexpr int BucketCount = 512;
    constexpr int BucketMask = BucketCount - 1;
    std::array<int, BucketCount> head{};
    head.fill(-1);
    thread_local std::vector<int> nextSlot;
    nextSlot.assign(slots.size(), -1);
    auto hashCell = [](int cx, int cy) -> int {
        return int((static_cast<std::uint32_t>(cx) * 73856093U ^
                    static_cast<std::uint32_t>(cy) * 19349663U) & BucketMask);
    };
    for (int si = 0; si < int(slots.size()); ++si) {
        const int cx = int(std::floor(slots[si].x)) >> 4;
        const int cy = int(std::floor(slots[si].y)) >> 4;
        const int b = hashCell(cx, cy);
        nextSlot[si] = head[b];
        head[b] = si;
    }

    minX -= CaptureR; maxX += CaptureR;
    minY -= CaptureR; maxY += CaptureR;

    for (std::size_t pi = photons_.size(); pi-- > 0; ) {
        const auto& ph = photons_[pi];
        if (ph.isNeutron != 0) continue;
        if (ph.x < minX || ph.x > maxX || ph.y < minY || ph.y > maxY) continue;
        if (ph.wavelength < 10.0f || ph.wavelength > 6500.0f) continue;

        const int pcx = int(std::floor(ph.x)) >> 4;
        const int pcy = int(std::floor(ph.y)) >> 4;
        const bool isExhaustWl = (std::abs(ph.wavelength - 652.0f) < 0.5f);

        int hitSlot = -1;
        float bestD2 = CaptureR2 + 1.0f;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                for (int si = head[hashCell(pcx + dx, pcy + dy)]; si >= 0; si = nextSlot[si]) {
                    const float rx = ph.x - slots[si].x;
                    const float ry = ph.y - slots[si].y;
                    const float d2 = rx * rx + ry * ry;
                    if (d2 >= bestD2) continue;
                    // Never re-absorb an Astrophage's own outgoing red drive-plume photon!
                    if (isExhaustWl && (rx * ph.vx + ry * ph.vy) > 0.0f) continue;
                    bestD2 = d2;
                    hitSlot = si;
                }
            }
        }
        if (hitSlot >= 0) {
            auto& a = animals_[slots[hitSlot].idx];
            const float gain = float(std::clamp(ph.energy() * 20.0, 1.0, 7.0));
            a.astrophageEnergy = std::min(100.0f, a.astrophageEnergy + gain);
            a.hungerTimer = std::min(slots[hitSlot].maxH, a.hungerTimer + 160);
            a.hasFed = true;
            if (ph.hasTrail) photonTrails_.erase(ph.id);
            if (pi + 1 < photons_.size()) photons_[pi] = photons_.back();
            photons_.pop_back();
        }
    }
}

void Simulation::updateAnimals() {
    if (animals_.empty()) return;
    updateAstrophagePhotons();

    auto setWorldPos = [&](Animal& a, float wx, float wy) {
        wx = std::clamp(wx, 1.0f, float(planetoid_.grid.width() - 2));
        wy = std::clamp(wy, 1.0f, float(planetoid_.grid.height() - 2));
        const int nextOwner = field().owner(int(std::floor(wx)), int(std::floor(wy)), a.owner);
        a.owner = nextOwner;
        if (nextOwner >= 0 && nextOwner < int(planetoid_.field.grids.size()) && planetoid_.field.grids[nextOwner].local) {
            const Cell off = planetoid_.field.grids[nextOwner].local->offset;
            a.localX = wx - float(off.x);
            a.localY = wy - float(off.y);
        } else {
            a.localX = wx;
            a.localY = wy;
        }
    };

    auto findAnimalIdx = [&](std::uint32_t id) -> int {
        if (id == 0) return -1;
        for (std::size_t i = 0; i < animals_.size(); ++i) {
            if (animals_[i].alive && animals_[i].id == id) return int(i);
        }
        return -1;
    };

    const std::size_t nAnimals = animals_.size();
    for (std::size_t ai = 0; ai < nAnimals; ++ai) {
        auto& a = animals_[ai];
        if (!a.alive) continue;
        const auto spec = speciesSpec(a.species);
        const auto as = animalSpec(a.species);
        const int len = a.adult ? as.adultLen : as.babyLen;
        const int hgt = a.adult ? as.adultHgt : as.babyHgt;

        float wx = 0.0f, wy = 0.0f;
        animalWorldPos(a, wx, wy);
        if (!planetoid_.grid.inBounds(int(std::floor(wx)), int(std::floor(wy)))) {
            a.alive = false;
            continue;
        }
        const int iwx = int(std::floor(wx)), iwy = int(std::floor(wy));

        // 0a. Extreme point-blank blasts (> 75 pressure / > 18 wind) shatter even frozen animals!
        //     Armored solar Scarabs withstand hot gas-cloud / combustion shockwaves (only shattered by mega-blasts / supernovas).
        const auto pr = pressure_.sample(iwx, iwy);
        const float windSpd = std::hypot(pr.vx, pr.vy);
        const float blastPLim = (a.species == SpeciesId::Scarab) ? 260.0f
                              : (a.species == SpeciesId::Astrophage) ? 45.0f : 75.0f;
        const float blastWLim = (a.species == SpeciesId::Scarab) ? 45.0f
                              : (a.species == SpeciesId::Astrophage) ? 14.0f : 18.0f;
        if (std::abs(pr.p) > blastPLim || windSpd > blastWLim) {
            a.vx += pr.vx * 0.5f;
            a.vy += pr.vy * 0.5f;
            killAnimal(a, a.species == SpeciesId::Astrophage ? "Vaporized by solar flare" : "Disrupted by blast");
            continue;
        } else if (a.species != SpeciesId::Scarab && (std::abs(pr.p) > 4.0f || windSpd > 1.4f)) {
            a.vx += pr.vx * 0.55f;
            a.vy += pr.vy * 0.55f;
            a.airborne = true;
        }

        // 0b. Space Cryobiosis (0.30.5): exiting first gravity radius triggers Frozen state
        //    (100% if carried by a Balloon, 50% if flung into space by an explosion/burst).
        //    Re-entering a planetoid with a gas atmosphere unfreezes the animal!
        const int curInnerOwner = field().owner(iwx, iwy);
        if (curInnerOwner < 0 && a.species != SpeciesId::SolarMoth && a.species != SpeciesId::Scarab &&
            a.species != SpeciesId::Astrophage) {
            if (!a.frozen && !a.spaceFreezeRolled) {
                a.spaceFreezeRolled = true;
                if (a.tangledBalloonId != 0 || (rng_() % 100U) < 50U) {
                    a.frozen = true;
                    a.state = AnimalState::Frozen;
                    a.airborne = true;
                }
            }
        } else {
            if (!a.frozen) {
                a.spaceFreezeRolled = false;
            } else {
                // Frozen animal re-entered a planetoid's first gravity radius: check for atmosphere to thaw!
                bool hasAtmo = false;
                for (int dy = -10; dy <= 10 && !hasAtmo; dy += 2) {
                    for (int dx = -10; dx <= 10 && !hasAtmo; dx += 2) {
                        if (dx * dx + dy * dy > 100) continue;
                        const int nx = iwx + dx, ny = iwy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && isFreeGas(*q))
                            hasAtmo = true;
                    }
                }
                if (hasAtmo) {
                    a.frozen = false;
                    a.spaceFreezeRolled = false;
                    a.tangledBalloonId = 0;
                    a.state = AnimalState::Airborne;
                    for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                        a.reqTimers[ri] = spec.requirements[ri].maxTicks;
                        a.reqMet[ri] = true;
                    }
                    const std::uint64_t destBody = exclusiveBodyAt(iwx, iwy);
                    if (destBody != 0 && a.originBody != 0 && destBody != a.originBody) {
                        bool already = false;
                        for (const auto& other : animals_) {
                            if (!other.alive || other.id == a.id || other.species != a.species) continue;
                            float ox = 0.0f, oy = 0.0f;
                            animalWorldPos(other, ox, oy);
                            if (exclusiveBodyAt(int(std::lround(ox)), int(std::lround(oy))) == destBody) {
                                already = true; break;
                            }
                        }
                        if (!already) {
                            for (const auto& m : migrations_) {
                                if (m.toBody == destBody && m.species == a.species && !m.extinct()) {
                                    already = true; break;
                                }
                            }
                        }
                        if (!already) {
                            migrations_.push_back({a.originBody, destBody, a.species, tickCount_, tickCount_, tickCount_, 0, 0, {}});
                            recordHistory(destBody, HistoryCategory::Life,
                                          "germ:" + std::to_string(static_cast<int>(a.species)),
                                          std::string(speciesSpec(a.species).name) + " arrived from " + bodyNameForId(a.originBody),
                                          float(iwx), float(iwy));
                        }
                        a.originBody = destBody;
                    }
                }
            }
        }

        // Helper: follow a carrying Balloon's dangling string bottom smoothly (no vibration or phantom pop velocity!)
        auto followTangledBalloon = [&]() -> bool {
            Organism* bal = findOrganism(a.tangledBalloonId);
            if (!bal || !bal->alive || bal->body.empty()) {
                a.tangledBalloonId = 0;
                // Dampen Balloon cruise speed on pop/release so animal drops gently instead of slingshotting!
                a.vx *= 0.22f;
                a.vy *= 0.22f;
                const float spd = std::hypot(a.vx, a.vy);
                if (spd > 0.65f) { a.vx *= 0.65f / spd; a.vy *= 0.65f / spd; }
                return false;
            }
            const Particle* anchor = nullptr;
            if (!bal->balloonString.empty()) anchor = particles_.get(bal->balloonString.front());
            float targetX = wx, targetY = wy;
            if (!anchor) {
                double sx = 0.0, sy = 0.0; int cnt = 0;
                for (ParticleHandle bh : bal->body) {
                    if (const auto* bp = particles_.get(bh); bp && bp->lifeId == bal->id) {
                        sx += bp->x(); sy += bp->y(); ++cnt;
                    }
                }
                if (cnt == 0) {
                    a.tangledBalloonId = 0;
                    a.vx *= 0.22f; a.vy *= 0.22f;
                    return false;
                }
                targetX = float(sx / cnt) - a.ux * 3.5f;
                targetY = float(sy / cnt) - a.uy * 3.5f;
            } else {
                targetX = float(anchor->x()) + 0.5f - a.ux * 1.5f;
                targetY = float(anchor->y()) + 0.5f - a.uy * 1.5f;
            }
            // Smooth interpolation + keep on free layer (-1) matching escaped Balloon to prevent 1-px vibration!
            wx += (targetX - wx) * 0.42f;
            wy += (targetY - wy) * 0.42f;
            a.vx = bal->balloonVx * 0.25f;
            a.vy = bal->balloonVy * 0.25f;
            a.owner = -1;
            a.localX = std::clamp(wx, 1.0f, float(planetoid_.grid.width() - 2));
            a.localY = std::clamp(wy, 1.0f, float(planetoid_.grid.height() - 2));
            return true;
        };

        // FROZEN STATE: metabolism, aging, and all requirements are PAUSED while drifting/riding through space!
        if (a.frozen) {
            a.state = AnimalState::Frozen;
            a.airborne = true;
            if (a.tangledBalloonId != 0 && followTangledBalloon()) {
                continue;
            }
            const FieldSample gf = gravityAt(wx, wy);
            if (gf.strength > 0.0f) {
                a.vx += gf.x * 0.08f;
                a.vy += gf.y * 0.08f;
            }
            const float fspd = std::hypot(a.vx, a.vy);
            if (fspd > 4.5f) { a.vx *= 4.5f / fspd; a.vy *= 4.5f / fspd; }
            const float nwx = wx + a.vx, nwy = wy + a.vy;
            const int ncx = int(std::floor(nwx)), ncy = int(std::floor(nwy));
            if (planetoid_.grid.inBounds(ncx, ncy) && isAnimalPassable(particles_.get(planetoid_.grid.at(ncx, ncy)))) {
                wx = nwx; wy = nwy;
            } else {
                a.vx *= 0.25f; a.vy *= 0.25f;
            }
            setWorldPos(a, wx, wy);
            continue;
        }

        ++a.age;
        if (a.maxAge > 0 && a.age >= a.maxAge) { killAnimal(a, "Old age"); continue; }
        if (a.jumpCooldown > 0) --a.jumpCooldown;
        if (a.grazeAnimTimer > 0) --a.grazeAnimTimer;
        if (a.hurtFlashTimer > 0) --a.hurtFlashTimer;
        if (a.attackCooldown > 0) --a.attackCooldown;
        if (a.giveUpCooldown > 0) --a.giveUpCooldown;

        // 1. Update local gravity & orientation smoothly every tick (prevents 45° corner angle snaps!)
        const FieldSample g = gravityAt(wx, wy);
        if (g.strength > 0.0f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            const float tux = -g.x / gm;
            const float tuy = -g.y / gm;
            const float nx = a.ux + (tux - a.ux) * 0.14f;
            const float ny = a.uy + (tuy - a.uy) * 0.14f;
            const float nm = std::hypot(nx, ny);
            if (nm > 1e-4f) { a.ux = nx / nm; a.uy = ny / nm; }
            else { a.ux = tux; a.uy = tuy; }
        }
        const float ux = a.ux, uy = a.uy;
        const float tx = -uy, ty = ux;

        // If tangled to a rising Balloon (still inside first gravity radius), ride it upward into space!
        if (a.tangledBalloonId != 0) {
            if (followTangledBalloon()) {
                a.state = AnimalState::Tangled;
                a.airborne = true;
                continue;
            }
        }

        // 2. Per-tick hazard, burial, and thermal interaction (blast impulse already handled in 0a above)

        // 2b. Balloon String Tangling (0.30.5): walking/flying past a tethered Balloon string has a
        //     25% chance to tangle the animal, snapping the string below it and lifting it into space!
        if (!as.aquaticOnly && a.tangledBalloonId == 0 && ((a.age + int(a.id * 7U)) % 12) == 0) {
            bool tangledNow = false;
            for (int dy = -2; dy <= 2 && !tangledNow; ++dy) {
                for (int dx = -2; dx <= 2 && !tangledNow; ++dx) {
                    const int sx = iwx + dx, sy = iwy + dy;
                    if (!planetoid_.grid.inBounds(sx, sy)) continue;
                    const ParticleHandle sh = planetoid_.grid.at(sx, sy);
                    const auto* sq = particles_.get(sh);
                    if (!sq || sq->material != Material::Plastic || sq->lifeId == 0 || sq->aux0 != 0) continue;
                    if (static_cast<SpeciesId>(sq->lifeSpecies) != SpeciesId::Balloon) continue;
                    Organism* bal = findOrganism(sq->lifeId);
                    if (!bal || !bal->alive || !bal->balloonTethered || !bal->balloonBulbBuilt) continue;
                    // Only 1 animal per Balloon!
                    bool alreadyCarrying = false;
                    for (const auto& oa : animals_) {
                        if (oa.alive && oa.tangledBalloonId == bal->id) { alreadyCarrying = true; break; }
                    }
                    if (alreadyCarrying) continue;
                    if ((rng_() % 100U) < 25U) {
                        // Find break index along balloonString and snap everything below the animal!
                        std::size_t breakIdx = 0;
                        int bestD2 = 999999;
                        for (std::size_t si = 0; si < bal->balloonString.size(); ++si) {
                            if (bal->balloonString[si] == sh) { breakIdx = si; break; }
                            if (const auto* sp = particles_.get(bal->balloonString[si])) {
                                const int d2 = (sp->x() - sx) * (sp->x() - sx) + (sp->y() - sy) * (sp->y() - sy);
                                if (d2 < bestD2) { bestD2 = d2; breakIdx = si; }
                            }
                        }
                        for (std::size_t i = 0; i <= breakIdx && i < bal->balloonString.size(); ++i) {
                            const ParticleHandle eh = bal->balloonString[i];
                            if (auto* ep = particles_.get(eh); ep && ep->lifeId == bal->id) {
                                ep->lifeId = 0;
                                ep->lifeSpecies = 0;
                                eraseAt(ep->x(), ep->y());
                            }
                        }
                        if (breakIdx + 1 < bal->balloonString.size()) {
                            bal->balloonString.erase(bal->balloonString.begin(),
                                                     bal->balloonString.begin() + static_cast<std::ptrdiff_t>(breakIdx + 1));
                        } else {
                            bal->balloonString.clear();
                        }
                        std::erase_if(bal->body, [&](ParticleHandle h) {
                            const auto* p = particles_.get(h);
                            return !p || p->lifeId != bal->id;
                        });
                        for (ParticleHandle h : bal->body) {
                            if (auto* p = particles_.get(h); p && p->lifeId == bal->id && p->owner != -1) {
                                planetoid_.grid.transfer(*p, h, -1);
                            }
                        }
                        bal->balloonTethered = false;
                        bal->mature = true;
                        bal->balloonVx = ux * 0.55f;
                        bal->balloonVy = uy * 0.55f;
                        a.tangledBalloonId = bal->id;
                        a.state = AnimalState::Tangled;
                        a.airborne = true;
                        tangledNow = true;
                    }
                }
            }
            if (tangledNow) continue;
        }

        const auto fp = animalFootprintCells(a);
        int blockedCells = 0;
        double tempSum = 0.0;
        int tempCnt = 0;
        bool hitHazard = false;
        for (const Cell& c : fp) {
            const auto* p = particles_.get(planetoid_.grid.at(c.x, c.y));
            if (!p) continue;
            tempSum += p->temperature;
            ++tempCnt;
            if (isInstantHazard(p->material) &&
                !((a.species == SpeciesId::SolarMoth || a.species == SpeciesId::Scarab) &&
                  (p->material == Material::Plasma || p->material == Material::Fire))) {
                hitHazard = true; break;
            }
            if (!isAnimalPassable(p)) ++blockedCells;
        }
        if (hitHazard) { killAnimal(a, "Burned/Dissolved"); continue; }
        {
            const int gx = int(std::floor(wx - ux)), gy = int(std::floor(wy - uy));
            if (planetoid_.grid.inBounds(gx, gy)) {
                if (const auto* gp = particles_.get(planetoid_.grid.at(gx, gy))) {
                    tempSum += gp->temperature;
                    ++tempCnt;
                }
            }
        }
        if (tempCnt > 0) {
            const float envT = float(tempSum / double(tempCnt));
            a.temperature += (envT - a.temperature) * 0.25f;
        }
        if (a.species == SpeciesId::Scarab) {
            if (a.temperature > 10500.0f) {
                killAnimal(a, "Thermal shock");
                continue;
            }
        } else if (a.species == SpeciesId::SolarMoth || a.species == SpeciesId::Astrophage) {
            if (a.temperature > 6500.0f) {
                killAnimal(a, "Thermal shock");
                continue;
            }
        } else if (a.temperature > 110.0f || a.temperature < -60.0f) {
            killAnimal(a, "Thermal shock");
            continue;
        }

        if (!fp.empty() && blockedCells >= int(fp.size())) {
            bool escaped = false;
            const int maxUp = (a.species == SpeciesId::Scarab) ? 8 : (a.species == SpeciesId::SolarMoth || a.species == SpeciesId::Astrophage) ? 4 : 2;
            for (int up = 1; up <= maxUp && !escaped; ++up) {
                const float nwx = wx + ux * float(up), nwy = wy + uy * float(up);
                const int nx = int(std::floor(nwx)), ny = int(std::floor(nwy));
                if (planetoid_.grid.inBounds(nx, ny) && isAnimalPassable(particles_.get(planetoid_.grid.at(nx, ny)))) {
                    wx = nwx; wy = nwy;
                    setWorldPos(a, wx, wy);
                    a.buriedTicks = 0;
                    escaped = true;
                }
            }
            const int buryLimit = (a.species == SpeciesId::SolarMoth || a.species == SpeciesId::Scarab || a.species == SpeciesId::Astrophage) ? 24 : 4;
            if (!escaped && a.species != SpeciesId::Scarab && ++a.buriedTicks >= buryLimit) { killAnimal(a, "Crushed/Buried"); continue; }
        } else {
            a.buriedTicks = 0;
        }

        // 3. Hunger (doubles as Hit Points!) — lifted inside a powered Sanctuary!
        const int maxH = spec.metabolism.maxHungerTicks;
        const bool inSanctuary = !sanctuaryFields_.empty() && inActiveSanctuary(iwx, iwy);
        if (inSanctuary) {
            a.hungerTimer = std::max(a.hungerTimer, maxH);
            a.hasFed = true;
        } else {
            if (--a.hungerTimer <= 0) { killAnimal(a, "Starvation"); continue; }
        }

        // 4. Requirements check every 8 ticks (Temp, Nearby O2)
        if (((a.age + int(a.id)) & 7) == 0) {
            const bool tempOk = inSanctuary || (a.temperature >= spec.requirements[0].minTemp &&
                                                a.temperature <= spec.requirements[0].maxTemp);
            a.reqMet[0] = tempOk;
            if (tempOk) a.reqTimers[0] = std::min(spec.requirements[0].maxTicks, a.reqTimers[0] + 16);
            else a.reqTimers[0] = std::max(0, a.reqTimers[0] - 8);

            bool req1Ok = inSanctuary || (spec.requirementCount < 2);
            if (!req1Ok) {
                const int r1 = std::max(1, spec.requirements[1].radius);
                const int r2 = r1 * r1;
                for (int dy = -r1; dy <= r1 && !req1Ok; ++dy) {
                    for (int dx = -r1; dx <= r1 && !req1Ok; ++dx) {
                        if (dx * dx + dy * dy > r2) continue;
                        const int nx = iwx + dx, ny = iwy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->membraneId == 0) {
                            if (as.aquaticOnly) {
                                if (q->material == Material::Water || q->material == Material::Brine) req1Ok = true;
                            } else if (q->material == Material::Oxygen) {
                                req1Ok = true;
                            }
                        }
                    }
                }
            }
            a.reqMet[1] = req1Ok;
            if (spec.requirementCount >= 2) {
                if (req1Ok) a.reqTimers[1] = std::min(spec.requirements[1].maxTicks, a.reqTimers[1] + 16);
                else a.reqTimers[1] = std::max(0, a.reqTimers[1] - 8);
            }

            if (a.reqTimers[0] <= 0) { killAnimal(a, spec.requirements[0].label); continue; }
            if (spec.requirementCount >= 2 && a.reqTimers[1] <= 0) { killAnimal(a, spec.requirements[1].label); continue; }
        }

        // 5. Respiration: breathe O2 -> exhale CO2 (non-aquatic animals)
        if (!as.aquaticOnly && --a.breathTimer <= 0) {
            a.breathTimer = 220 + int(rng_() % 100U);
            bool breathed = false;
            for (int dy = -10; dy <= 10 && !breathed; ++dy) {
                for (int dx = -10; dx <= 10 && !breathed; ++dx) {
                    if (dx * dx + dy * dy > 100) continue;
                    const int nx = iwx + dx, ny = iwy + dy;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const ParticleHandle oh = planetoid_.grid.at(nx, ny);
                    if (!oh) continue;
                    if (auto* op = particles_.get(oh);
                        op && op->material == Material::Oxygen && op->lifeId == 0 && op->membraneId == 0) {
                        op->material = Material::CO2;
                        op->mass = defaultParticleMass(Material::CO2);
                        planetoid_.grid.layer(op->owner).replace(op->local.x, op->local.y, oh, Material::CO2);
                        planetoid_.grid.disturb(nx, ny, op->owner);
                        ++visualRevision_;
                        breathed = true;
                    }
                }
            }
        }

        // 5b. Adult excretion (80% Soil, 20% Water) for mammals (not Bees!)
        if (!as.diesToRot && a.adult && a.excreteCredits > 0 && --a.excreteTimer <= 0) {
            a.excreteTimer = 180 + int(rng_() % 140U);
            const Material dropMat = ((rng_() % 100U) < 80U) ? Material::Soil : Material::Water;
            const int ex = int(std::floor(wx - tx * float(a.facing) * (float(len) * 0.45f)));
            const int ey = int(std::floor(wy - ty * float(a.facing) * (float(len) * 0.45f)));
            bool placed = false;
            for (int r = 0; r <= 2 && !placed; ++r) {
                for (int dy = -r; dy <= r && !placed; ++dy) {
                    for (int dx = -r; dx <= r && !placed; ++dx) {
                        if (r > 0 && std::abs(dx) != r && std::abs(dy) != r) continue;
                        const int nx = ex + dx, ny = ey + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                            const auto* oq = particles_.get(occ);
                            if (!oq || !isFreeGas(*oq)) continue;
                            displaceFreeGasAt(nx, ny, dropMat);
                            if (planetoid_.grid.at(nx, ny)) continue;
                        }
                        if (spawn(dropMat, nx, ny)) {
                            setTemperature(nx, ny, a.temperature);
                            --a.excreteCredits;
                            placed = true;
                        }
                    }
                }
            }
        }

        // 6. Growth (Baby -> Adult) & Reproduction (strictly requires actual feeding — no zombie reproduction!)
        if (!a.adult) {
            if (a.hasFed) {
                a.growTimer -= (a.hungerTimer > maxH / 2) ? 2 : 1;
                if (a.growTimer <= 0) { a.adult = true; ++visualRevision_; }
            }
        } else if (a.species != SpeciesId::SolarMoth && a.species != SpeciesId::Scarab &&
                   a.species != SpeciesId::Astrophage &&
                   a.hasFed && a.hungerTimer > int(float(maxH) * 0.65f) && a.reqMet[0] && a.reqMet[1]) {
            if (--a.reproTimer <= 0) {
                a.reproTimer = spec.reproMinTicks + int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                int nearbySame = 0;
                for (const auto& other : animals_) {
                    if (!other.alive || other.species != a.species) continue;
                    float ox = 0.0f, oy = 0.0f;
                    animalWorldPos(other, ox, oy);
                    if ((ox - wx) * (ox - wx) + (oy - wy) * (oy - wy) <= 44.0f * 44.0f) ++nearbySame;
                }
                if (nearbySame < as.localPopCap) {
                    const int bx = int(std::floor(wx));
                    const int by = int(std::floor(wy));
                    const SpeciesId childSp = a.species;
                    a.hungerTimer = std::max(400, a.hungerTimer - 700);
                    a.hasFed = false; // Must eat again before birthing another baby!
                    if (!spawnAnimal(childSp, bx, by, false)) {
                        animals_[ai].hungerTimer = std::min(maxH, animals_[ai].hungerTimer + 700);
                        animals_[ai].hasFed = true;
                    }
                    continue;
                }
            }
        }

        // --- 0.39.6 ASTROPHAGE BRANCH: spacefaring solar microbe that orbits stars absorbing solar
        //     radiation (stifling output in large swarms), propels itself by firing red photons (652 nm)
        //     from its light energy bank, and migrates to CO2 atmospheres to divide! ---
        if (a.species == SpeciesId::Astrophage) {
            if (a.astrophageThrustCooldown > 0) --a.astrophageThrustCooldown;
            if (a.astrophageScanCooldown > 0) --a.astrophageScanCooldown;
            if (a.reproTimer > 0) --a.reproTimer;
            a.walkPhase = static_cast<std::uint8_t>((a.age / 5) & 3U);

            // Vulnerable to Plasma jets (e.g., proactive Flare Coral defense!): check 4 px radius every 2 ticks!
            if (((a.age + int(a.id)) & 1) == 0) {
                bool hitPlasma = false;
                for (int dy = -4; dy <= 4 && !hitPlasma; dy += 2) {
                    for (int dx = -4; dx <= 4 && !hitPlasma; dx += 2) {
                        if (dx * dx + dy * dy > 16) continue;
                        const int nx = iwx + dx, ny = iwy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                            q && q->material == Material::Plasma) {
                            hitPlasma = true;
                        }
                    }
                }
                if (hitPlasma) {
                    killAnimal(a, "Vaporized by solar flare");
                    continue;
                }
            }

            // Locate nearest star and target CO2 planet (or nearest planet for limb-clearance).
            const auto& grids = planetoid_.field.grids;
            int starIdx = -1, targetPlanetIdx = -1, nearPlanetIdx = -1;
            float bestStarD2 = 2600.0f * 2600.0f;
            float bestNearPlanetD2 = 600.0f * 600.0f;
            Vec2 starPos{}, targetPlanetPos{}, nearPlanetPos{};
            float starBodyR = 10.0f, targetPlanetR = 36.0f, nearPlanetR = 36.0f;

            for (int gi = 0; gi < int(grids.size()); ++gi) {
                const auto& g = grids[gi];
                if (!g.natural() || g.rail.strength <= 0.0f || g.isWhiteHole) continue;
                const Vec2 gp = g.position();
                const float d2 = (gp.x - wx) * (gp.x - wx) + (gp.y - wy) * (gp.y - wy);
                if (isStarGravityGrid(g)) {
                    if (d2 < bestStarD2) {
                        bestStarD2 = d2;
                        starIdx = gi;
                        starPos = gp;
                        starBodyR = std::clamp(std::sqrt(std::max(16.0f, g.mass() / (34.0f * 3.14159f))), 4.0f, 36.0f);
                    }
                } else {
                    const float pR = std::clamp(g.inner() * 0.52f, 16.0f, 240.0f);
                    if (a.astrophageTargetBody != 0 && g.body == a.astrophageTargetBody) {
                        targetPlanetIdx = gi;
                        targetPlanetPos = gp;
                        targetPlanetR = pR;
                    }
                    if (d2 < bestNearPlanetD2) {
                        bestNearPlanetD2 = d2;
                        nearPlanetIdx = gi;
                        nearPlanetPos = gp;
                        nearPlanetR = pR;
                    }
                }
            }

            // Gentle fallback solar trickle only when radiation is disabled in sandbox settings.
            if (!settings_.radiationEnabled && starIdx >= 0 &&
                bestStarD2 <= (starBodyR + 55.0f) * (starBodyR + 55.0f) && ((a.age + int(a.id)) % 12) == 0) {
                a.astrophageEnergy = std::min(100.0f, a.astrophageEnergy + 2.5f);
                a.hungerTimer = std::min(maxH, a.hungerTimer + 120);
                a.hasFed = true;
            }

            // Helper: probe whether a non-star planet has CO2 anywhere in its atmosphere (24 radial rays across full inner shell!).
            auto planetHasCO2 = [&](int gi) -> bool {
                const auto& g = grids[gi];
                const Vec2 gp = g.position();
                const float rMin = std::max(8.0f, g.inner() * 0.25f);
                const float rMax = std::max(rMin + 24.0f, g.inner() * 1.15f);
                const float step = std::max(3.0f, (rMax - rMin) / 22.0f);
                for (int k = 0; k < 24; ++k) {
                    const float ang = (2.0f * std::numbers::pi_v<float> * float(k)) / 24.0f;
                    const float ca = std::cos(ang), sa = std::sin(ang);
                    for (float rr = rMin; rr <= rMax; rr += step) {
                        const int sx = int(std::lround(gp.x + ca * rr));
                        const int sy = int(std::lround(gp.y + sa * rr));
                        if (!planetoid_.grid.inBounds(sx, sy)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(sx, sy));
                            q && q->material == Material::CO2) {
                            return true;
                        }
                    }
                }
                return false;
            };

            // Phase transitions:
            //   0 = SeekingStar, 1 = FeedingAtStar, 2 = MigratingToCO2, 3 = BreedingInCO2
            if (a.mothPhase == 0) {
                if (starIdx >= 0 && bestStarD2 <= (starBodyR + 50.0f) * (starBodyR + 50.0f)) {
                    a.mothPhase = 1;
                    a.mothPhaseTimer = 180;
                }
            } else if (a.mothPhase == 1) {
                if (starIdx < 0 || bestStarD2 > (starBodyR + 95.0f) * (starBodyR + 95.0f)) {
                    a.mothPhase = 0;
                } else if (a.astrophageEnergy >= 75.0f && a.reproTimer <= 0 && a.astrophageScanCooldown <= 0) {
                    a.astrophageScanCooldown = 60 + int(rng_() % 30U);
                    // Find nearest non-star planet with CO2 atmosphere within 2200 px!
                    int bestCO2Idx = -1;
                    float bestCO2D2 = 2200.0f * 2200.0f;
                    for (int gi = 0; gi < int(grids.size()); ++gi) {
                        if (gi == starIdx || isStarGravityGrid(grids[gi])) continue;
                        if (!grids[gi].natural() || grids[gi].rail.strength <= 0.0f || grids[gi].isWhiteHole) continue;
                        const Vec2 gp = grids[gi].position();
                        const float d2 = (gp.x - wx) * (gp.x - wx) + (gp.y - wy) * (gp.y - wy);
                        if (d2 < bestCO2D2 && planetHasCO2(gi)) {
                            bestCO2D2 = d2;
                            bestCO2Idx = gi;
                        }
                    }
                    if (bestCO2Idx >= 0) {
                        a.astrophageTargetBody = grids[bestCO2Idx].body;
                        targetPlanetIdx = bestCO2Idx;
                        targetPlanetPos = grids[bestCO2Idx].position();
                        targetPlanetR = std::clamp(grids[bestCO2Idx].inner() * 0.52f, 16.0f, 240.0f);
                        a.mothPhase = 2; // MigratingToCO2!
                    }
                }
            } else if (a.mothPhase == 2) {
                if (targetPlanetIdx < 0 || a.astrophageEnergy < 12.0f) {
                    a.astrophageTargetBody = 0;
                    a.mothPhase = 0;
                } else {
                    const float pd2 = (targetPlanetPos.x - wx) * (targetPlanetPos.x - wx) +
                                      (targetPlanetPos.y - wy) * (targetPlanetPos.y - wy);
                    const float enterR = std::max(targetPlanetR + 40.0f, grids[targetPlanetIdx].inner() * 0.90f);
                    if (pd2 <= enterR * enterR) {
                        a.mothPhase = 3; // BreedingInCO2!
                        a.mothPhaseTimer = 750;
                    }
                }
            } else { // Phase 3: BreedingInCO2
                if (--a.mothPhaseTimer <= 0 || targetPlanetIdx < 0 || a.astrophageEnergy < 15.0f) {
                    a.astrophageTargetBody = 0;
                    a.mothPhase = 0;
                } else if (a.astrophageEnergy >= 35.0f && ((a.age + int(a.id)) & 3) == 0) {
                    // Look for a CO2 pixel within 12 px to consume and divide!
                    int co2X = -1, co2Y = -1;
                    for (int dy = -12; dy <= 12 && co2X < 0; dy += 2) {
                        for (int dx = -12; dx <= 12 && co2X < 0; dx += 2) {
                            if (dx * dx + dy * dy > 144) continue;
                            const int nx = iwx + dx, ny = iwy + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                q && q->material == Material::CO2) {
                                co2X = nx; co2Y = ny;
                            }
                        }
                    }
                    if (co2X >= 0 && eraseAt(co2X, co2Y)) {
                        a.astrophageEnergy = std::max(0.0f, a.astrophageEnergy - 35.0f);
                        a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                        a.hasFed = true;
                        a.reproTimer = spec.reproMinTicks +
                            int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                        a.astrophageTargetBody = 0;
                        a.mothPhase = 0; // Return to star to recharge!

                        int systemCount = 0;
                        for (const auto& other : animals_) {
                            if (!other.alive || other.species != SpeciesId::Astrophage) continue;
                            float ox = 0.0f, oy = 0.0f;
                            animalWorldPos(other, ox, oy);
                            if ((ox - wx) * (ox - wx) + (oy - wy) * (oy - wy) <= 1400.0f * 1400.0f) ++systemCount;
                        }
                        if (systemCount < as.localPopCap) {
                            spawnAnimal(SpeciesId::Astrophage, iwx, iwy, true);
                            continue; // animals_ may have reallocated!
                        }
                    }
                }
            }

            // Compute steering vector & red-photon exhaust propulsion!
            float steerX = 0.0f, steerY = 0.0f;
            float maxSpd = 0.42f;
            int attachOwner = -1;
            const float orbitDir = (a.id & 1U) ? 1.0f : -1.0f;
            const float flutter = std::sin(float(a.age) * 0.06f + float(a.id % 19U));
            bool activeThrust = false;

            if (a.mothPhase == 0 && starIdx >= 0) {
                // Seeking Star: climb radially out of a planet first if just launched from CO2 atmo!
                bool liftingOff = false;
                if (nearPlanetIdx >= 0) {
                    const float px = wx - nearPlanetPos.x, py = wy - nearPlanetPos.y;
                    const float pd = std::max(1.0f, std::hypot(px, py));
                    if (pd < nearPlanetR + 30.0f) {
                        steerX = (px / pd) * 0.56f;
                        steerY = (py / pd) * 0.56f;
                        maxSpd = 0.56f;
                        liftingOff = true;
                        activeThrust = true;
                    }
                }
                if (!liftingOff) {
                    const float dx = starPos.x - wx, dy = starPos.y - wy;
                    const float d = std::max(1.0f, std::hypot(dx, dy));
                    steerX = (dx / d) * 0.62f;
                    steerY = (dy / d) * 0.62f;
                    maxSpd = 0.62f;
                    activeThrust = (d > starBodyR + 30.0f);
                }
                a.state = AnimalState::Flying;
            } else if (a.mothPhase == 1 && starIdx >= 0) {
                // Feeding at Star: orbit in a staggered shell around the corona!
                const float dx = wx - starPos.x, dy = wy - starPos.y;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                const float rx = dx / d, ry = dy / d;
                if (d < grids[starIdx].inner()) attachOwner = starIdx;
                const float desiredR = starBodyR + 10.0f + float(a.id % 5U) * 3.8f + flutter * 2.2f;
                const float radialErr = std::clamp((desiredR - d) * 0.08f, -0.32f, 0.42f);
                const float tang = orbitDir * 0.30f;
                steerX = rx * radialErr + (-ry) * tang;
                steerY = ry * radialErr + ( rx) * tang;
                maxSpd = 0.36f;
                activeThrust = (std::abs(desiredR - d) > 6.0f);
                a.state = AnimalState::Grazing;
            } else if (a.mothPhase == 2 && targetPlanetIdx >= 0) {
                // Migrating to CO2 planet: active Petrova-line photon-drive flight!
                const float dx = targetPlanetPos.x - wx, dy = targetPlanetPos.y - wy;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                steerX = (dx / d) * 0.66f;
                steerY = (dy / d) * 0.66f;
                maxSpd = 0.66f;
                activeThrust = true;
                a.state = AnimalState::Flying;
            } else if (a.mothPhase == 3 && targetPlanetIdx >= 0) {
                // Breeding in CO2: spiral gently down through the atmosphere from outer shell toward
                // the solid surface until contacting CO2 gas (bouncing cleanly off any solid rock!).
                const float dx = wx - targetPlanetPos.x, dy = wy - targetPlanetPos.y;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                const float rx = dx / d, ry = dy / d;
                if (d < grids[targetPlanetIdx].inner()) attachOwner = targetPlanetIdx;
                const float outerR = std::max(targetPlanetR + 18.0f, grids[targetPlanetIdx].inner() * 0.82f);
                const float innerR = std::max(12.0f, targetPlanetR * 0.65f);
                const float dipFrac = std::clamp(float(750 - a.mothPhaseTimer) / 420.0f, 0.0f, 1.0f);
                const float desiredR = outerR + (innerR - outerR) * dipFrac + flutter * 3.0f;
                const float radialErr = std::clamp((desiredR - d) * 0.08f, -0.32f, 0.36f);
                const float tang = orbitDir * 0.24f;
                steerX = rx * radialErr + (-ry) * tang;
                steerY = ry * radialErr + ( rx) * tang;
                maxSpd = 0.34f;
                activeThrust = (std::abs(desiredR - d) > 5.0f);
                a.state = AnimalState::SeekingFood;
            } else {
                const float ang = float(a.age) * 0.02f + float(a.id % 13U);
                steerX = std::cos(ang) * 0.22f;
                steerY = std::sin(ang) * 0.22f;
                maxSpd = 0.24f;
                a.state = AnimalState::Roaming;
            }

            // Photon-drive thrust: fire a visible red photon (652 nm) opposite the thrust/course vector!
            const float dvx = (steerX - a.vx) * 0.14f;
            const float dvy = (steerY - a.vy) * 0.14f;
            const float steerMag = std::hypot(steerX, steerY);
            if (a.astrophageEnergy >= 0.45f) {
                a.vx += dvx;
                a.vy += dvy;
                if (activeThrust && steerMag > 0.05f && a.astrophageThrustCooldown <= 0) {
                    a.astrophageEnergy = std::max(0.0f, a.astrophageEnergy - 0.16f);
                    a.astrophageThrustCooldown = 8 + int(rng_() % 5U);
                    a.grazeAnimTimer = 8; // bright crimson thrust-pulse on sprite!
                    if (settings_.radiationEnabled && photons_.size() < (MaxPhotonPixels * 85U) / 100U) {
                        const float thrustMag = std::hypot(dvx, dvy);
                        const float tx = (thrustMag > 0.02f) ? dvx : steerX;
                        const float ty = (thrustMag > 0.02f) ? dvy : steerY;
                        const float baseAng = std::atan2(-ty, -tx);
                        const float jitter = (float(int(rng_() % 21U) - 10) * 0.008f);
                        const float ex = std::cos(baseAng + jitter);
                        const float ey = std::sin(baseAng + jitter);
                        const int px = int(std::lround(wx + ex * 3.5f));
                        const int py = int(std::lround(wy + ey * 3.5f));
                        if (planetoid_.grid.inBounds(px, py)) {
                            spawnPhoton(px, py,
                                        double(ex) * settings_.photonSpeed,
                                        double(ey) * settings_.photonSpeed,
                                        652.0f, 0.65);
                        }
                    }
                }
            } else {
                // Out of light energy: gentle coast / minimal drift toward nearest star
                a.vx = a.vx * 0.96f + steerX * 0.02f;
                a.vy = a.vy * 0.96f + steerY * 0.02f;
            }

            const float curSpd = std::hypot(a.vx, a.vy);
            if (curSpd > maxSpd) { a.vx *= maxSpd / curSpd; a.vy *= maxSpd / curSpd; }

            float nwx = std::clamp(wx + a.vx, 2.0f, float(planetoid_.grid.width() - 3));
            float nwy = std::clamp(wy + a.vy, 2.0f, float(planetoid_.grid.height() - 3));
            const int nix = int(std::floor(nwx)), niy = int(std::floor(nwy));
            const Particle* np = planetoid_.grid.inBounds(nix, niy) ? particles_.get(planetoid_.grid.at(nix, niy)) : nullptr;
            if (np && !isFreeGas(*np) && !isSeedMaterial(np->material)) {
                // Bounce gently off solid surfaces / starstuff rather than burying
                const FieldSample gs = gravityAt(wx, wy);
                if (gs.strength > 0.0f) {
                    const float gm = std::max(1e-4f, std::hypot(gs.x, gs.y));
                    a.vx = -gs.x / gm * 0.36f;
                    a.vy = -gs.y / gm * 0.36f;
                } else {
                    a.vx = -a.vx * 0.5f;
                    a.vy = -a.vy * 0.5f;
                }
                nwx = wx; nwy = wy;
            }

            a.ux = 0.0f;
            a.uy = -1.0f;
            if (std::abs(a.vx) > 0.03f) a.facing = (a.vx > 0.0f) ? 1 : -1;

            a.owner = attachOwner;
            if (attachOwner >= 0 && attachOwner < int(grids.size()) && grids[attachOwner].local) {
                a.localX = nwx - float(grids[attachOwner].local->offset.x);
                a.localY = nwy - float(grids[attachOwner].local->offset.y);
            } else {
                a.owner = -1;
                a.localX = nwx;
                a.localY = nwy;
            }
            continue;
        }

        // --- 0.39.4 SOLAR SCARAB BRANCH: golden solar beetles scuttling on stars, eating stoked Starstuff
        //     (preferring Silicon > O > C > He), re-emitting lower-frequency light, jumping ship to more-stoked stars! ---
        if (a.species == SpeciesId::Astrophage) {
        // 0.39.6 Astrophage is microscopic and vanishes cleanly on death (never stokes stars!).
        ++visualRevision_;
        return;
    }
    if (a.species == SpeciesId::Scarab) {
            a.airborne = false;
            if (a.scarabJumpCooldown > 0) --a.scarabJumpCooldown;
            a.walkPhase = static_cast<std::uint8_t>((a.age / (a.scarabSteering || a.scarabTargetStar != 0 ? 2 : 5)) & 3U);

            const auto& grids = planetoid_.field.grids;
            int hostStarIdx = -1;
            float bestStarD2 = 2000.0f * 2000.0f;
            Vec2 hostStarPos{};
            float hostStarR = 10.0f;
            for (int gi = 0; gi < int(grids.size()); ++gi) {
                if (!isStarGravityGrid(grids[gi])) continue;
                const Vec2 gp = grids[gi].position();
                const float d2 = (gp.x - wx) * (gp.x - wx) + (gp.y - wy) * (gp.y - wy);
                if (d2 < bestStarD2) {
                    bestStarD2 = d2;
                    hostStarIdx = gi;
                    hostStarPos = gp;
                    hostStarR = std::clamp(std::sqrt(std::max(16.0f, grids[gi].mass() / (34.0f * 3.14159f))), 4.0f, 36.0f);
                }
            }
            const bool onHostStar = (hostStarIdx >= 0 && bestStarD2 <= (hostStarR + 28.0f) * (hostStarR + 28.0f));

            // 1. Hunger hysteresis for star pushing: pushing costs heavy energy (-20 hunger/tick)
            //    and pauses solar-light grazing while wings are busy pushing, so tired Scarabs (<35% hunger)
            //    organically pause to recharge on light until >=78% hunger!
            if (a.scarabSteering) {
                a.hungerTimer = std::max(1, a.hungerTimer - 20);
            }
            if (!a.scarabTired && a.hungerTimer < int(float(maxH) * 0.35f)) {
                a.scarabTired = true;
                a.scarabSteering = false;
            } else if (a.scarabTired && a.hungerTimer >= int(float(maxH) * 0.78f)) {
                a.scarabTired = false;
            }

            // Absorb solar radiation (visible/UV/X-ray/near-IR) & re-emit at lower frequency (red/IR) when not pushing!
            if (!a.scarabSteering && a.hungerTimer < maxH - 220 && ((a.age + int(a.id)) & 3) == 0) {
                int eaten = 0;
                const float speed = std::max(4.0f, float(settings_.photonSpeed));
                for (std::size_t pi = 0; pi < photons_.size() && eaten < 3; ) {
                    const auto& ph = photons_[pi];
                    if (!ph.isNeutron && ph.wavelength < 2200.0f &&
                        std::abs(ph.x - wx) <= 18.0f && std::abs(ph.y - wy) <= 18.0f) {
                        const float pdx = ph.x - wx, pdy = ph.y - wy;
                        if (pdx * pdx + pdy * pdy <= 324.0f) {
                            const double wlNew = std::clamp(double(ph.wavelength) * 2.1, 760.0, 3200.0);
                            const double wtNew = std::max(0.25, ph.weight * 0.65);
                            const float ang = float(rng_() % 360U) * 0.0174532925f;
                            photons_[pi] = photons_.back();
                            photons_.pop_back();
                            spawnPhoton(int(std::lround(wx)), int(std::lround(wy)),
                                        std::cos(ang) * speed, std::sin(ang) * speed, wlNew, wtNew);
                            a.hungerTimer = std::min(maxH, a.hungerTimer + 220);
                            a.hasFed = true;
                            ++eaten;
                            continue;
                        }
                    }
                    ++pi;
                }
                if (eaten == 0 && onHostStar && ((a.age + int(a.id)) % 36) == 0) {
                    a.hungerTimer = std::min(maxH, a.hungerTimer + 180);
                    a.hasFed = true;
                }
            }

            // 2. Favorite food: ALWAYS eagerly eat stoked Starstuff (He..Si, preferring Si > O > C > He)
            //    whenever the dedicated breeding fuel bar (scarabFuelCharge, 0..100) isn't full —
            //    even if Hunger is already full from solar light!
            if (onHostStar && a.scarabTargetStar == 0 && ((a.age + int(a.id * 5U)) % 32) == 0 &&
                (a.scarabFuelCharge < 100 || a.hungerTimer < maxH - 800)) {
                const int approxStarPx = int(grids[hostStarIdx].mass() / 34.0f);
                if (approxStarPx > 34) {
                    int bestStage = 0;
                    int bestX = -1, bestY = -1;
                    int bestD2 = 13 * 13 + 1;
                    for (int dy = -12; dy <= 12; ++dy) {
                        for (int dx = -12; dx <= 12; ++dx) {
                            const int d2 = dx * dx + dy * dy;
                            if (d2 > 144) continue;
                            const int nx = iwx + dx, ny = iwy + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                            if (!q || !q->alive || q->material != Material::Starstuff) continue;
                            if (q->aux1 >= static_cast<int>(StarFuel::Helium) &&
                                q->aux1 <= static_cast<int>(StarFuel::Silicon)) {
                                if (q->aux1 > bestStage || (q->aux1 == bestStage && d2 < bestD2)) {
                                    bestStage = q->aux1;
                                    bestD2 = d2;
                                    bestX = nx;
                                    bestY = ny;
                                }
                            }
                        }
                    }
                    if (bestX >= 0 && eraseAt(bestX, bestY)) {
                        const int chargeGain = (bestStage == static_cast<int>(StarFuel::Silicon)) ? 45
                                             : (bestStage == static_cast<int>(StarFuel::Oxygen))  ? 38
                                             : (bestStage == static_cast<int>(StarFuel::Carbon))  ? 32 : 25;
                        a.scarabFuelCharge = std::min(100, a.scarabFuelCharge + chargeGain);
                        a.scarabFedStoked = (a.scarabFuelCharge >= 100);
                        a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                        a.hasFed = true;
                        a.grazeAnimTimer = 28;
                    }
                }
            }

            // 3. Breeding on star: strictly requires full Stoked Fuel breeding bar (scarabFuelCharge >= 100)!
            if (onHostStar && a.scarabTargetStar == 0 && a.adult && a.scarabFuelCharge >= 100 &&
                a.hungerTimer > int(float(maxH) * 0.50f) && --a.reproTimer <= 0) {
                a.reproTimer = spec.reproMinTicks +
                    int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                int starScarabs = 0;
                for (const auto& other : animals_) {
                    if (!other.alive || other.species != SpeciesId::Scarab) continue;
                    float ox = 0.0f, oy = 0.0f;
                    animalWorldPos(other, ox, oy);
                    const float od2 = (ox - hostStarPos.x) * (ox - hostStarPos.x) + (oy - hostStarPos.y) * (oy - hostStarPos.y);
                    if (od2 <= (hostStarR + 55.0f) * (hostStarR + 55.0f)) ++starScarabs;
                }
                if (starScarabs < as.localPopCap) {
                    const int bx = int(std::floor(wx)), by = int(std::floor(wy));
                    a.hungerTimer = std::max(600, a.hungerTimer - 900);
                    a.scarabFuelCharge = 0;
                    a.scarabFedStoked = false;
                    if (!spawnAnimal(SpeciesId::Scarab, bx, by, false)) {
                        animals_[ai].hungerTimer = std::min(maxH, animals_[ai].hungerTimer + 900);
                        animals_[ai].scarabFuelCharge = 100;
                        animals_[ai].scarabFedStoked = true;
                    }
                    continue;
                }
            }

            // 4. Jump ship to a nearby star with MORE stoked Starstuff (He..Si) — slower than Solar Moth,
            //    and capped so NOT all Scarabs abandon the current star!
            if (onHostStar && a.scarabTargetStar == 0 && a.scarabJumpCooldown <= 0 &&
                ((a.age + int(a.id * 11U)) % 120) == 0) {
                int onThisStar = 0, alreadyJumping = 0;
                for (const auto& other : animals_) {
                    if (!other.alive || other.species != SpeciesId::Scarab) continue;
                    if (other.scarabTargetStar != 0) { ++alreadyJumping; continue; }
                    float ox = 0.0f, oy = 0.0f;
                    animalWorldPos(other, ox, oy);
                    const float od2 = (ox - hostStarPos.x) * (ox - hostStarPos.x) + (oy - hostStarPos.y) * (oy - hostStarPos.y);
                    if (od2 <= (hostStarR + 36.0f) * (hostStarR + 36.0f)) ++onThisStar;
                }
                if (onThisStar >= 2 && alreadyJumping * 2 < onThisStar) {
                    auto countStoked = [&](const GravityGrid& g) {
                        int cnt = 0;
                        const Vec2 gp = g.position();
                        const int r = std::clamp(int(std::sqrt(std::max(16.0f, g.mass() / (34.0f * 3.14159f)))) + 4, 8, 42);
                        const int gcx = int(std::lround(gp.x)), gcy = int(std::lround(gp.y));
                        for (int dy = -r; dy <= r; dy += 2) {
                            for (int dx = -r; dx <= r; dx += 2) {
                                if (dx * dx + dy * dy > r * r) continue;
                                if (!planetoid_.grid.inBounds(gcx + dx, gcy + dy)) continue;
                                if (const auto* q = particles_.get(planetoid_.grid.at(gcx + dx, gcy + dy));
                                    q && q->material == Material::Starstuff &&
                                    q->aux1 >= static_cast<int>(StarFuel::Helium) &&
                                    q->aux1 <= static_cast<int>(StarFuel::Silicon)) {
                                    ++cnt;
                                }
                            }
                        }
                        return cnt;
                    };
                    const int myStoked = countStoked(grids[hostStarIdx]);
                    std::uint64_t bestTargetBody = 0;
                    int bestStoked = myStoked + 2;
                    for (int gi = 0; gi < int(grids.size()); ++gi) {
                        if (gi == hostStarIdx || !isStarGravityGrid(grids[gi])) continue;
                        const Vec2 gp = grids[gi].position();
                        const float d2 = (gp.x - hostStarPos.x) * (gp.x - hostStarPos.x) + (gp.y - hostStarPos.y) * (gp.y - hostStarPos.y);
                        if (d2 > 1400.0f * 1400.0f) continue;
                        const int st = countStoked(grids[gi]);
                        if (st > bestStoked) { bestStoked = st; bestTargetBody = grids[gi].body; }
                    }
                    if (bestTargetBody != 0 && (rng_() % 100U) < 28U) {
                        a.scarabTargetStar = bestTargetBody;
                        a.scarabJumpCooldown = 600;
                        a.scarabSteering = false;
                    }
                }
            }

            // 5. Movement: slow interstellar jump-ship flight OR brisk surface scuttling around host star!
            float steerX = 0.0f, steerY = 0.0f;
            float maxSpd = 0.34f;
            int attachOwner = -1;
            const auto isClearCell = [&](float qx, float qy) {
                const int ix = int(std::floor(qx)), iy = int(std::floor(qy));
                if (!planetoid_.grid.inBounds(ix, iy)) return false;
                const ParticleHandle h = planetoid_.grid.at(ix, iy);
                if (!h) return true;
                const auto* q = particles_.get(h);
                return !q || isFreeGas(*q);
            };

            if (a.scarabTargetStar != 0) {
                int tgtIdx = -1;
                for (int gi = 0; gi < int(grids.size()); ++gi) {
                    if (grids[gi].body == a.scarabTargetStar && isStarGravityGrid(grids[gi])) { tgtIdx = gi; break; }
                }
                if (tgtIdx < 0) {
                    a.scarabTargetStar = 0;
                } else {
                    const Vec2 tp = grids[tgtIdx].position();
                    const float tgtR = std::clamp(std::sqrt(std::max(16.0f, grids[tgtIdx].mass() / (34.0f * 3.14159f))), 4.0f, 36.0f);
                    const float dx = tp.x - wx, dy = tp.y - wy;
                    const float d = std::max(1.0f, std::hypot(dx, dy));
                    if (d <= tgtR + 10.0f) {
                        a.scarabTargetStar = 0;
                        a.scarabJumpCooldown = 900;
                    } else {
                        steerX = (dx / d) * 0.34f;
                        steerY = (dy / d) * 0.34f;
                        maxSpd = 0.36f;
                        a.state = AnimalState::Airborne;
                    }
                }
            }
            if (a.scarabTargetStar == 0) {
                if (hostStarIdx >= 0) {
                    const float dx = wx - hostStarPos.x, dy = wy - hostStarPos.y;
                    const float d = std::max(1.0f, std::hypot(dx, dy));
                    const float rx = dx / d, ry = dy / d;
                    const float tx = -ry, ty = rx;
                    if (d < grids[hostStarIdx].inner()) attachOwner = hostStarIdx;

                    // Flush surface contact: probe actual Starstuff pixel directly beneath feet (no hovering, no clipping!)
                    const bool insideSolid = !isClearCell(wx, wy);
                    const bool onSurface = !insideSolid && !isClearCell(wx - rx * 0.95f, wy - ry * 0.95f);
                    const float radialSteer = insideSolid ? 0.45f : (onSurface ? 0.0f : -0.34f);

                    if (a.scarabSteering && !a.scarabTired) {
                        // Line up on the TRAILING hemisphere (opposite steer direction) like a golden wing-engine!
                        const float backAng = std::atan2(-a.scarabSteerDirY, -a.scarabSteerDirX);
                        const float slotOff = (float(int(a.id % 7U) - 3) * 0.24f); // spread neatly across trailing arc
                        const float wantAng = backAng + slotOff;
                        const float curAng = std::atan2(ry, rx);
                        float dAng = wantAng - curAng;
                        while (dAng >  std::numbers::pi_v<float>) dAng -= 2.0f * std::numbers::pi_v<float>;
                        while (dAng < -std::numbers::pi_v<float>) dAng += 2.0f * std::numbers::pi_v<float>;
                        float tang = 0.0f;
                        if (std::abs(dAng) > 0.14f) {
                            tang = (dAng > 0.0f ? 1.0f : -1.0f) * 0.30f;
                            a.facing = (dAng > 0.0f) ? 1 : -1;
                        }
                        steerX = rx * radialSteer + tx * tang;
                        steerY = ry * radialSteer + ty * tang;
                        maxSpd = 0.34f;
                        a.state = AnimalState::Flying;
                    } else {
                        // Brisk scuttling with frequent direction switches and occasional pauses in place!
                        if (a.mothPhaseTimer > 0) {
                            --a.mothPhaseTimer;
                            steerX = rx * radialSteer;
                            steerY = ry * radialSteer;
                            maxSpd = onSurface ? 0.0f : 0.34f;
                            if (onSurface) { a.vx = a.vy = 0.0f; a.walkPhase = 0; }
                            a.state = (a.grazeAnimTimer > 0) ? AnimalState::Grazing : AnimalState::Roosting;
                        } else {
                            if (--a.wanderTimer <= 0) {
                                a.wanderTimer = 35 + int(rng_() % 75U);
                                const unsigned r = rng_() % 100U;
                                if (r < 45U) a.facing = -a.facing;
                                else if (r < 80U) a.mothPhaseTimer = 28 + int(rng_() % 52U); // brief pause in place!
                            }
                            const float tang = float(a.facing) * 0.24f;
                            steerX = rx * radialSteer + tx * tang;
                            steerY = ry * radialSteer + ty * tang;
                            maxSpd = (d > hostStarR + 14.0f) ? 0.42f : 0.28f;
                            a.state = (a.grazeAnimTimer > 0) ? AnimalState::Grazing : AnimalState::Roaming;
                        }
                    }
                } else {
                    const float ang = float(a.age) * 0.02f + float(a.id % 11U);
                    steerX = std::cos(ang) * 0.20f;
                    steerY = std::sin(ang) * 0.20f;
                    maxSpd = 0.24f;
                    a.state = AnimalState::Roaming;
                }
            }

            a.vx = a.vx * 0.82f + steerX * 0.18f;
            a.vy = a.vy * 0.82f + steerY * 0.18f;
            const float curSpd = std::hypot(a.vx, a.vy);
            if (curSpd > maxSpd) { a.vx *= maxSpd / curSpd; a.vy *= maxSpd / curSpd; }

            float nwx = std::clamp(wx + a.vx, 2.0f, float(planetoid_.grid.width() - 3));
            float nwy = std::clamp(wy + a.vy, 2.0f, float(planetoid_.grid.height() - 3));
            if (!isClearCell(nwx, nwy)) {
                const FieldSample gs = gravityAt(wx, wy);
                if (gs.strength > 0.0f) {
                    const float gm = std::max(1e-4f, std::hypot(gs.x, gs.y));
                    a.vx = -gs.x / gm * 0.40f;
                    a.vy = -gs.y / gm * 0.40f;
                    nwx = std::clamp(wx + a.vx, 2.0f, float(planetoid_.grid.width() - 3));
                    nwy = std::clamp(wy + a.vy, 2.0f, float(planetoid_.grid.height() - 3));
                }
                if (!isClearCell(nwx, nwy)) { nwx = wx; nwy = wy; }
            }

            if (attachOwner >= 0) {
                const Vec2 gp = grids[attachOwner].position();
                const float dx = nwx - gp.x, dy = nwy - gp.y;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                a.ux = dx / d;
                a.uy = dy / d;
            } else if (curSpd > 0.05f) {
                a.ux = 0.0f;
                a.uy = -1.0f;
                if (std::abs(a.vx) > 0.04f) a.facing = (a.vx > 0.0f) ? 1 : -1;
            }

            a.owner = attachOwner;
            if (attachOwner >= 0 && attachOwner < int(grids.size()) && grids[attachOwner].local) {
                a.localX = nwx - float(grids[attachOwner].local->offset.x);
                a.localY = nwy - float(grids[attachOwner].local->offset.y);
            } else {
                a.owner = -1;
                a.localX = nwx;
                a.localY = nwy;
            }
            continue;
        }

        // --- 0.39.2 SOLAR MOTH BRANCH: drawn to stars to charge up on visible light, returns to planets to roost & breed ---
        if (a.species == SpeciesId::SolarMoth) {
            a.airborne = false;
            a.walkPhase = static_cast<std::uint8_t>((a.age / 3) & 3U); // Graceful luminous wingbeat

            // Identify nearest star (grid with Starstuff near center) and nearest non-star planet!
            int starIdx = -1, planetIdx = -1;
            float bestStarD2 = 2400.0f * 2400.0f;
            float bestPlanetD2 = 1600.0f * 1600.0f;
            Vec2 starPos{}, planetPos{};
            float starBodyR = 12.0f, planetBodyR = 36.0f;

            const auto& grids = planetoid_.field.grids;
            for (int gi = 0; gi < int(grids.size()); ++gi) {
                const auto& g = grids[gi];
                if (!g.natural() || g.rail.strength <= 0.0f || g.isWhiteHole) continue;
                const Vec2 gp = g.position();
                const float d2 = (gp.x - wx) * (gp.x - wx) + (gp.y - wy) * (gp.y - wy);
                const int cx = int(std::lround(gp.x)), cy = int(std::lround(gp.y));
                bool isStar = false;
                for (int dy = -2; dy <= 2 && !isStar; dy += 2) {
                    for (int dx = -2; dx <= 2 && !isStar; dx += 2) {
                        if (!planetoid_.grid.inBounds(cx + dx, cy + dy)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(cx + dx, cy + dy));
                            q && q->material == Material::Starstuff) {
                            isStar = true;
                        }
                    }
                }
                if (isStar) {
                    if (d2 < bestStarD2) {
                        bestStarD2 = d2;
                        starIdx = gi;
                        starPos = gp;
                        starBodyR = std::clamp(std::sqrt(std::max(16.0f, g.mass() / (34.0f * 3.14159f))), 4.0f, 36.0f);
                    }
                } else {
                    if (d2 < bestPlanetD2) {
                        bestPlanetD2 = d2;
                        planetIdx = gi;
                        planetPos = gp;
                        planetBodyR = std::clamp(g.inner() * 0.42f, 18.0f, 95.0f);
                    }
                }
            }

            // Bursty visible-light grazing: absorb 1-2 visible photons (380-750 nm) when charging at a star or hungry!
            if ((a.mothPhase == 1 || a.hungerTimer < int(float(maxH) * 0.72f)) &&
                a.hungerTimer < maxH - 220 && ((a.age + int(a.id)) & 3) == 0) {
                int eaten = 0;
                for (std::size_t pi = 0; pi < photons_.size() && eaten < 2; ) {
                    const auto& ph = photons_[pi];
                    if (ph.wavelength >= 380.0f && ph.wavelength <= 750.0f &&
                        std::abs(ph.x - wx) <= 15.0f && std::abs(ph.y - wy) <= 15.0f) {
                        const float pdx = ph.x - wx, pdy = ph.y - wy;
                        if (pdx * pdx + pdy * pdy <= 225.0f) {
                            photons_[pi] = photons_.back();
                            photons_.pop_back();
                            a.hungerTimer = std::min(maxH, a.hungerTimer + 260);
                            a.hasFed = true;
                            a.grazeAnimTimer = 20;
                            ++eaten;
                            continue;
                        }
                    }
                    ++pi;
                }
                // Gentle corona fallback when radiation is disabled or star is cooler/IR-heavy
                if (eaten == 0 && a.mothPhase == 1 && starIdx >= 0 &&
                    ((a.age + int(a.id)) % 36) == 0 && bestStarD2 <= (starBodyR + 55.0f) * (starBodyR + 55.0f)) {
                    a.hungerTimer = std::min(maxH, a.hungerTimer + 240);
                    a.hasFed = true;
                    a.grazeAnimTimer = 18;
                }
            }

            // Phase transitions: 0=SeekingSun -> 1=ChargingAtSun -> 2=ReturningToPlanet -> 3=PlanetRoosting -> 0
            if (a.mothPhase == 0) {
                if (starIdx < 0) {
                    if (planetIdx >= 0) { a.mothPhase = 3; a.mothPhaseTimer = 1400; }
                } else if (bestStarD2 <= (starBodyR + 36.0f) * (starBodyR + 36.0f)) {
                    a.mothPhase = 1;
                    a.mothPhaseTimer = 340 + int(rng_() % 260U);
                }
            } else if (a.mothPhase == 1) {
                --a.mothPhaseTimer;
                if (starIdx < 0) {
                    a.mothPhase = (planetIdx >= 0) ? 2 : 0;
                } else if (planetIdx >= 0 && a.mothPhaseTimer <= 0 &&
                           (a.hungerTimer >= int(float(maxH) * 0.78f) || a.mothPhaseTimer < -320)) {
                    a.mothPhase = 2;
                }
            } else if (a.mothPhase == 2) {
                if (planetIdx < 0) {
                    a.mothPhase = 0;
                } else if (bestPlanetD2 <= (planetBodyR + 40.0f) * (planetBodyR + 40.0f)) {
                    a.mothPhase = 3;
                    a.mothPhaseTimer = 1300 + int(rng_() % 1000U);
                }
            } else { // PlanetRoosting (3)
                --a.mothPhaseTimer;
                // Reproduce on planet if well-fed and system-wide SolarMoth population < 2!
                if (a.adult && a.hasFed && a.hungerTimer > int(float(maxH) * 0.65f) && --a.reproTimer <= 0) {
                    a.reproTimer = spec.reproMinTicks +
                        int(rng_() % static_cast<unsigned>(std::max(1, spec.reproMaxTicks - spec.reproMinTicks + 1)));
                    int systemMoths = 0;
                    for (const auto& other : animals_) {
                        if (!other.alive || other.species != SpeciesId::SolarMoth) continue;
                        float ox = 0.0f, oy = 0.0f;
                        animalWorldPos(other, ox, oy);
                        if ((ox - wx) * (ox - wx) + (oy - wy) * (oy - wy) <= 950.0f * 950.0f) ++systemMoths;
                    }
                    if (systemMoths < as.localPopCap) {
                        const int bx = int(std::floor(wx));
                        const int by = int(std::floor(wy));
                        a.hungerTimer = std::max(500, a.hungerTimer - 800);
                        a.hasFed = false;
                        if (spawnAnimal(SpeciesId::SolarMoth, bx, by, false)) {
                            animals_.back().mothPhase = 0; // Newborn feels the pull of the sun!
                        } else {
                            animals_[ai].hungerTimer = std::min(maxH, animals_[ai].hungerTimer + 800);
                            animals_[ai].hasFed = true;
                        }
                        continue;
                    }
                }
                if (starIdx >= 0 && (a.mothPhaseTimer <= 0 || a.hungerTimer < int(float(maxH) * 0.45f))) {
                    a.mothPhase = 0;
                }
            }

            // Compute graceful steering velocity (with sinusoidal flutter + safe surface standoff + planet perching)
            float steerX = 0.0f, steerY = 0.0f;
            float maxSpd = 0.28f;
            int attachOwner = -1;
            bool perched = false;
            const float flutter = std::sin(float(a.age) * 0.065f + float(a.id % 19U) * 1.1f);
            const float orbitDir = (a.id & 1U) ? 1.0f : -1.0f;
            const auto isClearCell = [&](float qx, float qy) {
                const int ix = int(std::floor(qx)), iy = int(std::floor(qy));
                if (!planetoid_.grid.inBounds(ix, iy)) return false;
                const ParticleHandle h = planetoid_.grid.at(ix, iy);
                if (!h) return true;
                const auto* q = particles_.get(h);
                return !q || isFreeGas(*q);
            };

            if (a.mothPhase == 0 && starIdx >= 0) {
                const float dx = starPos.x - wx, dy = starPos.y - wy;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                const float nx = dx / d, ny = dy / d;
                bool clearingPlanet = false;
                if (planetIdx >= 0) {
                    const float pdx = wx - planetPos.x, pdy = wy - planetPos.y;
                    const float pd = std::max(1.0f, std::hypot(pdx, pdy));
                    const float prx = pdx / pd, pry = pdy / pd;
                    const float starRadialDot = nx * prx + ny * pry;
                    if (pd < planetBodyR + 28.0f) {
                        // First climb straight up w.r.t. planet gravity to clear terrain/canopy!
                        steerX = prx * 0.50f + (-pry) * flutter * 0.08f;
                        steerY = pry * 0.50f + ( prx) * flutter * 0.08f;
                        maxSpd = 0.50f;
                        clearingPlanet = true;
                    } else if (pd < planetBodyR + 52.0f && starRadialDot < 0.05f) {
                        // Star is behind the planet's bulk -> arc smoothly around the limb!
                        const float tangX = -pry, tangY = prx;
                        const float side = (nx * tangX + ny * tangY >= 0.0f) ? 1.0f : -1.0f;
                        steerX = tangX * side * 0.52f + prx * 0.14f;
                        steerY = tangY * side * 0.52f + pry * 0.14f;
                        maxSpd = 0.56f;
                        clearingPlanet = true;
                    }
                }
                if (!clearingPlanet) {
                    steerX = nx * 0.56f + (-ny) * flutter * 0.14f;
                    steerY = ny * 0.56f + ( nx) * flutter * 0.14f;
                    maxSpd = 0.62f;
                }
                a.state = AnimalState::SeekingFood;
            } else if (a.mothPhase == 1 && starIdx >= 0) {
                const float dx = wx - starPos.x, dy = wy - starPos.y;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                const float rx = dx / d, ry = dy / d;
                const float desiredR = starBodyR + 24.0f + flutter * 3.5f;
                const float radialErr = std::clamp((desiredR - d) * 0.06f, -0.32f, 0.48f);
                const float tang = orbitDir * 0.24f;
                steerX = rx * radialErr + (-ry) * tang;
                steerY = ry * radialErr + ( rx) * tang;
                maxSpd = 0.36f;
                if (d < grids[starIdx].inner()) attachOwner = starIdx;
                a.state = (a.grazeAnimTimer > 0) ? AnimalState::Grazing : AnimalState::SeekingFood;
            } else if (a.mothPhase == 2 && planetIdx >= 0) {
                const float dx = planetPos.x - wx, dy = planetPos.y - wy;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                const float nx = dx / d, ny = dy / d;
                steerX = nx * 0.52f + (-ny) * flutter * 0.13f;
                steerY = ny * 0.52f + ( nx) * flutter * 0.13f;
                maxSpd = 0.58f;
                a.state = AnimalState::Roaming;
            } else if (planetIdx >= 0) {
                const float dx = wx - planetPos.x, dy = wy - planetPos.y;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                const float rx = dx / d, ry = dy / d;
                if (d < grids[planetIdx].inner()) attachOwner = planetIdx;
                // Spend the middle portion of roosting (timer 280..1150) actually descending to land & perch flush on the planet!
                const bool wantLand = (a.mothPhaseTimer >= 280 && a.mothPhaseTimer <= 1150);
                if (wantLand) {
                    const float bx = wx - rx * 0.70f, by = wy - ry * 0.70f;
                    const int bix = int(std::floor(bx)), biy = int(std::floor(by));
                    const Particle* belowP = planetoid_.grid.inBounds(bix, biy) ? particles_.get(planetoid_.grid.at(bix, biy)) : nullptr;
                    const bool hazardBelow = belowP && isInstantHazard(belowP->material);
                    const bool groundBelow = belowP && !isFreeGas(*belowP) && !hazardBelow;
                    if (groundBelow) {
                        perched = true;
                        a.vx = a.vy = 0.0f;
                        a.walkPhase = static_cast<std::uint8_t>((a.age / 16) & 1U); // Gentle resting wing-folds!
                        a.state = AnimalState::Roosting;
                    } else if (hazardBelow) {
                        // Don't land on Lava/Acid -> skim laterally to find safe ground
                        steerX = rx * 0.20f + (-ry) * orbitDir * 0.22f;
                        steerY = ry * 0.20f + ( rx) * orbitDir * 0.22f;
                        maxSpd = 0.28f;
                        a.state = AnimalState::Roaming;
                    } else {
                        // Gently glide down toward the planet surface to land
                        steerX = -rx * 0.24f + (-ry) * orbitDir * 0.08f;
                        steerY = -ry * 0.24f + ( rx) * orbitDir * 0.08f;
                        maxSpd = 0.28f;
                        a.state = AnimalState::Roosting;
                    }
                } else {
                    // Gently flutter above the planet's sky before/after perching
                    const float desiredR = planetBodyR + 20.0f + flutter * 4.5f;
                    const float radialErr = std::clamp((desiredR - d) * 0.05f, -0.22f, 0.34f);
                    const float tang = orbitDir * 0.16f;
                    steerX = rx * radialErr + (-ry) * tang;
                    steerY = ry * radialErr + ( rx) * tang;
                    maxSpd = 0.26f;
                    a.state = AnimalState::Roaming;
                }
            } else {
                const float ang = float(a.age) * 0.018f + float(a.id % 13U);
                steerX = std::cos(ang) * 0.18f;
                steerY = std::sin(ang) * 0.18f;
                maxSpd = 0.22f;
                a.state = AnimalState::Roaming;
            }

            float nwx = wx, nwy = wy;
            float curSpd = 0.0f;
            if (!perched) {
                a.vx = a.vx * 0.88f + steerX * 0.12f;
                a.vy = a.vy * 0.88f + steerY * 0.12f;
                curSpd = std::hypot(a.vx, a.vy);
                if (curSpd > maxSpd) { a.vx *= maxSpd / curSpd; a.vy *= maxSpd / curSpd; curSpd = maxSpd; }

                nwx = std::clamp(wx + a.vx, 2.0f, float(planetoid_.grid.width() - 3));
                nwy = std::clamp(wy + a.vy, 2.0f, float(planetoid_.grid.height() - 3));
                if (!isClearCell(nwx, nwy)) {
                    if (a.mothPhase == 3 && a.mothPhaseTimer >= 280 && a.mothPhaseTimer <= 1150) {
                        // Gently touched down on planet surface -> perch right here!
                        a.vx = a.vy = 0.0f;
                        nwx = wx; nwy = wy;
                        a.state = AnimalState::Roosting;
                    } else {
                        const FieldSample gs = gravityAt(wx, wy);
                        if (gs.strength > 0.0f) {
                            const float gm = std::max(1e-4f, std::hypot(gs.x, gs.y));
                            a.vx = -gs.x / gm * 0.35f;
                            a.vy = -gs.y / gm * 0.35f;
                            nwx = std::clamp(wx + a.vx, 2.0f, float(planetoid_.grid.width() - 3));
                            nwy = std::clamp(wy + a.vy, 2.0f, float(planetoid_.grid.height() - 3));
                        }
                        if (!isClearCell(nwx, nwy)) { nwx = wx; nwy = wy; }
                    }
                }
            }

            if (attachOwner >= 0) {
                const Vec2 gp = grids[attachOwner].position();
                const float dx = nwx - gp.x, dy = nwy - gp.y;
                const float d = std::max(1.0f, std::hypot(dx, dy));
                a.ux = dx / d;
                a.uy = dy / d;
                const float tangDot = a.vx * (-a.uy) + a.vy * a.ux;
                if (std::abs(tangDot) > 0.04f) a.facing = (tangDot > 0.0f) ? 1 : -1;
            } else if (curSpd > 0.08f) {
                a.ux = 0.0f;
                a.uy = -1.0f;
                if (std::abs(a.vx) > 0.05f) a.facing = (a.vx > 0.0f) ? 1 : -1;
            }

            a.owner = attachOwner;
            if (attachOwner >= 0 && attachOwner < int(grids.size()) && grids[attachOwner].local) {
                a.localX = nwx - float(grids[attachOwner].local->offset.x);
                a.localY = nwy - float(grids[attachOwner].local->offset.y);
            } else {
                a.owner = -1;
                a.localX = nwx;
                a.localY = nwy;
            }
            continue;
        }

        // --- BEE FLYING POLLINATOR BRANCH ---
        if (as.flies) {
            a.airborne = false;
            a.walkPhase = static_cast<std::uint8_t>((a.age / 2) & 3U); // Rapid fluttering wings!
            // Drop carried virtual seed as a real seed pixel once timer expires!
            if (a.carriedSeed != Material{} && --a.carriedSeedTimer <= 0) {
                const int dx0 = int(std::floor(wx)), dy0 = int(std::floor(wy));
                for (int r = 0; r <= 2; ++r) {
                    bool dropped = false;
                    for (int dy = -r; dy <= r && !dropped; ++dy) {
                        for (int dx = -r; dx <= r && !dropped; ++dx) {
                            const int nx = dx0 + dx, ny = dy0 + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            if (const ParticleHandle occ = planetoid_.grid.at(nx, ny)) {
                                const auto* oq = particles_.get(occ);
                                if (!oq || !isFreeGas(*oq)) continue;
                                displaceFreeGasAt(nx, ny, a.carriedSeed);
                                if (planetoid_.grid.at(nx, ny)) continue;
                            }
                            if (spawn(a.carriedSeed, nx, ny)) {
                                const ParticleHandle sh = planetoid_.grid.at(nx, ny);
                                if (sh && a.originBody != 0) seedOrigins_[sh] = {a.originBody, tickCount_, 0, 0};
                                a.carriedSeed = Material{};
                                dropped = true;
                            }
                        }
                    }
                    if (dropped) break;
                }
            }

            // Proactive flee from nearby Bears — flee tangentially along the planetoid surface (never into vacuum!)
            bool fleeing = false;
            for (const auto& other : animals_) {
                if (!other.alive || !animalSpec(other.species).huntsPrey) continue;
                float ox = 0.0f, oy = 0.0f;
                animalWorldPos(other, ox, oy);
                const float ddx = wx - ox, ddy = wy - oy;
                const float d2 = ddx * ddx + ddy * ddy;
                if (d2 < 16.0f * 16.0f && d2 > 0.01f) {
                    const float awayDot = ddx * tx + ddy * ty;
                    a.facing = (awayDot >= 0.0f) ? 1 : -1;
                    a.vx = tx * float(a.facing) * as.chaseSpeed;
                    a.vy = ty * float(a.facing) * as.chaseSpeed;
                    a.state = AnimalState::Fleeing;
                    fleeing = true;
                    break;
                }
            }

            // 0.36.2 Animal Beacon (Attractor / Repulsor) steering when sparked pulses are active!
            if (!fleeing && !beaconPulses_.empty()) {
                for (const auto& bp : beaconPulses_) {
                    const float bdx = bp.x - wx, bdy = bp.y - wy;
                    const float bd2 = bdx * bdx + bdy * bdy;
                    if (bd2 <= 60.0f * 60.0f && bd2 > 4.0f) {
                        const float dot = bdx * tx + bdy * ty;
                        if (std::abs(dot) > 0.2f) {
                            a.facing = (bp.repel ? (dot < 0.0f) : (dot >= 0.0f)) ? 1 : -1;
                            a.vx = tx * float(a.facing) * (bp.repel ? as.chaseSpeed : as.walkSpeed);
                            a.vy = ty * float(a.facing) * (bp.repel ? as.chaseSpeed : as.walkSpeed);
                        }
                        break;
                    }
                }
            }

            // Pollinate / nuzzle living plants when hungry!
            const bool hungry = (a.hungerTimer < int(float(maxH) * 0.78f));
            if (!fleeing && hungry && ((a.age + int(a.id * 3U)) % 12) == 0) {
                bool nuzzled = false;
                for (int dy = -3; dy <= 3 && !nuzzled; ++dy) {
                    for (int dx = -3; dx <= 3 && !nuzzled; ++dx) {
                        if (dx * dx + dy * dy > 9) continue;
                        const int fx = iwx + dx, fy = iwy + dy;
                        if (!planetoid_.grid.inBounds(fx, fy)) continue;
                        const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                        if (!fpq || fpq->lifeId == 0) continue;
                        if (fpq->material != Material::Leaf && fpq->material != Material::FlowerPetal &&
                            fpq->material != Material::BlackPetal && fpq->material != Material::WhitePetal &&
                            fpq->material != Material::Fungus) continue;
                        const Organism* fo = findOrganism(fpq->lifeId);
                        if (!fo || !fo->alive) continue;
                        // Nuzzle! Refill hunger; 25% chance to consume 1 pixel; independent 10% chance to pick up virtual seed!
                        a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                        a.hasFed = true;
                        a.grazeAnimTimer = 18;
                        a.state = AnimalState::Pollinating;
                        if ((rng_() % 100U) < 25U) nibbleOrganismPixel(fo->id, fx, fy);
                        if (a.carriedSeed == Material{} && (rng_() % 100U) < 10U) {
                            const Material sm = speciesSpec(fo->species).seedMaterial;
                            if (sm != Material{}) {
                                a.carriedSeed = sm;
                                a.carriedSeedTimer = 180 + int(rng_() % 300U);
                            }
                        }
                        nuzzled = true;
                    }
                }
                if (!nuzzled) {
                    // Steer toward nearest living plant within 24 px!
                    int bestD2 = 24 * 24 + 1;
                    float bestDx = 0.0f, bestDy = 0.0f;
                    for (int dy = -24; dy <= 24; dy += 2) {
                        for (int dx = -24; dx <= 24; dx += 2) {
                            const int d2 = dx * dx + dy * dy;
                            if (d2 > 24 * 24 || d2 >= bestD2) continue;
                            const int fx = iwx + dx, fy = iwy + dy;
                            if (!planetoid_.grid.inBounds(fx, fy)) continue;
                            const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                            if (!fpq || fpq->lifeId == 0) continue;
                            if (fpq->material != Material::Leaf && fpq->material != Material::FlowerPetal &&
                                fpq->material != Material::BlackPetal && fpq->material != Material::WhitePetal &&
                                fpq->material != Material::Fungus) continue;
                            bestD2 = d2;
                            bestDx = float(dx);
                            bestDy = float(dy);
                        }
                    }
                    if (bestD2 <= 24 * 24) {
                        const float dm = std::max(1.0f, std::sqrt(float(bestD2)));
                        a.vx = (bestDx / dm) * as.walkSpeed;
                        a.vy = (bestDy / dm) * as.walkSpeed;
                        a.facing = ((bestDx * tx + bestDy * ty) >= 0.0f) ? 1 : -1;
                        a.state = AnimalState::SeekingFood;
                    } else {
                        a.state = AnimalState::Roaming;
                    }
                }
            }

            // Always keep Bees gently tethered 3..10 px above the planetoid surface unless blown by wind/blast!
            const float curBeeSpd = std::hypot(a.vx, a.vy);
            if (curBeeSpd < 1.1f) {
                int alt = 0;
                for (int k = 1; k <= 14; ++k) {
                    const int gx = int(std::floor(wx - ux * float(k)));
                    const int gy = int(std::floor(wy - uy * float(k)));
                    if (!planetoid_.grid.inBounds(gx, gy)) break;
                    const auto* gp = particles_.get(planetoid_.grid.at(gx, gy));
                    if (gp && (!isAnimalPassable(gp) || isSwimWater(gp))) { alt = k; break; }
                }
                if (!fleeing && (a.state == AnimalState::Roaming || a.state == AnimalState::Pollinating)) {
                    if (--a.wanderTimer <= 0) {
                        a.wanderTimer = 50 + int(rng_() % 90U);
                        if ((rng_() % 100U) < 40U) a.facing = -a.facing;
                    }
                    float altBias = 0.0f;
                    if (alt == 0 || alt > 9) altBias = -0.32f;
                    else if (alt < 3) altBias = 0.30f;
                    const float bob = std::sin(float(a.age) * 0.16f + float(a.id) * 1.9f) * 0.15f;
                    const float wantVx = tx * float(a.facing) * as.walkSpeed * 0.72f + ux * (altBias + bob);
                    const float wantVy = ty * float(a.facing) * as.walkSpeed * 0.72f + uy * (altBias + bob);
                    a.vx += (wantVx - a.vx) * 0.28f;
                    a.vy += (wantVy - a.vy) * 0.28f;
                } else if (alt == 0 || alt > 11) {
                    // Even while SeekingFood or Fleeing, pull gently back toward atmosphere!
                    a.vx -= ux * 0.35f;
                    a.vy -= uy * 0.35f;
                } else if (alt < 2) {
                    a.vx += ux * 0.28f;
                    a.vy += uy * 0.28f;
                }
            } else {
                // Damping while recovering from a strong wind gust / blast
                a.vx *= 0.90f;
                a.vy *= 0.90f;
            }
            // Continuous wind / pressure drift for lightweight flying Bees!
            a.vx += pr.vx * 0.35f;
            a.vy += pr.vy * 0.35f;
            const float bSpd = std::hypot(a.vx, a.vy);
            if (bSpd > 4.5f) { a.vx *= 4.5f / bSpd; a.vy *= 4.5f / bSpd; }

            const float nwx = wx + a.vx, nwy = wy + a.vy;
            const int ncx = int(std::floor(nwx)), ncy = int(std::floor(nwy));
            if (planetoid_.grid.inBounds(ncx, ncy)) {
                const auto* np = particles_.get(planetoid_.grid.at(ncx, ncy));
                if (isAnimalPassable(np) && !isSwimWater(np)) {
                    wx = nwx; wy = nwy;
                } else {
                    a.facing = -a.facing;
                    a.vx = -a.vx * 0.5f + ux * 0.3f;
                    a.vy = -a.vy * 0.5f + uy * 0.3f;
                }
            }
            setWorldPos(a, wx, wy);
            continue;
        }

        // --- AQUATIC FISH BRANCH (must stay in Water/Brine, grazes Kelp, flees Walruses) ---
        if (as.aquaticOnly) {
            auto isFishWater = [&](float px, float py) -> bool {
                const int cx = int(std::floor(px)), cy = int(std::floor(py));
                if (!planetoid_.grid.inBounds(cx, cy)) return false;
                const auto* qp = particles_.get(planetoid_.grid.at(cx, cy));
                if (isSwimWater(qp)) return true;
                // Fish can weave right through living Kelp fronds underwater!
                if (qp && qp->lifeId != 0 && static_cast<SpeciesId>(qp->lifeSpecies) == SpeciesId::Kelp) return true;
                return false;
            };
            if (!isFishWater(wx, wy)) {
                // Beached out of water: flop helplessly under gravity & hop toward nearby water if any!
                a.state = AnimalState::Airborne;
                if (g.strength > 0.0f) { a.vx -= ux * 0.09f; a.vy -= uy * 0.09f; }
                const float nwx = wx + a.vx, nwy = wy + a.vy;
                const int ncx = int(std::floor(nwx)), ncy = int(std::floor(nwy));
                if (planetoid_.grid.inBounds(ncx, ncy) && isAnimalPassable(particles_.get(planetoid_.grid.at(ncx, ncy)))) {
                    wx = nwx; wy = nwy;
                } else {
                    a.vx = 0.0f; a.vy = 0.0f;
                    if (((a.age + int(a.id)) % 18) == 0) {
                        a.vx = ux * 0.85f + tx * float(a.facing) * 0.45f;
                        a.vy = uy * 0.85f + ty * float(a.facing) * 0.45f;
                        a.facing = -a.facing;
                    }
                }
                setWorldPos(a, wx, wy);
                continue;
            }

            a.airborne = false;
            if (((a.age + int(a.id)) % 7) == 0)
                a.walkPhase = static_cast<std::uint8_t>((a.walkPhase + 1U) & 3U);

            // 1. Flee nearby Walruses underwater!
            bool fleeing = false;
            for (const auto& pred : animals_) {
                if (!pred.alive || pred.species != SpeciesId::Walrus) continue;
                float ox = 0.0f, oy = 0.0f;
                animalWorldPos(pred, ox, oy);
                const float ddx = wx - ox, ddy = wy - oy;
                const float d2 = ddx * ddx + ddy * ddy;
                if (d2 < 18.0f * 18.0f && d2 > 0.01f) {
                    const float dm = std::sqrt(d2);
                    a.vx = (ddx / dm) * as.chaseSpeed * 0.45f;
                    a.vy = (ddy / dm) * as.chaseSpeed * 0.45f;
                    a.facing = ((ddx * tx + ddy * ty) >= 0.0f) ? 1 : -1;
                    a.state = AnimalState::Fleeing;
                    fleeing = true;
                    break;
                }
            }

            // 2. If in deep water and too close to the top surface, gently dive a bit deeper!
            int waterAbove = 0, waterBelow = 0;
            for (int k = 1; k <= 5; ++k) {
                if (isFishWater(wx + ux * float(k), wy + uy * float(k))) ++waterAbove;
                if (isFishWater(wx - ux * float(k), wy - uy * float(k))) ++waterBelow;
            }
            const bool tooShallow = (waterAbove < 3 && waterBelow >= 3);

            // 3. Graze living Kelp (or loose Leaf underwater) when hungry!
            const bool hungry = (a.hungerTimer < int(float(maxH) * 0.75f));
            if (!fleeing && hungry && ((a.age + int(a.id * 3U)) % 10) == 0) {
                bool ate = false;
                for (int dy = -3; dy <= 3 && !ate; ++dy) {
                    for (int dx = -3; dx <= 3 && !ate; ++dx) {
                        if (dx * dx + dy * dy > 9) continue;
                        const int fx = iwx + dx, fy = iwy + dy;
                        if (!planetoid_.grid.inBounds(fx, fy)) continue;
                        const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                        if (!fpq || fpq->material != Material::Leaf) continue;
                        if (fpq->lifeId != 0 && static_cast<SpeciesId>(fpq->lifeSpecies) == SpeciesId::Kelp) {
                            if (nibbleOrganismPixel(fpq->lifeId, fx, fy)) ate = true;
                        } else if (fpq->lifeId == 0 && fpq->solidGroup == 0) {
                            if (eraseAt(fx, fy)) ate = true;
                        }
                    }
                }
                if (ate) {
                    a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                    a.hasFed = true;
                    a.grazeAnimTimer = 20;
                    a.state = AnimalState::Grazing;
                } else {
                    int bestD2 = 22 * 22 + 1;
                    float bdx = 0.0f, bdy = 0.0f;
                    for (int dy = -22; dy <= 22; dy += 2) {
                        for (int dx = -22; dx <= 22; dx += 2) {
                            const int d2 = dx * dx + dy * dy;
                            if (d2 > 22 * 22 || d2 >= bestD2) continue;
                            const int fx = iwx + dx, fy = iwy + dy;
                            if (!planetoid_.grid.inBounds(fx, fy)) continue;
                            const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                            if (!fpq || fpq->material != Material::Leaf) continue;
                            if (fpq->lifeId != 0) {
                                if (static_cast<SpeciesId>(fpq->lifeSpecies) != SpeciesId::Kelp) continue;
                                const Organism* ko = findOrganism(fpq->lifeId);
                                if (!ko || !ko->alive || ko->body.size() < 2 || ko->grazedCooldown > 0) continue;
                            }
                            bestD2 = d2; bdx = float(dx); bdy = float(dy);
                        }
                    }
                    if (bestD2 <= 22 * 22) {
                        const float dm = std::max(1.0f, std::sqrt(float(bestD2)));
                        a.vx = (bdx / dm) * as.walkSpeed * 0.42f;
                        a.vy = (bdy / dm) * as.walkSpeed * 0.42f;
                        a.facing = ((bdx * tx + bdy * ty) >= 0.0f) ? 1 : -1;
                        a.state = AnimalState::SeekingFood;
                    } else {
                        a.state = AnimalState::Swimming;
                    }
                }
            }

            if (!fleeing && a.state != AnimalState::SeekingFood) {
                a.state = (a.grazeAnimTimer > 0) ? AnimalState::Grazing : AnimalState::Swimming;
                if (--a.wanderTimer <= 0) {
                    a.wanderTimer = 90 + int(rng_() % 160U);
                    if ((rng_() % 100U) < 42U) a.facing = -a.facing;
                }
                const float wave = std::sin(float(a.age) * 0.09f + float(a.id) * 1.7f) * 0.05f;
                const float depthBias = tooShallow ? -0.14f : wave;
                a.vx = tx * float(a.facing) * as.walkSpeed * 0.32f + ux * depthBias;
                a.vy = ty * float(a.facing) * as.walkSpeed * 0.32f + uy * depthBias;
            } else if (tooShallow) {
                a.vx -= ux * 0.10f;
                a.vy -= uy * 0.10f;
            }

            const float nwx = wx + a.vx, nwy = wy + a.vy;
            const float fFront = float(len) * 0.45f;
            const float fTop = float(hgt) * 0.70f;
            const bool fishClear =
                isFishWater(nwx, nwy) &&
                isAnimalPassable(particles_.get(planetoid_.grid.at(
                    std::clamp(int(std::floor(nwx + tx * float(a.facing) * fFront)), 0, planetoid_.grid.width() - 1),
                    std::clamp(int(std::floor(nwy + ty * float(a.facing) * fFront)), 0, planetoid_.grid.height() - 1)))) &&
                isAnimalPassable(particles_.get(planetoid_.grid.at(
                    std::clamp(int(std::floor(nwx + ux * fTop)), 0, planetoid_.grid.width() - 1),
                    std::clamp(int(std::floor(nwy + uy * fTop)), 0, planetoid_.grid.height() - 1))));
            if (fishClear) {
                wx = nwx; wy = nwy;
            } else if (isFishWater(wx - ux * 0.35f, wy - uy * 0.35f)) {
                // Stay submerged below surface / avoid floating Pumice or solid ceilings
                wx -= ux * 0.35f; wy -= uy * 0.35f;
                a.facing = -a.facing;
            } else {
                a.facing = -a.facing;
            }
            setWorldPos(a, wx, wy);
            continue;
        }

        // --- BIRD BRANCH: alternates walking on ground, roosting in Trees, and flying! ---
        // Prefers Seeds (1.5x hunger) over Leaves; flees predators by taking flight!
        if (as.canFlyAndWalk) {
            auto cellFreeBird = [&](float px, float py) -> bool {
                const int cx = int(std::floor(px)), cy = int(std::floor(py));
                if (!planetoid_.grid.inBounds(cx, cy)) return false;
                const auto* qp = particles_.get(planetoid_.grid.at(cx, cy));
                return isAnimalPassable(qp) && !isSwimWater(qp);
            };
            auto hasGroundBird = [&](float px, float py) -> bool {
                for (int off = -1; off <= 1; ++off) {
                    const int gx = int(std::floor(px - ux + tx * float(off) * 0.7f));
                    const int gy = int(std::floor(py - uy + ty * float(off) * 0.7f));
                    if (!planetoid_.grid.inBounds(gx, gy)) continue;
                    const auto* gp = particles_.get(planetoid_.grid.at(gx, gy));
                    if (gp && !isAnimalPassable(gp)) return true;
                }
                return false;
            };
            auto nearLivingTree = [&](int cx, int cy, int rad) -> bool {
                for (int dy = -rad; dy <= rad; ++dy) {
                    for (int dx = -rad; dx <= rad; ++dx) {
                        const int nx = cx + dx, ny = cy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* qp = particles_.get(planetoid_.grid.at(nx, ny));
                        if (qp && qp->lifeId != 0 && static_cast<SpeciesId>(qp->lifeSpecies) == SpeciesId::Tree)
                            return true;
                    }
                }
                return false;
            };

            // 1. Proactive flee from nearby Bears -> take flight immediately!
            bool fleeing = false;
            for (const auto& pred : animals_) {
                if (!pred.alive || pred.species != SpeciesId::Bear) continue;
                float px = 0.0f, py = 0.0f;
                animalWorldPos(pred, px, py);
                const float ddx = wx - px, ddy = wy - py;
                if (ddx * ddx + ddy * ddy <= 18.0f * 18.0f) {
                    const float awayDot = ddx * tx + ddy * ty;
                    a.facing = (awayDot >= 0.0f) ? 1 : -1;
                    a.state = AnimalState::Fleeing;
                    a.airborne = true;
                    fleeing = true;
                    break;
                }
            }

            const bool hungryB = (a.hungerTimer < int(float(maxH) * 0.76f));

            // 2. ROOSTING in a living Tree canopy (strong gust / blast blows Bird off its perch!)
            if (!fleeing && a.state == AnimalState::Roosting) {
                const bool blownOff = (std::hypot(a.vx, a.vy) > 0.45f || windSpd > 1.2f);
                const bool stillInTree = nearLivingTree(iwx, iwy, 2);
                if (blownOff || !stillInTree || hungryB || --a.wanderTimer <= 0) {
                    a.state = AnimalState::Flying;
                    a.airborne = true;
                    a.wanderTimer = 140 + int(rng_() % 160U);
                } else {
                    a.airborne = false;
                    a.vx = 0.0f; a.vy = 0.0f;
                    if (((a.age + int(a.id)) % 90) == 0 && (rng_() % 100U) < 40U)
                        a.facing = -a.facing;
                    setWorldPos(a, wx, wy);
                    continue;
                }
            }

            // 3. FLYING / FLEEING IN FLIGHT (also triggered if wind/blast launches a grounded Bird!)
            const bool gusted = (std::hypot(a.vx, a.vy) > 0.45f);
            if (fleeing || gusted || a.state == AnimalState::Flying) {
                a.airborne = true;
                if (((a.age + int(a.id)) % 4) == 0)
                    a.walkPhase = static_cast<std::uint8_t>((a.walkPhase + 1U) & 1U); // Flapping wings!

                int alt = 0;
                for (int k = 1; k <= 16; ++k) {
                    const int gx = int(std::floor(wx - ux * float(k)));
                    const int gy = int(std::floor(wy - uy * float(k)));
                    if (!planetoid_.grid.inBounds(gx, gy)) break;
                    const auto* gp = particles_.get(planetoid_.grid.at(gx, gy));
                    if (gp && (!isAnimalPassable(gp) || isSwimWater(gp))) { alt = k; break; }
                }

                // If not fleeing and not hungry, roost when passing through a living Tree crown!
                if (!fleeing && !hungryB && alt >= 2 && nearLivingTree(iwx, iwy, 1)) {
                    a.state = AnimalState::Roosting;
                    a.airborne = false;
                    a.vx = 0.0f; a.vy = 0.0f;
                    a.wanderTimer = 200 + int(rng_() % 220U);
                    setWorldPos(a, wx, wy);
                    continue;
                }

                // Mid-flight foraging: Birds can nibble high-up Tree leaves right off the branches while flying!
                if (!fleeing && hungryB && ((a.age + int(a.id * 3U)) % 10) == 0) {
                    bool ateAir = false;
                    for (int dy = -3; dy <= 3 && !ateAir; ++dy) {
                        for (int dx = -3; dx <= 3 && !ateAir; ++dx) {
                            if (dx * dx + dy * dy > 9) continue;
                            const int fx = iwx + dx, fy = iwy + dy;
                            if (!planetoid_.grid.inBounds(fx, fy)) continue;
                            const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                            if (fpq && fpq->material == Material::Leaf && fpq->lifeId != 0) {
                                if (nibbleOrganismPixel(fpq->lifeId, fx, fy)) {
                                    a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                                    a.hasFed = true;
                                    if (a.adult && a.excreteCredits < 4) ++a.excreteCredits;
                                    a.grazeAnimTimer = 18;
                                    ateAir = true;
                                }
                            }
                        }
                    }
                }

                // Decide whether to glide down to land (hungry or flight timer expired — but never while clearing a wall!)
                const bool wantLand = !fleeing && (a.jumpCooldown <= 0) && (hungryB || --a.wanderTimer <= 0);
                float altBias = 0.0f;
                if (wantLand) {
                    altBias = -0.26f;
                    if (hasGroundBird(wx, wy)) {
                        a.state = AnimalState::Roaming;
                        a.airborne = false;
                        a.vx = 0.0f; a.vy = 0.0f;
                        a.wanderTimer = 160 + int(rng_() % 180U);
                        setWorldPos(a, wx, wy);
                        continue;
                    }
                } else if (a.jumpCooldown > 0) {
                    altBias = 0.32f; // Climb cleanly up and over the obstacle!
                } else {
                    if (alt == 0 || alt > 11) altBias = -0.28f;
                    else if (alt < 5) altBias = 0.28f;
                    else altBias = std::sin(float(a.age) * 0.14f + float(a.id) * 1.3f) * 0.10f;
                }

                // Continuous wind / pressure drift for flying Birds!
                a.vx += pr.vx * 0.30f;
                a.vy += pr.vy * 0.30f;
                const float gSpd = std::hypot(a.vx, a.vy);
                if (gSpd > 4.5f) { a.vx *= 4.5f / gSpd; a.vy *= 4.5f / gSpd; }
                const float fSpd = fleeing ? (as.chaseSpeed * 0.58f) : (as.walkSpeed * 0.65f);
                const float selfScale = (gSpd > 1.2f) ? 0.25f : 1.0f;
                const float nwx = wx + (tx * float(a.facing) * fSpd + ux * altBias) * selfScale + a.vx;
                const float nwy = wy + (ty * float(a.facing) * fSpd + uy * altBias) * selfScale + a.vy;
                a.vx *= 0.88f;
                a.vy *= 0.88f;
                if (cellFreeBird(nwx, nwy)) {
                    wx = nwx; wy = nwy;
                } else if (cellFreeBird(wx + ux * 0.45f, wy + uy * 0.45f)) {
                    // Wall ahead while flying -> fly upward to clear it!
                    wx += ux * 0.45f; wy += uy * 0.45f;
                } else {
                    a.vx = 0.0f; a.vy = 0.0f;
                    a.facing = -a.facing;
                    if (wantLand && hasGroundBird(wx, wy)) {
                        a.state = AnimalState::Roaming;
                        a.airborne = false;
                        a.wanderTimer = 140 + int(rng_() % 160U);
                    }
                }
                setWorldPos(a, wx, wy);
                continue;
            }

            // 4. WALKING / FORAGING ON THE GROUND (prefers Seeds 1.5x over Leaves!)
            a.airborne = false;
            if (!hasGroundBird(wx, wy) && g.strength > 0.0f) {
                // Gently flutter down to ground
                const float nwx = wx - ux * 0.30f, nwy = wy - uy * 0.30f;
                if (cellFreeBird(nwx, nwy)) { wx = nwx; wy = nwy; }
            } else if (cellFreeBird(wx - ux * 0.12f, wy - uy * 0.12f)) {
                wx -= ux * 0.12f; wy -= uy * 0.12f;
            }

            if (hungryB && ((a.age + int(a.id * 3U)) % 10) == 0) {
                bool ate = false;
                bool ateSeed = false;
                // First pass: check for SEEDS within 4 px (including seeds buried 2-3 px deep underground!)
                for (int dy = -4; dy <= 4 && !ate; ++dy) {
                    for (int dx = -4; dx <= 4 && !ate; ++dx) {
                        if (dx * dx + dy * dy > 16) continue;
                        const int fx = iwx + dx, fy = iwy + dy;
                        if (!planetoid_.grid.inBounds(fx, fy)) continue;
                        const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                        if (fpq && fpq->lifeId == 0 && isSeedMaterial(fpq->material)) {
                            if (eraseAt(fx, fy)) { ate = true; ateSeed = true; }
                        }
                    }
                }
                // Second pass: if no seed, eat loose Leaf or nibble living plant Leaf
                for (int dy = -3; dy <= 3 && !ate; ++dy) {
                    for (int dx = -3; dx <= 3 && !ate; ++dx) {
                        if (dx * dx + dy * dy > 9) continue;
                        const int fx = iwx + dx, fy = iwy + dy;
                        if (!planetoid_.grid.inBounds(fx, fy)) continue;
                        const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                        if (!fpq || fpq->material != Material::Leaf) continue;
                        if (fpq->lifeId == 0 && fpq->solidGroup == 0) {
                            if (eraseAt(fx, fy)) ate = true;
                        } else if (fpq->lifeId != 0) {
                            if (nibbleOrganismPixel(fpq->lifeId, fx, fy)) ate = true;
                        }
                    }
                }
                if (ate) {
                    const int bonus = ateSeed ? (spec.metabolism.feedBonusTicks * 3 / 2) : spec.metabolism.feedBonusTicks;
                    a.hungerTimer = std::min(maxH, a.hungerTimer + bonus);
                    a.hasFed = true;
                    if (a.adult && a.excreteCredits < 4) ++a.excreteCredits;
                    a.grazeAnimTimer = 22;
                    a.state = AnimalState::Grazing;
                    setWorldPos(a, wx, wy);
                    continue;
                }

                // Seek nearest Seed (strongly preferred!) or Leaf within 22 px
                int bestScore = 999999;
                float foodDot = 0.0f;
                float foodUp = 0.0f;
                for (int dy = -22; dy <= 22; dy += 2) {
                    for (int dx = -22; dx <= 22; dx += 2) {
                        const int d2 = dx * dx + dy * dy;
                        if (d2 > 22 * 22) continue;
                        const int fx = iwx + dx, fy = iwy + dy;
                        if (!planetoid_.grid.inBounds(fx, fy)) continue;
                        const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                        if (!fpq) continue;
                        const bool isSeed = (fpq->lifeId == 0 && fpq->solidGroup == 0 && isSeedMaterial(fpq->material));
                        const bool isLeaf = (fpq->material == Material::Leaf);
                        if (!isSeed && !isLeaf) continue;
                        if (isLeaf && fpq->lifeId != 0) {
                            const Organism* fo = findOrganism(fpq->lifeId);
                            if (!fo || !fo->alive || fo->body.size() < 2 || fo->grazedCooldown > 0) continue;
                        }
                        const int score = isSeed ? d2 : (d2 + 220); // Strongly prefer Seeds over Leaves!
                        if (score < bestScore) {
                            bestScore = score;
                            foodDot = float(dx) * tx + float(dy) * ty;
                            foodUp  = float(dx) * ux + float(dy) * uy;
                        }
                    }
                }
                if (bestScore < 999999) {
                    if (foodUp > 3.2f && std::abs(foodDot) < 6.0f) {
                        // Food is high up in a Tree canopy overhead -> fly up to eat it instead of pacing underneath!
                        a.state = AnimalState::Flying;
                        a.airborne = true;
                        a.jumpCooldown = 26;
                        a.wanderTimer = 90 + int(rng_() % 90U);
                        if (cellFreeBird(wx + ux * 1.2f, wy + uy * 1.2f)) {
                            wx += ux * 1.2f; wy += uy * 1.2f;
                        }
                        setWorldPos(a, wx, wy);
                        continue;
                    }
                    a.state = AnimalState::SeekingFood;
                    if (std::abs(foodDot) > 1.0f) a.facing = (foodDot > 0.0f) ? 1 : -1;
                } else {
                    a.state = AnimalState::Roaming;
                }
            } else if (!hungryB) {
                a.state = (a.grazeAnimTimer > 0) ? AnimalState::Grazing : AnimalState::Roaming;
            }

            // Periodically take off into Flying to look for a Tree to roost in or cruise around!
            if (a.state == AnimalState::Roaming && --a.wanderTimer <= 0) {
                a.wanderTimer = 140 + int(rng_() % 180U);
                if ((rng_() % 100U) < 48U) {
                    a.state = AnimalState::Flying;
                    a.airborne = true;
                    wx += ux * 1.2f; wy += uy * 1.2f;
                    setWorldPos(a, wx, wy);
                    continue;
                } else if ((rng_() % 100U) < 50U) {
                    a.facing = -a.facing;
                }
            }

            // Smooth 60 Hz walking on ground
            if (a.grazeAnimTimer <= 6) {
                const float stepDist = ((a.state == AnimalState::SeekingFood) ? as.chaseSpeed : as.walkSpeed) * 0.22f;
                const float dirX = tx * float(a.facing) * stepDist;
                const float dirY = ty * float(a.facing) * stepDist;
                bool moved = false;
                constexpr float upTries[7] = {0.0f, 0.12f, -0.12f, 0.25f, 0.50f, 0.85f, 1.05f};
                for (float upOff : upTries) {
                    const float nwx = wx + dirX + ux * upOff;
                    const float nwy = wy + dirY + uy * upOff;
                    if (cellFreeBird(nwx, nwy) && hasGroundBird(nwx, nwy)) {
                        wx = nwx; wy = nwy;
                        if (((a.age + int(a.id)) % 7) == 0)
                            a.walkPhase = static_cast<std::uint8_t>((a.walkPhase + 1U) & 1U);
                        moved = true;
                        break;
                    }
                }
                if (!moved && ((a.age + int(a.id)) % 6) == 0) {
                    // Blocked by wall on ground -> launch upward into Flying to clear it!
                    a.state = AnimalState::Flying;
                    a.airborne = true;
                    a.jumpCooldown = 22;
                    a.wanderTimer = 90 + int(rng_() % 100U);
                    if (cellFreeBird(wx + ux * 1.2f, wy + uy * 1.2f)) {
                        wx += ux * 1.2f; wy += uy * 1.2f;
                    }
                }
            }
            setWorldPos(a, wx, wy);
            continue;
        }

        // --- TERRESTRIAL & AMPHIBIOUS MAMMAL HELPERS (Critter, Hog, Bear, Walrus) ---
        auto cellFreeForFeet = [&](float px, float py) -> bool {
            const int cx = int(std::floor(px)), cy = int(std::floor(py));
            if (!planetoid_.grid.inBounds(cx, cy)) return false;
            return isAnimalPassable(particles_.get(planetoid_.grid.at(cx, cy)));
        };
        // Full-footprint clearance check: validates center feet, plus front-nose & back-rump
        // lifted slightly above the floor (so angled/curved planetoid ground doesn't trip the toes!)
        // through mid and head height so snouts/heads NEVER clip into walls or ledges!
        auto footprintClear = [&](float px, float py) -> bool {
            if (!cellFreeForFeet(px, py)) return false;
            const float frontL = float(len) * 0.48f;
            const float backL  = float(len) * 0.40f;
            const float headH  = float(std::max(1, hgt - 1)) * 0.90f;
            const float midH   = headH * 0.55f;
            const float lowH   = std::min(0.55f, midH);
            const float fDir   = float(a.facing);
            // Front nose at low, mid, and head height
            if (!cellFreeForFeet(px + tx * (fDir * frontL) + ux * lowH,  py + ty * (fDir * frontL) + uy * lowH)) return false;
            if (!cellFreeForFeet(px + tx * (fDir * frontL) + ux * midH,  py + ty * (fDir * frontL) + uy * midH)) return false;
            if (!cellFreeForFeet(px + tx * (fDir * frontL) + ux * headH, py + ty * (fDir * frontL) + uy * headH)) return false;
            // Center at head height & back rump at low + mid height
            if (!cellFreeForFeet(px + ux * headH, py + uy * headH)) return false;
            if (!cellFreeForFeet(px - tx * (fDir * backL) + ux * lowH, py - ty * (fDir * backL) + uy * lowH)) return false;
            if (!cellFreeForFeet(px - tx * (fDir * backL) + ux * midH, py - ty * (fDir * backL) + uy * midH)) return false;
            return true;
        };
        auto hasGroundAt = [&](float px, float py) -> bool {
            for (int off = -1; off <= 1; ++off) {
                const int gx = int(std::floor(px - ux + tx * float(off) * 0.8f));
                const int gy = int(std::floor(py - uy + ty * float(off) * 0.8f));
                if (!planetoid_.grid.inBounds(gx, gy)) continue;
                const auto* gp = particles_.get(planetoid_.grid.at(gx, gy));
                if (gp && !isAnimalPassable(gp)) return true;
            }
            return false;
        };
        auto isWaterAt = [&](float px, float py) -> bool {
            const int cx = int(std::floor(px)), cy = int(std::floor(py));
            if (!planetoid_.grid.inBounds(cx, cy)) return false;
            return isSwimWater(particles_.get(planetoid_.grid.at(cx, cy)));
        };

        // Auto-unstuck nudge if a single cell overlaps feet
        if (!cellFreeForFeet(wx, wy)) {
            constexpr float nudges[6][2] = {{1,0},{2,0},{0,1},{0,-1},{1,1},{1,-1}};
            for (const auto& nd : nudges) {
                const float nwx = wx + ux * nd[0] + tx * nd[1];
                const float nwy = wy + uy * nd[0] + ty * nd[1];
                if (cellFreeForFeet(nwx, nwy)) { wx = nwx; wy = nwy; setWorldPos(a, wx, wy); break; }
            }
        }

        // 7. Swimming behavior (surface-bobbing for terrestrial mammals; full 2D diving & Fish-hunting for Walrus!)
        const bool inWater = isWaterAt(wx, wy) || (isWaterAt(wx - ux, wy - uy) && !hasGroundAt(wx, wy));
        if (inWater && as.divesInWater) {
            // AMPHIBIOUS WALRUS UNDERWATER: can dive downward to chase Fish, eat fallen Meat, and surface for air!
            a.airborne = false;
            a.vx = 0.0f; a.vy = 0.0f;
            if (((a.age + int(a.id)) % 7) == 0)
                a.walkPhase = static_cast<std::uint8_t>((a.walkPhase + 1U) & 3U);

            const bool hungryW = (a.hungerTimer < int(float(maxH) * 0.85f));
            // Walrus visibly swims all the way up to the water surface to breathe when breathTimer gets low!
            const bool headSubmerged = isWaterAt(wx + ux * float(hgt) * 0.85f, wy + uy * float(hgt) * 0.85f);
            if (!headSubmerged && a.breathTimer < 120) {
                // Head poked into air at the surface -> take a fresh breath!
                a.breathTimer = 260 + int(rng_() % 140U);
                a.reqTimers[1] = spec.requirements[1].maxTicks;
            }
            const bool needAir = (a.reqTimers[1] < 240) || (headSubmerged && a.breathTimer < 55);
            float moveX = 0.0f, moveY = 0.0f;
            bool acted = false;

            // Eat loose Meat right underwater (including off the seafloor)!
            if (hungryW && ((a.age + int(a.id * 3U)) % 8) == 0) {
                for (int dy = -4; dy <= 4 && !acted; ++dy) {
                    for (int dx = -4; dx <= 4 && !acted; ++dx) {
                        if (dx * dx + dy * dy > 16) continue;
                        const int fx = iwx + dx, fy = iwy + dy;
                        if (!planetoid_.grid.inBounds(fx, fy)) continue;
                        const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                        if (fpq && fpq->material == Material::Meat && fpq->lifeId == 0 && fpq->solidGroup == 0) {
                            if (eraseAt(fx, fy)) {
                                a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                                a.hasFed = true;
                                a.grazeAnimTimer = 18;
                                a.state = AnimalState::Grazing;
                                acted = true;
                            }
                        }
                    }
                }
            }

            if (needAir) {
                // Swim all the way upward to the surface to take a breath!
                moveX = ux * as.chaseSpeed * 0.45f;
                moveY = uy * as.chaseSpeed * 0.45f;
                a.state = AnimalState::Swimming;
            } else if (hungryW && !acted) {
                // First dive down to any fallen Meat (up to 32 px deep on the seafloor!); else hunt nearest Fish!
                int bestMeatD2 = 32 * 32 + 1;
                float mdx = 0.0f, mdy = 0.0f;
                for (int dy = -32; dy <= 32; dy += 2) {
                    for (int dx = -32; dx <= 32; dx += 2) {
                        const int d2 = dx * dx + dy * dy;
                        if (d2 > 32 * 32 || d2 >= bestMeatD2) continue;
                        const int fx = iwx + dx, fy = iwy + dy;
                        if (!planetoid_.grid.inBounds(fx, fy)) continue;
                        const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                        if (fpq && fpq->material == Material::Meat && fpq->lifeId == 0) {
                            bestMeatD2 = d2; mdx = float(dx); mdy = float(dy);
                        }
                    }
                }
                if (bestMeatD2 <= 32 * 32) {
                    const float dm = std::max(1.0f, std::sqrt(float(bestMeatD2)));
                    moveX = (mdx / dm) * as.chaseSpeed * 0.44f;
                    moveY = (mdy / dm) * as.chaseSpeed * 0.44f;
                    if (std::abs(mdx * tx + mdy * ty) > 0.5f) a.facing = ((mdx * tx + mdy * ty) >= 0.0f) ? 1 : -1;
                    a.state = AnimalState::SeekingFood;
                } else {
                    // Hunt nearest Fish underwater (swimming downward/diagonally as needed!)
                    float bestFishD2 = 30.0f * 30.0f;
                    int fishIdx = -1;
                    for (std::size_t fi = 0; fi < animals_.size(); ++fi) {
                        if (!animals_[fi].alive || animals_[fi].species != SpeciesId::Fish) continue;
                        float fx = 0.0f, fy = 0.0f;
                        animalWorldPos(animals_[fi], fx, fy);
                        const float d2 = (fx - wx) * (fx - wx) + (fy - wy) * (fy - wy);
                        if (d2 < bestFishD2) { bestFishD2 = d2; fishIdx = int(fi); }
                    }
                    if (fishIdx >= 0) {
                        auto& fish = animals_[fishIdx];
                        float fx = 0.0f, fy = 0.0f;
                        animalWorldPos(fish, fx, fy);
                        const float ddx = fx - wx, ddy = fy - wy;
                        const float dist = std::max(0.5f, std::hypot(ddx, ddy));
                        moveX = (ddx / dist) * as.chaseSpeed * 0.48f;
                        moveY = (ddy / dist) * as.chaseSpeed * 0.48f;
                        if (std::abs(ddx * tx + ddy * ty) > 0.5f) a.facing = ((ddx * tx + ddy * ty) >= 0.0f) ? 1 : -1;
                        a.state = AnimalState::Hunting;
                        // Bite Fish when in reach!
                        if (dist <= float(len) * 0.55f + 2.5f && a.attackCooldown <= 0) {
                            a.attackCooldown = 34 + int(rng_() % 14U);
                            if ((rng_() % 100U) < 72U) {
                                const auto fs = animalSpec(fish.species);
                                const int dmg = std::max(80, as.attack - fs.robustness);
                                fish.hungerTimer -= dmg;
                                fish.hurtFlashTimer = 14;
                                if (fish.hungerTimer <= 0) killAnimal(fish, "Hunted by Walrus");
                            }
                        }
                    } else {
                        // Patrol deeper into the water looking for Fish!
                        if (--a.wanderTimer <= 0) {
                            a.wanderTimer = 100 + int(rng_() % 140U);
                            if ((rng_() % 100U) < 40U) a.facing = -a.facing;
                        }
                        const float diveBias = isWaterAt(wx - ux * 2.0f, wy - uy * 2.0f) ? -0.06f : 0.06f;
                        moveX = tx * float(a.facing) * as.walkSpeed * 0.36f + ux * diveBias;
                        moveY = ty * float(a.facing) * as.walkSpeed * 0.36f + uy * diveBias;
                        a.state = AnimalState::Swimming;
                    }
                }
            } else {
                // Full Walrus: drift gently upward toward surface & shoreline to lounge!
                if (--a.wanderTimer <= 0) {
                    a.wanderTimer = 120 + int(rng_() % 160U);
                    if ((rng_() % 100U) < 35U) a.facing = -a.facing;
                }
                const float upBias = isWaterAt(wx + ux, wy + uy) ? 0.14f : 0.0f;
                moveX = tx * float(a.facing) * as.walkSpeed * 0.28f + ux * upBias;
                moveY = ty * float(a.facing) * as.walkSpeed * 0.28f + uy * upBias;
                a.state = AnimalState::Swimming;
            }

            const float nwx = wx + moveX, nwy = wy + moveY;
            const bool swimOk = footprintClear(wx, wy) ? footprintClear(nwx, nwy) : cellFreeForFeet(nwx, nwy);
            if (swimOk) {
                wx = nwx; wy = nwy;
            } else if (needAir && footprintClear(wx + tx * float(a.facing) * 0.45f, wy + ty * float(a.facing) * 0.45f)) {
                // Blocked overhead (e.g., floating Pumice!) while surfacing for air -> swim sideways around it!
                wx += tx * float(a.facing) * 0.45f;
                wy += ty * float(a.facing) * 0.45f;
            } else if (!isWaterAt(wx + ux, wy + uy) && footprintClear(wx + tx * float(a.facing) * 0.5f + ux, wy + ty * float(a.facing) * 0.5f + uy)) {
                // Climb back out onto the beach!
                wx += tx * float(a.facing) * 0.5f + ux;
                wy += ty * float(a.facing) * 0.5f + uy;
            } else {
                a.facing = -a.facing;
            }
            setWorldPos(a, wx, wy);
            continue;
        }
        if (inWater) {
            a.airborne = false;
            a.vx = 0.0f; a.vy = 0.0f;
            a.state = AnimalState::Swimming;
            if (isWaterAt(wx + ux, wy + uy)) {
                const float nwx = wx + ux * 0.36f, nwy = wy + uy * 0.36f;
                if (cellFreeForFeet(nwx, nwy)) { wx = nwx; wy = nwy; }
            } else {
                const float bob = std::sin(float(a.age) * 0.14f + float(a.id) * 1.7f) * 0.08f;
                const float nwx = wx + ux * bob, nwy = wy + uy * bob;
                if (cellFreeForFeet(nwx, nwy) && (isWaterAt(nwx, nwy) || isWaterAt(nwx - ux, nwy - uy))) {
                    wx = nwx; wy = nwy;
                }
            }
            if (--a.wanderTimer <= 0) {
                a.wanderTimer = 110 + int(rng_() % 160U);
                if ((rng_() % 100U) < 35U) a.facing = -a.facing;
            }
            const float swimDist = as.walkSpeed * 0.11f;
            const float dirX = tx * float(a.facing) * swimDist;
            const float dirY = ty * float(a.facing) * swimDist;
            bool swam = false;
            constexpr float shoreTries[3] = {0.0f, 1.0f, 2.0f};
            for (float upOff : shoreTries) {
                if (upOff > 0.0f && !cellFreeForFeet(wx + ux, wy + uy)) continue;
                const float nwx = wx + dirX + ux * upOff;
                const float nwy = wy + dirY + uy * upOff;
                if (cellFreeForFeet(nwx, nwy) && (upOff == 0.0f || hasGroundAt(nwx, nwy) || isWaterAt(nwx, nwy))) {
                    wx = nwx; wy = nwy;
                    if (((a.age + int(a.id)) % 8) == 0)
                        a.walkPhase = static_cast<std::uint8_t>((a.walkPhase + 1U) & 3U);
                    swam = true;
                    break;
                }
            }
            if (!swam && ((a.age + int(a.id)) % 6) == 0) {
                if (a.jumpCooldown <= 0) {
                    a.vx = ux * 1.05f + tx * float(a.facing) * 0.55f;
                    a.vy = uy * 1.05f + ty * float(a.facing) * 0.55f;
                    a.airborne = true;
                    a.jumpCooldown = 28;
                } else {
                    a.facing = -a.facing;
                }
            }
            setWorldPos(a, wx, wy);
            continue;
        }

        const bool groundedNow = (g.strength > 0.0f) && hasGroundAt(wx, wy) && cellFreeForFeet(wx, wy);
        if (!groundedNow && !a.airborne) a.airborne = true;

        // 8. Airborne / Jumping physics
        if (a.airborne) {
            a.state = AnimalState::Airborne;
            if (g.strength > 0.0f) { a.vx -= ux * 0.095f; a.vy -= uy * 0.095f; }
            const float spd = std::hypot(a.vx, a.vy);
            if (spd > 4.5f) { a.vx *= 4.5f / spd; a.vy *= 4.5f / spd; }
            const int subSteps = std::max(1, int(std::ceil(spd * 1.5f)));
            const float svx = a.vx / float(subSteps), svy = a.vy / float(subSteps);
            for (int st = 0; st < subSteps; ++st) {
                const float vUp = svx * ux + svy * uy;
                const float vTan = svx * tx + svy * ty;
                const float uWx = wx + ux * vUp, uWy = wy + uy * vUp;
                const bool uOk = (vUp > 0.0f && footprintClear(wx, wy))
                                     ? footprintClear(uWx, uWy)
                                     : cellFreeForFeet(uWx, uWy);
                if (uOk) {
                    wx = uWx; wy = uWy;
                } else {
                    if (vUp < 0.0f) { a.vx = 0.0f; a.vy = 0.0f; a.airborne = false; break; }
                    else {
                        const float fullUp = a.vx * ux + a.vy * uy;
                        if (fullUp > 0.0f) { a.vx -= ux * fullUp; a.vy -= uy * fullUp; }
                    }
                }
                const float tWx = wx + tx * vTan, tWy = wy + ty * vTan;
                const bool tOk = footprintClear(wx, wy) ? footprintClear(tWx, tWy) : cellFreeForFeet(tWx, tWy);
                if (tOk) {
                    wx = tWx; wy = tWy;
                } else {
                    const float fullTan = a.vx * tx + a.vy * ty;
                    a.vx -= tx * fullTan; a.vy -= ty * fullTan;
                }
                const float curVDown = -(a.vx * ux + a.vy * uy);
                if (g.strength > 0.0f && curVDown > 0.0f && hasGroundAt(wx, wy)) {
                    a.vx = 0.0f; a.vy = 0.0f; a.airborne = false;
                    break;
                }
            }
            setWorldPos(a, wx, wy);
            continue;
        }

        // Grounded: settle feet gently flush against terrain surface (small 0.12 px step avoids vertical sawtooth!)
        if (cellFreeForFeet(wx - ux * 0.12f, wy - uy * 0.12f)) {
            wx -= ux * 0.12f; wy -= uy * 0.12f;
            setWorldPos(a, wx, wy);
        }

        // 9. Combat, Hunting, Retaliation, Pack Defense, & Proactive Fleeing!
        bool inCombatOrFlee = false;
        const bool hungry = (a.hungerTimer < int(float(maxH) * (as.huntsPrey ? 0.85f : 0.72f)));

        // Validate existing combat target
        int targetIdx = findAnimalIdx(a.combatTargetId);
        if (targetIdx < 0) {
            a.combatTargetId = 0;
            a.huntAttempts = 0;
        } else {
            float txPos = 0.0f, tyPos = 0.0f;
            animalWorldPos(animals_[targetIdx], txPos, tyPos);
            const float d2 = (txPos - wx) * (txPos - wx) + (tyPos - wy) * (tyPos - wy);
            // Break off if target escaped far away, predator is full, or defender's attacker gave up / retreated!
            const bool attackerRetreated = (!as.huntsPrey &&
                (animals_[targetIdx].giveUpCooldown > 0 || (animals_[targetIdx].combatTargetId == 0 && d2 > 8.0f * 8.0f)));
            const float breakDist = (a.species == SpeciesId::Bear) ? 58.0f : 38.0f;
            if (d2 > breakDist * breakDist || (as.huntsPrey && !hungry) || attackerRetreated) {
                a.combatTargetId = 0;
                a.huntAttempts = 0;
                targetIdx = -1;
            }
        }

        // If actively fighting/hunting a valid target, chase & lunge-attack!
        if (targetIdx >= 0) {
            inCombatOrFlee = true;
            auto& vic = animals_[targetIdx];
            float vxPos = 0.0f, vyPos = 0.0f;
            animalWorldPos(vic, vxPos, vyPos);
            const float ddx = vxPos - wx, ddy = vyPos - wy;
            const float dist = std::hypot(ddx, ddy);
            const float dotT = ddx * tx + ddy * ty;
            if (std::abs(dotT) > 0.5f) a.facing = (dotT >= 0.0f) ? 1 : -1;
            a.state = as.huntsPrey ? AnimalState::Hunting : AnimalState::Fighting;

            const float reach = float(len) * 0.55f + 2.5f;
            if (dist <= reach && a.attackCooldown <= 0) {
                a.attackCooldown = 36 + int(rng_() % 16U);
                ++a.huntAttempts;
                // Visual lunge-hop toward victim!
                a.vx = ux * 0.65f + tx * float(a.facing) * 0.72f;
                a.vy = uy * 0.65f + ty * float(a.facing) * 0.72f;
                a.airborne = true;

                // ~68% hit chance!
                if ((rng_() % 100U) < 68U) {
                    const auto vicSpec = animalSpec(vic.species);
                    const float attScale = a.adult ? 1.0f : 0.55f;
                    const float vicScale = vic.adult ? 1.0f : 0.60f;
                    const int dmg = std::max(60, int(float(as.attack) * attScale) - int(float(vicSpec.robustness) * vicScale));
                    vic.hungerTimer -= dmg;
                    vic.hurtFlashTimer = 14;
                    if (vic.hungerTimer <= 0) {
                        killAnimal(vic, "Hunted");
                        // 0.37.3 Predator immediately gets a bite on a successful kill (plus the dropped Meat/Bone)!
                        if (as.huntsPrey) {
                            a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                            a.hasFed = true;
                            if (a.adult && a.excreteCredits < 4) ++a.excreteCredits;
                        }
                        a.combatTargetId = 0;
                        a.huntAttempts = 0;
                    } else {
                        // Victim retaliation?
                        if (vic.combatTargetId == 0 && int(rng_() % 100U) < vicSpec.retaliatePct) {
                            vic.combatTargetId = a.id;
                            vic.state = AnimalState::Fighting;
                        }
                        // Herd/pack response from nearby same-species neighbors within 24 px!
                        for (auto& ally : animals_) {
                            if (!ally.alive || ally.id == vic.id || ally.id == a.id || ally.species != vic.species) continue;
                            float ax = 0.0f, ay = 0.0f;
                            animalWorldPos(ally, ax, ay);
                            if ((ax - vxPos) * (ax - vxPos) + (ay - vyPos) * (ay - vyPos) > 24.0f * 24.0f) continue;
                            if (vicSpec.packDefendPct > 0 && ally.combatTargetId == 0 &&
                                int(rng_() % 100U) < vicSpec.packDefendPct) {
                                ally.combatTargetId = a.id;
                                ally.state = AnimalState::Fighting;
                            } else if (vicSpec.fleesPredators && ally.combatTargetId == 0) {
                                const float fDot = (ax - wx) * tx + (ay - wy) * ty;
                                ally.facing = (fDot >= 0.0f) ? 1 : -1;
                                ally.state = AnimalState::Fleeing;
                            }
                        }
                    }
                }
                // 0.37.3 Predator give-up check: ONLY retreat if wounded by active retaliation, or after many
                // failed lunges (never give up simply because the predator is hungry!).
                const bool hurtByPrey = (vic.alive && vic.combatTargetId == a.id && a.hurtFlashTimer > 0 &&
                                         a.hungerTimer < int(float(maxH) * 0.25f));
                if (as.huntsPrey && (a.huntAttempts >= 12 || hurtByPrey)) {
                    a.combatTargetId = 0;
                    a.huntAttempts = 0;
                    a.giveUpCooldown = 180;
                    a.facing = -a.facing;
                    a.state = AnimalState::Roaming;
                }
            }
        }

        // Proactive fleeing for prey species (Critters, or wounded Hogs < 45% HP)
        if (!inCombatOrFlee && (as.fleesPredators || (!as.huntsPrey && a.hungerTimer < int(float(maxH) * 0.45f)))) {
            if (((a.age + int(a.id)) & 7) == 0) {
                for (const auto& pred : animals_) {
                    if (!pred.alive || pred.id == a.id || !animalSpec(pred.species).huntsPrey) continue;
                    float px = 0.0f, py = 0.0f;
                    animalWorldPos(pred, px, py);
                    if ((px - wx) * (px - wx) + (py - wy) * (py - wy) <= 20.0f * 20.0f) {
                        const float awayDot = (wx - px) * tx + (wy - py) * ty;
                        a.facing = (awayDot >= 0.0f) ? 1 : -1;
                        a.state = AnimalState::Fleeing;
                        inCombatOrFlee = true;
                        break;
                    }
                }
            } else if (a.state == AnimalState::Fleeing) {
                inCombatOrFlee = true;
            }
        }

        // 10. Eating, Carrion Scavenging, Grazing, & Predator Target Acquisition!
        if (!inCombatOrFlee && hungry && ((a.age + int(a.id * 3U)) % 10) == 0) {
            bool ate = false;
            const int noseX = int(std::floor(wx + tx * float(a.facing) * (float(len) * 0.45f)));
            const int noseY = int(std::floor(wy + ty * float(a.facing) * (float(len) * 0.45f)));
            for (int dy = -3; dy <= 3 && !ate; ++dy) {
                for (int dx = -3; dx <= 3 && !ate; ++dx) {
                    if (dx * dx + dy * dy > 9) continue;
                    const int fx = noseX + dx, fy = noseY + dy;
                    if (!planetoid_.grid.inBounds(fx, fy)) continue;
                    const ParticleHandle fh = planetoid_.grid.at(fx, fy);
                    if (!fh) continue;
                    const auto* fpq = particles_.get(fh);
                    if (!fpq) continue;
                    const bool isMeatBone = (a.species == SpeciesId::Walrus)
                        ? (fpq->material == Material::Meat)
                        : (fpq->material == Material::Meat || fpq->material == Material::Bone);
                    const bool isPlantFood = (fpq->material == Material::Leaf || fpq->material == Material::Fungus ||
                                              fpq->material == Material::Spaghetti);
                    if (as.eatsCarrion && isMeatBone && fpq->lifeId == 0 && fpq->solidGroup == 0) {
                        if (eraseAt(fx, fy)) ate = true;
                    } else if (as.eatsPlants && isPlantFood) {
                        if (fpq->lifeId == 0 && fpq->solidGroup == 0) {
                            if (eraseAt(fx, fy)) ate = true;
                        } else if (fpq->lifeId != 0) {
                            if (nibbleOrganismPixel(fpq->lifeId, fx, fy)) ate = true;
                        }
                    }
                }
            }
            if (ate) {
                a.hungerTimer = std::min(maxH, a.hungerTimer + spec.metabolism.feedBonusTicks);
                a.hasFed = true;
                if (a.adult && a.excreteCredits < 4) ++a.excreteCredits;
                a.grazeAnimTimer = 24;
                a.state = AnimalState::Grazing;
                continue;
            }

            // Seek nearest edible food on the ground/plants (wider scent radius for Bears!)
            const int foodRad = (a.species == SpeciesId::Bear) ? 34 : 20;
            int bestD2 = foodRad * foodRad + 1;
            float foodDot = 0.0f;
            bool foundFood = false;
            for (int dy = -foodRad; dy <= foodRad; dy += 2) {
                for (int dx = -foodRad; dx <= foodRad; dx += 2) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > foodRad * foodRad || d2 >= bestD2) continue;
                    const int fx = iwx + dx, fy = iwy + dy;
                    if (!planetoid_.grid.inBounds(fx, fy)) continue;
                    const auto* fpq = particles_.get(planetoid_.grid.at(fx, fy));
                    if (!fpq) continue;
                    const bool okCarrion = as.eatsCarrion && fpq->lifeId == 0 &&
                        ((a.species == SpeciesId::Walrus)
                            ? (fpq->material == Material::Meat)
                            : (fpq->material == Material::Meat || fpq->material == Material::Bone));
                    const bool okPlant = as.eatsPlants &&
                        (fpq->material == Material::Leaf || fpq->material == Material::Fungus ||
                         fpq->material == Material::Spaghetti);
                    if (!okCarrion && !okPlant) continue;
                    if (okPlant && fpq->lifeId != 0) {
                        // Ground mammals skip high-up canopy leaves (> 4.5 px overhead) so they don't pace beneath tall trees!
                        if (float(dx) * ux + float(dy) * uy > 4.5f) continue;
                        const Organism* fo = findOrganism(fpq->lifeId);
                        if (!fo || !fo->alive || fo->body.size() < 2 || fo->grazedCooldown > 0) continue;
                    }
                    bestD2 = d2;
                    foodDot = float(dx) * tx + float(dy) * ty;
                    foundFood = true;
                }
            }
            if (foundFood) {
                a.state = AnimalState::SeekingFood;
                if (std::abs(foodDot) > 1.0f) a.facing = (foodDot > 0.0f) ? 1 : -1;
            } else if (as.huntsPrey && a.giveUpCooldown <= 0) {
                // No carrion nearby -> hunt nearest smaller animal (48 px for Bears, 28 px for Walruses)!
                const float huntRad = (a.species == SpeciesId::Bear) ? 48.0f : 28.0f;
                float bestPreyD2 = huntRad * huntRad;
                std::uint32_t preyId = 0;
                const int mySize = len * hgt;
                for (const auto& prey : animals_) {
                    if (!prey.alive || prey.id == a.id || prey.species == a.species) continue;
                    const auto ps = animalSpec(prey.species);
                    if (a.species == SpeciesId::Walrus) {
                        if (prey.species != SpeciesId::Fish) continue; // Walrus ONLY hunts Fish!
                    } else {
                        if (ps.flies || ps.aquaticOnly) continue; // Bears hunt ground mammals, not flying Bees or underwater Fish!
                    }
                    const int preySize = (prey.adult ? ps.adultLen * ps.adultHgt : ps.babyLen * ps.babyHgt);
                    if (preySize >= mySize) continue; // Only hunt smaller animals!
                    float px = 0.0f, py = 0.0f;
                    animalWorldPos(prey, px, py);
                    const float d2 = (px - wx) * (px - wx) + (py - wy) * (py - wy);
                    if (d2 < bestPreyD2) { bestPreyD2 = d2; preyId = prey.id; }
                }
                if (preyId != 0) {
                    a.combatTargetId = preyId;
                    a.huntAttempts = 0;
                    a.state = AnimalState::Hunting;
                } else {
                    a.state = AnimalState::Roaming;
                }
            } else {
                a.state = AnimalState::Roaming;
            }
        } else if (!inCombatOrFlee && !hungry) {
            a.state = (a.grazeAnimTimer > 0) ? AnimalState::Grazing : AnimalState::Roaming;
        }

        if (a.state == AnimalState::Roaming && --a.wanderTimer <= 0) {
            a.wanderTimer = 140 + int(rng_() % 200U);
            if (a.species == SpeciesId::Walrus) {
                // Walruses love hanging out near Water/Brine (where the Fish are!)
                int bestWD2 = 28 * 28 + 1;
                float wDot = 0.0f;
                for (int dy = -28; dy <= 28; dy += 4) {
                    for (int dx = -28; dx <= 28; dx += 4) {
                        const int d2 = dx * dx + dy * dy;
                        if (d2 > 28 * 28 || d2 >= bestWD2) continue;
                        const int nx = iwx + dx, ny = iwy + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (isSwimWater(particles_.get(planetoid_.grid.at(nx, ny)))) {
                            bestWD2 = d2; wDot = float(dx) * tx + float(dy) * ty;
                        }
                    }
                }
                if (bestWD2 <= 28 * 28 && bestWD2 > 6 * 6 && std::abs(wDot) > 1.0f) {
                    a.facing = (wDot > 0.0f) ? 1 : -1;
                } else if ((rng_() % 100U) < 42U) {
                    a.facing = -a.facing;
                }
            } else if ((rng_() % 100U) < 42U) {
                a.facing = -a.facing;
            }
        }

        // 11. Smooth 60 Hz continuous walking (no 5-tick stutter on moving planetoids!)
        if (a.grazeAnimTimer <= 6) {
            const bool urgent = (a.state == AnimalState::SeekingFood || a.state == AnimalState::Hunting ||
                                 a.state == AnimalState::Fleeing || a.state == AnimalState::Fighting);
            const float stepDist = (urgent ? as.chaseSpeed : as.walkSpeed) * 0.22f;
            const float dirX = tx * float(a.facing) * stepDist;
            const float dirY = ty * float(a.facing) * stepDist;
            bool moved = false;
            constexpr float upTries[7] = {0.0f, 0.12f, -0.12f, 0.25f, 0.50f, 0.85f, 1.05f};
            for (float upOff : upTries) {
                if (upOff > 0.30f && !cellFreeForFeet(wx + ux * upOff, wy + uy * upOff)) continue;
                const float nwx = wx + dirX + ux * upOff;
                const float nwy = wy + dirY + uy * upOff;
                if (footprintClear(nwx, nwy) && hasGroundAt(nwx, nwy)) {
                    wx = nwx; wy = nwy;
                    setWorldPos(a, wx, wy);
                    if (((a.age + int(a.id)) % 7) == 0)
                        a.walkPhase = static_cast<std::uint8_t>((a.walkPhase + 1U) & 3U);
                    moved = true;
                    break;
                }
            }
            if (!moved && ((a.age + int(a.id)) % 5) == 0) {
                if (a.jumpCooldown <= 0) {
                    const float noseFwd = float(len) * 0.45f;
                    const bool hasOverhang =
                        !cellFreeForFeet(wx + tx * float(a.facing) * noseFwd + ux,
                                         wy + ty * float(a.facing) * noseFwd + uy) ||
                        !cellFreeForFeet(wx + tx * float(a.facing) * noseFwd + ux * 2.0f,
                                         wy + ty * float(a.facing) * noseFwd + uy * 2.0f);
                    if (hasOverhang) {
                        for (float back : {2.1f, 1.5f, 1.0f}) {
                            const float bwx = wx - tx * float(a.facing) * back;
                            const float bwy = wy - ty * float(a.facing) * back;
                            if (cellFreeForFeet(bwx, bwy)) { wx = bwx; wy = bwy; setWorldPos(a, wx, wy); break; }
                        }
                    }
                    const float jumpUp = hasOverhang ? 1.48f : 1.12f;
                    const float jumpFwd = hasOverhang ? 0.56f : 0.60f;
                    a.vx = ux * jumpUp + tx * float(a.facing) * jumpFwd;
                    a.vy = uy * jumpUp + ty * float(a.facing) * jumpFwd;
                    a.airborne = true;
                    a.jumpCooldown = 26;
                    a.state = AnimalState::Airborne;
                } else {
                    a.facing = -a.facing;
                }
            }
        }
    }

    std::erase_if(animals_, [](const Animal& a) { return !a.alive; });
    if ((tickCount_ & 31ULL) == 0ULL) updateScarabSteering();
}

void Simulation::updateScarabSteering() {
    auto& grids = planetoid_.field.grids;
    if (grids.empty() || animals_.empty()) return;

    std::vector<std::vector<std::size_t>> starSwarms(grids.size());
    bool anyScarab = false;
    for (std::size_t ai = 0; ai < animals_.size(); ++ai) {
        auto& a = animals_[ai];
        if (!a.alive || a.species != SpeciesId::Scarab) continue;
        anyScarab = true;
        a.scarabSteering = false;
        if (a.scarabTargetStar != 0 || a.scarabTired) continue;
        float wx = 0.0f, wy = 0.0f;
        animalWorldPos(a, wx, wy);
        for (int gi = 0; gi < int(grids.size()); ++gi) {
            if (!isStarGravityGrid(grids[gi])) continue;
            const Vec2 gp = grids[gi].position();
            const float starR = std::clamp(std::sqrt(std::max(16.0f, grids[gi].mass() / (34.0f * 3.14159f))), 4.0f, 36.0f);
            const float d2 = (gp.x - wx) * (gp.x - wx) + (gp.y - wy) * (gp.y - wy);
            if (d2 <= (starR + 30.0f) * (starR + 30.0f)) {
                starSwarms[static_cast<std::size_t>(gi)].push_back(ai);
                break;
            }
        }
    }
    if (!anyScarab) return;

    struct PlanetZone { float x, y, avoidR; };
    std::vector<PlanetZone> planets;
    for (const auto& g : grids) {
        if (!g.natural() || g.rail.strength <= 0.0f || g.isWhiteHole) continue;
        if (isStarGravityGrid(g)) continue;
        const Vec2 gp = g.position();
        planets.push_back({gp.x, gp.y, g.inner() + 85.0f});
    }

    auto isEligibleFuelGas = [](Material m) {
        return m == Material::Hydrogen || m == Material::Helium ||
               m == Material::Nitrogen || m == Material::Oxygen;
    };

    for (std::size_t gi = 0; gi < grids.size(); ++gi) {
        const auto& swarm = starSwarms[gi];
        if (swarm.size() < 2U) continue;
        auto& sg = grids[gi];
        const Vec2 sp = sg.position();

        bool tooCloseToPlanet = false;
        for (const auto& pz : planets) {
            const float dx = sp.x - pz.x, dy = sp.y - pz.y;
            const float d = std::hypot(dx, dy);
            if (d < pz.avoidR && d > 1.0f) {
                sg.impulse.x = std::clamp(sg.impulse.x * 0.85f + (dx / d) * 0.06f, -0.8f, 0.8f);
                sg.impulse.y = std::clamp(sg.impulse.y * 0.85f + (dy / d) * 0.06f, -0.8f, 0.8f);
                tooCloseToPlanet = true;
                break;
            }
        }
        if (tooCloseToPlanet) continue;

        float secSumX[8]{}, secSumY[8]{};
        int secCnt[8]{};
        const float starR = std::clamp(std::sqrt(std::max(16.0f, sg.mass() / (34.0f * 3.14159f))), 4.0f, 36.0f);
        const int innerSkip2 = int((starR + 3.0f) * (starR + 3.0f));
        constexpr int ScanRad = 520;
        constexpr int Stride = 8;
        const int sx0 = int(std::lround(sp.x)), sy0 = int(std::lround(sp.y));
        for (int dy = -ScanRad; dy <= ScanRad; dy += Stride) {
            for (int dx = -ScanRad; dx <= ScanRad; dx += Stride) {
                const int d2 = dx * dx + dy * dy;
                if (d2 < innerSkip2 || d2 > ScanRad * ScanRad) continue;
                const int wx = sx0 + dx, wy = sy0 + dy;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(wx, wy));
                if (!q || !q->alive || !isEligibleFuelGas(q->material)) continue;
                bool inPlanetAtmo = false;
                for (const auto& pz : planets) {
                    const float pdx = float(wx) - pz.x, pdy = float(wy) - pz.y;
                    if (pdx * pdx + pdy * pdy <= pz.avoidR * pz.avoidR) { inPlanetAtmo = true; break; }
                }
                if (inPlanetAtmo) continue;
                float ang = std::atan2(float(dy), float(dx));
                if (ang < 0.0f) ang += 2.0f * std::numbers::pi_v<float>;
                const int sec = std::clamp(int(ang / (0.25f * std::numbers::pi_v<float>)), 0, 7);
                secSumX[sec] += float(dx);
                secSumY[sec] += float(dy);
                ++secCnt[sec];
            }
        }

        int bestSec = -1, bestCnt = 4;
        for (int s = 0; s < 8; ++s) {
            if (secCnt[s] > bestCnt) { bestCnt = secCnt[s]; bestSec = s; }
        }
        if (bestSec < 0) {
            // Reached the cloud (or no distant cloud): if still inside a larger planet's orbital radius
            // and falling inward or lacking horizontal orbital speed, gently circularize the star's orbit
            // at its new location (bringing the captured gas cloud along for the ride)!
            int hostPlanetIdx = -1;
            float bestPD2 = 1e18f;
            for (int pi = 0; pi < int(grids.size()); ++pi) {
                const auto& pg = grids[pi];
                if (!pg.natural() || pg.rail.strength <= 0.0f || pg.isWhiteHole || pg.mass() <= sg.mass()) continue;
                if (isStarGravityGrid(pg)) continue;
                const Vec2 pp = pg.position();
                const float dx = sp.x - pp.x, dy = sp.y - pp.y;
                const float d = std::hypot(dx, dy);
                if (d >= pg.inner() + 15.0f && d < pg.outer() && d * d < bestPD2) {
                    bestPD2 = d * d;
                    hostPlanetIdx = pi;
                }
            }
            if (hostPlanetIdx >= 0) {
                const auto& pg = grids[hostPlanetIdx];
                const Vec2 pp = pg.position();
                const float rx = sp.x - pp.x, ry = sp.y - pp.y;
                const float r = std::max(1.0f, std::hypot(rx, ry));
                const float rnx = rx / r, rny = ry / r;
                // Tangential unit vector (clockwise by default, or matching current tangential motion)
                float tnx = -rny, tny = rnx;
                const float curTan = sg.impulse.x * tnx + sg.impulse.y * tny;
                if (curTan < -0.02f) { tnx = -tnx; tny = -tny; }
                const float curRad = sg.impulse.x * rnx + sg.impulse.y * rny;
                // Target circular orbital speed using the same G-scaling as Simulation::orbit()
                const float k = 0.00018f * (float(settings_.driftPercent) / 100.0f);
                const float orbSpd = std::clamp(std::sqrt(std::max(0.0f, k * (pg.mass() + sg.mass()) / r)), 0.08f, 0.45f);
                const float absTan = std::abs(curTan);
                if (curRad < -0.02f || absTan < orbSpd * 0.72f) {
                    const float wantVx = tnx * orbSpd;
                    const float wantVy = tny * orbSpd;
                    const float dVx = wantVx - sg.impulse.x, dVy = wantVy - sg.impulse.y;
                    const float dVm = std::max(1e-4f, std::hypot(dVx, dVy));
                    sg.impulse.x = std::clamp(sg.impulse.x * 0.84f + wantVx * 0.16f, -0.8f, 0.8f);
                    sg.impulse.y = std::clamp(sg.impulse.y * 0.84f + wantVy * 0.16f, -0.8f, 0.8f);
                    for (std::size_t ai : swarm) {
                        animals_[ai].scarabSteering = true;
                        animals_[ai].scarabSteerDirX = dVx / dVm;
                        animals_[ai].scarabSteerDirY = dVy / dVm;
                    }
                }
            }
            continue;
        }

        const float tx = secSumX[bestSec] / float(bestCnt);
        const float ty = secSumY[bestSec] / float(bestCnt);
        const float tDist = std::max(1.0f, std::hypot(tx, ty));
        const float dirX = tx / tDist, dirY = ty / tDist;

        bool pathHitsPlanet = false;
        for (const auto& pz : planets) {
            const float px = pz.x - sp.x, py = pz.y - sp.y;
            const float proj = px * dirX + py * dirY;
            if (proj <= 0.0f || proj > tDist + pz.avoidR) continue;
            const float perp = std::abs(px * (-dirY) + py * dirX);
            if (perp < pz.avoidR) { pathHitsPlanet = true; break; }
        }
        if (pathHitsPlanet) continue;

        // Coordinate the swarm: line up on the trailing hemisphere, flutter golden wings, and propel the star!
        for (std::size_t ai : swarm) {
            animals_[ai].scarabSteering = true;
            animals_[ai].scarabSteerDirX = dirX;
            animals_[ai].scarabSteerDirY = dirY;
        }
        const float targetSpd = std::min(0.20f, 0.07f + 0.022f * float(swarm.size()));
        sg.impulse.x = std::clamp(sg.impulse.x * 0.84f + dirX * targetSpd * 0.16f, -0.8f, 0.8f);
        sg.impulse.y = std::clamp(sg.impulse.y * 0.84f + dirY * targetSpd * 0.16f, -0.8f, 0.8f);
        recordHistory(sg.body, HistoryCategory::Hazard, "hazard:scarab_steer",
                      "Scarab swarm steering star toward gas cloud", sp.x, sp.y);
    }
}

std::vector<AnimalRenderInfo> Simulation::animalRenderList() const {
    std::vector<AnimalRenderInfo> out;
    out.reserve(animals_.size());
    for (const auto& a : animals_) {
        if (!a.alive) continue;
        float wx = 0.0f, wy = 0.0f;
        animalWorldPos(a, wx, wy);
        const auto as = animalSpec(a.species);
        const bool wingAnim = a.airborne || (a.species == SpeciesId::Scarab && (a.scarabSteering || a.scarabTargetStar != 0));
        out.push_back(AnimalRenderInfo{
            a.id, a.species, a.owner, wx, wy, a.ux, a.uy,
            a.adult ? as.adultLen : as.babyLen,
            a.adult ? as.adultHgt : as.babyHgt,
            a.facing, a.variant, a.walkPhase,
            a.adult, wingAnim, a.grazeAnimTimer > 0,
            a.hurtFlashTimer > 0, a.frozen
        });
    }
    return out;
}

std::optional<AnimalInspectInfo> Simulation::inspectAnimal(std::uint32_t id) const {
    for (const auto& a : animals_) {
        if (!a.alive || a.id != id) continue;
        const auto spec = speciesSpec(a.species);
        return AnimalInspectInfo{
            a.id, a.species, a.adult, a.age, a.maxAge, a.growTimer,
            a.hungerTimer, spec.metabolism.maxHungerTicks, a.reproTimer,
            a.temperature, a.state, a.mothPhase, a.scarabFuelCharge, a.astrophageEnergy, a.reqTimers, a.reqMet
        };
    }
    return std::nullopt;
}

std::uint32_t Simulation::animalAt(float wx, float wy) const {
    std::uint32_t bestId = 0;
    float bestD2 = 25.0f; // 5-px generous hover radius for larger animals too
    for (const auto& a : animals_) {
        if (!a.alive) continue;
        float ax = 0.0f, ay = 0.0f;
        animalWorldPos(a, ax, ay);
        const auto as = animalSpec(a.species);
        const float h = float(a.adult ? as.adultHgt : as.babyHgt);
        const float cx = ax + a.ux * (h * 0.5f);
        const float cy = ay + a.uy * (h * 0.5f);
        const float d2 = (cx - wx) * (cx - wx) + (cy - wy) * (cy - wy);
        if (d2 < bestD2) { bestD2 = d2; bestId = a.id; }
    }
    return bestId;
}

} // namespace sim
