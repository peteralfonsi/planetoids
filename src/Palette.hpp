#pragma once
#include "ElementDescriptions.hpp"
#include "Life.hpp"
#include "Simulation.hpp"
#include "raylib.h"
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace ui {
constexpr int Sidebar = 228;
constexpr int DescBarHeight = 18;
constexpr int Strip = 94;
constexpr int Tile = 88;
constexpr int TileHeight = 20;
constexpr int TileFont = 18;
constexpr int TileRows = 3;
constexpr int TileRowGap = 4;
constexpr int Pitch = Tile + 8;
constexpr Color Panel{21, 25, 36, 255};
constexpr Color PanelEdge{49, 58, 76, 255};
constexpr Color TextMain{236, 241, 250, 255};
constexpr Color TextMuted{163, 177, 199, 255};
constexpr Color Accent{115, 207, 255, 255};
inline Font font;

inline int width(const char* text, int size = 21) {
    return static_cast<int>(MeasureTextEx(font, text, size, 1).x);
}
inline void label(const char* text, int x, int y, Color color = TextMain, int size = 21) {
    DrawTextEx(font, text, {float(x), float(y)}, size, 1, color);
}

inline Color chronitePulseColor(unsigned frame, int variation = 0) {
    // Slow ~4.5-second smooth cycle: bright blue -> deep blue -> purple -> bright blue
    const float phase = std::fmod(float(frame) / 108.0f, 1.0f);
    const float seg = phase * 3.0f;
    const int idx = std::min(2, int(seg));
    const float u = seg - float(idx);
    const float s = 0.5f - 0.5f * std::cos(u * 3.14159265f);
    constexpr float stops[3][3] = {
        { 72.f, 200.f, 255.f }, // bright blue
        { 42.f,  72.f, 224.f }, // deep blue
        {164.f,  68.f, 248.f }  // purple
    };
    const int next = (idx + 1) % 3;
    const int r = std::clamp(int(std::lround(stops[idx][0] + (stops[next][0] - stops[idx][0]) * s)) + variation, 0, 255);
    const int g = std::clamp(int(std::lround(stops[idx][1] + (stops[next][1] - stops[idx][1]) * s)) + variation, 0, 255);
    const int b = std::clamp(int(std::lround(stops[idx][2] + (stops[next][2] - stops[idx][2]) * s)) + variation / 2, 0, 255);
    return Color{static_cast<unsigned char>(r), static_cast<unsigned char>(g), static_cast<unsigned char>(b), 255};
}

inline Color grain(sim::Material material, unsigned seed, unsigned frame, unsigned liquidFrame = 0, bool inert=false, float fireLife=1.f) {
    unsigned x = seed;
    x ^= x >> 16U;
    x *= 0x7feb352dU;
    x ^= x >> 15U;
    x *= 0x846ca68bU;
    x ^= x >> 16U;
    int v = static_cast<int>(x % 31U) - 15;
    if (liquidFrame > 0 && sim::isLiquid(material)) {
        // Subtle slow color drift within each liquid's existing [-15, +15] shade range (~5-9 s cycle)
        // to suggest gentle internal motion even in settled pools and oceans.
        const float phase = float(x & 1023U) * (6.2831853f / 1024.0f);
        const float freq  = 0.14f + float((x >> 10U) & 7U) * 0.018f;
        v = std::clamp(int(std::lround(14.0f * std::sin(float(liquidFrame) * freq + phase))), -15, 15);
    }
    auto rgb = [](int r, int g, int b) {
        return Color{static_cast<unsigned char>(r), static_cast<unsigned char>(g),
                     static_cast<unsigned char>(b), 255};
    };
    auto rgba = [](int r, int g, int b, int a) {
        return Color{static_cast<unsigned char>(r), static_cast<unsigned char>(g),
                     static_cast<unsigned char>(b), static_cast<unsigned char>(a)};
    };
    switch (material) {
        case sim::Material::Iridium: {
            if((x+frame*7)%37<5) {
                constexpr Color rainbow[]={{255,105,175,255},{110,215,255,255},{255,224,110,255},
                                           {170,255,170,255},{218,170,255,255}};
                return rainbow[(x/29+frame/3)%5];
            }
            return rgb(137+v,126+v,151+v);
        }
        case sim::Material::Osmium: {
            const int shine=(x+frame*5)%61<3 ? 90 : 0;
            return rgb(100+v+shine,119+v+shine,139+v+shine);
        }
        case sim::Material::Lead: return rgb(68+v,75+v,89+v);
        case sim::Material::Sulfur: return rgb(213+v,190+v,59+v/2);
        case sim::Material::Cryolite: return rgb(190+v/2,215+v/2,235+v/2);
        case sim::Material::Calorite: {
            const int ember = int(std::lround(14.f * std::sin((frame * 0.22f) + float(x % 31U))));
            return rgb(std::clamp(202 + v + ember, 0, 255),
                       std::clamp(68 + v / 2 + ember / 2, 0, 255),
                       std::clamp(34 + v / 2, 0, 255));
        }
        case sim::Material::Brimstone: {
            // Deep graphite-bronze volcanic ore with occasional subtle amber veins (toned-down sparkle).
            const float wave = 0.5f + 0.5f * std::sin(float(frame) * 0.08f + float(x % 29U) * 0.5f);
            const bool vein = ((x + frame) % 79U) == 0U;
            if (vein) return rgb(245, int(std::lround(188.f + 26.f * wave)), int(std::lround(84.f + 32.f * wave)));
            return rgb(std::clamp(112 + v + int(std::lround(20.f * wave)), 0, 255),
                       std::clamp(86 + v / 2 + int(std::lround(14.f * wave)), 0, 255),
                       std::clamp(58 + v / 2, 0, 255));
        }
        case sim::Material::Dest: {
            // Iconic deep crimson Powder Toy DEST with angry scarlet-gold shimmer.
            const bool spark = ((x + frame * 7U) % 19U) < 2U;
            if (spark) return rgb(255, 130, 48);
            return rgb(std::clamp(205 + v, 0, 255), std::clamp(22 + v / 3, 0, 255), std::clamp(26 + v / 3, 0, 255));
        }
        case sim::Material::Fireworks: {
            // Bright tangerine-orange pyrotechnic powder (embers override color with rainbow HSV!).
            return rgb(std::clamp(245 + v / 2, 0, 255), std::clamp(124 + v, 0, 255), std::clamp(28 + v / 2, 0, 255));
        }
        case sim::Material::ChaffBomb: {
            // Metallic olive-steel canister powder with subtle silver flecks.
            const bool fleck = ((x + frame * 3U) % 17U) == 0U;
            if (fleck) return rgb(225, 232, 240);
            return rgb(std::clamp(126 + v, 0, 255), std::clamp(138 + v, 0, 255), std::clamp(112 + v, 0, 255));
        }
        case sim::Material::Chaff: {
            // Shimmering iridescent metallic foil strips!
            const int glint = ((x + frame * 9U) % 11U) < 3U ? 65 : 0;
            const int hue = int((x * 19U + frame * 13U) % 3U);
            const int rTint = hue == 0 ? 18 : 0;
            const int gTint = hue == 1 ? 18 : 0;
            const int bTint = hue == 2 ? 22 : 0;
            return rgb(std::clamp(178 + v + glint + rTint, 0, 255),
                       std::clamp(186 + v + glint + gTint, 0, 255),
                       std::clamp(198 + v + glint + bTint, 0, 255));
        }
        case sim::Material::Cluster: {
            // Majority vibrant orange with occasional crimson-red flecks.
            const bool redFleck = ((x % 9U) < 2U);
            return redFleck ? rgb(std::clamp(218 + v / 2, 0, 255), std::clamp(44 + v / 3, 0, 255), std::clamp(34 + v / 3, 0, 255))
                            : rgb(std::clamp(236 + v / 2, 0, 255), std::clamp(124 + v, 0, 255), std::clamp(26 + v / 2, 0, 255));
        }
        case sim::Material::Flashbang: {
            // Crisp chalk-white / electric-cyan photobomb powder.
            const bool pulse = ((x + frame * 5U) % 19U) < 3U;
            if (pulse) return rgb(155, 248, 255);
            return rgb(std::clamp(228 + v / 2, 0, 255), std::clamp(238 + v / 2, 0, 255), std::clamp(245 + v / 2, 0, 255));
        }
        case sim::Material::Plutonium: {
            // Fissile blue-green radioactive powder with a subtle eerie teal-mint shimmer.
            const float wave = 0.5f + 0.5f * std::sin(float(frame) * 0.09f + float(x % 31U) * 0.45f);
            const bool glint = ((x + frame) % 67U) == 0U;
            if (glint) return rgb(118, 244, 214);
            return rgb(std::clamp(34 + v / 2 + int(std::lround(14.f * wave)), 0, 255),
                       std::clamp(152 + v + int(std::lround(26.f * wave)), 0, 255),
                       std::clamp(142 + v + int(std::lround(22.f * wave)), 0, 255));
        }
        case sim::Material::Neutronium: {
            // Ultra-dense degenerate matter: pulsing electric blue-white shimmer!
            const float pulse = 0.5f + 0.5f * std::sin(float(frame) * 0.14f + float(x % 23U) * 0.35f);
            return rgb(std::clamp(115 + v / 2 + int(std::lround(115.f * pulse)), 0, 255),
                       std::clamp(185 + v / 2 + int(std::lround(65.f * pulse)), 0, 255),
                       std::clamp(242 + v / 3 + int(std::lround(13.f * pulse)), 0, 255));
        }
        case sim::Material::Starstuff: {
            // Stellar plasma tile preview (warm orange-gold with sparse bright flare pulses).
            const float wave = std::sin(float(frame) * 0.065f + float(x % 47U) * 0.42f);
            const float flare = (wave > 0.72f) ? ((wave - 0.72f) / 0.28f) : 0.0f;
            return rgb(std::clamp(248 + v / 3 + int(std::lround(7.f * flare)), 0, 255),
                       std::clamp(178 + v / 2 + int(std::lround(74.f * flare)), 0, 255),
                       std::clamp(58 + v / 2 + int(std::lround(165.f * flare)), 0, 255));
        }
        case sim::Material::Coral: {
            // Alien pink-to-yellow pulsating Flare Coral!
            const float pulse = 0.5f + 0.5f * std::sin(float(frame) * 0.09f + float(x % 19U) * 0.45f);
            return rgb(std::clamp(250 + v / 3, 0, 255),
                       std::clamp(112 + v / 2 + int(std::lround(108.f * pulse)), 0, 255),
                       std::clamp(168 + v / 2 - int(std::lround(88.f * pulse)), 0, 255));
        }
        case sim::Material::CoralFragment: {
            // Glowing pink-coral stellar seed fragment
            const float shimmer = 0.5f + 0.5f * std::sin(float(frame) * 0.11f + float(x % 13U) * 0.6f);
            return rgb(252,
                       std::clamp(130 + v / 2 + int(std::lround(60.f * shimmer)), 0, 255),
                       std::clamp(172 + v / 2 - int(std::lround(50.f * shimmer)), 0, 255));
        }
        case sim::Material::Lightning: {
            // Blinding electric white-blue arc with rapid crackle flicker!
            const bool crackle = ((x + frame * 13U) % 5U) < 3U;
            return crackle ? rgb(252, 254, 255) : rgb(175, 228, 255);
        }
        // Gases render as low-opacity core pixels paired with soft radial auras.
        case sim::Material::Steam: return rgba(156+v/2,204+v/2,245+v/3,78);
        case sim::Material::Fog:   return rgba(226+v/3,234+v/3,246+v/4,132);
        case sim::Material::Conduit: {
            // Insulated dark teal-copper conduit with subtle warm metallic flecks
            const bool fleck = ((x * 7U) % 13U) == 0U;
            return fleck ? rgb(196 + v / 2, 148 + v / 2, 86 + v / 3)
                         : rgb(46 + v / 2, 118 + v, 132 + v);
        }
        case sim::Material::TeslaCoil: {
            // Copper-wound indigo-steel coil with faint electric blue-violet sheen
            const int stripe = ((x * 3U) % 7U) < 2 ? 22 : 0;
            const int shimmer = ((frame + x * 11U) % 41U) < 2 ? 32 : 0;
            return rgb(92 + v / 2 + stripe, 84 + v / 2 + shimmer / 2, 154 + v + shimmer);
        }
        case sim::Material::Battery: {
            // Matte zinc-charcoal power cell with lime-amber electrolytic glint
            const bool glint = ((x * 5U) % 11U) == 0U;
            return glint ? rgb(176 + v / 2, 214 + v / 2, 76 + v / 3)
                         : rgb(72 + v / 2, 92 + v / 2, 82 + v / 2);
        }
        case sim::Material::Electrode: {
            // Graphite-violet plasma terminal with bright magenta spark flecks
            const int sh = ((frame + x * 7U) % 37U) < 2 ? 42 : 0;
            return rgb(118 + v / 2 + sh, 74 + v / 2 + sh / 2, 152 + v + sh);
        }
        case sim::Material::PressurePlate: {
            // Brushed bronze-slate sensor pad with amber contact lines
            const bool rib = ((x * 3U) % 5U) == 0U;
            return rib ? rgb(188 + v / 2, 146 + v / 2, 76 + v / 3)
                       : rgb(104 + v / 2, 98 + v / 2, 88 + v / 2);
        }
        case sim::Material::Beacon: {
            // Turquoise-teal animal transceiver with gentle pulse
            const int pulse = ((frame / 3U + x * 5U) % 29U) < 3 ? 28 : 0;
            return rgb(56 + v / 2 + pulse / 2, 174 + v + pulse, 154 + v + pulse);
        }
        case sim::Material::Emitter: {
            // Laser-emerald optics housing with bright aperture glints
            const bool lens = ((x * 9U) % 13U) < 2;
            return lens ? rgb(120 + v, 244, 158 + v / 2)
                        : rgb(58 + v / 2, 112 + v / 2, 84 + v / 2);
        }
        case sim::Material::SolarCell: {
            // Deep photovoltaic sapphire-blue silicon grid
            const bool gridLine = ((x * 3U) % 8U) == 0U;
            return gridLine ? rgb(132 + v / 2, 174 + v / 2, 224 + v / 3)
                            : rgb(28 + v / 2, 58 + v / 2, 134 + v);
        }
        case sim::Material::TempSensor: {
            // Thermometer crimson-steel casing with mercury silver glint
            const bool merc = ((x * 5U) % 9U) == 0U;
            return merc ? rgb(212 + v / 2, 218 + v / 2, 226 + v / 2)
                        : rgb(164 + v, 68 + v / 2, 62 + v / 2);
        }
        case sim::Material::Peltier: {
            // Ceramic thermal tile alternating warm orange and cool cyan flecks
            const int pat = int((x * 7U) % 6U);
            if (pat == 0) return rgb(224 + v / 2, 118 + v / 2, 56 + v / 3);
            if (pat == 3) return rgb(72 + v / 2, 188 + v / 2, 232 + v / 3);
            return rgb(146 + v / 2, 148 + v / 2, 156 + v / 2);
        }
        case sim::Material::Thruster: {
            // Dark gunmetal nozzle with warm tungsten glow accents
            const bool noz = ((x * 7U) % 11U) < 2;
            return noz ? rgb(226 + v / 2, 162 + v / 2, 74 + v / 3)
                       : rgb(82 + v / 2, 88 + v / 2, 98 + v / 2);
        }
        case sim::Material::Repeater: {
            // Gold-trimmed amber-copper signal booster
            const bool trim = ((x * 5U) % 7U) < 2;
            return trim ? rgb(238 + v / 3, 206 + v / 3, 78 + v / 3)
                        : rgb(156 + v / 2, 104 + v / 2, 54 + v / 2);
        }
        case sim::Material::Sanctuary: {
            // Emerald-platinum life-support generator
            const bool gem = ((x * 7U) % 11U) < 3;
            return gem ? rgb(86 + v / 2, 224 + v / 3, 146 + v / 2)
                       : rgb(142 + v / 2, 162 + v / 2, 158 + v / 2);
        }
        case sim::Material::Switch: {
            // Red/green circuit gate (in-world color switches red=OFF / green=ON dynamically!)
            return rgb(176 + v / 2, 68 + v / 2, 68 + v / 2);
        }
        case sim::Material::Oxygen: return rgba(96+v/2,210+v/2,228+v/3,64);
        case sim::Material::Nitrogen: return rgba(154+v/2,166+v/2,214+v/2,64);
        case sim::Material::Hydrogen: return rgba(236+v/3,160+v/2,224+v/2,64);
        case sim::Material::CO2: return rgba(138+v/2,152+v/2,134+v/2,74);
        case sim::Material::Helium: return rgba(242+v/3,228+v/3,156+v/2,64);
        case sim::Material::Fire: {
            const float flicker = ((int((x + frame * 11U) % 17U) - 8) * 0.015f);
            const float t = std::clamp(fireLife + flicker, 0.f, 1.f);
            if (t > 0.5f) {
                const float u = (t - 0.5f) * 2.f;
                return rgba(255, int(std::lround(135.f + 105.f * u)), int(std::lround(24.f + 72.f * u)), 200);
            }
            const float u = t * 2.f;
            return rgba(int(std::lround(202.f + 53.f * u)), int(std::lround(34.f + 101.f * u)), int(std::lround(18.f + 6.f * u)), 175);
        }
        case sim::Material::Smoke: return rgba(96+v/2,99+v/2,108+v/2,98);
        case sim::Material::Soot: return rgb(32+v/2,30+v/2,35+v/2);
        case sim::Material::Bomb: return rgb(242+v/2,236+v/2,174+v/2);
        case sim::Material::Nova: {
            if (fireLife < 0.99f) {
                // Armed implosion pinch: brightens rapidly from violet to blinding cyan-white.
                const float u = std::clamp(1.f - fireLife, 0.f, 1.f);
                return rgb(int(std::lround(145.f + 110.f * u)),
                           int(std::lround(105.f + 150.f * u)),
                           255);
            }
            const bool glint = ((x + frame * 7U) % 41U) < 2U;
            return glint ? rgb(225, 235, 255) : rgb(94 + v, 72 + v, 188 + v);
        }
        case sim::Material::Quake: {
            const bool pulse = ((x + frame * 9U) % 23U) < 3U;
            return pulse ? rgb(255, 196, 74) : rgb(168 + v, 44 + v / 2, 34 + v / 2);
        }
        case sim::Material::Thermite: {
            if (fireLife < 0.99f) {
                // Active exothermic tunnel-burn: blinding incandescent yellow-white.
                const int flicker = ((int((x + frame * 13U) % 15U) - 7) * 4);
                return rgb(255, std::clamp(232 + flicker, 190, 255), std::clamp(175 + flicker, 110, 255));
            }
            const bool spark = ((x + frame * 11U) % 29U) < 2U;
            return spark ? rgb(255, 232, 160) : rgb(196 + v, 98 + v / 2, 46 + v / 2);
        }
        case sim::Material::Frost: {
            if (fireLife < 0.99f) {
                // Armed cryo-implosion: flashes from icy cyan to crisp frost-white.
                const float u = std::clamp(1.f - fireLife, 0.f, 1.f);
                return rgb(int(std::lround(120.f + 135.f * u)),
                           int(std::lround(215.f + 40.f * u)),
                           255);
            }
            const bool glint = ((x + frame * 7U) % 37U) < 2U;
            return glint ? rgb(235, 250, 255) : rgb(108 + v, 198 + v, 242 + v / 2);
        }
        case sim::Material::Plasma: {
            const int pulse = ((int((x + frame * 13U) % 19U) - 9) * 3);
            return rgba(std::clamp(196+v/2+pulse,0,255), std::clamp(74+v/2+pulse/2,0,255), 255, 205);
        }
        case sim::Material::Ammonia: return rgba(88+v/2, 74+v/2, 188+v/3, 72);
        case sim::Material::Methane: return rgba(196+v/2, 148+v/2, 108+v/2, 68);
        case sim::Material::Chlorine: return rgba(124+v/2, 212+v/2, 86+v/2, 76);
        case sim::Material::Gallium: {
            const bool glint = ((x + frame * 5U) % 73U) == 0U;
            return glint ? rgb(118, 255, 168) : rgb(158+v, 184+v, 170+v);
        }
        case sim::Material::MoltenGallium: return rgb(174+v, 202+v, 186+v);
        case sim::Material::LiquidOxygen: return rgb(112+v/2, 186+v/2, 240+v/3);
        case sim::Material::SolidOxygen: return rgb(155+v/2, 210+v/2, 248+v/3);
        case sim::Material::LiquidNitrogen: return rgb(162+v/2, 174+v/2, 224+v/2);
        case sim::Material::SolidNitrogen: return rgb(192+v/2, 200+v/2, 236+v/2);
        case sim::Material::LiquidHydrogen: return rgb(232+v/3, 176+v/2, 228+v/2);
        case sim::Material::SolidHydrogen: return rgb(240+v/3, 205+v/3, 238+v/3);
        case sim::Material::LiquidCO2: return rgb(142+v/2, 158+v/2, 140+v/2);
        case sim::Material::DryIce: return rgb(214+v/2, 222+v/2, 216+v/2);
        case sim::Material::LiquidHelium: return rgb(240+v/3, 232+v/3, 174+v/2);
        case sim::Material::SolidHelium: return rgb(246+v/3, 240+v/3, 204+v/3);
        case sim::Material::LiquidAmmonia: return rgb(78+v/2, 66+v/2, 180+v/2);
        case sim::Material::SolidAmmonia: return rgb(122+v/2, 112+v/2, 206+v/2);
        case sim::Material::LiquidMethane: return rgb(186+v/2, 134+v/2, 92+v/2);
        case sim::Material::SolidMethane: return rgb(206+v/2, 166+v/2, 128+v/2);
        case sim::Material::LiquidChlorine: return rgb(138+v/2, 198+v/2, 62+v/2);
        case sim::Material::SolidChlorine: return rgb(176+v/2, 222+v/2, 112+v/2);
        case sim::Material::GaseousOil: return rgba(58+v/3, 60+v/3, 66+v/3, 78);
        case sim::Material::GaseousPlatinum: return rgba(224+v/3, 230+v/3, 240+v/3, 76);
        case sim::Material::GaseousPlutonium: return rgba(62+v/3, 214+v/3, 186+v/3, 84);
        case sim::Material::GaseousAcid: return rgba(182+v/2, 224+v/2, 68+v/2, 82);
        case sim::Material::GaseousSoap: return rgba(240+v/3, 236+v/3, 206+v/3, 76);
        case sim::Material::GaseousSulfur: return rgba(226+v/2, 188+v/2, 66+v/2, 78);
        case sim::Material::GaseousLead: return rgba(186+v/2, 122+v/2, 108+v/2, 76);
        case sim::Material::GaseousGallium: return rgba(164+v/2, 214+v/2, 188+v/2, 76);
        case sim::Material::GaseousGlass: case sim::Material::GaseousQuartz: return rgba(214+v/2, 162+v/2, 134+v/2, 74);
        case sim::Material::GaseousIron: return rgba(222+v/2, 128+v/2, 74+v/2, 78);
        case sim::Material::GaseousGold: return rgba(242+v/3, 192+v/2, 88+v/2, 78);
        case sim::Material::GaseousRock: case sim::Material::GaseousPumice:
        case sim::Material::GaseousClay: case sim::Material::GaseousSlurry: return rgba(228+v/2, 118+v/2, 68+v/2, 80);
        case sim::Material::GaseousCarbon: return rgba(168+v/2, 102+v/2, 84+v/2, 76);
        case sim::Material::GaseousIridium: return rgba(228+v/2, 174+v/2, 194+v/2, 76);
        case sim::Material::GaseousOsmium: return rgba(218+v/2, 180+v/2, 168+v/2, 76);
        case sim::Material::GaseousAnar: return rgba(238+v/3, 232+v/3, 210+v/3, 74);
        case sim::Material::GaseousGrail: return rgba(88+v/2, 216+v/2, 242+v/3, 82);
        case sim::Material::MoltenIridium: return rgb(220+v,155+v,172+v);
        case sim::Material::MoltenOsmium: return rgb(214+v,166+v,149+v);
        case sim::Material::MoltenLead: return rgb(194+v,105+v,87+v);
        case sim::Material::MoltenSulfur: return rgb(223+v,157+v,30+v);
        case sim::Material::Bremsstrahlite: return inert ? rgb(115+v,137+v,108+v/2) : rgb(161+v,211+v,144+v/2);
        case sim::Material::Ice: return rgb(170+v,214+v,240+v/2);
        case sim::Material::Carbon: return rgb(48+v,46+v,48+v);
        case sim::Material::Glass: {
            const bool flash=(x+frame)%101<2;
            return rgb(140+v+(flash && x%3==0?45:0),150+v+(flash && x%3==1?45:0),158+v+(flash && x%3==2?45:0));
        }
        case sim::Material::Obsidian: { const int flash=((x+frame)%101<2)?100:0; return rgb(30+v/2+flash,23+v/2+flash,42+v/2+flash); }
        case sim::Material::FrozenOil: return rgb(34+v/2, 36+v/2, 42+v/2);
        case sim::Material::Wood: return rgb(134 + v, 86 + v / 2, 46 + v / 2);
        case sim::Material::Platinum: {
            const bool glint = ((x + frame * 5U) % 53U) == 0U;
            return glint ? rgb(252, 254, 255) : rgb(206 + v / 2, 214 + v / 2, 224 + v / 2);
        }
        case sim::Material::MoltenPlatinum: return rgb(232 + v / 2, 218 + v / 2, 206 + v / 2);
        case sim::Material::MoltenPlutonium: return rgb(56 + v / 2, 226 + v / 2, 188 + v / 2);
        case sim::Material::Nitroglycerin: {
            const int accent = (seed % 5 == 0) ? int(std::lround(6*std::sin((liquidFrame + (x%19)*2)*0.261799f))) : 0;
            return rgb(std::clamp(44 + v / 2 + accent / 2, 0, 255),
                       std::clamp(198 + v + accent, 0, 255),
                       std::clamp(72 + v / 2 + accent / 2, 0, 255));
        }
        case sim::Material::SulfuricAcid: {
            const int accent = (seed % 4 == 0) ? int(std::lround(7*std::sin((liquidFrame + (x%17)*2)*0.29f))) : 0;
            return rgb(std::clamp(172 + v / 2 + accent, 0, 255),
                       std::clamp(234 + v / 2 + accent, 0, 255),
                       std::clamp(44 + v / 2, 0, 255));
        }
        case sim::Material::FrozenAcid: return rgb(196 + v / 2, 236 + v / 2, 112 + v / 2);
        case sim::Material::Soap: {
            // Yellowish-white soap with occasional iridescent rainbow shimmers!
            if (((x + frame * 5U) % 29U) < 3U) {
                constexpr Color shimmer[] = {
                    {255, 168, 224, 255}, {162, 236, 255, 255},
                    {255, 244, 162, 255}, {182, 255, 204, 255}, {214, 184, 255, 255}
                };
                return shimmer[(x / 17U + frame / 4U) % 5U];
            }
            const int accent = (seed % 5 == 0) ? int(std::lround(4 * std::sin((liquidFrame + (x % 19) * 2) * 0.25f))) : 0;
            return rgb(std::clamp(242 + v / 3 + accent, 0, 255),
                       std::clamp(238 + v / 3 + accent, 0, 255),
                       std::clamp(198 + v / 2, 0, 255));
        }
        case sim::Material::FrozenSoap: return rgb(236 + v / 3, 234 + v / 3, 212 + v / 2);
        case sim::Material::Glue: {
            const int accent = (seed % 5 == 0) ? int(std::lround(4 * std::sin((liquidFrame + (x % 17) * 2) * 0.22f))) : 0;
            return rgb(std::clamp(234 + v / 2 + accent, 0, 255),
                       std::clamp(198 + v / 2 + accent, 0, 255),
                       std::clamp(52 + v / 2, 0, 255));
        }
        case sim::Material::FrozenGlue: return rgb(214 + v / 2, 184 + v / 2, 74 + v / 2);
        case sim::Material::Sponge: {
            const bool pore = ((x ^ (x >> 3)) % 7U) == 0U;
            return pore ? rgb(146 + v / 2, 112 + v / 2, 48 + v / 2)
                        : rgb(192 + v / 2, 152 + v / 2, 72 + v / 2);
        }
        case sim::Material::Phosphor: {
            const bool glow = ((x + frame * 3U) % 19U) == 0U;
            return glow ? rgb(196, 255, 202) : rgb(134 + v / 2, 224 + v / 2, 146 + v / 2);
        }
        case sim::Material::MoltenPhosphor: return rgb(192 + v, 240 + v / 2, 160 + v);
        case sim::Material::Fuse: {
            const bool thread = ((x % 5U) == 0U);
            return thread ? rgb(176 + v / 2, 92 + v / 2, 62 + v / 2)
                          : rgb(116 + v / 2, 108 + v / 2, 94 + v / 2);
        }
        case sim::Material::Mirror: {
            const bool glint = ((x + frame * 2U) % 23U) == 0U;
            return glint ? rgb(252, 254, 255) : rgb(212 + v / 3, 224 + v / 3, 238 + v / 3);
        }
        case sim::Material::MoltenMirror: return rgb(232 + v / 2, 220 + v / 2, 210 + v / 2);
        case sim::Material::Mercury: {
            const int accent = (seed % 4 == 0) ? int(std::lround(8 * std::sin((liquidFrame + (x % 13) * 2) * 0.30f))) : 0;
            return rgb(std::clamp(198 + v / 2 + accent, 0, 255),
                       std::clamp(206 + v / 2 + accent, 0, 255),
                       std::clamp(220 + v / 2 + accent, 0, 255));
        }
        case sim::Material::FrozenMercury: return rgb(186 + v / 2, 198 + v / 2, 216 + v / 2);
        case sim::Material::GaseousMercury: return rgba(196 + v / 3, 208 + v / 3, 224 + v / 3, 76);
        case sim::Material::Salt: {
            const bool facet = ((x % 11U) == 0U);
            return facet ? rgb(250, 250, 246) : rgb(228 + v / 3, 230 + v / 3, 224 + v / 3);
        }
        case sim::Material::MoltenSalt: return rgb(238 + v / 2, 214 + v / 2, 186 + v / 2);
        case sim::Material::GaseousSalt: return rgba(232 + v / 3, 232 + v / 3, 226 + v / 3, 76);
        case sim::Material::Brine: {
            const int accent = (seed % 5 == 0) ? int(std::lround(5 * std::sin((liquidFrame + (x % 19) * 2) * 0.25f))) : 0;
            return rgb(std::clamp(42 + v / 2 + accent, 0, 255),
                       std::clamp(132 + v / 2 + accent, 0, 255),
                       std::clamp(174 + v / 2 + accent, 0, 255));
        }
        case sim::Material::Leaf: {
            const int tone = int(x % 3U);
            return tone == 0 ? rgb(74 + v / 2, 168 + v / 2, 58 + v / 2)
                 : tone == 1 ? rgb(58 + v / 2, 146 + v / 2, 48 + v / 2)
                             : rgb(96 + v / 2, 184 + v / 2, 66 + v / 2);
        }
        case sim::Material::Rot: {
            const int tone = int(x % 5U);
            return tone == 0 ? rgb(88 + v / 2, 72 + v / 2, 42 + v / 2)
                 : tone == 1 ? rgb(66 + v / 2, 82 + v / 2, 46 + v / 2)
                 : tone == 2 ? rgb(112 + v / 2, 84 + v / 2, 54 + v / 2)
                 : tone == 3 ? rgb(58 + v / 2, 50 + v / 2, 36 + v / 2)
                             : rgb(124 + v / 2, 108 + v / 2, 58 + v / 2);
        }
        case sim::Material::GrassSeed: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(156 + v / 2, 174 + v / 2, 82 + v / 2)
                         : rgb(186 + v / 2, 166 + v / 2, 104 + v / 2);
        }
        case sim::Material::TreeSeed: {
            const bool cap = ((x % 3U) == 0U);
            return cap ? rgb(118 + v / 2, 84 + v / 2, 48 + v / 2)
                       : rgb(154 + v / 2, 114 + v / 2, 62 + v / 2);
        }
        case sim::Material::Fungus: {
            const int tone = int(x % 3U);
            return tone == 0 ? rgb(224 + v / 3, 212 + v / 3, 188 + v / 3)
                 : tone == 1 ? rgb(206 + v / 3, 192 + v / 3, 164 + v / 3)
                             : rgb(236 + v / 3, 224 + v / 3, 200 + v / 3);
        }
        case sim::Material::KelpSeed: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(138 + v / 2, 168 + v / 2, 48 + v / 2)
                         : rgb(162 + v / 2, 188 + v / 2, 58 + v / 2);
        }
        case sim::Material::Spore: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(198 + v / 2, 146 + v / 2, 192 + v / 2)
                         : rgb(172 + v / 2, 128 + v / 2, 168 + v / 2);
        }
        case sim::Material::MossSeed: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(56 + v / 2, 142 + v / 2, 74 + v / 2)
                         : rgb(78 + v / 2, 164 + v / 2, 88 + v / 2);
        }
        case sim::Material::MoldSpore: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(164 + v / 2, 198 + v / 2, 112 + v / 2)
                         : rgb(118 + v / 2, 174 + v / 2, 146 + v / 2);
        }
        case sim::Material::Ethanol: {
            const int accent = (seed % 5 == 0) ? int(std::lround(5 * std::sin((liquidFrame + (x % 19) * 2) * 0.28f))) : 0;
            return rgb(std::clamp(132 + v / 2 + accent, 0, 255),
                       std::clamp(204 + v / 2 + accent, 0, 255),
                       std::clamp(242 + v / 3 + accent, 0, 255));
        }
        case sim::Material::FrozenEthanol: return rgb(176 + v / 2, 222 + v / 2, 246 + v / 3);
        case sim::Material::GaseousEthanol: return rgba(154 + v / 3, 214 + v / 3, 244 + v / 3, 72);
        case sim::Material::YeastSpore: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(236 + v / 3, 214 + v / 3, 154 + v / 3)
                         : rgb(212 + v / 3, 188 + v / 3, 134 + v / 3);
        }
        case sim::Material::MethanSpore: return rgb(216 + v / 3, 148 + v / 3, 66 + v / 3);
        case sim::Material::ThermoSpore: return rgb(228 + v / 3, 98 + v / 3, 52 + v / 3);
        case sim::Material::SerpSpore:   return rgb(118 + v / 3, 188 + v / 3, 134 + v / 3);
        case sim::Material::CarbSpore:   return rgb(198 + v / 3, 208 + v / 3, 218 + v / 3);
        case sim::Material::CryoSpore:   return rgb(104 + v / 3, 198 + v / 3, 232 + v / 3);
        case sim::Material::BurrowerEgg: return rgb(224 + v / 3, 124 + v / 3, 138 + v / 3);
        case sim::Material::VineSeed:    return rgb(68 + v / 3, 188 + v / 3, 128 + v / 3);
        case sim::Material::CoreSpore:   return rgb(218 + v / 3, 76 + v / 3, 154 + v / 3);
        case sim::Material::BlackPetal: {
            const int tone = int(seed % 4U);
            if (tone == 0) return rgb(24 + v / 4, 24 + v / 4, 28 + v / 4);
            if (tone == 1) return rgb(30 + v / 4, 28 + v / 4, 32 + v / 4);
            if (tone == 2) return rgb(20 + v / 4, 22 + v / 4, 26 + v / 4);
            return rgb(34 + v / 4, 30 + v / 4, 32 + v / 4);
        }
        case sim::Material::WhitePetal: {
            const int tone = int(seed % 4U);
            if (tone == 0) return rgb(246 + v / 4, 244 + v / 4, 234 + v / 4);
            if (tone == 1) return rgb(242 + v / 4, 246 + v / 4, 248 + v / 4);
            if (tone == 2) return rgb(250 + v / 4, 240 + v / 4, 236 + v / 4);
            return rgb(248 + v / 4, 246 + v / 4, 224 + v / 4);
        }
        case sim::Material::BlackDaisySeed: return rgb(46 + v / 4, 44 + v / 4, 52 + v / 4);
        case sim::Material::WhiteDaisySeed: return rgb(232 + v / 3, 228 + v / 3, 208 + v / 3);
        case sim::Material::Rust: {
            const int tone = int(x % 3U);
            return tone == 0 ? rgb(176 + v / 2, 68 + v / 3, 34 + v / 3)
                 : tone == 1 ? rgb(156 + v / 2, 58 + v / 3, 28 + v / 3)
                             : rgb(194 + v / 2, 84 + v / 3, 38 + v / 3);
        }
        case sim::Material::RedFlowerSeed:    return rgb(224 + v / 3, 66 + v / 3, 72 + v / 3);
        case sim::Material::OrangeFlowerSeed: return rgb(236 + v / 3, 140 + v / 3, 52 + v / 3);
        case sim::Material::YellowFlowerSeed: return rgb(238 + v / 3, 212 + v / 3, 62 + v / 3);
        case sim::Material::GreenFlowerSeed:  return rgb(68 + v / 3, 214 + v / 3, 112 + v / 3);
        case sim::Material::BlueFlowerSeed:   return rgb(76 + v / 3, 154 + v / 3, 238 + v / 3);
        case sim::Material::PurpleFlowerSeed: return rgb(182 + v / 3, 92 + v / 3, 236 + v / 3);
        case sim::Material::FlowerPetal:      return rgb(232 + v / 3, 92 + v / 3, 148 + v / 3);
        case sim::Material::PodSeed:          return rgb(238 + v / 3, 78 + v / 3, 174 + v / 3);
        case sim::Material::FleshSeed:        return rgb(196 + v / 3, 62 + v / 3, 78 + v / 3);
        case sim::Material::CosmicDust: {
            // Deep slate-blue-gray base (reminiscent of deep-space background, grayer for visibility)
            // with occasional slow rainbow sparkles.
            const float brR = 52.0f + float(v) * 0.5f;
            const float brG = 66.0f + float(v) * 0.5f;
            const float brB = 92.0f + float(v) * 0.5f;
            const int ph = int((frame + unsigned(seed) * 37U) % 240U);
            if (ph < 26) {
                const float g = std::sin(float(ph) / 26.0f * 3.14159265f);
                const float h = float((unsigned(seed) * 29U + frame / 8U) % 360U) / 60.0f;
                const int hi = int(h) % 6;
                const float f = h - std::floor(h);
                const float q = 1.0f - f;
                float r = 1, gr = 1, b = 1;
                if (hi == 0) { r = 1; gr = f; b = 0.25f; }
                else if (hi == 1) { r = q; gr = 1; b = 0.25f; }
                else if (hi == 2) { r = 0.25f; gr = 1; b = f; }
                else if (hi == 3) { r = 0.25f; gr = q; b = 1; }
                else if (hi == 4) { r = f; gr = 0.25f; b = 1; }
                else { r = 1; gr = 0.25f; b = q; }
                return rgb(int(brR + (r * 255.0f - brR) * g * 0.85f),
                           int(brG + (gr * 255.0f - brG) * g * 0.85f),
                           int(brB + (b * 255.0f - brB) * g * 0.85f));
            }
            return rgb(int(brR), int(brG), int(brB));
        }
        case sim::Material::Strangelet: {
            const int ph = int((frame * 2U + unsigned(seed) * 19U) % 90U);
            if (ph < 14) return rgb(186, 255, 196);
            return rgb(42 + v / 2, std::clamp(238 + v / 2, 0, 255), 62 + v / 2);
        }
        case sim::Material::Spaghetti: {
            const bool strand = ((x % 3U) == 0U);
            return strand ? rgb(246 + v / 3, 214 + v / 3, 98 + v / 2)
                          : rgb(228 + v / 3, 188 + v / 3, 74 + v / 2);
        }
        case sim::Material::BlackHole: return rgb(10, 8, 18);
        case sim::Material::WhiteHole: return rgb(238, 252, 255);
        case sim::Material::Antisand: {
            // Unnatural inverted sand: electric cobalt-indigo with subtle lavender-violet shimmer
            const int ph = int((frame + unsigned(seed) * 23U) % 210U);
            if (ph < 6) return rgb(154, 96, 236);
            return rgb(38 + v / 2, 56 + v / 2, std::clamp(212 + v / 2, 0, 255));
        }
        case sim::Material::Antiwater: {
            // Unnatural inverted ocean: luminous burnt-amber / fiery orange with eerie cyan-white inverted glints
            const int wave = int(std::lround(14.0f * std::sin((liquidFrame + (x % 17) * 2) * 0.28f)));
            const int ph = int((frame * 2U + unsigned(seed) * 19U) % 72U);
            if (ph < 7) return rgb(255, 244, 210);
            return rgb(std::clamp(242 + v / 3 + wave / 2, 0, 255),
                       std::clamp(132 + v / 2 + wave, 0, 255),
                       std::clamp(26 + v / 2, 0, 255));
        }
        case sim::Material::Antihydrogen: {
            // Unnatural inverted hydrogen: ghostly hot-magenta / neon-coral shimmer gas
            const int ph = int((frame * 3U + unsigned(seed) * 31U) % 64U);
            if (ph < 6) return rgba(255, 210, 245, 145);
            return rgba(std::clamp(235 + v / 3, 0, 255),
                        std::clamp(64 + v / 2, 0, 255),
                        std::clamp(168 + v / 2, 0, 255), 96);
        }
        case sim::Material::VacuumSeed: {
            const int ph = int((frame * 2U + unsigned(seed) * 17U) % 48U);
            if (ph < 8) return rgb(255, 196, 208);
            return rgb(244, 34, 62);
        }
        case sim::Material::Plastic: {
            // Glossy satin bluish-white with crisp pearlescent highlight streaks (distinct from Salt/Ice/Quartz)
            const bool gloss = ((x % 9U) == 0U);
            return gloss ? rgb(246, 252, 255)
                         : rgb(198 + v / 3, 224 + v / 3, 240 + v / 3);
        }
        case sim::Material::Glitter: {
            static constexpr unsigned char GlitterRGB[6][3] = {
                {255, 86, 152}, {255, 212, 64}, {72, 242, 168},
                {78, 184, 255}, {204, 108, 255}, {255, 136, 72}
            };
            const auto& gc = GlitterRGB[seed % 6U];
            const bool sparkleOn = ((seed + frame * 5U) % 13U) == 0U;
            return sparkleOn ? rgb(255, 255, 255) : rgb(gc[0], gc[1], gc[2]);
        }
        case sim::Material::BalloonSpore: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(252, 148, 198) : rgb(212 + v / 3, 232 + v / 3, 248 + v / 3);
        }
        case sim::Material::PlastSpore: {
            const bool speck = ((x % 3U) == 0U);
            return speck ? rgb(104, 248, 214) : rgb(62 + v / 3, 178 + v / 3, 152 + v / 3);
        }
        case sim::Material::Meat:      return rgb(198 + v, 84 + v / 2, 86 + v / 2);
        case sim::Material::Bone:      return rgb(232 + v / 2, 226 + v / 2, 208 + v / 2);
        case sim::Material::Limestone: return rgb(214 + v / 2, 210 + v / 2, 194 + v / 2);
        case sim::Material::Lava: return rgb(235+v,70+v*2,18+v/2);
        case sim::Material::MoltenIron: return rgb(210+v,90+v,35+v);
        case sim::Material::MoltenGold: return rgb(235+v,160+v,35+v);
        case sim::Material::MoltenGlass: case sim::Material::MoltenQuartz: return rgb(220+v,130+v,95+v);
        case sim::Material::MoltenPumice: case sim::Material::MoltenClay: case sim::Material::MoltenSlurry: return rgb(210+v,100+v,50+v);
        case sim::Material::MoltenAnar: return rgb(235+v/2,225+v/2,190+v);
        case sim::Material::MoltenCarbon: return rgb(180+v,70+v,45+v);
        case sim::Material::MoltenGrail: return rgb(40+v,180+v,220+v);
        case sim::Material::Clay: return rgb(198 + v, 196 + v, 191 + v);
        case sim::Material::Slurry: return rgb(139 + v, 85 + v, 43 + v / 2);
        case sim::Material::Sand: return rgb(204+v,174+v,104+v);
        case sim::Material::Water: {
            const int accent = (seed % 5 == 0) ? int(std::lround(5*std::sin((liquidFrame + (x%19)*2)*0.261799f))) : 0;
            return rgb(48 + v / 3 + accent/2, 105 + v + accent, 184 + v / 2 + accent);
        }
        case sim::Material::Oil: {
            const int accent = (seed % 5 == 0) ? int(std::lround(4*std::sin((liquidFrame + (x%19)*2)*0.261799f))) : 0;
            return rgb(std::clamp(26 + v / 3 + accent / 2, 0, 255),
                       std::clamp(28 + v / 3 + accent / 2, 0, 255),
                       std::clamp(34 + v / 3 + accent, 0, 255));
        }
        case sim::Material::Iron: {
            const int shine = v > 12 ? 34 : v;
            return rgb(104 + shine, 94 + shine, 88 + shine);
        }
        case sim::Material::Gold: return rgb(218+v,170+v,48+v/2);
        case sim::Material::Olivine: return rgb(104+v,132+v,48+v/2);
        case sim::Material::Basalt: return rgb(70+v,76+v,83+v);
        case sim::Material::Granite: return rgb(136+v,139+v,145+v);
        case sim::Material::Sandstone: return rgb(188+v,139+v,78+v/2);
        case sim::Material::Pumice: return rgb(204+v,208+v,202+v);
        case sim::Material::Quartz: return rgb(166+v,199+v,std::min(255,229+v+(((x+frame*7)%53)<2?35:0)));
        case sim::Material::Anar: return rgb(232+v/2,236+v/2,237+v/2);
        case sim::Material::Soil: return rgb(100+v,63+v,37+v/2);
        case sim::Material::Grail: return {22, 211, 255, 255};
        case sim::Material::Chronite: {
            const int shimmer = v / 2 + int(x % 9U) - 4;
            return chronitePulseColor(frame + (x % 7U), shimmer);
        }
        case sim::Material::Adamantite: {
            // Stagger short glints by seed, independent of simulation ticks.
            const int phase = int((frame + x) % 101);
            const int glint = std::max(0, 4 - std::abs(phase - 4));
            auto flash = [glint](int base, int peak) { return base + (peak - base) * glint / 4; };
            return rgb(flash(109 + v, 255), flash(142 + v, 248), flash(184 + v, 193));
        }
    }
    return MAGENTA;
}

struct PhotonWavelengthLabel { std::string text; bool warning; };
inline PhotonWavelengthLabel photonWavelengthLabel(double nm) {
    char text[48];
    const bool warning=nm<1.;
    if(warning) std::snprintf(text,sizeof(text),"%.1f pm",nm*1000.);
    else std::snprintf(text,sizeof(text),"%.0f nm",nm);
    return {text,warning};
}

enum Category { Powders, Liquids, Gases, Explosives, Radioactive, Electronics, Organics, Life, Seeds, Special, Tools };
constexpr const char* Categories[] = {"Powders", "Liquids", "Gases", "Explosives", "Radioactive", "Electronics", "Organics", "Life", "Seeds", "Special", "Tools"};
struct LifeEntry {
    sim::SpeciesId species;
    const char* name;
};
constexpr LifeEntry LifeEntries[] = {
    {sim::SpeciesId::Grass,         "GRASS"},
    {sim::SpeciesId::Tree,          "TREE"},
    {sim::SpeciesId::Kelp,          "KELP"},
    {sim::SpeciesId::Mushroom,      "MUSHROOM"},
    {sim::SpeciesId::Moss,          "MOSS"},
    {sim::SpeciesId::Mold,          "MOLD"},
    {sim::SpeciesId::DeepVine,      "DEEP VINE"},
    {sim::SpeciesId::Yeast,         "YEAST"},
    {sim::SpeciesId::Methanogen,    "METHANOGEN"},
    {sim::SpeciesId::Thermophile,   "THERMOPHILE"},
    {sim::SpeciesId::Serpentinizer, "SERPENT"},
    {sim::SpeciesId::Carbonate,     "CARBONATE"},
    {sim::SpeciesId::CryoLichen,    "CRYO-LICH"},
    {sim::SpeciesId::Burrower,      "BURROWER"},
    {sim::SpeciesId::CoreEater,     "CORE-EATER"},
    {sim::SpeciesId::BlackDaisy,    "BLK DAISY"},
    {sim::SpeciesId::WhiteDaisy,    "WHT DAISY"},
    {sim::SpeciesId::RedFlower,     "RED FLWR"},
    {sim::SpeciesId::OrangeFlower,  "ORG FLWR"},
    {sim::SpeciesId::YellowFlower,  "YLW FLWR"},
    {sim::SpeciesId::GreenFlower,   "GRN FLWR"},
    {sim::SpeciesId::BlueFlower,    "BLU FLWR"},
    {sim::SpeciesId::PurpleFlower,  "PRP FLWR"},
    {sim::SpeciesId::PitcherPod,    "PITCHER"},
    {sim::SpeciesId::Fleshflower,   "FLESHFLWR"},
    {sim::SpeciesId::Balloon,       "BALLOON"},
    {sim::SpeciesId::Plastivore,    "PLASTIVOR"},
    {sim::SpeciesId::FlareCoral,    "FLARE CORAL"},
    {sim::SpeciesId::Critter,       "CRITTER"},
    {sim::SpeciesId::Hog,           "HOG"},
    {sim::SpeciesId::Bear,          "BEAR"},
    {sim::SpeciesId::Bee,           "BEE"},
    {sim::SpeciesId::Fish,          "FISH"},
    {sim::SpeciesId::Walrus,        "WALRUS"},
    {sim::SpeciesId::Bird,          "BIRD"},
    {sim::SpeciesId::SolarMoth,     "SOLAR MOTH"},
    {sim::SpeciesId::Scarab,        "SCARAB"},
    {sim::SpeciesId::Astrophage,    "ASTROPHAGE"},
};
struct Element {
    sim::Material material;
    Category category;
    const char* name;
};
constexpr Element Elements[] = {
    {sim::Material::Sand, Powders, "SAND"},                   // 1
    {sim::Material::Water, Liquids, "WATER"},                 // 2
    {sim::Material::Adamantite, Special, "ADAMANTITE"},       // 3
    {sim::Material::Oil, Liquids, "OIL"},                     // 4
    {sim::Material::Iron, Powders, "IRON"},                   // 5
    {sim::Material::Clay, Powders, "CLAY"},                   // 6
    {sim::Material::Slurry, Powders, "SLURRY"},               // 7
    {sim::Material::Grail, Special, "GRAIL"},                 // 8
    {sim::Material::Gold, Powders, "GOLD"},                   // 9
    {sim::Material::Olivine, Powders, "OLIVINE"},             // 10
    {sim::Material::Basalt, Powders, "BASALT"},               // 11
    {sim::Material::Granite, Powders, "GRANITE"},             // 12
    {sim::Material::Sandstone, Powders, "SANDSTONE"},         // 13
    {sim::Material::Pumice, Powders, "PUMICE"},               // 14
    {sim::Material::Quartz, Powders, "QUARTZ"},               // 15
    {sim::Material::Anar, Powders, "ANAR"},                   // 16
    {sim::Material::Soil, Powders, "SOIL"},                   // 17
    {sim::Material::Ice, Powders, "ICE"},                     // 18
    {sim::Material::Carbon, Powders, "CARBON"},               // 19
    {sim::Material::Glass, Powders, "GLASS"},                 // 20
    {sim::Material::Obsidian, Powders, "OBSIDIAN"},           // 21
    {sim::Material::Lava, Liquids, "LAVA"},                   // 22
    {sim::Material::Bremsstrahlite, Radioactive, "BREMS"},    // 23 (Photon = 24)
    {sim::Material::Iridium, Powders, "IRIDIUM"},             // 25
    {sim::Material::Osmium, Powders, "OSMIUM"},               // 26
    {sim::Material::Lead, Powders, "LEAD"},                   // 27
    {sim::Material::Sulfur, Powders, "SULFUR"},               // 28
    {sim::Material::Cryolite, Radioactive, "CRYOLITE"},       // 29
    {sim::Material::Steam, Gases, "STEAM"},                   // 30
    {sim::Material::Oxygen, Gases, "OXYGEN"},                 // 31
    {sim::Material::Nitrogen, Gases, "NITROGEN"},             // 32
    {sim::Material::Hydrogen, Gases, "HYDROGEN"},             // 33
    {sim::Material::CO2, Gases, "CO2"},                       // 34
    {sim::Material::Helium, Gases, "HELIUM"},                 // 35
    {sim::Material::Fire, Gases, "FIRE"},                     // 36
    {sim::Material::Smoke, Gases, "SMOKE"},                   // 37
    {sim::Material::Soot, Powders, "SOOT"},                   // 38
    {sim::Material::Bomb, Explosives, "BOMB"},                // 39
    {sim::Material::Plasma, Gases, "PLASMA"},                 // 40
    {sim::Material::Nova, Explosives, "NOVA"},                // 41
    {sim::Material::Ammonia, Gases, "AMMONIA"},               // 42
    {sim::Material::Methane, Gases, "METHANE"},               // 43
    {sim::Material::Chlorine, Gases, "CHLORINE"},             // 44
    {sim::Material::Gallium, Powders, "GALLIUM"},             // 45
    {sim::Material::Calorite, Radioactive, "CALORITE"},       // 46
    {sim::Material::Quake, Explosives, "QUAKE"},              // 47
    {sim::Material::Thermite, Explosives, "THERMITE"},        // 48
    {sim::Material::Frost, Explosives, "FROST"},              // 49
    {sim::Material::Wood, Organics, "WOOD"},                  // 50
    {sim::Material::Platinum, Powders, "PLATINUM"},           // 51
    {sim::Material::Nitroglycerin, Explosives, "NITRO"},      // 52
    {sim::Material::SulfuricAcid, Liquids, "ACID"},           // 53
    {sim::Material::Soap, Liquids, "SOAP"},                   // 54
    {sim::Material::Glue, Liquids, "GLUE"},                   // 55
    {sim::Material::Sponge, Powders, "SPONGE"},               // 56
    {sim::Material::Phosphor, Radioactive, "PHOSPHOR"},       // 57
    {sim::Material::Fuse, Explosives, "FUSE"},                // 58
    {sim::Material::Mirror, Powders, "MIRROR"},               // 59
    {sim::Material::Mercury, Liquids, "MERCURY"},             // 60
    {sim::Material::Salt, Powders, "SALT"},                   // 61
    {sim::Material::Brine, Liquids, "BRINE"},                 // 62
    {sim::Material::Leaf, Organics, "LEAF"},                  // 63
    {sim::Material::Rot, Organics, "ROT"},                    // 64
    {sim::Material::Fungus, Organics, "FUNGUS"},              // 65
    {sim::Material::Ethanol, Liquids, "ETHANOL"},             // 66
    {sim::Material::Chronite, Special, "CHRONITE"},           // 67
    {sim::Material::BlackPetal, Organics, "BLK PETAL"},       // 68
    {sim::Material::WhitePetal, Organics, "WHT PETAL"},       // 69
    {sim::Material::Rust, Powders, "RUST"},                   // 70
    {sim::Material::FlowerPetal, Organics, "PETAL"},          // 71
    {sim::Material::Plastic, Powders, "PLASTIC"},             // 72
    {sim::Material::Glitter, Powders, "GLITTER"},             // 73
    {sim::Material::Meat, Organics, "MEAT"},                  // 74
    {sim::Material::Bone, Organics, "BONE"},                  // 75
    {sim::Material::Limestone, Powders, "LIMESTONE"},         // 76
    {sim::Material::CosmicDust, Radioactive, "COSM DUST"},    // 77
    {sim::Material::Strangelet, Radioactive, "STRANGELET"},   // 79 (after NEUTRON 78)
    {sim::Material::Spaghetti, Organics, "SPAGHETTI"},        // 80
    {sim::Material::BlackHole, Special, "BLACK HOLE"},        // 81
    {sim::Material::WhiteHole, Special, "WHITE HOLE"},        // 82
    {sim::Material::Antisand, Radioactive, "ANTISAND"},       // 83
    {sim::Material::Antiwater, Radioactive, "ANTIWATER"},     // 84
    {sim::Material::Antihydrogen, Radioactive, "ANTIHYDROGEN"}, // 85
    {sim::Material::VacuumSeed, Special, "VACUUM SEED"},      // 86
    {sim::Material::Brimstone, Radioactive, "BRIMSTONE"},     // 87
    {sim::Material::Dest, Explosives, "DEST"},                // 88
    {sim::Material::Fireworks, Explosives, "FIREWORKS"},      // 89
    {sim::Material::ChaffBomb, Explosives, "CHAFF BOMB"},     // 90
    {sim::Material::Chaff, Powders, "CHAFF"},                 // 91
    {sim::Material::Cluster, Explosives, "CLUSTER"},          // 92
    {sim::Material::Flashbang, Explosives, "FLASHBANG"},      // 93
    {sim::Material::Plutonium, Radioactive, "PLUTONIUM"},     // 94
    {sim::Material::Neutronium, Radioactive, "NEUTRONIUM"},   // 95
    {sim::Material::Lightning, Explosives, "LIGHTNING"},      // 96
    {sim::Material::Fog, Gases, "FOG"},                       // 97
    {sim::Material::Conduit, Electronics, "CONDUIT"},         // 99 (Spark = 98)
    {sim::Material::TeslaCoil, Electronics, "TESLA COIL"},    // 100
    {sim::Material::Battery, Electronics, "BATTERY"},         // 101
    {sim::Material::Electrode, Electronics, "ELECTRODE"},     // 102
    {sim::Material::PressurePlate, Electronics, "PRESS PLT"}, // 103
    {sim::Material::Beacon, Electronics, "BEACON"},           // 104
    {sim::Material::Emitter, Electronics, "EMITTER"},         // 105
    {sim::Material::SolarCell, Electronics, "SOLAR CELL"},    // 106
    {sim::Material::TempSensor, Electronics, "TEMP SENS"},    // 107
    {sim::Material::Peltier, Electronics, "PELTIER"},         // 108
    {sim::Material::Thruster, Electronics, "THRUSTER"},       // 109
    {sim::Material::Repeater, Electronics, "REPEATER"},       // 110
    {sim::Material::Sanctuary, Electronics, "SANCTUARY"},     // 111
    {sim::Material::Switch, Electronics, "SWITCH"},           // 112
    {sim::Material::Starstuff, Radioactive, "STARSTUFF"},     // 113
    // Seeds & Spores (negative IDs — numbers hidden in dispenser UI)
    {sim::Material::GrassSeed, Seeds, "GRASS SEED"},
    {sim::Material::TreeSeed, Seeds, "TREE SEED"},
    {sim::Material::KelpSeed, Seeds, "KELP SEED"},
    {sim::Material::Spore, Seeds, "SPORE"},
    {sim::Material::MossSeed, Seeds, "MOSS SEED"},
    {sim::Material::MoldSpore, Seeds, "MOLD SPORE"},
    {sim::Material::YeastSpore, Seeds, "YEAST SPORE"},
    {sim::Material::MethanSpore, Seeds, "METHAN SPORE"},
    {sim::Material::ThermoSpore, Seeds, "THERMO SPORE"},
    {sim::Material::SerpSpore, Seeds, "SERP SPORE"},
    {sim::Material::CarbSpore, Seeds, "CARB SPORE"},
    {sim::Material::CryoSpore, Seeds, "CRYO SPORE"},
    {sim::Material::BurrowerEgg, Seeds, "BURROW EGG"},
    {sim::Material::VineSeed, Seeds, "VINE SEED"},
    {sim::Material::CoreSpore, Seeds, "CORE SPORE"},
    {sim::Material::BlackDaisySeed, Seeds, "BLK DSY SD"},
    {sim::Material::WhiteDaisySeed, Seeds, "WHT DSY SD"},
    {sim::Material::RedFlowerSeed, Seeds, "RED FLW SD"},
    {sim::Material::OrangeFlowerSeed, Seeds, "ORG FLW SD"},
    {sim::Material::YellowFlowerSeed, Seeds, "YLW FLW SD"},
    {sim::Material::GreenFlowerSeed, Seeds, "GRN FLW SD"},
    {sim::Material::BlueFlowerSeed, Seeds, "BLU FLW SD"},
    {sim::Material::PurpleFlowerSeed, Seeds, "PRP FLW SD"},
    {sim::Material::PodSeed, Seeds, "POD SEED"},
    {sim::Material::FleshSeed, Seeds, "FLSH SEED"},
    {sim::Material::BalloonSpore, Seeds, "BALLOON SPORE"},
    {sim::Material::PlastSpore,   Seeds, "PLST SPORE"},
    {sim::Material::CoralFragment, Seeds, "CORAL FRAG"},
};

inline const char* materialName(sim::Material m) {
    if(m==sim::Material::Bremsstrahlite) return "BREMSSTRAHLITE";
    for(const auto& e:Elements) if(e.material==m) return e.name;
    switch(m) {
        case sim::Material::FrozenOil: return "FROZEN OIL";
        case sim::Material::MoltenIron: return "MOLTEN IRON";
        case sim::Material::MoltenGold: return "MOLTEN GOLD";
        case sim::Material::MoltenGlass: return "MOLTEN GLASS";
        case sim::Material::MoltenQuartz: return "MOLTEN QUARTZ";
        case sim::Material::MoltenPumice: return "MOLTEN PUMICE";
        case sim::Material::MoltenAnar: return "MOLTEN ANAR";
        case sim::Material::MoltenCarbon: return "MOLTEN CARBON";
        case sim::Material::MoltenClay: return "MOLTEN CLAY";
        case sim::Material::MoltenSlurry: return "MOLTEN SLURRY";
        case sim::Material::MoltenGrail: return "MOLTEN GRAIL";
        case sim::Material::MoltenIridium: return "MOLTEN IRIDIUM";
        case sim::Material::MoltenOsmium: return "MOLTEN OSMIUM";
        case sim::Material::MoltenLead: return "MOLTEN LEAD";
        case sim::Material::MoltenSulfur: return "MOLTEN SULFUR";
        case sim::Material::MoltenGallium: return "MOLTEN GALLIUM";
        case sim::Material::LiquidOxygen: return "LIQUID OXYGEN";
        case sim::Material::SolidOxygen: return "SOLID OXYGEN";
        case sim::Material::LiquidNitrogen: return "LIQUID NITROGEN";
        case sim::Material::SolidNitrogen: return "SOLID NITROGEN";
        case sim::Material::LiquidHydrogen: return "LIQUID HYDROGEN";
        case sim::Material::SolidHydrogen: return "SOLID HYDROGEN";
        case sim::Material::LiquidCO2: return "LIQUID CO2";
        case sim::Material::DryIce: return "DRY ICE";
        case sim::Material::LiquidHelium: return "LIQUID HELIUM";
        case sim::Material::SolidHelium: return "SOLID HELIUM";
        case sim::Material::LiquidAmmonia: return "LIQUID AMMONIA";
        case sim::Material::SolidAmmonia: return "SOLID AMMONIA";
        case sim::Material::LiquidMethane: return "LIQUID METHANE";
        case sim::Material::SolidMethane: return "SOLID METHANE";
        case sim::Material::LiquidChlorine: return "LIQUID CHLORINE";
        case sim::Material::SolidChlorine: return "SOLID CHLORINE";
        case sim::Material::GaseousOil: return "GASEOUS OIL";
        case sim::Material::GaseousSulfur: return "GASEOUS SULFUR";
        case sim::Material::GaseousLead: return "GASEOUS LEAD";
        case sim::Material::GaseousGallium: return "GASEOUS GALLIUM";
        case sim::Material::GaseousGlass: return "GASEOUS GLASS";
        case sim::Material::GaseousQuartz: return "GASEOUS QUARTZ";
        case sim::Material::GaseousIron: return "GASEOUS IRON";
        case sim::Material::GaseousGold: return "GASEOUS GOLD";
        case sim::Material::GaseousRock: return "GASEOUS ROCK";
        case sim::Material::GaseousPumice: return "GASEOUS PUMICE";
        case sim::Material::GaseousClay: return "GASEOUS CLAY";
        case sim::Material::GaseousSlurry: return "GASEOUS SLURRY";
        case sim::Material::GaseousCarbon: return "GASEOUS CARBON";
        case sim::Material::GaseousIridium: return "GASEOUS IRIDIUM";
        case sim::Material::GaseousOsmium: return "GASEOUS OSMIUM";
        case sim::Material::GaseousAnar: return "GASEOUS ANAR";
        case sim::Material::GaseousGrail: return "GASEOUS GRAIL";
        case sim::Material::MoltenPlatinum: return "MOLTEN PLATINUM";
        case sim::Material::GaseousPlatinum: return "GASEOUS PLATINUM";
        case sim::Material::MoltenPlutonium: return "MOLTEN PLUTONIUM";
        case sim::Material::GaseousPlutonium: return "GASEOUS PLUTONIUM";
        case sim::Material::FrozenAcid: return "FROZEN ACID";
        case sim::Material::GaseousAcid: return "GASEOUS ACID";
        case sim::Material::FrozenSoap: return "FROZEN SOAP";
        case sim::Material::GaseousSoap: return "GASEOUS SOAP";
        case sim::Material::FrozenGlue: return "FROZEN GLUE";
        case sim::Material::FrozenEthanol: return "FROZEN ETHANOL";
        case sim::Material::GaseousEthanol: return "GASEOUS ETHANOL";
        case sim::Material::FrozenMercury: return "FROZEN MERCURY";
        case sim::Material::GaseousMercury: return "GASEOUS MERCURY";
        case sim::Material::MoltenSalt: return "MOLTEN SALT";
        case sim::Material::GaseousSalt: return "GASEOUS SALT";
        case sim::Material::MoltenPhosphor: return "MOLTEN PHOSPHOR";
        case sim::Material::MoltenMirror: return "MOLTEN MIRROR";
        case sim::Material::Coral: return "CORAL";
        default: return "UNKNOWN";
    }
}

// 0.37.5 Programmatic physical-properties readout for the dispense strip right side.
inline std::string elementPhysicalInfo(sim::Material m) {
    if (m == sim::Material::BlackHole || m == sim::Material::WhiteHole ||
        m == sim::Material::VacuumSeed || m == sim::Material::Lightning) {
        return {};
    }
    auto toTitleCase = [](const char* raw) -> std::string {
        std::string s = raw ? raw : "";
        bool wordStart = true;
        for (std::size_t i = 0; i < s.size(); ++i) {
            unsigned char ch = static_cast<unsigned char>(s[i]);
            if (ch == ' ' || ch == '-' || ch == '/') {
                wordStart = true;
            } else {
                s[i] = static_cast<char>(wordStart ? std::toupper(ch) : std::tolower(ch));
                wordStart = false;
            }
        }
        // Preserve chemical formula capitalization ("CO2")
        if (auto pos = s.find("Co2"); pos != std::string::npos) s.replace(pos, 3, "CO2");
        return s;
    };
    auto stripPhasePrefix = [](std::string s) -> std::string {
        for (auto& ch : s) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
        for (const char* pre : {"molten ", "frozen ", "liquid ", "solid ", "gaseous ", "sulfuric "}) {
            const std::size_t len = std::strlen(pre);
            if (s.rfind(pre, 0) == 0) { s.erase(0, len); break; }
        }
        return s;
    };
    auto shouldShowParen = [&](sim::Material src, sim::Material dst) -> bool {
        if (dst == sim::Material{}) return false;
        const std::string bSrc = stripPhasePrefix(materialName(src));
        const std::string bDst = stripPhasePrefix(materialName(dst));
        return bSrc != bDst;
    };
    auto fmtTemp = [](float t) -> std::string {
        char buf[32];
        if (std::abs(t - std::round(t)) < 0.05f) std::snprintf(buf, sizeof(buf), "%.0f C", std::round(t));
        else std::snprintf(buf, sizeof(buf), "%.1f C", t);
        return buf;
    };
    auto appendPoint = [&](std::string& out, const char* kind, float temp, sim::Material dst) {
        if (!out.empty()) out += ", ";
        out += kind;
        out += ": ";
        out += fmtTemp(temp);
        if (shouldShowParen(m, dst)) {
            out += " (";
            out += toTitleCase(materialName(dst));
            out += ")";
        }
    };

    const auto props = sim::properties(m);
    const auto tp = sim::thermalProperties(m);
    char dBuf[48];
    std::snprintf(dBuf, sizeof(dBuf), "density: %.2f", props.density);
    std::string out = dBuf;

    const bool hasLow  = (tp.coolInto != sim::Material{} && tp.coolPoint > -273.5f);
    const bool hasHigh = (tp.heatInto != sim::Material{} && tp.heatPoint < 9999.0f);

    if (sim::isGas(m)) {
        if (m == sim::Material::Fog) {
            if (hasLow)  appendPoint(out, "freezing point", tp.coolPoint, tp.coolInto);
            if (hasHigh) appendPoint(out, "boiling point",  tp.heatPoint, tp.heatInto);
        } else if (m == sim::Material::Fire) {
            if (hasHigh) appendPoint(out, "ionizing point", tp.heatPoint, tp.heatInto);
        } else {
            // Standard gas: tp.coolInto is liquid (boiling/condensation point), liquid's coolInto is freezing point.
            if (hasLow && sim::isLiquid(tp.coolInto)) {
                const auto tpLiq = sim::thermalProperties(tp.coolInto);
                if (tpLiq.coolInto != sim::Material{} && tpLiq.coolPoint > -273.5f) {
                    appendPoint(out, "freezing point", tpLiq.coolPoint, tpLiq.coolInto);
                }
            }
            if (hasLow) {
                appendPoint(out, "boiling point", tp.coolPoint, tp.coolInto);
            }
        }
    } else if (sim::isLiquid(m)) {
        if (hasLow) appendPoint(out, "freezing point", tp.coolPoint, tp.coolInto);
        if (hasHigh) {
            const char* highKind = (m == sim::Material::Glue && tp.heatInto == sim::Material::Oil)
                ? "breakdown point" : "boiling point";
            appendPoint(out, highKind, tp.heatPoint, tp.heatInto);
        }
    } else {
        // Solid / powder
        if (hasLow) appendPoint(out, "freezing point", tp.coolPoint, tp.coolInto);
        if (hasHigh) {
            const char* highKind = "melting point";
            if (tp.heatInto == sim::Material::Carbon) highKind = "charring point";
            else if (m == sim::Material::Bone && tp.heatInto == sim::Material::Limestone) highKind = "calcining point";
            else if (m == sim::Material::Battery && tp.heatInto == sim::Material::SulfuricAcid) highKind = "rupture point";
            appendPoint(out, highKind, tp.heatPoint, tp.heatInto);

            // Follow liquid phase to boiling point when melting yields the same element's liquid (or Lava / Water).
            if (sim::isLiquid(tp.heatInto)) {
                const bool sameFamily = !shouldShowParen(m, tp.heatInto) ||
                    tp.heatInto == sim::Material::Lava || tp.heatInto == sim::Material::Water;
                if (sameFamily) {
                    const auto tpLiq = sim::thermalProperties(tp.heatInto);
                    if (tpLiq.heatInto != sim::Material{} && tpLiq.heatPoint < 9999.0f && sim::isGas(tpLiq.heatInto)) {
                        appendPoint(out, "boiling point", tpLiq.heatPoint, tpLiq.heatInto);
                    }
                }
            }
        }
    }
    return out;
}

class Palette {
    static constexpr const char* ToolNames[] = {"HEAT", "COOL", "MIX", "PGRV  +", "NGRV  -", "PUSH", "STOP", "PLANET", "SET TEMP", "METEORS", "PRESS +", "PRESS -", "WIND", "COMET", "BOULDER", "CRYSTAL", "LINK", "MECHANISM"};
    int category = Powders;
    std::array<int, std::size(Categories)> selected{};
    std::array<Texture2D, std::size(Elements)> tiles{};
    int scroll = 0;
    int phase=0;
    bool autoFused_=false;
    bool photonSelected_=false;
    bool neutronSelected_=false;
    bool sparkSelected_=false;
    float targetTemperature_=20.f;
    double photonWeight_=1.;
    bool photonBeam_=false;
    int meteorCount_=3;
    sim::Material boulderMaterial_{};
    int boulderSize_=5;
    sim::Material crystalMaterial_{};
    int crystalSize_=14;
    bool soapBubbleMode_=false;
    int soapBubbleSize_=7;
    bool animalAdultMode_=false;
    static constexpr int PhaseWidth=112;
    static Rectangle phaseBox(int i,int w,int h) { return {float(w-PhaseWidth+8),float(h-Strip+DescBarHeight+5+i*18),float(PhaseWidth-16),15}; }
    sim::Material variant(sim::Material base) const {
        if(!phase || phase==4) return base;
        if(phase==1) {
            if(!sim::isLiquid(base) && !sim::isGas(base)) return base;
            sim::Material cur=base;
            for(int step=0;step<2;++step) {
                const auto next=sim::thermalProperties(cur).coolInto;
                if(next==sim::Material{}) break;
                cur=next;
                if(!sim::isLiquid(cur) && !sim::isGas(cur)) return cur;
            }
            return base;
        }
        if(phase==2) {
            if(sim::isLiquid(base)) return base;
            const auto t=sim::thermalProperties(base);
            const auto next=sim::isGas(base) ? t.coolInto : t.heatInto;
            return (next!=sim::Material{} && sim::isLiquid(next)) ? next : base;
        }
        // phase == 3: GASEOUS
        if(sim::isGas(base)) return base;
        sim::Material cur=base;
        for(int step=0;step<2;++step) {
            const auto next=sim::thermalProperties(cur).heatInto;
            if(next==sim::Material{}) break;
            cur=next;
            if(sim::isGas(cur)) return cur;
        }
        return base;
    }
    unsigned lastFrame = 0;
    static Rectangle tab(int i) { return {14, float(70 + i * 21), Sidebar - 28, 19}; }
    Rectangle tile(int index, int height) const {
        const int col = index / TileRows;
        const int row = index % TileRows;
        constexpr int pad = (Strip - DescBarHeight - TileRows * TileHeight - (TileRows - 1) * TileRowGap) / 2;
        return {float(Sidebar + 12 + col * Pitch - scroll),
                float(height - Strip + DescBarHeight + pad + row * (TileHeight + TileRowGap)),
                float(Tile), float(TileHeight)};
    }
    static int fitFont(const char* text, int maxWidth) {
        int size = TileFont;
        while (size > 12 && width(text, size) > maxWidth) --size;
        return size;
    }
    void refresh(int i, unsigned frame) {
        if (!tiles[i].id) return;
        const sim::Material mat = variant(Elements[i].material);
        constexpr int tw = Tile / 2, th = TileHeight / 2;
        std::array<Color, tw * th> data;
        // Larger sub-rectangles for Glitter & Balloon Spore so their multicolored tiles read cleanly!
        if (mat == sim::Material::Glitter || mat == sim::Material::BalloonSpore) {
            constexpr int cellW = 7, cellH = 4;
            for (int y = 0; y < th; ++y) {
                for (int x = 0; x < tw; ++x) {
                    const unsigned bx = unsigned(x / cellW);
                    const unsigned by = unsigned(y / cellH);
                    const unsigned bseed = bx * 7U + by * 13U + 1U;
                    Color c = grain(mat, bseed, 0);
                    c.a = 255;
                    data[std::size_t(y * tw + x)] = c;
                }
            }
            UpdateTexture(tiles[i], data.data());
            return;
        }
        // Calm swatch rendering for materials that otherwise sparkle aggressively in small sidebar rectangles.
        const bool calmSwatch =
            sim::isElectronicsMaterial(mat) ||
            mat == sim::Material::Nova || mat == sim::Material::Quake ||
            mat == sim::Material::Thermite || mat == sim::Material::ChaffBomb ||
            mat == sim::Material::Antiwater || mat == sim::Material::Antihydrogen ||
            mat == sim::Material::Chaff || mat == sim::Material::Brimstone || mat == sim::Material::Plutonium || mat == sim::Material::Neutronium;
        const unsigned effFrame = calmSwatch ? (frame / 12U) : frame;
        for (unsigned j = 0; j < data.size(); ++j) {
            Color c = grain(mat, calmSwatch ? ((j & ~1U) + 1U) : (j + 1U), effFrame);
            if (calmSwatch) {
                const Color base = grain(mat, 1U, 0U);
                c.r = static_cast<unsigned char>((int(c.r) * 4 + int(base.r) * 6) / 10);
                c.g = static_cast<unsigned char>((int(c.g) * 4 + int(base.g) * 6) / 10);
                c.b = static_cast<unsigned char>((int(c.b) * 4 + int(base.b) * 6) / 10);
            }
            c.a = 255;
            data[j] = c;
        }
        UpdateTexture(tiles[i], data.data());
    }
public:
    Palette() {
        for(int i=0;i<int(std::size(Elements));++i)
            if(Elements[i].material==sim::Material::Bremsstrahlite) selected[Radioactive]=i;
    }
    static bool categoryHit(Vector2 mouse) {
        for(int i=0;i<int(std::size(Categories));++i)
            if(CheckCollisionPointRec(mouse,tab(i))) return true;
        return false;
    }
    int thermalSign() const { return category==Tools ? (selected[Tools]==0 ? 1 : selected[Tools]==1 ? -1 : 0) : 0; }
    bool isToolCategory() const { return category==Tools; }
    bool isLifeCategory() const { return category==Life; }
    bool isSeedsCategory() const { return category==Seeds; }
    sim::SpeciesId selectedSpecies() const {
        const int idx = std::clamp(selected[Life], 0, int(std::size(LifeEntries)) - 1);
        return LifeEntries[idx].species;
    }
    bool fusedSelected() const { return phase==4; }
    bool photonTool() const { return category==Radioactive && photonSelected_; }
    bool neutronTool() const { return category==Radioactive && neutronSelected_; }
    bool sparkTool() const { return category==Electronics && sparkSelected_; }
    bool setTemperatureTool() const { return category==Tools && selected[Tools]==8; }
    float targetTemperature() const { return targetTemperature_; }
    void setTargetTemperature(float t) { targetTemperature_=std::clamp(t,sim::MinTemperature,sim::MaxTemperature); }
    double photonWeight() const { return photonWeight_; }
    void setPhotonWeight(double n) { photonWeight_=std::clamp(n,0.000001,1e9); }
    bool photonBeam() const { return photonBeam_; }
    void setPhotonBeam(bool b) { photonBeam_=b; }
    int meteorCount() const { return meteorCount_; }
    void setMeteorCount(int n) { meteorCount_=std::clamp(n,1,30); }
    sim::Material boulderMaterial() const { return boulderMaterial_; }
    void setBoulderMaterial(sim::Material m) { boulderMaterial_=sim::isFuseable(m)?m:sim::Material{}; }
    int boulderSize() const { return boulderSize_; }
    void setBoulderSize(int n) { boulderSize_=std::clamp(n,2,8); }
    sim::Material crystalMaterial() const { return crystalMaterial_; }
    void setCrystalMaterial(sim::Material m) { crystalMaterial_=sim::isFuseable(m)?m:sim::Material{}; }
    int crystalSize() const { return crystalSize_; }
    void setCrystalSize(int n) { crystalSize_=std::clamp(n,6,22); }
    bool soapBubbleMode() const { return soapBubbleMode_; }
    void setSoapBubbleMode(bool b) { soapBubbleMode_=b; }
    int soapBubbleSize() const { return soapBubbleSize_; }
    void setSoapBubbleSize(int n) { soapBubbleSize_=std::clamp(n,4,16); }
    bool soapBubbleActive() const {
        return category==Liquids && !photonSelected_ && !neutronSelected_ && paintMaterial()==sim::Material::Soap && soapBubbleMode_;
    }
    bool animalAdultMode() const { return animalAdultMode_; }
    void setAnimalAdultMode(bool b) { animalAdultMode_ = b; }
    int configurationHit(Vector2 mouse,int w,int h) const {
        if(mouse.x>=w-PhaseWidth || mouse.y<h-Strip || mouse.x<Sidebar) return 0;
        if(category==Tools && CheckCollisionPointRec(mouse,tile(8,h))) return 1;
        if(category==Tools && CheckCollisionPointRec(mouse,tile(9,h))) return 4;
        if(category==Tools && CheckCollisionPointRec(mouse,tile(14,h))) return 5;
        if(category==Tools && CheckCollisionPointRec(mouse,tile(15,h))) return 6;
        if(category==Radioactive && CheckCollisionPointRec(mouse,tile(0,h))) return 3;
        if(category==Radioactive && CheckCollisionPointRec(mouse,tile(1,h))) return 2;
        if(category==Radioactive && CheckCollisionPointRec(mouse,tile(6,h))) return 20;
        if(category==Electronics && CheckCollisionPointRec(mouse,tile(0,h))) return 22;
        if(category==Electronics) {
            int idx=1;
            for(const auto& e:Elements) {
                if(e.category!=Electronics) continue;
                if(CheckCollisionPointRec(mouse,tile(idx,h))) {
                    if(e.material==sim::Material::Emitter)    return 23;
                    if(e.material==sim::Material::TempSensor) return 25;
                    if(e.material==sim::Material::Beacon)     return 27;
                    if(e.material==sim::Material::Peltier)    return 29;
                    if(e.material==sim::Material::Thruster)   return 31;
                }
                ++idx;
            }
        }
        if(category==Radioactive) {
            int idx=0;
            for(const auto& e:Elements) {
                if(e.category!=Radioactive) continue;
                if(idx==1) ++idx; // slot 1 is reserved for Photon
                if(idx==6) ++idx; // slot 6 is reserved for Neutron
                if(e.material==sim::Material::Phosphor && CheckCollisionPointRec(mouse,tile(idx,h))) return 9;
                if(e.material==sim::Material::Neutronium && CheckCollisionPointRec(mouse,tile(idx,h))) return 21;
                ++idx;
            }
        }
        if(category==Powders) {
            int idx=0;
            for(const auto& e:Elements) {
                if(e.category!=Powders) continue;
                if(e.material==sim::Material::Sponge && CheckCollisionPointRec(mouse,tile(idx,h))) return 8;
                ++idx;
            }
        }
        if(category==Liquids) {
            int idx=0;
            for(const auto& e:Elements) {
                if(e.category!=Liquids) continue;
                if(e.material==sim::Material::Soap && CheckCollisionPointRec(mouse,tile(idx,h))) return 7;
                ++idx;
            }
        }
        if(category==Life) {
            for(int i=0; i<int(std::size(LifeEntries)); ++i) {
                if(!CheckCollisionPointRec(mouse,tile(i,h))) continue;
                if(LifeEntries[i].species==sim::SpeciesId::Grass) return 10;
                if(LifeEntries[i].species==sim::SpeciesId::Tree)  return 11;
                if(LifeEntries[i].species==sim::SpeciesId::Moss)  return 12;
                if(sim::isAnimalSpecies(LifeEntries[i].species)) return 15;
            }
        }
        if(category==Seeds) {
            int idx=0;
            for(const auto& e:Elements) {
                if(e.category!=Seeds) continue;
                if(CheckCollisionPointRec(mouse,tile(idx,h))) {
                    if(e.material==sim::Material::GrassSeed) return 10;
                    if(e.material==sim::Material::TreeSeed)  return 11;
                    if(e.material==sim::Material::MossSeed)  return 12;
                }
                ++idx;
            }
        }
        if(category==Special) {
            int idx=0;
            for(const auto& e:Elements) {
                if(e.category!=Special) continue;
                if(e.material==sim::Material::Chronite  && CheckCollisionPointRec(mouse,tile(idx,h))) return 13;
                if(e.material==sim::Material::BlackHole && CheckCollisionPointRec(mouse,tile(idx,h))) return 16;
                if(e.material==sim::Material::WhiteHole && CheckCollisionPointRec(mouse,tile(idx,h))) return 17;
                if(e.material==sim::Material::VacuumSeed && CheckCollisionPointRec(mouse,tile(idx,h))) return 19;
                ++idx;
            }
        }
        return 0;
    }
    bool pushing() const { return category == Tools && selected[Tools] == 5; }
    bool planetTool() const { return category == Tools && selected[Tools] == 7; }
    bool meteorTool() const { return category == Tools && selected[Tools] == 9; }
    bool stopping() const { return category == Tools && selected[Tools] == 6; }
    int pressureSign() const {
        if (category != Tools) return 0;
        return selected[Tools] == 10 ? 1 : selected[Tools] == 11 ? -1 : 0;
    }
    bool windTool() const { return category == Tools && selected[Tools] == 12; }
    bool cometTool() const { return category == Tools && selected[Tools] == 13; }
    bool boulderTool() const { return category == Tools && selected[Tools] == 14; }
    bool crystalTool() const { return category == Tools && selected[Tools] == 15; }
    bool linkTool() const { return category == Tools && selected[Tools] == 16; }
    bool mechanismTool() const { return category == Tools && selected[Tools] == 17; }
    int gravitySign() const {
        if (category != Tools) return 0;
        return selected[Tools] == 3 ? 1 : selected[Tools] == 4 ? -1 : 0;
    }
    bool mixing() const { return category == Tools && selected[Tools] == 2; }
    void load() {
        Image image = GenImageColor(Tile / 2, TileHeight / 2, WHITE);
        for (int i = int(tiles.size()) - 1; i >= 0; --i) {
            selected[Elements[i].category] = i;
            tiles[i] = LoadTextureFromImage(image);
            refresh(i, 0);
        }
        selected[Powders] = 0;
        selected[Liquids] = 4;
        selected[Special] = 6;
        UnloadImage(image);
    }
    void unload() { for (auto texture : tiles) UnloadTexture(texture); }
    sim::Material paintBase() const { return Elements[selected[(category == Tools || category == Life || photonTool() || neutronTool() || sparkTool()) ? Powders : category]].material; }
    sim::Material paintMaterial() const { return variant(paintBase()); }
    sim::Material paintOrigin() const {
        const auto m=paintMaterial();
        const auto b=paintBase();
        if((m==sim::Material::Lava || m==sim::Material::GaseousRock) && b!=sim::Material::Lava) return b;
        return sim::Material{};
    }
    void input(Vector2 mouse, int w, int h, bool click) {
        auto syncAutoFused = [&](bool wantAuto) {
            if (wantAuto) {
                if (phase == 0) { phase = 4; autoFused_ = true; }
            } else if (autoFused_) {
                if (phase == 4) phase = 0;
                autoFused_ = false;
            }
        };
        for (int i = 0; i < int(selected.size()); ++i) {
            if (click && CheckCollisionPointRec(mouse, tab(i))) {
                category = i;
                scroll = 0;
                syncAutoFused(category == Electronics && !sparkSelected_);
            }
        }
        if(mouse.x>=w-PhaseWidth && mouse.y>=h-Strip) {
            for(int i=1;i<=4;++i) if(click && CheckCollisionPointRec(mouse,phaseBox(i-1,w,h))) {
                phase=phase==i ? 0 : i;
                autoFused_ = false;
                for(int n=0;n<int(tiles.size());++n) refresh(n,lastFrame);
            }
            return;
        }
        int count = category == Tools ? int(std::size(ToolNames))
                  : category == Life  ? int(std::size(LifeEntries))
                  : category == Radioactive ? 2
                  : category == Electronics ? 1 : 0;
        if (category != Tools && category != Life) {
            for (auto e : Elements) if (e.category == category) ++count;
        }
        const int columns = (count + TileRows - 1) / TileRows;
        const int overflow = std::max(0, columns * Pitch - (Pitch - Tile) + 24 - (w - Sidebar - PhaseWidth));
        scroll = std::min(scroll, overflow);
        if (mouse.y < h - Strip || mouse.x < Sidebar) return;
        if (overflow) {
            const auto wheel = GetMouseWheelMoveV();
            scroll = std::clamp(scroll - int(std::round((wheel.x + wheel.y) * 52)), 0, overflow);
        }
        if(category==Radioactive && click && CheckCollisionPointRec(mouse,tile(1,h))) { photonSelected_=true; neutronSelected_=false; syncAutoFused(false); return; }
        if(category==Radioactive && click && CheckCollisionPointRec(mouse,tile(6,h))) { neutronSelected_=true; photonSelected_=false; syncAutoFused(false); return; }
        if(category==Electronics && click && CheckCollisionPointRec(mouse,tile(0,h))) { sparkSelected_=true; syncAutoFused(false); return; }
        if (category == Tools) {
            for (int i = 0; i < count; ++i)
                if (click && CheckCollisionPointRec(mouse, tile(i, h))) selected[Tools] = i;
            return;
        }
        if (category == Life) {
            for (int i = 0; i < count; ++i)
                if (click && CheckCollisionPointRec(mouse, tile(i, h))) selected[Life] = i;
            return;
        }
        int slot = 0;
        for (int i = 0; i < int(tiles.size()); ++i) {
            if (Elements[i].category != category) continue;
            if (category == Radioactive && (slot == 1 || slot == 6)) ++slot; // reserve slot 1 for PHOTON (24), slot 6 for NEUTRON (78)
            if (category == Electronics && slot == 0) ++slot; // reserve slot 0 for SPARK (98)
            if (click && CheckCollisionPointRec(mouse, tile(slot, h))) {
                selected[category] = i;
                if(category==Radioactive) { photonSelected_=false; neutronSelected_=false; }
                if(category==Electronics) { sparkSelected_=false; }
                syncAutoFused(category == Electronics);
            }
            ++slot;
        }
    }
    void draw(int w, int h, unsigned frame) {
        const Vector2 mouse = GetMousePosition();
        DrawRectangle(0, 0, Sidebar, h, Panel);
        DrawRectangle(Sidebar, h - Strip, w - Sidebar, Strip, Panel);
        DrawLine(Sidebar - 1, 0, Sidebar - 1, h, PanelEdge);
        DrawLine(Sidebar, h - Strip, w, h - Strip, PanelEdge);
        label("PLANETOIDS", 16, 14, TextMain, 26);
        label("0.39.4", 148, 19, Accent, 18);
        label("PALETTE", 16, 51, TextMuted);
        for (int i = 0; i < int(selected.size()); ++i) {
            auto rect = tab(i);
            const bool active = i == category;
            DrawRectangleRec(rect, active ? Color{37, 67, 94, 255} : PanelEdge);
            if (active) DrawRectangle(14, int(rect.y), 3, int(rect.height), Accent);
            if (CheckCollisionPointRec(mouse, rect)) DrawRectangleLinesEx(rect, 1, Accent);
            label(Categories[i], 29, int(rect.y) + 3, active ? Accent : TextMain);
            label(">", Sidebar - 37, int(rect.y) + 3, active ? Accent : TextMuted);
        }
        const bool inTileStrip = mouse.x >= Sidebar && mouse.x < w - PhaseWidth && mouse.y >= h - Strip + DescBarHeight && mouse.y < h;
        const char* hoveredDesc = nullptr;
        sim::Material hoveredPhysMat{};
        bool hasHoveredPhys = false;
        BeginScissorMode(Sidebar, h - Strip + DescBarHeight, std::max(0,w - Sidebar - PhaseWidth), Strip - DescBarHeight);
        if (category == Tools) {
            for (int i = 0; i < int(std::size(ToolNames)); ++i) {
                const auto r = tile(i, h);
                const bool active = selected[Tools] == i;
                DrawRectangleRec(r, active ? Color{37, 67, 94, 255} : PanelEdge);
                const Color tint = i == 3 ? Color{113,255,170,255}
                                 : i == 4 ? Color{255,129,171,255}
                                 : i == 10 ? Color{255,165,95,255}
                                 : i == 11 ? Color{110,210,255,255}
                                 : i == 12 ? Color{185,235,255,255}
                                 : TextMain;
                const int fs = fitFont(ToolNames[i], Tile - 4);
                label(ToolNames[i], int(r.x) + (Tile - width(ToolNames[i], fs)) / 2,
                      int(r.y) + (TileHeight - fs) / 2, tint, fs);
                const bool hov = inTileStrip && CheckCollisionPointRec(mouse, r);
                if (hov) hoveredDesc = toolDescription(i);
                if (active) DrawRectangleLinesEx({r.x - 2, r.y - 2, Tile + 4, TileHeight + 4}, 2, Accent);
                else if (hov) DrawRectangleLinesEx(r, 1, Accent);
            }
        }
        if (category == Life) {
            for (int i = 0; i < int(std::size(LifeEntries)); ++i) {
                const auto r = tile(i, h);
                const bool active = selected[Life] == i;
                const auto spec = sim::speciesSpec(LifeEntries[i].species);
                const Color bg{static_cast<unsigned char>(spec.lifeViewColor.r / 3),
                               static_cast<unsigned char>(spec.lifeViewColor.g / 3),
                               static_cast<unsigned char>(spec.lifeViewColor.b / 3), 255};
                DrawRectangleRec(r, bg);
                const int fs = fitFont(LifeEntries[i].name, Tile - 4);
                label(LifeEntries[i].name, int(r.x) + (Tile - width(LifeEntries[i].name, fs)) / 2,
                      int(r.y) + (TileHeight - fs) / 2, WHITE, fs);
                const bool hov = inTileStrip && CheckCollisionPointRec(mouse, r);
                if (hov) hoveredDesc = spec.description;
                if (active) DrawRectangleLinesEx({r.x - 2, r.y - 2, Tile + 4, TileHeight + 4}, 2, Accent);
                else if (hov) DrawRectangleLinesEx(r, 1, Accent);
            }
        }
        if(category==Radioactive) {
            const auto r=tile(1,h);
            DrawRectangleRec(r,Color{86,50,135,255});
            const char* caption=TextFormat("PHOTON %d",sim::PhotonElementId);
            const int fs=fitFont(caption,Tile-4);
            label(caption,int(r.x)+(Tile-width(caption,fs))/2,int(r.y)+(TileHeight-fs)/2,WHITE,fs);
            const bool hov = inTileStrip && CheckCollisionPointRec(mouse, r);
            if (hov) hoveredDesc = photonDescription();
            if(photonSelected_) DrawRectangleLinesEx({r.x-2,r.y-2,Tile+4,TileHeight+4},2,Accent);
            else if(hov) DrawRectangleLinesEx(r,1,Accent);

            const auto nr = tile(6, h);
            DrawRectangleRec(nr, Color{18, 118, 138, 255});
            const char* nCaption = TextFormat("NEUTRON %d", sim::NeutronElementId);
            const int nfs = fitFont(nCaption, Tile - 4);
            label(nCaption, int(nr.x) + (Tile - width(nCaption, nfs)) / 2, int(nr.y) + (TileHeight - nfs) / 2, Color{210, 254, 255, 255}, nfs);
            const bool nhov = inTileStrip && CheckCollisionPointRec(mouse, nr);
            if (nhov) hoveredDesc = neutronDescription();
            if (neutronSelected_) DrawRectangleLinesEx({nr.x - 2, nr.y - 2, Tile + 4, TileHeight + 4}, 2, Accent);
            else if (nhov) DrawRectangleLinesEx(nr, 1, Accent);
        }
        if (category == Electronics) {
            const auto sr = tile(0, h);
            DrawRectangleRec(sr, Color{196, 162, 28, 255});
            const char* sCaption = TextFormat("SPARK %d", sim::SparkElementId);
            const int sfs = fitFont(sCaption, Tile - 4);
            label(sCaption, int(sr.x) + (Tile - width(sCaption, sfs)) / 2, int(sr.y) + (TileHeight - sfs) / 2, Color{24, 20, 8, 255}, sfs);
            const bool shov = inTileStrip && CheckCollisionPointRec(mouse, sr);
            if (shov) hoveredDesc = sparkDescription();
            if (sparkSelected_) DrawRectangleLinesEx({sr.x - 2, sr.y - 2, Tile + 4, TileHeight + 4}, 2, Accent);
            else if (shov) DrawRectangleLinesEx(sr, 1, Accent);
        }
        int slot = 0;
        for (int i = 0; i < int(tiles.size()); ++i) {
            const auto& e = Elements[i];
            if (e.category != category) continue;
            if (category == Radioactive && (slot == 1 || slot == 6)) ++slot;
            if (category == Electronics && slot == 0) ++slot;
            if ((e.material == sim::Material::Adamantite || e.material == sim::Material::Quartz || e.material == sim::Material::Glass || e.material == sim::Material::Obsidian || e.material == sim::Material::Iridium || e.material == sim::Material::Osmium || e.material == sim::Material::Nova || e.material == sim::Material::Quake || e.material == sim::Material::Thermite || e.material == sim::Material::Frost || e.material == sim::Material::Gallium || e.material == sim::Material::Calorite || e.material == sim::Material::Brimstone || e.material == sim::Material::Dest || e.material == sim::Material::ChaffBomb || e.material == sim::Material::Chaff || e.material == sim::Material::Flashbang || e.material == sim::Material::Plutonium || e.material == sim::Material::Neutronium || e.material == sim::Material::Starstuff || e.material == sim::Material::Lightning || e.material == sim::Material::TeslaCoil || e.material == sim::Material::Phosphor || e.material == sim::Material::Mirror || e.material == sim::Material::Soap || e.material == sim::Material::Chronite || e.material == sim::Material::CosmicDust || e.material == sim::Material::Strangelet || sim::isAntimatter(e.material) || e.material == sim::Material::VacuumSeed) && frame != lastFrame) refresh(i, frame);
            const Rectangle r = tile(slot++, h);
            const int x = int(r.x), y = int(r.y);
            DrawTextureEx(tiles[i], {r.x, r.y}, 0, 2, WHITE);
            const auto shown=variant(e.material);
            const Color c = grain(shown, 1, 0);
            const bool dark = (shown == sim::Material::PressurePlate || shown == sim::Material::SolarCell)
                              ? true
                              : ((c.r * 3 + c.g * 6 + c.b) < 1300);
            const char* text = shown==e.material
                ? (int(e.material) > 0 ? TextFormat("%s %d", e.name, int(e.material)) : e.name)
                : materialName(shown);
            const int fs = fitFont(text, Tile - 4);
            const int left = x + (Tile - width(text, fs)) / 2;
            const int top = y + (TileHeight - fs) / 2;
            if (dark) label(text, left + 1, top + 1, BLACK, fs);
            label(text, left, top, dark ? WHITE : Color{14, 17, 24, 255}, fs);
            const bool hov = inTileStrip && CheckCollisionPointRec(mouse, r);
            if (hov) {
                hoveredDesc = elementDescription(e.material);
                hoveredPhysMat = shown;
                hasHoveredPhys = true;
            }
            if (i == selected[category] && (category!=Radioactive || (!photonSelected_ && !neutronSelected_)) && (category!=Electronics || !sparkSelected_)) DrawRectangleLinesEx({r.x - 2, r.y - 2, Tile + 4, TileHeight + 4}, 2, Accent);
            else if (hov) DrawRectangleLinesEx(r, 2, WHITE);
        }
        lastFrame = frame;
        EndScissorMode();
        // Mouseover description strip above the 3 element rows (non-viewport UI).
        DrawRectangle(Sidebar, h - Strip, w - Sidebar, DescBarHeight, Color{16, 20, 30, 255});
        DrawLine(Sidebar, h - Strip + DescBarHeight, w, h - Strip + DescBarHeight, PanelEdge);
        std::string hoveredPhys;
        if (hasHoveredPhys) {
            hoveredPhys = elementPhysicalInfo(hoveredPhysMat);
        }
        int rightReserve = 16;
        if (!hoveredPhys.empty()) {
            const int physFs = 13;
            const int physW = width(hoveredPhys.c_str(), physFs);
            const int maxPhysW = std::max(0, (w - Sidebar) / 2);
            const int drawW = std::min(physW, maxPhysW);
            const int physX = w - drawW - 10;
            BeginScissorMode(physX - 4, h - Strip, drawW + 8, DescBarHeight);
            label(hoveredPhys.c_str(), physX, h - Strip + 3, Color{162, 196, 232, 255}, physFs);
            EndScissorMode();
            rightReserve = drawW + 24;
        }
        if (hoveredDesc && hoveredDesc[0] != '\0') {
            BeginScissorMode(Sidebar + 8, h - Strip, std::max(0, w - Sidebar - rightReserve), DescBarHeight);
            label(hoveredDesc, Sidebar + 10, h - Strip + 2, TextMain, 14);
            EndScissorMode();
        }
        DrawRectangle(w-PhaseWidth,h-Strip+DescBarHeight+1,PhaseWidth,Strip-DescBarHeight-1,Panel);
        DrawLine(w-PhaseWidth,h-Strip+DescBarHeight,w-PhaseWidth,h,PanelEdge);
        for(int i=1;i<=4;++i) {
            const auto r=phaseBox(i-1,w,h);
            DrawRectangleLines(int(r.x),int(r.y)+1,10,10,phase==i?Accent:TextMuted);
            if(phase==i) DrawRectangle(int(r.x)+3,int(r.y)+4,4,4,Accent);
            const char* caption = i==1 ? "FROZEN" : i==2 ? "MOLTEN" : i==3 ? "GASEOUS" : "FUSED";
            label(caption,int(r.x)+15,int(r.y)-1,TextMain,14);
        }
    }
};
}
