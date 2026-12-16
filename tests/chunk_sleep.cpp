#include "Simulation.hpp"
#include <iostream>

bool retirement() {
    sim::ChunkGrid grid(192, 64);
    constexpr int delay = sim::ChunkGrid::ReleaseTicks;
    auto advance = [&](int ticks) {
        for (int i = 0; i < ticks; ++i) grid.updateSleep(27, false);
    };
    if (grid.allocated(0, 0) || !grid.insert(63, 0, 1) || !grid.move(63, 0, 64, 0, 1)) return false;
    advance(delay - 1);
    if (grid.allocatedChunkCount() != 2 || !grid.allocated(63, 0) || !grid.sleeping(63, 0)) return false;
    advance(1);
    if (grid.allocatedChunkCount() != 1 || grid.at(64, 0) != 1 || grid.sleeping(63, 0) ||
        grid.allocated(63, 0) || grid.allocated(128, 0)) return false;

    // Re-enter a released chunk and interrupt the next countdown with
    // a short visit. The occupied neighbor must survive both retirements.
    if (!grid.move(64, 0, 63, 0, 1) || !grid.insert(64, 0, 2) ||
        !grid.swapCells(63, 0, 1, 64, 0, 2) || !grid.erase(63, 0, 2)) return false;
    advance(delay - 1);
    if (!grid.insert(1, 0, 3) || !grid.erase(1, 0, 3)) return false;
    advance(delay - 1);
    if (grid.allocatedChunkCount() != 2) return false;
    advance(1);
    return grid.allocatedChunkCount() == 1 && grid.at(64, 0) == 1;
}

bool activityWakeups() {
    auto settle=[](sim::ChunkGrid& grid) { for(int i=0;i<100;++i) grid.updateSleep(15,false); };
    sim::ChunkGrid sparse(256,64);
    if(!sparse.insert(30,20,1) || !sparse.insert(80,20,2)) return false;
    settle(sparse);
    if(!sparse.sleeping(30,20) || !sparse.sleeping(80,20)) return false;
    if(!sparse.move(30,20,31,20,1)) return false;
    sparse.noteActivity(31,20,1,15);
    sparse.updateSleep(15,false);
    if(sparse.sleeping(31,20) || !sparse.sleeping(80,20)) return false;

    sim::ChunkGrid boundary(256,64);
    if(!boundary.insert(50,20,1) || !boundary.insert(80,20,2)) return false;
    settle(boundary);
    if(!boundary.move(50,20,51,20,1)) return false;
    boundary.noteActivity(51,20,1,15);
    boundary.updateSleep(15,false);
    if(boundary.sleeping(80,20)) return false;

    sim::ChunkGrid light(256,64);
    for(int i=0;i<9;++i) if(!light.insert(20+i,20,sim::ParticleHandle(i+1))) return false;
    if(!light.insert(80,20,20)) return false;
    settle(light);
    for(int i=0;i<9;++i) light.noteActivity(20+i,20,sim::ParticleHandle(i+1),15);
    light.updateSleep(15,false);
    if(!light.sleeping(80,20)) return false;

    sim::ChunkGrid busy(256,64);
    for(int i=0;i<10;++i) if(!busy.insert(20+i,20,sim::ParticleHandle(i+1))) return false;
    if(!busy.insert(80,20,20)) return false;
    settle(busy);
    for(int i=0;i<10;++i) busy.noteActivity(20+i,20,sim::ParticleHandle(i+1),15);
    busy.updateSleep(15,false);
    if(busy.sleeping(80,10)) return false;
    return true;
}

bool independentThermalWake() {
    using namespace sim;
    Simulation world(2048,2048);
    world.clearSpace();
    world.setDriftPercent(0);
    world.setHeatConductivityScale(0);
    for(int y=0;y<32;++y) for(int x=0;x<32;++x) {
        world.spawn(Material::Clay,300+x,900+y);
        world.spawn(Material::Clay,1600+x,900+y);
    }
    for(int i=0;i<180;++i) world.step();
    const auto far=world.planetoid().grid.at(1616,916);
    if(!far || !world.planetoid().grid.sleeping(1616,916)) {std::cerr<<"far planet not initially asleep\n";return false;}
    for(int y=900;y<932;++y) for(int x=300;x<332;++x)
        world.setTemperature(x,y,1800);
    for(int i=0;i<110;++i) {
        world.step();
        const auto* p=world.particles().get(far);
        if(!p || !world.planetoid().grid.sleeping(p->x(),p->y())) {
            std::cerr<<"far planet woke at tick "<<i<<"\n";return false;
        }
    }
    const auto* p=world.particles().get(far);
    if(!p || p->material!=Material::Clay) return false;
    // A field expansion reaching the distant body must wake it.
    world.planetoid().grid.wakeField({300,916},1500);
    world.step();
    return !world.planetoid().grid.sleeping(p->x(),p->y());
}

int main() {
    if (!independentThermalWake()) return 1;
    if (!retirement()) { std::cerr<<"retirement failed\n"; return 1; }
    if (!activityWakeups()) { std::cerr<<"activity wakeups failed\n"; return 1; }
    using sim::Material;
    sim::Simulation s(1024, 1024);
    s.clear();
    auto& grid = s.planetoid().grid;
    if (grid.width() != 1024 || s.planetoid().gravityCenter.x != 512) return 1;
    // Trap a grain immediately across a chunk boundary from its support.
    for (int y = 510; y <= 512; ++y)
        for (int x = 766; x <= 768; ++x)
            if (x != 768 || y != 511) s.spawn(Material::Adamantite, x, y);
    s.spawn(Material::Sand, 768, 511);
    s.spawn(Material::Adamantite, 0, 0);
    const auto grain = grid.at(768, 511);
    for (int i = 0; i < 100; ++i) s.step();
    if (!grid.sleeping(768, 511) || !grid.sleeping(0, 0)) {std::cerr<<"initial sleep\n";return 1;}
    s.eraseAt(767, 511);
    for (int i = 0; i < 5; ++i) s.step();
    if (grid.sleeping(768, 511) || grid.at(767, 511) != grain || !grid.sleeping(0, 0)) {std::cerr<<"edit wake\n";return 1;}
    s.setLiquidSearchDistance(64);
    s.step();
    if (grid.sleeping(0, 0)) {std::cerr<<"settings wake\n";return 1;}
    s.clear();
    for (int i = 0; i < 100; ++i) s.step();
    s.spawn(Material::Water, 1023, 1023);
    for (int i = 0; i < 8; ++i) s.step();
    if (grid.at(1023, 1023) || s.particleCount() != 1) {std::cerr<<"edge movement\n";return 1;}
    sim::Simulation large(10240, 10240);
    large.clear();
    large.spawn(Material::Adamantite, 10239, 10239);
    if (large.allocatedChunkCount() >= 256 || large.spawn(Material::Sand, 10240, 10239)) {std::cerr<<"large spawn\n";return 1;}
    for (int i = 0; i < 100; ++i) large.step();
    if (!large.planetoid().grid.sleeping(10239, 10239)) {std::cerr<<"large sleep\n";return 1;}
    large.setPowderFriction(110);
    large.setPowderExitWeight(-1);
    large.setPowderSearchDistance(20);
    large.step();
    if (large.planetoid().grid.sleepingCount() || large.settings().powderFriction != 100 ||
        large.settings().powderExitWeight != 0 || large.settings().powderSearchDistance != 12) {std::cerr<<"settings reset\n";return 1;}
    large.setLiquidDelay(10);
    large.setLiquidSearchDistance(9);
    large.setPowderSwapInterval(1);
    large.restoreDefaults();
    if (large.settings() != sim::SimulationSettings{} || large.particleCount() != 1) {std::cerr<<"restore defaults\n";return 1;}
    std::cout << "Cross-chunk wake, settings change and large-world edits passed.\n";
}
