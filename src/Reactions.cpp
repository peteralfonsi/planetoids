#include "Reactions.hpp"
#include "Simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <vector>

namespace sim {

namespace {

constexpr int MatIndexOffset = -MinMaterialId;
constexpr int MatIndexSpan = MaterialCount - MinMaterialId + 1;

// Reusable template for any flammable material ignited by Fire or Plasma in the
// presence of Oxygen (e.g. Wood, Oil, Carbon, Soot, Sulfur, and future fuels).
ReactionRule makeFlammableBurnRule(ReactionId id, const char* name, Material fuel,
                                   int fuelRadius, int oxygenRadius,
                                   std::uint16_t chancePerMille, ReactionId decayRuleId,
                                   float burnTemp, int delayMin, int delayMax,
                                   bool detachFused = true) {
    return ReactionRule{
        .id = id,
        .name = name,
        .primary = Material::Fire,
        .primaryMatch = ReagentMatch::FireOrPlasma,
        .chancePerMille = chancePerMille,
        .primaryOutcome = {
            .kind = ReactionOutcomeKind::Keep,
            .minTemp = 1200.0f,
        },
        .reagent1 = {
            .match = ReagentMatch::Exact,
            .material = fuel,
            .radius = fuelRadius,
            .outcome = {
                .kind = ReactionOutcomeKind::TransformArm,
                .matA = Material::Fire,
                .minTemp = burnTemp,
                .pendingRuleId = decayRuleId,
                .delayMin = delayMin,
                .delayMax = delayMax,
                .detachFused = detachFused,
            },
        },
        .reagent2 = {
            .match = ReagentMatch::Exact,
            .material = Material::Oxygen,
            .radius = oxygenRadius,
            .outcome = {
                .kind = ReactionOutcomeKind::TransformArm,
                .matA = Material::Fire,
                .minTemp = 1100.0f,
                .pendingRuleId = RxFireDecaySmoke,
                .delayMin = 25,
                .delayMax = 50,
            },
        },
    };
}

// Reusable template for Platinum-catalyzed rock cycle transmutations.
ReactionRule makePlatinumRockRule(ReactionId id, const char* name, Material from, Material to) {
    return ReactionRule{
        .id = id,
        .name = name,
        .primary = Material::Platinum,
        .chancePerMille = 5,
        .primaryOutcome = { .kind = ReactionOutcomeKind::Keep },
        .reagent1 = {
            .match = ReagentMatch::Exact,
            .material = from,
            .radius = 2,
            .outcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = to,
                .detachFused = false,
            },
        },
    };
}

// Reusable template for Sulfuric Acid corrosion (consumes 1 reaction charge per hit;
// after 4 reactions, the acid pixel reverts to Sulfur; reaches radius 2 and can swap
// positions with dissolved victims so it tunnels through sand/crusts!).
ReactionRule makeAcidRule(ReactionId id, const char* name, Material victim,
                          Material prodA, Material prodB, std::uint8_t prodAChance,
                          std::uint16_t chancePerMille, float deltaTemp = 15.0f) {
    return ReactionRule{
        .id = id,
        .name = name,
        .primary = Material::SulfuricAcid,
        .chancePerMille = chancePerMille,
        .swapWithReagent1Pct = 35,
        .primaryOutcome = {
            .kind = ReactionOutcomeKind::Keep,
            .deltaTemp = deltaTemp,
            .decrementCharge = true,
            .defaultCharge = 4,
            .exhaustedMat = Material::Sulfur,
        },
        .reagent1 = {
            .match = ReagentMatch::Exact,
            .material = victim,
            .radius = 2,
            .outcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = prodA,
                .matB = prodB,
                .matAChance = prodAChance,
                .deltaTemp = deltaTemp,
                .detachFused = true,
            },
        },
    };
}

// Build the master table of all reactions (countdown/event-only + active rules).
const std::array<ReactionRule, RxCount>& makeReactionTable() {
    static const std::array<ReactionRule, RxCount> table = [] {
        std::array<ReactionRule, RxCount> t{};

        // --- Event-only / countdown transformations ---
        t[RxFireDecaySmoke] = ReactionRule{
            .id = RxFireDecaySmoke,
            .name = "Fire decay (50% Smoke / 50% vanish)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Smoke,
                .matB = Material{},
                .matAChance = 50,
            },
        };
        t[RxFireDecaySteam] = ReactionRule{
            .id = RxFireDecaySteam,
            .name = "H2+O2 fire decay (Steam)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Steam,
                .matAChance = 100,
                .minTemp = 160.0f,
            },
        };
        t[RxFireDecayWood] = ReactionRule{
            .id = RxFireDecayWood,
            .name = "Wood fire decay (75% CO2 / 25% Steam)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::CO2,
                .matB = Material::Steam,
                .matAChance = 75,
                .minTemp = 160.0f,
            },
        };
        t[RxFireDecayOil] = ReactionRule{
            .id = RxFireDecayOil,
            .name = "Oil fire decay (65% Smoke / 35% CO2)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Smoke,
                .matB = Material::CO2,
                .matAChance = 65,
                .minTemp = 180.0f,
            },
        };
        t[RxFireDecayMethane] = ReactionRule{
            .id = RxFireDecayMethane,
            .name = "Methane fire decay (50% CO2 / 50% Steam)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::CO2,
                .matB = Material::Steam,
                .matAChance = 50,
                .minTemp = 160.0f,
            },
        };
        t[RxFireDecayCO2] = ReactionRule{
            .id = RxFireDecayCO2,
            .name = "Carbon/Soot ember decay (CO2)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::CO2,
                .matAChance = 100,
                .minTemp = 200.0f,
            },
        };
        t[RxFireDecaySulfur] = ReactionRule{
            .id = RxFireDecaySulfur,
            .name = "Sulfur fire decay (Smoke)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Smoke,
                .matAChance = 100,
                .minTemp = 180.0f,
            },
        };
        t[RxFireDecayNitrogen] = ReactionRule{
            .id = RxFireDecayNitrogen,
            .name = "Ammonia fire decay (Nitrogen)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Nitrogen,
                .matAChance = 100,
                .minTemp = 90.0f,
            },
        };
        t[RxFireDecayWater] = ReactionRule{
            .id = RxFireDecayWater,
            .name = "Ammonia+O2 fire decay (Water)",
            .primary = Material::Fire,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Water,
                .matAChance = 100,
                .minTemp = 65.0f,
            },
        };
        t[RxSmokeDecay] = ReactionRule{
            .id = RxSmokeDecay,
            .name = "Smoke decay (95% CO2 / 5% Soot)",
            .primary = Material::Smoke,
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::CO2,
                .matB = Material::Soot,
                .matAChance = 95,
            },
        };
        t[RxPlasmaDecay] = ReactionRule{
            .id = RxPlasmaDecay,
            .name = "Plasma dissipation",
            .primary = Material::Plasma,
            .eventOnly = true,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Erase },
        };
        t[RxCometTailDecay] = ReactionRule{
            .id = RxCometTailDecay,
            .name = "Comet tail dissipation",
            .primary = Material{},
            .eventOnly = true,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Erase },
        };
        t[RxThermiteBurn] = ReactionRule{
            .id = RxThermiteBurn,
            .name = "Thermite tunneling burn -> MoltenIron",
            .primary = Material::Thermite,
            .eventOnly = true,
            .chainSpread = true,
            .chainDepth = 64,
            .pendingTick = {
                .selfMinTemp = 2680.0f,
                .heatRadius = 2.25f,
                .heatTargetTemp = 2680.0f,
                .heatStep = 280.0f,
                .pressurePulse = 3.5f,
                .fireChancePct = 10,
                .fireTemp = 2400.0f,
            },
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::MoltenIron,
                .matAChance = 100,
                .minTemp = 2650.0f,
                .pressurePulse = 6.0f,
                .detachFused = true,
                .extraFireCount = 1,
                .extraFireTemp = 2400.0f,
                .heatBurstRadius = 2.5f,
                .heatBurstTemp = 2700.0f,
            },
        };
        t[RxNitroDetonate] = ReactionRule{
            .id = RxNitroDetonate,
            .name = "Nitroglycerin rapid burn -> Fire + pressure",
            .primary = Material::Nitroglycerin,
            .eventOnly = true,
            .chainSpread = true,
            .chainDepth = 2,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::TransformArm,
                .matA = Material::Fire,
                .matAChance = 100,
                .minTemp = 2200.0f,
                .pressurePulse = 55.0f,
                .pendingRuleId = RxFireDecaySmoke,
                .delayMin = 35,
                .delayMax = 75,
                .detachFused = true,
                .extraFireCount = 3,
                .extraFireTemp = 2200.0f,
                .heatBurstRadius = 2.2f,
                .heatBurstTemp = 1600.0f,
            },
        };

        // --- Combustion & Explosives ---
        t[RxHydrogenBurn] = ReactionRule{
            .id = RxHydrogenBurn,
            .name = "Hydrogen + Oxygen combustion",
            .primary = Material::Fire,
            .primaryMatch = ReagentMatch::FireOrPlasma,
            .chancePerMille = 800,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .minTemp = 950.0f, .pressurePulse = 2.5f },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Hydrogen, .radius = 3,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .minTemp = 950.0f, .pressurePulse = 1.5f,
                    .pendingRuleId = RxFireDecaySteam, .delayMin = 30, .delayMax = 55,
                },
            },
            .reagent2 = {
                .match = ReagentMatch::Exact, .material = Material::Oxygen, .radius = 3,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .minTemp = 950.0f,
                    .pendingRuleId = RxFireDecaySteam, .delayMin = 30, .delayMax = 55,
                },
            },
        };
        t[RxMethaneBurn] = ReactionRule{
            .id = RxMethaneBurn,
            .name = "Methane + Oxygen combustion",
            .primary = Material::Fire,
            .primaryMatch = ReagentMatch::FireOrPlasma,
            .chancePerMille = 720,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .minTemp = 1650.0f, .pressurePulse = 8.0f },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Methane, .radius = 3,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .minTemp = 1650.0f, .pressurePulse = 6.0f,
                    .pendingRuleId = RxFireDecayMethane, .delayMin = 35, .delayMax = 65,
                },
            },
            .reagent2 = {
                .match = ReagentMatch::Exact, .material = Material::Oxygen, .radius = 3,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .minTemp = 1600.0f,
                    .pendingRuleId = RxFireDecayMethane, .delayMin = 35, .delayMax = 65,
                },
            },
        };
        t[RxAmmoniaBurn] = ReactionRule{
            .id = RxAmmoniaBurn,
            .name = "Ammonia + Oxygen combustion (any state -> Nitrogen + Water)",
            .primary = Material::Fire,
            .primaryMatch = ReagentMatch::FireOrPlasma,
            .chancePerMille = 450,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .deltaTemp = 120.0f, .minTemp = 950.0f, .pressurePulse = 2.5f },
            .reagent1 = {
                .match = ReagentMatch::AnyAmmonia, .radius = 3,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .deltaTemp = 180.0f, .minTemp = 850.0f,
                    .pendingRuleId = RxFireDecayNitrogen, .delayMin = 28, .delayMax = 52, .detachFused = true,
                },
            },
            .reagent2 = {
                .match = ReagentMatch::AnyOxygen, .radius = 3,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .deltaTemp = 180.0f, .minTemp = 850.0f,
                    .pendingRuleId = RxFireDecayWater, .delayMin = 28, .delayMax = 52, .detachFused = true,
                },
            },
        };
        // Sulfur + Fire/Plasma + Hydrogen -> SulfuricAcid + Steam (checked on Sulfur before Fire burns it to Smoke)
        t[RxSulfurAcidBurn] = ReactionRule{
            .id = RxSulfurAcidBurn,
            .name = "Sulfur + Hydrogen combustion -> SulfuricAcid",
            .primary = Material::Sulfur,
            .chancePerMille = 350,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::SulfuricAcid,
                .minTemp = 140.0f,
                .detachFused = true,
            },
            .reagent1 = {
                .match = ReagentMatch::FireOrPlasma, .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
            .reagent2 = {
                .match = ReagentMatch::Exact, .material = Material::Hydrogen, .radius = 4,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Steam, .minTemp = 160.0f },
            },
        };
        t[RxSulfurFireBurn] = makeFlammableBurnRule(
            RxSulfurFireBurn, "Sulfur combustion (Fire/Plasma + Oxygen)",
            Material::Sulfur, 2, 4, 90, RxFireDecaySulfur, 1150.0f, 45, 85, true);
        t[RxSulfurAutoIgnite] = ReactionRule{
            .id = RxSulfurAutoIgnite,
            .name = "Sulfur spontaneous ignition (>=250 C + Oxygen)",
            .primary = Material::Sulfur,
            .minTemp = 250.0f,
            .chancePerMille = 100,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                .minTemp = 1150.0f, .pendingRuleId = RxFireDecaySulfur, .delayMin = 45, .delayMax = 85,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Oxygen, .radius = 4,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .minTemp = 1000.0f, .pendingRuleId = RxFireDecaySmoke, .delayMin = 25, .delayMax = 50,
                },
            },
        };
        t[RxWoodFireBurn] = makeFlammableBurnRule(
            RxWoodFireBurn, "Wood combustion (Fire/Plasma + Oxygen)",
            Material::Wood, 2, 4, 160, RxFireDecayWood, 700.0f, 45, 85, true);
        t[RxWoodFireBurn].primaryOutcome.minTemp = 750.0f;
        t[RxWoodFireBurn].reagent2.outcome.minTemp = 650.0f;
        t[RxWoodAutoIgnite] = ReactionRule{
            .id = RxWoodAutoIgnite,
            .name = "Wood spontaneous ignition (heat + Oxygen)",
            .primary = Material::Wood,
            .minTemp = 320.0f,
            .chancePerMille = 120,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                .minTemp = 700.0f, .pendingRuleId = RxFireDecayWood, .delayMin = 45, .delayMax = 85, .detachFused = true,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Oxygen, .radius = 4,
                .outcome = {
                    .kind = ReactionOutcomeKind::TransformArm, .matA = Material::Fire,
                    .minTemp = 650.0f, .pendingRuleId = RxFireDecaySmoke, .delayMin = 25, .delayMax = 50,
                },
            },
        };
        t[RxOilFireBurn] = makeFlammableBurnRule(
            RxOilFireBurn, "Oil combustion (slow, Fire/Plasma + Oxygen)",
            Material::Oil, 2, 4, 80, RxFireDecayOil, 1350.0f, 55, 100, false);
        t[RxCarbonFireBurn] = makeFlammableBurnRule(
            RxCarbonFireBurn, "Carbon slow ember burn (Fire/Plasma + Oxygen)",
            Material::Carbon, 2, 4, 40, RxFireDecayCO2, 1500.0f, 70, 120, true);
        t[RxSootFireBurn] = makeFlammableBurnRule(
            RxSootFireBurn, "Soot slow ember burn (Fire/Plasma + Oxygen)",
            Material::Soot, 2, 4, 55, RxFireDecayCO2, 1400.0f, 60, 100, true);

        t[RxNitroFire] = ReactionRule{
            .id = RxNitroFire,
            .name = "Nitroglycerin ignition (Fire/Plasma)",
            .primary = Material::Nitroglycerin,
            .chancePerMille = 1000,
            .chainSpread = true,
            .chainDepth = 2,
            .primaryOutcome = { .kind = ReactionOutcomeKind::ArmPending, .pendingRuleId = RxNitroDetonate, .delayMin = 1, .delayMax = 3 },
            .reagent1 = { .match = ReagentMatch::FireOrPlasma, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Keep } },
        };
        t[RxNitroHeat] = ReactionRule{
            .id = RxNitroHeat,
            .name = "Nitroglycerin thermal detonation",
            .primary = Material::Nitroglycerin,
            .minTemp = 210.0f,
            .chancePerMille = 600,
            .chainSpread = true,
            .chainDepth = 2,
            .primaryOutcome = { .kind = ReactionOutcomeKind::ArmPending, .pendingRuleId = RxNitroDetonate, .delayMin = 1, .delayMax = 3 },
        };
        t[RxThermiteFire] = ReactionRule{
            .id = RxThermiteFire,
            .name = "Thermite ignition (Fire/Plasma)",
            .primary = Material::Thermite,
            .chancePerMille = 1000,
            .chainSpread = true,
            .chainDepth = 64,
            .primaryOutcome = { .kind = ReactionOutcomeKind::ArmPending, .pendingRuleId = RxThermiteBurn, .delayMin = 45, .delayMax = 70, .detachFused = true },
            .reagent1 = { .match = ReagentMatch::FireOrPlasma, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Keep } },
        };
        t[RxThermiteHeat] = ReactionRule{
            .id = RxThermiteHeat,
            .name = "Thermite thermal ignition",
            .primary = Material::Thermite,
            .minTemp = 550.0f,
            .chancePerMille = 1000,
            .chainSpread = true,
            .chainDepth = 64,
            .primaryOutcome = { .kind = ReactionOutcomeKind::ArmPending, .pendingRuleId = RxThermiteBurn, .delayMin = 45, .delayMax = 70, .detachFused = true },
        };

        // --- Slurry, Corrosion & Mineral Carbonation ---
        t[RxWaterClaySlurry] = ReactionRule{
            .id = RxWaterClaySlurry,
            .name = "Clay + Water -> Slurry",
            .primary = Material::Clay,
            .chancePerMille = 10,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry, .detachFused = true },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Water, .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry },
            },
        };
        t[RxHotSandSlurry] = ReactionRule{
            .id = RxHotSandSlurry,
            .name = "Hot Sand (>=80 C) + Water -> Slurry",
            .primary = Material::Sand,
            .minTemp = 80.0f,
            .chancePerMille = 20,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry, .detachFused = true },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Water, .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry },
            },
        };
        t[RxHotSoilSlurry] = ReactionRule{
            .id = RxHotSoilSlurry,
            .name = "Hot Soil (>=80 C) + Water -> Slurry",
            .primary = Material::Soil,
            .minTemp = 80.0f,
            .chancePerMille = 25,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry, .detachFused = true },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Water, .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry },
            },
        };
        t[RxWaterSootSlurry] = ReactionRule{
            .id = RxWaterSootSlurry,
            .name = "Soot + Water -> Slurry",
            .primary = Material::Soot,
            .chancePerMille = 35,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry, .detachFused = true },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Water, .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Slurry },
            },
        };
        t[RxChlorineIron] = ReactionRule{
            .id = RxChlorineIron,
            .name = "Chlorine + Iron -> rust corrosion",
            .primary = Material::Chlorine,
            .chancePerMille = 22,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform, .matA = Material::Chlorine, .matB = Material::Smoke, .matAChance = 55,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Iron, .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Soil, .deltaTemp = 15.0f, .detachFused = true },
            },
        };
        t[RxCarbonateBasalt] = ReactionRule{
            .id = RxCarbonateBasalt,
            .name = "Mineral carbonation (CO2 + Water + Basalt -> Sandstone)",
            .primary = Material::CO2,
            .chancePerMille = 5,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Erase },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::Water, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Keep } },
            .reagent2 = {
                .match = ReagentMatch::Exact, .material = Material::Basalt, .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Sandstone, .detachFused = false },
            },
        };
        t[RxCarbonateOlivine] = ReactionRule{
            .id = RxCarbonateOlivine,
            .name = "Mineral carbonation (CO2 + Water + Olivine -> Sandstone)",
            .primary = Material::CO2,
            .chancePerMille = 6,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Erase },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::Water, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Keep } },
            .reagent2 = {
                .match = ReagentMatch::Exact, .material = Material::Olivine, .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Sandstone, .detachFused = false },
            },
        };

        // --- Platinum Catalysis ---
        t[RxPlatinumOilCat] = ReactionRule{
            .id = RxPlatinumOilCat,
            .name = "Platinum catalysis (Oil + Oxygen -> CO2)",
            .primary = Material::Platinum,
            .chancePerMille = 120,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .deltaTemp = 25.0f },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::Oil, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::CO2, .deltaTemp = 40.0f } },
            .reagent2 = { .match = ReagentMatch::Exact, .material = Material::Oxygen, .radius = 3, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::CO2, .deltaTemp = 40.0f } },
        };
        t[RxPlatinumAcidCat] = ReactionRule{
            .id = RxPlatinumAcidCat,
            .name = "Platinum catalysis (Sulfur + Hydrogen -> SulfuricAcid)",
            .primary = Material::Platinum,
            .chancePerMille = 100,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .deltaTemp = 20.0f },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::Sulfur, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::SulfuricAcid, .deltaTemp = 30.0f, .detachFused = true } },
            .reagent2 = { .match = ReagentMatch::Exact, .material = Material::Hydrogen, .radius = 3, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Water, .deltaTemp = 25.0f } },
        };
        t[RxPlatinumRock1] = makePlatinumRockRule(RxPlatinumRock1, "Platinum rock cycle: Sandstone -> Granite", Material::Sandstone, Material::Granite);
        t[RxPlatinumRock2] = makePlatinumRockRule(RxPlatinumRock2, "Platinum rock cycle: Granite -> Basalt", Material::Granite, Material::Basalt);
        t[RxPlatinumRock3] = makePlatinumRockRule(RxPlatinumRock3, "Platinum rock cycle: Basalt -> Olivine", Material::Basalt, Material::Olivine);
        t[RxPlatinumRock4] = makePlatinumRockRule(RxPlatinumRock4, "Platinum rock cycle: Olivine -> Pumice", Material::Olivine, Material::Pumice);
        t[RxPlatinumRock5] = makePlatinumRockRule(RxPlatinumRock5, "Platinum rock cycle: Pumice -> Sandstone", Material::Pumice, Material::Sandstone);
        t[RxPlatinumSabatier] = ReactionRule{
            .id = RxPlatinumSabatier,
            .name = "Platinum Sabatier (CO2 + H2 -> Methane + Water)",
            .primary = Material::Platinum,
            .chancePerMille = 95,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .deltaTemp = 20.0f },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::CO2, .radius = 3, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Methane, .deltaTemp = 20.0f } },
            .reagent2 = { .match = ReagentMatch::Exact, .material = Material::Hydrogen, .radius = 3, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Water, .deltaTemp = 20.0f } },
        };
        t[RxPlatinumHaber] = ReactionRule{
            .id = RxPlatinumHaber,
            .name = "Platinum Haber-Bosch (N2 + H2 -> Ammonia)",
            .primary = Material::Platinum,
            .chancePerMille = 80,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .deltaTemp = 15.0f },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::Nitrogen, .radius = 3, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Ammonia, .deltaTemp = 15.0f } },
            .reagent2 = { .match = ReagentMatch::Exact, .material = Material::Hydrogen, .radius = 3, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Ammonia, .deltaTemp = 15.0f } },
        };
        t[RxPlatinumSplit] = ReactionRule{
            .id = RxPlatinumSplit,
            .name = "Hot Platinum Steam Splitting (>=400 C -> H2 + O2)",
            .primary = Material::Platinum,
            .minTemp = 400.0f,
            .chancePerMille = 85,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .deltaTemp = -15.0f },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::Steam, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Hydrogen } },
            .reagent2 = { .match = ReagentMatch::Exact, .material = Material::Steam, .radius = 3, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Oxygen } },
        };
        t[RxPlatinumAlchemy] = ReactionRule{
            .id = RxPlatinumAlchemy,
            .name = "Platinum Alchemy (>=300 C: Lead -> Gold)",
            .primary = Material::Platinum,
            .minTemp = 300.0f,
            .chancePerMille = 30,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep },
            .reagent1 = {
                .match = ReagentMatch::Exact, .material = Material::Lead, .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Gold, .detachFused = false },
            },
        };

        // --- Sulfuric Acid Corrosion (consumes 1 charge per reaction; reverts to Sulfur) ---
        t[RxAcidWood]      = makeAcidRule(RxAcidWood,      "Acid + Wood -> Carbon",        Material::Wood,      Material::Carbon, Material{},         100, 90, 25.0f);
        t[RxAcidIron]      = makeAcidRule(RxAcidIron,      "Acid + Iron -> Soil/H2",       Material::Iron,      Material::Soil,   Material::Hydrogen,  70, 55, 30.0f);
        t[RxAcidLead]      = makeAcidRule(RxAcidLead,      "Acid + Lead -> Soil/H2",       Material::Lead,      Material::Soil,   Material::Hydrogen,  50, 40, 20.0f);
        t[RxAcidGallium]   = makeAcidRule(RxAcidGallium,   "Acid + Gallium -> Soil/H2",    Material::Gallium,   Material::Soil,   Material::Hydrogen,  50, 70, 25.0f);
        t[RxAcidSandstone] = makeAcidRule(RxAcidSandstone, "Acid + Sandstone -> Sand/CO2", Material::Sandstone, Material::Sand,   Material::CO2,       65, 40, 15.0f);
        t[RxAcidGranite]   = makeAcidRule(RxAcidGranite,   "Acid + Granite -> Sand/CO2",   Material::Granite,   Material::Sand,   Material::CO2,       65, 30, 15.0f);
        t[RxAcidBasalt]    = makeAcidRule(RxAcidBasalt,    "Acid + Basalt -> Sand/CO2",    Material::Basalt,    Material::Sand,   Material::CO2,       65, 30, 15.0f);
        t[RxAcidOlivine]   = makeAcidRule(RxAcidOlivine,   "Acid + Olivine -> Sand/CO2",   Material::Olivine,   Material::Sand,   Material::CO2,       65, 30, 15.0f);
        t[RxAcidPumice]    = makeAcidRule(RxAcidPumice,    "Acid + Pumice -> Sand/CO2",    Material::Pumice,    Material::Sand,   Material::CO2,       65, 55, 15.0f);
        t[RxAcidClay]      = makeAcidRule(RxAcidClay,      "Acid + Clay -> Sand/CO2",      Material::Clay,      Material::Sand,   Material::CO2,       65, 50, 15.0f);
        t[RxAcidSoil]      = makeAcidRule(RxAcidSoil,      "Acid + Soil -> CO2/Water",     Material::Soil,      Material::CO2,    Material::Water,     50, 65, 20.0f);
        t[RxAcidSlurry]    = makeAcidRule(RxAcidSlurry,    "Acid + Slurry -> CO2/Water",   Material::Slurry,    Material::CO2,    Material::Water,     50, 65, 20.0f);
        t[RxAcidLimestone] = makeAcidRule(RxAcidLimestone, "Acid + Limestone -> CO2/Water",Material::Limestone, Material::CO2,    Material::Water,     75, 80, 20.0f);
        t[RxAcidIce]       = makeAcidRule(RxAcidIce,       "Acid + Ice -> Water",          Material::Ice,       Material::Water,  Material{},         100, 95, 20.0f);
        t[RxAcidOil]       = makeAcidRule(RxAcidOil,       "Acid + Oil -> Carbon/Smoke",   Material::Oil,       Material::Carbon, Material::Smoke,     60, 50, 20.0f);

        // --- Exotic: Molten Gallium liquid-metal embrittlement of ALL fused solids ---
        t[RxGalliumEmbrittle] = ReactionRule{
            .id = RxGalliumEmbrittle,
            .name = "Molten Gallium embrittles fused solids into powder",
            .primary = Material::MoltenGallium,
            .chancePerMille = 120,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep },
            .reagent1 = {
                .match = ReagentMatch::AnyFusedSolid,
                .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::DetachFused },
            },
        };

        // --- Exotic: Glue fuses loose solids/powders within radius 2 (consumes charge, vanishes at 0) ---
        t[RxGlueFuse] = ReactionRule{
            .id = RxGlueFuse,
            .name = "Glue fuses unfused solids/powders within radius 2",
            .primary = Material::Glue,
            .chancePerMille = 220,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Keep,
                .decrementCharge = true,
                .defaultCharge = 4,
                .exhaustedMat = Material{}, // vanish when charge reaches 0
            },
            .reagent1 = {
                .match = ReagentMatch::AnyUnfusedFuseable,
                .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::FuseSolid },
            },
        };

        // --- Fuse: steady pixel-by-pixel slow burning solid/powder ---
        t[RxFuseBurn] = ReactionRule{
            .id = RxFuseBurn,
            .name = "Fuse steady burn -> Fire spark",
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::TransformArm,
                .matA = Material::Fire,
                .minTemp = 1200.0f,
                .pendingRuleId = RxFireDecaySmoke,
                .delayMin = 12,
                .delayMax = 24,
                .extraFireCount = 1,
                .extraFireTemp = 1100.0f,
            },
        };
        t[RxFuseFire] = ReactionRule{
            .id = RxFuseFire,
            .name = "Fuse + Fire/Plasma -> steady burn",
            .primary = Material::Fuse,
            .chancePerMille = 450,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::ArmPending,
                .minTemp = 600.0f,
                .pendingRuleId = RxFuseBurn,
                .delayMin = 6,
                .delayMax = 10,
                .detachFused = true,
            },
            .reagent1 = {
                .match = ReagentMatch::FireOrPlasma,
                .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };
        t[RxFuseHeat] = ReactionRule{
            .id = RxFuseHeat,
            .name = "Fuse heat ignition (>=260 C)",
            .primary = Material::Fuse,
            .minTemp = 260.0f,
            .chancePerMille = 250,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::ArmPending,
                .minTemp = 600.0f,
                .pendingRuleId = RxFuseBurn,
                .delayMin = 6,
                .delayMax = 10,
                .detachFused = true,
            },
        };

        // --- Salt + Water / Ice -> Brine ---
        t[RxSaltWater] = ReactionRule{
            .id = RxSaltWater,
            .name = "Salt dissolves in Water -> Brine",
            .primary = Material::Salt,
            .chancePerMille = 35,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Brine,
                .detachFused = true,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Water,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Brine },
            },
        };
        t[RxSaltIce] = ReactionRule{
            .id = RxSaltIce,
            .name = "Salt melts Ice -> Brine (above -20 C eutectic)",
            .primary = Material::Salt,
            .minTemp = -20.0f,
            .chancePerMille = 45,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Brine,
                .detachFused = true,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Ice,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Brine, .detachFused = true },
            },
        };

        // --- Organics & Life: Leaf decay -> Rot, Rot -> Soil & Leaf combustion ---
        t[RxLeafRot] = ReactionRule{
            .id = RxLeafRot,
            .name = "Non-living Leaf/Fungus decays into Rot (34%) or vanishes (66%)",
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Rot,
                .matB = Material{},
                .matAChance = 34,
                .detachFused = true,
            },
        };
        t[RxRotToSoil] = ReactionRule{
            .id = RxRotToSoil,
            .name = "Rot decomposes into Soil",
            .eventOnly = true,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Soil,
                .detachFused = true,
            },
        };
        t[RxLeafFireBurn] = makeFlammableBurnRule(
            RxLeafFireBurn, "Leaf/Grass/Moss combustion (Fire/Plasma + Oxygen)",
            Material::Leaf, 2, 4, 160, RxFireDecayWood, 720.0f, 42, 80, true);
        t[RxLeafFireBurn].primaryOutcome.minTemp = 730.0f;
        t[RxLeafFireBurn].reagent2.outcome.minTemp = 640.0f;
        t[RxLeafAutoIgnite] = ReactionRule{
            .id = RxLeafAutoIgnite,
            .name = "Leaf/Grass/Moss auto-ignition (>=280 C) + O2",
            .primary = Material::Leaf,
            .minTemp = 280.0f,
            .chancePerMille = 120,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::TransformArm,
                .matA = Material::Fire,
                .deltaTemp = 90.0f,
                .minTemp = 700.0f,
                .pendingRuleId = RxFireDecayWood,
                .delayMin = 42,
                .delayMax = 80,
                .detachFused = true,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Oxygen,
                .radius = 4,
                .outcome = { .kind = ReactionOutcomeKind::Erase },
            },
        };
        // All flower petals (rainbow flowers, pitcher pods, black/white daisies) are flammable like trees/grass!
        auto addPetalBurn = [&](std::int16_t burnId, std::int16_t autoId, const char* bName, const char* aName, Material mat) {
            t[burnId] = t[RxLeafFireBurn];
            t[burnId].id = burnId;
            t[burnId].name = bName;
            t[burnId].reagent1.material = mat;
            t[autoId] = t[RxLeafAutoIgnite];
            t[autoId].id = autoId;
            t[autoId].name = aName;
            t[autoId].primary = mat;
        };
        addPetalBurn(RxFlowerPetalFireBurn, RxFlowerPetalAutoIgnite,
                     "FlowerPetal combustion (Fire/Plasma + Oxygen)", "FlowerPetal auto-ignition (>=280 C) + O2",
                     Material::FlowerPetal);
        addPetalBurn(RxBlackPetalFireBurn, RxBlackPetalAutoIgnite,
                     "BlackPetal combustion (Fire/Plasma + Oxygen)", "BlackPetal auto-ignition (>=280 C) + O2",
                     Material::BlackPetal);
        addPetalBurn(RxWhitePetalFireBurn, RxWhitePetalAutoIgnite,
                     "WhitePetal combustion (Fire/Plasma + Oxygen)", "WhitePetal auto-ignition (>=280 C) + O2",
                     Material::WhitePetal);
        // Mushrooms/Fungus are flammable too, but less so (lower chance, cooler flame, higher auto-ignite temp)!
        t[RxFungusFireBurn] = makeFlammableBurnRule(
            RxFungusFireBurn, "Fungus combustion (damp/slow, Fire/Plasma + Oxygen)",
            Material::Fungus, 2, 4, 50, RxFireDecayWood, 560.0f, 25, 50, true);
        t[RxFungusFireBurn].primaryOutcome.minTemp = 560.0f;
        t[RxFungusFireBurn].reagent2.outcome.minTemp = 520.0f;
        t[RxFungusAutoIgnite] = t[RxLeafAutoIgnite];
        t[RxFungusAutoIgnite].id = RxFungusAutoIgnite;
        t[RxFungusAutoIgnite].name = "Fungus auto-ignition (>=282 C, damp/slow) + O2";
        t[RxFungusAutoIgnite].primary = Material::Fungus;
        t[RxFungusAutoIgnite].minTemp = 282.0f;
        t[RxFungusAutoIgnite].chancePerMille = 35;
        t[RxFungusAutoIgnite].primaryOutcome.minTemp = 560.0f;
        t[RxFungusAutoIgnite].primaryOutcome.delayMin = 25;
        t[RxFungusAutoIgnite].primaryOutcome.delayMax = 50;
        t[RxEthanolFireBurn] = makeFlammableBurnRule(
            RxEthanolFireBurn, "Ethanol combustion (Fire/Plasma + Oxygen)",
            Material::Ethanol, 2, 4, 240, RxFireDecayWood, 850.0f, 30, 60, true);
        t[RxEthanolAutoIgnite] = t[RxLeafAutoIgnite];
        t[RxEthanolAutoIgnite].id = RxEthanolAutoIgnite;
        t[RxEthanolAutoIgnite].name = "Ethanol auto-ignition (>=365 C) + O2";
        t[RxEthanolAutoIgnite].primary = Material::Ethanol;
        t[RxEthanolAutoIgnite].minTemp = 365.0f;
        t[RxGasEthanolBurn] = makeFlammableBurnRule(
            RxGasEthanolBurn, "Ethanol vapor combustion (Fire/Plasma + Oxygen)",
            Material::GaseousEthanol, 3, 4, 340, RxFireDecayWood, 900.0f, 25, 50, true);
        t[RxYeastSporeBurn] = ReactionRule{
            .id = RxYeastSporeBurn,
            .name = "Fire/Plasma destroys YeastSpore",
            .primary = Material::Fire,
            .primaryMatch = ReagentMatch::FireOrPlasma,
            .chancePerMille = 500,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::YeastSpore,
                .radius = 2,
                .outcome = {
                    .kind = ReactionOutcomeKind::Transform,
                    .matA = Material::Carbon,
                    .matB = Material{},
                    .matAChance = 40,
                },
            },
        };
        t[RxIronRustWater] = ReactionRule{
            .id = RxIronRustWater,
            .name = "Iron + Water slow corrosion -> Rust",
            .primary = Material::Iron,
            .chancePerMille = 2,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Rust,
                .detachFused = false,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Water,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };
        t[RxIronRustChlorine] = ReactionRule{
            .id = RxIronRustChlorine,
            .name = "Iron + Chlorine corrosion -> Rust",
            .primary = Material::Iron,
            .chancePerMille = 8,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Rust,
                .detachFused = false,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Chlorine,
                .radius = 2,
                .outcome = { .kind = ReactionOutcomeKind::Erase },
            },
        };
        t[RxIronRustFog] = ReactionRule{
            .id = RxIronRustFog,
            .name = "Iron + Fog corrosion -> Rust",
            .primary = Material::Iron,
            .chancePerMille = 3,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Rust,
                .detachFused = false,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Fog,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };
        t[RxIronRustBrine] = ReactionRule{
            .id = RxIronRustBrine,
            .name = "Iron + Brine rapid corrosion -> Rust",
            .primary = Material::Iron,
            .chancePerMille = 4,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Rust,
                .detachFused = false,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Brine,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };
        t[RxIronRustO2] = ReactionRule{
            .id = RxIronRustO2,
            .name = "Iron + Oxygen slow dry oxidation -> Rust",
            .primary = Material::Iron,
            .chancePerMille = 1,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Rust,
                .detachFused = false,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Oxygen,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Erase },
            },
        };
        t[RxIronRustSoil] = ReactionRule{
            .id = RxIronRustSoil,
            .name = "Iron + Soil damp corrosion -> Rust",
            .primary = Material::Iron,
            .chancePerMille = 3,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Rust,
                .detachFused = false,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Soil,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };
        t[RxIronHaber] = ReactionRule{
            .id = RxIronHaber,
            .name = "Iron Haber-Bosch (N2 + H2 -> Ammonia)",
            .primary = Material::Iron,
            .chancePerMille = 12,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .deltaTemp = 8.0f },
            .reagent1 = { .match = ReagentMatch::Exact, .material = Material::Nitrogen, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Ammonia, .deltaTemp = 8.0f } },
            .reagent2 = { .match = ReagentMatch::Exact, .material = Material::Hydrogen, .radius = 2, .outcome = { .kind = ReactionOutcomeKind::Transform, .matA = Material::Ammonia, .deltaTemp = 8.0f } },
        };

        // --- Volcanic outgassing & hydrothermal reactions ---
        // Standalone Limestone thermal calcination (>= 825 C): decomposes into CO2 (65%) or Sand (35%)
        // with a gentle pressure puff, acting as a geological CO2 battery under impacts/volcanism!
        t[RxLimestoneCalcine] = ReactionRule{
            .id = RxLimestoneCalcine,
            .name = "Limestone thermal calcination (>=825 C -> CO2/Sand)",
            .primary = Material::Limestone,
            .minTemp = 825.0f,
            .chancePerMille = 35,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::CO2,
                .matB = Material::Sand,
                .matAChance = 65,
                .pressurePulse = 1.5f,
                .detachFused = true,
            },
        };
        // Carbonate thermal decomposition: hot Lava + Limestone -> CO2 + volatile eruption pulse
        t[RxVolcanicLimestoneCO2] = ReactionRule{
            .id = RxVolcanicLimestoneCO2,
            .name = "Volcanic Limestone -> CO2",
            .primary = Material::Lava,
            .minTemp = 1250.0f,
            .chancePerMille = 4,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .pressurePulse = 5.0f },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Limestone,
                .radius = 1,
                .outcome = {
                    .kind = ReactionOutcomeKind::Transform,
                    .matA = Material::CO2,
                    .minTemp = 600.0f,
                    .detachFused = true,
                },
            },
        };
        // Deep crustal carbonate outgassing: very hot Lava + Granite -> trace CO2
        t[RxVolcanicMantleCO2] = ReactionRule{
            .id = RxVolcanicMantleCO2,
            .name = "Volcanic Granite -> CO2",
            .primary = Material::Lava,
            .minTemp = 1500.0f,
            .chancePerMille = 1,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .pressurePulse = 0.4f },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Granite,
                .radius = 1,
                .outcome = {
                    .kind = ReactionOutcomeKind::Transform,
                    .matA = Material::CO2,
                    .minTemp = 650.0f,
                    .detachFused = true,
                },
            },
        };
        // Hydrous mineral dehydration: hot Lava + Clay -> Steam + phreatomagmatic pulse
        t[RxVolcanicClaySteam] = ReactionRule{
            .id = RxVolcanicClaySteam,
            .name = "Volcanic Clay -> Steam",
            .primary = Material::Lava,
            .minTemp = 1220.0f,
            .chancePerMille = 4,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .pressurePulse = 5.0f },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Clay,
                .radius = 1,
                .outcome = {
                    .kind = ReactionOutcomeKind::Transform,
                    .matA = Material::Steam,
                    .minTemp = 350.0f,
                    .detachFused = true,
                },
            },
        };
        // Wet sediment flashing: hot Lava + Slurry -> Steam + phreatomagmatic pulse
        t[RxVolcanicSlurrySteam] = ReactionRule{
            .id = RxVolcanicSlurrySteam,
            .name = "Volcanic Slurry -> Steam",
            .primary = Material::Lava,
            .minTemp = 1220.0f,
            .chancePerMille = 5,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .pressurePulse = 5.0f },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Slurry,
                .radius = 1,
                .outcome = {
                    .kind = ReactionOutcomeKind::Transform,
                    .matA = Material::Steam,
                    .minTemp = 350.0f,
                    .detachFused = true,
                },
            },
        };
        // Magmatic sulfide exsolution: very hot Lava + Basalt -> GaseousSulfur (condenses to Sulfur on slopes!)
        t[RxVolcanicSulfur] = ReactionRule{
            .id = RxVolcanicSulfur,
            .name = "Volcanic Basalt -> GaseousSulfur",
            .primary = Material::Lava,
            .minTemp = 1400.0f,
            .chancePerMille = 10,
            .primaryOutcome = { .kind = ReactionOutcomeKind::Keep, .pressurePulse = 3.0f },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Basalt,
                .radius = 1,
                .outcome = {
                    .kind = ReactionOutcomeKind::Transform,
                    .matA = Material::GaseousSulfur,
                    .minTemp = 600.0f,
                    .detachFused = true,
                },
            },
        };
        // Explosive froth quenching: cooling Lava + Steam -> buoyant Pumice
        t[RxVolcanicPumice] = ReactionRule{
            .id = RxVolcanicPumice,
            .name = "Volcanic Lava + Steam -> Pumice",
            .primary = Material::Lava,
            .minTemp = 1150.0f,
            .maxTemp = 1380.0f,
            .chancePerMille = 18,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Pumice,
                .deltaTemp = -220.0f,
                .pressurePulse = 0.8f,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Steam,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };
        // Volcanic ash puff (0.32.2): hot Lava + Steam -> Soot (conserves mass by transforming Lava)
        t[RxVolcanicAsh] = ReactionRule{
            .id = RxVolcanicAsh,
            .name = "Volcanic Lava + Steam -> Ash (Soot)",
            .primary = Material::Lava,
            .minTemp = 1200.0f,
            .chancePerMille = 7,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Soot,
                .deltaTemp = -180.0f,
                .pressurePulse = 3.5f,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Steam,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };
        // Volcanic fertility (0.32.2): Soot weathered by liquid Water -> fertile Soil!
        t[RxSootFertilize] = ReactionRule{
            .id = RxSootFertilize,
            .name = "Ash Weathering: Soot + Water -> Soil",
            .primary = Material::Soot,
            .maxTemp = 95.0f,
            .chancePerMille = 40,
            .primaryOutcome = {
                .kind = ReactionOutcomeKind::Transform,
                .matA = Material::Soil,
                .detachFused = true,
            },
            .reagent1 = {
                .match = ReagentMatch::Exact,
                .material = Material::Water,
                .radius = 1,
                .outcome = { .kind = ReactionOutcomeKind::Keep },
            },
        };

        return t;
    }();
    return table;
}

struct MaterialRuleBucket {
    std::array<std::int16_t, 48> ids{};
    std::uint8_t count = 0;
};

const std::array<MaterialRuleBucket, MatIndexSpan>& activeRuleIndex() {
    static const std::array<MaterialRuleBucket, MatIndexSpan> idx = [] {
        std::array<MaterialRuleBucket, MatIndexSpan> map{};
        const auto& t = makeReactionTable();
        auto addToSlot = [&](Material m, std::int16_t id) {
            const int slot = materialId(m) + MatIndexOffset;
            if (slot < 0 || slot >= MatIndexSpan) return;
            auto& bucket = map[slot];
            if (bucket.count < bucket.ids.size()) {
                bucket.ids[bucket.count++] = id;
            }
        };
        for (std::size_t i = 0; i < t.size(); ++i) {
            const auto& r = t[i];
            if (r.eventOnly) continue;
            if (r.primaryMatch == ReagentMatch::FireOrPlasma) {
                addToSlot(Material::Fire, r.id);
                addToSlot(Material::Plasma, r.id);
            } else if (r.primary != Material{}) {
                addToSlot(r.primary, r.id);
            }
        }
        return map;
    }();
    return idx;
}

// Precomputed circular offset tables for radii 1..20 (radius 1 = 8-connected neighbors).
const std::vector<Cell>& ringOffsets(int radius) {
    static const std::array<std::vector<Cell>, 21> rings = [] {
        std::array<std::vector<Cell>, 21> r{};
        for (int rad = 1; rad <= 20; ++rad) {
            const int r2Max = (rad == 1) ? 2 : (rad * rad + 1);
            for (int dy = -rad; dy <= rad; ++dy) {
                for (int dx = -rad; dx <= rad; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > 0 && d2 <= r2Max) r[rad].push_back({dx, dy});
                }
            }
            std::sort(r[rad].begin(), r[rad].end(), [](Cell a, Cell b) {
                return (a.x * a.x + a.y * a.y) < (b.x * b.x + b.y * b.y);
            });
        }
        return r;
    }();
    return rings[static_cast<std::size_t>(std::clamp(radius, 1, 20))];
}

bool matchesReagent(const ReagentSpec& spec, const Particle& q) {
    switch (spec.match) {
        case ReagentMatch::Exact: return q.material == spec.material;
        case ReagentMatch::FireOrPlasma: return q.material == Material::Fire || q.material == Material::Plasma;
        case ReagentMatch::AnyFusedSolid: return q.solidGroup != 0;
        case ReagentMatch::AnyUnfusedFuseable:
            return q.solidGroup == 0 && q.membraneId == 0 && isFuseable(q.material);
        case ReagentMatch::AnyAmmonia:
            return q.material == Material::Ammonia || q.material == Material::LiquidAmmonia || q.material == Material::SolidAmmonia;
        case ReagentMatch::AnyOxygen:
            return q.material == Material::Oxygen || q.material == Material::LiquidOxygen || q.material == Material::SolidOxygen;
        case ReagentMatch::None: return false;
    }
    return false;
}

} // namespace

const ReactionRule* reactionTable(std::size_t& outCount) {
    const auto& t = makeReactionTable();
    outCount = t.size();
    return t.data();
}

const ReactionRule* reactionById(int id) {
    const auto& t = makeReactionTable();
    if (id < 0 || id >= static_cast<int>(t.size())) return nullptr;
    return &t[static_cast<std::size_t>(id)];
}

bool materialHasActiveReactions(Material m) {
    if (m == Material::Sponge || m == Material::Quartz || m == Material::Water || m == Material::Steam ||
        m == Material::GaseousAcid || isSeedMaterial(m) || m == Material::Rot) return true;
    const int slot = materialId(m) + MatIndexOffset;
    if (slot < 0 || slot >= MatIndexSpan) return false;
    return activeRuleIndex()[static_cast<std::size_t>(slot)].count > 0;
}

void Simulation::triggerReaction(ParticleHandle handle, int reactionId, int delayTicks) {
    Particle* p = particles_.get(handle);
    if (!p) return;
    const ReactionRule* rule = reactionById(reactionId);
    if (!rule) return;
    if (delayTicks <= 0) {
        p->pendingReaction = RxNone;
        p->countdown = -1;
        applyReactionOutcome(handle, *p, rule->primaryOutcome, rule);
    } else {
        p->pendingReaction = static_cast<std::int16_t>(reactionId);
        p->countdown = delayTicks;
        if (p->material == Material::Fire || p->material == Material::Plasma || p->material == Material::Smoke)
            p->aux0 = delayTicks;
        planetoid_.grid.layer(p->owner).disturb(p->local.x, p->local.y);
    }
}

void Simulation::spreadReactionChain(ParticleHandle seedHandle, Material mat,
                                     std::int16_t pendingRuleId, int delayMin, int delayMax,
                                     int maxDepth) {
    if (maxDepth <= 0 || pendingRuleId < 0) return;
    struct Node { ParticleHandle h; int depth; };
    std::vector<Node> queue;
    queue.reserve(static_cast<std::size_t>(std::min(maxDepth * 8, 256)));
    queue.push_back({seedHandle, 0});
    constexpr int MaxVisited = 2048;
    std::size_t head = 0;
    while (head < queue.size() && static_cast<int>(queue.size()) < MaxVisited) {
        const auto [curH, depth] = queue[head++];
        if (depth >= maxDepth) continue;
        const Particle* cur = particles_.get(curH);
        if (!cur) continue;
        const int cx = cur->x(), cy = cur->y();
        for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1},
                       Cell{1,1}, Cell{-1,1}, Cell{1,-1}, Cell{-1,-1}}) {
            const int nx = cx + d.x, ny = cy + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) continue;
            Particle* np = particles_.get(nh);
            if (!np || np->material != mat || np->pendingReaction >= 0) continue;
            const int span = std::max(0, delayMax - delayMin);
            const int delay = delayMin + (span > 0 ? static_cast<int>(rng_() % static_cast<unsigned>(span + 1)) : 0);
            np->pendingReaction = pendingRuleId;
            np->countdown = delay;
            if (np->solidGroup != 0) detachFromSolidGroup(nh, *np);
            planetoid_.grid.layer(np->owner).disturb(np->local.x, np->local.y);
            planetoid_.grid.disturb(nx, ny, np->owner);
            queue.push_back({nh, depth + 1});
            if (static_cast<int>(queue.size()) >= MaxVisited) break;
        }
    }
}

bool Simulation::applyReactionOutcome(ParticleHandle handle, Particle& particle,
                                      const ReactionOutcome& out, const ReactionRule* sourceRule) {
    const int px = particle.x(), py = particle.y();

    // 1. Pressure pulse & radial heat burst
    if (out.pressurePulse != 0.0f) {
        pressure_.addPressure(px, py, out.pressurePulse);
    }
    if (out.heatBurstRadius > 0.0f && out.heatBurstTemp > AmbientTemperature) {
        const int r = static_cast<int>(std::ceil(out.heatBurstRadius));
        const float r2Max = out.heatBurstRadius * out.heatBurstRadius;
        for (int dy = -r; dy <= r; ++dy) {
            for (int dx = -r; dx <= r; ++dx) {
                const float d2 = float(dx * dx + dy * dy);
                if (d2 <= 0.0f || d2 > r2Max) continue;
                const int nx = px + dx, ny = py + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                Particle* q = particles_.get(planetoid_.grid.at(nx, ny));
                if (!q || q->material == Material::Cryolite) continue;
                const float falloff = 1.0f - std::sqrt(d2) / (out.heatBurstRadius + 0.5f);
                const float target = AmbientTemperature + (out.heatBurstTemp - AmbientTemperature) * falloff;
                if (q->temperature < target) {
                    q->temperature = std::min(MaxTemperature, target);
                    planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                    planetoid_.grid.layer(q->owner).setHotThermal(q->local.x, q->local.y, true);
                    thermalActive_ = true;
                    ++thermalRevision_;
                }
            }
        }
    }

    // 2. Extra Fire spawning in empty adjacent cells
    if (out.extraFireCount > 0) {
        int spawned = 0;
        const auto& ring = ringOffsets(2);
        const std::size_t start = ring.empty() ? 0 : (rng_() % ring.size());
        for (std::size_t i = 0; i < ring.size() && spawned < out.extraFireCount; ++i) {
            const Cell d = ring[(start + i) % ring.size()];
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny) || planetoid_.grid.at(nx, ny)) continue;
            if (spawn(Material::Fire, nx, ny)) {
                setTemperature(nx, ny, out.extraFireTemp);
                ++spawned;
            }
        }
    }

    // 3. Temperature update on this particle
    if (out.deltaTemp != 0.0f || out.minTemp > -900.0f) {
        float t = particle.temperature + out.deltaTemp;
        if (out.minTemp > -900.0f) t = std::max(t, out.minTemp);
        particle.temperature = std::clamp(t, MinTemperature, MaxTemperature);
        planetoid_.grid.markThermalDirty(px, py, particle.owner);
        if (particle.temperature > 120.0f)
            planetoid_.grid.layer(particle.owner).setHotThermal(particle.local.x, particle.local.y, true);
        thermalActive_ = true;
        ++thermalRevision_;
    }

    // 4. Chain propagation to touching same-material neighbors
    const Material oldMat = particle.material;
    if (sourceRule && sourceRule->chainSpread && sourceRule->chainDepth > 0) {
        const std::int16_t chainRule = (out.kind == ReactionOutcomeKind::ArmPending)
            ? out.pendingRuleId
            : sourceRule->id;
        const int cMin = (out.kind == ReactionOutcomeKind::ArmPending) ? out.delayMin : 1;
        const int cMax = (out.kind == ReactionOutcomeKind::ArmPending) ? out.delayMax : 2;
        spreadReactionChain(handle, oldMat, chainRule, cMin, cMax, sourceRule->chainDepth);
    }

    // 5. Per-reaction charge consumption (e.g. SulfuricAcid reverts to Sulfur, Glue vanishes at 0)
    if (out.decrementCharge) {
        if (particle.aux1 <= 0) particle.aux1 = static_cast<std::int32_t>(out.defaultCharge);
        if (--particle.aux1 <= 0) {
            if (out.exhaustedMat != Material{}) {
                if (particle.solidGroup != 0) detachFromSolidGroup(handle, particle);
                particle.material = out.exhaustedMat;
                particle.mass = defaultParticleMass(out.exhaustedMat);
                particle.compressed = false;
                particle.aux1 = 0;
                particle.motionX = particle.motionY = 0.0f;
                particle.blockedTicks = 0;
                initGasState(particle);
                planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, out.exhaustedMat);
                planetoid_.grid.disturb(px, py, particle.owner);
                ++visualRevision_;
                return true;
            }
            if (particle.solidGroup != 0) detachFromSolidGroup(handle, particle);
            eraseAt(px, py);
            ++visualRevision_;
            return true;
        }
    }

    // 6. Apply material / countdown / detach / erase outcome
    switch (out.kind) {
        case ReactionOutcomeKind::Keep:
            return false;

        case ReactionOutcomeKind::DetachFused:
            if (particle.solidGroup != 0) {
                detachFromSolidGroup(handle, particle);
                particle.blockedTicks = 0;
                planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                planetoid_.grid.disturb(px, py, particle.owner);
                scheduleUnfused(handle, particle);
                ++visualRevision_;
                return true;
            }
            return false;

        case ReactionOutcomeKind::FuseSolid:
            if (particle.solidGroup == 0 && isFuseable(particle.material)) {
                // Check if already touching an existing fused cluster on the same owner layer.
                bool touchesCluster = false;
                int bondX = 0, bondY = 0;
                bool hasBondNeighbor = false;
                constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                for (Cell d : dirs) {
                    const int nx = px + d.x, ny = py + d.y;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                    if (!q || q->owner != particle.owner) continue;
                    if (q->solidGroup != 0) { touchesCluster = true; break; }
                    if (!hasBondNeighbor && q->membraneId == 0 && isFuseable(q->material)) {
                        bondX = nx; bondY = ny; hasBondNeighbor = true;
                    }
                }
                // A valid fused solid needs >= 2 connected pixels; if not already touching
                // a cluster, bond it with an adjacent fuseable neighbor in the same step!
                if (!touchesCluster && !hasBondNeighbor) return false;
                if (fuseExisting(px, py)) {
                    if (!touchesCluster && hasBondNeighbor) fuseExisting(bondX, bondY);
                    planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                    planetoid_.grid.disturb(px, py, particle.owner);
                    return true;
                }
            }
            return false;

        case ReactionOutcomeKind::Erase:
            if (particle.solidGroup != 0) detachFromSolidGroup(handle, particle);
            eraseAt(px, py);
            ++visualRevision_;
            return true;

        case ReactionOutcomeKind::ArmPending: {
            if (out.detachFused && particle.solidGroup != 0) {
                detachFromSolidGroup(handle, particle);
            }
            const int span = std::max(0, out.delayMax - out.delayMin);
            const int delay = out.delayMin + (span > 0 ? static_cast<int>(rng_() % static_cast<unsigned>(span + 1)) : 0);
            if (delay <= 0 && out.pendingRuleId >= 0) {
                const ReactionRule* nextRule = reactionById(out.pendingRuleId);
                particle.pendingReaction = RxNone;
                particle.countdown = -1;
                if (nextRule) return applyReactionOutcome(handle, particle, nextRule->primaryOutcome, nextRule);
                return false;
            }
            particle.pendingReaction = out.pendingRuleId;
            particle.countdown = delay;
            planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
            return false;
        }

        case ReactionOutcomeKind::Transform:
        case ReactionOutcomeKind::TransformArm: {
            Material next = out.matA;
            if (out.matAChance < 100) {
                if ((rng_() % 100U) >= out.matAChance) next = out.matB;
            }
            if (next == Material{}) {
                if (particle.solidGroup != 0) detachFromSolidGroup(handle, particle);
                eraseAt(px, py);
                ++visualRevision_;
                return true;
            }
            if (out.detachFused && particle.solidGroup != 0) {
                detachFromSolidGroup(handle, particle);
            }
            const bool wasGas = isGas(particle.material);
            particle.material = next;
            particle.compressed = false;
            particle.aux1 = (next == Material::SulfuricAcid) ? 4 : 0;
            if (!isGas(next)) {
                particle.mass = defaultParticleMass(next);
                particle.motionX = particle.motionY = 0.0f;
                particle.blockedTicks = 0;
            } else if (!wasGas) {
                particle.mass = defaultParticleMass(next);
                particle.motionX = particle.motionY = 0.0f;
                particle.blockedTicks = 0;
            }
            if (out.kind == ReactionOutcomeKind::TransformArm && out.pendingRuleId >= 0) {
                const int span = std::max(0, out.delayMax - out.delayMin);
                const int delay = std::max(1, out.delayMin + (span > 0 ? static_cast<int>(rng_() % static_cast<unsigned>(span + 1)) : 0));
                particle.pendingReaction = out.pendingRuleId;
                particle.countdown = delay;
                particle.aux0 = delay;
            } else {
                initGasState(particle);
            }
            planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, next);
            planetoid_.grid.disturb(px, py, particle.owner);
            ++visualRevision_;
            return true;
        }
    }
    return false;
}

bool Simulation::stepParticleReactions(ParticleHandle handle, Particle& particle) {
    const float ts = hasChronite() ? timeScaleAt(particle.x(), particle.y(), false) : 1.0f;
    // 1. Handle any armed/pending countdown reaction first
    if (particle.pendingReaction >= 0) {
        const ReactionRule* pendingRule = reactionById(particle.pendingReaction);
        int dec = 1;
        if (ts > 1.0f) {
            dec = std::max(1, int(std::lround(ts)));
        } else if (ts < 1.0f) {
            dec = ((double(rng_()) * (1.0 / 4294967296.0)) < double(ts)) ? 1 : 0;
        }
        particle.countdown -= dec;
        if (particle.countdown <= 0) {
            const std::int16_t finishedId = particle.pendingReaction;
            particle.pendingReaction = RxNone;
            particle.countdown = -1;
            // 0.37.3 Deep-buried Rot diagenesis: Rot buried beneath >= 2 pixels of rock radially
            // outward transforms into 50% Oil, 15% Plastic, or 35% Soil instead of pure Soil!
            if (finishedId == RxRotToSoil && particle.material == Material::Rot && particle.owner >= 0) {
                const int px = particle.x(), py = particle.y();
                const FieldSample g = gravityAt(float(px) + 0.5f, float(py) + 0.5f);
                if (g.strength > 0.01f) {
                    const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                    const float ux = -g.x / gm, uy = -g.y / gm;
                    int rockAbove = 0;
                    for (int step = 1; step <= 4; ++step) {
                        const int ox = px + int(std::lround(ux * float(step)));
                        const int oy = py + int(std::lround(uy * float(step)));
                        if (!planetoid_.grid.inBounds(ox, oy)) break;
                        const auto* oq = particles_.get(planetoid_.grid.at(ox, oy));
                        if (!oq || isFreeGas(*oq)) continue;
                        if (oq->material == Material::Basalt || oq->material == Material::Granite ||
                            oq->material == Material::Sandstone || oq->material == Material::Limestone ||
                            oq->material == Material::Olivine || oq->material == Material::Quartz ||
                            oq->material == Material::Clay || oq->material == Material::Iron ||
                            oq->material == Material::Rust) {
                            ++rockAbove;
                        }
                    }
                    if (rockAbove >= 2) {
                        const unsigned roll = rng_() % 100U;
                        const Material outMat = (roll < 50U) ? Material::Oil
                                              : ((roll < 65U) ? Material::Plastic : Material::Soil);
                        particle.material = outMat;
                        particle.mass = defaultParticleMass(outMat);
                        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, outMat);
                        planetoid_.grid.disturb(px, py, particle.owner);
                        ++visualRevision_;
                        return true;
                    }
                }
            }
            if (pendingRule) {
                return applyReactionOutcome(handle, particle, pendingRule->primaryOutcome, pendingRule);
            }
        } else {
            if (particle.pendingReaction == RxRotToSoil && (particle.countdown & 15) == 0) {
                planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
            }
            if (particle.material == Material::Fire || particle.material == Material::Plasma) {
                ++visualRevision_;
            }
            if (pendingRule && pendingRule->pendingTick.heatRadius > 0.0f) {
                const auto& pt = pendingRule->pendingTick;
                const int px = particle.x(), py = particle.y();
                planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                if (pt.selfMinTemp > -900.0f && particle.temperature < pt.selfMinTemp) {
                    particle.temperature = std::min(MaxTemperature, pt.selfMinTemp);
                    planetoid_.grid.markThermalDirty(px, py, particle.owner);
                    planetoid_.grid.layer(particle.owner).setHotThermal(particle.local.x, particle.local.y, true);
                    thermalActive_ = true;
                    ++thermalRevision_;
                }
                if (pt.pressurePulse != 0.0f && (particle.countdown & 7) == 0) {
                    pressure_.addPressure(px, py, pt.pressurePulse);
                }
                if ((particle.countdown & 1) == 0) {
                    const int r = static_cast<int>(std::ceil(pt.heatRadius));
                    const float r2Max = pt.heatRadius * pt.heatRadius;
                    const float effStep = pt.heatStep * 2.0f;
                    const ChunkGrid* heatLayer = planetoid_.grid.singleLayer(px, py, r, particle.owner);
                    const int hOx = heatLayer ? heatLayer->offset.x : 0;
                    const int hOy = heatLayer ? heatLayer->offset.y : 0;
                    for (int dy = -r; dy <= r; ++dy) {
                        for (int dx = -r; dx <= r; ++dx) {
                            const float d2 = float(dx * dx + dy * dy);
                            if (d2 <= 0.0f || d2 > r2Max) continue;
                            const int nx = px + dx, ny = py + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const ParticleHandle qh = heatLayer
                                ? heatLayer->at(nx - hOx, ny - hOy)
                                : planetoid_.grid.at(nx, ny);
                            if (!qh) continue;
                            Particle* q = particles_.get(qh);
                            if (!q || q->material == Material::Cryolite) continue;
                            if (q->temperature < pt.heatTargetTemp) {
                                q->temperature = std::min(pt.heatTargetTemp, q->temperature + effStep / d2);
                                planetoid_.grid.markThermalDirty(nx, ny, q->owner);
                                planetoid_.grid.layer(q->owner).setHotThermal(q->local.x, q->local.y, true);
                                thermalActive_ = true;
                                ++thermalRevision_;
                            }
                        }
                    }
                }
                if (pt.fireChancePct > 0 && (rng_() % 100U) < pt.fireChancePct) {
                    constexpr Cell dirs[4] = {{1,0},{-1,0},{0,1},{0,-1}};
                    const Cell d = dirs[rng_() % 4U];
                    const int nx = px + d.x, ny = py + d.y;
                    if (planetoid_.grid.inBounds(nx, ny) && !planetoid_.grid.at(nx, ny)) {
                        if (spawn(Material::Fire, nx, ny)) setTemperature(nx, ny, pt.fireTemp);
                    }
                }
                ++visualRevision_;
            }
        }
        if (!isGas(particle.material) && particle.pendingReaction != RxLeafRot) return false;
    }

    // 1b. Sponge absorption & heat/blast squeeze-out (works identically for loose & fused Sponge).
    if (particle.material == Material::Sponge) {
        const int px = particle.x(), py = particle.y();
        const int cap = particle.aux1 > 0 ? particle.aux1 : spongeCapacity_;
        constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        const bool squeeze = particle.aux0 > 0 &&
            (particle.temperature >= 100.0f || std::abs(pressure_.sample(px, py).p) >= 6.0f);
        if (squeeze) {
            const Material stored = (particle.phaseOrigin != Material{}) ? particle.phaseOrigin : Material::Water;
            const std::size_t start = rng_() % 4U;
            for (std::size_t i = 0; i < 4U; ++i) {
                const Cell d = dirs[(start + i) % 4U];
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle occ = planetoid_.grid.at(nx, ny);
                if (occ) {
                    const auto* oq = particles_.get(occ);
                    if (!oq || !isFreeGas(*oq)) continue;
                    displaceFreeGasAt(nx, ny, stored);
                    if (planetoid_.grid.at(nx, ny)) continue;
                }
                if (spawn(stored, nx, ny)) {
                    if (auto* spawned = particles_.get(planetoid_.grid.at(nx, ny))) {
                        spawned->temperature = std::min(particle.temperature, 95.0f);
                    }
                    --particle.aux0;
                    particle.mass = std::max(0.6f, particle.mass - 0.5f);
                    if (particle.aux0 <= 0) { particle.aux0 = 0; particle.phaseOrigin = {}; }
                    planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                    ++visualRevision_;
                    return false;
                }
            }
            return false;
        }
        if (particle.aux0 < cap && particle.temperature < 90.0f && (rng_() % 100U) < 35U) {
            const std::size_t start = rng_() % 4U;
            for (std::size_t i = 0; i < 4U; ++i) {
                const Cell d = dirs[(start + i) % 4U];
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) continue;
                const auto* q = particles_.get(nh);
                if (!q || q->membraneId != 0) continue;
                const bool absorbable = (q->material == Material::Water || q->material == Material::Brine ||
                                         q->material == Material::Oil || q->material == Material::SulfuricAcid ||
                                         q->material == Material::Soap || q->material == Material::Glue ||
                                         q->material == Material::Mercury);
                if (!absorbable) continue;
                if (particle.aux0 > 0 && particle.phaseOrigin != Material{} && q->material != particle.phaseOrigin) continue;
                const Material absorbedMat = q->material;
                if (eraseAt(nx, ny)) {
                    particle.phaseOrigin = absorbedMat;
                    ++particle.aux0;
                    particle.mass += 0.5f;
                    planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                    ++visualRevision_;
                    return false;
                }
            }
        }
        return false;
    }

    // 1b2. Quartz piezoelectric sparking: under high pressure (|p| >= 12), emits a tiny crackling
    //      Lightning mini-arc into adjacent open/gas space (can ignite flammable gases, Fuse, or Nitroglycerin!).
    if (particle.material == Material::Quartz) {
        const int px = particle.x(), py = particle.y();
        const float pMag = std::abs(pressure_.sample(px, py).p);
        if (pMag >= 12.0f) {
            const unsigned sparkPct = static_cast<unsigned>(std::clamp(int((pMag - 10.0f) * 0.45f), 3, 14));
            if ((rng_() % 100U) < sparkPct && lightningBolts_.size() < 48) {
                constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
                const std::size_t start = rng_() % 4U;
                for (std::size_t i = 0; i < 4U; ++i) {
                    const Cell d = dirs[(start + i) % 4U];
                    const int nx = px + d.x, ny = py + d.y;
                    if (!planetoid_.grid.inBounds(nx, ny)) continue;
                    const ParticleHandle occ = planetoid_.grid.at(nx, ny);
                    if (occ) {
                        const auto* oq = particles_.get(occ);
                        if (!oq || !isFreeGas(*oq)) continue;
                    }
                    const float tx = float(nx) + float(d.x) * (7.0f + float(rng_() % 5U));
                    const float ty = float(ny) + float(d.y) * (7.0f + float(rng_() % 5U));
                    spawnLightningBolt(nx, ny, 0, tx, ty);
                    break;
                }
            }
        }
        return false;
    }

    // 1b3. Gentle surface Water evaporation -> Fog (humidity-capped) & cooling Steam -> Fog billowing!
    if (particle.material == Material::Water && particle.temperature >= 14.0f && particle.temperature < 99.0f &&
        ((tickCount_ + static_cast<std::uint64_t>(handle)) & 63U) == 0U) {
        const int px = particle.x(), py = particle.y();
        // Only exposed surface Water touching an actual non-Fog gas atmosphere evaporates gently into Fog.
        bool exposed = false;
        for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            if (!nh) continue;
            if (const auto* nq = particles_.get(nh); nq && isFreeGas(*nq) && nq->material != Material::Fog) {
                exposed = true; break;
            }
        }
        if (exposed) {
            // Very gentle evaporation scaled by warmth, strictly capped by local Fog humidity.
            const unsigned evapChance = static_cast<unsigned>(std::clamp(int((particle.temperature - 10.0f) * 0.45f), 2, 32));
            if ((rng_() % 10000U) < evapChance) {
                int nearFog = 0;
                for (int dy = -6; dy <= 6 && nearFog < 3; dy += 2) {
                    for (int dx = -6; dx <= 6 && nearFog < 3; dx += 2) {
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* nq = particles_.get(planetoid_.grid.at(nx, ny)); nq && nq->material == Material::Fog)
                            ++nearFog;
                    }
                }
                if (nearFog < 3) {
                    particle.material = Material::Fog;
                    particle.mass = defaultParticleMass(Material::Fog);
                    initGasState(particle);
                    planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Fog);
                    planetoid_.grid.disturb(px, py, particle.owner);
                    ++visualRevision_;
                    return true;
                }
            }
        }
    } else if (particle.material == Material::Steam && particle.temperature >= 100.0f && particle.temperature <= 114.0f &&
               ((tickCount_ + static_cast<std::uint64_t>(handle)) & 15U) == 0U) {
        if ((rng_() % 1000U) < 14U) {
            const int px = particle.x(), py = particle.y();
            particle.material = Material::Fog;
            particle.mass = defaultParticleMass(Material::Fog);
            particle.temperature = 92.0f;
            initGasState(particle);
            planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Fog);
            planetoid_.grid.disturb(px, py, particle.owner);
            ++visualRevision_;
            return true;
        }
    }

    // 1b4. 0.35.3 Volcanic ash/soot plume lightning: large, airborne/turbulent Soot clouds
    //      (e.g. volcanic eruptions or massive fires — never static soot sitting on the ground,
    //      even if hot on a Calorite world!) discharge!
    if (particle.material == Material::Soot && particle.solidGroup == 0 &&
        ((tickCount_ + static_cast<std::uint64_t>(handle)) & 31U) == 0U &&
        lightningBolts_.size() < 24 &&
        (lastCloudLightningTick_ == 0ULL || tickCount_ >= lastCloudLightningTick_ + 16ULL)) {
        const int px = particle.x(), py = particle.y();
        const bool active = (particle.blockedTicks == 0) ||
                            (std::hypot(particle.vx, particle.vy) >= 0.25f) ||
                            (std::abs(pressure_.sample(px, py).p) >= 1.5f);
        if (active) {
            bool exposed = false;
            for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) { exposed = true; break; }
                if (const auto* nq = particles_.get(nh); nq && isFreeGas(*nq)) { exposed = true; break; }
            }
            if (exposed) {
                int sootCnt = 0, smokeCnt = 0, hotMix = 0;
                for (int dy = -6; dy <= 6; dy += 2) {
                    for (int dx = -6; dx <= 6; dx += 2) {
                        if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 36) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny))) {
                            if (q->material == Material::Soot) ++sootCnt;
                            else if (q->material == Material::Smoke) ++smokeCnt;
                            else if (q->material == Material::Steam || q->material == Material::Fog ||
                                     q->material == Material::Fire || q->material == Material::Lava ||
                                     q->material == Material::Pumice) ++hotMix;
                        }
                    }
                }
                const int ashDensity = sootCnt + smokeCnt;
                const int plumeScore = ashDensity + std::min(6, hotMix / 2);
                if (sootCnt >= 5 && smokeCnt >= 3 && ashDensity >= 8 && plumeScore >= 10) {
                    const int boltChance = std::min(220, (plumeScore - 9) * 22);
                    if (int(rng_() % 10000U) < boltChance) {
                        const int boltRad = (plumeScore >= 15) ? 5 : 4;
                        const float boltInt = (plumeScore >= 15) ? 0.55f : 0.42f;
                        spawnLightningBolt(px, py, boltRad, -1.0f, -1.0f, boltInt);
                        lastCloudLightningTick_ = tickCount_;
                    }
                }
            }
        }
    }

    // 1b5. 0.36.2 Acid & Gaseous Acid corrode Electronics into Rust!
    if (particle.material == Material::SulfuricAcid || particle.material == Material::GaseousAcid) {
        const int px = particle.x(), py = particle.y();
        constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        ParticleHandle hitH = 0;
        int hitX = 0, hitY = 0;
        for (Cell d : dirs) {
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
            const auto* nq = nh ? particles_.get(nh) : nullptr;
            if (nq && isElectronicsMaterial(nq->material)) {
                hitH = nh; hitX = nx; hitY = ny; break;
            }
        }
        if (hitH) {
            const unsigned chance = (particle.material == Material::SulfuricAcid) ? 60U : 30U;
            if ((rng_() % 1000U) < chance) {
                if (auto* nq = particles_.get(hitH)) {
                    if (nq->solidGroup != 0) detachFromSolidGroup(hitH, *nq);
                    nq->material = Material::Rust;
                    nq->mass = defaultParticleMass(Material::Rust);
                    nq->sparkStrength = 0.0f;
                    nq->sparkCooldown = 0;
                    nq->aux0 = nq->aux1 = 0;
                    nq->temperature = std::min(MaxTemperature, nq->temperature + 25.0f);
                    planetoid_.grid.layer(nq->owner).replace(nq->local.x, nq->local.y, hitH, Material::Rust);
                    planetoid_.grid.markThermalDirty(hitX, hitY, nq->owner);
                    planetoid_.grid.disturb(hitX, hitY, nq->owner);
                    scheduleUnfused(hitH, *nq);
                    if ((rng_() & 1U) == 0U) {
                        particle.material = Material::Hydrogen;
                        particle.mass = defaultParticleMass(Material::Hydrogen);
                        initGasState(particle);
                        planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Hydrogen);
                        planetoid_.grid.disturb(px, py, particle.owner);
                    } else {
                        eraseAt(px, py);
                    }
                    thermalActive_ = true;
                    ++thermalRevision_;
                    ++visualRevision_;
                    return true;
                }
            }
        }
    }

    // 1c. Non-living Leaf/Petal/Fungus/Wood decays -> Rot; Rot decomposes -> Soil; Seeds/Spores germinate or rot if crowded!
    if ((particle.material == Material::Leaf || particle.material == Material::Fungus ||
         particle.material == Material::BlackPetal || particle.material == Material::WhitePetal ||
         particle.material == Material::FlowerPetal || particle.material == Material::Spaghetti) &&
        particle.lifeId == 0 && particle.pendingReaction < 0) {
        particle.pendingReaction = RxLeafRot;
        particle.countdown = (particle.material == Material::Spaghetti)
            ? (1000 + int(rng_() % 901U))
            : (220 + int(rng_() % 241U));
    } else if (particle.material == Material::Wood && particle.lifeId == 0 && particle.pendingReaction < 0) {
        // Dead wood decays more slowly than leaves (~2200-4000 ticks) before turning into Rot.
        particle.pendingReaction = RxLeafRot;
        particle.countdown = 2200 + int(rng_() % 1801U);
    } else if (particle.material == Material::Rot && particle.pendingReaction < 0) {
        particle.pendingReaction = RxRotToSoil;
        particle.countdown = 450 + int(rng_() % 401U);
        return false;
    }
    // 0.33.2 Crowded-seed senescence: ONLY on a planetoid (owner >= 0) AND when >= 2 other seeds
    // of the exact same type sit within 5 px! Isolated dormant seeds in soil or space NEVER decay.
    if (isSeedMaterial(particle.material) && particle.lifeId == 0 && particle.owner >= 0 &&
        ((tickCount_ + static_cast<std::uint64_t>(handle)) & 63U) == 0U) {
        const int sx = particle.x(), sy = particle.y();
        int sameNear = 0;
        for (int dy = -5; dy <= 5 && sameNear < 2; ++dy) {
            for (int dx = -5; dx <= 5 && sameNear < 2; ++dx) {
                if ((dx == 0 && dy == 0) || dx * dx + dy * dy > 25) continue;
                const int nx = sx + dx, ny = sy + dy;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const auto* nq = particles_.get(planetoid_.grid.at(nx, ny));
                if (nq && nq->lifeId == 0 && nq->material == particle.material) ++sameNear;
            }
        }
        if (sameNear >= 2 && (rng_() % 28U) == 0U) {
            const Material decayed = ((rng_() % 10U) < 7U) ? Material::Soil : Material::Rot;
            seedOrigins_.erase(handle);
            particle.material = decayed;
            particle.mass = defaultParticleMass(decayed);
            particle.aux0 = particle.aux1 = 0;
            planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, decayed);
            planetoid_.grid.disturb(sx, sy, particle.owner);
            ++visualRevision_;
            return true;
        }
    }
    // 0.35.2 Shallowly buried seeds slowly push/swap upward through 1-3 px of loose powder to reach
    // the surface (or Water for KelpSeed) so they don't get permanently trapped just under the soil!
    if (isSeedMaterial(particle.material) && particle.lifeId == 0 && particle.solidGroup == 0 &&
        particle.owner >= 0 && particle.material != Material::CoreSpore &&
        particle.material != Material::BurrowerEgg &&
        ((tickCount_ + static_cast<std::uint64_t>(handle)) % 48U) == 0U) {
        const int sx = particle.x(), sy = particle.y();
        const FieldSample g = gravityAt(float(sx) + 0.5f, float(sy) + 0.5f);
        if (g.strength > 0.01f) {
            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
            const int ux = std::clamp(int(std::lround(-g.x / gm)), -1, 1);
            const int uy = std::clamp(int(std::lround(-g.y / gm)), -1, 1);
            if (ux != 0 || uy != 0) {
                const int ax = sx + ux, ay = sy + uy;
                if (planetoid_.grid.inBounds(ax, ay)) {
                    const ParticleHandle ah = planetoid_.grid.at(ax, ay);
                    const auto* aq = ah ? particles_.get(ah) : nullptr;
                    if (aq && aq->lifeId == 0 && aq->solidGroup == 0 && aq->membraneId == 0 &&
                        !isSolid(aq->material) && !isLiquid(aq->material) && !isGas(aq->material) &&
                        !isSeedMaterial(aq->material)) {
                        const bool wantWater = (particle.material == Material::KelpSeed);
                        bool openAbove = false;
                        for (int step = 2; step <= 4; ++step) {
                            const int ex = sx + ux * step, ey = sy + uy * step;
                            if (!planetoid_.grid.inBounds(ex, ey)) break;
                            const ParticleHandle eh = planetoid_.grid.at(ex, ey);
                            if (!eh) { if (!wantWater) openAbove = true; break; }
                            const auto* eq = particles_.get(eh);
                            if (!eq) break;
                            if (wantWater && (eq->material == Material::Water || eq->material == Material::Brine)) {
                                openAbove = true; break;
                            }
                            if (!wantWater && isFreeGas(*eq)) { openAbove = true; break; }
                            if (isSolid(eq->material) || eq->solidGroup != 0) break;
                        }
                        if (openAbove && (rng_() % 3U) == 0U) {
                            swapParticles(handle, ah);
                            planetoid_.grid.disturb(ax, ay, particle.owner);
                            ++visualRevision_;
                            return false;
                        }
                    }
                }
            }
        }
    }
    if ((particle.material == Material::MethanSpore || particle.material == Material::ThermoSpore ||
                particle.material == Material::SerpSpore   || particle.material == Material::CarbSpore ||
                particle.material == Material::CryoSpore   || particle.material == Material::BurrowerEgg ||
                particle.material == Material::VineSeed    || particle.material == Material::CoreSpore ||
                particle.material == Material::BlackDaisySeed || particle.material == Material::WhiteDaisySeed ||
                particle.material == Material::RedFlowerSeed || particle.material == Material::OrangeFlowerSeed ||
                particle.material == Material::YellowFlowerSeed || particle.material == Material::GreenFlowerSeed ||
                particle.material == Material::BlueFlowerSeed || particle.material == Material::PurpleFlowerSeed ||
                particle.material == Material::PodSeed || particle.material == Material::FleshSeed ||
                particle.material == Material::BalloonSpore ||
                particle.material == Material::PlastSpore ||
                particle.material == Material::CoralFragment) && particle.lifeId == 0) {
        // Active germinating seeds (aux0 > 0) check every 8 ticks; on large worlds (>15k scheduled),
        // settled dormant seeds check every 32 ticks to eliminate late-game Powder slowdown!
        const std::uint64_t seedMask = (particle.aux0 == 0 && scheduled_.size() > 15000 && particle.blockedTicks >= 8) ? 31U : 7U;
        if (((tickCount_ + static_cast<std::uint64_t>(handle)) & seedMask) == 0U) {
            const int px = particle.x(), py = particle.y();
            const Material m = particle.material;
            SpeciesId targetSp = SpeciesId::None;
            float minT = -50.0f, maxT = 100.0f;
            if (m == Material::MethanSpore) { targetSp = SpeciesId::Methanogen;    minT = -75.0f; maxT = 50.0f; }
            else if (m == Material::ThermoSpore) { targetSp = SpeciesId::Thermophile;   minT = 25.0f;  maxT = 220.0f; }
            else if (m == Material::SerpSpore)   { targetSp = SpeciesId::Serpentinizer; minT = 2.0f;   maxT = 145.0f; }
            else if (m == Material::CarbSpore)   { targetSp = SpeciesId::Carbonate;     minT = 10.0f;  maxT = 180.0f; }
            else if (m == Material::CryoSpore)   { targetSp = SpeciesId::CryoLichen;    minT = -140.0f; maxT = 120.0f; }
            else if (m == Material::BurrowerEgg) { targetSp = SpeciesId::Burrower;      minT = -25.0f; maxT = 70.0f; }
            else if (m == Material::VineSeed)    { targetSp = SpeciesId::DeepVine;      minT = -70.0f; maxT = 90.0f; }
            else if (m == Material::CoreSpore)   { targetSp = SpeciesId::CoreEater;     minT = -40.0f; maxT = 420.0f; }
            else if (m == Material::BlackDaisySeed)   { targetSp = SpeciesId::BlackDaisy;   minT = -30.0f; maxT = 80.0f; }
            else if (m == Material::WhiteDaisySeed)   { targetSp = SpeciesId::WhiteDaisy;   minT = -30.0f; maxT = 80.0f; }
            else if (m == Material::RedFlowerSeed)    { targetSp = SpeciesId::RedFlower;    minT = -20.0f; maxT = 65.0f; }
            else if (m == Material::OrangeFlowerSeed) { targetSp = SpeciesId::OrangeFlower; minT = -15.0f; maxT = 55.0f; }
            else if (m == Material::YellowFlowerSeed) { targetSp = SpeciesId::YellowFlower; minT = 10.0f;  maxT = 120.0f; }
            else if (m == Material::GreenFlowerSeed)  { targetSp = SpeciesId::GreenFlower;  minT = -20.0f; maxT = 65.0f; }
            else if (m == Material::BlueFlowerSeed)   { targetSp = SpeciesId::BlueFlower;   minT = -20.0f; maxT = 50.0f; }
            else if (m == Material::PurpleFlowerSeed) { targetSp = SpeciesId::PurpleFlower; minT = -110.0f; maxT = 25.0f; }
            else if (m == Material::PodSeed)          { targetSp = SpeciesId::PitcherPod;   minT = -15.0f; maxT = 60.0f; }
            else if (m == Material::FleshSeed)        { targetSp = SpeciesId::Fleshflower;  minT = -10.0f; maxT = 52.0f; }
            else if (m == Material::BalloonSpore)     { targetSp = SpeciesId::Balloon;      minT = -40.0f; maxT = 110.0f; }
            else if (m == Material::PlastSpore)       { targetSp = SpeciesId::Plastivore;   minT = -30.0f; maxT = 75.0f; }
            else if (m == Material::CoralFragment)    { targetSp = SpeciesId::FlareCoral;   minT = 800.0f; maxT = 9999.0f; }

            const bool inSanc = !sanctuaryFields_.empty() && inActiveSanctuary(px, py);
            const bool tempOk = inSanc || (particle.temperature >= minT && particle.temperature <= maxT);
            bool groundOk = false, envOk = false;
            auto hasNear = [&](int rad, auto pred) {
                const int r2 = rad * rad;
                const int step = (rad >= 8 && scheduled_.size() > 15000) ? 2 : 1;
                const std::uint64_t shift = (seedMask == 31U) ? 5ULL : 3ULL;
                const int offX = (step == 2) ? int((tickCount_ >> shift) & 1ULL) : 0;
                const int offY = (step == 2) ? int((tickCount_ >> (shift + 1ULL)) & 1ULL) : 0;
                for (int dy = -rad + offY; dy <= rad; dy += step) {
                    for (int dx = -rad + offX; dx <= rad; dx += step) {
                        if (dx * dx + dy * dy > r2 || (dx == 0 && dy == 0)) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (q && pred(*q)) return true;
                    }
                }
                return false;
            };

            if (tempOk) {
                if (m == Material::SerpSpore || m == Material::CarbSpore) {
                    groundOk = hasNear(2, [](const Particle& q) { return q.material == Material::Basalt || q.material == Material::Olivine; });
                } else if (m == Material::ThermoSpore) {
                    groundOk = hasNear(4, [](const Particle& q) { return q.material == Material::Sulfur; });
                } else if (m == Material::CoreSpore) {
                    groundOk = hasNear(2, [](const Particle& q) { return isTreeGround(q.material) || isCoreMetal(q.material); });
                } else if (m == Material::VineSeed) {
                    groundOk = hasNear(1, [](const Particle& q) { return isTreeGround(q.material); });
                    if (groundOk && hasNear(2, [](const Particle& q) {
                        return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::DeepVine;
                    })) groundOk = false;
                } else if (m == Material::PurpleFlowerSeed) {
                    groundOk = hasNear(2, [](const Particle& q) {
                        return isTreeGround(q.material) || q.material == Material::Ice || q.material == Material::SolidAmmonia;
                    });
                } else if (m == Material::YellowFlowerSeed) {
                    groundOk = hasNear(2, [](const Particle& q) { return isTreeGround(q.material) || q.material == Material::Sulfur; });
                } else if (m == Material::OrangeFlowerSeed) {
                    groundOk = hasNear(2, [](const Particle& q) { return isTreeGround(q.material); });
                } else if (m == Material::BalloonSpore) {
                    groundOk = hasNear(2, [](const Particle& q) { return isTreeGround(q.material); }) &&
                               hasNear(4, [](const Particle& q) { return q.lifeId == 0 && isBalloonOrganic(q.material); });
                } else if (m == Material::PlastSpore) {
                    groundOk = hasNear(4, [](const Particle& q) {
                        return q.lifeId == 0 && q.solidGroup == 0 && q.membraneId == 0 &&
                               (q.material == Material::Plastic || q.material == Material::Soap);
                    });
                } else if (m == Material::CoralFragment) {
                    // Check 8-connected neighbors (r2 <= 2) so fragments wedged on 45-deg Starstuff corners germinate too!
                    groundOk = false;
                    for (int dy = -1; dy <= 1 && !groundOk; ++dy) {
                        for (int dx = -1; dx <= 1 && !groundOk; ++dx) {
                            if (dx == 0 && dy == 0) continue;
                            const int nx = px + dx, ny = py + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            if (const auto* q = particles_.get(planetoid_.grid.at(nx, ny)); q && q->material == Material::Starstuff)
                                groundOk = true;
                        }
                    }
                } else {
                    groundOk = hasNear(2, [](const Particle& q) { return isTreeGround(q.material); });
                }
            }
            if (groundOk) {
                if (inSanc && m != Material::BurrowerEgg) {
                    envOk = true;
                } else if (m == Material::MethanSpore) {
                    envOk = hasNear(12, [](const Particle& q) { return q.material == Material::CO2 || q.material == Material::Hydrogen; });
                } else if (m == Material::ThermoSpore) {
                    envOk = hasNear(12, [](const Particle& q) { return q.material == Material::Oxygen || q.material == Material::Hydrogen; });
                } else if (m == Material::SerpSpore) {
                    envOk = hasNear(8, [](const Particle& q) { return q.material == Material::Water || q.material == Material::Brine; });
                } else if (m == Material::CarbSpore) {
                    envOk = hasNear(12, [](const Particle& q) { return q.material == Material::CO2; });
                } else if (m == Material::CryoSpore) {
                    envOk = hasNear(12, [](const Particle& q) { return q.material == Material::Nitrogen || q.material == Material::Ammonia; });
                } else if (m == Material::VineSeed) {
                    envOk = hasNear(14, [](const Particle& q) { return isFreeGas(q); });
                } else if (m == Material::BlackDaisySeed || m == Material::WhiteDaisySeed ||
                           m == Material::RedFlowerSeed || m == Material::OrangeFlowerSeed ||
                           m == Material::YellowFlowerSeed || m == Material::GreenFlowerSeed ||
                           m == Material::BlueFlowerSeed || m == Material::PurpleFlowerSeed) {
                    const bool hasAtmo = hasNear(12, [&](const Particle& q) {
                        return isFreeGas(q) || (m == Material::PurpleFlowerSeed &&
                                                (q.material == Material::LiquidAmmonia || q.material == Material::SolidAmmonia));
                    });
                    const bool crowded = hasNear(4, [](const Particle& q) {
                        const auto sp = static_cast<SpeciesId>(q.lifeSpecies);
                        return q.lifeId != 0 && (sp == SpeciesId::BlackDaisy || sp == SpeciesId::WhiteDaisy || isRainbowFlower(sp));
                    });
                    const bool foodOk = (m != Material::OrangeFlowerSeed) || hasNear(18, [](const Particle& q) {
                        return q.lifeId == 0 && q.membraneId == 0 &&
                               (q.material == Material::Methane || q.material == Material::Oil);
                    });
                    envOk = hasAtmo && !crowded && foodOk;
                } else if (m == Material::PodSeed) {
                    const bool hasAtmo = hasNear(12, [](const Particle& q) { return isFreeGas(q); });
                    const bool crowded = hasNear(5, [](const Particle& q) {
                        return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::PitcherPod;
                    });
                    envOk = hasAtmo && !crowded;
                } else if (m == Material::FleshSeed) {
                    const bool hasO2 = hasNear(12, [](const Particle& q) { return q.material == Material::Oxygen; });
                    const bool crowded = hasNear(7, [](const Particle& q) {
                        return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Fleshflower;
                    });
                    envOk = hasO2 && !crowded;
                } else if (m == Material::BalloonSpore) {
                    bool exposed = false;
                    for (int dy = -1; dy <= 1 && !exposed; ++dy) {
                        for (int dx = -1; dx <= 1 && !exposed; ++dx) {
                            if (dx == 0 && dy == 0) continue;
                            const int nx = particle.x() + dx, ny = particle.y() + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                            if (!nh) { exposed = true; break; }
                            if (const auto* nq = particles_.get(nh); nq && isGas(nq->material) && nq->membraneId == 0) { exposed = true; break; }
                        }
                    }
                    // Also check 3 px of clear headroom radially upward so balloons don't sprout under overhangs/mushrooms!
                    bool headroom = exposed;
                    if (headroom) {
                        const FieldSample g = gravityAt(float(particle.x()) + 0.5f, float(particle.y()) + 0.5f);
                        float ux = 0.0f, uy = -1.0f;
                        if (g.strength > 0.0f) {
                            const float gm = std::max(1e-4f, std::hypot(g.x, g.y));
                            ux = -g.x / gm; uy = -g.y / gm;
                        }
                        for (int step = 2; step <= 4; ++step) {
                            const int hx = particle.x() + int(std::lround(ux * float(step)));
                            const int hy = particle.y() + int(std::lround(uy * float(step)));
                            if (!planetoid_.grid.inBounds(hx, hy)) { headroom = false; break; }
                            if (const ParticleHandle hh = planetoid_.grid.at(hx, hy)) {
                                const auto* hq = particles_.get(hh);
                                if (!hq || !isGas(hq->material) || hq->membraneId != 0) { headroom = false; break; }
                            }
                        }
                    }
                    const bool hasNonH2 = headroom && hasNear(14, [](const Particle& q) {
                        return isGas(q.material) && q.membraneId == 0 && q.material != Material::Hydrogen;
                    });
                    const bool crowded = hasNear(10, [](const Particle& q) {
                        return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Balloon;
                    });
                    envOk = hasNonH2 && !crowded;
                } else if (m == Material::PlastSpore) {
                    bool exposed = false;
                    for (int dy = -1; dy <= 1 && !exposed; ++dy) {
                        for (int dx = -1; dx <= 1 && !exposed; ++dx) {
                            if (dx == 0 && dy == 0) continue;
                            const int nx = px + dx, ny = py + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                            if (!nh) { exposed = true; break; }
                            if (const auto* nq = particles_.get(nh); nq && isGas(nq->material) && nq->membraneId == 0) { exposed = true; break; }
                        }
                    }
                    const bool crowded = hasNear(3, [](const Particle& q) {
                        return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Plastivore;
                    });
                    envOk = exposed && !crowded;
                } else if (m == Material::CoralFragment) {
                    envOk = !hasNear(4, [](const Particle& q) {
                        return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::FlareCoral;
                    });
                } else if (m == Material::BurrowerEgg) {
                    // 0.36.2 Burrower population cap: don't hatch if another Burrower is within 10 px
                    // or if this planetoid already hosts >= 10 living Burrowers!
                    const bool nearBurr = hasNear(10, [](const Particle& q) {
                        return q.lifeId != 0 && static_cast<SpeciesId>(q.lifeSpecies) == SpeciesId::Burrower;
                    });
                    if (nearBurr) {
                        envOk = false;
                    } else {
                        const std::uint64_t hereBody = exclusiveBodyAt(px, py);
                        int worldBurr = 0;
                        for (const auto& o : organisms_) {
                            if (!o.alive || o.species != SpeciesId::Burrower || o.body.empty()) continue;
                            const auto* op = particles_.get(o.body[0]);
                            if (!op) continue;
                            if (hereBody != 0 ? (exclusiveBodyAt(op->x(), op->y()) == hereBody)
                                              : ((op->x() - px) * (op->x() - px) + (op->y() - py) * (op->y() - py) <= 80 * 80)) {
                                if (++worldBurr >= 10) break;
                            }
                        }
                        envOk = (worldBurr < 10);
                    }
                } else {
                    // CoreSpore wakes up anywhere on suitable ground/temp!
                    envOk = true;
                }
            }
            if (tempOk && groundOk && envOk) {
                // 0.29.1 Competitive / overpopulation suppression for the 4 low-requirement generalists
                // (BlackDaisy, WhiteDaisy, PitcherPod, Balloon): when rarer specialist seeds or specialist
                // species are present on the same planetoid, suppress generalist germination so diverse
                // ecosystems (like Eden over 100k ticks) aren't monocultured by generalists — while
                // leaving Daisyworld (which has no specialists) completely unaffected!
                const bool isGeneralist = (m == Material::BlackDaisySeed || m == Material::WhiteDaisySeed ||
                                           m == Material::PodSeed || m == Material::BalloonSpore);
                bool suppressed = false;
                if (isGeneralist) {
                    const bool nearRarerSpore = hasNear(18, [](const Particle& q) {
                        return isSeedMaterial(q.material) &&
                               q.material != Material::BlackDaisySeed && q.material != Material::WhiteDaisySeed &&
                               q.material != Material::PodSeed && q.material != Material::BalloonSpore;
                    });
                    const std::uint64_t hereBody = exclusiveBodyAt(particle.x(), particle.y());
                    int ownCount = 0;
                    int specialistOrgs = 0;
                    for (const auto& o : organisms_) {
                        if (!o.alive || o.body.empty()) continue;
                        const auto* op = particles_.get(o.body[0]);
                        if (!op) continue;
                        const bool sameWorld = (hereBody != 0)
                            ? (exclusiveBodyAt(op->x(), op->y()) == hereBody)
                            : ((op->x() - particle.x()) * (op->x() - particle.x()) +
                               (op->y() - particle.y()) * (op->y() - particle.y()) <= 64 * 64);
                        if (!sameWorld) continue;
                        if (o.species == targetSp) {
                            ++ownCount;
                        } else if (o.species != SpeciesId::BlackDaisy && o.species != SpeciesId::WhiteDaisy &&
                                   o.species != SpeciesId::PitcherPod && o.species != SpeciesId::Balloon) {
                            ++specialistOrgs;
                        }
                    }
                    if (nearRarerSpore || specialistOrgs > 0) {
                        const int cap = (m == Material::BalloonSpore) ? 7 : 9;
                        if (nearRarerSpore && ownCount >= 2) {
                            suppressed = true;
                        } else if (specialistOrgs > 0 && ownCount >= cap) {
                            suppressed = true;
                        } else {
                            int skipPct = 0;
                            if (nearRarerSpore) skipPct = std::max(skipPct, 92);
                            if (ownCount >= 4) skipPct = std::max(skipPct, std::min(97, 72 + (ownCount - 4) * 6));
                            if (skipPct > 0 && int(rng_() % 100U) < skipPct) suppressed = true;
                        }
                    }
                }
                if (!suppressed) {
                    if (particle.aux0 <= 0) particle.aux0 = 4 + int(rng_() % 4U);
                    if (--particle.aux0 <= 0) return sproutFromSeed(handle, targetSp);
                    planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                }
            } else if (particle.aux0 > 0) {
                if (particle.aux0 < 8) ++particle.aux0;
            }
        }
        return false;
    } else if (particle.material == Material::YeastSpore && particle.lifeId == 0) {
        // Hardy panspermia spore: survives vacuum & extreme cold; wakes up as Yeast when warm,
        // near Soil/Rot, and Ethanol concentration is safe!
        const std::uint64_t yeastMask = (particle.aux0 == 0 && scheduled_.size() > 15000 && particle.blockedTicks >= 8) ? 31U : 7U;
        if (((tickCount_ + static_cast<std::uint64_t>(handle)) & yeastMask) == 0U) {
            const int px = particle.x(), py = particle.y();
            const bool tempOk = (particle.temperature >= 2.0f && particle.temperature <= 46.0f);
            bool soilOk = false, ethOk = true;
            if (tempOk) {
                for (int dy = -2; dy <= 2 && !soilOk; ++dy) {
                    for (int dx = -2; dx <= 2 && !soilOk; ++dx) {
                        if (dx * dx + dy * dy > 4) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (q && (q->material == Material::Soil || q->material == Material::Rot)) soilOk = true;
                    }
                }
            }
            if (soilOk) {
                int ethCount = 0;
                for (int dy = -5; dy <= 5 && ethOk; ++dy) {
                    for (int dx = -5; dx <= 5 && ethOk; ++dx) {
                        if (dx * dx + dy * dy > 25) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (q && q->material == Material::Ethanol && ++ethCount > 6) ethOk = false;
                    }
                }
            }
            if (tempOk && soilOk && ethOk) {
                if (particle.aux0 <= 0) particle.aux0 = 4 + int(rng_() % 4U);
                if (--particle.aux0 <= 0) return sproutFromSeed(handle, SpeciesId::Yeast);
                planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
            } else if (particle.aux0 > 0) {
                if (particle.aux0 < 8) ++particle.aux0;
            }
        }
        return false;
    } else if ((particle.material == Material::GrassSeed || particle.material == Material::TreeSeed ||
                particle.material == Material::KelpSeed || particle.material == Material::Spore ||
                particle.material == Material::MossSeed || particle.material == Material::MoldSpore) && particle.lifeId == 0) {
        // Active germinating seeds (aux0 > 0) check every 8 ticks; on large worlds (>15k scheduled),
        // settled dormant seeds check every 32 ticks to eliminate late-game Powder slowdown!
        const std::uint64_t seedMask = (particle.aux0 == 0 && scheduled_.size() > 15000 && particle.blockedTicks >= 8) ? 31U : 7U;
        if (((tickCount_ + static_cast<std::uint64_t>(handle)) & seedMask) == 0U) {
            const bool isTree = (particle.material == Material::TreeSeed);
            const bool isKelp = (particle.material == Material::KelpSeed);
            const bool isSpore = (particle.material == Material::Spore);
            const bool isMoss = (particle.material == Material::MossSeed);
            const bool isMold = (particle.material == Material::MoldSpore);
            const int px = particle.x(), py = particle.y();
            auto rotSeed = [&]() {
                particle.material = Material::Rot;
                particle.mass = defaultParticleMass(Material::Rot);
                particle.aux0 = particle.aux1 = 0;
                planetoid_.grid.layer(particle.owner).replace(particle.local.x, particle.local.y, handle, Material::Rot);
                planetoid_.grid.disturb(px, py, particle.owner);
                ++visualRevision_;
                return true;
            };
            // Crowding check: if surrounded by living plants (>=3 cardinal neighbors alive, or boxed in with live plants),
            // give up after ~18 checks (~144 ticks) and decay into Rot!
            constexpr Cell dirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            int liveAdj = 0, openAdj = 0;
            for (Cell d : dirs) {
                const int nx = px + d.x, ny = py + d.y;
                if (!planetoid_.grid.inBounds(nx, ny)) continue;
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh) { ++openAdj; continue; }
                const auto* q = particles_.get(nh);
                if (!q || isFreeGas(*q) || (isKelp && (q->material == Material::Water || q->material == Material::Brine))) ++openAdj;
                else if (q->lifeId != 0) ++liveAdj;
            }
            if (liveAdj >= 3 || (liveAdj >= 2 && openAdj == 0)) {
                if (!isTree && particle.material != Material::GrassSeed) {
                    const int rotLim = (seedMask == 31U) ? 5 : 18;
                    if (++particle.aux1 >= rotLim) return rotSeed();
                    planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                }
                return false;
            }
            // Tree seeds require NO living Tree within 5 px; Kelp & Grass seeds require NO same-species life within 2 px!
            const bool isGrass = (particle.material == Material::GrassSeed);
            if (isTree || isKelp || isGrass) {
                const int rad = isTree ? 5 : 2;
                const int r2 = rad * rad;
                bool tooClose = false;
                for (int dy = -rad; dy <= rad && !tooClose; ++dy) {
                    for (int dx = -rad; dx <= rad && !tooClose; ++dx) {
                        if (dx * dx + dy * dy > r2) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (!q || q->lifeId == 0) continue;
                        const auto sp = static_cast<SpeciesId>(q->lifeSpecies);
                        if (isTree && sp == SpeciesId::Tree) tooClose = true;
                        if (isKelp && sp == SpeciesId::Kelp) tooClose = true;
                        if (isGrass && sp == SpeciesId::Grass) tooClose = true;
                    }
                }
                if (tooClose) {
                    particle.aux0 = 0;
                    if (!isTree && !isGrass) {
                        const int rotLim = (seedMask == 31U) ? 30 : 120;
                        if (++particle.aux1 >= rotLim) return rotSeed();
                        planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                    }
                    return false;
                }
            }
            // Mushroom Spores (4 px), MossSeeds (4 px), and MoldSpores (2 px) space out from same-species life.
            if (isSpore || isMoss || isMold) {
                const SpeciesId wantSp = isSpore ? SpeciesId::Mushroom : (isMoss ? SpeciesId::Moss : SpeciesId::Mold);
                const int rad = isMold ? 2 : 4;
                const int r2 = rad * rad;
                bool nearSame = false;
                for (int dy = -rad; dy <= rad && !nearSame; ++dy) {
                    for (int dx = -rad; dx <= rad && !nearSame; ++dx) {
                        if (dx * dx + dy * dy > r2 || (dx == 0 && dy == 0)) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (q && q->lifeId != 0 && static_cast<SpeciesId>(q->lifeSpecies) == wantSp) nearSame = true;
                    }
                }
                if (nearSame) {
                    particle.aux0 = 0;
                    const int rotLim = (seedMask == 31U) ? 5 : 18;
                    if (++particle.aux1 >= rotLim) return rotSeed();
                    planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
                    return false;
                }
            }
            particle.aux1 = 0;

            const float minT = isMold ? -50.0f : (isTree || isSpore) ? -30.0f : isMoss ? -15.0f : -5.0f;
            const float maxT = isMold ? 80.0f : (isKelp || isMoss) ? 45.0f : 50.0f;
            const bool inSanc2 = !sanctuaryFields_.empty() && inActiveSanctuary(px, py);
            const bool tempOk = inSanc2 || (particle.temperature >= minT && particle.temperature <= maxT);
            bool groundOk = false, envOk = false;
            if (tempOk) {
                // Must be touching ground (8-connected) so the sprouted plant starts rooted!
                for (int dy = -1; dy <= 1 && !groundOk; ++dy) {
                    for (int dx = -1; dx <= 1 && !groundOk; ++dx) {
                        if (dx == 0 && dy == 0) continue;
                        const int nx = px + dx, ny = py + dy;
                        if (!planetoid_.grid.inBounds(nx, ny)) continue;
                        const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                        if (!q) continue;
                        if ((isTree || isKelp || isSpore || isMoss || isMold)
                            ? isTreeGround(q->material)
                            : isGrassRootGround(q->material))
                            groundOk = true;
                    }
                }
            }
            if (groundOk) {
                if (inSanc2) {
                    envOk = true;
                } else if (isKelp) {
                    // Kelp must be submerged in Water or Brine (within 2 px).
                    for (int dy = -2; dy <= 2 && !envOk; ++dy) {
                        for (int dx = -2; dx <= 2 && !envOk; ++dx) {
                            if (dx * dx + dy * dy > 4) continue;
                            const int nx = px + dx, ny = py + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                            if (q && (q->material == Material::Water || q->material == Material::Brine)) envOk = true;
                        }
                    }
                } else if (isMold) {
                    // Mold tolerates any gas atmosphere within 12 px (stride-2 on large worlds)!
                    const int step = (scheduled_.size() > 15000) ? 2 : 1;
                    const std::uint64_t shift = (seedMask == 31U) ? 5ULL : 3ULL;
                    const int offX = (step == 2) ? int((tickCount_ >> shift) & 1ULL) : 0;
                    const int offY = (step == 2) ? int((tickCount_ >> (shift + 1ULL)) & 1ULL) : 0;
                    for (int dy = -12 + offY; dy <= 12 && !envOk; dy += step) {
                        for (int dx = -12 + offX; dx <= 12 && !envOk; dx += step) {
                            if (dx * dx + dy * dy > 144) continue;
                            const int nx = px + dx, ny = py + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                            if (q && isFreeGas(*q)) envOk = true;
                        }
                    }
                } else {
                    const int atmoR = (isTree || isSpore) ? 12 : 10;
                    const int atmoR2 = atmoR * atmoR;
                    const int step = (scheduled_.size() > 15000) ? 2 : 1;
                    const std::uint64_t shift = (seedMask == 31U) ? 5ULL : 3ULL;
                    const int offX = (step == 2) ? int((tickCount_ >> shift) & 1ULL) : 0;
                    const int offY = (step == 2) ? int((tickCount_ >> (shift + 1ULL)) & 1ULL) : 0;
                    for (int dy = -atmoR + offY; dy <= atmoR && !envOk; dy += step) {
                        for (int dx = -atmoR + offX; dx <= atmoR && !envOk; dx += step) {
                            if (dx * dx + dy * dy > atmoR2) continue;
                            const int nx = px + dx, ny = py + dy;
                            if (!planetoid_.grid.inBounds(nx, ny)) continue;
                            const auto* q = particles_.get(planetoid_.grid.at(nx, ny));
                            if (q && (q->material == Material::Oxygen || q->material == Material::CO2)) envOk = true;
                        }
                    }
                }
            }
            if (tempOk && groundOk && envOk) {
                if (particle.aux0 <= 0) particle.aux0 = 6 + int(rng_() % 6U); // ~48-88 ticks
                if (--particle.aux0 <= 0) {
                    const SpeciesId sp = isTree ? SpeciesId::Tree
                                       : isKelp ? SpeciesId::Kelp
                                       : isSpore ? SpeciesId::Mushroom
                                       : isMoss ? SpeciesId::Moss
                                       : isMold ? SpeciesId::Mold
                                       : SpeciesId::Grass;
                    return sproutFromSeed(handle, sp);
                }
                planetoid_.grid.layer(particle.owner).disturb(particle.local.x, particle.local.y);
            } else if (particle.aux0 > 0) {
                // Gently pause/back off instead of losing all germination progress from a brief gas gap.
                if (particle.aux0 < 12) ++particle.aux0;
            }
        }
        return false;
    }

    // 2. O(1) fast-path: non-reactive materials return immediately (~1 ns).
    const int slot = materialId(particle.material) + MatIndexOffset;
    if (slot < 0 || slot >= MatIndexSpan) return false;
    const auto& bucket = activeRuleIndex()[static_cast<std::size_t>(slot)];
    if (bucket.count == 0) return false;

    const auto& table = makeReactionTable();
    const int px = particle.x(), py = particle.y();
    const ChunkGrid* fastLayer = planetoid_.grid.singleLayer(px, py, 3, particle.owner);
    const int fastOx = fastLayer ? fastLayer->offset.x : 0;
    const int fastOy = fastLayer ? fastLayer->offset.y : 0;

    auto materialQuickMatch = [](const ReagentSpec& spec, Material m) -> bool {
        switch (spec.match) {
            case ReagentMatch::Exact: return m == spec.material;
            case ReagentMatch::FireOrPlasma: return m == Material::Fire || m == Material::Plasma;
            case ReagentMatch::AnyAmmonia:
                return m == Material::Ammonia || m == Material::LiquidAmmonia || m == Material::SolidAmmonia;
            case ReagentMatch::AnyOxygen:
                return m == Material::Oxygen || m == Material::LiquidOxygen || m == Material::SolidOxygen;
            case ReagentMatch::AnyFusedSolid:
            case ReagentMatch::AnyUnfusedFuseable:
                return isFuseable(m);
            case ReagentMatch::None: return false;
        }
        return false;
    };

    // Lazy 1-pass stack cache for the 8 radius-1 neighbors so multi-rule
    // primaries (like Fire with 15 rules) only touch the grid once.
    bool r1Ready = false;
    int r1Count = 0;
    ParticleHandle r1Handles[8]{};
    Material r1Mats[8]{};
    auto populateR1 = [&]() {
        r1Ready = true;
        const auto& offsets = ringOffsets(1);
        for (const Cell d : offsets) {
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (fastLayer) {
                const Material nm = fastLayer->materialAt(nx - fastOx, ny - fastOy);
                if (nm == Material{}) continue;
                const ParticleHandle nh = fastLayer->at(nx - fastOx, ny - fastOy);
                if (!nh || nh == handle) continue;
                r1Handles[r1Count] = nh;
                r1Mats[r1Count] = nm;
                ++r1Count;
            } else {
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || nh == handle) continue;
                const Particle* q = particles_.get(nh);
                if (!q) continue;
                r1Handles[r1Count] = nh;
                r1Mats[r1Count] = q->material;
                ++r1Count;
            }
        }
    };

    const bool platBoosted = (particle.material == Material::Platinum && particle.aux1 > 0);
    auto findReagent = [&](const ReagentSpec& spec, ParticleHandle exclude) -> ParticleHandle {
        const int effRadius = platBoosted ? std::min(20, (int(spec.radius) + 3) * 4) : int(spec.radius);
        if (effRadius == 1) {
            if (!r1Ready) populateR1();
            if (r1Count == 0) return 0;
            const int start = static_cast<int>(rng_() % static_cast<unsigned>(r1Count));
            for (int i = 0; i < r1Count; ++i) {
                const int idx = (start + i) % r1Count;
                const ParticleHandle nh = r1Handles[idx];
                if (nh == exclude) continue;
                if (!materialQuickMatch(spec, r1Mats[idx])) continue;
                if (spec.match != ReagentMatch::AnyFusedSolid && spec.match != ReagentMatch::AnyUnfusedFuseable)
                    return nh;
                const Particle* q = particles_.get(nh);
                if (q && matchesReagent(spec, *q)) return nh;
            }
            return 0;
        }
        const auto& offsets = ringOffsets(effRadius);
        if (offsets.empty()) return 0;
        const bool useFast = (fastLayer != nullptr && effRadius <= 3);
        const std::size_t nOff = offsets.size();
        const std::size_t maxProbes = (effRadius > 5) ? std::min<std::size_t>(nOff, 72) : nOff;
        const std::size_t start = rng_() % nOff;
        const std::size_t stride = (effRadius > 5 && nOff > maxProbes)
            ? std::max<std::size_t>(1, nOff / maxProbes)
            : 1;
        for (std::size_t i = 0; i < maxProbes; ++i) {
            const std::size_t idx = (effRadius > 5 && i < 16)
                ? i
                : ((start + i * stride) % nOff);
            const Cell d = offsets[idx];
            const int nx = px + d.x, ny = py + d.y;
            if (!planetoid_.grid.inBounds(nx, ny)) continue;
            if (useFast) {
                const Material nm = fastLayer->materialAt(nx - fastOx, ny - fastOy);
                if (nm == Material{} || !materialQuickMatch(spec, nm)) continue;
                const ParticleHandle nh = fastLayer->at(nx - fastOx, ny - fastOy);
                if (!nh || nh == exclude || nh == handle) continue;
                if (spec.match != ReagentMatch::AnyFusedSolid && spec.match != ReagentMatch::AnyUnfusedFuseable)
                    return nh;
                const Particle* q = particles_.get(nh);
                if (q && matchesReagent(spec, *q)) return nh;
            } else {
                const ParticleHandle nh = planetoid_.grid.at(nx, ny);
                if (!nh || nh == exclude || nh == handle) continue;
                const Particle* q = particles_.get(nh);
                if (q && matchesReagent(spec, *q)) return nh;
            }
        }
        return 0;
    };

    for (std::uint8_t ri = 0; ri < bucket.count; ++ri) {
        const ReactionRule& rule = table[static_cast<std::size_t>(bucket.ids[ri])];
        if (particle.temperature < rule.minTemp || particle.temperature > rule.maxTemp) continue;
        const int baseChance = platBoosted
            ? std::min(950, int(rule.chancePerMille) * 6)
            : int(rule.chancePerMille);
        if (ts == 1.0f) {
            if (baseChance < 1000 && int(rng_() % 1000U) >= baseChance) continue;
        } else {
            const double effChance = std::clamp(double(baseChance) * double(ts), 0.0, 1000.0);
            if (effChance < 1000.0) {
                const double roll = double(rng_()) * (1000.0 / 4294967296.0);
                if (roll >= effChance) continue;
            }
        }

        ParticleHandle h1 = 0, h2 = 0;
        if (rule.reagent1.match != ReagentMatch::None) {
            h1 = findReagent(rule.reagent1, 0);
            if (!h1) continue;
        }
        if (rule.reagent2.match != ReagentMatch::None) {
            h2 = findReagent(rule.reagent2, h1);
            if (!h2) continue;
        }

        bool r1Applied = true;
        if (h1) {
            if (Particle* p1 = particles_.get(h1)) {
                r1Applied = applyReactionOutcome(h1, *p1, rule.reagent1.outcome, nullptr);
            }
        }
        // Never expend Glue charges if FuseSolid failed to form a bond (e.g. isolated grain).
        if (rule.reagent1.outcome.kind == ReactionOutcomeKind::FuseSolid && !r1Applied) {
            continue;
        }
        if (h2) {
            if (Particle* p2 = particles_.get(h2)) {
                applyReactionOutcome(h2, *p2, rule.reagent2.outcome, nullptr);
            }
        }
        Particle* self = particles_.get(handle);
        if (!self) return true;
        const bool primaryChanged = applyReactionOutcome(handle, *self, rule.primaryOutcome, &rule);
        if (rule.swapWithReagent1Pct > 0 && h1 && (rng_() % 100U) < rule.swapWithReagent1Pct) {
            if (particles_.get(handle) && particles_.get(h1)) {
                swapParticles(handle, h1);
                ++visualRevision_;
            }
        }
        return primaryChanged;
    }
    return false;
}

} // namespace sim
