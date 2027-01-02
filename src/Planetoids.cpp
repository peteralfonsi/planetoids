#include "Simulation.hpp"
#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <numbers>
#include <vector>

namespace sim {
namespace {

enum class MassTier { Tiny1to4k, Small4to10k, Medium10to25k, Large25to40k, Giant40to100k };
enum class TerrainType { Barren, TerrestrialDry, TerrestrialWet, Ocean };
enum class TempRegime { Standard, Iceball, Hot, Molten };

struct CoreSpec {
    enum class Style { None, Metallic, Single, HollowAnar };
    Style style = Style::None;
    Material outer = Material::Iron;
    Material inner = Material::Gold;
    float outerRadiusFrac = 0.16f;
    float innerRadiusFrac = 0.065f;
    // HollowAnar shellworld parameters (cavity + Anar shell + optional nested core).
    float cavityRadiusFrac = 0.45f;
    Material nestedMaterial = Material{};
    float nestedRadiusFrac = 0.12f;
};

struct ReliefSpec {
    int lobes[4] = {3, 5, 9, 17};
    float amps[4] = {0.105f, 0.078f, 0.046f, 0.023f};
    float phases[4] = {0.f, 0.f, 0.f, 0.f};
};

struct StripeSpec {
    enum class Style { Symmetric, Asymmetric, Patchy, Layered };
    Style style = Style::Symmetric;
    int symmetry = 3;
    int count = 4;
    std::array<Material, 5> palette{
        Material::Basalt, Material::Granite, Material::Olivine,
        Material::Sandstone, Material::Quartz
    };
    int paletteSize = 5;
};

struct FleckRule {
    Material material = Material::Quartz;
    int chancePerThousand = 10; // probability per eligible rock pixel
    int minSize = 1;            // 1..3 pixels per fleck
    int maxSize = 3;
    float minDepth = 0.15f;     // normalized radius (0 = center, 1 = surface)
    float maxDepth = 0.92f;
};

struct CrustSpec {
    bool enabled = true;
    Material land = Material::Soil;
    Material shore = Material::Sandstone;
    float thickness = 0.064f;
    int lobes = 4;
    float phase = 0.f;
};

struct OceanSpec {
    bool enabled = true;
    bool deep = false;
    Material material = Material::Water;
    float seaFraction = 0.93f;
    float rockRadiusFraction = 1.0f;
};

struct AtmoSpec {
    bool enabled = false;
    std::vector<Material> primaries;
    std::vector<float> weights;
    Material trace = Material{};
};

struct FeatureSpec {
    bool tufaTowers = false;
    bool pumiceIslands = false;
    bool cryoliteDeposits = false;
    bool caloriteDeposits = false;
    bool dramaticMountains = false;
    bool dustRing = false;
    bool caves = false;
    bool boulders = false;
    bool quartzCrystals = false;
    bool soapLakes = false;
    bool ethanolPools = false;
    bool sulfurDeposits = false;
    Material ringMaterial = Material::Sand;
};

struct PlanetRecipe {
    bool isGasGiant = false;
    bool isAntimatter = false;
    MassTier tier = MassTier::Medium10to25k;
    float targetMass = 12000.f;
    int radius = 36;
    int moonCount = 0;

    TerrainType terrain = TerrainType::TerrestrialDry;
    TempRegime tempRegime = TempRegime::Standard;
    float temperature = AmbientTemperature;

    Material baseRock = Material::Basalt;
    ReliefSpec relief;
    StripeSpec stripes;
    CoreSpec core;
    CrustSpec crust;
    OceanSpec ocean;
    AtmoSpec atmo;
    FeatureSpec features;
    std::vector<FleckRule> flecks;
    int mixPasses = 2;
    std::function<void(Simulation&, Cell, int, float, std::mt19937&)> postFeature;
};

float randUnit(std::mt19937& rng) {
    return float(rng() & 0xFFFFFFU) / float(0x1000000U);
}

float randRange(std::mt19937& rng, float lo, float hi) {
    return lo + (hi - lo) * randUnit(rng);
}

int rollMixPasses(std::mt19937& rng) {
    const unsigned r = rng() % 100U;
    if (r < 7U)  return 0; // rare zero-mix (~7%)
    if (r < 22U) return 1;
    if (r < 40U) return 2;
    if (r < 56U) return 3;
    if (r < 70U) return 4;
    if (r < 80U) return 5;
    if (r < 88U) return 6;
    if (r < 94U) return 7;
    if (r < 98U) return 8;
    return 9;
}

// Resolve the stable equilibrium material for a generated pixel at `temp`,
// following the material's coolInto/heatInto chain (preserving Lava's origin).
Material resolvePhaseAtTemp(Material m, float temp, Material& phaseOrigin) {
    if (m == Material::Cryolite || m == Material::Calorite || m == Material::Bremsstrahlite ||
        isSolid(m)) return m;
    for (int step = 0; step < 3; ++step) {
        const auto tp = thermalProperties(m);
        if (tp.heatInto != Material{} && temp > tp.heatPoint) {
            if (tp.heatInto == Material::Lava && m != Material::GaseousRock) phaseOrigin = m;
            m = tp.heatInto;
        } else if (tp.coolInto != Material{} && temp < tp.coolPoint) {
            if (m == Material::Lava && phaseOrigin != Material{}) m = phaseOrigin;
            else m = tp.coolInto;
        } else {
            break;
        }
    }
    return m;
}

// Formalized 0.19.10 planetary distribution table.
// Both primaries and moons iterate through this same chart with different mass
// distributions (moons are capped below their primary's mass).
PlanetRecipe makePlanetRecipe(std::mt19937& rng, bool isMoon, float maxMass = 100000.f, bool allowRings = true, bool allowAntimatter = false) {
    PlanetRecipe rec;

    // 1. Top-level breakdown: gas giant or not (0% for now, ready for future).
    constexpr int gasGiantPercent = 0;
    rec.isGasGiant = !isMoon && (int(rng() % 100U) < gasGiantPercent);

    // 2. Mass tier & moon count breakdown.
    int atmoChance = 40;
    int moonChance = 0;
    int maxMoons = 0;
    if (isMoon) {
        const unsigned r = rng() % 100U;
        if (r < 40U || maxMass <= 4000.f) {
            rec.tier = MassTier::Tiny1to4k;
            const float hi = std::min(4000.f, maxMass);
            rec.targetMass = randRange(rng, 1150.f, std::max(1250.f, hi));
            atmoChance = 20;
        } else {
            rec.tier = MassTier::Small4to10k;
            const float hi = std::min(10000.f, maxMass);
            rec.targetMass = randRange(rng, std::min(4000.f, hi * 0.65f), std::max(4000.f, hi));
            atmoChance = 40;
        }
    } else {
        const unsigned r = rng() % 100U;
        if (r < 10U) {
            rec.tier = MassTier::Tiny1to4k;
            rec.targetMass = randRange(rng, 1200.f, 4000.f);
            atmoChance = 20; moonChance = 0; maxMoons = 0;
        } else if (r < 35U) {
            rec.tier = MassTier::Small4to10k;
            rec.targetMass = randRange(rng, 4000.f, 10000.f);
            atmoChance = 40; moonChance = 10; maxMoons = 1;
        } else if (r < 65U) {
            rec.tier = MassTier::Medium10to25k;
            rec.targetMass = randRange(rng, 10000.f, 25000.f);
            atmoChance = 80; moonChance = 20; maxMoons = 1;
        } else if (r < 80U) {
            rec.tier = MassTier::Large25to40k;
            rec.targetMass = randRange(rng, 25000.f, 40000.f);
            atmoChance = 90; moonChance = 40; maxMoons = 2;
        } else {
            rec.tier = MassTier::Giant40to100k;
            // Quadratic skew so the heavier end (70k-100k) is proportionally rarer.
            const float u = randUnit(rng);
            rec.targetMass = 40000.f + 60000.f * u * u;
            atmoChance = 95; moonChance = 50; maxMoons = 3;
        }
        if (int(rng() % 100U) < moonChance && maxMoons > 0) {
            if (maxMoons == 1) {
                rec.moonCount = 1;
            } else if (maxMoons == 2) {
                rec.moonCount = (rng() % 100U) < 65U ? 1 : 2;
            } else {
                const unsigned mr = rng() % 100U;
                rec.moonCount = mr < 50U ? 1 : (mr < 85U ? 2 : 3);
            }
        }
    }

    // 3. Atmosphere breakdown (two passes: primary components, then trace gas).
    rec.atmo.enabled = int(rng() % 100U) < atmoChance;
    if (rec.atmo.enabled) {
        struct WeightedGas { Material mat; int weight; };
        std::vector<WeightedGas> pool = {
            {Material::Oxygen,   60},
            {Material::CO2,      30},
            {Material::Nitrogen, 30},
            {Material::Hydrogen, 20},
            {Material::Helium,   10},
        };
        const int numPrimaries = (rng() % 2U == 0U) ? 1 : (2 + int(rng() % 3U)); // 50% single, 50% 2-4
        for (int k = 0; k < numPrimaries && !pool.empty(); ++k) {
            int totalW = 0;
            for (const auto& wg : pool) totalW += wg.weight;
            int pick = int(rng() % unsigned(totalW));
            std::size_t chosen = 0;
            for (std::size_t idx = 0; idx < pool.size(); ++idx) {
                pick -= pool[idx].weight;
                if (pick < 0) { chosen = idx; break; }
            }
            rec.atmo.primaries.push_back(pool[chosen].mat);
            rec.atmo.weights.push_back(randRange(rng, 0.35f, 1.0f));
            pool.erase(pool.begin() + static_cast<std::ptrdiff_t>(chosen));
        }
        // Pass 2: 50% chance of a trace gas (any non-plasma, non-normally-solid gas).
        if (rng() % 2U == 0U) {
            constexpr Material tracePool[] = {
                Material::Oxygen, Material::CO2, Material::Nitrogen,
                Material::Hydrogen, Material::Helium, Material::Ammonia,
                Material::Methane, Material::Chlorine, Material::Steam,
                Material::GaseousOil, Material::Smoke
            };
            const Material cand = tracePool[rng() % std::size(tracePool)];
            if (std::find(rec.atmo.primaries.begin(), rec.atmo.primaries.end(), cand) == rec.atmo.primaries.end()) {
                rec.atmo.trace = cand;
            }
        }
    }

    // 4. Temperature breakdown (independent of above).
    {
        const unsigned tr = rng() % 100U;
        if (tr < 60U) {
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = AmbientTemperature; // 20 C
        } else if (tr < 80U) {
            rec.tempRegime = TempRegime::Iceball;
            // Water barely frozen (-5 C) down to cold enough for SolidNitrogen (-225 C).
            rec.temperature = randRange(rng, -225.f, -5.f);
        } else if (tr < 90U) {
            rec.tempRegime = TempRegime::Hot;
            rec.temperature = randRange(rng, 45.f, 92.f);
        } else {
            rec.tempRegime = TempRegime::Molten;
            rec.temperature = randRange(rng, 1350.f, 2050.f);
        }
    }

    // 5. Terrain choice (Ocean excluded for 1-4k mass tier).
    {
        const unsigned tr = rng() % 100U;
        if (rec.tier == MassTier::Tiny1to4k) {
            if (tr < 36U) rec.terrain = TerrainType::Barren;
            else if (tr < 76U) rec.terrain = TerrainType::TerrestrialDry;
            else rec.terrain = TerrainType::TerrestrialWet;
        } else {
            if (tr < 30U) rec.terrain = TerrainType::Barren;
            else if (tr < 65U) rec.terrain = TerrainType::TerrestrialDry;
            else if (tr < 85U) rec.terrain = TerrainType::TerrestrialWet;
            else rec.terrain = TerrainType::Ocean;
        }
    }

    // 6. Liquid choice (when terrain has liquid): 80% Water, 10% Oil, 10% Ammonia.
    rec.ocean.enabled = (rec.terrain != TerrainType::Barren);
    rec.ocean.deep = (rec.terrain == TerrainType::Ocean);
    if (rec.ocean.enabled) {
        const unsigned lr = rng() % 100U;
        if (lr < 80U) {
            rec.ocean.material = ((rng() % 100U) < 10U) ? Material::Brine : Material::Water;
        } else if (lr < 90U) {
            rec.ocean.material = Material::Oil;
        } else {
            rec.ocean.material = Material::LiquidAmmonia;
            // Accommodate LiquidAmmonia (-77.7 C .. -33.3 C).
            if (rec.temperature > -36.f || rec.temperature < -74.f) {
                rec.temperature = randRange(rng, -66.f, -42.f);
                rec.tempRegime = TempRegime::Iceball;
            }
        }
        if (rec.terrain == TerrainType::Ocean) {
            rec.ocean.seaFraction = 1.0f;
            rec.ocean.rockRadiusFraction = randRange(rng, 0.29f, 0.36f);
        } else if (rec.terrain == TerrainType::TerrestrialWet) {
            rec.ocean.seaFraction = randRange(rng, 1.01f, 1.08f);
            rec.ocean.rockRadiusFraction = 1.0f;
        } else {
            rec.ocean.seaFraction = randRange(rng, 0.87f, 0.94f);
            rec.ocean.rockRadiusFraction = 1.0f;
        }
    } else {
        rec.ocean.seaFraction = 0.0f;
        rec.ocean.rockRadiusFraction = 1.0f;
    }

    // 7. Rock material choices (with 5% long tail of random crap for base & stripes).
    constexpr Material baseRocks[] = {
        Material::Basalt, Material::Granite, Material::Olivine, Material::Sandstone, Material::Limestone
    };
    constexpr Material stripeRocks[] = {
        Material::Basalt, Material::Granite, Material::Olivine,
        Material::Sandstone, Material::Quartz, Material::Limestone
    };
    constexpr Material randomCrap[] = {
        Material::Clay, Material::Sand, Material::Soil, Material::Slurry,
        Material::Obsidian, Material::Glass, Material::Carbon, Material::Sulfur,
        Material::Pumice, Material::Ice, Material::Iron, Material::Lead,
        Material::Gallium, Material::Soot, Material::FrozenOil
    };
    constexpr Material fleckRockMetal[] = {
        Material::Quartz, Material::Olivine, Material::Basalt, Material::Granite,
        Material::Sandstone, Material::Limestone, Material::Iron, Material::Gold, Material::Lead,
        Material::Gallium, Material::Iridium, Material::Osmium
    };
    constexpr Material fleckCrap[] = {
        Material::Carbon, Material::Sulfur, Material::Obsidian, Material::Glass,
        Material::Clay, Material::Sand, Material::Soil, Material::Slurry,
        Material::Pumice, Material::Ice, Material::Soot, Material::FrozenOil,
        Material::Bremsstrahlite
    };

    const int dominant = int(rng() % std::size(baseRocks));
    if (rng() % 100U < 5U) {
        rec.baseRock = randomCrap[rng() % std::size(randomCrap)];
    } else {
        rec.baseRock = baseRocks[dominant];
    }

    // Relief & stripes.
    auto phase = [&] { return (rng() % 6283) * 0.001f; };
    constexpr int primaryChoices[] = {1, 2, 3, 4, 5, 6};
    const int l1 = primaryChoices[rng() % std::size(primaryChoices)];
    const int l2 = l1 + 2 + int(rng() % 4U);
    const int l3 = 7 + int(rng() % 7U);
    const int l4 = 13 + int(rng() % 9U);
    rec.relief.lobes[0] = l1;
    rec.relief.lobes[1] = l2;
    rec.relief.lobes[2] = l3;
    rec.relief.lobes[3] = l4;
    rec.relief.amps[0] = (l1 == 1 ? 0.075f : 0.095f) + (int(rng() % 21) - 10) * 0.002f;
    rec.relief.amps[1] = 0.075f + (int(rng() % 21) - 10) * 0.002f;
    rec.relief.amps[2] = 0.046f;
    rec.relief.amps[3] = 0.023f;
    for (int i = 0; i < 4; ++i) rec.relief.phases[i] = phase();

    const unsigned styleRoll = rng() % 100U;
    if (styleRoll < 30U) rec.stripes.style = StripeSpec::Style::Symmetric;
    else if (styleRoll < 60U) rec.stripes.style = StripeSpec::Style::Asymmetric;
    else if (styleRoll < 82U) rec.stripes.style = StripeSpec::Style::Patchy;
    else rec.stripes.style = StripeSpec::Style::Layered;
    rec.stripes.symmetry = 2 + int(rng() % 5U);
    rec.stripes.count = 2 + int(rng() % 4U);
    rec.stripes.paletteSize = 5;
    for (int k = 0; k < 5; ++k) {
        const unsigned sr = rng() % 100U;
        if (sr < 5U) {
            rec.stripes.palette[k] = randomCrap[rng() % std::size(randomCrap)];
        } else if (sr < 8U) {
            rec.stripes.palette[k] = Material::Salt;
        } else {
            rec.stripes.palette[k] = stripeRocks[(dominant + k) % std::size(stripeRocks)];
        }
    }

    // 8. Core choices: 65% none, 15% iron/gold, 5% mercury, 5% heavy meteor, 5% anar shellworld, 5% random heavy crap.
    {
        const unsigned cr = rng() % 100U;
        if (cr < 65U) {
            rec.core.style = CoreSpec::Style::None;
        } else if (cr < 80U) {
            // 1-2 of Iron / Gold
            const unsigned sub = rng() % 3U;
            rec.core.outerRadiusFrac = 0.14f + (rng() % 7U) * 0.01f;
            if (sub == 0U) {
                rec.core.style = CoreSpec::Style::Single;
                rec.core.outer = Material::Iron;
            } else if (sub == 1U) {
                rec.core.style = CoreSpec::Style::Single;
                rec.core.outer = Material::Gold;
            } else {
                rec.core.style = CoreSpec::Style::Metallic;
                rec.core.outer = Material::Iron;
                rec.core.inner = Material::Gold;
                rec.core.innerRadiusFrac = rec.core.outerRadiusFrac * 0.45f;
            }
        } else if (cr < 85U) {
            // 5% liquid Mercury core
            rec.core.style = CoreSpec::Style::Single;
            rec.core.outer = Material::Mercury;
            rec.core.outerRadiusFrac = 0.14f + (rng() % 7U) * 0.01f;
        } else if (cr < 90U) {
            // 1-2 of heavy meteor elements (Lead, Iridium, Osmium)
            constexpr Material heavyMeteor[] = {Material::Lead, Material::Iridium, Material::Osmium};
            rec.core.outerRadiusFrac = 0.13f + (rng() % 6U) * 0.01f;
            if (rng() % 2U == 0U) {
                rec.core.style = CoreSpec::Style::Single;
                rec.core.outer = heavyMeteor[rng() % 3U];
            } else {
                rec.core.style = CoreSpec::Style::Metallic;
                const int a = int(rng() % 3U);
                int b = int(rng() % 3U);
                if (b == a) b = (a + 1) % 3;
                // Put the denser metal on the inside.
                Material ma = heavyMeteor[a], mb = heavyMeteor[b];
                if (properties(ma).density > properties(mb).density) std::swap(ma, mb);
                rec.core.outer = ma;
                rec.core.inner = mb;
                rec.core.innerRadiusFrac = rec.core.outerRadiusFrac * 0.48f;
            }
        } else if (cr < 95U) {
            // Anar shellworld (keep cavity sized safely so the rock+Anar shell stays solid).
            if (rec.tier == MassTier::Tiny1to4k || rec.terrain == TerrainType::Ocean) {
                // On tiny or deep-ocean worlds, fall back to a compact metallic core.
                rec.core.style = CoreSpec::Style::Single;
                rec.core.outer = Material::Iron;
                rec.core.outerRadiusFrac = 0.16f;
            } else {
                rec.core.style = CoreSpec::Style::HollowAnar;
                rec.core.cavityRadiusFrac = randRange(rng, 0.34f, 0.48f);
                rec.core.outerRadiusFrac = rec.core.cavityRadiusFrac + randRange(rng, 0.13f, 0.19f);
                if (rng() % 3U == 0U) {
                    constexpr Material nestedPool[] = {
                        Material::Gold, Material::Iron, Material::Calorite, Material::Cryolite, Material::Water
                    };
                    rec.core.nestedMaterial = nestedPool[rng() % std::size(nestedPool)];
                    rec.core.nestedRadiusFrac = rec.core.cavityRadiusFrac * randRange(rng, 0.25f, 0.42f);
                }
            }
        } else {
            // 5% long tail of random heavy/exotic crap
            constexpr Material heavyCrap[] = {
                Material::Lead, Material::Iridium, Material::Osmium, Material::Gold,
                Material::Iron, Material::Gallium, Material::Obsidian, Material::Quartz,
                Material::Sulfur, Material::Carbon, Material::Calorite, Material::Cryolite,
                Material::Bremsstrahlite
            };
            rec.core.style = CoreSpec::Style::Single;
            rec.core.outer = heavyCrap[rng() % std::size(heavyCrap)];
            if (rec.core.outer == Material::Bremsstrahlite && (rng() % 5U) != 0U) {
                rec.core.outer = heavyCrap[rng() % (std::size(heavyCrap) - 1)];
            }
            rec.core.outerRadiusFrac = 0.14f + (rng() % 7U) * 0.01f;
        }
    }

    // 9. Crust / topsoil configuration.
    rec.crust.enabled = !isMoon && rec.terrain != TerrainType::Ocean;
    rec.crust.land = Material::Soil;
    rec.crust.shore = Material::Sandstone;
    rec.crust.thickness = 0.064f;
    rec.crust.lobes = 2 + int(rng() % 5U);
    rec.crust.phase = phase();

    // 10. Flecks: 1-3 rules (70% rock/metal, 30% random crap) + 30% chance of 20%-density clay flecks.
    const int fleckCount = 1 + int(rng() % 3U);
    for (int f = 0; f < fleckCount; ++f) {
        Material fm = Material::Quartz;
        int chance = 12;
        if (rng() % 100U < 70U) {
            fm = fleckRockMetal[rng() % std::size(fleckRockMetal)];
            const bool rare = (fm == Material::Iridium || fm == Material::Osmium);
            chance = rare ? (2 + int(rng() % 4U)) : (7 + int(rng() % 14U));
        } else {
            fm = fleckCrap[rng() % std::size(fleckCrap)];
            if (fm == Material::Bremsstrahlite && (rng() % 5U) != 0U) {
                fm = fleckCrap[rng() % (std::size(fleckCrap) - 1)];
            }
            const bool rare = (fm == Material::Bremsstrahlite);
            chance = rare ? (2 + int(rng() % 3U)) : (7 + int(rng() % 14U));
        }
        if (fm == rec.baseRock) continue;
        FleckRule rule;
        rule.material = fm;
        rule.chancePerThousand = chance;
        rule.minSize = 1;
        rule.maxSize = 3;
        rule.minDepth = 0.12f;
        rule.maxDepth = 0.92f;
        rec.flecks.push_back(rule);
    }
    if (rng() % 100U < 30U) {
        FleckRule clayRule;
        clayRule.material = Material::Clay;
        clayRule.chancePerThousand = 200; // 20% density
        clayRule.minSize = 1;
        clayRule.maxSize = 2;
        clayRule.minDepth = 0.10f;
        clayRule.maxDepth = 0.94f;
        rec.flecks.push_back(clayRule);
    }

    // 11. Additional features.
    const bool isOcean = (rec.terrain == TerrainType::Ocean);
    rec.features.tufaTowers        = !isOcean && (rng() % 100U < 10U);
    rec.features.pumiceIslands     =  isOcean && (rng() % 100U < 20U);
    rec.features.cryoliteDeposits  = (rng() % 100U < 5U);
    rec.features.caloriteDeposits  = (rng() % 100U < 5U);
    rec.features.dramaticMountains = !isOcean && (rng() % 100U < 20U);
    rec.features.caves             = !isOcean && rec.tempRegime != TempRegime::Molten && (rng() % 100U < 30U);
    rec.features.boulders          = !isOcean && rec.tempRegime != TempRegime::Molten && (rng() % 100U < 50U);
    rec.features.quartzCrystals    = !isOcean && rec.tempRegime != TempRegime::Molten && (rng() % 100U < 13U);
    rec.features.soapLakes         = rec.tempRegime == TempRegime::Standard && (rng() % 100U < 32U);
    rec.features.ethanolPools      = rec.tempRegime == TempRegime::Standard && !isOcean && (rng() % 100U < 14U);
    rec.features.sulfurDeposits    = !isOcean && (rng() % 100U < 22U);
    if (rec.features.sulfurDeposits && !rec.ocean.enabled &&
        rec.tempRegime == TempRegime::Hot && (rng() % 100U < 55U)) {
        rec.ocean.enabled = true;
        rec.ocean.deep = false;
        rec.ocean.material = Material::SulfuricAcid;
        rec.ocean.rockRadiusFraction = 1.0f;
        rec.ocean.seaFraction = randRange(rng, 0.88f, 0.93f);
    }
    rec.features.dustRing          = allowRings && !isMoon && (rng() % 100U < 15U);
    if (rec.features.dustRing) {
        constexpr Material ringMats[] = {
            Material::Sand, Material::Basalt, Material::Granite,
            Material::Sandstone, Material::Olivine, Material::Ice, Material::Quartz
        };
        rec.features.ringMaterial = (rec.tempRegime == TempRegime::Iceball && rng() % 2U == 0U)
            ? Material::Ice : ringMats[rng() % std::size(ringMats)];
    }
    if (rec.features.dramaticMountains) {
        const float boost = randRange(rng, 1.55f, 1.95f);
        rec.relief.amps[0] *= boost;
        rec.relief.amps[1] *= randRange(rng, 1.35f, 1.65f);
        // Clay structural support inside steep upper mountain flanks.
        FleckRule mtnClay;
        mtnClay.material = Material::Clay;
        mtnClay.chancePerThousand = 240;
        mtnClay.minSize = 1;
        mtnClay.maxSize = 2;
        mtnClay.minDepth = 0.72f;
        mtnClay.maxDepth = 0.98f;
        rec.flecks.push_back(mtnClay);
    }

    // 12. Compute physical radius from targetMass and expected average density.
    float avgDensity = std::clamp(properties(rec.baseRock).density, 0.9f, 4.0f);
    if (rec.terrain == TerrainType::Ocean) {
        const float liqD = properties(rec.ocean.material).density;
        const float f = rec.ocean.rockRadiusFraction;
        avgDensity = f * f * avgDensity + (1.0f - f * f) * liqD;
    } else if (rec.core.style == CoreSpec::Style::HollowAnar) {
        const float c = rec.core.cavityRadiusFrac;
        avgDensity *= std::max(0.45f, 1.0f - c * c);
    }
    const float rawR = std::sqrt(rec.targetMass / (std::numbers::pi_v<float> * std::max(0.65f, avgDensity)));
    rec.radius = std::clamp(int(std::lround(rawR)), isMoon ? 11 : 13, isMoon ? 42 : 112);

    rec.mixPasses = rollMixPasses(rng);
    if (allowAntimatter && (rng() % 100U) < 1U) {
        rec.isAntimatter = true;
        if (rec.features.dustRing) rec.features.ringMaterial = Material::Antisand;
    }
    return rec;
}

// Helper: build a single planetoid from `rec` centered at `c` inside `world`,
// recording all spawned handles into `spawnedOut` (optional).
void buildPlanetInto(Simulation& world, const PlanetRecipe& rec, Cell c, std::mt19937& rng,
                     std::vector<ParticleHandle>* spawnedOut = nullptr) {
    const int radius = rec.radius;
    const float sea = rec.ocean.enabled
        ? (rec.ocean.deep ? float(std::max(radius, 18)) : float(radius) * rec.ocean.seaFraction)
        : 0.0f;
    const float rockRadius = float(radius) * rec.ocean.rockRadiusFraction;
    const float maxRelief = rec.relief.amps[0] + rec.relief.amps[1] + rec.relief.amps[2] + rec.relief.amps[3];
    const int extent = int(std::max(rockRadius * (1.0f + maxRelief), sea)) + 4;

    auto& grid = world.planetoid().grid;
    auto& pool = world.particles();

    auto spawnTracked = [&](Material m, int wx, int wy) -> ParticleHandle {
        if (!grid.inBounds(wx, wy) || grid.at(wx, wy)) return 0;
        if (!world.spawn(m, wx, wy)) return 0;
        const ParticleHandle h = grid.at(wx, wy);
        if (auto* p = pool.get(h); p && isPowderMaterial(m)) p->blockedTicks = MaxDelay;
        if (spawnedOut && h) spawnedOut->push_back(h);
        return h;
    };

    // Pre-roll per-stripe parameters.
    struct StripeParams {
        float depth, f1, f2, p1, p2, thickBase, thickAmp, thickFreq, thickPhase;
        Material mat;
    };
    std::array<StripeParams, 6> stripeParams{};
    const int stripeCount = std::clamp(rec.stripes.count, 0, 5);
    for (int k = 1; k <= stripeCount; ++k) {
        auto& sp = stripeParams[k];
        sp.mat = rec.stripes.palette[k % std::max(1, rec.stripes.paletteSize)];
        const float step = 0.80f / float(stripeCount + 1);
        sp.depth = step * float(k) + (int(rng() % 11) - 5) * 0.008f;
        sp.p1 = (rng() % 6283) * 0.001f;
        sp.p2 = (rng() % 6283) * 0.001f;
        sp.thickPhase = (rng() % 6283) * 0.001f;
        if (rec.stripes.style == StripeSpec::Style::Symmetric) {
            sp.f1 = float(rec.stripes.symmetry);
            sp.f2 = float(rec.stripes.symmetry * 2 + 1);
            sp.thickFreq = float(rec.stripes.symmetry);
            sp.thickBase = 0.024f;
            sp.thickAmp = 0.037f;
        } else if (rec.stripes.style == StripeSpec::Style::Asymmetric) {
            sp.f1 = float(1 + int(rng() % 5U));
            sp.f2 = float(3 + int(rng() % 7U));
            sp.thickFreq = float(1 + int(rng() % 5U));
            sp.thickBase = 0.022f;
            sp.thickAmp = 0.040f;
        } else if (rec.stripes.style == StripeSpec::Style::Patchy) {
            sp.f1 = float(2 + int(rng() % 5U));
            sp.f2 = float(5 + int(rng() % 6U));
            sp.thickFreq = float(2 + int(rng() % 6U));
            sp.thickBase = 0.008f;
            sp.thickAmp = 0.052f;
        } else {
            sp.f1 = float(1 + int(rng() % 3U));
            sp.f2 = float(3 + int(rng() % 4U));
            sp.thickFreq = float(1 + int(rng() % 3U));
            sp.thickBase = 0.036f;
            sp.thickAmp = 0.016f;
        }
    }

    auto evalRelief = [&](float t) -> float {
        return rec.relief.amps[0] * std::sin(float(rec.relief.lobes[0]) * t + rec.relief.phases[0]) +
               rec.relief.amps[1] * std::sin(float(rec.relief.lobes[1]) * t + rec.relief.phases[1]) +
               rec.relief.amps[2] * std::sin(float(rec.relief.lobes[2]) * t + rec.relief.phases[2]) +
               rec.relief.amps[3] * std::sin(float(rec.relief.lobes[3]) * t + rec.relief.phases[3]);
    };

    const float coreOuter = float(radius) * rec.core.outerRadiusFrac;
    const float coreInner = float(radius) * rec.core.innerRadiusFrac;
    const float cavityR = float(radius) * rec.core.cavityRadiusFrac;
    const float nestedR = float(radius) * rec.core.nestedRadiusFrac;

    std::vector<ParticleHandle> bodyHandles;
    bodyHandles.reserve(static_cast<std::size_t>(extent * extent * 3));

    for (int y = -extent; y < extent; ++y) {
        for (int x = -extent; x < extent; ++x) {
            const float u = float(x) + 0.5f, v = float(y) + 0.5f;
            const float r = std::hypot(u, v);
            const float t = std::atan2(v, u);
            const float grit = (int(rng() % 101) - 50) * 0.009f;
            const float relief = evalRelief(t);
            const float land = rockRadius * (1.0f + relief) + grit;
            if (r > std::max(land, sea)) continue;

            if (rec.core.style == CoreSpec::Style::HollowAnar) {
                if (r < cavityR + grit) {
                    if (rec.core.nestedMaterial != Material{} && r < nestedR + grit) {
                        if (auto h = spawnTracked(rec.core.nestedMaterial, c.x + x, c.y + y))
                            bodyHandles.push_back(h);
                    }
                    continue;
                }
                if (r < coreOuter + grit) {
                    if (auto h = spawnTracked(Material::Anar, c.x + x, c.y + y))
                        bodyHandles.push_back(h);
                    continue;
                }
            }

            Material m = rec.baseRock;
            for (int k = 1; k <= stripeCount; ++k) {
                const auto& sp = stripeParams[k];
                const float wave = (rec.stripes.style == StripeSpec::Style::Layered)
                    ? (0.025f * std::sin(sp.f1 * t + sp.p1) + 0.012f * std::sin(sp.f2 * t + sp.p2))
                    : (0.055f * std::sin(sp.f1 * t + sp.p1) + 0.025f * std::sin(sp.f2 * t + sp.p2));
                const float seam = rockRadius * (sp.depth * (1.0f + 0.48f * relief) + wave) + grit;
                const float thickness = float(radius) *
                    (sp.thickBase + sp.thickAmp * std::sin(sp.thickFreq * t + sp.thickPhase) +
                     0.014f * std::cos(t + sp.p1));
                if (thickness > 0.0f && std::abs(r - seam) < thickness) m = sp.mat;
            }

            if (rec.core.style == CoreSpec::Style::Metallic && r < coreOuter + grit) {
                m = (r < coreInner + grit) ? rec.core.inner : rec.core.outer;
            } else if (rec.core.style == CoreSpec::Style::Single && r < coreOuter + grit) {
                m = rec.core.outer;
            }

            if (rec.crust.enabled &&
                land - r < float(radius) * (rec.crust.thickness + 0.045f * std::sin(float(rec.crust.lobes) * t + rec.crust.phase)) + grit) {
                m = (rec.ocean.enabled && land < sea + 1.0f) ? rec.crust.shore : rec.crust.land;
            }
            if (rec.ocean.enabled && r > land) m = rec.ocean.material;
            if (auto h = spawnTracked(m, c.x + x, c.y + y))
                bodyHandles.push_back(h);
        }
    }

    // Fleck pass: stamp 1-3 pixel mineral/metal/exotic inclusions inside rock.
    if (!rec.flecks.empty() && rockRadius >= 6.0f) {
        constexpr int dx4[4] = {1, -1, 0, 0};
        constexpr int dy4[4] = {0, 0, 1, -1};
        for (int y = -extent; y < extent; ++y) {
            for (int x = -extent; x < extent; ++x) {
                const float r = std::hypot(float(x) + 0.5f, float(y) + 0.5f);
                const float normR = r / rockRadius;
                if (normR > 0.98f) continue;
                if (rec.core.style != CoreSpec::Style::None && r < coreOuter + 1.5f) continue;
                const int wx = c.x + x, wy = c.y + y;
                const ParticleHandle h = grid.at(wx, wy);
                if (!h) continue;
                const auto* existing = pool.get(h);
                if (!existing || isLiquid(existing->material) || isGas(existing->material) || isSolid(existing->material))
                    continue;
                if (existing->material == rec.crust.land || existing->material == rec.ocean.material)
                    continue;

                for (const auto& rule : rec.flecks) {
                    if (normR < rule.minDepth || normR > rule.maxDepth) continue;
                    if (int(rng() % 1000U) >= rule.chancePerThousand) continue;
                    const int span = std::max(1, rule.maxSize - rule.minSize + 1);
                    const int fSize = rule.minSize + int(rng() % unsigned(span));
                    int fx = wx, fy = wy;
                    for (int s = 0; s < fSize; ++s) {
                        if (grid.inBounds(fx, fy)) {
                            if (const ParticleHandle fh = grid.at(fx, fy)) {
                                if (auto* fp = pool.get(fh);
                                    fp && !isLiquid(fp->material) && !isGas(fp->material) && !isSolid(fp->material)) {
                                    fp->material = rule.material;
                                    fp->mass = defaultParticleMass(rule.material);
                                    fp->temperature = thermalProperties(rule.material).dispenseTemperature;
                                    grid.layer(fp->owner).replace(fp->local.x, fp->local.y, fh, rule.material);
                                    if (rule.material == Material::Bremsstrahlite) world.registerRadioactive(fh);
                                }
                            }
                        }
                        const int dir = int(rng() % 4U);
                        fx += dx4[dir];
                        fy += dy4[dir];
                    }
                    break;
                }
            }
        }
    }

    // Additional feature: Cryolite / Calorite crystalline deposits (5% each, independent).
    auto stampDeposits = [&](Material mat) {
        const int count = 2 + int(rng() % 4U);
        for (int i = 0; i < count; ++i) {
            const float angle = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
            const float dist = rockRadius * randRange(rng, 0.35f, 0.85f);
            const int cx = c.x + int(std::lround(std::cos(angle) * dist));
            const int cy = c.y + int(std::lround(std::sin(angle) * dist));
            const int depR = 1 + int(rng() % 3U); // 1..3 px radius pocket
            for (int dy = -depR; dy <= depR; ++dy) {
                for (int dx = -depR; dx <= depR; ++dx) {
                    if (dx * dx + dy * dy > depR * depR + 1) continue;
                    const int wx = cx + dx, wy = cy + dy;
                    if (!grid.inBounds(wx, wy)) continue;
                    const ParticleHandle fh = grid.at(wx, wy);
                    if (!fh) continue;
                    if (auto* fp = pool.get(fh); fp && !isSolid(fp->material) && !isGas(fp->material)) {
                        fp->material = mat;
                        fp->mass = defaultParticleMass(mat);
                        fp->temperature = thermalProperties(mat).dispenseTemperature;
                        grid.layer(fp->owner).replace(fp->local.x, fp->local.y, fh, mat);
                    }
                }
            }
        }
    };
    if (rec.features.cryoliteDeposits && rockRadius >= 8.f) stampDeposits(Material::Cryolite);
    if (rec.features.caloriteDeposits && rockRadius >= 8.f) stampDeposits(Material::Calorite);

    // Additional feature: small pumice islands floating on Ocean worlds (20%).
    if (rec.features.pumiceIslands && rec.ocean.enabled && rec.ocean.deep && sea >= 18.f) {
        const int islandCount = 2 + int(rng() % 4U);
        for (int i = 0; i < islandCount; ++i) {
            const float centerAngle = (2.f * std::numbers::pi_v<float> * float(i)) / float(islandCount)
                + randRange(rng, -0.35f, 0.35f);
            const float arcHalf = randRange(rng, 4.f, 9.f) / sea; // ~8-18 px wide
            const float thickness = randRange(rng, 3.f, 5.5f);
            const int stepsA = std::max(6, int(std::ceil(2.f * arcHalf * sea * 1.5f)));
            for (int a = 0; a <= stepsA; ++a) {
                const float frac = -1.f + 2.f * float(a) / float(stepsA);
                const float ang = centerAngle + frac * arcHalf;
                const float profile = std::max(0.f, 1.f - frac * frac);
                const float hOut = 1.f + thickness * 0.55f * profile;
                const float hIn = thickness * 0.65f * profile;
                for (float dr = -hIn; dr <= hOut; dr += 0.8f) {
                    const float rr = sea + dr;
                    const int wx = c.x + int(std::lround(std::cos(ang) * rr));
                    const int wy = c.y + int(std::lround(std::sin(ang) * rr));
                    if (!grid.inBounds(wx, wy)) continue;
                    const ParticleHandle existing = grid.at(wx, wy);
                    if (existing) {
                        if (auto* ep = pool.get(existing); ep && ep->material == rec.ocean.material) {
                            ep->material = Material::Pumice;
                            ep->mass = defaultParticleMass(Material::Pumice);
                            grid.layer(ep->owner).replace(ep->local.x, ep->local.y, existing, Material::Pumice);
                        }
                    } else {
                        if (auto h = spawnTracked(Material::Pumice, wx, wy))
                            bodyHandles.push_back(h);
                    }
                }
            }
        }
    }

    // Post-generation brush mixing passes.
    for (int pass = 0; pass < rec.mixPasses; ++pass) {
        for (int y = c.y - extent; y < c.y + extent; ++y) {
            for (int x = c.x - extent; x < c.x + extent; ++x) {
                if (!grid.at(x, y)) continue;
                int n = int(rng() % 8U);
                if (n >= 4) ++n;
                const int nx = x + n % 3 - 1, ny = y + n / 3 - 1;
                if (rec.ocean.enabled && rec.ocean.deep) {
                    const float limit = sea * 0.5f;
                    if (std::hypot(float(x - c.x) + 0.5f, float(y - c.y) + 0.5f) > limit ||
                        std::hypot(float(nx - c.x) + 0.5f, float(ny - c.y) + 0.5f) > limit) continue;
                }
                world.mixPair(x, y, nx, ny);
            }
        }
    }

    // Helper for post-mix solid features (caves, boulders, quartz crystals):
    // replaces any existing non-solid pixel at (wx, wy) with a fused powder pixel.
    auto placeFused = [&](Material m, int wx, int wy) {
        if (!grid.inBounds(wx, wy)) return;
        if (const auto existing = grid.at(wx, wy)) {
            const auto* ep = pool.get(existing);
            if (!ep || isSolid(ep->material)) return;
            world.eraseAt(wx, wy);
        }
        if (world.spawnFused(m, wx, wy)) {
            const auto h = grid.at(wx, wy);
            bodyHandles.push_back(h);
            if (spawnedOut) spawnedOut->push_back(h);
        }
    };

    // 1. Caves (30% on non-ocean, non-molten worlds): compact hollow chambers with
    //    a 2-px thick fused solid arch roof resting on both left & right rock walls.
    if (rec.features.caves && radius >= 22) {
        const int caveCount = std::clamp(radius / 10, 3, 9);
        std::vector<Cell> caveCenters;
        const Material archMat = isPowderMaterial(rec.baseRock) ? rec.baseRock : Material::Basalt;
        for (int ci = 0; ci < caveCount; ++ci) {
            for (int trial = 0; trial < 24; ++trial) {
                const float ang = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
                const float landR = rockRadius * (1.0f + evalRelief(ang));
                const float rMin = std::max(coreOuter + 8.f, landR * 0.48f);
                const float rMax = landR - 7.f;
                if (rMax <= rMin + 2.f) break;
                const float cr = randRange(rng, rMin, rMax);
                const float ux = std::cos(ang), uy = std::sin(ang); // outward radial normal
                const float tx = -uy, ty = ux;                      // tangent along crust
                const Cell cc{c.x + int(std::lround(ux * cr)), c.y + int(std::lround(uy * cr))};
                bool spaced = true;
                for (Cell prev : caveCenters) {
                    if (std::hypot(float(cc.x - prev.x), float(cc.y - prev.y)) < 13.f) { spaced = false; break; }
                }
                if (!spaced) continue;
                // Keep caves inside dry rock (avoid carving into oceans).
                if (rec.ocean.enabled && landR < sea + 3.f) continue;

                const int halfW = 3 + int(rng() % 2U); // 7-9 cells wide (stays well under overhang snap limit)
                const int halfH = 2 + int(rng() % 2U); // 5-7 cells tall
                const int bound = halfW + 4;
                // First carve the compact elliptical cavity.
                for (int dy = -bound; dy <= bound; ++dy) {
                    for (int dx = -bound; dx <= bound; ++dx) {
                        const int wx = cc.x + dx, wy = cc.y + dy;
                        if (!grid.inBounds(wx, wy)) continue;
                        const float dTan = float(dx) * tx + float(dy) * ty;
                        const float dRad = float(dx) * ux + float(dy) * uy;
                        const float ell = (dTan * dTan) / float(halfW * halfW) +
                                          (dRad * dRad) / float(halfH * halfH);
                        if (ell < 0.92f) {
                            if (const auto h = grid.at(wx, wy)) {
                                if (const auto* ep = pool.get(h); ep && !isSolid(ep->material))
                                    world.eraseAt(wx, wy);
                            }
                        }
                    }
                }
                // Then build the 2-px thick fused solid arch roof + side piers resting on solid rock.
                for (int dy = -bound; dy <= bound; ++dy) {
                    for (int dx = -bound; dx <= bound; ++dx) {
                        const int wx = cc.x + dx, wy = cc.y + dy;
                        if (!grid.inBounds(wx, wy)) continue;
                        const float dTan = float(dx) * tx + float(dy) * ty;
                        const float dRad = float(dx) * ux + float(dy) * uy;
                        // Arch covers the upper roof (dRad >= -0.5) and extends slightly down the sides
                        // so both left and right piers rest squarely on rock underneath!
                        if (dRad < -1.0f) continue;
                        const float ellInner = (dTan * dTan) / float(halfW * halfW) +
                                               (dRad * dRad) / float(halfH * halfH);
                        const float outerW = float(halfW) + 2.2f;
                        const float outerH = float(halfH) + 2.1f;
                        const float ellOuter = (dTan * dTan) / (outerW * outerW) +
                                               (dRad * dRad) / (outerH * outerH);
                        if (ellInner >= 0.88f && ellOuter <= 1.0f) {
                            placeFused(archMat, wx, wy);
                        }
                    }
                }
                // Occasional tiny fused stalactite hanging from the center of the cave ceiling!
                if (rng() % 100U < 40U) {
                    const int stalLen = 2 + int(rng() % 2U);
                    for (int s = 0; s < stalLen; ++s) {
                        const int sx = cc.x + int(std::lround(ux * (float(halfH) - 0.3f - float(s))));
                        const int sy = cc.y + int(std::lround(uy * (float(halfH) - 0.3f - float(s))));
                        placeFused(archMat, sx, sy);
                    }
                }
                caveCenters.push_back(cc);
                break;
            }
        }
    }

    // 2. Boulders (50% on non-ocean, non-molten worlds): wider range of sizes
    //    (tiny cobbles to hefty monoliths), 1x-3x frequency scale, heavily biased to surface (~78%).
    if (rec.features.boulders) {
        const int baseCount = std::clamp(radius / 5, 6, 18);
        const float freqScale = randRange(rng, 1.0f, 3.0f);
        const int boulderCount = std::clamp(int(std::lround(float(baseCount) * freqScale)), baseCount, 54);
        constexpr Material boulderMats[] = {
            Material::Basalt, Material::Granite, Material::Olivine,
            Material::Sandstone, Material::Limestone, Material::Iron, Material::Obsidian, Material::Salt
        };
        std::vector<Cell> boulderCenters;
        for (int bi = 0; bi < boulderCount; ++bi) {
            for (int trial = 0; trial < 14; ++trial) {
                const float ang = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
                const float landR = rockRadius * (1.0f + evalRelief(ang));
                const bool onSurface = (rng() % 100U) < 78U;
                if (onSurface && rec.ocean.enabled && landR < sea + 1.5f) continue;
                const float br = onSurface
                    ? (landR + randRange(rng, 0.0f, 1.6f))
                    : randRange(rng, std::max(coreOuter + 5.f, landR * 0.42f), std::max(coreOuter + 6.f, landR - 4.f));
                const Cell bc{c.x + int(std::lround(std::cos(ang) * br)),
                              c.y + int(std::lround(std::sin(ang) * br))};
                bool spaced = true;
                for (Cell prev : boulderCenters) {
                    if (std::hypot(float(bc.x - prev.x), float(bc.y - prev.y)) < 7.0f) { spaced = false; break; }
                }
                if (!spaced) continue;
                const Material bMat = boulderMats[rng() % std::size(boulderMats)];
                const float u = randUnit(rng);
                // Wider, 50% larger size range: radius 2.2 up to 6.2 (up to ~115 px, under 128 cap).
                const float bRad = std::min(6.2f, 2.2f + 4.8f * u * u);
                const float bPhase = randRange(rng, 0.f, 6.283f);
                const int bLim = int(std::ceil(bRad)) + 1;
                for (int dy = -bLim; dy <= bLim; ++dy) {
                    for (int dx = -bLim; dx <= bLim; ++dx) {
                        const float a = std::atan2(float(dy), float(dx));
                        const float lim = bRad * (1.0f + 0.18f * std::cos(2.f * a + bPhase) + 0.10f * std::sin(3.f * a - bPhase));
                        if (std::hypot(float(dx), float(dy)) <= lim) {
                            placeFused(bMat, bc.x + dx, bc.y + dy);
                        }
                    }
                }
                boulderCenters.push_back(bc);
                break;
            }
        }
    }

    // 3. Quartz Crystals (~10% of all worlds): chunky, angled fused Quartz crystal
    //    spires & clusters heavily biased toward the surface (~88% surface, ~12% subsurface).
    //    Uses 0.5-cell sub-stepping so angled shafts/tips are strictly 4-connected!
    if (rec.features.quartzCrystals) {
        const int crystalCount = std::clamp(radius / 5, 6, 18);
        const Material crystalMat = ((rng() % 100U) < 25U) ? Material::Salt : Material::Quartz;
        std::vector<Cell> crystalBases;
        auto drawCrystalShaft = [&](Cell origin, float dxDir, float dyDir, int len, int baseHalfW) {
            const float txDir = -dyDir, tyDir = dxDir;
            for (int s2 = 0; s2 <= len * 2; ++s2) {
                const float step = float(s2) * 0.5f;
                const float frac = step / float(std::max(1, len));
                const int halfThick = (baseHalfW >= 3 && frac < 0.36f) ? 3
                                    : ((baseHalfW >= 2 && frac < 0.62f) ? 2
                                    : (frac < 0.86f ? 1 : 0));
                for (int w2 = -halfThick * 2; w2 <= halfThick * 2; ++w2) {
                    const float side = float(w2) * 0.5f;
                    const int wx = origin.x + int(std::lround(dxDir * step + txDir * side));
                    const int wy = origin.y + int(std::lround(dyDir * step + tyDir * side));
                    placeFused(crystalMat, wx, wy);
                }
            }
        };
        for (int qi = 0; qi < crystalCount; ++qi) {
            for (int trial = 0; trial < 16; ++trial) {
                const float ang = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
                const float landR = rockRadius * (1.0f + evalRelief(ang));
                const bool onSurface = (rng() % 100U) < 88U;
                if (onSurface && rec.ocean.enabled && landR < sea + 1.5f) continue;
                const float baseR = onSurface
                    ? (landR - 4.0f)
                    : randRange(rng, std::max(coreOuter + 5.f, landR * 0.45f), std::max(coreOuter + 6.f, landR - 6.f));
                const float ux = std::cos(ang), uy = std::sin(ang);
                const Cell base{c.x + int(std::lround(ux * baseR)), c.y + int(std::lround(uy * baseR))};
                bool spaced = true;
                for (Cell prev : crystalBases) {
                    if (std::hypot(float(base.x - prev.x), float(base.y - prev.y)) < 12.5f) { spaced = false; break; }
                }
                if (!spaced) continue;

                // Main chunky spire (~50% larger): 12-18 px tall, canted ±12° to ±28° off radial.
                const float mainSign = (rng() & 1U) ? 1.0f : -1.0f;
                const float mainTilt = mainSign * randRange(rng, 0.20f, 0.48f);
                const float dxDir = ux * std::cos(mainTilt) - uy * std::sin(mainTilt);
                const float dyDir = ux * std::sin(mainTilt) + uy * std::cos(mainTilt);
                const int spireLen = 12 + int(rng() % 7U); // 12-18 px tall
                drawCrystalShaft(base, dxDir, dyDir, spireLen, 3);

                // 80% chance of 1-2 chunky angled counter-balancing side-prongs!
                if (rng() % 100U < 80U) {
                    const int prongCount = (rng() % 100U < 45U) ? 2 : 1;
                    for (int pr = 0; pr < prongCount; ++pr) {
                        const float sideSign = (pr == 0) ? -mainSign : mainSign;
                        const float tilt = sideSign * randRange(rng, 0.46f, 0.85f);
                        const float pxDir = ux * std::cos(tilt) - uy * std::sin(tilt);
                        const float pyDir = ux * std::sin(tilt) + uy * std::cos(tilt);
                        const int prongLen = 7 + int(rng() % 6U); // 7-12 px
                        drawCrystalShaft(base, pxDir, pyDir, prongLen, 2);
                    }
                }
                crystalBases.push_back(base);
                break;
            }
        }
    }

    // 3b. Soap Lakes (~32% of temperate worlds): sunken dry-land basins with rim freeboard so Soap stays pooled.
    if (rec.features.soapLakes && radius >= 18) {
        const int lakeCount = 2 + int(rng() % 3U); // 2..4 soap lakes
        for (int li = 0; li < lakeCount; ++li) {
            float ang0 = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
            const float arcHalf = randRange(rng, 0.14f, 0.24f);
            // Prefer dry land above sea level so Soap doesn't spill into an ocean.
            if (rec.ocean.enabled) {
                for (int tries = 0; tries < 8; ++tries) {
                    const float candR = rockRadius * (1.0f + evalRelief(ang0));
                    if (candR > sea + 2.0f) break;
                    ang0 = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
                }
            }
            const float landL = rockRadius * (1.0f + evalRelief(ang0 - arcHalf));
            const float landM = rockRadius * (1.0f + evalRelief(ang0));
            const float landR = rockRadius * (1.0f + evalRelief(ang0 + arcHalf));
            const float rimR = std::min({landL, landM, landR});
            if (rec.ocean.enabled && rimR < sea + 1.0f) continue;
            const float depth = randRange(rng, 5.5f, 8.5f);
            const float fillR = rimR - 1.6f; // 1.6 px dry freeboard below the lowest rim!
            if (fillR <= coreOuter + 4.0f) continue;
            for (int dy = -radius - 6; dy <= radius + 6; ++dy) {
                for (int dx = -radius - 6; dx <= radius + 6; ++dx) {
                    const float dist = std::hypot(float(dx), float(dy));
                    if (dist < coreOuter + 3.0f) continue;
                    const float a = std::atan2(float(dy), float(dx));
                    float da = std::fmod(a - ang0 + 3.f * std::numbers::pi_v<float>, 2.f * std::numbers::pi_v<float>) - std::numbers::pi_v<float>;
                    if (std::abs(da) > arcHalf) continue;
                    const float localLandR = rockRadius * (1.0f + evalRelief(a));
                    const float profile = std::cos((da / arcHalf) * (std::numbers::pi_v<float> * 0.5f));
                    const float floorR = rimR - depth * profile;
                    if (dist < floorR || dist > localLandR + 2.0f) continue;
                    const int wx = c.x + dx, wy = c.y + dy;
                    if (!grid.inBounds(wx, wy)) continue;
                    world.eraseAt(wx, wy);
                    if (dist <= fillR) {
                        if (world.spawn(Material::Soap, wx, wy)) {
                            if (std::abs(rec.temperature - AmbientTemperature) > 0.5f)
                                world.setTemperature(wx, wy, rec.temperature);
                        }
                    }
                }
            }
        }
    }

    // 3b2. Ethanol Pools (~14% of temperate rocky worlds, rarer than Soap Lakes):
    //      sunken dry-land basins with rim freeboard so Ethanol stays cleanly pooled.
    if (rec.features.ethanolPools && radius >= 18) {
        const int poolCount = 1 + int(rng() % 2U); // 1..2 ethanol pools
        for (int li = 0; li < poolCount; ++li) {
            float ang0 = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
            const float arcHalf = randRange(rng, 0.11f, 0.19f);
            if (rec.ocean.enabled) {
                for (int tries = 0; tries < 8; ++tries) {
                    const float candR = rockRadius * (1.0f + evalRelief(ang0));
                    if (candR > sea + 2.0f) break;
                    ang0 = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
                }
            }
            const float landL = rockRadius * (1.0f + evalRelief(ang0 - arcHalf));
            const float landM = rockRadius * (1.0f + evalRelief(ang0));
            const float landR = rockRadius * (1.0f + evalRelief(ang0 + arcHalf));
            const float rimR = std::min({landL, landM, landR});
            if (rec.ocean.enabled && rimR < sea + 1.0f) continue;
            const float depth = randRange(rng, 4.5f, 7.0f);
            const float fillR = rimR - 1.6f; // 1.6 px dry freeboard below the lowest rim!
            if (fillR <= coreOuter + 4.0f) continue;
            for (int dy = -radius - 6; dy <= radius + 6; ++dy) {
                for (int dx = -radius - 6; dx <= radius + 6; ++dx) {
                    const float dist = std::hypot(float(dx), float(dy));
                    if (dist < coreOuter + 3.0f) continue;
                    const float a = std::atan2(float(dy), float(dx));
                    float da = std::fmod(a - ang0 + 3.f * std::numbers::pi_v<float>, 2.f * std::numbers::pi_v<float>) - std::numbers::pi_v<float>;
                    if (std::abs(da) > arcHalf) continue;
                    const float localLandR = rockRadius * (1.0f + evalRelief(a));
                    const float profile = std::cos((da / arcHalf) * (std::numbers::pi_v<float> * 0.5f));
                    const float floorR = rimR - depth * profile;
                    if (dist < floorR || dist > localLandR + 2.0f) continue;
                    const int wx = c.x + dx, wy = c.y + dy;
                    if (!grid.inBounds(wx, wy)) continue;
                    world.eraseAt(wx, wy);
                    if (dist <= fillR) {
                        if (world.spawn(Material::Ethanol, wx, wy)) {
                            if (std::abs(rec.temperature - AmbientTemperature) > 0.5f)
                                world.setTemperature(wx, wy, rec.temperature);
                        }
                    }
                }
            }
        }
    }

    // 3c. Surface Sulfur Deposits (~20% of rocky worlds): bright yellow crustal patches at the surface.
    if (rec.features.sulfurDeposits && radius >= 16) {
        const int patchCount = 2 + int(rng() % 4U); // 2..5 surface sulfur patches
        for (int si = 0; si < patchCount; ++si) {
            const float ang = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
            const float landR = rockRadius * (1.0f + evalRelief(ang));
            const int px = c.x + int(std::lround(std::cos(ang) * (landR - 1.5f)));
            const int py = c.y + int(std::lround(std::sin(ang) * (landR - 1.5f)));
            const float pRad = randRange(rng, 3.0f, 5.5f);
            const int rInt = int(std::ceil(pRad));
            for (int dy = -rInt; dy <= rInt; ++dy) {
                for (int dx = -rInt; dx <= rInt; ++dx) {
                    if (float(dx * dx + dy * dy) > pRad * pRad) continue;
                    const int wx = px + dx, wy = py + dy;
                    if (!grid.inBounds(wx, wy)) continue;
                    const auto h = grid.at(wx, wy);
                    if (!h) continue;
                    const auto* q = pool.get(h);
                    if (!q || isFreeGas(*q) || q->solidGroup != 0) continue;
                    world.eraseAt(wx, wy);
                    if (world.spawn(Material::Sulfur, wx, wy)) {
                        if (std::abs(rec.temperature - AmbientTemperature) > 0.5f)
                            world.setTemperature(wx, wy, rec.temperature);
                    }
                }
            }
        }
    }

    // 4. Clay Tufa Towers (placed LAST after mix passes, caves, boulders & crystals
    //    so they don't jolt around or get disrupted during settling): taller (8-18 px),
    //    wider (5-7 px rooted base tapering smoothly), and more frequent (8-16 per planet).
    if (rec.features.tufaTowers && radius >= 16) {
        const int towerCount = 8 + int(rng() % 9U); // 8..16 towers
        std::vector<Cell> towerBases;
        for (int i = 0; i < towerCount; ++i) {
            for (int trial = 0; trial < 14; ++trial) {
                const float angle = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
                const float land = rockRadius * (1.0f + evalRelief(angle));
                if (rec.ocean.enabled && land < sea - 1.5f) continue; // dry land or shallow shore
                const float ux = std::cos(angle), uy = std::sin(angle);
                const float tx = -uy, ty = ux;
                const Cell base{c.x + int(std::lround(ux * land)), c.y + int(std::lround(uy * land))};
                bool spaced = true;
                for (Cell prev : towerBases) {
                    if (std::hypot(float(base.x - prev.x), float(base.y - prev.y)) < 7.5f) { spaced = false; break; }
                }
                if (!spaced) continue;
                const int height = 8 + int(rng() % 11U); // 8..18 px tall
                const int baseHalfW = (height >= 13) ? 3 : 2; // 5..7 px rooted base
                for (int s2 = -4; s2 <= height * 2; ++s2) {
                    const float step = float(s2) * 0.5f;
                    const float frac = std::max(0.0f, step / float(std::max(1, height)));
                    const int halfW = (baseHalfW >= 3 && frac < 0.30f) ? 3
                                    : ((baseHalfW >= 2 && frac < 0.58f) ? 2
                                    : (frac < 0.85f ? 1 : 0));
                    const float r = land + step;
                    for (int w2 = -halfW * 2; w2 <= halfW * 2; ++w2) {
                        const float side = float(w2) * 0.5f;
                        const int wx = c.x + int(std::lround(ux * r + tx * side));
                        const int wy = c.y + int(std::lround(uy * r + ty * side));
                        if (!grid.inBounds(wx, wy)) continue;
                        if (!grid.at(wx, wy)) {
                            if (auto h = spawnTracked(Material::Clay, wx, wy))
                                bodyHandles.push_back(h);
                        }
                    }
                }
                towerBases.push_back(base);
                break;
            }
        }
    }

    // Atmosphere pass: spawn a fluffy, tapered gas envelope outside the surface.
    // Keep underground caves free of atmosphere gas in ~90% of worlds!
    if (rec.atmo.enabled && !rec.atmo.primaries.empty()) {
        const float surfaceR = std::max(sea, rockRadius * (1.0f + maxRelief * 0.65f));
        const int atmoThick = std::clamp(int(float(radius) * 0.28f), 10, 22);
        const int outerAtmo = int(std::ceil(surfaceR)) + atmoThick;
        const bool allowSubsurfaceGas = (rng() % 100U) < 10U;
        float totalPrimaryW = 0.f;
        for (float w : rec.atmo.weights) totalPrimaryW += w;
        const bool hasTrace = (rec.atmo.trace != Material{});

        for (int y = -outerAtmo; y <= outerAtmo; ++y) {
            for (int x = -outerAtmo; x <= outerAtmo; ++x) {
                const float r = std::hypot(float(x) + 0.5f, float(y) + 0.5f);
                if (r > surfaceR + float(atmoThick)) continue;
                if (!allowSubsurfaceGas) {
                    const float localSurface = std::max(sea, rockRadius * (1.0f + evalRelief(std::atan2(float(y) + 0.5f, float(x) + 0.5f))));
                    if (r < localSurface - 1.0f) continue;
                }
                const int wx = c.x + x, wy = c.y + y;
                if (!grid.inBounds(wx, wy) || grid.at(wx, wy)) continue;
                const float alt = std::max(0.f, r - surfaceR);
                const float frac = alt / float(atmoThick);
                // Tapered density (~38% near surface -> ~8% at top of atmosphere).
                const int fillPct = int(38.f - frac * 30.f);
                if (int(rng() % 100U) >= std::max(6, fillPct)) continue;

                Material gasMat = rec.atmo.primaries[0];
                if (hasTrace && (rng() % 100U < 8U)) {
                    gasMat = rec.atmo.trace;
                } else if (rec.atmo.primaries.size() > 1) {
                    float pick = randRange(rng, 0.f, totalPrimaryW);
                    for (std::size_t idx = 0; idx < rec.atmo.primaries.size(); ++idx) {
                        pick -= rec.atmo.weights[idx];
                        if (pick <= 0.f) { gasMat = rec.atmo.primaries[idx]; break; }
                    }
                }
                if (auto h = spawnTracked(gasMat, wx, wy))
                    bodyHandles.push_back(h);
            }
        }
    }

    // Apply rolled planet temperature and settle equilibrium phases cleanly on tick 0.
    if (std::abs(rec.temperature - AmbientTemperature) > 0.5f) {
        for (ParticleHandle h : bodyHandles) {
            auto* p = pool.get(h);
            if (!p) continue;
            if (p->material == Material::Cryolite || p->material == Material::Calorite) continue;
            Material origin = p->phaseOrigin;
            const Material resolved = resolvePhaseAtTemp(p->material, rec.temperature, origin);
            if (resolved != p->material) {
                p->material = resolved;
                p->phaseOrigin = origin;
                p->compressed = false;
                grid.layer(p->owner).replace(p->local.x, p->local.y, h, resolved);
            }
            world.setTemperature(p->x(), p->y(), rec.temperature);
        }
    }

    if (rec.isAntimatter) {
        // Convert the generated planetoid into an Anti-Planetoid (Antisand, Antiwater, Antihydrogen).
        for (ParticleHandle h : bodyHandles) {
            auto* p = pool.get(h);
            if (!p) continue;
            const Material target = isGas(p->material) ? Material::Antihydrogen
                                  : isLiquid(p->material) ? Material::Antiwater
                                  : Material::Antisand;
            p->material = target;
            p->mass = defaultParticleMass(target);
            p->phaseOrigin = {};
            p->compressed = false;
            p->countdown = -1;
            p->aux0 = 0;
            p->pendingReaction = RxNone;
            grid.layer(p->owner).replace(p->local.x, p->local.y, h, target);
        }
        return;
    }

    if (rec.postFeature) rec.postFeature(world, c, radius, sea, rng);
}

// Spawn a sparse orbiting dust ring in the host's outer gravity radius.
void spawnDustRing(Simulation& world, const GravityGrid& host, Material mat, float temp, std::mt19937& rng,
                   std::vector<ParticleHandle>* spawnedOut = nullptr) {
    const float inner = host.inner();
    const float outer = host.outer();
    if (outer < inner + 80.f) return;
    const float rMin = inner + 32.f;
    const float rMax = std::min(inner + 120.f, outer * 0.82f);
    if (rMax <= rMin + 8.f) return;

    const int count = std::clamp(int(rMin * 0.9f), 90, 260);
    const float k = 0.00288f * (world.settings().driftPercent / 20.f);
    const float hostMass = host.mass();
    const Cell hc = host.center;
    auto& grid = world.planetoid().grid;
    auto& pool = world.particles();

    for (int i = 0; i < count; ++i) {
        const float angle = randRange(rng, 0.f, 2.f * std::numbers::pi_v<float>);
        const float r = randRange(rng, rMin, rMax);
        const int wx = hc.x + int(std::lround(std::cos(angle) * r));
        const int wy = hc.y + int(std::lround(std::sin(angle) * r));
        if (!grid.inBounds(wx, wy) || grid.at(wx, wy)) continue;
        Material origin{};
        const Material resolved = resolvePhaseAtTemp(mat, temp, origin);
        if (!world.spawn(resolved, wx, wy)) continue;
        const ParticleHandle h = grid.at(wx, wy);
        if (auto* p = pool.get(h)) {
            if (std::abs(temp - AmbientTemperature) > 0.5f)
                world.setTemperature(wx, wy, temp);
            // Circular CCW orbital velocity matching Orbits.cpp's debrisAcceleration().
            const float speed = std::min(0.95f, std::sqrt(std::max(0.f, k * hostMass / r)));
            p->vx = -std::sin(angle) * speed;
            p->vy =  std::cos(angle) * speed;
            if (spawnedOut) spawnedOut->push_back(h);
        }
    }
    // Also populate the ring with orbiting fused rocky/icy ring boulders!
    const int boulderCount = std::clamp(int(rMin * 0.06f), 6, 18);
    Material boulderOrigin{};
    const Material boulderMat = resolvePhaseAtTemp(mat, temp, boulderOrigin);
    if (isFuseable(boulderMat)) {
        for (int bi = 0; bi < boulderCount; ++bi) {
            const float angle = (2.f * std::numbers::pi_v<float> * float(bi)) / float(boulderCount)
                + randRange(rng, -0.22f, 0.22f);
            const float r = randRange(rng, rMin + 6.f, rMax - 6.f);
            const int cx = hc.x + int(std::lround(std::cos(angle) * r));
            const int cy = hc.y + int(std::lround(std::sin(angle) * r));
            const float bRad = randRange(rng, 1.8f, 3.6f);
            const float phase = randRange(rng, 0.f, 6.283185f);
            const int lim = int(std::ceil(bRad)) + 1;
            const float speed = std::min(0.95f, std::sqrt(std::max(0.f, k * hostMass / r)));
            const float bvx = -std::sin(angle) * speed;
            const float bvy =  std::cos(angle) * speed;
            std::uint32_t groupId = 0;
            for (int dy = -lim; dy <= lim; ++dy) {
                for (int dx = -lim; dx <= lim; ++dx) {
                    const float a = std::atan2(float(dy), float(dx));
                    const float rLim = bRad * (1.0f + 0.20f * std::cos(2.f * a + phase) + 0.10f * std::sin(3.f * a - phase));
                    if (std::hypot(float(dx), float(dy)) > rLim) continue;
                    const int wx = cx + dx, wy = cy + dy;
                    if (!grid.inBounds(wx, wy) || grid.at(wx, wy)) continue;
                    if (world.spawnFused(boulderMat, wx, wy)) {
                        const ParticleHandle h = grid.at(wx, wy);
                        if (auto* p = pool.get(h)) {
                            if (std::abs(temp - AmbientTemperature) > 0.5f)
                                world.setTemperature(wx, wy, temp);
                            if (p->solidGroup != 0) groupId = p->solidGroup;
                            if (spawnedOut) spawnedOut->push_back(h);
                        }
                    }
                }
            }
            if (groupId != 0) world.setSolidClusterVelocity(groupId, bvx, bvy);
        }
    }
}

} // namespace

bool Simulation::placePlanetoid(int x, int y) {
    // Generate a single primary planetoid (and any rolled moons / dust ring)
    // through the exact 0.19.10 distribution table, then copy into the live world.
    Simulation sample(2048, 2048);
    sample.clearSpace();
    const Cell sc{1024, 1024};
    std::mt19937 gen(rng_());
    const PlanetRecipe primaryRec = makePlanetRecipe(gen, false, 100000.f, true, true);
    std::vector<ParticleHandle> primaryHandles;
    buildPlanetInto(sample, primaryRec, sc, gen, &primaryHandles);
    if (primaryHandles.empty()) return false;

    // Verify primary fits in bounds and unoccupied cells at (x, y).
    for (ParticleHandle h : primaryHandles) {
        const auto* p = sample.particles().get(h);
        if (!p) continue;
        const int wx = x + p->x() - sc.x, wy = y + p->y() - sc.y;
        if (!planetoid_.grid.inBounds(wx, wy) || planetoid_.grid.at(wx, wy)) return false;
    }

    // Build any rolled moons (capped below primary mass) around the primary.
    struct MoonBatch {
        Cell offset;
        std::vector<ParticleHandle> handles;
    };
    std::vector<MoonBatch> moons;
    sample.updateSources();
    const GravityGrid* sampleHost = sample.field().grids.empty() ? nullptr : &sample.field().grids.front();
    const float hostMass = sampleHost ? sampleHost->mass() : primaryRec.targetMass;
    const float hostInner = sampleHost ? sampleHost->inner() : float(primaryRec.radius * 2 + 120);
    const float hostOuter = GravityGrid::outerRadius(hostInner);
    const float baseAngle = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
    float orbitR = std::max(hostInner + 180.f, float(primaryRec.radius) + 210.f);

    for (int m = 0; m < primaryRec.moonCount; ++m) {
        const float maxMoonMass = std::min(10000.f, hostMass * 0.65f);
        if (maxMoonMass < 1200.f) break;
        const PlanetRecipe moonRec = makePlanetRecipe(gen, true, maxMoonMass, false, true);
        const float estMoonInner = std::max(120.f, 2.1f * std::sqrt(moonRec.targetMass) + 40.f);
        // Ensure non-overlapping inner radii AND circular orbital speed safely below 1.0 cell/tick.
        const float kOrb = 0.00288f * (settings_.driftPercent / 20.f);
        const float minSpeedR = (kOrb * (hostMass + moonRec.targetMass)) / 0.80f;
        orbitR = std::max({orbitR, hostInner + estMoonInner + 45.f, minSpeedR});
        if (orbitR > hostOuter * 0.78f) break;
        const float angle = baseAngle + (2.f * std::numbers::pi_v<float> * float(m)) / float(std::max(1, primaryRec.moonCount))
            + randRange(gen, -0.22f, 0.22f);
        const Cell mc{sc.x + int(std::lround(std::cos(angle) * orbitR)),
                      sc.y + int(std::lround(std::sin(angle) * orbitR))};
        MoonBatch batch;
        batch.offset = {mc.x - sc.x, mc.y - sc.y};
        buildPlanetInto(sample, moonRec, mc, gen, &batch.handles);
        bool fits = !batch.handles.empty();
        for (ParticleHandle h : batch.handles) {
            const auto* p = sample.particles().get(h);
            if (!p) continue;
            const int wx = x + p->x() - sc.x, wy = y + p->y() - sc.y;
            if (!planetoid_.grid.inBounds(wx, wy) || planetoid_.grid.at(wx, wy)) { fits = false; break; }
        }
        if (fits) moons.push_back(std::move(batch));
        orbitR += 175.f + randRange(gen, 0.f, 45.f);
    }

    // Copy primary particles with temperature, phaseOrigin, visualSeed, and fused state preserved.
    auto copyParticle = [&](const Particle& src) {
        const int wx = x + src.x() - sc.x, wy = y + src.y() - sc.y;
        const bool ok = (src.solidGroup != 0)
            ? spawnFused(src.material, wx, wy, src.visualSeed)
            : spawn(src.material, wx, wy, src.visualSeed);
        if (!ok) return;
        if (auto* dst = particles_.get(planetoid_.grid.at(wx, wy))) {
            dst->phaseOrigin = src.phaseOrigin;
            dst->compressed = src.compressed;
            if (std::abs(src.temperature - AmbientTemperature) > 0.5f)
                setTemperature(wx, wy, src.temperature);
        }
    };
    for (ParticleHandle h : primaryHandles)
        if (const auto* p = sample.particles().get(h)) copyParticle(*p);
    for (const auto& mb : moons)
        for (ParticleHandle h : mb.handles)
            if (const auto* p = sample.particles().get(h)) copyParticle(*p);

    if (natural_) {
        updateSources();
        GravityGrid* host = nullptr;
        for (auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - x), float(g.center.y - y)) < 65.f) { host = &g; break; }
        }
        if (host) {
            for (const auto& mb : moons) {
                const int mx = x + mb.offset.x, my = y + mb.offset.y;
                for (auto& g : planetoid_.field.grids) {
                    if (&g == host) continue;
                    if (std::hypot(float(g.center.x - mx), float(g.center.y - my)) < 65.f) {
                        orbit(g, *host);
                        break;
                    }
                }
            }
            if (primaryRec.features.dustRing) {
                spawnDustRing(*this, *host, primaryRec.features.ringMaterial, primaryRec.temperature, gen);
            }
        }
    }
    return true;
}

bool Simulation::spawnBoulder(int x, int y, Material material, int size) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    constexpr Material defaultMats[] = {
        Material::Basalt, Material::Granite, Material::Olivine,
        Material::Sandstone, Material::Iron, Material::Obsidian, Material::Pumice
    };
    const Material mat = isFuseable(material) ? material : defaultMats[rng_() % std::size(defaultMats)];
    const float baseRad = float(std::clamp(size, 2, 8));
    const float noise = randRange(rng_, 0.80f, 1.22f);
    const float bRad = std::clamp(baseRad * noise, 1.6f, 7.2f);
    const float phase = randRange(rng_, 0.f, 6.283185f);
    const int lim = int(std::ceil(bRad)) + 1;
    int placed = 0;
    for (int dy = -lim; dy <= lim; ++dy) {
        for (int dx = -lim; dx <= lim; ++dx) {
            const float a = std::atan2(float(dy), float(dx));
            const float rLim = bRad * (1.0f + 0.18f * std::cos(2.f * a + phase) + 0.10f * std::sin(3.f * a - phase));
            if (std::hypot(float(dx), float(dy)) <= rLim) {
                if (spawnFused(mat, x + dx, y + dy)) ++placed;
            }
        }
    }
    return placed > 0;
}

bool Simulation::spawnCrystal(int x, int y, Material material, int size) {
    if (!planetoid_.grid.inBounds(x, y)) return false;
    constexpr Material defaultMats[] = {
        Material::Quartz, Material::Ice, Material::Glass,
        Material::Obsidian, Material::Sulfur, Material::Gold, Material::Gallium
    };
    const Material mat = isFuseable(material) ? material : defaultMats[rng_() % std::size(defaultMats)];

    // Orient crystal spire radially outward against local gravity (default upward in zero-G).
    float ux = 0.0f, uy = -1.0f;
    const FieldSample g = gravityAt(float(x) + 0.5f, float(y) + 0.5f);
    const float gmag = std::hypot(g.x, g.y);
    if (g.strength > 0.0f && gmag > 1e-4f) {
        ux = -g.x / gmag;
        uy = -g.y / gmag;
    }

    const int baseLen = std::clamp(size, 6, 22);
    const int spireLen = std::clamp(int(std::lround(float(baseLen) * randRange(rng_, 0.80f, 1.22f))), 5, 24);
    const int baseHalfW = (spireLen >= 13) ? 3 : ((spireLen >= 8) ? 2 : 1);

    int placed = 0;
    auto drawShaft = [&](float dxDir, float dyDir, int len, int halfW) {
        const float txDir = -dyDir, tyDir = dxDir;
        for (int s2 = 0; s2 <= len * 2; ++s2) {
            const float step = float(s2) * 0.5f;
            const float frac = step / float(std::max(1, len));
            const int halfThick = (halfW >= 3 && frac < 0.36f) ? 3
                                : ((halfW >= 2 && frac < 0.62f) ? 2
                                : (frac < 0.86f ? 1 : 0));
            for (int w2 = -halfThick * 2; w2 <= halfThick * 2; ++w2) {
                const float side = float(w2) * 0.5f;
                const int wx = x + int(std::lround(dxDir * step + txDir * side));
                const int wy = y + int(std::lround(dyDir * step + tyDir * side));
                if (spawnFused(mat, wx, wy)) ++placed;
            }
        }
    };

    const float mainSign = (rng_() & 1U) ? 1.0f : -1.0f;
    const float mainTilt = mainSign * randRange(rng_, 0.16f, 0.44f);
    drawShaft(ux * std::cos(mainTilt) - uy * std::sin(mainTilt),
              ux * std::sin(mainTilt) + uy * std::cos(mainTilt),
              spireLen, baseHalfW);

    if (rng_() % 100U < 80U) {
        const int prongCount = (rng_() % 100U < 45U) ? 2 : 1;
        for (int pr = 0; pr < prongCount; ++pr) {
            const float sideSign = (pr == 0) ? -mainSign : mainSign;
            const float tilt = sideSign * randRange(rng_, 0.45f, 0.84f);
            const int prongLen = std::max(4, int(std::lround(float(spireLen) * randRange(rng_, 0.55f, 0.72f))));
            drawShaft(ux * std::cos(tilt) - uy * std::sin(tilt),
                      ux * std::sin(tilt) + uy * std::cos(tilt),
                      prongLen, 1);
        }
    }
    return placed > 0;
}

void Simulation::seedPlanetoids(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed = rng_();
    std::cout << "Planetoids scenario seed: " << seed << '\n';
    rng_.seed(seed);
    std::mt19937 gen(seed ^ 0x735abU);
    nameRng_.seed(seed ^ 0xa1672U);
    const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
    const bool wide = std::min(w, h) >= 6000;
    const int count = std::min(w, h) >= 1000 ? 10 : 3;

    // Roll all primary recipes upfront so we know their sizes and moon counts
    // when reserving space on the map.
    std::vector<PlanetRecipe> recipes;
    recipes.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        PlanetRecipe rec = makePlanetRecipe(gen, false, wide ? 100000.f : 6000.f, wide, true);
        if (!wide) {
            rec.moonCount = 0;
            rec.radius = std::min(rec.radius, 22);
            rec.atmo.enabled = false;
        }
        recipes.push_back(std::move(rec));
    }

    // Sample primary positions with generous clearance for large worlds & moon systems.
    std::mt19937 positions(seed ^ 0x9275acU);
    std::vector<Cell> sites;
    std::vector<Cell> candidate;
    for (int attempt = 0; attempt < 64 && int(sites.size()) < count; ++attempt) {
        candidate.clear();
        const int extra = std::min(2200, attempt * 110);
        for (int trial = 0; trial < 1200 && int(candidate.size()) < count; ++trial) {
            const std::size_t idx = candidate.size();
            const bool host = recipes[idx].moonCount > 0;
            const int margin = wide ? (host ? 680 : 240) : 32;
            const int dx = std::min(w / 2 - margin, (host ? 2450 : 2900) + extra);
            const int dy = std::min(h / 2 - margin, (host ? 1450 : 1850) + extra);
            if (dx < 0 || dy < 0) break;
            Cell c{w / 2 + std::uniform_int_distribution<int>(-dx, dx)(positions),
                   h / 2 + std::uniform_int_distribution<int>(-dy, dy)(positions)};
            bool clear = true;
            for (std::size_t j = 0; j < candidate.size(); ++j) {
                const bool otherHost = recipes[j].moonCount > 0;
                const int gap = wide
                    ? (host && otherHost ? 1900 : (host || otherHost ? 1650 : 1220))
                    : std::clamp(std::min(w, h) / 4, 64, 240);
                if (std::hypot(float(c.x - candidate[j].x), float(c.y - candidate[j].y)) < float(gap)) {
                    clear = false;
                    break;
                }
            }
            if (clear) candidate.push_back(c);
        }
        if (candidate.size() > sites.size()) sites = candidate;
    }

    struct MoonPlacement { Cell primary; Cell moon; };
    struct RingPlacement { Cell primary; Material mat; float temp; };
    std::vector<MoonPlacement> moonPairs;
    std::vector<RingPlacement> ringSpecs;

    // Stage 1: Build all primary planetoids.
    for (std::size_t i = 0; i < sites.size(); ++i) {
        const Cell c = sites[i];
        const auto& rec = recipes[i];
        buildPlanetInto(*this, rec, c, gen);
        if (rec.features.dustRing) {
            ringSpecs.push_back({c, rec.features.ringMaterial, rec.temperature});
        }
    }

    // Resolve exact primary masses and inner radii before placing moons so
    // moons never overlap their host's inner radius or outweigh their host.
    updateSources();
    std::vector<Cell> placedMoons;
    if (wide) {
        for (std::size_t i = 0; i < sites.size(); ++i) {
            const auto& rec = recipes[i];
            if (rec.moonCount <= 0) continue;
            const Cell c = sites[i];
            float hostMass = rec.targetMass;
            float hostInner = float(rec.radius) * 2.2f + 100.f;
            for (const auto& g : planetoid_.field.grids) {
                if (std::hypot(float(g.center.x - c.x), float(g.center.y - c.y)) < 60.f) {
                    hostMass = g.mass();
                    hostInner = g.inner();
                    break;
                }
            }
            const float baseAngle = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
            float orbitR = hostInner + 210.f;
            for (int m = 0; m < rec.moonCount; ++m) {
                const float maxMoonMass = std::min(10000.f, hostMass * 0.65f);
                if (maxMoonMass < 1200.f) break;
                const PlanetRecipe moonRec = makePlanetRecipe(gen, true, maxMoonMass, false, true);
                const float estMoonInner = std::max(120.f, 2.1f * std::sqrt(moonRec.targetMass) + 40.f);
                orbitR = std::max(orbitR, hostInner + estMoonInner + 45.f);
                if (orbitR > GravityGrid::outerRadius(hostInner) * 0.78f) break;
                const float angle = baseAngle + (2.f * std::numbers::pi_v<float> * float(m)) / float(std::max(1, rec.moonCount))
                    + randRange(gen, -0.22f, 0.22f);
                const Cell mc{
                    std::clamp(c.x + int(std::lround(std::cos(angle) * orbitR)), 160, w - 160),
                    std::clamp(c.y + int(std::lround(std::sin(angle) * orbitR)), 160, h - 160)
                };
                // Check clearance against all other primaries and already-placed moons.
                bool moonClear = true;
                for (std::size_t j = 0; j < sites.size(); ++j) {
                    if (j == i) continue;
                    if (std::hypot(float(mc.x - sites[j].x), float(mc.y - sites[j].y)) < 750.f) {
                        moonClear = false;
                        break;
                    }
                }
                for (const Cell& pm : placedMoons) {
                    if (std::hypot(float(mc.x - pm.x), float(mc.y - pm.y)) < 420.f) {
                        moonClear = false;
                        break;
                    }
                }
                if (!moonClear) continue;
                buildPlanetInto(*this, moonRec, mc, gen);
                placedMoons.push_back(mc);
                moonPairs.push_back({c, mc});
                orbitR += 175.f + randRange(gen, 0.f, 45.f);
            }
        }
    }

    if (!moonPairs.empty()) updateSources();
    for (const auto& mp : moonPairs) {
        GravityGrid *host = nullptr, *sat = nullptr;
        for (auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - mp.primary.x), float(g.center.y - mp.primary.y)) < 50.f) host = &g;
            if (std::hypot(float(g.center.x - mp.moon.x), float(g.center.y - mp.moon.y)) < 50.f) sat = &g;
        }
        if (host && sat && host != sat && sat->mass() < host->mass()) {
            orbit(*sat, *host);
        }
    }
    for (const auto& rs : ringSpecs) {
        for (const auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - rs.primary.x), float(g.center.y - rs.primary.y)) < 50.f) {
                spawnDustRing(*this, g, rs.mat, rs.temp, gen);
                break;
            }
        }
    }
    // Spawn 1 (65% chance) or 2 (15% chance) wandering comets + 48-84 free-floating fused asteroids.
    if (wide) {
        sprinkleAsteroidsAndComets(gen, true);
    }
    particles_.compactActiveList();
}

void Simulation::sprinkleAsteroidsAndComets(std::mt19937& gen, bool allowAntimatter) {
    const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
    // 0.39.3 Identify stars and star-hosting worlds so asteroids & comets stay well outside their influence!
    const auto& grids = planetoid_.field.grids;
    std::vector<bool> isStarGrid(grids.size(), false);
    std::vector<bool> hasOrbitingStar(grids.size(), false);
    for (std::size_t gi = 0; gi < grids.size(); ++gi) {
        const auto& g = grids[gi];
        for (int dy = -2; dy <= 2 && !isStarGrid[gi]; dy += 2) {
            for (int dx = -2; dx <= 2 && !isStarGrid[gi]; dx += 2) {
                const int sx = g.center.x + dx, sy = g.center.y + dy;
                if (!planetoid_.grid.inBounds(sx, sy)) continue;
                if (const auto* q = particles_.get(planetoid_.grid.at(sx, sy)); q && q->material == Material::Starstuff)
                    isStarGrid[gi] = true;
            }
        }
    }
    for (std::size_t gi = 0; gi < grids.size(); ++gi) {
        if (isStarGrid[gi]) continue;
        for (std::size_t sj = 0; sj < grids.size(); ++sj) {
            if (!isStarGrid[sj]) continue;
            if (std::hypot(float(grids[gi].center.x - grids[sj].center.x),
                           float(grids[gi].center.y - grids[sj].center.y)) < 620.f) {
                hasOrbitingStar[gi] = true;
                break;
            }
        }
    }
    // Spawn 1 (65% chance) or 2 (15% chance) wandering comets at worldgen time
    // on sweeping trajectories across the system (not spawning from the edges later).
    const unsigned cometRoll = gen() % 100U;
    const int cometCount = cometRoll < 15U ? 2 : (cometRoll < 65U ? 1 : 0);
    for (int cIdx = 0; cIdx < cometCount; ++cIdx) {
        for (int trial = 0; trial < 30; ++trial) {
            const float angle = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
            const float dist = randRange(gen, 1200.f, float(std::min(w, h)) * 0.42f);
            const Vec2 pos{
                std::clamp(w * 0.5f + std::cos(angle) * dist, 240.f, float(w - 240)),
                std::clamp(h * 0.5f + std::sin(angle) * dist, 240.f, float(h - 240))
            };
            bool clear = true;
            for (std::size_t gi = 0; gi < grids.size(); ++gi) {
                const auto& g = grids[gi];
                float minD = std::max(450.f, g.inner() + 260.f);
                if (isStarGrid[gi]) minD = std::max(minD, std::max(680.f, g.outer() + 240.f));
                else if (hasOrbitingStar[gi]) minD = std::max(minD, std::max(840.f, g.outer() + 240.f));
                if (std::hypot(pos.x - float(g.center.x), pos.y - float(g.center.y)) < minD) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;
            // Aim roughly across the system with a gentle tangential offset so it performs a sweeping flyby.
            const float aimX = (w * 0.5f - pos.x) + randRange(gen, -900.f, 900.f);
            const float aimY = (h * 0.5f - pos.y) + randRange(gen, -900.f, 900.f);
            if (spawnComet(pos, {aimX, aimY})) break;
        }
    }

    // Spawn 48-84 free-floating fused asteroids outside all planetoid gravity radii.
    // 50% rock types, 50% eclectic mix (all powders, frozen liquids/gases at matching
    // dispense temperature, and fuseable explosives like Thermite). Most start stationary
    // (70%), with 30% given a gentle initial drift.
    constexpr Material rockAsteroids[] = {
        Material::Basalt, Material::Granite, Material::Sandstone,
        Material::Olivine, Material::Pumice, Material::Obsidian, Material::Quartz
    };
    constexpr Material wildAsteroids[] = {
        Material::Iron, Material::Gold, Material::Lead, Material::Sulfur,
        Material::Gallium, Material::Platinum, Material::Carbon, Material::Wood,
        Material::Clay, Material::Sand, Material::Soil, Material::Glass,
        Material::Iridium, Material::Osmium, Material::Anar, Material::Cryolite,
        Material::Calorite, Material::Bremsstrahlite, Material::Soot, Material::Thermite,
        Material::Ice, Material::FrozenOil, Material::FrozenAcid, Material::DryIce,
        Material::SolidNitrogen, Material::SolidOxygen, Material::SolidHydrogen,
        Material::SolidAmmonia, Material::SolidMethane, Material::SolidChlorine
    };
    const int asteroidCount = 48 + int(gen() % 37U);
    std::vector<Cell> asteroidSites;
    asteroidSites.reserve(static_cast<std::size_t>(asteroidCount));
    for (int ai = 0; ai < asteroidCount; ++ai) {
        for (int trial = 0; trial < 40; ++trial) {
            const int ax = 220 + int(gen() % static_cast<unsigned>(std::max(1, w - 440)));
            const int ay = 220 + int(gen() % static_cast<unsigned>(std::max(1, h - 440)));
            bool clear = true;
            for (std::size_t gi = 0; gi < grids.size(); ++gi) {
                const auto& g = grids[gi];
                float minDist = (trial < 25) ? (g.outer() + 24.f) : (g.inner() + 180.f);
                if (isStarGrid[gi]) minDist = std::max(680.f, g.outer() + 240.f);
                else if (hasOrbitingStar[gi]) minDist = std::max(840.f, g.outer() + 240.f);
                if (std::hypot(float(ax - g.center.x), float(ay - g.center.y)) < minDist) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;
            for (Cell prev : asteroidSites) {
                if (std::hypot(float(ax - prev.x), float(ay - prev.y)) < 58.f) {
                    clear = false;
                    break;
                }
            }
            if (!clear) continue;

            Material mat = ((gen() % 100U) < 50U)
                ? rockAsteroids[gen() % std::size(rockAsteroids)]
                : wildAsteroids[gen() % std::size(wildAsteroids)];
            // Make Bremsstrahlite asteroids very rare (~25x rarer than normal wild asteroids).
            if (mat == Material::Bremsstrahlite && (gen() % 25U) != 0U) {
                mat = rockAsteroids[gen() % std::size(rockAsteroids)];
            }
            // In Ecosystems / Eden (!allowAntimatter), make Calorite 5x rarer and Cryolite 2x rarer.
            if (!allowAntimatter) {
                if (mat == Material::Calorite && (gen() % 5U) != 0U) {
                    mat = rockAsteroids[gen() % std::size(rockAsteroids)];
                } else if (mat == Material::Cryolite && (gen() % 2U) != 0U) {
                    mat = rockAsteroids[gen() % std::size(rockAsteroids)];
                }
            }
            if (allowAntimatter && (gen() % 100U) < 5U) {
                mat = Material::Antisand;
            }
            const float temp = thermalProperties(mat).dispenseTemperature;
            const float bRad = randRange(gen, 2.2f, 5.2f);
            const float phase = randRange(gen, 0.f, 6.283185f);
            const int lim = int(std::ceil(bRad)) + 1;
            std::uint32_t groupId = 0;
            for (int dy = -lim; dy <= lim; ++dy) {
                for (int dx = -lim; dx <= lim; ++dx) {
                    const float a = std::atan2(float(dy), float(dx));
                    const float rLim = bRad * (1.0f + 0.22f * std::cos(2.f * a + phase) + 0.12f * std::sin(3.f * a - phase));
                    if (std::hypot(float(dx), float(dy)) > rLim) continue;
                    const int wx = ax + dx, wy = ay + dy;
                    if (!planetoid_.grid.inBounds(wx, wy) || planetoid_.grid.at(wx, wy)) continue;
                    if (spawnFused(mat, wx, wy)) {
                        const ParticleHandle h = planetoid_.grid.at(wx, wy);
                        if (auto* p = particles_.get(h)) {
                            if (std::abs(temp - AmbientTemperature) > 0.5f)
                                setTemperature(wx, wy, temp);
                            if (p->solidGroup != 0) groupId = p->solidGroup;
                        }
                    }
                }
            }
            if (groupId != 0) {
                if ((gen() % 100U) < 30U) {
                    const float dir = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
                    const float spd = randRange(gen, 0.08f, 0.36f);
                    setSolidClusterVelocity(groupId, std::cos(dir) * spd, std::sin(dir) * spd);
                }
                asteroidSites.push_back({ax, ay});
                break;
            }
        }
    }
}

void Simulation::seedGasGiant(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed = rng_();
    std::cout << "Gas Giant scenario seed: " << seed << '\n';
    rng_.seed(seed);
    std::mt19937 gen(seed ^ 0x51a97eU);
    nameRng_.seed(seed ^ 0xb41d3cU);

    const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
    const Cell center{w / 2, h / 2};
    const bool wide = std::min(w, h) >= 3000;

    // Target 30k-80k total mass: small rocky/metallic core, dense compressed
    // gas mantle (~60% of atmosphere radius), and a fluffy outer Hydrogen/Helium
    // atmosphere (~40% outer shell).
    const int gasRadius = wide ? (158 + int(gen() % 56)) : std::min(std::min(w, h) / 4, 165);
    const int coreRadius = std::clamp(gasRadius / 8, 14, 20);
    const int compressRadius = std::max(coreRadius + 12, int(float(gasRadius) * 0.56f));
    const bool banded = (gen() % 2) == 0;
    const Material primaryTrace = (gen() % 2) == 0 ? Material::Methane : Material::Ammonia;
    const Material secondaryTrace = primaryTrace == Material::Methane ? Material::Ammonia : Material::Methane;

    for (int y = -gasRadius; y <= gasRadius; ++y) {
        for (int x = -gasRadius; x <= gasRadius; ++x) {
            const float r = std::hypot(float(x) + 0.5f, float(y) + 0.5f);
            if (r > float(gasRadius)) continue;
            if (r <= float(coreRadius)) {
                Material m = Material::Basalt;
                if (r < float(coreRadius) * 0.45f) m = (gen() % 6 == 0) ? Material::Gold : Material::Iron;
                else if (gen() % 3 == 0) m = Material::Olivine;
                spawn(m, center.x + x, center.y + y);
                continue;
            }
            if (r <= float(compressRadius)) {
                // Loosely pre-stratify the compressed mantle by density so it
                // settles and sleeps rapidly while retaining subtle atmospheric bands.
                const float mFrac = (r - float(coreRadius)) / std::max(1.0f, float(compressRadius - coreRadius));
                const float jitter = (float(int(gen() % 101) - 50) * 0.0005f);
                const float f = mFrac + jitter;
                Material g = Material::Hydrogen;
                if (f < 0.07f) g = secondaryTrace;
                else if (f < 0.16f) g = primaryTrace;
                else if (f < 0.34f) g = Material::Helium;
                else g = Material::Hydrogen;
                if (spawn(g, center.x + x, center.y + y)) {
                    if (auto* p = particles_.get(planetoid_.grid.at(center.x + x, center.y + y)))
                        p->compressed = true;
                }
                continue;
            }
            // Fluffy outer gas atmosphere tapering smoothly toward space.
            const float frac = (r - float(compressRadius)) / std::max(1.0f, float(gasRadius - compressRadius));
            const int fillChance = int(70.0f - frac * 54.0f);
            if (int(gen() % 100U) >= std::max(14, fillChance)) continue;

            const unsigned roll = gen() % 100U;
            const bool band = banded && (std::abs(y) / 14) % 2 == 1;
            Material g = Material::Hydrogen;
            if (roll < 78U) g = Material::Hydrogen;
            else if (roll < 92U) g = Material::Helium;
            else if (roll < (band ? 98U : 96U)) g = primaryTrace;
            else g = secondaryTrace;
            spawn(g, center.x + x, center.y + y);
        }
    }

    // 2 to 4 small moons (1k-5k mass each) in well-spaced orbits around the gas giant.
    const int moonCount = 2 + int(gen() % 3);
    constexpr Material moonRocks[] = {Material::Basalt, Material::Granite, Material::Olivine, Material::Sandstone};
    std::vector<Cell> moonSites;
    float orbitRadius = std::max(float(gasRadius) + 210.0f, 390.0f);
    for (int m = 0; m < moonCount; ++m) {
        const float angle = std::uniform_real_distribution<float>(0.0f, 6.283185f)(gen);
        const Cell mc{
            std::clamp(center.x + int(std::lround(std::cos(angle) * orbitRadius)), 80, w - 80),
            std::clamp(center.y + int(std::lround(std::sin(angle) * orbitRadius)), 80, h - 80)
        };
        const int mr = 13 + int(gen() % 11); // ~1.2k - 4.8k mass
        const Material baseRock = moonRocks[gen() % std::size(moonRocks)];
        const bool icy = (gen() % 3) == 0;
        const bool metalCore = (gen() % 2) == 0;
        for (int y = -mr; y <= mr; ++y) {
            for (int x = -mr; x <= mr; ++x) {
                const float r = std::hypot(float(x) + 0.5f, float(y) + 0.5f);
                if (r > float(mr)) continue;
                Material mat = baseRock;
                if (metalCore && r < float(mr) * 0.35f) mat = Material::Iron;
                else if (icy && r > float(mr) * 0.70f) mat = Material::Water;
                spawn(mat, mc.x + x, mc.y + y);
            }
        }
        moonSites.push_back(mc);
        orbitRadius += 145.0f + float(gen() % 55);
    }

    updateSources();
    GravityGrid* giant = nullptr;
    for (auto& g : planetoid_.field.grids) {
        if (std::hypot(float(g.center.x - center.x), float(g.center.y - center.y)) < 40.0f) {
            giant = &g;
            break;
        }
    }
    if (giant) {
        for (const auto& mc : moonSites) {
            for (auto& g : planetoid_.field.grids) {
                if (&g == giant) continue;
                if (std::hypot(float(g.center.x - mc.x), float(g.center.y - mc.y)) < 35.0f) {
                    orbit(g, *giant);
                    break;
                }
            }
        }
    }
}

namespace {
// Sprinkle diffuse, gently drifting nebula clouds of Cosmic Dust across open interplanetary space (0.31.0).
void sprinkleCosmicDustClouds(Simulation& world, std::mt19937& gen) {
    const int w = world.planetoid().grid.width();
    const int h = world.planetoid().grid.height();
    if (w < 128 || h < 128) return;
    const int areaFactor = std::max(1, (w / 512) * (h / 512));
    const int cloudCount = std::clamp(3 + areaFactor / 3, 4, 26);
    const auto& grids = world.field().grids;
    std::uniform_real_distribution<float> u01(0.0f, 1.0f);
    std::normal_distribution<float> norm(0.0f, 1.0f);

    for (int ci = 0; ci < cloudCount; ++ci) {
        int cx = 0, cy = 0;
        bool placed = false;
        for (int tries = 0; tries < 24 && !placed; ++tries) {
            cx = 64 + int(gen() % static_cast<unsigned>(std::max(1, w - 128)));
            cy = 64 + int(gen() % static_cast<unsigned>(std::max(1, h - 128)));
            bool clear = true;
            for (const auto& g : grids) {
                const float d = std::hypot(float(cx - g.center.x), float(cy - g.center.y));
                if (d < std::max(75.0f, g.inner() * 0.65f)) { clear = false; break; }
            }
            if (clear) placed = true;
        }
        if (!placed) continue;

        const float theta = u01(gen) * 6.2831853f;
        const float cs = std::cos(theta), sn = std::sin(theta);
        const float rx = 28.0f + u01(gen) * 68.0f;
        const float ry = 10.0f + u01(gen) * 26.0f;
        const float driftAng = u01(gen) * 6.2831853f;
        const float driftSpd = 0.14f + u01(gen) * 0.24f;
        const float dvx = std::cos(driftAng) * driftSpd;
        const float dvy = std::sin(driftAng) * driftSpd;
        const int count = 40 + int(gen() % 65U);

        for (int k = 0; k < count; ++k) {
            const float lx = norm(gen) * rx * 0.55f;
            const float ly = norm(gen) * ry * 0.55f;
            const int px = cx + int(std::lround(lx * cs - ly * sn));
            const int py = cy + int(std::lround(lx * sn + ly * cs));
            if (!world.planetoid().grid.inBounds(px, py)) continue;
            if (world.planetoid().grid.at(px, py)) continue;
            if (world.spawn(Material::CosmicDust, px, py)) {
                world.setTemperature(px, py, -140.0f);
                const ParticleHandle ph = world.planetoid().grid.at(px, py);
                if (auto* p = world.particles().get(ph)) {
                    p->vx = dvx + (u01(gen) - 0.5f) * 0.08f;
                    p->vy = dvy + (u01(gen) - 0.5f) * 0.08f;
                }
            }
        }
    }
}
} // namespace

void Simulation::seedLivingPlanetoids(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed = rng_();
    std::cout << "Living Planetoids scenario seed: " << seed << '\n';
    rng_.seed(seed);
    std::mt19937 gen(seed ^ 0x51a7b3U);
    nameRng_.seed(seed ^ 0xc91e4U);
    setPhotosynthesisEnabled(SpeciesId::Tree, true);
    setPhotosynthesisEnabled(SpeciesId::Grass, true);
    setChroniteDefaultScale(150.0f);

    const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
    const bool wide = std::min(w, h) >= 6000;
    const int count = std::min(w, h) >= 1000 ? 10 : 3;

    // Build life-friendly recipes: higher fraction of temperate/mild worlds with atmospheres,
    // soil crusts, water oceans, soap lakes, and surface sulfur deposits.
    std::vector<PlanetRecipe> recipes;
    recipes.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        PlanetRecipe rec = makePlanetRecipe(gen, false, wide ? 90000.f : 6000.f, wide);
        if (rec.isGasGiant && (gen() % 100U) < 70U) {
            rec = makePlanetRecipe(gen, false, wide ? 55000.f : 6000.f, false);
            rec.isGasGiant = false;
        }
        if (!rec.isGasGiant) {
            const unsigned clim = gen() % 100U;
            if (clim < 62U) {
                rec.tempRegime = TempRegime::Standard;
                rec.temperature = randRange(gen, 6.f, 34.f);
            } else if (clim < 82U) {
                rec.tempRegime = TempRegime::Iceball;
                rec.temperature = randRange(gen, -42.f, 2.f);
            } else {
                rec.tempRegime = TempRegime::Hot;
                rec.temperature = randRange(gen, 42.f, 110.f);
            }
            if ((gen() % 100U) < 85U) {
                rec.atmo.enabled = true;
                const unsigned aRoll = gen() % 100U;
                if (aRoll < 55U) {
                    rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
                    rec.atmo.weights = {0.40f, 0.35f, 0.25f};
                } else if (aRoll < 80U) {
                    rec.atmo.primaries = {Material::CO2, Material::Hydrogen, Material::Nitrogen};
                    rec.atmo.weights = {0.45f, 0.30f, 0.25f};
                } else {
                    rec.atmo.primaries = {Material::Nitrogen, Material::Oxygen, Material::CO2};
                    rec.atmo.weights = {0.45f, 0.30f, 0.25f};
                }
            }
            if (rec.tempRegime == TempRegime::Standard && (gen() % 100U) < 68U) {
                rec.crust.enabled = true;
                rec.crust.land = Material::Soil;
                rec.crust.thickness = std::max(rec.crust.thickness, 0.095f);
            }
            if (rec.tempRegime == TempRegime::Standard && (gen() % 100U) < 42U) {
                rec.ocean.enabled = true;
                rec.ocean.material = ((gen() % 100U) < 15U) ? Material::Brine : Material::Water;
            }
            rec.features.soapLakes = (rec.tempRegime == TempRegime::Standard && (gen() % 100U) < 45U);
            rec.features.sulfurDeposits = (!rec.ocean.enabled && (gen() % 100U) < 35U);
        }
        if (!wide) {
            rec.moonCount = 0;
            rec.radius = std::min(rec.radius, 24);
            rec.atmo.enabled = true;
            if (rec.atmo.primaries.empty()) {
                rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
                rec.atmo.weights = {0.40f, 0.35f, 0.25f};
            }
        }
        recipes.push_back(std::move(rec));
    }

    // Reserve slot 0 on wide systems for a Goldilocks Mini-Star + orbiting Chronite Daisyworld!
    const bool spawnStarSystem = wide && count >= 4;
    std::mt19937 positions(seed ^ 0x8431efU);
    std::vector<Cell> sites;
    std::vector<Cell> candidate;
    for (int attempt = 0; attempt < 64 && int(sites.size()) < count; ++attempt) {
        candidate.clear();
        const int extra = std::min(2200, attempt * 110);
        if (spawnStarSystem) candidate.push_back({w / 2, h / 2});
        for (int trial = 0; trial < 1200 && int(candidate.size()) < count; ++trial) {
            const std::size_t idx = candidate.size();
            const bool host = recipes[idx].moonCount > 0;
            const int margin = wide ? (host ? 680 : 240) : 32;
            const int dx = std::min(w / 2 - margin, (host ? 2450 : 2900) + extra);
            const int dy = std::min(h / 2 - margin, (host ? 1450 : 1850) + extra);
            if (dx < 0 || dy < 0) break;
            Cell c{w / 2 + std::uniform_int_distribution<int>(-dx, dx)(positions),
                   h / 2 + std::uniform_int_distribution<int>(-dy, dy)(positions)};
            bool clear = true;
            for (std::size_t j = 0; j < candidate.size(); ++j) {
                const bool otherHost = (j == 0 && spawnStarSystem) || recipes[j].moonCount > 0;
                const int gap = wide
                    ? (host && otherHost ? 1900 : (host || otherHost ? 1650 : 1220))
                    : std::clamp(std::min(w, h) / 4, 72, 240);
                if (std::hypot(float(c.x - candidate[j].x), float(c.y - candidate[j].y)) < float(gap)) {
                    clear = false;
                    break;
                }
            }
            if (clear) candidate.push_back(c);
        }
        if (candidate.size() > sites.size()) sites = candidate;
    }

    struct SeedTarget {
        Cell center;
        int radius;
        float temp;
        bool hasOcean;
        bool hasSulfur;
        bool hasMetalCore;
        bool hasChronite;
        bool forceDaisy;
        bool hasSoil;
        bool hasMaficRock;
        bool hasAtmo;
    };
    std::vector<SeedTarget> targets;
    struct MoonPlacement { Cell primary; Cell moon; };
    std::vector<MoonPlacement> moonPairs;

    // Stage 1: Build Goldilocks Mini-Star at sites[0] (if wide) + all other primary worlds.
    for (std::size_t i = 0; i < sites.size(); ++i) {
        const Cell c = sites[i];
        if (i == 0 && spawnStarSystem) {
            // Compact Goldilocks Mini-Star: heavy Osmium core (r=14) + 4 Calorite photosphere lamps + Chronite 150x
            for (int dy = -15; dy <= 15; ++dy) {
                for (int dx = -15; dx <= 15; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > 15 * 15) continue;
                    const Material m = (d2 <= 12 * 12) ? Material::Osmium : Material::Basalt;
                    if (spawn(m, c.x + dx, c.y + dy)) setTemperature(c.x + dx, c.y + dy, 650.f);
                }
            }
            for (int k = 0; k < 4; ++k) {
                const float ang = (2.f * std::numbers::pi_v<float> * float(k)) / 4.f;
                const int lx = c.x + int(std::lround(std::cos(ang) * 14.5f));
                const int ly = c.y + int(std::lround(std::sin(ang) * 14.5f));
                eraseAt(lx, ly);
                if (spawn(Material::Calorite, lx, ly)) setTemperature(lx, ly, 1600.f);
            }
            eraseAt(c.x, c.y);
            spawn(Material::Chronite, c.x, c.y);
            continue;
        }
        const auto& rec = recipes[i];
        buildPlanetInto(*this, rec, c, gen);
        bool addChron = !rec.isGasGiant && (gen() % 100U) < 24U;
        if (addChron) {
            eraseAt(c.x, c.y);
            spawn(Material::Chronite, c.x, c.y);
        }
        if (!rec.isGasGiant) {
            const bool hasSoil = rec.crust.enabled && rec.crust.land == Material::Soil;
            const bool hasMafic = (rec.crust.land == Material::Basalt || rec.crust.land == Material::Olivine ||
                                   rec.baseRock == Material::Basalt || rec.baseRock == Material::Olivine);
            targets.push_back({c, rec.radius, rec.temperature, rec.ocean.enabled,
                               rec.features.sulfurDeposits, rec.core.style != CoreSpec::Style::None,
                               addChron, false, hasSoil, hasMafic, rec.atmo.enabled});
        }
    }

    updateSources();
    std::vector<Cell> placedMoons;
    if (wide) {
        // Place 1 stable orbiting Chronite Daisyworld around the Goldilocks Mini-Star (well outside starInner, zero sibling perturbation!)
        if (spawnStarSystem && !sites.empty()) {
            const Cell starC = sites[0];
            float starInner = 240.f;
            for (const auto& g : planetoid_.field.grids) {
                if (std::hypot(float(g.center.x - starC.x), float(g.center.y - starC.y)) < 60.f) {
                    starInner = g.inner();
                    break;
                }
            }
            const float orbitDist = std::max(380.f, starInner + 150.f);
            const float ang = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
            const Cell pc{
                std::clamp(starC.x + int(std::lround(std::cos(ang) * orbitDist)), 160, w - 160),
                std::clamp(starC.y + int(std::lround(std::sin(ang) * orbitDist)), 160, h - 160)
            };
            PlanetRecipe orbRec = makePlanetRecipe(gen, true, 5200.f, false);
            orbRec.isGasGiant = false;
            orbRec.tempRegime = TempRegime::Standard;
            orbRec.temperature = 16.f;
            orbRec.crust.enabled = true;
            orbRec.crust.land = Material::Soil;
            orbRec.crust.thickness = 0.11f;
            orbRec.atmo.enabled = true;
            orbRec.atmo.primaries = {Material::Nitrogen, Material::Oxygen, Material::CO2};
            orbRec.atmo.weights = {0.45f, 0.30f, 0.25f};
            orbRec.ocean.enabled = false;
            orbRec.features.soapLakes = true;
            buildPlanetInto(*this, orbRec, pc, gen);
            eraseAt(pc.x, pc.y);
            spawn(Material::Chronite, pc.x, pc.y);
            placedMoons.push_back(pc);
            moonPairs.push_back({starC, pc});
            targets.push_back({pc, orbRec.radius, orbRec.temperature, false, false, true, true, true, true, true, true});
        }
        // Standard moons for remaining primaries
        for (std::size_t i = (spawnStarSystem ? 1 : 0); i < sites.size(); ++i) {
            const auto& rec = recipes[i];
            if (rec.moonCount <= 0) continue;
            const Cell c = sites[i];
            float hostMass = rec.targetMass, hostInner = float(rec.radius) * 2.2f + 100.f;
            for (const auto& g : planetoid_.field.grids) {
                if (std::hypot(float(g.center.x - c.x), float(g.center.y - c.y)) < 60.f) {
                    hostMass = g.mass(); hostInner = g.inner(); break;
                }
            }
            const float baseAngle = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
            float orbitR = hostInner + 210.f;
            for (int m = 0; m < rec.moonCount; ++m) {
                const float maxMoonMass = std::min(9000.f, hostMass * 0.65f);
                if (maxMoonMass < 1200.f) break;
                PlanetRecipe moonRec = makePlanetRecipe(gen, true, maxMoonMass, false);
                moonRec.tempRegime = TempRegime::Standard;
                moonRec.temperature = randRange(gen, 8.f, 28.f);
                moonRec.atmo.enabled = true;
                moonRec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
                moonRec.atmo.weights = {0.40f, 0.35f, 0.25f};
                moonRec.crust.enabled = true;
                moonRec.crust.land = Material::Soil;
                const float estMoonInner = std::max(120.f, 2.1f * std::sqrt(moonRec.targetMass) + 40.f);
                orbitR = std::max(orbitR, hostInner + estMoonInner + 45.f);
                if (orbitR > GravityGrid::outerRadius(hostInner) * 0.78f) break;
                const float angle = baseAngle + (2.f * std::numbers::pi_v<float> * float(m)) / float(std::max(1, rec.moonCount));
                const Cell mc{
                    std::clamp(c.x + int(std::lround(std::cos(angle) * orbitR)), 160, w - 160),
                    std::clamp(c.y + int(std::lround(std::sin(angle) * orbitR)), 160, h - 160)
                };
                bool clear = true;
                for (std::size_t j = 0; j < sites.size(); ++j)
                    if (j != i && std::hypot(float(mc.x - sites[j].x), float(mc.y - sites[j].y)) < 750.f) { clear = false; break; }
                for (const Cell& pm : placedMoons)
                    if (std::hypot(float(mc.x - pm.x), float(mc.y - pm.y)) < 420.f) { clear = false; break; }
                if (!clear) continue;
                buildPlanetInto(*this, moonRec, mc, gen);
                placedMoons.push_back(mc);
                moonPairs.push_back({c, mc});
                orbitR += 180.f;
            }
        }
    }

    if (!moonPairs.empty()) updateSources();
    for (const auto& mp : moonPairs) {
        GravityGrid *host = nullptr, *sat = nullptr;
        for (auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - mp.primary.x), float(g.center.y - mp.primary.y)) < 50.f) host = &g;
            if (std::hypot(float(g.center.x - mp.moon.x), float(g.center.y - mp.moon.y)) < 50.f) sat = &g;
        }
        if (host && sat && host != sat && sat->mass() < host->mass()) orbit(*sat, *host);
    }

    // Helper: scatter seeds cleanly onto the surface of a planetoid by scanning inward from outside!
    auto seedSurface = [&](Cell center, int approxR, Material mat, int countSeeds, float phase, bool intoWater = false) {
        for (int k = 0; k < countSeeds; ++k) {
            const float ang = phase + (2.f * std::numbers::pi_v<float> * float(k)) / float(std::max(1, countSeeds));
            const float ux = std::cos(ang), uy = std::sin(ang);
            for (int r = approxR + 18; r >= std::max(4, approxR - 14); --r) {
                const int wx = center.x + int(std::lround(ux * float(r)));
                const int wy = center.y + int(std::lround(uy * float(r)));
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto hCell = planetoid_.grid.at(wx, wy);
                if (!hCell) continue;
                const auto* q = particles_.get(hCell);
                if (!q || isFreeGas(*q)) continue;
                if (intoWater && (q->material == Material::Water || q->material == Material::Brine)) {
                    eraseAt(wx, wy);
                    spawn(mat, wx, wy);
                    break;
                }
                if (!intoWater && !isLiquid(q->material)) {
                    const int sx = center.x + int(std::lround(ux * float(r + 1)));
                    const int sy = center.y + int(std::lround(uy * float(r + 1)));
                    if (planetoid_.grid.inBounds(sx, sy)) {
                        displaceFreeGasAt(sx, sy, mat);
                        if (!planetoid_.grid.at(sx, sy)) spawn(mat, sx, sy);
                    }
                    break;
                }
            }
        }
    };

    // Helper: top up a planetoid's atmosphere with guild-matched gases after life is selected!
    auto topUpAtmo = [&](Cell center, int approxR, float temp, Material g1, Material g2, Material g3, int countGas) {
        for (int i = 0; i < countGas; ++i) {
            const float ang = (2.f * std::numbers::pi_v<float> * float(i)) / float(std::max(1, countGas));
            const int ring = approxR + 4 + (i % 6) * 3;
            const int gx = center.x + int(std::lround(std::cos(ang) * float(ring)));
            const int gy = center.y + int(std::lround(std::sin(ang) * float(ring)));
            if (!planetoid_.grid.inBounds(gx, gy) || planetoid_.grid.at(gx, gy)) continue;
            const Material gm = (i % 3 == 0) ? g1 : ((i % 3 == 1) ? g2 : g3);
            if (spawn(gm, gx, gy)) setTemperature(gx, gy, temp);
        }
    };

    // Helper: sprinkle a few small surface pockets of a trace powder (Sulfur or Rust) on selected worlds.
    auto sprinkleSurfaceMat = [&](Cell center, int approxR, float temp, Material mat, int pockets) {
        for (int k = 0; k < pockets; ++k) {
            const float ang = (2.f * std::numbers::pi_v<float> * float(k)) / float(std::max(1, pockets)) + 0.17f;
            const float ux = std::cos(ang), uy = std::sin(ang);
            for (int r = approxR + 12; r >= std::max(4, approxR - 10); --r) {
                const int wx = center.x + int(std::lround(ux * float(r)));
                const int wy = center.y + int(std::lround(uy * float(r)));
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto hCell = planetoid_.grid.at(wx, wy);
                if (!hCell) continue;
                const auto* q = particles_.get(hCell);
                if (!q || isFreeGas(*q) || isLiquid(q->material)) continue;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int sx = wx + dx, sy = wy + dy;
                        if (!planetoid_.grid.inBounds(sx, sy)) continue;
                        const auto* sq = particles_.get(planetoid_.grid.at(sx, sy));
                        if (sq && !isFreeGas(*sq) && !isLiquid(sq->material)) {
                            eraseAt(sx, sy);
                            if (spawn(mat, sx, sy)) setTemperature(sx, sy, temp);
                        }
                    }
                }
                break;
            }
        }
    };

    // Helper: carve 1-2 compact shallow basins on the rim filled with a starter liquid (e.g. Ethanol, LiquidAmmonia).
    auto carveStarterPool = [&](Cell center, int approxR, float temp, Material mat, int poolCount) {
        for (int pi = 0; pi < poolCount; ++pi) {
            const float ang0 = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
            const float ux = std::cos(ang0), uy = std::sin(ang0);
            int surfR = -1;
            for (int r = approxR + 12; r >= std::max(6, approxR - 10); --r) {
                const int wx = center.x + int(std::lround(ux * float(r)));
                const int wy = center.y + int(std::lround(uy * float(r)));
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(wx, wy));
                if (q && !isFreeGas(*q) && !isLiquid(q->material)) { surfR = r; break; }
            }
            if (surfR < 8) continue;
            const float arcHalf = std::clamp(4.4f / float(surfR), 0.09f, 0.22f);
            const float depth = 5.2f;
            const float fillR = float(surfR) - 1.5f;
            for (int dy = -surfR - 3; dy <= surfR + 3; ++dy) {
                for (int dx = -surfR - 3; dx <= surfR + 3; ++dx) {
                    const float dist = std::hypot(float(dx), float(dy));
                    if (dist < float(surfR) - depth - 1.f || dist > float(surfR) + 1.5f) continue;
                    const float a = std::atan2(float(dy), float(dx));
                    float da = std::fmod(a - ang0 + 3.f * std::numbers::pi_v<float>, 2.f * std::numbers::pi_v<float>) - std::numbers::pi_v<float>;
                    if (std::abs(da) > arcHalf) continue;
                    const float profile = std::cos((da / arcHalf) * (std::numbers::pi_v<float> * 0.5f));
                    if (dist >= float(surfR) - depth * profile && dist <= float(surfR) + 1.2f) {
                        const int wx = center.x + dx, wy = center.y + dy;
                        if (!planetoid_.grid.inBounds(wx, wy)) continue;
                        const auto* sq = particles_.get(planetoid_.grid.at(wx, wy));
                        if (sq && !isFreeGas(*sq) && !isLiquid(sq->material)) {
                            eraseAt(wx, wy);
                            if (dist <= fillR && spawn(mat, wx, wy)) setTemperature(wx, wy, temp);
                        }
                    }
                }
            }
        }
    };

    // Stage 2: Seed ~66% of planetoids (minimum 2 on small maps, 4 on wide maps) with environment-matched guilds,
    //          ensuring each selected world has the exact atmosphere gases & substrates its guild needs to thrive!
    int seededWorlds = 0;
    const int minSeeded = wide ? 4 : 2;
    for (std::size_t ti = 0; ti < targets.size(); ++ti) {
        const auto& t = targets[ti];
        const bool pick = t.forceDaisy || (seededWorlds < minSeeded && ti + static_cast<std::size_t>(minSeeded - seededWorlds) >= targets.size())
            || ((gen() % 100U) < 66U);
        if (!pick) continue;
        ++seededWorlds;
        const int gasTopUp = std::clamp(t.radius * 5, 110, 260);
        if (t.forceDaisy || (t.hasChronite && t.temp >= -20.f && t.temp <= 42.f && (gen() % 100U) < 55U)) {
            // Daisyworld Guild (needs any atmo + Soil/Rock + -30..80 C)
            topUpAtmo(t.center, t.radius, t.temp, Material::Nitrogen, Material::Oxygen, Material::CO2, gasTopUp);
            seedSurface(t.center, t.radius, Material::BlackDaisySeed, 14, 0.0f);
            seedSurface(t.center, t.radius, Material::WhiteDaisySeed, 14, 0.22f);
            seedSurface(t.center, t.radius, Material::BalloonSpore, 5, 0.32f);
            if (t.temp >= -5.f && t.temp <= 45.f) {
                seedSurface(t.center, t.radius, Material::MossSeed, 8, 0.4f);
            }
            seedSurface(t.center, t.radius, Material::MoldSpore, 8, 0.6f);
        } else if (t.hasOcean && t.temp >= 2.f && t.temp <= 36.f) {
            // Oceanic Kelp + Serpentinizer + Methanogen Guild
            topUpAtmo(t.center, t.radius, t.temp, Material::CO2, Material::Hydrogen, Material::Oxygen, gasTopUp);
            seedSurface(t.center, t.radius, Material::KelpSeed, 14, 0.0f, true);
            if (t.hasMaficRock && !t.hasSoil) {
                seedSurface(t.center, t.radius, Material::SerpSpore, 10, 0.3f);
            } else {
                seedSurface(t.center, t.radius, Material::GrassSeed, 12, 0.3f);
            }
            seedSurface(t.center, t.radius, Material::MethanSpore, 10, 0.6f);
        } else if (t.temp > 38.f || (t.hasSulfur && t.temp >= 26.f)) {
            // Volcanic / Geothermal Guild (Thermophiles & Yellow Flowers need Sulfur; DeepVine <= 80 C; CoreEater needs metal core)
            topUpAtmo(t.center, t.radius, t.temp, Material::Oxygen, Material::Hydrogen, Material::CO2, gasTopUp);
            if (!t.hasSulfur && (gen() % 100U) < 90U) sprinkleSurfaceMat(t.center, t.radius, t.temp, Material::Sulfur, 8);
            seedSurface(t.center, t.radius, Material::ThermoSpore, 12, 0.17f);
            seedSurface(t.center, t.radius, Material::YellowFlowerSeed, 10, 0.25f);
            if (t.temp <= 80.f) seedSurface(t.center, t.radius, Material::VineSeed, 8, 0.45f);
            if (t.hasMetalCore) seedSurface(t.center, t.radius, Material::CoreSpore, 8, 0.65f);
        } else if (t.temp < 4.f) {
            // Cryo-Thaw Guild (Purple Flowers consume Ammonia; Methanogens need CO2+H2; CryoLichen needs N2/NH3)
            topUpAtmo(t.center, t.radius, t.temp, Material::CO2, Material::Hydrogen, Material::Ammonia, gasTopUp);
            if ((gen() % 100U) < 90U) {
                if (t.temp < -75.f) sprinkleSurfaceMat(t.center, t.radius, t.temp, Material::SolidAmmonia, 7);
                else if (t.temp <= -34.f) carveStarterPool(t.center, t.radius, t.temp, Material::LiquidAmmonia, 1);
            }
            seedSurface(t.center, t.radius, Material::PurpleFlowerSeed, 12, 0.1f);
            seedSurface(t.center, t.radius, Material::MethanSpore, 12, 0.3f);
            seedSurface(t.center, t.radius, Material::CryoSpore, 8, 0.5f);
            seedSurface(t.center, t.radius, Material::VineSeed, 8, 0.7f);
            if (t.temp >= -28.f) seedSurface(t.center, t.radius, Material::BlackDaisySeed, 8, 0.85f);
        } else {
            // Temperate Forest + Closed Carbon-Oxygen-Soil Loop + Rainbow Flowers!
            if (t.hasSoil) {
                topUpAtmo(t.center, t.radius, t.temp, Material::Oxygen, Material::CO2, Material::Nitrogen, gasTopUp);
                if ((gen() % 100U) < 90U) carveStarterPool(t.center, t.radius, t.temp, Material::Ethanol, 1);
                seedSurface(t.center, t.radius, Material::TreeSeed, 10, 0.0f);
                seedSurface(t.center, t.radius, Material::GrassSeed, 16, 0.15f);
                seedSurface(t.center, t.radius, Material::YeastSpore, 14, 0.35f);
                seedSurface(t.center, t.radius, Material::BlueFlowerSeed, 8, 0.45f);
                seedSurface(t.center, t.radius, Material::OrangeFlowerSeed, 8, 0.65f);
                seedSurface(t.center, t.radius, Material::PodSeed, 6, 0.80f);
                seedSurface(t.center, t.radius, Material::BalloonSpore, 6, 0.86f);
                seedSurface(t.center, t.radius, Material::Spore, 8, 0.9f);
            } else if ((gen() % 2U) == 0U) {
                // Toxic Chlorine-Detoxification Meadow (Green Flower + Mold + Burrowers)
                topUpAtmo(t.center, t.radius, t.temp, Material::Chlorine, Material::Nitrogen, Material::CO2, gasTopUp);
                seedSurface(t.center, t.radius, Material::GreenFlowerSeed, 14, 0.0f);
                seedSurface(t.center, t.radius, Material::MossSeed, 10, 0.3f);
            } else {
                // Rusty Iron-Oxide Meadow (Red Flower + Daisies + Carbonate/Core-Eater!)
                topUpAtmo(t.center, t.radius, t.temp, Material::Oxygen, Material::CO2, Material::Nitrogen, gasTopUp);
                if ((gen() % 100U) < 90U) sprinkleSurfaceMat(t.center, t.radius, t.temp, Material::Rust, 8);
                seedSurface(t.center, t.radius, Material::RedFlowerSeed, 14, 0.0f);
                seedSurface(t.center, t.radius, Material::MossSeed, 10, 0.25f);
                if (t.hasMaficRock) seedSurface(t.center, t.radius, Material::CarbSpore, 10, 0.65f);
            }
            seedSurface(t.center, t.radius, Material::BurrowerEgg, 6, 0.55f);
            seedSurface(t.center, t.radius, Material::MoldSpore, 10, 0.75f);
        }
    }
    sprinkleCosmicDustClouds(*this, gen);
    refreshChroniteFields();
}

void Simulation::seedEden(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed = rng_();
    std::cout << "Eden scenario seed: " << seed << '\n';
    rng_.seed(seed);
    std::mt19937 gen(seed ^ 0xede401U);
    nameRng_.seed(seed ^ 0x77b1a9U);
    setPhotosynthesisEnabled(SpeciesId::Tree, true);
    setPhotosynthesisEnabled(SpeciesId::Grass, true);

    const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
    const bool wide = std::min(w, h) >= 3200;
    const int count = wide ? 22 : (std::min(w, h) >= 1000 ? 11 : 4);

    // Build procedural recipes using makePlanetRecipe() so every planetoid has organic terrain:
    //   slot 0: Central "Eden" — lush temperate soil+ocean paradise with rich atmosphere & soap lakes
    //   slots 1..count-1: Diverse, mostly habitable BARREN frontier worlds (temperate, frozen ammonia,
    //                     volcanic sulfur, rusty iron-oxide, chlorine, soap-lake wildcards) awaiting panspermia!
    enum class FrontierKind : std::uint8_t { Eden, Temperate, FrozenAmmonia, VolcanicSulfur, RustyIron, Chlorine, Wildcard };
    std::vector<FrontierKind> kinds;
    kinds.reserve(static_cast<std::size_t>(count));
    kinds.push_back(FrontierKind::Eden);
    const FrontierKind pool[] = {
        FrontierKind::Temperate,
        FrontierKind::FrozenAmmonia,
        FrontierKind::VolcanicSulfur,
        FrontierKind::RustyIron,
        FrontierKind::Temperate,
        FrontierKind::FrozenAmmonia,
        FrontierKind::Chlorine,
        FrontierKind::Wildcard,
        FrontierKind::VolcanicSulfur,
        FrontierKind::Wildcard,
    };
    for (int i = 1; i < count; ++i) {
        kinds.push_back(pool[(i - 1) % int(std::size(pool))]);
    }
    if (kinds.size() > 2) {
        std::shuffle(kinds.begin() + 1, kinds.end(), gen);
    }

    std::vector<PlanetRecipe> recipes;
    recipes.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        const FrontierKind fk = kinds[i];
        const float targetMass = wide
            ? (fk == FrontierKind::Eden ? randRange(gen, 54000.f, 74000.f) : 22000.f)
            : 4500.f;
        PlanetRecipe rec = makePlanetRecipe(gen, false, targetMass, false);
        rec.isGasGiant = false;
        rec.moonCount = (fk == FrontierKind::Eden && wide) ? 1 : ((wide && i > 0 && (gen() % 100U) < 18U) ? 1 : 0);
        if (!wide) {
            rec.radius = std::min(rec.radius, fk == FrontierKind::Eden ? 28 : 20);
        } else if (fk == FrontierKind::Eden) {
            if (rec.core.style == CoreSpec::Style::HollowAnar) {
                rec.core.style = CoreSpec::Style::Metallic;
                rec.core.outer = Material::Iron;
                rec.core.inner = Material::Gold;
                rec.core.outerRadiusFrac = 0.18f;
                rec.core.innerRadiusFrac = 0.08f;
            }
            // Compute Eden's radius directly from the 54k-74k target mass using its actual
            // soil/rock/cave bulk density (instead of makePlanetRecipe's random tier roll!).
            rec.tier = MassTier::Giant40to100k;
            rec.targetMass = targetMass;
            const float rockD = std::clamp(properties(rec.baseRock).density, 1.8f, 3.4f);
            const float effDensity = 0.72f * rockD + 0.18f * properties(Material::Soil).density + 0.15f;
            const float desiredR = std::sqrt(targetMass / (std::numbers::pi_v<float> * effDensity));
            rec.radius = std::clamp(int(std::lround(desiredR)), 78, 102);
        } else {
            rec.radius = std::clamp(rec.radius, 24, 38);
        }

        if (fk == FrontierKind::Eden) {
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 18.f, 23.f);
            rec.relief.amps[0] = std::max(rec.relief.amps[0], randRange(gen, 0.080f, 0.115f));
            rec.relief.amps[1] = std::max(rec.relief.amps[1], randRange(gen, 0.052f, 0.082f));
            rec.relief.amps[2] = std::max(rec.relief.amps[2], randRange(gen, 0.032f, 0.052f));
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = std::max(rec.crust.thickness, 0.11f);
            rec.ocean.enabled = true;
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.rockRadiusFraction = 1.0f;
            rec.ocean.seaFraction = randRange(gen, 0.87f, 0.92f); // Scenic recessed oceans + broad varied continents
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {0.42f, 0.33f, 0.25f};
            rec.features.boulders = true;
            rec.features.caves = true;
            rec.features.quartzCrystals = (gen() % 100U) < 25U;
            rec.features.tufaTowers = (gen() % 100U) < 35U;
            rec.features.soapLakes = false;
            rec.features.ethanolPools = (gen() % 100U) < 90U; // ~90% starter Ethanol basin for Eden's Blue Flowers!
            rec.features.sulfurDeposits = false;
            rec.features.caloriteDeposits = false;
            rec.features.cryoliteDeposits = false;
            auto isThermalHazard = [](Material m) {
                return m == Material::Calorite || m == Material::Cryolite ||
                       m == Material::Bremsstrahlite || m == Material::Lava;
            };
            if (isThermalHazard(rec.core.outer)) rec.core.outer = Material::Iron;
            if (isThermalHazard(rec.core.inner)) rec.core.inner = Material::Gold;
            if (isThermalHazard(rec.core.nestedMaterial)) rec.core.nestedMaterial = Material::Iron;
            std::erase_if(rec.flecks, [&](const FleckRule& f) { return isThermalHazard(f.material); });
            // Ensure rich interior geology (quartz, ore, and clay seams) across the larger 50-75k body.
            if (rec.flecks.size() < 4) {
                rec.flecks.push_back({Material::Quartz, 12, 1, 3, 0.20f, 0.88f});
                rec.flecks.push_back({Material::Iron,    9, 1, 3, 0.18f, 0.72f});
                rec.flecks.push_back({Material::Clay,   11, 2, 3, 0.62f, 0.94f});
            }
        } else if (fk == FrontierKind::Temperate) {
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 12.f, 26.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = std::max(rec.crust.thickness, 0.09f);
            rec.ocean.enabled = (gen() % 100U) < 55U;
            rec.ocean.material = Material::Water;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {0.38f, 0.34f, 0.28f};
            rec.features.soapLakes = (gen() % 100U) < 35U;
        } else if (fk == FrontierKind::FrozenAmmonia) {
            rec.tempRegime = TempRegime::Iceball;
            rec.temperature = randRange(gen, -42.f, -14.f);
            rec.crust.enabled = true;
            rec.crust.land = (gen() % 2U == 0U) ? Material::Soil : Material::Ice;
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Ammonia, Material::CO2, Material::Hydrogen};
            rec.atmo.weights = {0.40f, 0.32f, 0.28f};
        } else if (fk == FrontierKind::VolcanicSulfur) {
            rec.tempRegime = TempRegime::Hot;
            rec.temperature = randRange(gen, 34.f, 54.f); // Warm volcanic, still habitable for Pitcher Pods & Yellow Flowers!
            rec.crust.enabled = true;
            rec.crust.land = Material::Basalt;
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::Hydrogen, Material::CO2};
            rec.atmo.weights = {0.40f, 0.30f, 0.30f};
            rec.features.sulfurDeposits = true;
        } else if (fk == FrontierKind::RustyIron) {
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 14.f, 30.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Basalt;
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {0.40f, 0.30f, 0.30f};
        } else if (fk == FrontierKind::Chlorine) {
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 14.f, 28.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Chlorine, Material::Nitrogen, Material::CO2};
            rec.atmo.weights = {0.50f, 0.25f, 0.25f};
        } else {
            // Wildcard habitable world
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 6.f, 32.f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Nitrogen, Material::Oxygen, Material::CO2};
            rec.atmo.weights = {0.42f, 0.32f, 0.26f};
            rec.features.soapLakes = (gen() % 100U) < 40U;
        }
        // Make Calorite 5x rarer and Cryolite 2x rarer on Eden frontier worlds too.
        if (rec.features.caloriteDeposits && (gen() % 5U) != 0U) rec.features.caloriteDeposits = false;
        if (rec.features.cryoliteDeposits && (gen() % 2U) != 0U) rec.features.cryoliteDeposits = false;
        if (rec.core.outer == Material::Calorite && (gen() % 5U) != 0U) rec.core.outer = Material::Iron;
        if (rec.core.outer == Material::Cryolite && (gen() % 2U) != 0U) rec.core.outer = Material::Iron;
        if (rec.core.nestedMaterial == Material::Calorite && (gen() % 5U) != 0U) rec.core.nestedMaterial = Material::Iron;
        if (rec.core.nestedMaterial == Material::Cryolite && (gen() % 2U) != 0U) rec.core.nestedMaterial = Material::Iron;
        recipes.push_back(std::move(rec));
    }

    // Place Eden dead-center and sprinkle barren frontier worlds well clear of Eden's outer radius.
    std::mt19937 positions(seed ^ 0x62f19aU);
    std::vector<Cell> sites;
    std::vector<Cell> candidate;
    for (int attempt = 0; attempt < 64 && int(sites.size()) < count; ++attempt) {
        candidate.clear();
        candidate.push_back({w / 2, h / 2});
        const int extra = std::min(1600, attempt * 100);
        for (int trial = 0; trial < 4000 && int(candidate.size()) < count; ++trial) {
            const std::size_t idx = candidate.size();
            const bool host = recipes[idx].moonCount > 0;
            const int margin = wide ? (host ? 640 : 380) : 40;
            const int dx = std::min(w / 2 - margin, (wide ? 4500 : (w / 2 - margin)) + extra);
            const int dy = std::min(h / 2 - margin, (wide ? 4500 : (h / 2 - margin)) + extra);
            if (dx <= 0 || dy <= 0) break;
            Cell c{w / 2 + std::uniform_int_distribution<int>(-dx, dx)(positions),
                   h / 2 + std::uniform_int_distribution<int>(-dy, dy)(positions)};
            bool clear = true;
            for (std::size_t j = 0; j < candidate.size(); ++j) {
                // Keep non-orbiting planetoids strictly outside each other's outer gravity radii
                // (4 * inner() = 3 * rail.range, ~750-1050 px, plus moon orbit clearance) so they
                // never drift together and collide into molten debris over long runs!
                const int gap = wide
                    ? ((j == 0) ? 2040 : (host || recipes[j].moonCount > 0 ? 1760 : 1480))
                    : std::clamp(std::min(w, h) / 3, 180, 560);
                if (std::hypot(float(c.x - candidate[j].x), float(c.y - candidate[j].y)) < float(gap)) {
                    clear = false;
                    break;
                }
            }
            if (clear) candidate.push_back(c);
        }
        if (candidate.size() > sites.size()) sites = candidate;
    }

    auto sprinkleSurfaceMat = [&](Cell center, int approxR, float temp, Material mat, int pockets) {
        for (int k = 0; k < pockets; ++k) {
            const float ang = (2.f * std::numbers::pi_v<float> * float(k)) / float(std::max(1, pockets)) + 0.21f;
            const float ux = std::cos(ang), uy = std::sin(ang);
            for (int r = approxR + 12; r >= std::max(4, approxR - 10); --r) {
                const int wx = center.x + int(std::lround(ux * float(r)));
                const int wy = center.y + int(std::lround(uy * float(r)));
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto hCell = planetoid_.grid.at(wx, wy);
                if (!hCell) continue;
                const auto* q = particles_.get(hCell);
                if (!q || isFreeGas(*q) || isLiquid(q->material)) continue;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int sx = wx + dx, sy = wy + dy;
                        if (!planetoid_.grid.inBounds(sx, sy)) continue;
                        const auto* sq = particles_.get(planetoid_.grid.at(sx, sy));
                        if (sq && !isFreeGas(*sq) && !isLiquid(sq->material)) {
                            eraseAt(sx, sy);
                            if (spawn(mat, sx, sy)) setTemperature(sx, sy, temp);
                        }
                    }
                }
                break;
            }
        }
    };

    struct MoonPlacement { Cell primary; Cell moon; };
    std::vector<MoonPlacement> moonPairs;
    for (std::size_t i = 0; i < sites.size(); ++i) {
        buildPlanetInto(*this, recipes[i], sites[i], gen);
        if (kinds[i] == FrontierKind::RustyIron) {
            sprinkleSurfaceMat(sites[i], recipes[i].radius, recipes[i].temperature, Material::Rust, 9);
        } else if (kinds[i] == FrontierKind::FrozenAmmonia) {
            sprinkleSurfaceMat(sites[i], recipes[i].radius, recipes[i].temperature, Material::SolidAmmonia, 8);
        } else if (kinds[i] == FrontierKind::VolcanicSulfur) {
            sprinkleSurfaceMat(sites[i], recipes[i].radius, recipes[i].temperature, Material::Sulfur, 8);
        }
    }

    updateSources();
    // Always name the central planetoid "Eden"
    if (!sites.empty()) {
        for (auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - sites[0].x), float(g.center.y - sites[0].y)) < 60.f) {
                g.name = "Eden";
                g.alternateName = "Eden";
                g.renamed = true;
                break;
            }
        }
    }
    // Place Eden's barren stepping-stone moon (and any optional moons on wide maps) in clean circular orbits!
    std::vector<Cell> placedMoons;
    for (std::size_t i = 0; i < sites.size(); ++i) {
        if (recipes[i].moonCount <= 0) continue;
        const Cell c = sites[i];
        float hostMass = recipes[i].targetMass, hostInner = float(recipes[i].radius) * 2.2f + 100.f;
        for (const auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - c.x), float(g.center.y - c.y)) < 60.f) {
                hostMass = g.mass(); hostInner = g.inner(); break;
            }
        }
        const float maxMoonMass = std::min(5500.f, hostMass * 0.25f);
        if (maxMoonMass < 1200.f) continue;
        PlanetRecipe moonRec = makePlanetRecipe(gen, true, maxMoonMass, false);
        moonRec.isGasGiant = false;
        moonRec.tempRegime = TempRegime::Standard;
        moonRec.temperature = randRange(gen, 12.f, 24.f);
        moonRec.crust.enabled = true;
        moonRec.crust.land = Material::Soil;
        moonRec.atmo.enabled = true;
        moonRec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
        moonRec.atmo.weights = {0.40f, 0.35f, 0.25f};
        const float orbitR = std::min(GravityGrid::outerRadius(hostInner) * 0.65f, std::max(hostInner + 150.f, float(recipes[i].radius) + 210.f));
        const float ang = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
        const Cell mc{
            std::clamp(c.x + int(std::lround(std::cos(ang) * orbitR)), 160, w - 160),
            std::clamp(c.y + int(std::lround(std::sin(ang) * orbitR)), 160, h - 160)
        };
        bool clear = true;
        for (const auto& og : planetoid_.field.grids) {
            if (std::hypot(float(og.center.x - c.x), float(og.center.y - c.y)) < 60.f) continue;
            // Ensure the moon's orbit never enters any non-host planetoid's outer gravity radius!
            const float minDist = og.outer() + 180.f;
            if (std::hypot(float(mc.x - og.center.x), float(mc.y - og.center.y)) < minDist) { clear = false; break; }
        }
        for (const Cell& pm : placedMoons)
            if (std::hypot(float(mc.x - pm.x), float(mc.y - pm.y)) < 680.f) { clear = false; break; }
        if (!clear) continue;
        buildPlanetInto(*this, moonRec, mc, gen);
        placedMoons.push_back(mc);
        moonPairs.push_back({c, mc});
    }
    if (!moonPairs.empty()) {
        updateSources();
        for (const auto& mp : moonPairs) {
            GravityGrid *host = nullptr, *sat = nullptr;
            for (auto& g : planetoid_.field.grids) {
                if (std::hypot(float(g.center.x - mp.primary.x), float(g.center.y - mp.primary.y)) < 60.f) host = &g;
                if (std::hypot(float(g.center.x - mp.moon.x), float(g.center.y - mp.moon.y)) < 60.f) sat = &g;
            }
            if (host && sat && host != sat && sat->mass() < host->mass()) orbit(*sat, *host);
        }
    }

    // Seed ONLY central Eden (sites[0]) with a rich, stable, self-sustaining biosphere
    // (always including Pitcher Pods to launch seeds + hitchhikers toward the barren frontier worlds!).
    if (!sites.empty()) {
        const Cell ec = sites[0];
        const int er = recipes[0].radius;
        const float et = recipes[0].temperature;
        // Top up Eden's lush O2/CO2/N2 atmosphere so photosynthesis + yeast + flowers stay rock-solid.
        const int gasTopUp = std::clamp(er * 6, 200, 480);
        for (int i = 0; i < gasTopUp; ++i) {
            const float ang = (2.f * std::numbers::pi_v<float> * float(i)) / float(gasTopUp);
            const int ring = er + 4 + (i % 6) * 3;
            const int gx = ec.x + int(std::lround(std::cos(ang) * float(ring)));
            const int gy = ec.y + int(std::lround(std::sin(ang) * float(ring)));
            if (!planetoid_.grid.inBounds(gx, gy) || planetoid_.grid.at(gx, gy)) continue;
            const Material gm = (i % 3 == 0) ? Material::Oxygen : ((i % 3 == 1) ? Material::CO2 : Material::Nitrogen);
            if (spawn(gm, gx, gy)) setTemperature(gx, gy, et);
        }
        auto seedEdenSurface = [&](Material mat, int countSeeds, float phase, bool intoWater = false) {
            for (int k = 0; k < countSeeds; ++k) {
                const float ang = phase + (2.f * std::numbers::pi_v<float> * float(k)) / float(std::max(1, countSeeds));
                const float ux = std::cos(ang), uy = std::sin(ang);
                for (int r = er + 18; r >= std::max(4, er - 14); --r) {
                    const int wx = ec.x + int(std::lround(ux * float(r)));
                    const int wy = ec.y + int(std::lround(uy * float(r)));
                    if (!planetoid_.grid.inBounds(wx, wy)) continue;
                    const auto hCell = planetoid_.grid.at(wx, wy);
                    if (!hCell) continue;
                    const auto* q = particles_.get(hCell);
                    if (!q || isFreeGas(*q)) continue;
                    if (intoWater && (q->material == Material::Water || q->material == Material::Brine)) {
                        eraseAt(wx, wy);
                        if (spawn(mat, wx, wy)) setTemperature(wx, wy, et);
                        break;
                    }
                    if (!intoWater && !isLiquid(q->material)) {
                        const int sx = ec.x + int(std::lround(ux * float(r + 1)));
                        const int sy = ec.y + int(std::lround(uy * float(r + 1)));
                        if (planetoid_.grid.inBounds(sx, sy)) {
                            displaceFreeGasAt(sx, sy, mat);
                            if (!planetoid_.grid.at(sx, sy) && spawn(mat, sx, sy)) setTemperature(sx, sy, et);
                        }
                        break;
                    }
                }
            }
        };
        // Always include Pitcher Pods + rich closed-loop temperate + rainbow biosphere!
        seedEdenSurface(Material::PodSeed,          12, 0.05f);
        seedEdenSurface(Material::BalloonSpore,      8, 0.09f);
        seedEdenSurface(Material::TreeSeed,         12, 0.14f);
        seedEdenSurface(Material::GrassSeed,        20, 0.24f);
        seedEdenSurface(Material::YeastSpore,       16, 0.33f);
        seedEdenSurface(Material::BlueFlowerSeed,   10, 0.42f);
        seedEdenSurface(Material::OrangeFlowerSeed, 10, 0.51f);
        seedEdenSurface(Material::BlackDaisySeed,    8, 0.60f);
        seedEdenSurface(Material::WhiteDaisySeed,    8, 0.69f);
        seedEdenSurface(Material::MossSeed,         10, 0.78f);
        seedEdenSurface(Material::MoldSpore,        10, 0.85f);
        seedEdenSurface(Material::Spore,             8, 0.92f);
        seedEdenSurface(Material::BurrowerEgg,       6, 0.97f);
        seedEdenSurface(Material::KelpSeed,         12, 0.10f, true);
    }
    // 0.38.2 Add planetary dust rings on frontier worlds that rolled one, plus comets & fused asteroids!
    for (std::size_t i = 0; i < sites.size(); ++i) {
        if (!recipes[i].features.dustRing) continue;
        for (const auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - sites[i].x), float(g.center.y - sites[i].y)) < 60.f) {
                spawnDustRing(*this, g, recipes[i].features.ringMaterial, recipes[i].temperature, gen);
                break;
            }
        }
    }
    if (wide) {
        sprinkleAsteroidsAndComets(gen, false);
    }
    sprinkleCosmicDustClouds(*this, gen);
    refreshChroniteFields();
}

namespace {
void buildGeocentricSunSystem(Simulation& world, std::uint32_t seed, bool withDaisies) {
    world.clearSpace();
    if (!seed) seed = 4242U;
    std::cout << (withDaisies ? "Daisyworld" : "Sun + Chronite") << " scenario seed: " << seed << '\n';
    std::mt19937 gen(seed ^ (withDaisies ? 0xd4157U : 0x504c1U));
    world.setRadiationEnabled(true);
    world.setChroniteDefaultScale(300.0f);

    const int w = world.planetoid().grid.width();
    const int h = world.planetoid().grid.height();
    const int cx = w / 2, cy = h / 2;
    const int rPlanet = std::min(56, std::max(26, std::min(w, h) / 14));
    const int rCore = std::max(10, int(std::lround(float(rPlanet) * 0.40f)));
    const int rMantle = std::max(rCore + 4, rPlanet - 7);

    // 1. Central heavy planet (Osmium core so sun orbits cleanly with minimal planetary wobble!)
    const float initT = withDaisies ? 16.0f : 20.0f;
    for (int dy = -rPlanet; dy <= rPlanet; ++dy) {
        for (int dx = -rPlanet; dx <= rPlanet; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 > rPlanet * rPlanet) continue;
            Material m = Material::Soil;
            if (d2 <= rCore * rCore) m = Material::Osmium;
            else if (d2 <= rMantle * rMantle) m = ((dx * dx + dy * dy) % 7 == 0) ? Material::Olivine : Material::Basalt;
            if (world.spawn(m, cx + dx, cy + dy)) world.setTemperature(cx + dx, cy + dy, initT);
        }
    }
    // In Sun + Chronite mode, carve a scenic water ocean on the top hemisphere.
    if (!withDaisies) {
        for (int dy = -rPlanet; dy <= -4; ++dy) {
            for (int dx = -rPlanet; dx <= rPlanet; ++dx) {
                const float r = std::hypot(float(dx), float(dy));
                if (r > float(rPlanet - 6) && r <= float(rPlanet)) {
                    const float ang = std::atan2(float(dy), float(dx));
                    if (ang > -2.5f && ang < -0.64f) {
                        world.eraseAt(cx + dx, cy + dy);
                        if (world.spawn(Material::Water, cx + dx, cy + dy))
                            world.setTemperature(cx + dx, cy + dy, initT);
                    }
                }
            }
        }
    }
    // Chronite core at planet center so radiative climate plays out briskly!
    world.eraseAt(cx, cy);
    world.spawn(Material::Chronite, cx, cy);

    // Temperate atmosphere around central planet
    const int gasTotal = std::clamp(rPlanet * 9, 240, 540);
    for (int i = 0; i < gasTotal; ++i) {
        const float ang = (2.f * std::numbers::pi_v<float> * float(i)) / float(gasTotal);
        const int ring = rPlanet + 4 + (i % 7) * 3;
        const int gx = cx + int(std::lround(std::cos(ang) * float(ring)));
        const int gy = cy + int(std::lround(std::sin(ang) * float(ring)));
        if (!world.planetoid().grid.inBounds(gx, gy) || world.planetoid().grid.at(gx, gy)) continue;
        const Material gm = (i % 3 == 0) ? Material::Oxygen : ((i % 3 == 1) ? Material::CO2 : Material::Nitrogen);
        if (world.spawn(gm, gx, gy)) world.setTemperature(gx, gy, initT);
    }

    // Resolve central planet's exact inner radius so the orbiting sun sits cleanly inside [inner, outer]
    world.step();
    float pInner = 220.0f;
    for (const auto& g : world.planetoid().field.grids) {
        if (std::hypot(float(g.center.x - cx), float(g.center.y - cy)) < 60.f) {
            pInner = g.inner();
            break;
        }
    }
    const float maxSafeR = float(std::min(w, h)) * 0.44f;
    const float rOrbit = std::min(maxSafeR, std::max(pInner + 95.0f, float(rPlanet) + 245.0f));
    const int sx = std::clamp(cx + int(std::lround(rOrbit)), 48, w - 48);
    const int sy = cy;

    // 2. Compact Orbiting Sun (Iron interior so mass ~1800 > formationMass=1000, still << planet mass ~30000,
    //    with 4 Calorite photosphere lamps tuned for Goldilocks ~15-35 C equilibrium + Chronite 300x!)
    const int rSun = 10;
    for (int dy = -rSun; dy <= rSun; ++dy) {
        for (int dx = -rSun; dx <= rSun; ++dx) {
            if (dx * dx + dy * dy > rSun * rSun) continue;
            if (world.spawn(Material::Iron, sx + dx, sy + dy))
                world.setTemperature(sx + dx, sy + dy, 600.0f);
        }
    }
    for (int k = 0; k < 4; ++k) {
        const float ang = (2.f * std::numbers::pi_v<float> * float(k)) / 4.f;
        const int lx = sx + int(std::lround(std::cos(ang) * float(rSun)));
        const int ly = sy + int(std::lround(std::sin(ang) * float(rSun)));
        world.eraseAt(lx, ly);
        if (world.spawn(Material::Calorite, lx, ly))
            world.setTemperature(lx, ly, 1600.0f);
    }
    world.eraseAt(sx, sy);
    world.spawn(Material::Chronite, sx, sy);

    // Put the lightweight sun in circular orbit around the central planet!
    world.step();
    GravityGrid *planetG = nullptr, *sunG = nullptr;
    for (auto& g : world.planetoid().field.grids) {
        if (std::hypot(float(g.center.x - cx), float(g.center.y - cy)) < 60.f) planetG = &g;
        else if (std::hypot(float(g.center.x - sx), float(g.center.y - sy)) < 60.f) sunG = &g;
    }
    if (planetG && sunG && sunG->mass() < planetG->mass()) {
        world.orbit(*sunG, *planetG);
    }

    // 3. In Daisyworld mode, distribute Black & White Daisy seeds randomly (with gentle spatial clumping
    //    so distinct Black/White patches naturally create visible hot & cold spots!).
    if (withDaisies) {
        const int nSeeds = 32;
        const float patchPhase = randRange(gen, 0.f, 6.283185f);
        for (int i = 0; i < nSeeds; ++i) {
            const float ang = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
            const int px = cx + int(std::lround(std::cos(ang) * float(rPlanet + 2)));
            const int py = cy + int(std::lround(std::sin(ang) * float(rPlanet + 2)));
            const float whiteProb = 0.5f + 0.32f * std::sin(ang * 2.f + patchPhase);
            const Material mat = (randUnit(gen) < whiteProb) ? Material::WhiteDaisySeed : Material::BlackDaisySeed;
            world.displaceFreeGasAt(px, py, mat);
            if (world.spawn(mat, px, py)) world.setTemperature(px, py, initT);
        }
    }
    (void)gen;
}
} // namespace

void Simulation::seedDaisyworld(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed = rng_();
    std::cout << "Daisyworld scenario seed: " << seed << '\n';
    setSeed(seed);
    std::mt19937 gen(seed ^ 0xd4157U);
    setRadiationEnabled(true);

    const int w = planetoid_.grid.width();
    const int h = planetoid_.grid.height();
    const int cx = w / 2, cy = h / 2;
    const bool wide = std::min(w, h) >= 2400;
    const int rPlanet = wide ? 50 : std::min(42, std::max(24, std::min(w, h) / 18));
    const int rCore = std::max(8, int(std::lround(float(rPlanet) * 0.28f)));
    const int rMantle = std::max(rCore + 4, rPlanet - 7);
    const float planetChron = 500.0f;
    const float initT = 20.0f;

    // 1. Central Daisyworld planet (Chronite 500x, NOT modulated by GCM -> steady radiative cooling!)
    //    Iron core (instead of Osmium) keeps pOuter comfortably inside the world so all 4 suns
    //    sit strictly outside both planetOuter and moonOuter with zero gravitational tugging.
    setChroniteDefaultScale(planetChron);
    setChroniteDefaultUseGcm(false);
    for (int dy = -rPlanet; dy <= rPlanet; ++dy) {
        for (int dx = -rPlanet; dx <= rPlanet; ++dx) {
            const int d2 = dx * dx + dy * dy;
            if (d2 > rPlanet * rPlanet) continue;
            Material m = Material::Soil;
            if (d2 <= rCore * rCore) m = Material::Iron;
            else if (d2 <= rMantle * rMantle) m = ((dx * dx + dy * dy) % 7 == 0) ? Material::Olivine : Material::Basalt;
            if (spawn(m, cx + dx, cy + dy)) setTemperature(cx + dx, cy + dy, initT);
        }
    }
    // Fun extra: a small polar Soap Lake on the south rim so whimsical bubbles occasionally drift toward the moons!
    if (rPlanet >= 36) {
        for (int dy = rPlanet - 7; dy <= rPlanet; ++dy) {
            for (int dx = -10; dx <= 10; ++dx) {
                const float dist = std::hypot(float(dx), float(dy));
                const float profile = std::cos((float(dx) / 11.f) * 1.570796f);
                if (dist >= float(rPlanet) - 5.5f * profile && dist <= float(rPlanet) + 0.4f) {
                    eraseAt(cx + dx, cy + dy);
                    if (spawn(Material::Soap, cx + dx, cy + dy)) setTemperature(cx + dx, cy + dy, initT);
                }
            }
        }
    }
    eraseAt(cx, cy);
    spawn(Material::Chronite, cx, cy);

    const int gasTotal = std::clamp(rPlanet * 9, 240, 520);
    for (int i = 0; i < gasTotal; ++i) {
        const float ang = (2.f * std::numbers::pi_v<float> * float(i)) / float(gasTotal);
        const int ring = rPlanet + 4 + (i % 7) * 3;
        const int gx = cx + int(std::lround(std::cos(ang) * float(ring)));
        const int gy = cy + int(std::lround(std::sin(ang) * float(ring)));
        if (!planetoid_.grid.inBounds(gx, gy) || planetoid_.grid.at(gx, gy)) continue;
        const Material gm = (i % 3 == 0) ? Material::Oxygen : ((i % 3 == 1) ? Material::CO2 : Material::Nitrogen);
        if (spawn(gm, gx, gy)) setTemperature(gx, gy, initT);
    }

    // Resolve exact central planet inner & outer gravity radii
    updateSources();
    float pInner = 240.0f, pOuter = 960.0f;
    for (const auto& g : planetoid_.field.grids) {
        if (std::hypot(float(g.center.x - cx), float(g.center.y - cy)) < 60.f) {
            pInner = g.inner();
            pOuter = g.outer();
            break;
        }
    }

    // 2. Two cute identical moons 180 degrees apart in the SAME circular orbit (slightly lighter
    //    so daisy biomass growth causes minimal recoil asymmetry):
    //    Moon 1 (+X) gets Black & White Daisies; Moon 2 (-X) is a sterile control twin!
    const float maxSafeR = float(std::min(w, h)) * 0.46f;
    const float rMoonOrbit = std::min(maxSafeR * 0.44f, std::max(pInner + 145.f, float(rPlanet) + 220.f));
    const int rMoon = wide ? 16 : std::min(15, std::max(12, rPlanet / 3));
    const Cell moonPos[2] = {
        {std::clamp(cx + int(std::lround(rMoonOrbit)), 48, w - 48), cy},
        {std::clamp(cx - int(std::lround(rMoonOrbit)), 48, w - 48), cy}
    };
    for (int mi = 0; mi < 2; ++mi) {
        const Cell mc = moonPos[mi];
        for (int dy = -rMoon; dy <= rMoon; ++dy) {
            for (int dx = -rMoon; dx <= rMoon; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > rMoon * rMoon) continue;
                Material m = Material::Soil;
                if (d2 <= (rMoon / 3) * (rMoon / 3)) m = Material::Iron;
                else if (d2 <= (rMoon - 4) * (rMoon - 4)) m = Material::Basalt;
                if (spawn(m, mc.x + dx, mc.y + dy)) setTemperature(mc.x + dx, mc.y + dy, initT);
            }
        }
        eraseAt(mc.x, mc.y);
        spawn(Material::Chronite, mc.x, mc.y);
        for (int i = 0; i < 120; ++i) {
            const float ang = (2.f * std::numbers::pi_v<float> * float(i)) / 120.f;
            const int ring = rMoon + 3 + (i % 4) * 3;
            const int gx = mc.x + int(std::lround(std::cos(ang) * float(ring)));
            const int gy = mc.y + int(std::lround(std::sin(ang) * float(ring)));
            if (!planetoid_.grid.inBounds(gx, gy) || planetoid_.grid.at(gx, gy)) continue;
            const Material gm = (i & 1) ? Material::Nitrogen : Material::Oxygen;
            if (spawn(gm, gx, gy)) setTemperature(gx, gy, initT);
        }
    }

    // 3. Four equally spaced distant stationary suns (E, W, N, S) placed strictly outside
    //    BOTH planetOuter AND moon + moonOuter + sunOuter so they remain naturally stationary with zero Grail!
    const float dSun = std::min(maxSafeR, std::max(pOuter + 420.f, rMoonOrbit + 880.f));
    // Calibrated so GCM=1.0x yields ~20 C bare equilibrium on the planet & sterile control moon!
    const float sunChronBase = std::clamp(planetChron * 0.11f * (dSun / 1450.f), 10.0f, 1500.0f);
    setChroniteDefaultScale(sunChronBase);
    setChroniteDefaultUseGcm(true);
    const int rSun = 10;
    const Cell sunDirs[4] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
    for (int si = 0; si < 4; ++si) {
        const int sx = std::clamp(cx + int(std::lround(float(sunDirs[si].x) * dSun)), 32, w - 32);
        const int sy = std::clamp(cy + int(std::lround(float(sunDirs[si].y) * dSun)), 32, h - 32);
        for (int dy = -rSun; dy <= rSun; ++dy) {
            for (int dx = -rSun; dx <= rSun; ++dx) {
                if (dx * dx + dy * dy > rSun * rSun) continue;
                if (spawn(Material::Iron, sx + dx, sy + dy)) setTemperature(sx + dx, sy + dy, 950.0f);
            }
        }
        for (int k = 0; k < 8; ++k) {
            const float ang = (2.f * std::numbers::pi_v<float> * float(k)) / 8.f;
            const int lx = sx + int(std::lround(std::cos(ang) * float(rSun)));
            const int ly = sy + int(std::lround(std::sin(ang) * float(rSun)));
            eraseAt(lx, ly);
            if (spawn(Material::Calorite, lx, ly)) setTemperature(lx, ly, 1600.0f);
        }
        eraseAt(sx, sy);
        spawn(Material::Chronite, sx, sy);
    }
    // Restore default dispenser Chronite settings cleanly
    setChroniteDefaultScale(250.0f);
    setChroniteDefaultUseGcm(false);

    // Put both opposite moons into circular orbit around the stationary central planet!
    // Because the two identical moons sit 180 degrees opposite, their recoils cancel identically;
    // scaling moon impulse by 1/sqrt(1-frac) gives exact v = sqrt(k*M/r) around the stationary primary.
    updateSources();
    GravityGrid* planetG = nullptr;
    for (auto& g : planetoid_.field.grids) {
        if (std::hypot(float(g.center.x - cx), float(g.center.y - cy)) < 60.f) { planetG = &g; break; }
    }
    if (planetG) {
        for (int mi = 0; mi < 2; ++mi) {
            for (auto& g : planetoid_.field.grids) {
                if (&g == planetG) continue;
                if (std::hypot(float(g.center.x - moonPos[mi].x), float(g.center.y - moonPos[mi].y)) < 50.f) {
                    if (g.mass() < planetG->mass() && orbit(g, *planetG)) {
                        const float frac = g.mass() / (planetG->mass() + g.mass());
                        const float scale = 1.f / std::sqrt(std::max(0.1f, 1.f - frac));
                        g.impulse.x *= scale;
                        g.impulse.y *= scale;
                    }
                    break;
                }
            }
        }
        planetG->impulse = {0.f, 0.f};
    }

    // 4. Seed randomized clumped Black & White Daisies on the central planet AND Living Moon 1!
    //    (Moon 2 stays completely sterile as a real-time control!)
    auto seedDaisies = [&](Cell center, int rad, int nSeeds) {
        const float patchPhase = randRange(gen, 0.f, 6.283185f);
        for (int i = 0; i < nSeeds; ++i) {
            const float ang = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
            const int px = center.x + int(std::lround(std::cos(ang) * float(rad + 2)));
            const int py = center.y + int(std::lround(std::sin(ang) * float(rad + 2)));
            const float whiteProb = 0.5f + 0.34f * std::sin(ang * 2.f + patchPhase);
            const Material mat = (randUnit(gen) < whiteProb) ? Material::WhiteDaisySeed : Material::BlackDaisySeed;
            displaceFreeGasAt(px, py, mat);
            if (spawn(mat, px, py)) setTemperature(px, py, initT);
        }
    };
    seedDaisies({cx, cy}, rPlanet, 36);
    seedDaisies(moonPos[0], rMoon, 16);
    refreshChroniteFields();
}

void Simulation::seedSunChronite(std::uint32_t seed) {
    buildGeocentricSunSystem(*this, seed, false);
}

void Simulation::spawnEcosystemPlanetoid(EcosystemArchetype kind, Cell center, std::uint32_t seed, bool wide, bool seedLife) {
    std::mt19937 gen(seed ^ (static_cast<std::uint32_t>(kind) * 0x9e3779b9U + 0x51a3f21U));
    setPhotosynthesisEnabled(SpeciesId::Tree, true);
    setPhotosynthesisEnabled(SpeciesId::Grass, true);

    PlanetRecipe rec = makePlanetRecipe(gen, false, wide ? randRange(gen, 18000.f, 34000.f) : 4500.f, false);
    rec.isGasGiant = false;
    rec.moonCount = 0;
    rec.radius = wide ? std::clamp(rec.radius, 34, 50) : std::clamp(rec.radius, 20, 26);
    rec.baseRock = (gen() % 3U == 0U) ? Material::Sandstone : ((gen() % 2U == 0U) ? Material::Basalt : Material::Granite);
    if (rec.core.style == CoreSpec::Style::HollowAnar) rec.core.style = CoreSpec::Style::Metallic;
    auto scrubCoreMat = [&](Material& m) {
        if (m == Material::Bremsstrahlite) m = Material::Iron;
        else if (m == Material::Calorite && (gen() % 5U) != 0U) m = Material::Iron;
        else if (m == Material::Cryolite && (gen() % 2U) != 0U) m = Material::Iron;
    };
    scrubCoreMat(rec.core.outer);
    scrubCoreMat(rec.core.inner);
    scrubCoreMat(rec.core.nestedMaterial);
    rec.ocean.rockRadiusFraction = 1.0f;
    rec.ocean.seaFraction = 0.0f;
    rec.flecks.clear();
    rec.postFeature = nullptr;
    rec.features.cryoliteDeposits = false;
    rec.features.caloriteDeposits = false;
    rec.features.soapLakes = false;
    rec.features.ethanolPools = false;
    rec.features.sulfurDeposits = false;

    // 1. Configure archetype-specific planetoid geology, oceans, atmosphere & temperature
    //    (each with healthy procedural variation per seed!)
    float coreTempOverride = -9999.f;
    Material surfaceDepositMat{};
    int surfaceDepositPockets = 0;

    switch (kind) {
        case EcosystemArchetype::TemperateForest:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 16.f, 24.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.14f, 0.22f);
            rec.ocean.enabled = true;
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.rockRadiusFraction = 1.0f;
            rec.ocean.seaFraction = randRange(gen, 0.86f, 0.92f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {randRange(gen, 0.34f, 0.44f), randRange(gen, 0.30f, 0.40f), 0.24f};
            break;

        case EcosystemArchetype::OceanicKelpReef:
            rec.terrain = TerrainType::Ocean;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 11.f, 21.f);
            rec.crust.enabled = true;
            rec.crust.land = (gen() % 2U == 0U) ? Material::Soil : Material::Sandstone;
            rec.crust.thickness = randRange(gen, 0.10f, 0.16f);
            rec.ocean.enabled = true;
            rec.ocean.deep = true;
            rec.ocean.material = (gen() % 3U == 0U) ? Material::Brine : Material::Water;
            rec.ocean.rockRadiusFraction = randRange(gen, 0.72f, 0.80f);
            rec.ocean.seaFraction = randRange(gen, 0.96f, 1.02f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {0.38f, 0.36f, 0.26f};
            break;

        case EcosystemArchetype::FermentationBog:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 18.f, 27.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.16f, 0.24f);
            rec.ocean.enabled = (gen() % 2U == 0U);
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.seaFraction = randRange(gen, 0.84f, 0.89f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::CO2, Material::Nitrogen, Material::Oxygen};
            rec.atmo.weights = {0.50f, 0.38f, 0.12f}; // Low O2 encourages anaerobic Yeast -> Ethanol -> BlueFlower!
            rec.features.ethanolPools = true;
            break;

        case EcosystemArchetype::RustCoreForge:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 2.f, 14.f); // Starts cool so Core-Eaters' geothermal warmth keeps it in RedFlower range!
            rec.core.style = CoreSpec::Style::Single;
            rec.core.outer = (gen() % 3U == 0U) ? Material::Gold : Material::Iron;
            rec.core.outerRadiusFrac = randRange(gen, 0.56f, 0.68f); // Large metal core for CoreEaters!
            rec.crust.enabled = true;
            rec.crust.land = (gen() % 2U == 0U) ? Material::Basalt : Material::Soil;
            rec.crust.thickness = randRange(gen, 0.10f, 0.16f);
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {0.42f, 0.30f, 0.28f};
            surfaceDepositMat = Material::Rust;
            surfaceDepositPockets = 14;
            break;

        case EcosystemArchetype::SulfurCaldera:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Hot;
            rec.temperature = randRange(gen, 36.f, 46.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Basalt;
            rec.crust.thickness = randRange(gen, 0.10f, 0.16f);
            rec.ocean.enabled = true;
            rec.ocean.deep = false;
            rec.ocean.material = Material::SulfuricAcid;
            rec.ocean.rockRadiusFraction = 1.0f;
            rec.ocean.seaFraction = randRange(gen, 0.93f, 0.96f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::Hydrogen, Material::CO2};
            rec.atmo.weights = {0.42f, 0.34f, 0.24f};
            rec.features.sulfurDeposits = true;
            surfaceDepositMat = Material::Sulfur;
            surfaceDepositPockets = 16;
            break;

        case EcosystemArchetype::CryoAmmoniaTundra:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Iceball;
            rec.temperature = randRange(gen, -64.f, -38.f);
            rec.crust.enabled = true;
            rec.crust.land = (gen() % 2U == 0U) ? Material::Ice : Material::Soil;
            rec.crust.thickness = randRange(gen, 0.12f, 0.20f);
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Ammonia, Material::Nitrogen, Material::Hydrogen};
            rec.atmo.weights = {0.44f, 0.32f, 0.24f};
            surfaceDepositMat = Material::SolidAmmonia;
            surfaceDepositPockets = 12;
            break;

        case EcosystemArchetype::MethanogenGreenhouse:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, -8.f, 16.f);
            rec.crust.enabled = true;
            rec.crust.land = (gen() % 2U == 0U) ? Material::Soil : Material::Basalt;
            rec.crust.thickness = randRange(gen, 0.12f, 0.18f);
            rec.ocean.enabled = true;
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.rockRadiusFraction = 1.0f;
            rec.ocean.seaFraction = randRange(gen, 0.84f, 0.89f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::CO2, Material::Hydrogen, Material::Methane};
            rec.atmo.weights = {0.46f, 0.42f, 0.12f};
            break;

        case EcosystemArchetype::ChlorineEmeraldGarden:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 12.f, 28.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.14f, 0.22f);
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Chlorine, Material::Nitrogen, Material::CO2};
            rec.atmo.weights = {0.52f, 0.26f, 0.22f};
            break;

        case EcosystemArchetype::GeothermalDeepVine:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Iceball;
            rec.temperature = randRange(gen, -36.f, -14.f); // Cold exterior
            coreTempOverride = randRange(gen, 150.f, 230.f); // Hot geothermal interior for DeepVine!
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.12f, 0.18f);
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Nitrogen, Material::CO2, Material::Oxygen};
            rec.atmo.weights = {0.40f, 0.32f, 0.28f};
            break;

        case EcosystemArchetype::DaisyClimateWorld:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 14.f, 26.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.14f, 0.22f);
            rec.ocean.enabled = false;
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::Nitrogen, Material::CO2};
            rec.atmo.weights = {0.40f, 0.35f, 0.25f};
            break;

        case EcosystemArchetype::SoapyMoldMarsh:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 14.f, 24.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.16f, 0.24f);
            rec.ocean.enabled = true;
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.seaFraction = randRange(gen, 0.85f, 0.91f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {0.38f, 0.36f, 0.26f};
            rec.features.soapLakes = true;
            break;

        case EcosystemArchetype::FungalWoodland:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 14.f, 24.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.16f, 0.24f);
            rec.ocean.enabled = (gen() % 2U == 0U);
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.seaFraction = randRange(gen, 0.84f, 0.88f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::CO2, Material::Oxygen, Material::Nitrogen};
            rec.atmo.weights = {0.40f, 0.36f, 0.24f};
            surfaceDepositMat = Material::Rot;
            surfaceDepositPockets = 8;
            break;

        case EcosystemArchetype::BurrowerKarst:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 12.f, 26.f);
            rec.crust.enabled = true;
            rec.crust.land = (gen() % 2U == 0U) ? Material::Sandstone : Material::Soil;
            rec.crust.thickness = randRange(gen, 0.14f, 0.22f);
            rec.ocean.enabled = (gen() % 2U == 0U);
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.seaFraction = randRange(gen, 0.83f, 0.88f);
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
            rec.atmo.weights = {0.40f, 0.35f, 0.25f};
            break;

        case EcosystemArchetype::CarbonateAlkalineSea:
        default:
            rec.terrain = TerrainType::TerrestrialDry;
            rec.tempRegime = TempRegime::Standard;
            rec.temperature = randRange(gen, 14.f, 26.f);
            rec.crust.enabled = true;
            rec.crust.land = Material::Soil;
            rec.crust.thickness = randRange(gen, 0.12f, 0.18f);
            rec.ocean.enabled = true;
            rec.ocean.deep = false;
            rec.ocean.material = Material::Water;
            rec.ocean.rockRadiusFraction = 1.0f;
            rec.ocean.seaFraction = randRange(gen, 0.90f, 0.95f); // Archipelagos + seas for Kelp + land plants!
            rec.atmo.enabled = true;
            rec.atmo.primaries = {Material::CO2, Material::Oxygen, Material::Nitrogen};
            rec.atmo.weights = {0.48f, 0.28f, 0.24f};
            break;
    }

    buildPlanetInto(*this, rec, center, gen);

    // Optional hot geothermal core heating (for GeothermalDeepVine)
    if (coreTempOverride > -9000.f) {
        const int coreR = std::max(6, int(std::lround(float(rec.radius) * 0.45f)));
        for (int dy = -coreR; dy <= coreR; ++dy) {
            for (int dx = -coreR; dx <= coreR; ++dx) {
                if (dx * dx + dy * dy > coreR * coreR) continue;
                const int wx = center.x + dx, wy = center.y + dy;
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                if (planetoid_.grid.at(wx, wy)) setTemperature(wx, wy, coreTempOverride);
            }
        }
    }

    // Optional surface mineral/organic deposit pockets
    if (surfaceDepositMat != Material{} && surfaceDepositPockets > 0) {
        for (int k = 0; k < surfaceDepositPockets; ++k) {
            const float ang = (2.f * std::numbers::pi_v<float> * float(k)) / float(surfaceDepositPockets) + randRange(gen, -0.18f, 0.18f);
            const float ux = std::cos(ang), uy = std::sin(ang);
            for (int r = rec.radius + 12; r >= std::max(4, rec.radius - 10); --r) {
                const int wx = center.x + int(std::lround(ux * float(r)));
                const int wy = center.y + int(std::lround(uy * float(r)));
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(wx, wy));
                if (!q || isFreeGas(*q) || isLiquid(q->material)) continue;
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dx = -1; dx <= 1; ++dx) {
                        const int sx = wx + dx, sy = wy + dy;
                        if (!planetoid_.grid.inBounds(sx, sy)) continue;
                        const auto* sq = particles_.get(planetoid_.grid.at(sx, sy));
                        if (sq && !isFreeGas(*sq) && !isLiquid(sq->material)) {
                            eraseAt(sx, sy);
                            if (spawn(surfaceDepositMat, sx, sy)) setTemperature(sx, sy, rec.temperature);
                        }
                    }
                }
                break;
            }
        }
    }

    if (!seedLife) return;

    // 2. Seed archetype-matched species around the surface / seafloor / interior (NO Balloons or PitcherPods!)
    auto seedSurface = [&](Material seedMat, int count, float phaseOffset, bool underwaterOnly = false, bool subsurface = false) {
        for (int k = 0; k < count; ++k) {
            const float ang = (2.f * std::numbers::pi_v<float> * (float(k) + phaseOffset)) / float(std::max(1, count)) + randRange(gen, -0.12f, 0.12f);
            const float ux = std::cos(ang), uy = std::sin(ang);
            for (int r = rec.radius + 16; r >= 4; --r) {
                const int wx = center.x + int(std::lround(ux * float(r)));
                const int wy = center.y + int(std::lround(uy * float(r)));
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(wx, wy));
                if (!q || isFreeGas(*q)) continue;
                if (underwaterOnly) {
                    if (isLiquid(q->material)) continue; // keep stepping inward to seafloor beneath liquid!
                    const int ox = center.x + int(std::lround(ux * float(r + 1)));
                    const int oy = center.y + int(std::lround(uy * float(r + 1)));
                    if (!planetoid_.grid.inBounds(ox, oy)) break;
                    const auto* above = particles_.get(planetoid_.grid.at(ox, oy));
                    if (!above || !isLiquid(above->material)) break;
                    eraseAt(ox, oy);
                    if (spawn(seedMat, ox, oy)) setTemperature(ox, oy, rec.temperature);
                    break;
                }
                if (isLiquid(q->material)) break; // skip liquid for land seeds
                const int ox = subsurface
                    ? (center.x + int(std::lround(ux * float(std::max(4, r - 3)))))
                    : (center.x + int(std::lround(ux * float(r + 1))));
                const int oy = subsurface
                    ? (center.y + int(std::lround(uy * float(std::max(4, r - 3)))))
                    : (center.y + int(std::lround(uy * float(r + 1))));
                if (!planetoid_.grid.inBounds(ox, oy)) break;
                if (subsurface) {
                    eraseAt(ox, oy);
                } else {
                    displaceFreeGasAt(ox, oy, seedMat);
                    if (planetoid_.grid.at(ox, oy)) break;
                }
                if (spawn(seedMat, ox, oy)) setTemperature(ox, oy, rec.temperature);
                break;
            }
        }
    };

    switch (kind) {
        case EcosystemArchetype::TemperateForest:
            seedSurface(Material::TreeSeed,         10, 0.05f);
            seedSurface(Material::GrassSeed,        14, 0.22f);
            seedSurface(Material::Spore,             8, 0.44f);
            seedSurface(Material::OrangeFlowerSeed,  8, 0.63f);
            seedSurface(Material::YeastSpore,       10, 0.81f);
            break;
        case EcosystemArchetype::OceanicKelpReef:
            seedSurface(Material::KelpSeed,         14, 0.08f, true);
            seedSurface(Material::SerpSpore,        10, 0.33f, true);
            seedSurface(Material::CarbSpore,        10, 0.58f, true);
            seedSurface(Material::MossSeed,         10, 0.79f, false);
            break;
        case EcosystemArchetype::FermentationBog:
            seedSurface(Material::YeastSpore,       16, 0.07f);
            seedSurface(Material::BlueFlowerSeed,   14, 0.36f);
            seedSurface(Material::MoldSpore,         8, 0.71f);
            break;
        case EcosystemArchetype::RustCoreForge:
            seedSurface(Material::CoreSpore,         4, 0.11f, false, true);
            seedSurface(Material::RedFlowerSeed,    14, 0.37f);
            seedSurface(Material::BurrowerEgg,       5, 0.68f);
            break;
        case EcosystemArchetype::SulfurCaldera:
            seedSurface(Material::ThermoSpore,      12, 0.13f);
            seedSurface(Material::YellowFlowerSeed, 12, 0.55f);
            break;
        case EcosystemArchetype::CryoAmmoniaTundra:
            seedSurface(Material::CryoSpore,        12, 0.09f);
            seedSurface(Material::PurpleFlowerSeed, 12, 0.41f);
            seedSurface(Material::MethanSpore,      10, 0.73f);
            break;
        case EcosystemArchetype::MethanogenGreenhouse:
            seedSurface(Material::MethanSpore,      14, 0.08f);
            seedSurface(Material::SerpSpore,        10, 0.31f);
            seedSurface(Material::OrangeFlowerSeed, 12, 0.45f);
            seedSurface(Material::GrassSeed,        12, 0.58f);
            seedSurface(Material::YeastSpore,       10, 0.76f);
            seedSurface(Material::MossSeed,          8, 0.91f);
            break;
        case EcosystemArchetype::ChlorineEmeraldGarden:
            seedSurface(Material::GreenFlowerSeed,  14, 0.14f);
            seedSurface(Material::MoldSpore,        10, 0.49f);
            seedSurface(Material::BurrowerEgg,       8, 0.81f);
            break;
        case EcosystemArchetype::GeothermalDeepVine:
            seedSurface(Material::VineSeed,         12, 0.10f);
            seedSurface(Material::CryoSpore,        10, 0.45f);
            seedSurface(Material::MossSeed,          8, 0.77f);
            break;
        case EcosystemArchetype::DaisyClimateWorld:
            seedSurface(Material::BlackDaisySeed,   14, 0.08f);
            seedSurface(Material::WhiteDaisySeed,   14, 0.42f);
            seedSurface(Material::BurrowerEgg,       6, 0.76f);
            break;
        case EcosystemArchetype::SoapyMoldMarsh:
            seedSurface(Material::MoldSpore,        12, 0.06f);
            seedSurface(Material::MossSeed,         12, 0.31f);
            seedSurface(Material::Spore,             8, 0.56f);
            seedSurface(Material::GrassSeed,        12, 0.81f);
            break;
        case EcosystemArchetype::FungalWoodland:
            seedSurface(Material::TreeSeed,         10, 0.09f);
            seedSurface(Material::Spore,            12, 0.34f);
            seedSurface(Material::OrangeFlowerSeed, 12, 0.61f);
            seedSurface(Material::MoldSpore,         8, 0.85f);
            break;
        case EcosystemArchetype::BurrowerKarst:
            seedSurface(Material::BurrowerEgg,      10, 0.11f);
            seedSurface(Material::GrassSeed,        12, 0.38f);
            seedSurface(Material::MossSeed,         10, 0.65f);
            seedSurface(Material::CoreSpore,         6, 0.88f, false, true);
            break;
        case EcosystemArchetype::CarbonateAlkalineSea:
        default:
            seedSurface(Material::CarbSpore,        12, 0.07f, true);
            seedSurface(Material::KelpSeed,         12, 0.32f, true);
            seedSurface(Material::GrassSeed,        10, 0.59f, false);
            seedSurface(Material::YeastSpore,       10, 0.84f, false);
            break;
    }
}

void Simulation::seedEcosystems(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed = 293U;
    std::cout << "Ecosystems scenario seed: " << seed << '\n';
    rng_.seed(seed);
    std::mt19937 gen(seed ^ 0xec0515U);
    nameRng_.seed(seed ^ 0x4b91d3U);
    setPhotosynthesisEnabled(SpeciesId::Tree, true);
    setPhotosynthesisEnabled(SpeciesId::Grass, true);

    const int w = planetoid_.grid.width(), h = planetoid_.grid.height();
    const bool wide = std::min(w, h) >= 3200;
    const int count = wide ? 22 : (std::min(w, h) >= 1000 ? 11 : 4);
    const int livingCount = wide ? (10 + int(gen() % 3U)) : std::max(2, count / 2);

    // Shuffle all 14 verified EcosystemArchetypes so each run picks a rich, varied subset!
    constexpr int NumArch = static_cast<int>(EcosystemArchetype::Count);
    std::vector<EcosystemArchetype> pool;
    pool.reserve(NumArch);
    for (int i = 0; i < NumArch; ++i) pool.push_back(static_cast<EcosystemArchetype>(i));
    std::shuffle(pool.begin(), pool.end(), gen);

    auto isSunCandidate = [](EcosystemArchetype a) {
        return a == EcosystemArchetype::TemperateForest ||
               a == EcosystemArchetype::FungalWoodland ||
               a == EcosystemArchetype::MethanogenGreenhouse ||
               a == EcosystemArchetype::SoapyMoldMarsh ||
               a == EcosystemArchetype::BurrowerKarst ||
               a == EcosystemArchetype::CarbonateAlkalineSea ||
               a == EcosystemArchetype::DaisyClimateWorld;
    };

    struct Slot {
        EcosystemArchetype arch;
        bool hasLife = false;
        bool hasMoon = false;
        bool hasSun = false;
    };
    std::vector<Slot> slots;
    slots.reserve(static_cast<std::size_t>(count));
    for (int i = 0; i < count; ++i) {
        Slot sl{};
        sl.arch = pool[static_cast<std::size_t>(i % NumArch)];
        sl.hasLife = (i < livingCount);
        sl.hasSun = (wide && isSunCandidate(sl.arch) && (gen() % 100U) < 80U);
        // Avoid placing a normal moon on a sun-hosting planet so 3-body perturbations don't destabilize the sun.
        sl.hasMoon = (!sl.hasSun && wide && (gen() % 100U) < 15U);
        slots.push_back(sl);
    }
    std::shuffle(slots.begin(), slots.end(), gen);

    // Place all planetoids strictly outside each other's outer gravity radii (same spacing as Eden!)
    std::mt19937 positions(seed ^ 0x91e4a7U);
    std::vector<Cell> sites;
    std::vector<Cell> candidate;
    for (int attempt = 0; attempt < 64 && int(sites.size()) < count; ++attempt) {
        candidate.clear();
        const int extra = std::min(1200, attempt * 100);
        for (int trial = 0; trial < 4500 && int(candidate.size()) < count; ++trial) {
            const std::size_t idx = candidate.size();
            const bool host = slots[idx].hasMoon || slots[idx].hasSun;
            const int margin = wide ? (host ? 640 : 380) : 40;
            const int dx = std::min(w / 2 - margin, (wide ? 4500 : (w / 2 - margin)) + extra);
            const int dy = std::min(h / 2 - margin, (wide ? 4500 : (h / 2 - margin)) + extra);
            if (dx <= 0 || dy <= 0) break;
            Cell c{w / 2 + std::uniform_int_distribution<int>(-dx, dx)(positions),
                   h / 2 + std::uniform_int_distribution<int>(-dy, dy)(positions)};
            bool clear = true;
            for (std::size_t j = 0; j < candidate.size(); ++j) {
                const int gap = wide
                    ? ((host || slots[j].hasMoon || slots[j].hasSun) ? 1760 : 1480)
                    : std::clamp(std::min(w, h) / 3, 180, 560);
                if (std::hypot(float(c.x - candidate[j].x), float(c.y - candidate[j].y)) < float(gap)) {
                    clear = false;
                    break;
                }
            }
            if (clear) candidate.push_back(c);
        }
        if (candidate.size() > sites.size()) sites = candidate;
    }

    // Build each ecosystem planetoid (living or barren habitable)
    for (std::size_t i = 0; i < sites.size(); ++i) {
        const std::uint32_t subSeed = seed ^ (static_cast<std::uint32_t>(i + 1) * 0x2c1b3c6dU);
        spawnEcosystemPlanetoid(slots[i].arch, sites[i], subSeed, wide, slots[i].hasLife);
    }

    // Pick 2 distinct living (land-accessible) worlds at random: 1 gets Pitcher Pods, 1 gets Balloons!
    auto sprinkleCarrier = [&](Cell center, Material mat, int nSeeds) {
        const int maxR = wide ? 64 : 34;
        for (int k = 0; k < nSeeds; ++k) {
            const float ang = (2.f * std::numbers::pi_v<float> * (float(k) + 0.17f)) / float(std::max(1, nSeeds));
            const float ux = std::cos(ang), uy = std::sin(ang);
            for (int r = maxR; r >= 6; --r) {
                const int wx = center.x + int(std::lround(ux * float(r)));
                const int wy = center.y + int(std::lround(uy * float(r)));
                if (!planetoid_.grid.inBounds(wx, wy)) continue;
                const auto* q = particles_.get(planetoid_.grid.at(wx, wy));
                if (!q || isFreeGas(*q)) continue;
                if (isLiquid(q->material)) break;
                const int ox = center.x + int(std::lround(ux * float(r + 1)));
                const int oy = center.y + int(std::lround(uy * float(r + 1)));
                if (!planetoid_.grid.inBounds(ox, oy)) break;
                displaceFreeGasAt(ox, oy, mat);
                if (!planetoid_.grid.at(ox, oy) && spawn(mat, ox, oy)) {
                    setTemperature(ox, oy, q->temperature);
                }
                break;
            }
        }
    };

    std::vector<std::size_t> carrierCandidates;
    for (std::size_t i = 0; i < sites.size(); ++i) {
        if (!slots[i].hasLife) continue;
        // Prefer worlds with accessible land and moderate temps so Pitcher Pods & Balloons thrive!
        if (slots[i].arch == EcosystemArchetype::OceanicKelpReef ||
            slots[i].arch == EcosystemArchetype::CryoAmmoniaTundra) continue;
        carrierCandidates.push_back(i);
    }
    if (carrierCandidates.size() < 2) {
        carrierCandidates.clear();
        for (std::size_t i = 0; i < sites.size(); ++i) carrierCandidates.push_back(i);
    }
    std::shuffle(carrierCandidates.begin(), carrierCandidates.end(), gen);
    if (!carrierCandidates.empty()) {
        sprinkleCarrier(sites[carrierCandidates[0]], Material::PodSeed, 8);
    }
    if (carrierCandidates.size() >= 2) {
        sprinkleCarrier(sites[carrierCandidates[1]], Material::BalloonSpore, 8);
    }

    updateSources();

    // Place optional barren stepping-stone moons strictly outside all non-host outer gravity radii!
    struct MoonPlacement { Cell primary; Cell moon; };
    std::vector<MoonPlacement> moonPairs;
    std::vector<Cell> placedMoons;
    for (std::size_t i = 0; i < sites.size(); ++i) {
        if (!slots[i].hasMoon) continue;
        const Cell c = sites[i];
        float hostMass = 18000.f, hostInner = 190.f;
        for (const auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - c.x), float(g.center.y - c.y)) < 60.f) {
                hostMass = g.mass(); hostInner = g.inner(); break;
            }
        }
        const float maxMoonMass = std::min(5000.f, hostMass * 0.24f);
        if (maxMoonMass < 1200.f) continue;
        PlanetRecipe moonRec = makePlanetRecipe(gen, true, maxMoonMass, false);
        moonRec.isGasGiant = false;
        moonRec.tempRegime = TempRegime::Standard;
        moonRec.temperature = randRange(gen, 12.f, 24.f);
        moonRec.crust.enabled = true;
        moonRec.crust.land = Material::Soil;
        moonRec.ocean.rockRadiusFraction = 1.0f;
        moonRec.ocean.enabled = false;
        moonRec.atmo.enabled = true;
        moonRec.atmo.primaries = {Material::Oxygen, Material::CO2, Material::Nitrogen};
        moonRec.atmo.weights = {0.40f, 0.35f, 0.25f};
        const float orbitR = std::min(GravityGrid::outerRadius(hostInner) * 0.65f, std::max(hostInner + 150.f, 250.f));
        const float ang = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
        const Cell mc{
            std::clamp(c.x + int(std::lround(std::cos(ang) * orbitR)), 160, w - 160),
            std::clamp(c.y + int(std::lround(std::sin(ang) * orbitR)), 160, h - 160)
        };
        bool clear = true;
        for (const auto& og : planetoid_.field.grids) {
            if (std::hypot(float(og.center.x - c.x), float(og.center.y - c.y)) < 60.f) continue;
            if (std::hypot(float(mc.x - og.center.x), float(mc.y - og.center.y)) < og.outer() + 180.f) { clear = false; break; }
        }
        for (const Cell& pm : placedMoons)
            if (std::hypot(float(mc.x - pm.x), float(mc.y - pm.y)) < 680.f) { clear = false; break; }
        if (!clear) continue;
        buildPlanetInto(*this, moonRec, mc, gen);
        placedMoons.push_back(mc);
        moonPairs.push_back({c, mc});
    }

    // 0.38.0 Spawn orbiting Starstuff micro-stars around ~80% of tree/grass-based worlds!
    for (std::size_t i = 0; i < sites.size(); ++i) {
        if (!slots[i].hasSun) continue;
        const Cell c = sites[i];
        float hostMass = 18000.f, hostInner = 190.f;
        for (const auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - c.x), float(g.center.y - c.y)) < 60.f) {
                hostMass = g.mass(); hostInner = g.inner(); break;
            }
        }
        // Cap sun mass below 28% of host mass so it cleanly orbits the planetoid;
        // median ~66 px (~2500 C warm mini-sun) with a tail biased toward hotter golden/yellow suns (up to ~115 px / 3570 C).
        const float maxSunPxF = std::min(115.f, (hostMass * 0.28f) / properties(Material::Starstuff).density);
        if (maxSunPxF < 32.f) continue;
        const float minSunPxF = std::min(50.f, maxSunPxF);
        const float u = randRange(gen, 0.f, 1.f);
        const float biased = u * u; // median u=0.5 -> ~66 px (~2500 C), tail up to ~115 px (~3570 C)
        const int targetPx = std::clamp(int(std::lround(minSunPxF + biased * (maxSunPxF - minSunPxF))), 32, int(maxSunPxF));
        const float sunR = std::sqrt(float(targetPx) / std::numbers::pi_v<float>);
        const float sizeFrac = std::clamp(float(targetPx - 48) / 67.f, 0.f, 1.f);
        // Place suns in the stable mid-gravity-well band (~340..460 px, strictly <= 0.62 * outerRadius)
        // so circular orbits never decay into the planet (which would absorb the planet and go supernova!).
        const float desiredOrbit = std::max(hostInner + 150.f, 340.f) + sizeFrac * 110.f;
        const float orbitR = std::min(GravityGrid::outerRadius(hostInner) * 0.62f, desiredOrbit);
        Cell sc{};
        bool clear = false;
        const float baseAng = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
        for (int tries = 0; tries < 16; ++tries) {
            const float ang = baseAng + (2.f * std::numbers::pi_v<float> * float(tries)) / 16.f;
            const Cell cand{
                std::clamp(c.x + int(std::lround(std::cos(ang) * orbitR)), 160, w - 160),
                std::clamp(c.y + int(std::lround(std::sin(ang) * orbitR)), 160, h - 160)
            };
            bool ok = true;
            for (const auto& og : planetoid_.field.grids) {
                if (std::hypot(float(og.center.x - c.x), float(og.center.y - c.y)) < 60.f) continue;
                if (std::hypot(float(cand.x - og.center.x), float(cand.y - og.center.y)) < og.outer() + 180.f) { ok = false; break; }
            }
            if (ok) {
                for (const Cell& pm : placedMoons)
                    if (std::hypot(float(cand.x - pm.x), float(cand.y - pm.y)) < 480.f) { ok = false; break; }
            }
            if (ok) { sc = cand; clear = true; break; }
        }
        if (!clear) continue;

        const float initTemp = starstuffTargetTemp(targetPx);
        const int rInt = int(std::ceil(sunR)) + 1;
        int spawnedPx = 0;
        for (int dy = -rInt; dy <= rInt; ++dy) {
            for (int dx = -rInt; dx <= rInt; ++dx) {
                if (float(dx * dx + dy * dy) > sunR * sunR + 0.35f) continue;
                const int wx = sc.x + dx, wy = sc.y + dy;
                if (!planetoid_.grid.inBounds(wx, wy) || planetoid_.grid.at(wx, wy)) continue;
                if (spawn(Material::Starstuff, wx, wy)) {
                    setTemperature(wx, wy, initTemp);
                    if (auto* sp = particles_.get(planetoid_.grid.at(wx, wy))) {
                        sp->aux0 = int(std::lround(initTemp));
                    }
                    ++spawnedPx;
                }
            }
        }
        if (spawnedPx >= 30) {
            placedMoons.push_back(sc);
            moonPairs.push_back({c, sc});
            // 0.39.0 Seed ~35% of orbiting micro-stars with 2-3 Flare Coral fragments on their rim!
            if ((gen() % 100U) < 35U) {
                const int nCoral = 2 + int(gen() % 2U);
                const float baseA = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
                for (int ci = 0; ci < nCoral; ++ci) {
                    const float a = baseA + (2.f * std::numbers::pi_v<float> * float(ci)) / float(nCoral);
                    const int fx = sc.x + int(std::lround(std::cos(a) * (sunR + 1.2f)));
                    const int fy = sc.y + int(std::lround(std::sin(a) * (sunR + 1.2f)));
                    if (planetoid_.grid.inBounds(fx, fy) && !planetoid_.grid.at(fx, fy) &&
                        spawn(Material::CoralFragment, fx, fy)) {
                        setTemperature(fx, fy, initTemp);
                    }
                }
            }
            // 0.39.2 Seed ~35% of orbiting micro-stars with 1 adult Solar Moth hovering in the corona!
            if ((gen() % 100U) < 35U) {
                const float ma = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
                const int mx = sc.x + int(std::lround(std::cos(ma) * (sunR + 22.f)));
                const int my = sc.y + int(std::lround(std::sin(ma) * (sunR + 22.f)));
                if (planetoid_.grid.inBounds(mx, my)) spawnAnimal(SpeciesId::SolarMoth, mx, my, true);
            }
            // 0.39.4 Seed ~25% of orbiting micro-stars with 2-3 golden Scarabs scuttling on the rim!
            if ((gen() % 100U) < 25U) {
                const int nScarab = 2 + int(gen() % 2U);
                const float baseA = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
                for (int si = 0; si < nScarab; ++si) {
                    const float sa = baseA + (2.f * std::numbers::pi_v<float> * float(si)) / float(nScarab);
                    const int sx = sc.x + int(std::lround(std::cos(sa) * (sunR + 2.2f)));
                    const int sy = sc.y + int(std::lround(std::sin(sa) * (sunR + 2.2f)));
                    if (planetoid_.grid.inBounds(sx, sy)) spawnAnimal(SpeciesId::Scarab, sx, sy, true);
                }
            }
            // 0.39.6 Seed ~20% of orbiting micro-stars with a starter cluster of 3-4 Astrophage!
            if ((gen() % 100U) < 20U) {
                const int nAstro = 3 + int(gen() % 2U);
                const float baseA = randRange(gen, 0.f, 2.f * std::numbers::pi_v<float>);
                for (int ai = 0; ai < nAstro; ++ai) {
                    const float aa = baseA + (2.f * std::numbers::pi_v<float> * float(ai)) / float(nAstro);
                    const int ax = sc.x + int(std::lround(std::cos(aa) * (sunR + 18.f)));
                    const int ay = sc.y + int(std::lround(std::sin(aa) * (sunR + 18.f)));
                    if (planetoid_.grid.inBounds(ax, ay)) spawnAnimal(SpeciesId::Astrophage, ax, ay, true);
                }
            }
        }
    }
    if (!moonPairs.empty()) {
        updateSources();
        for (const auto& mp : moonPairs) {
            GravityGrid *host = nullptr, *sat = nullptr;
            for (auto& g : planetoid_.field.grids) {
                if (std::hypot(float(g.center.x - mp.primary.x), float(g.center.y - mp.primary.y)) < 60.f) host = &g;
                if (std::hypot(float(g.center.x - mp.moon.x), float(g.center.y - mp.moon.y)) < 60.f) sat = &g;
            }
            if (host && sat && host != sat && sat->mass() < host->mass()) orbit(*sat, *host);
        }
    }
    // 0.38.2 Add planetary dust rings (~20% of non-sun worlds) and free-floating asteroids + comets to Ecosystems!
    for (std::size_t i = 0; i < sites.size(); ++i) {
        if (slots[i].hasSun || (gen() % 100U) >= 20U) continue;
        Material ringMat = Material::Ice;
        float ringTemp = 15.f;
        switch (slots[i].arch) {
            case EcosystemArchetype::CryoAmmoniaTundra:
                ringMat = (gen() & 1U) ? Material::Ice : Material::SolidAmmonia;
                ringTemp = -65.f;
                break;
            case EcosystemArchetype::SulfurCaldera:
                ringMat = Material::Sulfur;
                ringTemp = 95.f;
                break;
            case EcosystemArchetype::RustCoreForge:
                ringMat = (gen() & 1U) ? Material::Iron : Material::Rust;
                ringTemp = 25.f;
                break;
            case EcosystemArchetype::OceanicKelpReef:
            case EcosystemArchetype::CarbonateAlkalineSea:
                ringMat = Material::Ice;
                ringTemp = -15.f;
                break;
            default: {
                constexpr Material opts[] = {Material::Ice, Material::Sand, Material::Quartz, Material::Basalt, Material::Gold};
                ringMat = opts[gen() % std::size(opts)];
                ringTemp = (ringMat == Material::Ice) ? -15.f : 18.f;
                break;
            }
        }
        for (const auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - sites[i].x), float(g.center.y - sites[i].y)) < 60.f) {
                spawnDustRing(*this, g, ringMat, ringTemp, gen);
                break;
            }
        }
    }
    if (wide) {
        sprinkleAsteroidsAndComets(gen, false);
    }
    sprinkleCosmicDustClouds(*this, gen);
}

void Simulation::seedVolcanicWorld(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed = rng_();
    std::cout << "Volcanic World scenario seed: " << seed << '\n';
    setSeed(seed);
    std::mt19937 gen(seed ^ 0x701ca40U);
    setRadiationEnabled(true);

    const int w = planetoid_.grid.width();
    const int h = planetoid_.grid.height();
    const int cx = w / 2, cy = h / 2;
    const bool wide = std::min(w, h) >= 1200;

    auto buildTemperateVolcanicBody = [&](int bx, int by, int rPlanet, int pocketCount, bool withOceans) {
        const float fR = float(rPlanet);
        const float rCore   = fR * 0.30f; // Solid Osmium + Iron core (~80k total mass at r=68)
        const float rDeep   = fR * 0.68f; // Cool Olivine/Basalt/Granite interior
        const float rCrust  = fR * 0.93f; // Basalt/Granite/Limestone/Clay/Soil crust

        const float oceanPhase = randRange(gen, 0.f, 6.283185f);
        const float pocketPhase = randRange(gen, 0.f, 6.283185f);

        for (int dy = -rPlanet; dy <= rPlanet; ++dy) {
            for (int dx = -rPlanet; dx <= rPlanet; ++dx) {
                const float r = std::hypot(float(dx), float(dy));
                if (r > fR) continue;
                const float ang = std::atan2(float(dy), float(dx));
                const unsigned hsh = static_cast<unsigned>((dx * 73856093) ^ (dy * 19349663) ^ int(seed));

                Material m = Material::Basalt;
                if (r <= rCore) {
                    m = ((hsh % 3U) == 0U) ? Material::Iron : Material::Osmium;
                } else if (r <= rDeep) {
                    const unsigned k = hsh % 20U;
                    m = (k < 10U) ? Material::Basalt : (k < 15U) ? Material::Olivine :
                        (k < 18U) ? Material::Granite : Material::Limestone;
                } else if (r <= rCrust) {
                    const unsigned k = hsh % 20U;
                    m = (k < 7U) ? Material::Basalt : (k < 11U) ? Material::Granite :
                        (k < 14U) ? Material::Limestone : (k < 17U) ? Material::Clay : Material::Soil;
                } else {
                    const float basin = std::sin(2.0f * ang + oceanPhase) + 0.45f * std::cos(3.0f * ang - oceanPhase);
                    if (withOceans && basin > 0.15f) {
                        m = Material::Water;
                    } else {
                        const unsigned k = hsh % 10U;
                        m = (k < 4U) ? Material::Soil : (k < 7U) ? Material::Basalt :
                            (k < 9U) ? Material::Sand : Material::Limestone;
                    }
                }
                if (spawn(m, bx + dx, by + dy)) setTemperature(bx + dx, by + dy, 20.0f);
            }
        }

        // Plant coordinated shallow Brimstone magma pockets (~10 px beneath the surface, ~7 px each),
        // surrounded by Basalt/Limestone/Clay so each eruption melts a crisp Lava plume + CO2/Steam/Sulfur!
        const float pocketR = std::max(8.0f, fR - 10.0f);
        for (int pIdx = 0; pIdx < pocketCount; ++pIdx) {
            const float ang = pocketPhase + (2.0f * std::numbers::pi_v<float> * float(pIdx)) / float(std::max(1, pocketCount));
            const int px = bx + int(std::lround(std::cos(ang) * pocketR));
            const int py = by + int(std::lround(std::sin(ang) * pocketR));
            // Stagger initial dormancy so the first volcano wakes quickly (~180 ticks)
            // and subsequent pockets erupt periodically over thousands of ticks!
            const int wakeDelay = 180 + pIdx * 2400 + int(gen() % 300U);
            for (int dy = -2; dy <= 2; ++dy) {
                for (int dx = -2; dx <= 2; ++dx) {
                    if (dx * dx + dy * dy > 4) continue; // compact 13-px pocket
                    const int tx = px + dx, ty = py + dy;
                    if (!planetoid_.grid.inBounds(tx, ty)) continue;
                    if (std::hypot(float(tx - bx), float(ty - by)) > fR - 6.0f) continue;
                    eraseAt(tx, ty, false);
                    if (spawn(Material::Brimstone, tx, ty)) {
                        setTemperature(tx, ty, 20.0f);
                        if (auto* tp = particles_.get(planetoid_.grid.at(tx, ty))) {
                            tp->aux1 = 0; // Dormant
                            tp->aux0 = wakeDelay + int(gen() % 40U);
                        }
                        fuseExisting(tx, ty);
                    }
                }
            }
        }

        // Temperate atmosphere (N2 + O2 + CO2)
        if (withOceans) {
            const int rAtm = rPlanet + 12;
            for (int dy = -rAtm; dy <= rAtm; ++dy) {
                for (int dx = -rAtm; dx <= rAtm; ++dx) {
                    const float r = std::hypot(float(dx), float(dy));
                    if (r <= fR + 0.5f || r > float(rAtm)) continue;
                    if (((dx * 31 + dy * 17) & 3) != 0) continue;
                    const unsigned k = (static_cast<unsigned>(dx * 19 + dy * 37) ^ seed) % 20U;
                    const Material gm = (k < 11U) ? Material::Nitrogen
                                      : (k < 16U) ? Material::Oxygen : Material::CO2;
                    if (spawn(gm, bx + dx, by + dy)) setTemperature(bx + dx, by + dy, 20.0f);
                }
            }
        }
    };

    // 1. Primary temperate Volcanic World ("Vulcan", ~80k mass on wide maps, NO Chronite needed!)
    const int rPlanet = wide ? 68 : std::min(50, std::max(30, std::min(w, h) / 6));
    buildTemperateVolcanicBody(cx, cy, rPlanet, /*pocketCount=*/3, /*withOceans=*/true);

    updateSources();
    GravityGrid* primary = nullptr;
    for (auto& g : planetoid_.field.grids) {
        if (std::hypot(float(g.center.x - cx), float(g.center.y - cy)) < 60.f) {
            g.name = "Vulcan";
            g.alternateName = "Vulcan";
            primary = &g;
            break;
        }
    }

    // 2. On wide maps, add an orbiting Io-like volcanic moon ("Cinder", r=24) with 2 shallow Brimstone pockets!
    if (wide && primary) {
        const float rOrbit = std::min(float(std::min(w, h)) * 0.42f, std::max(primary->inner() + 260.0f, 520.0f));
        const int mx = std::clamp(cx + int(std::lround(rOrbit)), 64, w - 64);
        const int my = cy;
        buildTemperateVolcanicBody(mx, my, 24, /*pocketCount=*/2, /*withOceans=*/false);
        updateSources();
        GravityGrid *host = nullptr, *sat = nullptr;
        for (auto& g : planetoid_.field.grids) {
            if (std::hypot(float(g.center.x - cx), float(g.center.y - cy)) < 60.f) host = &g;
            else if (std::hypot(float(g.center.x - mx), float(g.center.y - my)) < 60.f) {
                g.name = "Cinder";
                g.alternateName = "Cinder";
                sat = &g;
            }
        }
        if (host && sat && sat->mass() < host->mass()) orbit(*sat, *host);
    }
}
}
