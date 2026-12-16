#include "Brush.hpp"
#include <cmath>
int main() {
    // Exactly 5,000 cells wide is allowed; beyond it, tools and erase still work.
    if(!ui::Brush::allowedAtZoom(1000,.2f,false,false) ||
       ui::Brush::allowedAtZoom(1001,.2f,false,false) ||
       !ui::Brush::allowedAtZoom(1001,.2f,true,false) ||
       !ui::Brush::allowedAtZoom(1001,.2f,false,true)) return 6;
    sim::Simulation world(256,256); world.clearSpace(); world.setRadiationEnabled(false);
    for(int x=100;x<=110;++x) if(!world.spawn(sim::Material::Carbon,x,100)) return 1;
    ui::Brush brush;
    brush.stroke(world,sim::Material::Sand,false,100,100,1,false,{},false,true,500);
    brush.stroke(world,sim::Material::Sand,false,110,100,1,false,{},false,true,500);
    for(int x=100;x<=110;++x) {
        auto* p=world.particles().get(world.planetoid().grid.at(x,100));
        if(!p || p->material!=sim::Material::Carbon || p->temperature!=500) return 2;
    }
    brush.reset();
    world.setPhotonWavelength(3500);
    brush.stroke(world,sim::Material::Sand,false,100,100,1,false,{},true,false,20,30);
    const auto* photon=world.photonAt(100,100);
    if(!photon || photon->wavelength!=3500 || photon->weight!=30) return 3;
    if(!world.particles().get(world.planetoid().grid.at(100,100))) return 4;
    const double expectedRise=photon->energy()/sim::thermalProperties(sim::Material::Water).specificHeat;
    if(std::abs(photon->waterTemperatureRise()-expectedRise)>1e-10) return 7;
    brush.reset();
    brush.stroke(world,sim::Material::Sand,true,100,100,1,false,{},true);
    if(world.photonAt(100,100) || !world.particles().get(world.planetoid().grid.at(100,100))) return 5;
    world.setPhotonWavelength(.001234567);
    brush.reset();
    brush.stroke(world,sim::Material::Sand,false,100,100,1,false,{},true,false,20,1);
    photon=world.photonAt(100,100);
    if(!photon || std::abs(photon->wavelength-.001234567)>1e-12 ||
       std::abs(photon->waterTemperatureRise()-photon->energy()/sim::thermalProperties(sim::Material::Water).specificHeat)>1e-6) return 8;
}
