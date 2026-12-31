#pragma once

#include "Types.hpp"

#include <cstddef>
#include <cstdint>
#include <random>
#include <vector>

namespace sim {

struct Particle {
    // The frame belongs to a stable heap-allocated grid. Free particles
    // use the identity transform. Rebind before retiring a frame.
    const Cell* frame = nullptr;
    Cell local;
    int owner = -1;
    // Material lineage survives drift, grid transfers and density swaps.
    std::uint64_t body = 0;
    std::uint64_t failedSurface = 0, failedSort = 0;
    float carryX = 0, carryY = 0;
    int x() const { return local.x + (frame ? frame->x : 0); }
    int y() const { return local.y + (frame ? frame->y : 0); }
    void place(int wx, int wy, int layer, const Cell* origin) {
        owner = layer;
        frame = origin;
        local = {wx - (origin ? origin->x : 0), wy - (origin ? origin->y : 0)};
    }
    Material material = Material::Sand;
    // Conserved amount of matter carried by this pixel. Density remains a
    // material property used for buoyancy, independently of phase changes.
    float mass = 1.f;
    std::uint8_t blockedTicks = 0;
    bool vacancyOnly = false;
    bool displacedPowder = false;
    bool compressed = false;
    bool membraneShell = false;
    std::uint32_t solidGroup = 0;
    std::uint32_t membraneId = 0;
    std::uint32_t lifeId = 0;
    std::uint8_t lifeSpecies = 0;
    std::uint64_t lastPowderSwap = 0;
    std::uint64_t nextWaterSink = 0;

    // Persistent per-particle state. Some fields are placeholders for later
    // systems (thermal behavior, timers, custom material state, etc.).
    // Ballistic velocity while outside moving grids, in cells per tick.
    float vx = 0.0f;
    float vy = 0.0f;

    // Fractional cell displacement accumulated from the local gravity vector.
    // Keeping the remainder avoids quantizing every frame to one of 8 directions.
    float motionX = 0.0f;
    float motionY = 0.0f;
    // Quantized state of the bounded free-space wander offset.
    std::int8_t wanderCellX = 0;
    std::int8_t wanderCellY = 0;

    Material phaseOrigin = {};
    std::uint32_t coolingTicks=0;
    // Generic remaining uses; -1 means this material does not use a countdown.
    std::int32_t countdown = -1;
    // Pending delayed/countdown reaction rule ID (-1 = none).
    std::int16_t pendingReaction = -1;
    float temperature = AmbientTemperature;
    // Electrical Spark overlay state (0.36.0): strength > 0 carries active directional current;
    // sparkCooldown > 0 is the brief refractory window preventing backward bounce.
    float sparkStrength = 0.0f;
    std::uint8_t sparkCooldown = 0;
    std::uint32_t lifetime = 0;
    std::uint32_t visualSeed = 0;
    std::int32_t aux0 = 0;
    std::int32_t aux1 = 0;

    std::uint32_t generation = 1;
    bool alive = false;
};

inline double heatCapacity(const Particle& p) {
    return double(p.mass)*thermalProperties(p.material).specificHeat;
}

inline bool isFreeGas(const Particle& p) {
    return isGas(p.material) && !p.compressed && p.membraneId == 0;
}

inline bool isLiquidLike(const Particle& p) {
    return isLiquid(p.material) || (isGas(p.material) && p.compressed);
}

class ParticlePool {
public:
    ParticleHandle create(Material material, int x, int y, std::uint32_t visualSeed);
    bool destroy(ParticleHandle handle);

    Particle* get(ParticleHandle handle) {
        if (handle == 0) return nullptr;
        const std::uint32_t slotIndex = handleSlot(handle);
        if (slotIndex >= slots_.size()) return nullptr;
        Particle& particle = slots_[slotIndex];
        if (!particle.alive || particle.generation != handleGeneration(handle)) return nullptr;
        return &particle;
    }
    const Particle* get(ParticleHandle handle) const {
        if (handle == 0) return nullptr;
        const std::uint32_t slotIndex = handleSlot(handle);
        if (slotIndex >= slots_.size()) return nullptr;
        const Particle& particle = slots_[slotIndex];
        if (!particle.alive || particle.generation != handleGeneration(handle)) return nullptr;
        return &particle;
    }

    std::vector<ParticleHandle>& activeHandles() { return activeHandles_; }
    const std::vector<ParticleHandle>& activeHandles() const { return activeHandles_; }
    std::vector<Particle>& slots() { return slots_; }
    const std::vector<Particle>& slots() const { return slots_; }

    std::size_t liveCount() const { return liveCount_; }
    std::size_t slotCount() const { return slots_.size(); }
    void compactActiveList();

private:
    std::vector<Particle> slots_;
    std::vector<std::uint32_t> freeSlots_;
    std::vector<ParticleHandle> activeHandles_;
    std::size_t liveCount_ = 0;
};

} // namespace sim
