#include "ParticlePool.hpp"

#include <limits>
#include <stdexcept>

namespace sim {

ParticleHandle ParticlePool::create(Material material, int x, int y, std::uint32_t visualSeed) {
    std::uint32_t slotIndex = 0;

    if (!freeSlots_.empty()) {
        slotIndex = freeSlots_.back();
        freeSlots_.pop_back();
    } else {
        if (slots_.size() >= static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max() - 1U)) {
            throw std::runtime_error("Particle handle space exhausted");
        }
        slotIndex = static_cast<std::uint32_t>(slots_.size());
        slots_.emplace_back();
    }

    Particle& particle = slots_[slotIndex];
    particle.body = 0;
    particle.failedSurface = particle.failedSort = 0;
    particle.place(x, y, -1, nullptr);
    particle.carryX = particle.carryY = 0;
    particle.material = material;
    particle.mass = properties(material).density;
    particle.blockedTicks = 0;
    particle.displacedPowder = false;
    particle.lastPowderSwap = 0;
    particle.nextWaterSink = 0;
    particle.vx = 0.0f;
    particle.vy = 0.0f;
    particle.motionX = 0.0f;
    particle.motionY = 0.0f;
    particle.wanderCellX = particle.wanderCellY = 0;
    particle.phaseOrigin = {};
    particle.coolingTicks = 0;
    particle.countdown = -1;
    particle.temperature = thermalProperties(material).dispenseTemperature;
    particle.lifetime = 0;
    particle.visualSeed = visualSeed;
    particle.aux0 = 0;
    particle.aux1 = 0;
    particle.alive = true;
    if (particle.generation == 0) particle.generation = 1;

    const ParticleHandle handle = makeHandle(slotIndex, particle.generation);
    activeHandles_.push_back(handle);
    ++liveCount_;
    return handle;
}

bool ParticlePool::destroy(ParticleHandle handle) {
    Particle* particle = get(handle);
    if (!particle) return false;

    const std::uint32_t slotIndex = handleSlot(handle);
    particle->alive = false;
    ++particle->generation;
    if (particle->generation == 0) ++particle->generation;
    freeSlots_.push_back(slotIndex);
    --liveCount_;
    return true;
}

Particle* ParticlePool::get(ParticleHandle handle) {
    if (handle == 0) return nullptr;
    const std::uint32_t slotIndex = handleSlot(handle);
    if (slotIndex >= slots_.size()) return nullptr;

    Particle& particle = slots_[slotIndex];
    if (!particle.alive || particle.generation != handleGeneration(handle)) return nullptr;
    return &particle;
}

const Particle* ParticlePool::get(ParticleHandle handle) const {
    if (handle == 0) return nullptr;
    const std::uint32_t slotIndex = handleSlot(handle);
    if (slotIndex >= slots_.size()) return nullptr;

    const Particle& particle = slots_[slotIndex];
    if (!particle.alive || particle.generation != handleGeneration(handle)) return nullptr;
    return &particle;
}

void ParticlePool::compactActiveList() {
    std::size_t writeIndex = 0;
    for (ParticleHandle handle : activeHandles_) {
        if (get(handle)) activeHandles_[writeIndex++] = handle;
    }
    activeHandles_.resize(writeIndex);
}

} // namespace sim
