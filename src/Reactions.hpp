#pragma once

#include "Types.hpp"

#include <cstddef>
#include <cstdint>

namespace sim {

// Named reaction IDs for countdown/event-triggered rules (including future
// life/organism events via Simulation::triggerReaction).
enum ReactionId : std::int16_t {
    RxNone = -1,
    // Event-only / countdown transformations:
    RxFireDecaySmoke   = 0,  // 50% Smoke, 50% vanish
    RxFireDecaySteam   = 1,  // 100% Steam (from H2 + O2 combustion)
    RxFireDecayWood    = 2,  // 75% CO2, 25% Steam (from Wood combustion)
    RxFireDecayOil     = 3,  // 65% Smoke, 35% CO2 (from Oil combustion)
    RxFireDecayMethane = 4,  // 50% CO2, 50% Steam (from Methane combustion)
    RxFireDecayCO2     = 5,  // 100% CO2 (from Carbon/Soot ember combustion)
    RxFireDecaySulfur  = 6,  // 100% Smoke (from Sulfur combustion)
    RxFireDecayNitrogen = 7, // 100% Nitrogen (from Ammonia + Oxygen combustion)
    RxFireDecayWater   = 8,  // 100% Water (from Ammonia + Oxygen combustion)
    RxSmokeDecay       = 9,  // 95% CO2, 5% Soot
    RxPlasmaDecay      = 10, // vanish
    RxCometTailDecay   = 11, // vanish (ephemeral comet tail)
    RxThermiteBurn     = 12, // Thermite tunneling burn -> MoltenIron
    RxNitroDetonate    = 13, // Nitroglycerin rapid burn -> Fire + pressure
    // Combustion & explosives:
    RxHydrogenBurn     = 14, // Fire/Plasma + H2 + O2 -> Steam
    RxMethaneBurn      = 15, // Fire/Plasma + CH4 + O2 -> CO2/Steam + pressure
    RxAmmoniaBurn      = 16, // Fire/Plasma + NH3(any phase) + O2(any phase) -> N2 + Water + heat
    RxSulfurAcidBurn   = 17, // Sulfur + Fire/Plasma + H2 -> SulfuricAcid + Steam
    RxSulfurFireBurn   = 18, // Fire/Plasma + Sulfur + O2 -> Smoke
    RxSulfurAutoIgnite = 19, // Sulfur (>=250 C) + O2 -> Fire(->Smoke)
    RxWoodFireBurn     = 20, // Fire/Plasma + Wood + O2 -> CO2/Steam
    RxWoodAutoIgnite   = 21, // Wood (>=320 C) + O2 -> CO2/Steam
    RxOilFireBurn      = 22, // Fire/Plasma + Oil + O2 -> Smoke/CO2
    RxCarbonFireBurn   = 23, // Fire/Plasma + Carbon + O2 -> slow CO2 ember
    RxSootFireBurn     = 24, // Fire/Plasma + Soot + O2 -> slow CO2 ember
    RxNitroFire        = 25, // Nitroglycerin + Fire/Plasma -> rapid chain burn
    RxNitroHeat        = 26, // Nitroglycerin (>=210 C) -> rapid chain burn
    RxThermiteFire     = 27, // Thermite + Fire/Plasma -> whole-mass tunneling burn
    RxThermiteHeat     = 28, // Thermite (>=550 C) -> whole-mass tunneling burn
    // Slurry, corrosion & weathering:
    RxWaterClaySlurry  = 29, // Clay + Water -> Slurry
    RxHotSandSlurry    = 30, // Sand (>=80 C) + Water -> Slurry
    RxHotSoilSlurry    = 31, // Soil (>=80 C) + Water -> Slurry
    RxWaterSootSlurry  = 32, // Soot + Water -> Slurry
    RxChlorineIron     = 33, // Chlorine + Iron -> rust (Soil)
    RxCarbonateBasalt  = 34, // CO2 + Water + Basalt -> Sandstone (CO2 sequestered)
    RxCarbonateOlivine = 35, // CO2 + Water + Olivine -> Sandstone (CO2 sequestered)
    // Platinum catalysis:
    RxPlatinumOilCat   = 36, // Platinum + Oil + O2 -> CO2 + CO2
    RxPlatinumAcidCat  = 37, // Platinum + Sulfur + H2 -> SulfuricAcid + Water
    RxPlatinumRock1    = 38, // Platinum + Sandstone -> Granite
    RxPlatinumRock2    = 39, // Platinum + Granite -> Basalt
    RxPlatinumRock3    = 40, // Platinum + Basalt -> Olivine
    RxPlatinumRock4    = 41, // Platinum + Olivine -> Pumice
    RxPlatinumRock5    = 42, // Platinum + Pumice -> Sandstone
    RxPlatinumSabatier = 43, // Platinum + CO2 + H2 -> Methane + Water
    RxPlatinumHaber    = 44, // Platinum + N2 + H2 -> Ammonia + Ammonia
    RxPlatinumSplit    = 45, // Platinum (>=400 C) + Steam + Steam -> H2 + O2
    RxPlatinumAlchemy  = 46, // Platinum (>=300 C) + Lead -> Gold
    // Sulfuric acid corrosion (each consumes 1 charge; exhausted -> Sulfur):
    RxAcidWood         = 47, // Acid + Wood -> Carbon
    RxAcidIron         = 48, // Acid + Iron -> 70% Soil / 30% Hydrogen
    RxAcidLead         = 49, // Acid + Lead -> 50% Soil / 50% Hydrogen
    RxAcidGallium      = 50, // Acid + Gallium -> 50% Soil / 50% Hydrogen
    RxAcidSandstone    = 51, // Acid + Sandstone -> 65% Sand / 35% CO2
    RxAcidGranite      = 52, // Acid + Granite -> 65% Sand / 35% CO2
    RxAcidBasalt       = 53, // Acid + Basalt -> 65% Sand / 35% CO2
    RxAcidOlivine      = 54, // Acid + Olivine -> 65% Sand / 35% CO2
    RxAcidPumice       = 55, // Acid + Pumice -> 65% Sand / 35% CO2
    RxAcidClay         = 56, // Acid + Clay -> 65% Sand / 35% CO2
    RxAcidSoil         = 57, // Acid + Soil -> 50% CO2 / 50% Water
    RxAcidSlurry       = 58, // Acid + Slurry -> 50% CO2 / 50% Water
    RxAcidIce          = 59, // Acid + Ice -> Water
    RxAcidOil          = 60, // Acid + Oil -> 60% Carbon / 40% Smoke
    // Exotic: Molten Gallium liquid-metal embrittlement, Glue solid fusion, Fuse & Salt/Brine:
    RxGalliumEmbrittle = 61, // MoltenGallium + AnyFusedSolid -> detach into powder
    RxGlueFuse         = 62, // Glue + AnyUnfusedFuseable -> fuse into solid cluster (consumes charge -> vanish)
    RxFuseBurn         = 63, // Fuse countdown -> Fire spark (slow steady burn)
    RxFuseFire         = 64, // Fuse + Fire/Plasma -> ignite slow burn
    RxFuseHeat         = 65, // Fuse (>=260 C) -> ignite slow burn
    RxSaltWater        = 66, // Salt + Water -> Brine + Brine
    RxSaltIce          = 67, // Salt + Ice -> Brine + Brine (melts ice!)
    // Organics & Life:
    RxLeafRot          = 68, // Non-living Leaf decay countdown -> Rot
    RxLeafFireBurn     = 69, // Fire/Plasma + Leaf + O2 -> Fire(->CO2/Steam)
    RxLeafAutoIgnite   = 70, // Leaf (>=280 C) + O2 -> Fire(->CO2/Steam)
    RxRotToSoil        = 71, // Rot decomposition countdown -> Soil
    RxFungusFireBurn   = 72, // Fire/Plasma + Fungus + O2 -> Fire(->CO2/Steam)
    RxFungusAutoIgnite = 73, // Fungus (>=285 C) + O2 -> Fire(->CO2/Steam)
    RxEthanolFireBurn  = 74, // Fire/Plasma + Ethanol + O2 -> Fire(->CO2/Steam)
    RxEthanolAutoIgnite= 75, // Ethanol (>=365 C) + O2 -> Fire(->CO2/Steam)
    RxGasEthanolBurn   = 76, // Fire/Plasma + GaseousEthanol + O2 -> Fire(->CO2/Steam)
    RxYeastSporeBurn   = 77, // Fire/Plasma + YeastSpore -> Carbon/Fire (destroys spore)
    RxIronRustWater    = 78, // Iron + Water -> Rust (slow corrosion, Water kept)
    RxIronRustChlorine = 79, // Iron + Chlorine -> Rust (corrosive gas consumed)
    RxFlowerPetalFireBurn = 80,
    RxFlowerPetalAutoIgnite = 81,
    RxBlackPetalFireBurn = 82,
    RxBlackPetalAutoIgnite = 83,
    RxWhitePetalFireBurn = 84,
    RxWhitePetalAutoIgnite = 85,
    // Volcanic outgassing & hydrothermal reactions:
    RxVolcanicLimestoneCO2 = 86,  // Lava (>=1250 C) + Limestone -> CO2 + pressure
    RxVolcanicMantleCO2    = 87,  // Lava (>=1500 C) + Granite -> trace CO2 + pressure
    RxVolcanicClaySteam    = 88,  // Lava (>=1220 C) + Clay -> Steam + pressure
    RxVolcanicSlurrySteam  = 89,  // Lava (>=1220 C) + Slurry -> Steam + pressure
    RxVolcanicSulfur       = 90,  // Lava (>=1450 C) + Basalt -> GaseousSulfur (condenses to Sulfur!)
    RxVolcanicPumice       = 91,  // Lava (1150..1380 C) + Steam -> frothy Pumice
    RxVolcanicAsh          = 92,  // Lava (>=1200 C) + Steam -> volcanic ash (Soot, mass-conserving)
    RxSootFertilize        = 93,  // Soot + Water (<95 C) -> fertile Soil
    RxLimestoneCalcine     = 94,  // Limestone (>=825 C) -> CO2 (65%) / Sand (35%) thermal calcination
    RxAcidLimestone        = 95,  // SulfuricAcid + Limestone -> vigorous CO2/Water fizz
    RxIronRustFog          = 96,  // Iron + Fog -> Rust (moisture oxidation, Fog kept)
    RxIronRustBrine        = 97,  // Iron + Brine -> Rust (accelerated salt-water corrosion, Brine kept)
    RxIronRustO2           = 98,  // Iron + Oxygen -> Rust (slow dry oxidation, O2 consumed)
    RxIronHaber            = 99,  // Iron-catalyzed Haber-Bosch (N2 + H2 -> Ammonia)
    RxIronRustSoil         = 100, // Iron + Soil -> Rust (moist soil corrosion, Soil kept)
    RxCount
};

enum class ReactionOutcomeKind : std::uint8_t {
    Keep,          // Material unchanged (e.g. catalyst Platinum, or SulfuricAcid losing 1 charge)
    Transform,     // Weighted random choice: matA (matAChance%) else matB (Material{} = erase)
    Erase,         // Remove particle
    ArmPending,    // Keep current material, schedule `pendingRuleId` after `delayMin..delayMax` ticks
    TransformArm,  // Change material to `matA` AND schedule `pendingRuleId` after `delayMin..delayMax` ticks
    DetachFused,   // Keep material intact, detach from solidGroup back into loose powder
    FuseSolid,     // Keep material intact, fuse loose powder into a solidGroup cluster
};

struct ReactionOutcome {
    ReactionOutcomeKind kind = ReactionOutcomeKind::Keep;
    Material matA{};
    Material matB{};
    std::uint8_t matAChance = 100;
    float deltaTemp = 0.0f;
    float minTemp = -999.0f;
    float pressurePulse = 0.0f;
    std::int16_t pendingRuleId = RxNone;
    int delayMin = 0;
    int delayMax = 0;
    bool detachFused = true;
    std::uint8_t extraFireCount = 0;
    float extraFireTemp = 2000.0f;
    float heatBurstRadius = 0.0f;
    float heatBurstTemp = 0.0f;
    // Per-reaction charge consumption (e.g. SulfuricAcid turns back into Sulfur after N reactions).
    bool decrementCharge = false;
    std::uint8_t defaultCharge = 4;
    Material exhaustedMat{};
};

enum class ReagentMatch : std::uint8_t {
    None,
    Exact,
    FireOrPlasma,
    AnyFusedSolid,
    AnyUnfusedFuseable,
    AnyAmmonia,
    AnyOxygen,
};

// Optional per-tick exothermic effect while a particle is counting down
// a pending reaction (e.g. burning Thermite boring/tunneling through rock).
struct PendingTickEffect {
    float selfMinTemp = -999.0f;
    float heatRadius = 0.0f;
    float heatTargetTemp = 0.0f;
    float heatStep = 0.0f;
    float pressurePulse = 0.0f;
    std::uint8_t fireChancePct = 0;
    float fireTemp = 2400.0f;
};

struct ReagentSpec {
    ReagentMatch match = ReagentMatch::None;
    Material material{};
    int radius = 1;
    ReactionOutcome outcome{};
};

struct ReactionRule {
    std::int16_t id = RxNone;
    const char* name = "";
    Material primary{};
    ReagentMatch primaryMatch = ReagentMatch::Exact; // FireOrPlasma registers under both Fire & Plasma
    float minTemp = -999.0f;
    float maxTemp = 1e9f;
    std::uint16_t chancePerMille = 1000; // 1..1000 (1000 = 100% per tick)
    bool eventOnly = false;
    bool chainSpread = false; // If true, spreads arming across touching same-material neighbors
    int chainDepth = 0;       // Max BFS hops per tick (0 = none, 2 = rapid burn, 64 = whole-mass)
    std::uint8_t swapWithReagent1Pct = 0; // % chance primary swaps positions with reagent1 after reacting (e.g. acid tunneling)
    PendingTickEffect pendingTick{};
    ReactionOutcome primaryOutcome{};
    ReagentSpec reagent1{};
    ReagentSpec reagent2{};
};

// Returns the full immutable reaction table.
const ReactionRule* reactionTable(std::size_t& outCount);
const ReactionRule* reactionById(int id);

// O(1) lookup: whether `material` is the primary participant of any active rule.
bool materialHasActiveReactions(Material m);

} // namespace sim
