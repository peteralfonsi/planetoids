#pragma once

#include "WorldPixels.hpp"
#include "ThreadPool.hpp"
#include <unordered_map>

namespace ui {

// Two planes in one texture. Drawing all fringes first keeps adjacent
// chunks and overlapping grids from painting halos over solid grains.
struct ChunkImage {
    static constexpr int Side = sim::ChunkGrid::ChunkSize + 2;
    static constexpr int Width = Side * 2;
    std::vector<Color> pixels;
    std::uint64_t version = 0;
    unsigned frame = 0, liquidFrame = 0;
    std::uint64_t thermalVersion = 0;
    bool temperature = false, incandescent = false, life = false;
    std::uint64_t glowSignature = 0;
    TemperatureScale scale{};
    bool animated = false, liquidAnimated = false, liquid = false, blobs = false;

    bool prepare(const sim::ChunkGrid::Region& r, const sim::ParticlePool& pool,
                 bool showBlobs, unsigned sparkle, unsigned accents, bool showTemperature=false, std::uint64_t heatVersion=0, TemperatureScale heatScale={}, bool showIncandescent=false, bool showLife=false) {
        bool glowChanged=false, signatureComputed=false;
        std::uint64_t nextSignature=0;
        if(showIncandescent && !showTemperature && (thermalVersion!=heatVersion || version!=r.version || !incandescent) && (r.hotThermal || glowSignature!=0)) {
            // Scan temperatures on a heat update, but only rebuild/upload a
            // tile when one of its quantized hot colors actually changes.
            signatureComputed=true;
            r.each([&](int x,int y,sim::ParticleHandle h) {
                const int bucket=blackbodyBucket(pool.get(h)->temperature);
                if(!bucket) return;
                std::uint64_t v=h^(std::uint64_t(unsigned(x))*0x9e3779b185ebca87ULL)
                    ^(std::uint64_t(unsigned(y))*0xc2b2ae3d27d4eb4fULL)^std::uint64_t(bucket)*0x165667b19e3779f9ULL;
                v^=v>>33; v*=0xff51afd7ed558ccdULL; v^=v>>33;
                nextSignature^=v;
            });
            glowChanged=nextSignature!=glowSignature;
        }
        const bool same=version==r.version && temperature==showTemperature && incandescent==showIncandescent && life==showLife &&
            (!showTemperature || (thermalVersion==heatVersion && scale==heatScale)) && !glowChanged &&
            (showTemperature || showLife || ((!animated || frame==sparkle) &&
            (!liquidAnimated || liquidFrame==accents) && (!liquid || blobs==showBlobs)));
        if(same) { thermalVersion=heatVersion; return false; }
        pixels.assign(Width * Side, BLANK);
        animated = liquidAnimated = liquid = false;
        version = r.version;
        frame = sparkle;
        liquidFrame = accents;
        blobs = showBlobs && !showTemperature && !showLife;
        temperature=showTemperature; incandescent=showIncandescent; life=showLife; thermalVersion=heatVersion; scale=heatScale;
        if(!showIncandescent || showTemperature) glowSignature=0;
        else if(signatureComputed) glowSignature=nextSignature;
        r.each([&](int x, int y, sim::ParticleHandle h) {
            const auto* p = pool.get(h);
            const float fireLife = (p->material == sim::Material::Fire && p->aux0 > 0)
                ? float(p->countdown) / float(p->aux0)
                : (p->material == sim::Material::Nova && p->aux0 == 1)
                ? std::clamp(float(p->countdown) / 54.f, 0.f, 0.98f)
                : (p->material == sim::Material::Frost && p->aux0 == 1)
                ? std::clamp(float(p->countdown) / 38.f, 0.f, 0.98f)
                : (p->material == sim::Material::Thermite && p->pendingReaction >= 0)
                ? std::clamp(float(p->countdown) / 70.f, 0.f, 0.98f) : 1.f;
            auto color = temperature ? scale.color(p->temperature) : grain(p->material,p->visualSeed,frame,liquidFrame,p->material==sim::Material::Bremsstrahlite && p->countdown==0,fireLife);
            if (!temperature && !showLife) {
                if (p->material == sim::Material::Leaf && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Kelp) {
                    static constexpr unsigned char KelpRGB[3][3] = {
                        {154, 192, 44},  // 0: golden-olive kelp
                        {64, 178, 134},  // 1: deep ocean-teal kelp
                        {186, 168, 48}   // 2: warm amber kelp
                    };
                    const auto& kc = KelpRGB[static_cast<unsigned>(p->aux1) % 3U];
                    const int v = int(p->visualSeed & 15U) - 8 + (p->aux0 == 1 ? 14 : 0);
                    color = {static_cast<unsigned char>(std::clamp(int(kc[0]) + v, 0, 255)),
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
                    color = {static_cast<unsigned char>(std::clamp(mr + v / 2, 0, 255)),
                             static_cast<unsigned char>(std::clamp(mg + v, 0, 255)),
                             static_cast<unsigned char>(std::clamp(mb + v / 2, 0, 255)), 255};
                } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Mold) {
                    static constexpr unsigned char MoldRGB[6][3] = {
                        {62, 168, 146}, {178, 198, 56}, {144, 96, 174},
                        {198, 118, 54}, {118, 206, 178}, {182, 92, 122}
                    };
                    const auto& mc = MoldRGB[static_cast<unsigned>(p->aux1) % 6U];
                    const int v = int(p->visualSeed & 15U) - 8;
                    color = {static_cast<unsigned char>(std::clamp((int(mc[0]) * 7 + int(color.r) * 3) / 10 + v, 0, 255)),
                             static_cast<unsigned char>(std::clamp((int(mc[1]) * 7 + int(color.g) * 3) / 10 + v, 0, 255)),
                             static_cast<unsigned char>(std::clamp((int(mc[2]) * 7 + int(color.b) * 3) / 10 + v, 0, 255)), 255};
                } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Yeast) {
                    const int v = int(p->visualSeed & 15U) - 8;
                    color = {static_cast<unsigned char>(std::clamp(238 + v / 2, 0, 255)),
                             static_cast<unsigned char>(std::clamp(212 + v / 2, 0, 255)),
                             static_cast<unsigned char>(std::clamp(132 + v / 2, 0, 255)), 255};
                } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) >= sim::SpeciesId::Methanogen &&
                           static_cast<sim::SpeciesId>(p->lifeSpecies) <= sim::SpeciesId::CoreEater &&
                           static_cast<sim::SpeciesId>(p->lifeSpecies) != sim::SpeciesId::DeepVine) {
                    const auto lc = sim::speciesSpec(static_cast<sim::SpeciesId>(p->lifeSpecies)).lifeViewColor;
                    const int v = int(p->visualSeed & 15U) - 8;
                    color = {static_cast<unsigned char>(std::clamp(int(lc.r) + v / 2, 0, 255)),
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
                        color = {148, 250, 206, 255};
                    } else if (pIdx == 7U && (p->visualSeed & 3U) == 0U) {
                        color = {234, 134, 142, 255};
                    } else {
                        const auto& pc = PetalRGB[pIdx];
                        const int v = int(p->visualSeed & 31U) - 16;
                        color = {static_cast<unsigned char>(std::clamp(int(pc[0]) + v, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(int(pc[1]) + v, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(int(pc[2]) + v, 0, 255)), 255};
                    }
                } else if (p->lifeId != 0 && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::Balloon) {
                    if (p->aux0 >= 1) {
                        static constexpr unsigned char BloonRGB[4][3] = {
                            {236, 46, 52},   // 0: Red
                            {46, 138, 246},  // 1: Blue
                            {48, 206, 86},   // 2: Green
                            {248, 218, 42}   // 3: Yellow
                        };
                        const auto& bc = BloonRGB[static_cast<unsigned>(p->aux1) & 3U];
                        if (p->aux0 == 2) {
                            color = {static_cast<unsigned char>((int(bc[0]) * 5 + 255 * 5) / 10),
                                     static_cast<unsigned char>((int(bc[1]) * 5 + 255 * 5) / 10),
                                     static_cast<unsigned char>((int(bc[2]) * 5 + 255 * 5) / 10), 255};
                        } else {
                            const int shade = (p->aux0 == 3) ? -28 : (int(p->visualSeed & 3U) - 2);
                            color = {static_cast<unsigned char>(std::clamp(int(bc[0]) + shade, 0, 255)),
                                     static_cast<unsigned char>(std::clamp(int(bc[1]) + shade, 0, 255)),
                                     static_cast<unsigned char>(std::clamp(int(bc[2]) + shade, 0, 255)), 255};
                        }
                    } else {
                        color = {224, 232, 242, 255};
                    }
                } else if (p->material == sim::Material::Leaf && static_cast<sim::SpeciesId>(p->lifeSpecies) == sim::SpeciesId::DeepVine) {
                    const int v = int(p->visualSeed & 15U) - 8;
                    color = {static_cast<unsigned char>(std::clamp(64 + v / 2, 0, 255)),
                             static_cast<unsigned char>(std::clamp(198 + v, 0, 255)),
                             static_cast<unsigned char>(std::clamp(142 + v / 2, 0, 255)), 255};
                } else if (p->material == sim::Material::Fungus && p->aux0 == 1) {
                    const int v = int(p->visualSeed & 15U) - 8;
                    const bool spot = (p->aux1 == 0 && (p->visualSeed % 7U) == 0U);
                    if (spot) {
                        color = {244, 238, 224, 255};
                    } else if (p->aux1 == 0) {
                        color = {static_cast<unsigned char>(std::clamp(198 + v, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(56 + v / 2, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(52 + v / 2, 0, 255)), 255};
                    } else if (p->aux1 == 1) {
                        color = {static_cast<unsigned char>(std::clamp(146 + v, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(98 + v / 2, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(64 + v / 2, 0, 255)), 255};
                    } else {
                        color = {static_cast<unsigned char>(std::clamp(218 + v, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(158 + v / 2, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(58 + v / 2, 0, 255)), 255};
                    }
                } else if (p->material == sim::Material::Fireworks && p->aux1 == 2) {
                    color = ColorFromHSV(float((p->aux0 % 360 + 360) % 360), 0.92f, 1.0f);
                } else if (p->material == sim::Material::Fireworks && p->aux1 == 3) {
                    color = {255, 248, 195, 255};
                } else if (p->material == sim::Material::Fireworks && p->aux1 == 1) {
                    color = {255, 224, 110, 255};
                } else if (p->material == sim::Material::Switch) {
                    const int v = int(p->visualSeed & 15U) - 8;
                    if (p->aux0 != 0) {
                        color = {static_cast<unsigned char>(std::clamp(58 + v / 2, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(214 + v, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(88 + v / 2, 0, 255)), 255};
                    } else {
                        color = {static_cast<unsigned char>(std::clamp(206 + v, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(56 + v / 2, 0, 255)),
                                 static_cast<unsigned char>(std::clamp(58 + v / 2, 0, 255)), 255};
                    }
                } else if (p->material == sim::Material::Platinum && p->aux1 > 0) {
                    color.r = static_cast<unsigned char>(std::min(255, int(color.r) + 28));
                    color.g = static_cast<unsigned char>(std::min(255, int(color.g) + 42));
                    color.b = static_cast<unsigned char>(std::min(255, int(color.b) + 55));
                } else if (p->material == sim::Material::Coral) {
                    // Alien Flare Coral: vibrant yellow/gold at root (aux0=0) -> hot pink/magenta at tips (aux0=4),
                    // with 6 distinct per-colony palettes and soft pulsation!
                    const int v = int(p->visualSeed & 15U) - 8;
                    struct CoralStop { float r0, g0, b0, r1, g1, b1; };
                    static constexpr CoralStop kPalettes[6] = {
                        {255.f, 226.f,  66.f, 252.f,  62.f, 154.f}, // bright gold -> hot pink
                        {255.f, 198.f,  52.f, 242.f,  56.f, 182.f}, // warm amber-yellow -> magenta-rose
                        {255.f, 242.f,  88.f, 255.f,  96.f, 136.f}, // lemon-gold -> coral-pink
                        {255.f, 182.f,  58.f, 232.f,  46.f, 164.f}, // sunset gold -> deep fuchsia
                        {255.f, 214.f,  80.f, 255.f, 108.f, 152.f}, // honey yellow -> salmon-pink
                        {255.f, 234.f,  98.f, 255.f,  72.f, 190.f}, // solar yellow -> neon pink
                    };
                    const auto& pal = kPalettes[p->lifeId % 6U];
                    const float tipT = std::clamp(float(p->aux0) * 0.25f, 0.0f, 1.0f);
                    const float br = pal.r0 + (pal.r1 - pal.r0) * tipT;
                    const float bg = pal.g0 + (pal.g1 - pal.g0) * tipT;
                    const float bb = pal.b0 + (pal.b1 - pal.b0) * tipT;
                    const float pulse = 0.5f + 0.5f * std::sin(float(frame) * 0.09f + float(p->lifeId % 17U) * 0.7f + float(p->aux0) * 0.55f);
                    const float lift = 0.24f * pulse;
                    color = {
                        static_cast<unsigned char>(std::clamp(int(std::lround(br + (255.f - br) * lift)) + v / 2, 0, 255)),
                        static_cast<unsigned char>(std::clamp(int(std::lround(bg + (255.f - bg) * lift)) + v / 2, 0, 255)),
                        static_cast<unsigned char>(std::clamp(int(std::lround(bb + (255.f - bb) * lift)) + v / 2, 0, 255)),
                        255
                    };
                } else if (p->material == sim::Material::Starstuff) {
                    const int v = int(p->visualSeed & 15U) - 8;
                    if (p->aux1 == static_cast<int>(sim::StarFuel::Iron)) {
                        // Dead Iron-core ash: dark charcoal-crimson with faint smoldering ember flicker
                        const float smolder = 0.5f + 0.5f * std::sin(float(frame) * 0.08f + float(p->visualSeed % 29U) * 0.5f);
                        color = {
                            static_cast<unsigned char>(std::clamp(58 + v / 2 + int(std::lround(18.f * smolder)), 0, 255)),
                            static_cast<unsigned char>(std::clamp(26 + v / 3 + int(std::lround(6.f * smolder)), 0, 255)),
                            static_cast<unsigned char>(std::clamp(30 + v / 3, 0, 255)),
                            255
                        };
                    } else {
                        // Temperature-driven stellar color ramp: red -> orange -> yellow -> white -> blue-white,
                        // with sparse Neutronium-style brighter flare pulses & subtle darkening on heavier shells!
                        struct Stop { float t; float r, g, b; };
                        static constexpr Stop Stops[] = {
                            {  900.f, 196.f,  44.f,  26.f}, // dim red ember
                            { 1800.f, 244.f,  94.f,  34.f}, // red-orange dwarf
                            { 3200.f, 252.f, 168.f,  52.f}, // orange-amber
                            { 4800.f, 255.f, 232.f, 118.f}, // golden yellow
                            { 6500.f, 252.f, 250.f, 238.f}, // solar white
                            { 8500.f, 178.f, 218.f, 255.f}  // blue-white giant
                        };
                        const float tc = p->temperature;
                        float br = Stops[0].r, bg = Stops[0].g, bb = Stops[0].b;
                        if (tc >= Stops[5].t) {
                            br = Stops[5].r; bg = Stops[5].g; bb = Stops[5].b;
                        } else if (tc > Stops[0].t) {
                            for (int si = 0; si < 5; ++si) {
                                if (tc <= Stops[si + 1].t) {
                                    const float u = (tc - Stops[si].t) / (Stops[si + 1].t - Stops[si].t);
                                    br = Stops[si].r + (Stops[si + 1].r - Stops[si].r) * u;
                                    bg = Stops[si].g + (Stops[si + 1].g - Stops[si].g) * u;
                                    bb = Stops[si].b + (Stops[si + 1].b - Stops[si].b) * u;
                                    break;
                                }
                            }
                        }
                        // Slight dimming for heavier inner shells (C/O/Si) so onion layers are subtly visible
                        const float shellDim = (p->aux1 >= 3) ? (1.0f - 0.08f * float(p->aux1 - 2)) : 1.0f;
                        br *= shellDim; bg *= shellDim; bb *= shellDim;
                        const float wave = std::sin(float(frame) * 0.065f + float(p->visualSeed % 47U) * 0.42f);
                        const float flare = (wave > 0.72f) ? ((wave - 0.72f) / 0.28f) : 0.0f;
                        const float lift = 0.62f * flare;
                        color = {
                            static_cast<unsigned char>(std::clamp(int(std::lround(br + (255.f - br) * lift)) + v / 2, 0, 255)),
                            static_cast<unsigned char>(std::clamp(int(std::lround(bg + (255.f - bg) * lift)) + v / 2, 0, 255)),
                            static_cast<unsigned char>(std::clamp(int(std::lround(bb + (255.f - bb) * lift)) + v / 2, 0, 255)),
                            255
                        };
                    }
                }
            }
            if (showLife) {
                if (p->lifeId != 0) {
                    const auto lc = sim::speciesSpec(static_cast<sim::SpeciesId>(p->lifeSpecies)).lifeViewColor;
                    color = {lc.r, lc.g, lc.b, 255};
                } else {
                    const auto g = static_cast<unsigned char>(std::clamp(int(0.22f * color.r + 0.44f * color.g + 0.08f * color.b), 24, 150));
                    color = {g, g, g, color.a};
                }
            } else if (!temperature && p->compressed) {
                color.r = static_cast<unsigned char>(color.r * 0.85f);
                color.g = static_cast<unsigned char>(color.g * 0.85f);
                color.b = static_cast<unsigned char>(color.b * 0.92f);
                color.a = 255;
            } else if (!temperature && p->solidGroup != 0) {
                const int lx = x - r.x, ly = y - r.y;
                auto sameGroup = [&](int nx, int ny) {
                    if (nx < 0 || ny < 0 || nx >= sim::ChunkGrid::ChunkSize || ny >= sim::ChunkGrid::ChunkSize) return true;
                    const auto nh = r.cells[ny * sim::ChunkGrid::ChunkSize + nx];
                    const auto* np = nh ? pool.get(nh) : nullptr;
                    return np && np->solidGroup == p->solidGroup;
                };
                const bool edge = !sameGroup(lx + 1, ly) || !sameGroup(lx - 1, ly) ||
                                  !sameGroup(lx, ly + 1) || !sameGroup(lx, ly - 1);
                if (edge) {
                    color.r = static_cast<unsigned char>(color.r * 0.78f);
                    color.g = static_cast<unsigned char>(color.g * 0.78f);
                    color.b = static_cast<unsigned char>(color.b * 0.82f);
                } else {
                    color.r = static_cast<unsigned char>(std::min(255, int(color.r) + 10));
                    color.g = static_cast<unsigned char>(std::min(255, int(color.g) + 10));
                    color.b = static_cast<unsigned char>(std::min(255, int(color.b) + 10));
                }
                color.a = 255;
            }
            if(showIncandescent && !temperature && !showLife && p->material!=sim::Material::Fire && p->material!=sim::Material::Starstuff && p->material!=sim::Material::Coral) color=blackbodyTint(color,p->temperature);
            if (!temperature && !showLife && p->sparkStrength > 0.0f) {
                const float f = std::clamp(p->sparkStrength / 100.0f, 0.25f, 1.0f);
                const float blend = 0.35f + 0.58f * f;
                color.r = static_cast<unsigned char>(std::clamp(int(std::lround(color.r + (255.0f - color.r) * blend)), 0, 255));
                color.g = static_cast<unsigned char>(std::clamp(int(std::lround(color.g + (242.0f - color.g) * blend)), 0, 255));
                color.b = static_cast<unsigned char>(std::clamp(int(std::lround(color.b + (110.0f - color.b) * blend)), 0, 255));
                color.a = 255;
            }
            const int at = (y-r.y+1)*Width + x-r.x+1;
            pixels[at+Side] = color;
            animated |= (p->sparkStrength > 0.0f) || p->material == sim::Material::Switch || p->material == sim::Material::Starstuff || p->material == sim::Material::Coral || (p->material == sim::Material::Platinum && p->aux1 > 0) || p->material == sim::Material::Adamantite || p->material == sim::Material::Quartz || p->material == sim::Material::Glass || p->material == sim::Material::Obsidian || p->material == sim::Material::Iridium || p->material == sim::Material::Osmium || p->material == sim::Material::Fire || p->material == sim::Material::Plasma || p->material == sim::Material::Nova || p->material == sim::Material::Frost || p->material == sim::Material::Gallium || p->material == sim::Material::Calorite || p->material == sim::Material::Brimstone || p->material == sim::Material::Dest || p->material == sim::Material::ChaffBomb || p->material == sim::Material::Chaff || p->material == sim::Material::Flashbang || p->material == sim::Material::Chronite || p->material == sim::Material::CosmicDust || p->material == sim::Material::Strangelet || sim::isAntimatter(p->material);
            if (!sim::isLiquidLike(*p)) return;
            liquid = true;
            liquidAnimated |= (accents > 0) || ((p->visualSeed % 5) == 0);
            if (!blobs) return;
            for (int dy=-1; dy<=1; ++dy)
                for (int dx=-1; dx<=1; ++dx)
                    if (dx || dy) blendEdge(pixels[at+dy*Width+dx],color,dx,dy);
        });
        return true;
    }
};

class ChunkRenderer {
    struct Tile {
        ChunkImage image;
        Texture2D texture{};
        Vector2 pos{};
        bool visible = false;
    };
    std::unordered_map<std::uint64_t,Tile> tiles;
public:
    void prepare(const sim::Simulation& world, PixelWindow view, bool blobs, unsigned sparkle, unsigned accents, bool interpolate, bool temperature=false, TemperatureScale scale={}, bool incandescent=false, bool lifeView=false) {
        struct Task {
            ChunkImage* image;
            sim::ChunkGrid::Region region;
        };
        static std::vector<Task> tasks;
        tasks.clear();
        auto visit = [&](const sim::ChunkGrid& layer, sim::Vec2 offset) {
            layer.regions([&](const sim::ChunkGrid::Region& r) {
                const int x = layer.offset.x+r.x-1, y = layer.offset.y+r.y-1;
                if (!r.count || x+ChunkImage::Side <= view.left || y+ChunkImage::Side <= view.top ||
                    x >= view.left+view.width || y >= view.top+view.height) return;
                auto& tile = tiles[r.id];
                tile.visible = true;
                tile.pos = {x+offset.x,y+offset.y};
                tasks.push_back({&tile.image, r});
            });
        };
        visit(world.planetoid().grid.free,{});
        for (const auto& g : world.field().grids) visit(*g.local,interpolate ? g.displayOffset() : sim::Vec2{});
        const auto& pool = world.particles();
        const auto heatVer = world.thermalRevision();
        if (tasks.size() >= 6) {
            sim::threadPool().parallelFor(tasks.size(), [&](std::size_t, std::size_t b, std::size_t e) {
                for (std::size_t i = b; i < e; ++i) {
                    tasks[i].image->prepare(tasks[i].region, pool, blobs, sparkle, accents, temperature, heatVer, scale, incandescent, lifeView);
                }
            });
        } else {
            for (const auto& t : tasks) {
                t.image->prepare(t.region, pool, blobs, sparkle, accents, temperature, heatVer, scale, incandescent, lifeView);
            }
        }
    }

    void upload() {
        std::erase_if(tiles, [](const auto& pair) {
            if (pair.second.visible) return false;
            UnloadTexture(pair.second.texture);
            return true;
        });
        for (auto& [id,tile] : tiles) {
            tile.visible = false;
            auto& pixels = tile.image.pixels;
            if (pixels.empty()) continue;
            if (tile.texture.id) UpdateTexture(tile.texture,pixels.data());
            else {
                tile.texture = LoadTextureFromImage({pixels.data(),ChunkImage::Width,ChunkImage::Side,
                                                    1,PIXELFORMAT_UNCOMPRESSED_R8G8B8A8});
                SetTextureFilter(tile.texture,TEXTURE_FILTER_POINT);
            }
            pixels.clear();
        }
    }

    void draw(Color tint) const {
        constexpr float side = ChunkImage::Side;
        for (bool halo : {true,false})
            for (const auto& [id,tile] : tiles) {
                if (halo && !(tile.image.liquid && tile.image.blobs)) continue;
                DrawTextureRec(tile.texture,{halo ? 0.f : side,0,side,side},tile.pos,tint);
            }
    }

    void clear() {
        for (const auto& [id,tile] : tiles) UnloadTexture(tile.texture);
        tiles.clear();
    }
};
}
