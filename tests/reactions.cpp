#include "Simulation.hpp"
#include "ThreadPool.hpp"
#include <atomic>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(std::string("line ") + std::to_string(__LINE__) + ": " #__VA_ARGS__); } while (false)

int main() {
    // 1. Fire decays into Smoke ~50% of the time and vanishes ~50% of the time.
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(101);
        s.setRadiationEnabled(false);
        for (int i = 0; i < 200; ++i)
            s.spawn(Material::Fire, 40 + (i % 20) * 4, 40 + (i / 20) * 4);
        for (int t = 0; t < 130; ++t) s.step();
        int fire = 0, smoke = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Fire) ++fire;
                if (p->material == Material::Smoke) ++smoke;
            }
        }
        CHECK(fire == 0);
        CHECK(smoke >= 65 && smoke <= 135);
    }

    // 2. Sparse Hydrogen + Oxygen + Fire propagates across gaps and decays into Steam (not Smoke).
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(102);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Sparse H2 + O2 cloud (checkerboard with 2-px gaps)
        for (int y = 0; y < 14; y += 2) {
            for (int x = 0; x < 14; x += 2) {
                s.spawn(((x + y) % 4 == 0) ? Material::Hydrogen : Material::Oxygen, 110 + x, 110 + y);
            }
        }
        s.spawn(Material::Fire, 117, 117);
        for (int t = 0; t < 140; ++t) s.step();
        int steam = 0, water = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Steam) ++steam;
                if (p->material == Material::Water) ++water;
            }
        }
        CHECK(steam + water >= 15);
    }

    // 3. Wood + Fire + Oxygen burns (including fused Wood!) into CO2 (~75%) and Steam (~25%).
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(103);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Fused wooden plank surrounded by Oxygen + a Fire spark
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 12; ++x)
                s.spawnFused(Material::Wood, 120 + x, 126 + y);
        for (int y = -5; y <= 9; ++y)
            for (int x = -5; x <= 16; ++x)
                if (!s.planetoid().grid.at(120 + x, 126 + y) && ((x + y) & 1) == 0)
                    s.spawn(Material::Oxygen, 120 + x, 126 + y);
        for (int dx = 2; dx <= 9; ++dx) s.spawn(Material::Fire, 120 + dx, 125);
        for (int t = 0; t < 240; ++t) s.step();
        int woodLeft = 0, co2 = 0, steam = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Wood) ++woodLeft;
                if (p->material == Material::CO2) ++co2;
                if (p->material == Material::Steam || p->material == Material::Water) ++steam;
            }
        }
        CHECK(woodLeft < 54); // Wood actively burned!
        CHECK(co2 >= 4);
        CHECK(steam >= 1);
    }

    // 4. Wood spontaneously ignites at >= 320 C in Oxygen (no Fire), and chars into Carbon in vacuum.
    {
        // 4a: Spontaneous ignition in Oxygen
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(104);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x) {
                s.spawn(Material::Wood, 126 + x, 126 + y);
                s.setTemperature(126 + x, 126 + y, 360.0f);
            }
        for (int x = 124; x <= 132; ++x) s.spawn(Material::Oxygen, x, 124);
        int sawFire = 0;
        for (int t = 0; t < 40; ++t) {
            s.step();
            for (auto h : s.particles().activeHandles())
                if (const auto* p = s.particles().get(h); p && p->material == Material::Fire) ++sawFire;
        }
        CHECK(sawFire > 0);

        // 4b: Pyrolysis into Carbon when heated to 550 C without Oxygen
        Simulation vac(128, 128);
        vac.clearSpace();
        vac.setSeed(105);
        vac.setRadiationEnabled(false);
        vac.setHeatConductivityScale(0);
        vac.spawn(Material::Wood, 64, 64);
        vac.setTemperature(64, 64, 550.0f);
        for (int t = 0; t < 5; ++t) vac.step();
        const auto* p = vac.particles().get(vac.planetoid().grid.at(64, 64));
        CHECK(p && p->material == Material::Carbon);
    }

    // 5. Oil burns slowly in presence of Fire + Oxygen.
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(106);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 10; ++x)
                s.spawn(Material::Oil, 122 + x, 128 + y);
        for (int x = 120; x <= 134; ++x) {
            s.spawn(Material::Oxygen, x, 126);
            s.spawn(Material::Oxygen, x, 125);
        }
        for (int x = 124; x <= 129; ++x) s.spawn(Material::Fire, x, 127);
        for (int t = 0; t < 160; ++t) s.step();
        int oilLeft = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Oil) ++oilLeft;
        CHECK(oilLeft < 40);
    }

    // 6. Platinum catalyzes Oil + Oxygen -> CO2 + CO2 while Platinum itself is conserved.
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(107);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int x = 0; x < 4; ++x) s.spawn(Material::Platinum, 126 + x, 128);
        for (int x = 0; x < 6; ++x) s.spawn(Material::Oil, 125 + x, 129);
        for (int x = 0; x < 6; ++x) s.spawn(Material::Oxygen, 125 + x, 127);
        for (int t = 0; t < 60; ++t) s.step();
        int plat = 0, co2 = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Platinum) ++plat;
                if (p->material == Material::CO2) ++co2;
            }
        }
        CHECK(plat == 4);
        CHECK(co2 >= 4);
    }

    // 7. Nitroglycerin: liquid explosive, rapid multi-tick burn (not all in 1 tick), medium pressure + fire, no O2 needed.
    {
        CHECK(isLiquid(Material::Nitroglycerin));
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(108);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Strip of 20x3 Nitroglycerin in vacuum (no O2!)
        for (int y = 0; y < 3; ++y)
            for (int x = 0; x < 20; ++x)
                s.spawn(Material::Nitroglycerin, 118 + x, 128 + y);
        // Sits inert for 10 ticks without Fire/heat
        for (int t = 0; t < 10; ++t) s.step();
        int nitroBefore = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Nitroglycerin) ++nitroBefore;
        CHECK(nitroBefore == 60);

        // Ignite left edge with Fire
        s.spawn(Material::Fire, 117, 129);
        s.step();
        int nitroAfter1 = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Nitroglycerin) ++nitroAfter1;
        CHECK(nitroAfter1 > 0); // NOT all detonated in tick 1!

        float peakP = 0.0f;
        int peakFire = 0;
        for (int t = 0; t < 35; ++t) {
            s.step();
            int fireNow = 0;
            for (auto h : s.particles().activeHandles())
                if (const auto* p = s.particles().get(h); p && p->material == Material::Fire) ++fireNow;
            peakFire = std::max(peakFire, fireNow);
            peakP = std::max(peakP, std::abs(s.pressure().sample(128, 129).p));
        }
        int nitroAfter = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Nitroglycerin) ++nitroAfter;
        CHECK(nitroAfter < 10);
        CHECK(peakFire >= 40);
        CHECK(peakP >= 20.0f);
    }

    // 8. Thermite: normal powder until Fire ignites it, then whole connected mass goes off in ~1-2 ticks (no O2).
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(109);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int y = 0; y < 5; ++y)
            for (int x = 0; x < 10; ++x)
                s.spawn(Material::Thermite, 123 + x, 126 + y);
        // Sits inert on Basalt without Fire
        for (int x = 123; x < 133; ++x) s.spawn(Material::Basalt, x, 131);
        for (int t = 0; t < 15; ++t) s.step();
        int thermInert = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Thermite) ++thermInert;
        CHECK(thermInert == 50);

        // Ignite left edge with Fire -> whole mass arms in 1 tick, then tunnels/burns into MoltenIron!
        s.spawn(Material::Fire, 122, 128);
        s.step();
        int thermArmed = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Thermite && p->pendingReaction == RxThermiteBurn)
                ++thermArmed;
        CHECK(thermArmed == 50); // Whole connected mass armed in the same tick!
        for (int t = 0; t < 85; ++t) s.step();
        int thermLeft = 0, moltenFe = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Thermite) ++thermLeft;
                if (p->material == Material::MoltenIron) ++moltenFe;
            }
        }
        CHECK(thermLeft == 0);
        CHECK(moltenFe == 50);
    }

    // 9. Event-triggered reaction API (`triggerReaction`) works with delay (future life/organism death hook).
    {
        Simulation s(128, 128);
        s.clearSpace();
        s.setSeed(110);
        s.setRadiationEnabled(false);
        s.spawn(Material::Wood, 64, 64);
        const ParticleHandle h = s.planetoid().grid.at(64, 64);
        CHECK(h != 0);
        s.triggerReaction(h, RxFireDecayWood, 4);
        for (int t = 0; t < 3; ++t) s.step();
        const auto* mid = s.particles().get(h);
        CHECK(mid && mid->material == Material::Wood);
        s.step();
        const auto* done = s.particles().get(h);
        CHECK(done && (done->material == Material::CO2 || done->material == Material::Steam));
    }

    // 10. Nitroglycerin touching a planetoid with heat conduction ON does NOT detonate on contact!
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(111);
        s.setRadiationEnabled(false);
        // Heat conduction intentionally ON (regression test for MaterialCount/ThermalTypes OOB bug!)
        for (int dy = -20; dy <= 20; ++dy)
            for (int dx = -20; dx <= 20; ++dx)
                if (dx * dx + dy * dy <= 20 * 20)
                    s.spawn(Material::Basalt, 128 + dx, 128 + dy);
        for (int t = 0; t < 15; ++t) s.step();
        for (int y = 0; y < 3; ++y)
            for (int x = -3; x <= 3; ++x)
                s.spawn(Material::Nitroglycerin, 128 + x, 128 - 22 - y);
        for (int t = 0; t < 60; ++t) s.step();
        int nitroAlive = 0;
        float maxNitroTemp = -999.0f;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->material == Material::Nitroglycerin) {
                ++nitroAlive;
                maxNitroTemp = std::max(maxNitroTemp, p->temperature);
            }
        }
        CHECK(nitroAlive == 21);
        CHECK(maxNitroTemp < 40.0f);
    }

    // 11. Plasma ignites Oil (and other flammable fuels via shared FireOrPlasma burn template).
    {
        Simulation s(256, 256);
        s.clearSpace();
        s.setSeed(112);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 10; ++x)
                s.spawn(Material::Oil, 122 + x, 128 + y);
        for (int x = 120; x <= 134; ++x) {
            s.spawn(Material::Oxygen, x, 126);
            s.spawn(Material::Oxygen, x, 125);
        }
        for (int x = 122; x <= 131; ++x) s.spawn(Material::Plasma, x, 127);
        for (int t = 0; t < 120; ++t) s.step();
        int oilLeft = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Oil) ++oilLeft;
        CHECK(oilLeft < 40);
    }

    // 12. Fire in a sleeping chunk inside a >15k-scheduled scene never freezes (regression for hasTimedGas).
    {
        Simulation s(512, 512);
        s.clearSpace();
        s.setSeed(113);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        // Spawn >16k gas particles across the world so scheduled_.size() > 15000
        for (int y = 0; y < 130; ++y)
            for (int x = 0; x < 130; ++x)
                s.spawn(Material::Oxygen, 40 + x * 2, 40 + y * 2);
        // Spawn a small sleeping rock patch with Fire right inside its chunk
        for (int y = 0; y < 4; ++y)
            for (int x = 0; x < 4; ++x)
                s.spawn(Material::Basalt, 420 + x, 420 + y);
        for (int t = 0; t < 75; ++t) s.step(); // let the Basalt chunk sleep!
        for (int x = 0; x < 10; ++x) s.spawn(Material::Fire, 415 + x, 415);
        for (int t = 0; t < 130; ++t) s.step();
        int fireStuck = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Fire) ++fireStuck;
        CHECK(fireStuck == 0);
    }

    // 13. Obsidian melts into ~70% Lava and ~30% MoltenGlass, and Gallium density sits between Soil and Rock.
    {
        CHECK(properties(Material::Gallium).density > properties(Material::Soil).density);
        CHECK(properties(Material::Gallium).density < properties(Material::Sandstone).density);
        Simulation s(128, 128);
        s.clearSpace();
        s.setSeed(114);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(0);
        for (int i = 0; i < 200; ++i) {
            const int x = 20 + (i % 20) * 4, y = 20 + (i / 20) * 4;
            s.spawn(Material::Obsidian, x, y);
            s.setTemperature(x, y, 1500.0f);
        }
        s.step();
        int lava = 0, glass = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Lava) ++lava;
                if (p->material == Material::MoltenGlass) ++glass;
            }
        }
        CHECK(lava + glass == 200);
        CHECK(lava >= 115 && lava <= 165);
        CHECK(glass >= 35 && glass <= 85);
    }

    // 14. Methane + Oxygen + Fire burns into CO2 + Steam with pressure.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(115); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int y = 0; y < 10; ++y)
            for (int x = 0; x < 10; ++x)
                s.spawn(((x + y) & 1) ? Material::Methane : Material::Oxygen, 118 + x, 118 + y);
        s.spawn(Material::Fire, 123, 117);
        s.spawn(Material::Fire, 122, 117);
        for (int t = 0; t < 130; ++t) s.step();
        int co2 = 0, steam = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::CO2) ++co2;
                if (p->material == Material::Steam || p->material == Material::Water) ++steam;
            }
        }
        CHECK(co2 >= 4 && steam >= 4);
    }

    // 15. Sulfur + Hydrogen -> SulfuricAcid (both via Fire and via Platinum catalysis without Fire).
    {
        // 15a: With Fire
        Simulation s1(128, 128);
        s1.clearSpace(); s1.setSeed(116); s1.setRadiationEnabled(false); s1.setHeatConductivityScale(0);
        for (int x = 0; x < 6; ++x) s1.spawn(Material::Sulfur, 60 + x, 64);
        for (int x = 0; x < 8; ++x) s1.spawn(Material::Hydrogen, 59 + x, 62);
        s1.spawn(Material::Fire, 62, 63); s1.spawn(Material::Fire, 63, 63);
        for (int t = 0; t < 40; ++t) s1.step();
        int acid1 = 0;
        for (auto h : s1.particles().activeHandles())
            if (const auto* p = s1.particles().get(h); p && p->material == Material::SulfuricAcid) ++acid1;
        CHECK(acid1 >= 1);

        // 15b: With Platinum catalysis (no Fire!)
        Simulation s2(128, 128);
        s2.clearSpace(); s2.setSeed(117); s2.setRadiationEnabled(false); s2.setHeatConductivityScale(0);
        for (int x = 0; x < 4; ++x) s2.spawn(Material::Platinum, 62 + x, 64);
        for (int x = 0; x < 6; ++x) s2.spawn(Material::Sulfur, 61 + x, 65);
        for (int x = 0; x < 6; ++x) s2.spawn(Material::Hydrogen, 61 + x, 63);
        for (int t = 0; t < 80; ++t) s2.step();
        int acid2 = 0, plat2 = 0;
        for (auto h : s2.particles().activeHandles()) {
            if (const auto* p = s2.particles().get(h)) {
                if (p->material == Material::SulfuricAcid) ++acid2;
                if (p->material == Material::Platinum) ++plat2;
            }
        }
        CHECK(plat2 == 4 && acid2 >= 1);
    }

    // 16. SulfuricAcid eats Wood -> Carbon, resists Glass, and reverts to Sulfur after exhausting its charge.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(118); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Box of Glass holding Wood + SulfuricAcid
        for (int x = 58; x <= 70; ++x) { s.spawn(Material::Glass, x, 58); s.spawn(Material::Glass, x, 70); }
        for (int y = 59; y <= 69; ++y) { s.spawn(Material::Glass, 58, y); s.spawn(Material::Glass, 70, y); }
        for (int y = 60; y <= 68; ++y)
            for (int x = 60; x <= 68; ++x)
                s.spawn((x == 64 && y == 64) ? Material::SulfuricAcid : Material::Wood, x, y);
        for (int t = 0; t < 160; ++t) s.step();
        int carbon = 0, sulfur = 0, glass = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Carbon) ++carbon;
                if (p->material == Material::Sulfur || p->material == Material::MoltenSulfur) ++sulfur;
                if (p->material == Material::Glass) ++glass;
            }
        }
        CHECK(glass == 48);      // Acid-resistant Glass completely intact!
        CHECK(carbon >= 3);      // Wood dehydrated into Carbon!
        CHECK(sulfur == 1);      // Acid reverted back to Sulfur after exhausting 4 charges!
    }

    // 17. Slurry formation (Clay/HotSand/Soot + Water), Chlorine + Iron rust, and CO2 + Water + Basalt carbonation.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(119); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Clay + Water
        for (int x = 0; x < 6; ++x) { s.spawn(Material::Clay, 40 + x, 60); s.spawn(Material::Water, 40 + x, 61); }
        // Hot Sand + Water
        for (int x = 0; x < 6; ++x) {
            s.spawn(Material::Sand, 70 + x, 60); s.setTemperature(70 + x, 60, 95.0f);
            s.spawn(Material::Water, 70 + x, 61);
        }
        // Soot + Water
        for (int x = 0; x < 6; ++x) { s.spawn(Material::Soot, 100 + x, 60); s.spawn(Material::Water, 100 + x, 61); }
        // Chlorine + Iron
        for (int x = 0; x < 8; ++x) {
            s.spawn(Material::Iron, 130 + x, 60);
            s.spawn(Material::Chlorine, 130 + x, 59);
            s.spawn(Material::Chlorine, 130 + x, 61);
            s.spawn(Material::Chlorine, 130 + x, 58);
        }
        // CO2 + Water + Basalt
        for (int x = 0; x < 20; ++x) {
            s.spawn(Material::Basalt, 160 + x, 61);
            s.spawn(Material::Water, 160 + x, 60);
            s.spawn(Material::CO2, 160 + x, 59);
            s.spawn(Material::CO2, 160 + x, 58);
        }
        for (int t = 0; t < 200; ++t) s.step();
        int slurry = 0, soil = 0, sandstone = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Slurry) ++slurry;
                if (p->material == Material::Soil) ++soil;
                if (p->material == Material::Sandstone) ++sandstone;
            }
        }
        CHECK(slurry >= 10);
        CHECK(soil >= 1);
        CHECK(sandstone >= 1);
    }

    // 18. Platinum catalysis: Rock cycle, Sabatier, Haber-Bosch, Hot Steam Split, and Lead->Gold Alchemy.
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(120); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Rock cycle: Platinum + Sandstone -> Granite
        for (int x = 0; x < 4; ++x) { s.spawn(Material::Platinum, 30 + x, 60); s.spawn(Material::Sandstone, 30 + x, 61); }
        // Sabatier: Platinum + CO2 + H2 -> Methane + Water
        for (int x = 0; x < 4; ++x) {
            s.spawn(Material::Platinum, 60 + x, 60);
            s.spawn(Material::CO2, 60 + x, 59);
            s.spawn(Material::Hydrogen, 60 + x, 61);
        }
        // Haber-Bosch: Platinum + N2 + H2 -> Ammonia
        for (int x = 0; x < 6; ++x) {
            s.spawn(Material::Platinum, 90 + x, 60);
            s.spawn(Material::Nitrogen, 90 + x, 59);
            s.spawn(Material::Nitrogen, 90 + x, 58);
            s.spawn(Material::Hydrogen, 90 + x, 61);
            s.spawn(Material::Hydrogen, 90 + x, 62);
        }
        // Hot Steam Splitting: Hot Platinum (>=400 C) + Steam -> H2 + O2
        for (int x = 0; x < 4; ++x) {
            s.spawn(Material::Platinum, 120 + x, 60); s.setTemperature(120 + x, 60, 500.0f);
            s.spawn(Material::Steam, 120 + x, 59); s.spawn(Material::Steam, 120 + x, 61);
        }
        // Alchemy: Hot Platinum (>=300 C) + Lead -> Gold
        for (int x = 0; x < 4; ++x) {
            s.spawn(Material::Platinum, 150 + x, 60); s.setTemperature(150 + x, 60, 350.0f);
            s.spawn(Material::Lead, 150 + x, 61);
        }
        for (int t = 0; t < 160; ++t) s.step();
        int graniteOrBeyond = 0, methane = 0, ammonia = 0, oxygen = 0, gold = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Granite || p->material == Material::Basalt ||
                    p->material == Material::Olivine || p->material == Material::Pumice) ++graniteOrBeyond;
                if (p->material == Material::Methane) ++methane;
                if (p->material == Material::Ammonia) ++ammonia;
                if (p->material == Material::Oxygen) ++oxygen;
                if (p->material == Material::Gold) ++gold;
            }
        }
        CHECK(graniteOrBeyond >= 1);
        CHECK(methane >= 1);
        CHECK(ammonia >= 2);
        CHECK(oxygen >= 1);
        CHECK(gold >= 1);
    }

    // 19. Molten Gallium embrittles ALL fused solids (e.g. fused Granite & Quartz) back into powder.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(121); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int x = 0; x < 6; ++x) {
            s.spawnFused(Material::Granite, 60 + x, 64);
            s.spawnFused(Material::Quartz, 60 + x, 65);
            s.spawn(Material::MoltenGallium, 60 + x, 63);
        }
        int fusedBefore = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->solidGroup != 0) ++fusedBefore;
        CHECK(fusedBefore == 12);
        for (int t = 0; t < 60; ++t) s.step();
        int fusedAfter = 0, graniteAndQuartz = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->solidGroup != 0) ++fusedAfter;
                if (p->material == Material::Granite || p->material == Material::Quartz) ++graniteAndQuartz;
            }
        }
        CHECK(graniteAndQuartz == 12); // Materials conserved!
        CHECK(fusedAfter < fusedBefore); // Embrittled back into loose powder!
    }

    // 20. Ammonia + Oxygen burn in ANY state (including Liquid/Solid) into Nitrogen + Water (+ heat).
    {
        Simulation s(256, 256);
        s.clearSpace(); s.setSeed(122); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Mix of LiquidAmmonia + SolidOxygen + Fire spark
        for (int x = 0; x < 6; ++x) {
            s.spawn(Material::LiquidAmmonia, 120 + x, 128);
            s.spawn(Material::SolidOxygen, 120 + x, 129);
        }
        s.spawn(Material::Fire, 122, 127);
        s.spawn(Material::Fire, 123, 127);
        for (int t = 0; t < 110; ++t) s.step();
        int n2 = 0, h2o = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Nitrogen) ++n2;
                if (p->material == Material::Water || p->material == Material::Steam) ++h2o;
            }
        }
        CHECK(n2 >= 1 && h2o >= 1);
    }

    // 21. Glue fuses nearby loose powders within radius 2, vanishes after 4 charges, and converts to Oil at 100 C.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(123); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Place a 7x5 patch of loose Sand with 2 Glue droplets embedded in the middle
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                if ((dx == 0 && dy == 0) || (dx == 1 && dy == 0)) continue;
                s.spawn(Material::Sand, 64 + dx, 64 + dy);
            }
        }
        s.spawn(Material::Glue, 64, 64);
        s.spawn(Material::Glue, 65, 64);
        for (int t = 0; t < 120; ++t) s.step();
        int fusedSand = 0, glueLeft = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Sand && p->solidGroup != 0) ++fusedSand;
                if (p->material == Material::Glue) ++glueLeft;
            }
        }
        CHECK(fusedSand >= 8); // 2 Glue pixels * 4 charges -> >= 8 Sand pixels fused!
        CHECK(glueLeft == 0);  // Both glue pixels exhausted their 4 charges and vanished!

        // Separate Glue heated to 120 C converts into Oil
        s.spawn(Material::Glue, 20, 20);
        s.setTemperature(20, 20, 120.0f);
        for (int t = 0; t < 5; ++t) s.step();
        const auto* hot = s.particles().get(s.planetoid().grid.at(20, 20));
        CHECK(hot && hot->material == Material::Oil);
    }

    // 22. Glue never expends charges on already-fused solids.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(124); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        for (int dx = 0; dx < 4; ++dx) s.spawnFused(Material::Sand, 62 + dx, 64);
        s.spawn(Material::Glue, 64, 63);
        for (int t = 0; t < 60; ++t) s.step();
        int glueLeft = 0;
        for (auto h : s.particles().activeHandles())
            if (const auto* p = s.particles().get(h); p && p->material == Material::Glue) ++glueLeft;
        CHECK(glueLeft == 1);
    }

    // 23. Sponge absorbs Water up to configurable capacity, gains mass, and squeezes it out when heated > 100 C.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(125); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        s.setSpongeCapacity(12);
        s.spawn(Material::Sponge, 64, 64);
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                if (dx != 0 || dy != 0) s.spawn(Material::Water, 64 + dx, 64 + dy);
        for (int t = 0; t < 120; ++t) s.step();
        const auto* sp = s.particles().get(s.planetoid().grid.at(64, 64));
        CHECK(sp && sp->material == Material::Sponge);
        CHECK(sp->aux0 >= 3 && sp->aux0 <= 12);
        const int absorbed = sp->aux0;
        // Heat Sponge to 120 C -> squeezes Water back out!
        s.setTemperature(64, 64, 120.0f);
        for (int t = 0; t < 40; ++t) s.step();
        sp = s.particles().get(s.planetoid().grid.at(64, 64));
        CHECK(sp && sp->aux0 < absorbed);
    }

    // 24. Phosphor absorbs lower-energy photons (>530 nm) and immediately emits 530 nm green photon at configured weight.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(126); s.setRadiationEnabled(true); s.setHeatConductivityScale(0);
        s.setPhosphorWavelength(530.0);
        s.setPhosphorWeight(25.0);
        s.spawn(Material::Phosphor, 64, 64);
        // Send a 1060 nm (half-energy) photon with weight 60 -> enough energy for 1x 530 nm weight-25 photon!
        s.spawnPhoton(58, 64, 4.0, 0.0, 1060.0, 60.0);
        bool sawGreenEmit = false;
        for (int t = 0; t < 10; ++t) {
            s.step();
            for (const auto& ph : s.photons()) {
                if (std::abs(ph.wavelength - 530.0) < 1.0 && std::abs(ph.weight - 25.0) < 1e-3) {
                    sawGreenEmit = true;
                }
            }
            if (sawGreenEmit) break;
        }
        CHECK(sawGreenEmit);
    }

    // 25. Directional Mirror reflects a 45-degree photon specularly across the mirror surface normal.
    {
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(127); s.setRadiationEnabled(true); s.setHeatConductivityScale(0);
        // Horizontal mirror bar at y = 64..65
        for (int dx = -10; dx <= 10; ++dx) {
            s.spawnFused(Material::Mirror, 64 + dx, 64);
            s.spawnFused(Material::Mirror, 64 + dx, 65);
        }
        // Incoming photon heading down-right (+3, +3) toward (64, 64)
        s.spawnPhoton(58, 58, 3.0, 3.0, 500.0, 10.0);
        bool reflectedUpRight = false;
        for (int t = 0; t < 8; ++t) {
            s.step();
            for (const auto& ph : s.photons()) {
                if (ph.vx > 1.5 && ph.vy < -1.5) reflectedUpRight = true;
            }
            if (reflectedUpRight) break;
        }
        CHECK(reflectedUpRight);
    }

    // 26. Fuse steady burn, Mercury density (8.0), and Salt + Water/Ice -> Brine -> Steam + Salt.
    {
        CHECK(std::abs(properties(Material::Mercury).density - 8.0f) < 0.01f);
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(128); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Fuse line lit at left end
        for (int dx = 0; dx < 8; ++dx) s.spawnFused(Material::Fuse, 20 + dx, 30);
        s.spawn(Material::Fire, 19, 30);
        s.spawn(Material::Fire, 20, 29);
        // Salt + Water -> Brine, Salt + Ice -> Brine
        s.spawn(Material::Salt, 60, 60); s.spawn(Material::Water, 61, 60);
        s.spawn(Material::Salt, 60, 70); s.spawn(Material::Ice, 61, 70);
        for (int t = 0; t < 90; ++t) s.step();
        int fuseLeft = 0, brineCount = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Fuse) ++fuseLeft;
                if (p->material == Material::Brine) ++brineCount;
            }
        }
        CHECK(fuseLeft < 8);
        CHECK(brineCount >= 2);
        // Boiling Brine produces Steam and precipitates Salt
        for (int dx = 0; dx < 20; ++dx) {
            s.spawn(Material::Brine, 80 + dx, 80);
            s.setTemperature(80 + dx, 80, 130.0f);
        }
        for (int t = 0; t < 10; ++t) s.step();
        int steam = 0, salt = 0;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h)) {
                if (p->material == Material::Steam) ++steam;
                if (p->material == Material::Salt) ++salt;
            }
        }
        CHECK(steam >= 5 && salt >= 1);
        // Salt + Ice below -20 C eutectic stays frozen (no infinite melt/refreeze churn!)
        s.spawn(Material::Salt, 20, 90); s.setTemperature(20, 90, -50.0f);
        s.spawn(Material::Ice,  21, 90); s.setTemperature(21, 90, -50.0f);
        for (int t = 0; t < 40; ++t) s.step();
        const auto* coldSalt = s.particles().get(s.planetoid().grid.at(20, 90));
        const auto* coldIce  = s.particles().get(s.planetoid().grid.at(21, 90));
        CHECK(coldSalt && coldSalt->material == Material::Salt);
        CHECK(coldIce  && coldIce->material  == Material::Ice);
    }

    // 27. Chronite core stability (high stratificationResistance) and field radius / live tuning.
    {
        CHECK(properties(Material::Chronite).stratificationResistance >= 50.0f);
        Simulation s(128, 128);
        s.clearSpace(); s.setSeed(270); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
        // Build a small Iron planetoid with Chronite placed right at the core.
        const int cx = 64, cy = 64;
        for (int dy = -8; dy <= 8; ++dy) {
            for (int dx = -8; dx <= 8; ++dx) {
                if (dx * dx + dy * dy > 64) continue;
                s.spawn((dx == 0 && dy == 0) ? Material::Chronite : Material::Iron, cx + dx, cy + dy);
            }
        }
        s.step();
        CHECK(s.hasChronite());
        CHECK(std::abs(s.timeScaleAt(cx, cy) - 250.0f) < 0.01f);
        CHECK(std::abs(s.timeScaleAt(cx + 100, cy) - 250.0f) < 0.01f);
        CHECK(s.setChroniteScaleAt(cx, cy, 0.01f));
        s.step();
        CHECK(std::abs(s.timeScaleAt(cx, cy) - 0.01f) < 0.001f);
        CHECK(s.setChroniteScaleAt(cx, cy, 10000.0f));
        s.step();
        CHECK(std::abs(s.timeScaleAt(cx, cy) - 10000.0f) < 0.01f);
        CHECK(s.setChroniteScaleAt(cx, cy, 25.0f));
        s.step();
        CHECK(std::abs(s.timeScaleAt(cx, cy) - 25.0f) < 0.01f);
        // Step 120 ticks under self-gravity: Chronite must remain near the center (not density-swapped out).
        for (int t = 0; t < 120; ++t) s.step();
        bool chronNearCenter = false;
        for (auto h : s.particles().activeHandles()) {
            if (const auto* p = s.particles().get(h); p && p->material == Material::Chronite) {
                const int d2 = (p->x() - cx) * (p->x() - cx) + (p->y() - cy) * (p->y() - cy);
                if (d2 <= 9) chronNearCenter = true;
            }
        }
        CHECK(chronNearCenter);
    }

    // 28. Chronite accelerates thermal radiation cooling of a 20 C body.
    {
        auto runCooling = [](bool withChronite) {
            Simulation s(160, 160);
            s.clearSpace(); s.setSeed(280);
            s.setRadiationEnabled(true);
            s.setHeatConductivityScale(1.0);
            if (withChronite) {
                s.setChroniteDefaultScale(200.0f);
                s.spawn(Material::Chronite, 80, 110);
            }
            // 5x5 block of 20 C Basalt radiating into vacuum
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    s.spawn(Material::Basalt, 80 + dx, 80 + dy);
            for (int t = 0; t < 500; ++t) s.step();
            double sumT = 0.0; int cnt = 0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h); p && p->material == Material::Basalt) {
                    sumT += p->temperature;
                    ++cnt;
                }
            }
            return cnt > 0 ? sumT / cnt : 20.0;
        };
        const double avgControl  = runCooling(false);
        const double avgChronite = runCooling(true);
        CHECK(avgChronite < avgControl - 1.0);
    }

    // 29. Chronite accelerates heat conduction smoothly and stably.
    {
        auto runConduction = [](bool withChronite) {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(290);
            s.setRadiationEnabled(false);
            s.setHeatConductivityScale(1.0);
            if (withChronite) {
                s.setChroniteDefaultScale(20.0f);
                s.spawn(Material::Chronite, 64, 90);
            }
            for (int dx = 0; dx < 16; ++dx) {
                s.spawn(Material::Iron, 56 + dx, 64);
                s.setTemperature(56 + dx, 64, dx < 4 ? 500.0f : 20.0f);
            }
            for (int t = 0; t < 60; ++t) s.step();
            const auto* farEnd = s.particles().get(s.planetoid().grid.at(71, 64));
            return farEnd ? double(farEnd->temperature) : 20.0;
        };
        const double farControl  = runConduction(false);
        const double farChronite = runConduction(true);
        CHECK(std::isfinite(farChronite));
        CHECK(farChronite >= 20.0 && farChronite <= 500.0);
        CHECK(farChronite > farControl + 25.0);
    }

    // 30. Chronite accelerates reaction countdowns and rates.
    {
        auto countLeafLeft = [](bool withChronite) {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(300);
            s.setRadiationEnabled(false);
            s.setHeatConductivityScale(0);
            if (withChronite) {
                s.setChroniteDefaultScale(40.0f);
                s.spawn(Material::Chronite, 64, 90);
            }
            // Detached Leaf decays via RxLeafRot countdown (600-1200 ticks at 1x)
            for (int dx = 0; dx < 10; ++dx) s.spawn(Material::Leaf, 59 + dx, 64);
            for (int t = 0; t < 40; ++t) s.step();
            int leafLeft = 0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h); p && p->material == Material::Leaf)
                    ++leafLeft;
            }
            return leafLeft;
        };
        const int leafControl  = countLeafLeft(false);
        const int leafChronite = countLeafLeft(true);
        CHECK(leafControl == 10);
        CHECK(leafChronite <= 3);
    }

    // 31. Hot objects under extreme Chronite (4000x) do not lose cooling power to packet clamping or photon starvation.
    {
        auto coolHotBall = [](float scale) {
            Simulation s(256, 256);
            s.clearSpace(); s.setSeed(310);
            s.setRadiationEnabled(true);
            s.setHeatConductivityScale(1.0);
            s.setChroniteDefaultScale(scale);
            s.spawn(Material::Chronite, 128, 160);
            for (int dy = -10; dy <= 10; ++dy) {
                for (int dx = -10; dx <= 10; ++dx) {
                    if (dx * dx + dy * dy > 100) continue;
                    if (s.spawn(Material::Basalt, 128 + dx, 128 + dy))
                        s.setTemperature(128 + dx, 128 + dy, 1200.0f);
                }
            }
            for (int t = 0; t < 120; ++t) s.step();
            double sum = 0.0; int cnt = 0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h); p && p->material == Material::Basalt) {
                    sum += p->temperature;
                    ++cnt;
                }
            }
            return cnt > 0 ? sum / cnt : 1200.0;
        };
        const double t250  = coolHotBall(250.0f);
        const double t4000 = coolHotBall(4000.0f);
        CHECK(t250 < 1050.0);
        CHECK(t4000 < t250 - 250.0);
        CHECK(t4000 < 550.0);

        // Cool-to-warm water (20 C) under 250x Chronite emits frequent, low-weight photons
        // (smooth cooling without flash-freezing isolated pixels by huge single-photon jumps).
        Simulation sw(160, 160);
        sw.clearSpace(); sw.setSeed(311);
        sw.setRadiationEnabled(true);
        sw.setHeatConductivityScale(0.0); // isolate pure radiative cooling
        sw.setChroniteDefaultScale(250.0f);
        sw.spawn(Material::Chronite, 80, 120);
        for (int dx = 0; dx < 20; ++dx) sw.spawn(Material::Water, 70 + dx, 80);
        for (int t = 0; t < 200; ++t) sw.step();
        double wSum = 0.0, wMin = 100.0;
        int wCnt = 0, iceCnt = 0;
        for (auto h : sw.particles().activeHandles()) {
            if (const auto* p = sw.particles().get(h)) {
                if (p->material == Material::Water) {
                    wSum += p->temperature;
                    wMin = std::min(wMin, double(p->temperature));
                    ++wCnt;
                } else if (p->material == Material::Ice) {
                    ++iceCnt;
                }
            }
        }
        const double wMean = wCnt > 0 ? wSum / wCnt : 20.0;
        // Theoretical 200-tick cooling at 250x: ~2.2 C (20 -> ~17.8 C), with zero flash-frozen ice specks
        CHECK(iceCnt == 0);
        CHECK(wMean < 19.2 && wMean > 15.5);
        CHECK(wMin > 10.0);
    }

    // 32. Photons never exceed speed of light during batchDiv > 1 absorption/compaction.
    {
        Simulation s(1024, 1024);
        s.clearSpace(); s.setSeed(320);
        s.setRadiationEnabled(true);
        s.setHeatConductivityScale(0.0);
        // Spawn >10k particles so allowBatch activates, plus >26k photons so batchDiv >= 2
        for (int dy = -60; dy <= 60; ++dy)
            for (int dx = -60; dx <= 60; ++dx)
                if (dx * dx + dy * dy <= 3600) s.spawn(Material::Basalt, 512 + dx, 512 + dy);
        // Spawn 26,000 photons aimed into the basalt ball (absorbed!) and 100 test photons aimed into vacuum
        for (int i = 0; i < 26000; ++i) {
            s.spawnPhoton(512 + (i % 40) - 20, 440, 0.0, 3.0, 600.0, 1.0);
        }
        const int testStartY = 200;
        for (int i = 0; i < 100; ++i) {
            s.spawnPhoton(200 + i * 2, testStartY, 0.0, -3.0, 500.0, 2.0);
        }
        for (int t = 0; t < 20; ++t) s.step();
        // After 20 ticks at speed 3.0 px/tick, max possible distance traveled is 60 px (y >= 140)
        double minTestY = 1000.0;
        int foundTest = 0;
        for (const auto& ph : s.photons()) {
            if (ph.vy < -2.5 && std::abs(ph.wavelength - 500.0) < 1.0) {
                minTestY = std::min(minTestY, double(ph.y));
                ++foundTest;
            }
        }
        CHECK(foundTest >= 90);
        CHECK(minTestY >= double(testStartY) - 63.0); // never supersonic!

        // Large Bremsstrahlite chunk under high photon count (>85k, batchDiv >= 2):
        // verify every emitted photon keeps a unique stable id across compaction and
        // never exceeds settings.photonSpeed on average.
        for (int dy = -6; dy <= 6; ++dy)
            for (int dx = -6; dx <= 6; ++dx)
                if (dx * dx + dy * dy <= 36) s.spawn(Material::Bremsstrahlite, 512 + dx, 300 + dy);
        for (int i = 0; i < 86000; ++i)
            s.spawnPhoton(512 + (i % 40) - 20, 440, 0.0, 2.0, 600.0, 1.0);
        s.step();
        std::unordered_map<std::uint32_t, std::pair<double, double>> startPos;
        for (const auto& ph : s.photons()) {
            if (ph.wavelength < 380.0 && ph.id != 0)
                startPos[ph.id] = {ph.x, ph.y};
        }
        constexpr int checkTicks = 15;
        for (int t = 0; t < checkTicks; ++t) s.step();
        const double maxAllowedDist = double(s.settings().photonSpeed) * double(checkTicks + 2);
        int tracked = 0;
        for (const auto& ph : s.photons()) {
            auto it = startPos.find(ph.id);
            if (it == startPos.end()) continue;
            const double dist = std::hypot(ph.x - it->second.first, ph.y - it->second.second);
            CHECK(dist <= maxAllowedDist + 1e-3);
            ++tracked;
        }
        CHECK(tracked >= 1);
    }

    // 33. Concurrency (Step A): ThreadPool::parallelFor visits every index [0, N) exactly once.
    {
        for (std::size_t n : {std::size_t(0), std::size_t(1), std::size_t(2), std::size_t(5),
                              std::size_t(6), std::size_t(7), std::size_t(100), std::size_t(10000)}) {
            std::vector<std::atomic<int>> hits(n);
            for (auto& h : hits) h.store(0, std::memory_order_relaxed);
            std::atomic<bool> badLane{false};
            threadPool().parallelFor(n, [&](std::size_t lane, std::size_t begin, std::size_t end) {
                if (lane >= ThreadPool::TotalThreads) badLane.store(true, std::memory_order_relaxed);
                for (std::size_t i = begin; i < end; ++i) {
                    hits[i].fetch_add(1, std::memory_order_relaxed);
                }
            });
            CHECK(!badLane.load());
            for (std::size_t i = 0; i < n; ++i) CHECK(hits[i].load() == 1);
        }
    }

    // 34. Concurrency (Step B): Parallel PressureGrid::step preserves exact 4-way radial symmetry.
    {
        PressureGrid pg(1024, 1024);
        ParticlePool emptyPool;
        // Symmetric 5x5 grid of pressure pulses across 25 distinct chunks (>= 12 parallel threshold).
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                pg.addPressure(512 + dx * 64, 512 + dy * 64, 200.0f);
            }
        }
        CHECK(pg.allocatedChunkCount() >= 25);
        for (int t = 0; t < 20; ++t) pg.step(emptyPool);
        CHECK(pg.allocatedChunkCount() >= 16); // stayed on parallel path (>= 12 active chunks)
        for (int d : {8, 24, 48, 80, 112}) {
            const auto r = pg.sample(512 + d, 512);
            const auto l = pg.sample(512 - d, 512);
            const auto u = pg.sample(512, 512 - d);
            const auto dn = pg.sample(512, 512 + d);
            CHECK(std::isfinite(r.p) && std::isfinite(l.p) && std::isfinite(u.p) && std::isfinite(dn.p));
            CHECK(std::abs(r.p - l.p) < 1e-4f);
            CHECK(std::abs(r.p - u.p) < 1e-4f);
            CHECK(std::abs(r.p - dn.p) < 1e-4f);
            CHECK(std::abs(r.vx + l.vx) < 1e-4f);
            CHECK(std::abs(dn.vy + u.vy) < 1e-4f);
        }
    }

    // 35. Concurrency (Step C): Parallel 4-color checkerboard conduction conserves total thermal energy
    //     and diffuses heat cleanly across 64x64 chunk seams.
    {
        Simulation s(640, 640);
        s.clearSpace();
        s.setSeed(350);
        s.setRadiationEnabled(false);
        s.setHeatConductivityScale(1.0);
        // 300x300 iron slab spanning 6x6 = 36 chunks (>= 4 chunks per checkerboard color).
        for (int y = 170; y < 470; ++y) {
            for (int x = 170; x < 470; ++x) {
                s.spawn(Material::Iron, x, y);
                if (x < 320) s.setTemperature(x, y, 600.0f); // seam at x = 320 (chunk boundary!)
            }
        }
        auto totalThermalEnergy = [&]() {
            double sum = 0.0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h)) {
                    sum += heatCapacity(*p) * (double(p->temperature) - MinTemperature);
                }
            }
            return sum;
        };
        const double e0 = totalThermalEnergy();
        for (int t = 0; t < 25; ++t) s.step();
        const double e1 = totalThermalEnergy();
        CHECK(std::abs(e1 - e0) / e0 < 1e-4);
        const auto* leftNear = s.particles().get(s.planetoid().grid.at(319, 320));
        const auto* rightNear = s.particles().get(s.planetoid().grid.at(320, 320));
        CHECK(leftNear && rightNear);
        CHECK(leftNear->temperature < 540.0f);
        CHECK(rightNear->temperature > 80.0f);
    }

    // 36. Concurrency (Step D): Parallel emitRadiation conserves energy across lanes and
    //     unified ThreadPool advanceRadiation advances >65k photons cleanly.
    {
        Simulation s(768, 768);
        s.clearSpace();
        s.setSeed(360);
        s.setRadiationEnabled(true);
        s.setRadiationStrength(1000000);
        s.setHeatConductivityScale(0.0);
        // 16 hot 8x8 adamantite blocks across 16 distinct 64x64 chunks (dueTasks.size() == 16 >= 6).
        for (int cy = 2; cy <= 5; ++cy) {
            for (int cx = 2; cx <= 5; ++cx) {
                const int bx = cx * 64 + 28;
                const int by = cy * 64 + 28;
                for (int dy = 0; dy < 8; ++dy) {
                    for (int dx = 0; dx < 8; ++dx) {
                        s.spawn(Material::Adamantite, bx + dx, by + dy);
                        s.setTemperature(bx + dx, by + dy, 2500.0f);
                    }
                }
            }
        }
        auto matterEnergy = [&]() {
            double sum = 0.0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h)) {
                    sum += heatCapacity(*p) * (double(p->temperature) - MinTemperature);
                }
            }
            return sum;
        };
        const double e0 = matterEnergy();
        for (int t = 0; t < 8; ++t) s.step();
        const double e1 = matterEnergy();
        double ePhotons = 0.0;
        for (const auto& ph : s.photons()) ePhotons += ph.energy();
        CHECK(s.photons().size() >= 100);
        CHECK(e0 > e1);
        const double lost = e0 - e1;
        CHECK(std::abs(lost - ePhotons) <= std::max(1e-2, 1e-4 * lost));

        // Unified ThreadPool advanceRadiation (>65,536 photons)
        Simulation s2(512, 512);
        s2.clearSpace();
        s2.setSeed(361);
        s2.setRadiationEnabled(true);
        for (int i = 0; i < 66000; ++i) {
            s2.spawnPhoton(100, 256, 2.0, 0.0, 550.0, 1.0);
        }
        for (int t = 0; t < 10; ++t) s2.step();
        CHECK(s2.photons().size() == 66000);
        int exactCount = 0;
        for (const auto& ph : s2.photons()) {
            if (std::abs(double(ph.x) - 120.5) < 1e-3 && std::abs(double(ph.y) - 256.5) < 1e-3) {
                ++exactCount;
            }
        }
        CHECK(exactCount == 66000);
    }

    // 37. Flowers (FlowerPetal/BlackPetal/WhitePetal), Grass/Moss (Leaf), and Mushrooms (Fungus) flammability:
    //     Petals and Leaf burn readily like Wood; Fungus burns too, but less readily / at a higher auto-ignite temp!
    {
        auto testBurn = [](Material mat) {
            Simulation s(96, 96);
            s.clearSpace(); s.setSeed(370); s.setRadiationEnabled(false); s.setHeatConductivityScale(0);
            for (int x = 36; x <= 53; ++x) { s.spawnFused(Material::Adamantite, x, 43); s.spawnFused(Material::Adamantite, x, 53); }
            for (int y = 43; y <= 53; ++y) { s.spawnFused(Material::Adamantite, 36, y); s.spawnFused(Material::Adamantite, 53, y); }
            for (int dx = 0; dx < 10; ++dx) s.spawnFused(mat, 40 + dx, 48);
            for (int y = 45; y <= 51; ++y) {
                if (y == 48) continue;
                for (int x = 38; x <= 51; ++x) s.spawn(Material::Oxygen, x, y);
            }
            s.spawn(Material::Fire, 39, 48);
            s.spawn(Material::Fire, 40, 47);
            for (int t = 0; t < 160; ++t) s.step();
            int remaining = 0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h); p && p->material == mat) ++remaining;
            }
            return remaining;
        };
        CHECK(testBurn(Material::Leaf) < 5);
        CHECK(testBurn(Material::FlowerPetal) < 5);
        CHECK(testBurn(Material::BlackPetal) < 5);
        CHECK(testBurn(Material::WhitePetal) < 5);
        CHECK(testBurn(Material::Fungus) < 10); // Mushrooms still burn, just slower!
        // Auto-ignition check at 290 C for Petals; and Fungus burns noticeably slower than Leaf/Petals!
        Simulation sAuto(64, 64);
        sAuto.clearSpace(); sAuto.setSeed(371); sAuto.setRadiationEnabled(false); sAuto.setHeatConductivityScale(0);
        for (int dx = 0; dx < 8; ++dx) {
            sAuto.spawnFused(Material::FlowerPetal, 28 + dx, 32);
            sAuto.setTemperature(28 + dx, 32, 290.0f);
            sAuto.spawn(Material::Oxygen, 28 + dx, 30);
        }
        for (int t = 0; t < 40; ++t) sAuto.step();
        int petalLeft = 0;
        for (auto h : sAuto.particles().activeHandles()) {
            if (const auto* p = sAuto.particles().get(h); p && p->material == Material::FlowerPetal) ++petalLeft;
        }
        CHECK(petalLeft < 8);
        CHECK(reactionById(RxFungusFireBurn)->chancePerMille < reactionById(RxLeafFireBurn)->chancePerMille);
        CHECK(reactionById(RxFlowerPetalFireBurn)->chancePerMille == reactionById(RxWoodFireBurn)->chancePerMille);
    }

    std::cout << "All 37 reaction system checks passed!\n";
    return 0;
}
