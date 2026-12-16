#include "Simulation.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
int main() {
    Simulation s(512,512); s.clearSpace(); s.setRadiationEnabled(false);
    if(!s.spawn(Material::Olivine,100,100) || !s.spawn(Material::Iron,101,100) || !s.spawn(Material::Water,103,100)) return 1;
    const auto a=s.planetoid().grid.at(100,100),b=s.planetoid().grid.at(101,100),c=s.planetoid().grid.at(103,100);
    const double massA=s.particleMass(a),massB=s.particleMass(b),massC=s.particleMass(c);
    s.setTemperature(100,100,2500); s.setTemperature(101,100,3000); s.setTemperature(103,100,-10); s.updatePhases();
    auto* pa=s.particles().get(a); auto* pb=s.particles().get(b); auto* pc=s.particles().get(c);
    if(pa->material!=Material::Lava || pb->material!=Material::MoltenIron || pc->material!=Material::Ice) return 2;
    if(s.particleMass(a)!=massA || s.particleMass(b)!=massB || s.particleMass(c)!=massC) return 3;
    if(properties(pa->material).density>=properties(Material::Olivine).density ||
       properties(pb->material).density>=properties(Material::Iron).density) return 4;
    const auto energy=[&] {return pa->temperature*heatCapacity(*pa)+pb->temperature*heatCapacity(*pb);};
    const double before=energy();
    for(int i=0;i<2000;++i) s.conductHeat();
    if(std::abs(energy()-before)>.2 || std::abs(pa->temperature-pb->temperature)>.1) return 5;
    // Photon absorption also uses the particle's conserved mass.
    s.clearSpace(); s.spawn(Material::Olivine,100,100);
    const auto h=s.planetoid().grid.at(100,100);
    s.setTemperature(100,100,2000); s.updatePhases();
    auto* lava=s.particles().get(h); if(lava->material!=Material::Lava) return 6;
    s.spawnPhoton(99,100,1,0,500,10); const double photonEnergy=s.photons()[0].energy();
    const double oldTemperature=lava->temperature,expected=photonEnergy/heatCapacity(*lava);
    s.advanceRadiation();
    if(!s.photons().empty() || std::abs(lava->temperature-oldTemperature-expected)>.002) return 7;
    s.eraseAt(100,100); s.spawn(Material::Water,100,100);
    if(std::abs(s.particleMass(s.planetoid().grid.at(100,100))-1)>.0001) return 8;
    std::cout << "phase mass and heat accounting passed\n";
}
