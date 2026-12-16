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
      rng_(0xC0A1E5CEU) {
    seedDemo();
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
    if(material==Material::Lava && origin!=Material{}) {
        auto* p=particles_.get(handle);
        p->phaseOrigin=origin;
        p->temperature=std::min(MaxTemperature,std::max(p->temperature,thermalProperties(origin).heatPoint+100));
    }
    if(material==Material::Bremsstrahlite) {
        auto* radioactive=particles_.get(handle);
        radioactive->aux0=std::uniform_int_distribution<int>(40,120)(radiationRng_);
        radioactive->countdown=std::uniform_int_distribution<int>(100,300)(radiationRng_);
        radioactiveHandles_.push_back(handle);
    }
    if (!isSolid(material)) scheduled_.push_back(handle);
    if(particles_.get(handle)->temperature!=AmbientTemperature) thermalActive_=true;
    return true;
}

bool Simulation::mixPair(int x, int y, int nx, int ny) {
    if (std::abs(x - nx) > 1 || std::abs(y - ny) > 1) return false;
    const auto a = planetoid_.grid.at(x, y), b = planetoid_.grid.at(nx, ny);
    auto* first = particles_.get(a);
    auto* second = particles_.get(b);
    if (!first || !second || a == b || isSolid(first->material) ||
        isSolid(second->material) || !swapParticles(a, b)) return false;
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
    if (natural_ && !isSolid(p->material)) discoveryPending_ = true;
    return particles_.destroy(handle);
}

void Simulation::clear() {
    photons_.clear(); photonCells_.clear(); radioactiveHandles_.clear();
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
    thermalActive_=false;
    setRails({});
    ++tickCount_;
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

void Simulation::updateMaterial(ParticleHandle handle, Particle& particle) {
    if (isSolid(particle.material)) return;
    if (natural_ && particle.owner<0) {
        advanceDebris(handle,particle);
        return;
    }
    auto gravity = materialGravity(particle.x(), particle.y(), planetoid_,particle.material);
    if (gravity.strength == 0) return;
    // Track support through grains as well as liquid. A passing grain
    // cannot support a drop until it is itself supported. Keep counting
    // independently of the slider so live changes preserve contact age.
    const int nx = particle.x() + static_cast<int>(std::round(gravity.x));
    const int ny = particle.y() + static_cast<int>(std::round(gravity.y));
    const auto* below = particles_.get(planetoid_.grid.at(nx, ny));
    const bool braced = particle.material == Material::Clay && (!below || isLiquid(below->material)) &&
                        clayBraced(particle.x(), particle.y(), {gravity.x, gravity.y});
    if (braced || gravity.distance < 1 || (below && isSolid(below->material))) {
        particle.blockedTicks = MaxDelay;
    } else if (!below || !below->blockedTicks) {
        particle.blockedTicks = 0;
    } else if (particle.blockedTicks < MaxDelay) {
        ++particle.blockedTicks;
    }
    const bool packed = planetoid_.grid.layer(particle.owner).surrounded(
        particle.local.x,particle.local.y,particle.material);
    if (!packed && tryDensitySort(handle,particle,gravity.potential)) return;

    const MaterialProperties materialProperties = properties(particle.material);
    if (gravity.distance < 1.0f) return;

    const float speed = materialProperties.driftRate * std::min(gravity.strength, 2.0f);
    // Decorrelate the grid directions of unsupported drops as a cloud
    // contracts. Keep the true field for support, sorting and surface flow.
    if (isLiquid(particle.material) && !particle.blockedTicks && particle.owner>=0 &&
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
    if (packed) return;
    const int desiredX = std::abs(particle.motionX) >= 1.0f ? (particle.motionX > 0.0f ? 1 : -1) : 0;
    const int desiredY = std::abs(particle.motionY) >= 1.0f ? (particle.motionY > 0.0f ? 1 : -1) : 0;
    if (desiredX == 0 && desiredY == 0) return;

    // Check repose before axis fallbacks can bypass it on a shallow slope.
    if ((below || braced) && !isLiquid(particle.material)) {
        tryPowderFallback(handle, particle);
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

    if (isLiquid(particle.material)) {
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
        tryPowderFallback(handle, particle);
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
    const auto center = planetoid_.gravityCenter;
    if (natural_) {
        if (discoveryPending_ || settings_ != previousSettings_ ||
            (tickCount_ % 12 == 0 && (tracking_ || sampledRevision_ != planetoid_.grid.revision())))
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
    const int reach = std::max(settings_.liquidSearchDistance, 12) + 3;
    if (planetoid_.grid.updateSleep(reach, wake)) {
        scheduled_.clear();
        auto collect = [&](const ChunkGrid& layer) {
            layer.regions([&](const ChunkGrid::Region& r) {
                if (r.asleep) return;
                r.each([&](int, int, ParticleHandle h) {
                    if (!isSolid(particles_.get(h)->material)) scheduled_.push_back(h);
                });
            });
        };
        collect(planetoid_.grid.free);
        for (const auto& g : field().grids) collect(*g.local);
    }
    // Inside this square no other source can contribute to a material
    // probe or claim a grain. Blending can extend old fields beyond it.
    auto& sources=planetoid_.field.grids;
    const bool blending=std::any_of(sources.begin(),sources.end(),[](const auto& g){return g.blendLeft;});
    if(!blending && sources.size()>1 && !scheduled_.empty()) {
        for(auto& g:sources) {
            float radius=g.inner();
            for(const auto& other:sources) if(&other!=&g) {
                const int distance=std::max(std::abs(g.center.x-other.center.x),
                                            std::abs(g.center.y-other.center.y));
                radius=std::min(radius,float(distance-other.rail.range-1));
            }
            g.exclusiveRadius=radius;
        }
    }
    auto& active = scheduled_;
#ifdef SIM_PROFILE
    profile::change(profile::Shuffle);
#endif
    std::shuffle(active.begin(), active.end(), rng_);
#ifdef SIM_PROFILE
    profile::change(profile::Other);
#endif

    if(profilingEnabled_) timings_.ms[static_cast<std::size_t>(TimingCategory::Scheduling)] +=
        std::chrono::duration<double,std::milli>(Clock::now()-scheduleStart).count();

    // The update list is a snapshot for this tick: each particle is considered
    // at most once. Randomized ordering avoids scan-order bias; all individual
    // movement decisions and search directions are deterministic per particle.
    const std::size_t count = active.size();
    for (std::size_t i = 0; i < count; ++i) {
        const ParticleHandle handle = active[i];
        Particle* particle = particles_.get(handle);
        if (!particle) continue;
        planetoid_.materialFrame = particle->owner;
        if(profilingEnabled_) {
            const auto category=natural_ && particle->owner<0 ? TimingCategory::Debris :
                isLiquid(particle->material) ? TimingCategory::Liquid : TimingCategory::Powder;
            timed(category,[&]{ updateMaterial(handle,*particle); });
        } else updateMaterial(handle,*particle);
    }

    planetoid_.materialFrame = -1;
    if (!debrisSteps_.empty()) timed(TimingCategory::Debris,[&]{ moveDebris(); });
    if (!active.empty()) timed(TimingCategory::Ownership,[&]{ refreshOwners(true); });
    for(auto& g:sources) g.exclusiveRadius=0;
    ++tickCount_;
    if (tickCount_ % 120 == 0 && particles_.activeHandles().size() > particleCount()) {
        particles_.compactActiveList();
        std::erase_if(scheduled_, [&](auto h) { return !particles_.get(h); });
    }
    if(profilingEnabled_) {
        timings_.total=std::chrono::duration<double,std::milli>(Clock::now()-tickStart).count();
        double recorded=0;
        for(double ms:timings_.ms) recorded+=ms;
        timings_.ms[static_cast<std::size_t>(TimingCategory::Other)]=std::max(0.0,timings_.total-recorded);
    }
}

} // namespace sim
