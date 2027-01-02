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
    BlackDaisy    = 16,
    WhiteDaisy    = 17,
    RedFlower     = 18,
    OrangeFlower  = 19,
    YellowFlower  = 20,
    GreenFlower   = 21,
    BlueFlower    = 22,
    PurpleFlower  = 23,
    PitcherPod    = 24,
    Balloon       = 25,
    Plastivore    = 26,
    Critter       = 27,
    Hog           = 28,
    Bear          = 29,
    Bee           = 30,
    Fleshflower   = 31,
    Fish          = 32,
    Walrus        = 33,
    Bird          = 34,
    FlareCoral    = 35,
    SolarMoth     = 36,
    Scarab        = 37,
    Astrophage    = 38,
    Count
};

inline constexpr bool isAnimalSpecies(SpeciesId sp) {
    return (sp >= SpeciesId::Critter && sp <= SpeciesId::Bee) ||
           sp == SpeciesId::Fish || sp == SpeciesId::Walrus || sp == SpeciesId::Bird ||
           sp == SpeciesId::SolarMoth || sp == SpeciesId::Scarab || sp == SpeciesId::Astrophage;
}

inline constexpr bool isRainbowFlower(SpeciesId sp) {
    return sp >= SpeciesId::RedFlower && sp <= SpeciesId::PurpleFlower;
}

inline constexpr int rainbowFlowerColorIndex(SpeciesId sp) {
    return isRainbowFlower(sp) ? (static_cast<int>(sp) - static_cast<int>(SpeciesId::RedFlower)) : 0;
}

enum class RequirementKind : std::uint8_t {
    None = 0,
    TemperatureRange,  // Body temperature must stay within [minTemp, maxTemp]
    NearbyMaterial,    // At least 1 pixel of matA or matB within `radius` of any body pixel
    NearbyGround,      // At least 1 pixel of Soil, Sand, Clay, Slurry, or Rock within `radius`
    RootContact,       // Original root pixel (body[0]) must touch ground (matA or isTreeGround if matA=={})
    NotSubmerged,      // At least 1 body pixel must touch vacuum or gas (reserved for future land animals)
    NearbyAnyGas,      // At least 1 free gas pixel of any kind within `radius` of any body pixel
    NearbyNonH2Gas,    // At least 1 free gas pixel other than Hydrogen within `radius` (Balloons!)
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
        case Material::Rust:
        case Material::Limestone:
            return true;
        default:
            return false;
    }
}

inline constexpr bool isGrassRootGround(Material m) {
    return m == Material::Soil || m == Material::Rot ||
           m == Material::Clay || m == Material::Sandstone;
}

inline constexpr bool isBalloonOrganic(Material m) {
    return m == Material::Soil || m == Material::Rot ||
           m == Material::Methane || m == Material::Ethanol ||
           m == Material::Oil;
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
    bool usesLight = false;        // Displays Light/IR bank in hoverover UI & tracks photon energy
    bool absorbsPhotons = false;   // Credited on absorbed photons in creditOrganismPhoton()
    bool reflectsPhotons = false;  // Credited on reflected photons (WhiteDaisy)
    bool isEmbeddedGround = false; // Rooted via any body pixel touching ground (Moss, Mold, DeepVine)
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
                -5.0f, 50.0f, {}, {}, 0, 150, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyMaterial, "Atmo (O2/CO2)",
                -999.0f, 999.0f, Material::Oxygen, Material::CO2, 10, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in soil/clay",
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
                RequirementKind::TemperatureRange, "Temp (-32..54 C)",
                -32.0f, 54.0f, {}, {}, 0, 180, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyMaterial, "Atmo (O2/CO2)",
                -999.0f, 999.0f, Material::Oxygen, Material::CO2, 12, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 180
            };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "None";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 12000;
            s.lifespanMax = 22000;
            s.reproduces = true;
            s.reproMinTicks = 600;
            s.reproMaxTicks = 1100;
            s.puffPressure = 2.8f;
            s.puffSpeed = 1.9f;
            return s;
        }
        case SpeciesId::Kelp: {
            SpeciesSpec s{};
            s.id = SpeciesId::Kelp;
            s.name = "Kelp";
            s.description = "Kelp: tall aquatic frond with lateral blades that releases rising O2 bubbles and desalinates Brine / filters Slurry.";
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
            s.description = "Mushroom: decomposer fungus that breaks down Wood/Rot into Soil+CO2 (or slowly feeds on Soil+CO2).";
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
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 2800;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Wood/Rot (or Soil+CO2)";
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
            s.isEmbeddedGround = true;
            s.name = "Moss";
            s.description = "Moss: varied subsurface root-curtain that sponges tiny amounts of Water/Steam to weather rock into fertile Soil. (Shift-click to tune)";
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
            s.isEmbeddedGround = true;
            s.name = "Mold";
            s.description = "Mold: hardy decomposer colonies that digest Wood/Rot (or impregnate soil into fungus) and weep rare Water.";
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
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 3600;
            s.metabolism.feedBonusTicks = 950;
            s.metabolism.dietLabel = "Wood/Rot (or Soil) -> H2O";
            s.dieOnBodyDisruption = false;
            s.lifespanMin = 8000;
            s.lifespanMax = 14000;
            s.reproduces = true;
            s.reproMinTicks = 1100;
            s.reproMaxTicks = 1900;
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
            s.metabolism.maxHungerTicks = 3600;
            s.metabolism.feedBonusTicks = 480;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Soil;
            s.dieOnBodyDisruption = false;
            s.lifespanMin = 8000; s.lifespanMax = 15000;
            s.reproduces = true; s.reproMinTicks = 7000; s.reproMaxTicks = 12000;
            s.puffPressure = 1.6f; s.puffSpeed = 1.1f;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::DeepVine: {
            SpeciesSpec s{};
            s.id = SpeciesId::DeepVine;
            s.isEmbeddedGround = true;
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
            s.metabolism.dietLabel = "Metal->Rust/Rock+Heat";
            s.metabolism.foodA = Material::Iron;
            s.metabolism.foodB = Material::Gold;
            s.metabolism.maxHungerTicks = 4400;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Rust;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 9000; s.lifespanMax = 16000;
            s.reproduces = true; s.reproMinTicks = 6500; s.reproMaxTicks = 11500;
            s.puffPressure = 3.0f; s.puffSpeed = 1.8f;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::BlackDaisy: {
            SpeciesSpec s{};
            s.id = SpeciesId::BlackDaisy;
            s.usesLight = true; s.absorbsPhotons = true;
            s.name = "Black Daisy";
            s.description = "Black Daisy: dark-petaled flower that absorbs starlight and conducts heat into the ground.";
            s.lifeViewColor = {104, 96, 134};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::BlackPetal;
            s.seedMaterial = Material::BlackDaisySeed;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-30..80 C)",
                -30.0f, 80.0f, {}, {}, 0, 450, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyAnyGas, "Any atmosphere",
                -999.0f, 999.0f, {}, {}, 12, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 3600;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Light/IR (Low Albedo)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 420; s.reproMaxTicks = 820;
            s.puffPressure = 3.8f; s.puffSpeed = 2.5f;
            return s;
        }
        case SpeciesId::WhiteDaisy: {
            SpeciesSpec s{};
            s.id = SpeciesId::WhiteDaisy;
            s.usesLight = true; s.absorbsPhotons = true; s.reflectsPhotons = true;
            s.name = "White Daisy";
            s.description = "White Daisy: bright-petaled flower that reflects incoming radiation to keep its planet cool.";
            s.lifeViewColor = {248, 250, 224};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::WhitePetal;
            s.seedMaterial = Material::WhiteDaisySeed;
            s.requirementCount = 3;
            s.requirements[0] = {
                RequirementKind::TemperatureRange, "Temp (-30..80 C)",
                -30.0f, 80.0f, {}, {}, 0, 450, TempCheckMode::BodyAverage
            };
            s.requirements[1] = {
                RequirementKind::NearbyAnyGas, "Any atmosphere",
                -999.0f, 999.0f, {}, {}, 12, 300
            };
            s.requirements[2] = {
                RequirementKind::RootContact, "Rooted in ground",
                -999.0f, 999.0f, {}, {}, 1, 30
            };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 3600;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Light/IR (High Albedo)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 420; s.reproMaxTicks = 820;
            s.puffPressure = 3.8f; s.puffSpeed = 2.5f;
            return s;
        }
        case SpeciesId::RedFlower: {
            SpeciesSpec s{};
            s.id = SpeciesId::RedFlower;
            s.usesLight = true; s.absorbsPhotons = true;
            s.name = "Red Flower";
            s.description = "Red Flower: reduces Rust (boosted by IR/light) into Iron + Oxygen and occasionally fruits Thermite.";
            s.lifeViewColor = {236, 62, 68};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::RedFlowerSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-20..65 C)", -20.0f, 65.0f, {}, {}, 0, 360, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyAnyGas, "Any atmosphere", -999.0f, 999.0f, {}, {}, 12, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in ground", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 2400;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Rust (+IR) -> Fe+O2 (+Thermite)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 480; s.reproMaxTicks = 900;
            s.puffPressure = 3.6f; s.puffSpeed = 2.4f;
            return s;
        }
        case SpeciesId::OrangeFlower: {
            SpeciesSpec s{};
            s.id = SpeciesId::OrangeFlower;
            s.name = "Orange Flower";
            s.description = "Orange Flower: hydrocarbon-oxidizing bloom consuming Methane or Oil + O2 into CO2 + Water, occasionally weeping amber Glue.";
            s.lifeViewColor = {244, 146, 48};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::OrangeFlowerSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-15..55 C)", -15.0f, 55.0f, {}, {}, 0, 360, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyAnyGas, "Any atmosphere", -999.0f, 999.0f, {}, {}, 12, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in ground", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 2400;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "CH4/Oil+O2 -> CO2+H2O (+Glue)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 480; s.reproMaxTicks = 900;
            s.puffPressure = 3.6f; s.puffSpeed = 2.4f;
            return s;
        }
        case SpeciesId::YellowFlower: {
            SpeciesSpec s{};
            s.id = SpeciesId::YellowFlower;
            s.usesLight = true; s.absorbsPhotons = true;
            s.name = "Yellow Flower";
            s.description = "Yellow Flower: volcanic bloom feeding on Sulfuric Acid (boosted by IR/light) to produce Sulfur, Oxygen, and buoyant Phosphor, with rare Gold flecks.";
            s.lifeViewColor = {246, 220, 56};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::YellowFlowerSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (10..120 C)", 10.0f, 120.0f, {}, {}, 0, 360, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyAnyGas, "Any atmosphere", -999.0f, 999.0f, {}, {}, 12, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in ground", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 2400;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Acid (+IR) -> S+O2+Phos (+Au)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 480; s.reproMaxTicks = 900;
            s.puffPressure = 3.6f; s.puffSpeed = 2.4f;
            return s;
        }
        case SpeciesId::GreenFlower: {
            SpeciesSpec s{};
            s.id = SpeciesId::GreenFlower;
            s.usesLight = true; s.absorbsPhotons = true;
            s.name = "Green Flower";
            s.description = "Green Flower: crystalline emerald bloom that detoxifies Chlorine/Acid into O2/Water + Salt snow, or solar-desalinates Brine using absorbed light, with rare Soap.";
            s.lifeViewColor = {58, 224, 114};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::GreenFlowerSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-20..65 C)", -20.0f, 65.0f, {}, {}, 0, 360, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyAnyGas, "Any atmosphere", -999.0f, 999.0f, {}, {}, 12, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in ground", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 2400;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Cl2/Acid (or Brine+Light)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 480; s.reproMaxTicks = 900;
            s.puffPressure = 3.6f; s.puffSpeed = 2.4f;
            return s;
        }
        case SpeciesId::BlueFlower: {
            SpeciesSpec s{};
            s.id = SpeciesId::BlueFlower;
            s.name = "Blue Flower";
            s.description = "Blue Flower: drinks Ethanol to exhale Oxygen + Water (symbiotic with Yeast), with rare Gallium.";
            s.lifeViewColor = {74, 158, 248};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::BlueFlowerSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-20..50 C)", -20.0f, 50.0f, {}, {}, 0, 360, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyAnyGas, "Any atmosphere", -999.0f, 999.0f, {}, {}, 12, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in ground", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 2400;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Ethanol -> O2+H2O (+Ga)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 480; s.reproMaxTicks = 900;
            s.puffPressure = 3.6f; s.puffSpeed = 2.4f;
            return s;
        }
        case SpeciesId::PurpleFlower: {
            SpeciesSpec s{};
            s.id = SpeciesId::PurpleFlower;
            s.usesLight = true; s.absorbsPhotons = true;
            s.name = "Purple Flower";
            s.description = "Purple Flower: cryo-world bloom consuming Ammonia (any phase, boosted by IR/light) into N2 + H2 with endothermic cooling, and rare Anar.";
            s.lifeViewColor = {188, 92, 246};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::PurpleFlowerSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-110..25 C)", -110.0f, 25.0f, {}, {}, 0, 360, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyAnyGas, "Any atmosphere", -999.0f, 999.0f, {}, {}, 12, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in ground", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 2400;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "NH3 (+IR) -> N2+H2+Cool (+Anar)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 480; s.reproMaxTicks = 900;
            s.puffPressure = 3.8f; s.puffSpeed = 2.6f;
            return s;
        }
        case SpeciesId::PitcherPod: {
            SpeciesSpec s{};
            s.id = SpeciesId::PitcherPod;
            s.usesLight = true; s.absorbsPhotons = true;
            s.name = "Pitcher Pod";
            s.description = "Pitcher Pod: bulbous launcher plant that violently fires soap bubbles packed with its seeds (and ~2/3 nearby hitchhikers) into space.";
            s.lifeViewColor = {244, 82, 184};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::PodSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-15..60 C)", -15.0f, 60.0f, {}, {}, 0, 360, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyAnyGas, "Any atmosphere", -999.0f, 999.0f, {}, {}, 12, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in ground", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.maxHungerTicks = 3600;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.dietLabel = "Light/IR (+H2O Cannon)";
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 6500; s.lifespanMax = 11000;
            s.reproduces = true; s.reproMinTicks = 700; s.reproMaxTicks = 1250;
            s.puffPressure = 8.5f; s.puffSpeed = 2.8f;
            return s;
        }
        case SpeciesId::Balloon: {
            SpeciesSpec s{};
            s.id = SpeciesId::Balloon;
            s.name = "Balloon";
            s.description = "Balloon: tethered buoyant plastic organism that fills with helium and hitchhiker seeds; snaps free to sail between worlds with BTD-style multi-layer lives (Yellow > Green > Blue > Red).";
            s.lifeViewColor = {252, 112, 168};
            s.primaryMaterial = Material::Plastic;
            s.secondaryMaterial = Material::Plastic;
            s.seedMaterial = Material::BalloonSpore;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-40..110 C)", -40.0f, 110.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyNonH2Gas, "Non-H2 atmosphere", -999.0f, 999.0f, {}, {}, 14, 420 };
            s.metabolism.enabled = false;
            s.metabolism.dietLabel = "Organics -> He & Cargo";
            s.dieOnBodyDisruption = false; // Handled via BTD multi-layer pop!
            s.lifespanMin = 6000; s.lifespanMax = 10000; // Tethered lifespan -> snaps free for flight, then pops!
            s.reproduces = false; // Emits spores ONLY on final Red pop!
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Plastivore: {
            SpeciesSpec s{};
            s.id = SpeciesId::Plastivore;
            s.usesLight = true; s.absorbsPhotons = true;
            s.name = "Plastivore";
            s.description = "Plastivore: phototrophic plastic/soap-eating microbe; uses absorbed photon energy (IR+) to break down Plastic or Soap into Soil + O2/CO2/Methane.";
            s.lifeViewColor = {92, 244, 212};
            s.primaryMaterial = Material::Fungus;
            s.seedMaterial = Material::PlastSpore;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-30..75 C)", -30.0f, 75.0f, {}, {}, 0, 180, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NotBuriedInNonSoil, "Not buried", -999.0f, 999.0f, {}, {}, 1, 120 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Plast/Soap+Light";
            s.metabolism.foodA = Material::Plastic;
            s.metabolism.foodB = Material::Soap;
            s.metabolism.maxHungerTicks = 2200;
            s.metabolism.feedBonusTicks = 620;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::Soil;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 600; s.reproMaxTicks = 1100;
            s.puffPressure = 1.6f; s.puffSpeed = 1.3f;
            s.isMobile = true;
            s.moveRestMin = 36; s.moveRestMax = 96;
            s.moveBurstMin = 24; s.moveBurstMax = 58;
            return s;
        }
        case SpeciesId::Critter: {
            SpeciesSpec s{};
            s.id = SpeciesId::Critter;
            s.name = "Critter";
            s.description = "Critter: cute herbivorous mammal (2x3 baby, 3x4 adult) that grazes Leaf/Fungus, breathes O2 -> CO2, and flees predators. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {246, 178, 108};
            s.primaryMaterial = Material::Meat;
            s.secondaryMaterial = Material::Bone;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-15..55 C)", -15.0f, 55.0f, {}, {}, 0, 180, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Atmo (O2)", -999.0f, 999.0f, Material::Oxygen, {}, 12, 300 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Leaf/Fungus (O2->CO2)";
            s.metabolism.foodA = Material::Leaf;
            s.metabolism.foodB = Material::Fungus;
            s.metabolism.maxHungerTicks = 3600;
            s.metabolism.feedBonusTicks = 950;
            s.dieOnBodyDisruption = true;
            s.hasSprite = true;
            s.lifespanMin = 10000; s.lifespanMax = 16000;
            s.reproduces = true; s.reproMinTicks = 1500; s.reproMaxTicks = 2500;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Hog: {
            SpeciesSpec s{};
            s.id = SpeciesId::Hog;
            s.name = "Hog";
            s.description = "Hog: sturdy omnivore (3x4 baby, 4x5 adult) that eats Leaf, Fungus, Meat, and Bone, and defends its herd against predators. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {216, 128, 124};
            s.primaryMaterial = Material::Meat;
            s.secondaryMaterial = Material::Bone;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-20..55 C)", -20.0f, 55.0f, {}, {}, 0, 180, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Atmo (O2)", -999.0f, 999.0f, Material::Oxygen, {}, 12, 300 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Omnivore (O2->CO2)";
            s.metabolism.foodA = Material::Leaf;
            s.metabolism.foodB = Material::Meat;
            s.metabolism.maxHungerTicks = 2800;
            s.metabolism.feedBonusTicks = 780;
            s.dieOnBodyDisruption = true;
            s.hasSprite = true;
            s.lifespanMin = 11000; s.lifespanMax = 18000;
            s.reproduces = true; s.reproMinTicks = 1700; s.reproMaxTicks = 2800;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Bear: {
            SpeciesSpec s{};
            s.id = SpeciesId::Bear;
            s.name = "Bear";
            s.description = "Bear: powerful predatory carnivore (4x5 baby, 5x6 adult) that hunts smaller animals and feeds on fallen Meat and Bone. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {174, 112, 68};
            s.primaryMaterial = Material::Meat;
            s.secondaryMaterial = Material::Bone;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-30..50 C)", -30.0f, 50.0f, {}, {}, 0, 200, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Atmo (O2)", -999.0f, 999.0f, Material::Oxygen, {}, 12, 300 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Meat/Bone Hunter (O2->CO2)";
            s.metabolism.foodA = Material::Meat;
            s.metabolism.foodB = Material::Bone;
            s.metabolism.maxHungerTicks = 5400;
            s.metabolism.feedBonusTicks = 1050;
            s.dieOnBodyDisruption = true;
            s.hasSprite = true;
            s.lifespanMin = 13000; s.lifespanMax = 21000;
            s.reproduces = true; s.reproMinTicks = 2800; s.reproMaxTicks = 4200;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Bee: {
            SpeciesSpec s{};
            s.id = SpeciesId::Bee;
            s.name = "Bee";
            s.description = "Bee: tiny 1x1 flying pollinator that nuzzles plants, occasionally carries and drops their seeds elsewhere, and breathes O2 -> CO2. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {252, 224, 62};
            s.primaryMaterial = Material::Rot;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-5..52 C)", -5.0f, 52.0f, {}, {}, 0, 140, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Atmo (O2)", -999.0f, 999.0f, Material::Oxygen, {}, 12, 240 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Pollinator (O2->CO2)";
            s.metabolism.foodA = Material::Leaf;
            s.metabolism.foodB = Material::FlowerPetal;
            s.metabolism.maxHungerTicks = 2600;
            s.metabolism.feedBonusTicks = 780;
            s.dieOnBodyDisruption = true;
            s.hasSprite = true;
            s.lifespanMin = 5500; s.lifespanMax = 9500;
            s.reproduces = true; s.reproMinTicks = 1200; s.reproMaxTicks = 2000;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Fleshflower: {
            SpeciesSpec s{};
            s.id = SpeciesId::Fleshflower;
            s.name = "Fleshflower";
            s.description = "Fleshflower: drooping inverted-bloom carnivore; breathes O2 -> CO2 and draws trace metals/rust (r=16) to sporadically drop Meat onto the ground. Dies into Meat & Leaf.";
            s.lifeViewColor = {216, 72, 92};
            s.primaryMaterial = Material::Leaf;
            s.secondaryMaterial = Material::FlowerPetal;
            s.seedMaterial = Material::FleshSeed;
            s.requirementCount = 3;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-10..52 C)", -10.0f, 52.0f, {}, {}, 0, 90, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Atmo (O2)", -999.0f, 999.0f, Material::Oxygen, {}, 10, 300 };
            s.requirements[2] = { RequirementKind::RootContact, "Rooted in soil/rock", -999.0f, 999.0f, {}, {}, 1, 30 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "O2->CO2; Metal/Rust->Meat";
            s.metabolism.foodA = Material::Oxygen;
            s.metabolism.foodB = Material::Rust;
            s.metabolism.maxHungerTicks = 3200;
            s.metabolism.feedBonusTicks = 900;
            s.metabolism.excretes = true;
            s.metabolism.excreteMat = Material::CO2;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 9500; s.lifespanMax = 16500;
            s.reproduces = true; s.reproMinTicks = 1200; s.reproMaxTicks = 2100;
            s.puffPressure = 2.4f; s.puffSpeed = 1.8f;
            return s;
        }
        case SpeciesId::Fish: {
            SpeciesSpec s{};
            s.id = SpeciesId::Fish;
            s.name = "Fish";
            s.description = "Fish: colorful aquatic swimmer (varying colors & sizes) that lives in Water/Brine, grazes Kelp, and flees Walruses. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {72, 198, 252};
            s.primaryMaterial = Material::Meat;
            s.secondaryMaterial = Material::Bone;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-4..45 C)", -4.0f, 45.0f, {}, {}, 0, 160, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Submerged (Water/Brine)", -999.0f, 999.0f, Material::Water, Material::Brine, 2, 180 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Kelp Grazer (Aquatic)";
            s.metabolism.foodA = Material::Leaf;
            s.metabolism.maxHungerTicks = 3200;
            s.metabolism.feedBonusTicks = 900;
            s.dieOnBodyDisruption = true;
            s.hasSprite = true;
            s.lifespanMin = 9000; s.lifespanMax = 15000;
            s.reproduces = true; s.reproMinTicks = 1300; s.reproMaxTicks = 2300;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Walrus: {
            SpeciesSpec s{};
            s.id = SpeciesId::Walrus;
            s.name = "Walrus";
            s.description = "Walrus: amphibious tusked swimmer (3x4 baby, 4x6 adult) that lounges near water, dives downward to hunt Fish, and eats Meat. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {166, 134, 118};
            s.primaryMaterial = Material::Meat;
            s.secondaryMaterial = Material::Bone;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-30..45 C)", -30.0f, 45.0f, {}, {}, 0, 200, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Atmo (O2)", -999.0f, 999.0f, Material::Oxygen, {}, 18, 480 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Fish Hunter / Meat (O2->CO2)";
            s.metabolism.foodA = Material::Meat;
            s.metabolism.maxHungerTicks = 4000;
            s.metabolism.feedBonusTicks = 880;
            s.dieOnBodyDisruption = true;
            s.hasSprite = true;
            s.lifespanMin = 12000; s.lifespanMax = 20000;
            s.reproduces = true; s.reproMinTicks = 2400; s.reproMaxTicks = 3800;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Bird: {
            SpeciesSpec s{};
            s.id = SpeciesId::Bird;
            s.name = "Bird";
            s.description = "Bird: colorful songbird (5 plumage colors) that prefers Seeds over Leaves, alternates between walking, flying, and roosting in Trees, and flies away from predators. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {246, 98, 92};
            s.primaryMaterial = Material::Meat;
            s.secondaryMaterial = Material::Bone;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-15..52 C)", -15.0f, 52.0f, {}, {}, 0, 180, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::NearbyMaterial, "Atmo (O2)", -999.0f, 999.0f, Material::Oxygen, {}, 12, 300 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Seeds > Leaves (O2->CO2)";
            s.metabolism.foodA = Material::GrassSeed;
            s.metabolism.foodB = Material::Leaf;
            s.metabolism.maxHungerTicks = 3200;
            s.metabolism.feedBonusTicks = 780;
            s.dieOnBodyDisruption = true;
            s.hasSprite = true;
            s.lifespanMin = 9500; s.lifespanMax = 15500;
            s.reproduces = true; s.reproMinTicks = 1400; s.reproMaxTicks = 2400;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::FlareCoral: {
            SpeciesSpec s{};
            s.id = SpeciesId::FlareCoral;
            s.name = "Flare Coral";
            s.description = "Flare Coral: alien pink-to-yellow stellar coral (7-10 px tall) that roots on Starstuff, sips thermal energy, vanishes cleanly on death, and rarely erupts in violent solar flare jets of Plasma, Helium, Coral Fragments & rare heavy elements.";
            s.lifeViewColor = {255, 118, 178};
            s.primaryMaterial = Material::Coral;
            s.seedMaterial = Material::CoralFragment;
            s.requirementCount = 2;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (800..9999 C)", 800.0f, 9999.0f, {}, {}, 0, 240, TempCheckMode::BodyAverage };
            s.requirements[1] = { RequirementKind::RootContact, "Rooted on Starstuff", -999.0f, 9999.0f, Material::Starstuff, {}, 1, 180 };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Stellar Thermal";
            s.metabolism.foodA = Material::Starstuff;
            s.metabolism.maxHungerTicks = 3600;
            s.metabolism.feedBonusTicks = 900;
            s.dieOnBodyDisruption = true;
            s.lifespanMin = 14000; s.lifespanMax = 24000;
            s.reproduces = true; s.reproMinTicks = 2400; s.reproMaxTicks = 4400;
            s.puffPressure = 0.0f; s.puffSpeed = 0.0f;
            return s;
        }
        case SpeciesId::SolarMoth: {
            SpeciesSpec s{};
            s.id = SpeciesId::SolarMoth;
            s.name = "Solar Moth";
            s.description = "Solar Moth: luminous spacefaring moth drawn to stars to charge up on bursts of visible starlight, then returns to nearby planets to roost and reproduce (max 1-2 per star/planet system). Not hunted by predators. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {255, 226, 132};
            s.primaryMaterial = Material::Rot;
            s.requirementCount = 1;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-273..6500 C)", -273.5f, 6500.0f, {}, {}, 0, 180, TempCheckMode::BodyAverage };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Visible Starlight (bursty)";
            s.metabolism.maxHungerTicks = 7200;
            s.metabolism.feedBonusTicks = 900;
            s.hasSprite = true;
            s.lifespanMin = 24000; s.lifespanMax = 38000;
            s.reproduces = true; s.reproMinTicks = 6000; s.reproMaxTicks = 9500;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Scarab: {
            SpeciesSpec s{};
            s.id = SpeciesId::Scarab;
            s.name = "Scarab";
            s.description = "Scarab: golden solar beetle scuttling on stars; absorbs solar light (re-emitting lower frequencies), feeds on stoked Starstuff (Si>O>C>He) to reproduce, jumps ship to more-stoked stars, and swarms together to steer stars toward gas clouds. (Shift-click: Baby/Adult)";
            s.lifeViewColor = {255, 206, 56};
            s.primaryMaterial = Material::Gold;
            s.requirementCount = 1;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-273..9999 C)", -273.5f, 9999.0f, {}, {}, 0, 180, TempCheckMode::BodyAverage };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Solar Light / Stoked Starstuff (Si>O>C>He)";
            s.metabolism.foodA = Material::Starstuff;
            s.metabolism.maxHungerTicks = 6400;
            s.metabolism.feedBonusTicks = 1800;
            s.hasSprite = true;
            s.lifespanMin = 22000; s.lifespanMax = 36000;
            s.reproduces = true; s.reproMinTicks = 3200; s.reproMaxTicks = 5400;
            s.isMobile = true;
            return s;
        }
        case SpeciesId::Astrophage: {
            SpeciesSpec s{};
            s.id = SpeciesId::Astrophage;
            s.name = "Astrophage";
            s.description = "Astrophage: spacefaring solar microbe that orbits stars absorbing radiation (stifling solar output in large swarms), propels itself by firing red photons from its light bank, and migrates to CO2 atmospheres to divide. Vulnerable to Flare Coral plasma jets.";
            s.lifeViewColor = {255, 72, 92};
            s.primaryMaterial = Material::CO2;
            s.requirementCount = 1;
            s.requirements[0] = { RequirementKind::TemperatureRange, "Temp (-273..6500 C)", -273.5f, 6500.0f, {}, {}, 0, 120, TempCheckMode::BodyAverage };
            s.metabolism.enabled = true;
            s.metabolism.dietLabel = "Solar Radiation (+CO2 to divide)";
            s.metabolism.foodA = Material::CO2;
            s.metabolism.maxHungerTicks = 5200;
            s.metabolism.feedBonusTicks = 1200;
            s.hasSprite = true;
            s.lifespanMin = 16000; s.lifespanMax = 28000;
            s.reproduces = true; s.reproMinTicks = 520; s.reproMaxTicks = 900;
            s.isMobile = true;
            s.usesLight = true;
            return s;
        }
        default:
            return SpeciesSpec{};
    }
}

// Derived at compile time directly from SpeciesSpec::seedMaterial (single source of truth).
inline constexpr std::array<SpeciesId, MaterialTableSize> SeedToSpeciesTable = [] {
    std::array<SpeciesId, MaterialTableSize> t{};
    for (std::size_t s = 1; s < static_cast<std::size_t>(SpeciesId::Count); ++s) {
        const auto sp = static_cast<SpeciesId>(s);
        const Material sm = speciesSpec(sp).seedMaterial;
        if (sm != Material{}) {
            const int idx = materialId(sm) + MaterialTableOffset;
            if (idx >= 0 && idx < MaterialTableSize) t[static_cast<std::size_t>(idx)] = sp;
        }
    }
    return t;
}();

inline constexpr SpeciesId seedTargetSpecies(Material m) {
    const int idx = materialId(m) + MaterialTableOffset;
    if (idx < 0 || idx >= MaterialTableSize) return SpeciesId::None;
    return SeedToSpeciesTable[static_cast<std::size_t>(idx)];
}

inline constexpr bool validateSeedMapping() {
    for (int i = 0; i < MaterialTableSize; ++i) {
        const auto m = static_cast<Material>(i - MaterialTableOffset);
        if (isSeedMaterial(m) != (seedTargetSpecies(m) != SpeciesId::None)) return false;
    }
    return true;
}
static_assert(validateSeedMapping(), "isSeedMaterial() in Types.hpp is out of sync with SpeciesSpec::seedMaterial in Life.hpp");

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
    int feedBonusTicks = 0;
    int excreteTimer = 0;
    float photonEnergyBank = 0.0f;
    bool photosynth = false;
    bool usesLight = false;
    bool hasFed = false;
    std::uint8_t mutationChance = 0; // 0..50% from consuming mutagenic Glitter
};

// Allowable bidirectional evolutionary mutation transitions (0.29.2, Balloons excluded).
inline std::vector<SpeciesId> mutationNeighbors(SpeciesId sp) {
    if (sp == SpeciesId::Balloon || sp == SpeciesId::None) return {};
    static constexpr SpeciesId Flowers[] = {
        SpeciesId::BlackDaisy, SpeciesId::WhiteDaisy,
        SpeciesId::RedFlower, SpeciesId::OrangeFlower, SpeciesId::YellowFlower,
        SpeciesId::GreenFlower, SpeciesId::BlueFlower, SpeciesId::PurpleFlower,
        SpeciesId::PitcherPod, SpeciesId::Fleshflower
    };
    static constexpr SpeciesId Microbes[] = {
        SpeciesId::Yeast, SpeciesId::Methanogen, SpeciesId::Thermophile,
        SpeciesId::Serpentinizer, SpeciesId::Carbonate, SpeciesId::CryoLichen,
        SpeciesId::Plastivore
    };
    auto isFlower = [](SpeciesId s) {
        for (SpeciesId f : Flowers) if (f == s) return true;
        return false;
    };
    auto isMicrobe = [](SpeciesId s) {
        for (SpeciesId m : Microbes) if (m == s) return true;
        return false;
    };
    std::vector<SpeciesId> out;
    auto add = [&](SpeciesId t) {
        if (t == sp || t == SpeciesId::None || t == SpeciesId::Balloon) return;
        for (SpeciesId e : out) if (e == t) return;
        out.push_back(t);
    };
    if (sp == SpeciesId::DeepVine) {
        add(SpeciesId::Tree);
    } else if (sp == SpeciesId::Tree) {
        add(SpeciesId::DeepVine);
        add(SpeciesId::Grass);
    } else if (sp == SpeciesId::Grass) {
        add(SpeciesId::Tree);
        add(SpeciesId::Kelp);
        add(SpeciesId::Moss);
        for (SpeciesId f : Flowers) add(f);
    } else if (isFlower(sp)) {
        add(SpeciesId::Grass);
        for (SpeciesId f : Flowers) add(f);
    } else if (sp == SpeciesId::Kelp) {
        add(SpeciesId::Grass);
        add(SpeciesId::Moss);
    } else if (sp == SpeciesId::Moss) {
        add(SpeciesId::Grass);
        add(SpeciesId::Kelp);
        add(SpeciesId::Mold);
    } else if (sp == SpeciesId::Mold) {
        add(SpeciesId::Moss);
        add(SpeciesId::Mushroom);
        add(SpeciesId::Yeast);
    } else if (sp == SpeciesId::Mushroom) {
        add(SpeciesId::Mold);
    } else if (isMicrobe(sp)) {
        if (sp == SpeciesId::Yeast) add(SpeciesId::Mold);
        for (SpeciesId m : Microbes) add(m);
    } else if (sp == SpeciesId::CoreEater) {
        add(SpeciesId::Burrower);
    } else if (sp == SpeciesId::Burrower) {
        add(SpeciesId::CoreEater);
    }
    return out;
}

enum class EvolutionEventKind : std::uint8_t {
    Mutation = 0,
    Abiogenesis = 1,
    PlayerDispensed = 2,
    Parasite = 3
};

struct EvolutionEvent {
    EvolutionEventKind kind = EvolutionEventKind::Mutation;
    std::uint64_t body = 0;         // Local planetoid body ID (0 if in open space)
    float relX = 0.0f, relY = 0.0f; // Position relative to planetoid center (or world pos if body == 0)
    SpeciesId fromSpecies = SpeciesId::None;
    SpeciesId toSpecies = SpeciesId::None;
    std::uint64_t createdTick = 0;
    std::uint64_t germinateTick = 0;
    bool germinated() const { return germinateTick != 0; }
};

struct SeedCriterion {
    const char* label = "";
    bool met = false;
};

struct SeedInspectInfo {
    Material seedMaterial{};
    SpeciesId targetSpecies = SpeciesId::None;
    float temperature = 20.0f;
    std::array<SeedCriterion, 4> criteria{};
    std::uint8_t criterionCount = 0;
    int progressChecks = 0; // Remaining checks until germination (0 = waiting)
    bool allMet = false;
};

struct BodyLifeSample {
    std::uint64_t tick = 0;
    std::array<std::uint16_t, static_cast<std::size_t>(SpeciesId::Count)> counts{};
};

struct MigrationEvent {
    std::uint64_t fromBody = 0;
    std::uint64_t toBody = 0;
    SpeciesId species = SpeciesId::None;
    std::uint64_t releaseTick = 0;
    std::uint64_t arriveTick = 0;
    std::uint64_t germinateTick = 0; // 0 = arrived on toBody but not yet germinated (dashed arrow)
    std::uint64_t extinctTick = 0;   // != 0 once all living orgs AND spores of this species are gone on toBody (dotted arrow)
    std::uint64_t lastDeathTick = 0; // Tick of the last organism's death on toBody
    std::string lastDeathCause;      // Cause of death for that last organism
    bool germinated() const { return germinateTick != 0; }
    bool extinct() const { return extinctTick != 0; }
};

enum class AnimalState : std::uint8_t {
    Roaming     = 0,
    SeekingFood = 1,
    Grazing     = 2,
    Airborne    = 3,
    Swimming    = 4,
    Hunting     = 5,
    Fleeing     = 6,
    Fighting    = 7,
    Pollinating = 8,
    Roosting    = 9,
    Flying      = 10,
    Frozen      = 11,
    Tangled     = 12
};

struct AnimalSpec {
    int babyLen = 3, babyHgt = 2;
    int adultLen = 6, adultHgt = 3;
    float walkSpeed = 0.44f;
    float chaseSpeed = 0.58f;
    int attack = 80;
    int robustness = 40;
    int retaliatePct = 10;      // % chance to fight back when attacked
    int packDefendPct = 0;      // % chance nearby same-species join in fighting back
    bool fleesPredators = true;
    bool eatsPlants = true;
    bool eatsCarrion = false;   // Eats loose Meat & Bone off the ground
    bool huntsPrey = false;     // Actively hunts smaller animals when hungry
    bool flies = false;         // Pure airborne locomotion (Bee)
    bool canFlyAndWalk = false; // Alternates walking, tree-roosting, and flying (Bird)
    bool aquaticOnly = false;   // Must stay submerged in Water/Brine (Fish)
    bool divesInWater = false;  // Amphibious diver that can swim freely downward (Walrus)
    bool diesToRot = false;     // True for Bee (drops Rot instead of Meat/Bone/Water)
    int localPopCap = 8;
};

inline constexpr AnimalSpec animalSpec(SpeciesId sp) {
    switch (sp) {
        case SpeciesId::Hog:
            return {4, 3, 5, 4, 0.38f, 0.54f, 420, 230, 85, 75, false, true, true, false, false, false, false, false, false, 5};
        case SpeciesId::Bear:
            return {5, 4, 6, 5, 0.44f, 0.72f, 680, 260, 100, 0, false, false, true, true, false, false, false, false, false, 2};
        case SpeciesId::Bee:
            return {1, 1, 1, 1, 0.44f, 0.58f, 50, 10, 0, 0, true, true, false, false, true, false, false, false, true, 5};
        case SpeciesId::Fish:
            return {2, 1, 3, 2, 0.38f, 0.56f, 40, 20, 0, 0, true, true, false, false, false, false, true, true, false, 8};
        case SpeciesId::Walrus:
            return {4, 3, 6, 4, 0.30f, 0.54f, 480, 240, 90, 40, false, false, true, true, false, false, false, true, false, 3};
        case SpeciesId::Bird:
            return {2, 2, 3, 3, 0.36f, 0.62f, 60, 25, 0, 0, true, true, false, false, false, true, false, false, false, 7};
        case SpeciesId::SolarMoth:
            return {2, 2, 3, 3, 0.45f, 0.70f, 30, 60, 0, 0, false, false, false, false, true, false, false, false, true, 2};
        case SpeciesId::Scarab:
            return {2, 2, 3, 2, 0.36f, 0.56f, 45, 90, 0, 0, false, false, false, false, true, false, false, false, true, 7};
        case SpeciesId::Astrophage:
            return {1, 1, 2, 2, 0.42f, 0.72f, 15, 25, 0, 0, false, false, false, false, true, false, false, false, true, 24};
        case SpeciesId::Critter:
        default:
            return {3, 2, 4, 3, 0.34f, 0.50f, 80, 40, 10, 0, true, true, false, false, false, false, false, false, false, 6};
    }
}

struct AnimalRenderInfo {
    std::uint32_t id = 0;
    SpeciesId species = SpeciesId::None;
    int owner = -1;                 // Planetoid layer index for sub-pixel displayOffset() interpolation
    float x = 0.0f, y = 0.0f;       // World position of footprint bottom-center (feet)
    float ux = 0.0f, uy = -1.0f;    // Local surface "up" unit vector (-gravity)
    int length = 3, height = 2;     // World pixel footprint
    std::int8_t facing = 1;         // +1 or -1 along local tangent
    std::uint8_t variant = 0;       // Coat/fur color variant (0..2)
    std::uint8_t walkFrame = 0;     // 0..3 walk/wing animation frame
    bool adult = false;
    bool jumping = false;
    bool grazing = false;
    bool hurtFlash = false;         // True for ~14 ticks after taking an attack hit (flashes red!)
    bool frozen = false;            // True when cryogenically frozen in open space (0.30.5)
};

struct AnimalInspectInfo {
    std::uint32_t id = 0;
    SpeciesId species = SpeciesId::None;
    bool adult = false;
    int age = 0, maxAge = 0;
    int growTimer = 0;
    int hungerTimer = 0, maxHungerTicks = 0;
    int reproTimer = 0;
    float temperature = 20.0f;
    AnimalState state = AnimalState::Roaming;
    std::uint8_t mothPhase = 0; // SolarMoth: 0=SeekingSun..3=PlanetRoosting | Astrophage: 0=SeekingStar, 1=FeedingAtStar, 2=MigratingToCO2, 3=BreedingInCO2
    int scarabFuelCharge = 0;   // Scarab: 0..100 stoked Starstuff breeding bar
    float astrophageEnergy = 0.0f; // Astrophage: 0..100 solar light energy bank (fuels red-photon thrust & mitosis!)
    std::array<int, 4> reqTimers{};
    std::array<bool, 4> reqMet{};
};

} // namespace sim
