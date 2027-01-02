#include "WorldGrid.hpp"
#include <stdexcept>

namespace sim {
void WorldGrid::reindex() {
    for (auto& b : buckets_) b.clear();
    indexed_.clear();
    const int maxBx = columns_ - 1;
    const int maxBy = (height() - 1) / 64;
    auto addBucket = [&](int bx, int by, int id) {
        if (bx < 0 || bx > maxBx || by < 0 || by > maxBy) return;
        auto& b = buckets_[by * columns_ + bx];
        if (std::find(b.begin(), b.end(), id) == b.end()) b.push_back(id);
    };
    for (int id = 0; id < int(field_.grids.size()); ++id) {
        const auto& g = field_.grids[id];
        indexed_.push_back(g.center);
        // Padding covers a chunk of travel and transient motion before
        // ownership is resolved at the end of the tick.
        const int r = g.rail.range + 128;
        const int right = std::min(width()-1, g.center.x+r)/64;
        const int bottom = std::min(height()-1, g.center.y+r)/64;
        for (int y = std::max(0,g.center.y-r)/64; y <= bottom; ++y)
            for (int x = std::max(0,g.center.x-r)/64; x <= right; ++x)
                buckets_[y*columns_+x].push_back(id);
        // Also cover every actually occupied chunk of this local grid (with a
        // 1-chunk travel margin) so stretched/ejected material during multi-planet
        // collisions can never become invisible to WorldGrid::at().
        g.local->regions([&](const ChunkGrid::Region& reg) {
            if (!reg.count) return;
            const int wx0 = reg.x + g.local->offset.x;
            const int wy0 = reg.y + g.local->offset.y;
            const int bx0 = std::max(0, (wx0 - 64) >> 6);
            const int bx1 = std::min(maxBx, (wx0 + ChunkGrid::ChunkSize + 63) >> 6);
            const int by0 = std::max(0, (wy0 - 64) >> 6);
            const int by1 = std::min(maxBy, (wy0 + ChunkGrid::ChunkSize + 63) >> 6);
            for (int by = by0; by <= by1; ++by)
                for (int bx = bx0; bx <= bx1; ++bx)
                    addBucket(bx, by, id);
        });
    }
}

void WorldGrid::translated(int id) {
    const auto& g = field_.grids[id];
    const auto pos = g.center;
    if (std::abs(indexed_[id].x-pos.x) >= 64 || std::abs(indexed_[id].y-pos.y) >= 64)
        reindex();
    // An isolated body moving rigidly in its own local frame does not disturb
    // internal search caches on itself or on distant bodies. Only invalidate
    // global search caches when another body's field overlaps this one.
    bool overlaps = false;
    for (int j = 0; j < int(field_.grids.size()); ++j) {
        if (j == id) continue;
        const auto& other = field_.grids[j];
        const float reach = g.inner() + other.inner() + float(liquidWakeReach_ + 8);
        const float dx = float(pos.x - other.center.x), dy = float(pos.y - other.center.y);
        if (dx * dx + dy * dy <= reach * reach) {
            overlaps = true;
            break;
        }
    }
    if (overlaps) invalidateSearches();
}

// Wake chunks that can feel a changed field, including search reach.
// An isolated change should not prevent distant worlds from sleeping.
void WorldGrid::wakeField(Cell center,float radius) {
    auto wake=[&](ChunkGrid& layer,float fieldRadius) {
        const float reach=fieldRadius+liquidWakeReach_+4;
        layer.regions([&](const ChunkGrid::Region& r) {
            if(!r.count) return;
            const int x=r.x+layer.offset.x, y=r.y+layer.offset.y;
            const float dx=center.x-std::clamp(center.x,x,x+ChunkGrid::ChunkSize);
            const float dy=center.y-std::clamp(center.y,y,y+ChunkGrid::ChunkSize);
            if(dx*dx+dy*dy<=reach*reach) layer.disturb(r.x,r.y);
        });
    };
    wake(free,3*radius);
    for(auto& g:field_.grids) wake(*g.local,radius);
}

// Failed liquid paths depend only on the field and material layout.
// The chord can travel at most one cell per step plus its exit probe.
bool WorldGrid::unchanged(int x,int y,int reach,std::uint64_t since,bool vacancyOnly) const {
    if (since<fieldRevision_) return false;
    const int right = std::min(width()-1,x+reach)/Tile;
    const int bottom = std::min(height()-1,y+reach)/Tile;
    for (int j=std::max(0,y-reach)/Tile;j<=bottom;++j)
        for (int i=std::max(0,x-reach)/Tile;i<=right;++i) {
            const auto& c = changes_[j*columns_*TilesPerChunk+i];
            if ((vacancyOnly ? c.vacancy : c.material)>since) return false;
        }
    return true;
}

void WorldGrid::disturb(int x, int y, int except,bool vacancy,bool material) {
    if (!vacancy && !material) return;
    auto& c = changes_[(y/Tile)*columns_*TilesPerChunk+x/Tile];
    if (material) c.material = revision_+1;
    if (vacancy) c.vacancy = revision_+1;
    if (field_.grids.empty()) return;
    // A changed cell can touch a different layer across a chunk edge.
    // An unallocated chunk at the edit itself cannot propagate that wake.
    auto touch = [&](ChunkGrid& l) {
        const int reach=std::max(3,liquidWakeReach_);
        for (int j : {-reach,0,reach}) for (int i : {-reach,0,reach})
            l.disturb(x-l.offset.x+i, y-l.offset.y+j);
        l.markThermalDirty(x-l.offset.x, y-l.offset.y);
    };
    if (except >= 0 && free.allocatedChunkCount()) touch(free);
    for (int id : buckets_[y/64*columns_+x/64])
        if (id != except) touch(layer(id));
}

bool WorldGrid::insert(Particle& p, ParticleHandle h, int owner) {
    const int x = p.x(), y = p.y();
    auto& l = layer(owner);
    if (!l.insert(x-l.offset.x, y-l.offset.y, h,p.material)) return false;
    if (owner >= 0 && inBounds(x, y)) {
        auto& b = buckets_[(y >> 6) * columns_ + (x >> 6)];
        if (std::find(b.begin(), b.end(), owner) == b.end()) b.push_back(owner);
    }
    p.place(x,y,owner,owner < 0 ? nullptr : &l.offset);
    noteActivity(x,y,owner,h,p.material);
    const bool affectsLiquid = !isFreeGas(p);
    disturb(x,y,owner,affectsLiquid,affectsLiquid);
    ++revision_;
    if (affectsLiquid) ++matterRevision_;
    return true;
}

void WorldGrid::remove(Particle& p, ParticleHandle h) {
    const int x = p.x(), y = p.y();
    noteActivity(x,y,p.owner,h,p.material);
    if (!layer(p.owner).erase(p.local.x,p.local.y,h)) throw std::logic_error("Missing layer cell");
    const bool affectsLiquid = !isFreeGas(p);
    disturb(x,y,p.owner,affectsLiquid,affectsLiquid);
    p.place(x,y,-1,nullptr);
    ++revision_;
    if (affectsLiquid) ++matterRevision_;
}

bool WorldGrid::move(Particle& p, ParticleHandle h, int x, int y) {
    if (!inBounds(x,y) || at(x,y)) return false;
    const int oldX=p.x(),oldY=p.y();
    auto& l = layer(p.owner);
    const Cell dest{x-l.offset.x,y-l.offset.y};
    if (!l.move(p.local.x,p.local.y,dest.x,dest.y,h)) return false;
    if (p.owner >= 0) {
        auto& b = buckets_[(y >> 6) * columns_ + (x >> 6)];
        if (std::find(b.begin(), b.end(), p.owner) == b.end()) b.push_back(p.owner);
    }
    const bool affectsLiquid = !isFreeGas(p);
    disturb(p.x(),p.y(),p.owner,affectsLiquid,affectsLiquid);
    p.local = dest;
    disturb(x,y,p.owner,affectsLiquid,affectsLiquid);
    noteActivity(oldX,oldY,p.owner,h,p.material);
    noteActivity(x,y,p.owner,h,p.material);
    ++revision_;
    if (affectsLiquid) ++matterRevision_;
    return true;
}

bool WorldGrid::moveGas(Particle& p, ParticleHandle h, int x, int y) {
    const int oldX = p.x(), oldY = p.y();
    auto& l = layer(p.owner);
    const Cell dest{x - l.offset.x, y - l.offset.y};
    if (!l.move(p.local.x, p.local.y, dest.x, dest.y, h)) return false;
    if (p.owner >= 0 && ((x >> 6) != (oldX >> 6) || (y >> 6) != (oldY >> 6))) {
        auto& b = buckets_[(y >> 6) * columns_ + (x >> 6)];
        if (std::find(b.begin(), b.end(), p.owner) == b.end()) b.push_back(p.owner);
    }
    p.local = dest;
    ++revision_;
    return true;
}

void WorldGrid::exchange(Particle& a, ParticleHandle ah, Particle& b, ParticleHandle bh) {
    const int ax=a.x(),ay=a.y(),bx=b.x(),by=b.y();
    layer(a.owner).replace(a.local.x,a.local.y,bh,b.material);
    layer(b.owner).replace(b.local.x,b.local.y,ah,a.material);
    std::swap(a.local,b.local);
    std::swap(a.frame,b.frame);
    std::swap(a.owner,b.owner);
    if (a.owner != b.owner) a.carryX = a.carryY = b.carryX = b.carryY = 0;
    a.failedSurface = b.failedSurface = 0;
    disturb(a.x(),a.y(),a.owner,false);
    disturb(b.x(),b.y(),b.owner,false);
    noteActivity(ax,ay,b.owner,ah,b.material);
    noteActivity(bx,by,a.owner,bh,a.material);
    ++revision_;
    ++matterRevision_;
}

void WorldGrid::exchangeGas(Particle& a, ParticleHandle ah, Particle& b, ParticleHandle bh) {
    layer(a.owner).replace(a.local.x, a.local.y, bh, b.material);
    layer(b.owner).replace(b.local.x, b.local.y, ah, a.material);
    std::swap(a.local, b.local);
    std::swap(a.frame, b.frame);
    std::swap(a.owner, b.owner);
    if (a.owner != b.owner) a.carryX = a.carryY = b.carryX = b.carryY = 0;
    a.failedSurface = b.failedSurface = 0;
    ++revision_;
}

void WorldGrid::noteActivity(int x,int y,int owner,ParticleHandle handle,Material material) {
    if(isSolid(material)) return;
    const int searchReach=isGas(material)?1:(isLiquid(material)?liquidWakeReach_:std::min(liquidWakeReach_,15));
    auto& l=layer(owner);
    l.noteActivity(x-l.offset.x,y-l.offset.y,handle,searchReach);
}

void WorldGrid::transfer(Particle& p, ParticleHandle h, int owner) {
    if (p.owner == owner) return;
    // Clamp out-of-local-bounds transfers to the universal free layer.
    if (owner >= 0) {
        auto& dst = layer(owner);
        if (!dst.inBounds(p.x() - dst.offset.x, p.y() - dst.offset.y)) owner = -1;
        if (p.owner == owner) return;
    }
    // A grid can release grains at its rim or disappear below formation mass.
    if (owner<0 && p.owner>=0 && field_.grids[p.owner].natural()) {
        const auto& source=field_.grids[p.owner];
        // velocity already contains the impulse; adding both doubled the
        // inherited orbital speed. Retain the separate compression drift.
        // Preserve high-speed ballistic escape velocities (e.g. solar-flare ejecta) crossing the rim!
        if (p.vx * p.vx + p.vy * p.vy > 4.0f) {
            const float inv = 1.0f / std::hypot(p.vx, p.vy);
            p.vx = std::clamp(p.vx * inv + source.impulse.x, -1.f, 1.f);
            p.vy = std::clamp(p.vy * inv + source.impulse.y, -1.f, 1.f);
        } else {
            p.vx = std::clamp(source.impulse.x+source.contactDrift.x,-1.f,1.f);
            p.vy = std::clamp(source.impulse.y+source.contactDrift.y,-1.f,1.f);
        }
    }
    if (owner>=0) {
        p.vx=p.vy=0;
        p.wanderCellX=p.wanderCellY=0;
    }
    const int origX = p.x(), origY = p.y();
    remove(p,h);
    if (!insert(p,h,owner)) {
        // Defensive fallback: if two layers ever overlapped on the same cell
        // during a chaotic multi-body collision, relocate to the nearest empty cell.
        bool placed = false;
        for (int rad = 1; rad <= 6 && !placed; ++rad) {
            for (int dy = -rad; dy <= rad && !placed; ++dy) {
                for (int dx = -rad; dx <= rad && !placed; ++dx) {
                    if (std::max(std::abs(dx), std::abs(dy)) != rad) continue;
                    const int nx = origX + dx, ny = origY + dy;
                    if (!inBounds(nx, ny) || at(nx, ny)) continue;
                    p.place(nx, ny, -1, nullptr);
                    if (insert(p, h, owner) || (owner != -1 && insert(p, h, -1))) placed = true;
                }
            }
        }
        if (!placed) throw std::logic_error("Occupied transfer destination");
    }
    p.carryX = p.carryY = 0;
    p.blockedTicks = 0;
}

std::size_t WorldGrid::allocatedChunkCount() const {
    auto n = free.allocatedChunkCount();
    for (const auto& g : field_.grids) n += g.local->allocatedChunkCount();
    return n;
}

std::size_t WorldGrid::sleepingCount() const {
    auto n = free.sleepingCount();
    for (const auto& g : field_.grids) n += g.local->sleepingCount();
    return n;
}

int WorldGrid::gasCount() const {
    int n = free.gasCount();
    for (const auto& g : field_.grids) n += g.local->gasCount();
    return n;
}

void WorldGrid::markThermalDirty(int wx, int wy, int owner) {
    if (!inBounds(wx, wy)) return;
    auto& own = layer(owner);
    own.markThermalDirty(wx - own.offset.x, wy - own.offset.y);
    if (field_.grids.empty()) return;
    if (owner >= 0 && free.allocatedChunkCount())
        free.markThermalDirty(wx - free.offset.x, wy - free.offset.y);
    for (int id : buckets_[(wy >> 6) * columns_ + (wx >> 6)]) {
        if (id == owner) continue;
        auto& other = layer(id);
        other.markThermalDirty(wx - other.offset.x, wy - other.offset.y);
    }
}

bool WorldGrid::sleeping(int x,int y) const {
    if (free.at(x,y)) return free.sleeping(x,y);
    for (const auto& g : field_.grids)
        if (g.at(x-g.center.x,y-g.center.y))
            return g.local->sleeping(x-g.local->offset.x,y-g.local->offset.y);
    return free.sleeping(x,y);
}

// A rigid translation does not change a local field. Only a change in
// relative position can affect contacts, capture or external gravity.
// Conservatively wake chunks intersecting the old or new field, including
// search reach, even if the change is too small for an immediate move.
void WorldGrid::wakeInteractions(int reach) {
    const int n = int(field_.grids.size());
    if (int(previous_.size()) != n) {
        previous_.clear();
        for (const auto& g : field_.grids) previous_.push_back(g.center);
    }
    const auto tool = field_.tool;
    auto delta = [&](int id) {
        if (id < 0) return Cell{};
        const auto c = field_.grids[id].center;
        return Cell{c.x-previous_[id].x,c.y-previous_[id].y};
    };
    for (int id = -1; id < n; ++id) {
        auto& l = layer(id);
        const auto motion = delta(id);
        auto wakeDisk = [&](Cell c, float radius, const ChunkGrid* otherGrid) {
            l.regions([&](const ChunkGrid::Region& r) {
                if (!r.count) return;
                const int x = r.x+l.offset.x, y = r.y+l.offset.y;
                const int dx = c.x - std::clamp(c.x,x,x+64);
                const int dy = c.y - std::clamp(c.y,y,y+64);
                if (dx*dx + dy*dy <= radius*radius) {
                    l.disturb(r.x,r.y);
                    if (otherGrid && r.thermalQuiet) {
                        bool overlaps = false;
                        otherGrid->regions([&](const ChunkGrid::Region& o) {
                            if (overlaps || !o.count) return;
                            const int ox = o.x + otherGrid->offset.x, oy = o.y + otherGrid->offset.y;
                            if (ox <= x + 64 && ox + 64 >= x - 1 && oy <= y + 64 && oy + 64 >= y - 1)
                                overlaps = true;
                        });
                        if (overlaps) l.setThermalQuiet(r.x, r.y, false);
                    }
                }
            });
        };
        for (int other = 0; other < n; ++other) {
            if (motion == delta(other)) continue;
            const auto& g = field_.grids[other];
            // Relative movement is at most two cells on each axis. Use inner()
            // between two planetoid grids so safely orbiting moons don't keep
            // themselves and their host permanently awake every tick!
            wakeDisk(g.center, (id<0 ? g.outer() : g.inner()) + reach + 4, g.local.get());
        }
        if (tool != previousTool_ || motion != Cell{}) {
            for (auto t : {previousTool_,tool})
                if (t.sign) wakeDisk(t.cell,t.range()+reach+2, nullptr);
        }
    }
    for (int i=0; i<n; ++i) previous_[i] = field_.grids[i].center;
    previousTool_ = tool;
}

bool WorldGrid::updateSleep(int reach, bool all, bool* wokeAny) {
    liquidWakeReach_=reach;
    if (all || field_.tool!=previousTool_) invalidateSearches();
    wakeInteractions(reach);
    bool rebuild = free.updateSleep(reach,all,wokeAny);
    for (auto& g : field_.grids) rebuild |= g.local->updateSleep(reach,all,wokeAny);
    return rebuild;
}
}
