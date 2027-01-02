#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <queue>
#include <unordered_set>

namespace sim {

Simulation::SolidCluster* Simulation::findSolidCluster(std::uint32_t id) {
    if (id == 0) return nullptr;
    for (auto& c : solidClusters_) {
        if (c.id == id) return &c;
    }
    return nullptr;
}

void Simulation::displaceFreeGasAt(int x, int y, Material incoming) {
    if (!planetoid_.grid.inBounds(x, y)) return;
    const ParticleHandle existing = planetoid_.grid.at(x, y);
    if (!existing) return;
    auto* q = particles_.get(existing);
    if (!q || !isFreeGas(*q) || (incoming != Material{} && q->material == incoming)) return;
    bool moved = false;
    for (int r = 1; r <= 3 && !moved; ++r) {
        for (int dy = -r; dy <= r && !moved; ++dy) {
            for (int dx = -r; dx <= r && !moved; ++dx) {
                if (std::abs(dx) != r && std::abs(dy) != r) continue;
                const int nx = x + dx, ny = y + dy;
                if (!planetoid_.grid.inBounds(nx, ny) || planetoid_.grid.at(nx, ny)) continue;
                planetoid_.grid.moveGas(*q, existing, nx, ny);
                moved = true;
            }
        }
    }
    if (!moved) eraseAt(x, y);
}

bool Simulation::spawnFused(Material material, int x, int y, std::uint32_t seed, Material origin) {
    if (!isFuseable(material)) return spawn(material, x, y, seed, origin);
    displaceFreeGasAt(x, y, material);
    if (!spawn(material, x, y, seed, origin)) return false;
    return fuseExisting(x, y);
}

bool Simulation::fuseExisting(int x, int y) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    const ParticleHandle h = planetoid_.grid.at(x, y);
    if (!h) return false;
    auto* p = particles_.get(h);
    if (!p || !isFuseable(p->material) || p->solidGroup != 0) return false;

    // Collect distinct adjacent fused clusters on the same owner layer.
    std::vector<std::uint32_t> neighborIds;
    constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (Cell d : dirs) {
        const int nx = x + d.x, ny = y + d.y;
        if (!planetoid_.grid.inBounds(nx, ny)) continue;
        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
        if (!q || q->solidGroup == 0 || q->owner != p->owner || q->lifeId != p->lifeId) continue;
        if (std::find(neighborIds.begin(), neighborIds.end(), q->solidGroup) == neighborIds.end())
            neighborIds.push_back(q->solidGroup);
    }

    // Join the first adjacent cluster with room, and merge any additional adjacent
    // clusters that still fit within MaxSolidClusterSize.
    SolidCluster* host = nullptr;
    for (std::uint32_t nid : neighborIds) {
        auto* c = findSolidCluster(nid);
        if (c && int(c->members.size()) < MaxSolidClusterSize) {
            host = c;
            break;
        }
    }

    if (!host) {
        SolidCluster fresh;
        fresh.id = nextSolidGroup_++;
        fresh.owner = p->owner;
        fresh.members.push_back(h);
        p->solidGroup = fresh.id;
        solidClusters_.push_back(std::move(fresh));
    } else {
        p->solidGroup = host->id;
        host->members.push_back(h);
        host->asleep = false;
        host->quietTicks = 0;

        // Merge other touching clusters if combined size fits within MaxSolidClusterSize.
        for (std::uint32_t nid : neighborIds) {
            if (nid == host->id) continue;
            auto* other = findSolidCluster(nid);
            if (!other) continue;
            if (int(host->members.size() + other->members.size()) <= MaxSolidClusterSize) {
                for (ParticleHandle oh : other->members) {
                    if (auto* op = particles_.get(oh)) {
                        op->solidGroup = host->id;
                        host->members.push_back(oh);
                    }
                }
                other->members.clear();
            }
        }
        // Clean up any merged-away empty clusters.
        std::erase_if(solidClusters_, [](const SolidCluster& c) { return c.members.empty(); });
    }
    ++visualRevision_;
    return true;
}

void Simulation::scheduleUnfused(ParticleHandle handle, const Particle& particle) {
    if (isSolid(particle.material)) return;
    if (scheduledChunks_.empty() || particleCount() <= 15000) {
        scheduled_.push_back(handle);
        scheduleDirty_ = true;
        return;
    }
    const std::size_t b = scheduled_.size();
    scheduled_.push_back(handle);
    if (!scheduledChunks_.empty() && scheduledChunks_.back().end == b &&
        !scheduledChunks_.back().pureGas && !scheduledChunks_.back().settledPowder &&
        scheduledChunks_.back().owner == particle.owner &&
        (scheduledChunks_.back().end - scheduledChunks_.back().begin) < 256) {
        scheduledChunks_.back().end = b + 1;
    } else {
        scheduledChunks_.push_back({b, b + 1, particle.owner, particle.local.x & ~63, particle.local.y & ~63,
                                    particle.x() & ~63, particle.y() & ~63, false, false, false, -1});
    }
}

void Simulation::setSolidClusterVelocity(std::uint32_t groupId, float vx, float vy) {
    if (auto* c = findSolidCluster(groupId)) {
        c->vx = vx;
        c->vy = vy;
        c->asleep = false;
        c->quietTicks = 0;
    }
}

void Simulation::detachFromSolidGroup(ParticleHandle handle, Particle& particle) {
    const std::uint32_t gid = particle.solidGroup;
    if (gid == 0) return;
    particle.solidGroup = 0;
    if (auto* c = findSolidCluster(gid)) {
        auto it = std::find(c->members.begin(), c->members.end(), handle);
        if (it != c->members.end()) c->members.erase(it);
        c->asleep = false;
        c->quietTicks = 0;
        c->needsSplit = true;
    }
    scheduleUnfused(handle, particle);
    ++visualRevision_;
}

void Simulation::splitSolidCluster(std::size_t idx) {
    auto& cluster = solidClusters_[idx];
    cluster.needsSplit = false;
    // Prune dead or unfused handles first.
    std::erase_if(cluster.members, [&](ParticleHandle h) {
        const auto* p = particles_.get(h);
        return !p || p->solidGroup != cluster.id;
    });
    if (cluster.members.size() <= 1) {
        for (ParticleHandle h : cluster.members) {
            if (auto* p = particles_.get(h)) {
                p->solidGroup = 0;
                p->blockedTicks = 0;
                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                scheduleUnfused(h, *p);
            }
        }
        cluster.members.clear();
        return;
    }

    // BFS 4-neighbor connectivity across members sharing cluster.id and same owner.
    std::unordered_set<ParticleHandle> remaining(cluster.members.begin(), cluster.members.end());
    std::vector<std::vector<ParticleHandle>> components;
    constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    while (!remaining.empty()) {
        const ParticleHandle seed = *remaining.begin();
        remaining.erase(remaining.begin());
        const auto* sp = particles_.get(seed);
        if (!sp) continue;
        const int compOwner = sp->owner;
        std::vector<ParticleHandle> comp;
        std::queue<ParticleHandle> q;
        q.push(seed);
        while (!q.empty()) {
            const ParticleHandle cur = q.front();
            q.pop();
            comp.push_back(cur);
            const auto* cp = particles_.get(cur);
            if (!cp) continue;
            const int cx = cp->x(), cy = cp->y();
            for (Cell d : dirs) {
                const int nx = cx + d.x, ny = cy + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) continue;
                auto it = remaining.find(nh);
                if (it == remaining.end()) continue;
                const auto* np = particles_.get(nh);
                if (!np || np->owner != compOwner) continue;
                remaining.erase(it);
                q.push(nh);
            }
        }
        components.push_back(std::move(comp));
    }

    if (components.size() == 1) return;

    // Sort largest component first; keep it in the original cluster.
    std::sort(components.begin(), components.end(),
              [](const auto& a, const auto& b) { return a.size() > b.size(); });

    // Preserve motion/velocity for newly split pieces before vector reallocation.
    const float baseVx = cluster.vx, baseVy = cluster.vy;
    const float baseMx = cluster.motionX, baseMy = cluster.motionY;
    const std::uint32_t hostId = cluster.id;

    if (components[0].size() <= 1) {
        for (ParticleHandle h : components[0]) {
            if (auto* p = particles_.get(h)) p->solidGroup = 0;
        }
        cluster.members.clear();
    } else {
        cluster.members = std::move(components[0]);
        if (const auto* p0 = particles_.get(cluster.members[0])) cluster.owner = p0->owner;
    }

    std::vector<SolidCluster> added;
    for (std::size_t ci = 1; ci < components.size(); ++ci) {
        if (components[ci].size() <= 1) {
            for (ParticleHandle h : components[ci]) {
                if (auto* p = particles_.get(h)) {
                    p->solidGroup = 0;
                    p->blockedTicks = 0;
                    planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                }
            }
            continue;
        }
        SolidCluster piece;
        piece.id = nextSolidGroup_++;
        piece.members = std::move(components[ci]);
        if (const auto* p0 = particles_.get(piece.members[0])) piece.owner = p0->owner;
        piece.vx = baseVx;
        piece.vy = baseVy;
        piece.motionX = baseMx;
        piece.motionY = baseMy;
        for (ParticleHandle h : piece.members) {
            if (auto* p = particles_.get(h)) {
                p->solidGroup = piece.id;
                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
            }
        }
        added.push_back(std::move(piece));
    }
    (void)hostId;
    for (auto& a : added) solidClusters_.push_back(std::move(a));
    ++visualRevision_;
}

bool Simulation::tryShiftSolidCluster(SolidCluster& cluster, int dx, int dy, float meanDensity,
                                      std::vector<std::uint8_t>* movedMask) {
    if (dx == 0 && dy == 0) return false;
    auto& grid = planetoid_.grid;

    // Collect this cluster plus any mutually-interlocked or stacked fused clusters
    // blocking its path (up to 16 clusters) so large multi-cluster shapes fall
    // coherently instead of deadlocking each other in mid-air!
    std::vector<std::size_t> groupIdx;
    std::unordered_set<std::uint32_t> groupIds;
    std::vector<ParticleHandle> riders;
    std::unordered_set<ParticleHandle> riderSet;
    constexpr std::size_t MaxRiders = 24;
    groupIds.insert(cluster.id);
    for (std::size_t i = 0; i < solidClusters_.size(); ++i) {
        if (solidClusters_[i].id == cluster.id) { groupIdx.push_back(i); break; }
    }
    if (groupIdx.empty()) return false;

    auto checkCell = [&](int nx, int ny) -> bool {
        if (!grid.inBounds(nx, ny)) return false;
        const ParticleHandle th = grid.at(nx, ny);
        if (!th) return true;
        const auto* q = particles_.get(th);
        if (!q) return false;
        if (q->solidGroup != 0 && groupIds.count(q->solidGroup)) return true;
        if (riderSet.count(th)) return true;
        if (q->solidGroup != 0) {
            if (groupIdx.size() >= 128) return false;
            for (std::size_t oi = 0; oi < solidClusters_.size(); ++oi) {
                if (solidClusters_[oi].id == q->solidGroup) {
                    groupIds.insert(q->solidGroup);
                    groupIdx.push_back(oi);
                    return true;
                }
            }
            return false;
        }
        const bool displaceable = (isGas(q->material) && q->membraneId == 0) ||
            (isLiquidLike(*q) && properties(q->material).density < meanDensity);
        if (displaceable) return true;
        // Allow loose powder grains (and unfused living Moss/Mold/microbe pixels)
        // trapped in concave pockets or thin <=3-px floating crusts to ride along
        // in lockstep so falling chunks never deadlock in mid-air, while never
        // letting boulders/plants sink into planetary ground!
        if (!isSolid(q->material) && !isGas(q->material) && !isLiquidLike(*q) &&
            q->membraneId == 0 && riders.size() < MaxRiders) {
            bool trappedOrFreeAhead = false;
            for (int step = 1; step <= 3; ++step) {
                const int ax = nx + dx * step, ay = ny + dy * step;
                if (!grid.inBounds(ax, ay)) break;
                const ParticleHandle ah = grid.at(ax, ay);
                if (!ah) {
                    trappedOrFreeAhead = true;
                    break;
                }
                const auto* aq = particles_.get(ah);
                if (!aq) break;
                if ((aq->solidGroup != 0 && groupIds.count(aq->solidGroup)) ||
                    (isGas(aq->material) && aq->membraneId == 0)) {
                    trappedOrFreeAhead = true;
                    break;
                }
                if (isSolid(aq->material) || aq->solidGroup != 0 || aq->membraneId != 0) break;
            }
            if (trappedOrFreeAhead) {
                riderSet.insert(th);
                riders.push_back(th);
                return true;
            }
        }
        return false;
    };

    std::size_t gi = 0, ri = 0;
    while (gi < groupIdx.size() || ri < riders.size()) {
        while (gi < groupIdx.size()) {
            const auto& c = solidClusters_[groupIdx[gi++]];
            for (ParticleHandle h : c.members) {
                const auto* p = particles_.get(h);
                if (!p || !checkCell(p->x() + dx, p->y() + dy)) return false;
            }
        }
        while (ri < riders.size()) {
            const auto* p = particles_.get(riders[ri++]);
            if (!p || !checkCell(p->x() + dx, p->y() + dy)) return false;
        }
    }

    // Newton's 3rd Law & potential-energy guard for gravity-driven shifts inside a gravicenter:
    // prevents mutually touching fused chunks from pushing each other back and forth across
    // their shared center of mass or moving uphill away from the gravicenter!
    if (cluster.owner >= 0 && cluster.owner < int(field().grids.size()) &&
        std::hypot(cluster.vx, cluster.vy) <= 0.35f) {
        float combMass = 0.0f, combSx = 0.0f, combSy = 0.0f;
        for (std::size_t ci : groupIdx) {
            for (ParticleHandle h : solidClusters_[ci].members) {
                if (const auto* p = particles_.get(h)) {
                    combMass += p->mass;
                    combSx += float(p->x()) * p->mass;
                    combSy += float(p->y()) * p->mass;
                }
            }
        }
        if (combMass > 0.001f) {
            const auto& og = field().grids[cluster.owner];
            const float combX = combSx / combMass;
            const float combY = combSy / combMass;
            const float oldDist = std::hypot(combX - float(og.center.x), combY - float(og.center.y));
            const float newDist = std::hypot(combX + float(dx) - float(og.center.x),
                                             combY + float(dy) - float(og.center.y));
            if (groupIdx.size() > 1) {
                if (og.mass() > 1.0f && combMass >= og.mass() * 0.40f && oldDist < 6.0f) return false;
                if (newDist >= oldDist - 0.08f) return false;
            } else {
                if (newDist > oldDist + 0.05f) return false;
            }
        }
    }

    struct MoveEntry {
        ParticleHandle h;
        int ox, oy, nx, ny;
        int oldOwner;
        std::size_t clusterIdx; // SIZE_MAX for loose riders
    };
    std::vector<MoveEntry> moves;
    for (std::size_t ci : groupIdx) {
        for (ParticleHandle h : solidClusters_[ci].members) {
            const auto* p = particles_.get(h);
            if (!p) continue;
            const int ox = p->x(), oy = p->y();
            moves.push_back({h, ox, oy, ox + dx, oy + dy, p->owner, ci});
        }
    }
    for (ParticleHandle h : riders) {
        const auto* p = particles_.get(h);
        if (!p) continue;
        const int ox = p->x(), oy = p->y();
        moves.push_back({h, ox, oy, ox + dx, oy + dy, p->owner, std::numeric_limits<std::size_t>::max()});
    }

    // 2. Vacate all participating cluster & rider cells first.
    for (const auto& m : moves) {
        auto* p = particles_.get(m.h);
        grid.remove(*p, m.h);
    }

    // 3. Collect and remove any displaced gas/liquid at the destination cells.
    struct Displaced { ParticleHandle h; int oldOwner; };
    std::vector<Displaced> displaced;
    for (const auto& m : moves) {
        const ParticleHandle th = grid.at(m.nx, m.ny);
        if (th) {
            if (auto* q = particles_.get(th)) {
                displaced.push_back({th, q->owner});
                grid.remove(*q, th);
            }
        }
    }

    // 4. Place all participating cluster members & riders at their shifted destinations,
    //    preserving each particle's true owner layer so moving moons never lose chunks!
    for (const auto& m : moves) {
        auto* p = particles_.get(m.h);
        if (m.clusterIdx != std::numeric_limits<std::size_t>::max()) {
            auto& mc = solidClusters_[m.clusterIdx];
            const int targetOwner = (m.oldOwner >= 0) ? m.oldOwner : mc.owner;
            p->place(m.nx, m.ny, -1, nullptr);
            if (!grid.insert(*p, m.h, targetOwner)) {
                p->place(m.nx, m.ny, -1, nullptr);
                grid.insert(*p, m.h, -1);
                mc.owner = -1;
            } else {
                mc.owner = p->owner;
            }
        } else {
            p->place(m.nx, m.ny, -1, nullptr);
            if (!grid.insert(*p, m.h, m.oldOwner)) {
                p->place(m.nx, m.ny, -1, nullptr);
                grid.insert(*p, m.h, -1);
            }
            p->blockedTicks = 0;
        }
        grid.layer(p->owner).disturb(p->local.x, p->local.y);
    }

    // 5. Relocate displaced gas/liquid into newly vacated trailing cells.
    std::size_t di = 0;
    for (const auto& m : moves) {
        if (di >= displaced.size()) break;
        if (grid.at(m.ox, m.oy) != 0) continue;
        auto* q = particles_.get(displaced[di].h);
        if (q) {
            q->place(m.ox, m.oy, -1, nullptr);
            if (!grid.insert(*q, displaced[di].h, displaced[di].oldOwner)) {
                q->place(m.ox, m.oy, -1, nullptr);
                grid.insert(*q, displaced[di].h, -1);
            }
            q->blockedTicks = 0;
            grid.layer(q->owner).disturb(q->local.x, q->local.y);
        }
        ++di;
    }

    for (std::size_t ci : groupIdx) {
        auto& mc = solidClusters_[ci];
        const int shiftDot = dx * mc.lastShiftX + dy * mc.lastShiftY;
        if (shiftDot < 0 && (dx != 0 || dy != 0)) {
            ++mc.oscCount;
        } else if (dx != mc.lastShiftX || dy != mc.lastShiftY) {
            mc.oscCount = std::max(0, mc.oscCount - 1);
        }
        mc.lastShiftX = dx;
        mc.lastShiftY = dy;
        mc.quietTicks = 0;
        mc.asleep = false;
        if (movedMask && ci < movedMask->size()) {
            if (ci != groupIdx[0]) {
                if (dx != 0) mc.motionX = std::clamp(mc.motionX - float(dx), -2.0f, 2.0f);
                if (dy != 0) mc.motionY = std::clamp(mc.motionY - float(dy), -2.0f, 2.0f);
            }
            (*movedMask)[ci] = 1;
        }
    }
    ++visualRevision_;
    return true;
}

bool Simulation::tryToppleSolidCluster(SolidCluster& cluster, int pivX, int pivY, int rotDir, float gx, float gy, float meanDensity) {
    auto& grid = planetoid_.grid;
    const int sx = std::clamp(int(std::lround(gx)), -1, 1);
    const int sy = std::clamp(int(std::lround(gy)), -1, 1);

    struct RotEntry {
        ParticleHandle h;
        int ox, oy, nx, ny;
    };
    std::vector<RotEntry> moves;
    moves.reserve(cluster.members.size());

    // Precompute raw 90° rotated offsets around pivot and determine the natural
    // anti-gravity lift so the lowest rotated pixel lands flush on flat ground
    // instead of swinging into the terrain underneath!
    struct RawRot { ParticleHandle h; int ox, oy, rrx, rry; };
    std::vector<RawRot> raw;
    raw.reserve(cluster.members.size());
    float maxRotDown = 0.0f;
    float oldDownSum = 0.0f;
    for (ParticleHandle h : cluster.members) {
        const auto* p = particles_.get(h);
        if (!p) return false;
        const int ox = p->x(), oy = p->y();
        const int rx = ox - pivX, ry = oy - pivY;
        const int rrx = (rotDir > 0) ? -ry : ry;
        const int rry = (rotDir > 0) ? rx : -rx;
        const float rDown = float(rrx) * gx + float(rry) * gy;
        if (rDown > maxRotDown) maxRotDown = rDown;
        oldDownSum += float(rx) * gx + float(ry) * gy;
        raw.push_back({h, ox, oy, rrx, rry});
    }
    const int autoLift = std::max(0, int(std::ceil(maxRotDown)));

    bool found = false;
    // Try landing flush on the ground (autoLift), then 0 (over a cliff edge), then autoLift+1.
    const int lifts[3] = {autoLift, 0, autoLift + 1};
    for (int li = 0; li < 3 && !found; ++li) {
        const int lift = lifts[li];
        if (li == 1 && lift == autoLift) continue;
        moves.clear();
        const int liftX = -sx * lift;
        const int liftY = -sy * lift;
        float newDownSum = 0.0f;
        bool ok = true;
        for (const auto& r : raw) {
            const int nx = pivX + r.rrx + liftX;
            const int ny = pivY + r.rry + liftY;
            if (!grid.inBounds(nx, ny)) { ok = false; break; }
            const ParticleHandle th = grid.at(nx, ny);
            if (th) {
                const auto* q = particles_.get(th);
                if (!q) { ok = false; break; }
                const bool displaceable = (q->solidGroup == cluster.id) || isFreeGas(*q) ||
                    (isLiquidLike(*q) && properties(q->material).density < meanDensity);
                if (!displaceable) { ok = false; break; }
            }
            newDownSum += float(nx - pivX) * gx + float(ny - pivY) * gy;
            moves.push_back({r.h, r.ox, r.oy, nx, ny});
        }
        // Only topple if the 90° rotation genuinely lowers (or keeps level) the center of mass,
        // and inside a gravicenter never topple chunks sitting right at the core or uphill!
        bool energyOk = (newDownSum >= oldDownSum - 0.5f * float(raw.size()));
        if (ok && energyOk && cluster.owner >= 0 && cluster.owner < int(field().grids.size())) {
            const auto& og = field().grids[cluster.owner];
            float oldCx = 0.0f, oldCy = 0.0f, newCx = 0.0f, newCy = 0.0f;
            for (const auto& m : moves) {
                oldCx += float(m.ox); oldCy += float(m.oy);
                newCx += float(m.nx); newCy += float(m.ny);
            }
            const float invN = 1.0f / std::max(1.0f, float(moves.size()));
            const float oldD = std::hypot(oldCx * invN - float(og.center.x), oldCy * invN - float(og.center.y));
            const float newD = std::hypot(newCx * invN - float(og.center.x), newCy * invN - float(og.center.y));
            if (oldD < 4.5f || newD > oldD - 0.15f) energyOk = false;
        }
        if (ok && energyOk) {
            found = true;
        }
    }
    if (!found) return false;

    for (const auto& m : moves) {
        auto* p = particles_.get(m.h);
        grid.remove(*p, m.h);
    }

    struct Displaced { ParticleHandle h; int oldOwner; };
    std::vector<Displaced> displaced;
    for (const auto& m : moves) {
        const ParticleHandle th = grid.at(m.nx, m.ny);
        if (th) {
            if (auto* q = particles_.get(th)) {
                displaced.push_back({th, q->owner});
                grid.remove(*q, th);
            }
        }
    }

    for (const auto& m : moves) {
        auto* p = particles_.get(m.h);
        p->place(m.nx, m.ny, -1, nullptr);
        if (!grid.insert(*p, m.h, cluster.owner)) {
            p->place(m.nx, m.ny, -1, nullptr);
            grid.insert(*p, m.h, -1);
            cluster.owner = -1;
        }
        grid.layer(p->owner).disturb(p->local.x, p->local.y);
    }

    std::size_t di = 0;
    for (const auto& m : moves) {
        if (di >= displaced.size()) break;
        if (grid.at(m.ox, m.oy) != 0) continue;
        auto* q = particles_.get(displaced[di].h);
        if (q) {
            q->place(m.ox, m.oy, -1, nullptr);
            if (!grid.insert(*q, displaced[di].h, displaced[di].oldOwner)) {
                q->place(m.ox, m.oy, -1, nullptr);
                grid.insert(*q, displaced[di].h, -1);
            }
            grid.layer(q->owner).disturb(q->local.x, q->local.y);
        }
        ++di;
    }

    cluster.toppleCooldown = 18;
    cluster.quietTicks = 0;
    cluster.asleep = false;
    ++visualRevision_;
    return true;
}

void Simulation::fractureSolidOverhang(SolidCluster& cluster, float tx, float ty,
                                       float refX, float refY, float cutT, int heavySide) {
    std::vector<ParticleHandle> broken;
    std::vector<ParticleHandle> kept;
    kept.reserve(cluster.members.size());
    for (ParticleHandle h : cluster.members) {
        const auto* p = particles_.get(h);
        if (!p) continue;
        const float t = (float(p->x()) - refX) * tx + (float(p->y()) - refY) * ty;
        if ((t - cutT) * float(heavySide) > 0.5f) broken.push_back(h);
        else kept.push_back(h);
    }
    if (broken.empty() || kept.empty()) {
        // Fallback: crumble the outermost pixel(s) if cut didn't separate cleanly.
        for (ParticleHandle h : cluster.members) {
            if (auto* p = particles_.get(h)) {
                p->solidGroup = 0;
                p->blockedTicks = 0;
                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
            }
        }
        cluster.members.clear();
        ++visualRevision_;
        return;
    }

    cluster.members = std::move(kept);
    cluster.needsSplit = true;
    cluster.quietTicks = 0;
    cluster.asleep = false;

    if (broken.size() < 3) {
        for (ParticleHandle h : broken) {
            if (auto* p = particles_.get(h)) {
                p->solidGroup = 0;
                p->blockedTicks = 0;
                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                scheduleUnfused(h, *p);
            }
        }
    } else {
        SolidCluster shard;
        shard.id = nextSolidGroup_++;
        shard.owner = cluster.owner;
        shard.members = std::move(broken);
        shard.needsSplit = true;
        shard.vx = tx * float(heavySide) * 0.35f;
        shard.vy = ty * float(heavySide) * 0.35f;
        for (ParticleHandle h : shard.members) {
            if (auto* p = particles_.get(h)) {
                p->solidGroup = shard.id;
                planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
            }
        }
        solidClusters_.push_back(std::move(shard));
    }
    ++visualRevision_;
}

void Simulation::updateSolids() {
    if (solidClusters_.empty()) return;

    const bool hasBlast = !pressure_.blastCells().empty();
    // Iterate by index because splitting/fracturing may push new clusters to solidClusters_.
    const std::size_t initialCount = solidClusters_.size();
    static thread_local std::vector<std::uint8_t> movedThisTick;
    movedThisTick.assign(initialCount, 0);
    static thread_local std::vector<ParticleHandle> reactionSnapshot;
    for (std::size_t ci = 0; ci < initialCount && ci < solidClusters_.size(); ++ci) {
        if (movedThisTick[ci]) continue;
        if (solidClusters_[ci].needsSplit) {
            splitSolidCluster(ci);
        }
        auto& cluster = solidClusters_[ci];
        if (cluster.members.empty()) continue;

        // 0.37.4 On large scenes (>64 clusters), fast-skip truly sleeping static clusters on 7 of 8 ticks
        // (no blasts, not drifting in free space, not needing split). Wakes promptly on any blast or 1-in-8 check!
        const bool largeSolidScene = (initialCount > 64);
        if (largeSolidScene && cluster.asleep && !hasBlast && cluster.owner >= 0 &&
            ((tickCount_ + cluster.id) & 7ULL) != 0ULL) {
            continue;
        }

        // Prune dead handles and compute center of mass, average density, strength, and owner.
        float totalMass = 0.0f, sumX = 0.0f, sumY = 0.0f, sumDensity = 0.0f, sumStrength = 0.0f;
        int owner0 = -999;
        bool mixedOwners = false;
        bool anyReactive = false;
        bool anyAnti = false;
        bool anyExplosive = false;
        bool anyUrgent = false;
        std::size_t write = 0;
        for (std::size_t i = 0; i < cluster.members.size(); ++i) {
            const ParticleHandle h = cluster.members[i];
            const auto* p = particles_.get(h);
            if (!p || p->solidGroup != cluster.id) continue;
            cluster.members[write++] = h;
            if (owner0 == -999) owner0 = p->owner;
            else if (p->owner != owner0) mixedOwners = true;
            totalMass += p->mass;
            sumX += float(p->x()) * p->mass;
            sumY += float(p->y()) * p->mass;
            sumDensity += properties(p->material).density;
            sumStrength += fractureStrength(p->material);
            if (p->pendingReaction >= 0 || materialHasActiveReactions(p->material)) {
                anyReactive = true;
                if (p->pendingReaction >= 0 || p->temperature >= 180.0f ||
                    p->material == Material::Platinum || p->material == Material::Sponge ||
                    p->material == Material::Quartz || p->material == Material::Thermite) {
                    anyUrgent = true;
                }
            }
            if (isAntimatter(p->material)) { anyAnti = true; anyUrgent = true; }
            if (isFuseableExplosive(p->material)) { anyExplosive = true; anyUrgent = true; }
        }
        cluster.members.resize(write);
        if (anyUrgent) cluster.asleep = false;
        // Run generic reactions, antimatter annihilation, & fuseable explosive ignition on fused pixels
        // since fused pixels are intentionally excluded from scheduled_.
        if (anyReactive || anyAnti || anyExplosive) {
            // For cool, non-urgent fused clusters (e.g. hundreds of living plants), check reactions
            // on a staggered 1-in-8 cadence when not asleep (sleeping clusters already run 1-in-8 above).
            const bool runReactions = !largeSolidScene || anyUrgent || cluster.asleep || (((tickCount_ + cluster.id) & 7ULL) == 0ULL);
            if (runReactions) {
                reactionSnapshot.assign(cluster.members.begin(), cluster.members.end());
                for (ParticleHandle h : reactionSnapshot) {
                    auto* p = particles_.get(h);
                    if (!p) continue;
                    if (anyAnti && isAntimatter(p->material) && tryAnnihilate(h, *p)) continue;
                    if (anyExplosive && isFuseableExplosive(p->material)) {
                        const int px = p->x(), py = p->y();
                        const float ap = std::abs(pressure_.sample(px, py).p);
                        bool trig = (p->temperature >= 220.0f) ||
                                    (p->material != Material::Fireworks && ap >= 18.0f);
                        if (!trig) {
                            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                                const int nx = px + d.x, ny = py + d.y;
                                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                                const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                                if (!q) continue;
                                if (q->material == Material::Fire || q->material == Material::Plasma ||
                                    q->material == Material::Lava ||
                                    (p->material == Material::Dest && !isFreeGas(*q) &&
                                     q->solidGroup != p->solidGroup && q->material != Material::Dest &&
                                     !isSolid(q->material) && q->material != Material::BlackHole &&
                                     q->material != Material::WhiteHole && q->material != Material::VacuumSeed)) {
                                    trig = true;
                                    break;
                                }
                            }
                        }
                        if (trig) {
                            p->solidGroup = 0;
                            p->blockedTicks = 0;
                            planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                            scheduleUnfused(h, *p);
                            if (p->material == Material::Dest) updateDest(h, *p);
                            else if (p->material == Material::Fireworks) updateFireworks(h, *p);
                            else if (p->material == Material::ChaffBomb) updateChaffBomb(h, *p);
                            else if (p->material == Material::Cluster) updateCluster(h, *p);
                            else if (p->material == Material::Flashbang) updateFlashbang(h, *p);
                            continue;
                        }
                    }
                    if (anyReactive && (p->pendingReaction >= 0 || materialHasActiveReactions(p->material))) {
                        stepParticleReactions(h, *p);
                    }
                }
                if (anyAnti || anyExplosive) {
                    std::erase_if(cluster.members, [&](ParticleHandle h) {
                        const auto* p = particles_.get(h);
                        return !p || p->solidGroup != cluster.id;
                    });
                }
            }
        }
        if (cluster.members.size() <= 1) {
            for (ParticleHandle h : cluster.members) {
                if (auto* p = particles_.get(h)) {
                    p->solidGroup = 0;
                    p->blockedTicks = 0;
                    planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                    scheduleUnfused(h, *p);
                }
            }
            cluster.members.clear();
            continue;
        }
        if (mixedOwners) {
            splitSolidCluster(ci);
            if (solidClusters_[ci].members.empty()) continue;
        }
        auto& c = solidClusters_[ci];
        c.owner = owner0;
        if (c.toppleCooldown > 0) --c.toppleCooldown;

        const float comX = sumX / std::max(0.001f, totalMass);
        const float comY = sumY / std::max(0.001f, totalMass);
        const float meanDensity = sumDensity / float(c.members.size());
        const float meanStrength = sumStrength / float(c.members.size());

        // Keep fused clusters synced with the planetoid/moon gravity grid at their center of mass
        // (fused particles are excluded from scheduled_, so refreshOwners(true) does not visit them).
        if (!field().grids.empty()) {
            const int desiredOwner = field().owner(int(std::lround(comX)), int(std::lround(comY)));
            if (desiredOwner != c.owner) {
                for (ParticleHandle h : c.members) {
                    if (auto* p = particles_.get(h); p && p->owner != desiredOwner)
                        planetoid_.grid.transfer(*p, h, desiredOwner);
                }
                c.owner = desiredOwner;
                c.asleep = false;
                c.quietTicks = 0;
            }
        }

        // Wake sleeping cluster if a blast is nearby, it is drifting/pulled in free space,
        // or any cell in the 1-cell halo around its members changed since it went to sleep.
        if (c.asleep) {
            bool wake = false;
            if (natural_ && c.owner < 0) {
                const Vec2 acc = debrisAcceleration(comX + 0.5f, comY + 0.5f);
                if (std::hypot(c.vx, c.vy) > 0.01f || std::hypot(acc.x, acc.y) > 1e-5f) wake = true;
            }
            if (!wake && hasBlast) {
                for (ParticleHandle h : c.members) {
                    const auto* p = particles_.get(h);
                    if (p && pressure_.chunkHasBlast(p->x() >> 6, p->y() >> 6)) { wake = true; break; }
                }
            }
            if (!wake && ((tickCount_ + c.id) & 15ULL) == 0ULL) {
                for (ParticleHandle h : c.members) {
                    const auto* p = particles_.get(h);
                    if (p && !planetoid_.grid.unchanged(p->x(), p->y(), 1, c.sleepRevision)) {
                        wake = true;
                        break;
                    }
                }
            }
            if (!wake) continue;
            c.asleep = false;
            c.quietTicks = 0;
        }

        // 1. Blast / pressure interaction: shatter or fracture under intense explosions!
        bool isLivingCoral = false;
        if (!c.members.empty()) {
            if (const auto* fp = particles_.get(c.members[0]); fp && fp->material == Material::Coral && fp->lifeId != 0)
                isLivingCoral = true;
        }
        if (hasBlast && settings_.pressureCoupling > 0 && !isLivingCoral) {
            float peakP = 0.0f;
            float avgVx = 0.0f, avgVy = 0.0f;
            int blastHits = 0;
            for (ParticleHandle h : c.members) {
                const auto* p = particles_.get(h);
                if (!p) continue;
                const auto pr = pressure_.sample(p->x(), p->y());
                const float ap = std::abs(pr.p);
                if (ap > peakP) peakP = ap;
                if (ap >= 12.0f || std::hypot(pr.vx, pr.vy) >= 0.7f) {
                    avgVx += pr.vx;
                    avgVy += pr.vy;
                    ++blastHits;
                }
            }
            const float coup = settings_.pressureCoupling * 0.01f;
            if (blastHits > 0) {
                avgVx /= float(blastHits);
                avgVy /= float(blastHits);
                c.vx = std::clamp(c.vx + avgVx * 0.12f * coup, -2.5f, 2.5f);
                c.vy = std::clamp(c.vy + avgVy * 0.12f * coup, -2.5f, 2.5f);
            }
            if (peakP * coup >= meanStrength * 1.05f) {
                // High-energy blast: shatter directly hit pixels back into loose powder!
                bool shatteredAny = false;
                for (ParticleHandle h : c.members) {
                    auto* p = particles_.get(h);
                    if (!p) continue;
                    const auto pr = pressure_.sample(p->x(), p->y());
                    if (std::abs(pr.p) * coup >= meanStrength * 0.65f) {
                        p->solidGroup = 0;
                        p->vx = std::clamp(p->vx + pr.vx * 0.45f, -3.0f, 3.0f);
                        p->vy = std::clamp(p->vy + pr.vy * 0.45f, -3.0f, 3.0f);
                        p->blockedTicks = 0;
                        // Shattered Electronics: Batteries leak SulfuricAcid; Sanctuary breaks into Platinum;
                        // extreme blasts break Conduit/TeslaCoil/Switch into Iron!
                        if (p->material == Material::Battery && (rng_() & 1U) == 0U) {
                            p->material = Material::SulfuricAcid;
                            p->mass = defaultParticleMass(Material::SulfuricAcid);
                            planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::SulfuricAcid);
                        } else if (p->material == Material::Sanctuary &&
                                   std::abs(pr.p) * coup >= meanStrength * 1.25f && (rng_() & 1U) == 0U) {
                            p->material = Material::Platinum;
                            p->mass = defaultParticleMass(Material::Platinum);
                            planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Platinum);
                        } else if ((p->material == Material::Conduit || p->material == Material::TeslaCoil ||
                                    p->material == Material::Switch) &&
                                   std::abs(pr.p) * coup >= meanStrength * 1.4f && (rng_() % 100U) < 40U) {
                            p->material = Material::Iron;
                            p->mass = defaultParticleMass(Material::Iron);
                            planetoid_.grid.layer(p->owner).replace(p->local.x, p->local.y, h, Material::Iron);
                        }
                        planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
                        scheduleUnfused(h, *p);
                        shatteredAny = true;
                    }
                }
                if (shatteredAny) {
                    c.needsSplit = true;
                    splitSolidCluster(ci);
                    continue;
                }
            } else if (peakP * coup >= meanStrength * 0.55f && c.members.size() >= 5) {
                // Moderate blast: fracture into two fused chunks!
                const float bmag = std::hypot(avgVx, avgVy);
                const float nx = bmag > 0.05f ? (avgVx / bmag) : 1.0f;
                const float ny = bmag > 0.05f ? (avgVy / bmag) : 0.0f;
                fractureSolidOverhang(c, nx, ny, comX, comY, 0.0f, 1);
                continue;
            }
        }

        // 2. Gravity & velocity movement.
        if (!vacuumFields_.empty() && (vacuumLawsAt(comX + 0.5f, comY + 0.5f) & VacuumGameOfLife)) continue;
        const FieldSample gSample = gravityAt(comX + 0.5f, comY + 0.5f);
        float gx = 0.0f, gy = 0.0f;
        const bool freeOrbit = natural_ && c.owner < 0;
        if (freeOrbit) {
            // Free-space fused boulders/asteroids follow the same orbital debris field as ring dust!
            const Vec2 acc = debrisAcceleration(comX + 0.5f, comY + 0.5f);
            c.vx = std::clamp(c.vx + acc.x, -1.5f, 1.5f);
            c.vy = std::clamp(c.vy + acc.y, -1.5f, 1.5f);
            c.motionX = std::clamp(c.motionX + c.vx, -2.5f, 2.5f);
            c.motionY = std::clamp(c.motionY + c.vy, -2.5f, 2.5f);
            const float amag = std::hypot(acc.x, acc.y);
            if (amag > 1e-5f) { gx = acc.x / amag; gy = acc.y / amag; }
        } else {
            // If this cluster's center of mass is already centered on its own gravicenter,
            // overlaps the gravicenter pixel, or makes up >= 45% of its own gravicenter's mass
            // within 4 px (e.g. a heavy fused asteroid or pair of touching heavy asteroids),
            // damp self-pull so it never stutters back and forth across the quantized gravicenter!
            bool atGraviCenter = false;
            if (c.owner >= 0 && c.owner < int(field().grids.size())) {
                const auto& og = field().grids[c.owner];
                const auto gc = og.center;
                const float distToGc = std::hypot(comX - float(gc.x), comY - float(gc.y));
                const auto* gcp = planetoid_.grid.inBounds(gc.x, gc.y)
                    ? particles_.get(planetoid_.grid.at(gc.x, gc.y)) : nullptr;
                const bool containsGc = (gcp && gcp->solidGroup == c.id);
                const bool selfDominant = (og.mass() > 1.0f && totalMass >= og.mass() * 0.45f && distToGc < 4.0f);
                if (distToGc < 1.85f || containsGc || selfDominant) {
                    atGraviCenter = true;
                    c.motionX *= 0.1f;
                    c.motionY *= 0.1f;
                }
            }
            if (!atGraviCenter && gSample.strength > 0.0f) {
                const float gmag = std::hypot(gSample.x, gSample.y);
                if (gmag > 1e-4f) {
                    gx = gSample.x / gmag;
                    gy = gSample.y / gmag;
                    const float accel = 0.55f * std::min(gSample.strength, 2.0f);
                    c.motionX = std::clamp(c.motionX + gx * accel, -2.0f, 2.0f);
                    c.motionY = std::clamp(c.motionY + gy * accel, -2.0f, 2.0f);
                }
            }
            c.motionX = std::clamp(c.motionX + c.vx, -2.5f, 2.5f);
            c.motionY = std::clamp(c.motionY + c.vy, -2.5f, 2.5f);
            c.vx *= 0.86f;
            c.vy *= 0.86f;
            if (std::abs(c.vx) < 0.04f) c.vx = 0.0f;
            if (std::abs(c.vy) < 0.04f) c.vy = 0.0f;
        }

        const int dx = std::abs(c.motionX) >= 1.0f ? (c.motionX > 0.0f ? 1 : -1) : 0;
        const int dy = std::abs(c.motionY) >= 1.0f ? (c.motionY > 0.0f ? 1 : -1) : 0;
        if (dx == 0 && dy == 0) {
            if (++c.quietTicks >= 10) { c.asleep = true; c.sleepRevision = planetoid_.grid.revision(); }
            continue;
        }
        // Damp 1-pixel back-and-forth or 2D obtuse-angle oscillation between mutually touching chunks!
        if (c.oscCount >= 2 && (dx * c.lastShiftX + dy * c.lastShiftY < 0)) {
            c.motionX = 0.0f;
            c.motionY = 0.0f;
            c.vx *= 0.25f;
            c.vy *= 0.25f;
            if (++c.quietTicks >= 4) {
                c.asleep = true;
                c.sleepRevision = planetoid_.grid.revision();
                c.oscCount = 0;
            }
            continue;
        }

        if (tryShiftSolidCluster(c, dx, dy, meanDensity, &movedThisTick)) {
            if (dx != 0) c.motionX -= float(dx);
            if (dy != 0) c.motionY -= float(dy);
            continue;
        }
        // Try single-axis component if diagonal step was blocked (unless reversing an oscillation).
        if (dx != 0 && dy != 0) {
            const bool allowX = !(c.oscCount >= 2 && dx * c.lastShiftX < 0);
            const bool allowY = !(c.oscCount >= 2 && dy * c.lastShiftY < 0);
            const bool tryXFirst = std::abs(c.motionX) >= std::abs(c.motionY);
            if (tryXFirst && allowX && tryShiftSolidCluster(c, dx, 0, meanDensity, &movedThisTick)) {
                c.motionX -= float(dx);
                c.motionY *= 0.5f;
                continue;
            }
            if (allowY && tryShiftSolidCluster(c, 0, dy, meanDensity, &movedThisTick)) {
                c.motionY -= float(dy);
                c.motionX *= 0.5f;
                continue;
            }
            if (!tryXFirst && allowX && tryShiftSolidCluster(c, dx, 0, meanDensity, &movedThisTick)) {
                c.motionX -= float(dx);
                c.motionY *= 0.5f;
                continue;
            }
        }

        // 3. Blocked from falling -> Balance / 90° Topple / Slide / Overhang Fracture!
        c.motionX *= 0.25f;
        c.motionY *= 0.25f;
        if (gSample.strength <= 0.0f) {
            if (++c.quietTicks >= 10) { c.asleep = true; c.sleepRevision = planetoid_.grid.revision(); }
            continue;
        }

        const int sx = std::clamp(int(std::lround(gx)), -1, 1);
        const int sy = std::clamp(int(std::lround(gy)), -1, 1);
        const float tx = -gy, ty = gx; // tangent axis perpendicular to gravity

        float tMin = 1e9f, tMax = -1e9f;
        int minSupX = 0, minSupY = 0, maxSupX = 0, maxSupY = 0;
        int supportCount = 0;
        for (ParticleHandle h : c.members) {
            const auto* p = particles_.get(h);
            if (!p) continue;
            const int nx = p->x() + sx, ny = p->y() + sy;
            bool supported = !planetoid_.grid.inBounds(nx, ny);
            if (!supported) {
                const ParticleHandle th = planetoid_.grid.at(nx, ny);
                if (th) {
                    const auto* q = particles_.get(th);
                    if (q && q->solidGroup != c.id && !(isGas(q->material) && q->membraneId == 0) &&
                        !(isLiquidLike(*q) && properties(q->material).density < meanDensity)) {
                        supported = true;
                    }
                }
            }
            if (supported) {
                const float t = (float(p->x()) - comX) * tx + (float(p->y()) - comY) * ty;
                if (t < tMin) { tMin = t; minSupX = p->x(); minSupY = p->y(); }
                if (t > tMax) { tMax = t; maxSupX = p->x(); maxSupY = p->y(); }
                ++supportCount;
            }
        }

        if (supportCount == 0) {
            // Only allow an unsupported cluster to sleep if it is truly stationary in zero-G
            // (never freeze a slowly-accelerating boulder hovering in mid-air above a planet!).
            const bool hasPull = (gx != 0.0f || gy != 0.0f) || std::hypot(c.vx, c.vy) > 0.01f;
            if (!hasPull && ++c.quietTicks >= 12) {
                c.asleep = true;
                c.sleepRevision = planetoid_.grid.revision();
            } else if (hasPull) {
                c.quietTicks = 0;
            }
            continue;
        }

        // Electronics clusters get a much wider stability margin and cantilever snap limit
        // so fused wires, Tesla towers, and satellite dishes resist toppling/snapping (while still breakable).
        bool hasElectronics = false;
        bool hasLivingPlant = false;
        for (ParticleHandle h : c.members) {
            if (const auto* p = particles_.get(h)) {
                if (isElectronicsMaterial(p->material)) hasElectronics = true;
                if (p->lifeId != 0) {
                    const auto sp = static_cast<SpeciesId>(p->lifeSpecies);
                    if (sp != SpeciesId::Mold && sp != SpeciesId::Moss) hasLivingPlant = true;
                }
            }
        }
        if (hasLivingPlant) {
            if (++c.quietTicks >= 10) { c.asleep = true; c.sleepRevision = planetoid_.grid.revision(); }
            continue;
        }

        // tCom is 0.0 relative to (comX, comY). Allow a 1.2-px cantilever margin (4.5 px for Electronics!)
        const float balanceMargin = hasElectronics ? 4.5f : 1.2f;
        const bool unbalancedRight = (0.0f > tMax + balanceMargin);
        const bool unbalancedLeft  = (0.0f < tMin - balanceMargin);

        if (!unbalancedRight && !unbalancedLeft) {
            // Even if balanced overall, snap extreme thin cantilevers sticking > 6.5 cells (16.0 for Electronics) past support.
            const float snapLimit = hasElectronics ? 16.0f : 6.5f;
            float maxOverR = 0.0f, maxOverL = 0.0f;
            for (ParticleHandle h : c.members) {
                const auto* p = particles_.get(h);
                if (!p) continue;
                const float t = (float(p->x()) - comX) * tx + (float(p->y()) - comY) * ty;
                if (t > tMax) maxOverR = std::max(maxOverR, t - tMax);
                if (t < tMin) maxOverL = std::max(maxOverL, tMin - t);
            }
            if (maxOverR > snapLimit) {
                fractureSolidOverhang(c, tx, ty, comX, comY, tMax + 2.0f, 1);
                continue;
            }
            if (maxOverL > snapLimit) {
                fractureSolidOverhang(c, tx, ty, comX, comY, tMin - 2.0f, -1);
                continue;
            }
            if (++c.quietTicks >= 10) { c.asleep = true; c.sleepRevision = planetoid_.grid.revision(); }
            continue;
        }

        const int heavySide = unbalancedRight ? 1 : -1;
        const int pivX = unbalancedRight ? maxSupX : minSupX;
        const int pivY = unbalancedRight ? maxSupY : minSupY;

        // First try: 90° topple around the support edge pivot (with 0-2 px anti-gravity lift)!
        // Since (tx, ty) = (-gy, gx), rotating from -g toward +t is CCW (rotDir = -1),
        // and from -g toward -t is CW (rotDir = +1).
        if (c.toppleCooldown == 0 && c.members.size() >= 4) {
            const int rotDir = (heavySide > 0) ? -1 : 1;
            if (tryToppleSolidCluster(c, pivX, pivY, rotDir, gx, gy, meanDensity)) continue;
        }

        // Second try: diagonal slide-off only for small pebbles/boulders (<= 16 px) that aren't oscillating;
        // larger structures prefer to topple 90° or fracture rather than scooting sideways!
        if (c.members.size() <= 16 && c.oscCount < 2) {
            const int sideX = std::clamp(int(std::lround(tx * float(heavySide))), -1, 1);
            const int sideY = std::clamp(int(std::lround(ty * float(heavySide))), -1, 1);
            const int diagX = std::clamp(sx + sideX, -1, 1);
            const int diagY = std::clamp(sy + sideY, -1, 1);
            if ((diagX != 0 || diagY != 0) && tryShiftSolidCluster(c, diagX, diagY, meanDensity, &movedThisTick)) {
                continue;
            }
        }

        // Third fallback: fracture the overhanging section into a falling chunk!
        const float cutT = unbalancedRight ? (tMax + 0.6f) : (tMin - 0.6f);
        fractureSolidOverhang(c, tx, ty, comX, comY, cutT, heavySide);
    }

    // Remove empty clusters.
    std::erase_if(solidClusters_, [](const SolidCluster& c) { return c.members.empty(); });
}

} // namespace sim
