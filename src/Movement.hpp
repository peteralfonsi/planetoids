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
    if (!planetoid.field.fallbackEnabled || !planetoid.field.grids.empty() || planetoid.field.tool.sign)
        return planetoid.field.sample(x + 0.5f, y + 0.5f, planetoid.gravityCenter, planetoid.materialFrame);
    const float dx = planetoid.gravityCenter.x - (static_cast<float>(x) + 0.5f);
    const float dy = planetoid.gravityCenter.y - (static_cast<float>(y) + 0.5f);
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
    return radialSample(x, y, planetoid).potential;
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
