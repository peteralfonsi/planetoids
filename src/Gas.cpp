#include "Simulation.hpp"
#include "Movement.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace sim {
using namespace movement;

namespace {
// 64-direction unit circle table for fast, isotropic gas diffusion (avoids
// the sqrt(2) diagonal bias of 8-neighbor grids that causes octagon/square faceting).
constexpr int CircleDirs = 64;
const auto kUnitCircle = [] {
    std::array<Vec2, CircleDirs> table{};
    for (int i = 0; i < CircleDirs; ++i) {
        const float a = (2.0f * std::numbers::pi_v<float> * i) / CircleDirs;
        table[i] = {std::cos(a), std::sin(a)};
    }
    return table;
}();
} // namespace

void Simulation::initGasState(Particle& particle) {
    if (particle.material == Material::Fire) {
        const int life = 45 + static_cast<int>(rng_() % 65);
        particle.countdown = life;
        particle.aux0 = life;
        particle.pendingReaction = RxFireDecaySmoke;
    } else if (particle.material == Material::Plasma) {
        const int life = 35 + static_cast<int>(rng_() % 55);
        particle.countdown = life;
        particle.aux0 = life;
        particle.pendingReaction = RxPlasmaDecay;
    } else if (particle.material == Material::Smoke) {
        const int life = 180 + static_cast<int>(rng_() % 240);
        particle.countdown = life;
        particle.aux0 = life;
        particle.pendingReaction = RxSmokeDecay;
    } else {
        particle.countdown = -1;
        particle.aux0 = 0;
        particle.pendingReaction = RxNone;
    }
}

float Simulation::gasCompressionRadius(const GravityGrid& g) const {
    if (!g.natural() || !g.gasDominated || g.mass() < 22000.0f) return 0.0f;
    return std::min(0.48f * std::sqrt(g.mass()), 0.58f * g.inner());
}

bool Simulation::canCompressGas(const Particle& p) const {
    if (!isGasGiantGas(p.material) || p.compressed || p.countdown >= 0) return false;
    const auto& grids = planetoid_.field.grids;
    if (p.owner < 0 || p.owner >= int(grids.size())) return false;
    const auto& g = grids[p.owner];
    const float rc = gasCompressionRadius(g);
    if (rc <= 0.0f) return false;
    const float dx = float(p.x()) - g.origin().x, dy = float(p.y()) - g.origin().y;
    const float r2 = dx * dx + dy * dy;
    if (r2 >= rc * rc) return false;
    const float r = std::sqrt(r2);
    const float depthFrac = 1.0f - r / rc;
    if (p.temperature >= 400.0f + depthFrac * 300.0f) return false;
    const auto& layer = *g.local;
    const int lx = p.local.x, ly = p.local.y;
    int neighbors = 0;
    if (layer.at(lx + 1, ly)) ++neighbors;
    if (layer.at(lx - 1, ly)) ++neighbors;
    if (layer.at(lx, ly + 1)) ++neighbors;
    if (layer.at(lx, ly - 1)) ++neighbors;
    return neighbors >= 3;
}

bool Simulation::shouldDecompressGas(const Particle& p) const {
    if (!p.compressed) return false;
    if (!isGasGiantGas(p.material)) return true;
    const auto& grids = planetoid_.field.grids;
    if (p.owner < 0 || p.owner >= int(grids.size())) return true;
    const auto& g = grids[p.owner];
    if (!g.natural() || !g.gasDominated || g.mass() < 20000.0f) return true;
    const float rc = std::min(0.48f * std::sqrt(g.mass()), 0.58f * g.inner());
    const float dx = float(p.x()) - g.origin().x, dy = float(p.y()) - g.origin().y;
    const float r2 = dx * dx + dy * dy;
    const float limit = rc + 4.0f;
    if (r2 > limit * limit) return true;
    if (p.temperature <= 450.0f) return false;
    const float depthFrac = std::max(0.0f, 1.0f - std::sqrt(r2) / std::max(1.0f, rc));
    return p.temperature > 450.0f + depthFrac * 300.0f;
}

void Simulation::updateGas(ParticleHandle handle, Particle& particle) {
    // Smooth 2-parity per-particle striding for large gas clouds (>12k gas):
    // pure-gas chunks are already pre-partitioned by (visualSeed & 1) in
    // Simulation::step(), so half of every region moves smoothly every tick
    // without chunk-lockstep stuttering.
    const int gasStride = activeGasStride_;
    const bool skipStride = !inPureGasChunk_ && (gasStride > 1) &&
        (((particle.visualSeed + static_cast<std::uint32_t>(tickCount_)) % static_cast<std::uint32_t>(gasStride)) != 0U);
    const int px = particle.x(), py = particle.y();
    const auto press = pressure_.sample(px, py);
    const bool lowBlast = std::abs(press.vx) + std::abs(press.vy) < 0.25f;
    if (skipStride && particle.countdown < 0 && lowBlast) {
        return;
    }
    // During massive blasts in huge gas clouds (>16k gas), stride non-timed gas
    // 2x and compensate with 1.5x wind impulse so shockwaves stay fluid at 60 fps.
    const bool blastStrided = !lowBlast && !inPureGasChunk_ && gasCountCache_ > 16000 && particle.countdown < 0;
    if (blastStrided && (((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & 1U) != 0U)) {
        return;
    }
    if (canCompressGas(particle)) {
        particle.compressed = true;
        particle.motionX = particle.motionY = 0.0f;
        particle.blockedTicks = 0;
        ++visualRevision_;
        return;
    }
    // Chunks with active gas stay awake in ChunkGrid::updateSleep (gasCount > 0),
    // so no per-pixel disturb() call is needed here.
    // Run generic table-driven reactions & countdown transformations (Fire, Smoke, Plasma,
    // comet tails, H2+O2/Wood/Oil combustion, etc.).
    if (particle.pendingReaction >= 0 || materialHasActiveReactions(particle.material)) {
        if (particle.pendingReaction < 0 &&
            (particle.material == Material::Fire || particle.material == Material::Smoke || particle.material == Material::Plasma)) {
            initGasState(particle);
        }
        if (stepParticleReactions(handle, particle)) {
            const Particle* after = particles_.get(handle);
            if (!after || !isFreeGas(*after)) return;
        }
    }
    // In massive explosions/atmospheres, stride purely visual Smoke movement 2x
    // after its countdown has already ticked above.
    if (particle.material == Material::Smoke && gasCountCache_ > 16000 && lowBlast &&
        ((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & 1U) != 0) {
        return;
    }

    auto& ownLayer = planetoid_.grid.layer(particle.owner);
    const bool cardOcc = ownLayer.cardinallyOccupied(particle.local.x, particle.local.y);
    if (cardOcc && particle.countdown < 0 && lowBlast &&
        ((particle.visualSeed ^ static_cast<std::uint32_t>(tickCount_)) & 1U) != 0) {
        return;
    }

    const auto& grids = planetoid_.field.grids;
    // Gas inside the first gravity radius of a black hole or white hole gets a decisive
    // radial push so it slurps in (or blows out) clearly faster than random diffusion!
    if (!blackHoleHandles_.empty() || !whiteHoleHandles_.empty()) {
        for (const auto& sg : grids) {
            if (!sg.isBlackHole && !sg.isWhiteHole) continue;
            const auto o = sg.origin();
            const float dx = o.x - (float(px) + 0.5f);
            const float dy = o.y - (float(py) + 0.5f);
            const float d2 = dx * dx + dy * dy;
            const float rIn = sg.inner();
            if (d2 <= 0.25f || d2 > rIn * rIn) continue;
            const float d = std::sqrt(d2);
            const float sign = sg.isWhiteHole ? -1.0f : 1.0f;
            const float prox = 1.0f - d / std::max(1.0f, rIn);
            const float pull = (0.95f + 1.15f * prox) * sign;
            particle.motionX += (dx / d) * pull;
            particle.motionY += (dy / d) * pull;
            for (int st = 0; st < 2; ++st) {
                const int sx = (particle.motionX >= 1.0f) ? 1 : (particle.motionX <= -1.0f ? -1 : 0);
                const int sy = (particle.motionY >= 1.0f) ? 1 : (particle.motionY <= -1.0f ? -1 : 0);
                if (!sx && !sy) break;
                if (tryMove(handle, particle, sx, sy)) {
                    particle.motionX -= float(sx);
                    particle.motionY -= float(sy);
                } else {
                    break;
                }
            }
            return;
        }
    }
    const bool oneGrid = grids.size() == 1;
    const bool noGrids = grids.empty();
    const bool soloOwn = (particle.owner >= 0 && particle.owner < int(grids.size()) &&
                          (oneGrid || grids[particle.owner].nearby.size() == 1));
    const int soloIdx = soloOwn ? particle.owner : (oneGrid ? 0 : -1);
    FieldSample gravity{};
    bool inInner = false;
    if (soloIdx >= 0 && !grids[soloIdx].blendLeft && !planetoid_.field.tool.sign && particle.material != Material::Anar) {
        const auto& g = grids[soloIdx];
        const auto o = g.origin();
        const float dx = o.x - float(px), dy = o.y - float(py);
        const float d2 = dx * dx + dy * dy;
        const float r = g.inner();
        inInner = d2 <= r * r;
        const float range = g.rail.range;
        if (d2 > 0.0f && (range == 0.0f || d2 < range * range)) {
            const float d = std::sqrt(d2);
            const float force = range ? g.rail.strength * (1.0f - d / range) : g.rail.strength;
            if (force > 0.0f) {
                gravity.x = dx / d;
                gravity.y = dy / d;
                gravity.strength = force;
                gravity.distance = d;
            }
        }
    } else {
        gravity = materialGravity(px, py, planetoid_, particle.material);
        if (particle.owner >= 0 && particle.owner < int(grids.size())) {
            const auto& g = grids[particle.owner];
            const auto o = g.origin();
            const float ox = float(px) - o.x, oy = float(py) - o.y;
            const float r = g.inner();
            inInner = ox * ox + oy * oy <= r * r;
        }
        if (!inInner) {
            for (const auto& g : grids) {
                const auto o = g.origin();
                const float ox = float(px) - o.x, oy = float(py) - o.y;
                const float r = g.inner();
                if (ox * ox + oy * oy <= r * r) { inInner = true; break; }
            }
        }
    }
    const std::uint32_t noise = tieBreakKey(particle.visualSeed, static_cast<std::uint32_t>(tickCount_));

    // Overdamped isotropic Brownian gas motion:
    // - Weak, sqrt-compressed inward gravity gives tall, fluffy atmospheres even
    //   around heavy iron-core worlds, and lets dropped gas puff out and drift
    //   slowly down instead of falling like powder.
    // - True 64-angle unit-circle wiggle eliminates square/octagonal faceting.
    // - Strong tangential/multi-cell diffusion prevents jello clumping and lets
    //   different gases intermix smoothly.
    const float dens = properties(particle.material).density;
    const float gMag = std::sqrt(std::min(gravity.strength, 2.5f));
    const float heat = std::max(0.0f, particle.temperature - 20.0f);
    float radial = 0.0f;
    if (gMag > 0.0f && gravity.distance >= 1.0f) {
        float pull = gMag * std::clamp(dens * 1.15f, 0.018f, 0.17f);
        pull /= (1.0f + heat / 360.0f);
        if (particle.material == Material::Fire || particle.material == Material::Plasma)
            radial = pull - 0.36f * std::min(gMag, 1.3f);
        else
            radial = pull;
    }

    const Vec2 iso = kUnitCircle[noise & (CircleDirs - 1)];
    const bool isFog = (particle.material == Material::Fog);
    float wiggle = (isFog ? 0.50f : 1.05f) + std::clamp(heat / 320.0f, 0.0f, isFog ? 0.25f : 0.55f);
    if (gasStride > 1 && particle.countdown < 0 && lowBlast) {
        wiggle *= 1.15f;
        radial *= 1.35f;
    }
    int maxStep = isFog ? 1 : 2;
    float maxMotion = isFog ? 1.8f : 2.5f;
    if (!inInner) {
        wiggle *= 3.0f;
        maxStep = 3;
        maxMotion = 4.5f;
    }

    const bool hasFree = planetoid_.grid.free.occupiedCount() != 0;
    auto gridAt = [&](int x, int y) -> ParticleHandle {
        ParticleHandle h = ownLayer.at(x - ownLayer.offset.x, y - ownLayer.offset.y);
        if (h) return h;
        if (particle.owner >= 0) {
            if (soloOwn) return hasFree ? planetoid_.grid.free.at(x, y) : 0;
            return planetoid_.grid.at(x, y);
        }
        if (noGrids) return 0;
        if (oneGrid) {
            const auto& g0 = grids[0];
            return g0.at(x - g0.center.x, y - g0.center.y);
        }
        return planetoid_.grid.at(x, y);
    };
    auto moveGasCell = [&](int mdx, int mdy) -> bool {
        if (!planetoid_.grid.moveGas(particle, handle, px + mdx, py + mdy)) return false;
        particle.blockedTicks = 0;
        ++visualRevision_;
        return true;
    };

    // 0.35.1 Fog / Cloud physics: gentle medium-range cohesion into puffy cumulus clouds,
    // cascading rain condensation (Fog -> Water), and thundercloud mini-lightning!
    float fogCohX = 0.0f, fogCohY = 0.0f;
    if (isFog) {
        // Periodic rain cascade & cloud lightning check (1 in 16 ticks per Fog pixel).
        if (((tickCount_ + static_cast<std::uint64_t>(handle)) & 15U) == 0U) {
            int cloudFog = 0;
            for (int dy = -3; dy <= 3; ++dy) {
                for (int dx = -3; dx <= 3; ++dx) {
                    if (dx * dx + dy * dy > 10 || (dx == 0 && dy == 0)) continue;
                    const int qx = px + dx, qy = py + dy;
                    if (!planetoid_.grid.inBounds(qx, qy)) continue;
                    if (const auto* q = particles_.get(gridAt(qx, qy)); q && q->material == Material::Fog) {
                        ++cloudFog;
                    }
                }
            }
            // Rain cascade: excited neighbors condense much faster so a cloud breaks into a rain shower!
            int rainChance = 0;
            if (particle.aux1 > 0) {
                --particle.aux1;
                rainChance = 380; // ~3.8% per 16-tick check while rain cascade is active
            } else if (cloudFog >= 6) {
                rainChance = 6 + std::max(0, cloudFog - 6) + (particle.temperature < 14.0f ? 6 : 0);
            }
            if (rainChance > 0 && int(rng_() % 10000U) < rainChance) {
                // Excite nearby Fog so rain cascades through this cloud!
                for (int dy = -4; dy <= 4; ++dy) {
                    for (int dx = -4; dx <= 4; ++dx) {
                        if (dx * dx + dy * dy > 16 || (dx == 0 && dy == 0)) continue;
                        const int qx = px + dx, qy = py + dy;
                        if (!planetoid_.grid.inBounds(qx, qy)) continue;
                        if (auto* q = particles_.get(gridAt(qx, qy)); q && q->material == Material::Fog) {
                            q->aux1 = std::max(q->aux1, 16);
                        }
                    }
                }
                particle.material = Material::Water;
                particle.mass = defaultParticleMass(Material::Water);
                particle.aux0 = particle.aux1 = 0;
                particle.countdown = -1;
                particle.pendingReaction = RxNone;
                planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Water);
                planetoid_.grid.disturb(px, py, particle.owner);
                scheduleUnfused(handle, particle);
                ++visualRevision_;
                return;
            }
            // Thundercloud lightning: thick clouds (cloudFog >= 12) occasionally emit small bolts!
            if (cloudFog >= 12 && lightningBolts_.size() < 24 &&
                (tickCount_ >= lastCloudLightningTick_ + 16ULL)) {
                const int boltChance = std::min(45, (cloudFog - 11) * 4);
                if (int(rng_() % 10000U) < boltChance) {
                    spawnLightningBolt(px, py, 3, -1.0f, -1.0f, 0.35f);
                    lastCloudLightningTick_ = tickCount_;
                }
            }
        }

        // Fast 12-point medium-range cohesion (r = 2..6) + 8-neighbor density check so Fog forms
        // soft, billowing cumulus clouds rather than rigid solid bricks or uniform haze!
        int adjFog = 0;
        for (int dy = -1; dy <= 1; ++dy) {
            for (int dx = -1; dx <= 1; ++dx) {
                if (dx == 0 && dy == 0) continue;
                const int qx = px + dx, qy = py + dy;
                if (!planetoid_.grid.inBounds(qx, qy)) continue;
                if (const auto* q = particles_.get(gridAt(qx, qy)); q && q->material == Material::Fog) ++adjFog;
            }
        }
        static constexpr int kCohOffsets[12][2] = {
            {2,0},{-2,0},{0,2},{0,-2},
            {4,0},{-4,0},{0,4},{0,-4},
            {3,3},{-3,3},{3,-3},{-3,-3}
        };
        float sumX = 0.0f, sumY = 0.0f;
        int nearFog = 0;
        for (const auto& o : kCohOffsets) {
            const int qx = px + o[0], qy = py + o[1];
            if (!planetoid_.grid.inBounds(qx, qy)) continue;
            if (const auto* q = particles_.get(gridAt(qx, qy)); q && q->material == Material::Fog) {
                sumX += float(o[0]);
                sumY += float(o[1]);
                ++nearFog;
            }
        }
        if (nearFog > 0) {
            const float len = std::max(1.0f, std::hypot(sumX, sumY));
            const float pullStr = (adjFog <= 2) ? 0.80f : (adjFog == 3 ? 0.40f : 0.12f);
            float cx = (sumX / len) * pullStr;
            float cy = (sumY / len) * pullStr;
            // Slightly flatten clouds along the local horizon (wider cumulus puffs, softer vertical stack).
            if (gMag > 0.0f && gravity.distance >= 1.0f) {
                const float cRad = cx * gravity.x + cy * gravity.y;
                const float cTan = cx * (-gravity.y) + cy * gravity.x;
                cx = gravity.x * (cRad * 0.78f) + (-gravity.y) * (cTan * 1.18f);
                cy = gravity.y * (cRad * 0.78f) + ( gravity.x) * (cTan * 1.18f);
            }
            fogCohX = cx;
            fogCohY = cy;
        }
        // Cloud-base buoyancy: gently lift Fog that sits within ~10 px of solid/liquid ground
        // so clouds hover naturally in the mid-sky instead of hugging the dirt!
        if (gMag > 0.0f && gravity.distance >= 1.0f) {
            bool groundClose = false;
            bool groundMid = false;
            for (int d : {3, 6, 10}) {
                const int gx = px + int(std::lround(gravity.x * float(d)));
                const int gy = py + int(std::lround(gravity.y * float(d)));
                if (!planetoid_.grid.inBounds(gx, gy)) continue;
                if (const auto* gq = particles_.get(gridAt(gx, gy)); gq && !isFreeGas(*gq)) {
                    if (d <= 6) groundClose = true;
                    else groundMid = true;
                    break;
                }
            }
            if (groundClose) radial -= 0.28f * std::min(gMag, 1.3f);
            else if (groundMid) radial -= 0.14f * std::min(gMag, 1.3f);
            else radial *= 0.65f; // gentle upper-sky retention so clouds stay in the atmosphere
        }
    } else if (particle.material == Material::Smoke &&
               ((tickCount_ + static_cast<std::uint64_t>(handle)) & 15U) == 0U &&
               lightningBolts_.size() < 24 &&
               (lastCloudLightningTick_ == 0ULL || tickCount_ >= lastCloudLightningTick_ + 16ULL)) {
        // 0.35.3 Volcanic & pyrocumulus plume lightning: dense, hot/turbulent Smoke (+ Soot/Steam/Fire)
        // plumes from volcanoes, large forest fires, or atmosphere-burning events build charge and discharge!
        int smokeCnt = 0, sootCnt = 0, hotMix = 0;
        for (int dy = -6; dy <= 6; dy += 2) {
            for (int dx = -6; dx <= 6; dx += 2) {
                if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 36) continue;
                const int qx = px + dx, qy = py + dy;
                if (!planetoid_.grid.inBounds(qx, qy)) continue;
                if (const auto* q = particles_.get(gridAt(qx, qy))) {
                    if (q->material == Material::Smoke) ++smokeCnt;
                    else if (q->material == Material::Soot) ++sootCnt;
                    else if (q->material == Material::Steam || q->material == Material::Fog ||
                             q->material == Material::Fire || q->material == Material::Lava ||
                             q->material == Material::Pumice) ++hotMix;
                }
            }
        }
        const int ashDensity = smokeCnt + sootCnt * 2;
        const int plumeScore = ashDensity + std::min(6, hotMix / 2);
        const bool energetic = (particle.temperature >= 75.0f) || (hotMix >= 2) ||
                               (std::abs(pressure_.sample(px, py).p) >= 1.5f) ||
                               (std::hypot(particle.vx, particle.vy) >= 0.45f) ||
                               (plumeScore >= 15);
        if (energetic && ashDensity >= 7 && plumeScore >= 9) {
            const int boltChance = std::min(220, (plumeScore - 8) * 22);
            if (int(rng_() % 10000U) < boltChance) {
                const int boltRad = (plumeScore >= 15) ? 5 : 4;
                const float boltInt = (plumeScore >= 15) ? 0.55f : 0.42f;
                spawnLightningBolt(px, py, boltRad, -1.0f, -1.0f, boltInt);
                lastCloudLightningTick_ = tickCount_;
            }
        }
    }

    // O(1) lateral pressure-gradient push: sample gas crowding on either side
    // along the gravity tangent so localized gas blobs stream rapidly around
    // the planet and circularize within a couple hundred ticks.
    float tanPush = 0.0f;
    const Vec2 tangent{-gravity.y, gravity.x};
    if (!isFog && !cardOcc && gMag > 0.0f && gravity.distance >= 1.0f) {
        int posCrowd = 0, negCrowd = 0;
        if (gasCountCache_ > 12000) {
            const float tx = tangent.x * 3.0f, ty = tangent.y * 3.0f;
            const int sx = static_cast<int>(tx + (tx >= 0.0f ? 0.5f : -0.5f));
            const int sy = static_cast<int>(ty + (ty >= 0.0f ? 0.5f : -0.5f));
            if (planetoid_.grid.inBounds(px + sx, py + sy) && gridAt(px + sx, py + sy)) ++posCrowd;
            if (planetoid_.grid.inBounds(px - sx, py - sy) && gridAt(px - sx, py - sy)) ++negCrowd;
        } else {
            for (int dist : {2, 5}) {
                const float tx = tangent.x * float(dist), ty = tangent.y * float(dist);
                const int sx = static_cast<int>(tx + (tx >= 0.0f ? 0.5f : -0.5f));
                const int sy = static_cast<int>(ty + (ty >= 0.0f ? 0.5f : -0.5f));
                if (planetoid_.grid.inBounds(px + sx, py + sy) && gridAt(px + sx, py + sy)) ++posCrowd;
                if (planetoid_.grid.inBounds(px - sx, py - sy) && gridAt(px - sx, py - sy)) ++negCrowd;
            }
        }
        if (posCrowd != negCrowd) tanPush = (negCrowd > posCrowd ? 1.0f : -1.0f) * 1.15f;
        else if (((noise >> 6) & 3U) == 0) tanPush = (((noise >> 8) & 1U) ? 0.55f : -0.55f);
    }

    // Keep radial motion overdamped (so dropped gas drifts down gently) while
    // preserving tangential streaming momentum so atmospheres wrap smoothly.
    float vx = particle.motionX, vy = particle.motionY;
    if (gMag > 0.0f && gravity.distance >= 1.0f) {
        const float vRad = vx * gravity.x + vy * gravity.y;
        const float vTan = vx * tangent.x + vy * tangent.y;
        const float newRad = vRad * 0.20f + radial + (iso.x * gravity.x + iso.y * gravity.y) * wiggle;
        const float newTan = vTan * 0.65f + tanPush + (iso.x * tangent.x + iso.y * tangent.y) * wiggle;
        vx = gravity.x * newRad + tangent.x * newTan;
        vy = gravity.y * newRad + tangent.y * newTan;
    } else {
        vx = vx * 0.25f + iso.x * wiggle;
        vy = vy * 0.25f + iso.y * wiggle;
    }
    if (isFog) {
        vx += fogCohX;
        vy += fogCohY;
    }
    const float windScale = blastStrided ? 1.25f : 0.75f;
    vx += press.vx * windScale;
    vy += press.vy * windScale;
    // Ballistic gas coasting (e.g. supernova ejecta rings): carry outward velocity smoothly
    // into deep space with gentle decay so expanding nebulae fly hundreds of pixels outward!
    if (particle.vx != 0.0f || particle.vy != 0.0f) {
        vx += particle.vx;
        vy += particle.vy;
        particle.vx *= 0.985f;
        particle.vy *= 0.985f;
        if (std::abs(particle.vx) + std::abs(particle.vy) < 0.15f) {
            particle.vx = particle.vy = 0.0f;
        }
        const float bSpd2 = particle.vx * particle.vx + particle.vy * particle.vy;
        if (bSpd2 > 36.0f) {
            maxMotion = std::max(maxMotion, 6.0f);
            maxStep = std::max(maxStep, 6);
        } else {
            maxMotion = std::max(maxMotion, 4.5f);
            maxStep = std::max(maxStep, 4);
        }
    }
    particle.motionX = std::clamp(vx, -maxMotion, maxMotion);
    particle.motionY = std::clamp(vy, -maxMotion, maxMotion);

    auto quantize = [&](float m) -> int {
        const float a = std::abs(m);
        if (a < 0.52f) return 0;
        const int s = m > 0.0f ? 1 : -1;
        if (a < 1.45f) return s;
        return s * std::min(maxStep, int(std::floor(a + 0.5f)));
    };
    const int stepX = quantize(particle.motionX);
    const int stepY = quantize(particle.motionY);
    const int dx = (stepX > 0) - (stepX < 0);
    const int dy = (stepY > 0) - (stepY < 0);
    if (dx == 0 && dy == 0) return;

    const int nx = px + dx, ny = py + dy;
    if (!planetoid_.grid.inBounds(nx, ny)) return;

    const ParticleHandle target = gridAt(nx, ny);
    if (!target) {
        // Multi-cell glide through unobstructed open space (never tunneling through walls).
        const int dist = std::max(std::abs(stepX), std::abs(stepY));
        if (dist > 1) {
            int bestX = dx, bestY = dy;
            for (int k = 2; k <= dist; ++k) {
                const int cx = (stepX * k + (stepX > 0 ? dist / 2 : -dist / 2)) / dist;
                const int cy = (stepY * k + (stepY > 0 ? dist / 2 : -dist / 2)) / dist;
                if (!planetoid_.grid.inBounds(px + cx, py + cy) || gridAt(px + cx, py + cy)) break;
                bestX = cx;
                bestY = cy;
            }
            if ((bestX != dx || bestY != dy) && moveGasCell(bestX, bestY)) {
                particle.motionX -= static_cast<float>(bestX) * 0.65f;
                particle.motionY -= static_cast<float>(bestY) * 0.65f;
                return;
            }
        }
        if (moveGasCell(dx, dy)) {
            particle.motionX -= static_cast<float>(dx) * 0.70f;
            particle.motionY -= static_cast<float>(dy) * 0.70f;
        }
        return;
    }

    auto tryGasSwap = [&](ParticleHandle otherHandle, int ox, int oy, int roll) -> bool {
        Particle* other = particles_.get(otherHandle);
        if (!other || !isFreeGas(*other) || other == &particle) return false;
        // Swapping two identical-material gases at nearly the same temperature
        // is visually and physically a no-op; avoid expensive grid mutations.
        if (particle.material == other->material &&
            std::abs(particle.temperature - other->temperature) <= 0.05f &&
            particle.countdown < 0 && other->countdown < 0) {
            if (roll < 30) {
                std::swap(particle.motionX, other->motionX);
                std::swap(particle.motionY, other->motionY);
                return true;
            }
            return false;
        }
        auto effectiveDensity = [](const Particle& p) {
            const float d = properties(p.material).density;
            const float thermalFactor = 1.0f + std::max(0.0f, (p.temperature - 20.0f) / 320.0f);
            return d / thermalFactor;
        };
        const float ownEff = effectiveDensity(particle);
        const float otherEff = effectiveDensity(*other);
        auto doSwap = [&]() -> bool {
            planetoid_.grid.exchangeGas(particle, handle, *other, otherHandle);
            ++visualRevision_;
            return true;
        };
        if (std::abs(ownEff - otherEff) > 0.002f && gMag > 0.0f) {
            // Linearized potential difference along gravity: phi(p) - phi(o) ~ g . (o - p).
            const float dPot = gravity.x * float(ox - px) + gravity.y * float(oy - py);
            const float drive = (ownEff - otherEff) * dPot;
            if (drive > 0.0f) {
                // Probabilistic buoyancy swap (~10-24%) keeps stratification soft and blurry.
                const int prob = std::clamp(static_cast<int>(std::abs(ownEff - otherEff) * 140.0f) + 8, 10, 24);
                if (roll < prob) return doSwap();
            } else {
                // Diffusive mixing against gravity (~10%) lets different gases intermix freely.
                if (roll < 10) return doSwap();
            }
            return false;
        }
        // Equal-density gas: diffuse freely (~30% swap).
        if (roll < 30) return doSwap();
        return false;
    };

    const int roll = static_cast<int>((noise >> 16) % 100U);
    if (tryGasSwap(target, nx, ny, roll)) return;

    // When obstructed by another gas, allow short-range multi-cell diffusion
    // (2-3 cells along the chosen direction, never tunneling through solids/liquids).
    Particle* blocker = particles_.get(target);
    if (blocker && isFreeGas(*blocker)) {
        for (int step = 2; step <= 3; ++step) {
            const int fx = px + dx * step, fy = py + dy * step;
            if (!planetoid_.grid.inBounds(fx, fy)) break;
            const ParticleHandle farH = gridAt(fx, fy);
            if (!farH) {
                if (moveGasCell(dx * step, dy * step)) {
                    particle.motionX *= 0.3f;
                    particle.motionY *= 0.3f;
                    return;
                }
                break;
            }
            const Particle* farP = particles_.get(farH);
            if (!farP || !isFreeGas(*farP)) break; // never pass through solid/liquid/compressed gas
            if (tryGasSwap(farH, fx, fy, static_cast<int>((noise >> 22) % 100U))) return;
        }
    }

    // Tangential spreading around the planet so atmospheres circularize cleanly
    // instead of pooling in lumps.
    if (gMag > 0.0f) {
        const int side = ((noise >> 8) & 1U) ? 1 : -1;
        const int tx = static_cast<int>(std::lround(-side * gravity.y));
        const int ty = static_cast<int>(std::lround(side * gravity.x));
        const Vec2 altIso = kUnitCircle[(noise >> 10) & (CircleDirs - 1)];
        const int ax2 = static_cast<int>(std::lround(altIso.x));
        const int ay2 = static_cast<int>(std::lround(altIso.y));
        const int candidates[3][2] = {{tx, ty}, {-tx, -ty}, {ax2, ay2}};
        for (const auto& c : candidates) {
            if ((c[0] == 0 && c[1] == 0) || (c[0] == dx && c[1] == dy)) continue;
            const int cx = px + c[0], cy = py + c[1];
            if (!planetoid_.grid.inBounds(cx, cy) || gridAt(cx, cy)) continue;
            if (moveGasCell(c[0], c[1])) {
                particle.motionX *= 0.35f;
                particle.motionY *= 0.35f;
                return;
            }
        }
    }
}

} // namespace sim

