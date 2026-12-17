#pragma once
#include "Planetoid.hpp"
#include <algorithm>
#include <array>
#include <cmath>

namespace sim::movement {
inline constexpr std::array<std::array<int, 2>, 8> NeighborOffsets{{
    {{-1, -1}}, {{0, -1}}, {{1, -1}}, {{-1, 0}},
    {{1, 0}}, {{-1, 1}}, {{0, 1}}, {{1, 1}}
}};

// A buried grain must lose enough height per cell of travel to overcome
// friction. Even a large density contrast cannot drive nearly level creep.
inline bool powderExchangeAllowed(MaterialProperties first, MaterialProperties second,
                                  float drop, int dx, int dy, int frictionPercent) {
    const float contrast = first.density - second.density;
    const float friction = std::max({first.stratificationResistance,
                                     second.stratificationResistance, (frictionPercent / 100.0f) * std::abs(contrast)});
    return contrast * drop > friction * std::sqrt(float(dx * dx + dy * dy));
}

using RadialSample = FieldSample;

inline RadialSample radialSample(int x, int y, const Planetoid& planetoid) {
    const float sx = static_cast<float>(x) + 0.5f;
    const float sy = static_cast<float>(y) + 0.5f;
    const auto& f = planetoid.field;
    if (planetoid.materialFrame >= 0 && !f.tool.sign) {
        const auto& g = f.grids[planetoid.materialFrame];
        if (g.exclusive(sx, sy)) {
            const float dx = g.origin().x - sx, dy = g.origin().y - sy;
            const float range = static_cast<float>(g.rail.range);
            const float d2 = dx * dx + dy * dy;
            FieldSample s;
            if (!range || d2 < range * range) {
                const float d = std::sqrt(d2);
                const float force = range ? g.rail.strength * (1.0f - d / range) : g.rail.strength;
                s.potential = range ? -0.5f * force * (range - d) : d;
                s.distance = d;
                if (g.natural() && (g.framePull.x || g.framePull.y)) {
                    if (d > 0) { s.x = force * dx / d; s.y = force * dy / d; }
                    const float fx = sx - g.center.x, fy = sy - g.center.y;
                    s.x -= g.framePull.x; s.y -= g.framePull.y;
                    s.potential += g.framePull.x * fx + g.framePull.y * fy;
                    s.distance = std::sqrt(fx * fx + fy * fy);
                    s.strength = std::sqrt(s.x * s.x + s.y * s.y);
                    if (s.strength > 0.0001f) { s.x /= s.strength; s.y /= s.strength; }
                    else s.x = s.y = s.strength = 0;
                    return s;
                }
                const float mag = std::abs(force);
                if (d > 0 && mag > 0.0001f) {
                    const float inv = (force >= 0 ? 1.0f : -1.0f) / d;
                    s.x = dx * inv;
                    s.y = dy * inv;
                    s.strength = mag;
                }
                return s;
            }
            if (g.natural() && (g.framePull.x || g.framePull.y)) {
                const float fx = sx - g.center.x, fy = sy - g.center.y;
                s.x = -g.framePull.x; s.y = -g.framePull.y;
                s.potential = g.framePull.x * fx + g.framePull.y * fy;
                s.distance = std::sqrt(fx * fx + fy * fy);
                s.strength = std::sqrt(s.x * s.x + s.y * s.y);
                if (s.strength > 0.0001f) { s.x /= s.strength; s.y /= s.strength; }
                else s.x = s.y = s.strength = 0;
            }
            return s;
        }
    }
    if (!f.fallbackEnabled || !f.grids.empty() || f.tool.sign)
        return f.sample(sx, sy, planetoid.gravityCenter, planetoid.materialFrame);
    const float dx = planetoid.gravityCenter.x - sx;
    const float dy = planetoid.gravityCenter.y - sy;
    const float distance = std::sqrt(dx * dx + dy * dy);
    if (distance < 0.0001f) return {0.0f, 0.0f, 0.0f};
    return {dx / distance, dy / distance, distance, 1, distance};
}

inline RadialSample materialGravity(int x,int y,const Planetoid& planetoid,Material material) {
    auto sample=radialSample(x,y,planetoid);
    if (repelledByGravity(material)) {
        sample.x=-sample.x; sample.y=-sample.y; sample.potential=-sample.potential;
    }
    return sample;
}

inline float potentialAt(int x, int y, const Planetoid& planetoid) {
    const float sx = static_cast<float>(x) + 0.5f;
    const float sy = static_cast<float>(y) + 0.5f;
    const auto& f = planetoid.field;
    if (planetoid.materialFrame >= 0 && !f.tool.sign) {
        const auto& g = f.grids[planetoid.materialFrame];
        if (g.exclusive(sx, sy)) {
            const float dx = g.origin().x - sx, dy = g.origin().y - sy;
            const float range = static_cast<float>(g.rail.range);
            const float d2 = dx * dx + dy * dy;
            float pot = 0.0f;
            if (!range || d2 < range * range) {
                const float d = std::sqrt(d2);
                const float force = range ? g.rail.strength * (1.0f - d / range) : g.rail.strength;
                pot = range ? -0.5f * force * (range - d) : d;
            }
            if (g.natural() && (g.framePull.x || g.framePull.y))
                pot += g.framePull.x * (sx - g.center.x) + g.framePull.y * (sy - g.center.y);
            return pot;
        }
    }
    if (!f.fallbackEnabled || !f.grids.empty() || f.tool.sign)
        return f.potential(sx, sy, planetoid.gravityCenter, planetoid.materialFrame);
    const float dx = planetoid.gravityCenter.x - sx;
    const float dy = planetoid.gravityCenter.y - sy;
    const float distance = std::sqrt(dx * dx + dy * dy);
    return distance < 0.0001f ? 0.0f : distance;
}

inline float materialPotential(int x, int y, const Planetoid& planetoid, Material material) {
    const float p = potentialAt(x, y, planetoid);
    return repelledByGravity(material) ? -p : p;
}

inline std::uint32_t tieBreakKey(std::uint32_t seed, std::uint32_t directionIndex) {
    std::uint32_t value = seed ^ (0x9e3779b9U * (directionIndex + 1U));
    value ^= value >> 16U;
    value *= 0x7feb352dU;
    value ^= value >> 15U;
    value *= 0x846ca68bU;
    value ^= value >> 16U;
    return value;
}

} // namespace sim::movement
