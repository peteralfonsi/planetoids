#include "Simulation.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdlib>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <numbers>
#include <cmath>
#include <string_view>
#ifdef SIM_PROFILE
#include "Profile.hpp"
#endif

namespace {
void measure(const char* name, sim::Simulation& world, int warmup) {
    for (int i = 0; i < warmup; ++i) world.step();
    std::array<double, 120> samples{};
    using Clock = std::chrono::steady_clock;
#ifdef SIM_PROFILE
    profile::milliseconds.fill(0);
    std::array<double,profile::Count> peak{};
    double worst = 0;
#endif
    for (double& sample : samples) {
        const auto start = Clock::now();
#ifdef SIM_PROFILE
        const auto before = profile::milliseconds;
        profile::last = start;
#endif
        world.step();
#ifdef SIM_PROFILE
        profile::change(profile::Other);
#endif
        sample = std::chrono::duration<double, std::milli>(Clock::now() - start).count();
#ifdef SIM_PROFILE
        if (sample> worst) {
            worst = sample;
            for (int i=0;i<profile::Count;++i) peak[i] = profile::milliseconds[i]-before[i];
        }
#endif
    }
    std::sort(samples.begin(), samples.end());
    std::cout << std::left << std::setw(18) << name << std::right << std::setw(8) << world.particleCount()
              << std::setw(10) << std::accumulate(samples.begin(), samples.end(), 0.0) / samples.size()
              << std::setw(10) << samples[113] << std::setw(10) << samples.back();
#ifdef SIM_PROFILE
    for (double ms : profile::milliseconds) std::cout << std::setw(10) << ms / samples.size();
    std::cout << '\n' << std::setw(56) << "worst tick";
    for (double ms : peak) std::cout << std::setw(10) << ms;
#endif
    std::cout << std::endl;
}
}

int main(int argc,char** argv) {
    using sim::Material;
    std::cout << std::fixed << std::setprecision(3)
              << "Milliseconds per tick, 120 ticks per scene\n"
              << "Scene                Count      Mean       P95       Max";
#ifdef SIM_PROFILE
    std::cout << "     Other   Shuffle   Density   Surface      Sort  Displace    Powder   Sources Transport    Owners     Field  Schedule  Thermal    Phases";
#endif
    std::cout << '\n';
    // Two independent concentrations, then their first contact and mixing.
    if (argc>1 && std::string_view(argv[1])=="--brems") {
        sim::Simulation brems(2048, 2048);
        brems.clearSpace();
        brems.setSeed(3761);
        brems.setRadiationEnabled(true);
        const int cx = 1024, cy = 1024;
        for (int dy = -90; dy <= 90; ++dy)
            for (int dx = -90; dx <= 90; ++dx)
                if (dx * dx + dy * dy <= 90 * 90) {
                    const Material m = ((dx * 7 + dy * 13) % 15 == 0) ? Material::Bremsstrahlite
                                     : (dx * dx + dy * dy <= 38 * 38) ? Material::Iron : Material::Basalt;
                    if (brems.spawn(m, cx + dx, cy + dy)) brems.setTemperature(cx + dx, cy + dy, 8500.0f);
                }
        const std::array<sim::Cell, 5> others{{{cx - 380, cy - 160}, {cx + 400, cy + 120}, {cx - 100, cy + 400}, {cx + 180, cy - 380}, {cx - 360, cy + 280}}};
        for (sim::Cell c : others)
            for (int dy = -52; dy <= 52; ++dy)
                for (int dx = -52; dx <= 52; ++dx)
                    if (dx * dx + dy * dy <= 52 * 52) {
                        const Material m = (dx * dx + dy * dy <= 20 * 20) ? Material::Iron
                                         : (dx * dx + dy * dy <= 44 * 44) ? Material::Basalt : Material::Water;
                        if (brems.spawn(m, c.x + dx, c.y + dy)) brems.setTemperature(c.x + dx, c.y + dy, 20.0f);
                    }
        measure("Brems cloud", brems, 200);
        std::cout << "Live photons: " << brems.photons().size() << '\n';
        return 0;
    }
    const bool large = argc>1 && std::string_view(argv[1])=="--large";
    const int radius = large ? 96 : 48;
    sim::Simulation liquids(10240,10240);
    if (argc>1 && std::string_view(argv[1])=="--thermal") {
        liquids.clearSpace();
        if(argc>2) liquids.setHeatInterval(std::atoi(argv[2]));
        std::cout << "Heat interval " << liquids.settings().heatInterval << " ticks\n";
        constexpr Material rocks[]={Material::Olivine,Material::Basalt,Material::Granite,Material::Sandstone,Material::Iron,Material::Water};
        constexpr int radius=64;
        for(int y=-radius;y<=radius;++y) for(int x=-radius;x<=radius;++x) {
            if(x*x+y*y>radius*radius) continue;
            auto material=rocks[(std::abs(x/10)+std::abs(y/10))%6];
            liquids.spawn(material,5120+x,5120+y);
        }
        for(int i=0;i<120;++i) liquids.step();
        for(auto h:liquids.particles().activeHandles()) {
            const auto* p=liquids.particles().get(h);
            if(p) liquids.setTemperature(p->x(),p->y(),p->x()<5120?2200.f:700.f);
        }
        measure("Melting planet",liquids,0);
        for(auto h:liquids.particles().activeHandles()) {
            const auto* p=liquids.particles().get(h);
            if(p) liquids.setTemperature(p->x(),p->y(),p->x()<5120?500.f:-20.f);
        }
        measure("Freezing planet",liquids,0);
        measure("Cooling planet",liquids,120);
        std::cout << liquids.scheduledCount() << " scheduled\n";
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--planetoids") {
        const std::uint32_t seed=argc>2 ? std::strtoul(argv[2],nullptr,0) : 0x11A57A;
        const auto start=std::chrono::steady_clock::now();
        liquids.seedPlanetoids(seed);
        std::cout << std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()
                  << " ms generation, " << liquids.field().grids.size() << " initial centers, seed " << seed << '\n';
        measure("Planetoids start",liquids,0);
        measure("Planetoids settled",liquids,600);
        liquids.setProfiling(true);
        std::array<double, std::size_t(sim::TimingCategory::Count)> sum{};
        double sumTotal = 0.0;
        constexpr int samples = 120;
        for (int i = 0; i < samples; ++i) {
            liquids.step();
            const auto& t = liquids.timings();
            sumTotal += t.total;
            for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += t.ms[k];
        }
        std::cout << "Settled mean timings (ms): total=" << sumTotal / samples
                  << " radiation=" << sum[int(sim::TimingCategory::Radiation)] / samples
                  << " pressure=" << sum[int(sim::TimingCategory::Pressure)] / samples
                  << " conduction=" << sum[int(sim::TimingCategory::Conduction)] / samples
                  << " phases=" << sum[int(sim::TimingCategory::PhaseChanges)] / samples
                  << " sources=" << sum[int(sim::TimingCategory::Sources)] / samples
                  << " powder=" << sum[int(sim::TimingCategory::Powder)] / samples
                  << " liquid=" << sum[int(sim::TimingCategory::Liquid)] / samples
                  << " gas=" << sum[int(sim::TimingCategory::Gas)] / samples
                  << " sched=" << sum[int(sim::TimingCategory::Scheduling)] / samples
                  << " solids=" << sum[int(sim::TimingCategory::Solids)] / samples
                  << " transport=" << sum[int(sim::TimingCategory::Transport)] / samples
                  << " owners=" << sum[int(sim::TimingCategory::Ownership)] / samples << '\n';
        std::cout << liquids.field().grids.size() << " remaining centers, "
                  << liquids.scheduledCount() << " scheduled\n";
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--gas-giant") {
        const std::uint32_t seed=argc>2 ? std::strtoul(argv[2],nullptr,0) : 42;
        const auto start=std::chrono::steady_clock::now();
        liquids.seedGasGiant(seed);
        std::cout << std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-start).count()
                  << " ms generation, " << liquids.field().grids.size() << " initial centers, seed " << seed << '\n';
        for (const auto& g : liquids.field().grids)
            std::cout << "  " << g.name << ": mass=" << g.mass() << " gasDominated=" << g.gasDominated << '\n';
        measure("Gas giant start",liquids,0);
        measure("Gas giant +240",liquids,120);
        liquids.setProfiling(true);
        std::array<double, std::size_t(sim::TimingCategory::Count)> sum{};
        double sumTotal = 0.0;
        constexpr int samples = 60;
        for (int i = 0; i < samples; ++i) {
            liquids.step();
            const auto& t = liquids.timings();
            sumTotal += t.total;
            for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += t.ms[k];
        }
        std::cout << "Gas giant mean timings (ms): total=" << sumTotal / samples
                  << " gas=" << sum[int(sim::TimingCategory::Gas)] / samples
                  << " pressure=" << sum[int(sim::TimingCategory::Pressure)] / samples
                  << " radiation=" << sum[int(sim::TimingCategory::Radiation)] / samples
                  << " conduction=" << sum[int(sim::TimingCategory::Conduction)] / samples
                  << " phases=" << sum[int(sim::TimingCategory::PhaseChanges)] / samples
                  << " sources=" << sum[int(sim::TimingCategory::Sources)] / samples
                  << " powder=" << sum[int(sim::TimingCategory::Powder)] / samples
                  << " liquid=" << sum[int(sim::TimingCategory::Liquid)] / samples
                  << " other=" << sum[int(sim::TimingCategory::Other)] / samples << '\n';
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--powder-collisions") {
        auto spawnRocky = [&](sim::Simulation& s, int cx, int cy, int rad, int variant) {
            constexpr Material rocks[] = {Material::Basalt, Material::Granite, Material::Olivine, Material::Sandstone, Material::Soil};
            for (int y = -rad; y <= rad; ++y) for (int x = -rad; x <= rad; ++x) {
                const int r2 = x * x + y * y;
                if (r2 > rad * rad) continue;
                Material m = rocks[(variant + (std::abs(x + y) / 9)) % 5];
                if (r2 < (rad * rad) / 9) m = Material::Iron;
                else if (r2 > (rad * rad) * 4 / 5) m = (variant & 1) ? Material::Sand : Material::Soil;
                s.spawn(m, cx + x, cy + y);
            }
        };
        auto reportPowder = [&](const char* label, sim::Simulation& s) {
            s.setProfiling(true);
            double sumTotal = 0.0, sumPowder = 0.0, sumSources = 0.0, sumOther = 0.0;
            constexpr int n = 120;
            for (int i = 0; i < n; ++i) {
                s.step();
                const auto& t = s.timings();
                sumTotal += t.total;
                sumPowder += t.ms[int(sim::TimingCategory::Powder)];
                sumSources += t.ms[int(sim::TimingCategory::Sources)];
                sumOther += t.ms[int(sim::TimingCategory::Other)];
            }
            s.setProfiling(false);
            std::cout << label << " timings (ms): total=" << sumTotal / n
                      << " powder=" << sumPowder / n
                      << " sources=" << sumSources / n
                      << " other=" << sumOther / n
                      << " scheduled=" << s.scheduledCount() << '\n';
        };

        // Scene 1: 2-planetoid head-on mixed-powder collision
        liquids.clearSpace(); liquids.setSeed(101); liquids.setRadiationEnabled(false); liquids.setHeatConductivityScale(0);
        spawnRocky(liquids, 5120 - 80, 5120, 62, 0);
        spawnRocky(liquids, 5120 + 80, 5120, 55, 2);
        liquids.step();
        for (auto& g : liquids.planetoid().field.grids)
            g.impulse = {g.center.x < 5120 ? 0.9f : -0.9f, 0.0f};
        for (int i = 0; i < 20; ++i) liquids.step(); // reach active contact
        measure("2-body collision", liquids, 0);
        reportPowder("2-body collision", liquids);

        // Scene 2: 3-planetoid triple mixed-powder collision
        liquids.clearSpace(); liquids.setSeed(202); liquids.setRadiationEnabled(false); liquids.setHeatConductivityScale(0);
        spawnRocky(liquids, 5120 - 76, 5120 - 38, 56, 1);
        spawnRocky(liquids, 5120 + 76, 5120 - 38, 48, 3);
        spawnRocky(liquids, 5120,      5120 + 72, 44, 4);
        liquids.step();
        for (auto& g : liquids.planetoid().field.grids) {
            const float dx = 5120.f - float(g.center.x), dy = 5120.f - float(g.center.y);
            const float d = std::max(1.f, std::hypot(dx, dy));
            g.impulse = {dx / d * 0.9f, dy / d * 0.9f};
        }
        for (int i = 0; i < 22; ++i) liquids.step(); // reach 3-way crunch
        measure("3-body collision", liquids, 0);
        reportPowder("3-body collision", liquids);
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--collision-bonanza") {
        const std::uint32_t seed = argc>2 ? std::strtoul(argv[2], nullptr, 0) : 777;
        liquids.clearSpace();
        liquids.setSeed(seed);
        std::mt19937 posRng(seed ^ 0x55AA1234U);
        int placed = 0;
        for (int attempt = 0; attempt < 200 && placed < 12; ++attempt) {
            const int px = 5120 + int(posRng() % 640U) - 320;
            const int py = 5120 + int(posRng() % 640U) - 320;
            if (liquids.placePlanetoid(px, py)) ++placed;
        }
        std::cout << "Collision bonanza seed=" << seed << " placed=" << placed
                  << " particles=" << liquids.particleCount()
                  << " bodies=" << liquids.field().grids.size() << '\n';
        liquids.setProfiling(true);
        std::array<double, std::size_t(sim::TimingCategory::Count)> sum{};
        double sumTotal = 0.0, maxTick = 0.0;
        constexpr int ticks = 240;
        for (int t = 0; t < ticks; ++t) {
            liquids.step();
            const auto& tm = liquids.timings();
            sumTotal += tm.total;
            maxTick = std::max(maxTick, tm.total);
            for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += tm.ms[k];
        }
        std::cout << "Bonanza 240-tick mean=" << sumTotal / ticks << " ms ("
                  << (1000.0 / (sumTotal / ticks)) << " fps) max=" << maxTick << " ms"
                  << " remaining_bodies=" << liquids.field().grids.size() << '\n'
                  << "  powder=" << sum[int(sim::TimingCategory::Powder)] / ticks
                  << " liquid=" << sum[int(sim::TimingCategory::Liquid)] / ticks
                  << " gas=" << sum[int(sim::TimingCategory::Gas)] / ticks
                  << " sources=" << sum[int(sim::TimingCategory::Sources)] / ticks
                  << " radiation=" << sum[int(sim::TimingCategory::Radiation)] / ticks
                  << " conduction=" << sum[int(sim::TimingCategory::Conduction)] / ticks
                  << " phases=" << sum[int(sim::TimingCategory::PhaseChanges)] / ticks
                  << " pressure=" << sum[int(sim::TimingCategory::Pressure)] / ticks
                  << " other=" << sum[int(sim::TimingCategory::Other)] / ticks << '\n';
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--benchmaxx") {
        auto runScene = [&](const char* label, int warmup, int samples) {
            liquids.setProfiling(false);
            for (int t = 0; t < warmup; ++t) liquids.step();
            liquids.setProfiling(true);
            double tot = 0.0, peak = 0.0;
            std::array<double, static_cast<std::size_t>(sim::TimingCategory::Count)> cat{};
            for (int t = 0; t < samples; ++t) {
                liquids.step();
                const auto& tm = liquids.timings();
                tot += tm.total;
                peak = std::max(peak, tm.total);
                for (std::size_t c = 0; c < cat.size(); ++c) cat[c] += tm.ms[c];
            }
            const double mean = tot / samples;
            std::cout << std::left << std::setw(22) << label << std::right
                      << " n=" << std::setw(6) << liquids.particleCount()
                      << " gas=" << std::setw(5) << liquids.planetoid().grid.gasCount()
                      << " ph=" << std::setw(5) << liquids.photons().size()
                      << " mean=" << std::setw(6) << mean << " ms ("
                      << std::setw(5) << (1000.0 / mean) << " fps) max=" << std::setw(6) << peak << " ms\n"
                      << "   pow=" << cat[int(sim::TimingCategory::Powder)] / samples
                      << " liq=" << cat[int(sim::TimingCategory::Liquid)] / samples
                      << " gas=" << cat[int(sim::TimingCategory::Gas)] / samples
                      << " rad=" << cat[int(sim::TimingCategory::Radiation)] / samples
                      << " cond=" << cat[int(sim::TimingCategory::Conduction)] / samples
                      << " phs=" << cat[int(sim::TimingCategory::PhaseChanges)] / samples
                      << " prs=" << cat[int(sim::TimingCategory::Pressure)] / samples
                      << " src=" << cat[int(sim::TimingCategory::Sources)] / samples
                      << " own=" << cat[int(sim::TimingCategory::Ownership)] / samples
                      << " sch=" << cat[int(sim::TimingCategory::Scheduling)] / samples << '\n';
            return mean;
        };

        double sumMeans = 0.0;
        // 1. Chaos Bombardment: Planetoids seed 101 hammered with Bomb + Nova + Quake + Thermite!
        liquids.seedPlanetoids(101);
        for (int t = 0; t < 20; ++t) liquids.step();
        {
            std::vector<std::pair<sim::Cell, float>> targets;
            for (const auto& g : liquids.field().grids)
                if (g.mass() >= 10000.f && targets.size() < 4) targets.push_back({g.center, g.mass()});
            for (std::size_t pi = 0; pi < targets.size(); ++pi) {
                const Material expMat = (pi == 0) ? Material::Quake
                    : (pi == 1 ? Material::Nova : (pi == 2 ? Material::Thermite : Material::Bomb));
                const int r = int(std::sqrt(targets[pi].second / 6.0f));
                for (int dy = -3; dy <= 3; ++dy) for (int dx = -3; dx <= 3; ++dx)
                    if (dx * dx + dy * dy <= 10)
                        liquids.spawn(expMat, targets[pi].first.x + dx, targets[pi].first.y - r - 6 + dy);
            }
        }
        sumMeans += runScene("1. Chaos Bombing", 45, 80);

        // 2. Gas Giant + Quake/Nova Bombardment (60k+ gas + compressed mantle + moons)
        liquids.seedGasGiant(777);
        for (int t = 0; t < 30; ++t) liquids.step();
        for (int dy = -4; dy <= 4; ++dy) for (int dx = -4; dx <= 4; ++dx) {
            if (dx * dx + dy * dy <= 14) {
                liquids.spawn(Material::Nova, 5120 + dx, 5120 - 110 + dy);
                liquids.spawn(Material::Quake, 5120 + dx, 5120 + 110 + dy);
            }
        }
        sumMeans += runScene("2. GasGiant Bomb", 50, 80);

        // 3. Oblique Deep-Ocean Collision (40k sloshing liquid + pumice islands)
        liquids.clearSpace(); liquids.setSeed(808); liquids.setRadiationEnabled(false);
        auto makeOceanWorld = [&](int cx, int cy, int r) {
            for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x) {
                const int d2 = x * x + y * y;
                if (d2 > r * r) continue;
                Material m = (d2 < (r / 3) * (r / 3)) ? Material::Basalt
                    : ((d2 > (r - 4) * (r - 4) && std::abs(y) < 12) ? Material::Pumice : Material::Water);
                liquids.spawn(m, cx + x, cy + y);
            }
        };
        makeOceanWorld(5000, 5090, 84);
        makeOceanWorld(5240, 5150, 84);
        for (int t = 0; t < 20; ++t) liquids.step();
        for (auto& g : liquids.planetoid().field.grids)
            g.impulse = (g.center.x < 5120) ? sim::Vec2{1.8f, 0.3f} : sim::Vec2{-1.8f, -0.3f};
        sumMeans += runScene("3. Ocean Collision", 90, 80);

        // 4. Thermite + Bremsstrahlite Inferno (70k superheated mixed body)
        liquids.clearSpace(); liquids.setSeed(909); liquids.setRadiationEnabled(true);
        for (int y = -110; y <= 110; ++y) for (int x = -110; x <= 110; ++x) {
            const int d2 = x * x + y * y;
            if (d2 > 110 * 110) continue;
            Material m = (d2 < 35 * 35) ? Material::Iron
                : (((x * 37 + y * 91) & 127) == 0 ? Material::Bremsstrahlite
                : (d2 > 95 * 95 ? Material::Water : Material::Basalt));
            liquids.spawn(m, 5120 + x, 5120 + y);
            if (x < 0) liquids.setTemperature(5120 + x, 5120 + y, 3600.f);
        }
        for (int dy = -3; dy <= 3; ++dy) for (int dx = -3; dx <= 3; ++dx)
            if (dx * dx + dy * dy <= 9) liquids.spawn(Material::Thermite, 5120 + 60 + dx, 5120 + dy);
        sumMeans += runScene("4. Thermite Inferno", 120, 80);

        std::cout << "Benchmaxx composite mean (4 chaos scenes): " << (sumMeans / 4.0)
                  << " ms (" << (4000.0 / sumMeans) << " fps)\n";
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--planetoids-20") {
        const int numSeeds = argc > 2 ? std::max(1, std::atoi(argv[2])) : 20;
        const int warmupTicks = argc > 3 ? std::max(0, std::atoi(argv[3])) : 240;
        const int measureTicks = 60;
        double grandTotal = 0.0;
        double grandMax = 0.0;
        std::array<double, static_cast<std::size_t>(sim::TimingCategory::Count)> grandCat{};
        std::size_t totalParticles = 0, totalGas = 0, totalPhotons = 0;
        for (int s = 1; s <= numSeeds; ++s) {
            liquids.seedPlanetoids(static_cast<std::uint32_t>(100 + s));
            liquids.setProfiling(false);
            for (int t = 0; t < warmupTicks; ++t) liquids.step();
            liquids.setProfiling(true);
            double seedTotal = 0.0, seedMax = 0.0;
            for (int t = 0; t < measureTicks; ++t) {
                liquids.step();
                const auto& tm = liquids.timings();
                seedTotal += tm.total;
                seedMax = std::max(seedMax, tm.total);
                for (std::size_t c = 0; c < grandCat.size(); ++c) grandCat[c] += tm.ms[c];
            }
            grandTotal += seedTotal;
            grandMax = std::max(grandMax, seedMax);
            totalParticles += liquids.particleCount();
            totalGas += static_cast<std::size_t>(liquids.planetoid().grid.gasCount());
            totalPhotons += liquids.photons().size();
            std::cout << "  seed " << std::setw(2) << (100 + s)
                      << ": particles=" << std::setw(6) << liquids.particleCount()
                      << " gas=" << std::setw(5) << liquids.planetoid().grid.gasCount()
                      << " sleep=" << liquids.planetoid().grid.sleepingCount()
                      << "/" << liquids.planetoid().grid.allocatedChunkCount()
                      << " photons=" << std::setw(5) << liquids.photons().size()
                      << " mean=" << std::setw(6) << (seedTotal / measureTicks) << " ms"
                      << " max=" << std::setw(6) << seedMax << " ms\n";
        }
        const double denom = double(numSeeds * measureTicks);
        std::cout << "Planetoids-20 steady-state mean (" << numSeeds << " seeds x " << measureTicks
                  << " ticks, warmup=" << warmupTicks << "): total=" << (grandTotal / denom)
                  << " ms (" << (1000.0 / (grandTotal / denom)) << " fps) max=" << grandMax << " ms"
                  << " avgParticles=" << (totalParticles / numSeeds)
                  << " avgGas=" << (totalGas / numSeeds)
                  << " avgPhotons=" << (totalPhotons / numSeeds) << "\n"
                  << "  powder=" << grandCat[int(sim::TimingCategory::Powder)] / denom
                  << " liquid=" << grandCat[int(sim::TimingCategory::Liquid)] / denom
                  << " gas=" << grandCat[int(sim::TimingCategory::Gas)] / denom
                  << " radiation=" << grandCat[int(sim::TimingCategory::Radiation)] / denom
                  << " conduction=" << grandCat[int(sim::TimingCategory::Conduction)] / denom
                  << " phases=" << grandCat[int(sim::TimingCategory::PhaseChanges)] / denom
                  << " pressure=" << grandCat[int(sim::TimingCategory::Pressure)] / denom
                  << " sources=" << grandCat[int(sim::TimingCategory::Sources)] / denom
                  << " transport=" << grandCat[int(sim::TimingCategory::Transport)] / denom
                  << " owners=" << grandCat[int(sim::TimingCategory::Ownership)] / denom
                  << " sched=" << grandCat[int(sim::TimingCategory::Scheduling)] / denom
                  << " debris=" << grandCat[int(sim::TimingCategory::Debris)] / denom
                  << " other=" << grandCat[int(sim::TimingCategory::Other)] / denom << '\n';
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--brems-meltdown") {
        const int runTicks = argc>2 ? std::atoi(argv[2]) : 800;
        liquids.clearSpace();
        liquids.setSeed(199);
        liquids.setRadiationEnabled(true);
        // Three ~50k-mass powder bodies (~90 radius, ~25k pixels each = ~75k total);
        // one contains Bremsstrahlite flakes that continuously heat the merged body
        // into a boiling Lava + GaseousRock + 100k-photon meltdown.
        auto spawnBody = [&](int cx, int cy, int rad, bool withBrems, std::uint32_t bodySeed) {
            std::mt19937 g(bodySeed);
            constexpr Material rocks[] = {Material::Basalt, Material::Granite, Material::Olivine, Material::Sandstone};
            for (int y = -rad; y <= rad; ++y) for (int x = -rad; x <= rad; ++x) {
                const int r2 = x * x + y * y;
                if (r2 > rad * rad) continue;
                Material m = rocks[(std::abs(x + y) / 14) % 4];
                if (r2 < (rad * rad) / 10) m = Material::Iron;
                else if (withBrems && (g() % 100U) < 1U) m = Material::Bremsstrahlite;
                liquids.spawn(m, cx + x, cy + y);
            }
        };
        spawnBody(5120 - 110, 5120 - 60, 88, true,  1001);
        spawnBody(5120 + 110, 5120 - 60, 88, false, 1002);
        spawnBody(5120,       5120 + 110, 88, false, 1003);
        liquids.step();
        for (auto& g : liquids.planetoid().field.grids) {
            const float dx = 5120.f - float(g.center.x), dy = 5120.f - float(g.center.y);
            const float d = std::max(1.f, std::hypot(dx, dy));
            g.impulse = {dx / d * 1.1f, dy / d * 1.1f};
        }
        std::cout << "Brems meltdown start: particles=" << liquids.particleCount()
                  << " bodies=" << liquids.field().grids.size() << " runTicks=" << runTicks << '\n';
        for (int t = 0; t < runTicks; ++t) {
            liquids.step();
            if (t == runTicks / 2 || t == runTicks - 1) {
                int liq = 0, gas = 0, pow = 0;
                for (const auto& p : liquids.particles().slots()) {
                    if (!p.alive) continue;
                    if (sim::isFreeGas(p)) ++gas;
                    else if (sim::isLiquidLike(p)) ++liq;
                    else ++pow;
                }
                std::cout << "  tick " << (t + 1) << ": powder=" << pow << " liquid=" << liq
                          << " gas=" << gas << " photons=" << liquids.photons().size()
                          << " bodies=" << liquids.field().grids.size() << '\n';
            }
        }
        liquids.setProfiling(true);
        std::array<double, std::size_t(sim::TimingCategory::Count)> sum{};
        double sumTotal = 0.0, maxTick = 0.0;
        constexpr int samples = 120;
        for (int i = 0; i < samples; ++i) {
            liquids.step();
            const auto& tm = liquids.timings();
            sumTotal += tm.total;
            maxTick = std::max(maxTick, tm.total);
            for (std::size_t k = 0; k < sum.size(); ++k) sum[k] += tm.ms[k];
        }
        std::cout << "Meltdown mean (" << samples << " ticks): total=" << sumTotal / samples
                  << " ms (" << (1000.0 / (sumTotal / samples)) << " fps) max=" << maxTick << " ms\n"
                  << "  powder=" << sum[int(sim::TimingCategory::Powder)] / samples
                  << " liquid=" << sum[int(sim::TimingCategory::Liquid)] / samples
                  << " gas=" << sum[int(sim::TimingCategory::Gas)] / samples
                  << " radiation=" << sum[int(sim::TimingCategory::Radiation)] / samples
                  << " conduction=" << sum[int(sim::TimingCategory::Conduction)] / samples
                  << " phases=" << sum[int(sim::TimingCategory::PhaseChanges)] / samples
                  << " pressure=" << sum[int(sim::TimingCategory::Pressure)] / samples
                  << " sources=" << sum[int(sim::TimingCategory::Sources)] / samples
                  << " transport=" << sum[int(sim::TimingCategory::Transport)] / samples
                  << " owners=" << sum[int(sim::TimingCategory::Ownership)] / samples
                  << " sched=" << sum[int(sim::TimingCategory::Scheduling)] / samples
                  << " debris=" << sum[int(sim::TimingCategory::Debris)] / samples
                  << " other=" << sum[int(sim::TimingCategory::Other)] / samples << '\n';
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--accretion") {
        liquids.clearSpace();
        auto disk = [&](int cx,int cy,int r) {
            for (int y=-r;y<=r;++y) for (int x=-r;x<=r;++x)
                if (x*x+y*y<=r*r) liquids.spawn(Material::Clay,5120+cx+x,5120+cy+y);
        };
        disk(0,0,62);
        for (int i=0;i<120;++i) liquids.step();
        for (int i=0;i<6;++i) {
            const auto a = i*std::numbers::pi/3;
            disk(int(90*std::cos(a)),int(90*std::sin(a)),14);
        }
        for (int i=0;i<12;++i) liquids.step();
        std::cout << liquids.field().grids.size() << " initial centers\n";
        measure("Clay accretion",liquids,0);
        measure("Clay settled",liquids,120);
        std::cout << liquids.field().grids.size() << " remaining centers\n";
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--fuzz-10") {
        // 10-seed Planetoids fuzz-chaos suite (seeds 201..210):
        // bombs, boiling, planet crashes, Nova+Frost, Thermite+meteors, fused debris,
        // quiet steady-state, comet swarm, multi-crash, and total chaos.
        const int measureTicks = (argc > 2) ? std::max(20, std::atoi(argv[2])) : 60;
        const char* names[10] = {
            "201 Bombardment", "202 Boil+Steam", "203 PlanetCrash", "204 Nova+Frost",
            "205 Therm+Meteor", "206 FusedDebris", "207 QuietSteady", "208 CometSwarm",
            "209 MultiCrash", "210 TotalChaos"
        };
        double grandMean = 0.0, grandMax = 0.0;
        std::array<double, static_cast<std::size_t>(sim::TimingCategory::Count)> grandCat{};

        auto spawnBlob = [&](Material m, int cx, int cy, int r, bool fused = false) {
            for (int y = -r; y <= r; ++y)
                for (int x = -r; x <= r; ++x)
                    if (x * x + y * y <= r * r) {
                        if (fused) liquids.spawnFused(m, cx + x, cy + y);
                        else liquids.spawn(m, cx + x, cy + y);
                    }
        };

        for (int s = 0; s < 10; ++s) {
            const std::uint32_t seed = 201U + static_cast<std::uint32_t>(s);
            liquids.seedPlanetoids(seed);
            liquids.setProfiling(true);
            for (int t = 0; t < 15; ++t) liquids.step();

            // Gather current natural planetoids (non-comet) sorted by mass descending.
            struct BodyInfo { int idx; sim::Cell c; float mass; float r; };
            std::vector<BodyInfo> bodies;
            for (int i = 0; i < int(liquids.field().grids.size()); ++i) {
                const auto& g = liquids.field().grids[i];
                if (g.natural() && !g.isComet)
                    bodies.push_back({i, g.center, g.mass(), std::sqrt(g.mass() / 6.f)});
            }
            std::sort(bodies.begin(), bodies.end(), [](const auto& a, const auto& b){ return a.mass > b.mass; });

            int warmup = 120;
            if (s == 0) { // Bombardment: Bomb + Quake on 3 planets
                for (int i = 0; i < std::min<int>(3, int(bodies.size())); ++i) {
                    const int oy = int(bodies[i].r) + 4;
                    spawnBlob(Material::Bomb, bodies[i].c.x, bodies[i].c.y - oy, 3);
                    spawnBlob(Material::Quake, bodies[i].c.x + 8, bodies[i].c.y - oy, 3);
                }
            } else if (s == 1) { // Boil & Steam: heat half of largest planet to 2200C
                if (!bodies.empty()) {
                    const auto b = bodies[0];
                    for (auto h : liquids.particles().activeHandles()) {
                        const auto* p = liquids.particles().get(h);
                        if (p && std::hypot(float(p->x() - b.c.x), float(p->y() - b.c.y)) < b.r * 1.4f && p->x() < b.c.x)
                            liquids.setTemperature(p->x(), p->y(), 2200.f);
                    }
                    liquids.updatePhases();
                }
            } else if (s == 2) { // Planet Crash: crash 2 closest bodies together
                if (bodies.size() >= 2) {
                    auto& grids = liquids.planetoid().field.grids;
                    auto& a = grids[bodies[0].idx];
                    auto& b = grids[bodies[1].idx];
                    const float dx = float(a.center.x - b.center.x), dy = float(a.center.y - b.center.y);
                    const float d = std::max(1.f, std::hypot(dx, dy));
                    b.customVelocity = true; b.speedLimit = 2.5f;
                    b.impulse = {(dx / d) * 1.8f, (dy / d) * 1.8f};
                    b.velocity = {int(b.impulse.x * 1000), int(b.impulse.y * 1000)};
                }
                warmup = 160;
            } else if (s == 3) { // Nova + Frost on 2 planets
                if (bodies.size() >= 1) spawnBlob(Material::Nova, bodies[0].c.x, bodies[0].c.y - int(bodies[0].r) - 4, 3);
                if (bodies.size() >= 2) spawnBlob(Material::Frost, bodies[1].c.x, bodies[1].c.y - int(bodies[1].r) - 4, 3);
                warmup = 100;
            } else if (s == 4) { // Thermite + 4-meteor shower
                if (!bodies.empty()) {
                    spawnBlob(Material::Thermite, bodies[0].c.x, bodies[0].c.y - int(bodies[0].r) - 3, 4);
                    liquids.spawnMeteorShower({float(bodies[0].c.x - 320), float(bodies[0].c.y - 180)}, {1.f, 0.55f}, 4);
                }
            } else if (s == 5) { // Fused debris + Quake underneath
                for (int i = 0; i < std::min<int>(3, int(bodies.size())); ++i) {
                    const int oy = int(bodies[i].r) + 6;
                    for (int k = -2; k <= 2; ++k)
                        spawnBlob(Material::Basalt, bodies[i].c.x + k * 9, bodies[i].c.y - oy - 4, 3, true);
                    spawnBlob(Material::Quake, bodies[i].c.x, bodies[i].c.y - oy + 2, 2);
                }
            } else if (s == 6) { // Quiet steady-state (pure keep-awake detector!)
                warmup = 240;
            } else if (s == 7) { // Comet Swarm + Frost
                for (int k = 0; k < 5; ++k)
                    liquids.spawnComet({3800.f + k * 550.f, 3800.f + (k % 2) * 1200.f}, {1.f, 0.4f - k * 0.2f});
                if (!bodies.empty()) spawnBlob(Material::Frost, bodies[0].c.x, bodies[0].c.y - int(bodies[0].r) - 3, 3);
            } else if (s == 8) { // Multi-crash: 4 planets pushed toward center
                auto& grids = liquids.planetoid().field.grids;
                for (int i = 0; i < std::min<int>(4, int(bodies.size())); ++i) {
                    auto& g = grids[bodies[i].idx];
                    const float dx = 5120.f - float(g.center.x), dy = 5120.f - float(g.center.y);
                    const float d = std::max(1.f, std::hypot(dx, dy));
                    g.customVelocity = true; g.speedLimit = 2.0f;
                    g.impulse = {(dx / d) * 1.4f, (dy / d) * 1.4f};
                    g.velocity = {int(g.impulse.x * 1000), int(g.impulse.y * 1000)};
                }
                warmup = 160;
            } else { // Total Chaos
                if (!bodies.empty()) {
                    const auto b = bodies[0];
                    spawnBlob(Material::Nova, b.c.x - 10, b.c.y - int(b.r) - 4, 3);
                    spawnBlob(Material::Thermite, b.c.x + 10, b.c.y - int(b.r) - 3, 3);
                    spawnBlob(Material::Bomb, b.c.x, b.c.y + int(b.r) + 4, 3);
                    liquids.spawnMeteorShower({float(b.c.x - 280), float(b.c.y)}, {1.f, 0.1f}, 3);
                    liquids.spawnComet({float(b.c.x + 260), float(b.c.y - 200)}, {-1.f, 0.6f});
                }
            }

            for (int t = 0; t < warmup; ++t) liquids.step();

            double sumMs = 0.0, maxMs = 0.0;
            std::array<double, static_cast<std::size_t>(sim::TimingCategory::Count)> cat{};
            for (int t = 0; t < measureTicks; ++t) {
                const auto t0 = std::chrono::steady_clock::now();
                liquids.step();
                const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
                sumMs += ms;
                maxMs = std::max(maxMs, ms);
                for (std::size_t ci = 0; ci < cat.size(); ++ci) cat[ci] += liquids.timings().ms[ci];
            }
            const double meanMs = sumMs / measureTicks;
            grandMean += meanMs;
            grandMax = std::max(grandMax, maxMs);
            for (std::size_t ci = 0; ci < cat.size(); ++ci) grandCat[ci] += cat[ci] / measureTicks;
            std::cout << std::fixed << std::setprecision(2)
                      << "  " << std::left << std::setw(18) << names[s]
                      << " p=" << std::right << std::setw(6) << liquids.particleCount()
                      << " slp=" << std::setw(3) << liquids.planetoid().grid.sleepingCount()
                      << "/" << std::setw(3) << liquids.allocatedChunkCount()
                      << " mean=" << std::setw(6) << meanMs << "ms"
                      << " (" << std::setw(5) << (1000.0 / std::max(0.01, meanMs)) << "fps)"
                      << " max=" << std::setw(5) << maxMs
                      << " | pow=" << cat[int(sim::TimingCategory::Powder)] / measureTicks
                      << " liq=" << cat[int(sim::TimingCategory::Liquid)] / measureTicks
                      << " gas=" << cat[int(sim::TimingCategory::Gas)] / measureTicks
                      << " sol=" << cat[int(sim::TimingCategory::Solids)] / measureTicks
                      << " rad=" << cat[int(sim::TimingCategory::Radiation)] / measureTicks
                      << " cnd=" << cat[int(sim::TimingCategory::Conduction)] / measureTicks
                      << " src=" << cat[int(sim::TimingCategory::Sources)] / measureTicks
                      << " sch=" << cat[int(sim::TimingCategory::Scheduling)] / measureTicks << '\n';
        }
        grandMean /= 10.0;
        std::cout << std::fixed << std::setprecision(3)
                  << "FUZZ-10 COMPOSITE MEAN: " << grandMean << " ms (" << (1000.0 / grandMean) << " fps) max=" << grandMax << " ms\n"
                  << "  pow=" << grandCat[int(sim::TimingCategory::Powder)] / 10.0
                  << " liq=" << grandCat[int(sim::TimingCategory::Liquid)] / 10.0
                  << " gas=" << grandCat[int(sim::TimingCategory::Gas)] / 10.0
                  << " sol=" << grandCat[int(sim::TimingCategory::Solids)] / 10.0
                  << " prs=" << grandCat[int(sim::TimingCategory::Pressure)] / 10.0
                  << " rad=" << grandCat[int(sim::TimingCategory::Radiation)] / 10.0
                  << " cnd=" << grandCat[int(sim::TimingCategory::Conduction)] / 10.0
                  << " phs=" << grandCat[int(sim::TimingCategory::PhaseChanges)] / 10.0
                  << " src=" << grandCat[int(sim::TimingCategory::Sources)] / 10.0
                  << " own=" << grandCat[int(sim::TimingCategory::Ownership)] / 10.0
                  << " sch=" << grandCat[int(sim::TimingCategory::Scheduling)] / 10.0 << '\n';
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--compare") {
        // Independent of liquid density, prescribe the same field in both runs.
        for (bool layered : {false,true}) {
            sim::Simulation control(10240,10240);
            control.clear();
            control.setRails({{{5120,5120},{5120,5120},0,288,3.24f},
                              {{4700,5272},{4700,5272},0,384,4.f}});
            for (int y=-57;y<57;++y) for (int x=-57;x<57;++x) {
                float d = (x+.5f)*(x+.5f)+(y+.5f)*(y+.5f);
                if (d<57*57) control.spawn(layered && d>=38*38 ? Material::Oil : Material::Water,
                                           5120+x,5120+y);
            }
            measure(layered ? "Water/oil fixed" : "Water only fixed",control,0);
            measure(layered ? "Water/oil settled" : "Water settled",control,240);
            control.clear();
            control.setRails({{{5120,5120},{5120,5120},0,288,3.24f},
                              {{4700,5272},{4700,5272},0,384,4.f}});
            for (int y=-57;y<57;++y) for (int x=-57;x<57;++x) {
                float d = (x+.5f)*(x+.5f)+(y+.5f)*(y+.5f);
                if (d<57*57) control.spawn(layered && y>=0 ? Material::Oil : Material::Water,
                                           5120+x,5120+y);
            }
            measure(layered ? "Oil underneath" : "Water underneath",control,0);
        }
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--radiation-stress") {
        // 100k-particle planetoid with half heated to 9500 C, radiating until
        // photons saturate and reach the world boundary.
        liquids.clearSpace(); liquids.setSeed(165);
        constexpr Material rocks[]={Material::Iron,Material::Basalt,Material::Granite,Material::Sandstone,Material::Olivine};
        constexpr int r = 178; // pi * 178^2 ~= 99,538 particles
        for (int y = -r; y <= r; ++y) for (int x = -r; x <= r; ++x) {
            if (x * x + y * y > r * r) continue;
            const auto m = rocks[(std::abs(x / 16) + std::abs(y / 16)) % 5];
            liquids.spawn(m, 5120 + x, 5120 + y);
        }
        for (int i = 0; i < 24; ++i) liquids.step();
        // First measure ambient thermal/phase cost (thermalActive_ triggered by 1 tiny edit).
        liquids.setTemperature(5120, 5120, 20.1f);
        liquids.setProfiling(true);
        measure("100k ambient", liquids, 0);
        // Now heat the left half to 9500 C and let radiation + conduction run.
        for (auto h : liquids.particles().activeHandles()) {
            const auto* p = liquids.particles().get(h);
            if (p && p->x() < 5120) liquids.setTemperature(p->x(), p->y(), 9500.f);
        }
        liquids.updatePhases();
        measure("9500C start", liquids, 0);
        // Step until photons reach the world boundary (~2560 ticks at speed 2)
        // or 100k photons are active and traversing empty space.
        for (int i = 0; i < 600; ++i) liquids.step();
        std::cout << "Live photons at +720: " << liquids.photons().size() << '\n';
        measure("9500C radiating", liquids, 0);
        std::cout << "Last tick timings (ms): total=" << liquids.timings().total
                  << " conduction=" << liquids.timings().ms[size_t(sim::TimingCategory::Conduction)]
                  << " phases=" << liquids.timings().ms[size_t(sim::TimingCategory::PhaseChanges)]
                  << " radiation=" << liquids.timings().ms[size_t(sim::TimingCategory::Radiation)]
                  << " liquid=" << liquids.timings().ms[size_t(sim::TimingCategory::Liquid)]
                  << " powder=" << liquids.timings().ms[size_t(sim::TimingCategory::Powder)] << '\n';
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--impact-mixed") {
        // Realistic post-impact scenario: Planetoids world (many grids) + fast
        // meteor shower slamming into a solid planet, creating interspersed
        // molten lava/metals and unmelted solid powders.
        liquids.seedPlanetoids(0x11A57A);
        // Find the largest natural body and launch a fast 5-meteor shower straight into it.
        const sim::GravityGrid* target = nullptr;
        for (const auto& g : liquids.field().grids)
            if (g.natural() && (!target || g.mass() > target->mass())) target = &g;
        const sim::Cell tc = target ? target->center : sim::Cell{5120, 5120};
        liquids.spawnMeteorShower({float(tc.x - 240), float(tc.y)}, {1, 0}, 5);
        for (auto& g : liquids.planetoid().field.grids)
            if (g.name.rfind("Meteor ", 0) == 0) g.impulse = {3.0f, 0.0f};
        for (int i = 0; i < 65; ++i) liquids.step();
        measure("Planetoids impact", liquids, 0);
        measure("Planetoids +120", liquids, 0);

        // Stress test: solid planet with a large freshly-melted mixed crater
        // (interspersed molten lava/iron/lead + unmelted basalt/sand/olivine/iron)
        // plus 6 distant bodies in the world (like Planetoids scenario).
        liquids.clearSpace(); liquids.setSeed(77); liquids.setRadiationEnabled(false);
        for (int y = -88; y <= 88; ++y) for (int x = -88; x <= 88; ++x) {
            const int r2 = x * x + y * y;
            if (r2 > 88 * 88) continue;
            const auto m = r2 < 36 * 36 ? Material::Iron : (r2 < 66 * 66 ? Material::Basalt : Material::Sandstone);
            liquids.spawn(m, 5120 + x, 5120 + y);
        }
        // Add 6 other distant planetoids so field_.grids has 7+ bodies.
        for (int b = 0; b < 6; ++b) {
            const float a = b * std::numbers::pi_v<float> / 3.f;
            const int cx = 5120 + int(1600 * std::cos(a)), cy = 5120 + int(1600 * std::sin(a));
            for (int y = -28; y <= 28; ++y) for (int x = -28; x <= 28; ++x)
                if (x * x + y * y <= 28 * 28) liquids.spawn(Material::Granite, cx + x, cy + y);
        }
        for (int i = 0; i < 24; ++i) liquids.step();
        // Heat a large impact hemisphere so ~4,000+ pixels melt into lava/molten metal
        // interspersed with unmelted higher-melting-point powders!
        for (auto h : liquids.particles().activeHandles()) {
            const auto* p = liquids.particles().get(h);
            if (!p) continue;
            const int dx = p->x() - (5120 - 52), dy = p->y() - 5120;
            if (dx * dx + dy * dy <= 62 * 62) {
                const float t = ((p->x() + p->y()) & 1) ? 1650.f : 1250.f;
                liquids.setTemperature(p->x(), p->y(), t);
            }
        }
        liquids.updatePhases();
        measure("Mixed melt crater", liquids, 0);
        measure("Mixed crater +120", liquids, 0);
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--liquid-scenarios") {
        // 1. Partial melting of a mostly-solid planet after an energetic meteor impact.
        liquids.clearSpace(); liquids.setSeed(77); liquids.setRadiationEnabled(false);
        for (int y=-70;y<=70;++y) for (int x=-70;x<=70;++x) {
            const int r2=x*x+y*y;
            if (r2>70*70) continue;
            const auto m = r2<30*30 ? Material::Iron : (r2<52*52 ? Material::Basalt : Material::Sandstone);
            liquids.spawn(m,5120+x,5120+y);
        }
        for (int i=0;i<36;++i) liquids.step();
        liquids.spawnMeteorShower({4920,5120},{1,0},3);
        for (auto& g : liquids.planetoid().field.grids)
            if (g.name.rfind("Meteor ",0)==0) g.impulse={3.0f,0.0f};
        for (int i=0;i<50;++i) liquids.step(); // let impact + melt happen
        measure("Impact melt",liquids,0);

        // 2. Deep-ocean world with a nearby body (combined field).
        liquids.clearSpace(); liquids.setSeed(88); liquids.setRadiationEnabled(false);
        for (int y=-92;y<=92;++y) for (int x=-92;x<=92;++x) {
            const int r2=x*x+y*y;
            if (r2>92*92) continue;
            liquids.spawn(r2<28*28 ? Material::Basalt : Material::Water,5120+x,5120+y);
        }
        for (int y=-26;y<=26;++y) for (int x=-26;x<=26;++x)
            if (x*x+y*y<=26*26) liquids.spawn(Material::Granite,5460+x,5120+y);
        measure("Deep ocean start",liquids,0);
        measure("Deep ocean late",liquids,180);

        // 3. Large irregular spiral/S of liquid settling into gravicenter(s).
        liquids.clearSpace(); liquids.setSeed(99); liquids.setRadiationEnabled(false);
        for (int i=0;i<900;++i) {
            const float t=float(i)/900.f;
            const float angle=t*3.2f*std::numbers::pi_v<float>;
            const float r=24.f+120.f*t;
            const int cx=5120+int(std::lround(r*std::cos(angle)));
            const int cy=5120+int(std::lround(r*std::sin(angle)));
            for (int dy=-6;dy<=6;++dy) for (int dx=-6;dx<=6;++dx)
                if (dx*dx+dy*dy<=36) liquids.spawn(Material::Water,cx+dx,cy+dy);
        }
        measure("Spiral start",liquids,0);
        measure("Spiral settle",liquids,120);

        // 4. Mixed-density liquid body (water + oil + lava + molten iron).
        liquids.clearSpace(); liquids.setSeed(101); liquids.setRadiationEnabled(false);
        for (int y=-76;y<=76;++y) for (int x=-76;x<=76;++x) {
            if (x*x+y*y>76*76) continue;
            const int band=((x+y+300)/16)%4;
            const auto m = band==0 ? Material::Water : band==1 ? Material::Oil
                         : band==2 ? Material::Lava : Material::MoltenIron;
            liquids.spawn(m,5120+x,5120+y);
        }
        measure("Mixed liquids",liquids,0);
        measure("Mixed liq late",liquids,120);
        return 0;
    }
    if (argc>1 && std::string_view(argv[1])=="--settled") {
        liquids.clearSpace();
        // Two layered planets, overlapping fields, no bulk contact.
        for (int side : {-1,1}) {
            const int outer = side<0 ? 64 : 57;
            for (int y=-outer;y<=outer;++y) for (int x=-outer;x<=outer;++x) {
                const int r2 = x*x+y*y;
                if (r2>outer*outer) continue;
                const auto m = side<0 ? (r2<30*30 ? Material::Sand : Material::Water)
                                    : (r2<38*38 ? Material::Water : Material::Oil);
                liquids.spawn(m,5120+side*210+x,5120-side*76+y);
            }
        }
        measure("Layered start",liquids,0);
        measure("Layered settled",liquids,240);
        std::cout << liquids.planetoid().grid.sleepingCount() << " asleep of "
                  << liquids.allocatedChunkCount() << ", " << liquids.scheduledCount() << " scheduled\n";
        return 0;
    }
    liquids.clearSpace();
    for (int side : {-1,1}) {
        for (int y=-radius;y<=radius;++y) for (int x=-radius;x<=radius;++x)
            if (x*x+y*y<=radius*radius)
                liquids.spawn(side<0 ? Material::Water : Material::Oil,5120+x,5120+side*(radius+10)+y);
    }
    measure("Water + oil start",liquids,0);
    measure("Water + oil pour",liquids,0);
    measure("Water + oil late",liquids,0);
    liquids.clearSpace();
    for (int y=-radius;y<=radius;++y) for (int x=-radius;x<=radius;++x)
        if (x*x+y*y<=radius*radius)
            liquids.spawn(y<0 ? Material::Water : Material::Oil,5120+x,5120+y);
    measure("Mixed disk",liquids,0);
    if (large || (argc>1 && std::string_view(argv[1])=="--liquids")) return 0;
    sim::Simulation world;
    measure("Demo falling", world, 0);
    world.seedDemo(true);
    measure("Mixed collision", world, 180);
    measure("Mixed settled", world, 300);
    world.clear();
    for (int y = 192; y < 320; ++y)
        for (int x = 192; x < 320; ++x)
            world.spawn(Material::Water, x, y);
    measure("Water square", world, 0);
    measure("Water settled", world, 240);
    for (int y = 135; y < 180; ++y)
        for (int x = 240; x < 272; ++x)
            world.spawn(Material::Sand, x, y);
    measure("Sand in water", world, 10);
    world.clear();
    for (int y = 0; y < world.planetoid().grid.height(); ++y)
        for (int x = 0; x < world.planetoid().grid.width(); ++x)
            world.spawn(Material::Adamantite, x, y);
    measure("Adamantite asleep", world, 100);
}
