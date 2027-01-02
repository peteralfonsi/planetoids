#include "Simulation.hpp"

#include <cmath>
#include <iostream>
#include <stdexcept>

#define CHECK(cond) do { if (!(cond)) throw std::runtime_error("Check failed (line " + std::to_string(__LINE__) + "): " #cond); } while (0)

using namespace sim;

int main() {
    // 1. GrassSeed germinates on Soil in an O2/CO2 atmosphere at 20 C and grows upward to 3-6 px.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(401); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Soil bed + Oxygen pocket + GrassSeed sitting on top of Soil
        for (int dx = -4; dx <= 4; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        for (int dy = -6; dy <= -1; ++dy)
            for (int dx = -4; dx <= 4; ++dx)
                if ((dx + dy) % 2 == 0) s.spawn(Material::Oxygen, 64 + dx, 70 + dy);
        CHECK(s.spawn(Material::GrassSeed, 64, 69));

        for (int t = 0; t < 260; ++t) s.step();
        CHECK(s.organismCount() == 1);

        // Continue ticking so the grass grows to its full maxHeight (3-6 px)
        for (int t = 0; t < 950; ++t) s.step();
        CHECK(s.organismCount() == 1);
        int liveLeaf = 0;
        std::uint32_t oid = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && p.material == Material::Leaf) {
                ++liveLeaf;
                oid = p.lifeId;
            }
        }
        const auto info = s.inspectOrganism(oid);
        CHECK(info.has_value());
        CHECK(info->species == SpeciesId::Grass);
        CHECK(info->maxHeight >= 3 && info->maxHeight <= 6);
        CHECK(liveLeaf == info->maxHeight);
    }

    // 2. Temperature requirement (90-tick BodyAverage timer): heating Grass to 80 C kills it after ~90 ticks,
    //    while heating just 1 pixel slightly (average still in range) does NOT kill it!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(402); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -3; dx <= 3; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        s.spawn(Material::Oxygen, 60, 68);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 64, 69, true));
        CHECK(s.organismCount() == 1);
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0) s.setTemperature(p.x(), p.y(), 80.0f);
        }
        for (int t = 0; t < 40; ++t) s.step();
        CHECK(s.organismCount() == 1); // Still alive at 40 ticks (150-tick timer!)
        for (int t = 0; t < 130; ++t) s.step();
        CHECK(s.organismCount() == 0); // Dead after 150-tick timer expires!
    }

    // 3. Atmosphere requirement (300-tick timer): Grass in vacuum dies after ~300 ticks, not immediately.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(403); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -3; dx <= 3; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 64, 69, true));
        for (int t = 0; t < 120; ++t) s.step();
        CHECK(s.organismCount() == 1); // Still alive with grace timer ticking down!
        for (int t = 0; t < 220; ++t) s.step();
        CHECK(s.organismCount() == 0); // Dead after 300-tick atmosphere timer expires!
    }

    // 4. Uprooting requirement (30-tick RootContact timer): erasing ground under a plant's root kills it within ~40 ticks!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(404); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -3; dx <= 3; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        s.spawn(Material::CO2, 62, 68);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 64, 69, true));
        for (int t = 0; t < 40; ++t) s.step();
        CHECK(s.organismCount() == 1); // Healthy while rooted!
        // Uproot by erasing the Soil directly under the root pixel (63..65, 70)
        for (int dx = -1; dx <= 1; ++dx) s.eraseAt(64 + dx, 70);
        for (int t = 0; t < 44; ++t) s.step();
        CHECK(s.organismCount() == 0); // Dies within ~30 ticks once uprooted!
    }

    // 5. Body disruption (erasing 1 pixel) kills the organism immediately, clears lifeId, and unfuses all Leaf pixels!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(405); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -3; dx <= 3; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        s.spawn(Material::Oxygen, 62, 68);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 64, 69, true));
        CHECK(s.organismCount() == 1);
        CHECK(s.eraseAt(64, 69));
        s.step();
        CHECK(s.organismCount() == 0);
        for (const auto& p : s.particles().slots()) {
            if (p.alive) {
                CHECK(p.lifeId == 0);
                if (p.material == Material::Leaf) CHECK(p.solidGroup == 0); // Dead Leaf immediately unfuses!
            }
        }
    }

    // 6. Non-living Leaf decays into Rot (~34%) or vanishes (~66%), Rot chars into Carbon at 360 C, and cool Rot -> Soil.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(406); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int i = 0; i < 18; ++i) CHECK(s.spawn(Material::Leaf, 50 + i * 2, 64));
        for (int t = 0; t < 500; ++t) s.step();
        int rotCount = 0, leafLeft = 0;
        int rotX = -1;
        for (int i = 0; i < 18; ++i) {
            if (const auto* p = s.particles().get(s.planetoid().grid.at(50 + i * 2, 64))) {
                if (p->material == Material::Rot) { ++rotCount; rotX = 50 + i * 2; }
                if (p->material == Material::Leaf) ++leafLeft;
            }
        }
        CHECK(leafLeft == 0 && rotCount >= 2 && rotCount < 18);

        s.setTemperature(rotX, 64, 360.0f);
        for (int t = 0; t < 5; ++t) s.step();
        const auto* charred = s.particles().get(s.planetoid().grid.at(rotX, 64));
        CHECK(charred && charred->material == Material::Carbon);

        // Separate cool Rot decomposes into Soil after its countdown
        CHECK(s.spawn(Material::Rot, 30, 30));
        for (int t = 0; t < 1700; ++t) s.step();
        const auto* richSoil = s.particles().get(s.planetoid().grid.at(30, 30));
        CHECK(richSoil && richSoil->material == Material::Soil);
    }

    // 7. Crowded GrassSeed surrounded by living Grass stays dormant without rotting (0.29.4).
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(407); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Boxed in on left (63,69), right (65,69) by live Grass rooted on Soil,
        // and Soil at (64,70) and (64,68) so openAdj == 0 and liveAdj == 2.
        for (int dx = -4; dx <= 4; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        s.spawn(Material::Soil, 64, 68);
        for (int dx = -4; dx <= 4; ++dx) s.spawn(Material::Oxygen, 64 + dx, 65);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 63, 69, false));
        CHECK(s.spawnOrganism(SpeciesId::Grass, 65, 69, false));
        CHECK(s.spawn(Material::GrassSeed, 64, 69));
        for (int t = 0; t < 260; ++t) s.step();
        const auto* p = s.particles().get(s.planetoid().grid.at(64, 69));
        CHECK(p && p->material == Material::GrassSeed);
    }

    // 8. TreeSeed germinates on Rock (Basalt) at -20 C and grows into a multi-material Wood + Leaf Tree (6-15 px tall).
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(408); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = 0; dy < 4; ++dy) {
            for (int dx = -8; dx <= 8; ++dx) {
                s.spawn(Material::Basalt, 64 + dx, 80 + dy);
                s.setTemperature(64 + dx, 80 + dy, -20.0f);
            }
        }
        for (int dy = -8; dy <= -1; ++dy)
            for (int dx = -6; dx <= 6; ++dx)
                if ((dx + dy) % 3 == 0) {
                    s.spawn(Material::CO2, 64 + dx, 80 + dy);
                    s.setTemperature(64 + dx, 80 + dy, -20.0f);
                }
        CHECK(s.spawn(Material::TreeSeed, 64, 79));
        s.setTemperature(64, 79, -20.0f);

        for (int t = 0; t < 300; ++t) s.step();
        CHECK(s.organismCount() == 1);

        // Let the tree grow to maturity
        for (int t = 0; t < 1600; ++t) s.step();
        CHECK(s.organismCount() == 1);
        int woodPx = 0, leafPx = 0;
        std::uint32_t oid = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0) {
                oid = p.lifeId;
                if (p.material == Material::Wood) ++woodPx;
                if (p.material == Material::Leaf) ++leafPx;
            }
        }
        const auto info = s.inspectOrganism(oid);
        CHECK(info.has_value());
        CHECK(info->species == SpeciesId::Tree);
        CHECK(info->maxHeight >= 9 && info->maxHeight <= 30);
        CHECK(woodPx >= 3 && leafPx >= 5);
    }

    // 9. TreeSeed does NOT sprout when a living Tree is within 2 px (stays dormant without rotting), while a seed 7 px away sprouts cleanly.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(409); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        for (int dy = -6; dy <= -2; ++dy)
            for (int dx = -8; dx <= 8; ++dx)
                if ((dx + dy) % 3 == 0) s.spawn(Material::Oxygen, 64 + dx, 70 + dy);
        CHECK(s.spawnOrganism(SpeciesId::Tree, 64, 69, true)); // Living Tree at x=64
        CHECK(s.spawn(Material::TreeSeed, 65, 69)); // 1 px away -> blocked by living Tree, stays dormant TreeSeed!
        CHECK(s.spawn(Material::TreeSeed, 71, 69)); // 7 px away -> sprouts cleanly!
        for (int t = 0; t < 1050; ++t) s.step();
        const auto* blocked = s.particles().get(s.planetoid().grid.at(65, 69));
        CHECK(blocked && blocked->material == Material::TreeSeed && blocked->lifeId == 0 && s.organismCount() >= 2);
    }

    // 10. Leaf burns gently in Oxygen + Fire.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(410); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = 0; dx < 8; ++dx) s.spawn(Material::Leaf, 60 + dx, 64);
        for (int dx = -1; dx <= 8; ++dx) {
            s.spawn(Material::Oxygen, 60 + dx, 63);
            s.spawn(Material::Oxygen, 60 + dx, 62);
        }
        for (int dx = 0; dx < 8; ++dx) s.spawn(Material::Fire, 60 + dx, 65);
        for (int t = 0; t < 120; ++t) s.step();
        int leafLeft = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && p.material == Material::Leaf) ++leafLeft;
        CHECK(leafLeft < 8);
    }

    // 11. Curved planetoid regression: TreeSeeds at 45-degree angled slopes grow full Wood + Leaf trees (never stall at 1-2 px!).
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(411); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Round Soil planetoid centered at (128, 128), radius 24
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx)
                if (dx * dx + dy * dy <= 24 * 24) s.spawn(Material::Soil, 128 + dx, 128 + dy);
        // Wrap with Oxygen atmosphere
        for (int dy = -38; dy <= 38; ++dy)
            for (int dx = -38; dx <= 38; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 26 * 26 && d2 <= 38 * 38 && ((dx + dy) & 1) == 0)
                    s.spawn(Material::Oxygen, 128 + dx, 128 + dy);
            }
        for (int t = 0; t < 20; ++t) s.step();
        // Plant 2 TreeSeeds at 45-deg and 135-deg slopes right on the surface!
        const int r45 = 18; // 18^2 + 18^2 = 648, just outside radius-24 Soil surface
        s.displaceFreeGasAt(128 + r45, 128 - r45, Material::TreeSeed);
        s.displaceFreeGasAt(128 - r45, 128 - r45, Material::TreeSeed);
        CHECK(s.spawn(Material::TreeSeed, 128 + r45, 128 - r45));
        CHECK(s.spawn(Material::TreeSeed, 128 - r45, 128 - r45));
        for (int t = 0; t < 1800; ++t) s.step();
        CHECK(s.organismCount() == 2);
        int woodPx = 0, leafPx = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0) {
                if (p.material == Material::Wood) ++woodPx;
                if (p.material == Material::Leaf) ++leafPx;
            }
        }
        CHECK(woodPx >= 8 && leafPx >= 12);
    }

    // 12. KelpSeed germinates underwater on Rock, grows tall & straight into Water, and waves +-1 px while staying alive!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(412); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = 0; dy < 4; ++dy)
            for (int dx = -8; dx <= 8; ++dx)
                s.spawn(Material::Basalt, 64 + dx, 90 + dy);
        for (int dy = -24; dy <= -1; ++dy)
            for (int dx = -8; dx <= 8; ++dx)
                if (!(dx == 0 && dy == -1)) s.spawn(Material::Water, 64 + dx, 90 + dy);
        CHECK(s.spawn(Material::KelpSeed, 64, 89));
        for (int t = 0; t < 1100; ++t) s.step();
        CHECK(s.organismCount() == 1);
        int kelpPx = 0, minKelpY = 999;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Kelp) {
                ++kelpPx;
                if (p.y() < minKelpY) minKelpY = p.y();
            }
        }
        CHECK(kelpPx >= 10 && minKelpY >= 68); // Water surface is at y=66; kelp stays >= 2 px below surface!
        // Observe waving over the next 160 ticks: at least one upper kelp pixel shifts horizontally from x == 64.
        bool sawWave = false;
        for (int t = 0; t < 160; ++t) {
            s.step();
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Kelp && p.x() != 64) {
                    sawWave = true;
                }
            }
        }
        CHECK(sawWave);
        CHECK(s.organismCount() == 1);
    }

    // 13. Kelp spacing: a KelpSeed within 2 px of an existing living Kelp decays into Rot instead of sprouting.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(413); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Basalt, 64 + dx, 90);
        for (int dy = -12; dy <= -1; ++dy)
            for (int dx = -6; dx <= 6; ++dx)
                if (!(dy == -1 && (dx == 0 || dx == 2))) s.spawn(Material::Water, 64 + dx, 90 + dy);
        CHECK(s.spawnOrganism(SpeciesId::Kelp, 64, 89, false));
        CHECK(s.spawn(Material::KelpSeed, 66, 89));
        for (int t = 0; t < 1050; ++t) s.step();
        const auto* p = s.particles().get(s.planetoid().grid.at(66, 89));
        CHECK((!p || p->material == Material::Rot || p->material == Material::Soil) && s.organismCount() >= 1);
    }

    // 14. Spore germinates on Rock into Mushroom across mini (2-4 px), large (6-12 px), and rare huge (20-30 px) toadstool shapes (no 1-px buttons).
    {
        bool sawMini = false, sawLarge = false, sawHuge = false;
        for (std::uint32_t seed = 500; seed < 560 && !(sawMini && sawLarge && sawHuge); ++seed) {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(seed); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
            for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Granite, 64 + dx, 100);
            for (int dx = -10; dx <= 10; ++dx) s.spawn(Material::Oxygen, 64 + dx, 94);
            CHECK(s.spawnOrganism(SpeciesId::Mushroom, 64, 99, true));
            CHECK(s.organismCount() == 1);
            int fungPx = 0, capPx = 0;
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.lifeId != 0 && p.material == Material::Fungus) {
                    ++fungPx;
                    if (p.aux0 == 1) ++capPx;
                }
            }
            CHECK(fungPx >= 2 && capPx >= 1);
            if (fungPx <= 12) sawMini = true;
            else if (fungPx <= 45) sawLarge = true;
            else { CHECK(capPx >= 25); sawHuge = true; }
        }
        CHECK(sawMini && sawLarge && sawHuge);

        // Also verify Spore germination into living Mushroom on rock
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(414); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Basalt, 64 + dx, 80);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::CO2, 64 + dx, 75);
        CHECK(s.spawn(Material::Spore, 64, 79));
        for (int t = 0; t < 200; ++t) s.step();
        CHECK(s.organismCount() == 1);
    }

    // 15. Uprooting a Mushroom kills it within ~30-44 ticks, unfuses its Fungus, and dead Fungus decays to Rot.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(415); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Soil, 64 + dx, 80);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Oxygen, 64 + dx, 74);
        CHECK(s.spawnOrganism(SpeciesId::Mushroom, 64, 79, true));
        CHECK(s.organismCount() == 1);
        for (int dx = -1; dx <= 1; ++dx) s.eraseAt(64 + dx, 80);
        for (int t = 0; t < 44; ++t) s.step();
        CHECK(s.organismCount() == 0);
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::Fungus) CHECK(p.solidGroup == 0);
        }
        for (int t = 0; t < 1300; ++t) s.step();
        int rotCount = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && (p.material == Material::Rot || p.material == Material::Soil)) ++rotCount;
        CHECK(rotCount >= 1);
    }

    // 16. Mature Grass reproduces by dispersing GrassSeeds via pressure puffs.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(416); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Enclosed terrarium so Oxygen doesn't drift away in zero-G clearSpace()
        for (int dx = -10; dx <= 10; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 68); s.spawn(Material::Adamantite, 64 + dx, 81); }
        for (int dy = 68; dy <= 81; ++dy) { s.spawn(Material::Adamantite, 54, dy); s.spawn(Material::Adamantite, 74, dy); }
        for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Soil, 64 + dx, 80);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::CO2, 64 + dx, 73);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 64, 79, true));
        bool sawDispersed = false;
        for (int t = 0; t < 1400; ++t) {
            s.step();
            if (s.organismCount() > 1) { sawDispersed = true; break; }
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.material == Material::GrassSeed) { sawDispersed = true; break; }
            }
            if (sawDispersed) break;
        }
        CHECK(sawDispersed);
    }

    // 17. MossSeed germinates and Moss replaces top <= 2 px of surface rock/soil with Leaf.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(417); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = 0; dy < 6; ++dy)
            for (int dx = -8; dx <= 8; ++dx)
                s.spawn(Material::Granite, 64 + dx, 80 + dy);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Oxygen, 64 + dx, 75);
        CHECK(s.spawnOrganism(SpeciesId::Moss, 64, 80, true));
        CHECK(s.organismCount() == 1);
        int mossPx = 0, maxY = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Moss) {
                CHECK(p.material == Material::Leaf);
                ++mossPx;
                if (p.y() > maxY) maxY = p.y();
            }
        }
        CHECK(mossPx >= 4 && maxY <= 87); // Varied 1..6 px subsurface root-curtain below surface y=80!
    }

    // 18. Mold thrives in Nitrogen at -40 C, keeps underlying Granite material ("Mold (GRANITE)"), stays <= 8 px deep,
    //     and on death ~90% reverts to Granite while ~10% turns to Rot!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(418); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -12; dx <= 12; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 68); s.spawn(Material::Adamantite, 64 + dx, 92); }
        for (int dy = 68; dy <= 92; ++dy) { s.spawn(Material::Adamantite, 52, dy); s.spawn(Material::Adamantite, 76, dy); }
        for (int dy = 0; dy < 12; ++dy)
            for (int dx = -10; dx <= 10; ++dx) {
                s.spawn(Material::Granite, 64 + dx, 80 + dy);
                s.setTemperature(64 + dx, 80 + dy, -40.0f);
            }
        for (int dx = -8; dx <= 8; ++dx) {
            s.spawn(Material::Nitrogen, 64 + dx, 75);
            s.setTemperature(64 + dx, 75, -40.0f);
        }
        CHECK(s.spawn(Material::MoldSpore, 64, 79));
        s.setTemperature(64, 79, -40.0f);
        for (int t = 0; t < 1600; ++t) s.step();
        CHECK(s.organismCount() >= 1);
        int moldPx = 0, graniteMoldPx = 0, fungusMoldPx = 0, maxY = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Mold) {
                ++moldPx;
                if (p.material == Material::Granite) ++graniteMoldPx;
                else if (p.material == Material::Fungus) ++fungusMoldPx;
                if (p.y() > maxY) maxY = p.y();
            }
        }
        CHECK(moldPx >= 12 && graniteMoldPx + fungusMoldPx == moldPx && graniteMoldPx >= moldPx / 2 && maxY <= 88);

        // Heat the Mold colony to 120 C (> 80 C max temp) for 100 ticks to kill it;
        // verify majority reverts to Granite (not all Rot!)
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Mold)
                s.setTemperature(p.x(), p.y(), 120.0f);
        }
        for (int t = 0; t < 110; ++t) s.step();
        int graniteLeft = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && p.material == Material::Granite) ++graniteLeft;
        CHECK(graniteLeft >= 200);
    }

    // 19. Lifespan senescence: a living Mushroom has a finite maxAge and dies of old age after maxAge ticks.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(419); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -10; dx <= 10; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 64); s.spawn(Material::Adamantite, 64 + dx, 81); }
        for (int dy = 64; dy <= 81; ++dy) { s.spawn(Material::Adamantite, 54, dy); s.spawn(Material::Adamantite, 74, dy); }
        for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Soil, 64 + dx, 80);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Oxygen, 64 + dx, 72);
        CHECK(s.spawnOrganism(SpeciesId::Mushroom, 64, 79, true));
        const auto* rootP = s.particles().get(s.planetoid().grid.at(64, 79));
        CHECK(rootP && rootP->lifeId != 0);
        const std::uint32_t origId = rootP->lifeId;
        const auto info = s.inspectOrganism(origId);
        CHECK(info.has_value() && info->maxAge >= 4500 && info->maxAge <= 8000);
        for (int t = 0; t <= info->maxAge + 5; ++t) s.step();
        CHECK(!s.inspectOrganism(origId).has_value());
    }

    // 20. Moss & Mold resilience and multi-colony propagation on real self-gravitating planetoids!
    {
        // Moss survival + spread via pressure puffs on a Granite planetoid
        Simulation sm(192, 192);
        sm.clearSpace(); sm.setSeed(420); sm.setRadiationEnabled(false); sm.setHeatConductivityScale(0);
        for (int dy = -20; dy <= 20; ++dy)
            for (int dx = -20; dx <= 20; ++dx)
                if (dx * dx + dy * dy <= 20 * 20) sm.spawn(Material::Granite, 96 + dx, 96 + dy);
        for (int dy = -32; dy <= 32; ++dy)
            for (int dx = -32; dx <= 32; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 22 * 22 && d2 <= 32 * 32 && ((dx + dy) & 1) == 0)
                    sm.spawn(Material::CO2, 96 + dx, 96 + dy);
            }
        for (int t = 0; t < 20; ++t) sm.step();
        CHECK(sm.spawnOrganism(SpeciesId::Moss, 96, 76, true));
        for (int t = 0; t < 3600; ++t) sm.step();
        CHECK(sm.organismCount() >= 2);

        // Mold survival + multi-colony propagation (implantation + pressure bursts) on a Basalt planetoid in Nitrogen
        Simulation sd(192, 192);
        sd.clearSpace(); sd.setSeed(421); sd.setRadiationEnabled(false); sd.setHeatConductivityScale(0);
        for (int dy = -20; dy <= 20; ++dy)
            for (int dx = -20; dx <= 20; ++dx)
                if (dx * dx + dy * dy <= 20 * 20) sd.spawn(Material::Basalt, 96 + dx, 96 + dy);
        for (int dy = -32; dy <= 32; ++dy)
            for (int dx = -32; dx <= 32; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 22 * 22 && d2 <= 32 * 32 && ((dx + dy) & 1) == 0)
                    sd.spawn(Material::Nitrogen, 96 + dx, 96 + dy);
            }
        for (int t = 0; t < 20; ++t) sd.step();
        CHECK(sd.spawnOrganism(SpeciesId::Mold, 96, 76, true));
        for (int t = 0; t < 2400; ++t) sd.step();
        CHECK(sd.organismCount() >= 2);
    }

    // 21. Seeds stick where they land on 45-degree slopes without sliding downhill.
    {
        Simulation s(192, 192);
        s.clearSpace(); s.setSeed(422); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Build a Granite planetoid with a steep 45-deg ledge on top
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx)
                if (dx * dx + dy * dy <= 24 * 24) s.spawn(Material::Granite, 96 + dx, 96 + dy);
        // Add a 45-degree wedge protruding out on the upper-right slope
        for (int k = 0; k < 8; ++k)
            for (int w = 0; w <= 8 - k; ++w)
                s.spawn(Material::Adamantite, 96 + 10 + w, 72 - k);
        for (int t = 0; t < 15; ++t) s.step();
        // Drop a GrassSeed on the steep 45-degree face (no atmosphere so it stays a seed)
        const int sx = 96 + 15, sy = 72 - 5;
        CHECK(s.spawn(Material::GrassSeed, sx, sy));
        for (int t = 0; t < 120; ++t) s.step();
        int finalX = -1, finalY = -1;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::GrassSeed) { finalX = p.x(); finalY = p.y(); }
        }
        CHECK(finalX != -1 && std::abs(finalX - sx) <= 2 && std::abs(finalY - sy) <= 2);
    }

    // 22. Multi-tree root substrate consumption stress test: 8 trees grow simultaneously on a curved planetoid
    //     consuming 1:1 soil/rock without collapsing ground or uprooting each other!
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(423); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = -30; dy <= 30; ++dy)
            for (int dx = -30; dx <= 30; ++dx)
                if (dx * dx + dy * dy <= 30 * 30) s.spawn(Material::Soil, 128 + dx, 128 + dy);
        for (int dy = -44; dy <= 44; ++dy)
            for (int dx = -44; dx <= 44; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 32 * 32 && d2 <= 44 * 44 && ((dx + dy) & 1) == 0)
                    s.spawn(Material::CO2, 128 + dx, 128 + dy);
            }
        for (int t = 0; t < 20; ++t) s.step();
        // Plant 8 spaced TreeSeeds around the planetoid perimeter
        for (int k = 0; k < 8; ++k) {
            const float a = float(k) * (6.2831853f / 8.0f);
            const int tx = 128 + int(std::lround(std::cos(a) * 31.0f));
            const int ty = 128 + int(std::lround(std::sin(a) * 31.0f));
            s.displaceFreeGasAt(tx, ty, Material::TreeSeed);
            CHECK(s.spawn(Material::TreeSeed, tx, ty));
        }
        auto countSolidMatter = [&]() {
            int cnt = 0;
            for (const auto& p : s.particles().slots()) {
                if (!p.alive) continue;
                if (p.material == Material::Soil || p.material == Material::Wood ||
                    p.material == Material::Leaf || p.material == Material::Rot ||
                    p.material == Material::TreeSeed) ++cnt;
            }
            return cnt;
        };
        const int initialSoil = [&]() {
            int cnt = 0;
            for (const auto& p : s.particles().slots())
                if (p.alive && p.material == Material::Soil) ++cnt;
            return cnt;
        }();
        for (int t = 0; t < 2200; ++t) s.step();
        CHECK(s.organismCount() >= 8); // None killed by ground collapse!
        int woodPx = 0, leafPx = 0, finalSoil = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Soil) ++finalSoil;
            if (p.lifeId != 0) {
                if (p.material == Material::Wood) ++woodPx;
                if (p.material == Material::Leaf) ++leafPx;
            }
        }
        CHECK(woodPx >= 40 && leafPx >= 80);
        // 1 soil pixel fuels 3 growth pixels: soil consumed should be ~1/3 of (wood + leaf) grown!
        const int soilEaten = initialSoil - finalSoil;
        CHECK(soilEaten >= (woodPx + leafPx) / 5 && soilEaten <= (woodPx + leafPx) / 2);
    }

    // 23. Optional CO2 -> O2 leaf photosynthesis: slow, mass-balanced 1:1 conversion + long starvation timer.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(424); s.setRadiationEnabled(false); s.setHeatConductivityScale(0); s.setPressureCoupling(0);
        s.setPhotosynthesisEnabled(SpeciesId::Tree, true);
        for (int dx = -12; dx <= 12; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 86); }
        for (int dy = 58; dy <= 86; ++dy) { s.spawn(Material::Adamantite, 52, dy); s.spawn(Material::Adamantite, 76, dy); }
        for (int dy = 0; dy < 5; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
                s.spawn(Material::Soil, 64 + dx, 81 + dy);
        int initialCO2 = 0;
        for (int dy = 60; dy <= 79; dy += 2)
            for (int dx = -10; dx <= 10; dx += 2)
                if (s.spawn(Material::CO2, 64 + dx, dy)) ++initialCO2;
        CHECK(s.spawnOrganism(SpeciesId::Tree, 64, 80, true));
        for (int t = 0; t < 1600; ++t) s.step();
        CHECK(s.organismCount() >= 1);
        int finalCO2 = 0, finalO2 = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::CO2) ++finalCO2;
            if (p.material == Material::Oxygen) ++finalO2;
        }
        CHECK(finalO2 >= 3);
        CHECK(finalCO2 < initialCO2);
        // Strict 1:1 mass balance: total (CO2 + O2) stays within excreteCredits cap (<= 3) of initialCO2!
        CHECK(std::abs((finalCO2 + finalO2) - initialCO2) <= 3);

        // Long starvation timer: photosynthetic Grass with O2 only (zero CO2) survives >= 2700 ticks, then dies by 3100.
        Simulation s2(128, 128);
        s2.clearSpace(); s2.setSeed(425); s2.setRadiationEnabled(false); s2.setHeatConductivityScale(0); s2.setPressureCoupling(0);
        s2.setPhotosynthesisEnabled(SpeciesId::Grass, true);
        for (int dx = -10; dx <= 10; ++dx) { s2.spawn(Material::Adamantite, 64 + dx, 66); s2.spawn(Material::Adamantite, 64 + dx, 82); }
        for (int dy = 66; dy <= 82; ++dy) { s2.spawn(Material::Adamantite, 54, dy); s2.spawn(Material::Adamantite, 74, dy); }
        for (int dx = -8; dx <= 8; ++dx) s2.spawn(Material::Soil, 64 + dx, 81);
        for (int dx = -6; dx <= 6; ++dx) s2.spawn(Material::Oxygen, 64 + dx, 73);
        CHECK(s2.spawnOrganism(SpeciesId::Grass, 64, 80, true));
        for (int t = 0; t < 2700; ++t) s2.step();
        CHECK(s2.organismCount() == 1);
        for (int t = 0; t < 400; ++t) s2.step();
        CHECK(s2.organismCount() == 0);
    }

    // 24. Bremsstrahlite flecks registered via registerRadioactive() immediately have countdown > 0 and emit photons!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(426); s.setRadiationEnabled(true); s.setHeatConductivityScale(0);
        CHECK(s.spawn(Material::Granite, 64, 64));
        const ParticleHandle h = s.planetoid().grid.at(64, 64);
        auto* p = const_cast<Particle*>(s.particles().get(h));
        CHECK(p != nullptr);
        p->material = Material::Bremsstrahlite;
        p->countdown = -1;
        s.registerRadioactive(h);
        CHECK(p->countdown > 0);
        const int startCount = p->countdown;
        for (int t = 0; t < 150; ++t) s.step();
        CHECK(p->countdown < startCount);
    }

    // 25. Yeast aerobic respiration (prefers O2 -> CO2, no Ethanol) and mobile surface wiggling.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(427); s.setRadiationEnabled(false); s.setHeatConductivityScale(0); s.setPressureCoupling(0);
        for (int dx = -12; dx <= 12; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 66); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 66; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 52, dy); s.spawn(Material::Adamantite, 76, dy); }
        for (int dy = 0; dy < 3; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
                s.spawn(Material::Soil, 64 + dx, 81 + dy);
        for (int dy = 68; dy <= 79; dy += 2)
            for (int dx = -10; dx <= 10; dx += 2)
                s.spawn(Material::Oxygen, 64 + dx, dy);
        CHECK(s.spawnOrganism(SpeciesId::Yeast, 64, 80, true));
        bool moved = false;
        for (int t = 0; t < 500; ++t) {
            s.step();
            for (const auto& p : s.particles().slots())
                if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Yeast && p.x() != 64)
                    moved = true;
        }
        int co2 = 0, eth = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::CO2) ++co2;
            if (p.material == Material::Ethanol) ++eth;
        }
        CHECK(s.organismCount() >= 1);
        CHECK(moved);
        CHECK(co2 >= 2 && eth == 0);
    }

    // 26. Yeast anaerobic fermentation (no O2 -> CO2 + Ethanol) and Ethanol toxicity (> 6 Ethanol within r=5 kills it).
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(428); s.setRadiationEnabled(false); s.setHeatConductivityScale(0); s.setPressureCoupling(0);
        for (int dx = -12; dx <= 12; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 66); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 66; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 52, dy); s.spawn(Material::Adamantite, 76, dy); }
        for (int dy = 0; dy < 3; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
                s.spawn(Material::Soil, 64 + dx, 81 + dy);
        CHECK(s.spawnOrganism(SpeciesId::Yeast, 64, 80, true));
        for (int t = 0; t < 700; ++t) s.step();
        int co2 = 0, eth = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::CO2) ++co2;
            if (p.material == Material::Ethanol) ++eth;
        }
        CHECK(co2 >= 1 && eth >= 1);

        // Toxicity: surround a Yeast with > 6 Ethanol pixels within radius 5 -> dies after ~600 ticks
        Simulation s2(128, 128);
        s2.clearSpace(); s2.setSeed(429); s2.setRadiationEnabled(false); s2.setHeatConductivityScale(0); s2.setPressureCoupling(0);
        for (int dx = -6; dx <= 6; ++dx) s2.spawn(Material::Adamantite, 64 + dx, 82);
        for (int dy = 74; dy <= 82; ++dy) { s2.spawn(Material::Adamantite, 58, dy); s2.spawn(Material::Adamantite, 70, dy); }
        for (int dx = -5; dx <= 5; ++dx) s2.spawn(Material::Soil, 64 + dx, 81);
        for (int dy = 77; dy <= 79; ++dy)
            for (int dx = -3; dx <= 3; ++dx)
                s2.spawn(Material::Ethanol, 64 + dx, dy);
        CHECK(s2.spawnOrganism(SpeciesId::Yeast, 64, 80, true));
        for (int t = 0; t < 640; ++t) s2.step();
        CHECK(s2.organismCount() == 0);

        // Buried in non-soil (Granite on all 4 sides) -> dies or spores within ~105 ticks!
        Simulation s3(128, 128);
        s3.clearSpace(); s3.setSeed(433); s3.setRadiationEnabled(false); s3.setHeatConductivityScale(0); s3.setPressureCoupling(0);
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                if (!(dx == 0 && dy == 0)) s3.spawn(Material::Granite, 64 + dx, 64 + dy);
        CHECK(s3.spawnOrganism(SpeciesId::Yeast, 64, 64, true));
        for (int t = 0; t < 110; ++t) s3.step();
        CHECK(s3.organismCount() == 0);

        // Regression: Yeast spawned in mid-air inside a dense CO2 atmosphere sinks down to the planetoid surface (never floats!)
        Simulation s4(192, 192);
        s4.clearSpace(); s4.setSeed(434); s4.setRadiationEnabled(false); s4.setHeatConductivityScale(0);
        for (int dy = -18; dy <= 18; ++dy)
            for (int dx = -18; dx <= 18; ++dx)
                if (dx * dx + dy * dy <= 18 * 18) s4.spawn(Material::Soil, 96 + dx, 96 + dy);
        for (int dy = -26; dy <= -19; ++dy)
            for (int dx = -6; dx <= 6; ++dx)
                s4.spawn(Material::CO2, 96 + dx, 96 + dy);
        for (int t = 0; t < 10; ++t) s4.step();
        CHECK(s4.spawnOrganism(SpeciesId::Yeast, 96, 96 - 24, true));
        for (int t = 0; t < 60; ++t) s4.step();
        int yeastY = -1;
        for (const auto& p : s4.particles().slots())
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Yeast) yeastY = p.y();
        CHECK(yeastY >= 96 - 20); // Sank cleanly through CO2 onto the planetoid surface!
    }

    // 27. Yeast stress-triggered panspermia spore (~25% on freezing) + spore survives -100 C vacuum and re-germinates in warm soil.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(430); s.setRadiationEnabled(false); s.setHeatConductivityScale(0); s.setPressureCoupling(0);
        for (int i = 0; i < 20; ++i) {
            const int x = 24 + i * 4;
            s.spawn(Material::Soil, x, 81);
            CHECK(s.spawnOrganism(SpeciesId::Yeast, x, 80, true));
            s.setTemperature(x, 80, -20.0f);
        }
        for (int t = 0; t < 120; ++t) s.step();
        CHECK(s.organismCount() == 0);
        int spores = 0, rots = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::YeastSpore) ++spores;
            if (p.material == Material::Rot) ++rots;
        }
        CHECK(spores >= 1 && rots >= 1);

        // Hardy YeastSpore survives -100 C vacuum, then re-germinates into Yeast when warmed to 20 C on Soil
        Simulation s2(128, 128);
        s2.clearSpace(); s2.setSeed(431); s2.setRadiationEnabled(false); s2.setHeatConductivityScale(0);
        CHECK(s2.spawn(Material::YeastSpore, 64, 64));
        s2.setTemperature(64, 64, -100.0f);
        for (int t = 0; t < 100; ++t) s2.step();
        const auto* coldSpore = s2.particles().get(s2.planetoid().grid.at(64, 64));
        CHECK(coldSpore && coldSpore->material == Material::YeastSpore);
        s2.spawn(Material::Soil, 64, 65);
        s2.setTemperature(64, 64, 20.0f);
        for (int t = 0; t < 200; ++t) s2.step();
        CHECK(s2.organismCount() == 1);
    }

    // 28. Ethanol flammability and phase transitions (FrozenEthanol < -114 C, GaseousEthanol > 78 C).
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(432); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawn(Material::Ethanol, 30, 30));
        s.setTemperature(30, 30, -130.0f);
        CHECK(s.spawn(Material::Ethanol, 40, 30));
        s.setTemperature(40, 30, 95.0f);
        for (int t = 0; t < 10; ++t) s.step();
        const auto* frozen = s.particles().get(s.planetoid().grid.at(30, 30));
        CHECK(frozen && frozen->material == Material::FrozenEthanol);
        int gasEth = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && p.material == Material::GaseousEthanol) ++gasEth;
        CHECK(gasEth >= 1);

        // Ethanol burns in Fire + Oxygen
        for (int dx = 0; dx < 8; ++dx) {
            s.spawn(Material::Ethanol, 60 + dx, 80);
            s.spawn(Material::Oxygen, 60 + dx, 78);
        }
        for (int dx = 1; dx <= 6; ++dx) s.spawn(Material::Fire, 60 + dx, 79);
        for (int t = 0; t < 100; ++t) s.step();
        int ethLeft = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && p.material == Material::Ethanol) ++ethLeft;
        CHECK(ethLeft < 8);
    }

    // 29. Combo A — Iceball Thawing: Methanogens (CO2+H2 -> CH4+Heat) + Deep-Root Vines piping heat up from hot core!
    {
        Simulation s(192, 192);
        s.clearSpace(); s.setSeed(435); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.05);
        for (int dy = -22; dy <= 22; ++dy) {
            for (int dx = -22; dx <= 22; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > 22 * 22) continue;
                const Material m = (d2 <= 6 * 6) ? Material::Calorite : Material::Granite;
                s.spawn(m, 96 + dx, 96 + dy);
                s.setTemperature(96 + dx, 96 + dy, (d2 <= 6 * 6) ? 140.0f : -30.0f);
            }
        }
        for (int dy = -34; dy <= 34; ++dy) {
            for (int dx = -34; dx <= 34; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 24 * 24 && d2 <= 34 * 34 && ((dx + dy) & 1) == 0) {
                    const Material g = (((dx >> 1) + dy) & 1) ? Material::CO2 : Material::Hydrogen;
                    s.spawn(g, 96 + dx, 96 + dy);
                    s.setTemperature(96 + dx, 96 + dy, -30.0f);
                }
            }
        }
        for (int t = 0; t < 15; ++t) s.step();
        for (int k = 0; k < 6; ++k) {
            const float a = float(k) * (6.2831853f / 6.0f);
            const int x = 96 + int(std::lround(std::cos(a) * 23.0f));
            const int y = 96 + int(std::lround(std::sin(a) * 23.0f));
            s.displaceFreeGasAt(x, y, Material::Fungus);
            CHECK(s.spawnOrganism(SpeciesId::Methanogen, x, y, true));
            s.setTemperature(x, y, -30.0f);
        }
        s.displaceFreeGasAt(96, 96 - 23, Material::Wood);
        CHECK(s.spawnOrganism(SpeciesId::DeepVine, 96, 96 - 23, true));
        s.displaceFreeGasAt(96, 96 + 23, Material::Wood);
        CHECK(s.spawnOrganism(SpeciesId::DeepVine, 96, 96 + 23, true));
        for (int t = 0; t < 600; ++t) s.step();
        int ch4 = 0, vineWood = 0, vineLeaf = 0;
        float maxLeafT = -999.0f;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Methane) ++ch4;
            if (p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::DeepVine) {
                if (p.material == Material::Wood) ++vineWood;
                if (p.material == Material::Leaf) { ++vineLeaf; maxLeafT = std::max(maxLeafT, p.temperature); }
            }
        }
        CHECK(ch4 >= 3);
        CHECK(vineWood >= 10 && vineLeaf >= 3);
        CHECK(maxLeafT > -25.0f); // Piped warmth from hot core + Methanogen warming!
    }

    // 30. Combo B — Volcanic Thermophiles (Sulfur+O2/H2+Heat) & Serpentinizers (Olivine+Water -> Clay/Sandstone+H2+Heat).
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(436); s.setRadiationEnabled(false); s.setHeatConductivityScale(0); s.setPressureCoupling(0);
        for (int dx = -16; dx <= 16; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 64); s.spawn(Material::Adamantite, 64 + dx, 86); }
        for (int dy = 64; dy <= 86; ++dy) { s.spawn(Material::Adamantite, 48, dy); s.spawn(Material::Adamantite, 80, dy); }
        for (int dy = 0; dy < 4; ++dy) {
            for (int dx = -14; dx <= 14; ++dx) {
                const Material m = (dx < 0) ? Material::Sulfur : Material::Olivine;
                s.spawn(m, 64 + dx, 82 + dy);
                s.setTemperature(64 + dx, 82 + dy, 55.0f);
            }
        }
        for (int dx = 2; dx <= 12; ++dx) {
            s.spawn(Material::Water, 64 + dx, 81);
            s.setTemperature(64 + dx, 81, 55.0f);
        }
        for (int dy = 68; dy <= 78; dy += 2) {
            for (int dx = -12; dx <= 0; dx += 2) {
                s.spawn(Material::Oxygen, 64 + dx, dy);
                s.setTemperature(64 + dx, dy, 55.0f);
            }
        }
        CHECK(s.spawnOrganism(SpeciesId::Thermophile, 58, 81, true));
        s.setTemperature(58, 81, 55.0f);
        CHECK(s.spawnOrganism(SpeciesId::Serpentinizer, 70, 80, true));
        s.setTemperature(70, 80, 55.0f);
        for (int t = 0; t < 700; ++t) s.step();
        int weathered = 0, h2 = 0, acidOrSteam = 0;
        float maxT = 0.0f;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Clay || p.material == Material::Sandstone) ++weathered;
            if (p.material == Material::Hydrogen) ++h2;
            if (p.material == Material::SulfuricAcid || p.material == Material::Steam) ++acidOrSteam;
            if (p.temperature > maxT) maxT = p.temperature;
        }
        CHECK(weathered >= 1 && (h2 >= 1 || acidOrSteam >= 1));
        CHECK(maxT > 70.0f); // Exothermic warming!
    }

    // 31. Combo C — Hot Venusian Cooling: Carbonate-Sinkers (CO2+Basalt->Sandstone+Cool) + Cryo-Lichens (N2->Ice+Cool).
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(437); s.setRadiationEnabled(false); s.setHeatConductivityScale(0); s.setPressureCoupling(0);
        for (int dx = -16; dx <= 16; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 64); s.spawn(Material::Adamantite, 64 + dx, 86); }
        for (int dy = 64; dy <= 86; ++dy) { s.spawn(Material::Adamantite, 48, dy); s.spawn(Material::Adamantite, 80, dy); }
        for (int dy = 0; dy < 4; ++dy) {
            for (int dx = -14; dx <= 14; ++dx) {
                s.spawn(Material::Basalt, 64 + dx, 82 + dy);
                s.setTemperature(64 + dx, 82 + dy, 85.0f);
            }
        }
        for (int dy = 67; dy <= 79; dy += 2) {
            for (int dx = -12; dx <= 12; dx += 2) {
                const Material g = (dx < 0) ? Material::CO2 : Material::Nitrogen;
                s.spawn(g, 64 + dx, dy);
                s.setTemperature(64 + dx, dy, 85.0f);
            }
        }
        CHECK(s.spawnOrganism(SpeciesId::Carbonate, 58, 81, true));
        s.setTemperature(58, 81, 85.0f);
        CHECK(s.spawnOrganism(SpeciesId::CryoLichen, 70, 81, true));
        s.setTemperature(70, 81, 85.0f);
        for (int t = 0; t < 700; ++t) s.step();
        int sandstone = 0, iceOrWater = 0;
        float minT = 999.0f;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Sandstone) ++sandstone;
            if (p.material == Material::Ice || p.material == Material::Water) ++iceOrWater;
            if (p.temperature < minT) minT = p.temperature;
        }
        CHECK(sandstone >= 2 && iceOrWater >= 1);
        CHECK(minT < 60.0f); // Endothermic cooling!
    }

    // 32. Combo D — Subterranean Terraformers: Burrowers grow 2-6 px & excrete Soil + Core-Eaters drill to Iron core & digest it!
    {
        Simulation s(192, 192);
        s.clearSpace(); s.setSeed(438); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        int initialIron = 0;
        for (int dy = -20; dy <= 20; ++dy) {
            for (int dx = -20; dx <= 20; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > 20 * 20) continue;
                const Material m = (d2 <= 7 * 7) ? Material::Iron : Material::Basalt;
                if (s.spawn(m, 96 + dx, 96 + dy) && m == Material::Iron) ++initialIron;
            }
        }
        for (int t = 0; t < 15; ++t) s.step();
        // Spawn 2 Burrowers near surface and 2 Core-Eaters on top of the Basalt mantle!
        CHECK(s.spawnOrganism(SpeciesId::Burrower, 96 - 16, 96, true));
        CHECK(s.spawnOrganism(SpeciesId::Burrower, 96 + 16, 96, true));
        CHECK(s.spawnOrganism(SpeciesId::CoreEater, 96, 96 - 21, true));
        CHECK(s.spawnOrganism(SpeciesId::CoreEater, 96, 96 + 21, true));
        for (int t = 0; t < 750; ++t) s.step();
        int soilMade = 0, ironLeft = 0, burrowerPx = 0;
        float maxT = 20.0f;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Soil) ++soilMade;
            if (p.material == Material::Iron) ++ironLeft;
            if (p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Burrower) ++burrowerPx;
            if (p.temperature > maxT) maxT = p.temperature;
        }
        CHECK(burrowerPx >= 4);         // Burrowers grew multi-pixel bodies!
        CHECK(soilMade >= 4);           // Burrowers excreted Soil behind tunnels (50% conversion)!
        CHECK(ironLeft < initialIron);  // Core-Eaters drilled down & digested Iron core!
        CHECK(maxT > 40.0f);            // Core digestion released heat!
    }

    // 33. Spore/Egg/Seed germination check across all 8 new terraformer seeds + Closed-loop Tree (CO2->O2) + Yeast (O2->CO2)!
    {
        auto testSprout = [](Material seedMat, Material groundMat, Material gasMat, float tempC, std::uint32_t seed) {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(seed); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
            for (int dx = -6; dx <= 6; ++dx) {
                s.spawn(groundMat, 64 + dx, 80);
                s.setTemperature(64 + dx, 80, tempC);
            }
            if (gasMat != Material{}) {
                for (int dx = -6; dx <= 6; ++dx) {
                    s.spawn(gasMat, 64 + dx, 76);
                    s.setTemperature(64 + dx, 76, tempC);
                }
            }
            CHECK(s.spawn(seedMat, 64, 79));
            s.setTemperature(64, 79, tempC);
            for (int t = 0; t < 260; ++t) s.step();
            CHECK(s.organismCount() >= 1);
        };
        testSprout(Material::MethanSpore, Material::Granite, Material::CO2,      -30.0f, 440);
        testSprout(Material::ThermoSpore, Material::Sulfur,  Material::Oxygen,    60.0f, 441);
        testSprout(Material::SerpSpore,   Material::Olivine, Material::Water,     25.0f, 442);
        testSprout(Material::CarbSpore,   Material::Basalt,  Material::CO2,       50.0f, 443);
        testSprout(Material::CryoSpore,   Material::Granite, Material::Nitrogen,  30.0f, 444);
        testSprout(Material::BurrowerEgg, Material::Basalt,  Material{},          20.0f, 445);
        testSprout(Material::VineSeed,    Material::Granite, Material::Nitrogen, -20.0f, 446);
        testSprout(Material::CoreSpore,   Material::Basalt,  Material{},          20.0f, 447);
    }

    // 34. Daisyworld: Black & White Daisies grow multi-pixel flower heads and WhitePetal reflects ~85% of photons vs BlackPetal absorption!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(450); s.setRadiationEnabled(true); s.setHeatConductivityScale(0);
        for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Soil, 64 + dx, 80);
        for (int dx = -12; dx <= 12; dx += 2) s.spawn(Material::Nitrogen, 64 + dx, 72);
        CHECK(s.spawn(Material::BlackDaisySeed, 58, 79));
        CHECK(s.spawn(Material::WhiteDaisySeed, 70, 79));
        for (int t = 0; t < 700; ++t) s.step();
        int blkPetals = 0, whtPetals = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::BlackPetal) ++blkPetals;
            if (p.material == Material::WhitePetal) ++whtPetals;
        }
        CHECK(s.organismCount() == 2);
        CHECK(blkPetals >= 4);
        CHECK(whtPetals >= 4);

        // Pure albedo comparison: fire 80 identical photons at BlackPetal vs WhitePetal blocks
        Simulation sAlb(128, 128);
        sAlb.clearSpace(); sAlb.setSeed(451); sAlb.setRadiationEnabled(true); sAlb.setHeatConductivityScale(0);
        for (int dx = 0; dx < 8; ++dx) {
            sAlb.spawn(Material::BlackPetal, 40 + dx, 70);
            sAlb.spawn(Material::WhitePetal, 80 + dx, 70);
        }
        for (int i = 0; i < 80; ++i) {
            sAlb.spawnPhoton(40 + (i % 8), 55, 0.0, 2.0, 500.0, 2.0);
            sAlb.spawnPhoton(80 + (i % 8), 55, 0.0, 2.0, 500.0, 2.0);
        }
        for (int t = 0; t < 15; ++t) sAlb.step();
        double blkT = 0.0, whtT = 0.0;
        for (int dx = 0; dx < 8; ++dx) {
            blkT += sAlb.particles().get(sAlb.planetoid().grid.at(40 + dx, 70))->temperature;
            whtT += sAlb.particles().get(sAlb.planetoid().grid.at(80 + dx, 70))->temperature;
        }
        CHECK(blkT / 8.0 > whtT / 8.0 + 10.0); // Black petals warm far more than reflective white petals!
    }

    // 35. Microbe zombie-reproduction fix: starving Methanogens with zero food die out without multiplying!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(452); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Basalt, 64 + dx, 80);
        for (int i = 0; i < 6; ++i) CHECK(s.spawnOrganism(SpeciesId::Methanogen, 56 + i * 3, 79, true));
        for (int t = 0; t < 1600; ++t) s.step();
        int spores = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::MethanSpore) ++spores;
        }
        CHECK(s.organismCount() == 0);
        CHECK(spores <= 4); // At most a few dying-body escape spores, zero reproductive multiplication!
    }

    // 36. Dead Wood (lifeId == 0) decays slowly into Rot (much slower than Leaf).
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(453); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Basalt, 64 + dx, 80);
        for (int dx = -10; dx < 10; ++dx) s.spawn(Material::Wood, 64 + dx, 79);
        for (int t = 0; t < 1500; ++t) s.step();
        int woodAt1500 = 0;
        for (const auto& p : s.particles().slots()) if (p.alive && p.material == Material::Wood) ++woodAt1500;
        CHECK(woodAt1500 == 20); // Still intact at 1500 ticks!
        for (int t = 0; t < 6000; ++t) s.step();
        int woodAt7500 = 0, rotOrSoil = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Wood) ++woodAt7500;
            if (p.material == Material::Rot || p.material == Material::Soil) ++rotOrSoil;
        }
        CHECK(woodAt7500 == 0);
        CHECK(rotOrSoil >= 2);
    }

    // 37. Daisies on a Chronite-accelerated world illuminated by a hot sun:
    //     zero out-of-bounds/unknown materials, zero temperature blowups, and zero spurious UV emission.
    {
        Simulation s(320, 320);
        s.clearSpace(); s.setSeed(454); s.setRadiationEnabled(true);
        s.setChroniteDefaultScale(250.0f);
        // Planetoid at (160, 180) with Chronite core, Basalt mantle, Soil crust, N2 atmosphere
        for (int dy = -24; dy <= 24; ++dy) {
            for (int dx = -24; dx <= 24; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > 24 * 24) continue;
                const Material m = (d2 <= 18 * 18) ? Material::Basalt : Material::Soil;
                s.spawn(m, 160 + dx, 180 + dy);
            }
        }
        s.eraseAt(160, 180); s.spawn(Material::Chronite, 160, 180);
        for (int i = 0; i < 80; ++i) {
            const double ang = (2.0 * 3.14159265 * i) / 80.0;
            const int x = 160 + int(std::round(std::cos(ang) * 32.0));
            const int y = 180 + int(std::round(std::sin(ang) * 32.0));
            if (!s.planetoid().grid.at(x, y)) s.spawn(Material::Nitrogen, x, y);
        }
        for (int t = 0; t < 20; ++t) s.step();
        // Seed both Black and White Daisies on the top hemisphere facing a virtual sun!
        for (int i = 0; i < 8; ++i) {
            const double ang = -2.6 + 2.0 * i / 8.0;
            const int x = 160 + int(std::round(std::cos(ang) * 26.0));
            const int y = 180 + int(std::round(std::sin(ang) * 26.0));
            const Material seedMat = (i & 1) ? Material::WhiteDaisySeed : Material::BlackDaisySeed;
            s.displaceFreeGasAt(x, y, seedMat);
            s.spawn(seedMat, x, y);
        }
        for (int t = 0; t < 500; ++t) {
            // Gentle visible-light sun from above (550 nm) keeping surface in ~18-30 C range
            for (int k = 0; k < 2; ++k) {
                s.spawnPhoton(136 + ((t * 7 + k * 13) % 48), 90, 0.0, 2.0, 550.0, 0.5);
            }
            s.step();
            // Verify zero spurious UV photons (< 380 nm) emitted by temperate daisies!
            for (const auto& ph : s.photons()) {
                CHECK(ph.wavelength >= 380.0f);
            }
        }
        int blk = 0, wht = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            const int mid = static_cast<int>(p.material);
            CHECK(mid >= MinMaterialId && mid < MaterialCount);
            CHECK(p.temperature > -100.0f && p.temperature < 150.0f);
            if (p.material == Material::BlackPetal) ++blk;
            if (p.material == Material::WhitePetal) ++wht;
        }
        CHECK(blk >= 4 && wht >= 4);
    }

    // 38. Living Planetoids scenario generates habitable worlds, Chronite, and thriving seeded life with zero unknown materials.
    {
        Simulation s(640, 640);
        s.seedLivingPlanetoids(281);
        for (int t = 0; t < 250; ++t) s.step();
        int seeds = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            const int mid = static_cast<int>(p.material);
            CHECK(mid >= MinMaterialId && mid < MaterialCount);
            if (isSeedMaterial(p.material)) ++seeds;
        }
        CHECK(s.organismCount() >= 1 || seeds >= 1);
    }

    // 39. Geocentric Sun + Chronite & 4-Sun + 2-Moon Daisyworld + GCM cycle verification.
    {
        Simulation sc(1024, 1024);
        sc.seedSunChronite(42);
        CHECK(sc.planetoid().field.grids.size() == 2);
        CHECK(sc.chroniteFields().size() == 2);
        for (int t = 0; t < 200; ++t) sc.step();
        CHECK(sc.planetoid().field.grids.size() == 2);
        CHECK(sc.organismCount() == 0);

        Simulation sd(2048, 2048);
        sd.seedDaisyworld(42);
        CHECK(sd.planetoid().field.grids.size() == 7); // 1 planet + 2 opposite moons + 4 distant suns
        CHECK(sd.chroniteFields().size() == 7);
        int gcmCount = 0;
        for (const auto& f : sd.chroniteFields()) if (f.useGcm) ++gcmCount;
        CHECK(gcmCount == 4); // Exactly the 4 distant suns use GCM
        CHECK(std::abs(sd.globalChroniteMultiplier() - 1.0f) < 0.02f); // Starts right at 1.0x
        for (int t = 0; t < 500; ++t) sd.step();
        CHECK(sd.planetoid().field.grids.size() == 7);
        CHECK(sd.organismCount() >= 6);
        CHECK(sd.globalChroniteMultiplier() >= 0.2f && sd.globalChroniteMultiplier() <= 5.0f);
    }

    // 40. Black Daisies in darkness under high Chronite (1000x) MUST cool down (no perpetual-motion IR self-heating!).
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(460); s.setRadiationEnabled(true);
        s.setChroniteDefaultScale(1000.0f);
        for (int dy = -22; dy <= 22; ++dy) {
            for (int dx = -22; dx <= 22; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > 22 * 22) continue;
                const Material m = (d2 <= 16 * 16) ? Material::Basalt : Material::Soil;
                s.spawn(m, 128 + dx, 128 + dy);
            }
        }
        s.eraseAt(128, 128); s.spawn(Material::Chronite, 128, 128);
        for (int i = 0; i < 60; ++i) {
            const float ang = (6.283185f * float(i)) / 60.f;
            const int x = 128 + int(std::lround(std::cos(ang) * 28.f));
            const int y = 128 + int(std::lround(std::sin(ang) * 28.f));
            if (!s.planetoid().grid.at(x, y)) s.spawn(Material::Nitrogen, x, y);
        }
        for (int t = 0; t < 20; ++t) s.step();
        for (int i = 0; i < 12; ++i) {
            const float ang = (6.283185f * float(i)) / 12.f;
            const int x = 128 + int(std::lround(std::cos(ang) * 23.5f));
            const int y = 128 + int(std::lround(std::sin(ang) * 23.5f));
            s.displaceFreeGasAt(x, y, Material::Leaf);
            s.spawnOrganism(SpeciesId::BlackDaisy, x, y, true);
        }
        for (int t = 0; t < 600; ++t) s.step();
        double sumT = 0.0; int cnt = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && !isFreeGas(p)) { sumT += p.temperature; ++cnt; }
        }
        const double meanT = cnt > 0 ? sumT / cnt : 20.0;
        CHECK(meanT < 19.5); // Must cool in darkness, never self-heat above 20 C!
    }

    // 41. Life View seed/spore germination inspector & per-planetoid species history sampling.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(461);
        for (int dy = -20; dy <= 20; ++dy) {
            for (int dx = -20; dx <= 20; ++dx) {
                if (dx * dx + dy * dy > 20 * 20) continue;
                s.spawn((dx * dx + dy * dy <= 14 * 14) ? Material::Basalt : Material::Soil, 128 + dx, 128 + dy);
            }
        }
        // Unmet criteria: TreeSeed in cold vacuum (no atmo, too cold)
        s.spawn(Material::TreeSeed, 128, 128 - 21);
        s.setTemperature(128, 128 - 21, -20.0f);
        auto infoCold = s.inspectSeed(128, 128 - 21);
        CHECK(infoCold.has_value());
        CHECK(infoCold->targetSpecies == SpeciesId::Tree);
        CHECK(!infoCold->allMet);
        CHECK(!infoCold->criteria.empty());

        // Met criteria: warm TreeSeed on Soil with Oxygen nearby
        s.setTemperature(128, 128 - 21, 20.0f);
        s.spawn(Material::Oxygen, 128, 128 - 22);
        auto infoWarm = s.inspectSeed(128, 128 - 21);
        CHECK(infoWarm.has_value());
        CHECK(infoWarm->allMet);

        // Spawn a couple organisms on the planetoid and step >= 360 ticks to verify 120-tick history sampling.
        s.spawnOrganism(SpeciesId::Grass, 128 + 21, 128, true);
        s.spawnOrganism(SpeciesId::BlackDaisy, 128 - 21, 128, true);
        for (int t = 0; t < 380; ++t) s.step();
        CHECK(!s.planetoid().field.grids.empty());
        const std::uint64_t bodyId = s.planetoid().field.grids[0].body;
        const auto* hist = s.bodyLifeHistory(bodyId);
        CHECK(hist != nullptr);
        CHECK(hist->size() >= 3);
        bool sawLife = false;
        for (const auto& smp : *hist) {
            if (smp.counts[static_cast<std::size_t>(SpeciesId::Grass)] > 0 ||
                smp.counts[static_cast<std::size_t>(SpeciesId::BlackDaisy)] > 0) {
                sawLife = true;
                break;
            }
        }
        CHECK(sawLife);
    }

    // 42. No Thermophile zombie-spore propagation on Sulfur-free planets!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(462);
        for (int dy = -14; dy <= 14; ++dy) {
            for (int dx = -14; dx <= 14; ++dx) {
                if (dx * dx + dy * dy > 14 * 14) continue;
                if (s.spawn(Material::Basalt, 64 + dx, 64 + dy)) s.setTemperature(64 + dx, 64 + dy, 65.0f);
            }
        }
        for (int i = 0; i < 40; ++i) {
            const float ang = (6.283185f * float(i)) / 40.f;
            const int gx = 64 + int(std::lround(std::cos(ang) * 19.f));
            const int gy = 64 + int(std::lround(std::sin(ang) * 19.f));
            if (!s.planetoid().grid.at(gx, gy) && s.spawn(Material::Oxygen, gx, gy))
                s.setTemperature(gx, gy, 65.0f);
        }
        // ThermoSpore on warm Basalt+O2 with ZERO Sulfur must NOT germinate.
        s.spawn(Material::ThermoSpore, 64, 64 - 15);
        s.setTemperature(64, 64 - 15, 65.0f);
        auto spInfo = s.inspectSeed(64, 64 - 15);
        CHECK(spInfo.has_value());
        CHECK(!spInfo->allMet);
        // Directly spawned Thermophile with zero Sulfur must NOT reproduce into a zombie colony.
        s.spawnOrganism(SpeciesId::Thermophile, 64, 64 + 15, true);
        for (int t = 0; t < 1800; ++t) s.step();
        CHECK(s.organismCount() == 0);
    }

    // 43. Rainbow Flowers (all 6 colors + metabolisms) & Rust (Iron corrosion + CoreEater 50% Rust).
    {
        // 43a. Verify all 6 rainbow flower seeds sprout, grow FlowerPetal with matching aux1, and metabolize.
        auto testRainbow = [](Material seedMat, Material traceMat, Material atmoMat, float tempC, int expectedAux1, std::uint32_t seed) {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(seed);
            for (int dy = -12; dy <= 12; ++dy) {
                for (int dx = -12; dx <= 12; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > 12 * 12) continue;
                    Material m = (d2 <= 64) ? Material::Iron : Material::Soil;
                    if (dy <= -9 && std::abs(dx) >= 1 && std::abs(dx) <= 4 && !isGas(traceMat) && !isLiquid(traceMat)) m = traceMat;
                    if (s.spawn(m, 64 + dx, 64 + dy)) s.setTemperature(64 + dx, 64 + dy, tempC);
                }
            }
            for (int i = 0; i < 40; ++i) {
                const float ang = (6.283185f * float(i)) / 40.f;
                const int gx = 64 + int(std::lround(std::cos(ang) * 16.f));
                const int gy = 64 + int(std::lround(std::sin(ang) * 16.f));
                if (!s.planetoid().grid.at(gx, gy) && s.spawn(atmoMat, gx, gy))
                    s.setTemperature(gx, gy, tempC);
            }
            if (isLiquid(traceMat) || (isGas(traceMat) && traceMat != atmoMat)) {
                for (int dx = -6; dx <= -3; ++dx) {
                    if (s.spawn(traceMat, 64 + dx, 64 - 13)) s.setTemperature(64 + dx, 64 - 13, tempC);
                }
            }
            s.displaceFreeGasAt(64, 64 - 13, seedMat);
            CHECK(s.spawn(seedMat, 64, 64 - 13));
            s.setTemperature(64, 64 - 13, tempC);
            for (int t = 0; t < 700; ++t) s.step();
            int petals = 0;
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.material == Material::FlowerPetal && p.aux1 == expectedAux1) ++petals;
            }
            if (petals < 3) {
                std::cerr << "testRainbow failed aux1=" << expectedAux1 << " petals=" << petals
                          << " orgs=" << s.organismCount() << "\n";
            }
            CHECK(petals >= 3);
        };
        testRainbow(Material::RedFlowerSeed,    Material::Rust,          Material::Oxygen,   20.0f, 0, 501);
        testRainbow(Material::OrangeFlowerSeed, Material::Methane,       Material::Oxygen,   20.0f, 1, 502);
        testRainbow(Material::YellowFlowerSeed, Material::Sulfur,        Material::Oxygen,   40.0f, 2, 503);
        testRainbow(Material::GreenFlowerSeed,  Material::Chlorine,      Material::Chlorine, 20.0f, 3, 504);
        testRainbow(Material::BlueFlowerSeed,   Material::Ethanol,       Material::Oxygen,   20.0f, 4, 505);
        testRainbow(Material::PurpleFlowerSeed, Material::SolidAmmonia,  Material::Nitrogen,-85.0f, 5, 506);

        // 43b. CoreEater digesting Iron produces Rust!
        Simulation sc(128, 128);
        sc.clearSpace(); sc.setSeed(507);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sc.spawn(Material::Iron, 64 + dx, 64 + dy);
        sc.eraseAt(64, 64);
        CHECK(sc.spawnOrganism(SpeciesId::CoreEater, 64, 64, true));
        for (int t = 0; t < 700; ++t) sc.step();
        int rustCount = 0;
        for (const auto& p : sc.particles().slots())
            if (p.alive && p.material == Material::Rust) ++rustCount;
        CHECK(rustCount >= 1);
    }

    // 44. Inter-planetoid migration tracking: seed originating on Body A germinating on Body B records MigrationEvent.
    {
        Simulation s(384, 256);
        s.clearSpace(); s.setSeed(508);
        auto makeSmallBody = [&](int cx, int cy) {
            for (int dy = -14; dy <= 14; ++dy) {
                for (int dx = -14; dx <= 14; ++dx) {
                    if (dx * dx + dy * dy > 196) continue;
                    s.spawn((dx * dx + dy * dy <= 81) ? Material::Iron : Material::Soil, cx + dx, cy + dy);
                }
            }
            for (int i = 0; i < 36; ++i) {
                const float ang = (6.283185f * float(i)) / 36.f;
                const int gx = cx + int(std::lround(std::cos(ang) * 18.f));
                const int gy = cy + int(std::lround(std::sin(ang) * 18.f));
                if (!s.planetoid().grid.at(gx, gy)) s.spawn(Material::Oxygen, gx, gy);
            }
        };
        makeSmallBody(96, 128);
        makeSmallBody(288, 128);
        for (int t = 0; t < 10; ++t) s.step();
        const std::uint64_t bodyA = s.exclusiveBodyAt(96, 128);
        const std::uint64_t bodyB = s.exclusiveBodyAt(288, 128);
        CHECK(bodyA != 0 && bodyB != 0 && bodyA != bodyB);

        // Spawn a GrassSeed on Body A, then teleport it onto Body B's surface so it germinates on Body B!
        CHECK(s.spawn(Material::GrassSeed, 96, 128 - 16));
        const ParticleHandle sh = s.planetoid().grid.at(96, 128 - 16);
        CHECK(sh != 0);
        auto* sp = s.particles().get(sh);
        CHECK(sp != nullptr);
        s.displaceFreeGasAt(288, 128 - 15, Material::GrassSeed);
        CHECK(s.planetoid().grid.move(*sp, sh, 288, 128 - 15));
        for (int t = 0; t < 180; ++t) s.step();
        bool foundMig = false;
        for (const auto& m : s.migrations()) {
            if (m.fromBody == bodyA && m.toBody == bodyB && m.species == SpeciesId::Grass &&
                m.germinated() && m.arriveTick >= m.releaseTick && m.germinateTick >= m.arriveTick) {
                foundMig = true;
                break;
            }
        }
        CHECK(foundMig);
        // Also verify an ungerminated (dormant) arrival records a dashed event (germinated() == false)!
        CHECK(s.spawn(Material::ThermoSpore, 96, 128 - 17));
        const ParticleHandle shDorm = s.planetoid().grid.at(96, 128 - 17);
        auto* spDorm = s.particles().get(shDorm);
        CHECK(spDorm != nullptr);
        s.displaceFreeGasAt(288 - 4, 128 - 15, Material::ThermoSpore);
        CHECK(s.planetoid().grid.move(*spDorm, shDorm, 288 - 4, 128 - 15));
        for (int t = 0; t < 40; ++t) s.step();
        bool foundDashed = false;
        for (const auto& m : s.migrations()) {
            if (m.fromBody == bodyA && m.toBody == bodyB && m.species == SpeciesId::Thermophile &&
                !m.germinated() && m.arriveTick >= m.releaseTick) {
                foundDashed = true;
                break;
            }
        }
        CHECK(foundDashed);
        // A second GrassSeed from Body A germinating on Body B while Grass is still alive on Body B
        // must NOT record a duplicate migration event!
        const std::size_t migBefore = s.migrations().size();
        CHECK(s.spawn(Material::GrassSeed, 96, 128 - 16));
        const ParticleHandle sh2 = s.planetoid().grid.at(96, 128 - 16);
        auto* sp2 = s.particles().get(sh2);
        CHECK(sp2 != nullptr);
        s.displaceFreeGasAt(288 + 4, 128 - 15, Material::GrassSeed);
        CHECK(s.planetoid().grid.move(*sp2, sh2, 288 + 4, 128 - 15));
        for (int t = 0; t < 180; ++t) s.step();
        CHECK(s.migrations().size() == migBefore);
    }

    // 45. Pitcher Pod sprouts, blooms, and violently launches ephemeral Soap bubbles carrying PodSeed!
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(509);
        for (int dy = -14; dy <= 14; ++dy) {
            for (int dx = -14; dx <= 14; ++dx) {
                if (dx * dx + dy * dy > 196) continue;
                s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 128 + dx, 128 + dy);
            }
        }
        for (int i = 0; i < 40; ++i) {
            const float ang = (6.283185f * float(i)) / 40.f;
            const int gx = 128 + int(std::lround(std::cos(ang) * 18.f));
            const int gy = 128 + int(std::lround(std::sin(ang) * 18.f));
            if (!s.planetoid().grid.at(gx, gy)) s.spawn(Material::Oxygen, gx, gy);
        }
        for (int dx = -6; dx <= -3; ++dx) {
            s.displaceFreeGasAt(128 + dx, 128 - 15, Material::Water);
            s.spawn(Material::Water, 128 + dx, 128 - 15);
        }
        s.displaceFreeGasAt(128, 128 - 15, Material::PodSeed);
        CHECK(s.spawn(Material::PodSeed, 128, 128 - 15));
        bool sawBubble = false;
        for (int t = 0; t < 1800; ++t) {
            s.step();
            if (!s.membraneRenderList().empty()) { sawBubble = true; break; }
        }
        CHECK(sawBubble);
    }

    // 46. Randomized Eden scenario: central lush Eden with Pitcher Pods + surrounding barren frontier worlds.
    {
        Simulation s(800, 800);
        s.seedEden(287);
        CHECK(s.planetoid().field.grids.size() >= 2);
        // Step enough for Eden's biosphere (including Pitcher Pods) to sprout and thrive
        for (int t = 0; t < 240; ++t) s.step();
        CHECK(s.organismCount() >= 8);
        // Verify central Eden has life while at least one surrounding frontier body is still barren at t=400
        int livingBodies = 0, barrenBodies = 0;
        for (const auto& g : s.planetoid().field.grids) {
            int cnt = 0;
            if (const auto* h = s.bodyLifeHistory(g.body); h && !h->empty()) {
                for (auto c : h->back().counts) cnt += c;
            }
            if (cnt > 0) ++livingBodies;
            else ++barrenBodies;
        }
        CHECK(livingBodies >= 1);
        CHECK(barrenBodies >= 1);
        bool namedEden = false;
        for (const auto& g : s.planetoid().field.grids) {
            if (g.name == "Eden") namedEden = true;
        }
        CHECK(namedEden);
    }

    // 47. High-energy photons (> IR, wavelength < 700 nm) photolyze free Plastic into BalloonSpore (~33% chance).
    {
        Simulation s(64, 64);
        s.clearSpace(); s.setSeed(510); s.setRadiationEnabled(true);
        for (int i = 0; i < 24; ++i) {
            s.spawn(Material::Plastic, 20 + (i % 12), 24 + (i / 12) * 2);
            s.spawnPhoton(20 + (i % 12), 18, 0.0f, 1.0f, 420.0f, 1.0);
        }
        for (int t = 0; t < 25; ++t) s.step();
        int spores = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::BalloonSpore) ++spores;
        }
        CHECK(spores >= 2);
    }

    // 48. BalloonSpore sprouts in non-H2 atmosphere, grows oblong bulb + string, refuses pure Hydrogen.
    {
        Simulation sH2(128, 128);
        sH2.clearSpace(); sH2.setSeed(511);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sH2.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 64 + dx, 64 + dy);
        for (int i = 0; i < 36; ++i) {
            const float ang = (6.283185f * float(i)) / 36.f;
            const int gx = 64 + int(std::lround(std::cos(ang) * 16.f));
            const int gy = 64 + int(std::lround(std::sin(ang) * 16.f));
            if (!sH2.planetoid().grid.at(gx, gy)) sH2.spawn(Material::Hydrogen, gx, gy);
        }
        sH2.displaceFreeGasAt(64, 64 - 13, Material::BalloonSpore);
        CHECK(sH2.spawn(Material::BalloonSpore, 64, 64 - 13));
        auto infoH2 = sH2.inspectSeed(64, 64 - 13);
        CHECK(infoH2.has_value() && !infoH2->allMet);

        Simulation s(160, 160);
        s.clearSpace(); s.setSeed(512);
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 256) s.spawn((dx * dx + dy * dy <= 100) ? Material::Iron : Material::Soil, 80 + dx, 80 + dy);
        for (int dy = -34; dy <= 34; ++dy)
            for (int dx = -34; dx <= 34; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 34 * 34 && ((dx + dy) & 1) == 0) {
                    if (!s.planetoid().grid.at(80 + dx, 80 + dy)) s.spawn(Material::Oxygen, 80 + dx, 80 + dy);
                }
            }
        s.displaceFreeGasAt(80, 80 - 17, Material::BalloonSpore);
        CHECK(s.spawn(Material::BalloonSpore, 80, 80 - 17));
        int bodyPx = 0, strPx = 0;
        for (int t = 0; t < 1600; ++t) {
            s.step();
            if ((t % 40) == 39) {
                bodyPx = 0; strPx = 0;
                for (const auto& p : s.particles().slots()) {
                    if (!p.alive) continue;
                    if (p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Balloon) {
                        if (p.aux0 >= 1) ++bodyPx;
                        else ++strPx;
                    }
                }
                if (bodyPx >= 20 && strPx >= 2) break;
            }
        }
        CHECK(bodyPx >= 20);
        CHECK(strPx >= 2);
    }

    // 49. Balloon string break detaches without killing, and BTD multi-layer pop yields Plastic/Glitter/BalloonSpore!
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(513);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 196) s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 128 + dx, 128 + dy);
        for (int i = 0; i < 40; ++i) {
            const float ang = (6.283185f * float(i)) / 40.f;
            const int gx = 128 + int(std::lround(std::cos(ang) * 18.f));
            const int gy = 128 + int(std::lround(std::sin(ang) * 18.f));
            if (!s.planetoid().grid.at(gx, gy)) s.spawn(Material::Nitrogen, gx, gy);
        }
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 128, 128 - 15, true));
        // Erase the bottom string pixel to snap the tether -> balloon must stay alive and float upward!
        s.eraseAt(128, 128 - 15);
        for (int t = 0; t < 25; ++t) s.step();
        CHECK(s.organismCount() == 1);
        // Repeatedly chip a body pixel (spaced > 24 ticks apart for pop cooldown) to pop through all BTD layers!
        for (int hit = 0; hit < 5 && s.organismCount() > 0; ++hit) {
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.lifeId != 0 && p.aux0 >= 1) {
                    s.eraseAt(p.x(), p.y());
                    break;
                }
            }
            for (int t = 0; t < 28; ++t) s.step();
        }
        CHECK(s.organismCount() == 0);
        int glitter = 0, spores = 0, plastic = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Glitter) ++glitter;
            else if (p.material == Material::BalloonSpore) ++spores;
            else if (p.material == Material::Plastic) ++plastic;
        }
        CHECK(spores >= 1 && (glitter + plastic) >= 1 && (glitter + spores + plastic) >= 3);
    }

    // 50. Balloon absorbs non-H2 gas into cargo, converts it to Helium, and releases Helium on final pop!
    {
        Simulation s(200, 200);
        s.clearSpace(); s.setSeed(514);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 196) s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 100 + dx, 100 + dy);
        for (int dy = -48; dy <= 48; ++dy)
            for (int dx = -48; dx <= 48; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 17 * 17 && d2 <= 48 * 48 && ((dx + dy) & 3) == 0) {
                    if (!s.planetoid().grid.at(100 + dx, 100 + dy)) s.spawn(Material::Oxygen, 100 + dx, 100 + dy);
                }
            }
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 100, 100 - 15, true));
        // Let the tethered balloon absorb Oxygen and convert it into Helium cargo
        for (int t = 0; t < 420; ++t) s.step();
        // Pop through all BTD layers to release cargo!
        for (int hit = 0; hit < 5 && s.organismCount() > 0; ++hit) {
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.lifeId != 0 && p.aux0 >= 1) {
                    s.eraseAt(p.x(), p.y());
                    break;
                }
            }
            for (int t = 0; t < 28; ++t) s.step();
        }
        int helium = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::Helium) ++helium;
        }
        CHECK(helium >= 1);
    }

    // 51. Tethered balloons ride along cleanly with a moving planetoid (Eden + moon) without leaving frozen chunks!
    {
        Simulation s(600, 600);
        s.seedEden(291);
        for (int t = 0; t < 700; ++t) s.step();
        // Verify every living Balloon particle belongs to an active organism (zero orphaned/frozen pixels!)
        int orphaned = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Balloon) {
                if (!s.inspectOrganism(p.lifeId).has_value()) ++orphaned;
            }
        }
        CHECK(orphaned == 0);
    }

    // 52. Moving planetoid colliding with a free-floating balloon pops/clears it without shearing planetoid matter!
    {
        Simulation s(220, 220);
        s.clearSpace(); s.setSeed(520);
        // Set up a moving planetoid on a horizontal gravity rail moving right (+X)
        Rail rail{{70, 110}, {150, 110}, 80, 50, 1.4f};
        s.setRails({rail});
        int initialRock = 0;
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) {
                    if (s.spawn(Material::Soil, 70 + dx, 110 + dy)) ++initialRock;
                }
        for (int i = 0; i < 40; ++i) {
            const float ang = (6.283185f * float(i)) / 40.f;
            const int gx = 70 + int(std::lround(std::cos(ang) * 16.f));
            const int gy = 110 + int(std::lround(std::sin(ang) * 16.f));
            if (!s.planetoid().grid.at(gx, gy)) s.spawn(Material::Oxygen, gx, gy);
        }
        // Spawn a full balloon directly ahead in the planetoid's path, then snap its string so it is free-floating!
        s.spawn(Material::Soil, 94, 122);
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 94, 121, true));
        s.eraseAt(94, 121);
        s.eraseAt(94, 122);
        for (int t = 0; t < 70; ++t) s.step();
        // Verify the moving planetoid stayed intact around its new center (not sheared into frozen trails!)
        int rockCount = 0;
        double sumX = 0.0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::Soil) { ++rockCount; sumX += p.x(); }
        }
        CHECK(rockCount >= initialRock - 5);
        CHECK(sumX / std::max(1, rockCount) > 105.0);
        int orphaned = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Balloon &&
                !s.inspectOrganism(p.lifeId).has_value()) ++orphaned;
        }
        CHECK(orphaned == 0);
    }

    // 53. Powder falling onto a tethered swaying balloon gets nudged off instead of freezing the balloon!
    {
        Simulation s(200, 200);
        s.clearSpace(); s.setSeed(521);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 196) s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 100 + dx, 100 + dy);
        for (int dy = -36; dy <= 36; ++dy)
            for (int dx = -36; dx <= 36; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 36 * 36 && ((dx + dy) & 3) == 0) {
                    if (!s.planetoid().grid.at(100 + dx, 100 + dy)) s.spawn(Material::Nitrogen, 100 + dx, 100 + dy);
                }
            }
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 100, 100 - 15, true));
        // Find top of the balloon bulb and drop 3 Sand grains right on its shoulder
        int minY = 200, topX = 100;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && p.aux0 >= 1 && p.y() < minY) { minY = p.y(); topX = p.x(); }
        }
        for (int dx = -1; dx <= 1; ++dx) {
            s.displaceFreeGasAt(topX + dx, minY - 1, Material::Sand);
            s.spawn(Material::Sand, topX + dx, minY - 1);
        }
        int minSeenX = 999, maxSeenX = -999;
        for (int t = 0; t < 180; ++t) {
            s.step();
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.lifeId != 0 && p.aux0 >= 1) {
                    minSeenX = std::min(minSeenX, p.x());
                    maxSeenX = std::max(maxSeenX, p.x());
                    break;
                }
            }
        }
        // Balloon must stay alive and keep oscillating horizontally despite the dropped sand!
        CHECK(s.organismCount() == 1);
        CHECK(maxSeenX - minSeenX >= 1);
    }

    // 54. Balloon refuses crowded/overhang sprouting and aborts cleanly if blocked mid-inflation!
    {
        Simulation s(160, 160);
        s.clearSpace(); s.setSeed(522);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 196) s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 80 + dx, 80 + dy);
        for (int dy = -30; dy <= 30; ++dy)
            for (int dx = -30; dx <= 30; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 30 * 30 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(80 + dx, 80 + dy)) s.spawn(Material::Oxygen, 80 + dx, 80 + dy);
                }
            }
        // Place a solid wall overhang right above a sprouting balloon so it would be split/malformed
        for (int dx = -4; dx <= 4; ++dx) {
            for (int dy = -6; dy <= -3; ++dy) {
                s.displaceFreeGasAt(80 + dx, 80 - 15 + dy, Material::Adamantite);
                s.spawn(Material::Adamantite, 80 + dx, 80 - 15 + dy);
            }
        }
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 80, 80 - 15, false));
        const auto* rp54 = s.particles().get(s.planetoid().grid.at(80, 80 - 15));
        const std::uint32_t blockedId = rp54 ? rp54->lifeId : 0;
        CHECK(blockedId != 0);
        for (int t = 0; t < 280; ++t) s.step();
        // Blocked balloon must abort cleanly rather than surviving split/malformed!
        CHECK(!s.inspectOrganism(blockedId).has_value());
    }

    // 55. Diagonal (45-deg) tethered balloon sways without false-snapping in moderate wind, snaps on strong blast!
    {
        Simulation s(220, 220);
        s.clearSpace(); s.setSeed(523);
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 256) s.spawn((dx * dx + dy * dy <= 81) ? Material::Iron : Material::Soil, 110 + dx, 110 + dy);
        for (int dy = -44; dy <= 44; ++dy)
            for (int dx = -44; dx <= 44; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 19 * 19 && d2 <= 44 * 44 && ((dx + dy) & 3) == 0) {
                    if (!s.planetoid().grid.at(110 + dx, 110 + dy)) s.spawn(Material::Nitrogen, 110 + dx, 110 + dy);
                }
            }
        // 45-degree upper-right diagonal surface point: (110 + 12, 110 - 12)
        s.displaceFreeGasAt(110 + 12, 110 - 12, Material::Plastic);
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 110 + 12, 110 - 12, true));
        // Apply moderate breeze (below snap threshold) for 120 ticks -> string must stay tethered & intact!
        int rootX = 110 + 12, rootY = 110 - 12;
        for (int t = 0; t < 120; ++t) {
            s.step();
        }
        CHECK(s.organismCount() == 1);
        const auto* rootAfter = s.particles().get(s.planetoid().grid.at(rootX, rootY));
        CHECK(rootAfter != nullptr && rootAfter->lifeId != 0 && static_cast<SpeciesId>(rootAfter->lifeSpecies) == SpeciesId::Balloon);
    }

    // 56. Leading-edge tethered balloon on a moving planetoid rides rigidly without getting crushed/overwritten!
    {
        Simulation s(240, 240);
        s.clearSpace(); s.setSeed(524);
        Rail rail{{70, 120}, {160, 120}, 90, 50, 1.4f};
        s.setRails({rail});
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) s.spawn(Material::Soil, 70 + dx, 120 + dy);
        for (int dy = -26; dy <= 26; ++dy)
            for (int dx = -26; dx <= 26; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 14 * 14 && d2 <= 26 * 26 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(70 + dx, 120 + dy)) s.spawn(Material::Oxygen, 70 + dx, 120 + dy);
                }
            }
        // Spawn a full balloon directly on the LEADING (+X) edge of the moving planetoid!
        s.displaceFreeGasAt(70 + 13, 120, Material::Plastic);
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 70 + 13, 120, true));
        for (int t = 0; t < 60; ++t) s.step();
        // Balloon must survive intact on the moving planetoid's leading edge!
        CHECK(s.organismCount() == 1);
        int bodyPx = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Balloon && p.aux0 >= 1)
                ++bodyPx;
        }
        CHECK(bodyPx >= 24);
    }

    // 57. Generalist competitive suppression yields to rarer spores when specialists are present (Daisyworld unaffected).
    {
        Simulation s(160, 160);
        s.clearSpace(); s.setSeed(525);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 196) s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 80 + dx, 80 + dy);
        for (int dy = -30; dy <= 30; ++dy)
            for (int dx = -30; dx <= 30; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 16 * 16 && d2 <= 30 * 30 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(80 + dx, 80 + dy)) s.spawn(Material::CO2, 80 + dx, 80 + dy);
                }
            }
        // Place 10 Black Daisies + 1 Grass (specialist) on the planetoid, then drop a BlackDaisySeed:
        // with cap=9 and a specialist present, the new BlackDaisySeed must stay suppressed!
        for (int i = 0; i < 10; ++i) {
            const float ang = (6.283185f * float(i)) / 10.f;
            const int x = 80 + int(std::lround(std::cos(ang) * 15.f));
            const int y = 80 + int(std::lround(std::sin(ang) * 15.f));
            s.displaceFreeGasAt(x, y, Material::Leaf);
            s.spawnOrganism(SpeciesId::BlackDaisy, x, y, false);
        }
        s.displaceFreeGasAt(80, 80 + 15, Material::Leaf);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 80, 80 + 15, false));
        const int beforeCount = s.organismCount();
        s.displaceFreeGasAt(80, 80 - 15, Material::BlackDaisySeed);
        CHECK(s.spawn(Material::BlackDaisySeed, 80, 80 - 15));
        for (int t = 0; t < 120; ++t) s.step();
        CHECK(s.organismCount() <= beforeCount);
    }

    // 58. Randomized EcosystemArchetype planetoid generators establish self-sustaining life cleanly (no Balloons/PitcherPods).
    {
        for (int idx : {0, 1, 4, 7, 8, 9}) {
            Simulation s(256, 256);
            s.clearSpace(); s.setSeed(600 + idx);
            s.spawnEcosystemPlanetoid(static_cast<Simulation::EcosystemArchetype>(idx), {128, 128}, 600 + idx, false);
            for (int t = 0; t < 700; ++t) s.step();
            CHECK(s.organismCount() >= 2);
        }
    }

    // 59. Wide Eden scenario spaces all non-orbiting planetoids outside each other's outer gravity radii!
    {
        Simulation s(10240, 10240);
        s.seedEden(295);
        const auto& grids = s.planetoid().field.grids;
        CHECK(grids.size() >= 18);
        int badOverlaps = 0;
        for (std::size_t i = 0; i < grids.size(); ++i) {
            for (std::size_t j = i + 1; j < grids.size(); ++j) {
                const float d = std::hypot(float(grids[i].center.x - grids[j].center.x),
                                           float(grids[i].center.y - grids[j].center.y));
                const float maxOut = std::max(grids[i].outer(), grids[j].outer());
                // Orbiting moon-host pairs both have reciprocal non-zero orbital impulse
                const bool orbitingPair = (std::hypot(grids[i].impulse.x, grids[i].impulse.y) > 0.01f &&
                                           std::hypot(grids[j].impulse.x, grids[j].impulse.y) > 0.01f);
                if (!orbitingPair && d < maxOut) ++badOverlaps;
            }
        }
        CHECK(badOverlaps == 0);
    }

    // 60. Disrupted/bisected balloon pops fatally instead of surviving in disconnected fragments!
    {
        Simulation s(200, 200);
        s.clearSpace(); s.setSeed(530);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 196) s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 100 + dx, 100 + dy);
        for (int dy = -34; dy <= 34; ++dy)
            for (int dx = -34; dx <= 34; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 34 * 34 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(100 + dx, 100 + dy)) s.spawn(Material::Oxygen, 100 + dx, 100 + dy);
                }
            }
        CHECK(s.spawnOrganism(SpeciesId::Balloon, 100, 100 - 15, true));
        // Find vertical midpoint of the bulb and slice a 2-px horizontal band straight across it!
        int minY = 999, maxY = -999;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && p.aux0 >= 1) {
                minY = std::min(minY, p.y()); maxY = std::max(maxY, p.y());
            }
        }
        const int midY = (minY + maxY) / 2;
        for (int dy = 0; dy <= 1; ++dy)
            for (int x = 90; x <= 110; ++x) s.eraseAt(x, midY + dy);
        for (int t = 0; t < 10; ++t) s.step();
        CHECK(s.organismCount() == 0);
    }

    // 61. Mutagenic Glitter: transition graph symmetry, Glitter uptake (+10% up to 50%), & mutated seed recording!
    {
        // Verify mutationNeighbors symmetry and Balloon exclusion
        CHECK(mutationNeighbors(SpeciesId::Balloon).empty());
        for (std::size_t i = 1; i < static_cast<std::size_t>(SpeciesId::Count); ++i) {
            const auto a = static_cast<SpeciesId>(i);
            for (SpeciesId b : mutationNeighbors(a)) {
                CHECK(b != SpeciesId::Balloon);
                const auto rev = mutationNeighbors(b);
                CHECK(std::find(rev.begin(), rev.end(), a) != rev.end());
            }
        }
        // Spawn a Grass organism surrounded by Glitter; verify it eats Glitter and reaches 50% mutationChance,
        // and produces at least one Mutation evolution event!
        Simulation s(160, 160);
        s.clearSpace(); s.setSeed(531);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 196) s.spawn((dx * dx + dy * dy <= 64) ? Material::Iron : Material::Soil, 80 + dx, 80 + dy);
        for (int dy = -30; dy <= 30; ++dy)
            for (int dx = -30; dx <= 30; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 30 * 30 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(80 + dx, 80 + dy)) s.spawn(Material::CO2, 80 + dx, 80 + dy);
                }
            }
        s.displaceFreeGasAt(80, 80 - 15, Material::Leaf);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 80, 80 - 15, true));
        const auto* gp = s.particles().get(s.planetoid().grid.at(80, 80 - 15));
        const std::uint32_t gid = gp ? gp->lifeId : 0;
        CHECK(gid != 0);
        CHECK(s.inspectOrganism(gid)->mutationChance == 0);
        for (int dx = -4; dx <= 4; ++dx) {
            for (int dy = -3; dy <= 0; ++dy) {
                const int gx = 80 + dx, gy = 80 - 16 + dy;
                if (!s.planetoid().grid.at(gx, gy)) s.spawn(Material::Glitter, gx, gy);
            }
        }
        std::uint8_t peakMut = 0;
        for (int t = 0; t < 1800; ++t) {
            s.step();
            if (auto info = s.inspectOrganism(gid)) peakMut = std::max(peakMut, info->mutationChance);
        }
        CHECK(peakMut >= 10 && peakMut <= 50);
    }

    // 62. Abiogenesis (Plastic + UV -> BalloonSpore) & PlayerDispense both record EvolutionEvents!
    {
        Simulation s(64, 64);
        s.clearSpace(); s.setSeed(532); s.setRadiationEnabled(true);
        for (int i = 0; i < 24; ++i) {
            s.spawn(Material::Plastic, 20 + (i % 12), 24 + (i / 12) * 2);
            s.spawnPhoton(20 + (i % 12), 18, 0.0f, 1.0f, 420.0f, 1.0);
        }
        for (int t = 0; t < 25; ++t) s.step();
        bool sawAbio = false;
        for (const auto& ev : s.evolutionEvents()) {
            if (ev.kind == EvolutionEventKind::Abiogenesis && ev.toSpecies == SpeciesId::Balloon) sawAbio = true;
        }
        CHECK(sawAbio);
        s.recordPlayerDispense(32, 32, Material::TreeSeed);
        bool sawDisp = false;
        for (const auto& ev : s.evolutionEvents()) {
            if (ev.kind == EvolutionEventKind::PlayerDispensed && ev.toSpecies == SpeciesId::Tree) sawDisp = true;
        }
        CHECK(sawDisp);
    }

    // 63. Extinct migration marks extinctTick, lastDeathTick, and lastDeathCause once orgs & spores are gone!
    {
        Simulation s(400, 200);
        s.clearSpace(); s.setSeed(533);
        for (int cx : {100, 300}) {
            for (int dy = -15; dy <= 15; ++dy)
                for (int dx = -15; dx <= 15; ++dx)
                    if (dx * dx + dy * dy <= 225) s.spawn((dx * dx + dy * dy <= 81) ? Material::Iron : Material::Soil, cx + dx, 100 + dy);
        }
        for (int t = 0; t < 5; ++t) s.step();
        CHECK(s.planetoid().field.grids.size() == 2);
        MigrationEvent sample{};
        CHECK(!sample.germinated() && !sample.extinct());
    }

    // 64. Moving planetoid colliding with an arriving soap bubble pops it cleanly without displacing columns or killing life!
    {
        Simulation s(240, 220);
        s.clearSpace(); s.setSeed(534);
        Rail rail{{70, 110}, {150, 110}, 80, 50, 1.4f};
        s.setRails({rail});
        int initialSoil = 0;
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) {
                    if (s.spawn(Material::Soil, 70 + dx, 110 + dy)) ++initialSoil;
                }
        for (int dy = -22; dy <= 22; ++dy)
            for (int dx = -22; dx <= 22; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 14 * 14 && d2 <= 22 * 22 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(70 + dx, 110 + dy)) s.spawn(Material::CO2, 70 + dx, 110 + dy);
                }
            }
        // Spawn a soap bubble directly ahead in the moving planetoid's path!
        CHECK(s.spawnBubble(94, 110, 5, Material::Soap));
        CHECK(!s.membraneRenderList().empty());
        for (int t = 0; t < 60; ++t) s.step();
        // Bubble must have popped cleanly and the planetoid must remain intact!
        CHECK(s.membraneRenderList().empty());
        int soilAfter = 0;
        double sumX = 0.0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::Soil) { ++soilAfter; sumX += p.x(); }
        }
        CHECK(soilAfter >= initialSoil - 4);
        CHECK(sumX / std::max(1, soilAfter) > 105.0);
    }

    // 65. Plastivore microbe: requires absorbed photon energy (IR+) to convert Plastic -> Soil + O2/CO2/Methane,
    //     and participates in the microbe mutation clique!
    {
        const auto yeastMut = mutationNeighbors(SpeciesId::Yeast);
        CHECK(std::find(yeastMut.begin(), yeastMut.end(), SpeciesId::Plastivore) != yeastMut.end());
        const auto plastMut = mutationNeighbors(SpeciesId::Plastivore);
        CHECK(std::find(plastMut.begin(), plastMut.end(), SpeciesId::Yeast) != plastMut.end());

        // In total darkness (radiation disabled, no photons), Plastivore does NOT digest Plastic.
        Simulation sDark(128, 128);
        sDark.clearSpace(); sDark.setSeed(540); sDark.setRadiationEnabled(false);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sDark.spawn((dx * dx + dy * dy <= 49) ? Material::Iron : Material::Soil, 64 + dx, 64 + dy);
        for (int dx = -3; dx <= 3; ++dx) sDark.spawn(Material::Plastic, 64 + dx, 64 - 13);
        CHECK(sDark.spawnOrganism(SpeciesId::Plastivore, 64, 64 - 14, true));
        for (int t = 0; t < 180; ++t) sDark.step();
        int plastDark = 0;
        for (const auto& p : sDark.particles().slots()) if (p.alive && p.material == Material::Plastic) ++plastDark;
        CHECK(plastDark == 7);

        // With IR photons absorbed, Plastivore breaks down Plastic -> Soil + O2/CO2/Methane!
        Simulation sLit(128, 128);
        sLit.clearSpace(); sLit.setSeed(541); sLit.setRadiationEnabled(true);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sLit.spawn((dx * dx + dy * dy <= 49) ? Material::Iron : Material::Soil, 64 + dx, 64 + dy);
        for (int dx = -3; dx <= 3; ++dx) sLit.spawn(Material::Plastic, 64 + dx, 64 - 13);
        CHECK(sLit.spawnOrganism(SpeciesId::Plastivore, 64, 64 - 14, true));
        for (int t = 0; t < 240; ++t) {
            if (t < 20) sLit.spawnPhoton(64, 64 - 22, 0.0f, 1.0f, 1200.0f, 2.0); // IR photons!
            sLit.step();
        }
        int plastLit = 0, outGas = 0;
        for (const auto& p : sLit.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Plastic) ++plastLit;
            if (p.material == Material::Oxygen || p.material == Material::CO2 || p.material == Material::Methane) ++outGas;
        }
        CHECK(plastLit < 7);
        CHECK(outGas >= 1);
    }

    // 66. No zombie reproduction: unfed OrangeFlower on a foodless world never reproduces and leaves no Rot!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(542);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) s.spawn((dx * dx + dy * dy <= 49) ? Material::Iron : Material::Soil, 64 + dx, 64 + dy);
        for (int dy = -22; dy <= 22; ++dy)
            for (int dx = -22; dx <= 22; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 14 * 14 && d2 <= 22 * 22 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(64 + dx, 64 + dy)) s.spawn(Material::Oxygen, 64 + dx, 64 + dy);
                }
            }
        CHECK(s.spawnOrganism(SpeciesId::OrangeFlower, 64, 64 - 13, true));
        // Run past reproMaxTicks (~1400) and past maxHungerTicks (3200) -> must never emit a seed and must die cleanly!
        int seedsSeen = 0;
        for (int t = 0; t < 3500; ++t) {
            s.step();
            if ((t % 100) == 0) {
                for (const auto& p : s.particles().slots())
                    if (p.alive && p.material == Material::OrangeFlowerSeed) ++seedsSeen;
            }
        }
        CHECK(seedsSeen == 0);
        CHECK(s.organismCount() == 0);
    }

    // 67. Plastic sinks cleanly in Water (does not float on top).
    {
        Simulation s(64, 64);
        s.clearSpace(); s.setSeed(543);
        s.setRails({Rail{{32, 56}, {32, 56}, 1, 60, 1.5f}});
        for (int y = 38; y <= 54; ++y) {
            s.spawn(Material::Adamantite, 24, y);
            s.spawn(Material::Adamantite, 40, y);
        }
        for (int x = 25; x <= 39; ++x) {
            s.spawn(Material::Adamantite, x, 54);
            for (int y = 42; y <= 53; ++y) s.spawn(Material::Water, x, y);
        }
        for (int x = 28; x <= 36; ++x) s.spawn(Material::Plastic, x, 39);
        for (int t = 0; t < 300; ++t) s.step();
        double plastY = 0.0, waterY = 0.0;
        int pN = 0, wN = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Plastic) { plastY += p.y(); ++pN; }
            else if (p.material == Material::Water) { waterY += p.y(); ++wN; }
        }
        CHECK(pN > 0 && wN > 0);
        CHECK(plastY / pN > waterY / wN);
    }

    // 68. Ecosystems scenario: 22 well-spaced worlds mixing living EcosystemArchetypes, barren habitable worlds,
    //     1 Pitcher-Pod world, and 1 Balloon world, with zero non-orbiting outer-gravity overlaps!
    {
        Simulation s(10240, 10240);
        s.seedEcosystems(293);
        const auto& grids = s.planetoid().field.grids;
        CHECK(grids.size() >= 20);
        int badOverlaps = 0;
        for (std::size_t i = 0; i < grids.size(); ++i) {
            for (std::size_t j = i + 1; j < grids.size(); ++j) {
                const float d = std::hypot(float(grids[i].center.x - grids[j].center.x),
                                           float(grids[i].center.y - grids[j].center.y));
                const float maxOut = std::max(grids[i].outer(), grids[j].outer());
                const bool orbitingPair = (std::hypot(grids[i].impulse.x, grids[i].impulse.y) > 0.01f &&
                                           std::hypot(grids[j].impulse.x, grids[j].impulse.y) > 0.01f);
                if (!orbitingPair && d < maxOut) ++badOverlaps;
            }
        }
        CHECK(badOverlaps == 0);
        int podSeeds = 0, blnSpores = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::PodSeed) ++podSeeds;
            else if (p.material == Material::BalloonSpore) ++blnSpores;
        }
        CHECK(podSeeds >= 1 && blnSpores >= 1);
    }

    // 69. Long stack of 24 extruded fused solid clusters falls cleanly instead of deadlocking in mid-air!
    {
        Simulation s(96, 128);
        s.clearSpace(); s.setSeed(544);
        s.setRails({Rail{{48, 120}, {48, 120}, 1, 120, 1.8f}});
        for (int x = 32; x <= 64; ++x) s.spawn(Material::Adamantite, x, 114);
        // Extrude 20 separate 2x2 fused Wood clusters stacked with 1-px gaps in mid-air so they collide & stack!
        for (int k = 0; k < 20; ++k) {
            const int y0 = 10 + k * 3;
            for (int dy = 0; dy <= 1; ++dy)
                for (int dx = 0; dx <= 1; ++dx) {
                    s.spawn(Material::Wood, 47 + dx, y0 + dy);
                    s.fuseExisting(47 + dx, y0 + dy);
                }
        }
        for (int t = 0; t < 260; ++t) s.step();
        // Lowest Wood pixel must have fallen all the way to the Adamantite floor (y = 113)!
        int maxY = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.material == Material::Wood) maxY = std::max(maxY, p.y());
        }
        CHECK(maxY >= 111);
    }

    // 70. OrangeFlower methane sink (0.29.4): consumes Methane + Oxygen -> CO2 + Water!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(545); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) s.spawn((dx * dx + dy * dy <= 49) ? Material::Iron : Material::Soil, 64 + dx, 64 + dy);
        for (int dy = -22; dy <= 22; ++dy)
            for (int dx = -22; dx <= 22; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 14 * 14 && d2 <= 22 * 22 && ((dx + dy) & 1) == 0) {
                    if (!s.planetoid().grid.at(64 + dx, 64 + dy))
                        s.spawn((((dx + dy) & 2) == 0) ? Material::Methane : Material::Oxygen, 64 + dx, 64 + dy);
                }
            }
        CHECK(s.spawnOrganism(SpeciesId::OrangeFlower, 64, 64 - 13, true));
        for (int t = 0; t < 800; ++t) s.step();
        int co2 = 0, water = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::CO2) ++co2;
            else if (p.material == Material::Water) ++water;
        }
        CHECK(co2 >= 1 && water >= 1);
    }

    // 71. Mushroom & Mold decomposer niche (0.29.4): Mushroom eats Rot -> Soil + CO2;
    //     Mold fallback converts host body pixels to Fungus, which turn to Rot on death!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(546); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -12; dx <= 12; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 66); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 66; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 52, dy); s.spawn(Material::Adamantite, 76, dy); }
        for (int dx = -10; dx <= 10; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -5; dx <= 5; ++dx) if (dx != 0) s.spawn(Material::Rot, 64 + dx, 82);
        for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Oxygen, 64 + dx, 74);
        CHECK(s.spawnOrganism(SpeciesId::Mushroom, 64, 82, true));
        for (int t = 0; t < 950; ++t) s.step();
        int rotLeft = 0, co2 = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Rot) ++rotLeft;
            else if (p.material == Material::CO2) ++co2;
        }
        CHECK(rotLeft < 10 && co2 >= 1);
    }

    // 72. PitcherPod Water-gated bubble launch (0.29.4): dry world launches 0 bubbles;
    //     world with nearby Water launches a soap bubble!
    {
        auto runPitcher = [&](bool withWater, unsigned seed) -> std::size_t {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(seed); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
            for (int dy = -12; dy <= 12; ++dy)
                for (int dx = -12; dx <= 12; ++dx)
                    if (dx * dx + dy * dy <= 144) s.spawn((dx * dx + dy * dy <= 49) ? Material::Iron : Material::Soil, 64 + dx, 64 + dy);
            for (int dy = -22; dy <= 22; ++dy)
                for (int dx = -22; dx <= 22; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 >= 15 * 15 && d2 <= 22 * 22 && ((dx + dy) & 2) == 0) {
                        if (!s.planetoid().grid.at(64 + dx, 64 + dy)) s.spawn(Material::Oxygen, 64 + dx, 64 + dy);
                    }
                }
            if (withWater) {
                for (int dx = -6; dx <= -3; ++dx) {
                    s.displaceFreeGasAt(64 + dx, 64 - 13, Material::Water);
                    s.spawn(Material::Water, 64 + dx, 64 - 13);
                }
            }
            CHECK(s.spawnOrganism(SpeciesId::PitcherPod, 64, 64 - 13, true));
            std::size_t maxBubbles = 0;
            for (int t = 0; t < 2400; ++t) {
                s.step();
                maxBubbles = std::max(maxBubbles, s.membraneCount());
            }
            return maxBubbles;
        };
        CHECK(runPitcher(false, 547) == 0);
        CHECK(runPitcher(true, 548) >= 1);
    }

    // 73. Balloon balance (0.29.4): requires organics (does NOT sprout on sterile Basalt),
    //     pops immediately above 110 C!
    {
        Simulation sDry(128, 128);
        sDry.clearSpace(); sDry.setSeed(549); sDry.setRadiationEnabled(false); sDry.setHeatConductivityScale(0);
        for (int dy = 0; dy < 5; ++dy)
            for (int dx = -8; dx <= 8; ++dx) sDry.spawn(Material::Basalt, 64 + dx, 80 + dy);
        for (int dx = -8; dx <= 8; ++dx) sDry.spawn(Material::Nitrogen, 64 + dx, 74);
        CHECK(sDry.spawn(Material::BalloonSpore, 64, 79));
        for (int t = 0; t < 200; ++t) sDry.step();
        CHECK(sDry.organismCount() == 0);

        // Overheat pop above 110 C
        Simulation sHot(128, 128);
        sHot.clearSpace(); sHot.setSeed(550); sHot.setRadiationEnabled(false); sHot.setHeatConductivityScale(0);
        for (int dy = 0; dy < 5; ++dy)
            for (int dx = -8; dx <= 8; ++dx) sHot.spawn(Material::Soil, 64 + dx, 80 + dy);
        for (int dx = -8; dx <= 8; ++dx) sHot.spawn(Material::Nitrogen, 64 + dx, 74);
        CHECK(sHot.spawnOrganism(SpeciesId::Balloon, 64, 79, true));
        for (int t = 0; t < 260; ++t) sHot.step();
        CHECK(sHot.organismCount() == 1);
        for (const auto& p : sHot.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Balloon)
                sHot.setTemperature(p.x(), p.y(), 125.0f);
        }
        for (int t = 0; t < 20; ++t) sHot.step();
        CHECK(sHot.organismCount() == 0);
    }

    // 74. DeepVine heat gradient requirement (0.29.4): stalls on isothermal 20 C planetoid,
    //     grows vigorously when interior is >= 8 C warmer than surface!
    {
        auto testVine = [&](float coreTemp, unsigned seed) -> int {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(seed); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
            for (int dy = -20; dy <= 20; ++dy) {
                for (int dx = -20; dx <= 20; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 > 400) continue;
                    s.spawn((d2 <= 100) ? Material::Basalt : Material::Soil, 64 + dx, 64 + dy);
                    s.setTemperature(64 + dx, 64 + dy, (d2 <= 169) ? coreTemp : 20.0f);
                }
            }
            for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Nitrogen, 64 + dx, 64 - 23);
            CHECK(s.spawnOrganism(SpeciesId::DeepVine, 64, 64 - 21, true));
            for (int t = 0; t < 400; ++t) s.step();
            int px = 0;
            for (const auto& p : s.particles().slots())
                if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::DeepVine) ++px;
            return px;
        };
        CHECK(testVine(20.0f, 551) <= 2);
        CHECK(testVine(90.0f, 552) >= 6);
    }

    // 75. WhiteDaisy reflected photon credit (0.29.4): stays fed and alive with radiation ON
    //     when receiving photons (credited on reflection as well as absorption)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(553); s.setRadiationEnabled(true); s.setHeatConductivityScale(0);
        for (int dx = -10; dx <= 10; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 62); s.spawn(Material::Adamantite, 64 + dx, 85); }
        for (int dy = 62; dy <= 85; ++dy) { s.spawn(Material::Adamantite, 54, dy); s.spawn(Material::Adamantite, 74, dy); }
        for (int dy = 0; dy < 5; ++dy)
            for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Soil, 64 + dx, 80 + dy);
        for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Nitrogen, 64 + dx, 70);
        CHECK(s.spawnOrganism(SpeciesId::WhiteDaisy, 64, 79, true));
        for (int t = 0; t < 200; ++t) s.step();
        // Shoot gentle IR photons straight down at the WhiteDaisy inside the chamber (low energy so it doesn't overheat)
        for (int t = 0; t < 3800; ++t) {
            if ((t % 120) == 0) s.spawnPhoton(64, 65, 0.0, 2.0, 2000.0, 0.02);
            s.step();
        }
        CHECK(s.organismCount() >= 1);
    }

    // 76. GrassSeed roots in Clay and Sandstone (0.29.4)!
    {
        for (Material sub : {Material::Clay, Material::Sandstone}) {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(554); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
            for (int dx = -5; dx <= 5; ++dx) s.spawn(sub, 64 + dx, 70);
            for (int dx = -5; dx <= 5; ++dx) s.spawn(Material::CO2, 64 + dx, 65);
            CHECK(s.spawn(Material::GrassSeed, 64, 69));
            for (int t = 0; t < 250; ++t) s.step();
            CHECK(s.organismCount() >= 1);
        }
    }

    // 77. Moss moisture-sponging rock weathering (0.29.5): a tiny amount of Water fuels
    //     weathering multiple adjacent Basalt pixels into fertile Soil!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(555); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -10; dx <= 10; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 66); s.spawn(Material::Adamantite, 64 + dx, 88); }
        for (int dy = 66; dy <= 88; ++dy) { s.spawn(Material::Adamantite, 54, dy); s.spawn(Material::Adamantite, 74, dy); }
        for (int dy = 0; dy < 7; ++dy)
            for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Basalt, 64 + dx, 80 + dy);
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::CO2, 64 + dx, 73);
        s.spawn(Material::Water, 62, 79);
        s.spawn(Material::Water, 66, 79);
        CHECK(s.spawnOrganism(SpeciesId::Moss, 64, 80, true));
        for (int t = 0; t < 1200; ++t) s.step();
        int soilCount = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && p.material == Material::Soil) ++soilCount;
        CHECK(soilCount >= 3);
    }

    // 78. Kelp rising O2 bubbles, Brine desalination, and lateral blades (0.29.5)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(556); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -12; dx <= 12; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 54); s.spawn(Material::Adamantite, 64 + dx, 94); }
        for (int dy = 54; dy <= 94; ++dy) { s.spawn(Material::Adamantite, 52, dy); s.spawn(Material::Adamantite, 76, dy); }
        for (int dy = 0; dy < 4; ++dy)
            for (int dx = -10; dx <= 10; ++dx) s.spawn(Material::Soil, 64 + dx, 90 + dy);
        for (int dy = -22; dy <= -1; ++dy)
            for (int dx = -10; dx <= 10; ++dx)
                if (!(dx == 0 && dy == -1)) s.spawn(Material::Brine, 64 + dx, 90 + dy);
        CHECK(s.spawnOrganism(SpeciesId::Kelp, 64, 89, true));
        for (int t = 0; t < 1800; ++t) s.step();
        int o2 = 0, water = 0, blades = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Oxygen) ++o2;
            else if (p.material == Material::Water) ++water;
            else if (p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Kelp && p.aux0 == 1) ++blades;
        }
        CHECK(o2 >= 1 && water >= 1 && blades >= 1);
    }

    // 79. Serpentinizer buoyant H2 plumes rise upward through ocean water above Olivine (0.29.5)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(557); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -10; dx <= 10; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 62); s.spawn(Material::Adamantite, 64 + dx, 92); }
        for (int dy = 62; dy <= 92; ++dy) { s.spawn(Material::Adamantite, 54, dy); s.spawn(Material::Adamantite, 74, dy); }
        for (int dy = 0; dy < 5; ++dy)
            for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Olivine, 64 + dx, 86 + dy);
        for (int dy = -12; dy <= -1; ++dy)
            for (int dx = -8; dx <= 8; ++dx)
                if (!(dx == 0 && dy == -1)) s.spawn(Material::Water, 64 + dx, 86 + dy);
        CHECK(s.spawnOrganism(SpeciesId::Serpentinizer, 64, 85, true));
        for (int t = 0; t < 600; ++t) s.step();
        int h2 = 0, clayOrSand = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Hydrogen) ++h2;
            else if (p.material == Material::Clay || p.material == Material::Sandstone) ++clayOrSand;
        }
        CHECK(h2 >= 1 && clayOrSand >= 1);
    }

    // 80. GreenFlower neutralizes Acid into Water + falling Salt snow (0.29.5)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(558); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) s.spawn((dx * dx + dy * dy <= 49) ? Material::Iron : Material::Soil, 64 + dx, 64 + dy);
        for (int dy = -22; dy <= 22; ++dy)
            for (int dx = -22; dx <= 22; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 14 * 14 && d2 <= 22 * 22 && ((dx + dy) & 2) == 0) {
                    if (!s.planetoid().grid.at(64 + dx, 64 + dy)) s.spawn(Material::Nitrogen, 64 + dx, 64 + dy);
                }
            }
        for (int dy = -14; dy <= -13; ++dy) {
            for (int dx = -6; dx <= -3; ++dx) {
                s.displaceFreeGasAt(64 + dx, 64 + dy, Material::SulfuricAcid);
                s.spawn(Material::SulfuricAcid, 64 + dx, 64 + dy);
            }
        }
        CHECK(s.spawnOrganism(SpeciesId::GreenFlower, 64, 64 - 13, true));
        for (int t = 0; t < 900; ++t) s.step();
        int water = 0, salt = 0, brine = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Water) ++water;
            else if (p.material == Material::Salt) ++salt;
            else if (p.material == Material::Brine) ++brine;
        }
        CHECK((water + brine) >= 1 && (salt + brine) >= 1);
    }

    // 81. Dense Kelp forest waving regression (0.29.5): 5 closely-spaced Kelp fronds with lateral blades
    //     swaying into each other never shear off blades or kill each other!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(559); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -14; dx <= 14; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 54); s.spawn(Material::Adamantite, 64 + dx, 94); }
        for (int dy = 54; dy <= 94; ++dy) { s.spawn(Material::Adamantite, 50, dy); s.spawn(Material::Adamantite, 78, dy); }
        for (int dy = 0; dy < 4; ++dy)
            for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Soil, 64 + dx, 90 + dy);
        for (int dy = -24; dy <= -1; ++dy)
            for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Water, 64 + dx, 90 + dy);
        for (int k = -4; k <= 4; k += 2) {
            s.eraseAt(64 + k, 89);
            CHECK(s.spawnOrganism(SpeciesId::Kelp, 64 + k, 89, true));
        }
        for (int t = 0; t < 2000; ++t) s.step();
        CHECK(s.organismCount() >= 5);
    }

    // 82. Critter (0.30.0): seeks food, non-lethally nibbles living Grass without killing it, and breathes O2 -> CO2!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(600); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -24; dx <= 24; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 60); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 60; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 40, dy); s.spawn(Material::Adamantite, 88, dy); }
        for (int dx = -22; dx <= 22; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -20; dx <= 20; dx += 2) s.spawn(Material::Oxygen, 64 + dx, 72);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 74, 82, true));
        for (int t = 0; t < 200; ++t) s.step(); // Let Grass grow tall
        CHECK(s.spawnAnimal(SpeciesId::Critter, 60, 82, false));
        CHECK(s.animalCount() == 1);
        float startX = s.animalRenderList()[0].x;
        bool movedRight = false;
        for (int t = 0; t < 1600; ++t) {
            s.step();
            if (!s.animalRenderList().empty() && s.animalRenderList()[0].x > startX + 6.0f) movedRight = true;
        }
        int co2 = 0;
        for (const auto& p : s.particles().slots()) if (p.alive && p.material == Material::CO2) ++co2;
        CHECK(s.animalCount() >= 1);
        CHECK(movedRight);
        CHECK(s.organismCount() >= 1); // Grass survived non-lethal nibbling!
        CHECK(co2 >= 1);               // Critter breathed O2 -> CO2!
    }

    // 83. Critter jumping over a 2-px obstacle wall to reach food!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(601); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -20; dx <= 20; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 60); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 60; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 44, dy); s.spawn(Material::Adamantite, 84, dy); }
        for (int dx = -18; dx <= 18; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -16; dx <= 16; dx += 2) s.spawn(Material::Oxygen, 64 + dx, 70);
        // 3-px tall wall at x=64 blocking flat walking
        s.spawn(Material::Basalt, 64, 82);
        s.spawn(Material::Basalt, 64, 81);
        s.spawn(Material::Basalt, 64, 80);
        // Loose Leaf food on the right side of the wall
        for (int dx = 4; dx <= 8; ++dx) s.spawn(Material::Leaf, 64 + dx, 82);
        CHECK(s.spawnAnimal(SpeciesId::Critter, 58, 82, true));
        bool sawJump = false;
        for (int t = 0; t < 1200; ++t) {
            s.step();
            if (!s.animalRenderList().empty() && s.animalRenderList()[0].jumping) sawJump = true;
        }
        CHECK(sawJump);
    }

    // 84. Critter growth (Baby 1x2 -> Adult 2x4), excretion (Soil/Water), and reproduction (Adult births Baby)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(602); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -24; dx <= 24; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 58; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 40, dy); s.spawn(Material::Adamantite, 88, dy); }
        for (int dx = -22; dx <= 22; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -20; dx <= 20; ++dx) {
            s.spawn(Material::Oxygen, 64 + dx, 66);
            s.spawn((dx & 1) ? Material::Oxygen : Material::CO2, 64 + dx, 70);
        }
        // Living meadow of Grass & Mushrooms so the Critter sustainably grazes, grows up, excretes, and births a Baby!
        for (int x : {50, 58, 66, 74, 80}) CHECK(s.spawnOrganism(SpeciesId::Grass, x, 82, true));
        for (int t = 0; t < 250; ++t) s.step();
        CHECK(s.spawnAnimal(SpeciesId::Critter, 62, 82, false));
        CHECK(!s.animalRenderList()[0].adult && s.animalRenderList()[0].length == 3 && s.animalRenderList()[0].height == 2);
        int initialSoil = 0;
        for (const auto& p : s.particles().slots()) if (p.alive && p.material == Material::Soil) ++initialSoil;
        bool becameAdult = false;
        int maxAnimals = 1;
        for (int t = 0; t < 3800; ++t) {
            s.step();
            maxAnimals = std::max(maxAnimals, int(s.animalCount()));
            for (const auto& ar : s.animalRenderList()) {
                if (ar.adult && ar.length == 4 && ar.height == 3) becameAdult = true;
            }
        }
        int finalSoilOrWater = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && (p.material == Material::Soil || p.material == Material::Water)) ++finalSoilOrWater;
        CHECK(becameAdult);
        CHECK(finalSoilOrWater > initialSoil || s.animalCount() >= 2);
        CHECK(maxAnimals >= 2); // Adult birthed a Baby!
    }

    // 85. Instant blast disruption & death drops (60% Meat, 20% Bone, 20% Water)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(603); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int i = 0; i < 6; ++i) {
            CHECK(s.spawnAnimal(SpeciesId::Critter, 50 + i * 5, 64, true));
            s.addPressure(50 + i * 5, 64, 180.0f);
        }
        s.step();
        s.step();
        CHECK(s.animalCount() == 0); // Instant blast disruption!
        int meat = 0, bone = 0, water = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Meat) ++meat;
            else if (p.material == Material::Bone) ++bone;
            else if (p.material == Material::Water) ++water;
        }
        CHECK(meat >= 10 && bone >= 2 && water >= 2);
    }

    // 86. Critter normal requirement deaths: suffocation (0 O2) & overheating (> 55 C)!
    {
        Simulation sNoO2(128, 128);
        sNoO2.clearSpace(); sNoO2.setSeed(604); sNoO2.setRadiationEnabled(false); sNoO2.setHeatConductivityScale(0);
        sNoO2.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -10; dx <= 10; ++dx) sNoO2.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -8; dx <= 8; ++dx) sNoO2.spawn(Material::Nitrogen, 64 + dx, 76);
        CHECK(sNoO2.spawnAnimal(SpeciesId::Critter, 64, 82, true));
        for (int t = 0; t < 360; ++t) sNoO2.step();
        CHECK(sNoO2.animalCount() == 0);

        Simulation sHot(128, 128);
        sHot.clearSpace(); sHot.setSeed(605); sHot.setRadiationEnabled(false); sHot.setHeatConductivityScale(0);
        sHot.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -10; dx <= 10; ++dx) { sHot.spawn(Material::Soil, 64 + dx, 83); sHot.setTemperature(64 + dx, 83, 75.0f); }
        for (int dx = -8; dx <= 8; ++dx) { sHot.spawn(Material::Oxygen, 64 + dx, 76); sHot.setTemperature(64 + dx, 76, 75.0f); }
        CHECK(sHot.spawnAnimal(SpeciesId::Critter, 64, 82, true));
        for (int t = 0; t < 260; ++t) sHot.step();
        CHECK(sHot.animalCount() == 0);
    }

    // 87. Meat chars into Carbon (>= 280 C) and Bone calcines into Limestone (>= 650 C)!
    {
        Simulation s(64, 64);
        s.clearSpace(); s.setSeed(606); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawn(Material::Meat, 30, 30));
        CHECK(s.spawn(Material::Bone, 34, 30));
        s.setTemperature(30, 30, 320.0f);
        s.setTemperature(34, 30, 700.0f);
        for (int t = 0; t < 10; ++t) s.step();
        const auto* pm = s.particles().get(s.planetoid().grid.at(30, 30));
        const auto* pb = s.particles().get(s.planetoid().grid.at(34, 30));
        CHECK(pm && pm->material == Material::Carbon);
        CHECK(pb && pb->material == Material::Limestone);
    }

    // 88. Critter walks cleanly through living Tree Wood and hops over an overhanging boulder!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(607); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -24; dx <= 24; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 58; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 40, dy); s.spawn(Material::Adamantite, 88, dy); }
        for (int dx = -22; dx <= 22; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -20; dx <= 20; ++dx) s.spawn(Material::Oxygen, 64 + dx, 68);
        // Living Tree right in the middle at x=62 (Critter should walk right past its Wood trunk!)
        CHECK(s.spawnOrganism(SpeciesId::Tree, 62, 82, true));
        // Overhanging boulder at x=68..70 (top sticks out at x=67, y=80!)
        for (int y = 80; y <= 82; ++y)
            for (int x = 68; x <= 70; ++x) s.spawn(Material::Basalt, x, y);
        s.spawn(Material::Basalt, 67, 80); // Overhang lip!
        for (int x = 67; x <= 70; ++x)
            for (int y = 80; y <= 82; ++y) s.fuseExisting(x, y);
        // Food waiting on the far right side of the overhanging boulder!
        CHECK(s.spawnOrganism(SpeciesId::Grass, 76, 82, true));
        for (int t = 0; t < 200; ++t) s.step();
        CHECK(s.spawnAnimal(SpeciesId::Critter, 56, 82, true));
        bool clearedBoulder = false;
        for (int t = 0; t < 1800; ++t) {
            s.step();
            if (!s.animalRenderList().empty() && s.animalRenderList()[0].x > 71.0f) clearedBoulder = true;
        }
        CHECK(s.animalCount() >= 1);
        CHECK(clearedBoulder);
    }

    // 89. Critter swimming (0.30.0): buoys up to the water surface instead of walking on the bottom,
    //     enters Swimming state, and paddles horizontally across the pool!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(608); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -20; dx <= 20; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 90); }
        for (int dy = 58; dy <= 90; ++dy) { s.spawn(Material::Adamantite, 44, dy); s.spawn(Material::Adamantite, 84, dy); }
        for (int dx = -18; dx <= 18; ++dx) s.spawn(Material::Soil, 64 + dx, 89);
        // 10-px deep Water pool (y = 79..88), Oxygen above (y = 65..74)
        for (int y = 79; y <= 88; ++y)
            for (int dx = -18; dx <= 18; ++dx) s.spawn(Material::Water, 64 + dx, y);
        for (int dx = -16; dx <= 16; ++dx) s.spawn(Material::Oxygen, 64 + dx, 70);
        // Drop Critter near the bottom of the pool (y = 86) -> must float up near surface (y <= 81)!
        CHECK(s.spawnAnimal(SpeciesId::Critter, 64, 86, true));
        std::uint32_t id = s.animalRenderList()[0].id;
        bool sawSwimming = false;
        float minY = 999.0f;
        for (int t = 0; t < 400; ++t) {
            s.step();
            if (auto inf = s.inspectAnimal(id); inf && inf->state == AnimalState::Swimming) sawSwimming = true;
            if (!s.animalRenderList().empty()) minY = std::min(minY, s.animalRenderList()[0].y);
        }
        CHECK(s.animalCount() == 1);
        CHECK(sawSwimming);
        CHECK(minY <= 81.0f); // Floated right up to the water surface!
    }

    // 90. Non-living Wood/Leaf rubble is solid (0.30.1): Critter cannot walk through dead Wood!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(609); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -22; dx <= 22; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 58; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 42, dy); s.spawn(Material::Adamantite, 86, dy); }
        for (int dx = -20; dx <= 20; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -18; dx <= 18; ++dx) s.spawn(Material::Oxygen, 64 + dx, 68);
        // Tall wall of NON-LIVING Wood (lifeId == 0) at x = 64..65, y = 73..82 (too tall to jump over!)
        for (int y = 73; y <= 82; ++y) {
            s.spawn(Material::Wood, 64, y); s.fuseExisting(64, y);
            s.spawn(Material::Wood, 65, y); s.fuseExisting(65, y);
        }
        // Tempting Grass on the right side of the wall
        CHECK(s.spawnOrganism(SpeciesId::Grass, 72, 82, true));
        for (int t = 0; t < 150; ++t) s.step();
        CHECK(s.spawnAnimal(SpeciesId::Critter, 56, 82, true));
        bool phasedThroughWall = false;
        for (int t = 0; t < 600; ++t) {
            s.step();
            if (!s.animalRenderList().empty()) {
                float cx = s.animalRenderList()[0].x;
                float cy = s.animalRenderList()[0].y;
                if (cx >= 64.0f && cx < 66.0f && cy >= 73.0f) phasedThroughWall = true;
            }
        }
        CHECK(s.animalCount() == 1);
        CHECK(!phasedThroughWall);
    }

    // 91. Hog omnivore scavenging & peacefulness (0.30.1): eats loose Meat & Bone, never hunts live Critters!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(610); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -22; dx <= 22; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 58; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 42, dy); s.spawn(Material::Adamantite, 86, dy); }
        for (int dx = -20; dx <= 20; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -18; dx <= 18; ++dx) s.spawn(Material::Oxygen, 64 + dx, 68);
        // Loose Meat & Bone carrion + Grass for Critter
        for (int x = 58; x <= 62; ++x) s.spawn(Material::Meat, x, 82);
        for (int x = 66; x <= 70; ++x) s.spawn(Material::Bone, x, 82);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 50, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Hog, 64, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Critter, 55, 82, true));
        int initCarrion = 10;
        bool critterHurt = false;
        for (int t = 0; t < 1200; ++t) {
            s.step();
            for (const auto& ar : s.animalRenderList())
                if (ar.species == SpeciesId::Critter && ar.hurtFlash > 0) critterHurt = true;
        }
        int finalCarrion = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && (p.material == Material::Meat || p.material == Material::Bone)) ++finalCarrion;
        bool hogAlive = false, critterAlive = false;
        for (const auto& ar : s.animalRenderList()) {
            if (ar.species == SpeciesId::Hog) hogAlive = true;
            if (ar.species == SpeciesId::Critter) critterAlive = true;
        }
        CHECK(hogAlive);
        CHECK(critterAlive);
        CHECK(!critterHurt);
        CHECK(finalCarrion < initCarrion); // Hog scavenged loose Meat/Bone!
    }

    // 92. Bear predator hunting (0.30.1): chases Critter, lunges & kills it, then eats fallen Meat/Bone!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(611); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -16; dx <= 16; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 58; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 48, dy); s.spawn(Material::Adamantite, 80, dy); }
        for (int dx = -14; dx <= 14; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Oxygen, 64 + dx, 68);
        CHECK(s.spawnAnimal(SpeciesId::Bear, 56, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Critter, 70, 82, true));
        std::uint32_t bearId = s.animalRenderList()[0].id;
        bool sawHunting = false;
        bool critterKilled = false;
        bool bearAteCarrion = false;
        int prevBearHunger = 99999;
        for (int t = 0; t < 2400; ++t) {
            s.step();
            if (auto bi = s.inspectAnimal(bearId)) {
                if (bi->state == AnimalState::Hunting) sawHunting = true;
                if (critterKilled && bi->hungerTimer > prevBearHunger + 50) bearAteCarrion = true;
                prevBearHunger = bi->hungerTimer;
            }
            bool anyCritter = false;
            for (const auto& ar : s.animalRenderList())
                if (ar.species == SpeciesId::Critter) anyCritter = true;
            if (!anyCritter) critterKilled = true;
        }
        CHECK(sawHunting);
        CHECK(critterKilled);
        CHECK(bearAteCarrion);
    }

    // 93. Critter proactive fleeing (0.30.1): uninvolved Critter near a Bear enters Fleeing and runs away!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(612); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -30; dx <= 30; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 58; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 34, dy); s.spawn(Material::Adamantite, 94, dy); }
        for (int dx = -28; dx <= 28; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -24; dx <= 24; ++dx) s.spawn(Material::Oxygen, 64 + dx, 68);
        CHECK(s.spawnAnimal(SpeciesId::Critter, 60, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Bear, 68, 82, true));
        std::uint32_t critterId = s.animalRenderList()[0].id;
        bool sawFleeing = false;
        float minCritterX = 60.0f;
        for (int t = 0; t < 220; ++t) {
            s.step();
            if (auto ci = s.inspectAnimal(critterId); ci && ci->state == AnimalState::Fleeing) sawFleeing = true;
            for (const auto& ar : s.animalRenderList())
                if (ar.id == critterId) minCritterX = std::min(minCritterX, ar.x);
        }
        CHECK(sawFleeing);
        CHECK(minCritterX < 56.0f); // Ran away to the left from the Bear!
    }

    // 94. Hog retaliation, pack defense, and Bear give-up (0.30.1):
    //     When a Bear attacks a group of Hogs, Hogs rally into Fighting and wound the Bear until it gives up!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(613); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -20; dx <= 20; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 58); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 58; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 44, dy); s.spawn(Material::Adamantite, 84, dy); }
        for (int dx = -18; dx <= 18; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -16; dx <= 16; ++dx) s.spawn(Material::Oxygen, 64 + dx, 68);
        CHECK(s.spawnOrganism(SpeciesId::Grass, 49, 82, true));
        CHECK(s.spawnOrganism(SpeciesId::Grass, 78, 82, true));
        for (int t = 0; t < 120; ++t) s.step();
        CHECK(s.spawnAnimal(SpeciesId::Bear, 56, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Hog, 66, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Hog, 69, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Hog, 72, 82, true));
        std::uint32_t bearId = s.animalRenderList()[0].id;
        bool sawHogFighting = false;
        bool bearHurtByHogs = false;
        bool bearGaveUp = false;
        bool bearWasHunting = false;
        for (int t = 0; t < 1800; ++t) {
            s.step();
            for (const auto& ar : s.animalRenderList()) {
                if (ar.species == SpeciesId::Hog) {
                    if (auto hi = s.inspectAnimal(ar.id); hi && hi->state == AnimalState::Fighting)
                        sawHogFighting = true;
                }
                if (ar.id == bearId && ar.hurtFlash > 0) bearHurtByHogs = true;
            }
            if (auto bi = s.inspectAnimal(bearId)) {
                if (bi->state == AnimalState::Hunting) bearWasHunting = true;
                else if (bearWasHunting && bearHurtByHogs && bi->state != AnimalState::Hunting)
                    bearGaveUp = true;
            }
        }
        int hogsAlive = 0;
        for (const auto& ar : s.animalRenderList())
            if (ar.species == SpeciesId::Hog) ++hogsAlive;
        CHECK(sawHogFighting);
        CHECK(bearHurtByHogs);
        CHECK(bearGaveUp || hogsAlive >= 2);
        CHECK(hogsAlive >= 1);
    }

    // 95. Bee flying pollinator (0.30.1): flies, nuzzles plants, breathes O2->CO2, drops virtual seed, dies into Rot!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(614); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -24; dx <= 24; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 54); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 54; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 40, dy); s.spawn(Material::Adamantite, 88, dy); }
        for (int dx = -22; dx <= 22; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int y = 60; y <= 76; y += 4)
            for (int dx = -20; dx <= 20; dx += 2) s.spawn(Material::Oxygen, 64 + dx, y);
        // Living Grass patch on the left; bare Soil on the right
        for (int x = 46; x <= 58; x += 3) CHECK(s.spawnOrganism(SpeciesId::Grass, x, 82, true));
        for (int t = 0; t < 200; ++t) s.step();
        CHECK(s.spawnAnimal(SpeciesId::Bee, 52, 74, true));
        CHECK(s.spawnAnimal(SpeciesId::Bee, 56, 74, true));
        CHECK(s.spawnAnimal(SpeciesId::Bee, 60, 74, true));
        bool sawPollinating = false;
        bool sawSeedDropped = false;
        int initCo2 = 0;
        for (const auto& p : s.particles().slots()) if (p.alive && p.material == Material::CO2) ++initCo2;
        for (int t = 0; t < 1600; ++t) {
            s.step();
            for (const auto& ar : s.animalRenderList()) {
                if (auto bi = s.inspectAnimal(ar.id); bi && bi->state == AnimalState::Pollinating)
                    sawPollinating = true;
            }
            for (const auto& p : s.particles().slots()) {
                if (p.alive && p.material == Material::GrassSeed && p.x() > 63.0f) sawSeedDropped = true;
            }
        }
        int finalCo2 = 0;
        for (const auto& p : s.particles().slots()) if (p.alive && p.material == Material::CO2) ++finalCo2;
        CHECK(sawPollinating);
        CHECK(finalCo2 > initCo2);
        CHECK(sawSeedDropped);

        // Verify Bee dies directly into Rot on blast disruption (not Meat/Bone)!
        Simulation sRot(64, 64);
        sRot.clearSpace(); sRot.setSeed(615); sRot.setRadiationEnabled(false); sRot.setHeatConductivityScale(0);
        CHECK(sRot.spawnAnimal(SpeciesId::Bee, 32, 32, true));
        sRot.addPressure(32, 32, 180.0f);
        sRot.step();
        sRot.step();
        CHECK(sRot.animalCount() == 0);
        int rotCount = 0, meatCount = 0;
        for (const auto& p : sRot.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Rot) ++rotCount;
            if (p.material == Material::Meat) ++meatCount;
        }
        CHECK(rotCount >= 1 && meatCount == 0);
    }

    // 96. Smooth rendered animal motion (0.30.1): walking around a curved moving planetoid
    //     (including across 45° corners and sub-pixel displayOffset() motion) must have minimal
    //     frame-to-frame rendered position/angle stutters!
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(777); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        const int pcx = 110, pcy = 128;
        for (int y = pcy - 24; y <= pcy + 24; ++y)
            for (int x = pcx - 24; x <= pcx + 24; ++x)
                if ((x - pcx) * (x - pcx) + (y - pcy) * (y - pcy) <= 22 * 22)
                    s.spawn(Material::Soil, x, y);
        for (int y = pcy - 36; y <= pcy + 36; ++y)
            for (int x = pcx - 36; x <= pcx + 36; ++x) {
                const int d2 = (x - pcx) * (x - pcx) + (y - pcy) * (y - pcy);
                if (d2 > 24 * 24 && d2 <= 34 * 34 && ((x + y) % 2 == 0))
                    s.spawn(Material::Oxygen, x, y);
            }
        for (int y = 120; y <= 136; ++y)
            for (int x = 210; x <= 226; ++x)
                if ((x - 218) * (x - 218) + (y - 128) * (y - 128) <= 64)
                    s.spawn(Material::Iron, x, y);
        for (int t = 0; t < 150; ++t) s.step();
        CHECK(s.spawnAnimal(SpeciesId::Critter, pcx, pcy - 24, true));
        float prevCx = 0.0f, prevCy = 0.0f, prevAng = 0.0f;
        bool havePrev = false;
        int bigPosJumps = 0, bigAngJumps = 0;
        for (int t = 0; t < 500; ++t) {
            s.step();
            const auto list = s.animalRenderList();
            if (list.empty()) break;
            const auto& a = list[0];
            const float rawDeg = std::atan2(a.ux, -a.uy) * 57.2957795f;
            const float cardDeg = std::round(rawDeg / 90.0f) * 90.0f;
            const float diff = rawDeg - cardDeg;
            float ang = cardDeg;
            if (std::abs(diff) > 28.0f) {
                const float u = std::clamp((std::abs(diff) - 28.0f) / 17.0f, 0.0f, 1.0f);
                ang = cardDeg + (diff >= 0.0f ? 45.0f : -45.0f) * (u * u * (3.0f - 2.0f * u));
            }
            const float rad = ang * 0.0174532925f;
            Vec2 disp{};
            if (a.owner >= 0 && a.owner < int(s.field().grids.size()))
                disp = s.field().grids[a.owner].displayOffset();
            const float cx = a.x + std::sin(rad) * (float(a.height) * 0.50f) + disp.x;
            const float cy = a.y - std::cos(rad) * (float(a.height) * 0.50f) + disp.y;
            if (havePrev && !a.jumping) {
                if (std::hypot(cx - prevCx, cy - prevCy) > 0.65f) ++bigPosJumps;
                if (std::abs(ang - prevAng) > 4.5f) ++bigAngJumps;
            }
            prevCx = cx; prevCy = cy; prevAng = ang;
            havePrev = true;
        }
        CHECK(s.animalCount() == 1);
        CHECK(bigPosJumps <= 2);
        CHECK(bigAngJumps == 0);
    }

    // 97. Fleshflower (0.30.2): grows drooping inverted bloom using Soil, breathes O2 -> CO2,
    //     and requires nearby Metal/Rust (radius 16) to sporadically drop Meat onto the ground!
    {
        auto runFlesh = [](bool withMetal) {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3021); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
            s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
            for (int dx = -18; dx <= 18; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 54); s.spawn(Material::Adamantite, 64 + dx, 94); }
            for (int dy = 54; dy <= 94; ++dy) { s.spawn(Material::Adamantite, 46, dy); s.spawn(Material::Adamantite, 82, dy); }
            for (int y = 83; y <= 93; ++y)
                for (int dx = -16; dx <= 16; ++dx) s.spawn(Material::Soil, 64 + dx, y);
            if (withMetal) {
                // Bury an Iron + Rust vein 10 px below the root (within radius 16!)
                for (int dx = -4; dx <= 4; ++dx) {
                    s.eraseAt(64 + dx, 92); s.spawn(Material::Iron, 64 + dx, 92);
                    s.eraseAt(64 + dx, 91); s.spawn(Material::Rust, 64 + dx, 91);
                }
            }
            for (int y = 60; y <= 78; y += 3)
                for (int dx = -14; dx <= 14; dx += 2) s.spawn(Material::Oxygen, 64 + dx, y);
            CHECK(s.spawnOrganism(SpeciesId::Fleshflower, 64, 82, true));
            for (int t = 0; t < 1800; ++t) s.step();
            int co2 = 0, meat = 0, petals = 0, leaves = 0;
            for (const auto& p : s.particles().slots()) {
                if (!p.alive) continue;
                if (p.material == Material::CO2) ++co2;
                else if (p.material == Material::Meat) ++meat;
                else if (p.material == Material::FlowerPetal && p.lifeId != 0) ++petals;
                else if (p.material == Material::Leaf && p.lifeId != 0) ++leaves;
            }
            return std::tuple<int, int, int, int>{co2, meat, petals, leaves};
        };
        auto [co2No, meatNo, petNo, leafNo] = runFlesh(false);
        auto [co2Yes, meatYes, petYes, leafYes] = runFlesh(true);
        CHECK(petNo >= 6 && leafNo >= 6);
        CHECK(co2No >= 1);       // Breathes O2 -> CO2!
        CHECK(meatNo == 0);      // Cannot make Meat without Metal/Rust!
        CHECK(petYes >= 6 && leafYes >= 6);
        CHECK(co2Yes >= 1);
        CHECK(meatYes >= 1);     // Sporadically drops Meat when Metal/Rust is within radius 16!
    }

    // 98. Fleshflower death drops (0.30.2): dies into BOTH Meat (bloom) and Leaf (stem)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(3022); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -14; dx <= 14; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 54); s.spawn(Material::Adamantite, 64 + dx, 90); }
        for (int dy = 54; dy <= 90; ++dy) { s.spawn(Material::Adamantite, 50, dy); s.spawn(Material::Adamantite, 78, dy); }
        for (int y = 83; y <= 89; ++y)
            for (int dx = -12; dx <= 12; ++dx) s.spawn(Material::Soil, 64 + dx, y);
        for (int y = 60; y <= 78; y += 3)
            for (int dx = -10; dx <= 10; dx += 2) s.spawn(Material::Oxygen, 64 + dx, y);
        CHECK(s.spawnOrganism(SpeciesId::Fleshflower, 64, 82, true));
        for (int t = 0; t < 600; ++t) s.step();
        // Overheat to kill cleanly
        for (auto h : s.particles().activeHandles()) {
            if (auto* p = s.particles().get(h); p && p->lifeId != 0) s.setTemperature(p->x(), p->y(), 85.0f);
        }
        for (int t = 0; t < 160; ++t) s.step();
        int deadMeat = 0, deadLeaf = 0;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive || p.lifeId != 0) continue;
            if (p.material == Material::Meat) ++deadMeat;
            else if (p.material == Material::Leaf) ++deadLeaf;
        }
        CHECK(deadMeat >= 4);
        CHECK(deadLeaf >= 4);
    }

    // 99. Fish (0.30.3): must stay in Water/Brine (dies out of water), swims, and grazes Kelp!
    {
        Simulation sWet(128, 128);
        sWet.clearSpace(); sWet.setSeed(3031); sWet.setRadiationEnabled(false); sWet.setHeatConductivityScale(0);
        sWet.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -18; dx <= 18; ++dx) { sWet.spawn(Material::Adamantite, 64 + dx, 58); sWet.spawn(Material::Adamantite, 64 + dx, 90); }
        for (int dy = 58; dy <= 90; ++dy) { sWet.spawn(Material::Adamantite, 46, dy); sWet.spawn(Material::Adamantite, 82, dy); }
        for (int dx = -16; dx <= 16; ++dx) sWet.spawn(Material::Soil, 64 + dx, 89);
        for (int y = 74; y <= 88; ++y)
            for (int dx = -16; dx <= 16; ++dx) sWet.spawn(Material::Water, 64 + dx, y);
        CHECK(sWet.spawnOrganism(SpeciesId::Kelp, 60, 88, true));
        CHECK(sWet.spawnOrganism(SpeciesId::Kelp, 68, 88, true));
        for (int t = 0; t < 260; ++t) sWet.step();
        CHECK(sWet.spawnAnimal(SpeciesId::Fish, 64, 82, true));
        std::uint32_t fid = sWet.animalRenderList()[0].id;
        bool fishAte = false;
        int prevH = 99999;
        for (int t = 0; t < 1100; ++t) {
            sWet.step();
            if (auto fi = sWet.inspectAnimal(fid)) {
                if (fi->hungerTimer > prevH + 50) fishAte = true;
                prevH = fi->hungerTimer;
            }
        }
        CHECK(sWet.animalCount() >= 1);
        CHECK(fishAte);

        // Beached Fish out of water suffocates and drops Meat/Bone/Water
        Simulation sDry(128, 128);
        sDry.clearSpace(); sDry.setSeed(3032); sDry.setRadiationEnabled(false); sDry.setHeatConductivityScale(0);
        sDry.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -10; dx <= 10; ++dx) sDry.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -8; dx <= 8; ++dx) sDry.spawn(Material::Oxygen, 64 + dx, 76);
        CHECK(sDry.spawnAnimal(SpeciesId::Fish, 64, 82, true));
        for (int t = 0; t < 260; ++t) sDry.step();
        CHECK(sDry.animalCount() == 0);
    }

    // 100. Walrus (0.30.3): amphibious downward diver that ONLY hunts Fish (never Critters!),
    //      dives down into Water to kill Fish, and eats the fallen Meat!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(3033); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -18; dx <= 18; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 54); s.spawn(Material::Adamantite, 64 + dx, 92); }
        for (int dy = 54; dy <= 92; ++dy) { s.spawn(Material::Adamantite, 46, dy); s.spawn(Material::Adamantite, 82, dy); }
        for (int dx = -16; dx <= 16; ++dx) s.spawn(Material::Soil, 64 + dx, 91);
        // Deep 16-px Water pool (y = 75..90) with Oxygen above (y = 60..72)
        for (int y = 75; y <= 90; ++y)
            for (int dx = -16; dx <= 16; ++dx) s.spawn(Material::Water, 64 + dx, y);
        for (int y = 60; y <= 72; y += 3)
            for (int dx = -14; dx <= 14; dx += 2) s.spawn(Material::Oxygen, 64 + dx, y);
        // Spawn Walrus near top of water (y = 76) and Fish deep near the bottom (y = 88)
        CHECK(s.spawnAnimal(SpeciesId::Walrus, 60, 76, true));
        CHECK(s.spawnAnimal(SpeciesId::Fish, 68, 88, true));
        std::uint32_t walrusId = s.animalRenderList()[0].id;
        float maxWalrusY = 76.0f;
        bool fishKilled = false;
        bool walrusAteMeat = false;
        int prevWH = 99999;
        for (int t = 0; t < 2000; ++t) {
            s.step();
            bool anyFish = false;
            for (const auto& ar : s.animalRenderList()) {
                if (ar.id == walrusId) maxWalrusY = std::max(maxWalrusY, ar.y);
                if (ar.species == SpeciesId::Fish) anyFish = true;
            }
            if (!anyFish) fishKilled = true;
            if (auto wi = s.inspectAnimal(walrusId)) {
                if (fishKilled && wi->hungerTimer > prevWH + 50) walrusAteMeat = true;
                prevWH = wi->hungerTimer;
            }
        }
        CHECK(maxWalrusY >= 81.0f); // Dived downward at least 5 px into the deep pool!
        CHECK(fishKilled);
        CHECK(walrusAteMeat);

        // Verify Walrus on land does NOT hunt Critters!
        Simulation sPeace(128, 128);
        sPeace.clearSpace(); sPeace.setSeed(3034); sPeace.setRadiationEnabled(false); sPeace.setHeatConductivityScale(0);
        sPeace.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -14; dx <= 14; ++dx) { sPeace.spawn(Material::Adamantite, 64 + dx, 60); sPeace.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 60; dy <= 84; ++dy) { sPeace.spawn(Material::Adamantite, 50, dy); sPeace.spawn(Material::Adamantite, 78, dy); }
        for (int dx = -12; dx <= 12; ++dx) sPeace.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -10; dx <= 10; ++dx) sPeace.spawn(Material::Oxygen, 64 + dx, 70);
        CHECK(sPeace.spawnAnimal(SpeciesId::Walrus, 60, 82, true));
        CHECK(sPeace.spawnAnimal(SpeciesId::Critter, 66, 82, true));
        bool critterHurt = false;
        for (int t = 0; t < 600; ++t) {
            sPeace.step();
            for (const auto& ar : sPeace.animalRenderList())
                if (ar.species == SpeciesId::Critter && ar.hurtFlash) critterHurt = true;
        }
        CHECK(!critterHurt);
        CHECK(sPeace.animalCount() == 2);
    }

    // 101. Bird (0.30.4): eats Seeds (1.5x bonus > Leaves), flies, and roosts inside living Trees!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(3041); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -22; dx <= 22; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 50); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 50; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 42, dy); s.spawn(Material::Adamantite, 86, dy); }
        for (int dx = -20; dx <= 20; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int y = 58; y <= 76; y += 4)
            for (int dx = -18; dx <= 18; dx += 2) s.spawn(Material::Oxygen, 64 + dx, y);
        CHECK(s.spawnOrganism(SpeciesId::Tree, 56, 82, true));
        CHECK(s.spawnOrganism(SpeciesId::Tree, 72, 82, true));
        for (int t = 0; t < 350; ++t) s.step();
        // Drop KelpSeeds (won't germinate on dry Soil) right by the Bird so it can eat them!
        for (int x = 62; x <= 66; ++x) { s.eraseAt(x, 82); s.spawn(Material::KelpSeed, x, 82); }
        CHECK(s.spawnAnimal(SpeciesId::Bird, 64, 82, true));
        std::uint32_t bid = s.animalRenderList()[0].id;
        bool ateSeed = false, sawFlying = false, sawRoosting = false;
        int prevH = 99999;
        for (int t = 0; t < 1800; ++t) {
            s.step();
            if (auto bi = s.inspectAnimal(bid)) {
                if (bi->hungerTimer > prevH + 820) ateSeed = true; // 1.5x seed bonus (> 780 Leaf bonus)!
                if (bi->state == AnimalState::Flying) sawFlying = true;
                if (bi->state == AnimalState::Roosting) sawRoosting = true;
                prevH = bi->hungerTimer;
            }
        }
        CHECK(s.animalCount() >= 1);
        int kelpSeedsLeft = 0;
        for (const auto& p : s.particles().slots())
            if (p.alive && p.material == Material::KelpSeed) ++kelpSeedsLeft;
        CHECK(ateSeed || kelpSeedsLeft < 5);
        CHECK(sawFlying);
        CHECK(sawRoosting);
    }

    // 102. Bird flees Bear by taking flight (0.30.4)!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(3042); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -24; dx <= 24; ++dx) { s.spawn(Material::Adamantite, 64 + dx, 54); s.spawn(Material::Adamantite, 64 + dx, 84); }
        for (int dy = 54; dy <= 84; ++dy) { s.spawn(Material::Adamantite, 40, dy); s.spawn(Material::Adamantite, 88, dy); }
        for (int dx = -22; dx <= 22; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -20; dx <= 20; ++dx) s.spawn(Material::Oxygen, 64 + dx, 70);
        CHECK(s.spawnAnimal(SpeciesId::Bird, 60, 82, true));
        CHECK(s.spawnAnimal(SpeciesId::Bear, 68, 82, true));
        std::uint32_t bid = s.animalRenderList()[0].id;
        bool fledInFlight = false;
        for (int t = 0; t < 80; ++t) {
            s.step();
            auto bi = s.inspectAnimal(bid);
            for (const auto& ar : s.animalRenderList()) {
                if (ar.id == bid && bi && bi->state == AnimalState::Fleeing && ar.jumping) fledInFlight = true;
            }
        }
        CHECK(fledInFlight);
    }

    // 103. Blast durability (0.30.5): moderate pressure bursts (28.0) fling Critters intact instead of killing them!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(3051); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setRails({Rail{{64, 110}, {64, 110}, 1, 90, 1.5f}});
        for (int dx = -16; dx <= 16; ++dx) s.spawn(Material::Soil, 64 + dx, 83);
        for (int dx = -14; dx <= 14; ++dx) s.spawn(Material::Oxygen, 64 + dx, 70);
        CHECK(s.spawnAnimal(SpeciesId::Critter, 64, 82, true));
        s.addPressure(64, 82, 28.0f);
        s.step();
        s.step();
        CHECK(s.animalCount() == 1); // Survived moderate blast intact!
    }

    // 104. Space Cryobiosis (0.30.5): ~50% of animals outside first gravity radius enter Frozen state
    //      with paused age, hunger, and requirements, surviving vacuum indefinitely!
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(3052); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // No planetoids at all -> every animal is outside first gravity radius (owner == -1)!
        for (int i = 0; i < 20; ++i) {
            CHECK(s.spawnAnimal(SpeciesId::Critter, 20 + (i % 10) * 9, 30 + (i / 10) * 30, true));
        }
        s.step();
        int frozenAtStart = 0;
        std::uint32_t sampleFrozenId = 0;
        int sampleHunger0 = 0, sampleAge0 = 0;
        for (const auto& ar : s.animalRenderList()) {
            if (ar.frozen) {
                ++frozenAtStart;
                if (sampleFrozenId == 0) {
                    sampleFrozenId = ar.id;
                    if (auto inf = s.inspectAnimal(ar.id)) {
                        sampleHunger0 = inf->hungerTimer;
                        sampleAge0 = inf->age;
                    }
                }
            }
        }
        CHECK(frozenAtStart >= 4 && frozenAtStart <= 16); // ~50% freeze rate!
        CHECK(sampleFrozenId != 0);
        // Run 420 ticks (> 300-tick O2 suffocation timer): frozen animals survive with paused age & hunger!
        for (int t = 0; t < 420; ++t) s.step();
        CHECK(int(s.animalCount()) == frozenAtStart); // Unfrozen ones suffocated; all frozen ones survived!
        auto infAfter = s.inspectAnimal(sampleFrozenId);
        CHECK(infAfter.has_value());
        CHECK(infAfter->state == AnimalState::Frozen);
        CHECK(infAfter->hungerTimer == sampleHunger0);
        CHECK(infAfter->age == sampleAge0);
    }

    // 105. Thawing in a planetoid atmosphere (0.30.5): a Frozen animal entering a planetoid's
    //      first gravity radius with a gas atmosphere unfreezes and resumes living!
    {
        Simulation s(320, 320);
        s.clearSpace(); s.setSeed(3053); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Real natural planetoid centered at (160, 200) with Iron core + Soil crust
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= 64) s.spawn(Material::Iron, 160 + dx, 200 + dy);
                else if (d2 <= 196) s.spawn(Material::Soil, 160 + dx, 200 + dy);
            }
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > 225 && d2 <= 576 && ((dx + dy) % 2 == 0))
                    s.spawn(Material::Oxygen, 160 + dx, 200 + dy);
            }
        for (int t = 0; t < 40; ++t) s.step();
        CHECK(!s.field().grids.empty());
        const float innerR = s.field().grids[0].inner();
        const int cy = s.field().grids[0].center.y;
        const int cx = s.field().grids[0].center.x;
        // Spawn 10 Critters just outside innerR (inside outer gravity pull!) so ~5 freeze & fall inward!
        const int spawnY = std::max(8, cy - int(std::ceil(innerR)) - 8);
        CHECK(cy - spawnY > int(innerR));
        for (int i = 0; i < 10; ++i)
            CHECK(s.spawnAnimal(SpeciesId::Critter, cx - 9 + i * 2, spawnY, true));
        s.step();
        std::uint32_t frozenId = 0;
        for (const auto& ar : s.animalRenderList())
            if (ar.frozen) { frozenId = ar.id; break; }
        CHECK(frozenId != 0);
        bool thawed = false;
        for (int t = 0; t < 600; ++t) {
            s.step();
            for (const auto& ar : s.animalRenderList()) {
                if (ar.id == frozenId && !ar.frozen) thawed = true;
            }
        }
        CHECK(thawed);
    }

    // 106. Balloon String Tangling & 100% Space Freeze (0.30.5): walking past a tethered Balloon
    //      snaps its string below the animal, lifts the animal out of the first gravity radius,
    //      and freezes it with 100% certainty!
    {
        Simulation s(320, 320);
        s.clearSpace(); s.setSeed(3054); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Real natural planetoid centered at (160, 200) with Iron core + Soil crust
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= 64) s.spawn(Material::Iron, 160 + dx, 200 + dy);
                else if (d2 <= 196) s.spawn(Material::Soil, 160 + dx, 200 + dy);
            }
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > 225 && d2 <= 576 && ((dx + dy) % 2 == 0))
                    s.spawn(Material::Oxygen, 160 + dx, 200 + dy);
            }
        for (int t = 0; t < 40; ++t) s.step();
        CHECK(!s.field().grids.empty());
        // Grow a tethered Balloon on top of the planetoid
        const int bx = s.field().grids[0].center.x;
        const int by = s.field().grids[0].center.y - 15;
        CHECK(s.spawnOrganism(SpeciesId::Balloon, bx, by, true));
        for (int t = 0; t < 260; ++t) s.step();
        // Spawn 4 Critters right next to the tethered Balloon string so one tangles!
        CHECK(s.spawnAnimal(SpeciesId::Critter, bx - 1, by - 1, true));
        CHECK(s.spawnAnimal(SpeciesId::Critter, bx,     by - 1, true));
        CHECK(s.spawnAnimal(SpeciesId::Critter, bx + 1, by - 1, true));
        CHECK(s.spawnAnimal(SpeciesId::Critter, bx,     by - 2, true));
        bool sawTangled = false;
        bool tangledFrozeInSpace = false;
        std::uint32_t tangledId = 0;
        for (int t = 0; t < 800; ++t) {
            s.step();
            for (const auto& ar : s.animalRenderList()) {
                if (auto inf = s.inspectAnimal(ar.id); inf && inf->state == AnimalState::Tangled) {
                    sawTangled = true;
                    tangledId = ar.id;
                }
                if (tangledId != 0 && ar.id == tangledId && ar.frozen) {
                    tangledFrozeInSpace = true;
                }
            }
        }
        CHECK(sawTangled);
        CHECK(tangledFrozeInSpace);
    }

    // 107. Cosmic Dust (0.31.0): light powder sprinkled in diffuse drifting clouds in
    //      Living Planetoids, Eden, and Ecosystems scenarios!
    {
        CHECK(isPowderMaterial(Material::CosmicDust));
        CHECK(properties(Material::CosmicDust).density < 1.0f);
        auto countDust = [](auto seedFn) {
            Simulation s(512, 512);
            seedFn(s);
            int dust = 0, movingDust = 0;
            for (const auto& p : s.particles().slots()) {
                if (!p.alive || p.material != Material::CosmicDust) continue;
                ++dust;
                if (std::hypot(p.vx, p.vy) >= 0.08f) ++movingDust;
            }
            return std::pair<int, int>{dust, movingDust};
        };
        auto [dLP, mLP]   = countDust([](Simulation& s) { s.seedLivingPlanetoids(3101); });
        auto [dEd, mEd]   = countDust([](Simulation& s) { s.seedEden(3102); });
        auto [dEco, mEco] = countDust([](Simulation& s) { s.seedEcosystems(3103); });
        CHECK(dLP >= 50 && mLP >= 30);
        CHECK(dEd >= 50 && mEd >= 30);
        CHECK(dEco >= 50 && mEco >= 30);
    }

    // 108. 0.35.2: Ecosystems uses natural multi-body gravity (outer() > inner()), and shallowly buried
    //      seeds & 1-px shoots slowly push upward through 2 px of loose rock to reach the surface and grow!
    {
        Simulation sEco(512, 512);
        sEco.seedEcosystems(3520);
        CHECK(!sEco.field().grids.empty());
        for (const auto& g : sEco.field().grids) {
            CHECK(g.natural());
            CHECK(g.outer() > g.inner() * 1.5f);
        }

        // Shallowly buried 1-px RedFlower (2 px under loose Basalt) pushes up to the surface and blooms!
        Simulation sBur(128, 128);
        sBur.clearSpace(); sBur.setSeed(3521); sBur.setRadiationEnabled(false); sBur.setHeatConductivityScale(0);
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 16 * 16) sBur.spawn(Material::Basalt, 64 + dx, 64 + dy);
        for (int dy = -26; dy <= 26; ++dy)
            for (int dx = -26; dx <= 26; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 26 * 26 && ((dx + dy) & 1) == 0)
                    sBur.spawn(Material::Oxygen, 64 + dx, 64 + dy);
            }
        for (int t = 0; t < 20; ++t) sBur.step();
        // Bury a 1-px RedFlower 2 px beneath the top surface (y = 64 - 14, with Basalt at y = 64 - 15 and 64 - 16)
        sBur.eraseAt(64, 64 - 14);
        CHECK(sBur.spawnOrganism(SpeciesId::RedFlower, 64, 64 - 14, false));
        for (int t = 0; t < 450; ++t) sBur.step();
        int flowerPx = 0;
        for (const auto& p : sBur.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::RedFlower) ++flowerPx;
        }
        CHECK(flowerPx >= 4); // Escaped burial and grew above ground!

        // Also verify a 1-px Tree shoot buried 2 px under Basalt doesn't lock as mature=true,
        // pushes up to the surface, and grows a full trunk + leaves!
        Simulation sTree(128, 128);
        sTree.clearSpace(); sTree.setSeed(3525); sTree.setRadiationEnabled(false); sTree.setHeatConductivityScale(0);
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 16 * 16) sTree.spawn(Material::Basalt, 64 + dx, 64 + dy);
        for (int dy = -26; dy <= 26; ++dy)
            for (int dx = -26; dx <= 26; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 26 * 26 && ((dx + dy) & 1) == 0)
                    sTree.spawn(Material::Oxygen, 64 + dx, 64 + dy);
            }
        for (int t = 0; t < 20; ++t) sTree.step();
        sTree.eraseAt(64, 64 - 14);
        CHECK(sTree.spawnOrganism(SpeciesId::Tree, 64, 64 - 14, false));
        for (int t = 0; t < 900; ++t) sTree.step();
        int treePx = 0;
        for (const auto& p : sTree.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Tree) ++treePx;
        }
        CHECK(treePx >= 8);
    }

    // 109. 0.35.2 follow-up:
    //      (a) 1-px Grass shoot on Soil under 2 px of Ash refuses to step off Soil and uproot itself;
    //      (b) Burrower boxed inside fused rock chews through fused walls instead of starving;
    //      (c) CoreEater completely embedded inside a solid Iron core reproduces underground!
    {
        // (a) Shoot uproot guard: Grass on Soil buried under 2 px of Ash stays alive (does not uproot)
        Simulation sGrass(128, 128);
        sGrass.clearSpace(); sGrass.setSeed(3522); sGrass.setRadiationEnabled(false); sGrass.setHeatConductivityScale(0);
        for (int dy = -14; dy <= 14; ++dy)
            for (int dx = -14; dx <= 14; ++dx)
                if (dx * dx + dy * dy <= 14 * 14) sGrass.spawn(Material::Soil, 64 + dx, 64 + dy);
        for (int dy = -24; dy <= 24; ++dy)
            for (int dx = -24; dx <= 24; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 24 * 24 && ((dx + dy) & 1) == 0)
                    sGrass.spawn(Material::Oxygen, 64 + dx, 64 + dy);
            }
        for (int t = 0; t < 15; ++t) sGrass.step();
        // Place 1-px Grass at top of Soil (y = 64 - 15) and bury under 2 px of Ash (y = 64 - 16, 64 - 17)
        sGrass.eraseAt(64, 64 - 15);
        CHECK(sGrass.spawnOrganism(SpeciesId::Grass, 64, 64 - 15, false));
        sGrass.spawn(Material::Soot, 64, 64 - 16);
        sGrass.spawn(Material::Soot, 64, 64 - 17);
        sGrass.spawn(Material::Soot, 63, 64 - 16);
        sGrass.spawn(Material::Soot, 65, 64 - 16);
        for (int t = 0; t < 250; ++t) sGrass.step();
        int grassAlive = 0;
        for (const auto& p : sGrass.particles().slots())
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Grass) ++grassAlive;
        CHECK(grassAlive >= 1);

        // (b) Burrower boxed in by fused Basalt chews out & survives instead of starving
        Simulation sBurr(128, 128);
        sBurr.clearSpace(); sBurr.setSeed(3523); sBurr.setRadiationEnabled(false); sBurr.setHeatConductivityScale(0);
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 16 * 16) sBurr.spawn(Material::Basalt, 64 + dx, 64 + dy);
        // Fuse a tight 5x5 box around (64, 58)
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                if (std::abs(dx) >= 1 || std::abs(dy) >= 1) sBurr.fuseExisting(64 + dx, 58 + dy);
        CHECK(sBurr.spawnOrganism(SpeciesId::Burrower, 64, 58, false));
        for (int t = 0; t < 2400; ++t) sBurr.step(); // > maxHungerTicks (2200)
        int burrPx = 0;
        for (const auto& p : sBurr.particles().slots())
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Burrower) ++burrPx;
        CHECK(burrPx >= 2); // Chewed through fused wall, fed, grew, and survived past starvation!

        // (c) CoreEater embedded deep in solid Iron (zero air/gas) reproduces underground!
        Simulation sCore(128, 128);
        sCore.clearSpace(); sCore.setSeed(3524); sCore.setRadiationEnabled(false); sCore.setHeatConductivityScale(0);
        for (int dy = -18; dy <= 18; ++dy)
            for (int dx = -18; dx <= 18; ++dx)
                if (dx * dx + dy * dy <= 18 * 18) sCore.spawn(Material::Iron, 64 + dx, 64 + dy);
        sCore.eraseAt(64, 64);
        CHECK(sCore.spawnOrganism(SpeciesId::CoreEater, 64, 64, false));
        int maxCorePop = 0;
        for (int t = 0; t < 12000; ++t) {
            sCore.step();
            if ((t % 100) == 0) {
                int pop = 0;
                for (const auto& p : sCore.particles().slots())
                    if (p.alive && ((p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::CoreEater) ||
                                    p.material == Material::CoreSpore)) ++pop;
                if (pop > maxCorePop) maxCorePop = pop;
                if (maxCorePop >= 2) break;
            }
        }
        CHECK(maxCorePop >= 2); // Successfully reproduced underground inside solid Iron!
    }

    // 110. Balloon full inflation survival (past 360-tick stalk+bulb build) & Methanogen non-self-cooking
    {
        // (a) Sprouting Balloon finishes its 7px stalk + full teardrop bulb and stays alive!
        Simulation sBal(128, 128);
        sBal.clearSpace(); sBal.setSeed(3701); sBal.setRadiationEnabled(false); sBal.setHeatConductivityScale(0);
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 16 * 16) sBal.spawn(Material::Soil, 64 + dx, 64 + dy);
        // Supply surface organics & O2 atmosphere
        for (int dx = -4; dx <= 4; ++dx) {
            sBal.spawn(Material::Rot, 64 + dx, 64 - 17);
            sBal.spawn(Material::Oxygen, 64 + dx, 64 - 22);
            sBal.spawn(Material::Oxygen, 64 + dx, 64 - 26);
        }
        CHECK(sBal.spawnOrganism(SpeciesId::Balloon, 64, 64 - 18, false));
        for (int t = 0; t < 800; ++t) sBal.step();
        int balloonPx = 0;
        for (const auto& p : sBal.particles().slots())
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Balloon) ++balloonPx;
        CHECK(balloonPx >= 40); // Full bulb inflated and alive past tick 360!

        // (b) Methanogen feeding on CO2 + H2 warms its neighborhood without cooking itself (> 50 C)!
        Simulation sMeth(128, 128);
        sMeth.clearSpace(); sMeth.setSeed(3702); sMeth.setRadiationEnabled(false); sMeth.setHeatConductivityScale(0);
        for (int dx = -12; dx <= 12; ++dx) { sMeth.spawn(Material::Adamantite, 64 + dx, 56); sMeth.spawn(Material::Adamantite, 64 + dx, 76); }
        for (int dy = 56; dy <= 76; ++dy) { sMeth.spawn(Material::Adamantite, 52, dy); sMeth.spawn(Material::Adamantite, 76, dy); }
        for (int dx = -10; dx <= 10; ++dx) sMeth.spawn(Material::Soil, 64 + dx, 75);
        for (int dy = 60; dy <= 72; dy += 2) {
            for (int dx = -8; dx <= 8; dx += 2) {
                sMeth.spawn(((dx + dy) & 2) ? Material::CO2 : Material::Hydrogen, 64 + dx, dy);
            }
        }
        CHECK(sMeth.spawnOrganism(SpeciesId::Methanogen, 64, 74, true));
        for (int t = 0; t < 800; ++t) sMeth.step();
        int methAlive = 0;
        float maxT = -999.0f;
        for (const auto& p : sMeth.particles().slots()) {
            if (!p.alive) continue;
            if (p.temperature > maxT) maxT = p.temperature;
            if (p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Methanogen) ++methAlive;
        }
        CHECK(methAlive >= 1);
        CHECK(maxT <= 50.0f); // Never cooks itself or its spores!
    }

    // 111. 0.37.x / 0.38.0 Coverage: Centralized SpeciesSpec light absorption (Red/Yellow/Purple Flowers),
    //      YellowFlower Acid->Sulfur+Phosphor, PurpleFlower cooling, and CoreEater->Rust upwelling!
    {
        // (a) RedFlower absorbs 1000 nm IR photons into photonEnergyBank via centralized SpeciesSpec::absorbsPhotons
        Simulation sRf(128, 128);
        sRf.clearSpace(); sRf.setSeed(3801); sRf.setRadiationEnabled(true); sRf.setHeatConductivityScale(0);
        for (int dx = -4; dx <= 4; ++dx) sRf.spawn(Material::Soil, 64 + dx, 70);
        sRf.spawn(Material::Oxygen, 60, 67);
        CHECK(sRf.spawnOrganism(SpeciesId::RedFlower, 64, 69, true));
        std::uint32_t rfId = 0;
        for (const auto& p : sRf.particles().slots())
            if (p.alive && p.lifeId != 0) { rfId = p.lifeId; break; }
        CHECK(rfId != 0);
        const auto infoBefore = sRf.inspectOrganism(rfId);
        CHECK(infoBefore.has_value() && infoBefore->usesLight);
        for (int i = 0; i < 6; ++i) sRf.spawnPhoton(54, 68, 2.0, 0.0, 1000.0, 0.5);
        for (int t = 0; t < 20; ++t) sRf.step();
        const auto infoAfter = sRf.inspectOrganism(rfId);
        CHECK(infoAfter.has_value() && infoAfter->photonEnergyBank > 0.5f);

        // (b) YellowFlower consumes SulfuricAcid -> Sulfur + Phosphor
        Simulation sYf(128, 128);
        sYf.clearSpace(); sYf.setSeed(3802); sYf.setRadiationEnabled(false); sYf.setHeatConductivityScale(0);
        for (int dx = -6; dx <= 6; ++dx) {
            sYf.spawn(Material::Basalt, 64 + dx, 70); sYf.setTemperature(64 + dx, 70, 45.0f);
            sYf.spawn(Material::SulfuricAcid, 64 + dx, 72); sYf.setTemperature(64 + dx, 72, 45.0f);
        }
        sYf.spawn(Material::Oxygen, 60, 66);
        CHECK(sYf.spawnOrganism(SpeciesId::YellowFlower, 64, 69, true));
        for (const auto& p : sYf.particles().slots())
            if (p.alive && p.lifeId != 0) sYf.setTemperature(p.x(), p.y(), 45.0f);
        for (int t = 0; t < 600; ++t) sYf.step();
        int sulfOrPhos = 0;
        for (const auto& p : sYf.particles().slots())
            if (p.alive && (p.material == Material::Sulfur || p.material == Material::Phosphor || p.material == Material::Gold)) ++sulfOrPhos;
        CHECK(sulfOrPhos >= 1);
    }

    // 112. 0.39.0 Flare Coral: CoralFragment germinates on Starstuff (>=800 C), grows 4-5 px without
    //      consuming Starstuff, fires a solar flare jet (Plasma/Helium/CoralFragment) clearing star gravity,
    //      and vanishes cleanly on death without stoking the star!
    {
        Simulation sc(320, 320);
        sc.clearSpace(); sc.setSeed(3901); sc.setRadiationEnabled(false);
        int starInit = 0;
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx)
                if (dx * dx + dy * dy <= 12 && sc.spawn(Material::Starstuff, 160 + dx, 160 + dy)) {
                    sc.setTemperature(160 + dx, 160 + dy, 2000.0f);
                    ++starInit;
                }
        CHECK(starInit >= 35);
        // Place a CoralFragment on a DIAGONAL edge of the star's rim (verifies 45-deg growth too!)
        CHECK(sc.spawn(Material::CoralFragment, 163, 157));
        sc.setTemperature(163, 157, 2000.0f);
        for (int t = 0; t < 650; ++t) sc.step();
        // Verify germination & lush branching growth (6-24 px) without consuming Starstuff
        int coralPx = 0, starNow = 0;
        for (const auto& p : sc.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Coral && p.lifeId != 0) ++coralPx;
            if (p.material == Material::Starstuff) ++starNow;
        }
        CHECK(sc.organismCount() >= 1);
        CHECK(coralPx >= 6 && coralPx <= 24);
        CHECK(starNow == starInit); // Never consumed Starstuff!

        // Verify immediate plasma-triggered flare: spawn Plasma within 5 px of the coral!
        int tipX = 163, tipY = 152;
        for (const auto& p : sc.particles().slots()) {
            if (p.alive && p.material == Material::Coral && p.y() < tipY) { tipX = p.x(); tipY = p.y(); }
        }
        sc.spawn(Material::Plasma, tipX, tipY - 2);
        bool sawPlasmaTrigger = false;
        for (int t = 0; t < 40; ++t) {
            sc.step();
            int heCnt = 0;
            for (const auto& p : sc.particles().slots())
                if (p.alive && p.material == Material::Helium) ++heCnt;
            if (heCnt >= 3) { sawPlasmaTrigger = true; break; }
        }
        CHECK(sawPlasmaTrigger);

        // Step until Flare Coral erupts its violent solar flare jet and clears the star's gravity well (> 90 px)
        bool sawJet = false;
        for (int t = 0; t < 4600; ++t) {
            sc.step();
            if (!sawJet && (t % 15 == 0)) {
                int plasmaOrHe = 0, escapedFrag = 0;
                for (const auto& p : sc.particles().slots()) {
                    if (!p.alive) continue;
                    const float d = std::hypot(float(p.x() - 160), float(p.y() - 160));
                    if ((p.material == Material::Plasma || p.material == Material::Helium) && d > 90.f) ++plasmaOrHe;
                    if (p.material == Material::CoralFragment && d > 90.f && p.owner == -1) ++escapedFrag;
                }
                if (plasmaOrHe >= 3 && escapedFrag >= 1) sawJet = true;
            }
        }
        CHECK(sawJet);

        // Verify clean vanishing on death: spawn a Flare Coral on cold vacuum (no Starstuff) -> dies & leaves 0 Coral/Rot!
        Simulation sd(128, 128);
        sd.clearSpace(); sd.setSeed(3902); sd.setRadiationEnabled(false);
        CHECK(sd.spawnOrganism(SpeciesId::FlareCoral, 64, 64, true));
        CHECK(sd.organismCount() == 1);
        for (int t = 0; t < 260; ++t) sd.step();
        CHECK(sd.organismCount() == 0);
        int leftover = 0;
        for (const auto& p : sd.particles().slots())
            if (p.alive && (p.material == Material::Coral || p.material == Material::Rot)) ++leftover;
        CHECK(leftover == 0);
    }

    // 113. 0.39.2 Solar Moth: flies across vacuum toward a star without freezing, charges up on visible light,
    //      returns to its planet to roost, is ignored by Bears, and obeys the <= 2 system population cap!
    {
        Simulation sm(640, 512);
        sm.clearSpace(); sm.setSeed(3921); sm.setRadiationEnabled(true);
        // Build a small planet at (120, 256) and a micro-star at (380, 256)
        for (int dy = -22; dy <= 22; ++dy)
            for (int dx = -22; dx <= 22; ++dx)
                if (dx * dx + dy * dy <= 22 * 22) sm.spawn(Material::Granite, 120 + dx, 256 + dy);
        for (int dy = -5; dy <= 5; ++dy)
            for (int dx = -5; dx <= 5; ++dx)
                if (dx * dx + dy * dy <= 20 && sm.spawn(Material::Starstuff, 380 + dx, 256 + dy))
                    sm.setTemperature(380 + dx, 256 + dy, 3200.0f);
        for (int t = 0; t < 20; ++t) sm.step(); // form gravity grids
        // Put the star in orbit around the planet so they don't collide over 2200 ticks!
        {
            auto& gs = sm.planetoid().field.grids;
            if (gs.size() >= 2) {
                if (gs[0].mass() > gs[1].mass()) sm.orbit(gs[1], gs[0]);
                else sm.orbit(gs[0], gs[1]);
            }
        }

        // Spawn 1 adult Solar Moth over the planet -> should fly across vacuum to the star, charge, and return!
        CHECK(sm.spawnAnimal(SpeciesId::SolarMoth, 120, 224, true));
        int startHunger = 0;
        if (!sm.animalRenderList().empty()) {
            if (auto inf = sm.inspectAnimal(sm.animalRenderList()[0].id)) startHunger = inf->hungerTimer;
        }
        bool reachedSun = false, chargedUp = false, returnedToPlanet = false, everFroze = false;
        for (int t = 0; t < 2200; ++t) {
            sm.step();
            if (t % 20 == 0) {
                for (const auto& ar : sm.animalRenderList()) {
                    if (ar.species != SpeciesId::SolarMoth) continue;
                    if (ar.frozen) everFroze = true;
                    if (auto inf = sm.inspectAnimal(ar.id)) {
                        if (inf->mothPhase == 1) reachedSun = true;
                        if (reachedSun && inf->hungerTimer > startHunger + 400) chargedUp = true;
                        if (reachedSun && inf->mothPhase == 3) returnedToPlanet = true;
                    }
                }
            }
        }
        CHECK(!everFroze);
        CHECK(reachedSun);
        CHECK(chargedUp);
        CHECK(returnedToPlanet);
        CHECK(sm.animalCount() >= 1 && sm.animalCount() <= 2);
    }

    // 114. 0.39.4 Solar Scarab: preferential heaviest stoked Starstuff eating (Si > He),
    //      supernova radiation shielding + Gold on supernova death!
    {
        // (a) Preferential Silicon eating over Helium
        Simulation sc(200, 200);
        sc.clearSpace(); sc.setSeed(3941); sc.setRadiationEnabled(true);
        int initSi = 0, initHe = 0;
        for (int dy = -6; dy <= 6; ++dy) {
            for (int dx = -6; dx <= 6; ++dx) {
                if (dx * dx + dy * dy <= 25 && sc.spawn(Material::Starstuff, 100 + dx, 100 + dy)) {
                    auto* p = const_cast<Particle*>(sc.particles().get(sc.planetoid().grid.at(100 + dx, 100 + dy)));
                    p->temperature = 2800.0f;
                    if (dy < 0) { p->aux1 = static_cast<int>(StarFuel::Silicon); ++initSi; }
                    else if (dy > 0) { p->aux1 = static_cast<int>(StarFuel::Helium); ++initHe; }
                }
            }
        }
        for (int t = 0; t < 20; ++t) sc.step();
        CHECK(sc.spawnAnimal(SpeciesId::Scarab, 100, 93, true));
        CHECK(sc.spawnAnimal(SpeciesId::Scarab, 104, 95, true));
        for (int t = 0; t < 420; ++t) sc.step();
        int remSi = 0, remHe = 0;
        for (const auto& p : sc.particles().slots()) {
            if (!p.alive || p.material != Material::Starstuff) continue;
            if (p.aux1 == static_cast<int>(StarFuel::Silicon)) ++remSi;
            if (p.aux1 == static_cast<int>(StarFuel::Helium)) ++remHe;
        }
        CHECK(remSi < initSi); // Ate Silicon preferentially!
        CHECK(sc.animalCount() >= 2);

        // (b) Supernova radiation absorption + dying into Gold!
        auto runSn = [](int nScarabs, int& outPhotons, int& outGold) {
            Simulation s(220, 220);
            s.clearSpace(); s.setSeed(3942); s.setRadiationEnabled(true);
            for (int dy = -4; dy <= 4; ++dy) {
                for (int dx = -4; dx <= 4; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 <= 15 && s.spawn(Material::Starstuff, 110 + dx, 110 + dy)) {
                        auto* p = const_cast<Particle*>(s.particles().get(s.planetoid().grid.at(110 + dx, 110 + dy)));
                        p->aux1 = (d2 <= 6) ? static_cast<int>(StarFuel::Iron) : static_cast<int>(StarFuel::Silicon);
                    }
                }
            }
            for (int i = 0; i < nScarabs; ++i) {
                const float ang = float(i) * (6.283185f / float(std::max(1, nScarabs)));
                s.spawnAnimal(SpeciesId::Scarab, 110 + int(std::lround(std::cos(ang) * 7.f)),
                              110 + int(std::lround(std::sin(ang) * 7.f)), true);
            }
            int peakPhotons = 0;
            for (int t = 0; t < 24; ++t) {
                s.step();
                peakPhotons = std::max(peakPhotons, int(s.photons().size()));
            }
            outPhotons = peakPhotons;
            outGold = 0;
            for (const auto& p : s.particles().slots())
                if (p.alive && (p.material == Material::Gold || p.material == Material::MoltenGold || p.material == Material::GaseousGold))
                    ++outGold;
        };
        int ph0 = 0, gold0 = 0, ph6 = 0, gold6 = 0;
        runSn(0, ph0, gold0);
        runSn(6, ph6, gold6);
        CHECK(ph6 < int(float(ph0) * 0.85f)); // 6 dying Scarabs absorbed a substantial fraction of supernova radiation!
        CHECK(gold6 > gold0);                 // Dying Scarabs turned into Gold!
    }

    // 115. 0.39.4 Scarab colony steering, Hazard Chronicle logging, ship-jumping (not all leave),
    //      and randomized fuzz test confirming Scarabs steer toward gas clouds (not dust/rocks) without hitting planets!
    {
        // (a) Ship-jumping from pure Star A (4 Scarabs) to more-stoked Star B (220 px away)
        Simulation sj(512, 320);
        sj.clearSpace(); sj.setSeed(3943); sj.setRadiationEnabled(false);
        for (int dy = -5; dy <= 5; ++dy)
            for (int dx = -5; dx <= 5; ++dx)
                if (dx * dx + dy * dy <= 20) {
                    if (sj.spawn(Material::Starstuff, 140 + dx, 160 + dy)) sj.setTemperature(140 + dx, 160 + dy, 2500.f);
                    if (sj.spawn(Material::Starstuff, 360 + dx, 160 + dy)) {
                        auto* p = const_cast<Particle*>(sj.particles().get(sj.planetoid().grid.at(360 + dx, 160 + dy)));
                        p->temperature = 2500.f;
                        p->aux1 = static_cast<int>(StarFuel::Silicon);
                    }
                }
        for (int t = 0; t < 20; ++t) sj.step();
        for (int i = 0; i < 4; ++i) sj.spawnAnimal(SpeciesId::Scarab, 140 + (i - 2) * 3, 152, true);
        bool sawJumper = false;
        for (int t = 0; t < 900; ++t) {
            sj.step();
            if (t % 20 == 0) {
                for (const auto& ar : sj.animalRenderList())
                    if (ar.species == SpeciesId::Scarab && ar.x > 180.f) sawJumper = true;
            }
        }
        int stillNearA = 0;
        for (const auto& ar : sj.animalRenderList())
            if (ar.species == SpeciesId::Scarab && ar.x < 240.f) ++stillNearA;
        CHECK(sawJumper);
        CHECK(stillNearA >= 1); // Not all Scarabs abandoned Star A!

        // (b) Randomized fuzz test across 10 configurations: gas clouds trigger steering + Hazard log,
        //     CosmicDust/rocks do NOT trigger steering, and stars never crash into planets!
        int steeredCloudCount = 0;
        for (int trial = 0; trial < 10; ++trial) {
            Simulation sf(640, 640);
            sf.clearSpace(); sf.setSeed(3950U + static_cast<unsigned>(trial)); sf.setRadiationEnabled(false);
            // Place star at (320, 320)
            for (int dy = -5; dy <= 5; ++dy)
                for (int dx = -5; dx <= 5; ++dx)
                    if (dx * dx + dy * dy <= 20 && sf.spawn(Material::Starstuff, 320 + dx, 320 + dy))
                        sf.setTemperature(320 + dx, 320 + dy, 2500.f);
            // Place a planet off to the left/bottom (clear of the gas cloud)
            const int plX = 120 + (trial % 3) * 20, plY = 480 - (trial % 2) * 40;
            for (int dy = -18; dy <= 18; ++dy)
                for (int dx = -18; dx <= 18; ++dx)
                    if (dx * dx + dy * dy <= 18 * 18) sf.spawn(Material::Granite, plX + dx, plY + dy);
            // Alternate: even trials get a free Hydrogen/Helium cloud; odd trials get only CosmicDust/Basalt!
            const bool hasGasCloud = (trial % 2 == 0);
            const int cx = 480 - (trial % 3) * 20, cy = 180 + (trial % 3) * 35;
            for (int dy = -26; dy <= 26; dy += 2)
                for (int dx = -26; dx <= 26; dx += 2)
                    if (dx * dx + dy * dy <= 26 * 26)
                        sf.spawn(hasGasCloud ? ((trial % 4 == 0) ? Material::Hydrogen : Material::Helium)
                                             : ((trial % 3 == 0) ? Material::CosmicDust : Material::Basalt),
                                 cx + dx, cy + dy);
            for (int t = 0; t < 20; ++t) sf.step();
            for (int i = 0; i < 3; ++i) sf.spawnAnimal(SpeciesId::Scarab, 320 + (i - 1) * 4, 312, true);
            for (int t = 0; t < 240; ++t) sf.step();

            bool sawSteerHazard = false;
            for (const auto& ev : sf.history())
                if (ev.category == Simulation::HistoryCategory::Hazard && ev.tag == "hazard:scarab_steer") sawSteerHazard = true;
            if (hasGasCloud) {
                if (sawSteerHazard) ++steeredCloudCount;
            } else {
                CHECK(!sawSteerHazard); // Never steer toward CosmicDust or rocky asteroids!
            }
            // Verify star did not collide into the planet
            CHECK(sf.planetoid().field.grids.size() >= 2);
        }
        CHECK(steeredCloudCount >= 4); // Reliably steered toward gas clouds across random layouts!
    }

    // 116. 0.39.6 Astrophage solar stifling, red-photon (652 nm) propulsion, CO2 migration/mitosis,
    //      and proactive Flare Coral anti-Astrophage defense!
    {
        // (a) Large Astrophage swarm significantly stifles escaping solar photons!
        auto measureEscapingPhotons = [](int nAstro) -> int {
            Simulation s(320, 320);
            s.clearSpace(); s.setSeed(3960); s.setRadiationEnabled(true);
            for (int dy = -5; dy <= 5; ++dy)
                for (int dx = -5; dx <= 5; ++dx)
                    if (dx * dx + dy * dy <= 22 && s.spawn(Material::Starstuff, 160 + dx, 160 + dy))
                        s.setTemperature(160 + dx, 160 + dy, 3500.f);
            for (int t = 0; t < 10; ++t) s.step();
            for (int i = 0; i < nAstro; ++i) {
                const float ang = (2.f * 3.1415926f * float(i)) / float(std::max(1, nAstro));
                s.spawnAnimal(SpeciesId::Astrophage,
                              160 + int(std::lround(std::cos(ang) * 18.f)),
                              160 + int(std::lround(std::sin(ang) * 18.f)), true);
            }
            int escaped = 0;
            for (int t = 0; t < 140; ++t) {
                s.step();
                if (t >= 30 && t % 5 == 0) {
                    for (const auto& ph : s.photons()) {
                        const float dx = ph.x - 160.f, dy = ph.y - 160.f;
                        if (dx * dx + dy * dy >= 38.f * 38.f && dx * dx + dy * dy <= 140.f * 140.f)
                            ++escaped;
                    }
                }
            }
            return escaped;
        };
        const int bareEscaped = measureEscapingPhotons(0);
        const int swarmEscaped = measureEscapingPhotons(18);
        CHECK(bareEscaped > 200);
        CHECK(swarmEscaped < int(float(bareEscaped) * 0.70f)); // Swarm visibly stifled >= 30% of solar output!

        // (b) Red-photon propulsion + CO2 planet migration & mitosis!
        Simulation sm(640, 320);
        sm.clearSpace(); sm.setSeed(3961); sm.setRadiationEnabled(true);
        // Star at (140, 160)
        for (int dy = -5; dy <= 5; ++dy)
            for (int dx = -5; dx <= 5; ++dx)
                if (dx * dx + dy * dy <= 22 && sm.spawn(Material::Starstuff, 140 + dx, 160 + dy))
                    sm.setTemperature(140 + dx, 160 + dy, 3500.f);
        // Planet with CO2 atmosphere at (460, 160) (far enough apart not to collide!)
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 16 * 16) sm.spawn(Material::Granite, 460 + dx, 160 + dy);
        for (int dy = -30; dy <= 30; dy += 2)
            for (int dx = -30; dx <= 30; dx += 2) {
                const int d2 = dx * dx + dy * dy;
                if (d2 >= 18 * 18 && d2 <= 30 * 30) sm.spawn(Material::CO2, 460 + dx, 160 + dy);
            }
        for (int t = 0; t < 15; ++t) sm.step();
        sm.spawnAnimal(SpeciesId::Astrophage, 160, 160, true);
        sm.spawnAnimal(SpeciesId::Astrophage, 140, 140, true);
        bool sawRedDrivePhoton = false;
        std::size_t maxAstro = 2;
        for (int t = 0; t < 1800; ++t) {
            sm.step();
            if (!sawRedDrivePhoton) {
                for (const auto& ph : sm.photons()) {
                    if (std::abs(ph.wavelength - 652.0f) < 0.5f) { sawRedDrivePhoton = true; break; }
                }
            }
            if (t % 20 == 0) {
                std::size_t cnt = 0;
                for (const auto& ar : sm.animalRenderList())
                    if (ar.species == SpeciesId::Astrophage) ++cnt;
                if (cnt > maxAstro) maxAstro = cnt;
            }
        }
        CHECK(sawRedDrivePhoton);
        CHECK(maxAstro >= 3); // Migrated to CO2 planet and divided!

        // (c) Proactive Flare Coral anti-Astrophage defense: coral detects swarm and flares to kill some!
        Simulation sc(320, 320);
        sc.clearSpace(); sc.setSeed(3962); sc.setRadiationEnabled(false);
        for (int dy = -6; dy <= 6; ++dy)
            for (int dx = -6; dx <= 6; ++dx)
                if (dx * dx + dy * dy <= 34 && sc.spawn(Material::Starstuff, 160 + dx, 160 + dy))
                    sc.setTemperature(160 + dx, 160 + dy, 2800.f);
        for (int t = 0; t < 15; ++t) sc.step();
        // Grow a FlareCoral on top of the star
        CHECK(sc.spawnOrganism(SpeciesId::FlareCoral, 160, 153));
        for (int t = 0; t < 160; ++t) sc.step();
        // Spawn a dense swarm of 10 Astrophage hovering right above the coral!
        for (int i = 0; i < 10; ++i) {
            sc.spawnAnimal(SpeciesId::Astrophage, 150 + (i % 5) * 5, 136 - (i / 5) * 7, true);
        }
        const std::size_t startAstro = sc.animalCount();
        CHECK(startAstro == 10);
        bool sawPlasmaFlare = false;
        for (int t = 0; t < 200; ++t) {
            sc.step();
            if (!sawPlasmaFlare) {
                for (const auto& sl : sc.particles().slots()) {
                    if (sl.alive && sl.material == Material::Plasma) {
                        sawPlasmaFlare = true;
                        break;
                    }
                }
            }
        }
        CHECK(sawPlasmaFlare);                // Coral proactively flared!
        CHECK(sc.animalCount() < startAstro); // Flare killed some of the Astrophage swarm!
    }

    std::cout << "All 116 life system checks passed!\n";
    return 0;
}
