#pragma once

#include "Life.hpp"
#include "Simulation.hpp"
#include "raylib.h"

#include <array>
#include <cmath>
#include <cstring>

namespace ui {

// Crisp 3x sub-pixel procedural sprite bank for Animals (0.30.1).
// Every species uses exact square 3x pixels (3 sprite pixels per 1 world pixel) with a cute,
// chunky square silhouette, soft colored 1px outline, 3/4-front dot eyes, and steady head height:
//   - Critter: Baby 3x2 (9x6),  Adult 4x3 (12x9)
//   - Hog:     Baby 4x3 (12x9), Adult 5x4 (15x12)
//   - Bear:    Baby 5x4 (15x12), Adult 6x5 (18x15)
//   - Bee:     1x1 physics drawn at 2x2 world px (6x6)
// Poses: 0..3 = 4-frame walk/wing cycle (legs alternate, body/head stay rock-steady!),
//        4 = jump/lunge, 5 = graze/munch.
struct AnimalSpriteBank {
    static constexpr int Variants = 3;
    static constexpr int Poses = 6;

    std::array<std::array<Texture2D, Poses>, Variants> critterAdult{}, critterBaby{};
    std::array<std::array<Texture2D, Poses>, Variants> hogAdult{}, hogBaby{};
    std::array<std::array<Texture2D, Poses>, Variants> bearAdult{}, bearBaby{};
    std::array<Texture2D, 4> beeFrames{};
    bool loaded = false;

    static Texture2D buildSprite(int w, int h, const char* const* rows,
                                 Color fill, Color shade, Color outline, Color belly,
                                 Color snout = Color{246, 146, 156, 255},
                                 Color nostril = Color{198, 96, 102, 255},
                                 Color earInner = Color{248, 178, 186, 255}) {
        Image img = GenImageColor(w, h, Color{0, 0, 0, 0});
        const Color eyeDark{20, 16, 20, 255};
        const Color tailPuff{252, 246, 236, 255};
        const Color wingCol{236, 248, 255, 220};
        for (int y = 0; y < h; ++y) {
            const char* row = rows[y];
            for (int x = 0; x < w && row[x]; ++x) {
                Color c{0, 0, 0, 0};
                switch (row[x]) {
                    case 'F': c = fill; break;
                    case 'S': c = shade; break;
                    case 'O': c = outline; break;
                    case 'B': c = belly; break;
                    case 'N': c = snout; break;
                    case 'D': c = nostril; break;
                    case 'E': c = earInner; break;
                    case 'K': c = eyeDark; break;
                    case 'T': c = tailPuff; break;
                    case 'G': c = wingCol; break;
                    default: continue;
                }
                ImageDrawPixel(&img, x, y, c);
            }
        }
        Texture2D tex = LoadTextureFromImage(img);
        SetTextureFilter(tex, TEXTURE_FILTER_POINT);
        UnloadImage(img);
        return tex;
    }

    void init() {
        if (loaded) return;
        struct Coat { Color fill, shade, outline, belly; };

        // --- CRITTER (cute chunky square hamster/bunnyloaf: 12x9 adult, 9x6 baby) ---
        constexpr Coat critterCoats[Variants] = {
            {{232, 182, 132, 255}, {214, 156, 104, 255}, {166, 108, 66, 255}, {250, 232, 206, 255}}, // Warm fawn
            {{214, 154, 110, 255}, {192, 128, 84, 255},  {142, 86, 52, 255},  {244, 218, 188, 255}}, // Caramel
            {{236, 222, 198, 255}, {216, 198, 170, 255}, {162, 142, 116, 255},{252, 246, 236, 255}}, // Cream
        };
        static constexpr const char* CritterAdultWalk0[9] = {
            "............",
            "....O..O....",
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            ".OSFFKFFKFO.",
            "T.OFFFFFNNO.",
            "..OFBBBFFFO.",
            "..OOOOOOOO..",
            "...O.O..O..."
        };
        static constexpr const char* CritterAdultWalk1[9] = {
            "............",
            "....O..O....",
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            ".OSFFKFFKFO.",
            "T.OFFFFFNNO.",
            "..OFBBBFFFO.",
            "..OOOOOOOO..",
            "....O..O.O.."
        };
        static constexpr const char* CritterAdultWalk2[9] = {
            "............",
            "....O..O....",
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            ".OSFFKFFKFO.",
            "T.OFFFFFNNO.",
            "..OFBBBFFFO.",
            "..OOOOOOOO..",
            "..O..O..O..."
        };
        static constexpr const char* CritterAdultJump[9] = {
            "....O..O....",
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            "T.SFFKFFKFO.",
            "..OFBBBNNFO.",
            "..OOOOOOOO..",
            "..O......O..",
            "............",
            "............"
        };
        static constexpr const char* CritterAdultGraze[9] = {
            "............",
            "....O..O....",
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            "T.OFFFFKFFO.",
            "..OFBBFFNNO.",
            "..OOOOOOOO..",
            "...O.O..O...",
            "............"
        };
        static constexpr const char* const* CritterAdultPoses[Poses] = {
            CritterAdultWalk0, CritterAdultWalk1, CritterAdultWalk2, CritterAdultWalk1,
            CritterAdultJump, CritterAdultGraze
        };

        static constexpr const char* CritterBabyWalk0[6] = {
            "...O.O...",
            ".OOOOOO..",
            "TOFKFKFO.",
            ".OFBBFFN.",
            ".OOOOOO..",
            "..O..O..."
        };
        static constexpr const char* CritterBabyWalk1[6] = {
            "...O.O...",
            ".OOOOOO..",
            "TOFKFKFO.",
            ".OFBBFFN.",
            ".OOOOOO..",
            "...OO...."
        };
        static constexpr const char* CritterBabyJump[6] = {
            "...O.O...",
            "TOOOOOO..",
            ".OFKFKFN.",
            ".OOBBOO..",
            ".O....O..",
            "........."
        };
        static constexpr const char* CritterBabyGraze[6] = {
            "...O.O...",
            ".OOOOOO..",
            "TOFFKFKF.",
            ".OOBBFNN.",
            ".OOOOOO..",
            "..O..O..."
        };
        static constexpr const char* const* CritterBabyPoses[Poses] = {
            CritterBabyWalk0, CritterBabyWalk1, CritterBabyWalk0, CritterBabyWalk1,
            CritterBabyJump, CritterBabyGraze
        };

        // --- HOG (cute boxy pixel pig: steady head height, short curly tail, big snout: 15x12 adult, 12x9 baby) ---
        constexpr Coat hogCoats[Variants] = {
            {{248, 184, 182, 255}, {238, 156, 152, 255}, {206, 122, 116, 255}, {252, 206, 204, 255}}, // Classic pastel pink!
            {{228, 162, 152, 255}, {204, 134, 124, 255}, {164, 96, 88, 255},   {242, 188, 178, 255}}, // Dusty rose boar
            {{212, 154, 128, 255}, {184, 124, 98, 255},  {140, 86, 66, 255},   {232, 182, 158, 255}}, // Warm ginger pig
        };
        static constexpr const char* HogAdultWalk0[12] = {
            "...............",
            "...............",
            ".....O...O.....",
            "...OOOOOOO.....",
            "..OSFFFFFFO....",
            ".OSSFFFFFFFO...",
            ".OSFFFFKFFKFO..",
            ".OOFFFFFFNNNNN.",
            "O.OFFSSSFFNDNDN",
            "..OOFSSSFFNNNNN",
            "...OOOOOOOOO...",
            "....O.O..O.O..."
        };
        static constexpr const char* HogAdultWalk1[12] = {
            "...............",
            "...............",
            ".....O...O.....",
            "...OOOOOOO.....",
            "..OSFFFFFFO....",
            ".OSSFFFFFFFO...",
            ".OSFFFFKFFKFO..",
            ".OOFFFFFFNNNNN.",
            "O.OFFSSSFFNDNDN",
            "..OOFSSSFFNNNNN",
            "...OOOOOOOOO...",
            ".....O.OO.O...."
        };
        static constexpr const char* HogAdultWalk2[12] = {
            "...............",
            "...............",
            ".....O...O.....",
            "...OOOOOOO.....",
            "..OSFFFFFFO....",
            ".OSSFFFFFFFO...",
            ".OSFFFFKFFKFO..",
            ".OOFFFFFFNNNNN.",
            "O.OFFSSSFFNDNDN",
            "..OOFSSSFFNNNNN",
            "...OOOOOOOOO...",
            "...O..O..O..O.."
        };
        static constexpr const char* HogAdultJump[12] = {
            ".....O...O.....",
            "...OOOOOOO.....",
            "..OSFFFFFFO....",
            ".OSSFFFFFFFO...",
            ".OSFFFFKFFKFO..",
            ".OOFFFFFFNNNNN.",
            "O.OFFSSSFFNDNDN",
            "..OOFSSSFFNNNNN",
            "...OOOOOOOOO...",
            "...O.......O...",
            "...............",
            "..............."
        };
        static constexpr const char* HogAdultGraze[12] = {
            "...............",
            "...............",
            "......O...O....",
            "...OOOOOOOO....",
            "..OSFFFFFFFO...",
            ".OSSFFFFFFFO...",
            ".OOFFSSKFFKFO..",
            "O.OFFSSSFFNNNNN",
            "..OOFSSSFFNDNDN",
            "...OOOOOOOOONNN",
            "....O.O..O.O...",
            "..............."
        };
        static constexpr const char* const* HogAdultPoses[Poses] = {
            HogAdultWalk0, HogAdultWalk1, HogAdultWalk2, HogAdultWalk1, HogAdultJump, HogAdultGraze
        };

        static constexpr const char* HogBabyWalk0[9] = {
            "............",
            "....O..O....",
            "..OOOOOO....",
            ".OSFFFFFO...",
            ".OOFKFKFO...",
            "O.OFSSFFNNN.",
            "..OFSSFFNDN.",
            "..OOOOOOO...",
            "...O.O.O...."
        };
        static constexpr const char* HogBabyWalk1[9] = {
            "............",
            "....O..O....",
            "..OOOOOO....",
            ".OSFFFFFO...",
            ".OOFKFKFO...",
            "O.OFSSFFNNN.",
            "..OFSSFFNDN.",
            "..OOOOOOO...",
            "....O..O...."
        };
        static constexpr const char* HogBabyJump[9] = {
            "....O..O....",
            "..OOOOOO....",
            ".OSFKFKFO...",
            "O.OFSSFFNNN.",
            "..OFSSFFNDN.",
            "..OOOOOOO...",
            "..O.....O...",
            "............",
            "............"
        };
        static constexpr const char* HogBabyGraze[9] = {
            "............",
            ".....O..O...",
            "..OOOOOOO...",
            ".OSFFFFFO...",
            "O.OFSSKFKFO.",
            "..OFSSFFNNN.",
            "..OOOOOONDN.",
            "...O.O.O....",
            "............"
        };
        static constexpr const char* const* HogBabyPoses[Poses] = {
            HogBabyWalk0, HogBabyWalk1, HogBabyWalk0, HogBabyWalk1, HogBabyJump, HogBabyGraze
        };

        // --- BEAR (cuddly square bear: forward-facing muzzle & nose, steady head height, tiny nub tail: 18x15 adult, 15x12 baby) ---
        constexpr Coat bearCoats[Variants] = {
            {{164, 114, 78, 255},  {140, 92, 60, 255},   {102, 62, 38, 255},   {212, 174, 138, 255}}, // Grizzly
            {{92, 84, 86, 255},    {72, 64, 68, 255},    {46, 40, 44, 255},    {148, 134, 128, 255}}, // Black bear
            {{236, 234, 228, 255}, {214, 210, 202, 255}, {168, 162, 152, 255}, {250, 248, 244, 255}}, // Polar bear
        };
        static constexpr const char* BearAdultWalk0[15] = {
            "..................",
            "..................",
            ".....OO....OO.....",
            "....OEOOOOOEO.....",
            "..OOSFFFFFFFFO....",
            ".OSSFFFFFFFFFFO...",
            ".OSFFFFFFFFFFFFO..",
            ".OSFFFFFFFKFFKFO..",
            ".OOFFFFFFFBBBBBB..",
            "O.OFFFFSSFBBNBBB..",
            "..OFFFFSSSBBBBBB..",
            "..OFFFFSSSFFFFO...",
            "...OOOOOOOOOOO....",
            "....OO.OO.OO.OO...",
            "....OO.OO.OO.OO..."
        };
        static constexpr const char* BearAdultWalk1[15] = {
            "..................",
            "..................",
            ".....OO....OO.....",
            "....OEOOOOOEO.....",
            "..OOSFFFFFFFFO....",
            ".OSSFFFFFFFFFFO...",
            ".OSFFFFFFFFFFFFO..",
            ".OSFFFFFFFKFFKFO..",
            ".OOFFFFFFFBBBBBB..",
            "O.OFFFFSSFBBNBBB..",
            "..OFFFFSSSBBBBBB..",
            "..OFFFFSSSFFFFO...",
            "...OOOOOOOOOOO....",
            ".....OO.OOOO.OO...",
            ".....OO....OO....."
        };
        static constexpr const char* BearAdultWalk2[15] = {
            "..................",
            "..................",
            ".....OO....OO.....",
            "....OEOOOOOEO.....",
            "..OOSFFFFFFFFO....",
            ".OSSFFFFFFFFFFO...",
            ".OSFFFFFFFFFFFFO..",
            ".OSFFFFFFFKFFKFO..",
            ".OOFFFFFFFBBBBBB..",
            "O.OFFFFSSFBBNBBB..",
            "..OFFFFSSSBBBBBB..",
            "..OFFFFSSSFFFFO...",
            "...OOOOOOOOOOO....",
            "...OO..OO..OO..OO.",
            "...OO..........OO."
        };
        static constexpr const char* BearAdultJump[15] = {
            ".....OO....OO.....",
            "....OEOOOOOEO.....",
            "..OOSFFFFFFFFO....",
            ".OSSFFFFFFFFFFO...",
            ".OSFFFFFFFKFFKFO..",
            ".OOFFFFFFFBBBBBB..",
            "O.OFFFFSSFBBNBBB..",
            "..OFFFFSSSBBBBBB..",
            "..OFFFFSSSFFFFO...",
            "...OOOOOOOOOOO....",
            "...OO........OO...",
            "..OO..........OO..",
            "..................",
            "..................",
            ".................."
        };
        static constexpr const char* BearAdultGraze[15] = {
            "..................",
            "..................",
            "......OO....OO....",
            "....OOEOOOOOEO....",
            "..OOSFFFFFFFFFO...",
            ".OSSFFFFFFFFFFO...",
            ".OSFFFFFFFFFFFFO..",
            ".OOFFFFFFFKFFKFO..",
            "O.OFFFFSSBBBBBB...",
            "..OFFFFSSBBNBBB...",
            "..OFFFFSSBBBBBB...",
            "...OOOOOOOOOOO....",
            "....OO.OO.OO.OO...",
            "....OO.OO.OO.OO...",
            ".................."
        };
        static constexpr const char* const* BearAdultPoses[Poses] = {
            BearAdultWalk0, BearAdultWalk1, BearAdultWalk2, BearAdultWalk1, BearAdultJump, BearAdultGraze
        };

        static constexpr const char* BearBabyWalk0[12] = {
            "...............",
            "...............",
            "....OO...OO....",
            "...OEOOOOOEO...",
            ".OOSFFFFFFFO...",
            ".OSFFFFFKFKFO..",
            ".OOFFFFFBBBBB..",
            "O.OFFSSFBBNBB..",
            "..OFFSSSBBBBB..",
            "..OOOOOOOOOO...",
            "...OO....OO....",
            "...OO....OO...."
        };
        static constexpr const char* BearBabyWalk1[12] = {
            "...............",
            "...............",
            "....OO...OO....",
            "...OEOOOOOEO...",
            ".OOSFFFFFFFO...",
            ".OSFFFFFKFKFO..",
            ".OOFFFFFBBBBB..",
            "O.OFFSSFBBNBB..",
            "..OFFSSSBBBBB..",
            "..OOOOOOOOOO...",
            "....OO..OO.....",
            "....OO..OO....."
        };
        static constexpr const char* BearBabyJump[12] = {
            "....OO...OO....",
            "...OEOOOOOEO...",
            ".OOSFFFFFFFO...",
            ".OSFFFFFKFKFO..",
            ".OOFFFFFBBBBB..",
            "O.OFFSSFBBNBB..",
            "..OFFSSSBBBBB..",
            "..OOOOOOOOOO...",
            "..OO......OO...",
            "...............",
            "...............",
            "..............."
        };
        static constexpr const char* BearBabyGraze[12] = {
            "...............",
            "...............",
            ".....OO...OO...",
            "...OOEOOOOOEO..",
            ".OOSFFFFFFFFO..",
            ".OOFFFFFKFKFO..",
            "O.OFFSSBBBBB...",
            "..OFFSSBBNBB...",
            "..OOOOOOOOOO...",
            "...OO....OO....",
            "...OO....OO....",
            "..............."
        };
        static constexpr const char* const* BearBabyPoses[Poses] = {
            BearBabyWalk0, BearBabyWalk1, BearBabyWalk0, BearBabyWalk1, BearBabyJump, BearBabyGraze
        };

        // --- BEE (6x6 chunky square striped bumblebee with fluttering wings, drawn at 2x2 world px!) ---
        static constexpr const char* BeeFrame0[6] = {
            ".GG.G.",
            ".OOOO.",
            "OFKFKO",
            "OFKFFO",
            ".OOOO.",
            "......"
        };
        static constexpr const char* BeeFrame1[6] = {
            "......",
            "GGOOO.",
            "OFKFKO",
            "OFKFFO",
            ".OOOO.",
            "......"
        };
        static constexpr const char* BeeFrame2[6] = {
            ".G.GG.",
            ".OOOO.",
            "OFKFKO",
            "OFKFFO",
            ".OOOO.",
            "......"
        };
        static constexpr const char* BeeFrame3[6] = {
            "......",
            ".OOOGG",
            "OFKFKO",
            "OFKFFO",
            ".OOOO.",
            "......"
        };
        static constexpr const char* const* BeeRows[4] = {BeeFrame0, BeeFrame1, BeeFrame2, BeeFrame3};

        for (int v = 0; v < Variants; ++v) {
            for (int p = 0; p < Poses; ++p) {
                critterAdult[v][p] = buildSprite(12, 9,  CritterAdultPoses[p], critterCoats[v].fill, critterCoats[v].shade, critterCoats[v].outline, critterCoats[v].belly);
                critterBaby[v][p]  = buildSprite(9,  6,  CritterBabyPoses[p],  critterCoats[v].fill, critterCoats[v].shade, critterCoats[v].outline, critterCoats[v].belly);
                hogAdult[v][p]     = buildSprite(15, 12, HogAdultPoses[p],     hogCoats[v].fill,     hogCoats[v].shade,     hogCoats[v].outline,     hogCoats[v].belly,
                                                 Color{244, 144, 152, 255}, Color{198, 96, 102, 255});
                hogBaby[v][p]      = buildSprite(12, 9,  HogBabyPoses[p],      hogCoats[v].fill,     hogCoats[v].shade,     hogCoats[v].outline,     hogCoats[v].belly,
                                                 Color{246, 154, 162, 255}, Color{204, 102, 108, 255});
                bearAdult[v][p]    = buildSprite(18, 15, BearAdultPoses[p],    bearCoats[v].fill,    bearCoats[v].shade,    bearCoats[v].outline,    bearCoats[v].belly,
                                                 Color{52, 40, 36, 255}, Color{32, 24, 22, 255}, bearCoats[v].belly);
                bearBaby[v][p]     = buildSprite(15, 12, BearBabyPoses[p],     bearCoats[v].fill,    bearCoats[v].shade,    bearCoats[v].outline,    bearCoats[v].belly,
                                                 Color{52, 40, 36, 255}, Color{32, 24, 22, 255}, bearCoats[v].belly);
            }
        }
        for (int f = 0; f < 4; ++f) {
            beeFrames[f] = buildSprite(6, 6, BeeRows[f],
                                       Color{252, 214, 54, 255}, Color{234, 184, 32, 255},
                                       Color{72, 52, 30, 255},   Color{255, 240, 144, 255});
        }
        loaded = true;
    }

    void unload() {
        if (!loaded) return;
        for (int v = 0; v < Variants; ++v) {
            for (int p = 0; p < Poses; ++p) {
                if (critterAdult[v][p].id) UnloadTexture(critterAdult[v][p]);
                if (critterBaby[v][p].id)  UnloadTexture(critterBaby[v][p]);
                if (hogAdult[v][p].id)     UnloadTexture(hogAdult[v][p]);
                if (hogBaby[v][p].id)      UnloadTexture(hogBaby[v][p]);
                if (bearAdult[v][p].id)    UnloadTexture(bearAdult[v][p]);
                if (bearBaby[v][p].id)     UnloadTexture(bearBaby[v][p]);
            }
        }
        for (int f = 0; f < 4; ++f) if (beeFrames[f].id) UnloadTexture(beeFrames[f]);
        loaded = false;
    }

    void drawAll(const sim::Simulation& simWorld, bool lifeView, bool tempView, bool interpolate = true) const {
        if (!loaded || simWorld.animalCount() == 0) return;
        const auto list = simWorld.animalRenderList();
        const auto& grids = simWorld.field().grids;
        for (const auto& a : list) {
            const int v = int(a.variant) % Variants;
            const int pose = a.jumping ? 4 : (a.grazing ? 5 : (int(a.walkFrame) & 3));
            Texture2D tex{};
            if (a.species == sim::SpeciesId::Bee) {
                tex = beeFrames[int(a.walkFrame) & 3];
            } else if (a.species == sim::SpeciesId::Hog) {
                tex = a.adult ? hogAdult[v][pose] : hogBaby[v][pose];
            } else if (a.species == sim::SpeciesId::Bear) {
                tex = a.adult ? bearAdult[v][pose] : bearBaby[v][pose];
            } else {
                tex = a.adult ? critterAdult[v][pose] : critterBaby[v][pose];
            }
            if (!tex.id) continue;

            // Smooth 90-degree pixel-grid alignment with gentle 17-degree corner transition (no snap stutter!)
            const float rawDeg = std::atan2(a.ux, -a.uy) * 57.2957795f;
            const float cardDeg = std::round(rawDeg / 90.0f) * 90.0f;
            const float diff = rawDeg - cardDeg;
            const float absDiff = std::abs(diff);
            float angleDeg = cardDeg;
            constexpr float FlatZone = 28.0f;
            if (absDiff > FlatZone) {
                const float u = std::clamp((absDiff - FlatZone) / (45.0f - FlatZone), 0.0f, 1.0f);
                const float s = u * u * (3.0f - 2.0f * u);
                angleDeg = cardDeg + (diff >= 0.0f ? 45.0f : -45.0f) * s;
            }
            const float wWorld = (a.species == sim::SpeciesId::Bee) ? 2.0f : float(a.length);
            const float hWorld = (a.species == sim::SpeciesId::Bee) ? 2.0f : float(a.height);

            const float rad = angleDeg * 0.0174532925f;
            const float rUx = std::sin(rad), rUy = -std::cos(rad);

            sim::Vec2 dispOff{};
            if (interpolate && a.owner >= 0 && a.owner < int(grids.size())) {
                dispOff = grids[a.owner].displayOffset();
            }

            const float cx = a.x + rUx * (hWorld * 0.50f) + dispOff.x;
            const float cy = a.y + rUy * (hWorld * 0.50f) + dispOff.y;

            const Rectangle src{
                0.0f, 0.0f,
                a.facing >= 0 ? float(tex.width) : -float(tex.width),
                float(tex.height)
            };
            const Rectangle dst{cx, cy, wWorld, hWorld};
            const Vector2 origin{wWorld * 0.5f, hWorld * 0.5f};

            Color tint = WHITE;
            if (a.hurtFlash) {
                tint = Color{255, 78, 78, 255}; // Bright red flash on combat hit!
            } else if (lifeView) {
                const auto lc = sim::speciesSpec(a.species).lifeViewColor;
                tint = Color{lc.r, lc.g, lc.b, 255};
            } else if (tempView) {
                tint = Color{255, 224, 176, 255};
            }
            DrawTexturePro(tex, src, dst, origin, angleDeg, tint);
        }
    }
};

} // namespace ui
