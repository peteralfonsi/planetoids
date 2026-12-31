#include "Simulation.hpp"
#include <cmath>
#include <stdexcept>

namespace sim {

static Cell inheritedStep(const GravityGrid& g, Particle& p, int dx, int dy) {
    // Tethered Balloon pixels are anchored to the planetoid's surface — translate them rigidly
    // (weight = 1) even when their tall string extends past 0.65 * range, so leading-edge
    // balloons never lag behind and get crushed/overwritten by the moving planetoid!
    if (p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Balloon) {
        p.carryX = p.carryY = 0.0f;
        return {dx, dy};
    }
    const auto origin = g.origin();
    const float d = std::hypot(p.x()+.5f-origin.x,p.y()+.5f-origin.y);
    const float t = std::clamp((1 - d/g.rail.range)/.35f,0.f,1.f);
    const float weight = t*t*(3-2*t);
    auto carry = [weight](int delta, float& remainder) {
        if (weight == 1) { remainder = 0; return delta; }
        remainder += delta * weight;
        const int step = int(remainder);
        remainder -= step;
        return step;
    };
    return {carry(dx,p.carryX),carry(dy,p.carryY)};
}

// A rigid translation needs no cell writes. Check the leading and trailing
// contacts using aligned 64-bit slices, including across chunk boundaries.
bool Simulation::tryTranslation(int id, int dx, int dy) {
    const auto& g = field().grids[id];
    const auto& world = planetoid_.grid;
    const float radius = 0.65f * g.rail.range;
    const auto origin = g.origin();
    // Stage the rim until all destinations are known to be clear. Never
    // consume fractional motion twice when falling back to contact handling.
    struct Adjustment { ParticleHandle h; Cell dest; float carryX, carryY; };
    std::vector<Adjustment> rim;
    std::vector<Cell> contacts;
    std::size_t population = 0;
    bool clear = true;
    g.local->regions([&](const ChunkGrid::Region& region) {
        if (!clear || !region.count) return;
        population += region.count;
        const int x = region.x + g.local->offset.x;
        const int y = region.y + g.local->offset.y;
        // Pre-filter other grids that can actually overlap this 64x64 chunk before the 64-row loop.
        std::vector<const ChunkGrid*> overlapGrids;
        for (const auto& other : field().grids) {
            if (&other == &g || !other.local || other.local->occupiedCount() == 0) continue;
            const int ox0 = other.local->offset.x, oy0 = other.local->offset.y;
            if (x + 65 < ox0 || x - 1 > ox0 + other.local->width() ||
                y + 65 < oy0 || y - 1 > oy0 + other.local->height()) continue;
            overlapGrids.push_back(other.local.get());
        }
        const bool checkFree = world.free.occupiedCount() > 0;
        for (int row = 0; row < 64; ++row) {
            const auto bits = region.rows[row];
            if (!bits) continue;
            const int left = x + std::countr_zero(bits);
            const int right = x + 63 - std::countl_zero(bits);
            const float farX = std::max(std::abs(left + .5f - origin.x), std::abs(right + .5f - origin.x));
            const float farY = y + row + .5f - origin.y;
            if (!world.inBounds(left+dx,y+row+dy) || !world.inBounds(right+dx,y+row+dy)) {
                clear = false;
                return;
            }
            if (farX*farX + farY*farY > radius*radius) {
                for (auto mask = bits; mask; mask &= mask-1) {
                    const int col = std::countr_zero(mask);
                    const float rx = x+col+.5f-origin.x;
                    if (rx*rx + farY*farY <= radius*radius) continue;
                    const auto h = region.cells[64*row+col];
                    auto p = *particles_.get(h);
                    if (isFreeGas(p)) continue;
                    const auto [mx,my] = inheritedStep(g,p,dx,dy);
                    const Cell dest{p.local.x+mx-dx,p.local.y+my-dy};
                    if (dest != p.local && (g.local->at(dest.x,dest.y) ||
                        ((mx || my) && world.at(p.x()+mx,p.y()+my)))) {
                        clear = false;
                        return;
                    }
                    rim.push_back({h,dest,p.carryX,p.carryY});
                }
            }
            std::uint64_t hits = checkFree ? world.free.rowBits(x+dx,y+row+dy) : 0ULL;
            for (const ChunkGrid* oLayer : overlapGrids) {
                const int ox = x - oLayer->offset.x;
                const int oy = y + row - oLayer->offset.y;
                hits |= oLayer->rowBits(ox+dx,oy+dy) | oLayer->rowBits(ox-dx,oy-dy);
            }
            for (auto mask = bits & hits; mask; mask &= mask-1)
                contacts.push_back({region.x+std::countr_zero(mask),region.y+row});
        }
    });
    if (!clear) return false;

    // A blocked rigid row stays in world space. Rebase just that row,
    // starting at its tail. A row may touch foreign material at both ends.
    // Anchor exchanges and partially moving rows require ordered resolution.
    if (!contacts.empty()) {
        if (!rim.empty()) return false;
        // Unobstructed rows keep their inward motion at planet contact.
        // World obstacles and pinned sources must stop the entire frame.
        if (g.natural()) {
            for (auto c : contacts) {
                const int x=c.x+g.local->offset.x, y=c.y+g.local->offset.y;
                const auto* hit = particles_.get(world.at(x+dx,y+dy));
                if (hit && (hit->owner<0 || isSolid(hit->material) || isGas(hit->material))) return false;
                if (!isLiquid(particles_.get(g.local->at(c.x,c.y))->material) &&
                    (!hit || !field().grids[hit->owner].natural())) return false;
            }
        }
        std::vector<Cell> tails;
        for (auto c : contacts) {
            while (g.local->at(c.x-dx,c.y-dy)) { c.x -= dx; c.y -= dy; }
            tails.push_back(c);
        }
        std::sort(tails.begin(),tails.end(),[](Cell a, Cell b) {
            return a.y == b.y ? a.x < b.x : a.y < b.y;
        });
        tails.erase(std::unique(tails.begin(),tails.end()),tails.end());
        // Snapshot before moving. Closing a one-cell gap must not
        // accidentally extend a later row into an already shifted one.
        std::vector<ParticleHandle> blocked;
        for (auto c : tails) {
            while (auto h = g.local->at(c.x,c.y)) {
                if (h == g.anchor) return false;
                blocked.push_back(h);
                c.x += dx;
                c.y += dy;
            }
        }
        // Never translate the source alone when every stream is pinned.
        if (g.natural() && blocked.size()==population) return false;
        for (auto h : blocked) {
            auto& p = *particles_.get(h);
            const auto c = p.local;
            if (!g.local->move(c.x,c.y,c.x-dx,c.y-dy,h))
                throw std::logic_error("Invalid blocked row");
            p.local = {c.x-dx,c.y-dy};
            p.carryX = p.carryY = 0;
        }
        return true;
    }
    std::sort(rim.begin(),rim.end(),[](const Adjustment& a, const Adjustment& b) {
        return a.dest.y == b.dest.y ? a.dest.x < b.dest.x : a.dest.y < b.dest.y;
    });
    for (std::size_t i=1; i<rim.size(); ++i)
        if (rim[i].dest == rim[i-1].dest) return false;
    for (auto [h,dest,cx,cy] : rim) {
        auto& p = *particles_.get(h);
        p.carryX = cx;
        p.carryY = cy;
        if (p.local == dest) continue;
        if (!g.local->move(p.local.x,p.local.y,dest.x,dest.y,h))
            throw std::logic_error("Invalid rim adjustment");
        p.local = dest;
    }
    return true;
}

// For a contact or partially coupled rim, evaluate moves in the old frame.
// Keep the original row topology for the packed-boundary test. Commit the
// new transform only once all destinations have been resolved.
void Simulation::translateContact(int id, int dx, int dy) {
    auto& world = planetoid_.grid;
    auto& g = planetoid_.field.grids[id];
    auto& layer = *g.local;
    struct Step { ParticleHandle h; int x,y,mx,my; };
    std::vector<Step> steps;
    steps.reserve(layer.occupiedCount());
    const bool hasNearbyGrid = g.nearby.size() > 1 || (g.nearby.empty() && field().grids.size() > 1);
    layer.regions([&](const ChunkGrid::Region& region) {
        region.each([&](int lx, int ly, ParticleHandle h) {
            const int x = lx + layer.offset.x, y = ly + layer.offset.y;
            auto* p = particles_.get(h);
            const auto [mx,my] = inheritedStep(g,*p,dx,dy);
            if (!mx && !my) return;
            if (hasNearbyGrid && h != g.anchor && !layer.at(lx+mx,ly+my)) {
                int tx = lx-mx, ty = ly-my;
                while (layer.at(tx,ty)) { tx -= mx; ty -= my; }
                const auto* rear = particles_.get(world.at(layer.offset.x+tx,layer.offset.y+ty));
                if (rear && rear->owner >= 0 && rear->owner != id) return;
            }
            steps.push_back({h,x,y,mx,my});
        });
    });
    std::sort(steps.begin(),steps.end(),[&](const Step& a, const Step& b) {
        if (a.y != b.y) return dy > 0 ? a.y > b.y : a.y < b.y;
        return dx > 0 ? a.x > b.x : a.x < b.x;
    });
    for (auto [h,x,y,mx,my] : steps) {
        auto* p = particles_.get(h);
        const auto target = world.at(x+mx,y+my);
        if (!target) world.move(*p,h,x+mx,y+my);
        else if (auto* tp = particles_.get(target); tp && tp->owner != id &&
                 (tp->membraneId != 0 ||
                  (tp->lifeId != 0 && static_cast<SpeciesId>(tp->lifeSpecies) == SpeciesId::Balloon))) {
            // A free-floating soap bubble or balloon in the path of a moving planetoid pops on impact
            // rather than blocking/shearing columns of planetoid material or crushing surface life!
            eraseAt(x + mx, y + my);
            if (!world.at(x + mx, y + my)) world.move(*p, h, x + mx, y + my);
        }
        else if (h == g.anchor || (!isGas(p->material) && isGas(particles_.get(target)->material))) {
            const int owner = particles_.get(target)->owner;
            swapParticles(h,target);
            if (owner != id) {
                world.transfer(*p,h,id);
                world.transfer(*particles_.get(target),target,owner);
            }
        }
    }

    std::vector<ParticleHandle> members;
    members.reserve(layer.occupiedCount());
    layer.regions([&](const ChunkGrid::Region& region) {
        region.each([&](int, int, ParticleHandle h) { members.push_back(h); });
    });
    for (auto h : members) {
        auto* p = particles_.get(h);
        layer.erase(p->local.x,p->local.y,h);
    }
    g.translate({g.center.x+dx,g.center.y+dy});
    for (auto h : members) {
        auto* p = particles_.get(h);
        p->local.x -= dx;
        p->local.y -= dy;
        if (!layer.inBounds(p->local.x, p->local.y)) {
            // Rebased particle fell just outside this planetoid's local grid bounds;
            // keep it at the exact same world cell in the free layer instead of crashing.
            const int wx = p->local.x + layer.offset.x;
            const int wy = p->local.y + layer.offset.y;
            p->place(wx, wy, -1, nullptr);
            if (!world.free.insert(wx, wy, h, p->material))
                throw std::logic_error("Invalid contact rebase");
            scheduleDirty_ = true;
            continue;
        }
        if (!layer.insert(p->local.x,p->local.y,h,p->material))
            throw std::logic_error("Invalid contact rebase");
    }
}
}
