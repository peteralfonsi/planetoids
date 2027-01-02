#ifdef SIM_PROFILE
#include "Profile.hpp"
#endif
#include "Simulation.hpp"

#include <cmath>
#include <map>
#include <numbers>
#include <unordered_map>
#include <unordered_set>


namespace sim {
namespace {
// Weighted syllable choices favor short, pronounceable names.
std::string planetName(std::mt19937& rng) {
    constexpr const char* starts[]={"b","c","d","f","g","k","l","m","n","p","r","s","t","v","z","th","sh","br","dr","qu",""};
    constexpr const char* vowels[]={"a","a","e","e","i","o","o","u","ae","ia","ei"};
    constexpr const char* ends[]={"","","","n","s","r","l","th","nd","x"};
    auto pick=[&](const auto& parts){ return parts[rng()%std::size(parts)]; };
    std::string word;
    const int syllables=2+(rng()%3==0);
    for(int i=0;i<syllables;++i) {
        word+=pick(starts);
        word+=pick(vowels);
    }
    word+=pick(ends);
    word[0]=char(word[0]-'a'+'A');
    return word;
}

// Coarse connected components let a porous ring seed a single field.
// Sparse background dust cannot bridge two otherwise separate bodies.
constexpr int Bin = 16;
constexpr int MaxBodies = 32;
struct Moment {
    std::int64_t mass = 0, gasMass = 0, strangeMass = 0, x = 0, y = 0; // hundredths of a water pixel, doubled coordinates
    bool hasBlackHole = false, hasWhiteHole = false;
    std::vector<ParticleHandle> members;
    void include(ParticleHandle h,const Particle& p) {
        const auto m = std::lround(p.mass*100);
        mass += m;
        if (isGas(p.material)) gasMass += m;
        if (p.material == Material::Strangelet) strangeMass += m;
        if (p.material == Material::BlackHole) hasBlackHole = true;
        if (p.material == Material::WhiteHole) hasWhiteHole = true;
        x += m*(2LL*p.x()+1);
        y += m*(2LL*p.y()+1);
        members.push_back(h);
    }
    void add(const Moment& b) {
        members.insert(members.end(),b.members.begin(),b.members.end());
        mass += b.mass;
        gasMass += b.gasMass;
        strangeMass += b.strangeMass;
        hasBlackHole |= b.hasBlackHole;
        hasWhiteHole |= b.hasWhiteHole;
        x += b.x;
        y += b.y;
    }
    std::int64_t nonGasMass() const { return mass - gasMass; }
    bool gasDominated() const { return mass > 0 && gasMass * 4 > mass * 3; }
    bool strangeDominated() const { return mass > 0 && strangeMass * 4 >= mass * 3; }
    bool meetsCollapse(int formationMass) const {
        if (hasBlackHole || hasWhiteHole) return true;
        const std::int64_t solidThresh = std::int64_t(formationMass) * 100;
        const std::int64_t gasThresh = std::int64_t(std::max(5000, formationMass * 5)) * 100;
        return nonGasMass() >= solidThresh || mass >= gasThresh;
    }
    Cell center() const {
        return {int((x+mass)/(2*mass)),int((y+mass)/(2*mass))};
    }
};

// Resolve ambiguity inside a single coarse region. Only substantial
// disconnected pieces get independent fields. Keep porous ring fragments
// together when none of them constitutes a second planet.
void separate(Moment total, const ParticlePool& pool, const WorldGrid& world,
              int formationMass, std::vector<Moment>& bodies, std::vector<unsigned char>& pending) {
    if (total.mass < 2 * std::int64_t(formationMass) * 100 || total.gasDominated()) {
        bodies.push_back(std::move(total));
        return;
    }
    pending.resize(pool.slotCount());
    int left=world.width(), top=world.height(), right=0, bottom=0;
    std::size_t nonGasCount = 0;
    Moment loose;
    for (auto h : total.members) {
        const auto& p=*pool.get(h);
        if (isFreeGas(p)) {
            loose.include(h, p);
            continue;
        }
        pending[handleSlot(h)] = 1;
        ++nonGasCount;
        left=std::min(left,p.x());
        right=std::max(right,p.x());
        top=std::min(top,p.y());
        bottom=std::max(bottom,p.y());
    }
    if (nonGasCount == 0) {
        bodies.push_back(std::move(total));
        return;
    }
    // A padded snapshot avoids resolving eight world-layer lookups per
    // grain during connectivity checks. Bound its cost for sparse clouds.
    const int stride=right-left+3;
    const auto area=std::size_t(stride)*(bottom-top+3);
    std::vector<ParticleHandle> cells;
    if(area<=4*nonGasCount && area<=1024*1024) {
        cells.resize(area);
        for(auto h:total.members) {
            if (!pending[handleSlot(h)]) continue;
            const auto& p=*pool.get(h);
            cells[(p.y()-top+1)*stride+p.x()-left+1]=h;
        }
    }
    auto take = [&](ParticleHandle h) {
        if (!h || !pending[handleSlot(h)]) return false;
        pending[handleSlot(h)] = 0;
        return true;
    };
    std::vector<Moment> pieces;
    for (auto h : total.members) {
        if (!take(h)) continue;
        Moment piece;
        piece.include(h,*pool.get(h));
        for (std::size_t i=0; i<piece.members.size(); ++i) {
            const auto& p = *pool.get(piece.members[i]);
            for (int y=p.y()-1; y<=p.y()+1; ++y)
                for (int x=p.x()-1; x<=p.x()+1; ++x) {
                    const auto neighbor = cells.empty() ? world.at(x,y)
                        : cells[(y-top+1)*stride+x-left+1];
                    if (take(neighbor)) piece.include(neighbor,*pool.get(neighbor));
                }
        }
        if (piece.meetsCollapse(formationMass)) pieces.push_back(std::move(piece));
        else loose.add(piece);
    }
    if (pieces.size()<2) {
        bodies.push_back(std::move(total));
        return;
    }
    for (auto h : loose.members) {
        const auto& p = *pool.get(h);
        auto nearest = pieces.begin();
        float best = INFINITY;
        for (auto i=pieces.begin(); i!=pieces.end(); ++i) {
            auto c = i->center();
            float d = std::hypot(p.x()+.5f-c.x,p.y()+.5f-c.y);
            if (d<best) { best=d; nearest=i; }
        }
        nearest->include(h,p);
    }
    for (auto& piece : pieces) bodies.push_back(std::move(piece));
}

std::vector<Moment> concentrations(const ParticlePool& pool, const WorldGrid& world, int threshold, bool& hasGasOut) {
    const int binsW = (world.width() + Bin - 1) / Bin;
    const int binsH = (world.height() + Bin - 1) / Bin;
    const std::size_t gridTotal = static_cast<std::size_t>(binsW) * static_cast<std::size_t>(binsH);

    // Reusable flat bin index & pooled Moment storage: zero hash-map allocations
    // and zero per-tick vector reallocations across updateSources() calls.
    thread_local std::vector<int> gridIdx;
    thread_local std::vector<Moment> binPool;
    thread_local std::vector<int> usedCells;
    thread_local std::vector<unsigned char> isSeed;
    if (gridIdx.size() < gridTotal) gridIdx.assign(gridTotal, -1);
    usedCells.clear();

    hasGasOut = false;
    const auto& slots = pool.slots();
    for (std::size_t idx = 0; idx < slots.size(); ++idx) {
        const auto& p = slots[idx];
        if (!p.alive || isSolid(p.material)) continue;
        if (isGas(p.material)) hasGasOut = true;
        const int bx = p.x() / Bin, by = p.y() / Bin;
        if (bx < 0 || bx >= binsW || by < 0 || by >= binsH) continue;
        const int cell = by * binsW + bx;
        int bi = gridIdx[static_cast<std::size_t>(cell)];
        if (bi < 0) {
            bi = static_cast<int>(usedCells.size());
            gridIdx[static_cast<std::size_t>(cell)] = bi;
            usedCells.push_back(cell);
            if (static_cast<std::size_t>(bi) >= binPool.size()) binPool.emplace_back();
            auto& m = binPool[static_cast<std::size_t>(bi)];
            m.mass = m.gasMass = m.strangeMass = m.x = m.y = 0;
            m.hasBlackHole = m.hasWhiteHole = false;
            m.members.clear();
        }
        const ParticleHandle h = makeHandle(static_cast<std::uint32_t>(idx), p.generation);
        binPool[static_cast<std::size_t>(bi)].include(h, p);
    }

    const std::size_t usedCount = usedCells.size();
    isSeed.assign(usedCount, 0);
    std::vector<std::uint32_t> seedKeys;
    seedKeys.reserve(usedCount);
    for (std::size_t bi = 0; bi < usedCount; ++bi) {
        const auto& m = binPool[bi];
        if ((m.mass >= 800 && m.members.size() >= 4) ||
            m.strangeMass >= std::int64_t(threshold) * 100 ||
            m.hasBlackHole || m.hasWhiteHole) {
            isSeed[bi] = 1;
            const int cell = usedCells[bi];
            const int bx = cell % binsW, by = cell / binsW;
            seedKeys.push_back((static_cast<std::uint32_t>(bx) << 16) | static_cast<std::uint32_t>(by));
        }
    }
    std::sort(seedKeys.begin(), seedKeys.end());

    std::vector<Moment> bodies;
    std::vector<unsigned char> pending;
    std::vector<std::uint32_t> queue;
    for (std::uint32_t startKey : seedKeys) {
        const int sx = static_cast<int>(startKey >> 16);
        const int sy = static_cast<int>(startKey & 0xFFFFU);
        const int sCell = sy * binsW + sx;
        const int sBi = gridIdx[static_cast<std::size_t>(sCell)];
        if (sBi < 0 || !isSeed[static_cast<std::size_t>(sBi)]) continue;
        gridIdx[static_cast<std::size_t>(sCell)] = -1;
        queue.clear();
        queue.push_back(startKey);
        Moment total;
        total.add(binPool[static_cast<std::size_t>(sBi)]);
        for (std::size_t i = 0; i < queue.size(); ++i) {
            const int x = static_cast<int>(queue[i] >> 16);
            const int y = static_cast<int>(queue[i] & 0xFFFFU);
            const int y0 = std::max(0, y - 1), y1 = std::min(binsH - 1, y + 1);
            const int x0 = std::max(0, x - 1), x1 = std::min(binsW - 1, x + 1);
            for (int j = y0; j <= y1; ++j) {
                const int row = j * binsW;
                for (int k = x0; k <= x1; ++k) {
                    const int nCell = row + k;
                    const int nBi = gridIdx[static_cast<std::size_t>(nCell)];
                    if (nBi < 0) continue;
                    gridIdx[static_cast<std::size_t>(nCell)] = -1;
                    total.add(binPool[static_cast<std::size_t>(nBi)]);
                    if (isSeed[static_cast<std::size_t>(nBi)]) {
                        queue.push_back((static_cast<std::uint32_t>(k) << 16) | static_cast<std::uint32_t>(j));
                    }
                }
            }
        }
        if (total.meetsCollapse(threshold)) separate(std::move(total), pool, world, threshold, bodies, pending);
    }
    for (int cell : usedCells) gridIdx[static_cast<std::size_t>(cell)] = -1;
    std::stable_sort(bodies.begin(), bodies.end(), [](const auto& a, const auto& b) { return a.mass > b.mass; });

    return bodies;
}
}

void Simulation::clearSpace() {
    clear();
    natural_ = true;
    tracking_ = false;
    discoveryPending_ = true;
    planetoid_.field.fallbackEnabled = false;
    sampledRevision_ = planetoid_.grid.matterRevision();
}

void Simulation::seedAccretion() {
    clearSpace();
    const int cx = planetoid_.grid.width()/2, cy = planetoid_.grid.height()/2;
    rng_.seed(90210);
    for (int side : {-1,1}) {
        for (int y=-48; y<=48; ++y) for (int x=-48; x<=48; ++x) {
            const int d = x*x+y*y;
            if (d < 28*28 || d > 48*48 || rng_()%100 >= 56) continue;
            spawn(side < 0 ? Material::Sand : Material::Water,cx+side*80+x,cy+side*12+y);
        }
    }
    updateSources();
}

void Simulation::updateSources() {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Sources);
#endif
    auto& world = planetoid_.grid;
    auto& grids = planetoid_.field.grids;
    bool anyGas = false;
    const auto bodies = concentrations(particles_,world,settings_.formationMass,anyGas);
    struct Target {
        Moment matter;
        Cell center;
        std::uint64_t id;
        float inherited = 0;
    };
    struct PendingAbsorb { std::uint64_t receiver, consumed; std::string name; float x, y; };
    std::vector<PendingAbsorb> pendingAbsorbs;
    std::vector<Target> targets;
    std::map<std::uint64_t,GravityGrid*> old;
    for (auto& g : grids) if (g.natural()) old[g.body] = &g;
    tracking_ = false;

    // Track which existing non-gas-dominated bodies have a solid/liquid core so
    // detached gas clouds cannot steal their identity or yank their gravicenter.
    std::unordered_set<std::uint64_t> hasCore;
    if (!old.empty() && anyGas) {
        for (const auto& p : particles_.slots()) {
            if (p.alive && !isGas(p.material) && !isSolid(p.material)) {
                auto it = old.find(p.body);
                if (it != old.end() && !it->second->gasDominated)
                    hasCore.insert(p.body);
            }
        }
    }

    // Every new body ID, including a detached fragment, needs this check.
    auto accreting = [&](const Moment& b) {
        const bool gasCloud = b.gasDominated();
        for (const auto& g : grids) {
            // Check every established host. The `old` map is consumed while
            // concentrations are matched, so using it here would make the
            // result depend on processing order and could disable this
            // suppression entirely.
            if (!g.natural() && !g.anchor) continue;
            const double candidateMass = b.mass/100.;
            const double d = std::hypot(b.center().x-g.origin().x,
                b.center().y-g.origin().y);
            const float limit = gasCloud ? g.outer() : g.inner();
            if (candidateMass < g.mass() && d < limit) return true;
        }
        return false;
    };

    const std::int64_t gasGiantThresh = std::int64_t(std::max(5000, settings_.formationMass * 5)) * 100;
    auto stableCenter = [&](const Moment& m) -> Cell {
        if (m.gasDominated() && m.mass >= gasGiantThresh)
            return m.center();
        std::int64_t coreMass = 0, coreX = 0, coreY = 0;
        for (auto h : m.members) {
            const auto* p = particles_.get(h);
            if (!p || isGas(p->material)) continue;
            const auto w = std::int64_t(std::lround(double(p->mass) * 100.0));
            coreMass += w;
            coreX += w * p->x();
            coreY += w * p->y();
        }
        if (coreMass > 0)
            return {int(std::lround(double(coreX) / coreMass)), int(std::lround(double(coreY) / coreMass))};
        return m.center();
    };
    // A split gives the largest surviving fragment the parent's identity.
    // A shared discovery component alone never fuses two established bodies.
    for (const auto& b : bodies) {
        std::map<std::uint64_t,Moment> parts;
        std::vector<ParticleHandle> fresh;
        for (auto h : b.members) {
            auto* p = particles_.get(h);
            if (old.contains(p->body) && (!isGas(p->material) || !hasCore.contains(p->body)))
                parts[p->body].include(h,*p);
            else fresh.push_back(h);
        }
        if (parts.empty()) {
            // Standalone Strangelets do not form new gravicenters below 100,000 mass.
            if (!b.hasBlackHole && !b.hasWhiteHole && b.strangeDominated() && b.mass < 100000LL * 100) continue;
            if (!b.hasBlackHole && !b.hasWhiteHole && accreting(b)) continue;
            targets.push_back({b,b.center(),nextBody_++});
            continue;
        }
        for (auto h : fresh) {
            const auto& p = *particles_.get(h);
            auto nearest = parts.begin();
            float best = INFINITY;
            for (auto i=parts.begin(); i!=parts.end(); ++i) {
                const auto c = old.at(i->first)->center;
                const float d = std::hypot(p.x()+.5f-c.x,p.y()+.5f-c.y);
                if (d < best) { nearest = i; best = d; }
            }
            nearest->second.include(h,p);
        }
        // Once almost all of a body's material has actually transferred to
        // another grid in this same concentration, its old lineage should
        // follow that host. Otherwise a stripped meteor can keep a second
        // gravicenter alive for material already settled inside the planet.
        for(auto it=parts.begin();it!=parts.end();) {
            std::int64_t own=0;
            std::map<std::uint64_t,std::int64_t> carriers;
            for(auto h:it->second.members) {
                const auto& p=*particles_.get(h);
                if(p.owner<0 || p.owner>=int(grids.size())) continue;
                const auto owner=grids[p.owner].body;
                const auto m=std::lround(p.mass*100);
                if(owner==it->first) own+=m;
                else if(parts.contains(owner)) carriers[owner]+=m;
            }
            auto host=std::max_element(carriers.begin(),carriers.end(),[](const auto& a,const auto& b){return a.second<b.second;});
            if(own*10<it->second.mass && host!=carriers.end() && host->second*4>=it->second.mass*3) {
                auto& receiver=*old.at(host->first);
                const auto& consumed=*old.at(it->first);
                receiver.kills.insert(receiver.kills.end(),consumed.kills.begin(),consumed.kills.end());
                receiver.kills.push_back({consumed.name,consumed.orbitPrimary==receiver.body || receiver.orbitPrimary==consumed.body});
                if(receiver.orbitPrimary==consumed.body) receiver.orbitPrimary=0;
                if (tickCount_ > 10ULL) {
                    pendingAbsorbs.push_back({receiver.body, consumed.body,
                                              consumed.name.empty() ? bodyNameForId(consumed.body) : consumed.name,
                                              float(receiver.center.x), float(receiver.center.y)});
                }
                if(pushedBody_==consumed.body) pushedBody_=receiver.body;
                parts.at(host->first).add(it->second);
                it=parts.erase(it);
            } else ++it;
        }
        // Tiny remnants can be assimilated, but must not seed a ghost field.
        auto largest = std::max_element(parts.begin(),parts.end(),[](const auto& a,const auto& b){
            return a.second.mass < b.second.mass;
        });
        for (auto it=parts.begin(); it!=parts.end();) {
            if (it!=largest && it->second.mass < settings_.formationMass*50) {
                largest->second.add(it->second);
                it = parts.erase(it);
            } else ++it;
        }
        for (auto& [id,m] : parts) {
            const Cell c = stableCenter(m);
            targets.push_back({std::move(m),c,id});
            old.erase(id);
        }
    }
    // Retain existing gas-heavy light bodies whose diffuse atmosphere fell
    // below bin connectivity, as long as their core + inner-radius gas still
    // meets the formation threshold.
    if (!old.empty() && anyGas) {
        std::vector<std::uint8_t> claimed(particles_.slotCount(), 0);
        for (const auto& t : targets)
            for (auto h : t.matter.members) claimed[handleSlot(h)] = 1;
        const auto& slots = particles_.slots();
        for (auto it = old.begin(); it != old.end(); ) {
            const auto id = it->first;
            const auto* g = it->second;
            if (g->rail.strength <= 0.0f) { ++it; continue; } // explicitly destroyed (e.g. supernova)
            const float inner = g->inner();
            Moment retained;
            for (std::size_t idx = 0; idx < slots.size(); ++idx) {
                if (claimed[idx]) continue;
                const auto& p = slots[idx];
                if (!p.alive || isSolid(p.material)) continue;
                if (p.body != id && !isGas(p.material)) continue;
                const float dx = float(p.x() - g->center.x), dy = float(p.y() - g->center.y);
                if (dx * dx + dy * dy >= inner * inner) continue;
                retained.include(makeHandle(static_cast<std::uint32_t>(idx), p.generation), p);
            }
            if (retained.meetsCollapse(settings_.formationMass) ||
                (retained.nonGasMass() > 0 && retained.mass >= std::int64_t(settings_.formationMass) * 100)) {
                for (auto h : retained.members) claimed[handleSlot(h)] = 1;
                const Cell c = stableCenter(retained);
                targets.push_back({std::move(retained), c, id});
                it = old.erase(it);
            } else {
                ++it;
            }
        }
    }
    std::stable_sort(targets.begin(),targets.end(),[](const Target& a,const Target& b){
        return a.matter.mass > b.matter.mass;
    });
    if (targets.size()>MaxBodies) targets.resize(MaxBodies);
    std::vector<std::uint8_t> assigned(anyGas ? particles_.slotCount() : 0, 0);
    for (auto& t : targets)
        for (auto h : t.matter.members) {
            particles_.get(h)->body = t.id;
            if (anyGas) assigned[handleSlot(h)] = 1;
        }
    // Unconditionally count any gas inside a body's inner gravity radius onto
    // that body's mass without pulling its center of mass off the solid core.
    if (anyGas && !targets.empty()) {
        std::vector<float> innerRadii2(targets.size());
        for (std::size_t i = 0; i < targets.size(); ++i) {
            const float m = targets[i].matter.mass / 100.f;
            const float s = std::min(4.f, m / MassPerStrength);
            const int r = std::clamp(int(std::lround(160 * std::sqrt(s))), 32, settings_.gravityRadius);
            const float ir = 0.75f * float(r);
            innerRadii2[i] = ir * ir;
        }
        auto& slots = particles_.slots();
        for (std::size_t idx = 0; idx < slots.size(); ++idx) {
            if (assigned[idx]) continue;
            auto& p = slots[idx];
            if (!p.alive || !isGas(p.material)) continue;
            int best = -1;
            float bestDist2 = 1e18f;
            for (std::size_t i = 0; i < targets.size(); ++i) {
                const float dx = float(p.x() - targets[i].center.x);
                const float dy = float(p.y() - targets[i].center.y);
                const float d2 = dx * dx + dy * dy;
                if (d2 < innerRadii2[i] && d2 < bestDist2) { bestDist2 = d2; best = int(i); }
            }
            if (best >= 0) {
                const auto gm = std::int64_t(std::lround(double(p.mass) * 100.0));
                targets[best].matter.mass += gm;
                targets[best].matter.gasMass += gm;
                p.body = targets[best].id;
            }
        }
    }

    // Count actual shared cell edges once. A broad interface must persist
    // through repeated samples before the two fields start converging.
    using Pair = std::pair<std::uint64_t,std::uint64_t>;
    std::map<Pair,int> contacts;
    if (targets.size()>1) for (const auto& t : targets) {
        for (auto h : t.matter.members) {
            const auto& p = *particles_.get(h);
            if (isGas(p.material)) continue;
            for (Cell step : {Cell{1,0},Cell{0,1}}) {
                auto* q = particles_.get(world.at(p.x()+step.x,p.y()+step.y));
                if (q && !isGas(q->material) && q->body && q->body!=t.id)
                    ++contacts[std::minmax(t.id,q->body)];
            }
        }
    }
    old.clear();
    for (auto& g : grids) if (g.natural()) old[g.body] = &g;
    // Let every broad interface participate. Exclusive pairs can keep
    // trading partners as their measured masses change order.
    using Group = std::uint64_t;
    std::map<Group,Group> links;
    for (const auto& t : targets) if (old.contains(t.id)) links[t.id] = t.id;
    for (const auto& a : targets) for (const auto& b : targets) {
        if (a.id>=b.id || !links.contains(a.id) || !links.contains(b.id)) continue;
        const auto& ga = *old.at(a.id);
        const auto& gb = *old.at(b.id);
        const bool together = ga.contactGroup && ga.contactGroup==gb.contactGroup;
        // Hysteresis tolerates a few moving surface grains. Never maintain
        // a link across a gap or initiate one through a thin bridge.
        const int width = together ? 1 : std::max(1,settings_.contactWidth/2);
        if (contacts[{a.id,b.id}] < width) continue;
        const double diameter = 2*std::sqrt((a.matter.members.size()+b.matter.members.size())/std::numbers::pi);
        if (std::hypot(a.center.x-b.center.x,a.center.y-b.center.y) >
            diameter*(together ? 1.5 : 1.2)) continue;
        const auto first = std::min(links[a.id],links[b.id]);
        const auto second = std::max(links[a.id],links[b.id]);
        for (auto& entry : links) if (entry.second==second) entry.second=first;
    }

    std::map<Group,std::vector<Target*>> groups;
    for (auto& t : targets)
        if (links.contains(t.id)) groups[links.at(t.id)].push_back(&t);
    for (auto& [id,group] : groups) {
        if (group.size()==1) {
            auto& g = *old.at(id);
            if (g.contactGroup) world.invalidateSearches();
            g.contactGroup = 0;
            g.multiContact = false;
            g.contactStart = 0;
            continue;
        }
        tracking_ = true;
        int start = 0;
        for (auto* t : group) {
            auto& g = *old.at(t->id);
            g.multiContact = group.size()>2;
            if (g.contactGroup!=id) {
                g.contactGroup = id;
                g.contactStart = field().tick;
                world.invalidateSearches();
                if (tickCount_ > 10ULL && g.body == id && group.size() >= 2) {
                    std::string otherName = "impactor";
                    for (auto* ot : group) {
                        if (ot->id != id) { otherName = bodyNameForId(ot->id); break; }
                    }
                    recordHistory(id, HistoryCategory::Cosmic, "impact",
                                  "Impact with " + otherName,
                                  float(g.center.x), float(g.center.y), 180, "Impacts");
                }
            }
            start = std::max(start,g.contactStart);
        }
        // Once several centers are already in contact, let them consolidate
        // on a shorter clock; this avoids visibly stuck fragments without
        // changing the approach delay for ordinary two-body encounters.
        const int mergeDelay = group.size()>2
            ? std::max(12, settings_.mergerDelay/2)
            : settings_.mergerDelay;
        if (field().tick-start<mergeDelay) continue;

        // Converge together on the material's center of mass. Keep each
        // field alive until all are close, even for a chain of contacts.
        Moment combined;
        for (auto* t : group) combined.add(t->matter);
        const Cell center = combined.center();
        const double radius = std::sqrt(combined.members.size()/std::numbers::pi);
        const double tolerance = std::max(2., radius * settings_.mergeRadiusPercent / 100.);
        bool ready = true;
        Target* survivor = nullptr;
        for (auto* t : group) {
            t->center = center;
            if (t->id==id) survivor = t;
            const auto c = old.at(t->id)->center;
            if (std::hypot(c.x-center.x,c.y-center.y)>tolerance) ready = false;
        }
        if (!ready) continue;
        auto& merged = *old.at(id);
        merged.priorFields.clear();
        merged.blendLeft = GravityGrid::BlendTicks;
        const auto* largest = *std::max_element(group.begin(),group.end(),[](auto a,auto b){
            return a->matter.mass < b->matter.mass;
        });
        std::vector<GravityGrid::Kill> history;
        for(auto* t:group) {
            const auto& source=*old.at(t->id);
            history.insert(history.end(),source.kills.begin(),source.kills.end());
            if(t!=largest) history.push_back({source.name,source.orbitPrimary==largest->id || old.at(largest->id)->orbitPrimary==t->id});
        }
        merged.kills=std::move(history);
        merged.orbitPrimary=0;
        merged.name = old.at(largest->id)->name;
        merged.alternateName = old.at(largest->id)->alternateName;
        merged.renamed = old.at(largest->id)->renamed;
        merged.hue = old.at(largest->id)->hue;
        if (largest->id!=id) merged.trail = std::move(old.at(largest->id)->trail);
        Vec2 impulse{};
        for (auto* t : group) {
            const auto& source = *old.at(t->id);
            merged.priorFields.push_back({{source.center.x-merged.center.x,
                                           source.center.y-merged.center.y},
                                          source.rail.range,source.rail.strength});
            const float share = float(t->matter.mass)/combined.mass;
            impulse.x += source.impulse.x*share;
            impulse.y += source.impulse.y*share;
            merged.speedLimit=std::max(merged.speedLimit,source.speedLimit);
            if (pushedBody_==t->id) pushedBody_ = id;
        }
        merged.impulse = impulse;
        for (auto* t : group) {
            if (t==survivor) continue;
            if (tickCount_ > 10ULL) {
                const auto& vic = *old.at(t->id);
                pendingAbsorbs.push_back({id, vic.body,
                                          vic.name.empty() ? bodyNameForId(vic.body) : vic.name,
                                          float(merged.center.x), float(merged.center.y)});
            }
            survivor->inherited += old.at(t->id)->rail.strength;
            for (auto h : t->matter.members) particles_.get(h)->body = id;
            t->matter.mass = 0;
        }
        survivor->matter = std::move(combined);
        old.at(id)->contactGroup = 0;
        old.at(id)->multiContact = false;
        old.at(id)->contactStart = 0;
    }
    std::erase_if(targets,[](const auto& t){ return !t.matter.mass; });
    // Only log "Absorbed <Name>" when the consumed body actually ceased to exist
    // (never when stray moon gas/dust drifted onto its primary while the moon is still orbiting!).
    if (!pendingAbsorbs.empty()) {
        for (const auto& pa : pendingAbsorbs) {
            const bool stillAlive = std::any_of(targets.begin(), targets.end(),
                                                [&](const auto& t) { return t.id == pa.consumed; });
            if (!stillAlive) {
                recordHistory(pa.receiver, HistoryCategory::Cosmic, "merge",
                              "Absorbed " + pa.name, pa.x, pa.y);
            }
        }
    }
    std::vector<int> remap;
    int retained = 0;
    for (auto& g : grids) {
        const bool keep = !g.natural() || std::any_of(targets.begin(),targets.end(),
            [&](const auto& t){ return t.id==g.body; });
        remap.push_back(keep ? retained++ : -1);
    }
    bool changed = retained!=int(grids.size());
    bool topologyChanged=changed;
    if (changed) {
        for (auto& an : animals_) {
            if (!an.alive || an.owner < 0 || an.owner >= int(remap.size())) continue;
            if (remap[an.owner] < 0) {
                if (grids[an.owner].local) {
                    an.localX += float(grids[an.owner].local->offset.x);
                    an.localY += float(grids[an.owner].local->offset.y);
                }
                an.owner = -1;
            } else {
                an.owner = remap[an.owner];
            }
        }
        for (auto h : particles_.activeHandles()) {
            auto* p = particles_.get(h);
            if (p && p->owner>=0 && remap[p->owner]<0) world.transfer(*p,h,-1);
        }
        for (int i=int(grids.size())-1;i>=0;--i)
            if (remap[i]<0) grids.erase(grids.begin()+i);
        for (auto h : particles_.activeHandles()) {
            auto* p = particles_.get(h);
            if (p && p->owner>=0) p->owner = remap[p->owner];
        }
    }
    for (auto& t : targets) {
        const float mass = t.matter.mass/100.f;
        const float strength = std::min(4.f,mass/MassPerStrength);
        t.center.x = std::min(t.center.x,world.width()-1);
        t.center.y = std::min(t.center.y,world.height()-1);
        auto it = std::find_if(grids.begin(),grids.end(),[&](auto& g){ return g.body==t.id; });
        if (it==grids.end()) {
            grids.emplace_back(Rail{t.center,t.center,0,32,strength});
            it = grids.end()-1;
            it->body = t.id;
            for (auto n=t.id; n; n=(n-1)/26)
                it->name.insert(it->name.begin(),char('A'+(n-1)%26));
            it->name = "Planetoid " + it->name;
            do {
                it->alternateName=planetName(nameRng_);
            } while(std::any_of(grids.begin(),grids.end(),[&](const auto& g){
                return &g!=&*it && (g.name==it->alternateName || g.alternateName==it->alternateName);
            }));
            if(randomNames_) it->name.swap(it->alternateName);
            it->hue = (35+137*(t.id-1))%360;
            it->customVelocity = true;
            it->naturalMass = mass;
            it->isBlackHole = t.matter.hasBlackHole;
            it->isWhiteHole = !t.matter.hasBlackHole && t.matter.hasWhiteHole;
            if (it->isBlackHole) {
                for (auto h : t.matter.members) {
                    if (const auto* sp = particles_.get(h); sp && sp->material == Material::BlackHole) {
                        it->spaghettify = (sp->aux0 != 0);
                        break;
                    }
                }
            }
            // A new cloud inside an existing system builds up its pull (singularities snap in immediately).
            if (!old.empty() && !it->isBlackHole && !it->isWhiteHole) {
                it->rail.strength = 0;
                it->responseLeft = settings_.massResponse;
                it->strengthStep = strength/it->responseLeft;
            }
            world.wakeField(it->center, it->outer());
            if (tickCount_ > 10ULL && !it->isBlackHole && !it->isWhiteHole) {
                recordHistory(it->body, HistoryCategory::Cosmic, "formed",
                              "Formed from accreting debris",
                              float(it->center.x), float(it->center.y));
            }
            changed = topologyChanged = true;
        }
        auto& g = *it;
        g.isBlackHole = t.matter.hasBlackHole;
        g.isWhiteHole = !t.matter.hasBlackHole && t.matter.hasWhiteHole;
        g.gasDominated = t.matter.gasDominated();
        if (g.isBlackHole || g.isWhiteHole) {
            const Material targetSing = g.isBlackHole ? Material::BlackHole : Material::WhiteHole;
            for (auto h : t.matter.members) {
                if (const auto* sp = particles_.get(h); sp && sp->material == targetSing) {
                    t.center = {sp->x(), sp->y()};
                    break;
                }
            }
        }
        // If a cut removes the old core, follow the surviving material
        // immediately. Ordinary feeding still moves the field gradually.
        const bool coreEmpty=std::none_of(t.matter.members.begin(),t.matter.members.end(),[&](auto h) {
                const auto& p = *particles_.get(h);
                return std::abs(p.x()-g.center.x)<=4 && std::abs(p.y()-g.center.y)<=4;
            });
        // A collision can leave the entire mass behind while a fast grid
        // keeps moving. Its mass need not decrease, so detect a missing core
        // with a center-of-mass error as well. A hollow ring centered on its
        // source still has a small error and must not be pulled to one edge.
        const float mismatch=std::hypot(float(t.center.x-g.center.x),float(t.center.y-g.center.y));
        const float bodyRadius=std::sqrt(t.matter.members.size()/std::numbers::pi_v<float>);
        g.unsupported = coreEmpty && ((!g.contactGroup && mass < g.naturalMass) ||
                                     mismatch>std::max(8.f,2.f*bodyRadius));
        const bool strengthChanged = std::abs(strength - g.rail.strength) > 0.002f;
        if (g.naturalMass!=mass || t.inherited ||
            (g.responseLeft && settings_.massResponse!=previousSettings_.massResponse)) {
            g.naturalMass = mass;
            if (strengthChanged || t.inherited ||
                (g.responseLeft && settings_.massResponse!=previousSettings_.massResponse)) {
                g.rail.strength = std::min(4.f,g.rail.strength+t.inherited);
                g.responseLeft = settings_.massResponse;
                g.strengthStep = (strength-g.rail.strength)/g.responseLeft;
            }
        }
        const int radius = std::clamp(int(std::lround(160*std::sqrt(g.rail.strength))),32,settings_.gravityRadius);
        if (std::abs(g.rail.range - radius) >= 4) {
            world.wakeField(g.center, float(std::max(g.rail.range, radius)));
            g.rail.range = radius;
            changed = true;
        } else if (g.rail.range != radius) {
            g.rail.range = radius;
        }
        g.correction = {t.center.x-g.center.x,t.center.y-g.center.y};
        if (std::abs(g.correction.x)<=1 && std::abs(g.correction.y)<=1) g.correction = {};
        tracking_ |= g.correction!=Cell{};
    }
    if (changed) {
        world.reindex();
        refreshOwners();
        // Topology changes already wake affected bodies locally via wakeField();
        // avoid global fieldChanged_=true which would wake 15 unrelated planets!
        if (topologyChanged) scheduleDirty_ = true;
    }
    sampledRevision_ = world.matterRevision();
    discoveryPending_ = false;
}

// Move the field through the material without changing any world position.
// Drift, in contrast, translates the whole layer in advanceRails.
void Simulation::advanceSources() {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Sources);
#endif
    auto& world = planetoid_.grid;
    bool changed = false;
    bool transferred = false;
    for (auto& g : planetoid_.field.grids) {
        if (!g.natural()) continue;
        if (g.blendLeft) {
            float reach=g.rail.range;
            for(const auto& prior:g.priorFields)
                reach=std::max(reach,float(prior.range)+std::hypot(float(prior.offset.x),float(prior.offset.y)));
            world.wakeField(g.center,reach);
            if (!--g.blendLeft) g.priorFields.clear();
        }
        if (g.responseLeft) {
            const int oldRange=g.rail.range;
            const float oldStrength=g.rail.strength;
            g.rail.strength = --g.responseLeft ? g.rail.strength+g.strengthStep
                : std::min(4.f,g.naturalMass/MassPerStrength);
            const int r = std::clamp(int(std::lround(160*std::sqrt(g.rail.strength))),32,settings_.gravityRadius);
            changed |= std::abs(r - g.rail.range) >= 2;
            g.rail.range = r;
            if (std::abs(r - oldRange) >= 2 || std::abs(g.rail.strength - oldStrength) > 2e-3f)
                world.wakeField(g.center,float(std::max(oldRange,r)));
        }
        const bool consolidating = g.multiContact && field().tick-g.contactStart>=settings_.mergerDelay;
        const int interval = consolidating ? std::max(1,settings_.centerResponse/3) : settings_.centerResponse;
        if (g.correction==Cell{} || (!g.unsupported && tickCount_%interval)) continue;
        const Cell d = g.unsupported ? g.correction
            : Cell{std::clamp(g.correction.x,-1,1),std::clamp(g.correction.y,-1,1)};
        g.unsupported = false;
        const Cell oldCenter=g.center;
        g.center.x += d.x;
        g.center.y += d.y;
        world.wakeField(oldCenter,g.rail.range);
        world.wakeField(g.center,g.rail.range);
        g.correction.x -= d.x;
        g.correction.y -= d.y;
        changed = true;
        if (std::abs(g.center.x-g.local->offset.x-GravityGrid::Mid)>32 ||
            std::abs(g.center.y-g.local->offset.y-GravityGrid::Mid)>32) {
            std::vector<ParticleHandle> members;
            g.local->regions([&](const ChunkGrid::Region& r){
                r.each([&](int,int,ParticleHandle h){ members.push_back(h); });
            });
            for (auto h : members) world.transfer(*particles_.get(h),h,-1);
            const Cell oldOff = g.local->offset;
            const Cell newOff = {g.center.x-GravityGrid::Mid,g.center.y-GravityGrid::Mid};
            g.local->offset = newOff;
            const int gi = int(&g - planetoid_.field.grids.data());
            for (auto& an : animals_) {
                if (an.alive && an.owner == gi) {
                    an.localX += float(oldOff.x - newOff.x);
                    an.localY += float(oldOff.y - newOff.y);
                }
            }
            transferred = true;
        }
    }
    if (changed) {
        world.reindex();
        // Affected bodies were already woken locally via wakeField(); only refresh
        // awake chunks instead of scanning all 230k+ particles across sleeping planets!
        refreshOwners(!transferred);
        if (transferred) scheduleDirty_ = true;
    }
}

void Simulation::updateDrift() {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Sources);
#endif
    // Evaluate all velocities from the same snapshot. The fractional
    // accumulator in advanceRails commits only whole-cell translations.
    for (auto& g : planetoid_.field.grids) {
        if (!g.natural()) continue;
        // Keep approach motion during compression. Once grid ownership
        // can transfer, remove mutual drift to avoid carrying grains back.
        const bool handoff = g.contactGroup && (g.multiContact || field().tick-g.contactStart>=settings_.mergerDelay);
        const auto exclude = handoff ? g.contactGroup : 0;
        const bool compressing = g.contactGroup && !handoff;
        FieldSample pull{};
        if (compressing || field().tool.sign)
            pull = field().sample(g.origin().x,g.origin().y,{},-1,false,exclude,&g);
        // Keep the unblocked rows compressing during the contact handoff.
        const float compression = compressing ? 1.5f : 1.f;
        const float limit = settings_.driftPercent*.01f*compression;
        const float speed = compressing ? limit*std::min(1.f,pull.strength) : 0.f;
        // Retain the cursor's contribution after release.
        if (field().tool.sign) {
            const auto total = field().sample(g.origin().x,g.origin().y,{},-1,true,exclude,&g);
            const float x=total.strength*total.x-pull.strength*pull.x;
            const float y=total.strength*total.y-pull.strength*pull.y;
            const float gain=limit*.08f/std::max(1.f,std::hypot(x,y));
            g.impulse.x+=gain*x;
            g.impulse.y+=gain*y;
        }
        auto axis = [limit=g.speedLimit](float drift, float& v, float& error) {
            v = std::clamp(v,-limit,limit);
            const float exact=1000*std::clamp(drift+v,-limit,limit)+error;
            const int rounded=int(std::lround(exact));
            error=exact-rounded;
            return rounded;
        };
        g.contactDrift={speed*pull.x,speed*pull.y};
        g.velocity = {axis(g.contactDrift.x,g.impulse.x,g.rounding.x),
                      axis(g.contactDrift.y,g.impulse.y,g.rounding.y)};
    }
}
}
