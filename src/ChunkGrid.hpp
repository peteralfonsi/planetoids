#pragma once

#include "Types.hpp"

#include <array>
#include <atomic>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

namespace sim {

class ChunkGrid {
public:
    static constexpr int ChunkSize = 64;
    static constexpr int ChunkCellCount = ChunkSize * ChunkSize;

    static constexpr int ReleaseTicks = 300;

    ChunkGrid(int width, int height);
    Cell offset{};
    struct Region {
        int x, y;
        int count;
        int activeCount;
        bool asleep;
        std::uint64_t id, version;
        const std::array<std::uint64_t, ChunkSize>& rows;
        const std::vector<ParticleHandle>& cells;
        template<class F> void each(F visit) const {
            for (int j = 0; j < ChunkSize; ++j)
                for (auto bits = rows[j]; bits; bits &= bits - 1) {
                    const int i = std::countr_zero(bits);
                    visit(x + i, y + j, cells[j * ChunkSize + i]);
                }
        }
    };
    template<class F> void regions(F visit) const {
        for (auto index : allocated_) {
            const auto& c = *chunks_[index];
            visit(Region{int(index % chunksWide_) * ChunkSize, int(index / chunksWide_) * ChunkSize,
                         c.occupied, int(c.active.size()), c.quiet >= SleepTicks, c.id, c.version, c.rows, c.cells});
        }
    }
    void disturb(int x, int y);
    void noteActivity(int x, int y, ParticleHandle handle, int reach);
    std::uint64_t rowBits(int x, int y) const;
    void replace(int x, int y, ParticleHandle h, Material material);
    bool surrounded(int x, int y, Material material) const;

    int width() const { return width_; }
    int height() const { return height_; }

    bool inBounds(int x, int y) const;
    ParticleHandle at(int x, int y) const;
    bool insert(int x, int y, ParticleHandle handle, Material material = {});
    bool erase(int x, int y, ParticleHandle expectedHandle = 0);
    bool move(int fromX, int fromY, int toX, int toY, ParticleHandle handle);
    bool swapCells(int ax, int ay, ParticleHandle a, int bx, int by, ParticleHandle b);

    bool updateSleep(int reach, bool wakeAll);
    bool allocated(int x, int y) const;
    bool sleeping(int x, int y) const;
    std::size_t sleepingCount() const;
    std::uint64_t revision() const { return revision_; }
    std::size_t allocatedChunkCount() const;

private:
    inline static std::atomic_uint64_t nextId{1};
    struct Chunk {
        const std::uint64_t id = nextId++;
        std::uint64_t version = 0;
        std::array<std::uint64_t, ChunkSize> rows{};
        std::array<Material, ChunkCellCount> materials{};
        bool changed = true;
        int quiet = 0;
        int occupied = 0;
        int emptyTicks = 0;
        std::vector<ParticleHandle> active;
        bool edgeActivity = false;
        std::vector<ParticleHandle> cells;
        Chunk() : cells(ChunkCellCount, 0) {}
    };

    std::uint64_t revision_ = 0;
    static constexpr int SleepTicks = 90;
    int width_;
    int height_;
    int chunksWide_;
    int chunksHigh_;
    int wakeReach_ = 27;
    std::vector<std::unique_ptr<Chunk>> chunks_;
    std::vector<std::size_t> allocated_;

    std::size_t chunkIndex(int x, int y) const;
    int cellIndex(int x, int y) const;
    Chunk* getChunk(int x, int y);
    const Chunk* getChunk(int x, int y) const;
    Chunk* ensureChunk(int x, int y);
};

} // namespace sim
