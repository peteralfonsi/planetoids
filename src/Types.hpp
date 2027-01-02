#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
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
    Ammonia=42, Methane=43, Chlorine=44, Gallium=45, Calorite=46,
    Quake=47, Thermite=48, Frost=49,
    Wood=50, Platinum=51, Nitroglycerin=52, SulfuricAcid=53, Soap=54, Glue=55,
    Sponge=56, Phosphor=57, Fuse=58, Mirror=59, Mercury=60, Salt=61, Brine=62,
    Leaf=63, Rot=64, Fungus=65, Ethanol=66, Chronite=67,
    BlackPetal=68, WhitePetal=69, Rust=70, FlowerPetal=71,
    Plastic=72, Glitter=73, Meat=74, Bone=75, Limestone=76, CosmicDust=77,
    Strangelet=79, Spaghetti=80, BlackHole=81, WhiteHole=82,
    Antisand=83, Antiwater=84, Antihydrogen=85, VacuumSeed=86, Brimstone=87,
    Dest=88, Fireworks=89, ChaffBomb=90, Chaff=91, Cluster=92, Flashbang=93, Plutonium=94, Neutronium=95, Lightning=96, Fog=97,
    Conduit=99, TeslaCoil=100, Battery=101,
    Electrode=102, PressurePlate=103, Beacon=104, Emitter=105, SolarCell=106,
    TempSensor=107, Peltier=108, Thruster=109, Repeater=110,
    Sanctuary=111, Switch=112, Starstuff=113, Coral=114,
    FrozenOil=-1, MoltenIron=-2, MoltenGold=-3, MoltenGlass=-4,
    MoltenPumice=-5, MoltenQuartz=-6, MoltenAnar=-7, MoltenCarbon=-8,
    MoltenSlurry=-9, MoltenClay=-10, MoltenGrail=-11,
    MoltenIridium=-12, MoltenOsmium=-13, MoltenLead=-14, MoltenSulfur=-15,
    LiquidOxygen=-16, SolidOxygen=-17, LiquidNitrogen=-18, SolidNitrogen=-19,
    LiquidHydrogen=-20, SolidHydrogen=-21, LiquidCO2=-22, DryIce=-23,
    LiquidHelium=-24, SolidHelium=-25, LiquidAmmonia=-26, SolidAmmonia=-27,
    LiquidMethane=-28, SolidMethane=-29, LiquidChlorine=-30, SolidChlorine=-31,
    MoltenGallium=-32,
    GaseousOil=-33, GaseousSulfur=-34, GaseousLead=-35, GaseousGallium=-36,
    GaseousGlass=-37, GaseousQuartz=-38, GaseousIron=-39, GaseousGold=-40,
    GaseousRock=-41, GaseousPumice=-42, GaseousClay=-43, GaseousSlurry=-44,
    GaseousCarbon=-45, GaseousIridium=-46, GaseousOsmium=-47, GaseousAnar=-48,
    GaseousGrail=-49,
    MoltenPlatinum=-50, GaseousPlatinum=-51,
    FrozenAcid=-52, GaseousAcid=-53,
    FrozenSoap=-54, GaseousSoap=-55,
    FrozenGlue=-56,
    FrozenMercury=-57, GaseousMercury=-58,
    MoltenSalt=-59, GaseousSalt=-60,
    MoltenPhosphor=-61, MoltenMirror=-62,
    FrozenEthanol=-63, GaseousEthanol=-64,
    // Seeds & Spores use negative IDs (excluded from Neutron element-ID transmutation & hidden numbers in UI)
    GrassSeed=-65, TreeSeed=-66, KelpSeed=-67, Spore=-68, MossSeed=-69, MoldSpore=-70,
    YeastSpore=-71, MethanSpore=-72, ThermoSpore=-73, SerpSpore=-74, CarbSpore=-75,
    CryoSpore=-76, BurrowerEgg=-77, VineSeed=-78, CoreSpore=-79,
    BlackDaisySeed=-80, WhiteDaisySeed=-81,
    RedFlowerSeed=-82, OrangeFlowerSeed=-83, YellowFlowerSeed=-84,
    GreenFlowerSeed=-85, BlueFlowerSeed=-86, PurpleFlowerSeed=-87,
    PodSeed=-88, BalloonSpore=-89, PlastSpore=-90, FleshSeed=-91,
    MoltenPlutonium=-92, GaseousPlutonium=-93,
    CoralFragment=-94,
};
// Photon, Neutron, and Spark live outside the material grid (radiation / electrical overlay).
// Reserve their IDs so materials cannot reuse them.
inline constexpr int PhotonElementId = 24;
inline constexpr int NeutronElementId = 78;
inline constexpr int SparkElementId = 98;
// Exclusive upper bound (max positive Material ID + 1) so MaterialCount + (-MinMaterialId) covers all IDs.
inline constexpr int MaterialCount = 115;
static_assert(static_cast<int>(Material::Coral) < MaterialCount,
              "MaterialCount must be strictly greater than the highest positive Material ID");
inline constexpr int MinMaterialId = -94;
inline constexpr int materialId(Material m) { return static_cast<int>(m); }
inline constexpr bool isPlutonium(Material m) {
    return m == Material::Plutonium || m == Material::MoltenPlutonium || m == Material::GaseousPlutonium;
}

// Stellar nucleosynthesis fuel stages stored in Particle::aux1 for Material::Starstuff.
enum class StarFuel : std::uint8_t {
    Pure     = 0, // Default dispensed/worldgen Starstuff (does not fuse to Iron on its own)
    Hydrogen = 1,
    Helium   = 2,
    Carbon   = 3,
    Oxygen   = 4,
    Silicon  = 5,
    Iron     = 6  // Dead iron ash: visually dark, sinks to core, triggers supernova when core fraction is high
};

inline constexpr const char* starFuelName(int stage) {
    switch (static_cast<StarFuel>(stage)) {
        case StarFuel::Hydrogen: return "Hydrogen";
        case StarFuel::Helium:   return "Helium";
        case StarFuel::Carbon:   return "Carbon";
        case StarFuel::Oxygen:   return "Oxygen";
        case StarFuel::Silicon:  return "Silicon";
        case StarFuel::Iron:     return "Iron";
        default:                 return nullptr;
    }
}

// Progressive heat-size weight for each stellar fuel stage (Hydrogen burns hottest; Iron produces no heat).
inline constexpr float starFuelHeatWeight(int stage) {
    switch (static_cast<StarFuel>(stage)) {
        case StarFuel::Pure:     return 1.00f;
        case StarFuel::Hydrogen: return 1.00f;
        case StarFuel::Helium:   return 0.78f;
        case StarFuel::Carbon:   return 0.58f;
        case StarFuel::Oxygen:   return 0.38f;
        case StarFuel::Silicon:  return 0.18f;
        case StarFuel::Iron:     return 0.00f;
        default:                 return 1.00f;
    }
}

// Concentric onion-shell sinking rank (higher sinks deeper toward the stellar core).
inline constexpr int starFuelShellRank(int stage) {
    switch (static_cast<StarFuel>(stage)) {
        case StarFuel::Pure:     return 1;
        case StarFuel::Hydrogen: return 1;
        case StarFuel::Helium:   return 2;
        case StarFuel::Carbon:   return 3;
        case StarFuel::Oxygen:   return 4;
        case StarFuel::Silicon:  return 5;
        case StarFuel::Iron:     return 6;
        default:                 return 1;
    }
}

// Maps any ordinary matter falling onto a Starstuff surface to its stellar fuel stage.
inline constexpr StarFuel materialToStarFuel(Material m) {
    switch (m) {
        case Material::CosmicDust:
            return StarFuel::Pure;
        case Material::Hydrogen:
        case Material::LiquidHydrogen:
        case Material::SolidHydrogen:
            return StarFuel::Hydrogen;
        case Material::Helium:
        case Material::LiquidHelium:
        case Material::SolidHelium:
            return StarFuel::Helium;
        case Material::Carbon:
        case Material::MoltenCarbon:
        case Material::GaseousCarbon:
        case Material::Soot:
        case Material::Smoke:
        case Material::Methane:
        case Material::LiquidMethane:
        case Material::SolidMethane:
        case Material::Oil:
        case Material::FrozenOil:
        case Material::GaseousOil:
        case Material::Ethanol:
        case Material::FrozenEthanol:
        case Material::GaseousEthanol:
        case Material::CO2:
        case Material::LiquidCO2:
        case Material::DryIce:
        case Material::Wood:
        case Material::Leaf:
        case Material::FlowerPetal:
        case Material::BlackPetal:
        case Material::WhitePetal:
        case Material::Fungus:
        case Material::Rot:
        case Material::Soil:
        case Material::Plastic:
        case Material::Soap:
        case Material::GaseousSoap:
        case Material::Glue:
        case Material::FrozenGlue:
        case Material::Spaghetti:
        case Material::Meat:
        case Material::Bone:
        case Material::Sponge:
            return StarFuel::Carbon;
        case Material::Oxygen:
        case Material::LiquidOxygen:
        case Material::SolidOxygen:
        case Material::Water:
        case Material::Ice:
        case Material::Steam:
        case Material::Fog:
        case Material::Nitrogen:
        case Material::LiquidNitrogen:
        case Material::SolidNitrogen:
        case Material::Ammonia:
        case Material::LiquidAmmonia:
        case Material::SolidAmmonia:
            return StarFuel::Oxygen;
        case Material::Sand:
        case Material::Sandstone:
        case Material::Glass:
        case Material::MoltenGlass:
        case Material::GaseousGlass:
        case Material::Quartz:
        case Material::MoltenQuartz:
        case Material::GaseousQuartz:
        case Material::Basalt:
        case Material::Granite:
        case Material::Olivine:
        case Material::Obsidian:
        case Material::Lava:
        case Material::GaseousRock:
        case Material::Pumice:
        case Material::MoltenPumice:
        case Material::GaseousPumice:
        case Material::Clay:
        case Material::MoltenClay:
        case Material::GaseousClay:
        case Material::Slurry:
        case Material::MoltenSlurry:
        case Material::GaseousSlurry:
        case Material::Limestone:
        case Material::Mirror:
        case Material::MoltenMirror:
            return StarFuel::Silicon;
        default:
            // Metals, exotics, salts, sulfur, electronics, etc. -> heavy Iron ash
            return StarFuel::Iron;
    }
}
inline constexpr bool isFuseableExplosive(Material m) {
    return m == Material::Dest || m == Material::Fireworks ||
           m == Material::ChaffBomb || m == Material::Cluster ||
           m == Material::Flashbang;
}
inline constexpr bool repelledByGravity(Material m) {
    return m == Material::Anar || m == Material::MoltenAnar || m == Material::GaseousAnar;
}

inline constexpr bool isAntimatter(Material m) {
    return m == Material::Antisand || m == Material::Antiwater || m == Material::Antihydrogen;
}
inline constexpr bool isHazardElement(Material m) {
    return m == Material::Bremsstrahlite || m == Material::Cryolite ||
           m == Material::Calorite || m == Material::Brimstone ||
           isPlutonium(m) || m == Material::Neutronium ||
           m == Material::Chronite || m == Material::Strangelet ||
           m == Material::Starstuff ||
           isAntimatter(m);
}
inline constexpr const char* hazardElementName(Material m) {
    if (m == Material::Bremsstrahlite) return "Bremsstrahlite";
    if (m == Material::Cryolite)       return "Cryolite";
    if (m == Material::Calorite)       return "Calorite";
    if (m == Material::Brimstone)      return "Brimstone";
    if (isPlutonium(m))                return "Plutonium";
    if (m == Material::Neutronium)     return "Neutronium";
    if (m == Material::Chronite)       return "Chronite";
    if (m == Material::Strangelet)     return "Strangelet";
    if (m == Material::Starstuff)      return "Starstuff";
    if (isAntimatter(m))               return "Antimatter";
    return "Hazard";
}

inline constexpr bool isSolid(Material material) {
    return material == Material::Adamantite || material == Material::Grail;
}

inline constexpr bool isGas(Material material) {
    if (material == Material::GaseousPlatinum || material == Material::GaseousPlutonium ||
        material == Material::GaseousAcid ||
        material == Material::GaseousSoap || material == Material::GaseousMercury ||
        material == Material::GaseousSalt || material == Material::GaseousEthanol ||
        (material <= Material::GaseousOil && material >= Material::GaseousGrail)) return true;
    switch (material) {
        case Material::Steam: case Material::Oxygen: case Material::Nitrogen:
        case Material::Hydrogen: case Material::CO2: case Material::Helium:
        case Material::Fire: case Material::Smoke: case Material::Plasma:
        case Material::Ammonia: case Material::Methane: case Material::Chlorine:
        case Material::Antihydrogen: case Material::Fog:
            return true;
        default: return false;
    }
}

// Only gas-giant-forming gases can compress into a supercritical liquid-like
// mantle under extreme depth/mass (never Steam, rock vapor, or ordinary solids).
inline constexpr bool isGasGiantGas(Material material) {
    switch (material) {
        case Material::Hydrogen: case Material::Helium:
        case Material::Methane: case Material::Ammonia:
        case Material::Nitrogen: case Material::Antihydrogen:
            return true;
        default: return false;
    }
}

inline constexpr bool isLiquid(Material material) {
    if (material == Material::Water || material == Material::Antiwater || material == Material::Oil || material == Material::Lava ||
        material == Material::MoltenGallium || material == Material::MoltenPlatinum || material == Material::MoltenPlutonium ||
        material == Material::Nitroglycerin || material == Material::SulfuricAcid ||
        material == Material::Soap || material == Material::Glue ||
        material == Material::Mercury || material == Material::Brine ||
        material == Material::Ethanol ||
        material == Material::MoltenSalt || material == Material::MoltenPhosphor ||
        material == Material::MoltenMirror || material == Material::Starstuff ||
        (material <= Material::MoltenIron && material >= Material::MoltenSulfur)) return true;
    switch (material) {
        case Material::LiquidOxygen: case Material::LiquidNitrogen:
        case Material::LiquidHydrogen: case Material::LiquidCO2:
        case Material::LiquidHelium: case Material::LiquidAmmonia:
        case Material::LiquidMethane: case Material::LiquidChlorine:
            return true;
        default: return false;
    }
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
        case Material::Iridium: return {50.f,.72f,16.f,36};
        case Material::Osmium: return {54.f,.72f,16.f,36};
        case Material::Lead: return {46.f,.72f,14.f,34};
        case Material::Sulfur: return {2.f,.68f,1.4f,30};
        case Material::Cryolite: return {1.8f,.72f,1.8f,30};
        case Material::MoltenIridium: return {45.f,.45f,.2f,0,.03f};
        case Material::MoltenOsmium: return {49.f,.45f,.2f,0,.03f};
        case Material::MoltenLead: return {42.f,.45f,.2f,0,.03f};
        case Material::MoltenSulfur: return {1.8f,.45f,.2f,0,.03f};
        case Material::Bremsstrahlite: return {1.8f,.72f,1.8f,30};
        case Material::Ice: return {.92f,.65f,1.2f,30};
        case Material::Carbon: return {1.6f,.7f,1.6f,32};
        case Material::Glass: case Material::Obsidian: return {1.8f,.7f,1.8f,30};
        case Material::FrozenOil: return {.75f,.5f,1.2f,30};
        case Material::Lava: return {1.65f,.45f,.2f,0,.03f};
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
        case Material::Iron:        return {3.30f, 0.85f, 5.00f, 38};
        case Material::Sand:        return {1.80f, 0.72f, 0.28f, 30};
        case Material::Clay:        return {2.10f, 0.65f, 0.35f, 90};
        case Material::Slurry:      return {1.40f, 0.55f, 0.20f, 9};
        case Material::Water:       return {1.00f, 0.48f, 0.28f, 0, 0.10f};
        // The debug solid is an immovable obstacle. Its density is descriptive
        // only: Simulation deliberately excludes it from density swapping.
        case Material::Grail:
        case Material::Adamantite: return {3.00f, 0.00f, 0.00f};
        case Material::Gold: return {5.0f,.72f,3.5f,35};
        case Material::Olivine: return {2.2f,.72f,3.6f,30};
        case Material::Basalt: return {1.8f,.72f,3.6f,34};
        case Material::Granite: return {1.8f,.72f,3.6f,27};
        case Material::Sandstone: return {1.8f,.72f,3.6f,28};
        case Material::Pumice: return {.8f,.62f,.2f,24};
        case Material::Quartz: return {1.8f,.7f,3.6f,30};
        case Material::Anar: return {.35f,.55f,.2f,30};
        case Material::Soil: return {1.45f,.58f,1.2f,38};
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
        case Material::Quake: return {4.20f, 0.80f, 0.12f, 25.0f};
        case Material::Thermite: return {2.90f, 0.76f, 2.50f, 34.0f};
        case Material::Frost: return {1.60f, 0.74f, 0.25f, 30.0f};
        case Material::Wood: return {0.70f, 0.70f, 1.60f, 34.0f};
        case Material::Platinum: return {2.75f, 0.72f, 3.50f, 35.0f};
        case Material::MoltenPlatinum: return {2.65f, 0.45f, 0.20f, 0.0f, 0.04f};
        case Material::GaseousPlatinum: return {0.32f, 0.35f, 0.0f, 0.0f, 0.0f};
        case Material::Nitroglycerin: return {1.60f, 0.45f, 0.25f, 0.0f, 0.04f};
        case Material::SulfuricAcid: return {1.84f, 0.44f, 0.22f, 0.0f, 0.04f};
        case Material::FrozenAcid: return {1.95f, 0.65f, 1.4f, 32.0f};
        case Material::GaseousAcid: return {0.28f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::Soap: return {0.96f, 0.45f, 0.24f, 0.0f, 0.05f};
        case Material::FrozenSoap: return {1.02f, 0.65f, 1.4f, 32.0f};
        case Material::GaseousSoap: return {0.14f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::Glue: return {1.18f, 0.42f, 0.35f, 0.0f, 0.04f};
        case Material::FrozenGlue: return {1.22f, 0.65f, 1.6f, 34.0f};
        case Material::Sponge: return {0.62f, 0.78f, 2.4f, 44.0f};
        case Material::Phosphor: return {1.15f, 0.72f, 0.55f, 34.0f};
        case Material::MoltenPhosphor: return {1.10f, 0.45f, 0.22f, 0.0f, 0.05f};
        case Material::Fuse: return {1.05f, 0.76f, 2.5f, 42.0f};
        case Material::Mirror: return {2.60f, 0.72f, 2.4f, 34.0f};
        case Material::MoltenMirror: return {2.50f, 0.45f, 0.22f, 0.0f, 0.05f};
        case Material::Mercury: return {8.00f, 0.46f, 0.22f, 0.0f, 0.05f};
        case Material::FrozenMercury: return {8.40f, 0.74f, 2.6f, 32.0f};
        case Material::GaseousMercury: return {0.42f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::Salt: return {2.16f, 0.70f, 1.8f, 34.0f};
        case Material::MoltenSalt: return {1.95f, 0.46f, 0.22f, 0.0f, 0.05f};
        case Material::GaseousSalt: return {0.26f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::Brine: return {1.22f, 0.45f, 0.24f, 0.0f, 0.04f};
        case Material::Leaf: return {0.65f, 0.78f, 2.4f, 44.0f};
        case Material::Rot: return {0.92f, 0.72f, 1.8f, 38.0f};
        case Material::GrassSeed: return {1.30f, 0.98f, 6.0f, 89.0f};
        case Material::TreeSeed: return {1.35f, 0.98f, 6.0f, 89.0f};
        case Material::Fungus: return {0.72f, 0.80f, 2.4f, 48.0f};
        case Material::KelpSeed: return {1.55f, 0.98f, 6.0f, 89.0f};
        case Material::Spore: return {1.28f, 0.98f, 6.0f, 89.0f};
        case Material::MossSeed: return {1.30f, 0.98f, 6.0f, 89.0f};
        case Material::MoldSpore: return {1.28f, 0.98f, 6.0f, 89.0f};
        case Material::Ethanol: return {0.79f, 0.48f, 0.20f, 0.0f, 0.06f};
        case Material::FrozenEthanol: return {0.92f, 0.68f, 1.4f, 34.0f};
        case Material::GaseousEthanol: return {0.16f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::YeastSpore: return {1.28f, 0.85f, 3.0f, 52.0f};
        case Material::MethanSpore: return {1.28f, 0.85f, 3.0f, 52.0f};
        case Material::ThermoSpore: return {1.30f, 0.85f, 3.0f, 52.0f};
        case Material::SerpSpore: return {1.30f, 0.88f, 3.5f, 58.0f};
        case Material::CarbSpore: return {1.30f, 0.88f, 3.5f, 58.0f};
        case Material::CryoSpore: return {1.28f, 0.85f, 3.0f, 52.0f};
        case Material::BurrowerEgg: return {1.32f, 0.96f, 5.5f, 89.0f};
        case Material::VineSeed: return {1.32f, 0.98f, 6.0f, 89.0f};
        case Material::CoreSpore: return {1.80f, 0.92f, 4.0f, 65.0f};
        case Material::Chronite: return {1.65f, 0.72f, 99.0f, 38.0f};
        case Material::BlackPetal: return {0.65f, 0.78f, 2.4f, 44.0f};
        case Material::WhitePetal: return {0.65f, 0.78f, 2.4f, 44.0f};
        case Material::BlackDaisySeed: return {1.30f, 0.98f, 6.0f, 89.0f};
        case Material::WhiteDaisySeed: return {1.30f, 0.98f, 6.0f, 89.0f};
        case Material::Rust: return {1.48f, 0.72f, 2.4f, 42.0f};
        case Material::RedFlowerSeed:
        case Material::OrangeFlowerSeed:
        case Material::YellowFlowerSeed:
        case Material::GreenFlowerSeed:
        case Material::BlueFlowerSeed:
        case Material::PurpleFlowerSeed: return {1.30f, 0.98f, 6.0f, 89.0f};
        case Material::FlowerPetal: return {0.65f, 0.78f, 2.4f, 44.0f};
        case Material::PodSeed: return {1.30f, 0.96f, 5.5f, 89.0f};
        case Material::FleshSeed: return {1.32f, 0.96f, 5.5f, 89.0f};
        case Material::CosmicDust: return {0.68f, 0.92f, 1.6f, 38.0f};
        case Material::Strangelet: return {1000.0f, 1.0f, 0.0f, 89.0f};
        case Material::Spaghetti:  return {0.92f, 0.65f, 2.4f, 44.0f};
        case Material::BlackHole:  return {1000.0f, 1.0f, 0.0f, 89.0f};
        case Material::WhiteHole:  return {1000.0f, 1.0f, 0.0f, 89.0f};
        case Material::Antisand:     return {1.62f, 0.72f, 0.8f, 34.0f};
        case Material::Antiwater:    return {1.00f, 0.45f, 0.16f, 0.0f, 0.10f};
        case Material::Antihydrogen: return {0.008f, 0.35f, 0.0f, 0.0f, 0.0f};
        case Material::VacuumSeed:   return {10.0f, 1.0f, 0.0f, 89.0f};
        case Material::Plastic: return {1.85f, 0.72f, 3.8f, 40.0f};
        case Material::Glitter: return {1.35f, 0.78f, 1.8f, 32.0f};
        case Material::BalloonSpore: return {1.28f, 0.92f, 4.5f, 89.0f};
        case Material::PlastSpore:   return {1.30f, 0.96f, 4.5f, 89.0f};
        case Material::Meat:         return {1.18f, 0.72f, 2.6f, 40.0f};
        case Material::Bone:         return {1.88f, 0.74f, 3.6f, 44.0f};
        case Material::Limestone:    return {2.55f, 0.72f, 2.8f, 36.0f};
        case Material::Plasma: return {0.015f, 0.55f, 0.0f, 0.0f, 0.0f};
        case Material::Ammonia: return {0.072f, 0.32f, 0.0f, 0.0f, 0.0f};
        case Material::Methane: return {0.068f, 0.32f, 0.0f, 0.0f, 0.0f};
        case Material::Chlorine: return {0.26f, 0.35f, 0.0f, 0.0f, 0.0f};
        case Material::Gallium: return {1.65f, 0.72f, 2.2f, 32.0f};
        case Material::Calorite: return {3.20f, 0.72f, 2.0f, 32.0f};
        case Material::Brimstone: return {1.85f, 0.72f, 100.0f, 34.0f};
        case Material::Dest:      return {2.80f, 0.82f, 0.15f, 26.0f};
        case Material::Fireworks: return {1.35f, 0.72f, 0.25f, 30.0f};
        case Material::ChaffBomb: return {1.30f, 0.72f, 1.60f, 30.0f};
        case Material::Chaff:     return {0.14f, 0.22f, 0.05f, 18.0f, 0.45f};
        case Material::Cluster:   return {1.80f, 0.74f, 0.25f, 30.0f};
        case Material::Flashbang: return {1.60f, 0.72f, 0.25f, 30.0f};
        case Material::Plutonium: return {3.30f, 0.74f, 100.0f, 34.0f};
        case Material::MoltenPlutonium: return {3.20f, 0.45f, 0.20f, 0.0f, 0.04f};
        case Material::GaseousPlutonium: return {0.36f, 0.35f, 0.0f, 0.0f, 0.0f};
        case Material::Neutronium: return {85.0f, 0.76f, 100.0f, 36.0f};
        case Material::Starstuff: return {34.0f, 0.72f, 0.25f, 0.0f, 0.02f};
        case Material::Coral: return {2.4f, 0.72f, 4.0f, 35.0f};
        case Material::CoralFragment: return {2.0f, 0.90f, 4.0f, 89.0f};
        case Material::Lightning:  return {0.02f, 0.30f, 0.0f, 0.0f, 0.0f};
        case Material::Fog:        return {0.095f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::Conduit:       return {3.40f, 0.80f, 18.0f, 38.0f};
        case Material::TeslaCoil:     return {4.20f, 0.80f, 20.0f, 38.0f};
        case Material::Battery:       return {2.80f, 0.78f, 16.0f, 36.0f};
        case Material::Electrode:     return {4.40f, 0.80f, 20.0f, 38.0f};
        case Material::PressurePlate: return {3.60f, 0.80f, 18.0f, 38.0f};
        case Material::Beacon:        return {3.20f, 0.80f, 18.0f, 38.0f};
        case Material::Emitter:       return {3.80f, 0.80f, 18.0f, 38.0f};
        case Material::SolarCell:     return {2.60f, 0.78f, 16.0f, 36.0f};
        case Material::TempSensor:    return {3.30f, 0.80f, 18.0f, 38.0f};
        case Material::Peltier:       return {3.70f, 0.80f, 18.0f, 38.0f};
        case Material::Thruster:      return {4.10f, 0.80f, 20.0f, 38.0f};
        case Material::Repeater:      return {3.50f, 0.80f, 18.0f, 38.0f};
        case Material::Sanctuary:     return {3.60f, 0.80f, 20.0f, 38.0f};
        case Material::Switch:        return {3.40f, 0.80f, 18.0f, 38.0f};
        case Material::MoltenGallium: return {1.70f, 0.45f, 0.20f, 0.0f, 0.05f};
        case Material::LiquidOxygen: return {1.14f, 0.48f, 0.24f, 0.0f, 0.08f};
        case Material::SolidOxygen: return {1.43f, 0.65f, 1.2f, 30.0f};
        case Material::LiquidNitrogen: return {0.81f, 0.48f, 0.24f, 0.0f, 0.08f};
        case Material::SolidNitrogen: return {1.03f, 0.65f, 1.2f, 30.0f};
        case Material::LiquidHydrogen: return {0.071f, 0.50f, 0.20f, 0.0f, 0.10f};
        case Material::SolidHydrogen: return {0.086f, 0.65f, 1.2f, 28.0f};
        case Material::LiquidCO2: return {1.10f, 0.48f, 0.24f, 0.0f, 0.08f};
        case Material::DryIce: return {1.56f, 0.65f, 1.4f, 32.0f};
        case Material::LiquidHelium: return {0.125f, 0.52f, 0.18f, 0.0f, 0.12f};
        case Material::SolidHelium: return {0.19f, 0.65f, 1.2f, 28.0f};
        case Material::LiquidAmmonia: return {0.68f, 0.48f, 0.24f, 0.0f, 0.09f};
        case Material::SolidAmmonia: return {0.82f, 0.65f, 1.2f, 30.0f};
        case Material::LiquidMethane: return {0.42f, 0.48f, 0.22f, 0.0f, 0.09f};
        case Material::SolidMethane: return {0.52f, 0.65f, 1.2f, 30.0f};
        case Material::LiquidChlorine: return {1.56f, 0.46f, 0.24f, 0.0f, 0.07f};
        case Material::SolidChlorine: return {2.03f, 0.65f, 1.4f, 30.0f};
        case Material::GaseousOil: return {0.18f, 0.32f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousSulfur: return {0.22f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousLead: return {0.55f, 0.36f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousGallium: return {0.25f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousGlass: case Material::GaseousQuartz: return {0.20f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousIron: return {0.21f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousGold: return {0.52f, 0.36f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousRock: case Material::GaseousClay: case Material::GaseousSlurry:
        case Material::GaseousPumice: return {0.20f, 0.34f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousCarbon: return {0.09f, 0.32f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousIridium: return {0.52f, 0.36f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousOsmium: return {0.54f, 0.36f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousAnar: return {0.04f, 0.35f, 0.0f, 0.0f, 0.0f};
        case Material::GaseousGrail: return {0.30f, 0.35f, 0.0f, 0.0f, 0.0f};
    }
    return {1.0f, 0.5f, 0.3f};
}

// Game-scaled gravitational/thermal mass per pixel. Non-gases use their
// density directly; gases use 0.60-1.10 mass/pixel while keeping their low
// buoyancy densities (0.01-0.26) for stratification and gentle gravity pull.
inline constexpr float defaultParticleMass(Material material) {
    if (!isGas(material)) return properties(material).density;
    switch (material) {
        case Material::Hydrogen:
        case Material::Antihydrogen:
        case Material::Fire:
        case Material::Plasma: return 0.60f;
        case Material::Helium: return 0.70f;
        case Material::Steam:
        case Material::Methane: return 0.78f;
        case Material::Smoke:
        case Material::Ammonia: return 0.80f;
        case Material::Nitrogen: return 0.86f;
        case Material::Oxygen: return 0.90f;
        case Material::CO2: return 1.00f;
        case Material::Chlorine: return 1.10f;
        default: {
            const float d = properties(material).density;
            const float m = 0.75f + d * 1.4f;
            return m < 0.75f ? 0.75f : (m > 1.15f ? 1.15f : m);
        }
    }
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
        case Material::Gallium: return {40.6f,.371f,29.8f,-274,Material::MoltenGallium};
        // Fantasy heat sink: permanently at absolute zero, without melting.
        case Material::Cryolite: return {20.f,.8f,10001,-274,{},{},-273.15f};
        // Radiogenic heat-source counterpart to Cryolite: gently self-heats toward 1600 C.
        case Material::Calorite: return {12.f,.9f,10001,-274,{},{},1600.f};
        // Episodic subsurface volcanic heat engine: dormant by default, wakes in coordinated pockets!
        case Material::Brimstone: return {24.f,.9f,10001,-274,{},{},20.f};
        case Material::Dest:      return {1.8f,.8f};
        case Material::Fireworks: return {1.2f,.8f};
        case Material::ChaffBomb: return {1.5f,.8f};
        case Material::Chaff:     return {18.f,.5f,1538,-274,Material::MoltenIron};
        case Material::Cluster:   return {1.5f,.8f};
        case Material::Flashbang: return {1.4f,.8f};
        case Material::Plutonium: return {22.f,.14f,640,-274,Material::MoltenPlutonium,{},20.f};
        case Material::MoltenPlutonium: return {18.f,.18f,3228,640,Material::GaseousPlutonium,Material::Plutonium,700.f};
        case Material::GaseousPlutonium: return {.08f,.18f,10001,3228,{},Material::MoltenPlutonium,3350.f};
        case Material::Neutronium: return {26.f,.25f,10001,-274,{},{},20.f};
        case Material::Starstuff: return {35.f,1.2f,10001,-274,{},{},1800.f};
        case Material::Coral: return {6.f,1.2f,10001,-274,{},{},1800.f};
        case Material::CoralFragment: return {4.f,1.0f,10001,-274,{},{},1800.f};
        case Material::Lightning:  return {1.0f,.5f,10001,-274,{},{},1800.f};
        case Material::Fog:        return {.04f,2.0f,100.f,0.f,Material::Steam,Material::Ice,20.f};
        case Material::MoltenIridium: return {100.f,.18f,4428,2446,Material::GaseousIridium,Material::Iridium,2500};
        case Material::MoltenOsmium: return {70.f,.18f,5012,3033,Material::GaseousOsmium,Material::Osmium,3100};
        case Material::MoltenLead: return {20.f,.16f,1749,327,Material::GaseousLead,Material::Lead,350};
        case Material::MoltenSulfur: return {.2f,.8f,445,115,Material::GaseousSulfur,Material::Sulfur,130};
        case Material::MoltenGallium: return {29.f,.40f,2400,29.8f,Material::GaseousGallium,Material::Gallium,45};
        case Material::Bremsstrahlite: return {2.f,.8f};
        case Material::Ice: return {2.2f,2.1f,0,-274,Material::Water,{},-10};
        case Material::FrozenOil: return {.2f,1.8f,-30,-274,Material::Oil,{},-40};
        case Material::Carbon: return {1.f,.7f,3550,-274,Material::MoltenCarbon};
        case Material::Meat: return {0.45f,3.2f,280,-274,Material::Carbon};
        case Material::Bone: return {0.65f,1.3f,650,-274,Material::Limestone};
        case Material::Limestone: return {1.2f,.9f,1300,-274,Material::Lava};
        case Material::Glass: case Material::Obsidian: return {1.f,.8f,1400,-274,Material::MoltenGlass};
        case Material::Lava: return {1.5f,1.2f,3000,1200,Material::GaseousRock,Material::Basalt,1300};
        case Material::MoltenIron: return {40.f,.8f,2862,1538,Material::GaseousIron,Material::Iron,1600};
        case Material::MoltenGold: return {100.f,.16f,2970,1064,Material::GaseousGold,Material::Gold,1100};
        case Material::MoltenGlass: return {1.f,1.f,2230,1400,Material::GaseousGlass,Material::Glass,1750};
        case Material::MoltenQuartz: return {2.f,1.f,2950,1710,Material::GaseousQuartz,Material::Quartz,1800};
        case Material::MoltenPumice: return {.4f,1.f,2900,1200,Material::GaseousPumice,Material::Pumice,1300};
        case Material::MoltenAnar: return {.3f,1.f,8000,6000,Material::GaseousAnar,Material::Anar,6100};
        case Material::MoltenCarbon: return {1.f,1.f,4827,3550,Material::GaseousCarbon,Material::Carbon,3600};
        case Material::MoltenClay: return {1.f,1.f,3000,1700,Material::GaseousClay,Material::Clay,1800};
        case Material::MoltenSlurry: return {1.f,1.f,2800,1200,Material::GaseousSlurry,Material::Slurry,1300};
        case Material::MoltenGrail: return {10.f,1.f,9500,9000,Material::GaseousGrail,Material::Grail,9100};
        case Material::Water: return {.6f,4.18f,100,0,Material::Steam,Material::Ice};
        case Material::Steam: return {.025f,2.0f,10001,100,{},Material::Water,120.f};
        case Material::Oxygen: return {.026f,.92f,10001,-183.f,{},Material::LiquidOxygen,20.f};
        case Material::LiquidOxygen: return {.15f,1.70f,-183.f,-218.8f,Material::Oxygen,Material::SolidOxygen,-195.f};
        case Material::SolidOxygen: return {.35f,1.25f,-218.8f,-274,Material::LiquidOxygen,{},-230.f};
        case Material::Nitrogen: return {.025f,1.04f,10001,-195.8f,{},Material::LiquidNitrogen,20.f};
        case Material::LiquidNitrogen: return {.14f,2.04f,-195.8f,-210.f,Material::Nitrogen,Material::SolidNitrogen,-200.f};
        case Material::SolidNitrogen: return {.30f,1.50f,-210.f,-274,Material::LiquidNitrogen,{},-225.f};
        case Material::Hydrogen: return {.18f,14.3f,10001,-252.9f,{},Material::LiquidHydrogen,20.f};
        case Material::LiquidHydrogen: return {.10f,9.67f,-252.9f,-259.2f,Material::Hydrogen,Material::SolidHydrogen,-256.f};
        case Material::SolidHydrogen: return {.25f,4.0f,-259.2f,-274,Material::LiquidHydrogen,{},-265.f};
        case Material::CO2: return {.016f,.84f,10001,-56.6f,{},Material::LiquidCO2,20.f};
        case Material::LiquidCO2: return {.10f,1.95f,-56.6f,-78.5f,Material::CO2,Material::DryIce,-65.f};
        case Material::DryIce: return {.25f,1.20f,-78.5f,-274,Material::LiquidCO2,{},-95.f};
        case Material::Helium: return {.15f,5.19f,10001,-268.9f,{},Material::LiquidHelium,20.f};
        case Material::LiquidHelium: return {.02f,4.5f,-268.9f,-272.2f,Material::Helium,Material::SolidHelium,-270.f};
        case Material::SolidHelium: return {.15f,2.5f,-272.2f,-274,Material::LiquidHelium,{},-273.f};
        case Material::Ammonia: return {.025f,2.10f,10001,-33.3f,{},Material::LiquidAmmonia,20.f};
        case Material::LiquidAmmonia: return {.50f,4.70f,-33.3f,-77.7f,Material::Ammonia,Material::SolidAmmonia,-50.f};
        case Material::SolidAmmonia: return {.90f,2.20f,-77.7f,-274,Material::LiquidAmmonia,{},-95.f};
        case Material::Methane: return {.033f,2.22f,10001,-161.5f,{},Material::LiquidMethane,20.f};
        case Material::LiquidMethane: return {.19f,3.48f,-161.5f,-182.5f,Material::Methane,Material::SolidMethane,-170.f};
        case Material::SolidMethane: return {.40f,2.10f,-182.5f,-274,Material::LiquidMethane,{},-195.f};
        case Material::Chlorine: return {.009f,.48f,10001,-34.0f,{},Material::LiquidChlorine,20.f};
        case Material::LiquidChlorine: return {.13f,.95f,-34.0f,-101.5f,Material::Chlorine,Material::SolidChlorine,-60.f};
        case Material::SolidChlorine: return {.50f,.60f,-101.5f,-274,Material::LiquidChlorine,{},-120.f};
        case Material::GaseousOil: return {.03f,1.8f,10001,300,{},Material::Oil,350};
        case Material::GaseousSulfur: return {.03f,.75f,10001,445,{},Material::MoltenSulfur,500};
        case Material::GaseousLead: return {.05f,.15f,10001,1749,{},Material::MoltenLead,1850};
        case Material::GaseousGallium: return {.06f,.35f,10001,2400,{},Material::MoltenGallium,2500};
        case Material::GaseousGlass: return {.04f,.9f,10001,2230,{},Material::MoltenGlass,2350};
        case Material::GaseousQuartz: return {.04f,.9f,10001,2950,{},Material::MoltenQuartz,3050};
        case Material::GaseousIron: return {.08f,.6f,10001,2862,{},Material::MoltenIron,2950};
        case Material::GaseousGold: return {.08f,.16f,10001,2970,{},Material::MoltenGold,3050};
        case Material::GaseousRock: return {.04f,1.0f,10001,3000,{},Material::Lava,3150};
        case Material::GaseousPumice: return {.04f,1.0f,10001,2900,{},Material::MoltenPumice,3000};
        case Material::GaseousClay: return {.04f,1.0f,10001,3000,{},Material::MoltenClay,3100};
        case Material::GaseousSlurry: return {.04f,1.0f,10001,2800,{},Material::MoltenSlurry,2900};
        case Material::GaseousCarbon: return {.06f,1.0f,10001,4827,{},Material::MoltenCarbon,4950};
        case Material::GaseousIridium: return {.08f,.18f,10001,4428,{},Material::MoltenIridium,4550};
        case Material::GaseousOsmium: return {.08f,.18f,10001,5012,{},Material::MoltenOsmium,5150};
        case Material::GaseousAnar: return {.05f,1.0f,10001,8000,{},Material::MoltenAnar,8150};
        case Material::GaseousGrail: return {.10f,1.0f,10001,9500,{},Material::MoltenGrail,9600};
        case Material::Fire: return {.45f,35.0f,7000.f,-274,Material::Plasma,{},900.f};
        case Material::Smoke: return {.03f,1.0f,10001,-274,{},{},180.f};
        case Material::Soot: return {.5f,.71f,3550,-274,Material::MoltenCarbon,{},20.f};
        case Material::Bomb: return {.4f,1.0f,10001,-274,{},{},20.f};
        case Material::Nova: return {.5f,1.0f,10001,-274,{},{},20.f};
        case Material::Quake: return {.5f,1.0f,10001,-274,{},{},20.f};
        case Material::Thermite: return {.8f,1.2f,10001,-274,{},{},20.f};
        case Material::Frost: return {.65f,1.8f,10001,-274,{},{},20.f};
        case Material::Wood: return {.08f,1.70f,500,-274,Material::Carbon,{},20.f};
        case Material::Platinum: return {71.6f,.133f,1768,-274,Material::MoltenPlatinum,{},20.f};
        case Material::MoltenPlatinum: return {55.f,.18f,3825,1768,Material::GaseousPlatinum,Material::Platinum,1850.f};
        case Material::GaseousPlatinum: return {.08f,.18f,10001,3825,{},Material::MoltenPlatinum,3950.f};
        case Material::Nitroglycerin: return {.12f,1.50f,10001,-274,{},{},20.f};
        case Material::SulfuricAcid: return {.35f,1.42f,337,-15,Material::GaseousAcid,Material::FrozenAcid,20.f};
        case Material::FrozenAcid: return {.55f,1.20f,-15,-274,Material::SulfuricAcid,{},-30.f};
        case Material::GaseousAcid: return {.03f,1.10f,10001,337,{},Material::SulfuricAcid,380.f};
        case Material::Soap: return {.45f,12.0f,180,-5,Material::GaseousSoap,Material::FrozenSoap,20.f};
        case Material::FrozenSoap: return {.75f,4.0f,-5,-274,Material::Soap,{},-20.f};
        case Material::GaseousSoap: return {.03f,3.0f,10001,180,{},Material::Soap,200.f};
        case Material::Glue: return {.25f,2.2f,100,-12,Material::Oil,Material::FrozenGlue,20.f};
        case Material::FrozenGlue: return {.45f,1.8f,-12,-274,Material::Glue,{},-25.f};
        case Material::Sponge: return {.18f,1.6f,320,-274,Material::Carbon,{},20.f};
        case Material::Phosphor: return {1.8f,.85f,1500,-274,Material::MoltenPhosphor,{},20.f};
        case Material::MoltenPhosphor: return {1.4f,.85f,3000,1500,Material::GaseousQuartz,Material::Phosphor,1600.f};
        case Material::Fuse: return {.22f,1.5f,320,-274,Material::Carbon,{},20.f};
        case Material::Mirror: return {3.5f,.75f,1450,-274,Material::MoltenMirror,{},20.f};
        case Material::MoltenMirror: return {2.5f,.80f,2900,1450,Material::GaseousGlass,Material::Mirror,1550.f};
        case Material::Mercury: return {8.3f,.14f,357,-39,Material::GaseousMercury,Material::FrozenMercury,20.f};
        case Material::FrozenMercury: return {12.0f,.14f,-39,-274,Material::Mercury,{},-60.f};
        case Material::GaseousMercury: return {.05f,.11f,10001,357,{},Material::Mercury,400.f};
        case Material::Salt: return {6.5f,.86f,801,-274,Material::MoltenSalt,{},20.f};
        case Material::MoltenSalt: return {3.0f,1.1f,1465,801,Material::GaseousSalt,Material::Salt,880.f};
        case Material::GaseousSalt: return {.04f,.80f,10001,1465,{},Material::MoltenSalt,1550.f};
        case Material::Brine: return {.58f,3.8f,105,-20,Material::Steam,Material::Ice,20.f};
        case Material::Leaf: return {.18f,1.7f,280,-274,Material::Carbon,{},20.f};
        case Material::Rot: return {.35f,1.8f,320,-274,Material::Carbon,{},20.f};
        case Material::GrassSeed: return {.25f,1.6f,280,-274,Material::Carbon,{},20.f};
        case Material::TreeSeed: return {.25f,1.7f,290,-274,Material::Carbon,{},20.f};
        case Material::Fungus: return {.20f,1.8f,285,-274,Material::Carbon,{},20.f};
        case Material::KelpSeed: return {.28f,1.8f,280,-274,Material::Carbon,{},20.f};
        case Material::Spore: return {.24f,1.6f,280,-274,Material::Carbon,{},20.f};
        case Material::MossSeed: return {.24f,1.6f,280,-274,Material::Carbon,{},20.f};
        case Material::MoldSpore: return {.24f,1.6f,290,-274,Material::Carbon,{},20.f};
        case Material::Ethanol: return {.17f,2.44f,78,-114,Material::GaseousEthanol,Material::FrozenEthanol,20.f};
        case Material::FrozenEthanol: return {.22f,1.9f,-114,-274,Material::Ethanol,{},-130.f};
        case Material::GaseousEthanol: return {.02f,1.6f,10001,78,{},Material::Ethanol,100.f};
        case Material::YeastSpore: return {.18f,1.5f,140,-180,Material::Carbon,Material::Ice,20.f};
        case Material::MethanSpore: return {.18f,1.5f,180,-210,Material::Carbon,Material::Ice,20.f};
        case Material::ThermoSpore: return {.22f,1.6f,450,-160,Material::Carbon,Material::Ice,20.f};
        case Material::SerpSpore: return {.22f,1.6f,320,-170,Material::Carbon,Material::Ice,20.f};
        case Material::CarbSpore: return {.22f,1.6f,360,-170,Material::Carbon,Material::Ice,20.f};
        case Material::CryoSpore: return {.18f,1.5f,240,-220,Material::Carbon,Material::Ice,20.f};
        case Material::BurrowerEgg: return {.24f,1.7f,220,-160,Material::Carbon,Material::Ice,20.f};
        case Material::VineSeed: return {.25f,1.7f,280,-180,Material::Carbon,Material::Ice,20.f};
        case Material::CoreSpore: return {.35f,1.5f,750,-160,Material::Carbon,Material::Ice,20.f};
        case Material::Chronite: return {1.2f,1.2f,6000,-274,{},{},20.f};
        case Material::BlackPetal: return {40.f,1.5f,450,-274,Material::Carbon,{},20.f};
        case Material::WhitePetal: return {40.f,1.5f,450,-274,Material::Carbon,{},20.f};
        case Material::BlackDaisySeed: return {.25f,1.6f,280,-180,Material::Carbon,Material::Ice,20.f};
        case Material::WhiteDaisySeed: return {.25f,1.6f,280,-180,Material::Carbon,Material::Ice,20.f};
        case Material::Rust: return {3.5f,.65f,1565,-274,Material::MoltenIron,{},20.f};
        case Material::RedFlowerSeed:
        case Material::OrangeFlowerSeed:
        case Material::YellowFlowerSeed:
        case Material::GreenFlowerSeed:
        case Material::BlueFlowerSeed: return {.25f,1.6f,280,-180,Material::Carbon,Material::Ice,20.f};
        case Material::PurpleFlowerSeed: return {.25f,1.6f,240,-240,Material::Carbon,Material::Ice,20.f};
        case Material::FlowerPetal: return {1.8f,1.5f,340,-274,Material::Carbon,{},20.f};
        case Material::PodSeed: return {.25f,1.6f,280,-200,Material::Carbon,Material::Ice,20.f};
        case Material::FleshSeed: return {.25f,1.6f,280,-200,Material::Carbon,Material::Ice,20.f};
        case Material::CosmicDust: return {.40f,0.9f,1600,-274,Material::MoltenGlass,{},20.f};
        case Material::Strangelet: return {.05f,1.0f,1e9f,-1e9f,{},{},20.f};
        case Material::Spaghetti:  return {.25f,1.7f,260,-274,Material::Carbon,{},20.f};
        case Material::BlackHole:  return {.01f,1.0f,1e9f,-1e9f,{},{},20.f};
        case Material::WhiteHole:  return {.01f,1.0f,1e9f,-1e9f,{},{},20.f};
        case Material::Antisand:     return {2.0f,.83f,1e9f,-274,{},{},20.f};
        case Material::Antiwater:    return {.60f,4.18f,10001,-274,{},{},20.f};
        case Material::Antihydrogen: return {.18f,14.3f,10001,-274,{},{},20.f};
        case Material::VacuumSeed:   return {.01f,1.0f,1e9f,-1e9f,{},{},20.f};
        case Material::Plastic: return {.22f,1.7f,260,-274,Material::Oil,{},20.f};
        case Material::Glitter: return {1.2f,1.1f,650,-274,Material::MoltenGlass,{},20.f};
        case Material::BalloonSpore: return {.22f,1.6f,240,-220,Material::Carbon,Material::Ice,20.f};
        case Material::PlastSpore:   return {.22f,1.6f,210,-190,Material::Carbon,Material::Ice,20.f};
        case Material::Plasma: return {.80f,60.0f,10001,-274,{},{},8000.f};
        case Material::Oil: return {.15f,1.9f,300,-30,Material::GaseousOil,Material::FrozenOil};
        case Material::Iron: return {80.f,.45f,1538,-274,Material::MoltenIron};
        case Material::Conduit: return {95.f,.42f,1450,-274,Material::MoltenIron,{},20.f};
        case Material::TeslaCoil: return {110.f,.45f,1800,-274,Material::MoltenIron,{},20.f};
        case Material::Battery: return {18.f,.90f,380,-274,Material::SulfuricAcid,{},20.f};
        case Material::Electrode: return {120.f,.45f,2200,-274,Material::MoltenIron,{},20.f};
        case Material::PressurePlate: return {65.f,.50f,1450,-274,Material::MoltenIron,{},20.f};
        case Material::Beacon: return {55.f,.55f,1350,-274,Material::MoltenIron,{},20.f};
        case Material::Emitter: return {75.f,.50f,1600,-274,Material::MoltenIron,{},20.f};
        case Material::SolarCell: return {45.f,.70f,1400,-274,Material::MoltenGlass,{},20.f};
        case Material::TempSensor: return {60.f,.55f,1500,-274,Material::MoltenIron,{},20.f};
        case Material::Peltier: return {85.f,.55f,1650,-274,Material::MoltenIron,{},20.f};
        case Material::Thruster: return {95.f,.48f,1850,-274,Material::MoltenIron,{},20.f};
        case Material::Repeater: return {90.f,.45f,1500,-274,Material::MoltenIron,{},20.f};
        case Material::Sanctuary: return {75.f,.45f,1750,-274,Material::MoltenPlatinum,{},20.f};
        case Material::Switch: return {85.f,.45f,1450,-274,Material::MoltenIron,{},20.f};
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
        case Material::Ethanol: return {.82f,.04f};
        case Material::Soap: return {.72f,.12f};
        case Material::Glue: return {.58f,.10f};
        case Material::Brine: return {.78f,.05f};
        case Material::Salt: return {.45f,.22f};
        case Material::Mercury: return {0.f,.82f};
        case Material::Mirror: return {0.f,.98f};
        case Material::WhitePetal: return {0.f,.95f};
        case Material::BlackPetal: return {0.f,.00f};
        case Material::SulfuricAcid: return {.65f,.06f};
        case Material::Oil: return {.7f,.04f};
        case Material::Ice: return {.7f,.1f};
        case Material::Glass: case Material::MoltenGlass: return {.9f,.04f};
        case Material::Quartz: return {.8f,.1f};
        case Material::Adamantite: return {0.f,.85f};
        case Material::Steam: return {.85f,.08f};
        case Material::Smoke: return {.55f,.15f};
        case Material::Fire: return {.90f,.02f};
        case Material::Plasma: return {.92f,.02f};
        case Material::LiquidOxygen: case Material::LiquidNitrogen:
        case Material::LiquidHydrogen: case Material::LiquidCO2:
        case Material::LiquidHelium: case Material::LiquidAmmonia:
        case Material::LiquidMethane: return {.80f,.04f};
        case Material::LiquidChlorine: return {.65f,.06f};
        case Material::Chlorine: return {.88f,.05f};
        case Material::Oxygen: case Material::Nitrogen: case Material::Hydrogen:
        case Material::CO2: case Material::Helium:
        case Material::Ammonia: case Material::Methane: return {.97f,.01f};
        default: return isGas(m) ? OpticalProperties{.80f,.08f} : OpticalProperties{0.f,0.f};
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
    int heatDeadbandMilli = 50; // minimum temperature difference (mC) to conduct in scheduled pass
    int impactHeating = 1500; // game energy per reduced mass and (cell/tick)^2
    int pressureCoupling = 100; // % strength of blast pressure/airflow pushing powders and liquids
    int surfaceCoolingRadius = 0; // 0 = 1-px skin emission; >0 = draw photon energy from warmer neighbors within radius
    int trappedSubsurfacePressure = 0; // 0 = normal dissipation; 1 = confined solid/liquid pressure builds until venting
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

inline constexpr bool isPowderMaterial(Material m) {
    return m != Material{} && !isSolid(m) && !isLiquid(m) && !isGas(m);
}

inline constexpr bool isSeedMaterial(Material m) {
    switch (m) {
        case Material::GrassSeed:
        case Material::TreeSeed:
        case Material::KelpSeed:
        case Material::Spore:
        case Material::MossSeed:
        case Material::MoldSpore:
        case Material::YeastSpore:
        case Material::MethanSpore:
        case Material::ThermoSpore:
        case Material::SerpSpore:
        case Material::CarbSpore:
        case Material::CryoSpore:
        case Material::BurrowerEgg:
        case Material::VineSeed:
        case Material::CoreSpore:
        case Material::BlackDaisySeed:
        case Material::WhiteDaisySeed:
        case Material::RedFlowerSeed:
        case Material::OrangeFlowerSeed:
        case Material::YellowFlowerSeed:
        case Material::GreenFlowerSeed:
        case Material::BlueFlowerSeed:
        case Material::PurpleFlowerSeed:
        case Material::PodSeed:
        case Material::FleshSeed:
        case Material::BalloonSpore:
        case Material::PlastSpore:
        case Material::CoralFragment:
            return true;
        default:
            return false;
    }
}

inline constexpr bool isFuseable(Material m) {
    if (!isPowderMaterial(m) || isSeedMaterial(m)) return false;
    switch (m) {
        case Material::Bomb:
        case Material::Nova:
        case Material::Quake:
        case Material::Frost:
        case Material::BlackHole:
        case Material::WhiteHole:
        case Material::VacuumSeed:
        case Material::Lightning:
            return false;
        default:
            return true;
    }
}

// Surface-tension membrane parameters (used for whimsical Soap bubbles now,
// and phospholipid membranes around macrobacteria in future updates).
struct SurfaceTensionProperties {
    bool enabled = false;
    float strength = 1.0f;          // Scales preferred bubble radius and durability
    int minRadius = 5;
    int maxRadius = 13;
    bool canEncloseEmpty = true;    // True for soap bubbles; false for full-interior membranes
    bool buoyant = true;            // Gently floats/drifts in atmospheres and space
    float popPressure = 28.0f;      // Blast pressure magnitude that pops the membrane
    std::uint16_t spontaneousPerMille = 18; // Spontaneous nucleation tendency
};

inline constexpr SurfaceTensionProperties surfaceTensionProperties(Material m) {
    switch (m) {
        case Material::Soap:
            return {true, 1.0f, 5, 13, true, true, 28.0f, 18};
        default:
            return {};
    }
}

// Blast-pressure fracture threshold for fused solid clusters.
inline constexpr float fractureStrength(Material m) {
    switch (m) {
        case Material::Glass: case Material::Ice: case Material::DryIce:
        case Material::Pumice: case Material::Soot: case Material::Sulfur:
        case Material::SolidNitrogen: case Material::SolidOxygen:
        case Material::SolidHydrogen: case Material::SolidHelium:
        case Material::SolidMethane: case Material::SolidAmmonia:
        case Material::SolidChlorine: case Material::FrozenOil:
            return 22.0f;
        case Material::Sand: case Material::Soil: case Material::Slurry:
        case Material::Sandstone: case Material::Clay: case Material::Wood:
            return 36.0f;
        case Material::Obsidian: case Material::Quartz: case Material::Carbon:
        case Material::Granite: case Material::Basalt: case Material::Olivine:
        case Material::Anar: case Material::Cryolite: case Material::Calorite:
        case Material::Bremsstrahlite: case Material::Thermite:
            return 58.0f;
        case Material::Brimstone:
            return 180.0f;
        case Material::Iron: case Material::Gold: case Material::Lead:
        case Material::Gallium: case Material::Iridium: case Material::Osmium:
        case Material::Platinum: case Material::Plutonium:
            return 95.0f;
        case Material::Neutronium:
            return 30.0f;
        case Material::Conduit:
            return 90.0f;
        case Material::TeslaCoil:
        case Material::Electrode:
        case Material::Thruster:
            return 220.0f;
        case Material::PressurePlate:
        case Material::Beacon:
        case Material::Emitter:
        case Material::SolarCell:
        case Material::TempSensor:
        case Material::Peltier:
        case Material::Repeater:
        case Material::Switch:
            return 120.0f;
        case Material::Sanctuary:
            return 160.0f;
        case Material::Battery:
            return 55.0f;
        default:
            return 42.0f;
    }
}

inline constexpr bool isElectronicsMaterial(Material m) {
    return m == Material::Conduit || m == Material::TeslaCoil || m == Material::Battery ||
           m == Material::Electrode || m == Material::PressurePlate || m == Material::Beacon ||
           m == Material::Emitter || m == Material::SolarCell || m == Material::TempSensor ||
           m == Material::Peltier || m == Material::Thruster || m == Material::Repeater ||
           m == Material::Sanctuary || m == Material::Switch;
}

// Electrical resistance per conductive pixel (0.0f = non-conductive insulator).
// Moving through a pixel subtracts resistance (scaled by 1.414 on diagonals) from Spark strength
// and imparts mild Joule heating proportional to resistance.
inline constexpr float sparkResistance(Material m) {
    switch (m) {
        case Material::Conduit:
            return 0.5f;
        case Material::Gold:
        case Material::MoltenGold:
        case Material::Platinum:
        case Material::MoltenPlatinum:
        case Material::TeslaCoil:
        case Material::Battery:
        case Material::Electrode:
        case Material::PressurePlate:
        case Material::Beacon:
        case Material::Emitter:
        case Material::SolarCell:
        case Material::TempSensor:
        case Material::Peltier:
        case Material::Thruster:
        case Material::Repeater:
        case Material::Sanctuary:
        case Material::Switch:
        case Material::Starstuff:
            return 1.0f;
        case Material::Iron:
        case Material::MoltenIron:
        case Material::Mercury:
        case Material::FrozenMercury:
        case Material::Gallium:
        case Material::MoltenGallium:
            return 2.0f;
        case Material::Lead:
        case Material::MoltenLead:
        case Material::Iridium:
        case Material::MoltenIridium:
        case Material::Osmium:
        case Material::MoltenOsmium:
        case Material::Plutonium:
            return 2.5f;
        case Material::Brine:
        case Material::SulfuricAcid:
        case Material::Carbon:
        case Material::Chaff:
        case Material::Rust:
            return 3.5f;
        default:
            return 0.0f;
    }
}

inline constexpr bool isConductive(Material m) {
    return sparkResistance(m) > 0.0f;
}

// Conduit (insulated wire) only conducts to itself and other Electronics elements,
// never shorting into adjacent Iron/Gold/Brine/etc.
// Switch ONLY conducts signal to/from Conduit and Switch (and only when enabled, checked in updateSparks);
// fused Iron and fused Rust act as Switch ON/OFF control inputs rather than signal conductors.
inline constexpr bool canSparkConduct(Material from, Material to) {
    if (!isConductive(from) || !isConductive(to)) return false;
    if (from == Material::Switch) return to == Material::Switch || to == Material::Conduit;
    if (to == Material::Switch) return from == Material::Switch || from == Material::Conduit;
    if (from == Material::Conduit) return isElectronicsMaterial(to);
    if (to == Material::Conduit) return isElectronicsMaterial(from);
    return true;
}

inline int clampLiquidSearchDistance(int distance) {
    return std::clamp(distance, 0, MaxLiquidSearchDistance);
}

// Smooth perceptual color sort key in [0, 1000] for VacuumColorSort:
// dark neutrals -> [0, 100), chromatic rainbow by HSV hue -> [100, 900), light neutrals -> [900, 1000].
inline constexpr float materialColorSortKey(Material m) {
    auto rgbKey = [](int r, int g, int b) constexpr -> float {
        const float rf = float(r) / 255.0f;
        const float gf = float(g) / 255.0f;
        const float bf = float(b) / 255.0f;
        const float cmax = std::max({rf, gf, bf});
        const float cmin = std::min({rf, gf, bf});
        const float d = cmax - cmin;
        const float sat = (cmax > 1e-4f) ? (d / cmax) : 0.0f;
        if (sat < 0.14f) {
            return (cmax < 0.5f) ? (cmax * 190.0f) : (900.0f + (cmax - 0.5f) * 200.0f);
        }
        float h = 0.0f;
        if (d > 1e-4f) {
            if (cmax == rf) {
                h = (gf - bf) / d;
                if (h < 0.0f) h += 6.0f;
            } else if (cmax == gf) {
                h = (bf - rf) / d + 2.0f;
            } else {
                h = (rf - gf) / d + 4.0f;
            }
        }
        return 100.0f + (h / 6.0f) * 800.0f;
    };
    switch (m) {
        // Dark neutrals & blacks
        case Material::Soot: case Material::Obsidian: case Material::FrozenOil:
        case Material::Oil: case Material::BlackPetal: case Material::BlackDaisySeed:
            return rgbKey(32, 30, 36);
        case Material::Carbon: case Material::Basalt:
            return rgbKey(56, 56, 62);
        case Material::Lead: case Material::Iron:
            return rgbKey(88, 92, 102);
        case Material::Plutonium:
            return rgbKey(48, 168, 152);
        case Material::Neutronium:
            return rgbKey(155, 215, 255);
        case Material::Lightning:
            return rgbKey(235, 248, 255);
        case Material::Fog:
            return rgbKey(228, 236, 246);
        case Material::Granite: case Material::Pumice: case Material::CosmicDust:
            return rgbKey(132, 134, 140);
        case Material::Glass: case Material::Quartz: case Material::Mirror:
        case Material::Mercury: case Material::FrozenMercury: case Material::Platinum:
        case Material::Anar:
            return rgbKey(208, 214, 224);
        case Material::Salt: case Material::DryIce: case Material::Bone:
        case Material::WhitePetal: case Material::WhiteDaisySeed: case Material::Soap:
        case Material::FrozenSoap:
            return rgbKey(242, 240, 232);
        // Reds & pinks
        case Material::Calorite: case Material::Quake: case Material::Rust:
        case Material::RedFlowerSeed: case Material::Lava:
        case Material::Meat: case Material::MoltenIron: case Material::MoltenLead:
            return rgbKey(214, 58, 42);
        case Material::FlowerPetal: case Material::FleshSeed:
        case Material::BurrowerEgg: case Material::CoreSpore:
        case Material::Dest:
            return rgbKey(230, 96, 138);
        // Oranges & browns
        case Material::Soil: case Material::Wood: case Material::Clay: case Material::Slurry:
        case Material::Rot: case Material::Thermite: case Material::OrangeFlowerSeed:
        case Material::TreeSeed: case Material::MethanSpore:
        case Material::ThermoSpore: case Material::Fuse: case Material::Brimstone:
        case Material::Fireworks: case Material::Cluster:
            return rgbKey(196, 118, 48);
        // Yellows & golds
        case Material::Sand: case Material::Sandstone: case Material::Gold:
        case Material::MoltenGold: case Material::Sulfur: case Material::MoltenSulfur:
        case Material::Bomb: case Material::Glue: case Material::FrozenGlue:
        case Material::Sponge: case Material::YellowFlowerSeed:
        case Material::Spaghetti: case Material::Fungus: case Material::YeastSpore:
        case Material::Starstuff: case Material::Coral: case Material::CoralFragment:
            return rgbKey(232, 204, 62);
        // Greens
        case Material::Leaf: case Material::Olivine: case Material::GrassSeed:
        case Material::MossSeed: case Material::KelpSeed: case Material::VineSeed:
        case Material::GreenFlowerSeed: case Material::SulfuricAcid:
        case Material::FrozenAcid: case Material::Nitroglycerin: case Material::Phosphor:
        case Material::MoltenPhosphor: case Material::Bremsstrahlite: case Material::Strangelet:
        case Material::Gallium: case Material::MoltenGallium: case Material::MoldSpore:
        case Material::SerpSpore: case Material::PodSeed: case Material::BalloonSpore:
        case Material::PlastSpore:
            return rgbKey(76, 198, 72);
        // Cyans & light blues
        case Material::Ice: case Material::Cryolite: case Material::Frost:
        case Material::Brine: case Material::Ethanol: case Material::FrozenEthanol:
        case Material::CryoSpore: case Material::Grail: case Material::MoltenGrail:
            return rgbKey(72, 206, 232);
        // Blues
        case Material::Water: case Material::BlueFlowerSeed:
        case Material::Osmium: case Material::Chronite: case Material::Antisand:
            return rgbKey(52, 112, 234);
        // Purples & magentas
        case Material::Nova: case Material::PurpleFlowerSeed:
        case Material::Spore: case Material::Iridium: case Material::MoltenIridium:
        case Material::Glitter: case Material::Plastic: case Material::Antiwater:
        case Material::Antihydrogen:
            return rgbKey(178, 72, 228);
        default:
            return 100.0f + float((static_cast<int>(m) * 47) % 800);
    }
}

// Unified compile-time material metadata table (O(1) lookup, single source of truth for
// phase, physics, thermal, optical, fracture, electrical, and hazard traits).
enum class MaterialPhase : std::uint8_t {
    Empty  = 0,
    Solid  = 1,
    Powder = 2,
    Liquid = 3,
    Gas    = 4
};

struct MaterialMeta {
    MaterialPhase phase = MaterialPhase::Empty;
    MaterialProperties phys{};
    ThermalProperties thermal{};
    OpticalProperties optical{};
    float fracture = 42.0f;
    float sparkRes = 0.0f;
    float colorSortKey = 0.0f;
    bool isSeed = false;
    bool isFuseableFlag = false;
    bool isElectronics = false;
    bool isGasGiant = false;
    bool isFuseableBomb = false;
    bool isHazard = false;
    bool isAnti = false;
    bool repelledGravity = false;
};

inline constexpr int MaterialTableOffset = -MinMaterialId;
inline constexpr int MaterialTableSize   = MaterialCount + MaterialTableOffset;

inline constexpr MaterialMeta buildMaterialMeta(Material m) {
    MaterialMeta meta{};
    if (m == Material{}) return meta;
    if (isSolid(m)) meta.phase = MaterialPhase::Solid;
    else if (isGas(m)) meta.phase = MaterialPhase::Gas;
    else if (isLiquid(m)) meta.phase = MaterialPhase::Liquid;
    else meta.phase = MaterialPhase::Powder;
    meta.phys            = properties(m);
    meta.thermal         = thermalProperties(m);
    meta.optical         = opticalProperties(m);
    meta.fracture        = fractureStrength(m);
    meta.sparkRes        = sparkResistance(m);
    meta.colorSortKey    = materialColorSortKey(m);
    meta.isSeed          = isSeedMaterial(m);
    meta.isFuseableFlag  = isFuseable(m);
    meta.isElectronics   = isElectronicsMaterial(m);
    meta.isGasGiant      = isGasGiantGas(m);
    meta.isFuseableBomb  = isFuseableExplosive(m);
    meta.isHazard        = isHazardElement(m);
    meta.isAnti          = isAntimatter(m);
    meta.repelledGravity = repelledByGravity(m);
    return meta;
}

inline constexpr std::array<MaterialMeta, MaterialTableSize> MaterialRegistry = [] {
    std::array<MaterialMeta, MaterialTableSize> t{};
    for (int i = 0; i < MaterialTableSize; ++i) {
        t[static_cast<std::size_t>(i)] = buildMaterialMeta(static_cast<Material>(i - MaterialTableOffset));
    }
    return t;
}();

inline constexpr const MaterialMeta& materialMeta(Material m) {
    const int idx = materialId(m) + MaterialTableOffset;
    if (idx < 0 || idx >= MaterialTableSize) return MaterialRegistry[MaterialTableOffset];
    return MaterialRegistry[static_cast<std::size_t>(idx)];
}

// Compile-time consistency checks over the unified MaterialRegistry.
inline constexpr bool validateMaterialRegistry() {
    for (int i = 0; i < MaterialTableSize; ++i) {
        const auto m = static_cast<Material>(i - MaterialTableOffset);
        if (m == Material{}) continue;
        const auto& meta = MaterialRegistry[static_cast<std::size_t>(i)];
        if (meta.phys.density <= 0.0f) return false;
        if (meta.thermal.specificHeat <= 0.0f) return false;
        if (meta.isSeed && meta.isFuseableFlag) return false;
        if (meta.isElectronics && !meta.isFuseableFlag) return false;
        if (meta.isGasGiant && meta.phase != MaterialPhase::Gas) return false;
    }
    return true;
}
static_assert(validateMaterialRegistry(), "MaterialRegistry invariant violation in Types.hpp");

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
