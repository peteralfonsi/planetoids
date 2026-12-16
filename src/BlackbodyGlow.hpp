#pragma once
#include "Types.hpp"
#include "raylib.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace ui {
struct BlackbodyGlow {
    Color color{};
    float intensity=0;
    float radius=0;
};

// Approximate the integrated visible blackbody spectrum, rather than using
// the peak wavelength. RGB stops follow the blackbody color progression;
// screen gamut and brightness are intentionally artist-tuned.
// https://www.gerardharbers.com/cie_book/illuminants/blackbody.html
inline BlackbodyGlow blackbodyGlow(float celsius) {
    if(!std::isfinite(celsius) || celsius<=525.f) return {};
    struct Stop { float kelvin; Color color; };
    constexpr Stop stops[]={{798.15f,{255,22,0,255}},{1000,{255,56,0,255}},
        {1500,{255,108,0,255}},{2000,{255,137,18,255}},{3000,{255,177,110,255}},
        {4000,{255,205,166,255}},{5500,{255,238,221,255}},{6500,{255,255,255,255}},
        {10000,{255,255,255,255}}};
    const float kelvin=std::clamp(celsius+273.15f,stops[0].kelvin,stops[8].kelvin);
    int index=0;
    while(index<7 && kelvin>stops[index+1].kelvin) ++index;
    const float t=std::clamp((kelvin-stops[index].kelvin)/(stops[index+1].kelvin-stops[index].kelvin),0.f,1.f);
    auto channel=[&](unsigned char a,unsigned char b) { return static_cast<unsigned char>(std::lround(std::lerp(float(a),float(b),t))); };
    Color color{channel(stops[index].color.r,stops[index+1].color.r),
                channel(stops[index].color.g,stops[index+1].color.g),
                channel(stops[index].color.b,stops[index+1].color.b),255};
    // The former maximum halo (intensity 1, radius 8) is reached at 5000 C.
    // Keep increasing above that point so the hottest material blooms further.
    const float level=std::clamp((celsius-525.f)/(5000.f-525.f),0.f,
                                 (sim::MaxTemperature-525.f)/(5000.f-525.f));
    const float intensity=std::sqrt(level);
    return {color,intensity,1.f+7.f*intensity};
}

// A second, inner halo supplies additional brightness once the main halo
// approaches the display's maximum opacity.
inline float blackbodyAuraOpacity(float intensity) { return std::clamp(.85f*intensity,0.f,1.f); }
inline float blackbodyAuraExtraOpacity(float intensity) { return std::clamp((intensity-1.f)*.35f,0.f,1.f); }

// Quantizing only the cached surface tint limits texture updates for tiny
// temperature changes. The 525 C threshold itself remains exact.
inline int blackbodyBucket(float celsius) {
    return celsius>525.f ? 1+int(std::min(celsius,sim::MaxTemperature)-525.f)/32 : 0;
}
inline Color blackbodyTint(Color base,float celsius) {
    const int bucket=blackbodyBucket(celsius);
    if(!bucket) return base;
    // Surface temperatures already use discrete buckets. Calculate their
    // spectra once instead of repeating the interpolation and square root
    // for every hot grain whenever a tile is rebuilt.
    constexpr int count=1+int(sim::MaxTemperature-525.f)/32+1;
    static const auto colors=[] {
        std::array<BlackbodyGlow,count> values{};
        for(int i=1;i<count;++i)
            values[i]=blackbodyGlow(std::min(sim::MaxTemperature,525.f+(i-.5f)*32.f));
        return values;
    }();
    const auto& glow=colors[bucket];
    const float blend=std::min(.95f,glow.intensity*.95f);
    auto mix=[&](unsigned char a,unsigned char b) { return static_cast<unsigned char>(std::lround(std::lerp(float(a),float(b),blend))); };
    return {mix(base.r,glow.color.r),mix(base.g,glow.color.g),mix(base.b,glow.color.b),base.a};
}
}
