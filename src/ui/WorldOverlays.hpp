#pragma once

#include "ChunkRenderer.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <vector>

namespace ui {

inline void drawBlackbodyAuras(const sim::Simulation& world, PixelWindow window, float zoom, bool interpolate, Texture2D aura) {
    struct HotRegion { float x, y, temperature; };
    const float left = window.left, top = window.top;
    const float right = left + window.width * window.stride, bottom = top + window.height * window.stride;
    const float margin = std::max(8.f, 8.f / zoom);
    int spacing = std::max(3, int(std::ceil(8.f / zoom)));
    const float viewW = (right - left) + 2.f * margin;
    const float viewH = (bottom - top) + 2.f * margin;
    while ((viewW / float(spacing)) * (viewH / float(spacing)) > 1200.f) spacing *= 2;
    const int minGx = int(std::floor((left - margin) / spacing));
    const int minGy = int(std::floor((top - margin) / spacing));
    const int maxGx = int(std::floor((right + margin) / spacing));
    const int maxGy = int(std::floor((bottom + margin) / spacing));
    const int gw = std::max(1, maxGx - minGx + 1);
    const int gh = std::max(1, maxGy - minGy + 1);
    const std::size_t gridCells = std::size_t(gw) * std::size_t(gh);
    // Flat reusable viewport grid (zero unordered_map heap allocations per frame).
    static std::vector<HotRegion> grid;
    static std::vector<int> used;
    if (grid.size() < gridCells) grid.assign(gridCells, HotRegion{0.f, 0.f, 0.f});
    used.clear();
    const auto& pool = world.particles();
    const auto& grids = world.field().grids;
    const float leftM = left - margin, rightM = right + margin;
    const float topM = top - margin, bottomM = bottom + margin;
    const float invSpacing = 1.f / float(spacing);
    // Chunk-culled hotThermal scan: only visits visible chunks that actually contain hot (>150 C)
    // particles instead of scanning all 250k+ particle slots every frame.
    auto scanLayer = [&](const sim::ChunkGrid& layer, sim::Vec2 dispOff) {
        if (!layer.occupiedCount()) return;
        layer.regions([&](const sim::ChunkGrid::Region& r) {
            if (!r.count || !r.hotThermal) return;
            const float wx0 = float(r.x + layer.offset.x) + dispOff.x;
            const float wy0 = float(r.y + layer.offset.y) + dispOff.y;
            if (wx0 + sim::ChunkGrid::ChunkSize < leftM || wx0 > rightM ||
                wy0 + sim::ChunkGrid::ChunkSize < topM  || wy0 > bottomM) return;
            for (int row = 0; row < sim::ChunkGrid::ChunkSize; ++row) {
                const std::uint64_t rowBits = r.rows[row];
                if (!rowBits) continue;
                const float y = wy0 + float(row) + .5f;
                if (y < topM || y > bottomM) continue;
                const int gy = int(std::floor((y - .5f) * invSpacing)) - minGy;
                if (gy < 0 || gy >= gh) continue;
                const int rowBase = gy * gw;
                const int cellRow = row * sim::ChunkGrid::ChunkSize;
                for (auto bits = rowBits; bits; bits &= bits - 1) {
                    const int col = std::countr_zero(bits);
                    const auto* p = pool.get(r.cells[cellRow + col]);
                    if (!p || p->temperature <= 525.f) continue;
                    const float x = wx0 + float(col) + .5f;
                    if (x < leftM || x > rightM) continue;
                    const int gx = int(std::floor((x - .5f) * invSpacing)) - minGx;
                    if (gx < 0 || gx >= gw) continue;
                    const int idx = rowBase + gx;
                    auto& cell = grid[idx];
                    if (cell.temperature == 0.f) {
                        used.push_back(idx);
                        cell = {x, y, p->temperature};
                    } else if (p->temperature > cell.temperature) {
                        cell = {x, y, p->temperature};
                    }
                }
            }
        });
    };
    scanLayer(world.planetoid().grid.free, {});
    for (const auto& g : grids) scanLayer(*g.local, interpolate ? g.displayOffset() : sim::Vec2{});
    if (used.empty()) return;
    static std::vector<HotRegion> visible;
    visible.clear();
    visible.reserve(used.size());
    for (int idx : used) {
        visible.push_back(grid[idx]);
        grid[idx].temperature = 0.f;
    }
    const std::size_t budget = (zoom < 0.25f) ? 350U : ((zoom < 0.5f) ? 550U : 1100U);
    if (visible.size() > budget) {
        std::nth_element(visible.begin(), visible.begin() + budget, visible.end(), [](const auto& a, const auto& b) {
            return a.temperature > b.temperature;
        });
        visible.resize(budget);
    }
    const bool drawExtraPass = (visible.size() <= 250U);
    for (const auto& region : visible) {
        const auto glow = blackbodyGlow(region.temperature);
        const float radius = std::max(glow.radius, 6.f / zoom);
        auto drawAura = [&](float r, float opacity) {
            DrawTexturePro(aura, {0, 0, float(aura.width), float(aura.height)},
                           {region.x - r, region.y - r, 2 * r, 2 * r}, {0, 0}, 0, Fade(glow.color, opacity));
        };
        drawAura(radius, blackbodyAuraOpacity(glow.intensity));
        if (drawExtraPass) {
            const float extra = blackbodyAuraExtraOpacity(glow.intensity);
            if (extra > 0) drawAura(radius * .6f, extra);
        }
    }
}

inline void drawGasAuras(const sim::Simulation& world, PixelWindow window, float zoom, bool interpolate, unsigned frame, Texture2D aura) {
    (void)frame;
    if (world.planetoid().grid.gasCount() == 0) return;
    struct GasRegion { float x, y; float r, g, b; int count; bool fire; };
    const float left = window.left, top = window.top;
    const float right = left + window.width * window.stride, bottom = top + window.height * window.stride;
    const float margin = std::max(8.f, 8.f / zoom);
    int spacing = std::max(4, int(std::ceil(8.f / zoom)));
    const float viewW = (right - left) + 2.f * margin;
    const float viewH = (bottom - top) + 2.f * margin;
    while ((viewW / float(spacing)) * (viewH / float(spacing)) > 1600.f) spacing *= 2;
    const int minGx = int(std::floor((left - margin) / spacing));
    const int minGy = int(std::floor((top - margin) / spacing));
    const int maxGx = int(std::floor((right + margin) / spacing));
    const int maxGy = int(std::floor((bottom + margin) / spacing));
    const int gw = std::max(1, maxGx - minGx + 1);
    const int gh = std::max(1, maxGy - minGy + 1);
    const std::size_t gridCells = std::size_t(gw) * std::size_t(gh);
    static constexpr int Offset = -sim::MinMaterialId;
    static const auto baseColors = [] {
        std::array<Color, sim::MaterialCount + Offset> lut{};
        for (int id = sim::MinMaterialId; id < sim::MaterialCount; ++id) {
            lut[static_cast<std::size_t>(id + Offset)] = grain(static_cast<sim::Material>(id), 0U, 0U, 0U);
        }
        return lut;
    }();
    static std::vector<GasRegion> grid;
    static std::vector<int> used;
    if (grid.size() < gridCells) grid.assign(gridCells, GasRegion{0.f, 0.f, 0.f, 0.f, 0.f, 0, false});
    used.clear();
    const auto& pool = world.particles();
    const auto& grids = world.field().grids;
    const float leftM = left - margin, rightM = right + margin;
    const float topM = top - margin, bottomM = bottom + margin;
    const float invSpacing = 1.f / float(spacing);
    auto scanLayer = [&](const sim::ChunkGrid& layer, sim::Vec2 dispOff) {
        if (!layer.occupiedCount()) return;
        layer.regions([&](const sim::ChunkGrid::Region& r) {
            if (!r.gasCount) return;
            const float wx0 = float(r.x + layer.offset.x) + dispOff.x;
            const float wy0 = float(r.y + layer.offset.y) + dispOff.y;
            if (wx0 + sim::ChunkGrid::ChunkSize < leftM || wx0 > rightM ||
                wy0 + sim::ChunkGrid::ChunkSize < topM  || wy0 > bottomM) return;
            for (int row = 0; row < sim::ChunkGrid::ChunkSize; ++row) {
                const std::uint64_t rowBits = r.rows[row];
                if (!rowBits) continue;
                const float y = wy0 + float(row) + .5f;
                if (y < topM || y > bottomM) continue;
                const int gy = int(std::floor((y - .5f) * invSpacing)) - minGy;
                if (gy < 0 || gy >= gh) continue;
                const int rowBase = gy * gw;
                const int cellRow = row * sim::ChunkGrid::ChunkSize;
                for (auto bits = rowBits; bits; bits &= bits - 1) {
                    const int col = std::countr_zero(bits);
                    const int cellIdx = cellRow + col;
                    const sim::Material mat = r.materials[cellIdx];
                    if (!sim::isGas(mat)) continue;
                    const float x = wx0 + float(col) + .5f;
                    if (x < leftM || x > rightM) continue;
                    const int gx = int(std::floor((x - .5f) * invSpacing)) - minGx;
                    if (gx < 0 || gx >= gw) continue;
                    const bool isFire = (mat == sim::Material::Fire || mat == sim::Material::Plasma);
                    Color c = baseColors[static_cast<std::size_t>(sim::materialId(mat) + Offset)];
                    if (isFire || sim::isGasGiantGas(mat)) {
                        const auto* p = pool.get(r.cells[cellIdx]);
                        if (!p || p->compressed) continue;
                        if (isFire && p->aux0 > 0) {
                            const float t = std::clamp(float(p->countdown) / float(p->aux0), 0.f, 1.f);
                            c = t > 0.5f ? Color{255, static_cast<unsigned char>(135.f + 105.f * (t - 0.5f) * 2.f), static_cast<unsigned char>(24.f + 72.f * (t - 0.5f) * 2.f), 200}
                                         : Color{static_cast<unsigned char>(202.f + 53.f * t * 2.f), static_cast<unsigned char>(34.f + 101.f * t * 2.f), 20, 175};
                        }
                    }
                    const int idx = rowBase + gx;
                    auto& reg = grid[idx];
                    if (reg.count == 0) {
                        used.push_back(idx);
                        reg = {x, y, float(c.r), float(c.g), float(c.b), 1, isFire};
                    } else {
                        reg.x += x; reg.y += y; reg.r += c.r; reg.g += c.g; reg.b += c.b; ++reg.count;
                        reg.fire |= isFire;
                    }
                }
            }
        });
    };
    scanLayer(world.planetoid().grid.free, {});
    for (const auto& g : grids) scanLayer(*g.local, interpolate ? g.displayOffset() : sim::Vec2{});
    if (used.empty()) return;
    const float maxCellGas = float(spacing * spacing);
    for (int idx : used) {
        const auto region = grid[idx];
        grid[idx].count = 0;
        const float inv = 1.f / float(region.count);
        const float cx = region.x * inv, cy = region.y * inv;
        const Color avg{static_cast<unsigned char>(region.r * inv),
                        static_cast<unsigned char>(region.g * inv),
                        static_cast<unsigned char>(region.b * inv), 255};
        const float density = std::clamp(float(region.count) / std::max(1.f, maxCellGas * 0.45f), 0.f, 1.f);
        const float densScale = std::clamp(std::sqrt(density) * 1.35f, 0.22f, 1.0f);
        const float radius = std::max(region.fire ? 6.8f : 5.5f,
                                      float(spacing) * (region.fire ? 1.45f : (0.55f + 1.05f * densScale)));
        const float opacity = region.fire
            ? (0.32f + 0.26f * density)
            : (0.42f * std::pow(density, 0.65f));
        if (opacity < 0.018f) continue;
        DrawTexturePro(aura, {0, 0, float(aura.width), float(aura.height)},
                       {cx - radius, cy - radius, 2 * radius, 2 * radius}, {0, 0}, 0, Fade(avg, opacity));
    }
}

inline void drawCoralAuras(const sim::Simulation& world, float zoom, unsigned frame, Texture2D aura) {
    const auto auras = world.flareCoralAuras();
    if (auras.empty()) return;
    const Rectangle src{0, 0, float(aura.width), float(aura.height)};
    for (const auto& ca : auras) {
        const float pulse = 0.5f + 0.5f * std::sin(float(frame) * 0.085f + float(ca.id % 19U) * 0.7f);
        const float r = std::max(7.5f + 2.5f * pulse, 2.6f / std::max(0.05f, zoom));
        const float tintT = float((ca.id * 37U) % 100U) * 0.008f;
        const Color col{
            255,
            static_cast<unsigned char>(std::clamp(int(std::lround(105.f + 115.f * tintT)), 0, 255)),
            static_cast<unsigned char>(std::clamp(int(std::lround(175.f - 95.f * tintT)), 0, 255)),
            255
        };
        DrawTexturePro(aura, src, {ca.x - r, ca.y - r, 2.f * r, 2.f * r}, {0, 0}, 0, Fade(col, 0.24f + 0.16f * pulse));
    }
}

} // namespace ui
