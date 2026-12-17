#pragma once

#include <algorithm>
#include <cstdint>

namespace sim {

struct Cell {
    int x = 0, y = 0;
    bool operator==(const Cell&) const = default;
};

struct Vec2 {
    float x = 0.0f;
    float y = 0.0f;
};

enum class Material : std::int16_t {
    Sand = 1,
    Water = 2,
    Adamantite = 3,
    Oil = 4,
    Iron = 5,
    Clay = 6,
    Slurry = 7,
    Grail = 8,
    Gold = 9, Olivine = 10, Basalt = 11, Granite = 12, Sandstone = 13,
    Pumice = 14, Quartz = 15, Anar = 16, Soil = 17,
    Ice=18, Carbon=19, Glass=20, Obsidian=21, Lava=22, Bremsstrahlite=23,
    Iridium=25, Osmium=26, Lead=27, Sulfur=28, Cryolite=29,
    Steam=30, Oxygen=31, Nitrogen=32, Hydrogen=33, CO2=34, Helium=35,
    Fire=36, Smoke=37, Soot=38, Bomb=39, Plasma=40, Nova=41,
    FrozenOil=-1, MoltenIron=-2, MoltenGold=-3, MoltenGlass=-4,
    MoltenPumice=-5, MoltenQuartz=-6, MoltenAnar=-7, MoltenCarbon=-8,
    MoltenSlurry=-9, MoltenClay=-10, MoltenGrail=-11,
    MoltenIridium=-12, MoltenOsmium=-13, MoltenLead=-14, MoltenSulfur=-15,

};
// Photon uses the next element number but lives in the radiation layer,
// not the material grid. Reserve the ID so later materials cannot reuse it.
inline constexpr int PhotonElementId = 24;
inline constexpr int MaterialCount = 42;
inline constexpr int materialId(Material m) { return static_cast<int>(m); }
inline constexpr bool repelledByGravity(Material m) { return m==Material::Anar || m==Material::MoltenAnar; }

inline constexpr bool isSolid(Material material) {
    return material == Material::Adamantite || material == Material::Grail;
}

inline constexpr bool isGas(Material material) {
    switch (material) {
        case Material::Steam: case Material::Oxygen: case Material::Nitrogen:
        case Material::Hydrogen: case Material::CO2: case Material::Helium:
        case Material::Fire: case Material::Smoke: case Material::Plasma:
            return true;
        default: return false;
    }
}

inline constexpr bool isLiquid(Material material) {
    return material == Material::Water || material == Material::Oil ||
           material == Material::Lava || (material<=Material::MoltenIron && material>=Material::MoltenSulfur);
}

// These are deliberately game-oriented parameters, not SI material constants.
// Density controls deterministic stratification along the radial gravity field.
// Drift rate controls how quickly a particle accumulates cell displacement.
// Stratification resistance is the minimum density-ordering drive needed to
// exchange two neighboring particles; it keeps similar materials mixed.
struct MaterialProperties {
    float density;
    float driftRate;
    float stratificationResistance;
    float reposeDegrees = 0;
    float fallDispersion = 0; // Chance of a sideways deviation per free inward step.
};

inline constexpr MaterialProperties properties(Material material) {
    switch (material) {
        case Material::Iridium: return {50.f,.72f,.28f,36};
        case Material::Osmium: return {54.f,.72f,.28f,36};
        case Material::Lead: return {46.f,.72f,.28f,34};
        case Material::Sulfur: return {2.f,.68f,.28f,30};
        case Material::Cryolite: return {1.8f,.72f,.28f,30};
        case Material::MoltenIridium: return {45.f,.45f,.2f,0,.03f};
        case Material::MoltenOsmium: return {49.f,.45f,.2f,0,.03f};
        case Material::MoltenLead: return {42.f,.45f,.2f,0,.03f};
        case Material::MoltenSulfur: return {1.8f,.45f,.2f,0,.03f};
        case Material::Bremsstrahlite: return {1.8f,.72f,.28f,30};
        case Material::Ice: return {.92f,.65f,.28f,30};
        case Material::Carbon: return {1.6f,.7f,.28f,32};
        case Material::Glass: case Material::Obsidian: return {1.8f,.7f,.28f,30};
        case Material::FrozenOil: return {.75f,.5f,.2f,30};
        case Material::Lava: return {1.35f,.45f,.2f,0,.03f};
        case Material::MoltenIron: return {3.1f,.45f,.2f,0,.03f};
        case Material::MoltenGold: return {4.4f,.45f,.2f,0,.03f};
        case Material::MoltenGlass: case Material::MoltenQuartz: return {1.5f,.4f,.2f,0,.02f};
        case Material::MoltenPumice: return {.7f,.45f,.2f,0,.03f};
        case Material::MoltenAnar: return {.3f,.45f,.2f,0,.03f};
        case Material::MoltenCarbon: return {1.4f,.45f,.2f,0,.03f};
        case Material::MoltenClay: return {1.8f,.45f,.2f,0,.03f};
        case Material::MoltenSlurry: return {1.2f,.45f,.2f,0,.03f};
        case Material::MoltenGrail: return {2.7f,.45f,.2f,0,.03f};
        case Material::Oil:         return {0.65f, 0.42f, 0.20f, 0, 0.05f};
        case Material::Iron:        return {3.50f, 0.85f, 0.28f, 38};
        case Material::Sand:        return {1.80f, 0.72f, 0.28f, 30};
        case Material::Clay:        return {2.10f, 0.65f, 0.35f, 90};
        case Material::Slurry:      return {1.40f, 0.55f, 0.20f, 9};
        case Material::Water:       return {1.00f, 0.48f, 0.28f, 0, 0.10f};
        // The debug solid is an immovable obstacle. Its density is descriptive
        // only: Simulation deliberately excludes it from density swapping.
        case Material::Grail:
        case Material::Adamantite: return {3.00f, 0.00f, 0.00f};
        case Material::Gold: return {5.0f,.72f,.28f,35};
        case Material::Olivine: return {1.8f,.72f,.28f,30};
        case Material::Basalt: return {1.8f,.72f,.28f,34};
        case Material::Granite: return {1.8f,.72f,.28f,27};
        case Material::Sandstone: return {1.8f,.72f,.28f,28};
        case Material::Pumice: return {.8f,.62f,.2f,24};
        case Material::Quartz: return {1.8f,.7f,.28f,30};
        case Material::Anar: return {.35f,.55f,.2f,30};
        case Material::Soil: return {1.45f,.58f,.24f,38};
        case Material::Hydrogen: return {0.01f, 0.25f, 0.0f, 0.0f, 0.0f};
        case Material::Helium: return {0.02f, 0.25f, 0.0f, 0.0f, 0.0f};
        case Material::Fire: return {0.03f, 0.45f, 0.0f, 0.0f, 0.0f};
        case Material::Steam: return {0.06f, 0.35f, 0.0f, 0.0f, 0.0f};
        case Material::Smoke: return {0.08f, 0.30f, 0.0f, 0.0f, 0.0f};
        case Material::Nitrogen: return {0.10f, 0.30f, 0.0f, 0.0f, 0.0f};
        case Material::Oxygen: return {0.115f, 0.30f, 0.0f, 0.0f, 0.0f};
        case Material::CO2: return {0.16f, 0.35f, 0.0f, 0.0f, 0.0f};
        case Material::Soot: return {0.85f, 0.80f, 0.04f, 32.0f, 0.02f};
        case Material::Bomb: return {1.50f, 0.72f, 0.25f, 30.0f};
        case Material::Nova: return {1.50f, 0.75f, 0.25f, 30.0f};
        case Material::Plasma: return {0.015f, 0.55f, 0.0f, 0.0f, 0.0f};
    }
    return {1.0f, 0.5f, 0.3f};
}

// Conductivity in W/(m K), specific heat in kJ/(kg K). Values are
// approximate room-temperature properties, including game-specific materials.
struct ThermalProperties {
    float conductivity, specificHeat;
    float heatPoint=10001.f, coolPoint=-274.f;
    Material heatInto={}, coolInto={};
    float dispenseTemperature=20.f;
};
inline constexpr ThermalProperties thermalProperties(Material m) {
    switch(m) {
        case Material::Iridium: return {147.f,.131f,2446,-274,Material::MoltenIridium};
        case Material::Osmium: return {88.f,.13f,3033,-274,Material::MoltenOsmium};
        case Material::Lead: return {35.f,.128f,327,-274,Material::MoltenLead};
        case Material::Sulfur: return {.27f,.71f,115,-274,Material::MoltenSulfur};
        // Fantasy heat sink: permanently at absolute zero, without melting.
        case Material::Cryolite: return {20.f,.8f,10001,-274,{},{},-273.15f};
        case Material::MoltenIridium: return {100.f,.18f,10001,2446,{},Material::Iridium,2500};
        case Material::MoltenOsmium: return {70.f,.18f,10001,3033,{},Material::Osmium,3100};
        case Material::MoltenLead: return {20.f,.16f,10001,327,{},Material::Lead,350};
        case Material::MoltenSulfur: return {.2f,.8f,10001,115,{},Material::Sulfur,130};
        case Material::Bremsstrahlite: return {2.f,.8f};
        case Material::Ice: return {2.2f,2.1f,0,-274,Material::Water,{},-10};
        case Material::FrozenOil: return {.2f,1.8f,-30,-274,Material::Oil,{},-40};
        case Material::Carbon: return {1.f,.7f,3550,-274,Material::MoltenCarbon};
        case Material::Glass: case Material::Obsidian: return {1.f,.8f,1400,-274,Material::MoltenGlass};
        case Material::Lava: return {1.5f,1.2f,10001,1200,{},Material::Basalt,1300};
        case Material::MoltenIron: return {40.f,.8f,10001,1538,{},Material::Iron,1600};
        case Material::MoltenGold: return {100.f,.16f,10001,1064,{},Material::Gold,1100};
        case Material::MoltenGlass: return {1.f,1.f,10001,1400,{},Material::Glass,1750};
        case Material::MoltenQuartz: return {2.f,1.f,10001,1710,{},Material::Quartz,1800};
        case Material::MoltenPumice: return {.4f,1.f,10001,1200,{},Material::Pumice,1300};
        case Material::MoltenAnar: return {.3f,1.f,10001,6000,{},Material::Anar,6100};
        case Material::MoltenCarbon: return {1.f,1.f,10001,3550,{},Material::Carbon,3600};
        case Material::MoltenClay: return {1.f,1.f,10001,1700,{},Material::Clay,1800};
        case Material::MoltenSlurry: return {1.f,1.f,10001,1200,{},Material::Slurry,1300};
        case Material::MoltenGrail: return {10.f,1.f,10001,9000,{},Material::Grail,9100};
        case Material::Water: return {.6f,4.18f,100,0,Material::Steam,Material::Ice};
        case Material::Steam: return {.025f,2.0f,10001,100,{},Material::Water,120.f};
        case Material::Oxygen: return {.026f,.92f,10001,-274,{},{},20.f};
        case Material::Nitrogen: return {.025f,1.04f,10001,-274,{},{},20.f};
        case Material::Hydrogen: return {.18f,14.3f,10001,-274,{},{},20.f};
        case Material::CO2: return {.016f,.84f,10001,-274,{},{},20.f};
        case Material::Helium: return {.15f,5.19f,10001,-274,{},{},20.f};
        case Material::Fire: return {.45f,35.0f,7000.f,-274,Material::Plasma,{},900.f};
        case Material::Smoke: return {.03f,1.0f,10001,-274,{},{},180.f};
        case Material::Soot: return {.5f,.71f,3550,-274,Material::MoltenCarbon,{},20.f};
        case Material::Bomb: return {.4f,1.0f,10001,-274,{},{},20.f};
        case Material::Nova: return {.5f,1.0f,10001,-274,{},{},20.f};
        case Material::Plasma: return {.80f,60.0f,10001,-274,{},{},8000.f};
        case Material::Oil: return {.15f,1.9f,10001,-30,{},Material::FrozenOil};
        case Material::Iron: return {80.f,.45f,1538,-274,Material::MoltenIron};
        case Material::Gold: return {317.f,.129f,1064,-274,Material::MoltenGold};
        case Material::Sand: return {2.f,.83f,1700,-274,Material::MoltenGlass};
        case Material::Sandstone: return {2.f,.83f,1400,-274,Material::Lava};
        case Material::Quartz: return {6.f,.74f,1710,-274,Material::MoltenQuartz};
        case Material::Granite: return {2.8f,.79f,1200,-274,Material::Lava};
        case Material::Basalt: return {1.7f,.84f,1200,-274,Material::Lava};
        case Material::Olivine: return {4.f,.82f,1900,-274,Material::Lava};
        case Material::Pumice: return {.25f,.84f,1200,-274,Material::MoltenPumice};
        case Material::Clay: return {1.f,.92f,1700,-274,Material::MoltenClay};
        case Material::Slurry: return {1.2f,2.5f,1200,-274,Material::MoltenSlurry};
        case Material::Soil: return {.52f,1.84f,300,-274,Material::Carbon};
        case Material::Anar: return {.2f,.8f,6000,-274,Material::MoltenAnar};
        case Material::Adamantite: return {20.f,.5f};
        case Material::Grail: return {20.f,.5f};
    }
    return {1.f,1.f};
}
inline constexpr float MinTemperature=-273.15f;
inline constexpr float MaxTemperature=9726.85f;
inline constexpr float AmbientTemperature=20.f;
// Packet-energy setting is calibrated at 1500 C (1773.15 K).
inline constexpr double RadiationReferenceKelvin=1773.15;

struct OpticalProperties { float transmission, scattering; };
inline constexpr OpticalProperties opticalProperties(Material m) {
    switch(m) {
        case Material::Water: return {.85f,.03f};
        case Material::Oil: return {.7f,.04f};
        case Material::Ice: return {.7f,.1f};
        case Material::Glass: case Material::MoltenGlass: return {.9f,.04f};
        case Material::Quartz: return {.8f,.1f};
        case Material::Adamantite: return {0.f,.85f};
        case Material::Steam: return {.85f,.08f};
        case Material::Smoke: return {.55f,.15f};
        case Material::Fire: return {.90f,.02f};
        case Material::Plasma: return {.92f,.02f};
        case Material::Oxygen: case Material::Nitrogen: case Material::Hydrogen:
        case Material::CO2: case Material::Helium: return {.97f,.01f};
        default: return {0.f,0.f};
    }
}

struct SimulationSettings {
    bool operator==(const SimulationSettings&) const = default;
    // Maximum number of cells to probe along the local gravity tangent when a
    // liquid particle is blocked. Zero disables the extended liquid search.
    bool radiationEnabled = true;
    int radiationStrength = 250000; // sigma = this value * 1e-19, in game energy units
    int photonSpeed = 2;
    int packetEnergyMilli = 50000; // mean packet energy at the reference temperature, in thousandths
    double photonWavelength = 550.; // nm; retains sub-nanometer precision
    double heatConductivityScale = .05;
    int heatInterval = 5;
    int impactHeating = 1500; // game energy per reduced mass and (cell/tick)^2
    int pressureCoupling = 100; // % strength of blast pressure/airflow pushing powders and liquids
    int massResponse = 72;
    int mergerDelay = 60;
    int mergeRadiusPercent = 100;
    int contactWidth = 10;
    int centerResponse = 6;
    int formationMass = 1000;
    int gravityRadius = 384;
    int driftPercent = 20;
    int liquidSearchDistance = 24;
    int liquidDelay = 1;
    int powderSwapInterval = 2;
    int powderFriction = 40;
    int powderSearchDistance = 3;
    int powderExitWeight = 15;
};

inline constexpr int MaxLiquidSearchDistance = 64;
inline constexpr int MaxDelay = 12;

inline int clampLiquidSearchDistance(int distance) {
    return std::clamp(distance, 0, MaxLiquidSearchDistance);
}

// A packed, generation-counted handle. Zero is reserved for an empty grid cell.
// Low 32 bits store (slot + 1); high 32 bits store the slot generation.
using ParticleHandle = std::uint64_t;

inline ParticleHandle makeHandle(std::uint32_t slot, std::uint32_t generation) {
    return (static_cast<std::uint64_t>(generation) << 32U) |
           (static_cast<std::uint64_t>(slot) + 1ULL);
}

inline std::uint32_t handleSlot(ParticleHandle handle) {
    return static_cast<std::uint32_t>((handle & 0xffffffffULL) - 1ULL);
}

inline std::uint32_t handleGeneration(ParticleHandle handle) {
    return static_cast<std::uint32_t>(handle >> 32U);
}

} // namespace sim
