#pragma once
#include "Palette.hpp"
#include "BlackbodyGlow.hpp"
#include <vector>

namespace ui {
constexpr int WorldSide = 10 * 1024;

// Shared scale for both renderers. Endpoints can be adjusted independently.
struct TemperatureScale {
    float minimum=sim::MinTemperature, maximum=sim::MaxTemperature;
    bool operator==(const TemperatureScale&) const = default;
    float position(float value) const {
        const float lo=std::min(minimum,maximum-1), hi=std::max(maximum,lo+1);
        const float a=std::clamp(-100.f,lo,hi), b=std::clamp(200.f,a,hi);
        value=std::clamp(value,lo,hi);
        if(value<a && a>lo) return .2f*(value-lo)/(a-lo);
        if(value<=b && b>a) return .2f+.6f*(value-a)/(b-a);
        if(hi<=b) return 1.f;
        return .8f+.2f*std::log1p((value-b)/250.f)/std::log1p((hi-b)/250.f);
    }
    float valueAt(float position) const {
        const float lo=std::min(minimum,maximum-1),hi=std::max(maximum,lo+1);
        const float a=std::clamp(-100.f,lo,hi),b=std::clamp(200.f,a,hi);
        const float t=std::clamp(position,0.f,1.f);
        if(t<.2f) return std::lerp(lo,a,t/.2f);
        if(t<.8f) return std::lerp(a,b,(t-.2f)/.6f);
        return b+250.f*std::expm1((t-.8f)/.2f*std::log1p((hi-b)/250.f));
    }
    Color color(float value) const {
        constexpr Color stops[]={{148,0,211,255},{0,0,255,255},{0,255,255,255},
                                 {0,255,0,255},{255,255,0,255},{255,0,0,255},{255,0,255,255}};
        const float p=std::clamp(position(value)*6.f,0.f,6.f);
        const int i=std::min(int(p),5);
        const float f=p-i;
        auto blend=[&](unsigned char a,unsigned char b) { return static_cast<unsigned char>(std::lround(a+(b-a)*f)); };
        return {blend(stops[i].r,stops[i+1].r),blend(stops[i].g,stops[i+1].g),blend(stops[i].b,stops[i+1].b),255};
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

inline void rasterize(std::vector<Color>& pixels, const sim::Simulation& world, bool blobs,
                      unsigned frame, PixelWindow view, unsigned liquidFrame = 0, bool temperature = false, TemperatureScale scale = {}, bool incandescent = false, bool lifeView = false) {
    const auto& grid = world.planetoid().grid;
    const auto [left, top, w, h, stride] = view;
    pixels.assign(std::size_t(w) * h, BLANK);
    for (auto handle : world.particles().activeHandles()) {
        const auto* p = world.particles().get(handle);
        if (!p) continue;
        const int x = p->x() - left, y = p->y() - top;
        if (x < -1 || y < -1 || x > w * stride || y > h * stride) continue;
        const float fireLife = (p->material == sim::Material::Fire && p->aux0 > 0)
            ? float(p->countdown) / float(p->aux0) : 1.f;
        Color c = temperature ? scale.color(p->temperature) : grain(p->material, p->visualSeed, frame, liquidFrame, p->material==sim::Material::Bremsstrahlite && p->countdown==0, fireLife);
        if (!temperature && !lifeView) {
            if (p->material == sim::Material::Leaf && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Kelp) {
                const int v = int(p->visualSeed & 15U) - 8;
                c = {static_cast<unsigned char>(std::clamp(154 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(192 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(44 + v / 2, 0, 255)), 255};
            } else if (p->material == sim::Material::Leaf && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Moss) {
                const int v = int(p->visualSeed & 15U) - 8;
                c = {static_cast<unsigned char>(std::clamp(40 + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(134 + v, 0, 255)),
                     static_cast<unsigned char>(std::clamp(64 + v / 2, 0, 255)), 255};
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
                       static_cast<sim::SpeciesId>(p->lifeSpecies) != sim::SpeciesId::DeepVine) {
                const auto lc = sim::speciesSpec(static_cast<sim::SpeciesId>(p->lifeSpecies)).lifeViewColor;
                const int v = int(p->visualSeed & 15U) - 8;
                c = {static_cast<unsigned char>(std::clamp(int(lc.r) + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(int(lc.g) + v / 2, 0, 255)),
                     static_cast<unsigned char>(std::clamp(int(lc.b) + v / 2, 0, 255)), 255};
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
            if(incandescent && !temperature && p->material!=sim::Material::Fire) c=blackbodyTint(c,p->temperature);
        }
        if (x >= 0 && x < w * stride && y >= 0 && y < h * stride) {
            auto& dst = pixels[(y / stride) * w + x / stride];
            if (sim::isGas(p->material) && !p->compressed && !temperature) {
                // When zoomed out, let free gas render primarily through drawGasAuras
                // instead of stamping opaque pixels over whole stride blocks.
                if (stride == 1 && dst.a == 0) dst = c;
            } else {
                dst = c;
            }
        }
        // At overview scale a one-cell halo is smaller than a texel.
        if (temperature || !blobs || stride > 1 || !sim::isLiquidLike(*p)) continue;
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
