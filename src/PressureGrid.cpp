#include "PressureGrid.hpp"

#include <cmath>

namespace sim {

PressureGrid::PressureGrid(int worldWidth, int worldHeight)
    : width_(worldWidth),
      height_(worldHeight),
      chunksWide_((worldWidth + ChunkWorldSize - 1) / ChunkWorldSize),
      chunksHigh_((worldHeight + ChunkWorldSize - 1) / ChunkWorldSize),
      chunks_(static_cast<std::size_t>(chunksWide_ * chunksHigh_)) {}

void PressureGrid::clear() {
    for (std::size_t idx : active_) chunks_[idx].reset();
    active_.clear();
    blastCells_.clear();
}

PressureGrid::Chunk* PressureGrid::ensureChunk(int cx, int cy) {
    if (!inChunks(cx, cy)) return nullptr;
    const std::size_t idx = static_cast<std::size_t>(cy * chunksWide_ + cx);
    auto& ptr = chunks_[idx];
    if (!ptr) {
        ptr = std::make_unique<Chunk>();
        active_.push_back(idx);
    }
    return ptr.get();
}

const PressureCell* PressureGrid::cellAtCoarse(int gx, int gy) const {
    if (gx < 0 || gy < 0) return nullptr;
    const int cx = gx >> 3, cy = gy >> 3;
    const Chunk* chunk = getChunk(cx, cy);
    if (!chunk) return nullptr;
    return &chunk->cells[static_cast<std::size_t>(((gy & 7) << 3) | (gx & 7))];
}

void PressureGrid::addPressure(int wx, int wy, float delta) {
    if (!inWorld(wx, wy) || !std::isfinite(delta) || delta == 0.0f) return;
    Chunk* chunk = ensureChunk(wx >> 6, wy >> 6);
    if (!chunk) return;
    const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
    auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
    cell.p = std::clamp(cell.p + delta, -MaxPressure, MaxPressure);
    chunk->quietTicks = 0;
}

void PressureGrid::addVelocity(int wx, int wy, float dvx, float dvy) {
    if (!inWorld(wx, wy) || !std::isfinite(dvx) || !std::isfinite(dvy)) return;
    Chunk* chunk = ensureChunk(wx >> 6, wy >> 6);
    if (!chunk) return;
    const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
    auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
    cell.vx = std::clamp(cell.vx + dvx, -MaxVelocity, MaxVelocity);
    cell.vy = std::clamp(cell.vy + dvy, -MaxVelocity, MaxVelocity);
    chunk->quietTicks = 0;
}

PressureSample PressureGrid::sample(int wx, int wy) const {
    if (!inWorld(wx, wy)) return {};
    const Chunk* chunk = getChunk(wx >> 6, wy >> 6);
    if (!chunk) return {};
    const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
    const auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
    return {cell.p, cell.vx, cell.vy};
}

void PressureGrid::step(const ParticlePool& pool) {
    blastCells_.clear();
    // 1. Reset occupancy counters on active chunks.
    for (std::size_t idx : active_) {
        auto& chunk = *chunks_[idx];
        chunk.hasGas = false;
        for (auto& c : chunk.cells) { c.gas = 0; c.wall = 0; c.matter = 0; }
    }

    // 2. Populate gas counts and allocate chunks wherever gas exists.
    const auto& slots = pool.slots();
    for (const auto& p : slots) {
        if (!p.alive || !isGas(p.material)) continue;
        const int wx = p.x(), wy = p.y();
        if (!inWorld(wx, wy)) continue;
        const int cx = wx >> 6, cy = wy >> 6;
        Chunk* chunk = ensureChunk(cx, cy);
        if (!chunk) continue;
        const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
        ++chunk->cells[static_cast<std::size_t>((ly << 3) | lx)].gas;
        chunk->hasGas = true;
    }

    if (active_.empty()) return;

    // 3. Ensure a 1-chunk halo around any chunk with active pressure/velocity
    //    so waves can cross chunk boundaries and vent cleanly into vacuum.
    const std::size_t initialActive = active_.size();
    for (std::size_t i = 0; i < initialActive; ++i) {
        const std::size_t idx = active_[i];
        const auto& chunk = *chunks_[idx];
        bool needsHalo = chunk.hasGas;
        if (!needsHalo) {
            for (const auto& c : chunk.cells) {
                if (std::abs(c.p) > 0.08f || std::abs(c.vx) > 0.08f || std::abs(c.vy) > 0.08f) {
                    needsHalo = true;
                    break;
                }
            }
        }
        if (!needsHalo) continue;
        const int cx = static_cast<int>(idx % static_cast<std::size_t>(chunksWide_));
        const int cy = static_cast<int>(idx / static_cast<std::size_t>(chunksWide_));
        ensureChunk(cx - 1, cy);
        ensureChunk(cx + 1, cy);
        ensureChunk(cx, cy - 1);
        ensureChunk(cx, cy + 1);
    }

    // 4. Populate indestructible wall and movable matter counts on allocated pressure chunks.
    for (const auto& p : slots) {
        if (!p.alive || isGas(p.material)) continue;
        const int wx = p.x(), wy = p.y();
        if (!inWorld(wx, wy)) continue;
        Chunk* chunk = getChunk(wx >> 6, wy >> 6);
        if (!chunk) continue;
        const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
        auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
        if (isSolid(p.material)) ++cell.wall;
        else ++cell.matter;
    }

    // 5. Wave & velocity stencil with solid-wall reflection and open-vacuum venting.
    //    Indestructible solids (Adamantite/Grail) block and reflect waves; ordinary
    //    powders/liquids attenuate waves without zeroing them so subsurface blasts
    //    and +PRESS tools build real outward gradients.
    constexpr int WallSolidThreshold = 40;
    for (std::size_t idx : active_) {
        const int cx = static_cast<int>(idx % static_cast<std::size_t>(chunksWide_));
        const int cy = static_cast<int>(idx / static_cast<std::size_t>(chunksWide_));
        auto& chunk = *chunks_[idx];
        for (int ly = 0; ly < ChunkCells; ++ly) {
            const int gy = (cy << 3) + ly;
            for (int lx = 0; lx < ChunkCells; ++lx) {
                const int gx = (cx << 3) + lx;
                const std::size_t ci = static_cast<std::size_t>((ly << 3) | lx);
                const auto& cell = chunk.cells[ci];
                if (cell.wall >= WallSolidThreshold) {
                    chunk.nextP[ci] = 0.0f;
                    chunk.nextVx[ci] = 0.0f;
                    chunk.nextVy[ci] = 0.0f;
                    continue;
                }
                const float open = 1.0f - static_cast<float>(cell.wall) / static_cast<float>(WallSolidThreshold);
                auto readNeighbor = [&](int nx, int ny, float& np, float& nvx, float& nvy) {
                    const PressureCell* n = cellAtCoarse(nx, ny);
                    if (!n) {
                        // Unallocated vacuum: open zero-pressure boundary.
                        np = 0.0f; nvx = 0.0f; nvy = 0.0f;
                    } else if (n->wall >= WallSolidThreshold) {
                        // Indestructible solid wall: reflect pressure, zero normal velocity.
                        np = cell.p; nvx = 0.0f; nvy = 0.0f;
                    } else {
                        np = n->p; nvx = n->vx; nvy = n->vy;
                    }
                };
                float pL, vxL, vyL, pR, vxR, vyR, pU, vxU, vyU, pD, vxD, vyD;
                readNeighbor(gx - 1, gy, pL, vxL, vyL);
                readNeighbor(gx + 1, gy, pR, vxR, vyR);
                readNeighbor(gx, gy - 1, pU, vxU, vyU);
                readNeighbor(gx, gy + 1, pD, vxD, vyD);

                const bool hasAir = cell.gas > 0;
                const bool hasMatter = cell.matter > 0;
                const float vDamp = hasAir ? 0.93f : (hasMatter ? 0.80f : 0.72f);
                const float pDamp = hasAir ? 0.96f : (hasMatter ? 0.82f : 0.70f);

                const float nvx = (cell.vx + 0.16f * (pL - pR)) * vDamp * open;
                const float nvy = (cell.vy + 0.16f * (pU - pD)) * vDamp * open;
                const float div = 0.16f * ((vxL - vxR) + (vyU - vyD));
                const float avgP = 0.25f * (pL + pR + pU + pD);
                const float np = (cell.p * 0.76f + avgP * 0.24f + div) * pDamp;

                chunk.nextVx[ci] = std::clamp(nvx, -MaxVelocity, MaxVelocity);
                chunk.nextVy[ci] = std::clamp(nvy, -MaxVelocity, MaxVelocity);
                chunk.nextP[ci] = std::clamp(np, -MaxPressure, MaxPressure);
            }
        }
    }

    // 6. Commit double buffer, record active blast/wind cells, and release quiet vacuum chunks.
    constexpr float BlastVelSq = 0.55f * 0.55f;
    constexpr float BlastPress = 16.0f;
    std::size_t write = 0;
    for (std::size_t i = 0; i < active_.size(); ++i) {
        const std::size_t idx = active_[i];
        const int cx = static_cast<int>(idx % static_cast<std::size_t>(chunksWide_));
        const int cy = static_cast<int>(idx / static_cast<std::size_t>(chunksWide_));
        auto& chunk = *chunks_[idx];
        float peak = 0.0f;
        for (std::size_t ci = 0; ci < CellsPerChunk; ++ci) {
            auto& cell = chunk.cells[ci];
            cell.p = chunk.nextP[ci];
            cell.vx = chunk.nextVx[ci];
            cell.vy = chunk.nextVy[ci];
            peak = std::max({peak, std::abs(cell.p), std::abs(cell.vx), std::abs(cell.vy)});
            if (cell.vx * cell.vx + cell.vy * cell.vy >= BlastVelSq || std::abs(cell.p) >= BlastPress) {
                const int lx = static_cast<int>(ci & 7U);
                const int ly = static_cast<int>(ci >> 3U);
                blastCells_.push_back({(cx << 3) + lx, (cy << 3) + ly, cell.p, cell.vx, cell.vy});
            }
        }
        if (!chunk.hasGas && peak < 0.005f) {
            if (++chunk.quietTicks >= QuietReleaseTicks) {
                chunks_[idx].reset();
                continue;
            }
        } else {
            chunk.quietTicks = 0;
        }
        active_[write++] = idx;
    }
    active_.resize(write);
}

} // namespace sim
