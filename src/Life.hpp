#pragma once

#include "Types.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace sim {

enum class SpeciesId : std::uint8_t {
    None     = 0,
    Grass    = 1,
    Tree     = 2,
    Kelp     = 3,
    Mushroom = 4,
    Moss     = 5,
    Mold     = 6,
    Yeast    = 7,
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
