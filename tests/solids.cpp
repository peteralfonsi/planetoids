#include "Simulation.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>
#include <unordered_set>

#define CHECK(cond) do { if (!(cond)) throw std::runtime_error("Check failed: " #cond); } while (0)

int main() {
    using namespace sim;

    // 1. Mixed-material welding & MaxSolidClusterSize (512) cap.
    {
        Simulation s(640, 128);
        s.seedCenter();
        // Paint a 550-pixel fused bar (mixed Basalt + Soil + Olivine)
        for (int i = 0; i < 550; ++i) {
            const Material m = (i % 3 == 0) ? Material::Basalt : (i % 3 == 1 ? Material::Soil : Material::Olivine);
            CHECK(s.spawnFused(m, 40 + i, 60));
        }
        CHECK(s.solidClusterCount() == 2); // capped at 512 + 38
    }

    // 2. Balanced overhang (T-shaped tree) rests stably on a planet without crumbling.
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Flat Adamantite floor below the tree (above center at 128,128 -> gravity pulls +Y)
        for (int x = 110; x <= 146; ++x) s.spawn(Material::Adamantite, x, 90);
        // Trunk: 3 wide x 6 tall resting on y=89..84, centered at x=128
        for (int y = 84; y <= 89; ++y)
            for (int x = 127; x <= 129; ++x) s.spawnFused(Material::Soil, x, y);
        // Wide overhanging canopy: 11 wide x 3 tall (x=123..133, y=81..83)
        for (int y = 81; y <= 83; ++y)
            for (int x = 123; x <= 133; ++x) s.spawnFused(Material::Olivine, x, y);
        CHECK(s.solidClusterCount() == 1);
        for (int t = 0; t < 50; ++t) s.step();
        CHECK(s.solidClusterCount() == 1);
        // Overhanging canopy corner (123, 81) must still be intact and fused!
        const auto h = s.planetoid().grid.at(123, 81);
        CHECK(h != 0 && s.particles().get(h)->solidGroup != 0);
    }

    // 3. Coherent falling when ground underneath is removed.
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Spawn a 5x4 fused Basalt block suspended at y=60..63 above gravity center (128,128)
        for (int y = 60; y <= 63; ++y)
            for (int x = 126; x <= 130; ++x) s.spawnFused(Material::Basalt, x, y);
        CHECK(s.solidClusterCount() == 1);
        for (int t = 0; t < 40; ++t) s.step();
        CHECK(s.solidClusterCount() == 1);
        // Compute mean Y of fused pixels: must have fallen substantially toward y=128!
        double sumY = 0.0;
        int count = 0;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (p && p->solidGroup != 0) { sumY += p->y(); ++count; }
        }
        CHECK(count == 20);
        CHECK(sumY / count > 72.0);
    }

    // 4. Unbalanced tall overhang topples 90 degrees into open space!
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Ledge only on the left (x=115..124, y=90)
        for (int x = 115; x <= 124; ++x) s.spawn(Material::Adamantite, x, 90);
        // L-shaped overhang resting on x=123..124, with heavy arm extending right to x=131!
        for (int y = 84; y <= 89; ++y)
            for (int x = 123; x <= 124; ++x) s.spawnFused(Material::Basalt, x, y);
        for (int y = 84; y <= 86; ++y)
            for (int x = 125; x <= 131; ++x) s.spawnFused(Material::Basalt, x, y);
        CHECK(s.solidClusterCount() == 1);
        int maxYBefore = 89;
        for (int t = 0; t < 45; ++t) s.step();
        // The unbalanced overhang should have toppled/slid off the ledge below y=90!
        int maxYAfter = 0;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (p && p->solidGroup != 0) maxYAfter = std::max(maxYAfter, p->y());
        }
        CHECK(maxYAfter > maxYBefore + 2);
    }

    // 5. Pinned/wedged unbalanced overhang fractures cleanly into a separate falling chunk!
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Ledge on left (x=118..122, y=90), ceiling clamp (x=118..122, y=86),
        // back wall (x=117, y=86..90), and an upward tab at (119, 86) locked in a notch
        // plus a stopper at x=125 below so neither sliding right nor 90° toppling is possible!
        for (int x = 118; x <= 122; ++x) s.spawn(Material::Adamantite, x, 90);
        s.spawn(Material::Adamantite, 118, 86);
        s.spawn(Material::Adamantite, 120, 86);
        s.spawn(Material::Adamantite, 121, 86);
        s.spawn(Material::Adamantite, 122, 86);
        for (int y = 86; y <= 90; ++y) s.spawn(Material::Adamantite, 117, y);
        for (int y = 92; y <= 104; ++y) s.spawn(Material::Adamantite, 125, y);
        // Long horizontal cantilever beam (y=87..89, x=118..134) with a locking peg at (119, 86)
        s.spawnFused(Material::Sandstone, 119, 86);
        for (int y = 87; y <= 89; ++y)
            for (int x = 118; x <= 134; ++x) s.spawnFused(Material::Sandstone, x, y);
        CHECK(s.solidClusterCount() == 1);
        for (int t = 0; t < 20; ++t) s.step();
        CHECK(s.solidClusterCount() >= 2);
    }

    // 6. Cutting the middle of a fused bridge splits it into 2 independent clusters.
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int x = 115; x <= 141; ++x) s.spawn(Material::Adamantite, x, 90);
        for (int y = 87; y <= 89; ++y)
            for (int x = 120; x <= 136; ++x) s.spawnFused(Material::Basalt, x, y);
        CHECK(s.solidClusterCount() == 1);
        for (int y = 87; y <= 89; ++y) s.eraseAt(128, y);
        s.step();
        CHECK(s.solidClusterCount() == 2);
    }

    // 7. Explosion (Bomb) shatters/fractures a fused Glass structure.
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int x = 115; x <= 141; ++x) s.spawn(Material::Adamantite, x, 90);
        for (int y = 84; y <= 89; ++y)
            for (int x = 123; x <= 133; ++x) s.spawnFused(Material::Glass, x, y);
        const int totalBefore = 6 * 11;
        CHECK(s.solidClusterCount() == 1);
        // Detonate a small Bomb cluster right beside the Glass wall!
        for (int y = 85; y <= 87; ++y)
            for (int x = 120; x <= 122; ++x) s.spawn(Material::Bomb, x, y);
        for (int t = 0; t < 25; ++t) s.step();
        int fusedAfter = 0, looseGlassAfter = 0;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (!p || p->material != Material::Glass) continue;
            if (p->solidGroup != 0) ++fusedAfter;
            else ++looseGlassAfter;
        }
        CHECK(looseGlassAfter > 0 || s.solidClusterCount() >= 2);
        CHECK(fusedAfter < totalBefore);
    }

    // 8. Tall lopsided tower on FLAT ground (with gas atmosphere) genuinely topples 90° onto its side!
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int x = 105; x <= 155; ++x) s.spawn(Material::Adamantite, x, 90);
        // Surround with Oxygen gas atmosphere to verify gas doesn't block toppling
        for (int y = 70; y <= 89; ++y)
            for (int x = 115; x <= 145; ++x)
                if ((x + y) % 3 == 0) s.spawn(Material::Oxygen, x, y);
        // Tall lopsided L-tower: 2-wide x 10-tall trunk (x=126..127, y=80..89), heavy top arm (x=128..133, y=80..82)
        for (int y = 80; y <= 89; ++y)
            for (int x = 126; x <= 127; ++x) { s.eraseAt(x, y); s.spawnFused(Material::Basalt, x, y); }
        for (int y = 80; y <= 82; ++y)
            for (int x = 128; x <= 133; ++x) { s.eraseAt(x, y); s.spawnFused(Material::Basalt, x, y); }
        CHECK(s.solidClusterCount() == 1);
        for (int t = 0; t < 25; ++t) s.step();
        // After a 90° topple onto its right side, the horizontal span must be wider than the vertical span!
        int minX = 999, maxX = 0, minY = 999, maxY = 0;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (p && p->solidGroup != 0) {
                minX = std::min(minX, p->x()); maxX = std::max(maxX, p->x());
                minY = std::min(minY, p->y()); maxY = std::max(maxY, p->y());
            }
        }
        CHECK((maxX - minX) > (maxY - minY));
    }

    // 9. Large unsupported multi-cluster fused blob (e.g. >350 px Gold circle split into
    //    interlocking 128-px stripes) falls cleanly toward gravity without deadlocking in mid-air!
    {
        Simulation s(256, 256);
        s.seedCenter();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Paint a radius-11 circle (~377 px) below center (128, 128) at (128, 195) -> gravity pulls -Y!
        for (int y = -11; y <= 11; ++y)
            for (int x = -11; x <= 11; ++x)
                if (x * x + y * y <= 11 * 11) s.spawnFused(Material::Gold, 128 + x, 195 + y);
        CHECK(s.solidClusterCount() >= 1);
        for (int t = 0; t < 45; ++t) s.step();
        double sumY = 0.0;
        int count = 0;
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (p && p->solidGroup != 0) { sumY += p->y(); ++count; }
        }
        CHECK(count > 300);
        CHECK(sumY / count < 180.0); // Fell upward > 15 px toward (128, 128) instead of freezing!
    }

    // 10. Current explosives cannot be fused, and painting fused solids over gas displaces the gas.
    {
        Simulation s(128, 128);
        s.seedCenter();
        CHECK(s.spawnFused(Material::Bomb, 60, 40));
        CHECK(s.spawnFused(Material::Nova, 62, 40));
        CHECK(s.spawnFused(Material::Quake, 64, 40));
        CHECK(s.spawnFused(Material::Frost, 68, 40));
        CHECK(s.solidClusterCount() == 0);
        // Fire-ignited Thermite IS now fuseable!
        CHECK(s.spawnFused(Material::Thermite, 66, 40));
        CHECK(s.solidClusterCount() == 1);
        // Paint fused Basalt right on top of an Oxygen pixel -> gas displaced, Basalt fused!
        CHECK(s.spawn(Material::Oxygen, 70, 40));
        CHECK(s.spawnFused(Material::Basalt, 70, 40));
        const auto* p = s.particles().get(s.planetoid().grid.at(70, 40));
        CHECK(p && p->material == Material::Basalt && p->solidGroup != 0);
        // Displaced Oxygen should still exist nearby!
        int foundO2 = 0;
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx)
                if (const auto* q = s.particles().get(s.planetoid().grid.at(70 + dx, 40 + dy)); q && q->material == Material::Oxygen)
                    ++foundO2;
        CHECK(foundO2 == 1);
    }

    // 11. Multiple self-gravitating irregular fused chunks in space coalesce and settle without 1-px oscillation!
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Spawn 4 irregular dense Iron fused chunks near (128,128) so they self-gravitate together
        auto placeBlob = [&](int cx, int cy, int w, int h) {
            for (int dy = 0; dy < h; ++dy)
                for (int dx = 0; dx < w; ++dx)
                    if ((dx + dy) % 5 != 0) s.spawnFused(Material::Iron, cx + dx, cy + dy);
        };
        placeBlob(112, 118, 8, 7);
        placeBlob(132, 116, 7, 8);
        placeBlob(116, 134, 9, 6);
        placeBlob(134, 132, 7, 7);
        for (int t = 0; t < 220; ++t) s.step();
        // Measure total pixel displacement over the final 30 ticks: must be settled (near-zero motion)!
        std::vector<std::pair<ParticleHandle, Cell>> posBefore;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->solidGroup != 0)
                posBefore.push_back({h, {p->x(), p->y()}});
        }
        int movedTicks = 0;
        for (int t = 0; t < 30; ++t) {
            s.step();
            bool anyMoved = false;
            for (auto& [h, c] : posBefore) {
                if (const auto* p = s.particles().get(h)) {
                    if (p->x() != c.x || p->y() != c.y) { anyMoved = true; c = {p->x(), p->y()}; }
                }
            }
            if (anyMoved) ++movedTicks;
        }
        CHECK(movedTicks <= 3); // Settled cleanly without perpetual 1-px oscillation!
    }

    // 12. Manual spawnBoulder and spawnCrystal tools (custom & random materials, radial orientation).
    {
        Simulation s(256, 256);
        s.seedCenter();
        CHECK(s.spawnBoulder(128, 70, Material::Gold, 4));
        CHECK(s.spawnBoulder(150, 70, Material{}, 3));
        CHECK(s.spawnCrystal(128, 90, Material::Ice, 10));
        CHECK(s.spawnCrystal(155, 90, Material{}, 8));
        CHECK(s.solidClusterCount() >= 4);
        int goldFused = 0, iceFused = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->solidGroup != 0) {
                if (p->material == Material::Gold) ++goldFused;
                if (p->material == Material::Ice) ++iceFused;
            }
        }
        CHECK(goldFused >= 20 && iceFused >= 15);
    }

    // 13. Underground circle erasure across 8x8 tile seams wakes and collapses overhanging powder cleanly.
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Build a solid sandstone planetoid of radius 36 at (128, 128)
        for (int dy = -36; dy <= 36; ++dy)
            for (int dx = -36; dx <= 36; ++dx)
                if (dx * dx + dy * dy <= 36 * 36)
                    s.spawn(Material::Sandstone, 128 + dx, 128 + dy);
        // Settle completely so chunks sleep & settledPowder fast-path activates
        for (int t = 0; t < 160; ++t) s.step();
        // Erase a radius-10 underground circle at (128, 144) crossing 8x8 tile seams (y=136,144,152)
        for (int dy = -10; dy <= 10; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
                if (dx * dx + dy * dy <= 10 * 10)
                    s.eraseAt(128 + dx, 144 + dy);
        for (int t = 0; t < 140; ++t) s.step();
        // Verify the overhanging roof collapsed into the cavity rather than hanging along 8x8 tile seams
        int cavityCells = 0, filledCells = 0;
        for (int dy = -7; dy <= 7; ++dy) {
            for (int dx = -7; dx <= 7; ++dx) {
                if (dx * dx + dy * dy <= 7 * 7) {
                    ++cavityCells;
                    if (s.planetoid().grid.at(128 + dx, 144 + dy)) ++filledCells;
                }
            }
        }
        CHECK(filledCells * 10 >= cavityCells * 6); // >= 60% of interior cavity collapsed & filled
    }

    // 14. Moving moon with fused boulders & crystals keeps fused chunks owned and traveling with the moon (no lag/elongation).
    {
        Simulation s(512, 512);
        s.clearSpace();
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Create a moving gravicenter (simulating a moon starting in motion at scenario startup)
        const int cx = 140, cy = 256;
        s.spawn(Material::Grail, cx, cy);
        const auto railH = s.planetoid().grid.at(cx, cy);
        CHECK(s.configureSource(railH, 3000.0f, {700, 0})); // 0.700 px/tick rightward
        for (int dy = -22; dy <= 22; ++dy) {
            for (int dx = -22; dx <= 22; ++dx) {
                if ((dx != 0 || dy != 0) && dx * dx + dy * dy <= 22 * 22)
                    s.spawn(Material::Sandstone, cx + dx, cy + dy);
            }
        }
        // Place fused boulders & crystals on both trailing (left) and leading (right) sides BEFORE stepping
        CHECK(s.spawnBoulder(cx - 18, cy, Material::Granite, 4));
        CHECK(s.spawnBoulder(cx + 18, cy, Material::Basalt, 4));
        CHECK(s.spawnCrystal(cx - 16, cy - 12, Material::Quartz, 10));
        CHECK(s.spawnCrystal(cx + 16, cy + 12, Material::Quartz, 10));
        for (int t = 0; t < 80; ++t) s.step();
        // Moon should have moved ~50+ px rightward, and ALL fused chunks must have traveled with it (zero lag!)
        const auto* railP = s.particles().get(railH);
        CHECK(railP != nullptr);
        const int newCx = railP->x();
        const int newCy = railP->y();
        CHECK(newCx >= cx + 40);
        int fusedCount = 0;
        float maxDistFromMoon = 0.0f;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->solidGroup != 0) {
                ++fusedCount;
                const float d = std::hypot(float(p->x() - newCx), float(p->y() - newCy));
                maxDistFromMoon = std::max(maxDistFromMoon, d);
                CHECK(p->owner >= 0); // Must be owned by the moving moon, not stuck in free layer (-1)
            }
        }
        CHECK(fusedCount >= 50);
        CHECK(maxDistFromMoon <= 38.0f); // No lagging/stretched fused tail left behind!
    }

    // 15. Dropping a large fused overhang onto a contacting/translating planetoid does not crash with Invalid contact rebase.
    {
        Simulation s(512, 512);
        s.clearSpace();
        s.setSeed(202);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int dy = -26; dy <= 26; ++dy)
            for (int dx = -26; dx <= 26; ++dx)
                if (dx * dx + dy * dy <= 26 * 26)
                    s.spawn(Material::Basalt, 256 + dx, 256 + dy);
        for (int t = 0; t < 20; ++t) s.step();
        // Drop a wide asymmetric fused overhang right onto the planetoid rim
        for (int y = 0; y < 5; ++y)
            for (int x = -14; x <= 14; ++x)
                s.spawnFused(Material::Granite, 256 + x, 256 - 33 + y);
        // Also place a small moving body nearby to force contact translation rebases
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 12 * 12)
                    s.spawn(Material::Sandstone, 256 + 44 + dx, 256 + dy);
        for (int t = 0; t < 160; ++t) s.step();
        CHECK(s.particleCount() > 1000);
    }

    // 16. Unsupported fused boulder in weak outer gravity never sleeps hovering in mid-air; it falls to the planet.
    {
        Simulation s(1024, 1024);
        s.clearSpace();
        s.setSeed(203);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int dy = -26; dy <= 26; ++dy)
            for (int dx = -26; dx <= 26; ++dx)
                if (dx * dx + dy * dy <= 26 * 26)
                    s.spawn(Material::Basalt, 512 + dx, 512 + dy);
        for (int t = 0; t < 15; ++t) s.step();
        CHECK(s.field().grids.size() == 1);
        const int startX = 512 + int(s.field().grids.front().inner()) + 28; // just outside inner radius!
        CHECK(s.spawnBoulder(startX, 512, Material::Granite, 4));
        for (int t = 0; t < 360; ++t) s.step();
        float maxBoulderDist = 0.0f;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->solidGroup != 0)
                maxBoulderDist = std::max(maxBoulderDist, std::hypot(float(p->x() - 512), float(p->y() - 512)));
        }
        CHECK(maxBoulderDist < float(startX - 512) - 15.0f); // Pulled continuously inward, NOT frozen hovering!
    }

    // 17. placePlanetoid() gives rolled moons nonzero orbital velocity instead of dropping them straight down.
    {
        Simulation s(4096, 4096);
        s.clearSpace();
        s.setRadiationEnabled(false);
        bool sawOrbitingMoon = false;
        for (std::uint32_t seed = 1; seed <= 40 && !sawOrbitingMoon; ++seed) {
            s.clearSpace();
            s.setSeed(seed);
            if (!s.placePlanetoid(2048, 2048)) continue;
            if (s.field().grids.size() >= 2) {
                for (const auto& g : s.field().grids) {
                    if (g.orbitPrimary != 0) {
                        const float spd = std::hypot(g.impulse.x, g.impulse.y);
                        CHECK(spd > 0.05f);
                        sawOrbitingMoon = true;
                    }
                }
                CHECK(sawOrbitingMoon);
            }
        }
        CHECK(sawOrbitingMoon);
    }

    // 18. Fuzz test: random configurations of 2-6 heavy fused chunks under self-gravity
    //     must settle cleanly without persistent jostling, vibrating, or oscillating!
    {
        static constexpr Material HeavyMats[] = {
            Material::Iron, Material::Osmium, Material::Granite, Material::Basalt, Material::Gold, Material::Lead
        };
        for (int trial = 0; trial < 20; ++trial) {
            Simulation s(256, 256);
            s.clearSpace();
            s.setSeed(5000U + static_cast<std::uint32_t>(trial) * 97U);
            s.setRadiationEnabled(false);
            s.setHeatConductivityScale(0.0);

            std::uint32_t rng = 0xCAFE0001U + static_cast<std::uint32_t>(trial) * 2654435761U;
            auto nextR = [&]() -> std::uint32_t {
                rng ^= rng << 13; rng ^= rng >> 17; rng ^= rng << 5;
                return rng;
            };

            const int numChunks = 2 + int(nextR() % 5U); // 2..6 fused chunks
            // Spawn chunks at varied angles/distances around (128, 128) so they clump & form a gravicenter!
            for (int k = 0; k < numChunks; ++k) {
                const float ang = (6.2831853f * float(k) / float(numChunks)) + float(int(nextR() % 40U) - 20) * 0.01f;
                const float rad = (trial % 3 == 0) ? float(6 + int(nextR() % 8U)) : float(9 + int(nextR() % 14U));
                const int cx = 128 + int(std::lround(std::cos(ang) * rad));
                const int cy = 128 + int(std::lround(std::sin(ang) * rad));
                const int rx = 3 + int(nextR() % 4U); // 3..6
                const int ry = 3 + int(nextR() % 4U);
                const Material mat = HeavyMats[nextR() % std::size(HeavyMats)];
                for (int dy = -ry; dy <= ry; ++dy) {
                    for (int dx = -rx; dx <= rx; ++dx) {
                        if ((dx * dx * ry * ry + dy * dy * rx * rx) > rx * rx * ry * ry) continue;
                        const int px = cx + dx, py = cy + dy;
                        if (s.planetoid().grid.inBounds(px, py) && !s.planetoid().grid.at(px, py)) {
                            s.spawnFused(mat, px, py);
                        }
                    }
                }
            }
            // Optionally add a small loose rubble patch on half the trials
            if (trial % 2 == 1) {
                for (int dy = -4; dy <= 4; ++dy)
                    for (int dx = -4; dx <= 4; ++dx)
                        if (dx * dx + dy * dy <= 16 && !s.planetoid().grid.at(128 + dx, 128 + dy))
                            s.spawn(Material::Basalt, 128 + dx, 128 + dy);
            }

            // Let the configuration fall together and settle (300 ticks)
            for (int t = 0; t < 300; ++t) s.step();

            // Monitor per-cluster CoM relative to body center (or world center) for 120 ticks
            struct Track {
                float startX = 0, startY = 0;
                float prevX = 0, prevY = 0;
                float prevDx = 0, prevDy = 0;
                float pathLen = 0;
                int reversals = 0;
                bool init = false;
            };
            std::unordered_map<std::uint32_t, Track> tracks;

            for (int t = 0; t < 120; ++t) {
                s.step();
                // Compute CoM of each active solidGroup
                struct Accum { float sx = 0, sy = 0; int n = 0; };
                std::unordered_map<std::uint32_t, Accum> coms;
                for (auto h : s.particles().activeHandles()) {
                    const auto* p = s.particles().get(h);
                    if (!p || p->solidGroup == 0) continue;
                    auto& a = coms[p->solidGroup];
                    a.sx += float(p->x());
                    a.sy += float(p->y());
                    ++a.n;
                }
                for (const auto& [gid, a] : coms) {
                    const float mx = a.sx / float(a.n), my = a.sy / float(a.n);
                    auto& tr = tracks[gid];
                    if (!tr.init) {
                        tr.startX = tr.prevX = mx;
                        tr.startY = tr.prevY = my;
                        tr.init = true;
                        continue;
                    }
                    const float ddx = mx - tr.prevX, ddy = my - tr.prevY;
                    const float stepD = std::hypot(ddx, ddy);
                    if (stepD > 0.05f) {
                        tr.pathLen += stepD;
                        if ((tr.prevDx != 0.0f || tr.prevDy != 0.0f) &&
                            (ddx * tr.prevDx + ddy * tr.prevDy < -0.05f)) {
                            ++tr.reversals;
                        }
                        tr.prevDx = ddx;
                        tr.prevDy = ddy;
                    }
                    tr.prevX = mx;
                    tr.prevY = my;
                }
            }

            // Assert no cluster is persistently jostling/oscillating in place!
            for (const auto& [gid, tr] : tracks) {
                if (!tr.init) continue;
                const float netDisp = std::hypot(tr.prevX - tr.startX, tr.prevY - tr.startY);
                if (tr.reversals > 3 || (tr.pathLen > 5.0f && tr.pathLen > netDisp * 2.5f + 3.0f)) {
                    std::cerr << "Fuzz trial " << trial << " gid=" << gid
                              << " reversals=" << tr.reversals
                              << " pathLen=" << tr.pathLen
                              << " netDisp=" << netDisp << "\n";
                    CHECK(false);
                }
            }
        }
    }

    std::cout << "All 18 fused solid checks passed!\n";
    return 0;
}
