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
        std::cout << liquids.field().grids.size() << " remaining centers, "
                  << liquids.scheduledCount() << " scheduled\n";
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
