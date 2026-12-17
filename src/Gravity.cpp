#ifdef SIM_PROFILE
#include "Profile.hpp"
#endif
#include "Gravity.hpp"
#include "Simulation.hpp"
#include <cmath>
#include <stdexcept>

namespace sim {
Cell Rail::position(int tick) const {
    if (!duration) return start;
    const auto t = std::clamp(tick, 0, duration);
    auto axis = [&](int a, int b) {
        const auto steps = (std::int64_t(std::abs(b - a)) * t + duration / 2) / duration;
        return a + int(steps) * (b < a ? -1 : 1);
    };
    return {axis(start.x, finish.x), axis(start.y, finish.y)};
}

GravityGrid::GravityGrid(Rail path)
    : local(std::make_unique<ChunkGrid>(2*Mid,2*Mid)), baseRange(path.range),
      baseStrength(path.strength), rail(path), center(path.start) {
    local->offset = {center.x-Mid,center.y-Mid};
    if (path.duration) {
        velocity = {int(std::lround(1000.0 * (path.finish.x - path.start.x) / path.duration)),
                    int(std::lround(1000.0 * (path.finish.y - path.start.y) / path.duration))};
    }
}

// Linear falloff to zero. Integrating the same force gives a continuous
// height for density and slope comparisons across overlapping fields.
FieldSample GravityField::sample(float x, float y, Vec2 fallback, int frame, bool includeTool,
                                 std::uint64_t excludeGroup,const GravityGrid* approach) const {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Field);
#endif
    FieldSample s;
    float strongest = 0;
    auto add = [&](float dx, float dy, float range, float amplitude) {
        const float d2 = dx * dx + dy * dy;
        if (range && d2 >= range * range) return;
        const float d = std::sqrt(d2);
        // The inner particle field uses F(r)=A(1-r/R), a game rule.
        // Its potential is U(r)=-A(R-r)²/(2R), so -dU/dr=F.
        const float force = range ? amplitude * (1 - d / range) : amplitude;
        s.potential += range ? -0.5f * force * (range - d) : d;
        if (std::abs(force) > strongest) {
            strongest = std::abs(force);
            s.distance = d;
        }
        if (d > 0) {
            s.x += force * dx / d;
            s.y += force * dy / d;
        }
    };
    if (grids.empty() && fallbackEnabled) add(fallback.x - x, fallback.y - y, 0, 1);
    const auto* local = frame>=0 ? &grids[frame] : nullptr;
    if (local && local->exclusive(x,y) && !excludeGroup && !approach) {
        add(local->origin().x-x,local->origin().y-y,local->rail.range,local->rail.strength);
    } else if (local && !local->nearby.empty() && !excludeGroup && !approach) {
        for (int id : local->nearby) {
            const auto& grid = grids[id];
            const float scale = local!=&grid ? local->tidalScale : 1.f;
            const float prior = float(grid.blendLeft)/GravityGrid::BlendTicks;
            if (prior) for (const auto& f : grid.priorFields)
                add(grid.center.x+f.offset.x-x, grid.center.y+f.offset.y-y,
                    f.range, f.strength*scale*prior);
            add(grid.origin().x - x, grid.origin().y - y, grid.rail.range, grid.rail.strength*scale*(1-prior));
        }
    } else for (const auto& grid : grids) {
        if (excludeGroup && grid.contactGroup==excludeGroup) continue;
        if (approach) {
            auto a=approach->position(), b=grid.position();
            if (std::hypot(a.x-b.x,a.y-b.y)>=std::max(grid.inner(),approach->inner())) continue;
        }
        const float scale = local && local!=&grid ? local->tidalScale : 1.f;
        // Blend particle forces and potentials together. Bulk drift samples
        // the merged source directly so it can't pull on its own old fields.
        const float prior = local ? float(grid.blendLeft)/GravityGrid::BlendTicks : 0.f;
        if (prior) for (const auto& f : grid.priorFields)
            add(grid.center.x+f.offset.x-x, grid.center.y+f.offset.y-y,
                f.range, f.strength*scale*prior);
        add(grid.origin().x - x, grid.origin().y - y, grid.rail.range, grid.rail.strength*scale*(1-prior));
    }
    if (includeTool && tool.sign) {
        const float dx = tool.cell.x + 0.5f - x, dy = tool.cell.y + 0.5f - y;
        // The center of a repeller needs a direction to eject a grain.
        add(dx == 0 && dy == 0 && tool.sign < 0 ? -1.0f : dx, dy,
            tool.range(), tool.sign * (1.5f + 0.32f * tool.radius));
    }
    if (frame >= 0 && grids[frame].natural()) {
        const auto& g = grids[frame];
        const auto f = g.framePull;
        if (f.x || f.y) {
            // Remove uniform acceleration in the falling frame. Apply its
            // matching linear potential to every density and surface probe.
            const float dx = x-g.center.x, dy = y-g.center.y;
            s.x -= f.x;
            s.y -= f.y;
            s.potential += f.x*dx + f.y*dy;
            s.distance = std::sqrt(dx*dx+dy*dy);
        }
    }
    s.strength = std::sqrt(s.x * s.x + s.y * s.y);
    if (s.strength > 0.0001f) {
        s.x /= s.strength;
        s.y /= s.strength;
    } else s.x = s.y = s.strength = 0;
    return s;
}

float GravityField::potential(float x, float y, Vec2 fallback, int frame, bool includeTool) const {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Field);
#endif
    float pot = 0;
    auto add = [&](float dx, float dy, float range, float amplitude) {
        const float d2 = dx * dx + dy * dy;
        if (range && d2 >= range * range) return;
        const float d = std::sqrt(d2);
        const float force = range ? amplitude * (1 - d / range) : amplitude;
        pot += range ? -0.5f * force * (range - d) : d;
    };
    if (grids.empty() && fallbackEnabled) add(fallback.x - x, fallback.y - y, 0, 1);
    const auto* local = frame >= 0 ? &grids[frame] : nullptr;
    if (local && local->exclusive(x, y)) {
        add(local->origin().x - x, local->origin().y - y, local->rail.range, local->rail.strength);
    } else if (local && !local->nearby.empty()) {
        for (int id : local->nearby) {
            const auto& grid = grids[id];
            const float scale = local != &grid ? local->tidalScale : 1.f;
            const float prior = float(grid.blendLeft) / GravityGrid::BlendTicks;
            if (prior) for (const auto& f : grid.priorFields)
                add(grid.center.x + f.offset.x - x, grid.center.y + f.offset.y - y,
                    f.range, f.strength * scale * prior);
            add(grid.origin().x - x, grid.origin().y - y, grid.rail.range, grid.rail.strength * scale * (1 - prior));
        }
    } else for (const auto& grid : grids) {
        const float scale = local && local != &grid ? local->tidalScale : 1.f;
        const float prior = local ? float(grid.blendLeft) / GravityGrid::BlendTicks : 0.f;
        if (prior) for (const auto& f : grid.priorFields)
            add(grid.center.x + f.offset.x - x, grid.center.y + f.offset.y - y,
                f.range, f.strength * scale * prior);
        add(grid.origin().x - x, grid.origin().y - y, grid.rail.range, grid.rail.strength * scale * (1 - prior));
    }
    if (includeTool && tool.sign) {
        const float dx = tool.cell.x + 0.5f - x, dy = tool.cell.y + 0.5f - y;
        add(dx == 0 && dy == 0 && tool.sign < 0 ? -1.0f : dx, dy,
            tool.range(), tool.sign * (1.5f + 0.32f * tool.radius));
    }
    if (frame >= 0 && grids[frame].natural()) {
        const auto& g = grids[frame];
        const auto f = g.framePull;
        if (f.x || f.y) pot += f.x * (x - g.center.x) + f.y * (y - g.center.y);
    }
    return pot;
}

int GravityField::owner(int x, int y, int previous) const {
    // A small capture margin keeps a grain from alternating owners along
    // the moving watershed. The cursor changes forces, never ownership.
    int best = -1;
    float score = 0;
    for (int i = 0; i < int(grids.size()); ++i) {
        const auto& g = grids[i];
        const float dx = g.origin().x - (x + 0.5f), dy = g.origin().y - (y + 0.5f);
        const float d = std::sqrt(dx * dx + dy * dy);
        if (d >= g.inner()) continue;
        const float range=g.natural()?g.inner():float(g.rail.range);
        const float pull = g.rail.strength * (1 - d / range) * (i == previous ? 1.08f : 1);
        if (pull > score) { score = pull; best = i; }
    }
    return best;
}

void Simulation::seedFlyby() {
    clear();
    rng_.seed(0xF17B7U);
    const int cx = planetoid_.grid.width() / 2, cy = planetoid_.grid.height() / 2;
    const int span = std::min(235, cx - 1);
    const int gap = std::min(32, cy - 1);
    addSource({{cx - span, cy - gap}, {cx + span, cy - gap}, 960, 166, 1.12f});
    addSource({{cx + span, cy + gap}, {cx - span, cy + gap}, 960, 152, 1.0f});
    std::uniform_real_distribution<float> angle(0, 6.2831853f), radius(62, 105);
    for (const auto& g : field().grids) {
        const auto material = g.center.x < cx ? Material::Iron : Material::Sand;
        for (int i = 0; i < 3400; ++i) {
            const float a = angle(rng_), r = radius(rng_);
            spawn(material, g.center.x + int(std::floor(r * std::cos(a))),
                            g.center.y + int(std::floor(r * std::sin(a))));
        }
    }
    // Seed only free space. Some dust lies outside even the swept regions.
    std::uniform_int_distribution<int> sx(-375, 375), sy(-210, 210);
    for (int i = 0; i < 950; ++i) {
        const int x = cx + sx(rng_), y = cy + sy(rng_);
        if (field().owner(x, y) < 0) spawn(Material::Sand, x, y);
    }
}

bool Simulation::addSource(Rail path) {
    const auto [x,y] = path.start;
    if (!planetoid_.grid.inBounds(x,y) || planetoid_.grid.at(x,y)) return false;
    auto& field = planetoid_.field;
    field.grids.emplace_back(path);
    auto& g = field.grids.back();
    g.hue = field.grids.size()%2 ? 35 : 195;
    g.anchor = particles_.create(Material::Grail, x, y, 1);
    planetoid_.grid.reindex();
    planetoid_.grid.insert(*particles_.get(g.anchor),g.anchor,int(field.grids.size())-1);
    field.fallbackEnabled = false;
    refreshOwners();
    fieldChanged_ = true;
    return true;
}

const GravityGrid* Simulation::source(ParticleHandle h) const {
    if (h) for (const auto& g : field().grids) if (g.anchor == h) return &g;
    return nullptr;
}

float Simulation::particleMass(ParticleHandle h) const {
    const auto* p = particles_.get(h);
    if (!p) return 0;
    if (const auto* g = p->material == Material::Grail ? source(h) : nullptr)
        return g->mass();
    // Mass belongs to the particle and survives material/phase changes.
    return p->mass;
}

bool Simulation::configureSource(ParticleHandle h, float mass, Cell velocity) {
    if (!h || !std::isfinite(mass)) return false;
    for (auto& g : planetoid_.field.grids) {
        if (g.anchor != h) continue;
        const float strength = std::clamp(mass, float(MinGrailMass), float(MaxGrailMass)) / MassPerStrength;
        if (strength != g.rail.strength) {
            fieldChanged_ = true;
            g.rail.strength = strength;
            g.rail.range = int(std::lround(g.baseRange * std::sqrt(strength / g.baseStrength)));
            planetoid_.grid.reindex();
            refreshOwners();
        }
        velocity.x = std::clamp(velocity.x, -1000, 1000);
        velocity.y = std::clamp(velocity.y, -1000, 1000);
        if (velocity != g.velocity) {
            g.velocity = velocity;
            g.customVelocity = true;
            g.remainder = {};
        }
        return true;
    }
    return false;
}

void Simulation::setRails(const std::vector<Rail>& paths) {
    auto& world = planetoid_.grid;
    GravityField field;
    for (const auto& r : paths) {
        if (!world.inBounds(r.start.x, r.start.y) || !world.inBounds(r.finish.x, r.finish.y) ||
            r.range < 1 || r.range > 1024 || !(r.strength > 0) || !std::isfinite(r.strength) ||
            r.duration < std::max(std::abs(r.start.x - r.finish.x), std::abs(r.start.y - r.finish.y)))
            throw std::invalid_argument("Invalid gravity rail or speed above one cell per axis per tick");
        field.grids.emplace_back(r);
    }
    for (auto h : particles_.activeHandles()) {
        auto* p = particles_.get(h);
        if (!p || p->owner < 0) continue;
        if (p->material == Material::Grail) {
            world.remove(*p,h);
            particles_.destroy(h);
        } else world.transfer(*p,h,-1);
    }
    natural_ = false;
    planetoid_.field = std::move(field);
    world.reindex();
    refreshOwners();
    fieldChanged_ = true;
}

void Simulation::pushTool(Vec2 cursor, int radius) {
    if (radius<=0) {
        pushedBody_ = 0;
        return;
    }
    if (!pushedBody_) {
        float nearest = radius;
        for (const auto& g : field().grids) {
            if (!g.natural()) continue;
            const float d = std::hypot(cursor.x-g.center.x,cursor.y-g.center.y);
            if (d<=nearest) {
                nearest = d;
                pushedBody_ = g.body;
            }
        }
    } else {
        const float gain = .004f*radius;
        for (auto& g : planetoid_.field.grids) if (g.body==pushedBody_) {
            g.impulse.x += gain*(cursor.x-lastPush_.x);
            g.impulse.y += gain*(cursor.y-lastPush_.y);
            const float speed=std::hypot(g.impulse.x,g.impulse.y);
            if(speed>.8f) { g.impulse.x*=.8f/speed; g.impulse.y*=.8f/speed; }
        }
    }
    lastPush_ = cursor;
}

void Simulation::setGravityTool(int x, int y, int radius, int sign) {
    GravityTool tool{};
    if (sign && radius > 0 && planetoid_.grid.inBounds(x,y))
        tool = {{x,y}, std::min(radius, 20), sign < 0 ? -1 : 1};
    planetoid_.field.tool = tool;
}

void Simulation::refreshOwners(bool awakeOnly) {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Owners);
#endif
    if (field().grids.empty()) return;
    for (auto h : awakeOnly ? scheduled_ : particles_.activeHandles()) {
        auto* p = particles_.get(h);
        if (!p || isSolid(p->material)) continue;
        if(awakeOnly && p->owner>=0) {
            const auto& g=field().grids[p->owner];
            const float x=p->x()+.5f, y=p->y()+.5f;
            if(g.exclusive(x,y) && g.rail.strength>0 &&
               (x-g.origin().x)*(x-g.origin().x)+(y-g.origin().y)*(y-g.origin().y)<g.inner()*g.inner() &&
               (!p->body || p->body==g.body)) continue;
        }
        int owner = field().owner(p->x(),p->y(),p->owner);
        // Nearby material bound to a natural body rides with its core
        // through overlapping fields. Detached grains stay transferable.
        if (p->body && (owner<0 || field().grids[owner].body!=p->body)) {
            for (int i=0; i<int(field().grids.size()); ++i) {
                const auto& g = field().grids[i];
                if (g.body!=p->body || (g.contactGroup &&
                    field().tick-g.contactStart>=settings_.mergerDelay)) continue;
                const float dx = p->x()+.5f-g.center.x, dy = p->y()+.5f-g.center.y;
                const float r = .65f*g.rail.range;
                if (dx*dx+dy*dy<r*r) owner = i;
                break;
            }
        }
        planetoid_.grid.transfer(*p,h,owner);
    }
}

bool Simulation::advanceRails() {
#ifdef SIM_PROFILE
    profile::Scope scope(profile::Transport);
#endif
    auto& field = planetoid_.field;
    if (field.grids.empty()) return false;
    bool moved = false;
    if (field.tick < INT32_MAX) ++field.tick;
    // Sample in simulation time, including while another view is open.
    // Two minutes covers a full orbit in the default moon scene.
    if (tickCount_%8==0) for (auto& g : field.grids) {
        g.trail.push_back(g.position());
        if (int(g.trail.size())>g.trailLength) g.trail.pop_front();
    }
    // Each grid reads its previous local snapshot. Visit the leading
    // edge first so a packed row translates in one tick. A blocked row
    // stays behind, never overwriting an obstacle or another grid.
    for (int id = 0; id < int(field.grids.size()); ++id) {
        auto& g = field.grids[id];
        auto next = g.rail.position(field.tick);
        if (g.customVelocity) {
            auto step = [](int& remainder, int speed) {
                remainder += speed;
                const int delta = remainder / 1000;
                remainder %= 1000;
                return delta;
            };
            next = {g.center.x + step(g.remainder.x, g.velocity.x),
                    g.center.y + step(g.remainder.y, g.velocity.y)};
        } else if (field.tick >= g.rail.duration) {
            g.velocity = {};
        }
        if (next == g.center) continue;
        // Sweep fast bodies through every intervening cell, preserving the
        // same contact and world-boundary checks as a one-cell translation.
        // Preset rails still catch up at at most one cell per axis.
        const int limit=g.customVelocity ? int(std::ceil(g.speedLimit)) : 1;
        const int totalX=std::clamp(next.x-g.center.x,-limit,limit);
        const int totalY=std::clamp(next.y-g.center.y,-limit,limit);
        const int steps=std::max(std::abs(totalX),std::abs(totalY));
        for(int step=0;step<steps;++step) {
        auto axis=[&](int value) {
            const int magnitude=std::abs(value);
            return (value<0 ? -1 : 1)*((step+1)*magnitude/steps-step*magnitude/steps);
        };
        const int dx=axis(totalX),dy=axis(totalY);
        next = {g.center.x + dx, g.center.y + dy};
        if (g.anchor) {
            if (!planetoid_.grid.inBounds(next.x,next.y)) break;
            const auto* at = particles_.get(planetoid_.grid.at(next.x,next.y));
            if (at && isSolid(at->material)) break;
        }
        if (tryTranslation(id,dx,dy)) g.translate(next);
        else if (g.natural()) {
            // Resolve mobile contacts without stopping an entire body.
            bool pinned=false;
            g.local->regions([&](const ChunkGrid::Region& r) {
                r.each([&](int x,int y,ParticleHandle) {
                    const int wx=x+g.local->offset.x+dx, wy=y+g.local->offset.y+dy;
                    if(!planetoid_.grid.inBounds(wx,wy)) { pinned=true; return; }
                    const auto* obstacle=particles_.get(planetoid_.grid.at(wx,wy));
                    if(obstacle && isSolid(obstacle->material)) pinned=true;
                });
            });
            if(!pinned) {
                translateContact(id,dx,dy);
                g.blocked=false;
                planetoid_.grid.translated(id);
                moved=true;
                if(step+1<steps && heatGridContacts()) updatePhases();
                continue;
            }
            if (!g.blocked) planetoid_.grid.invalidateSearches();
            g.blocked = true;
            g.stop();
            g.remainder = {};
            break;
        } else translateContact(id,dx,dy);
        g.blocked = false;
        planetoid_.grid.translated(id);
        moved = true;
        if(step+1<steps && heatGridContacts()) updatePhases();
        }
    }
    for (auto& g : field.grids) {
        if (!g.natural()) continue;
        g.framePull = {};
        g.tidalScale = 1;
        // Once transport stops, the contact force must act on grains
        // immediately, even while the centers are waiting to merge.
        if (!settings_.driftPercent || g.blocked || g.contactGroup || field.grids.size()<2) continue;
        const auto pull = field.sample(g.center.x,g.center.y,{},-1,false);
        if (!pull.strength) continue;
        // Linear falloff has a constant radial gradient even at the rim.
        // Soften distant tides and restore the full field on contact.
        const float tide = std::clamp(pull.strength*.6f,.25f,1.f);
        g.tidalScale = tide;
        const float shared = tide*pull.strength;
        g.framePull = {shared*pull.x,shared*pull.y};
    }
    return moved;
}
}
