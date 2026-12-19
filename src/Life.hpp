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
    Count
};

enum class RequirementKind : std::uint8_t {
    None = 0,
    TemperatureRange, // Body temperature must stay within [minTemp, maxTemp]
    NearbyMaterial,   // At least 1 pixel of matA or matB within `radius` of any body pixel
    NearbyGround,     // At least 1 pixel of Soil, Sand, Clay, Slurry, or Rock within `radius`
    RootContact,      // Original root pixel (body[0]) must touch ground (matA or isTreeGround if matA=={})
    NotSubmerged,     // At least 1 body pixel must touch vacuum or gas (reserved for future land animals)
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
};

inline constexpr SpeciesSpec speciesSpec(SpeciesId id) {
    switch (id) {
        case SpeciesId::Grass: {
            SpeciesSpec s{};
            s.id = SpeciesId::Grass;
            s.name = "Grass";
            s.description = "Grass: grows upward from soil in temperate atmospheres.";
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
            return s;
        }
        case SpeciesId::Tree: {
            SpeciesSpec s{};
            s.id = SpeciesId::Tree;
            s.name = "Tree";
            s.description = "Tree: hardy woody plant with diverse leafy crowns; survives on soil, sand, or rock.";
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
    int growTimer = 0;
    bool mature = false;
    std::array<int, 4> reqTimers{};
    std::array<bool, 4> reqMet{};
    int hungerTimer = 0;
    int excreteTimer = 0;
};

} // namespace sim
