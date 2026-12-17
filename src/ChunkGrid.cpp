#include "ChunkGrid.hpp"

#include <algorithm>
#include <stdexcept>

namespace sim {

ChunkGrid::ChunkGrid(int width, int height)
    : width_(width),
      height_(height),
      chunksWide_((width + ChunkSize - 1) / ChunkSize),
      chunksHigh_((height + ChunkSize - 1) / ChunkSize),
      chunks_(static_cast<std::size_t>(chunksWide_ * chunksHigh_)) {
    if (width <= 0 || height <= 0) throw std::invalid_argument("ChunkGrid dimensions must be positive");
}

std::size_t ChunkGrid::chunkIndex(int x, int y) const {
    const int chunkX = x / ChunkSize;
    const int chunkY = y / ChunkSize;
    return static_cast<std::size_t>(chunkY * chunksWide_ + chunkX);
}

int ChunkGrid::cellIndex(int x, int y) const {
    const int localX = x % ChunkSize;
    const int localY = y % ChunkSize;
    return localY * ChunkSize + localX;
}

ChunkGrid::Chunk* ChunkGrid::getChunk(int x, int y) {
    if (!inBounds(x, y)) return nullptr;
    return chunks_[chunkIndex(x, y)].get();
}

const ChunkGrid::Chunk* ChunkGrid::getChunk(int x, int y) const {
    if (!inBounds(x, y)) return nullptr;
    return chunks_[chunkIndex(x, y)].get();
}

ChunkGrid::Chunk* ChunkGrid::ensureChunk(int x, int y) {
    if (!inBounds(x, y)) return nullptr;
    const auto index = chunkIndex(x, y);
    auto& chunk = chunks_[index];
    if (!chunk) {
        chunk = std::make_unique<Chunk>();
        allocated_.push_back(index);
    }
    return chunk.get();
}

// A positive result proves that all eight neighbors are occupied by
// the same density in this layer (including mixed rock seams). At chunk edges use the normal lookup.
bool ChunkGrid::surrounded(int x, int y, Material material) const {
    const int i = x & 63, j = y & 63;
    if (i <= 0 || i == ChunkSize - 1 || j <= 0 || j == ChunkSize - 1) return false;
    const auto* c = getChunk(x, y);
    if (!c) return false;
    const std::uint64_t mask = 7ULL << (i - 1);
    if ((c->rows[j - 1] & mask) != mask || (c->rows[j] & mask) != mask || (c->rows[j + 1] & mask) != mask)
        return false;
    auto compatible = [material](Material m) {
        return m == material || (m != Material{} && !isSolid(m) &&
               properties(m).density == properties(material).density);
    };
    for (int row = j - 1; row <= j + 1; ++row) {
        const auto* m = &c->materials[row * ChunkSize + i];
        if (!compatible(m[-1]) || !compatible(m[0]) || !compatible(m[1])) return false;
    }
    return true;
}

// A positive result proves that all eight neighbors in this layer are either
// empty or the exact same material, so density sorting cannot find any swap.
bool ChunkGrid::uniformNeighborhood(int x, int y, Material material) const {
    const int i = x & 63, j = y & 63;
    if (i <= 0 || i == ChunkSize - 1 || j <= 0 || j == ChunkSize - 1) return false;
    const auto* c = getChunk(x, y);
    if (!c) return false;
    for (int row = j - 1; row <= j + 1; ++row) {
        const auto* m = &c->materials[row * ChunkSize + i];
        if ((m[-1] != Material{} && m[-1] != material) ||
            (m[0] != Material{} && m[0] != material) ||
            (m[1] != Material{} && m[1] != material)) return false;
    }
    return true;
}

bool ChunkGrid::insert(int x, int y, ParticleHandle handle, Material material) {
    if (handle == 0 || !inBounds(x, y) || at(x, y) != 0) return false;
    Chunk* chunk = ensureChunk(x, y);
    chunk->changed = true;
    chunk->edgeActivity |= x%ChunkSize<wakeReach_ || y%ChunkSize<wakeReach_ ||
                           x%ChunkSize>=ChunkSize-wakeReach_ || y%ChunkSize>=ChunkSize-wakeReach_;
    ++revision_;
    chunk->version = revision_;
    chunk->rows[y % ChunkSize] |= 1ULL << (x % ChunkSize);
    chunk->materials[cellIndex(x,y)] = material;
    ++chunk->occupied;
    ++totalOccupied_;
    chunk->emptyTicks = 0;
    chunk->cells[static_cast<std::size_t>(cellIndex(x, y))] = handle;
    return true;
}

bool ChunkGrid::erase(int x, int y, ParticleHandle expectedHandle) {
    if (!inBounds(x, y)) return false;
    Chunk* chunk = getChunk(x, y);
    if (!chunk) return false;

    ParticleHandle& cell = chunk->cells[static_cast<std::size_t>(cellIndex(x, y))];
    if (cell == 0 || (expectedHandle != 0 && cell != expectedHandle)) return false;
    chunk->changed = true;
    chunk->edgeActivity |= x%ChunkSize<wakeReach_ || y%ChunkSize<wakeReach_ ||
                           x%ChunkSize>=ChunkSize-wakeReach_ || y%ChunkSize>=ChunkSize-wakeReach_;
    ++revision_;
    chunk->version = revision_;
    chunk->rows[y % ChunkSize] &= ~(1ULL << (x % ChunkSize));
    chunk->materials[cellIndex(x,y)] = {};
    --chunk->occupied;
    --totalOccupied_;
    cell = 0;
    return true;
}

bool ChunkGrid::move(int fromX, int fromY, int toX, int toY, ParticleHandle handle) {
    if (!handle || (fromX == toX && fromY == toY)) return false;
    if (!inBounds(fromX, fromY) || !inBounds(toX, toY)) return false;
    if (at(fromX, fromY) != handle || at(toX, toY) != 0) return false;

    Chunk* destinationChunk = ensureChunk(toX, toY);
    destinationChunk->cells[static_cast<std::size_t>(cellIndex(toX, toY))] = handle;

    Chunk* sourceChunk = getChunk(fromX, fromY);
    if (sourceChunk != destinationChunk) {
        --sourceChunk->occupied;
        ++destinationChunk->occupied;
        destinationChunk->emptyTicks = 0;
    }
    destinationChunk->materials[cellIndex(toX,toY)] = sourceChunk->materials[cellIndex(fromX,fromY)];
    sourceChunk->materials[cellIndex(fromX,fromY)] = {};
    sourceChunk->changed = destinationChunk->changed = true;
    auto touchesEdge=[&](int x,int y) {
        return x%ChunkSize<wakeReach_ || y%ChunkSize<wakeReach_ ||
               x%ChunkSize>=ChunkSize-wakeReach_ || y%ChunkSize>=ChunkSize-wakeReach_;
    };
    sourceChunk->edgeActivity |= touchesEdge(fromX,fromY);
    destinationChunk->edgeActivity |= touchesEdge(toX,toY);
    ++revision_;
    sourceChunk->version = destinationChunk->version = revision_;
    sourceChunk->rows[fromY % ChunkSize] &= ~(1ULL << (fromX % ChunkSize));
    destinationChunk->rows[toY % ChunkSize] |= 1ULL << (toX % ChunkSize);
    sourceChunk->cells[static_cast<std::size_t>(cellIndex(fromX, fromY))] = 0;
    return true;
}

bool ChunkGrid::swapCells(int ax, int ay, ParticleHandle a, int bx, int by, ParticleHandle b) {
    if ((ax == bx && ay == by) || a == 0 || b == 0) return false;
    if (!inBounds(ax, ay) || !inBounds(bx, by)) return false;

    Chunk* chunkA = getChunk(ax, ay);
    Chunk* chunkB = getChunk(bx, by);
    if (!chunkA || !chunkB) return false;

    ParticleHandle& cellA = chunkA->cells[static_cast<std::size_t>(cellIndex(ax, ay))];
    ParticleHandle& cellB = chunkB->cells[static_cast<std::size_t>(cellIndex(bx, by))];
    if (cellA != a || cellB != b) return false;

    chunkA->changed = chunkB->changed = true;
    auto touchesEdge=[&](int x,int y) {
        return x%ChunkSize<wakeReach_ || y%ChunkSize<wakeReach_ ||
               x%ChunkSize>=ChunkSize-wakeReach_ || y%ChunkSize>=ChunkSize-wakeReach_;
    };
    chunkA->edgeActivity |= touchesEdge(ax,ay);
    chunkB->edgeActivity |= touchesEdge(bx,by);
    ++revision_;
    chunkA->version = chunkB->version = revision_;
    std::swap(chunkA->materials[cellIndex(ax,ay)],chunkB->materials[cellIndex(bx,by)]);
    std::swap(cellA, cellB);
    return true;
}

void ChunkGrid::replace(int x, int y, ParticleHandle h, Material material) {
    auto* c = getChunk(x,y);
    if (!c || !at(x,y) || !h) throw std::logic_error("Invalid occupied-cell replacement");
    c->materials[cellIndex(x,y)] = material;
    c->cells[cellIndex(x,y)] = h;
    c->version = ++revision_;
    c->changed = true;
    c->edgeActivity |= x%ChunkSize<wakeReach_ || y%ChunkSize<wakeReach_ ||
                       x%ChunkSize>=ChunkSize-wakeReach_ || y%ChunkSize>=ChunkSize-wakeReach_;
}

void ChunkGrid::disturb(int x, int y) {
    if (auto* c = getChunk(x,y)) c->changed = true;
}

void ChunkGrid::noteActivity(int x, int y, ParticleHandle handle, int reach) {
    auto* c = getChunk(x,y);
    if (!c || !handle) return;
    c->changed = true;
    if (c->active.size() < 10 && std::find(c->active.begin(),c->active.end(),handle)==c->active.end())
        c->active.push_back(handle);
    const int lx=x%ChunkSize, ly=y%ChunkSize;
    c->edgeActivity |= lx<reach || ly<reach || lx>=ChunkSize-reach || ly>=ChunkSize-reach;
}

// Return 64 occupancy bits starting at an arbitrary (possibly negative)
// x coordinate. A translated row overlaps at most two source words.
std::uint64_t ChunkGrid::rowBits(int x, int y) const {
    const int shift = int(unsigned(x) % ChunkSize);
    const int base = x - shift;
    const auto* a = getChunk(base,y);
    auto result = a ? a->rows[y % ChunkSize] >> shift : 0;
    if (shift) {
        const auto* b = getChunk(base + ChunkSize,y);
        if (b) result |= b->rows[y % ChunkSize] << (ChunkSize - shift);
    }
    return result;
}


bool ChunkGrid::sleeping(int x, int y) const {
    const auto* chunk = getChunk(x, y);
    return chunk && chunk->quiet >= SleepTicks;
}

std::size_t ChunkGrid::sleepingCount() const {
    return std::count_if(allocated_.begin(), allocated_.end(), [&](auto index) {
        return chunks_[index]->quiet >= SleepTicks;
    });
}

// Read all change flags before clearing any. A move on either side of a
// boundary can open a passage for a search starting in the other chunk.
bool ChunkGrid::updateSleep(int reach, bool wakeAll) {
    wakeReach_=std::clamp(reach,0,ChunkSize);
    const int halo = (reach + ChunkSize - 1) / ChunkSize;
    bool rebuild = false;
    for (auto index : allocated_) {
        const int x = index % chunksWide_;
        const int y = index / chunksWide_;
        auto* c = chunks_[index].get();
        bool wake = wakeAll || c->changed;
        for (int j = y - halo; !wake && j <= y + halo; ++j) {
            for (int i = x - halo; i <= x + halo; ++i) {
                const auto* neighbor = getChunk(i * ChunkSize, j * ChunkSize);
                if (neighbor && neighbor->changed &&
                    (neighbor->active.size()>=10 || neighbor->edgeActivity)) {
                    wake = true;
                    break;
                }
            }
        }
        const bool asleep = c->quiet >= SleepTicks;
        c->quiet = wake ? 0 : std::min(c->quiet + 1, SleepTicks);
        rebuild |= asleep != (c->quiet >= SleepTicks);
    }
    // Retire only after neighbors have seen all changes. An empty chunk
    // can be near continuous motion, so age it independently of sleep.
    std::erase_if(allocated_, [&](auto index) {
        auto& chunk = chunks_[index];
        chunk->changed = false;
        chunk->active.clear();
        chunk->edgeActivity = false;
        if (chunk->occupied || ++chunk->emptyTicks < ReleaseTicks) return false;
        chunk.reset();
        return true;
    });
    return rebuild;
}


} // namespace sim
