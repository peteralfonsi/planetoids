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
    } else if (particle.material == Material::Plasma) {
        const int life = 35 + static_cast<int>(rng_() % 55);
        particle.countdown = life;
        particle.aux0 = life;
    } else if (particle.material == Material::Smoke) {
        const int life = 180 + static_cast<int>(rng_() % 240);
        particle.countdown = life;
        particle.aux0 = life;
    } else {
        particle.countdown = -1;
        particle.aux0 = 0;
    }
}

void Simulation::updateGas(ParticleHandle handle, Particle& particle) {
    // Keep chunks containing active gas awake so gas never freezes in mid-air
    // or stalls Fire/Smoke/Plasma countdowns.
    planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
    // Handle timed gas transformations (Fire -> Smoke, Smoke -> 95% CO2 / 5% Soot, Plasma -> vanish).
    if (particle.material == Material::Fire || particle.material == Material::Smoke || particle.material == Material::Plasma) {
        if (particle.countdown <= 0) initGasState(particle);
        if (--particle.countdown <= 0) {
            if (particle.material == Material::Plasma) {
                eraseAt(particle.x(), particle.y());
                ++visualRevision_;
                return;
            }
            const Material next = (particle.material == Material::Fire)
                ? Material::Smoke
                : ((rng_() % 100 < 95) ? Material::CO2 : Material::Soot);
            particle.material = next;
            initGasState(particle);
            if (!isGas(next)) {
                particle.motionX = particle.motionY = 0.0f;
                particle.blockedTicks = 0;
            }
            planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, next);
            planetoid_.grid.disturb(particle.x(), particle.y(), particle.owner);
            ++visualRevision_;
            if (!isGas(next)) return;
        } else if (particle.material == Material::Fire || particle.material == Material::Plasma) {
            ++visualRevision_;
        }
    }

    const int px = particle.x(), py = particle.y();
    const auto gravity = materialGravity(px, py, planetoid_, particle.material);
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

    bool inInner = false;
    const auto& grids = planetoid_.field.grids;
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

    const Vec2 iso = kUnitCircle[noise & (CircleDirs - 1)];
    float wiggle = 1.05f + std::clamp(heat / 320.0f, 0.0f, 0.55f);
    int maxStep = 2;
    float maxMotion = 2.5f;
    if (!inInner) {
        if (gMag > 0.0f) {
            wiggle *= 3.0f;
            maxStep = 3;
            maxMotion = 4.5f;
        } else {
            wiggle *= 5.0f;
            maxStep = 4;
            maxMotion = 6.5f;
        }
    }

    auto& ownLayer = planetoid_.grid.layer(particle.owner);
    auto gridAt = [&](int x, int y) -> ParticleHandle {
        ParticleHandle h = ownLayer.at(x - ownLayer.offset.x, y - ownLayer.offset.y);
        if (!h) h = planetoid_.grid.at(x, y);
        return h;
    };

    // O(1) lateral pressure-gradient push: sample gas crowding on either side
    // along the gravity tangent so localized gas blobs stream rapidly around
    // the planet and circularize within a couple hundred ticks.
    float tanPush = 0.0f;
    const Vec2 tangent{-gravity.y, gravity.x};
    if (gMag > 0.0f && gravity.distance >= 1.0f) {
        int posCrowd = 0, negCrowd = 0;
        for (int dist : {2, 5}) {
            const int sx = static_cast<int>(std::lround(tangent.x * dist));
            const int sy = static_cast<int>(std::lround(tangent.y * dist));
            if (planetoid_.grid.inBounds(px + sx, py + sy) && gridAt(px + sx, py + sy)) ++posCrowd;
            if (planetoid_.grid.inBounds(px - sx, py - sy) && gridAt(px - sx, py - sy)) ++negCrowd;
        }
        if (posCrowd != negCrowd) tanPush = (negCrowd > posCrowd ? 1.0f : -1.0f) * 1.15f;
        else if (((noise >> 6) & 3U) == 0) tanPush = (((noise >> 8) & 1U) ? 0.55f : -0.55f);
    }

    // Keep radial motion overdamped (so dropped gas drifts down gently) while
    // preserving tangential streaming momentum so atmospheres wrap smoothly.
    const auto press = pressure_.sample(px, py);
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
    vx += press.vx * 0.75f;
    vy += press.vy * 0.75f;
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
            if ((bestX != dx || bestY != dy) && tryMove(handle, particle, bestX, bestY)) {
                particle.motionX -= static_cast<float>(bestX) * 0.65f;
                particle.motionY -= static_cast<float>(bestY) * 0.65f;
                return;
            }
        }
        if (tryMove(handle, particle, dx, dy)) {
            particle.motionX -= static_cast<float>(dx) * 0.70f;
            particle.motionY -= static_cast<float>(dy) * 0.70f;
        }
        return;
    }

    auto tryGasSwap = [&](ParticleHandle otherHandle, int ox, int oy, int roll) -> bool {
        Particle* other = particles_.get(otherHandle);
        if (!other || !isGas(other->material) || other == &particle) return false;
        auto effectiveDensity = [](const Particle& p) {
            const float d = properties(p.material).density;
            const float thermalFactor = 1.0f + std::max(0.0f, (p.temperature - 20.0f) / 320.0f);
            return d / thermalFactor;
        };
        const float ownEff = effectiveDensity(particle);
        const float otherEff = effectiveDensity(*other);
        if (std::abs(ownEff - otherEff) > 0.002f && gMag > 0.0f) {
            const float otherPot = materialPotential(ox, oy, planetoid_, other->material);
            const float drive = (ownEff - otherEff) * (gravity.potential - otherPot);
            if (drive > 0.0f) {
                // Probabilistic buoyancy swap (~10-24%) keeps stratification soft and blurry.
                const int prob = std::clamp(static_cast<int>(std::abs(ownEff - otherEff) * 140.0f) + 8, 10, 24);
                if (roll < prob) return swapParticles(handle, otherHandle);
            } else {
                // Diffusive mixing against gravity (~10%) lets different gases intermix freely.
                if (roll < 10) return swapParticles(handle, otherHandle);
            }
            return false;
        }
        // Equal-density gas (e.g. same material): diffuse freely (~30% swap).
        if (roll < 30) return swapParticles(handle, otherHandle);
        return false;
    };

    const int roll = static_cast<int>((noise >> 16) % 100U);
    if (tryGasSwap(target, nx, ny, roll)) return;

    // When obstructed by another gas, allow short-range multi-cell diffusion
    // (2-3 cells along the chosen direction, never tunneling through solids/liquids).
    Particle* blocker = particles_.get(target);
    if (blocker && isGas(blocker->material)) {
        for (int step = 2; step <= 3; ++step) {
            const int fx = px + dx * step, fy = py + dy * step;
            if (!planetoid_.grid.inBounds(fx, fy)) break;
            const ParticleHandle farH = gridAt(fx, fy);
            if (!farH) {
                if (tryMove(handle, particle, dx * step, dy * step)) {
                    particle.motionX *= 0.3f;
                    particle.motionY *= 0.3f;
                    return;
                }
                break;
            }
            const Particle* farP = particles_.get(farH);
            if (!farP || !isGas(farP->material)) break; // never pass through solid/liquid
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
            if (tryMove(handle, particle, c[0], c[1])) {
                particle.motionX *= 0.35f;
                particle.motionY *= 0.35f;
                return;
            }
        }
    }
}

} // namespace sim

