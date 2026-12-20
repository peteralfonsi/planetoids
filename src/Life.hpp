#pragma once

#include "Types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sim {

enum class SpeciesId : std::uint8_t {
    None          = 0,
    Grass         = 1,
    Tree          = 2,
    Kelp          = 3,
    Mushroom      = 4,
    Moss          = 5,
    Mold          = 6,
    Yeast         = 7,
    Methanogen    = 8,
    Thermophile   = 9,
    Serpentinizer = 10,
    Carbonate     = 11,
    CryoLichen    = 12,
    Burrower      = 13,
    DeepVine      = 14,
    CoreEater     = 15,
    Count
};

enum class RequirementKind : std::uint8_t {
    None = 0,
    TemperatureRange,  // Body temperature must stay within [minTemp, maxTemp]
    NearbyMaterial,    // At least 1 pixel of matA or matB within `radius` of any body pixel
    NearbyGround,      // At least 1 pixel of Soil, Sand, Clay, Slurry, or Rock within `radius`
    RootContact,       // Original root pixel (body[0]) must touch ground (matA or isTreeGround if matA=={})
    NotSubmerged,      // At least 1 body pixel must touch vacuum or gas (reserved for future land animals)
    NearbyAnyGas,      // At least 1 free gas pixel of any kind within `radius` of any body pixel
    MaxNearbyMaterial, // At most `maxCount` pixels of matA within `radius` (toxicity tolerance!)
    NotBuriedInNonSoil,// Must touch open/gas/liquid or Soil/Rot (dies/spores if buried in rock/sand)
};

enum class TempCheckMode : std::uint8_t {
    AllPixels   = 0,  // Every pixel must be inside [minTemp, maxTemp]
    BodyAverage = 1,  // Mean temperature across all body pixels must be inside [minTemp, maxTemp]
};

inline constexpr bool isTreeGround(Material m) {
    switch (m) {
        case Material::Soil:
        case Material::Rot:
        case Material::Sand:
        case Material::Clay:
        case Material::Slurry:
        case Material::Sandstone:
        case Material::Granite:
        case Material::Basalt:
        case Material::Olivine:
        case Material::Pumice:
        case Material::Quartz:
            return true;
        default:
            return false;
    }
}

inline constexpr bool isCoreMetal(Material m) {
    switch (m) {
        case Material::Iron:
        case Material::Gold:
        case Material::Lead:
        case Material::Iridium:
        case Material::Osmium:
        case Material::Mercury:
        case Material::MoltenIron:
        case Material::MoltenGold:
        case Material::MoltenLead:
        case Material::FrozenMercury:
            return true;
        default:
            return false;
    }
}

inline constexpr bool isPanspermiaMicrobe(SpeciesId sp) {
    switch (sp) {
        case SpeciesId::Yeast:
        case SpeciesId::Methanogen:
        case SpeciesId::Thermophile:
        case SpeciesId::Serpentinizer:
        case SpeciesId::Carbonate:
        case SpeciesId::CryoLichen:
        case SpeciesId::CoreEater:
            return true;
        default:
            return false;
    }
}

struct RequirementSpec {
    RequirementKind kind = RequirementKind::None;
    const char* label = "";
    float minTemp = -999.0f;
    float maxTemp = 999.0f;
    Material matA{};
    Material matB{};
    int radius = 2;
    int maxTicks = 300;
    TempCheckMode tempMode = TempCheckMode::BodyAverage;
    int maxCount = 0; // For MaxNearbyMaterial: maximum allowed count within `radius`
};

struct MetabolismSpec {
    bool enabled = false;
    const char* dietLabel = "None";
    Material foodA{};
    Material foodB{};
    int maxHungerTicks = 0;
    int feedBonusTicks = 0;
    bool excretes = false;
    Material excreteMat{};
    int excreteMinTicks = 0;
    int excreteMaxTicks = 0;
};

struct SpeciesColorRGB {
    std::uint8_t r, g, b;
};

struct SpeciesSpec {
    SpeciesId id = SpeciesId::None;
    const char* name = "";
    const char* description = "";
    SpeciesColorRGB lifeViewColor{90, 235, 115};
    Material primaryMaterial = Material::Leaf;
    Material secondaryMaterial{};
    Material seedMaterial{};
    std::array<RequirementSpec, 4> requirements{};
    std::uint8_t requirementCount = 0;
    MetabolismSpec metabolism{};
    bool dieOnBodyDisruption = true;
    bool hasSprite = false; // Reserved for future higher-res animal pixel-art sprites
    int lifespanMin = 0;    // 0 = immortal; otherwise dies of old age in [lifespanMin, lifespanMax] ticks
    int lifespanMax = 0;
    bool reproduces = false;
    int reproMinTicks = 0;
    int reproMaxTicks = 0;
    float puffPressure = 2.5f; // Pressure burst magnitude when dispersing a seed/spore
    float puffSpeed = 1.6f;    // Initial outward launch velocity of dispersed seed/spore
    bool isMobile = false;     // Reusable microbe/animal locomotion flag
    int moveRestMin = 40;
    int moveRestMax = 110;
    int moveBurstMin = 25;
    int moveBurstMax = 65;
};

inline constexpr SpeciesSpec speciesSpec(SpeciesId id) {
    switch (id) {
        case SpeciesId::Grass: {
            SpeciesSpec s{};
            s.id = SpeciesId::Grass;
            s.name = "Grass";
            s.description = "Grass: grows upward from soil in temperate atmospheres. (Shift-click to tune)";
            s.lifeViewColor = {92, 246, 114};
            s.primaryMaterial = Material::Leaf;
            s.seedMaterial = Material::GrassSeed;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-5..50 C)",
                -5.0f, 50.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyMaterial, "Atmo (O2/CO2)",
                -999.0f, 999.0f, Material::Oxygen, Material::CO2, 10, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in soil",
                -999.0f, 999.0f, Material::Soil, {}, 1, 30
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "None";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5000;
            s.lifespanMax = 9000;
            s.reproduces = true;
            s.reproMinTicks = 650;
            s.reproMaxTicks = 1200;
            s.puffPressure = 2.2f;
            s.puffSpeed = 1.6f;
            return s;
        }
        case SpeciesId::Tree: {
            SpeciesSpec s{};
            s.id = SpeciesId::Tree;
            s.name = "Tree";
            s.description = "Tree: hardy woody plant with diverse leafy crowns; survives on soil, sand, or rock. (Shift-click to tune)";
            s.lifeViewColor = {42, 196, 84};
            s.primaryMaterial = Material::Wood;
            s.secondaryMaterial = Material::Leaf;
            s.seedMaterial = Material::TreeSeed;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-30..50 C)",
                -30.0f, 50.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyMaterial, "Atmo (O2/CO2)",
                -999.0f, 999.0f, Material::Oxygen, Material::CO2, 12, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "None";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 10000;
            s.lifespanMax = 18000;
            s.reproduces = true;
            s.reproMinTicks = 900;
            s.reproMaxTicks = 1600;
            s.puffPressure = 2.8f;
            s.puffSpeed = 1.9f;
            return s;
        }
        case SpeciesId::Kelp: {
            SpeciesSpec s{};
            s.id = SpeciesId::Kelp;
            s.name = "Kelp";
            s.description = "Kelp: tall aquatic plant that roots on soil or rock and sways in water.";
            s.lifeViewColor = {174, 240, 68};
            s.primaryMaterial = Material::Leaf;
            s.seedMaterial = Material::KelpSeed;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-5..45 C)",
                -5.0f, 45.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyMaterial, "Submerged (Water)",
                -999.0f, 999.0f, Material::Water, Material::Brine, 2, 90
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "None";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 7000;
            s.lifespanMax = 12000;
            s.reproduces = true;
            s.reproMinTicks = 750;
            s.reproMaxTicks = 1350;
            s.puffPressure = 2.0f;
            s.puffSpeed = 1.4f;
            return s;
        }
        case SpeciesId::Mushroom: {
            SpeciesSpec s{};
            s.id = SpeciesId::Mushroom;
            s.name = "Mushroom";
            s.description = "Mushroom: hardy fungus ranging from tiny buttons to giant toadstools.";
            s.lifeViewColor = {232, 142, 245};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::Spore;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-30..50 C)",
                -30.0f, 50.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyMaterial, "Atmo (O2/CO2)",
                -999.0f, 999.0f, Material::Oxygen, Material::CO2, 12, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "None";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 4500;
            s.lifespanMax = 8000;
            s.reproduces = true;
            s.reproMinTicks = 600;
            s.reproMaxTicks = 1100;
            s.puffPressure = 4.2f;
            s.puffSpeed = 2.3f;
            return s;
        }
        case SpeciesId::Moss: {
            SpeciesSpec s{};
            s.id = SpeciesId::Moss;
            s.name = "Moss";
            s.description = "Moss: shallow carpet that replaces the top layer of soil or rock with leaf. (Shift-click to tune)";
            s.lifeViewColor = {54, 178, 92};
            s.primaryMaterial = Material::Leaf;
            s.seedMaterial = Material::MossSeed;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-15..45 C)",
                -15.0f, 45.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyMaterial, "Atmo (O2/CO2)",
                -999.0f, 999.0f, Material::Oxygen, Material::CO2, 10, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "None";
            s.dieOnBodyDisruption = false;
            s.lifespanMin = 7000;
            s.lifespanMax = 13000;
            s.reproduces = true;
            s.reproMinTicks = 600;
            s.reproMaxTicks = 1100;
            s.puffPressure = 2.8f;
            s.puffSpeed = 2.2f;
            return s;
        }
        case SpeciesId::Mold: {
            SpeciesSpec s{};
            s.id = SpeciesId::Mold;
            s.name = "Mold";
            s.description = "Mold: hardy, colorful colonies that impregnate surface rock and soil.";
            s.lifeViewColor = {196, 224, 92};
            s.primaryMaterial = Material::Soil; // Fallback if spawned in air; normally keeps host rock/soil material!
            s.seedMaterial = Material::MoldSpore;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-50..80 C)",
                -50.0f, 80.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyAnyGas, "Any atmosphere",
                -999.0f, 999.0f, {}, {}, 12, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "None";
            s.dieOnBodyDisruption = false;
            s.lifespanMin = 8000;
            s.lifespanMax = 14000;
            s.reproduces = true;
            s.reproMinTicks = 550;
            s.reproMaxTicks = 1000;
            s.puffPressure = 4.6f;
            s.puffSpeed = 2.8f;
            return s;
        }
        case SpeciesId::Yeast: {
            SpeciesSpec s{};
            s.id = SpeciesId::Yeast;
            s.name = "Yeast";
            s.description = "Yeast: mobile single-cell microbe; respires soil+O2 into CO2, or ferments anaerobically into CO2+ethanol.";
            s.lifeViewColor = {246, 214, 108};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::YeastSpore;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (0..48 C)",
                0.0f, 48.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::MaxNearbyMaterial, "Low Ethanol",
                -999.0f, 999.0f, Material::Ethanol, {}, 5, 600, TempCheckMode::BodyAverage, 6
            };
            s.requirements[2] = {
                RequirementKind::NotBuriedInNonSoil, "Not buried",
                -999.0f, 999.0f, {}, {}, 1, 90
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Soil+O2/Ferment";
            s.metabolism.foodA = Material::Soil;
            s.metabolism.foodB = Material::Oxygen;
            s.metabolism.maxHungerTicks = 1600;
            s.metabolism.feedBonusTicks = 480;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::CO2;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500;
            s.lifespanMax = 10000;
            s.reproduces = true;
            s.reproMinTicks = 550;
            s.reproMaxTicks = 1050;
            s.puffPressure = 2.2f;
            s.puffSpeed = 1.6f;
            s.isMobile = true;
            s.moveRestMin = 40;
            s.moveRestMax = 110;
            s.moveBurstMin = 24;
            s.moveBurstMax = 64;
            return s;
        }
        case SpeciesId::Methanogen: {
            SpeciesSpec s{};
            s.id = SpeciesId::Methanogen;
            s.name = "Methanogen";
            s.description = "Methanogen: cold-hardy warming microbe; converts CO2 + H2 into methane, water, and heat.";
            s.lifeViewColor = {245, 162, 66};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::MethanSpore;
            s.requirementCount = 2;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-80..55 C)",
                -80.0f, 55.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NotBuriedInNonSoil, "Not buried",
                -999.0f, 999.0f, {}, {}, 1, 90
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "CO2+H2->CH4+Heat";
            s.metabolism.foodA = Material::CO2;
            s.metabolism.foodB = Material::Hydrogen;
            s.metabolism.maxHungerTicks = 1800;
            s.metabolism.feedBonusTicks = 500;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Methane;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 6000; s.lifespanMax = 11000;
            s.reproduces = true; s.reproMinTicks = 600; s.reproMaxTicks = 1150;
            s.puffPressure = 2.4f; s.puffSpeed = 1.7f;
            s.isMobile = true;
            s.moveRestMin = 40; s.moveRestMax = 110; s.moveBurstMin = 24; s.moveBurstMax = 60;
            return s;
        }
        case SpeciesId::Thermophile: {
            SpeciesSpec s{};
            s.id = SpeciesId::Thermophile;
            s.name = "Thermophile";
            s.description = "Thermophile: volcanic sulfur-breather; eats sulfur + O2/H2 to emit sulfuric acid, steam, and heat.";
            s.lifeViewColor = {255, 108, 52};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::ThermoSpore;
            s.requirementCount = 2;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (20..240 C)",
                20.0f, 240.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NotBuriedInNonSoil, "Not buried",
                -999.0f, 999.0f, {}, {}, 1, 90
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Sulfur->Acid+Steam";
            s.metabolism.foodA = Material::Sulfur;
            s.metabolism.foodB = Material::Oxygen;
            s.metabolism.maxHungerTicks = 1800;
            s.metabolism.feedBonusTicks = 500;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::SulfuricAcid;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 6500; s.lifespanMax = 12000;
            s.reproduces = true; s.reproMinTicks = 650; s.reproMaxTicks = 1200;
            s.puffPressure = 2.6f; s.puffSpeed = 1.8f;
            s.isMobile = true;
            s.moveRestMin = 35; s.moveRestMax = 95; s.moveBurstMin = 24; s.moveBurstMax = 60;
            return s;
        }
        case SpeciesId::Serpentinizer: {
            SpeciesSpec s{};
            s.id = SpeciesId::Serpentinizer;
            s.name = "Serpentinizer";
            s.description = "Serpentinizer: rock-weathering microbe; reacts basalt/olivine + water into clay/sandstone, H2, and heat.";
            s.lifeViewColor = {126, 224, 152};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::SerpSpore;
            s.requirementCount = 2;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (0..150 C)",
                0.0f, 150.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NotBuriedInNonSoil, "Not buried",
                -999.0f, 999.0f, {}, {}, 1, 90
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Rock+H2O->Clay+H2";
            s.metabolism.foodA = Material::Olivine;
            s.metabolism.foodB = Material::Water;
            s.metabolism.maxHungerTicks = 2000;
            s.metabolism.feedBonusTicks = 520;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Hydrogen;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 7000; s.lifespanMax = 13000;
            s.reproduces = true; s.reproMinTicks = 700; s.reproMaxTicks = 1300;
            s.puffPressure = 2.2f; s.puffSpeed = 1.6f;
            s.isMobile = true;
            s.moveRestMin = 45; s.moveRestMax = 120; s.moveBurstMin = 20; s.moveBurstMax = 55;
            return s;
        }
        case SpeciesId::Carbonate: {
            SpeciesSpec s{};
            s.id = SpeciesId::Carbonate;
            s.name = "Carbonate-Sinker";
            s.description = "Carbonate-Sinker: cooling microbe; scrubs CO2 into basalt/olivine to form sandstone while cooling.";
            s.lifeViewColor = {216, 228, 242};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::CarbSpore;
            s.requirementCount = 2;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (5..190 C)",
                5.0f, 190.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NotBuriedInNonSoil, "Not buried",
                -999.0f, 999.0f, {}, {}, 1, 90
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "CO2+Rock->Cool";
            s.metabolism.foodA = Material::CO2;
            s.metabolism.foodB = Material::Basalt;
            s.metabolism.maxHungerTicks = 2000;
            s.metabolism.feedBonusTicks = 520;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Sandstone;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 7000; s.lifespanMax = 13000;
            s.reproduces = true; s.reproMinTicks = 700; s.reproMaxTicks = 1300;
            s.puffPressure = 2.4f; s.puffSpeed = 1.7f;
            s.isMobile = true;
            s.moveRestMin = 45; s.moveRestMax = 120; s.moveBurstMin = 20; s.moveBurstMax = 55;
            return s;
        }
        case SpeciesId::CryoLichen: {
            SpeciesSpec s{};
            s.id = SpeciesId::CryoLichen;
            s.name = "Cryo-Lichen";
            s.description = "Cryo-Lichen: frost-weeping microbe; chills warm rocky worlds using N2/NH3 and excretes ice.";
            s.lifeViewColor = {104, 218, 255};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::CryoSpore;
            s.requirementCount = 2;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-150..130 C)",
                -150.0f, 130.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NotBuriedInNonSoil, "Not buried",
                -999.0f, 999.0f, {}, {}, 1, 90
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "N2/NH3->Ice+Cool";
            s.metabolism.foodA = Material::Nitrogen;
            s.metabolism.foodB = Material::Ammonia;
            s.metabolism.maxHungerTicks = 1900;
            s.metabolism.feedBonusTicks = 500;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Ice;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 6500; s.lifespanMax = 12000;
            s.reproduces = true; s.reproMinTicks = 650; s.reproMaxTicks = 1200;
            s.puffPressure = 2.4f; s.puffSpeed = 1.7f;
            s.isMobile = true;
            s.moveRestMin = 45; s.moveRestMax = 115; s.moveBurstMin = 22; s.moveBurstMax = 58;
            return s;
        }
        case SpeciesId::Burrower: {
            SpeciesSpec s{};
            s.id = SpeciesId::Burrower;
            s.name = "Burrower";
            s.description = "Burrower: tunneling lithoworm (2-6 px) that carves caves through rock and excretes fertile soil.";
            s.lifeViewColor = {246, 132, 148};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::BurrowerEgg;
            s.requirementCount = 2;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-30..75 C)",
                -30.0f, 75.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyGround, "In ground",
                -999.0f, 999.0f, {}, {}, 3, 180
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Rock/Sand->Soil";
            s.metabolism.foodA = Material::Sandstone;
            s.metabolism.maxHungerTicks = 2200;
            s.metabolism.feedBonusTicks = 320;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Soil;
            s.dieOnBodyDisruption = false;
            s.lifespanMin = 8000; s.lifespanMax = 15000;
            s.reproduces = true; s.reproMinTicks = 900; s.reproMaxTicks = 1600;
            s.puffPressure = 1.6f; s.puffSpeed = 1.1f;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::DeepVine: {
            SpeciesSpec s{};
            s.id = SpeciesId::DeepVine;
            s.name = "Deep-Root Vine";
            s.description = "Deep-Root Vine: tunnels a deep taproot toward heat and pipes warmth up to its surface leaves.";
            s.lifeViewColor = {72, 232, 162};
            s.primaryMaterial = Material::Wood;
            s.secondaryMaterial = Material::Leaf;
            s.seedMaterial = Material::VineSeed;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-75..95 C)",
                -75.0f, 95.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyAnyGas, "Any atmosphere",
                -999.0f, 999.0f, {}, {}, 14, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "Geothermal";
            s.dieOnBodyDisruption = false;
            s.lifespanMin = 9500; s.lifespanMax = 17000;
            s.reproduces = true; s.reproMinTicks = 850; s.reproMaxTicks = 1550;
            s.puffPressure = 2.6f; s.puffSpeed = 1.8f;
            return s;
        }
        case SpeciesId::CoreEater: {
            SpeciesSpec s{};
            s.id = SpeciesId::CoreEater;
            s.name = "Core-Eater";
            s.description = "Core-Eater: extreme microbe that burrows down to heavy metal cores and digests them into rock + heat.";
            s.lifeViewColor = {255, 86, 178};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::CoreSpore;
            s.requirementCount = 1;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-40..420 C)",
                -40.0f, 420.0f, {}, {}, 0, 150, TempCheckMode::BodyAverage
            };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Metal->Rock+Heat";
            s.metabolism.foodA = Material::Iron;
            s.metabolism.foodB = Material::Gold;
            s.metabolism.maxHungerTicks = 2600;
            s.metabolism.feedBonusTicks = 600;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Sandstone;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 9000; s.lifespanMax = 16000;
            s.reproduces = true; s.reproMinTicks = 900; s.reproMaxTicks = 1600;
            s.puffPressure = 3.0f; s.puffSpeed = 1.8f;
            s.isMobile = true;
            return s;
        }
        default:
            return SpeciesSpec{};
    }
}

struct OrganismInspectInfo {
    std::uint32_t id = 0;
    SpeciesId species = SpeciesId::None;
    int bodyCount = 0;
    int maxHeight = 0;
    int age = 0;
    int maxAge = 0;
    int growTimer = 0;
    int reproTimer = 0;
    bool mature = false;
    std::array<int, 4> reqTimers{};
    std::array<bool, 4> reqMet{};
    int hungerTimer = 0;
    int maxHungerTicks = 0;
    int excreteTimer = 0;
    bool photosynth = false;
};

} // namespace sim
