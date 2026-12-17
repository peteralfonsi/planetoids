#include "Simulation.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
int main() {
    // A heat edge across a chunk boundary is owned once and receives five
    // ticks of transfer. Equal masses let us compare against per-tick updates.
    Simulation a(256,256),b(256,256);
    for(auto* s:{&a,&b}) {
        s->clearSpace();
        s->spawn(Material::Adamantite,63,100);
        s->spawn(Material::Adamantite,64,100);
        s->setTemperature(63,100,500);
        s->setTemperature(64,100,0);
    }
    a.setHeatInterval(1); b.setHeatInterval(5);
    for(int i=0;i<5;++i) { a.step(); b.step(); }
    auto temp=[](Simulation& s,int x) { return s.particles().get(s.planetoid().grid.at(x,100))->temperature; };
    if(std::abs(temp(a,63)-temp(b,63))>.001 || std::abs(temp(a,64)-temp(b,64))>.001) return 1;
    if(std::abs(temp(b,63)+temp(b,64)-500)>.001) return 2;
    b.setHeatInterval(0); if(b.settings().heatInterval!=1) return 3;
    b.setHeatInterval(100); if(b.settings().heatInterval!=60) return 4;

    Simulation planet(512,512);
    planet.clearSpace(); planet.setDriftPercent(0);
    constexpr Material rocks[]={Material::Basalt,Material::Olivine,Material::Granite,Material::Sandstone,Material::Water};
    for(int y=-30;y<=30;++y) for(int x=-30;x<=30;++x)
        if(x*x+y*y<=900) planet.spawn(rocks[(std::abs(x/5)+std::abs(y/5))%5],256+x,256+y);
    const auto count=planet.particleCount();
    for(auto h:planet.particles().activeHandles()) {
        const auto* p=planet.particles().get(h);
        if(p) planet.setTemperature(p->x(),p->y(),2200);
    }
    planet.step();
    int molten=0;
    for(auto h:planet.particles().activeHandles()) {
        const auto* p=planet.particles().get(h);
        if(p && p->material==Material::Lava) ++molten;
    }
    if(molten<500 || planet.particleCount()!=count) return 5;
    for(auto h:planet.particles().activeHandles()) {
        const auto* p=planet.particles().get(h);
        if(p) planet.setTemperature(p->x(),p->y(),-10);
    }
    // Steam condenses to Water on the first tick, then Water freezes to Ice on the second.
    planet.step();
    planet.step();
    int frozen=0,ice=0;
    for(auto h:planet.particles().activeHandles()) {
        const auto* p=planet.particles().get(h);
        if(!p) continue;
        frozen+=p->material==Material::Obsidian;
        ice+=p->material==Material::Ice;
        if(!std::isfinite(p->temperature) || p->temperature<MinTemperature || p->temperature>MaxTemperature) return 6;
    }
    if(frozen<500 || ice<100 || planet.particleCount()!=count) return 7;
    // Live categories are exclusive and sum to the measured step.
    planet.setProfiling(true);
    planet.step();
    const auto& timings=planet.timings();
    double sum=0;
    for(double ms:timings.ms) { if(ms<0 || !std::isfinite(ms)) return 8; sum+=ms; }
    if(timings.total<=0 || std::abs(sum-timings.total)>.001 ||
       timings.ms[static_cast<std::size_t>(TimingCategory::Conduction)]<=0 ||
       timings.ms[static_cast<std::size_t>(TimingCategory::PhaseChanges)]<=0) return 9;
    planet.setProfiling(false);
    planet.step();
    if(planet.timings().total!=0) return 10;
    std::cout << "Staggered seam transfer, energy and planet phase changes passed.\n";
}
