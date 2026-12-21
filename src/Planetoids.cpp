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
    Material ringMaterial = Material::Sand;
};

struct PlanetRecipe {
    bool isGasGiant = false;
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
PlanetRecipe makePlanetRecipe(std::mt19937& rng, bool isMoon, float maxMass = 100000.f, bool allowRings = true) {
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
        Material::Basalt, Material::Granite, Material::Olivine, Material::Sandstone
    };
    constexpr Material stripeRocks[] = {
        Material::Basalt, Material::Granite, Material::Olivine,
        Material::Sandstone, Material::Quartz
    };
    constexpr Material randomCrap[] = {
        Material::Clay, Material::Sand, Material::Soil, Material::Slurry,
        Material::Obsidian, Material::Glass, Material::Carbon, Material::Sulfur,
        Material::Pumice, Material::Ice, Material::Iron, Material::Lead,
        Material::Gallium, Material::Soot, Material::FrozenOil
    };
    constexpr Material fleckRockMetal[] = {
        Material::Quartz, Material::Olivine, Material::Basalt, Material::Granite,
        Material::Sandstone, Material::Iron, Material::Gold, Material::Lead,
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
            Material::Sandstone, Material::Iron, Material::Obsidian, Material::Salt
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
    const PlanetRecipe primaryRec = makePlanetRecipe(gen, false, 100000.f, true);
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
        const PlanetRecipe moonRec = makePlanetRecipe(gen, true, maxMoonMass, false);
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
        PlanetRecipe rec = makePlanetRecipe(gen, false, wide ? 100000.f : 6000.f, wide);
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
                const PlanetRecipe moonRec = makePlanetRecipe(gen, true, maxMoonMass, false);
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
    // Spawn 1 (65% chance) or 2 (15% chance) wandering comets at worldgen time
    // on sweeping trajectories across the system (not spawning from the edges later).
    if (wide) {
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
                for (const auto& g : planetoid_.field.grids) {
                    if (std::hypot(pos.x - float(g.center.x), pos.y - float(g.center.y)) < std::max(450.f, g.inner() + 260.f)) {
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
                for (const auto& g : planetoid_.field.grids) {
                    const float minDist = (trial < 25) ? (g.outer() + 24.f) : (g.inner() + 180.f);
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
    particles_.compactActiveList();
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
}
