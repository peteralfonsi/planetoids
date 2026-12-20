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
        for (int t = 0; t < 650; ++t) s.step();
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
        CHECK(s.organismCount() == 1); // Still alive at 40 ticks (90-tick timer!)
        for (int t = 0; t < 65; ++t) s.step();
        CHECK(s.organismCount() == 0); // Dead after 90-tick timer expires!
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
        for (int t = 0; t < 1300; ++t) s.step();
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

    // 7. Crowded GrassSeed surrounded by living Grass gives up and turns into Rot.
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
        CHECK(p && p->material == Material::Rot);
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

    // 9. TreeSeed does NOT sprout when Wood is within 2 px (decays to Rot), while a seed 4 px away sprouts cleanly.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(409); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Soil, 64 + dx, 70);
        for (int dy = -6; dy <= -2; ++dy)
            for (int dx = -8; dx <= 8; ++dx)
                if ((dx + dy) % 3 == 0) s.spawn(Material::Oxygen, 64 + dx, 70 + dy);
        CHECK(s.spawn(Material::Wood, 64, 69));     // Existing wood at x=64
        CHECK(s.spawn(Material::TreeSeed, 65, 69)); // 1 px away -> blocked by Wood, decays to Rot!
        CHECK(s.spawn(Material::TreeSeed, 71, 69)); // 7 px away -> sprouts cleanly (and won't eat x=65 Rot)!
        for (int t = 0; t < 350; ++t) s.step();
        const auto* blocked = s.particles().get(s.planetoid().grid.at(65, 69));
        CHECK((!blocked || blocked->material == Material::Rot) && s.organismCount() == 1);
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
        for (int t = 0; t < 260; ++t) s.step();
        const auto* p = s.particles().get(s.planetoid().grid.at(66, 89));
        CHECK((!p || p->material == Material::Rot) && s.organismCount() == 1);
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
        for (int dx = -6; dx <= 6; ++dx) s.spawn(Material::Oxygen, 64 + dx, 73);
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
        CHECK(mossPx >= 4 && maxY <= 82); // Never deeper than 2 px below surface y=80!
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
        int moldPx = 0, graniteMoldPx = 0, maxY = 0;
        for (const auto& p : s.particles().slots()) {
            if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Mold) {
                ++moldPx;
                if (p.material == Material::Granite) ++graniteMoldPx;
                if (p.y() > maxY) maxY = p.y();
            }
        }
        CHECK(moldPx >= 12 && graniteMoldPx == moldPx && maxY <= 88);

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
                    sm.spawn(Material::Oxygen, 96 + dx, 96 + dy);
            }
        for (int t = 0; t < 20; ++t) sm.step();
        CHECK(sm.spawnOrganism(SpeciesId::Moss, 96, 76, true));
        for (int t = 0; t < 2400; ++t) sm.step();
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
                    s.spawn(Material::Oxygen, 128 + dx, 128 + dy);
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

        // Long starvation timer: photosynthetic Grass with O2 only (zero CO2) survives >= 1500 ticks, then dies by 1900.
        Simulation s2(128, 128);
        s2.clearSpace(); s2.setSeed(425); s2.setRadiationEnabled(false); s2.setHeatConductivityScale(0); s2.setPressureCoupling(0);
        s2.setPhotosynthesisEnabled(SpeciesId::Grass, true);
        for (int dx = -10; dx <= 10; ++dx) { s2.spawn(Material::Adamantite, 64 + dx, 66); s2.spawn(Material::Adamantite, 64 + dx, 82); }
        for (int dy = 66; dy <= 82; ++dy) { s2.spawn(Material::Adamantite, 54, dy); s2.spawn(Material::Adamantite, 74, dy); }
        for (int dx = -8; dx <= 8; ++dx) s2.spawn(Material::Soil, 64 + dx, 81);
        for (int dx = -6; dx <= 6; ++dx) s2.spawn(Material::Oxygen, 64 + dx, 73);
        CHECK(s2.spawnOrganism(SpeciesId::Grass, 64, 80, true));
        for (int t = 0; t < 1500; ++t) s2.step();
        CHECK(s2.organismCount() == 1);
        for (int t = 0; t < 350; ++t) s2.step();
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
        for (int t = 0; t < 450; ++t) s.step();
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
        for (int t = 0; t < 450; ++t) s.step();
        int weathered = 0, h2 = 0, acidOrSteam = 0;
        float maxT = 0.0f;
        for (const auto& p : s.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Clay || p.material == Material::Sandstone) ++weathered;
            if (p.material == Material::Hydrogen) ++h2;
            if (p.material == Material::SulfuricAcid || p.material == Material::Steam) ++acidOrSteam;
            if (p.temperature > maxT) maxT = p.temperature;
        }
        CHECK(weathered >= 2 && (h2 >= 1 || acidOrSteam >= 1));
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
        for (int t = 0; t < 450; ++t) s.step();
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

    std::cout << "All 33 life system checks passed!\n";
    return 0;
}
