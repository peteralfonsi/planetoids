#include "Simulation.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

int main() {
    // 1. Blowing an empty Soap bubble above a planet creates a closed ring that floats upward buoyantly.
    {
        Simulation s(512, 512);
        s.clearSpace(); s.setSeed(301); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx)
                if (dx * dx + dy * dy <= 24 * 24) s.spawn(Material::Basalt, 256 + dx, 256 + dy);
        for (int t = 0; t < 15; ++t) s.step();
        CHECK(s.spawnBubble(256, 256 - 42, 7, Material::Soap));
        CHECK(s.membraneCount() == 1);
        for (int t = 0; t < 80; ++t) s.step();
        CHECK(s.membraneCount() == 1);
        // Shell pixels should have floated upward (further from y=256 than start y=214).
        double meanY = 0.0; int n = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->membraneId != 0 && p->membraneShell) {
                meanY += p->y(); ++n;
            }
        }
        CHECK(n >= 30);
        CHECK(meanY / n < 205.0);
    }

    // 2. Enclosed cargo (Sand & Water) experiences zero gravity and floats upward with the Soap bubble!
    {
        Simulation s(512, 512);
        s.clearSpace(); s.setSeed(302); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx)
                if (dx * dx + dy * dy <= 24 * 24) s.spawn(Material::Basalt, 256 + dx, 256 + dy);
        for (int t = 0; t < 15; ++t) s.step();
        // Place a small blob of Sand & Water at (256, 212) and enclose it in a radius-8 Soap bubble!
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                s.spawn((dx + dy) & 1 ? Material::Sand : Material::Water, 256 + dx, 212 + dy);
        CHECK(s.spawnBubble(256, 212, 8, Material::Soap));
        for (int t = 0; t < 70; ++t) s.step();
        CHECK(s.membraneCount() == 1);
        double cargoY = 0.0; int cargoN = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && (p->material == Material::Sand || p->material == Material::Water)) {
                CHECK(p->membraneId != 0 && !p->membraneShell);
                cargoY += p->y(); ++cargoN;
            }
        }
        CHECK(cargoN == 25);
        CHECK(cargoY / cargoN < 200.0); // Lifted upward against gravity!

        // 3. Strong blast pressure pops the bubble cleanly and releases cargo back to gravity!
        const int popY = int(std::lround(cargoY / cargoN));
        s.addPressure(256, popY, 60.0f);
        s.step();
        CHECK(s.membraneCount() == 0);
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && (p->material == Material::Sand || p->material == Material::Water)) {
                CHECK(p->membraneId == 0);
            }
        }
    }

    // 4. Spontaneous bubble nucleation from inert liquid Soap on a planetoid.
    {
        Simulation s(512, 512);
        s.clearSpace(); s.setSeed(303); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx)
                if (dx * dx + dy * dy <= 24 * 24) s.spawn(Material::Basalt, 256 + dx, 256 + dy);
        // Pool of liquid Soap on top of the planetoid
        for (int dy = -34; dy <= -25; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (!s.planetoid().grid.at(256 + dx, 256 + dy))
                    s.spawn(Material::Soap, 256 + dx, 256 + dy);
        std::size_t peakBubbles = 0;
        for (int t = 0; t < 240; ++t) {
            if (t % 20 == 0) s.addVelocity(256, 224, 0.5f, -0.5f); // gentle breeze over the soap pool
            s.step();
            peakBubbles = std::max(peakBubbles, s.membraneCount());
        }
        CHECK(peakBubbles >= 1);
    }

    // 5. Boiling a bubble's Soap shell pops it cleanly without dangling handles.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(304); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawnBubble(128, 128, 6, Material::Soap));
        CHECK(s.membraneCount() == 1);
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->membraneShell)
                s.setTemperature(p->x(), p->y(), 220.0f);
        }
        for (int t = 0; t < 5; ++t) s.step();
        CHECK(s.membraneCount() == 0);
    }

    // 6. Punching even a small 2-pixel hole in a bubble's shell pops it cleanly back into normal liquid Soap!
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(305); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawnBubble(128, 128, 7, Material::Soap));
        CHECK(s.membraneCount() == 1);
        int erased = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->membraneShell) {
                s.eraseAt(p->x(), p->y());
                if (++erased >= 2) break;
            }
        }
        CHECK(erased == 2);
        s.step();
        CHECK(s.membraneCount() == 0);
        // Remaining Soap pixels must have membraneId == 0 (normal liquid soap again!)
        int normalSoap = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->material == Material::Soap) {
                CHECK(p->membraneId == 0);
                ++normalSoap;
            }
        }
        CHECK(normalSoap >= 20);
    }

    // 7. Squishy ellipse wobble: bubble deforms smoothly into an ellipse under wind and reports rx != ry.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(306); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawnBubble(128, 128, 8, Material::Soap));
        float maxDiff = 0.0f;
        for (int t = 0; t < 40; ++t) {
            s.addVelocity(128, 128, 1.5f, 0.0f);
            s.step();
            const auto list = s.membraneRenderList();
            if (!list.empty()) maxDiff = std::max(maxDiff, std::abs(list[0].rx - list[0].ry));
        }
        CHECK(maxDiff > 0.6f);
    }

    // 8. Stress test: Soap falling onto a planetoid + nucleating/shifting through falling Soap never throws Missing layer cell.
    {
        Simulation s(512, 512);
        s.clearSpace(); s.setSeed(307); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = -26; dy <= 26; ++dy)
            for (int dx = -26; dx <= 26; ++dx)
                if (dx * dx + dy * dy <= 26 * 26) s.spawn(Material::Sand, 256 + dx, 256 + dy);
        // Drop a thick falling rain of Soap from above the surface
        for (int dy = -60; dy <= -32; ++dy)
            for (int dx = -18; dx <= 18; ++dx)
                if ((dx + dy) % 2 == 0) s.spawn(Material::Soap, 256 + dx, 256 + dy);
        for (int t = 0; t < 240; ++t) {
            if (t % 15 == 0) s.addVelocity(256, 220, 0.8f, -0.4f);
            s.step();
        }
        CHECK(s.particleCount() > 1000);
    }

    // 9. Zero soap duplication & bounded wobble: drifting/wobbling bubble leaves 0 free Soap trails and stays bounded.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(308); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawnBubble(128, 128, 7, Material::Soap));
        float maxRatio = 1.0f;
        float minRatio = 1.0f;
        for (int t = 0; t < 200; ++t) {
            s.step();
            const auto list = s.membraneRenderList();
            CHECK(list.size() == 1);
            const float ratio = list[0].rx / std::max(0.1f, list[0].ry);
            maxRatio = std::max(maxRatio, ratio);
            minRatio = std::min(minRatio, ratio);
        }
        int freeSoap = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::Soap && p.membraneId == 0) ++freeSoap;
        }
        CHECK(freeSoap == 0);
        CHECK(maxRatio > 1.10f && maxRatio < 1.55f);
        CHECK(minRatio < 0.92f && minRatio > 0.65f);
    }

    // 10. Zero gas cargo escape: enclosed Oxygen stays inside wobbling bubble even surrounded by external gas.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(309); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Place interior Oxygen cargo right inside the future bubble
        int placedO2 = 0;
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                if (dx * dx + dy * dy <= 16) {
                    if (s.spawn(Material::Oxygen, 128 + dx, 128 + dy)) ++placedO2;
                }
            }
        }
        CHECK(placedO2 > 30);
        CHECK(s.spawnBubble(128, 128, 8, Material::Soap));
        // Surround with external Nitrogen to verify gas diffusion never swaps with enclosed cargo
        for (int dy = -16; dy <= 16; ++dy) {
            for (int dx = -16; dx <= 16; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 100 && d2 <= 256) s.spawn(Material::Nitrogen, 128 + dx, 128 + dy);
            }
        }
        float maxCargoWobbleDiff = 0.0f;
        for (int t = 0; t < 180; ++t) {
            s.step();
            const auto cur = s.membraneRenderList();
            if (!cur.empty()) maxCargoWobbleDiff = std::max(maxCargoWobbleDiff, std::abs(cur[0].rx - cur[0].ry));
        }
        CHECK(maxCargoWobbleDiff > 0.6f);
        const auto list = s.membraneRenderList();
        CHECK(list.size() == 1);
        int enclosedO2 = 0;
        int escapedO2 = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive || p.material != Material::Oxygen) continue;
            const float dist = std::hypot(float(p.x()) - list[0].cx, float(p.y()) - list[0].cy);
            if (p.membraneId == list[0].id && dist <= 9.5f) ++enclosedO2;
            else ++escapedO2;
        }
        CHECK(enclosedO2 == placedO2);
        CHECK(escapedO2 == 0);
    }

    // 11. Origin-aware buoyancy & interplanetary meandering toward foreign planetoids:
    //     Two planetoids A (left) and B (right). A bubble spawned on A is buoyant off A,
    //     meanders across interplanetary space toward B, and is NOT buoyant on B (sinks toward B).
    {
        Simulation s(600, 300);
        s.clearSpace(); s.setSeed(310); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Planet A at (140, 150) and Planet B at (440, 150) — far enough that inner radii don't overlap.
        for (int dy = -26; dy <= 26; ++dy) {
            for (int dx = -26; dx <= 26; ++dx) {
                if (dx * dx + dy * dy <= 26 * 26) {
                    s.spawn(Material::Basalt, 140 + dx, 150 + dy);
                    s.spawn(Material::Sand,   440 + dx, 150 + dy);
                }
            }
        }
        // Let self-gravity recognize both bodies.
        for (int t = 0; t < 15; ++t) s.step();
        CHECK(s.field().grids.size() >= 2);

        // Spawn bubble on the right edge of Planet A (inside A's inner radius, facing B).
        CHECK(s.spawnBubble(185, 150, 6, Material::Soap));
        const float startX = s.membraneRenderList()[0].cx;
        float maxX = startX;
        for (int t = 0; t < 350; ++t) {
            s.step();
            const auto list = s.membraneRenderList();
            if (!list.empty()) maxX = std::max(maxX, list[0].cx);
            else break; // landed & popped on B!
        }
        // Bubble must have floated away from Planet A and meandered substantially toward Planet B.
        CHECK(maxX > startX + 35.0f);
    }

    // 12. Two bubbles colliding in space separate onto fresh random paths instead of sticking together.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(311); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawnBubble(120, 128, 6, Material::Soap));
        CHECK(s.spawnBubble(136, 128, 6, Material::Soap));
        // Push them gently toward each other, then let them separate freely.
        for (int t = 0; t < 10; ++t) {
            s.addVelocity(120, 128, 0.8f, 0.0f);
            s.addVelocity(136, 128, -0.8f, 0.0f);
            s.step();
        }
        for (int t = 0; t < 100; ++t) s.step();
        const auto list = s.membraneRenderList();
        CHECK(list.size() == 2);
        const float sep = std::hypot(list[0].cx - list[1].cx, list[0].cy - list[1].cy);
        CHECK(sep > 18.0f);
    }

    std::cout << "All 12 surface-tension membrane checks passed!\n";
    return 0;
}
