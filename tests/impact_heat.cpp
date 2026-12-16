#include "Simulation.hpp"
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

static double contact(int speed, int strength=6000, bool sameGrid=false, bool dust=false, int ticks=1) {
    Simulation s(256,256);
    s.clear();
    s.setRails({{{70,128},{70,128},0,80,.01f},{{100,128},{100,128},0,80,.01f}});
    s.setRadiationEnabled(false);
    s.setHeatConductivityScale(0);
    s.setImpactHeating(strength);
    CHECK(s.spawn(Material::Sand,84,128));
    CHECK(s.spawn(Material::Sand,85,128));
    auto& world=s.planetoid().grid;
    auto a=world.at(84,128),b=world.at(85,128);
    world.transfer(*s.particles().get(a),a,0);
    world.transfer(*s.particles().get(b),b,dust ? -1 : sameGrid ? 0 : 1);
    auto& grid=s.planetoid().field.grids[0];
    grid.customVelocity=true;
    grid.velocity={speed,0};
    for(int t=0;t<ticks;++t) s.step();
    return s.particles().get(a)->temperature-AmbientTemperature;
}

int main() {
    const double slow=contact(100), fast=contact(200);
    CHECK(slow>0 && std::abs(fast/slow-4)<.01); // kinetic energy ~ v²
    CHECK(contact(-200)==0); // separating surfaces
    CHECK(contact(200,0)==0); // disabled
    CHECK(contact(200,6000,true)==0); // one grid
    CHECK(contact(200,6000,false,true)==0); // a loose falling grain
    CHECK(contact(100,6000,false,false,3)>2.9*slow); // sustained pressure

    Simulation s(256,256);
    s.clear();
    s.setRails({{{70,128},{70,128},0,80,.01f},{{100,128},{100,128},0,80,.01f}});
    s.setRadiationEnabled(false);
    s.setHeatConductivityScale(0);
    CHECK(s.spawn(Material::Sand,84,128) && s.spawn(Material::Sand,85,128));
    auto& w=s.planetoid().grid;
    auto a=w.at(84,128), b=w.at(85,128);
    w.transfer(*s.particles().get(a),a,0);
    w.transfer(*s.particles().get(b),b,1);
    CHECK(s.setTemperature(84,128,1699));
    auto& g=s.planetoid().field.grids[0];
    g.customVelocity=true; g.velocity={200,0};
    s.step();
    CHECK(s.particles().get(a)->material==Material::MoltenGlass); // same tick
    CHECK(s.thermalRevision()>0);

    Simulation frozen(256,256);
    frozen.clear();
    frozen.setRails({{{70,128},{70,128},0,80,.01f},{{100,128},{100,128},0,80,.01f}});
    frozen.setRadiationEnabled(false); frozen.setHeatConductivityScale(0);
    CHECK(frozen.spawn(Material::Cryolite,84,128) && frozen.spawn(Material::Sand,85,128));
    auto& fw=frozen.planetoid().grid;
    auto cold=fw.at(84,128),warm=fw.at(85,128);
    fw.transfer(*frozen.particles().get(cold),cold,0);
    fw.transfer(*frozen.particles().get(warm),warm,1);
    auto& fg=frozen.planetoid().field.grids[0];
    fg.customVelocity=true; fg.velocity={800,0};
    frozen.step();
    CHECK(frozen.particles().get(cold)->temperature==MinTemperature);
    CHECK(frozen.particles().get(warm)->temperature>AmbientTemperature);

    // Exercise real natural body discovery, ownership, and transport as well
    // as the isolated interface checks above.
    Simulation orbit(1024,1024);
    orbit.seedOrbit();
    orbit.setRadiationEnabled(false);
    orbit.setHeatConductivityScale(0);
    orbit.setDriftPercent(0);
    auto& sources=orbit.planetoid().field.grids;
    CHECK(sources.size()==2);
    sources[0].impulse={.8f,0}; sources[1].impulse={-.8f,0};
    bool heated=false;
    for(int tick=0;tick<240 && !heated;++tick) {
        orbit.step();
        for(auto handle:orbit.particles().activeHandles()) {
            const auto* p=orbit.particles().get(handle);
            if(p && p->temperature>AmbientTemperature+1) { heated=true; break; }
        }
    }
    CHECK(heated);
    int hottest=0, meltedClay=0;
    for(int tick=0;tick<35;++tick) {
        orbit.step();
        for(auto handle:orbit.particles().activeHandles()) {
            const auto* p=orbit.particles().get(handle);
            if(p && p->material==Material::MoltenClay) ++meltedClay;
            if(p) hottest=std::max(hottest,int(p->temperature));
        }
    }
    CHECK(meltedClay>0 && hottest>1700); // the default can melt a local impact
    std::cout << "Impact heating checks passed\n";
}
