#include "Simulation.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
int main() {
    Simulation s(256,256); s.clearSpace(); s.setRadiationEnabled(false); s.setSeed(123);
    if(!s.spawn(Material::Carbon,105,100)) return 1;
    if(!s.spawnPhoton(100,100,8,0,500,2)) return 2;
    if(!s.spawnPhoton(100,100,8,0,500,2) || s.photonCountAt(100,100)!=2) return 3;
    const double before=s.particles().get(s.planetoid().grid.at(105,100))->temperature;
    s.advanceRadiation();
    if(!s.photons().empty()) return 4;
    const auto* carbon=s.particles().get(s.planetoid().grid.at(105,100));
    const double expected=80.0/(properties(Material::Carbon).density*thermalProperties(Material::Carbon).specificHeat);
    if(std::abs(carbon->temperature-before-expected)>.0001) return 5;
    if(!s.spawnPhoton(105,100,0,2,550)) return 6; // radiation may share a matter cell
    s.advanceRadiation();
    if(s.photons().size()!=1 || std::abs(s.photons()[0].y-102.5)>.001) return 7;
    if(!s.photonAt(105,102) || !s.erasePhotonAt(105,102) || s.photonAt(105,102)) return 19;
    // Packets cross one another and can finish in the very same cell.
    s.clearSpace();
    if(!s.spawnPhoton(100,100,1,0,500) || !s.spawnPhoton(102,100,-1,0,600)) return 20;
    s.advanceRadiation();
    if(s.photonCountAt(101,100)!=2) return 21;
    if(!s.erasePhotonAt(101,100) || s.photonCountAt(101,100)!=1) return 22;
    s.advanceRadiation();
    if(s.photons().size()!=1 || s.photonCountAt(101,100)!=0) return 23;
    s.clearSpace();
    if(!s.photons().empty()) return 8;
    if(!s.spawn(Material::Carbon,120,120)) return 9;
    s.setTemperature(120,120,9000);
    s.setRadiationStrength(10000); s.setPacketEnergyMilli(50); s.setRadiationEnabled(true);
    const double old=s.particles().get(s.planetoid().grid.at(120,120))->temperature;
    for(int i=0;i<20 && s.photons().empty();++i) s.advanceRadiation();
    if(s.photons().empty()) return 10;
    if(s.particles().get(s.planetoid().grid.at(120,120))->temperature>=old) return 11;
    for(const auto& p:s.photons()) if(!(p.wavelength>0 && p.energy()>0)) return 12;
    // A hot, completely enclosed cell has nowhere to emit.
    Simulation enclosed(256,256); enclosed.clearSpace(); enclosed.setSeed(7);
    for(int y=119;y<=121;++y) for(int x=119;x<=121;++x)
        enclosed.spawn(Material::Carbon,x,y);
    enclosed.setTemperature(120,120,9000); enclosed.setRadiationStrength(10000); enclosed.setPacketEnergyMilli(50);
    const auto* middle=enclosed.particles().get(enclosed.planetoid().grid.at(120,120));
    const float middleTemp=middle->temperature;
    enclosed.advanceRadiation();
    if(middle->temperature!=middleTemp) return 13;
    // A newly emitted packet carries the energy removed from the source.
    Simulation emission(256,256); emission.clearSpace(); emission.setSeed(5);
    emission.spawn(Material::Carbon,120,120); emission.setTemperature(120,120,9000);
    emission.setRadiationStrength(10000); emission.setPacketEnergyMilli(50);
    const auto* hot=emission.particles().get(emission.planetoid().grid.at(120,120));
    const float hotBefore=hot->temperature;
    emission.advanceRadiation();
    if(emission.photons().size()!=1) return 14;
    const double lost=(hotBefore-hot->temperature)*properties(Material::Carbon).density*thermalProperties(Material::Carbon).specificHeat;
    if(std::abs(lost-emission.photons()[0].energy())>1e-5) return 15;
    // A transparent layer can transmit; a farther opaque cell absorbs the
    // very same high-speed packet on that tick, rather than tunnelling.
    bool transmitted=false,scattered=false;
    for(int seed=1;seed<=100 && !(transmitted && scattered);++seed) {
        Simulation ray(256,256); ray.clearSpace(); ray.setRadiationEnabled(false); ray.setSeed(seed);
        ray.spawn(Material::Water,103,100); ray.spawn(Material::Carbon,106,100);
        ray.spawnPhoton(100,100,8,0,550); ray.advanceRadiation();
        if(ray.photons().empty() && ray.particles().get(ray.planetoid().grid.at(106,100))->temperature>20) transmitted=true;
        Simulation mirror(256,256); mirror.clearSpace(); mirror.setRadiationEnabled(false); mirror.setSeed(seed);
        mirror.spawn(Material::Adamantite,103,100); mirror.spawnPhoton(100,100,8,0,550); mirror.advanceRadiation();
        if(!mirror.photons().empty()) {
            const auto& q=mirror.photons()[0];
            if(std::abs(std::hypot(q.vx,q.vy)-8)>1e-8) return 16;
            scattered=true;
        }
    }
    if(!transmitted || !scattered) return 17;
    // At a fixed temperature the dimensionless mean photon energy should
    // approach 2.701 kT for a blackbody photon-number spectrum.
    Simulation spectrum(256,256); spectrum.clearSpace(); spectrum.setSeed(88);
    spectrum.setRadiationStrength(10000); spectrum.setPacketEnergyMilli(50);
    double sumX=0; int samples=0;
    for(int i=0;i<1200;++i) {
        spectrum.clearSpace(); spectrum.spawn(Material::Carbon,120,120);
        spectrum.setTemperature(120,120,9000); spectrum.advanceRadiation();
        if(spectrum.photons().empty()) continue;
        sumX+=1.438776877e7/(spectrum.photons()[0].wavelength*(9000.-MinTemperature));
        ++samples;
    }
    if(samples<1100 || std::abs(sumX/samples-2.701178)>.20) return 18;
    // Increasing sigma and mean packet energy together preserves emission
    // probability while increasing transferred energy by the same factor.
    Simulation weak(256,256),strong(256,256);
    weak.clearSpace(); strong.clearSpace(); weak.setSeed(4242); strong.setSeed(4242);
    weak.setRadiationStrength(100); weak.setPacketEnergyMilli(50);
    strong.setRadiationStrength(100000); strong.setPacketEnergyMilli(50000);
    bool compared=false;
    for(int i=0;i<10000 && !compared;++i) {
        weak.clearSpace(); strong.clearSpace();
        weak.spawn(Material::Carbon,120,120); strong.spawn(Material::Carbon,120,120);
        weak.setTemperature(120,120,1500); strong.setTemperature(120,120,1500);
        weak.advanceRadiation(); strong.advanceRadiation();
        if(weak.photons().size()!=strong.photons().size()) return 24;
        if(!weak.photons().empty()) {
            if(std::abs(strong.photons()[0].energy()/weak.photons()[0].energy()-1000)>2) return 25;
            compared=true;
        }
    }
    if(!compared) return 26;
    // A hot emitter actually warms a nearby body through transported packets.
    Simulation exchange(256,256); exchange.clearSpace(); exchange.setSeed(73);
    for(int y=100;y<=120;++y) {
        exchange.spawn(Material::Carbon,80,y);
        exchange.setTemperature(80,y,4000);
    }
    for(int y=90;y<=130;++y) exchange.spawn(Material::Carbon,90,y);
    for(int i=0;i<100;++i) exchange.advanceRadiation();
    double warmest=20;
    for(int y=90;y<=130;++y) {
        const auto* target=exchange.particles().get(exchange.planetoid().grid.at(90,y));
        warmest=std::max(warmest,double(target->temperature));
    }
    if(warmest<=20.1) return 27;
    // At the global packet cap, emitters on both sides can obtain newly
    // available slots instead of the pool's first emitter always winning.
    bool leftWon=false,rightWon=false;
    for(unsigned seed=1;seed<=12 && !(leftWon && rightWon);++seed) {
        Simulation capped(256,256); capped.clearSpace(); capped.setSeed(seed);
        capped.setRadiationStrength(2000000); capped.setPacketEnergyMilli(1);
        capped.spawn(Material::Carbon,100,100); capped.spawn(Material::Carbon,150,100);
        capped.setTemperature(100,100,9000); capped.setTemperature(150,100,9000);
        for(std::size_t i=0;i<Simulation::MaxPhotonPixels-1;++i)
            if(!capped.spawnPhoton(10+int(i%80),10+int((i/80)%80),1,0,550)) return 28;
        capped.advanceRadiation();
        if(capped.photons().size()!=Simulation::MaxPhotonPixels || capped.spawnPhoton(2,2,1,0,550)) return 29;
        leftWon |= capped.particles().get(capped.planetoid().grid.at(100,100))->temperature<9000;
        rightWon |= capped.particles().get(capped.planetoid().grid.at(150,100))->temperature<9000;
    }
    if(!leftWon || !rightWon) return 30;
    std::cout << "radiation checks passed\n";
}
