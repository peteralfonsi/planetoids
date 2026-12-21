#pragma once
#include "Gravity.hpp"
#include "ParticlePool.hpp"

namespace sim {
// Universal queries resolve a single physical cell in one of the layers.
// The coarse index contains grid IDs, never a second copy of occupancy.
class WorldGrid {
    GravityField& field_;
    int columns_;
    std::vector<std::vector<int>> buckets_;
    std::vector<Cell> indexed_;
    std::vector<Cell> previous_;
    GravityTool previousTool_;
    void wakeInteractions(int reach);
    std::uint64_t revision_ = 0;
    std::uint64_t matterRevision_ = 0;
    static constexpr int Tile = 8;
    static constexpr int TilesPerChunk = 64 / Tile;
    struct Change { std::uint64_t material = 0, vacancy = 0; };
    std::vector<Change> changes_;
    std::uint64_t fieldRevision_ = 1;
    int liquidWakeReach_ = 27;
public:
    ChunkGrid free;
    WorldGrid(int w, int h, GravityField& field)
        : field_(field), columns_((w+63)/64), buckets_(columns_*((h+63)/64)),
          changes_(columns_*TilesPerChunk*((h+Tile-1)/Tile)), free(w,h) {}
    WorldGrid(const WorldGrid&) = delete;
    int width() const { return free.width(); }
    int height() const { return free.height(); }
    bool inBounds(int x, int y) const { return free.inBounds(x,y); }
    std::uint64_t revision() const { return revision_; }
    std::uint64_t matterRevision() const { return matterRevision_; }
    ChunkGrid& layer(int owner) { return owner < 0 ? free : *field_.grids[owner].local; }
    void reindex();
    void invalidateSearches() { fieldRevision_ = ++revision_; }
    bool unchanged(int x,int y,int reach,std::uint64_t since,bool vacancyOnly=false) const;
    bool tilesUnchanged(int x,int y,int reach,std::uint64_t since,bool vacancyOnly=false) const {
        const int right = std::min(width()-1,x+reach)>>3;
        const int bottom = std::min(height()-1,y+reach)>>3;
        const int stride = columns_*TilesPerChunk;
        for (int j=std::max(0,y-reach)>>3;j<=bottom;++j)
            for (int i=std::max(0,x-reach)>>3;i<=right;++i) {
                const auto& c = changes_[j*stride+i];
                if ((vacancyOnly ? c.vacancy : c.material)>since) return false;
            }
        return true;
    }
    bool tileUnchanged(int x,int y,std::uint64_t since) const {
        return changes_[(y >> 3) * (columns_ * TilesPerChunk) + (x >> 3)].material <= since;
    }
    void translated(int id);
    void wakeField(Cell center,float radius);
    const ChunkGrid* singleLayer(int x, int y, int reach, int owner) const {
        if (owner >= 0 && field_.grids.size() == 1 && free.occupiedCount() == 0)
            return field_.grids[owner].local.get();
        if (owner < 0 && field_.grids.empty()) return &free;
        const int x0 = std::max(0, x - reach) >> 6;
        const int x1 = std::min(width() - 1, x + reach) >> 6;
        const int y0 = std::max(0, y - reach) >> 6;
        const int y1 = std::min(height() - 1, y + reach) >> 6;
        if (owner < 0) {
            for (int by = y0; by <= y1; ++by) {
                const int row = by * columns_;
                for (int bx = x0; bx <= x1; ++bx)
                    if (!buckets_[row + bx].empty()) return nullptr;
            }
            return &free;
        }
        const bool hasFree = free.occupiedCount() != 0;
        for (int by = y0; by <= y1; ++by) {
            const int row = by * columns_;
            for (int bx = x0; bx <= x1; ++bx) {
                if (hasFree && free.chunkOccupied(bx << 6, by << 6)) return nullptr;
                const auto& b = buckets_[row + bx];
                if (b.size() != 1 || b[0] != owner) return nullptr;
            }
        }
        return field_.grids[owner].local.get();
    }
    bool bucketEmpty(int x, int y) const {
        if (!inBounds(x, y)) return false;
        if (free.occupiedCount() && free.chunkOccupied(x, y)) return false;
        if (!field_.grids.empty() && !buckets_[(y >> 6) * columns_ + (x >> 6)].empty()) return false;
        return true;
    }
    ParticleHandle at(int x, int y) const {
        if (!inBounds(x,y)) return 0;
        if (free.occupiedCount()) {
            if (auto h = free.at(x,y)) return h;
        }
        if (!field_.grids.empty()) {
            for (int id : buckets_[(y >> 6) * columns_ + (x >> 6)]) {
                const auto& g = field_.grids[id];
                if (auto h = g.at(x - g.center.x, y - g.center.y)) return h;
            }
        }
        return 0;
    }
    bool insert(Particle& p, ParticleHandle h, int owner);
    void remove(Particle& p, ParticleHandle h);
    bool move(Particle& p, ParticleHandle h, int x, int y);
    bool moveGas(Particle& p, ParticleHandle h, int x, int y);
    void exchange(Particle& a, ParticleHandle ah, Particle& b, ParticleHandle bh);
    void exchangeGas(Particle& a, ParticleHandle ah, Particle& b, ParticleHandle bh);
    void transfer(Particle& p, ParticleHandle h, int owner);
    std::size_t allocatedChunkCount() const;
    std::size_t sleepingCount() const;
    int gasCount() const;
    void markThermalDirty(int wx, int wy, int owner);
    bool sleeping(int x, int y) const;
    bool updateSleep(int reach, bool all, bool* wokeAny = nullptr);
    void disturb(int x, int y, int except,bool vacancy=true,bool material=true);
    void noteActivity(int x, int y, int owner, ParticleHandle handle, Material material);
};
}
