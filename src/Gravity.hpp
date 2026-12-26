#pragma once
#include "ChunkGrid.hpp"
#include <vector>
#include <string>
#include <deque>

namespace sim {
// One particle of water has mass 1. Keep field strength dimensionless.
inline constexpr int MassPerStrength = 2500;
inline constexpr int MinGrailMass = MassPerStrength / 10;
inline constexpr int MaxGrailMass = 4 * MassPerStrength;

// Interpolate the rail in integer ticks, rounding once for the entire grid.
// Duration zero is a stationary source. A finished rail stays at its endpoint.
struct Rail {
    Cell start, finish;
    int duration = 0;
    int range = 1;
    float strength = 1;
    Cell position(int tick) const;
};

struct GravityTool {
    Cell cell;
    int radius = 0;
    int sign = 0;
    float range() const { return 24 + radius * 5; }
    bool operator==(const GravityTool&) const = default;
};

struct FieldSample {
    float x = 0, y = 0; // unit direction
    float distance = 0; // distance to the dominant source
    float strength = 0;
    float potential = 0;
};

// Coordinates are relative to the center. Storage has a fixed padded
// extent so editing a radius never invalidates a particle's transform.
class GravityGrid {
public:
    static constexpr int Mid = 1088;
    std::unique_ptr<ChunkGrid> local;
    void translate(Cell position) {
        const int dx = position.x - center.x;
        const int dy = position.y - center.y;
        local->offset.x += dx;
        local->offset.y += dy;
        pressureCarryX += dx;
        pressureCarryY += dy;
        center = position;
    }
    int pressureCarryX = 0;
    int pressureCarryY = 0;
    ParticleHandle anchor = 0;
    float naturalMass = 0;
    Vec2 framePull{};
    // Valid only during the material pass, after all grids have moved.
    float exclusiveRadius = 0;
    std::vector<int> nearby;
    bool exclusive(float x,float y) const {
        return std::max(std::abs(x-center.x),std::abs(y-center.y)) < exclusiveRadius;
    }
    struct Kill { std::string name; bool wasOrbiting=false; };
    std::vector<Kill> kills;
    std::uint64_t orbitPrimary=0;
    std::string name, alternateName;
    bool renamed = false;
    int hue = 195;
    std::deque<Vec2> trail;
    int trailLength = 900;
    Vec2 impulse{}, rounding{};
    // Fast meteor bodies may take several swept cell steps per tick.
    float speedLimit = 1.f;
    // Velocity due to contact compression, separate from orbital impulse.
    Vec2 contactDrift{};
    float inner() const { return natural() ? .75f*rail.range : float(rail.range); }
    static constexpr float outerRadius(float innerRadius) { return 4*innerRadius; }
    float outer() const { return outerRadius(inner()); }
    Vec2 position() const {
        return {origin().x+.001f*remainder.x,origin().y+.001f*remainder.y};
    }
    void stop() { impulse = rounding = contactDrift = {}; velocity = remainder = {}; }
    struct PriorField { Cell offset; int range; float strength; };
    std::vector<PriorField> priorFields;
    static constexpr int BlendTicks = 24;
    int blendLeft = 0;
    float tidalScale = 1;
    Vec2 displayOffset() const {
        if (!natural() || blocked || contactGroup) return {};
        return {remainder.x*.001f,remainder.y*.001f};
    }
    bool blocked = false;
    bool gasDominated = false;
    bool isComet = false;
    bool isBlackHole = false;
    bool isWhiteHole = false;
    bool spaghettify = true;
    std::uint64_t linkedBody = 0;
    float signedStrength() const { return isWhiteHole ? -rail.strength : rail.strength; }
    float signedMass() const { return isWhiteHole ? -mass() : mass(); }
    float eventHorizonRadius() const {
        if (!isBlackHole && !isWhiteHole) return 0.0f;
        return std::clamp(inner() * 0.34f, 3.0f, 32.0f);
    }
    std::uint64_t body = 0;
    int contactStart = 0;
    std::uint64_t contactGroup = 0;
    bool multiContact = false;
    float strengthStep = 0;
    int responseLeft = 0;
    Cell correction{};
    bool unsupported = false;
    bool natural() const { return naturalMass > 0; }
    int baseRange;
    float baseStrength;
    // Custom speeds are in thousandths of a cell per tick.
    bool customVelocity = false;
    Cell velocity{}, remainder{};
    Rail rail;
    Cell center;
    explicit GravityGrid(Rail path);
    float mass() const { return natural() ? naturalMass : rail.strength * MassPerStrength; }
    // An anchored source pulls toward the middle of its pixel. Coordinates
    // used for occupancy and translation are still strictly integers.
    Vec2 origin() const {
        const float offset = anchor ? 0.5f : 0.0f;
        return {center.x + offset, center.y + offset};
    }
    ParticleHandle at(int dx, int dy) const {
        return local->at(center.x - local->offset.x + dx, center.y - local->offset.y + dy);
    }

};

struct GravityField {
    std::vector<GravityGrid> grids;
    GravityTool tool;
    int tick = 0;
    bool fallbackEnabled = true;
    FieldSample sample(float x, float y, Vec2 fallback, int frame = -1, bool includeTool = true,
                       std::uint64_t excludeGroup = 0, const GravityGrid* approach = nullptr) const;
    float potential(float x, float y, Vec2 fallback, int frame = -1, bool includeTool = true) const;
    int owner(int x, int y, int previous = -1) const;
};
}
