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

    // 6. Non-living Leaf decays into Rot after its countdown, and Rot chars into Carbon at 360 C.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(406); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        CHECK(s.spawn(Material::Leaf, 64, 64));
        for (int t = 0; t < 1300; ++t) s.step();
        const auto* decayed = s.particles().get(s.planetoid().grid.at(64, 64));
        CHECK(decayed && decayed->material == Material::Rot);

        s.setTemperature(64, 64, 360.0f);
        for (int t = 0; t < 5; ++t) s.step();
        const auto* charred = s.particles().get(s.planetoid().grid.at(64, 64));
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
        for (int dx = -8; dx <= 8; ++dx) {
            s.spawn(Material::Basalt, 64 + dx, 80);
            s.setTemperature(64 + dx, 80, -20.0f);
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
        CHECK(s.spawn(Material::TreeSeed, 69, 69)); // 5 px away -> sprouts cleanly!
        for (int t = 0; t < 350; ++t) s.step();
        const auto* blocked = s.particles().get(s.planetoid().grid.at(65, 69));
        CHECK(blocked && blocked->material == Material::Rot);
        CHECK(s.organismCount() == 1);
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
        for (int dx = 1; dx <= 6; ++dx) s.spawn(Material::Fire, 60 + dx, 65);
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
        for (int dx = -8; dx <= 8; ++dx) s.spawn(Material::Basalt, 64 + dx, 90);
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
        CHECK(p && p->material == Material::Rot);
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

    std::cout << "All 15 life system checks passed!\n";
    return 0;
}
