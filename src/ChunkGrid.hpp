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
        int gasCount;
        bool asleep;
        bool thermalQuiet;
        bool hotThermal;
        std::uint64_t id, version;
        const std::array<std::uint64_t, ChunkSize>& rows;
        const std::array<ParticleHandle, ChunkCellCount>& cells;
        const std::array<Material, ChunkCellCount>& materials;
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
                         c.occupied, int(c.active.size()), c.gasCount, c.quiet >= SleepTicks, c.thermalQuiet,
                         c.hotThermal, c.id, c.version, c.rows, c.cells, c.materials});
        }
    }
    void disturb(int x, int y);
    void markThermalDirty(int x, int y);
    void setThermalQuiet(int x, int y, bool quiet);
    void setHotThermal(int x, int y, bool hot);
    void noteActivity(int x, int y, ParticleHandle handle, int reach);
    std::uint64_t rowBits(int x, int y) const;
    void replace(int x, int y, ParticleHandle h, Material material);
    bool surrounded(int x, int y, Material material) const;
    bool uniformNeighborhood(int x, int y, Material material) const;
    bool cardinallyOccupied(int x, int y) const {
        const int i = x & 63, j = y & 63;
        if (i <= 0 || i == ChunkSize - 1 || j <= 0 || j == ChunkSize - 1) return false;
        if (!inBounds(x, y)) return false;
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        if (!c) return false;
        const std::uint64_t mid = 1ULL << i;
        const std::uint64_t horiz = 5ULL << (i - 1);
        return (c->rows[j - 1] & mid) && (c->rows[j + 1] & mid) && ((c->rows[j] & horiz) == horiz);
    }
    bool cardinallyEnclosed(int x, int y) const {
        const int i = x & 63, j = y & 63;
        if (i <= 0 || i == ChunkSize - 1 || j <= 0 || j == ChunkSize - 1) return false;
        if (!inBounds(x, y)) return false;
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        if (!c) return false;
        const std::uint64_t mid = 1ULL << i;
        const std::uint64_t horiz = 5ULL << (i - 1);
        if (!((c->rows[j - 1] & mid) && (c->rows[j + 1] & mid) && ((c->rows[j] & horiz) == horiz)))
            return false;
        const auto* m = &c->materials[j * ChunkSize + i];
        return !isGas(m[-1]) && !isGas(m[1]) && !isGas(m[-ChunkSize]) && !isGas(m[ChunkSize]);
    }

    int width() const { return width_; }
    int height() const { return height_; }

    bool inBounds(int x, int y) const {
        return static_cast<unsigned>(x) < static_cast<unsigned>(width_) &&
               static_cast<unsigned>(y) < static_cast<unsigned>(height_);
    }
    ParticleHandle at(int x, int y) const {
        if (!inBounds(x, y)) return 0;
        const Chunk* chunk = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        if (!chunk) return 0;
        return chunk->cells[static_cast<std::size_t>(((y & 63) << 6) | (x & 63))];
    }
    struct Cursor;
    struct CellSlice {
        const Material* materials = nullptr;
        const ParticleHandle* cells = nullptr;
        int center = 0;
    };
    CellSlice interiorSlice(int x, int y, int margin = 1) const {
        const int i = x & 63, j = y & 63;
        if (i < margin || i >= ChunkSize - margin || j < margin || j >= ChunkSize - margin || !inBounds(x, y))
            return {};
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        if (!c) return {};
        return {c->materials.data(), c->cells.data(), (j << 6) | i};
    }
    Material materialAt(int x, int y) const {
        if (!inBounds(x, y)) return Material{};
        const Chunk* chunk = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        if (!chunk) return Material{};
        return chunk->materials[static_cast<std::size_t>(((y & 63) << 6) | (x & 63))];
    }
    bool insert(int x, int y, ParticleHandle handle, Material material = {});
    bool erase(int x, int y, ParticleHandle expectedHandle = 0);
    bool move(int fromX, int fromY, int toX, int toY, ParticleHandle handle);
    bool swapCells(int ax, int ay, ParticleHandle a, int bx, int by, ParticleHandle b);

    bool updateSleep(int reach, bool wakeAll, bool* wokeAny = nullptr);
    bool allocated(int x, int y) const {
        return inBounds(x, y) && chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))] != nullptr;
    }
    bool chunkOccupied(int x, int y) const {
        if (!inBounds(x, y)) return false;
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        return c && c->occupied > 0;
    }
    int chunkQuiet(int x, int y) const {
        if (!inBounds(x, y)) return 0;
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        return c ? c->quiet : 0;
    }
    const std::uint64_t* chunkRows(int x, int y) const {
        if (!inBounds(x, y)) return nullptr;
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        return (c && c->occupied > 0) ? c->rows.data() : nullptr;
    }
    const ParticleHandle* chunkCells(int x, int y) const {
        if (!inBounds(x, y)) return nullptr;
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        return (c && c->occupied > 0) ? c->cells.data() : nullptr;
    }
    const Material* chunkMaterials(int x, int y) const {
        if (!inBounds(x, y)) return nullptr;
        const Chunk* c = chunks_[static_cast<std::size_t>((y >> 6) * chunksWide_ + (x >> 6))].get();
        return (c && c->occupied > 0) ? c->materials.data() : nullptr;
    }
    bool sleeping(int x, int y) const;
    std::size_t sleepingCount() const;
    std::uint64_t revision() const { return revision_; }
    std::size_t allocatedChunkCount() const { return allocated_.size(); }
    int occupiedCount() const { return totalOccupied_; }
    int gasCount() const { return totalGas_; }

private:
    inline static std::atomic_uint64_t nextId{1};
    struct Chunk {
        const std::uint64_t id = nextId++;
        std::uint64_t version = 0;
        std::array<std::uint64_t, ChunkSize> rows{};
        std::array<Material, ChunkCellCount> materials{};
        bool changed = true;
        bool thermalQuiet = false;
        bool hotThermal = true;
        bool hadGas = false;
        int quiet = 0;
        int occupied = 0;
        int gasCount = 0;
        int emptyTicks = 0;
        std::vector<ParticleHandle> active;
        bool edgeActivity = false;
        std::array<ParticleHandle, ChunkCellCount> cells{};
    };

    std::uint64_t revision_ = 0;
    static constexpr int SleepTicks = 60;
    int width_;
    int height_;
    int chunksWide_;
    int chunksHigh_;
    int wakeReach_ = 27;
    int totalOccupied_ = 0;
    int totalGas_ = 0;
    std::vector<std::unique_ptr<Chunk>> chunks_;
    std::vector<std::size_t> allocated_;

    std::size_t chunkIndex(int x, int y) const;
    int cellIndex(int x, int y) const;
    Chunk* getChunk(int x, int y);
    const Chunk* getChunk(int x, int y) const;
    Chunk* ensureChunk(int x, int y);
};

struct ChunkGrid::Cursor {
    const ChunkGrid::Chunk* chunk = nullptr;
    int cx = -1, cy = -1;
    ParticleHandle at(const ChunkGrid& g, int x, int y) {
        if (!g.inBounds(x, y)) return 0;
        const int ncx = x >> 6, ncy = y >> 6;
        if (ncx != cx || ncy != cy) {
            cx = ncx; cy = ncy;
            chunk = g.chunks_[static_cast<std::size_t>(ncy * g.chunksWide_ + ncx)].get();
        }
        if (!chunk) return 0;
        const int lx = x & 63, ly = y & 63;
        return (chunk->rows[ly] & (1ULL << lx))
            ? chunk->cells[static_cast<std::size_t>((ly << 6) | lx)] : 0;
    }
};

} // namespace sim
