#include "PressureGrid.hpp"
#include "ThreadPool.hpp"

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
    anyWave_ = false;
    calmRefreshTicks_ = 0;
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
    chunk->maxAbs = std::max(chunk->maxAbs, std::abs(cell.p));
    chunk->quietTicks = 0;
    if (!anyWave_) calmRefreshTicks_ = 0;
    anyWave_ = true;
}

void PressureGrid::shiftConfinedRegion(int oldCx, int oldCy, int radius, int dgx, int dgy) {
    if (!trappedSubsurface_ || !anyWave_ || (dgx == 0 && dgy == 0)) return;
    const int cgx0 = std::max(0, (oldCx - radius) >> 3);
    const int cgy0 = std::max(0, (oldCy - radius) >> 3);
    const int cgx1 = std::min((width_ - 1) >> 3, (oldCx + radius) >> 3);
    const int cgy1 = std::min((height_ - 1) >> 3, (oldCy + radius) >> 3);
    const int r2Max = (radius + CellSize) * (radius + CellSize);
    struct SavedCell { int gx, gy; float p, vx, vy; };
    std::vector<SavedCell> moved;
    for (int gy = cgy0; gy <= cgy1; ++gy) {
        const int wy = (gy << 3) + 4;
        const int dy = wy - oldCy;
        for (int gx = cgx0; gx <= cgx1; ++gx) {
            const int wx = (gx << 3) + 4;
            const int dx = wx - oldCx;
            if (dx * dx + dy * dy > r2Max) continue;
            Chunk* chunk = getChunk(gx >> 3, gy >> 3);
            if (!chunk) continue;
            auto& cell = chunk->cells[static_cast<std::size_t>(((gy & 7) << 3) | (gx & 7))];
            if (cell.gas <= 5 && (cell.matter + cell.wall) >= 54 &&
                (std::abs(cell.p) > 0.01f || std::abs(cell.vx) > 0.01f || std::abs(cell.vy) > 0.01f)) {
                moved.push_back({gx + dgx, gy + dgy, cell.p, cell.vx, cell.vy});
                cell.p = 0.0f;
                cell.vx = 0.0f;
                cell.vy = 0.0f;
            }
        }
    }
    for (const auto& s : moved) {
        const int nwx = (s.gx << 3) + 4;
        const int nwy = (s.gy << 3) + 4;
        if (!inWorld(nwx, nwy)) continue;
        Chunk* chunk = ensureChunk(s.gx >> 3, s.gy >> 3);
        if (!chunk) continue;
        auto& cell = chunk->cells[static_cast<std::size_t>(((s.gy & 7) << 3) | (s.gx & 7))];
        cell.p = std::clamp(cell.p + s.p, -MaxPressure, MaxPressure);
        cell.vx = std::clamp(cell.vx + s.vx, -MaxVelocity, MaxVelocity);
        cell.vy = std::clamp(cell.vy + s.vy, -MaxVelocity, MaxVelocity);
        chunk->maxAbs = std::max({chunk->maxAbs, std::abs(cell.p), std::abs(cell.vx), std::abs(cell.vy)});
        chunk->quietTicks = 0;
    }
}

void PressureGrid::addVelocity(int wx, int wy, float dvx, float dvy) {
    if (!inWorld(wx, wy) || !std::isfinite(dvx) || !std::isfinite(dvy)) return;
    Chunk* chunk = ensureChunk(wx >> 6, wy >> 6);
    if (!chunk) return;
    const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
    auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
    cell.vx = std::clamp(cell.vx + dvx, -MaxVelocity, MaxVelocity);
    cell.vy = std::clamp(cell.vy + dvy, -MaxVelocity, MaxVelocity);
    chunk->maxAbs = std::max({chunk->maxAbs, std::abs(cell.vx), std::abs(cell.vy)});
    chunk->quietTicks = 0;
    if (!anyWave_) calmRefreshTicks_ = 0;
    anyWave_ = true;
}

void PressureGrid::step(const ParticlePool& pool) {
    blastCells_.clear();
    // When no pressure or velocity wave exists anywhere in the world, skip the
    // full particle scan and wave stencil on 11 of 12 ticks, refreshing gas
    // presence periodically for the pressure-view atmosphere tint.
    if (!anyWave_) {
        if ((calmRefreshTicks_++ % 12) != 0) return;
        for (std::size_t idx : active_) {
            auto& chunk = *chunks_[idx];
            chunk.hasGas = false;
            chunk.hasBlast = false;
            for (auto& c : chunk.cells) { c.gas = 0; }
        }
        const auto& slots = pool.slots();
        for (const auto& p : slots) {
            if (!p.alive || !isFreeGas(p)) continue;
            const int wx = p.x(), wy = p.y();
            if (!inWorld(wx, wy)) continue;
            Chunk* chunk = ensureChunk(wx >> 6, wy >> 6);
            if (!chunk) continue;
            const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
            ++chunk->cells[static_cast<std::size_t>((ly << 3) | lx)].gas;
            chunk->hasGas = true;
        }
        std::size_t write = 0;
        for (std::size_t i = 0; i < active_.size(); ++i) {
            const std::size_t idx = active_[i];
            auto& chunk = *chunks_[idx];
            if (!chunk.hasGas) {
                if ((chunk.quietTicks += 12) >= QuietReleaseTicks) {
                    chunks_[idx].reset();
                    continue;
                }
            } else {
                chunk.quietTicks = 0;
            }
            active_[write++] = idx;
        }
        active_.resize(write);
        return;
    }
    // 1-2. Refresh coarse 8x8 occupancy counters every 5th tick during active
    //      waves (matching the 5-tick thermal cadence) so the wave stencil runs
    //      at full 60 Hz without rescanning all 70k+ particles every single tick.
    const bool refreshOcc = (calmRefreshTicks_++ % 5) == 0;
    const auto& slots = pool.slots();
    if (refreshOcc) {
        for (std::size_t idx : active_) {
            auto& chunk = *chunks_[idx];
            chunk.hasGas = false;
            for (auto& c : chunk.cells) { c.gas = 0; c.wall = 0; c.matter = 0; }
        }
        for (const auto& p : slots) {
            if (!p.alive) continue;
            const int wx = p.x(), wy = p.y();
            if (!inWorld(wx, wy)) continue;
            if (isFreeGas(p)) {
                Chunk* chunk = ensureChunk(wx >> 6, wy >> 6);
                if (!chunk) continue;
                const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
                ++chunk->cells[static_cast<std::size_t>((ly << 3) | lx)].gas;
                chunk->hasGas = true;
            } else {
                Chunk* chunk = getChunk(wx >> 6, wy >> 6);
                if (!chunk) continue;
                const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
                auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
                if (isSolid(p.material)) ++cell.wall;
                else ++cell.matter;
            }
        }
    }

    if (active_.empty()) return;

    // 3. Ensure a 1-chunk halo around any chunk with active pressure/velocity
    //    so waves can cross chunk boundaries and vent cleanly into vacuum.
    const std::size_t initialActive = active_.size();
    if (refreshOcc || (calmRefreshTicks_ & 1) == 0) {
        for (std::size_t i = 0; i < initialActive; ++i) {
            const std::size_t idx = active_[i];
            const auto& chunk = *chunks_[idx];
            if (!chunk.hasGas && chunk.maxAbs <= 0.08f) continue;
            const int cx = static_cast<int>(idx % static_cast<std::size_t>(chunksWide_));
            const int cy = static_cast<int>(idx / static_cast<std::size_t>(chunksWide_));
            ensureChunk(cx - 1, cy);
            ensureChunk(cx + 1, cy);
            ensureChunk(cx, cy - 1);
            ensureChunk(cx, cy + 1);
        }
    }

    // 4. Only rescan non-gas particles if step 3 newly allocated halo chunks.
    if (refreshOcc && active_.size() > initialActive) {
        for (std::size_t idx : active_) {
            for (auto& c : chunks_[idx]->cells) { c.wall = 0; c.matter = 0; }
        }
        for (const auto& p : slots) {
            if (!p.alive || isFreeGas(p)) continue;
            const int wx = p.x(), wy = p.y();
            if (!inWorld(wx, wy)) continue;
            Chunk* chunk = getChunk(wx >> 6, wy >> 6);
            if (!chunk) continue;
            const int lx = (wx >> 3) & 7, ly = (wy >> 3) & 7;
            auto& cell = chunk->cells[static_cast<std::size_t>((ly << 3) | lx)];
            if (isSolid(p.material)) ++cell.wall;
            else ++cell.matter;
        }
    }

    // 5. Wave & velocity stencil with solid-wall reflection and open-vacuum venting.
    //    Reads only current `cells` and writes strictly to each chunk's own double
    //    buffer (`nextP/nextVx/nextVy`), so chunks run cleanly in parallel.
    constexpr int WallSolidThreshold = 40;
    constexpr float CalmWaveThreshold = 0.02f;
    auto runStencilRange = [&](std::size_t, std::size_t begin, std::size_t end) {
        for (std::size_t ai = begin; ai < end; ++ai) {
            const std::size_t idx = active_[ai];
            const int cx = static_cast<int>(idx % static_cast<std::size_t>(chunksWide_));
            const int cy = static_cast<int>(idx / static_cast<std::size_t>(chunksWide_));
            auto& chunk = *chunks_[idx];
            const Chunk* cL = getChunk(cx - 1, cy);
            const Chunk* cR = getChunk(cx + 1, cy);
            const Chunk* cU = getChunk(cx, cy - 1);
            const Chunk* cD = getChunk(cx, cy + 1);
            if (chunk.maxAbs < CalmWaveThreshold &&
                (!cL || cL->maxAbs < CalmWaveThreshold) &&
                (!cR || cR->maxAbs < CalmWaveThreshold) &&
                (!cU || cU->maxAbs < CalmWaveThreshold) &&
                (!cD || cD->maxAbs < CalmWaveThreshold)) {
                chunk.stepped = false;
                continue;
            }
            chunk.stepped = true;
            for (int ly = 0; ly < ChunkCells; ++ly) {
                for (int lx = 0; lx < ChunkCells; ++lx) {
                    const std::size_t ci = static_cast<std::size_t>((ly << 3) | lx);
                    const auto& cell = chunk.cells[ci];
                    if (cell.wall >= WallSolidThreshold) {
                        chunk.nextP[ci] = 0.0f;
                        chunk.nextVx[ci] = 0.0f;
                        chunk.nextVy[ci] = 0.0f;
                        continue;
                    }
                    const float open = 1.0f - static_cast<float>(cell.wall) / static_cast<float>(WallSolidThreshold);
                    auto readCell = [&](const PressureCell* n, float& np, float& nvx, float& nvy) {
                        if (!n) {
                            np = 0.0f; nvx = 0.0f; nvy = 0.0f;
                        } else if (n->wall >= WallSolidThreshold) {
                            np = cell.p; nvx = 0.0f; nvy = 0.0f;
                        } else {
                            np = n->p; nvx = n->vx; nvy = n->vy;
                        }
                    };
                    const PressureCell* nL = (lx > 0) ? &chunk.cells[ci - 1] : (cL ? &cL->cells[(ly << 3) | 7] : nullptr);
                    const PressureCell* nR = (lx < 7) ? &chunk.cells[ci + 1] : (cR ? &cR->cells[(ly << 3) | 0] : nullptr);
                    const PressureCell* nU = (ly > 0) ? &chunk.cells[ci - 8] : (cU ? &cU->cells[(7 << 3) | lx] : nullptr);
                    const PressureCell* nD = (ly < 7) ? &chunk.cells[ci + 8] : (cD ? &cD->cells[(0 << 3) | lx] : nullptr);
                    float pL, vxL, vyL, pR, vxR, vyR, pU, vxU, vyU, pD, vxD, vyD;
                    readCell(nL, pL, vxL, vyL);
                    readCell(nR, pR, vxR, vyR);
                    readCell(nU, pU, vxU, vyU);
                    readCell(nD, pD, vxD, vyD);

                    const bool hasAir = cell.gas > 0;
                    const bool hasMatter = cell.matter > 0;
                    auto isConfined = [](const PressureCell* c) {
                        return c && c->gas <= 5 && (c->matter + c->wall) >= 54;
                    };
                    const bool trapped = trappedSubsurface_ && isConfined(&cell);
                    const float vDamp = trapped ? 0.65f : (hasAir ? 0.93f : (hasMatter ? 0.80f : 0.72f));
                    const float pDamp = trapped ? 0.9995f : (hasAir ? 0.96f : (hasMatter ? 0.82f : 0.70f));
                    const float vCoup = trapped ? 0.03f : 0.16f;

                    const float nvx = (cell.vx + vCoup * (pL - pR)) * vDamp * open;
                    const float nvy = (cell.vy + vCoup * (pU - pD)) * vDamp * open;
                    const float div = vCoup * ((vxL - vxR) + (vyU - vyD));
                    const float avgP = 0.25f * (pL + pR + pU + pD);
                    const float mix = trapped ? 0.03f : 0.24f;
                    const float np = (cell.p * (1.0f - mix) + avgP * mix + div) * pDamp;

                    chunk.nextVx[ci] = std::clamp(nvx, -MaxVelocity, MaxVelocity);
                    chunk.nextVy[ci] = std::clamp(nvy, -MaxVelocity, MaxVelocity);
                    chunk.nextP[ci] = std::clamp(np, -MaxPressure, MaxPressure);
                }
            }
        }
    };
    if (active_.size() >= 12) {
        threadPool().parallelFor(active_.size(), runStencilRange);
    } else {
        runStencilRange(0, 0, active_.size());
    }

    // 6. Commit double buffer, record active blast/wind cells, and release quiet vacuum chunks.
    constexpr float BlastVelSq = 0.55f * 0.55f;
    constexpr float BlastPress = 16.0f;
    std::size_t write = 0;
    float globalPeak = 0.0f;
    for (std::size_t i = 0; i < active_.size(); ++i) {
        const std::size_t idx = active_[i];
        const int cx = static_cast<int>(idx % static_cast<std::size_t>(chunksWide_));
        const int cy = static_cast<int>(idx / static_cast<std::size_t>(chunksWide_));
        auto& chunk = *chunks_[idx];
        if (!chunk.stepped) {
            chunk.maxAbs = 0.0f;
            chunk.hasBlast = false;
            if (!chunk.hasGas) {
                if (++chunk.quietTicks >= QuietReleaseTicks) {
                    chunks_[idx].reset();
                    continue;
                }
            } else {
                chunk.quietTicks = 0;
            }
            active_[write++] = idx;
            continue;
        }
        float peak = 0.0f;
        bool chunkBlast = false;
        for (std::size_t ci = 0; ci < CellsPerChunk; ++ci) {
            auto& cell = chunk.cells[ci];
            cell.p = chunk.nextP[ci];
            cell.vx = chunk.nextVx[ci];
            cell.vy = chunk.nextVy[ci];
            peak = std::max({peak, std::abs(cell.p), std::abs(cell.vx), std::abs(cell.vy)});
            if (cell.vx * cell.vx + cell.vy * cell.vy >= BlastVelSq || std::abs(cell.p) >= BlastPress) {
                const int lx = static_cast<int>(ci & 7U);
                const int ly = static_cast<int>(ci >> 3U);
                blastCells_.push_back({(cx << 3) + lx, (cy << 3) + ly, cell.p, cell.vx, cell.vy, cell.matter > 0});
                chunkBlast = true;
            }
        }
        chunk.maxAbs = peak;
        chunk.hasBlast = chunkBlast;
        globalPeak = std::max(globalPeak, peak);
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
    anyWave_ = globalPeak >= 1e-4f;
}

} // namespace sim
