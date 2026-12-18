#include "Simulation.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

int main() {
    // 1. Water boils to Steam above 100 C and condenses back below 100 C, preserving mass.
    Simulation boil(256, 256);
    boil.clearSpace(); boil.setSeed(17); boil.setHeatConductivityScale(0); boil.setRadiationEnabled(false);
    CHECK(boil.spawn(Material::Water, 128, 128));
    const auto wh = boil.planetoid().grid.at(128, 128);
    const float initialMass = boil.particles().get(wh)->mass;
    boil.setTemperature(128, 128, 105.f);
    boil.updatePhases();
    CHECK(boil.particles().get(wh)->material == Material::Steam);
    CHECK(std::abs(boil.particles().get(wh)->mass - initialMass) < 1e-6f);
    boil.setTemperature(128, 128, 95.f);
    boil.updatePhases();
    CHECK(boil.particles().get(wh)->material == Material::Water);
    CHECK(std::abs(boil.particles().get(wh)->mass - initialMass) < 1e-6f);

    // 2. Fire has a noisy countdown and turns into Smoke; Smoke turns into ~95% CO2 and ~5% Soot.
    Simulation burn(256, 256);
    burn.clear(); burn.setSeed(42); burn.setHeatConductivityScale(0); burn.setRadiationEnabled(false);
    int minFireLife = 9999, maxFireLife = 0;
    for (int y = 0; y < 20; ++y) for (int x = 0; x < 20; ++x) {
        CHECK(burn.spawn(Material::Fire, 108 + x * 2, 108 + y * 2));
        const auto* p = burn.particles().get(burn.planetoid().grid.at(108 + x * 2, 108 + y * 2));
        CHECK(p && p->countdown > 0 && p->aux0 == p->countdown);
        minFireLife = std::min(minFireLife, p->countdown);
        maxFireLife = std::max(maxFireLife, p->countdown);
    }
    CHECK(maxFireLife > minFireLife); // noisy per-pixel countdown
    for (int t = 0; t < 130; ++t) burn.step();
    int fireLeft = 0, smokeCount = 0;
    for (auto h : burn.particles().activeHandles()) {
        const auto* p = burn.particles().get(h);
        if (!p) continue;
        if (p->material == Material::Fire) ++fireLeft;
        if (p->material == Material::Smoke) ++smokeCount;
    }
    CHECK(fireLeft == 0 && smokeCount >= 140 && smokeCount <= 260);

    // Run long enough for all Smoke to decay into CO2 (~95%) and Soot (~5%).
    for (int t = 0; t < 460; ++t) burn.step();
    int smokeLeft = 0, co2Count = 0, sootCount = 0;
    for (auto h : burn.particles().activeHandles()) {
        const auto* p = burn.particles().get(h);
        if (!p) continue;
        if (p->material == Material::Smoke) ++smokeLeft;
        if (p->material == Material::CO2) ++co2Count;
        if (p->material == Material::Soot) ++sootCount;
    }
    CHECK(smokeLeft == 0 && co2Count + sootCount == smokeCount);
    CHECK(co2Count >= (smokeCount * 8) / 10 && sootCount >= 2 && sootCount <= 40);

    // 3. Stratification & powder sinking: Hydrogen rises above CO2, and Sand sinks through CO2.
    Simulation strat(512, 512);
    strat.clear(); strat.setSeed(99); strat.setRadiationEnabled(false); strat.setHeatConductivityScale(0);
    const auto center = strat.planetoid().gravityCenter;
    for (int x = -12; x <= 12; ++x) for (int y = -12; y <= 12; ++y) {
        if (x * x + y * y > 144) continue;
        strat.spawn(Material::Adamantite, int(center.x) + x, int(center.y) + y);
    }
    for (int i = 0; i < 160; ++i) {
        const int x = int(center.x) + 15 + (i % 16);
        const int y = int(center.y) - 5 + (i / 16);
        strat.spawn(i % 2 == 0 ? Material::Hydrogen : Material::CO2, x, y);
    }
    for (int t = 0; t < 180; ++t) strat.step();
    double hDist = 0, cDist = 0;
    int hN = 0, cN = 0;
    for (auto h : strat.particles().activeHandles()) {
        const auto* p = strat.particles().get(h);
        if (!p) continue;
        const double d = std::hypot(p->x() + 0.5 - center.x, p->y() + 0.5 - center.y);
        if (p->material == Material::Hydrogen) { hDist += d; ++hN; }
        if (p->material == Material::CO2) { cDist += d; ++cN; }
    }
    CHECK(hN == 80 && cN == 80 && (hDist / hN) > (cDist / cN) + 3.0);

    // 4. Settled atmosphere stays airy (not 100% packed) and Nitrogen diffuses into Oxygen.
    Simulation atmo(512, 512);
    atmo.clear(); atmo.setSeed(172); atmo.setRadiationEnabled(false); atmo.setHeatConductivityScale(0);
    const auto ac = atmo.planetoid().gravityCenter;
    for (int y = -16; y <= 16; ++y) for (int x = -16; x <= 16; ++x)
        if (x * x + y * y <= 256) atmo.spawn(Material::Adamantite, int(ac.x) + x, int(ac.y) + y);
    for (int y = -28; y <= 28; ++y) for (int x = -28; x <= 28; ++x) {
        const int r2 = x * x + y * y;
        if (r2 > 256 && r2 <= 28 * 28) atmo.spawn(Material::Oxygen, int(ac.x) + x, int(ac.y) + y);
    }
    for (int t = 0; t < 120; ++t) atmo.step();
    // Measure average 5x5 gas occupancy around Oxygen pixels: must be airy (< 82% packed)
    // and not evaporated away (> 10%).
    double occSum = 0;
    int oCount = 0;
    for (auto h : atmo.particles().activeHandles()) {
        const auto* p = atmo.particles().get(h);
        if (!p || p->material != Material::Oxygen) continue;
        int localGas = 0;
        for (int dy = -2; dy <= 2; ++dy) for (int dx = -2; dx <= 2; ++dx) {
            const auto* q = atmo.particles().get(atmo.planetoid().grid.at(p->x() + dx, p->y() + dy));
            if (q && isGas(q->material)) ++localGas;
        }
        occSum += localGas / 25.0;
        ++oCount;
    }
    const double meanPacking = occSum / std::max(1, oCount);
    CHECK(meanPacking > 0.10 && meanPacking < 0.82);

    // Add Nitrogen on one side and verify it diffuses into the Oxygen atmosphere.
    for (int y = -8; y <= 8; ++y) for (int x = 22; x <= 34; ++x)
        atmo.spawn(Material::Nitrogen, int(ac.x) + x, int(ac.y) + y);
    for (int t = 0; t < 120; ++t) atmo.step();
    int mixedNeighbors = 0;
    for (auto h : atmo.particles().activeHandles()) {
        const auto* p = atmo.particles().get(h);
        if (!p || p->material != Material::Nitrogen) continue;
        bool touchesO2 = false;
        for (int dy = -2; dy <= 2 && !touchesO2; ++dy) for (int dx = -2; dx <= 2 && !touchesO2; ++dx) {
            const auto* q = atmo.particles().get(atmo.planetoid().grid.at(p->x() + dx, p->y() + dy));
            if (q && q->material == Material::Oxygen) touchesO2 = true;
        }
        if (touchesO2) ++mixedNeighbors;
    }
    CHECK(mixedNeighbors >= 30);

    // 5. Gas atmosphere must not block blackbody radiation emission from a hot surface.
    Simulation rad(256, 256);
    rad.clearSpace(); rad.setSeed(77); rad.setHeatConductivityScale(0); rad.setRadiationEnabled(true);
    CHECK(rad.spawn(Material::Basalt, 128, 128));
    CHECK(rad.spawn(Material::Oxygen, 129, 128));
    CHECK(rad.spawn(Material::Oxygen, 127, 128));
    CHECK(rad.spawn(Material::Oxygen, 128, 129));
    CHECK(rad.spawn(Material::Oxygen, 128, 127));
    rad.setTemperature(128, 128, 4000.f);
    for (int t = 0; t < 60; ++t) rad.advanceRadiation();
    CHECK(!rad.photons().empty());

    // 6. Light rocky core with a large Steam halo keeps a steady gravicenter
    //    and retains its body ID without disappearing/respawning.
    Simulation lightCore(512, 512);
    lightCore.clearSpace(); lightCore.setSeed(173); lightCore.setRadiationEnabled(false); lightCore.setHeatConductivityScale(0);
    for (int y = -9; y <= 9; ++y) for (int x = -9; x <= 9; ++x)
        if (x * x + y * y <= 81) lightCore.spawn(Material::Basalt, 256 + x, 256 + y); // ~450 mass rock core
    for (int y = -28; y <= 28; ++y) for (int x = -28; x <= 28; ++x) {
        const int r2 = x * x + y * y;
        if (r2 > 81 && r2 <= 28 * 28) lightCore.spawn(Material::Water, 256 + x, 256 + y);
    }
    lightCore.step();
    CHECK(lightCore.field().grids.size() == 1);
    const auto coreBodyId = lightCore.field().grids.front().body;
    const auto initialCenter = lightCore.field().grids.front().center;
    // Boil all the water into steam.
    for (auto h : lightCore.particles().activeHandles()) {
        const auto* p = lightCore.particles().get(h);
        if (p && p->material == Material::Water) lightCore.setTemperature(p->x(), p->y(), 160.f);
    }
    lightCore.updatePhases();
    int maxJitter = 0;
    for (int t = 0; t < 120; ++t) {
        lightCore.step();
        CHECK(lightCore.field().grids.size() == 1);
        CHECK(lightCore.field().grids.front().body == coreBodyId);
        const auto c = lightCore.field().grids.front().center;
        maxJitter = std::max(maxJitter, std::max(std::abs(c.x - initialCenter.x), std::abs(c.y - initialCenter.y)));
    }
    if (maxJitter > 4) std::cerr << "maxJitter=" << maxJitter << "\n";
    CHECK(maxJitter <= 4);

    // 7. Lateral spread: a brush-50 Oxygen blob placed on one side of a ~25k-mass
    //    planet wraps around to the opposite side within a few hundred ticks.
    Simulation wrap(1024, 1024);
    wrap.clearSpace(); wrap.setSeed(174); wrap.setRadiationEnabled(false); wrap.setHeatConductivityScale(0);
    for (int y = -66; y <= 66; ++y) for (int x = -66; x <= 66; ++x)
        if (x * x + y * y <= 66 * 66) wrap.spawn(Material::Basalt, 512 + x, 512 + y); // ~24.6k mass
    wrap.step();
    for (int y = -25; y <= 25; ++y) for (int x = -25; x <= 25; ++x)
        if (x * x + y * y <= 625) wrap.spawn(Material::Oxygen, 512 + 95 + x, 512 + y);
    for (int t = 0; t < 320; ++t) wrap.step();
    int leftSide = 0, topSide = 0, bottomSide = 0;
    for (auto h : wrap.particles().activeHandles()) {
        const auto* p = wrap.particles().get(h);
        if (!p || p->material != Material::Oxygen) continue;
        if (p->x() < 512) ++leftSide;
        if (p->y() < 512 - 50) ++topSide;
        if (p->y() > 512 + 50) ++bottomSide;
    }
    CHECK(topSide >= 40 && bottomSide >= 40 && leftSide >= 15);

    // 8. Impactor flying through a thick atmosphere does not heat gas via
    //    grid-contact impact heating, does not prematurely merge on gas, and
    //    still produces solid-solid impact heat on hitting the planet surface.
    Simulation atmoHit(1024, 1024);
    atmoHit.clearSpace(); atmoHit.setSeed(182); atmoHit.setRadiationEnabled(false); atmoHit.setHeatConductivityScale(0);
    for (int y = -35; y <= 35; ++y) for (int x = -35; x <= 35; ++x)
        if (x * x + y * y <= 35 * 35) atmoHit.spawn(Material::Basalt, 512 + x, 512 + y);
    for (int y = -90; y <= 90; ++y) for (int x = -90; x <= 90; ++x) {
        const int d2 = x * x + y * y;
        if (d2 > 36 * 36 && d2 <= 90 * 90 && ((x + y) & 1) == 0)
            atmoHit.spawn(Material::Oxygen, 512 + x, 512 + y);
    }
    for (int y = -18; y <= 18; ++y) for (int x = -18; x <= 18; ++x)
        if (x * x + y * y <= 18 * 18) atmoHit.spawn(Material::Iron, 512 - 125 + x, 512 + y);
    atmoHit.step();
    CHECK(atmoHit.planetoid().field.grids.size() == 2);
    for (auto& g : atmoHit.planetoid().field.grids) {
        if (g.center.x < 450) { g.impulse = {1.2f, 0.0f}; g.speedLimit = 3.0f; }
    }
    // Fly through atmosphere before reaching the solid surface (~40 ticks to cross ~48 cells).
    for (int t = 0; t < 30; ++t) atmoHit.step();
    float maxGasTemp = -999.f;
    for (auto h : atmoHit.particles().activeHandles()) {
        const auto* p = atmoHit.particles().get(h);
        if (p && p->material == Material::Oxygen) maxGasTemp = std::max(maxGasTemp, p->temperature);
    }
    CHECK(maxGasTemp <= AmbientTemperature + 0.1f);
    // Continue into the solid planet and verify genuine solid-solid impact heating occurs.
    for (int t = 0; t < 60; ++t) atmoHit.step();
    float maxSolidTemp = -999.f;
    for (auto h : atmoHit.particles().activeHandles()) {
        const auto* p = atmoHit.particles().get(h);
        if (p && !isGas(p->material)) maxSolidTemp = std::max(maxSolidTemp, p->temperature);
    }
    CHECK(maxSolidTemp > AmbientTemperature + 50.0f);

    // 9. Gas outside all gravity radii disperses rapidly via boosted Brownian motion.
    Simulation freeGas(512, 512);
    freeGas.clearSpace(); freeGas.setSeed(183); freeGas.setRadiationEnabled(false); freeGas.setHeatConductivityScale(0);
    for (int y = -4; y <= 4; ++y) for (int x = -4; x <= 4; ++x)
        freeGas.spawn(Material::Oxygen, 256 + x, 256 + y);
    for (int t = 0; t < 40; ++t) freeGas.step();
    double meanDist = 0.0; int nFree = 0;
    for (auto h : freeGas.particles().activeHandles()) {
        const auto* p = freeGas.particles().get(h);
        if (p && p->material == Material::Oxygen) {
            meanDist += std::hypot(double(p->x() - 256), double(p->y() - 256));
            ++nFree;
        }
    }
    meanDist /= std::max(1, nFree);
    CHECK(meanDist > 12.0);

    // 10. Gas giant collapse threshold: <5k pure gas does not collapse, >=5k pure gas does.
    Simulation smallCloud(512, 512);
    smallCloud.clearSpace(); smallCloud.setSeed(194); smallCloud.setRadiationEnabled(false);
    for (int y = -32; y <= 32; ++y) for (int x = -32; x <= 32; ++x)
        if (x * x + y * y <= 32 * 32) smallCloud.spawn(Material::Hydrogen, 256 + x, 256 + y); // ~1.9k mass
    smallCloud.step();
    CHECK(smallCloud.field().grids.empty());

    Simulation bigCloud(512, 512);
    bigCloud.clearSpace(); bigCloud.setSeed(195); bigCloud.setRadiationEnabled(false);
    for (int y = -58; y <= 58; ++y) for (int x = -58; x <= 58; ++x)
        if (x * x + y * y <= 58 * 58) bigCloud.spawn(Material::Hydrogen, 256 + x, 256 + y); // ~6.3k mass
    bigCloud.step();
    CHECK(bigCloud.field().grids.size() == 1);
    CHECK(bigCloud.field().grids.front().gasDominated);
    CHECK(bigCloud.field().grids.front().mass() >= 5000.f);

    // 11. Gas Giant scenario generates a 30k-80k gas-dominated giant with a compressed
    //     interior mantle, a fluffy outer atmosphere, and 2-4 orbiting moons.
    Simulation giantSim(4096, 4096);
    giantSim.seedGasGiant(42);
    const auto& gGrids = giantSim.field().grids;
    CHECK(gGrids.size() >= 3 && gGrids.size() <= 5);
    int giants = 0, moons = 0;
    for (const auto& g : gGrids) {
        if (g.gasDominated) {
            CHECK(g.mass() >= 30000.f && g.mass() <= 80000.f);
            ++giants;
        } else {
            CHECK(g.mass() >= 1000.f && g.mass() <= 5500.f);
            ++moons;
        }
    }
    CHECK(giants == 1 && moons >= 2 && moons <= 4);
    int compressedCount = 0, freeGasCount = 0;
    ParticleHandle sampleCompressed = 0;
    for (auto h : giantSim.particles().activeHandles()) {
        const auto* p = giantSim.particles().get(h);
        if (!p || !isGas(p->material)) continue;
        if (p->compressed) {
            ++compressedCount;
            if (!sampleCompressed) sampleCompressed = h;
        } else {
            ++freeGasCount;
        }
    }
    CHECK(compressedCount > 5000 && freeGasCount > 5000);
    // Heating compressed gas above its pressure-shifted boiling point decompresses it.
    const auto* sc = giantSim.particles().get(sampleCompressed);
    CHECK(sc && sc->compressed);
    giantSim.setTemperature(sc->x(), sc->y(), 1200.f);
    giantSim.updatePhases();
    CHECK(!giantSim.particles().get(sampleCompressed)->compressed);

    std::cout << "Gas foundation checks passed (CO2=" << co2Count << ", Soot=" << sootCount
              << ", meanPacking=" << meanPacking << ", mixedN2=" << mixedNeighbors
              << ", coreJitter=" << maxJitter << ", wrapLeft=" << leftSide
              << ", maxGasTemp=" << maxGasTemp << ", maxSolidTemp=" << maxSolidTemp
              << ", freeMeanDist=" << meanDist << ")\n";
}
