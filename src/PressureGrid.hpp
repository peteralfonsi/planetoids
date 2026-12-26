#pragma once

#include "ParticlePool.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace sim {

struct PressureCell {
    float p = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    std::uint16_t gas = 0;
    std::uint16_t wall = 0;   // indestructible solids (Adamantite, Grail)
    std::uint16_t matter = 0; // movable powders and liquids
};

struct PressureSample {
    float p = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
};

struct BlastCell {
    int gx = 0, gy = 0;
    float p = 0.0f;
    float vx = 0.0f;
    float vy = 0.0f;
    bool hasMatter = false;
};

// Sparse 8x8-cell coarse pressure and velocity field aligned with 64x64 world chunks.
// Empty vacuum chunks allocate zero storage and cost zero CPU.
class PressureGrid {
public:
    static constexpr int CellSize = 8;
    static constexpr int ChunkCells = 8; // 8 * 8 = 64 world cells per chunk
    static constexpr int CellsPerChunk = ChunkCells * ChunkCells;
    static constexpr int ChunkWorldSize = CellSize * ChunkCells; // 64
    static constexpr float MaxPressure = 256.0f;
    static constexpr float MaxVelocity = 24.0f;
    static constexpr int QuietReleaseTicks = 60;

    PressureGrid(int worldWidth, int worldHeight);

    void clear();
    void setTrappedSubsurface(bool enabled) { trappedSubsurface_ = enabled; }
    bool trappedSubsurface() const { return trappedSubsurface_; }
    void shiftConfinedRegion(int oldCx, int oldCy, int radius, int dgx, int dgy);
    void addPressure(int wx, int wy, float delta);
    void addVelocity(int wx, int wy, float dvx, float dvy);
    PressureSample sample(int wx, int wy) const {
        if (!anyWave_ || active_.empty() || !inWorld(wx, wy)) return {};
        const Chunk* chunk = getChunk(wx >> 6, wy >> 6);
        if (!chunk) return {};
        const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
        const auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
        return {cell.p, cell.vx, cell.vy};
    }
    void step(const ParticlePool& pool);

    std::size_t allocatedChunkCount() const { return active_.size(); }
    const std::vector<BlastCell>& blastCells() const { return blastCells_; }
    bool chunkHasBlast(int cx, int cy) const {
        if (blastCells_.empty()) return false;
        const Chunk* c = getChunk(cx, cy);
        return c && c->hasBlast;
    }
    bool coarseCellHasMatter(int gx, int gy) const {
        const PressureCell* c = cellAtCoarse(gx, gy);
        return c && c->matter > 0;
    }

    template <class F>
    void eachActiveChunk(F visit) const {
        for (std::size_t index : active_) {
            const int cx = static_cast<int>(index % static_cast<std::size_t>(chunksWide_));
            const int cy = static_cast<int>(index / static_cast<std::size_t>(chunksWide_));
            visit(cx * ChunkWorldSize, cy * ChunkWorldSize, chunks_[index]->cells);
        }
    }

private:
    struct Chunk {
        std::array<PressureCell, CellsPerChunk> cells{};
        std::array<float, CellsPerChunk> nextP{};
        std::array<float, CellsPerChunk> nextVx{};
        std::array<float, CellsPerChunk> nextVy{};
        int quietTicks = 0;
        float maxAbs = 0.0f;
        bool hasGas = false;
        bool hasBlast = false;
        bool stepped = false;
    };

    int width_;
    int height_;
    int chunksWide_;
    int chunksHigh_;
    std::vector<std::unique_ptr<Chunk>> chunks_;
    std::vector<std::size_t> active_;
    std::vector<BlastCell> blastCells_;
    bool anyWave_ = false;
    bool trappedSubsurface_ = false;
    int calmRefreshTicks_ = 0;

    bool inWorld(int wx, int wy) const {
        return static_cast<unsigned>(wx) < static_cast<unsigned>(width_) &&
               static_cast<unsigned>(wy) < static_cast<unsigned>(height_);
    }
    bool inChunks(int cx, int cy) const {
        return static_cast<unsigned>(cx) < static_cast<unsigned>(chunksWide_) &&
               static_cast<unsigned>(cy) < static_cast<unsigned>(chunksHigh_);
    }
    Chunk* getChunk(int cx, int cy) {
        if (!inChunks(cx, cy)) return nullptr;
        return chunks_[static_cast<std::size_t>(cy * chunksWide_ + cx)].get();
    }
    const Chunk* getChunk(int cx, int cy) const {
        if (!inChunks(cx, cy)) return nullptr;
        return chunks_[static_cast<std::size_t>(cy * chunksWide_ + cx)].get();
    }
    Chunk* ensureChunk(int cx, int cy);
    const PressureCell* cellAtCoarse(int gx, int gy) const;
};

} // namespace sim
