#include "Simulation.hpp"
#include "Mechanisms.hpp"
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
        CHECK(lava >= 175 && lava <= 198);
        CHECK(glass >= 2 && glass <= 25);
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
        for (int x = 0; x < 30; ++x) {
            s.spawn(Material::Basalt, 160 + x, 61);
            s.spawn(Material::Water, 160 + x, 60);
            s.spawn(Material::CO2, 160 + x, 59);
            s.spawn(Material::CO2, 160 + x, 58);
            s.spawn(Material::CO2, 160 + x, 62);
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

    // 38. 0.31.1: Negative Seed/Spore IDs, Cosmic Dust radioactivity (visible photons + cyan Neutrons),
    //     and Neutron absorption + +-1..+-5 element-ID transmutation (clamped >= 1, skipping PhotonElementId=24).
    {
        // Verify all seeds & spores have negative IDs and CosmicDust is the top positive ID (77).
        CHECK(materialId(Material::GrassSeed) < 0);
        CHECK(materialId(Material::FleshSeed) < 0);
        CHECK(materialId(Material::BalloonSpore) < 0);
        CHECK(materialId(Material::CosmicDust) == 77);
        CHECK(MaterialCount >= 78);

        // CosmicDust emits both visible photons (410..680 nm) and slower cyan Neutrons (isNeutron == 1),
        // at a gentle 10x slower cadence with ~10% Neutrons, each carrying a fixed +-1..+-5 delta & 5..20 charges.
        Simulation sEmit(128, 128);
        sEmit.clearSpace();
        sEmit.setSeed(380);
        sEmit.setRadiationEnabled(true);
        for (int dy = -6; dy <= 6; ++dy) {
            for (int dx = -6; dx <= 6; ++dx) {
                sEmit.spawn(Material::CosmicDust, 64 + dx, 64 + dy);
            }
        }
        int sawVisible = 0, sawNeutron = 0;
        double neutronSpeed = 0.0;
        for (int t = 0; t < 1800; ++t) {
            sEmit.step();
            for (const auto& ph : sEmit.photons()) {
                if (ph.isNeutron) {
                    ++sawNeutron;
                    neutronSpeed = std::hypot(double(ph.vx), double(ph.vy));
                    CHECK(ph.neutronDelta >= -5 && ph.neutronDelta <= 5 && ph.neutronDelta != 0);
                    CHECK(ph.neutronCharges >= 1 && ph.neutronCharges <= 20);
                } else if (ph.wavelength >= 400.0f && ph.wavelength <= 700.0f) {
                    ++sawVisible;
                }
            }
            if (sawVisible >= 15 && sawNeutron >= 3) break;
        }
        CHECK(sawVisible >= 15);
        CHECK(sawNeutron >= 3);
        CHECK(neutronSpeed > 0.0 && neutronSpeed < sEmit.settings().photonSpeed * 0.75);

        // Single charged Neutron (delta=+2, charges=10) streaks through a horizontal bar of Iron (5)
        // and coherently transmutes ~10 pixels into Slurry (7) before exhausting its charges!
        Simulation sStreak(128, 128);
        sStreak.clearSpace();
        sStreak.setSeed(381);
        sStreak.setRadiationEnabled(true);
        for (int x = 50; x < 75; ++x) sStreak.spawnFused(Material::Iron, x, 64);
        sStreak.spawnNeutron(40, 64, 2.0, 0.0, +2, 10);
        for (int t = 0; t < 25; ++t) sStreak.step();
        int becameSlurry = 0, otherChanged = 0;
        for (int x = 50; x < 75; ++x) {
            if (const auto* p = sStreak.particles().get(sStreak.planetoid().grid.at(x, 64))) {
                if (p->material == Material::Slurry) ++becameSlurry;
                else if (p->material != Material::Iron) ++otherChanged;
            }
        }
        CHECK(becameSlurry == 10);
        CHECK(otherChanged == 0);
        CHECK(sStreak.photons().empty()); // Exhausted all 10 charges and was absorbed!

        // Downweighting: 0% into Adamantite (3) & Grail (8); temperature preserved (20 C Steam condenses to Water).
        Simulation sDown(128, 128);
        sDown.clearSpace();
        sDown.setSeed(382);
        sDown.setRadiationEnabled(true);
        // Iron (5) with delta=-2 -> would make Adamantite (3): 0% chance, consumes charges and does nothing!
        for (int x = 50; x < 70; ++x) sDown.spawnFused(Material::Iron, x, 50);
        sDown.spawnNeutron(40, 50, 2.0, 0.0, -2, 10);
        // Slurry (7) with delta=+1 -> would make Grail (8): 0% chance!
        for (int x = 50; x < 70; ++x) sDown.spawnFused(Material::Slurry, x, 60);
        sDown.spawnNeutron(40, 60, 2.0, 0.0, +1, 10);
        // Sulfur (28) at 20 C with delta=+2 -> Steam (30) at 20 C -> condenses to Water (2) on phase update!
        for (int x = 50; x < 62; ++x) {
            sDown.spawnFused(Material::Sulfur, x, 75);
            sDown.setTemperature(x, 75, 20.0f);
        }
        sDown.spawnNeutron(40, 75, 2.0, 0.0, +2, 10);
        for (int t = 0; t < 35; ++t) sDown.step();
        for (int x = 50; x < 70; ++x) {
            const auto* p1 = sDown.particles().get(sDown.planetoid().grid.at(x, 50));
            const auto* p2 = sDown.particles().get(sDown.planetoid().grid.at(x, 60));
            CHECK(p1 != nullptr && p1->material == Material::Iron);
            CHECK(p2 != nullptr && p2->material == Material::Slurry);
        }
        // Check that 20 C Sulfur -> Steam condensed into cool Water (not 100+ C Steam)!
        int coolWater = 0;
        for (auto h : sDown.particles().activeHandles()) {
            if (const auto* p = sDown.particles().get(h); p && p->material == Material::Water) {
                CHECK(p->temperature < 40.0f);
                ++coolWater;
            }
        }
        CHECK(coolWater >= 5);

        // Sand (ID=1) bombarded by neutrons never goes below 1 or into negative IDs!
        Simulation sSand(96, 96);
        sSand.clearSpace();
        sSand.setSeed(383);
        sSand.setRadiationEnabled(true);
        for (int y = 30; y < 60; ++y) {
            sSand.spawnFused(Material::Sand, 48, y);
            sSand.spawnNeutron(40, y, 2.0, 0.0);
        }
        for (int t = 0; t < 15; ++t) sSand.step();
        for (int y = 30; y < 60; ++y) {
            if (const auto* p = sSand.particles().get(sSand.planetoid().grid.at(48, y))) {
                CHECK(materialId(p->material) >= 1);
                CHECK(materialId(p->material) != PhotonElementId);
            }
        }

        // Adamantite (ID=3) is indestructible and never transmuted by neutrons!
        Simulation sAda(64, 64);
        sAda.clearSpace();
        sAda.setSeed(384);
        sAda.setRadiationEnabled(true);
        for (int y = 25; y < 40; ++y) {
            sAda.spawnFused(Material::Adamantite, 32, y);
            sAda.spawnNeutron(24, y, 2.0, 0.0);
        }
        for (int t = 0; t < 15; ++t) sAda.step();
        for (int y = 25; y < 40; ++y) {
            const auto* p = sAda.particles().get(sAda.planetoid().grid.at(32, y));
            CHECK(p != nullptr && p->material == Material::Adamantite);
        }
    }

    // 39. 0.31.2: Strangelet (ID=79): 1000/px dispense density, no blackbody radiation, contagious
    //     conversion preserving mass + emitting green-UV photons, coalescing up to 1000/px,
    //     auto-fusing, 100k standalone gravicenter threshold, and preserving consumed <100k gravicenters.
    {
        CHECK(materialId(Material::Strangelet) == 79);
        CHECK(MaterialCount >= 80);

        // (a) No blackbody radiation even at 5000 C, dispense mass == 1000, auto-fused when adjacent.
        Simulation sBB(64, 64);
        sBB.clearSpace();
        sBB.setSeed(390);
        sBB.setRadiationEnabled(true);
        sBB.spawn(Material::Strangelet, 32, 32);
        sBB.spawn(Material::Strangelet, 33, 32);
        sBB.setTemperature(32, 32, 5000.0f);
        sBB.setTemperature(33, 32, 5000.0f);
        for (int t = 0; t < 20; ++t) sBB.step();
        CHECK(sBB.photons().empty());
        const auto* sp0 = sBB.particles().get(sBB.planetoid().grid.at(32, 32));
        const auto* sp1 = sBB.particles().get(sBB.planetoid().grid.at(33, 32));
        CHECK(sp0 != nullptr && sp0->material == Material::Strangelet);
        CHECK(sp1 != nullptr && sp1->material == Material::Strangelet);
        CHECK(std::abs(sp0->mass - 1000.0f) < 1e-3f);
        CHECK(sp0->solidGroup != 0 && sp0->solidGroup == sp1->solidGroup);

        // (b) Contagious conversion + strict mass conservation + green-UV photon release + coalescing.
        Simulation sConv(128, 128);
        sConv.clearSpace();
        sConv.setSeed(391);
        sConv.setRadiationEnabled(true);
        double initialMass = 0.0;
        for (int dy = 0; dy < 10; ++dy) {
            for (int dx = 0; dx < 10; ++dx) {
                sConv.spawnFused(Material::Iron, 60 + dx, 60 + dy);
                initialMass += defaultParticleMass(Material::Iron);
            }
        }
        sConv.spawn(Material::Strangelet, 59, 64);
        initialMass += 1000.0;

        int sawGreenUvPhotons = 0;
        for (int t = 0; t < 260; ++t) {
            sConv.step();
            for (const auto& ph : sConv.photons()) {
                if (!ph.isNeutron && ph.wavelength >= 335.0f && ph.wavelength <= 545.0f) {
                    ++sawGreenUvPhotons;
                }
            }
        }
        int ironLeft = 0, strangeCount = 0, adjStrange = 0, adjFused = 0;
        double finalMass = 0.0;
        for (auto h : sConv.particles().activeHandles()) {
            const auto* p = sConv.particles().get(h);
            if (!p) continue;
            if (p->material == Material::Iron) ++ironLeft;
            if (p->material == Material::Strangelet) {
                ++strangeCount;
                bool hasAdj = false;
                for (auto [dx, dy] : std::array<std::pair<int,int>, 4>{{{1,0},{-1,0},{0,1},{0,-1}}}) {
                    const auto* nq = sConv.particles().get(sConv.planetoid().grid.at(p->x() + dx, p->y() + dy));
                    if (nq && nq->material == Material::Strangelet) { hasAdj = true; break; }
                }
                if (hasAdj) {
                    ++adjStrange;
                    if (p->solidGroup != 0) ++adjFused;
                }
                CHECK(p->mass <= 1000.01f);
            }
            finalMass += double(p->mass);
        }
        CHECK(ironLeft == 0);
        CHECK(sawGreenUvPhotons >= 10);
        CHECK(std::abs(finalMass - initialMass) < 0.05); // Strict mass conservation!
        CHECK(strangeCount < 85); // Low-density converted strangelets coalesced!
        CHECK(adjFused == adjStrange); // All touching Strangelets remain fused!

        // (c) Standalone Strangelets do not form gravicenters below 100,000 mass,
        //     but DO form one at >= 100,000 mass.
        Simulation sSub(128, 128);
        sSub.clearSpace();
        sSub.setSeed(392);
        for (int dy = 0; dy < 7; ++dy) {
            for (int dx = 0; dx < 7; ++dx) {
                sSub.spawn(Material::Strangelet, 60 + dx, 60 + dy); // 49 * 1000 = 49,000 < 100,000
            }
        }
        for (int t = 0; t < 15; ++t) sSub.step();
        CHECK(sSub.field().grids.empty());

        Simulation sSuper(128, 128);
        sSuper.clearSpace();
        sSuper.setSeed(393);
        for (int dy = 0; dy < 11; ++dy) {
            for (int dx = 0; dx < 10; ++dx) {
                sSuper.spawn(Material::Strangelet, 60 + dx, 60 + dy); // 110 * 1000 = 110,000 >= 100,000
            }
        }
        for (int t = 0; t < 15; ++t) sSuper.step();
        CHECK(sSuper.field().grids.size() == 1);

        // (d) An existing < 100,000 gravicenter fully consumed by Strangelets does NOT disappear!
        Simulation sKeep(128, 128);
        sKeep.clearSpace();
        sKeep.setSeed(394);
        sKeep.setRadiationEnabled(false);
        for (int dy = -11; dy <= 11; ++dy) {
            for (int dx = -11; dx <= 11; ++dx) {
                if (dx * dx + dy * dy <= 121) {
                    sKeep.spawnFused(Material::Iron, 64 + dx, 64 + dy); // ~377 * 3.50 = ~1320 mass (>1000, <100k)
                }
            }
        }
        for (int t = 0; t < 15; ++t) sKeep.step();
        CHECK(sKeep.field().grids.size() == 1);
        const std::uint64_t origBodyId = sKeep.field().grids[0].body;
        // Infect the planetoid with a single Strangelet and let it consume & coalesce!
        sKeep.spawn(Material::Strangelet, 64, 52);
        for (int t = 0; t < 500; ++t) sKeep.step();
        int remainingIron = 0, remainingStrange = 0;
        for (auto h : sKeep.particles().activeHandles()) {
            const auto* p = sKeep.particles().get(h);
            if (!p) continue;
            if (p->material == Material::Iron) ++remainingIron;
            if (p->material == Material::Strangelet) ++remainingStrange;
        }
        CHECK(remainingIron == 0);
        CHECK(remainingStrange >= 1);
        CHECK(sKeep.field().grids.size() == 1);
        CHECK(sKeep.field().grids[0].body == origBodyId);
    }

    // 40. 0.31.3: Black Holes (81), White Holes (82), Spaghetti (80), Gravitational Lensing,
    //     Spaghettification, Event Horizons, and Wormhole Linking!
    {
        CHECK(materialId(Material::Spaghetti) == 80);
        CHECK(materialId(Material::BlackHole) == 81);
        CHECK(materialId(Material::WhiteHole) == 82);
        CHECK(MaterialCount >= 83);

        // (a) Black Hole: 1-px always forms gravicenter, merges with adjacent BH with no density cap,
        //     consumes matter at event horizon & grows mass, and spaghettifies matter in inner() radius.
        Simulation sBh(256, 256);
        sBh.clearSpace();
        sBh.setSeed(400);
        sBh.setRadiationEnabled(true);
        CHECK(sBh.spawnBlackHole(128, 128, 1000.0f, true));
        CHECK(sBh.spawnBlackHole(129, 128, 1500.0f, true)); // adjacent -> merges to 2500 (no max density!)
        for (int t = 0; t < 20; ++t) sBh.step();
        CHECK(sBh.blackHoleHandles().size() == 1);
        CHECK(sBh.field().grids.size() == 1);
        CHECK(sBh.field().grids[0].isBlackHole);
        const auto* bhP = sBh.particles().get(sBh.blackHoleHandles()[0]);
        CHECK(bhP != nullptr && std::abs(bhP->mass - 2500.0f) < 1e-2f);
        CHECK(sBh.photons().empty()); // No blackbody radiation from Black Hole!

        // Spawn a cluster of Iron inside inner() radius -> should spaghettify & get consumed by event horizon!
        const float eh = sBh.field().grids[0].eventHorizonRadius();
        CHECK(eh >= 3.0f);
        for (int dy = -3; dy <= 3; ++dy) {
            for (int dx = -3; dx <= 3; ++dx) {
                sBh.spawn(Material::Iron, 128 + int(eh) + 12 + dx, 128 + dy);
            }
        }
        int sawSpaghetti = 0;
        for (int t = 0; t < 260; ++t) {
            sBh.step();
            for (auto h : sBh.particles().activeHandles()) {
                if (const auto* p = sBh.particles().get(h); p && p->material == Material::Spaghetti) ++sawSpaghetti;
            }
        }
        CHECK(sawSpaghetti > 0);
        const auto* bhAfter = sBh.particles().get(sBh.blackHoleHandles()[0]);
        CHECK(bhAfter != nullptr && bhAfter->mass > 2505.0f); // Consumed matter added to BH mass!

        // (b) Spaghetti chars into Carbon at >= 260 C and rots into Rot over time!
        Simulation sSpag(64, 64);
        sSpag.clearSpace();
        sSpag.setSeed(401);
        sSpag.setRadiationEnabled(false);
        sSpag.setHeatConductivityScale(0);
        sSpag.spawn(Material::Spaghetti, 32, 32);
        sSpag.setTemperature(32, 32, 300.0f);
        for (int t = 0; t < 5; ++t) sSpag.step();
        CHECK(sSpag.particleCount() == 1);
        const auto* charred = sSpag.particles().get(sSpag.particles().activeHandles()[0]);
        CHECK(charred != nullptr && charred->material == Material::Carbon);

        // (c) White Hole: always forms gravicenter with negative mass, blocks placement inside horizon,
        //     repels normal matter, and merges with touching White Holes.
        Simulation sWh(256, 256);
        sWh.clearSpace();
        sWh.setSeed(402);
        sWh.setRadiationEnabled(true);
        CHECK(sWh.spawnWhiteHole(128, 128, 1000.0f));
        CHECK(sWh.spawnWhiteHole(129, 128, 1000.0f));
        for (int t = 0; t < 20; ++t) sWh.step();
        CHECK(sWh.whiteHoleHandles().size() == 1);
        CHECK(sWh.field().grids.size() == 1);
        CHECK(sWh.field().grids[0].isWhiteHole);
        CHECK(sWh.field().grids[0].signedMass() < -1500.0f);
        // Placement inside White Hole event horizon is blocked!
        CHECK(!sWh.spawn(Material::Sand, 130, 128));
        // Gravity at (150, 128) points AWAY (+x) from White Hole at (128, 128)!
        const auto gWh = sWh.gravityAt(150.5f, 128.5f);
        CHECK(gWh.strength > 0.0f && gWh.x > 0.8f);

        // White Hole placed near a planetoid is REPELLED away from it (never gravitates toward it)!
        Simulation sWhRep(320, 256);
        sWhRep.clearSpace();
        sWhRep.setSeed(406);
        sWhRep.setRadiationEnabled(false);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sWhRep.spawn(Material::Iron, 110 + dx, 128 + dy);
        sWhRep.spawnWhiteHole(185, 128, 1000.0f);
        for (int t = 0; t < 15; ++t) sWhRep.step();
        float d0 = 0.0f, d1 = 0.0f;
        auto measureWhDist = [&]() {
            Vec2 pPos{}, wPos{};
            for (const auto& g : sWhRep.field().grids) {
                if (g.isWhiteHole) wPos = g.position();
                else pPos = g.position();
            }
            return std::hypot(wPos.x - pPos.x, wPos.y - pPos.y);
        };
        d0 = measureWhDist();
        for (int t = 0; t < 120; ++t) sWhRep.step();
        d1 = measureWhDist();
        CHECK(d1 > d0 + 2.0f); // Mutually repelled apart!

        // (d) Gravitational Lensing: photon passing near Black Hole bends toward it;
        //     photon passing near White Hole bends away from it!
        Simulation sLens(256, 256);
        sLens.clearSpace();
        sLens.setSeed(403);
        sLens.setRadiationEnabled(true);
        sLens.spawnBlackHole(128, 128, 4000.0f, false);
        for (int t = 0; t < 15; ++t) sLens.step();
        const float bhEh = sLens.field().grids[0].eventHorizonRadius();
        sLens.spawnPhoton(60, 128 - int(bhEh) - 18, 2.0, 0.0, 550.0, 1.0);
        for (int t = 0; t < 25; ++t) sLens.step();
        CHECK(!sLens.photons().empty());
        CHECK(sLens.photons()[0].vy > 0.05f); // Bent downward (+y) toward BH at y=128!

        Simulation sLensW(256, 256);
        sLensW.clearSpace();
        sLensW.setSeed(404);
        sLensW.setRadiationEnabled(true);
        sLensW.spawnWhiteHole(128, 128, 4000.0f);
        for (int t = 0; t < 15; ++t) sLensW.step();
        const float whEh = sLensW.field().grids[0].eventHorizonRadius();
        sLensW.spawnPhoton(60, 128 - int(whEh) - 18, 2.0, 0.0, 550.0, 1.0);
        for (int t = 0; t < 25; ++t) sLensW.step();
        CHECK(!sLensW.photons().empty());
        CHECK(sLensW.photons()[0].vy < -0.05f); // Deflected upward (-y) away from WH at y=128!

        // (e) Wormhole Linking: matter & photons falling into linked BH exit linked WH!
        Simulation sWorm(320, 256);
        sWorm.clearSpace();
        sWorm.setSeed(405);
        sWorm.setRadiationEnabled(true);
        sWorm.spawnBlackHole(80, 128, 1000.0f, false);
        sWorm.spawnWhiteHole(240, 128, 1000.0f);
        for (int t = 0; t < 15; ++t) sWorm.step();
        std::uint64_t bhId = 0, whId = 0;
        std::string whName;
        for (const auto& g : sWorm.field().grids) {
            if (g.isBlackHole) bhId = g.body;
            if (g.isWhiteHole) { whId = g.body; whName = g.name; }
        }
        CHECK(bhId != 0 && whId != 0);
        CHECK(sWorm.linkWormholeByName(bhId, whName));
        // Drop Sand right inside BH's event horizon -> should emerge near WH (x ~ 240)!
        for (int dy = -2; dy <= 2; ++dy) sWorm.spawn(Material::Sand, 82, 128 + dy);
        // Fire a photon directly into BH -> should emerge near WH!
        sWorm.spawnPhoton(72, 128, 2.0, 0.0, 550.0, 1.0);
        for (int t = 0; t < 12; ++t) sWorm.step();
        int sandNearWh = 0;
        for (auto h : sWorm.particles().activeHandles()) {
            if (const auto* p = sWorm.particles().get(h); p && p->material == Material::Sand && p->x() > 190) {
                ++sandNearWh;
            }
        }
        int photonNearWh = 0;
        for (const auto& ph : sWorm.photons()) {
            if (ph.x > 160.0f) ++photonNearWh;
        }
        CHECK(sandNearWh >= 3);
        CHECK(photonNearWh >= 1);
    }

    // 41. 0.31.4: Antimatter (Antisand=83, Antiwater=84, Antihydrogen=85):
    //     coexists stably with other antimatter, obeys normal gravity/gravicenters,
    //     and annihilates any normal matter on contact into 2 opposite low-energy gamma rays!
    {
        CHECK(materialId(Material::Antisand) == 83);
        CHECK(materialId(Material::Antiwater) == 84);
        CHECK(materialId(Material::Antihydrogen) == 85);
        CHECK(MaterialCount >= 86);
        CHECK(isAntimatter(Material::Antisand) && isAntimatter(Material::Antiwater) && isAntimatter(Material::Antihydrogen));
        CHECK(isLiquid(Material::Antiwater));
        CHECK(isGas(Material::Antihydrogen));
        CHECK(isFuseable(Material::Antisand));

        // (a) Antimatter coexists stably with other antimatter (Antisand + Antiwater + Antihydrogen).
        Simulation sCo(96, 96);
        sCo.clearSpace();
        sCo.setSeed(410);
        sCo.setRadiationEnabled(true);
        for (int dy = -2; dy <= 2; ++dy) {
            for (int dx = -2; dx <= 2; ++dx) {
                sCo.spawn(Material::Antisand, 48 + dx, 48 + dy);
            }
        }
        sCo.spawn(Material::Antiwater, 51, 48);
        sCo.spawn(Material::Antihydrogen, 45, 48);
        const std::size_t n0 = sCo.particleCount();
        for (int t = 0; t < 25; ++t) sCo.step();
        CHECK(sCo.particleCount() == n0); // Zero self-annihilation!

        // (b) Cross-element matter-antimatter annihilation emits 2 opposite low-energy gamma rays!
        auto testAnnihilate = [](Material antiMat, Material normalMat, std::uint32_t seed) {
            Simulation s(96, 96);
            s.clearSpace();
            s.setSeed(seed);
            s.setRadiationEnabled(true);
            s.spawn(antiMat, 48, 48);
            s.spawn(normalMat, 49, 48);
            s.step();
            CHECK(s.particleCount() == 0); // Both pixels annihilated!
            int gammaCount = 0;
            const Photon* g1 = nullptr;
            const Photon* g2 = nullptr;
            for (const auto& ph : s.photons()) {
                if (!ph.isNeutron && ph.wavelength < 0.02f) {
                    if (!g1) g1 = &ph;
                    else if (!g2) g2 = &ph;
                    ++gammaCount;
                }
            }
            CHECK(gammaCount == 2);
            CHECK(g1 != nullptr && g2 != nullptr);
            // Opposite directions: dot(v1, v2) / (|v1||v2|) <= -0.99
            const double dot = double(g1->vx) * double(g2->vx) + double(g1->vy) * double(g2->vy);
            const double m1 = std::hypot(double(g1->vx), double(g1->vy));
            const double m2 = std::hypot(double(g2->vx), double(g2->vy));
            CHECK(m1 > 0.0 && m2 > 0.0 && (dot / (m1 * m2)) < -0.99);
            // 1 standard photon packet per gamma ray
            CHECK(std::abs(g1->weight - 1.0) < 1e-6);
        };
        testAnnihilate(Material::Antisand,     Material::Water,  411);
        testAnnihilate(Material::Antiwater,    Material::Iron,   412);
        testAnnihilate(Material::Antihydrogen, Material::Oxygen, 413);

        // (c) Fused Antisand also annihilates normal matter on contact!
        Simulation sFused(96, 96);
        sFused.clearSpace();
        sFused.setSeed(414);
        sFused.setRadiationEnabled(true);
        sFused.spawnFused(Material::Antisand, 48, 48);
        sFused.spawnFused(Material::Antisand, 48, 49);
        sFused.spawn(Material::Sand, 49, 48);
        sFused.step();
        CHECK(sFused.particleCount() == 1); // 1 Antisand + 1 Sand annihilated, 1 Antisand remains!
    }

    // 42. 0.31.5: False Vacuum Decay (VacuumSeed=86):
    //     fast expansion up to maxRadius (and unlimited), seed stays intact, erasing restores normal
    //     physics, Anti-Grav / Vortex-Grav / Phase-Scramble / Light-Shift laws work inside bubble only!
    {
        CHECK(materialId(Material::VacuumSeed) == 86);
        CHECK(MaterialCount >= 94);

        // (a) Fast expansion to maxRadius, InvertedGravity flips gravity inside bubble only,
        //     erasing seed immediately removes bubble and restores normal gravity!
        Simulation sVac(256, 256);
        sVac.clearSpace();
        sVac.setSeed(420);
        sVac.setRadiationEnabled(true);
        // Build a small planetoid at (128, 128)
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sVac.spawn(Material::Iron, 128 + dx, 128 + dy);
        for (int t = 0; t < 15; ++t) sVac.step();
        const auto gNorm = sVac.gravityAt(160.5f, 128.5f);
        CHECK(gNorm.strength > 0.0f && gNorm.x < -0.8f); // Pulls left (-x) toward (128, 128)

        // Place VacuumSeed with maxRadius = 40 and forced InvertedGravity + PhotonShift (blueshift)
        CHECK(sVac.spawnVacuumSeed(160, 128, 40.0f, false,
                                   Simulation::VacuumInvertedGravity | Simulation::VacuumPhotonShift));
        for (int t = 0; t < 25; ++t) sVac.step();
        CHECK(sVac.vacuumFields().size() == 1);
        CHECK(std::abs(sVac.vacuumFields()[0].radius - 40.0f) < 1e-2f); // Reached maxRadius quickly!
        // Gravity inside bubble at (165, 128) is inverted (+x), while outside at (96, 128) is normal (+x toward 128)!
        const auto gIn = sVac.gravityAt(165.5f, 128.5f);
        const auto gOut = sVac.gravityAt(96.5f, 128.5f);
        CHECK(gIn.strength > 0.0f && gIn.x > 0.8f);
        CHECK(gOut.strength > 0.0f && gOut.x > 0.8f);

        // Photon crossing the open side of the bubble blueshifts sharply!
        sVac.spawnPhoton(172, 134, 2.0, 0.0, 2000.0, 1.0);
        for (int t = 0; t < 8; ++t) sVac.step();
        bool sawBlueshifted = false;
        for (const auto& ph : sVac.photons()) {
            if (ph.wavelength < 1200.0f) { sawBlueshifted = true; break; }
        }
        CHECK(sawBlueshifted);

        // Erasing the VacuumSeed immediately removes the field and restores normal gravity!
        CHECK(sVac.eraseAt(160, 128));
        CHECK(sVac.vacuumFields().empty());
        const auto gRestored = sVac.gravityAt(165.5f, 128.5f);
        CHECK(gRestored.strength > 0.0f && gRestored.x < -0.8f);

        // (b) VortexGravity (outward swirl), SquareGravity, SpringGravity, Snowglobe reflection,
        //     Light-Shift 1.5nm floor, SlowMo timeScaleAt, and Unlimited expansion!
        Simulation sVort(256, 256);
        sVort.clearSpace();
        sVort.setSeed(421);
        sVort.setRadiationEnabled(true);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sVort.spawn(Material::Iron, 128 + dx, 128 + dy);
        for (int t = 0; t < 15; ++t) sVort.step();
        CHECK(sVort.spawnVacuumSeed(160, 128, 40.0f, true,
                                    Simulation::VacuumVortexGravity | Simulation::VacuumSlowMo |
                                    Simulation::VacuumPhotonShift | Simulation::VacuumSnowglobe));
        for (int t = 0; t < 60; ++t) sVort.step();
        CHECK(sVort.vacuumFields().size() == 1);
        CHECK(sVort.vacuumFields()[0].radius > 120.0f); // Unlimited expands freely!
        const auto gVort = sVort.gravityAt(165.5f, 128.5f);
        CHECK(gVort.strength > 0.0f && std::abs(gVort.y) > 0.7f && gVort.x > 0.1f); // Outward-swirling vortex!
        CHECK(sVort.timeScaleAt(160, 128) < 0.3f); // Slow-Mo local Chronite effect!
        // Light-Shift caps blueshifting at >= 1.5 nm (low X-ray)!
        sVort.spawnPhoton(175, 134, 2.0, 0.0, 2.0, 1.0);
        for (int t = 0; t < 6; ++t) sVort.step();
        CHECK(!sVort.photons().empty());
        CHECK(sVort.photons()[0].wavelength >= 1.5f);

        // (c) SquareGravity snaps diagonal gravity strictly onto a cardinal axis,
        //     and Snowglobe reflects photons back inward off a settled bubble wall!
        Simulation sSq(256, 256);
        sSq.clearSpace();
        sSq.setSeed(422);
        sSq.setRadiationEnabled(true);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sSq.spawn(Material::Iron, 128 + dx, 128 + dy);
        for (int t = 0; t < 15; ++t) sSq.step();
        CHECK(sSq.spawnVacuumSeed(150, 145, 50.0f, false,
                                  Simulation::VacuumSquareGravity | Simulation::VacuumSnowglobe));
        for (int t = 0; t < 25; ++t) sSq.step();
        const auto gSq = sSq.gravityAt(150.5f, 145.5f);
        CHECK(gSq.strength > 0.0f && (std::abs(gSq.x) < 1e-4f || std::abs(gSq.y) < 1e-4f));
        sSq.spawnPhoton(196, 145, 2.0, 0.0, 550.0, 1.0);
        for (int t = 0; t < 6; ++t) sSq.step();
        bool sawReflected = false;
        for (const auto& ph : sSq.photons()) {
            if (ph.vx < 0.0f) { sawReflected = true; break; }
        }
        CHECK(sawReflected);

        // (d) Liquid-Light clamps photons to >= 630nm red and pools them on top of matter without absorption!
        Simulation sLL(128, 128);
        sLL.clearSpace();
        sLL.setSeed(423);
        sLL.setRadiationEnabled(true);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sLL.spawn(Material::Iron, 64 + dx, 64 + dy);
        for (int t = 0; t < 15; ++t) sLL.step();
        CHECK(sLL.spawnVacuumSeed(64, 42, 40.0f, false, Simulation::VacuumLiquidLight));
        for (int t = 0; t < 20; ++t) sLL.step();
        sLL.spawnPhoton(64, 46, 2.0, 0.0, 450.0, 1.0); // Blue photon -> clamps to >= 630nm red & pools!
        for (int t = 0; t < 25; ++t) sLL.step();
        CHECK(sLL.photons().size() == 1); // Not absorbed by Iron!
        CHECK(sLL.photons()[0].wavelength >= 630.0f);
        CHECK(sLL.photons()[0].y > 47.0f && sLL.photons()[0].y < 54.0f); // Settled down onto Iron surface!

        // (e) Checker-Grav flips gravity sign between adjacent 16x16 tiles!
        Simulation sChk(256, 256);
        sChk.clearSpace();
        sChk.setSeed(424);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sChk.spawn(Material::Iron, 128 + dx, 128 + dy);
        for (int t = 0; t < 15; ++t) sChk.step();
        CHECK(sChk.spawnVacuumSeed(160, 128, 60.0f, false, Simulation::VacuumCheckerGravity));
        for (int t = 0; t < 30; ++t) sChk.step();
        const auto gA = sChk.gravityAt(162.5f, 128.5f); // tile x=10
        const auto gB = sChk.gravityAt(178.5f, 128.5f); // tile x=11 (flipped!)
        CHECK(gA.strength > 0.0f && gB.strength > 0.0f && (gA.x * gB.x < -0.5f));

        // (f) Zero-G turns gravity completely off inside the bubble; Game-Of-Life evolves a blinker!
        Simulation sGol(128, 128);
        sGol.clearSpace();
        sGol.setSeed(425);
        sGol.setRadiationEnabled(false);
        CHECK(sGol.spawnVacuumSeed(64, 48, 40.0f, false,
                                   Simulation::VacuumZeroGravity | Simulation::VacuumGameOfLife));
        // Classic horizontal blinker (3 cells at y=64, x=63..65) -> flips vertical (y=63..65, x=64)!
        sGol.spawn(Material::Iron, 63, 64);
        sGol.spawn(Material::Iron, 64, 64);
        sGol.spawn(Material::Iron, 65, 64);
        for (int t = 0; t < 20; ++t) sGol.step();
        CHECK(sGol.gravityAt(64.5f, 64.5f).strength == 0.0f);
        // After 10 ticks (at t=10 or t=20), blinker stays alive with 3 Iron cells!
        int ironGol = 0;
        for (auto h : sGol.particles().activeHandles()) {
            if (const auto* p = sGol.particles().get(h); p && p->material == Material::Iron) ++ironGol;
        }
        CHECK(ironGol == 3);

        // (g) Explicit defaultVacuumLaws applies chosen rules on spawn; 0 rolls random rules!
        Simulation sSel(96, 96);
        sSel.clearSpace();
        sSel.setSeed(426);
        const std::uint32_t chosen = Simulation::VacuumPopcorn | Simulation::VacuumRainbow;
        sSel.setDefaultVacuumLaws(chosen);
        CHECK(sSel.spawn(Material::VacuumSeed, 40, 48));
        CHECK(sSel.vacuumFields().size() == 1);
        CHECK(sSel.vacuumFields()[0].laws == chosen);
        sSel.setDefaultVacuumLaws(0);
        CHECK(sSel.spawn(Material::VacuumSeed, 56, 48));
        CHECK(sSel.vacuumFields().size() == 2);
        CHECK(sSel.vacuumFields()[1].laws != 0U);

        // (h) Color-Sort rapidly sorts a realistic 7-color planetoid inside a 120px bubble!
        Simulation sCs(160, 160);
        sCs.clearSpace();
        sCs.setSeed(427);
        sCs.setRadiationEnabled(false);
        static constexpr Material rainbowMats[] = {
            Material::Basalt, Material::Rust, Material::Sand, Material::Leaf, Material::Water, Material::Iridium, Material::Quartz
        };
        for (int dy = -16; dy <= 16; ++dy) {
            for (int dx = -16; dx <= 16; ++dx) {
                if (dx * dx + dy * dy <= 256) {
                    const int idx = ((dx * 7 + dy * 13) % 7 + 7) % 7;
                    sCs.spawn(rainbowMats[idx], 80 + dx, 80 + dy);
                }
            }
        }
        CHECK(sCs.spawnVacuumSeed(80, 48, 120.0f, false, Simulation::VacuumColorSort));
        const int sdx = sCs.vacuumFields()[0].sortDx;
        const int sdy = sCs.vacuumFields()[0].sortDy;
        for (int t = 0; t < 90; ++t) sCs.step();
        // Verify all 7 color bands are strictly ordered along (sdx, sdy)!
        double prevAvg = -1e9;
        for (Material m : rainbowMats) {
            double sum = 0.0; int n = 0;
            for (auto h : sCs.particles().activeHandles()) {
                if (const auto* p = sCs.particles().get(h); p && p->material == m) {
                    sum += double((p->x() - 80) * sdx + (p->y() - 80) * sdy);
                    ++n;
                }
            }
            CHECK(n > 50);
            const double avg = sum / double(n);
            CHECK(avg > prevAvg + 1.5);
            prevAvg = avg;
        }
    }

    // 43. 0.32.0 Volcanism: Brimstone heating & pressure, radiation-only Chronite, volcanic outgassing, & CO2 greenhouse!
    {
        // (a) Episodic Brimstone wakes after dormancy, coordinates with neighbors, melts Basalt -> Lava, & emits pressure!
        Simulation sTh(96, 96);
        sTh.clearSpace();
        sTh.setSeed(430);
        sTh.setRadiationEnabled(false);
        sTh.setHeatInterval(1);
        sTh.setBrimstoneParams(2700.0f, 40.0f, 12.0f, 40);
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                sTh.spawn((std::abs(dx) <= 1 && std::abs(dy) <= 1) ? Material::Brimstone : Material::Basalt, 48 + dx, 48 + dy);
        bool sawPressure = false;
        int peakLava = 0;
        for (int t = 0; t < 480; ++t) {
            sTh.step();
            if (sTh.pressure().sample(48, 48).p > 0.5f) sawPressure = true;
            int curLava = 0;
            for (auto h : sTh.particles().activeHandles())
                if (const auto* p = sTh.particles().get(h); p && p->material == Material::Lava) ++curLava;
            if (curLava > peakLava) peakLava = curLava;
        }
        CHECK(peakLava > 0);
        CHECK(sawPressure);

        // (b) Chronite radiationOnly mode accelerates radiation timeScaleAt(..., true) while leaving cond/rx at 1.0!
        Simulation sCh(96, 96);
        sCh.clearSpace();
        sCh.setSeed(431);
        sCh.setChroniteDefaultScale(1000.0f);
        sCh.setChroniteDefaultRadiationOnly(true);
        CHECK(sCh.spawn(Material::Chronite, 48, 48));
        CHECK(sCh.timeScaleAt(52, 48, true) > 900.0f);
        CHECK(std::abs(sCh.timeScaleAt(52, 48, false) - 1.0f) < 1e-4f);
        sCh.setChroniteRadiationOnlyAt(48, 48, false);
        CHECK(sCh.timeScaleAt(52, 48, false) > 900.0f);

        // (c) Volcanic outgassing reactions: hot Lava + Limestone -> CO2, + Clay -> Steam, + Basalt -> GaseousSulfur!
        Simulation sVol(96, 96);
        sVol.clearSpace();
        sVol.setSeed(432);
        sVol.setRadiationEnabled(false);
        sVol.setHeatConductivityScale(0.0);
        for (int x = 20; x < 76; x += 2) {
            sVol.spawn(Material::Lava, x, 30);      sVol.setTemperature(x, 30, 1600.0f);
            sVol.spawn(Material::Limestone, x+1, 30);
            sVol.spawn(Material::Lava, x, 45);      sVol.setTemperature(x, 45, 1600.0f);
            sVol.spawn(Material::Clay, x+1, 45);
            sVol.spawn(Material::Lava, x, 60);      sVol.setTemperature(x, 60, 1650.0f);
            sVol.spawn(Material::Basalt, x+1, 60);
        }
        for (int t = 0; t < 240; ++t) sVol.step();
        int nCO2 = 0, nSteam = 0, nSulfur = 0;
        for (auto h : sVol.particles().activeHandles()) {
            const auto* p = sVol.particles().get(h);
            if (!p) continue;
            if (p->material == Material::CO2) ++nCO2;
            else if (p->material == Material::Steam) ++nSteam;
            else if (p->material == Material::GaseousSulfur || p->material == Material::MoltenSulfur || p->material == Material::Sulfur) ++nSulfur;
        }
        CHECK(nCO2 > 0);
        CHECK(nSteam > 0);
        CHECK(nSulfur > 0);

        // (d) CO2 greenhouse IR absorption: CO2 absorbs thermal IR (>= 2000 nm) much more strongly than N2!
        auto measureIRTransmit = [](Material gas) {
            Simulation s(96, 96);
            s.clearSpace();
            s.setSeed(433);
            s.setRadiationEnabled(true);
            for (int y = 40; y <= 56; ++y)
                for (int x = 32; x <= 64; ++x)
                    s.spawn(gas, x, y);
            for (int i = 0; i < 60; ++i)
                s.spawnPhoton(28, 42 + (i % 13), 2.0, 0.0, 6000.0, 1.0); // Thermal IR (6000 nm)
            for (int t = 0; t < 22; ++t) s.step();
            int passed = 0;
            for (const auto& ph : s.photons()) if (ph.x > 65.0f) ++passed;
            return passed;
        };
        CHECK(measureIRTransmit(Material::CO2) < measureIRTransmit(Material::Nitrogen) / 2);

        // (e) Neighborhood radiative cooling: conserves energy, preserves Stefan-Boltzmann power,
        //     and NEVER cools neighbors that are cooler than the emitter!
        auto totalThermalEnergy = [](const Simulation& s) {
            double E = 0.0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h))
                    E += heatCapacity(*p) * (double(p->temperature) - MinTemperature);
            }
            return E;
        };
        auto runCoolingPower = [&](int coolR, float chronScale) {
            Simulation s(96, 96);
            s.clearSpace(); s.setSeed(434);
            s.setRadiationEnabled(true);
            s.setHeatConductivityScale(0.0); // isolate pure radiative emission!
            s.setSurfaceCoolingRadius(coolR);
            if (chronScale > 1.0f) {
                s.setChroniteDefaultScale(chronScale);
                s.spawn(Material::Chronite, 48, 80);
            }
            // 7x7 block of hot Basalt (400 C) with one cold Basalt (10 C) next to top edge!
            for (int dy = -3; dy <= 3; ++dy)
                for (int dx = -3; dx <= 3; ++dx) {
                    s.spawn(Material::Basalt, 48 + dx, 48 + dy);
                    s.setTemperature(48 + dx, 48 + dy, (dx == 0 && dy == -2) ? 10.0f : 400.0f);
                }
            const double E0 = totalThermalEnergy(s);
            for (int t = 0; t < 40; ++t) s.step();
            const double E1 = totalThermalEnergy(s);
            const auto* cold = s.particles().get(s.planetoid().grid.at(48, 46));
            CHECK(cold && cold->temperature >= 9.99f); // Cooler neighbor NEVER cooled!
            return E0 - E1;
        };
        const double dE_r0 = runCoolingPower(0, 500.0f);
        const double dE_r4 = runCoolingPower(4, 500.0f);
        CHECK(dE_r0 > 10.0 && dE_r4 > 10.0);
        // Total emitted energy matches within 25% (no clipping or runaway amplification)!
        CHECK(dE_r4 > dE_r0 * 0.75 && dE_r4 < dE_r0 * 1.35);

        // (f) Trapped subsurface pressure: persists inside packed rock (with <=5 gas), dissipates when OFF!
        auto measureTrappedSumP = [](int trappedOn) {
            Simulation sPr(96, 96);
            sPr.clearSpace(); sPr.setSeed(435);
            sPr.setRadiationEnabled(false);
            sPr.setTrappedSubsurfacePressure(trappedOn);
            for (int y = 24; y < 72; ++y)
                for (int x = 24; x < 72; ++x)
                    sPr.spawn(Material::Basalt, x, y);
            sPr.addPressure(48, 48, 40.0f);
            for (int t = 0; t < 50; ++t) sPr.step();
            float sumP = 0.0f;
            for (int y = 28; y < 68; y += 8)
                for (int x = 28; x < 68; x += 8)
                    sumP += std::max(0.0f, sPr.pressure().sample(x, y).p);
            return sumP;
        };
        const float sumOff = measureTrappedSumP(0);
        const float sumOn  = measureTrappedSumP(1);
        CHECK(sumOff < 1.0f);
        CHECK(sumOn > 20.0f);

        // (g) Moving planetoid carries its trapped subsurface pressure rigidly (no trailing burst)!
        Simulation sMov(160, 160);
        sMov.clearSpace(); sMov.setSeed(436);
        sMov.setRadiationEnabled(false);
        sMov.setDriftPercent(100);
        sMov.setTrappedSubsurfacePressure(1);
        for (int dy = -20; dy <= 20; ++dy)
            for (int dx = -20; dx <= 20; ++dx)
                if (dx * dx + dy * dy <= 400) sMov.spawn(Material::Basalt, 56 + dx, 80 + dy);
        for (int t = 0; t < 5; ++t) sMov.step();
        CHECK(!sMov.field().grids.empty());
        // Give the planetoid a steady rightward velocity (+1.0 px/tick -> moves ~24 px in 24 ticks!)
        auto& gMov = sMov.planetoid().field.grids[0];
        gMov.customVelocity = true;
        gMov.speedLimit = 2.0f;
        gMov.impulse = {1.0f, 0.0f};
        gMov.velocity = {1000, 0};
        sMov.addPressure(56, 80, 45.0f);
        for (int t = 0; t < 24; ++t) sMov.step();
        const Cell newCenter = sMov.field().grids[0].center;
        CHECK(newCenter.x >= 72);
        // Pressure followed the moving center rather than getting left behind at x=56!
        float pAtNew = 0.0f, pAtOld = 0.0f;
        for (int dy = -8; dy <= 8; dy += 8)
            for (int dx = -8; dx <= 8; dx += 8) {
                pAtNew += std::max(0.0f, sMov.pressure().sample(newCenter.x + dx, newCenter.y + dy).p);
                pAtOld += std::max(0.0f, sMov.pressure().sample(48 + dx, 80 + dy).p);
            }
        CHECK(pAtNew > pAtOld + 5.0f);
    }

    // 44. 0.32.1 New Explosives: DEST, Fireworks, Chaff Bomb + Chaff optics/sintering, Cluster, Flashbang!
    {
        auto countMat = [](const Simulation& sim, Material m) {
            int n = 0;
            for (auto h : sim.particles().activeHandles())
                if (const auto* p = sim.particles().get(h); p && p->material == m) ++n;
            return n;
        };
        // (a) DEST tunnels inward on contact, destroys rock, releases huge pressure & emits 4-pointed beam flashes!
        Simulation sD(96, 96);
        sD.clearSpace(); sD.setSeed(440);
        sD.setRadiationEnabled(false);
        for (int dy = -12; dy <= 12; ++dy)
            for (int dx = -12; dx <= 12; ++dx)
                if (dx * dx + dy * dy <= 144) sD.spawn(Material::Basalt, 48 + dx, 56 + dy);
        sD.step(); // establish gravity center
        const int beforeBasalt = countMat(sD, Material::Basalt);
        sD.spawn(Material::Dest, 48, 43);
        bool sawFlash = false;
        float peakP = 0.0f;
        for (int t = 0; t < 45; ++t) {
            sD.step();
            if (!sD.explosiveFlashes().empty()) sawFlash = true;
            for (int sy = 44; sy <= 56; sy += 4)
                peakP = std::max(peakP, std::abs(sD.pressure().sample(48, sy).p));
        }
        CHECK(sawFlash);
        CHECK(peakP > 30.0f);
        CHECK(countMat(sD, Material::Basalt) < beforeBasalt - 15);

        // (b) Fireworks ignites on Fire, rockets up, bursts into rainbow embers, and decays into Smoke!
        Simulation sFw(96, 96);
        sFw.clearSpace(); sFw.setSeed(441);
        sFw.setRadiationEnabled(false);
        sFw.spawn(Material::Fireworks, 48, 60);
        sFw.spawn(Material::Fire, 48, 61);
        bool sawEmbers = false;
        int peakEmbers = 0;
        for (int t = 0; t < 160; ++t) {
            sFw.step();
            int emb = 0;
            for (auto h : sFw.particles().activeHandles()) {
                if (const auto* p = sFw.particles().get(h); p && p->material == Material::Fireworks && p->aux1 == 2) ++emb;
            }
            if (emb >= 6) sawEmbers = true;
            peakEmbers = std::max(peakEmbers, emb);
        }
        CHECK(sawEmbers);
        CHECK(peakEmbers >= 6);

        // (c) Chaff Bomb bursts into mass-conserving low-density Chaff; Chaff reflects photons & sinters into Iron at >=500 C!
        Simulation sCb(96, 96);
        sCb.clearSpace(); sCb.setSeed(442);
        sCb.setRadiationEnabled(false);
        sCb.spawn(Material::ChaffBomb, 48, 48);
        sCb.setTemperature(48, 48, 400.0f);
        for (int t = 0; t < 6; ++t) sCb.step();
        int chaffCount = 0;
        float chaffMass = 0.0f;
        for (auto h : sCb.particles().activeHandles()) {
            if (const auto* p = sCb.particles().get(h); p && p->material == Material::Chaff) {
                ++chaffCount;
                chaffMass += p->mass;
            }
        }
        const float origChaffBombMass = properties(Material::ChaffBomb).density;
        CHECK(chaffCount >= 8);
        CHECK(std::abs(chaffMass - origChaffBombMass) < 0.05f);

        // Hot adjacent Chaff reconsolidates into normal-density Iron!
        Simulation sCf(64, 64);
        sCf.clearSpace(); sCf.setSeed(443);
        sCf.setRadiationEnabled(false);
        for (int dy = -3; dy <= 2; ++dy)
            for (int dx = -3; dx <= 2; ++dx) {
                if (sCf.spawn(Material::Chaff, 32 + dx, 32 + dy)) sCf.setTemperature(32 + dx, 32 + dy, 750.0f);
            }
        for (int t = 0; t < 30; ++t) sCf.step();
        CHECK(countMat(sCf, Material::Iron) >= 1);

        // Chaff reflects/scatters photons!
        Simulation sCr(64, 64);
        sCr.clearSpace(); sCr.setSeed(444);
        sCr.setRadiationEnabled(true);
        for (int y = 24; y <= 40; ++y) sCr.spawn(Material::Chaff, 36, y);
        for (int i = 0; i < 12; ++i) sCr.spawnPhoton(24, 32, 6.0, 0.0, 520.0, 10.0);
        bool sawScattered = false;
        for (int t = 0; t < 25; ++t) {
            sCr.step();
            for (const auto& ph : sCr.photons()) {
                if (std::abs(ph.vy) > 0.2f || ph.vx < 0.0f) { sawScattered = true; break; }
            }
        }
        CHECK(sawScattered);

        // (d) Cluster rockets skyward before popping into 7 armed mini-bomblets that detonate!
        Simulation sCl(128, 128);
        sCl.clearSpace(); sCl.setSeed(445);
        sCl.setRadiationEnabled(false);
        sCl.spawn(Material::Cluster, 64, 80);
        sCl.setTemperature(64, 80, 400.0f);
        bool sawLaunch = false;
        bool sawSubmunitions = false;
        for (int t = 0; t < 140; ++t) {
            sCl.step();
            int armed = 0;
            for (auto h : sCl.particles().activeHandles()) {
                if (const auto* p = sCl.particles().get(h); p && p->material == Material::Cluster) {
                    if (p->aux1 == 1 && std::hypot(float(p->x() - 64), float(p->y() - 80)) > 8.0f) sawLaunch = true;
                    if (p->aux1 == 2) ++armed;
                }
            }
            if (armed >= 4) sawSubmunitions = true;
        }
        CHECK(sawLaunch);
        CHECK(sawSubmunitions);
        CHECK(countMat(sCl, Material::Cluster) == 0); // all submunitions detonated!
        // All 5 new explosives are fuseable!
        CHECK(isFuseable(Material::Dest) && isFuseable(Material::Fireworks) &&
              isFuseable(Material::ChaffBomb) && isFuseable(Material::Cluster) &&
              isFuseable(Material::Flashbang));

        // (e) Flashbang emits a blinding burst of visible + UV photons with low pressure!
        Simulation sFb(96, 96);
        sFb.clearSpace(); sFb.setSeed(446);
        sFb.setRadiationEnabled(true);
        sFb.spawn(Material::Flashbang, 48, 48);
        sFb.setTemperature(48, 48, 350.0f);
        int peakPhotons = 0;
        bool sawFlashRing = false;
        for (int t = 0; t < 8; ++t) {
            sFb.step();
            peakPhotons = std::max(peakPhotons, int(sFb.photons().size()));
            if (!sFb.explosiveFlashes().empty()) sawFlashRing = true;
        }
        CHECK(peakPhotons >= 30);
        CHECK(sawFlashRing);

        // (f) 0.32.2 Volcanic fertility loop: Lava + Steam -> Soot (mass-conserving), Soot + Water -> Soil!
        Simulation sAsh(64, 64);
        sAsh.clearSpace(); sAsh.setSeed(447);
        sAsh.setRadiationEnabled(false);
        for (int dy = -3; dy <= 3; ++dy)
            for (int dx = -3; dx <= 3; ++dx) {
                if (std::abs(dx) == 3 || std::abs(dy) == 3) {
                    sAsh.spawn(Material::Adamantite, 32 + dx, 32 + dy);
                } else {
                    const bool lava = ((dx + dy) & 1) == 0;
                    if (sAsh.spawn(lava ? Material::Lava : Material::Steam, 32 + dx, 32 + dy)) {
                        sAsh.setTemperature(32 + dx, 32 + dy, lava ? 1480.0f : 400.0f);
                    }
                }
            }
        const int initialAshPixels = int(sAsh.particleCount());
        int sawSoot = 0;
        for (int t = 0; t < 160; ++t) {
            sAsh.step();
            sawSoot = std::max(sawSoot, countMat(sAsh, Material::Soot));
        }
        CHECK(sawSoot >= 1);
        CHECK(int(sAsh.particleCount()) <= initialAshPixels);

        Simulation sFert(64, 64);
        sFert.clearSpace(); sFert.setSeed(448);
        sFert.setRadiationEnabled(false);
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx) {
                const bool soot = ((dx + dy) & 1) == 0;
                if (sFert.spawn(soot ? Material::Soot : Material::Water, 32 + dx, 32 + dy)) {
                    sFert.setTemperature(32 + dx, 32 + dy, 25.0f);
                }
            }
        for (int t = 0; t < 200; ++t) sFert.step();
        CHECK(countMat(sFert, Material::Soil) >= 1);
    }

    // 45. 0.33.0 Planetary History Ledger: temp swings, bundled explosives, bundled gamma rays, hazardous elements, vacuum decay!
    {
        Simulation sH(128, 128);
        sH.clearSpace(); sH.setSeed(450);
        sH.setRadiationEnabled(true);
        // Build a cool temperate Basalt planetoid at (64, 64) above formationMass (1000)
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx)
                if (dx * dx + dy * dy <= 256) {
                    if (sH.spawn(Material::Basalt, 64 + dx, 64 + dy)) sH.setTemperature(64 + dx, 64 + dy, 20.0f);
                }
        for (int t = 0; t < 185; ++t) sH.step(); // initialize BodyHistoryState baseline at Temperate (20 C)
        CHECK(!sH.field().grids.empty());
        const std::uint64_t bid = sH.field().grids[0].body;

        // 1. Introduce hazardous element (Calorite) -> bundled hazard event!
        for (int i = 0; i < 4; ++i) sH.spawn(Material::Calorite, 64 + i, 44);

        // 2. Absorb several high-energy gamma photons (wavelength <= 1.0 nm) -> bundled gamma event!
        for (int i = 0; i < 6; ++i) sH.spawnPhoton(35, 64, 6.0, 0.0, 0.05, 4.0);

        // 3. Detonate several Bombs -> bundled explosive event!
        for (int i = 0; i < 4; ++i) {
            if (sH.spawn(Material::Bomb, 60 + i * 2, 42)) sH.setTemperature(60 + i * 2, 42, 400.0f);
        }

        // 4. Heat the planetoid into Molten (>1200 C) and run 185 ticks -> temp regime swing logged!
        for (auto h : sH.particles().activeHandles()) {
            if (auto* p = sH.particles().get(h); p && p->material == Material::Basalt) p->temperature = 1450.0f;
        }
        for (int t = 0; t < 365; ++t) sH.step(); // 2-sample dwell at 180-tick cadence to detect temp swing!
        // 5. Spawn a VacuumSeed nearby and run 185 ticks -> false vacuum interaction logged!
        sH.spawn(Material::VacuumSeed, 64, 40);
        for (int t = 0; t < 185; ++t) sH.step();

        bool sawHazard = false, sawGamma = false, sawExplosive = false, sawTemp = false, sawVacuum = false;
        int gammaEvents = 0, expEvents = 0;
        for (const auto& ev : sH.history()) {
            if (ev.bodyId == bid && ev.tag.rfind("hazard:", 0) == 0) sawHazard = true;
            if (ev.bodyId == bid && ev.tag == "gamma") { sawGamma = true; ++gammaEvents; }
            if (ev.bodyId == bid && ev.tag == "explosive") { sawExplosive = true; ++expEvents; }
            if (ev.bodyId == bid && ev.tag == "temp") sawTemp = true;
            if (ev.bodyId == bid && ev.tag == "vacuum") sawVacuum = true;
        }
        CHECK(sawHazard);
        CHECK(sawGamma && gammaEvents == 1);     // bundled into 1 event!
        CHECK(sawExplosive && expEvents == 1);   // bundled into 1 event!
        CHECK(sawTemp);
        CHECK(sawVacuum);
    }

    // 46. 0.34.0: Plutonium (ID 94) properties, neutron-induced fission (2-4 neutrons, heat, pressure,
    //     80% Lead / 20% 2-daughter split summing to 94 with strict mass conservation and no excluded elements),
    //     and high-pressure spontaneous fission!
    {
        CHECK(materialId(Material::Plutonium) == 94);
        CHECK(properties(Material::Plutonium).density == properties(Material::Iron).density);
        CHECK(properties(Material::Plutonium).stratificationResistance >= 90.0f);

        // A. Run 60 isolated single-pixel neutron-induced fissions and check mass conservation,
        //    2-4 emitted neutrons, heat + pressure spike, Lead vs 2-daughter a+b==94 split, and exclusions!
        int leadOutcomes = 0, splitOutcomes = 0, verifiedSum94 = 0;
        auto isExcluded = [](Material m) {
            const int id = materialId(m);
            return id <= 0 || id >= 94 || id == PhotonElementId || id == NeutronElementId ||
                   m == Material::Bremsstrahlite || m == Material::Adamantite ||
                   m == Material::Grail || m == Material::Chronite || m == Material::Strangelet ||
                   m == Material::BlackHole || m == Material::WhiteHole ||
                   m == Material::VacuumSeed || isAntimatter(m);
        };
        for (int trial = 0; trial < 60; ++trial) {
            Simulation sp(96, 96);
            sp.clearSpace();
            sp.setSeed(9400 + trial);
            sp.setRadiationEnabled(true);
            sp.setHeatConductivityScale(0.0);
            CHECK(sp.spawn(Material::Plutonium, 48, 48));
            const float initMass = properties(Material::Plutonium).density;
            // Fire a neutron directly into (48, 48)
            int extraFired = 0;
            for (int retry = 0; retry < 4; ++retry) {
                sp.spawnNeutron(45, 48, 3.0, 0.0, 1, 10);
                sp.step();
                const auto* center = sp.particles().get(sp.planetoid().grid.at(48, 48));
                if (!center || center->material != Material::Plutonium) break;
                ++extraFired;
            }
            // Collect all resulting particles (excluding any still-Plutonium)
            std::vector<const Particle*> prods;
            double totalMass = 0.0;
            float maxT = 0.0f;
            for (auto h : sp.particles().activeHandles()) {
                if (const auto* q = sp.particles().get(h)) {
                    prods.push_back(q);
                    totalMass += double(q->mass);
                    maxT = std::max(maxT, q->temperature);
                }
            }
            CHECK(!prods.empty());
            CHECK(prods[0]->material != Material::Plutonium);
            CHECK(maxT > 500.0f);
            // Count emitted neutrons (2..4, plus any earlier missed probe neutron still in flight)
            int nCnt = 0;
            for (const auto& ph : sp.photons()) if (ph.isNeutron) ++nCnt;
            CHECK(nCnt >= 2 && nCnt <= 4 + extraFired);
            // Note: Lead at 1420 C immediately melts into MoltenLead on the same step (preserving mass);
            // if a 20% split happens to pick an explosive (e.g. Bomb/Flashbang), it may detonate at 1420 C.
            if (prods.size() == 1 && (prods[0]->material == Material::Iron || prods[0]->material == Material::MoltenIron)) {
                CHECK(std::abs(totalMass - double(initMass)) < 1e-2);
                ++leadOutcomes;
            } else if (prods.size() == 2) {
                CHECK(std::abs(totalMass - double(initMass)) < 1e-2);
                const Material m0 = prods[0]->material, m1 = prods[1]->material;
                if (materialId(m0) > 0 && materialId(m1) > 0) {
                    CHECK(!isExcluded(m0));
                    CHECK(!isExcluded(m1));
                    // Exclude hot-phase products that changed phase at 1420 C on the same step (e.g. Water->Steam, Rock->Lava, Wood->Carbon).
                    auto isHotPhaseProduct = [](Material m) {
                        return m == Material::Steam || m == Material::Lava || m == Material::Carbon ||
                               m == Material::Smoke || m == Material::Fire || m == Material::Plasma;
                    };
                    if (!isHotPhaseProduct(m0) && !isHotPhaseProduct(m1)) {
                        CHECK(materialId(m0) + materialId(m1) == 94);
                        ++verifiedSum94;
                    }
                }
                ++splitOutcomes;
            }
        }
        CHECK(leadOutcomes >= 24);
        CHECK(splitOutcomes >= 8);
        CHECK(verifiedSum94 >= 3);

        // B. High-pressure spontaneous fission without any initial neutron!
        Simulation spP(96, 96);
        spP.clearSpace();
        spP.setSeed(9499);
        spP.setRadiationEnabled(true);
        for (int dy = -2; dy <= 2; ++dy)
            for (int dx = -2; dx <= 2; ++dx)
                spP.spawn(Material::Plutonium, 48 + dx, 48 + dy);
        bool sawFission = false;
        for (int t = 0; t < 120 && !sawFission; ++t) {
            spP.addPressure(48, 48, 45.0f);
            spP.step();
            for (const auto& ph : spP.photons()) {
                if (ph.isNeutron) { sawFission = true; break; }
            }
        }
        CHECK(sawFission);
    }

    // 47. 0.34.1: Lead neutron/gamma shielding (no transmutation), Carbon neutron reflection & moderation,
    //     Limestone thermal calcination (>=825 C) & SulfuricAcid fizz, and Quartz piezoelectric Fire sparking!
    {
        // A. Lead 100% absorbs neutrons without transmuting, and cleanly absorbs gamma rays!
        {
            Simulation sL(96, 96);
            sL.clearSpace(); sL.setSeed(9410); sL.setRadiationEnabled(true); sL.setHeatConductivityScale(0.0);
            for (int y = 40; y <= 56; ++y) sL.spawnFused(Material::Lead, 48, y);
            for (int i = 0; i < 12; ++i) {
                sL.spawnNeutron(40, 44 + (i % 9), 3.0, 0.0, 1, 15);
                sL.spawnPhoton(40, 44 + (i % 9), 5.0, 0.0, 0.05, 4.0);
            }
            for (int t = 0; t < 15; ++t) sL.step();
            int leadCount = 0;
            for (auto h : sL.particles().activeHandles()) {
                if (const auto* q = sL.particles().get(h)) {
                    CHECK(q->material == Material::Lead || q->material == Material::MoltenLead || q->material == Material::GaseousLead);
                    ++leadCount;
                }
            }
            CHECK(leadCount == 17);
            for (const auto& ph : sL.photons()) {
                CHECK(!ph.isNeutron && ph.wavelength > 10.0f); // All neutrons & X-ray/gamma rays absorbed!
            }
        }

        // B. Carbon reflects neutrons back (vx flips negative) and slows them without transmuting!
        {
            Simulation sC(96, 96);
            sC.clearSpace(); sC.setSeed(9411); sC.setRadiationEnabled(true); sC.setHeatConductivityScale(0.0);
            for (int y = 36; y <= 60; ++y)
                for (int x = 50; x <= 53; ++x)
                    sC.spawnFused(Material::Carbon, x, y);
            for (int i = 0; i < 20; ++i) sC.spawnNeutron(44, 42 + (i % 12), 4.0, 0.0, 1, 12);
            int reflected = 0;
            for (int t = 0; t < 6; ++t) {
                sC.step();
                for (const auto& ph : sC.photons()) {
                    if (ph.isNeutron && ph.vx < -0.5f) ++reflected;
                }
            }
            CHECK(reflected >= 8);
            for (auto h : sC.particles().activeHandles()) {
                if (const auto* q = sC.particles().get(h)) CHECK(q->material == Material::Carbon);
            }
        }

        // C. Limestone thermal calcination (>=825 C -> CO2/Sand) & SulfuricAcid fizz (-> CO2/Water)
        {
            Simulation sCalc(96, 96);
            sCalc.clearSpace(); sCalc.setSeed(9412); sCalc.setRadiationEnabled(false); sCalc.setHeatConductivityScale(0.0);
            for (int dx = -4; dx <= 4; ++dx) {
                if (sCalc.spawn(Material::Limestone, 48 + dx, 48)) sCalc.setTemperature(48 + dx, 48, 900.0f);
            }
            for (int t = 0; t < 160; ++t) sCalc.step();
            int co2Cnt = 0, sandCnt = 0, limeLeft = 0;
            for (auto h : sCalc.particles().activeHandles()) {
                if (const auto* q = sCalc.particles().get(h)) {
                    if (q->material == Material::CO2) ++co2Cnt;
                    else if (q->material == Material::Sand) ++sandCnt;
                    else if (q->material == Material::Limestone) ++limeLeft;
                }
            }
            CHECK(limeLeft < 9 && (co2Cnt + sandCnt) >= 3 && co2Cnt >= 1);

            Simulation sAcid(96, 96);
            sAcid.clearSpace(); sAcid.setSeed(9413); sAcid.setRadiationEnabled(false); sAcid.setHeatConductivityScale(0.0);
            for (int dx = -3; dx <= 3; ++dx) {
                sAcid.spawn(Material::Limestone, 48 + dx, 50);
                sAcid.spawn(Material::SulfuricAcid, 48 + dx, 49);
            }
            for (int t = 0; t < 100; ++t) sAcid.step();
            int fizzProducts = 0;
            for (auto h : sAcid.particles().activeHandles()) {
                if (const auto* q = sAcid.particles().get(h); q && (q->material == Material::CO2 || q->material == Material::Water))
                    ++fizzProducts;
            }
            CHECK(fizzProducts >= 2);
        }

        // D. Quartz piezoelectric mini-Lightning spark under high pressure!
        {
            Simulation sQ(96, 96);
            sQ.clearSpace(); sQ.setSeed(9414); sQ.setRadiationEnabled(false); sQ.setHeatConductivityScale(0.0);
            for (int dx = -2; dx <= 2; ++dx) sQ.spawnFused(Material::Quartz, 48 + dx, 48);
            bool sawArc = false;
            for (int t = 0; t < 60 && !sawArc; ++t) {
                sQ.addPressure(48, 48, 60.0f);
                sQ.step();
                if (!sQ.lightningBolts().empty()) sawArc = true;
            }
            CHECK(sawArc);
        }
    }

    // 48. 0.34.2: Neutronium (ID 95, density > Osmium, high strat resistance), stable when fused,
    //     unfused powder decays into 8-12 high-charge neutrons with zero heat/pressure,
    //     Platinum catalytic destabilization, neutron-overload chain trigger (absorbs without transmuting),
    //     and tunable fixed-offset / wide-range (-10..+10) Neutron & Neutronium configs!
    {
        CHECK(materialId(Material::Neutronium) == 95);
        CHECK(properties(Material::Neutronium).density > properties(Material::Osmium).density);
        CHECK(properties(Material::Neutronium).stratificationResistance >= 90.0f);

        // A. Fused Neutronium stays completely stable over 100 ticks with 0 neutrons emitted!
        {
            Simulation sF(96, 96);
            sF.clearSpace(); sF.setSeed(9501); sF.setRadiationEnabled(true); sF.setHeatConductivityScale(0.0);
            for (int dy = -1; dy <= 1; ++dy)
                for (int dx = -1; dx <= 1; ++dx)
                    CHECK(sF.spawnFused(Material::Neutronium, 48 + dx, 48 + dy));
            for (int t = 0; t < 100; ++t) sF.step();
            int nRem = 0;
            for (auto h : sF.particles().activeHandles()) {
                if (const auto* q = sF.particles().get(h); q && q->material == Material::Neutronium) ++nRem;
            }
            CHECK(nRem == 9);
            CHECK(sF.photons().empty());
        }

        // B. Unfused Neutronium decays into 15-25 neutrons with configured charges & fixed/random offsets,
        //    releasing ZERO heat and ZERO pressure!
        {
            Simulation sD(96, 96);
            sD.clearSpace(); sD.setSeed(9502); sD.setRadiationEnabled(true); sD.setHeatConductivityScale(0.0);
            sD.setNeutroniumConfig(0, true, -35); // 0 = random 20-50 charges, fixed offset -35
            CHECK(sD.spawn(Material::Neutronium, 48, 48));
            CHECK(sD.spawnFused(Material::Adamantite, 48, 46));
            const float tempBefore = sD.particles().get(sD.planetoid().grid.at(48, 46))->temperature;
            for (int t = 0; t < 10; ++t) sD.step();
            CHECK(sD.planetoid().grid.at(48, 48) == 0);
            int nCnt = 0;
            for (const auto& ph : sD.photons()) {
                if (ph.isNeutron) {
                    ++nCnt;
                    CHECK(ph.neutronDelta == -35);
                    CHECK(ph.neutronCharges >= 20 && ph.neutronCharges <= 50);
                }
            }
            CHECK(nCnt >= 15 && nCnt <= 25);
            const float tempAfter = sD.particles().get(sD.planetoid().grid.at(48, 46))->temperature;
            CHECK(std::abs(tempAfter - tempBefore) < 0.01f);
            CHECK(std::abs(sD.pressure().sample(48, 48).p) < 0.01f);
        }

        // C. Nearby Platinum gently catalyzes fused Neutronium into powder -> neutron burst!
        {
            Simulation sPt(96, 96);
            sPt.clearSpace(); sPt.setSeed(9503); sPt.setRadiationEnabled(true); sPt.setHeatConductivityScale(0.0);
            sPt.setNeutroniumConfig(20, false, 10);
            for (int dy = 0; dy <= 1; ++dy)
                for (int dx = 0; dx <= 1; ++dx)
                    CHECK(sPt.spawnFused(Material::Neutronium, 48 + dx, 48 + dy));
            CHECK(sPt.spawnFused(Material::Platinum, 50, 48));
            bool sawNeutrons = false;
            for (int t = 0; t < 25; ++t) {
                sPt.step();
                for (const auto& ph : sPt.photons()) if (ph.isNeutron) { sawNeutrons = true; break; }
            }
            CHECK(sawNeutrons);
            CHECK(sPt.planetoid().grid.at(49, 48) == 0);
        }

        // D. Neutron absorption without transmutation, and overload (>=5 neutrons) triggers decay!
        {
            Simulation sOver(96, 96);
            sOver.clearSpace(); sOver.setSeed(9504); sOver.setRadiationEnabled(true); sOver.setHeatConductivityScale(0.0);
            for (int dy = 0; dy <= 1; ++dy)
                for (int dx = 0; dx <= 1; ++dx)
                    CHECK(sOver.spawnFused(Material::Neutronium, 48 + dx, 48 + dy));
            sOver.spawnNeutron(45, 48, 3.0, 0.0, 3, 15);
            sOver.spawnNeutron(45, 48, 3.0, 0.0, -3, 15);
            for (int t = 0; t < 5; ++t) sOver.step();
            const auto* q2 = sOver.particles().get(sOver.planetoid().grid.at(48, 48));
            CHECK(q2 && q2->material == Material::Neutronium && q2->solidGroup != 0);
            for (int i = 0; i < 4; ++i) sOver.spawnNeutron(45, 48, 3.0, 0.0, 2, 15);
            int maxNeutrons = 0;
            for (int t = 0; t < 15; ++t) {
                sOver.step();
                int nc = 0;
                for (const auto& ph : sOver.photons()) if (ph.isNeutron) ++nc;
                maxNeutrons = std::max(maxNeutrons, nc);
            }
            CHECK(maxNeutrons >= 15);
        }
    }

    // 49. 0.35.0: Lightning (ID 96) stepped-leader bolt propagation (source -> tips over multiple ticks),
    //     matter impact heat + pressure, atmosphere-checked Wood ignition, and clean decay into nothing!
    {
        CHECK(materialId(Material::Lightning) == 96);
        CHECK(!isFuseable(Material::Lightning));

        // A. Stepped-leader growth from source -> tips over multiple ticks, then decays cleanly to 0 pixels!
        {
            Simulation sB(128, 128);
            sB.clearSpace(); sB.setSeed(9601); sB.setRadiationEnabled(false); sB.setHeatConductivityScale(0.0);
            CHECK(sB.spawnLightningBolt(64, 24, 12, 64.0f, 100.0f));
            sB.step();
            int count1 = 0, maxY1 = 0;
            for (auto h : sB.particles().activeHandles()) {
                if (const auto* q = sB.particles().get(h); q && q->material == Material::Lightning) {
                    ++count1; maxY1 = std::max(maxY1, q->y());
                }
            }
            sB.step(); sB.step(); sB.step();
            int count4 = 0, maxY4 = 0;
            for (auto h : sB.particles().activeHandles()) {
                if (const auto* q = sB.particles().get(h); q && q->material == Material::Lightning) {
                    ++count4; maxY4 = std::max(maxY4, q->y());
                }
            }
            CHECK(count1 >= 4);
            CHECK(maxY4 > maxY1 + 10); // Progressed from source toward tips over ticks!
            CHECK(count4 > count1);
            for (int t = 0; t < 25; ++t) sB.step();
            int remaining = 0;
            for (auto h : sB.particles().activeHandles()) {
                if (const auto* q = sB.particles().get(h); q && q->material == Material::Lightning) ++remaining;
            }
            CHECK(remaining == 0); // Decayed cleanly into nothing!
            CHECK(sB.lightningBolts().empty());
        }

        // B. Matter strike delivers heat + pressure and ignites Wood in Oxygen!
        {
            Simulation sHit(128, 128);
            sHit.clearSpace(); sHit.setSeed(9602); sHit.setRadiationEnabled(false); sHit.setHeatConductivityScale(0.0);
            for (int x = 50; x <= 78; ++x) sHit.spawnFused(Material::Wood, x, 72);
            for (int y = 60; y <= 71; ++y)
                for (int x = 54; x <= 74; ++x)
                    sHit.spawn(Material::Oxygen, x, y);
            CHECK(sHit.spawnLightningBolt(64, 36, 12, 64.0f, 74.0f));
            bool sawHeat = false, sawPressure = false, sawFire = false;
            for (int t = 0; t < 35; ++t) {
                sHit.step();
                if (std::abs(sHit.pressure().sample(64, 72).p) >= 5.0f) sawPressure = true;
                for (auto h : sHit.particles().activeHandles()) {
                    const auto* q = sHit.particles().get(h);
                    if (!q) continue;
                    if (q->material == Material::Wood && q->temperature > 300.0f) sawHeat = true;
                    if (q->material == Material::Fire) sawFire = true;
                }
            }
            CHECK(sawHeat);
            CHECK(sawPressure);
            CHECK(sawFire);
        }
    }

    // 50. 0.35.1: Fog (ID 97, Gas) phase transitions (0 C -> Ice, 100 C -> Steam), cloudlike clumping,
    //     cascading rain condensation (Fog -> Water), and thick-cloud mini-lightning!
    {
        CHECK(materialId(Material::Fog) == 97);
        CHECK(isGas(Material::Fog));

        // A. Phase transitions: Fog freezes into Ice below 0 C and boils into Steam above 100 C!
        {
            Simulation sP(64, 64);
            sP.clearSpace(); sP.setSeed(9701); sP.setRadiationEnabled(false); sP.setHeatConductivityScale(0.0);
            CHECK(sP.spawn(Material::Fog, 24, 32)); sP.setTemperature(24, 32, -5.0f);
            CHECK(sP.spawn(Material::Fog, 40, 32)); sP.setTemperature(40, 32, 110.0f);
            sP.step();
            int iceCnt = 0, steamCnt = 0;
            for (auto h : sP.particles().activeHandles()) {
                if (const auto* q = sP.particles().get(h)) {
                    if (q->material == Material::Ice) ++iceCnt;
                    else if (q->material == Material::Steam) ++steamCnt;
                }
            }
            CHECK(iceCnt == 1);
            CHECK(steamCnt == 1);
        }

        // B. Cloud clumping, cascading rain (Fog -> Water), and thick-cloud lightning!
        {
            Simulation sC(160, 160);
            sC.clearSpace(); sC.setSeed(9702); sC.setRadiationEnabled(false); sC.setHeatConductivityScale(0.0);
            const int cx = 80, cy = 80;
            for (int dy = -24; dy <= 24; ++dy)
                for (int dx = -24; dx <= 24; ++dx)
                    if (dx * dx + dy * dy <= 24 * 24) sC.spawn(Material::Basalt, cx + dx, cy + dy);
            // Sprinkle diffuse Fog in sky around planetoid
            for (int dy = -42; dy <= 42; ++dy)
                for (int dx = -42; dx <= 42; ++dx) {
                    const int d2 = dx * dx + dy * dy;
                    if (d2 >= 30 * 30 && d2 <= 42 * 42 && ((dx * 5 + dy * 7) % 11 == 0))
                        if (!sC.planetoid().grid.at(cx + dx, cy + dy)) sC.spawn(Material::Fog, cx + dx, cy + dy);
                }
            bool sawCloudBolt = false;
            int waterMade = 0;
            for (int t = 0; t < 600; ++t) {
                sC.step();
                if (!sC.lightningBolts().empty()) sawCloudBolt = true;
            }
            int fogLeft = 0, adjSum = 0;
            for (auto h : sC.particles().activeHandles()) {
                const auto* q = sC.particles().get(h);
                if (!q) continue;
                if (q->material == Material::Water) ++waterMade;
                else if (q->material == Material::Fog) {
                    ++fogLeft;
                    for (int dy = -1; dy <= 1; ++dy)
                        for (int dx = -1; dx <= 1; ++dx)
                            if ((dx || dy) && sC.planetoid().grid.inBounds(q->x() + dx, q->y() + dy))
                                if (const auto* nq = sC.particles().get(sC.planetoid().grid.at(q->x() + dx, q->y() + dy));
                                    nq && nq->material == Material::Fog) ++adjSum;
                }
            }
            const float avgAdj = fogLeft > 0 ? float(adjSum) / float(fogLeft) : 0.0f;
            CHECK(avgAdj >= 1.8f);   // Clumped into clouds (not diffuse haze)!
            CHECK(waterMade >= 8);   // Rain shower condensed into Water!
            CHECK(sawCloudBolt);     // Thick cloud emitted small lightning!
        }
    }

    // 51. 0.35.3 Volcanic & Pyrocumulus Smoke/Soot Plume Lightning:
    //     small wisps of Smoke or cold static Soot piles do NOT trigger lightning, while large,
    //     dense, hot Smoke/Soot plumes (volcanoes, big fires, atmosphere-burning) DO discharge!
    {
        // A. Small wisp of 14 Smoke pixels -> zero lightning
        {
            Simulation sSmall(96, 96);
            sSmall.clearSpace(); sSmall.setSeed(3530); sSmall.setRadiationEnabled(false); sSmall.setHeatConductivityScale(0.0);
            for (int dy = -2; dy <= 1; ++dy)
                for (int dx = -2; dx <= 1; ++dx)
                    if (dx * dx + dy * dy <= 4) {
                        sSmall.spawn(Material::Smoke, 48 + dx, 48 + dy);
                        sSmall.setTemperature(48 + dx, 48 + dy, 220.0f);
                    }
            bool sawBolt = false;
            for (int t = 0; t < 300; ++t) {
                sSmall.step();
                if (!sSmall.lightningBolts().empty()) sawBolt = true;
            }
            CHECK(!sawBolt);
        }

        // B. Hot static Soot pile at rest (e.g. Calorite planet surface at 500 C) -> zero lightning!
        {
            Simulation sHotStatic(96, 96);
            sHotStatic.clearSpace(); sHotStatic.setSeed(3531); sHotStatic.setRadiationEnabled(false); sHotStatic.setHeatConductivityScale(0.0);
            for (int dy = -6; dy <= 6; ++dy)
                for (int dx = -6; dx <= 6; ++dx)
                    if (dx * dx + dy * dy <= 36) {
                        sHotStatic.spawn(Material::Soot, 48 + dx, 48 + dy);
                        sHotStatic.setTemperature(48 + dx, 48 + dy, 500.0f);
                    }
            bool sawBolt = false;
            for (int t = 0; t < 200; ++t) {
                sHotStatic.step();
                if (!sHotStatic.lightningBolts().empty()) sawBolt = true;
            }
            CHECK(!sawBolt);
        }

        // D. Lightning bolt aimed into a solid planetoid clips cleanly at the surface (no active segments deep inside!)
        {
            Simulation sClip(160, 160);
            sClip.clearSpace(); sClip.setSeed(3533); sClip.setRadiationEnabled(false); sClip.setHeatConductivityScale(0.0);
            for (int dy = -24; dy <= 24; ++dy)
                for (int dx = -24; dx <= 24; ++dx)
                    if (dx * dx + dy * dy <= 24 * 24) sClip.spawn(Material::Basalt, 80 + dx, 100 + dy);
            sClip.step();
            CHECK(sClip.spawnLightningBolt(80, 56, 12, 80.0f, 120.0f, 1.0f));
            for (int t = 0; t < 6; ++t) sClip.step();
            CHECK(!sClip.lightningBolts().empty());
            for (const auto& seg : sClip.lightningBolts()[0].segments) {
                if (!seg.active) continue;
                // Planetoid top surface is at y = 76; no active segment should extend deep inside (y > 80)!
                CHECK(seg.y1 <= 80.0f);
            }
        }

        // C. Large dense hot Smoke + Soot volcanic/wildfire plume above a planetoid -> triggers lightning!
        {
            Simulation sPlume(160, 160);
            sPlume.clearSpace(); sPlume.setSeed(3532); sPlume.setRadiationEnabled(false); sPlume.setHeatConductivityScale(0.0);
            for (int dy = -20; dy <= 20; ++dy)
                for (int dx = -20; dx <= 20; ++dx)
                    if (dx * dx + dy * dy <= 400) sPlume.spawn(Material::Basalt, 80 + dx, 100 + dy);
            for (int dy = -9; dy <= 9; ++dy)
                for (int dx = -9; dx <= 9; ++dx)
                    if (dx * dx + dy * dy <= 81) {
                        const Material m = (((dx + dy) & 3) == 0) ? Material::Soot : Material::Smoke;
                        sPlume.spawn(m, 80 + dx, 68 + dy);
                        sPlume.setTemperature(80 + dx, 68 + dy, 240.0f);
                    }
            bool sawPlumeBolt = false;
            for (int t = 0; t < 350; ++t) {
                sPlume.step();
                if (!sPlume.lightningBolts().empty()) { sawPlumeBolt = true; break; }
            }
            CHECK(sawPlumeBolt);
        }
    }

    // 52. 0.36.0 Spark & Electronics System:
    //     directional finite-strength current, resistance-scaled Joule heating, circular/octagonal
    //     wavefront in bulk metal, Conduit insulation & low resistance, TeslaCoil lightning,
    //     Battery periodic pulsing, and thermal breakdown!
    {
        CHECK(SparkElementId == 98);
        CHECK(materialId(Material::Conduit) == 99);
        CHECK(materialId(Material::TeslaCoil) == 100);
        CHECK(materialId(Material::Battery) == 101);
        CHECK(sparkResistance(Material::Conduit) > 0.0f && sparkResistance(Material::Conduit) < sparkResistance(Material::Iron));
        CHECK(!canSparkConduct(Material::Conduit, Material::Iron));
        CHECK(canSparkConduct(Material::Conduit, Material::Conduit));
        CHECK(canSparkConduct(Material::Conduit, Material::TeslaCoil));
        CHECK(canSparkConduct(Material::Conduit, Material::Battery));
        CHECK(canSparkConduct(Material::Iron, Material::TeslaCoil));

        // A. Non-conductive rejection + directional 1D Iron wire decay + mild Joule heating
        {
            Simulation s(96, 96);
            s.clearSpace(); s.setSeed(3601); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            s.spawnFused(Material::Sand, 20, 48);
            CHECK(!s.injectSpark(20, 48, 100.0f)); // Sand is non-conductive!
            CHECK(!s.injectSpark(10, 10, 100.0f)); // Empty space!
            // 16-px fused Iron bar from x=30..45
            for (int x = 30; x <= 45; ++x) s.spawnFused(Material::Iron, x, 48);
            CHECK(s.injectSpark(30, 48, 20.0f));
            // Step 1: x=30 fires -> x=31 gets 18.0, x=30 cools down (strength 0) and heats mildly (+2.4 C)
            s.step();
            const auto* p30 = s.particles().get(s.planetoid().grid.at(30, 48));
            const auto* p31 = s.particles().get(s.planetoid().grid.at(31, 48));
            CHECK(p30 && p30->sparkStrength == 0.0f && p30->sparkCooldown > 0);
            CHECK(p30->temperature > 21.5f && p30->temperature < 26.0f);
            CHECK(p31 && std::abs(p31->sparkStrength - 18.0f) < 0.05f);
            // Step 2: moves strictly right to x=32, never bounces back to x=30!
            s.step();
            const auto* p32 = s.particles().get(s.planetoid().grid.at(32, 48));
            CHECK(p30->sparkStrength == 0.0f);
            CHECK(p32 && std::abs(p32->sparkStrength - 16.0f) < 0.05f);
            // Step 22 more ticks: strength drains to 0 before x=42 and disappears cleanly!
            for (int t = 0; t < 22; ++t) s.step();
            CHECK(s.activeSparkHandles().empty());
            const auto* p43 = s.particles().get(s.planetoid().grid.at(43, 48));
            CHECK(p43 && std::abs(p43->temperature - 20.0f) < 0.1f); // Never reached x=43!
        }

        // B. 2D expanding hollow ring in a bulk Iron slab
        {
            Simulation s(96, 96);
            s.clearSpace(); s.setSeed(3602); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            for (int dy = -6; dy <= 6; ++dy)
                for (int dx = -6; dx <= 6; ++dx)
                    s.spawnFused(Material::Iron, 48 + dx, 48 + dy);
            CHECK(s.injectSpark(48, 48, 30.0f));
            for (int t = 0; t < 3; ++t) s.step();
            const auto* center = s.particles().get(s.planetoid().grid.at(48, 48));
            const auto* north  = s.particles().get(s.planetoid().grid.at(48, 45));
            const auto* south  = s.particles().get(s.planetoid().grid.at(48, 51));
            const auto* east   = s.particles().get(s.planetoid().grid.at(51, 48));
            const auto* west   = s.particles().get(s.planetoid().grid.at(45, 48));
            CHECK(center && center->sparkStrength == 0.0f); // Hollow expanding wavefront!
            CHECK(north && north->sparkStrength > 0.0f);
            CHECK(south && south->sparkStrength > 0.0f);
            CHECK(east  && east->sparkStrength  > 0.0f);
            CHECK(west  && west->sparkStrength  > 0.0f);
        }

        // C. Conduit insulation from Iron + lower resistance + TeslaCoil lightning + Battery pulsing
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3603); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            // Battery at x=28..29 -> Conduit wire x=30..55 -> TeslaCoil at x=56..58
            // Parallel Iron bar right below the Conduit at y=65 (x=32..53, touching ONLY Conduit,
            // not Battery or TeslaCoil — must NOT receive any Spark!)
            s.spawnFused(Material::Battery, 28, 64);
            s.spawnFused(Material::Battery, 29, 64);
            for (int x = 30; x <= 55; ++x) {
                s.spawnFused(Material::Conduit, x, 64);
                if (x >= 32 && x <= 53) s.spawnFused(Material::Iron, x, 65);
            }
            for (int dy = -1; dy <= 1; ++dy)
                for (int x = 56; x <= 58; ++x)
                    s.spawnFused(Material::TeslaCoil, x, 64 + dy);

            bool sawTeslaBolt = false;
            bool ironEverSparked = false;
            for (int t = 0; t < 120; ++t) {
                s.step();
                if (!s.lightningBolts().empty()) {
                    for (const auto& b : s.lightningBolts())
                        if (b.leaderSteps >= 3) sawTeslaBolt = true;
                }
                for (int x = 32; x <= 53; ++x) {
                    if (const auto* ip = s.particles().get(s.planetoid().grid.at(x, 65)); ip && ip->sparkStrength > 0.0f)
                        ironEverSparked = true;
                }
            }
            CHECK(!ironEverSparked); // Conduit stayed completely insulated from adjacent Iron!
            CHECK(sawTeslaBolt);     // Battery pulsed -> Conduit carried Spark -> TeslaCoil fired lightning!
            // Also verify Joule heating was milder in Conduit than in Iron would be
            const auto* cp = s.particles().get(s.planetoid().grid.at(40, 64));
            CHECK(cp && cp->temperature > 20.3f && cp->temperature < 23.0f);
        }

        // D. Thermal breakdown: Battery -> SulfuricAcid, Conduit/TeslaCoil -> MoltenIron
        {
            Simulation s(64, 64);
            s.clearSpace(); s.setSeed(3604); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            s.spawn(Material::Battery, 20, 32);   s.setTemperature(20, 32, 420.0f);
            s.spawn(Material::Conduit, 32, 32);   s.setTemperature(32, 32, 1500.0f);
            s.spawn(Material::TeslaCoil, 44, 32); s.setTemperature(44, 32, 1850.0f);
            s.step();
            const auto* b = s.particles().get(s.planetoid().grid.at(20, 32));
            const auto* w = s.particles().get(s.planetoid().grid.at(32, 32));
            const auto* t = s.particles().get(s.planetoid().grid.at(44, 32));
            CHECK(b && b->material == Material::SulfuricAcid);
            CHECK(w && w->material == Material::MoltenIron);
            CHECK(t && t->material == Material::MoltenIron);
        }

        // E. Wide 3-px Conduit wire (10 px long) + 3x3 TeslaCoil at the end:
        //    one Spark pulse reaches the TeslaCoil, fires lightning, and terminates cleanly with NO echo loop!
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3605); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            for (int y = 63; y <= 65; ++y)
                for (int x = 40; x <= 49; ++x)
                    s.spawnFused(Material::Conduit, x, y);
            for (int y = 63; y <= 65; ++y)
                for (int x = 50; x <= 52; ++x)
                    s.spawnFused(Material::TeslaCoil, x, y);
            CHECK(s.injectSpark(40, 64, 100.0f));
            bool sawBolt = false;
            bool echoAtStart = false;
            for (int t = 0; t < 45; ++t) {
                s.step();
                if (!s.lightningBolts().empty()) sawBolt = true;
                if (t >= 8) {
                    if (const auto* p0 = s.particles().get(s.planetoid().grid.at(40, 64)); p0 && p0->sparkStrength > 0.0f)
                        echoAtStart = true;
                }
            }
            CHECK(sawBolt);
            CHECK(!echoAtStart);
            // All spark strength should have died out cleanly well before tick 45!
            int activeStrength = 0;
            for (auto h : s.activeSparkHandles()) {
                if (const auto* p = s.particles().get(h); p && p->sparkStrength > 0.0f) ++activeStrength;
            }
            CHECK(activeStrength == 0);
        }
    }

    // 53. 0.36.1 Triggered Explosives & Spark/Conduit Detonation:
    //     Nova, Quake, Frost, and Flashbang do NOT detonate on plain contact; Frost ignores Fire
    //     and detonates below -50 C; Spark (including via Conduit wire!) detonates all triggerable explosives!
    {
        // A. Nova, Quake, Frost, Flashbang sit inert next to Sand (and Frost ignores Fire!)
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3610); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            s.spawn(Material::Sand, 29, 64); s.spawn(Material::Nova, 30, 64);
            s.spawn(Material::Sand, 49, 64); s.spawn(Material::Quake, 50, 64);
            s.spawn(Material::Sand, 69, 64); s.spawn(Material::Frost, 70, 64);
            s.spawn(Material::Fire, 71, 64); // Fire must NOT trigger Frost!
            s.spawn(Material::Sand, 89, 64); s.spawn(Material::Flashbang, 90, 64);
            for (int t = 0; t < 20; ++t) s.step();
            const auto* nv = s.particles().get(s.planetoid().grid.at(30, 64));
            const auto* qk = s.particles().get(s.planetoid().grid.at(50, 64));
            const auto* fr = s.particles().get(s.planetoid().grid.at(70, 64));
            const auto* fb = s.particles().get(s.planetoid().grid.at(90, 64));
            CHECK(nv && nv->material == Material::Nova && nv->aux0 == 0);
            CHECK(qk && qk->material == Material::Quake && qk->aux0 == 0);
            CHECK(fr && fr->material == Material::Frost && fr->aux0 == 0);
            CHECK(fb && fb->material == Material::Flashbang);

            // Chilling Frost below -50 C DOES arm it!
            s.setTemperature(70, 64, -65.0f);
            s.step();
            fr = s.particles().get(s.planetoid().grid.at(70, 64));
            CHECK(!fr || fr->aux0 == 1);
        }

        // B. Spark traveling down an insulated Conduit wire sets off Nova, Quake, Frost, Flashbang, Fireworks, ChaffBomb, Cluster!
        auto testConduitDetonates = [](Material expMat, int seed) -> bool {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(seed); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            for (int x = 40; x <= 48; ++x) s.spawnFused(Material::Conduit, x, 64);
            s.spawn(expMat, 49, 64);
            if (!s.injectSpark(40, 64, 100.0f)) return false;
            for (int t = 0; t < 30; ++t) s.step();
            const auto* p = s.particles().get(s.planetoid().grid.at(49, 64));
            if (!p) return true; // detonated & erased!
            if (p->material != expMat) return true; // transformed (e.g. Chaff / Smoke / Fire / MoltenIron)!
            if (p->pendingReaction >= 0) return true; // armed reaction (Thermite / Fuse / Nitroglycerin)!
            if ((expMat == Material::Nova || expMat == Material::Quake || expMat == Material::Frost) && p->aux0 != 0) return true;
            if ((expMat == Material::Fireworks || expMat == Material::Cluster) && p->aux1 != 0) return true;
            return false;
        };
        CHECK(testConduitDetonates(Material::Nova,          3611));
        CHECK(testConduitDetonates(Material::Quake,         3612));
        CHECK(testConduitDetonates(Material::Frost,         3613));
        CHECK(testConduitDetonates(Material::Flashbang,     3614));
        CHECK(testConduitDetonates(Material::Fireworks,     3615));
        CHECK(testConduitDetonates(Material::ChaffBomb,     3616));
        CHECK(testConduitDetonates(Material::Cluster,       3617));
        CHECK(testConduitDetonates(Material::Thermite,      3618));
        CHECK(testConduitDetonates(Material::Fuse,          3619));
        CHECK(testConduitDetonates(Material::Nitroglycerin, 3620));
    }

    // 54. 0.36.2 Electrical Doodads & Interplanetary Solar Relay:
    //     Electrode plasma arc, PressurePlate debris trigger, Beacon pulse, Emitter (Photon/Neutron +
    //     SolarCell tracking relay), TempSensor thermostat, Peltier heat/cool, Thruster jet, Repeater boost!
    {
        // A. Electrode: sparking one arcs Plasma across a 16-px gap to another Electrode and relays Spark!
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3621); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            s.spawnFused(Material::Electrode, 48, 64);
            s.spawnFused(Material::Electrode, 64, 64);
            s.spawnFused(Material::Conduit, 65, 64);
            CHECK(s.injectSpark(48, 64, 100.0f));
            bool sawPlasma = false, sawRelayed = false;
            for (int t = 0; t < 10; ++t) {
                s.step();
                for (auto h : s.particles().activeHandles()) {
                    if (const auto* q = s.particles().get(h); q && q->material == Material::Plasma) sawPlasma = true;
                }
                if (const auto* cp = s.particles().get(s.planetoid().grid.at(65, 64)); cp && cp->sparkStrength > 0.0f)
                    sawRelayed = true;
            }
            CHECK(sawPlasma);
            CHECK(sawRelayed);
        }

        // B. PressurePlate: debris landing on it emits Spark into attached Conduit!
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3622); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            s.spawnFused(Material::PressurePlate, 64, 64);
            s.spawnFused(Material::Conduit, 65, 64);
            s.spawn(Material::Sand, 64, 63); // fresh falling/unblocked debris right on top
            bool sawPlateSpark = false;
            for (int t = 0; t < 12; ++t) {
                s.step();
                if (const auto* cp = s.particles().get(s.planetoid().grid.at(65, 64)); cp && cp->sparkStrength > 0.0f)
                    sawPlateSpark = true;
            }
            CHECK(sawPlateSpark);
        }

        // C. Emitter -> SolarCell tracking relay (Photon) + Neutron Emitter mode
        {
            Simulation s(160, 160);
            s.clearSpace(); s.setSeed(3623); s.setRadiationEnabled(true); s.setHeatConductivityScale(0.0);
            s.spawnFused(Material::Emitter, 39, 80);
            s.spawnFused(Material::Emitter, 40, 80);
            s.spawnFused(Material::SolarCell, 88, 60); // diagonal 52 px away!
            s.spawnFused(Material::Conduit, 89, 60);
            CHECK(s.linkEmitterToSolar(40, 80, 88, 60));
            CHECK(s.injectSpark(40, 80, 100.0f));
            bool solarRelayed = false;
            for (int t = 0; t < 40; ++t) {
                s.step();
                if (const auto* cp = s.particles().get(s.planetoid().grid.at(89, 60)); cp && cp->sparkStrength > 0.0f)
                    solarRelayed = true;
            }
            CHECK(solarRelayed);

            // Neutron Emitter mode emits neutrons!
            Simulation::EmitterConfig ncfg = s.emitterConfigAt(40, 80);
            ncfg.neutronMode = true;
            ncfg.trackSolar = false;
            ncfg.angleDeg = 0.0f;
            CHECK(s.setEmitterConfigAt(40, 80, ncfg));
            for (int t = 0; t < 25; ++t) s.step(); // wait for emitter cooldown
            CHECK(s.injectSpark(40, 80, 100.0f));
            bool sawNeutron = false;
            for (int t = 0; t < 5; ++t) {
                s.step();
                for (const auto& ph : s.photons()) if (ph.isNeutron) sawNeutron = true;
            }
            CHECK(sawNeutron);
        }

        // D. TempSensor, Peltier (Heat & Cool), Beacon, Thruster, and Repeater boost
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3624); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            // TempSensor (> 100 C) -> Conduit
            s.spawnFused(Material::TempSensor, 20, 64);
            s.spawnFused(Material::Conduit, 21, 64);
            s.setTemperature(20, 64, 150.0f);

            // Peltier (HEAT) next to Sand + Peltier (COOL) next to Sand
            s.spawnFused(Material::Peltier, 40, 64); s.spawnFused(Material::Sand, 40, 63);
            s.spawnFused(Material::Peltier, 50, 64); s.spawnFused(Material::Sand, 50, 63);
            CHECK(s.setPeltierCoolAt(50, 64, true));

            // Beacon + Thruster
            s.spawnFused(Material::Beacon, 64, 64);
            s.spawnFused(Material::Thruster, 78, 64);
            CHECK(s.setThrusterAngleAt(78, 64, 0));

            // Repeater boosting weak strength-12 Spark back up to > 95!
            s.spawnFused(Material::Repeater, 96, 64);
            s.spawnFused(Material::Conduit, 97, 64);

            CHECK(s.injectSpark(40, 64, 100.0f));
            CHECK(s.injectSpark(50, 64, 100.0f));
            CHECK(s.injectSpark(64, 64, 100.0f));
            CHECK(s.injectSpark(78, 64, 100.0f));
            CHECK(s.injectSpark(96, 64, 12.0f));

            bool tempTriggered = false;
            bool repeaterBoosted = false;
            bool sawBeaconPulse = false;
            float maxThrustVx = 0.0f;
            for (int t = 0; t < 24; ++t) {
                s.step();
                if (const auto* tc = s.particles().get(s.planetoid().grid.at(21, 64)); tc && tc->sparkStrength > 0.0f)
                    tempTriggered = true;
                if (const auto* rc = s.particles().get(s.planetoid().grid.at(97, 64)); rc && rc->sparkStrength > 95.0f)
                    repeaterBoosted = true;
                if (!s.beaconPulses().empty()) sawBeaconPulse = true;
                maxThrustVx = std::max(maxThrustVx, s.pressure().sample(81, 64).vx);
            }
            const auto* hotSand = s.particles().get(s.planetoid().grid.at(40, 63));
            const auto* coldSand = s.particles().get(s.planetoid().grid.at(50, 63));
            CHECK(tempTriggered);
            CHECK(hotSand && hotSand->temperature > 150.0f);
            CHECK(coldSand && coldSand->temperature < -40.0f);
            CHECK(sawBeaconPulse);
            CHECK(maxThrustVx > 2.0f);
            CHECK(repeaterBoosted);
        }

        // E. Acid & Gaseous Acid corrode Electronics into Rust!
        {
            Simulation s(64, 64);
            s.clearSpace(); s.setSeed(3625); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            s.spawnFused(Material::Conduit, 20, 32);
            s.spawnFused(Material::Conduit, 21, 32);
            s.spawn(Material::SulfuricAcid, 20, 31);
            s.spawnFused(Material::TeslaCoil, 40, 32);
            s.spawnFused(Material::TeslaCoil, 41, 32);
            s.spawn(Material::GaseousAcid, 40, 31);
            for (int t = 0; t < 160; ++t) s.step();
            int rustCount = 0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* q = s.particles().get(h); q && q->material == Material::Rust) ++rustCount;
            }
            CHECK(rustCount >= 1);
        }
    }

    // 55. 0.36.3 Sanctuary, Switch (fused Iron ON / fused Rust OFF / Conduit-only), & 5 Spark Interactions:
    //     Sponge liquid squeeze, Platinum catalysis boost, Phosphor energy dump, Brimstone eruption, Chaff puff!
    {
        // A. Sanctuary: starts OFF, powers to 1800 on Spark, keeps Grass alive in -100 C vacuum (rooted in Soil!),
        //    decays into flicker/off, and melts into MoltenPlatinum!
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3630); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            s.spawnFused(Material::Sanctuary, 64, 64);
            s.spawnFused(Material::Sanctuary, 65, 64);
            CHECK(s.sanctuaryFields().empty());
            CHECK(s.injectSpark(64, 64, 100.0f));
            s.step();
            s.step();
            CHECK(s.sanctuaryFields().size() == 1);
            CHECK(s.inActiveSanctuary(64, 54));
            CHECK(!s.inActiveSanctuary(10, 10));

            // Rooted Grass in -100 C hard vacuum inside Sanctuary survives 350 ticks!
            for (int dx = -2; dx <= 2; ++dx) {
                s.spawnFused(Material::Soil, 64 + dx, 55);
                s.setTemperature(64 + dx, 55, -100.0f);
            }
            CHECK(s.spawnOrganism(SpeciesId::Grass, 64, 54, false));
            s.setTemperature(64, 54, -100.0f);
            for (int t = 0; t < 350; ++t) s.step();
            int grassAlive = 0;
            for (const auto& p : s.particles().slots())
                if (p.alive && p.lifeId != 0 && static_cast<SpeciesId>(p.lifeSpecies) == SpeciesId::Grass) ++grassAlive;
            CHECK(grassAlive >= 1);

            // Sanctuary melts into MoltenPlatinum above 1750 C
            s.spawn(Material::Sanctuary, 20, 20);
            s.setTemperature(20, 20, 1800.0f);
            s.step();
            const auto* mp = s.particles().get(s.planetoid().grid.at(20, 20));
            CHECK(mp && mp->material == Material::MoltenPlatinum);
        }

        // B. Switch: starts OFF (blocks Conduit), fused Iron enables ON (green, passes Conduit),
        //    fused Rust disables OFF (red, blocks Conduit again)!
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3631); s.setRadiationEnabled(false); s.setHeatConductivityScale(0.0);
            // Conduit in: x=40..44, Switch: x=45..47, Conduit out: x=48..52 (all y=64)
            for (int x = 40; x <= 44; ++x) s.spawnFused(Material::Conduit, x, 64);
            for (int x = 45; x <= 47; ++x) s.spawnFused(Material::Switch, x, 64);
            for (int x = 48; x <= 52; ++x) s.spawnFused(Material::Conduit, x, 64);
            // Fused Iron ON-control above Switch at (46, 62..63)
            s.spawnFused(Material::Iron, 46, 62);
            s.spawnFused(Material::Iron, 46, 63);
            // Fused Rust OFF-control below Switch at (46, 65..66)
            s.spawnFused(Material::Rust, 46, 65);
            s.spawnFused(Material::Rust, 46, 66);

            // 1. Switch starts OFF -> Conduit pulse is blocked!
            CHECK(s.injectSpark(40, 64, 100.0f));
            bool outLit = false;
            for (int t = 0; t < 18; ++t) {
                s.step();
                if (const auto* op = s.particles().get(s.planetoid().grid.at(50, 64)); op && op->sparkStrength > 0.0f) outLit = true;
            }
            CHECK(!outLit);

            // 2. Spark fused Iron -> enables whole Switch (aux0 == 1) -> Conduit pulse passes through!
            CHECK(s.injectSpark(46, 62, 100.0f));
            for (int t = 0; t < 10; ++t) s.step();
            const auto* sw = s.particles().get(s.planetoid().grid.at(45, 64));
            CHECK(sw && sw->aux0 == 1);
            CHECK(s.injectSpark(40, 64, 100.0f));
            for (int t = 0; t < 20; ++t) {
                s.step();
                if (const auto* op = s.particles().get(s.planetoid().grid.at(50, 64)); op && op->sparkStrength > 0.0f) outLit = true;
            }
            CHECK(outLit);

            // 3. Spark fused Rust -> disables whole Switch (aux0 == 0) -> Conduit pulse blocked again!
            CHECK(s.injectSpark(46, 66, 100.0f));
            for (int t = 0; t < 10; ++t) s.step();
            sw = s.particles().get(s.planetoid().grid.at(45, 64));
            CHECK(sw && sw->aux0 == 0);
            outLit = false;
            CHECK(s.injectSpark(40, 64, 100.0f));
            for (int t = 0; t < 18; ++t) {
                s.step();
                if (const auto* op = s.particles().get(s.planetoid().grid.at(50, 64)); op && op->sparkStrength > 0.0f) outLit = true;
            }
            CHECK(!outLit);
        }

        // C. 5 Spark Interactions: Sponge squeeze, Platinum catalysis boost, Phosphor dump, Brimstone eruption, Chaff puff
        {
            Simulation s(128, 128);
            s.clearSpace(); s.setSeed(3632); s.setRadiationEnabled(true); s.setHeatConductivityScale(0.0);

            // 1. Sponge connected component releases stored Water when sparked
            s.spawnFused(Material::Conduit, 19, 64);
            for (int x = 20; x <= 22; ++x) {
                s.spawnFused(Material::Sponge, x, 64);
                if (auto* sp = s.particles().get(s.planetoid().grid.at(x, 64))) {
                    sp->aux0 = 2;
                    sp->phaseOrigin = Material::Water;
                }
            }
            // 2. Platinum connected component gets catalysis boost (aux1 > 15)
            s.spawnFused(Material::Conduit, 39, 64);
            for (int x = 40; x <= 42; ++x) s.spawnFused(Material::Platinum, x, 64);
            // 3. Brimstone connected component triggers eruption phase (state == 1)
            s.spawnFused(Material::Conduit, 59, 64);
            for (int x = 60; x <= 62; ++x) s.spawnFused(Material::Brimstone, x, 64);
            // 4. Chaff puffs up with pressure burst
            s.spawnFused(Material::Conduit, 79, 64);
            s.spawn(Material::Chaff, 80, 64);

            CHECK(s.injectSpark(19, 64, 100.0f));
            CHECK(s.injectSpark(39, 64, 100.0f));
            CHECK(s.injectSpark(59, 64, 100.0f));
            CHECK(s.injectSpark(79, 64, 100.0f));
            s.step();
            s.step();

            int waterReleased = 0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* q = s.particles().get(h); q && q->material == Material::Water) ++waterReleased;
            }
            const auto* ptEnd = s.particles().get(s.planetoid().grid.at(42, 64));
            const auto* brEnd = s.particles().get(s.planetoid().grid.at(62, 64));
            CHECK(waterReleased >= 3);
            CHECK(ptEnd && ptEnd->aux1 >= 15);
            CHECK(brEnd && (brEnd->aux1 & 3) == 1);
            CHECK(s.pressure().sample(80, 64).p >= 2.0f);
        }

        // Two separate Emitter components on the same fused chunk keep independent configs
        {
            Simulation s(128, 128);
            s.clearSpace();
            s.spawnFused(Material::Emitter, 40, 64);
            s.spawnFused(Material::Emitter, 41, 64);
            s.spawnFused(Material::Conduit, 42, 64);
            s.spawnFused(Material::Conduit, 43, 64);
            s.spawnFused(Material::Emitter, 44, 64);
            s.spawnFused(Material::Emitter, 45, 64);
            const auto* eLeft = s.particles().get(s.planetoid().grid.at(40, 64));
            const auto* eRight = s.particles().get(s.planetoid().grid.at(45, 64));
            CHECK(eLeft && eRight && eLeft->solidGroup != 0 && eLeft->solidGroup == eRight->solidGroup);

            auto cfgA = s.emitterConfigAt(40, 64);
            cfgA.angleDeg = 180.0f;
            CHECK(s.setEmitterConfigAt(40, 64, cfgA));

            auto cfgB = s.emitterConfigAt(44, 64);
            cfgB.angleDeg = 90.0f;
            CHECK(s.setEmitterConfigAt(44, 64, cfgB));

            CHECK(std::abs(s.emitterConfigAt(40, 64).angleDeg - 180.0f) < 1e-3f);
            CHECK(std::abs(s.emitterConfigAt(41, 64).angleDeg - 180.0f) < 1e-3f);
            CHECK(std::abs(s.emitterConfigAt(44, 64).angleDeg - 90.0f) < 1e-3f);
            CHECK(std::abs(s.emitterConfigAt(45, 64).angleDeg - 90.0f) < 1e-3f);
        }
    }

    // 56. 0.37.0 Procedural Ancient Mechanisms: all 14 compact Rube Goldberg archetypes function, overwrite solid rock, and seedMechanisms works
    {
        for (int kind = 0; kind < static_cast<int>(MechanismKind::Count); ++kind) {
            Simulation s(160, 160);
            s.clearSpace();
            const std::uint32_t mseed = 0x1001U + static_cast<std::uint32_t>(kind) * 7919U;
            const auto plan = generateMechanismPlan(80, 80, mseed, kind);
            CHECK(!plan.pixels.empty());
            CHECK(plan.pixels.size() < 400);
            CHECK(stampMechanismPlan(s, plan, true));
            CHECK(s.particleCount() > 15);

            bool sawLightning = false;
            bool sawPhoton = false;
            bool sawPlasma = false;
            bool sawSanctuary = false;
            bool sawSpark = false;
            bool sawSwitchOff = false;
            bool sawSwitchOnAfterOff = false;
            bool sawHotBrimstone = false;
            for (int t = 0; t < 240; ++t) {
                s.step();
                if (!s.lightningBolts().empty()) sawLightning = true;
                if (!s.photons().empty()) sawPhoton = true;
                if (!s.sanctuaryFields().empty()) sawSanctuary = true;
                for (auto h : s.particles().activeHandles()) {
                    const auto* p = s.particles().get(h);
                    if (!p) continue;
                    if (p->material == Material::Plasma) sawPlasma = true;
                    if (p->sparkStrength > 0.0f) sawSpark = true;
                    if (p->material == Material::Switch) {
                        if (p->aux0 == 0) sawSwitchOff = true;
                        else if (sawSwitchOff) sawSwitchOnAfterOff = true;
                    }
                    if (p->material == Material::Brimstone && p->temperature > 200.0f) sawHotBrimstone = true;
                }
            }
            CHECK(sawSpark);
            if (kind == static_cast<int>(MechanismKind::OpticalPlasmaRelay))     { CHECK(sawPhoton); CHECK(sawPlasma); }
            if (kind == static_cast<int>(MechanismKind::BlackbodyDelayBridge))   CHECK(sawHotBrimstone);
            if (kind == static_cast<int>(MechanismKind::OpticalPinballTriangle)) CHECK(sawPhoton);
            if (kind == static_cast<int>(MechanismKind::ArcPressureTrigger))     CHECK(sawPlasma);
            if (kind == static_cast<int>(MechanismKind::PhosphorCapacitor))      CHECK(sawPhoton);
            if (kind == static_cast<int>(MechanismKind::BrimstoneVolcanoClock))  CHECK(sawHotBrimstone);
            if (kind == static_cast<int>(MechanismKind::SwitchAlternator))       { CHECK(sawSwitchOff); CHECK(sawSwitchOnAfterOff); }
            if (kind == static_cast<int>(MechanismKind::PlatinumSanctuaryCrown)) CHECK(sawSanctuary);
            if (kind == static_cast<int>(MechanismKind::TeslaTrident))           CHECK(sawLightning);
            if (kind == static_cast<int>(MechanismKind::PyroSignalPod))          CHECK(sawPhoton);
        }

        // Overwriting solid rock when plunked onto a planetoid
        {
            Simulation s(128, 128);
            s.clearSpace();
            for (int y = 40; y <= 88; ++y)
                for (int x = 40; x <= 88; ++x)
                    s.spawnFused(Material::Granite, x, y);
            CHECK(s.spawnMechanism(64, 64, 4242U, static_cast<int>(MechanismKind::PlatinumSanctuaryCrown)));
            int electronicsCount = 0;
            for (auto h : s.particles().activeHandles()) {
                if (const auto* p = s.particles().get(h); p && isElectronicsMaterial(p->material))
                    ++electronicsCount;
            }
            CHECK(electronicsCount >= 20);
        }

        // Mechanisms scenario: deep space (no natural planetoids) with 16 contraptions
        {
            Simulation s(1200, 900);
            s.seedMechanisms(12345U);
            int naturalBodies = 0;
            for (const auto& g : s.field().grids)
                if (g.natural()) ++naturalBodies;
            CHECK(naturalBodies == 0);
            CHECK(s.particleCount() > 500);
            for (int t = 0; t < 120; ++t) s.step();
            CHECK(!s.sanctuaryFields().empty());
        }

        // Sparked Platinum extended catalysis range (4x -> up to 20 px)
        {
            Simulation s(128, 128);
            s.clearSpace();
            s.spawnFused(Material::Conduit, 40, 64);
            for (int x = 41; x <= 43; ++x) s.spawnFused(Material::Platinum, x, 64);
            // Place Sandstone 16 px away (far beyond old 5 px cap, within new 20 px range)
            for (int dy = -2; dy <= 2; ++dy)
                for (int dx = -2; dx <= 2; ++dx)
                    s.spawnFused(Material::Sandstone, 59 + dx, 64 + dy);
            CHECK(s.injectSpark(40, 64, 100.0f));
            bool catalyzed = false;
            for (int t = 0; t < 35; ++t) {
                s.step();
                if (t == 15) s.injectSpark(40, 64, 100.0f);
                for (auto h : s.particles().activeHandles()) {
                    if (const auto* q = s.particles().get(h); q && q->material == Material::Granite) {
                        catalyzed = true; break;
                    }
                }
                if (catalyzed) break;
            }
            CHECK(catalyzed);
        }

        // Single-pulse TeslaCoil + Repeater does not self-loop infinitely or duplicate activeSparkHandles_
        {
            Simulation s(128, 128);
            s.clearSpace();
            for (int x = 50; x <= 58; ++x)
                for (int y = 63; y <= 65; ++y)
                    s.spawnFused(Material::Conduit, x, y);
            for (int y = 63; y <= 65; ++y) {
                s.eraseAt(54, y, false);
                s.spawnFused(Material::Repeater, 54, y);
                s.spawnFused(Material::TeslaCoil, 59, y);
            }
            CHECK(s.injectSpark(50, 64, 100.0f));
            for (int t = 0; t < 80; ++t) s.step();
            // After 80 ticks with no Battery, all sparks must have died out completely!
            CHECK(s.activeSparkHandles().empty());
        }
    }

    // 57. 0.37.x Coverage: Molten/Gaseous Plutonium phases & fission, Iron rusting (Fog/Brine/Soil/O2),
    //     Iron Haber-Bosch, and deep-buried Rot -> Oil/Plastic diagenesis!
    {
        // (a) Plutonium melts at 640 C -> MoltenPlutonium, boils at 3228 C -> GaseousPlutonium, and molten fissions!
        Simulation sp(128, 128);
        sp.clearSpace(); sp.setSeed(3801); sp.setRadiationEnabled(false); sp.setHeatConductivityScale(0);
        CHECK(sp.spawn(Material::Plutonium, 60, 64));
        sp.setTemperature(60, 64, 700.0f);
        CHECK(sp.spawn(Material::MoltenPlutonium, 70, 64));
        sp.setTemperature(70, 64, 3400.0f);
        for (int t = 0; t < 20; ++t) sp.step();
        bool sawMoltenPu = false, sawGasPu = false;
        for (const auto& p : sp.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::MoltenPlutonium) sawMoltenPu = true;
            if (p.material == Material::GaseousPlutonium) sawGasPu = true;
        }
        CHECK(sawMoltenPu);
        CHECK(sawGasPu);

        // (b) Iron + Soil -> Rust, Iron + Brine -> Rust, Iron Haber-Bosch (N2 + H2 -> Ammonia)
        Simulation si(160, 160);
        si.clearSpace(); si.setSeed(3802); si.setRadiationEnabled(false); si.setHeatConductivityScale(0);
        for (int x = 0; x < 16; ++x) {
            si.spawn(Material::Iron, 20 + x, 60); si.spawn(Material::Soil, 20 + x, 61);
            si.spawn(Material::Iron, 60 + x, 60); si.spawn(Material::Brine, 60 + x, 61);
            si.spawn(Material::Iron, 100 + x, 60);
            si.spawn(Material::Nitrogen, 100 + x, 59);
            si.spawn(Material::Hydrogen, 100 + x, 61);
        }
        for (int t = 0; t < 250; ++t) si.step();
        int rustCnt = 0, nh3Cnt = 0;
        for (const auto& p : si.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Rust) ++rustCnt;
            if (p.material == Material::Ammonia) ++nh3Cnt;
        }
        CHECK(rustCnt >= 2);
        CHECK(nh3Cnt >= 1);

        // (c) Deep-buried Rot under >= 2 rock pixels radially outward transforms into Oil & Plastic!
        Simulation sr(128, 128);
        sr.clearSpace(); sr.setSeed(3803); sr.setRadiationEnabled(false); sr.setHeatConductivityScale(0);
        for (int dy = -16; dy <= 16; ++dy)
            for (int dx = -16; dx <= 16; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= 16 * 16)
                    sr.spawn((d2 >= 5 * 5 && d2 <= 9 * 9) ? Material::Rot : Material::Basalt, 64 + dx, 64 + dy);
            }
        for (int t = 0; t < 950; ++t) sr.step();
        int oilCnt = 0, plastCnt = 0;
        for (const auto& p : sr.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Oil) ++oilCnt;
            if (p.material == Material::Plastic) ++plastCnt;
        }
        CHECK(oilCnt >= 10);
        CHECK(plastCnt >= 2);
    }

    // 58. 0.38.0 Starstuff: 30+ px forms a gravicenter (~1k mass), settles circularly as liquid,
    //     and scales equilibrium temperature continuously by connected component (not gravicenter).
    {
        Simulation ss(512, 160);
        ss.clearSpace(); ss.setSeed(3804); ss.setRadiationEnabled(true);
        // Two separate ~32-px Starstuff clusters 20 px apart + one ~180-px cluster far away
        auto spawnDisk = [&](int cx, int cy, float r) {
            int n = 0;
            const int ri = int(std::ceil(r)) + 1;
            for (int dy = -ri; dy <= ri; ++dy)
                for (int dx = -ri; dx <= ri; ++dx)
                    if (float(dx * dx + dy * dy) <= r * r + 0.3f && ss.spawn(Material::Starstuff, cx + dx, cy + dy))
                        ++n;
            return n;
        };
        const int nSmallA = spawnDisk(60, 80, 3.2f);
        const int nSmallB = spawnDisk(84, 80, 3.2f);
        const int nLarge  = spawnDisk(420, 80, 7.6f);
        CHECK(nSmallA >= 30 && nSmallB >= 30 && nLarge >= 160);
        // After 40 ticks (2 BFS passes + 10 thermal relaxations), smallA & smallB are still disconnected
        // even though they share a nearby gravity pull, so their connected-component temp stays ~1500..2100 C.
        for (int t = 0; t < 40; ++t) ss.step();
        double smallSum = 0.0;
        int smallCnt = 0;
        for (const auto& p : ss.particles().slots()) {
            if (!p.alive || p.material != Material::Starstuff) continue;
            if (p.x() < 250) { smallSum += p.temperature; ++smallCnt; }
        }
        CHECK(smallCnt >= 60);
        const double smallT = smallSum / smallCnt;
        CHECK(smallT > 1300.0 && smallT < 2200.0);

        // Continue to 160 ticks so the ~180-px star reaches its higher equilibrium temperature (> 4300 C).
        for (int t = 40; t < 160; ++t) ss.step();
        double largeSum = 0.0;
        int largeCnt = 0;
        for (const auto& p : ss.particles().slots()) {
            if (!p.alive || p.material != Material::Starstuff) continue;
            if (p.x() >= 250) { largeSum += p.temperature; ++largeCnt; }
        }
        CHECK(largeCnt >= 160);
        const double largeT = largeSum / largeCnt;
        CHECK(largeT > 4300.0);
        CHECK(ss.planetoid().field.grids.size() >= 2);
        CHECK(!ss.photons().empty());
    }

    // 59. 0.38.1 Stellar fueling, nucleosynthesis shells, loose->CosmicDust decay, and Iron-core Supernova!
    {
        // (a) Hydrogen accretion (~1:20) -> Starstuff (Hydrogen), Silicon/Iron accretion, and CosmicDust -> Pure Starstuff
        Simulation sf(160, 160);
        sf.clearSpace(); sf.setSeed(3811); sf.setRadiationEnabled(false);
        int initStar = 0;
        for (int dy = -4; dy <= 4; ++dy)
            for (int dx = -4; dx <= 4; ++dx)
                if (dx * dx + dy * dy <= 11 && sf.spawn(Material::Starstuff, 80 + dx, 80 + dy)) ++initStar;
        int hSpawned = 0;
        for (int dy = -11; dy <= 11; ++dy)
            for (int dx = -11; dx <= 11; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 > 11 && d2 <= 121 && sf.spawn(Material::Hydrogen, 80 + dx, 80 + dy)) ++hSpawned;
            }
        CHECK(initStar >= 30 && hSpawned >= 200);
        for (int t = 0; t < 260; ++t) sf.step();
        int fueledH = 0, totalStar = 0;
        for (const auto& p : sf.particles().slots()) {
            if (!p.alive || p.material != Material::Starstuff) continue;
            ++totalStar;
            if (p.aux1 >= static_cast<int>(StarFuel::Hydrogen)) ++fueledH;
        }
        // Star absorbed Hydrogen into Starstuff (Hydrogen/Helium...) at ~1:20 ratio
        CHECK(fueledH >= 3);
        CHECK(totalStar > initStar && totalStar < initStar + hSpawned / 4);

        // (b) Progressive fusion (H -> He -> C...) & Iron shell sinking inward toward core
        Simulation sn(160, 160);
        sn.clearSpace(); sn.setSeed(3812); sn.setRadiationEnabled(false);
        for (int dy = -5; dy <= 5; ++dy) {
            for (int dx = -5; dx <= 5; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= 22 && sn.spawn(Material::Starstuff, 80 + dx, 80 + dy)) {
                    auto* p = const_cast<Particle*>(sn.particles().get(sn.planetoid().grid.at(80 + dx, 80 + dy)));
                    // Place Iron on the outer ring and Hydrogen in the center to test inward shell sinking!
                    p->aux1 = (d2 >= 16 && (dx + dy) % 3 == 0)
                        ? static_cast<int>(StarFuel::Iron)
                        : static_cast<int>(StarFuel::Hydrogen);
                    p->temperature = 4500.0f;
                }
            }
        }
        for (int t = 0; t < 750; ++t) sn.step();
        int heOrHigher = 0;
        double ironR = 0.0, hR = 0.0;
        int ironN = 0, hN = 0;
        double cx = 0.0, cy = 0.0; int cn = 0;
        for (const auto& p : sn.particles().slots()) {
            if (p.alive && p.material == Material::Starstuff) { cx += p.x(); cy += p.y(); ++cn; }
        }
        CHECK(cn >= 30);
        cx /= cn; cy /= cn;
        for (const auto& p : sn.particles().slots()) {
            if (!p.alive || p.material != Material::Starstuff) continue;
            const double d = std::hypot(double(p.x()) - cx, double(p.y()) - cy);
            if (p.aux1 >= static_cast<int>(StarFuel::Helium) && p.aux1 < static_cast<int>(StarFuel::Iron)) ++heOrHigher;
            if (p.aux1 == static_cast<int>(StarFuel::Iron)) { ironR += d; ++ironN; }
            else if (p.aux1 == static_cast<int>(StarFuel::Hydrogen)) { hR += d; ++hN; }
        }
        CHECK(heOrHigher >= 2);
        CHECK(ironN >= 4 && hN >= 4);
        // Iron sank inward closer to the core than Hydrogen!
        CHECK((ironR / ironN) < (hR / hN));

        // (c) Loose Starstuff (< 15 px) stays Starstuff during a pour (~400t) then decays to CosmicDust (~960t)
        Simulation sl(128, 128);
        sl.clearSpace(); sl.setSeed(3813); sl.setRadiationEnabled(false);
        CHECK(sl.spawn(Material::Starstuff, 64, 64));
        CHECK(sl.spawn(Material::Starstuff, 65, 64));
        CHECK(sl.spawn(Material::Starstuff, 64, 65));
        for (int t = 0; t < 400; ++t) sl.step();
        int starMid = 0, dustMid = 0;
        for (const auto& p : sl.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Starstuff) ++starMid;
            if (p.material == Material::CosmicDust) ++dustMid;
        }
        CHECK(starMid == 3 && dustMid == 0);
        for (int t = 400; t < 960; ++t) sl.step();
        int starEnd = 0, dustEnd = 0;
        for (const auto& p : sl.particles().slots()) {
            if (!p.alive) continue;
            if (p.material == Material::Starstuff) ++starEnd;
            if (p.material == Material::CosmicDust) ++dustEnd;
        }
        CHECK(starEnd == 0 && dustEnd == 3);

        // (d) Iron-core collapse -> SUPERNOVA: explodes all Starstuff into X-rays/gammas/neutrons + heavy ejecta!
        Simulation sv(220, 220);
        sv.clearSpace(); sv.setSeed(3814); sv.setRadiationEnabled(true);
        int starN = 0;
        for (int dy = -4; dy <= 4; ++dy) {
            for (int dx = -4; dx <= 4; ++dx) {
                const int d2 = dx * dx + dy * dy;
                if (d2 <= 15 && sv.spawn(Material::Starstuff, 110 + dx, 110 + dy)) {
                    auto* p = const_cast<Particle*>(sv.particles().get(sv.planetoid().grid.at(110 + dx, 110 + dy)));
                    // >= 45% Iron core triggers supernova on the next 16-tick BFS!
                    p->aux1 = (d2 <= 6) ? static_cast<int>(StarFuel::Iron) : static_cast<int>(StarFuel::Silicon);
                    ++starN;
                }
            }
        }
        CHECK(starN >= 40);
        bool sawXrayOrGamma = false, sawNeutron = false;
        for (int t = 0; t < 24; ++t) {
            sv.step();
            for (const auto& ph : sv.photons()) {
                if (ph.isNeutron) sawNeutron = true;
                else if (ph.wavelength < 10.0) sawXrayOrGamma = true;
            }
        }
        int remStar = 0, heavyMetals = 0, totalParticles = 0;
        for (const auto& p : sv.particles().slots()) {
            if (!p.alive) continue;
            ++totalParticles;
            if (p.material == Material::Starstuff) ++remStar;
            if (p.material == Material::Iron || p.material == Material::MoltenIron || p.material == Material::GaseousIron ||
                p.material == Material::Gold || p.material == Material::MoltenGold || p.material == Material::GaseousGold ||
                p.material == Material::Lead || p.material == Material::MoltenLead || p.material == Material::GaseousLead ||
                p.material == Material::Platinum || p.material == Material::MoltenPlatinum || p.material == Material::GaseousPlatinum ||
                p.material == Material::Iridium || p.material == Material::MoltenIridium ||
                p.material == Material::Osmium || p.material == Material::MoltenOsmium ||
                p.material == Material::Gallium || p.material == Material::MoltenGallium || p.material == Material::GaseousGallium ||
                p.material == Material::Plutonium || p.material == Material::MoltenPlutonium || p.material == Material::GaseousPlutonium) {
                ++heavyMetals;
            }
        }
        CHECK(remStar == 0);
        CHECK(sawXrayOrGamma);
        CHECK(sawNeutron);
        CHECK(heavyMetals >= 15);
        CHECK(totalParticles > starN); // multi-pixel mass-conserving ejecta expansion
    }

    std::cout << "All 59 reaction system checks passed!\n";
    return 0;
}
