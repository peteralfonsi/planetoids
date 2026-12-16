#include "Simulation.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
int main() {
    Simulation s(512,512); s.clearSpace(); s.setHeatConductivityScale(0);
    auto check=[&](int x,Material m) { auto* p=s.particles().get(s.planetoid().grid.at(x,100)); return p && p->material==m; };
    auto set=[&](int x,float t) { if(!s.setTemperature(x,100,t)) std::abort(); s.updatePhases(); };
    for(auto [x,m]: {std::pair{100,Material::Water},{110,Material::Sand},{120,Material::Soil},{130,Material::Olivine},{140,Material::Basalt},{150,Material::Adamantite}})
        if(!s.spawn(m,x,100)) return 1;
    auto ice=s.planetoid().grid.at(100,100);
    set(100,-1); if(!check(100,Material::Ice) || s.planetoid().grid.at(100,100)!=ice) return 2;
    set(100,1); if(!check(100,Material::Water)) return 3;
    set(110,1800); if(!check(110,Material::MoltenGlass)) return 4;
    set(110,1300); if(!check(110,Material::Glass)) return 5;
    set(120,301); if(!check(120,Material::Carbon)) return 6;
    set(120,20); if(!check(120,Material::Carbon)) return 7;
    set(130,2000); if(!check(130,Material::Lava)) return 8;
    auto* lava=s.particles().get(s.planetoid().grid.at(130,100));
    if(lava->phaseOrigin!=Material::Olivine) return 9;
    set(130,1890); if(!check(130,Material::Obsidian)) return 10;
    set(140,1300); if(!check(140,Material::Lava)) return 11;
    set(140,1220); for(int i=0;i<100;++i) s.updatePhases();
    set(140,1190); if(!check(140,Material::Basalt)) return 12;
    set(150,MaxTemperature); if(!check(150,Material::Adamantite)) return 13;
    s.clearSpace();
    if(!s.spawn(Material::Lava,100,100)) return 14;
    if(s.particles().get(s.planetoid().grid.at(100,100))->temperature<=1200) return 15;
    s.updatePhases(); if(!check(100,Material::Lava)) return 16;
    // A sleeping pinned-material chunk must wake when its contents melt.
    s.clear();
    for(int y=250;y<=252;++y) for(int x=299;x<=301;++x)
        if(x!=300 || y!=251) s.spawn(Material::Adamantite,x,y);
    s.spawn(Material::Iron,300,251);
    for(int i=0;i<110;++i) s.step();
    if(!s.planetoid().grid.sleeping(300,251)) return 17;
    s.setTemperature(300,251,1600);
    s.step();
    if(s.planetoid().grid.sleeping(300,251) || !check(300,Material::MoltenIron)) {
        const auto* p=s.particles().get(s.planetoid().grid.at(300,251));
        if(!p || p->material!=Material::MoltenIron || s.planetoid().grid.sleeping(300,251)) return 18;
    }
    if(materialId(Material::MoltenIron)>=0 || materialId(Material::FrozenOil)>=0 || materialId(Material::Lava)<=0) return 19;
    s.clearSpace();
    if(!s.spawn(Material::Lava,100,100,1,Material::Olivine)) return 20;
    auto* dispensed=s.particles().get(s.planetoid().grid.at(100,100));
    if(dispensed->phaseOrigin!=Material::Olivine || dispensed->temperature<=thermalProperties(Material::Olivine).heatPoint) return 21;
    std::cout << "Phase transitions and provenance passed.\n";
}
