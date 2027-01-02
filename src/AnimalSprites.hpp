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
    static constexpr int FishVariants = 5;
    static constexpr int BirdVariants = 5;
    static constexpr int Poses = 6;

    std::array<std::array<Texture2D, Poses>, Variants> critterAdult{}, critterBaby{};
    std::array<std::array<Texture2D, Poses>, Variants> hogAdult{}, hogBaby{};
    std::array<std::array<Texture2D, Poses>, Variants> bearAdult{}, bearBaby{};
    std::array<std::array<Texture2D, Poses>, Variants> walrusAdult{}, walrusBaby{};
    std::array<std::array<Texture2D, 4>, FishVariants> fishAdult{}, fishBaby{};
    std::array<std::array<Texture2D, Poses>, BirdVariants> birdAdult{}, birdBaby{};
    std::array<std::array<Texture2D, 4>, Variants> mothAdult{}, mothBaby{};
    std::array<std::array<Texture2D, 4>, Variants> scarabAdult{}, scarabBaby{};
    std::array<std::array<Texture2D, 4>, Variants> astrophageAdult{}, astrophageBaby{};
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

        // --- FISH (5 tropical colors x 3 size scales: 9x6 adult, 6x3 baby, chunky square aesthetic!) ---
        constexpr Coat fishCoats[FishVariants] = {
            {{250, 142, 56, 255},  {232, 108, 36, 255},  {174, 72, 24, 255},   {254, 232, 206, 255}}, // Clownfish orange
            {{68, 198, 244, 255},  {44, 162, 218, 255},  {28, 112, 164, 255},  {196, 242, 255, 255}}, // Tropical blue
            {{250, 222, 68, 255},  {232, 192, 38, 255},  {172, 134, 22, 255},  {255, 246, 178, 255}}, // Sunburst yellow
            {{242, 114, 174, 255}, {216, 82, 146, 255},  {158, 52, 102, 255},  {254, 208, 232, 255}}, // Coral pink
            {{92, 224, 132, 255},  {62, 192, 104, 255},  {38, 136, 72, 255},   {204, 250, 216, 255}}, // Reef green
        };
        static constexpr const char* FishAdult0[6] = {
            "O..OOOO..",
            "OOOFFFSO.",
            "OOSFFKFO.",
            "OOSBBFFO.",
            "OOOBBBFO.",
            "O..OOOO.."
        };
        static constexpr const char* FishAdult1[6] = {
            ".O.OOOO..",
            "OOOFFFSO.",
            ".OSFFKFO.",
            ".OSBBFFO.",
            "OOOBBBFO.",
            ".O.OOOO.."
        };
        static constexpr const char* FishBaby0[3] = {
            "O.OOO.",
            "OOFKFO",
            "O.OOO."
        };
        static constexpr const char* FishBaby1[3] = {
            ".OOOO.",
            "OOFKFO",
            ".OOOO."
        };
        static constexpr const char* const* FishAdultFrames[4] = {FishAdult0, FishAdult1, FishAdult0, FishAdult1};
        static constexpr const char* const* FishBabyFrames[4]  = {FishBaby0,  FishBaby1,  FishBaby0,  FishBaby1};
        for (int v = 0; v < FishVariants; ++v) {
            for (int f = 0; f < 4; ++f) {
                fishAdult[v][f] = buildSprite(9, 6, FishAdultFrames[f], fishCoats[v].fill, fishCoats[v].shade, fishCoats[v].outline, fishCoats[v].belly);
                fishBaby[v][f]  = buildSprite(6, 3, FishBabyFrames[f],  fishCoats[v].fill, fishCoats[v].shade, fishCoats[v].outline, fishCoats[v].belly);
            }
        }

        // --- WALRUS (amphibious chunky tusked marine mammal: 18x12 adult, 12x9 baby) ---
        // Uses 'T' (ivory white) for big iconic tusks and 'B' for plump whiskered snout!
        constexpr Coat walrusCoats[Variants] = {
            {{168, 132, 114, 255}, {142, 108, 92, 255},  {102, 74, 62, 255},   {208, 178, 158, 255}}, // Warm cinnamon
            {{134, 138, 146, 255}, {108, 112, 122, 255}, {74, 78, 88, 255},    {178, 182, 188, 255}}, // Arctic slate
            {{188, 158, 132, 255}, {162, 132, 106, 255}, {118, 92, 72, 255},   {224, 200, 178, 255}}, // Sandy tan
        };
        static constexpr const char* WalrusAdultWalk0[12] = {
            "..................",
            "....OOOOOOOOOO....",
            "...OSFFFFFFFFFO...",
            "..OSSFFFFFFFFFFO..",
            ".OSFFFFFFFKFFKFO..",
            ".OSFFFFFFFBBBBBB..",
            "O.OFFFFSSFBBNBBB..",
            ".OOFFFFSSSBBBBBB..",
            "..OFFFFSSSBTBTBO..",
            "...OOOOOOOO.T.T...",
            "...OO...OO..T.T...",
            "..OOO...OOO......."
        };
        static constexpr const char* WalrusAdultWalk1[12] = {
            "..................",
            "....OOOOOOOOOO....",
            "...OSFFFFFFFFFO...",
            "..OSSFFFFFFFFFFO..",
            ".OSFFFFFFFKFFKFO..",
            ".OSFFFFFFFBBBBBB..",
            "O.OFFFFSSFBBNBBB..",
            ".OOFFFFSSSBBBBBB..",
            "..OFFFFSSSBTBTBO..",
            "...OOOOOOOO.T.T...",
            "....OO...OO.T.T...",
            "....OOO..OOO......"
        };
        static constexpr const char* WalrusAdultJump[12] = {
            "....OOOOOOOOOO....",
            "...OSFFFFFFFFFO...",
            "..OSSFFFFFFFFFFO..",
            ".OSFFFFFFFKFFKFO..",
            ".OSFFFFFFFBBBBBB..",
            "O.OFFFFSSFBBNBBB..",
            ".OOFFFFSSSBBBBBB..",
            "..OFFFFSSSBTBTBO..",
            "...OOOOOOOO.T.T...",
            "..OO.....OO.T.T...",
            "..................",
            ".................."
        };
        static constexpr const char* WalrusAdultGraze[12] = {
            "..................",
            ".....OOOOOOOOOO...",
            "...OOSFFFFFFFFFO..",
            "..OSSFFFFFFFFFFO..",
            ".OSFFFFFFFKFFKFO..",
            "O.OFFFFSSSBBBBBB..",
            ".OOFFFFSSFBBNBBB..",
            "..OFFFFSSSBBBBBB..",
            "...OOOOOOOO.T.T...",
            "...OO...OO..T.T...",
            "..OOO...OOO.......",
            ".................."
        };
        static constexpr const char* const* WalrusAdultPoses[Poses] = {
            WalrusAdultWalk0, WalrusAdultWalk1, WalrusAdultWalk0, WalrusAdultWalk1,
            WalrusAdultJump, WalrusAdultGraze
        };

        static constexpr const char* WalrusBabyWalk0[9] = {
            "............",
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            ".OSFFKFKFO..",
            "O.OFFSBBBB..",
            ".OOFFSBNBB..",
            "..OOOOOBTO..",
            "..OO..O.T...",
            ".OO...OO...."
        };
        static constexpr const char* WalrusBabyWalk1[9] = {
            "............",
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            ".OSFFKFKFO..",
            "O.OFFSBBBB..",
            ".OOFFSBNBB..",
            "..OOOOOBTO..",
            "...OO.O.T...",
            "...OO..OO..."
        };
        static constexpr const char* WalrusBabyJump[9] = {
            "..OOOOOOO...",
            ".OSFFFFFFO..",
            ".OSFFKFKFO..",
            "O.OFFSBBBB..",
            ".OOFFSBNBB..",
            "..OOOOOBTO..",
            ".OO...O.T...",
            "............",
            "............"
        };
        static constexpr const char* const* WalrusBabyPoses[Poses] = {
            WalrusBabyWalk0, WalrusBabyWalk1, WalrusBabyWalk0, WalrusBabyWalk1,
            WalrusBabyJump, WalrusBabyWalk0
        };
        for (int v = 0; v < Variants; ++v) {
            for (int p = 0; p < Poses; ++p) {
                walrusAdult[v][p] = buildSprite(18, 12, WalrusAdultPoses[p], walrusCoats[v].fill, walrusCoats[v].shade, walrusCoats[v].outline, walrusCoats[v].belly,
                                                Color{68, 52, 46, 255});
                walrusBaby[v][p]  = buildSprite(12, 9,  WalrusBabyPoses[p],  walrusCoats[v].fill, walrusCoats[v].shade, walrusCoats[v].outline, walrusCoats[v].belly,
                                                Color{68, 52, 46, 255});
            }
        }

        // --- BIRD (5 vibrant plumage colors: 9x9 adult, 6x6 baby; walk, flap, roost, peck!) ---
        // Poses: 0,1 = walk/hop, 2,3 = wing-flap flying, 4 = jump/fly-up, 5 = peck/graze
        constexpr Coat birdCoats[BirdVariants] = {
            {{232, 62, 68, 255},   {196, 42, 48, 255},   {142, 28, 34, 255},   {248, 174, 168, 255}}, // Cardinal red
            {{68, 146, 238, 255},  {46, 112, 204, 255},  {32, 74, 142, 255},   {236, 244, 252, 255}}, // Bluejay blue
            {{250, 214, 58, 255},  {228, 182, 34, 255},  {168, 126, 22, 255},  {255, 246, 184, 255}}, // Canary gold
            {{78, 212, 108, 255},  {52, 176, 82, 255},   {34, 122, 56, 255},   {226, 250, 174, 255}}, // Emerald parakeet
            {{104, 112, 124, 255}, {76, 82, 94, 255},    {48, 52, 62, 255},    {242, 134, 68, 255}},  // Robin slate-orange
        };
        static constexpr const char* BirdAdultWalk0[9] = {
            "....O....",
            "...OOOO..",
            "..OFFFFO.",
            ".OOSFFKFN",
            "O.OSFFFNN",
            ".OOFBBFO.",
            "..OOOOO..",
            "...O.O...",
            "...O..O.."
        };
        static constexpr const char* BirdAdultWalk1[9] = {
            "....O....",
            "...OOOO..",
            "..OFFFFO.",
            ".OOSFFKFN",
            "O.OSFFFNN",
            ".OOFBBFO.",
            "..OOOOO..",
            "....O....",
            "...O.O..."
        };
        static constexpr const char* BirdAdultFly0[9] = {
            "..OO.....",
            ".OSSO.OO.",
            ".OSOOFFO.",
            "O.OOSFKFN",
            ".OOFFBFNN",
            "..OOBBFO.",
            "...OOOO..",
            ".........",
            "........."
        };
        static constexpr const char* BirdAdultFly1[9] = {
            ".........",
            "....OOOO.",
            "..OOFFFO.",
            "O.OFFFKFN",
            ".OOSFBFNN",
            ".OSSOFO..",
            "..OO.OO..",
            ".........",
            "........."
        };
        static constexpr const char* BirdAdultGraze[9] = {
            ".........",
            "....O....",
            "..OOOOO..",
            ".OOSFFFO.",
            "O.OFFFKFO",
            ".OOFBBFNN",
            "..OOOOO.N",
            "...O.O...",
            "...O..O.."
        };
        static constexpr const char* const* BirdAdultPoses[Poses] = {
            BirdAdultWalk0, BirdAdultWalk1, BirdAdultFly0, BirdAdultFly1, BirdAdultFly0, BirdAdultGraze
        };

        static constexpr const char* BirdBabyWalk0[6] = {
            "..OO..",
            ".OFFO.",
            "OOFKFN",
            ".OBFO.",
            ".OOOO.",
            "..OO.."
        };
        static constexpr const char* BirdBabyWalk1[6] = {
            "..OO..",
            ".OFFO.",
            "OOFKFN",
            ".OBFO.",
            ".OOOO.",
            ".O..O."
        };
        static constexpr const char* BirdBabyFly0[6] = {
            "O.OO..",
            "OOSFO.",
            ".OFKFN",
            ".OBBO.",
            "..OO..",
            "......"
        };
        static constexpr const char* BirdBabyFly1[6] = {
            "..OO..",
            ".OFFO.",
            "OOSKFN",
            "O.BBO.",
            "..OO..",
            "......"
        };
        static constexpr const char* const* BirdBabyPoses[Poses] = {
            BirdBabyWalk0, BirdBabyWalk1, BirdBabyFly0, BirdBabyFly1, BirdBabyFly0, BirdBabyWalk0
        };
        for (int v = 0; v < BirdVariants; ++v) {
            for (int p = 0; p < Poses; ++p) {
                birdAdult[v][p] = buildSprite(9, 9, BirdAdultPoses[p], birdCoats[v].fill, birdCoats[v].shade, birdCoats[v].outline, birdCoats[v].belly,
                                              Color{248, 186, 52, 255});
                birdBaby[v][p]  = buildSprite(6, 6, BirdBabyPoses[p],  birdCoats[v].fill, birdCoats[v].shade, birdCoats[v].outline, birdCoats[v].belly,
                                              Color{248, 186, 52, 255});
            }
        }

        // --- 0.39.2 SOLAR MOTH (3 luminous celestial palettes, 12x9 adult / 9x6 baby, 4-frame wingbeat) ---
        constexpr Coat mothCoats[Variants] = {
            {{255, 224, 118, 255}, {238, 174,  62, 255}, {154,  92,  34, 255}, {255, 248, 206, 255}}, // Solar Luna Gold
            {{255, 176, 152, 255}, {236, 108, 148, 255}, {148,  54,  96, 255}, {255, 236, 176, 255}}, // Dawn Rose-Gold
            {{248, 232, 148, 255}, {142, 214, 252, 255}, { 64, 118, 168, 255}, {255, 252, 224, 255}}, // Corona Gold-Cyan
        };
        static constexpr const char* MothAdult0[9] = {
            ".G........G.",
            "OFO..OO..OFO",
            "OFBO.OF.OBFO",
            "OSFOOFOOOFSO",
            ".OSFOFFOFSO.",
            "..OOSFFSOO..",
            "..OFO..OFO..",
            "...O....O...",
            "............"
        };
        static constexpr const char* MothAdult1[9] = {
            "..G......G..",
            ".OFO.OO.OFO.",
            ".OFBOOFOBFO.",
            "..OSFFFFSO..",
            "..OSFOOFSO..",
            "...OOFFOO...",
            "...OFOOFO...",
            "....O..O....",
            "............"
        };
        static constexpr const char* MothAdult2[9] = {
            "...G....G...",
            "...O.OO.O...",
            "..OFOFFOFO..",
            "..OFBFFBFO..",
            "..OOSFFSOO..",
            "...OSFFSO...",
            "...OFOOFO...",
            "....O..O....",
            "............"
        };
        static constexpr const char* const* MothAdultFrames[4] = {MothAdult0, MothAdult1, MothAdult2, MothAdult1};
        static constexpr const char* MothBaby0[6] = {
            "G.......G",
            "OFO.O.OFO",
            "OBFOFOFBO",
            ".OSFFFSO.",
            "..OFOFO..",
            "...O.O..."
        };
        static constexpr const char* MothBaby1[6] = {
            ".G.....G.",
            ".OF.O.FO.",
            ".OBFFFOO.",
            "..OSFSO..",
            "..OFOFO..",
            "...O.O..."
        };
        static constexpr const char* MothBaby2[6] = {
            "..G...G..",
            "..O.O.O..",
            ".OFBFBO..",
            "..OSFSO..",
            "...OFO...",
            "........."
        };
        static constexpr const char* const* MothBabyFrames[4] = {MothBaby0, MothBaby1, MothBaby2, MothBaby1};
        for (int v = 0; v < Variants; ++v) {
            for (int f = 0; f < 4; ++f) {
                mothAdult[v][f] = buildSprite(12, 9, MothAdultFrames[f], mothCoats[v].fill, mothCoats[v].shade, mothCoats[v].outline, mothCoats[v].belly);
                mothBaby[v][f]  = buildSprite(9,  6, MothBabyFrames[f],  mothCoats[v].fill, mothCoats[v].shade, mothCoats[v].outline, mothCoats[v].belly);
            }
        }

        // --- 0.39.4 SOLAR SCARAB (3 metallic gold palettes, 9x6 adult / 6x6 baby; frames 0-1 scuttle, 2-3 wing-flutter!) ---
        constexpr Coat scarabCoats[Variants] = {
            {{255, 214,  62, 255}, {224, 162,  28, 255}, {112,  72,  16, 255}, {255, 246, 178, 255}}, // Royal Egyptian Gold
            {{248, 184,  64, 255}, {204, 122,  32, 255}, { 98,  52,  18, 255}, {255, 232, 152, 255}}, // Sun-Copper Gold
            {{236, 220,  74, 255}, {136, 198,  92, 255}, { 62,  92,  36, 255}, {252, 248, 192, 255}}, // Iridescent Emerald-Gold
        };
        static constexpr const char* ScarabAdult0[6] = {
            "..OOOOO..",
            ".OBFFFOO.",
            "OFFFSSFFO",
            "OSSSSSSOO",
            ".O.O.O.O.",
            "........."
        };
        static constexpr const char* ScarabAdult1[6] = {
            "..OOOOO..",
            ".OBFFFOO.",
            "OFFFSSFFO",
            "OSSSSSSOO",
            "O.O.O.O..",
            "........."
        };
        static constexpr const char* ScarabAdultFly0[6] = {
            "GG.....GG",
            "OGGOOOGGO",
            ".OBFFFOO.",
            "OFFSSSFFO",
            ".OOOOOOO.",
            "........."
        };
        static constexpr const char* ScarabAdultFly1[6] = {
            "..G...G..",
            ".OGOOOGO.",
            ".OBFFFOO.",
            "OFFSSSFFO",
            ".OOOOOOO.",
            "........."
        };
        static constexpr const char* const* ScarabAdultFrames[4] = {
            ScarabAdult0, ScarabAdult1, ScarabAdultFly0, ScarabAdultFly1
        };
        static constexpr const char* ScarabBaby0[6] = {
            "......",
            ".OOOO.",
            "OBFFOO",
            "OSSSSO",
            ".O..O.",
            "......"
        };
        static constexpr const char* ScarabBaby1[6] = {
            "......",
            ".OOOO.",
            "OBFFOO",
            "OSSSSO",
            "O..O..",
            "......"
        };
        static constexpr const char* ScarabBabyFly0[6] = {
            "G....G",
            "OGOOOG",
            "OBFFOO",
            ".OOOO.",
            "......",
            "......"
        };
        static constexpr const char* ScarabBabyFly1[6] = {
            ".G..G.",
            ".OOOO.",
            "OBFFOO",
            ".OOOO.",
            "......",
            "......"
        };
        static constexpr const char* const* ScarabBabyFrames[4] = {
            ScarabBaby0, ScarabBaby1, ScarabBabyFly0, ScarabBabyFly1
        };
        for (int v = 0; v < Variants; ++v) {
            for (int f = 0; f < 4; ++f) {
                scarabAdult[v][f] = buildSprite(9, 6, ScarabAdultFrames[f], scarabCoats[v].fill, scarabCoats[v].shade, scarabCoats[v].outline, scarabCoats[v].belly);
                scarabBaby[v][f]  = buildSprite(6, 6, ScarabBabyFrames[f],  scarabCoats[v].fill, scarabCoats[v].shade, scarabCoats[v].outline, scarabCoats[v].belly);
            }
        }

        // --- 0.39.6 ASTROPHAGE (tiny deep-space solar microbe with glowing Petrova-red core: 6x6) ---
        constexpr Coat astroCoats[Variants] = {
            {{62, 22, 48, 255}, {34, 14, 30, 255}, {122, 34, 62, 255}, {255, 58, 74, 255}},  // Obsidian-crimson
            {{48, 24, 58, 255}, {26, 14, 36, 255}, {108, 42, 82, 255}, {255, 84, 52, 255}},  // Deep plum-ember
            {{42, 28, 44, 255}, {22, 16, 26, 255}, {136, 38, 54, 255}, {255, 42, 92, 255}},  // Charcoal-ruby
        };
        static constexpr const char* AstroIdle0[6] = {
            "..OO..",
            ".OFFO.",
            "OFBBFO",
            "OFBBFO",
            ".OSFO.",
            "..OO.."
        };
        static constexpr const char* AstroIdle1[6] = {
            "..OO..",
            ".OSFO.",
            "OFBBFO",
            "OFBBFO",
            ".OFFO.",
            "..OO.."
        };
        static constexpr const char* AstroThrust0[6] = {
            "..BO..",
            ".OBBO.",
            "OBBBBO",
            "OBBBBO",
            ".OBBO.",
            "..OB.."
        };
        static constexpr const char* AstroThrust1[6] = {
            "..OO..",
            ".OBBO.",
            "OBTTBO",
            "OBBBBO",
            ".OBBO.",
            "..OO.."
        };
        static constexpr const char* const* AstroFrames[4] = {
            AstroIdle0, AstroIdle1, AstroThrust0, AstroThrust1
        };
        static constexpr const char* AstroBaby0[6] = {
            "......",
            "..OO..",
            ".OBBO.",
            ".OFFO.",
            "..OO..",
            "......"
        };
        static constexpr const char* AstroBaby1[6] = {
            "......",
            "..OO..",
            ".OBBO.",
            ".OBBO.",
            "..OO..",
            "......"
        };
        static constexpr const char* const* AstroBabyFrames[4] = {
            AstroBaby0, AstroBaby1, AstroBaby1, AstroBaby0
        };
        for (int v = 0; v < Variants; ++v) {
            for (int f = 0; f < 4; ++f) {
                astrophageAdult[v][f] = buildSprite(6, 6, AstroFrames[f], astroCoats[v].fill, astroCoats[v].shade, astroCoats[v].outline, astroCoats[v].belly);
                astrophageBaby[v][f]  = buildSprite(6, 6, AstroBabyFrames[f], astroCoats[v].fill, astroCoats[v].shade, astroCoats[v].outline, astroCoats[v].belly);
            }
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
                if (walrusAdult[v][p].id)  UnloadTexture(walrusAdult[v][p]);
                if (walrusBaby[v][p].id)   UnloadTexture(walrusBaby[v][p]);
            }
        }
        for (int v = 0; v < FishVariants; ++v)
            for (int f = 0; f < 4; ++f) {
                if (fishAdult[v][f].id) UnloadTexture(fishAdult[v][f]);
                if (fishBaby[v][f].id)  UnloadTexture(fishBaby[v][f]);
            }
        for (int v = 0; v < BirdVariants; ++v)
            for (int p = 0; p < Poses; ++p) {
                if (birdAdult[v][p].id) UnloadTexture(birdAdult[v][p]);
                if (birdBaby[v][p].id)  UnloadTexture(birdBaby[v][p]);
            }
        for (int v = 0; v < Variants; ++v)
            for (int f = 0; f < 4; ++f) {
                if (mothAdult[v][f].id) UnloadTexture(mothAdult[v][f]);
                if (mothBaby[v][f].id)  UnloadTexture(mothBaby[v][f]);
                if (scarabAdult[v][f].id) UnloadTexture(scarabAdult[v][f]);
                if (scarabBaby[v][f].id)  UnloadTexture(scarabBaby[v][f]);
                if (astrophageAdult[v][f].id) UnloadTexture(astrophageAdult[v][f]);
                if (astrophageBaby[v][f].id)  UnloadTexture(astrophageBaby[v][f]);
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
            } else if (a.species == sim::SpeciesId::SolarMoth) {
                tex = a.adult ? mothAdult[v][int(a.walkFrame) & 3] : mothBaby[v][int(a.walkFrame) & 3];
            } else if (a.species == sim::SpeciesId::Scarab) {
                const int sf = a.jumping ? (2 + (int(a.walkFrame) & 1)) : (int(a.walkFrame) & 1);
                tex = a.adult ? scarabAdult[v][sf] : scarabBaby[v][sf];
            } else if (a.species == sim::SpeciesId::Astrophage) {
                const int af = a.grazing ? (2 + (int(a.walkFrame) & 1)) : (int(a.walkFrame) & 1);
                tex = astrophageAdult[v][af];
            } else if (a.species == sim::SpeciesId::Fish) {
                const int fv = int(a.variant) % FishVariants;
                tex = a.adult ? fishAdult[fv][int(a.walkFrame) & 3] : fishBaby[fv][int(a.walkFrame) & 3];
            } else if (a.species == sim::SpeciesId::Bird) {
                const int bv = int(a.variant) % BirdVariants;
                const int bPose = a.jumping ? (2 + (int(a.walkFrame) & 1))
                                            : (a.grazing ? 5 : (int(a.walkFrame) & 1));
                tex = a.adult ? birdAdult[bv][bPose] : birdBaby[bv][bPose];
            } else if (a.species == sim::SpeciesId::Walrus) {
                tex = a.adult ? walrusAdult[v][pose] : walrusBaby[v][pose];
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
            float wWorld = (a.species == sim::SpeciesId::Bee) ? 2.0f
                         : (a.species == sim::SpeciesId::SolarMoth) ? (a.adult ? 3.8f : 2.6f)
                         : (a.species == sim::SpeciesId::Scarab) ? (a.adult ? 2.8f : 2.0f)
                         : (a.species == sim::SpeciesId::Astrophage) ? 1.8f
                         : float(a.length);
            float hWorld = (a.species == sim::SpeciesId::Bee) ? 2.0f
                         : (a.species == sim::SpeciesId::SolarMoth) ? (a.adult ? 2.9f : 2.0f)
                         : (a.species == sim::SpeciesId::Scarab) ? (a.adult ? 2.0f : 1.5f)
                         : (a.species == sim::SpeciesId::Astrophage) ? 1.8f
                         : float(a.height);
            if (a.species == sim::SpeciesId::Fish) {
                // Varying fish sizes (0.82x small, 1.0x medium, 1.22x large) per individual!
                static constexpr float FishScale[3] = {0.82f, 1.00f, 1.22f};
                const float fs = FishScale[a.id % 3U];
                wWorld *= fs;
                hWorld *= fs;
            }

            const float rad = angleDeg * 0.0174532925f;
            const float rUx = std::sin(rad), rUy = -std::cos(rad);

            sim::Vec2 dispOff{};
            if (interpolate && a.owner >= 0 && a.owner < int(grids.size())) {
                dispOff = grids[a.owner].displayOffset();
            }

            const float yLift = (a.species == sim::SpeciesId::SolarMoth) ? 0.36f
                              : (a.species == sim::SpeciesId::Scarab) ? 0.32f : 0.50f;
            const float cx = a.x + rUx * (hWorld * yLift) + dispOff.x;
            const float cy = a.y + rUy * (hWorld * yLift) + dispOff.y;

            const Rectangle src{
                0.0f, 0.0f,
                a.facing >= 0 ? float(tex.width) : -float(tex.width),
                float(tex.height)
            };
            const Rectangle dst{cx, cy, wWorld, hWorld};
            const Vector2 origin{wWorld * 0.5f, hWorld * 0.5f};

            Color tint = WHITE;
            if (a.frozen) {
                tint = Color{156, 224, 255, 255}; // Frosty icy-blue cryogenic spacefarer tint!
            } else if (a.hurtFlash) {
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
