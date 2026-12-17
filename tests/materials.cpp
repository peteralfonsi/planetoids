#include "Simulation.hpp"
#include "Movement.hpp"
#include <cmath>
#include <iostream>

using namespace sim;

int main() {
    Simulation anarWorld(512,512);
    anarWorld.seedCenter();
    const int cx=256,cy=256;
    const auto ordinary=movement::materialGravity(cx+30,cy,anarWorld.planetoid(),Material::Sand);
    const auto anar=movement::materialGravity(cx+30,cy,anarWorld.planetoid(),Material::Anar);
    if(ordinary.x>=0 || anar.x<=0 || std::abs(ordinary.potential+anar.potential)>0.001f) {std::cerr<<"field\n";return 1;}
    if(properties(Material::Anar).density<=0 || !repelledByGravity(Material::Anar)) {std::cerr<<"density\n";return 1;}
    if(!anarWorld.spawn(Material::Anar,cx+30,cy)) {std::cerr<<"spawn anar\n";return 1;}
    auto handle=anarWorld.planetoid().grid.at(cx+30,cy);
    for(int i=0;i<240;++i) anarWorld.step();
    const auto* grain=anarWorld.particles().get(handle);
    if(!grain || grain->x()<=cx+30 || grain->x()>=anarWorld.planetoid().grid.width()-2) {std::cerr<<"anar motion "<<(grain?grain->x():-1)<<"\n";return 1;}

    // Submerged pumice should rise outward through a water bed and remain in
    // the world with all handles accounted for.
    Simulation buoyancy(512,512);
    buoyancy.seedCenter();
    int pumiceCount=0;
    for(int y=cy-30;y<=cy+30;++y) for(int x=cx-30;x<=cx+30;++x) {
        const float r=std::hypot(x-cx,y-cy);
        if(r>10 && r<=30 && !buoyancy.spawn(Material::Water,x,y)) {std::cerr<<"water spawn\n";return 1;}
    }
    for(int y=cy-8;y<=cy+8;++y) for(int x=cx-8;x<=cx+8;++x) {
        if(std::hypot(x-cx,y-cy)>8 || (x==cx && y==cy)) continue;
        if(!buoyancy.spawn(Material::Pumice,x,y)) {std::cerr<<"pumice spawn\n";return 1;}
        ++pumiceCount;
    }
    double initialRadius=0;
    for(auto h:buoyancy.particles().activeHandles()) {
        const auto* p=buoyancy.particles().get(h);
        if(p->material==Material::Pumice) initialRadius+=std::hypot(p->x()+.5-cx,p->y()+.5-cy);
    }
    for(int i=0;i<900;++i) buoyancy.step();
    double finalRadius=0; int remaining=0;
    for(auto h:buoyancy.particles().activeHandles()) {
        const auto* p=buoyancy.particles().get(h);
        if(p->material==Material::Pumice) { finalRadius+=std::hypot(p->x()+.5-cx,p->y()+.5-cy); ++remaining; }
    }
    if(remaining!=pumiceCount || finalRadius/remaining<=initialRadius/pumiceCount+2.0) {std::cerr<<"buoyancy "<<remaining<<" radius "<<initialRadius/pumiceCount<<" -> "<<finalRadius/remaining<<"\n";return 1;}

    // Anar under a dense Steam layer must still drift outward through the gas.
    Simulation anarGas(512,512);
    anarGas.seedCenter();
    anarGas.setRadiationEnabled(false); anarGas.setHeatConductivityScale(0);
    for(int y=-6;y<=6;++y) for(int x=24;x<=52;++x)
        anarGas.spawn(Material::Steam, cx+x, cy+y);
    anarGas.eraseAt(cx+26, cy);
    if(!anarGas.spawn(Material::Anar, cx+26, cy)) return 2;
    const auto anarH = anarGas.planetoid().grid.at(cx+26, cy);
    for(int i=0;i<120;++i) anarGas.step();
    const auto* movedAnar = anarGas.particles().get(anarH);
    if(!movedAnar || movedAnar->x() <= cx + 36) {
        std::cerr << "anar through gas failed: x=" << (movedAnar ? movedAnar->x() : -1) << "\n";
        return 3;
    }
}
