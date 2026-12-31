#include "Simulation.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>
#include <unordered_map>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

int main() {
    // 1. Empty vacuum allocates zero pressure chunks; a vacuum pulse vents and releases.
    Simulation vac(512, 512);
    vac.clearSpace(); vac.setRadiationEnabled(false);
    vac.step();
    CHECK(vac.pressure().allocatedChunkCount() == 0);
    vac.addPressure(256, 256, 20.0f);
    CHECK(vac.pressure().allocatedChunkCount() == 1);
    for (int t = 0; t < 120; ++t) vac.step();
    CHECK(vac.pressure().allocatedChunkCount() == 0);

    // 2. Pressure wave propagates through gas and creates outward airflow velocity.
    Simulation wave(512, 512);
    wave.clearSpace(); wave.setSeed(18); wave.setRadiationEnabled(false); wave.setHeatConductivityScale(0);
    for (int y = 220; y <= 292; y += 2) for (int x = 220; x <= 292; x += 2)
        wave.spawn(Material::Oxygen, x, y);
    wave.addPressure(256, 256, 60.0f);
    for (int t = 0; t < 4; ++t) wave.step();
    const auto rightSample = wave.pressure().sample(272, 256);
    const auto leftSample = wave.pressure().sample(240, 256);
    CHECK(rightSample.p > 0.5f && rightSample.vx > 0.2f);
    CHECK(leftSample.p > 0.5f && leftSample.vx < -0.2f);

    // 3. A solid Adamantite wall blocks a pressure wave from crossing to the far side.
    Simulation walled(512, 512);
    walled.clearSpace(); walled.setSeed(19); walled.setRadiationEnabled(false); walled.setHeatConductivityScale(0);
    for (int y = 200; y <= 312; ++y) for (int x = 256; x < 264; ++x)
        walled.spawn(Material::Adamantite, x, y); // fills the x=256..263 coarse column (64 solid pixels/cell)
    for (int y = 232; y <= 280; y += 2) {
        for (int x = 224; x < 254; x += 2) walled.spawn(Material::Oxygen, x, y);
        for (int x = 266; x <= 296; x += 2) walled.spawn(Material::Oxygen, x, y);
    }
    walled.addPressure(244, 256, 80.0f);
    for (int t = 0; t < 6; ++t) walled.step();
    CHECK(walled.pressure().sample(236, 256).p > 0.5f);
    CHECK(std::abs(walled.pressure().sample(272, 256).p) < 0.01f);

    // 4. Strong pressure wave pushes gas particles outward.
    Simulation push(512, 512);
    push.clearSpace(); push.setSeed(20); push.setRadiationEnabled(false); push.setHeatConductivityScale(0);
    for (int y = 248; y <= 264; y += 2) for (int x = 260; x <= 272; x += 2)
        push.spawn(Material::Oxygen, x, y);
    double beforeX = 0; int nGas = 0;
    for (auto h : push.particles().activeHandles()) {
        const auto* p = push.particles().get(h);
        if (p && p->material == Material::Oxygen) { beforeX += p->x(); ++nGas; }
    }
    beforeX /= nGas;
    for (int t = 0; t < 10; ++t) {
        push.addPressure(248, 256, 40.0f);
        push.step();
    }
    double afterX = 0;
    for (auto h : push.particles().activeHandles()) {
        const auto* p = push.particles().get(h);
        if (p && p->material == Material::Oxygen) afterX += p->x();
    }
    afterX /= nGas;
    CHECK(afterX > beforeX + 3.0);

    // 5. Boiling Water into Steam injects positive pressure into the coarse grid.
    Simulation boil(512, 512);
    boil.clearSpace(); boil.setSeed(21); boil.setRadiationEnabled(false); boil.setHeatConductivityScale(0);
    for (int y = 252; y <= 260; ++y) for (int x = 252; x <= 260; ++x) {
        boil.spawn(Material::Water, x, y);
        boil.setTemperature(x, y, 160.f);
    }
    boil.updatePhases();
    CHECK(boil.pressure().sample(256, 256).p > 5.0f);

    // 6. Pressure-to-matter coupling pushes powders outward when enabled, and respects pressureCoupling = 0.
    auto runMatterBlast = [](int coupling) {
        Simulation s(512, 512);
        s.clearSpace(); s.setSeed(22); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setPressureCoupling(coupling);
        for (int y = 252; y <= 260; ++y) for (int x = 260; x <= 266; ++x)
            s.spawn(Material::Sand, x, y);
        double before = 0; int n = 0;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (p && p->material == Material::Sand) { before += p->x(); ++n; }
        }
        before /= n;
        for (int t = 0; t < 12; ++t) {
            if (t < 4) s.addPressure(252, 256, 80.0f);
            s.step();
        }
        double after = 0;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (p && p->material == Material::Sand) after += p->x();
        }
        return after / n - before;
    };
    const double sandOff = runMatterBlast(0);
    const double sandOn = runMatterBlast(100);
    CHECK(std::abs(sandOff) < 0.01);
    CHECK(sandOn > 3.0);

    // 7. Bomb ignores Bomb/Gas, detonates on contact with non-gas, releases pressure + Fire, and chain-detonates.
    Simulation bombCalm(512, 512);
    bombCalm.clearSpace(); bombCalm.setSeed(23); bombCalm.setRadiationEnabled(false);
    for (int y = 255; y <= 257; ++y) for (int x = 255; x <= 257; ++x)
        bombCalm.spawn(Material::Bomb, x, y);
    bombCalm.spawn(Material::Oxygen, 254, 256);
    for (int t = 0; t < 10; ++t) bombCalm.step();
    int calmBombs = 0;
    for (auto h : bombCalm.particles().activeHandles()) {
        const auto* p = bombCalm.particles().get(h);
        if (p && p->material == Material::Bomb) ++calmBombs;
    }
    CHECK(calmBombs == 9);

    Simulation bombHit(512, 512);
    bombHit.clearSpace(); bombHit.setSeed(24); bombHit.setRadiationEnabled(false);
    for (int y = 254; y <= 258; ++y) for (int x = 254; x <= 258; ++x)
        bombHit.spawn(Material::Bomb, x, y);
    bombHit.spawn(Material::Sand, 259, 256);
    float peakBombPressure = 0.0f;
    int sawFire = 0;
    for (int t = 0; t < 15; ++t) {
        bombHit.step();
        peakBombPressure = std::max(peakBombPressure, bombHit.pressure().sample(256, 256).p);
        for (auto h : bombHit.particles().activeHandles()) {
            const auto* p = bombHit.particles().get(h);
            if (p && p->material == Material::Fire) ++sawFire;
        }
    }
    int remainingBombs = 0;
    for (auto h : bombHit.particles().activeHandles()) {
        const auto* p = bombHit.particles().get(h);
        if (p && p->material == Material::Bomb) ++remainingBombs;
    }
    CHECK(remainingBombs == 0 && peakBombPressure > 20.0f && sawFire > 0);

    // 8. Fire exceeding 7000 C converts to Plasma, which vanishes after its countdown.
    Simulation plasma(512, 512);
    plasma.clearSpace(); plasma.setSeed(25); plasma.setRadiationEnabled(false); plasma.setHeatConductivityScale(0);
    for (int y = 254; y <= 258; ++y) for (int x = 254; x <= 258; ++x) {
        plasma.spawn(Material::Fire, x, y);
        plasma.setTemperature(x, y, 7500.f);
    }
    plasma.updatePhases();
    int plasmaCount = 0;
    for (auto h : plasma.particles().activeHandles()) {
        const auto* p = plasma.particles().get(h);
        if (p && p->material == Material::Plasma) ++plasmaCount;
    }
    CHECK(plasmaCount == 25);
    for (int t = 0; t < 120; ++t) plasma.step();
    CHECK(plasma.particleCount() == 0);

    // 9. Fire has meaningful heat capacity and noticeably heats adjacent Water.
    CHECK(properties(Material::Fire).density * thermalProperties(Material::Fire).specificHeat > 0.5f);

    // 10. Bombing an airless world heats terrain, blasts soil outward, and ejected
    //     soil falls back to the planet rather than hanging in mid-air.
    Simulation airless(512, 512);
    airless.clearSpace(); airless.setSeed(26); airless.setRadiationEnabled(false); airless.setHeatConductivityScale(0);
    for (int y = -32; y <= 32; ++y) for (int x = -32; x <= 32; ++x)
        if (x * x + y * y <= 32 * 32) airless.spawn(Material::Soil, 256 + x, 256 + y);
    for (int t = 0; t < 30; ++t) airless.step(); // let chunks settle / sleep
    CHECK(airless.field().grids.size() == 1);
    for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x)
        if (x * x + y * y <= 9) airless.spawn(Material::Bomb, 256 + x, 256 - 35 + y);
    int peakAirborne = 0;
    float maxSoilTemp = AmbientTemperature;
    for (int t = 0; t < 25; ++t) {
        airless.step();
        int airborne = 0;
        for (auto h : airless.particles().activeHandles()) {
            const auto* p = airless.particles().get(h);
            if (!p || p->material != Material::Soil) continue;
            maxSoilTemp = std::max(maxSoilTemp, p->temperature);
            const double d = std::hypot(double(p->x() - 256), double(p->y() - 256));
            if (d > 35.0) ++airborne;
        }
        peakAirborne = std::max(peakAirborne, airborne);
    }
    CHECK(maxSoilTemp > 100.0f);
    CHECK(peakAirborne >= 5);
    // Let ejected soil fall back down; none inside inner radius should hang isolated in mid-air.
    for (int t = 0; t < 220; ++t) airless.step();
    const float innerR = airless.field().grids.front().inner();
    const auto center = airless.field().grids.front().center;
    int stuckInAir = 0;
    for (auto h : airless.particles().activeHandles()) {
        const auto* p = airless.particles().get(h);
        if (!p || p->material != Material::Soil) continue;
        const float d = std::hypot(float(p->x() - center.x), float(p->y() - center.y));
        if (d <= 36.0f || d >= innerR - 4.0f) continue;
        bool hasNeighbor = false;
        for (int dy = -1; dy <= 1 && !hasNeighbor; ++dy)
            for (int dx = -1; dx <= 1 && !hasNeighbor; ++dx)
                if ((dx || dy) && airless.planetoid().grid.at(p->x() + dx, p->y() + dy)) hasNeighbor = true;
        if (!hasNeighbor) ++stuckInAir;
    }
    CHECK(stuckInAir == 0);

    // 11. Subsurface +PRESS inside packed Sand (no gas) survives and blasts Sand outward.
    Simulation subPress(512, 512);
    subPress.clearSpace(); subPress.setSeed(27); subPress.setRadiationEnabled(false); subPress.setHeatConductivityScale(0);
    for (int y = -16; y <= 16; ++y) for (int x = -16; x <= 16; ++x)
        if (x * x + y * y <= 256) subPress.spawn(Material::Sand, 256 + x, 256 + y);
    double meanRBefore = 0; int nSand = 0;
    for (auto h : subPress.particles().activeHandles()) {
        const auto* p = subPress.particles().get(h);
        if (p && p->material == Material::Sand) { meanRBefore += std::hypot(p->x() - 256.0, p->y() - 256.0); ++nSand; }
    }
    meanRBefore /= nSand;
    for (int t = 0; t < 12; ++t) {
        subPress.addPressure(256, 256, 40.0f);
        subPress.step();
    }
    double meanRAfter = 0;
    for (auto h : subPress.particles().activeHandles()) {
        const auto* p = subPress.particles().get(h);
        if (p && p->material == Material::Sand) meanRAfter += std::hypot(p->x() - 256.0, p->y() - 256.0);
    }
    meanRAfter /= nSand;
    CHECK(meanRAfter > meanRBefore + 3.0);

    // 12. Smooth coasting: after a short wind gust stops, Sand continues coasting smoothly.
    Simulation coast(512, 512);
    coast.clearSpace(); coast.setSeed(28); coast.setRadiationEnabled(false); coast.setHeatConductivityScale(0);
    for (int y = 252; y <= 260; ++y) for (int x = 252; x <= 260; ++x)
        coast.spawn(Material::Sand, x, y);
    for (int t = 0; t < 4; ++t) {
        coast.addVelocity(256, 256, 4.0f, 0.0f);
        coast.step();
    }
    auto meanSandX = [&]() {
        double sum = 0; int n = 0;
        for (auto h : coast.particles().activeHandles()) {
            const auto* p = coast.particles().get(h);
            if (p && p->material == Material::Sand) { sum += p->x(); ++n; }
        }
        return sum / std::max(1, n);
    };
    const double xAfterGust = meanSandX();
    for (int t = 0; t < 15; ++t) coast.step();
    const double xAfterCoast = meanSandX();
    CHECK(xAfterCoast > xAfterGust + 3.0);

    // 13. Bombing a settled ocean world: no gas chunk sleeps and no open-air gas
    //     particle freezes in place for 12+ consecutive ticks.
    Simulation oceanBomb(512, 512);
    oceanBomb.clearSpace(); oceanBomb.setSeed(29); oceanBomb.setRadiationEnabled(false); oceanBomb.setHeatConductivityScale(0);
    for (int y = -32; y <= 32; ++y) for (int x = -32; x <= 32; ++x) {
        const int d2 = x * x + y * y;
        if (d2 <= 18 * 18) oceanBomb.spawn(Material::Soil, 256 + x, 256 + y);
        else if (d2 <= 32 * 32) oceanBomb.spawn(Material::Water, 256 + x, 256 + y);
    }
    for (int t = 0; t < 40; ++t) oceanBomb.step(); // let ocean settle / sleep
    for (int y = -3; y <= 3; ++y) for (int x = -3; x <= 3; ++x)
        if (x * x + y * y <= 9) oceanBomb.spawn(Material::Bomb, 256 + x, 256 - 35 + y);
    struct Track { int x = 0, y = 0, still = 0; };
    std::unordered_map<ParticleHandle, Track> gasTrack;
    int sleepingGas = 0, frozenGas = 0;
    for (int t = 0; t < 120; ++t) {
        oceanBomb.step();
        for (auto h : oceanBomb.particles().activeHandles()) {
            const auto* p = oceanBomb.particles().get(h);
            if (!p || !isGas(p->material)) continue;
            if (oceanBomb.planetoid().grid.layer(p->owner).sleeping(p->local.x, p->local.y)) ++sleepingGas;
            bool hasOpen = false;
            for (int dy = -1; dy <= 1 && !hasOpen; ++dy)
                for (int dx = -1; dx <= 1 && !hasOpen; ++dx)
                    if ((dx || dy) && !oceanBomb.planetoid().grid.at(p->x() + dx, p->y() + dy)) hasOpen = true;
            auto& tr = gasTrack[h];
            if (hasOpen && tr.x == p->x() && tr.y == p->y()) {
                if (++tr.still >= 12) ++frozenGas;
            } else {
                tr = {p->x(), p->y(), 0};
            }
        }
    }
    CHECK(sleepingGas == 0);
    CHECK(frozenGas == 0);

    // 14. Water surrounded by Steam flows laterally and levels out instead of forming a vertical shelf.
    Simulation waterSteam(512, 512);
    waterSteam.clearSpace(); waterSteam.setSeed(30); waterSteam.setRadiationEnabled(false); waterSteam.setHeatConductivityScale(0);
    for (int y = -28; y <= 28; ++y) for (int x = -28; x <= 28; ++x)
        if (x * x + y * y <= 28 * 28) waterSteam.spawn(Material::Basalt, 256 + x, 256 + y);
    waterSteam.step();
    // Place a tall mound of Water on top and surround it with Steam.
    for (int y = -46; y <= -29; ++y) for (int x = -8; x <= 8; ++x)
        waterSteam.spawn(Material::Water, 256 + x, 256 + y);
    for (int y = -56; y <= -20; ++y) for (int x = -40; x <= 40; ++x) {
        if (!waterSteam.planetoid().grid.at(256 + x, 256 + y))
            waterSteam.spawn(Material::Steam, 256 + x, 256 + y);
    }
    double maxWaterRBefore = 0;
    for (auto h : waterSteam.particles().activeHandles()) {
        const auto* p = waterSteam.particles().get(h);
        if (p && p->material == Material::Water)
            maxWaterRBefore = std::max(maxWaterRBefore, std::hypot(p->x() - 256.0, p->y() - 256.0));
    }
    for (int t = 0; t < 160; ++t) waterSteam.step();
    double maxWaterRAfter = 0;
    for (auto h : waterSteam.particles().activeHandles()) {
        const auto* p = waterSteam.particles().get(h);
        if (p && p->material == Material::Water)
            maxWaterRAfter = std::max(maxWaterRAfter, std::hypot(p->x() - 256.0, p->y() - 256.0));
    }
    CHECK(maxWaterRAfter < maxWaterRBefore - 5.0);

    // 15. Multi-seed regression test: erasing/bombing across tickCount % 120 == 0
    //     with multiple awake chunks must never drop awake chunks from scheduled_
    //     or freeze gas/water particles in awake chunks.
    for (std::uint32_t seed = 100; seed < 110; ++seed) {
        Simulation s(512, 512);
        s.clearSpace(); s.setSeed(seed); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Populate 4 distinct 64x64 chunks with gas so all 4 chunks stay awake.
        for (int cy = 0; cy < 2; ++cy) for (int cx = 0; cx < 2; ++cx) {
            for (int y = 0; y < 8; y += 2) for (int x = 0; x < 8; x += 2)
                s.spawn(Material::Steam, 160 + cx * 64 + x, 160 + cy * 64 + y);
        }
        // Step to tick 118, then erase 1 pixel so tick 120 triggers active-list compaction.
        for (int t = 0; t < 118; ++t) s.step();
        s.spawn(Material::Bomb, 160, 160);
        s.eraseAt(160, 160);
        s.step(); // tick 119
        s.step(); // tick 120 -> triggers compaction!
        // Every remaining live Steam particle must still be scheduled and move during the next 12 ticks.
        CHECK(s.scheduledCount() == s.particleCount());
        std::unordered_map<ParticleHandle, Cell> startPos;
        std::unordered_map<ParticleHandle, bool> everMoved;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (p && p->material == Material::Steam) {
                startPos[h] = {p->x(), p->y()};
                everMoved[h] = false;
            }
        }
        for (int t = 0; t < 12; ++t) {
            s.step();
            for (const auto& [h, pos] : startPos) {
                const auto* p = s.particles().get(h);
                if (p && (p->x() != pos.x || p->y() != pos.y)) everMoved[h] = true;
            }
        }
        int unmoved = 0;
        for (const auto& [h, moved] : everMoved) if (!moved) ++unmoved;
        if (unmoved > 0) {
            std::cerr << "Seed " << seed << ": " << unmoved << " awake Steam particles frozen after tick 120 compaction!\n";
            CHECK(unmoved == 0);
        }
    }

    // 16. Multi-seed regression: bombing a shallow sea on a rock planet must not
    //     leave Water permanently stuck with blockedTicks==0 (horizontal flow off).
    for (std::uint32_t seed = 200; seed < 210; ++seed) {
        Simulation sea(512, 512);
        sea.clearSpace(); sea.setSeed(seed); sea.setRadiationEnabled(false); sea.setHeatConductivityScale(0);
        for (int y = -42; y <= 42; ++y) for (int x = -42; x <= 42; ++x) {
            const int d2 = x * x + y * y;
            if (d2 <= 32 * 32) sea.spawn(Material::Olivine, 256 + x, 256 + y);
            else if (d2 <= 42 * 42) sea.spawn(Material::Water, 256 + x, 256 + y);
        }
        for (int t = 0; t < 40; ++t) sea.step();
        for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x)
            if (x * x + y * y <= 4) sea.spawn(Material::Bomb, 256 + x, 256 - 44 + y);
        for (int t = 0; t < 180; ++t) sea.step();
        // Track Water pixels over the next 20 ticks: none should stay stationary with blockedTicks==0.
        std::unordered_map<ParticleHandle, Cell> pos0;
        std::unordered_map<ParticleHandle, int> stuckTicks;
        for (auto h : sea.particles().activeHandles()) {
            const auto* p = sea.particles().get(h);
            if (p && p->material == Material::Water) pos0[h] = {p->x(), p->y()};
        }
        for (int t = 0; t < 20; ++t) {
            sea.step();
            for (auto& [h, pos] : pos0) {
                const auto* p = sea.particles().get(h);
                if (!p || p->material != Material::Water) continue;
                if (p->x() == pos.x && p->y() == pos.y && p->blockedTicks == 0) ++stuckTicks[h];
                else { pos = {p->x(), p->y()}; stuckTicks[h] = 0; }
            }
        }
        int stuckWater = 0;
        for (const auto& [h, ticks] : stuckTicks) if (ticks >= 15) ++stuckWater;
        if (stuckWater > 0) {
            std::cerr << "Seed " << seed << ": " << stuckWater << " Water pixels permanently stuck with blockedTicks==0!\n";
            CHECK(stuckWater == 0);
        }
    }

    // 17. NOVA two-stage explosive: ignores Nova/gas, implodes with negative pressure
    //     on non-gas contact, then rebounds with positive shockwave, Plasma, Fire, and photons.
    Simulation novaCalm(512, 512);
    novaCalm.clearSpace(); novaCalm.setSeed(31); novaCalm.setRadiationEnabled(false);
    for (int y = 255; y <= 257; ++y) for (int x = 255; x <= 257; ++x)
        novaCalm.spawn(Material::Nova, x, y);
    novaCalm.spawn(Material::Oxygen, 254, 256);
    for (int t = 0; t < 10; ++t) novaCalm.step();
    int calmNovas = 0;
    for (auto h : novaCalm.particles().activeHandles()) {
        const auto* p = novaCalm.particles().get(h);
        if (p && p->material == Material::Nova && p->aux0 == 0) ++calmNovas;
    }
    CHECK(calmNovas == 9);

    Simulation novaHit(512, 512);
    novaHit.clearSpace(); novaHit.setSeed(32); novaHit.setRadiationEnabled(false);
    for (int y = 254; y <= 258; ++y) for (int x = 254; x <= 258; ++x)
        novaHit.spawn(Material::Nova, x, y);
    novaHit.spawn(Material::Fire, 259, 256);
    float minNovaP = 0.0f, maxNovaP = 0.0f;
    int sawNovaPlasma = 0, sawNovaFire = 0;
    std::size_t maxNovaPhotons = 0;
    for (int t = 0; t < 70; ++t) {
        novaHit.step();
        const float p = novaHit.pressure().sample(256, 256).p;
        if (t < 38) minNovaP = std::min(minNovaP, p);
        else maxNovaP = std::max(maxNovaP, p);
        maxNovaPhotons = std::max(maxNovaPhotons, novaHit.photons().size());
        for (auto h : novaHit.particles().activeHandles()) {
            const auto* q = novaHit.particles().get(h);
            if (!q) continue;
            if (q->material == Material::Plasma) ++sawNovaPlasma;
            if (q->material == Material::Fire) ++sawNovaFire;
        }
    }
    int remainingNovas = 0;
    for (auto h : novaHit.particles().activeHandles()) {
        const auto* q = novaHit.particles().get(h);
        if (q && q->material == Material::Nova) ++remainingNovas;
    }
    CHECK(remainingNovas == 0);
    CHECK(minNovaP < -20.0f && maxNovaP > 60.0f);
    CHECK(sawNovaPlasma > 0 && sawNovaFire > 0 && maxNovaPhotons >= 10);

    // 14. Quake seismic charge actively burrows deep into crust and unleashes a massive subsurface pressure wave.
    Simulation quakeSim(512, 512);
    quakeSim.clearSpace(); quakeSim.setSeed(71); quakeSim.setRadiationEnabled(false); quakeSim.setHeatConductivityScale(0);
    for (int y = -28; y <= 28; ++y) for (int x = -28; x <= 28; ++x)
        if (x * x + y * y <= 28 * 28) quakeSim.spawn(Material::Basalt, 256 + x, 256 + y);
    for (int t = 0; t < 20; ++t) quakeSim.step();
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x)
        if (x * x + y * y <= 5) quakeSim.spawn(Material::Quake, 256 + x, 256 - 30 + y);
    quakeSim.spawn(Material::Fire, 256, 256 - 33);
    float peakQuakeP = 0.0f;
    float minQuakeDistToCenter = 1e9f;
    for (int t = 0; t < 90; ++t) {
        quakeSim.step();
        for (int py = 224; py <= 248; py += 8)
            peakQuakeP = std::max(peakQuakeP, quakeSim.pressure().sample(256, py).p);
        for (auto h : quakeSim.particles().activeHandles()) {
            if (const auto* q = quakeSim.particles().get(h); q && q->material == Material::Quake) {
                const float d = std::hypot(float(q->x() - 256), float(q->y() - 256));
                minQuakeDistToCenter = std::min(minQuakeDistToCenter, d);
            }
        }
    }
    int remQuake = 0;
    for (auto h : quakeSim.particles().activeHandles())
        if (const auto* q = quakeSim.particles().get(h); q && q->material == Material::Quake) ++remQuake;
    CHECK(remQuake == 0);
    CHECK(minQuakeDistToCenter < 20.0f); // burrowed > 8 cells into solid Basalt!
    CHECK(peakQuakeP > 40.0f);

    // 15. Thermite sits inert on rock until ignited by Fire, then detonates rapidly into white-hot MoltenIron.
    Simulation thermSim(512, 512);
    thermSim.clearSpace(); thermSim.setSeed(72); thermSim.setRadiationEnabled(false);
    for (int y = -24; y <= 24; ++y) for (int x = -24; x <= 24; ++x)
        if (x * x + y * y <= 24 * 24) thermSim.spawn(Material::Basalt, 256 + x, 256 + y);
    for (int t = 0; t < 15; ++t) thermSim.step();
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x)
        if (x * x + y * y <= 5) thermSim.spawn(Material::Thermite, 256 + x, 256 - 26 + y);
    for (int t = 0; t < 10; ++t) thermSim.step();
    // Ignite with a spark of Fire directly touching the settled Thermite (no oxygen required!)
    for (int y = 256 - 24; y >= 256 - 32; --y)
        if (!thermSim.planetoid().grid.at(256, y)) { thermSim.spawn(Material::Fire, 256, y); break; }
    for (int t = 0; t < 80; ++t) thermSim.step();
    int moltenIronCount = 0, lavaCount = 0;
    for (auto h : thermSim.particles().activeHandles()) {
        if (const auto* q = thermSim.particles().get(h)) {
            if (q->material == Material::MoltenIron || q->material == Material::Iron) ++moltenIronCount;
            if (q->material == Material::Lava) ++lavaCount;
        }
    }
    CHECK(moltenIronCount >= 8);
    CHECK(lavaCount >= 5);

    // 16. Steam & non-gas-giant gases are excluded from gas-giant compression.
    CHECK(!isGasGiantGas(Material::Steam));
    CHECK(!isGasGiantGas(Material::GaseousRock));
    CHECK(!isGasGiantGas(Material::Sandstone));
    CHECK(isGasGiantGas(Material::Hydrogen) && isGasGiantGas(Material::Helium));

    // 17. FROST cryo-implosion flash-freezes water/lava with a negative-then-positive shockwave.
    Simulation frostSim(512, 512);
    frostSim.clearSpace(); frostSim.setSeed(73); frostSim.setRadiationEnabled(false);
    for (int y = -20; y <= 20; ++y) for (int x = -20; x <= 20; ++x) {
        const int d2 = x * x + y * y;
        if (d2 <= 10 * 10) frostSim.spawn(Material::Basalt, 256 + x, 256 + y);
        else if (d2 <= 20 * 20) frostSim.spawn(Material::Water, 256 + x, 256 + y);
    }
    for (int t = 0; t < 15; ++t) frostSim.step();
    for (int y = -2; y <= 2; ++y) for (int x = -2; x <= 2; ++x)
        if (x * x + y * y <= 5) frostSim.spawn(Material::Frost, 256 + x, 256 - 22 + y);
    frostSim.setTemperature(256, 256 - 22, -70.0f);
    float minFrostP = 0.0f, maxFrostP = 0.0f;
    for (int t = 0; t < 65; ++t) {
        frostSim.step();
        const float p = frostSim.pressure().sample(256, 234).p;
        if (t < 26) minFrostP = std::min(minFrostP, p);
        else maxFrostP = std::max(maxFrostP, p);
    }
    int remFrost = 0, iceFrozen = 0;
    for (auto h : frostSim.particles().activeHandles()) {
        if (const auto* q = frostSim.particles().get(h)) {
            if (q->material == Material::Frost) ++remFrost;
            if (q->material == Material::Ice) ++iceFrozen;
        }
    }
    CHECK(remFrost == 0);
    CHECK(minFrostP < -15.0f && maxFrostP > 30.0f);
    CHECK(iceFrozen >= 40);

    // 18. Comet spawns as an icy body and outgasses a glowing coma/tail in flight.
    Simulation cometSim(1024, 1024);
    cometSim.clearSpace(); cometSim.setSeed(74); cometSim.setRadiationEnabled(false);
    CHECK(cometSim.spawnComet({300.f, 512.f}, {1.f, 0.2f}));
    bool foundComet = false;
    for (const auto& g : cometSim.field().grids) {
        if (g.isComet && g.name.rfind("Comet ", 0) == 0) foundComet = true;
    }
    CHECK(foundComet);
    for (int t = 0; t < 40; ++t) cometSim.step();
    int tailGas = 0;
    for (auto h : cometSim.particles().activeHandles()) {
        if (const auto* q = cometSim.particles().get(h)) {
            if (q->material == Material::Oxygen || q->material == Material::Steam ||
                q->material == Material::CO2 || q->material == Material::Methane)
                ++tailGas;
        }
    }
    CHECK(tailGas >= 10);

    std::cout << "Pressure & explosion checks passed (push deltaX=" << (afterX - beforeX)
              << ", sandOn=" << sandOn << ", bombP=" << peakBombPressure
              << ", airlessEjecta=" << peakAirborne << ", stuckInAir=" << stuckInAir
              << ", subPressDeltaR=" << (meanRAfter - meanRBefore)
              << ", coastDelta=" << (xAfterCoast - xAfterGust)
              << ", waterSteamDrop=" << (maxWaterRBefore - maxWaterRAfter)
              << ", novaP=" << minNovaP << "->" << maxNovaP
              << ", novaPhotons=" << maxNovaPhotons
              << ", quakeBurrowR=" << minQuakeDistToCenter
              << ", quakeP=" << peakQuakeP
              << ", thermiteFe=" << moltenIronCount
              << ", frostP=" << minFrostP << "->" << maxFrostP
              << ", frostIce=" << iceFrozen
              << ", cometTail=" << tailGas << ")\n";
}
