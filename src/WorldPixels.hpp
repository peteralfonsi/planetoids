#pragma once
#include "Palette.hpp"
#include "BlackbodyGlow.hpp"
#include "ThreadPool.hpp"
#include <vector>

namespace ui {
constexpr int WorldSide = 10 * 1024;

// Shared scale for both renderers. Endpoints can be adjusted independently.
struct TemperatureScale {
    float minimum=sim::MinTemperature, maximum=sim::MaxTemperature;
    bool operator==(const TemperatureScale&) const = default;
    float position(float value) const {
        const float lo=std::min(minimum,maximum-1), hi=std::max(maximum,lo+1);
        const float a=std::clamp(-100.f,lo,hi);
        const float z=std::clamp(0.f,a,hi);
        const float w=std::clamp(100.f,z,hi);
        const float b=std::clamp(200.f,w,hi);
        value=std::clamp(value,lo,hi);
        if(value<a && a>lo) return .14f*(value-lo)/(a-lo);
        if(value<z && z>a)  return .14f+.14f*(value-a)/(z-a);
        if(value<=w && w>z) return .28f+.40f*(value-z)/(w-z);
        if(value<=b && b>w) return .68f+.12f*(value-w)/(b-w);
        if(hi<=b) return 1.f;
        return .80f+.20f*std::log1p((value-b)/250.f)/std::log1p((hi-b)/250.f);
    }
    float valueAt(float position) const {
        const float lo=std::min(minimum,maximum-1), hi=std::max(maximum,lo+1);
        const float a=std::clamp(-100.f,lo,hi);
        const float z=std::clamp(0.f,a,hi);
        const float w=std::clamp(100.f,z,hi);
        const float b=std::clamp(200.f,w,hi);
        const float t=std::clamp(position,0.f,1.f);
        if(t<.14f) return std::lerp(lo,a,t/.14f);
        if(t<.28f) return std::lerp(a,z,(t-.14f)/.14f);
        if(t<.68f) return std::lerp(z,w,(t-.28f)/.40f);
        if(t<.80f) return std::lerp(w,b,(t-.68f)/.12f);
        return b+250.f*std::expm1((t-.80f)/.20f*std::log1p((hi-b)/250.f));
    }
    Color color(float value) const {
        struct Stop { float t; unsigned char r, g, b; };
        // Stretched cyan-green-yellow-orange midrange: 0 C (t=0.28) sits in cyan-blue,
        // 20 C..60 C spans teal-green to chartreuse-yellow, and 100 C (t=0.68) sits in orange-yellow.
        static constexpr Stop stops[] = {
            {0.00f, 138,   0, 214}, // violet (-273 C)
            {0.14f,  24,  52, 245}, // deep blue (-100 C)
            {0.26f,   0, 175, 255}, // cyan-blue (~0 C)
            {0.32f,   0, 242, 224}, // bright cyan (~10 C)
            {0.40f,  24, 228,  86}, // fresh green (~30 C)
            {0.50f, 168, 242,  20}, // chartreuse / yellow-green (~55 C)
            {0.60f, 255, 228,   0}, // rich yellow (~80 C)
            {0.72f, 255, 136,   0}, // rich orange (~100-140 C)
            {0.84f, 255,  28,   0}, // bright red (~350 C)
            {0.94f, 255,   0, 165}, // hot magenta (~2700 C)
            {1.00f, 255, 175, 255}, // white-hot magenta (9727 C)
        };
        constexpr int N = int(sizeof(stops) / sizeof(stops[0]));
        const float t = std::clamp(position(value), 0.f, 1.f);
        int i = 0;
        while (i + 2 < N && t > stops[i + 1].t) ++i;
        const float span = std::max(1e-6f, stops[i + 1].t - stops[i].t);
        const float f = std::clamp((t - stops[i].t) / span, 0.f, 1.f);
        auto blend = [&](unsigned char a, unsigned char b) {
            return static_cast<unsigned char>(std::lround(a + (b - a) * f));
        };
        return {blend(stops[i].r, stops[i + 1].r),
                blend(stops[i].g, stops[i + 1].g),
                blend(stops[i].b, stops[i + 1].b), 255};
    }
};

// At low zoom, group cells into world-aligned blocks. The buffer stays
// proportional to the viewport even when the entire planet is visible.
struct PixelWindow {
    int left, top, width, height, stride;
    bool operator==(const PixelWindow&) const = default;
};

inline PixelWindow pixelWindow(float left, float top, int width, int height, float zoom) {
    int stride = 1;
    while (stride * zoom < 0.625f) stride *= 2;
    const float scale = stride * zoom;
    return {int(std::floor(left / stride)) * stride, int(std::floor(top / stride)) * stride,
            int(std::ceil(width / scale)) + 1, int(std::ceil(height / scale)) + 1, stride};
}

inline void blendEdge(Color& edge, Color c, int dx, int dy) {
    if (edge.a == 255) return;
    const int weight = (dx && dy) ? 22 : 58;
    const int total = edge.a + weight;
    auto mix = [&](int a, int b) { return static_cast<unsigned char>((a * edge.a + b * weight) / total); };
    edge = {mix(edge.r, c.r), mix(edge.g, c.g), mix(edge.b, c.b),
            static_cast<unsigned char>(std::min(106, total))};
}

inline Color shadeParticlePixel(const sim::Particle* p, unsigned frame, unsigned liquidFrame,
                                bool temperature, TemperatureScale scale, bool incandescent, bool lifeView) {
    const float fireLife = (p->material == sim::Material::Fire && p->aux0 > 0)
        ? float(p->countdown) / float(p->aux0) : 1.f;
    Color c = temperature ? scale.color(p->temperature)
        : grain(p->material, p->visualSeed, frame, liquidFrame,
                p->material == sim::Material::Bremsstrahlite && p->countdown == 0, fireLife);
    if (!temperature && !lifeView) {
        if (p->material == sim::Material::Fireworks && p->aux1 == 2) {
            c = ColorFromHSV(float((p->aux0 % 360 + 360) % 360), 0.92f, 1.0f);
        } else if (p->material == sim::Material::Fireworks && p->aux1 == 3) {
            c = {255, 248, 195, 255};
        } else if (p->material == sim::Material::Fireworks && p->aux1 == 1) {
            c = {255, 224, 110, 255};
        } else if (p->material == sim::Material::Leaf && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Kelp) {
            static constexpr unsigned char KelpRGB[3][3] = {
                {154, 192, 44},  // 0: golden-olive kelp
                {64, 178, 134},  // 1: deep ocean-teal kelp
                {186, 168, 48}   // 2: warm amber kelp
            };
            const auto& kc = KelpRGB[static_cast<unsigned>(p->aux1) % 3U];
            const int v = int(p->visualSeed & 15U) - 8 + (p->aux0 == 1 ? 14 : 0);
            c = {static_cast<unsigned char>(std::clamp(int(kc[0]) + v, 0, 255)),
                 static_cast<unsigned char>(std::clamp(int(kc[1]) + v, 0, 255)),
                 static_cast<unsigned char>(std::clamp(int(kc[2]) + v / 2, 0, 255)), 255};
        } else if (p->material == sim::Material::Leaf && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Moss) {
            static constexpr unsigned char MossRGB[3][3] = {
                {44, 142, 66},   // 0: rich emerald/olive moss
                {58, 152, 122},  // 1: blue-green sphagnum
                {118, 128, 52}   // 2: russet-tip peat moss
            };
            const unsigned mv = static_cast<unsigned>(p->aux1) % 3U;
            const bool russetFleck = (mv == 2U && (p->visualSeed & 7U) == 0U);
            const int v = int(p->visualSeed & 15U) - 8;
            const int mr = russetFleck ? 148 : int(MossRGB[mv][0]);
            const int mg = russetFleck ? 108 : int(MossRGB[mv][1]);
            const int mb = russetFleck ? 48  : int(MossRGB[mv][2]);
            c = {static_cast<unsigned char>(std::clamp(mr + v / 2, 0, 255)),
                 static_cast<unsigned char>(std::clamp(mg + v, 0, 255)),
                 static_cast<unsigned char>(std::clamp(mb + v / 2, 0, 255)), 255};
        } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Mold) {
            static constexpr unsigned char MoldRGB[6][3] = {
                {62, 168, 146}, {178, 198, 56}, {144, 96, 174},
                {198, 118, 54}, {118, 206, 178}, {182, 92, 122}
            };
            const auto& mc = MoldRGB[static_cast<unsigned>(p->aux1) % 6U];
            const int v = int(p->visualSeed & 15U) - 8;
            c = {static_cast<unsigned char>(std::clamp((int(mc[0]) * 7 + int(c.r) * 3) / 10 + v, 0, 255)),
                 static_cast<unsigned char>(std::clamp((int(mc[1]) * 7 + int(c.g) * 3) / 10 + v, 0, 255)),
                 static_cast<unsigned char>(std::clamp((int(mc[2]) * 7 + int(c.b) * 3) / 10 + v, 0, 255)), 255};
        } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Yeast) {
            const int v = int(p->visualSeed & 15U) - 8;
            c = {static_cast<unsigned char>(std::clamp(238 + v / 2, 0, 255)),
                 static_cast<unsigned char>(std::clamp(212 + v / 2, 0, 255)),
                 static_cast<unsigned char>(std::clamp(132 + v / 2, 0, 255)), 255};
        } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) >= sim::SpeciesId::Methanogen &&
                   static_cast<sim::SpeciesId>(p->lifeSpecies) <= sim::SpeciesId::CoreEater &&
                   static_cast<sim::SpeciesId>(p->lifeSpecies) != sim::SpeciesId::DeepVine) {
            const auto lc = sim::speciesSpec(static_cast<sim::SpeciesId>(p->lifeSpecies)).lifeViewColor;
            const int v = int(p->visualSeed & 15U) - 8;
            c = {static_cast<unsigned char>(std::clamp(int(lc.r) + v / 2, 0, 255)),
                 static_cast<unsigned char>(std::clamp(int(lc.g) + v / 2, 0, 255)),
                 static_cast<unsigned char>(std::clamp(int(lc.b) + v / 2, 0, 255)), 255};
        } else if (p->material == sim::Material::FlowerPetal) {
            static constexpr unsigned char PetalRGB[8][3] = {
                {228, 48, 56},   // 0: Red
                {244, 134, 38},  // 1: Orange
                {246, 214, 44},  // 2: Yellow
                {52, 214, 96},   // 3: Green
                {58, 146, 246},  // 4: Blue
                {178, 76, 242},  // 5: Purple
                {238, 66, 174},  // 6: Pitcher Pod (magenta-coral)
                {184, 52, 68}    // 7: Fleshflower (deep fleshy crimson)
            };
            const unsigned pIdx = static_cast<unsigned>(p->aux1) % 8U;
            if (pIdx == 3U && (p->visualSeed & 3U) == 0U) {
                // Crystalline frost-mint sparkle on Green Flower petals!
                c = {148, 250, 206, 255};
            } else if (pIdx == 7U && (p->visualSeed & 3U) == 0U) {
                // Pale fleshy-pink marbling on drooping Fleshflower blooms!
                c = {234, 134, 142, 255};
            } else {
                const auto& pc = PetalRGB[pIdx];
                const int v = int(p->visualSeed & 31U) - 16;
                c = {static_cast<unsigned char>(std::clamp(int(pc[0]) + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(int(pc[1]) + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(int(pc[2]) + v, 0, 255)), 255};
            }
        } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Balloon) {
            if (p->aux0 >= 1) {
                // Solid glossy BTD Balloon body color: 0=Red, 1=Blue, 2=Green, 3=Yellow!
                // aux0: 1=body, 2=glossy upper specular highlight, 3=soft lower rim shading
                static constexpr unsigned char BloonRGB[4][3] = {
                    {236, 46, 52},   // 0: Red
                    {46, 138, 246},  // 1: Blue
                    {48, 206, 86},   // 2: Green
                    {248, 218, 42}   // 3: Yellow
                };
                const auto& bc = BloonRGB[static_cast<unsigned>(p->aux1) & 3U];
                if (p->aux0 == 2) {
                    c = {static_cast<unsigned char>((int(bc[0]) * 5 + 255 * 5) / 10),
                         static_cast<unsigned char>((int(bc[1]) * 5 + 255 * 5) / 10),
                         static_cast<unsigned char>((int(bc[2]) * 5 + 255 * 5) / 10), 255};
                } else {
                    const int shade = (p->aux0 == 3) ? -28 : (int(p->visualSeed & 3U) - 2);
                    c = {static_cast<unsigned char>(std::clamp(int(bc[0]) + shade, 0, 255)),
                         static_cast<unsigned char>(std::clamp(int(bc[1]) + shade, 0, 255)),
                         static_cast<unsigned char>(std::clamp(int(bc[2]) + shade, 0, 255)), 255};
                }
            } else {
                // Glossy pale-white/silver balloon tether string
                c = {224, 232, 242, 255};
            }
        } else if (p->material == sim::Material::Leaf && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::DeepVine) {
            const int v = int(p->visualSeed & 15U) - 8;
            c = {static_cast<unsigned char>(std::clamp(64 + v / 2, 0, 255)),
                 static_cast<unsigned char>(std::clamp(198 + v, 0, 255)),
                 static_cast<unsigned char>(std::clamp(142 + v / 2, 0, 255)), 255};
        } else if (p->material == sim::Material::Fungus && p->aux0 == 1) {
            const int v = int(p->visualSeed & 15U) - 8;
            const bool spot = (p->aux1 == 0 && (p->visualSeed % 7U) == 0U);
            if (spot) {
                c = {244, 238, 224, 255};
            } else if (p->aux1 == 0) {
                c = {static_cast<unsigned char>(std::clamp(198 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(56 + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(52 + v / 2, 0, 255)), 255};
            } else if (p->aux1 == 1) {
                c = {static_cast<unsigned char>(std::clamp(146 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(98 + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(64 + v / 2, 0, 255)), 255};
            } else {
                c = {static_cast<unsigned char>(std::clamp(218 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(158 + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(58 + v / 2, 0, 255)), 255};
            }
        }
    }
    if (lifeView) {
        if (p->lifeId != 0) {
            const auto lc = sim::speciesSpec(static_cast<sim::SpeciesId>(p->lifeSpecies)).lifeViewColor;
            c = {lc.r, lc.g, lc.b, 255};
        } else {
            const auto g = static_cast<unsigned char>(std::clamp(int(0.22f * c.r + 0.44f * c.g + 0.08f * c.b), 24, 150));
            c = {g, g, g, c.a};
        }
    } else {
        if (!temperature && p->compressed) {
            c.r = static_cast<unsigned char>(c.r * 0.85f);
            c.g = static_cast<unsigned char>(c.g * 0.85f);
            c.b = static_cast<unsigned char>(c.b * 0.92f);
            c.a = 255;
        }
        if (incandescent && !temperature && p->material != sim::Material::Fire) c = blackbodyTint(c, p->temperature);
        if (!temperature && p->material == sim::Material::Switch) {
            const int v = int(p->visualSeed & 15U) - 8;
            if (p->aux0 != 0) {
                c = {static_cast<unsigned char>(std::clamp(58 + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(214 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(88 + v / 2, 0, 255)), 255};
            } else {
                c = {static_cast<unsigned char>(std::clamp(206 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(56 + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(58 + v / 2, 0, 255)), 255};
            }
        } else if (!temperature && p->material == sim::Material::Platinum && p->aux1 > 0) {
            c.r = static_cast<unsigned char>(std::min(255, int(c.r) + 28));
            c.g = static_cast<unsigned char>(std::min(255, int(c.g) + 42));
            c.b = static_cast<unsigned char>(std::min(255, int(c.b) + 55));
        }
        if (!temperature && p->sparkStrength > 0.0f) {
            const float f = std::clamp(p->sparkStrength / 100.0f, 0.25f, 1.0f);
            const float blend = 0.35f + 0.58f * f;
            c.r = static_cast<unsigned char>(std::clamp(int(std::lround(c.r + (255.0f - c.r) * blend)), 0, 255));
            c.g = static_cast<unsigned char>(std::clamp(int(std::lround(c.g + (242.0f - c.g) * blend)), 0, 255));
            c.b = static_cast<unsigned char>(std::clamp(int(std::lround(c.b + (110.0f - c.b) * blend)), 0, 255));
            c.a = 255;
        }
    }
    return c;
}

inline void rasterize(std::vector<Color>& pixels, const sim::Simulation& world, bool blobs,
                      unsigned frame, PixelWindow view, unsigned liquidFrame = 0, bool temperature = false, TemperatureScale scale = {}, bool incandescent = false, bool lifeView = false) {
    const auto [left, top, w, h, stride] = view;
    pixels.assign(std::size_t(w) * h, BLANK);
    if (w <= 0 || h <= 0) return;

    // Fast parallel chunk-culled rasterizer for overview zoom (stride > 1):
    // partitions output rows across worker lanes (disjoint writes, zero races)
    // and skips off-screen chunks and free-gas pixels via Region::materials!
    if (stride > 1) {
        struct VisRegion {
            int wx0, wy0;
            sim::ChunkGrid::Region r;
        };
        static std::vector<VisRegion> visible;
        visible.clear();
        const int maxX = left + w * stride;
        const int maxY = top + h * stride;
        auto collect = [&](const sim::ChunkGrid& layer) {
            if (!layer.occupiedCount()) return;
            layer.regions([&](const sim::ChunkGrid::Region& r) {
                if (!r.count) return;
                if (!temperature && r.gasCount == r.count) return; // pure gas chunk (rendered by drawGasAuras)
                const int wx0 = r.x + layer.offset.x;
                const int wy0 = r.y + layer.offset.y;
                if (wx0 + sim::ChunkGrid::ChunkSize <= left || wx0 >= maxX ||
                    wy0 + sim::ChunkGrid::ChunkSize <= top  || wy0 >= maxY) return;
                visible.push_back({wx0, wy0, r});
            });
        };
        collect(world.planetoid().grid.free);
        for (const auto& g : world.field().grids) collect(*g.local);
        if (visible.empty()) return;

        const auto& pool = world.particles();
        auto renderBand = [&](std::size_t, std::size_t rowBegin, std::size_t rowEnd) {
            const int bandMinY = top + int(rowBegin) * stride;
            const int bandMaxY = top + int(rowEnd) * stride;
            for (const auto& vr : visible) {
                if (vr.wy0 + sim::ChunkGrid::ChunkSize <= bandMinY || vr.wy0 >= bandMaxY) continue;
                const int jStart = std::max(0, bandMinY - vr.wy0);
                const int jEnd = std::min(sim::ChunkGrid::ChunkSize, bandMaxY - vr.wy0);
                for (int j = jStart; j < jEnd; ++j) {
                    const auto rowBits = vr.r.rows[j];
                    if (!rowBits) continue;
                    const int wy = vr.wy0 + j;
                    const int dstY = (wy - top) / stride;
                    if (dstY < int(rowBegin) || dstY >= int(rowEnd)) continue;
                    Color* dstRow = pixels.data() + std::size_t(dstY) * std::size_t(w);
                    for (auto bits = rowBits; bits; bits &= bits - 1) {
                        const int i = std::countr_zero(bits);
                        const int cellIdx = j * sim::ChunkGrid::ChunkSize + i;
                        const sim::Material mat = vr.r.materials[cellIdx];
                        if (!temperature && sim::isGas(mat) && !sim::isGasGiantGas(mat)) continue;
                        const int wx = vr.wx0 + i;
                        if (wx < left || wx >= maxX) continue;
                        const int dstX = (wx - left) / stride;
                        // 0.37.4 Skip redundant shading when this overview pixel is already opaque!
                        if (!lifeView && dstRow[dstX].a == 255) continue;
                        const auto* p = pool.get(vr.r.cells[cellIdx]);
                        if (!p) continue;
                        if (!temperature && sim::isGas(p->material) && !p->compressed) continue;
                        dstRow[dstX] = shadeParticlePixel(p, frame, liquidFrame, temperature, scale, incandescent, lifeView);
                    }
                }
            }
        };
        if (h >= 64 && visible.size() >= 6) {
            sim::threadPool().parallelFor(static_cast<std::size_t>(h), renderBand);
        } else {
            renderBand(0, 0, static_cast<std::size_t>(h));
        }
        return;
    }

    const auto& grid = world.planetoid().grid;
    for (auto handle : world.particles().activeHandles()) {
        const auto* p = world.particles().get(handle);
        if (!p) continue;
        const int x = p->x() - left, y = p->y() - top;
        if (x < -1 || y < -1 || x > w || y > h) continue;
        const Color c = shadeParticlePixel(p, frame, liquidFrame, temperature, scale, incandescent, lifeView);
        if (x >= 0 && x < w && y >= 0 && y < h) {
            auto& dst = pixels[y * w + x];
            if (sim::isGas(p->material) && !p->compressed && !temperature) {
                if (dst.a == 0) dst = c;
            } else {
                dst = c;
            }
        }
        if (temperature || !blobs || !sim::isLiquidLike(*p)) continue;
        for (int dy = -1; dy <= 1; ++dy) {
            if (y + dy < 0 || y + dy >= h) continue;
            for (int dx = -1; dx <= 1; ++dx) {
                if (x + dx < 0 || x + dx >= w || !grid.inBounds(p->x() + dx, p->y() + dy)) continue;
                auto& edge = pixels[(y + dy) * w + x + dx];
                blendEdge(edge,c,dx,dy);
            }
        }
    }
}
}
