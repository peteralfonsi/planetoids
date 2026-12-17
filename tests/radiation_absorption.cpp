#include "Simulation.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
double capacity(Material m) { return properties(m).density*thermalProperties(m).specificHeat; }
int main() {
    // An energetic bundle passes through a line of near-saturated opaque
    // cells, depositing only the heat that fits, without reversing or losing
    // the remaining energy. It visits each crossed cell in the same tick.
    Simulation s(256,256); s.clearSpace(); s.setRadiationEnabled(false); s.setSeed(3);
    for(int x=101;x<=103;++x) {
        s.spawn(Material::Carbon,x,100); s.setTemperature(x,100,MaxTemperature-10);
    }
    s.spawnPhoton(100,100,4,0,500,5);
    const double original=s.photons()[0].energy();
    s.advanceRadiation();
    if(s.photons().size()!=1 || s.photons()[0].vx!=4 || s.photons()[0].x<104) return 1;
    double gained=0;
    for(int x=101;x<=103;++x) {
        auto* p=s.particles().get(s.planetoid().grid.at(x,100));
        if(p->temperature!=MaxTemperature) return 2;
        gained+=(p->temperature-(MaxTemperature-10))*capacity(p->material);
    }
    if(std::abs(original-gained-s.photons()[0].energy())>1e-5) return 3;
    // Test each optical outcome against molten glass. Transmission and
    // scattering preserve both temperature and photon energy; partial
    // absorption reduces energy by exactly the actual heat gain.
    int transmitted=0,scattered=0,absorbed=0;
    for(int seed=1;seed<=400;++seed) {
        Simulation glass(256,256); glass.clearSpace(); glass.setRadiationEnabled(false); glass.setSeed(seed);
        glass.spawn(Material::MoltenGlass,101,100);
        glass.setTemperature(101,100,MaxTemperature-1);
        glass.spawnPhoton(100,100,2,0,500,10);
        const double before=glass.photons()[0].energy();
        glass.advanceRadiation();
        auto* matter=glass.particles().get(glass.planetoid().grid.at(101,100));
        if(glass.photons().size()!=1) return 4;
        const auto& photon=glass.photons()[0];
        const double heat=(matter->temperature-(MaxTemperature-1))*capacity(matter->material);
        if(std::abs(before-photon.energy()-heat)>1e-5) return 5;
        if(heat>0) {
            ++absorbed;
            if(photon.vx!=2 || photon.x<102 || matter->temperature!=MaxTemperature) return 6;
        } else if(photon.vx==2 && photon.vy==0) ++transmitted;
        else ++scattered;
    }
    if(!transmitted || !scattered || !absorbed) return 7;
    // Absorption into a fully saturated cell leaves energy and direction
    // unchanged, instead of bouncing a photon forever inside the material.
    Simulation saturated(256,256); saturated.clearSpace(); saturated.setRadiationEnabled(false);
    saturated.spawn(Material::Carbon,101,100); saturated.setTemperature(101,100,MaxTemperature);
    saturated.spawnPhoton(100,100,2,0,500,5); saturated.advanceRadiation();
    if(saturated.photons().size()!=1 || saturated.photons()[0].vx!=2 ||
       saturated.photons()[0].x<102 || std::abs(saturated.photons()[0].energy()-100)>1e-8) return 8;
    // Every existing material has a nonzero absorption chance.
    for(int id=MinMaterialId;id<MaterialCount;++id) {
        if(id==0) continue;
        const auto optical=opticalProperties(static_cast<Material>(id));
        if(optical.transmission<0 || optical.scattering<0 ||
           optical.transmission+optical.scattering>=1) return 9;
    }
    // A high-energy photon traversing a molten-glass volume conserves the
    // total of photon and thermal energy and is not trapped by reversals.
    bool exercised=false;
    for(int seed=1;seed<=30 && !exercised;++seed) {
        Simulation slab(256,256); slab.clearSpace(); slab.setRadiationEnabled(false); slab.setSeed(seed);
        for(int y=96;y<=104;++y) for(int x=121;x<=130;++x) {
            slab.spawn(Material::MoltenGlass,x,y); slab.setTemperature(x,y,MaxTemperature-5);
        }
        slab.spawnPhoton(120,100,2,0,.01,1);
        const double incoming=slab.photons()[0].energy();
        for(int i=0;i<25;++i) slab.advanceRadiation();
        if(slab.photons().size()!=1) return 10;
        const auto& light=slab.photons()[0];
        double totalHeat=0;
        for(int y=96;y<=104;++y) for(int x=121;x<=130;++x) {
            const auto* cell=slab.particles().get(slab.planetoid().grid.at(x,y));
            totalHeat+=(cell->temperature-(MaxTemperature-5))*capacity(cell->material);
        }
        if(std::abs(incoming-totalHeat-light.energy())>1e-5) return 11;
        if(totalHeat>0 && (light.x<121 || light.x>=131 || light.y<96 || light.y>=105)) exercised=true;
    }
    if(!exercised) return 12;
    std::cout << "radiation absorption checks passed\n";
}
