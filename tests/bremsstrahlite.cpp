#include "Simulation.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
int main() {
    Simulation s(256,256); s.clearSpace(); s.setSeed(317); s.setRadiationEnabled(false);
    if(s.bremsstrahliteWeight()!=1) return 11;
    s.setBremsstrahliteWeight(33);
    if(!s.spawn(Material::Bremsstrahlite,128,128)) return 1;
    const auto handle=s.planetoid().grid.at(128,128);
    auto* particle=s.particles().get(handle);
    if(!particle || particle->aux0<40 || particle->aux0>120 || particle->countdown<100 || particle->countdown>300) return 2;
    particle->countdown=600; // Extend the lifetime for the spectrum sample.
    int last=0,emissions=0; double sum=0; int gamma=0,xray=0,uv=0;
    for(int tick=1;emissions<600 && tick<80000;++tick) {
        s.advanceRadiation();
        if(s.photons().empty()) continue;
        if(s.photons().size()!=1 || tick-last<40 || tick-last>120) return 3;
        const auto& p=s.photons()[0];
        if(p.wavelength<.005 || p.wavelength>380 || p.weight!=(p.wavelength>=10 ? 264 : 33)) return 4;
        const double normalized=std::log(p.wavelength/.005)/std::log(380./.005);
        sum+=normalized;
        if(p.wavelength<.01) ++gamma; else if(p.wavelength<10) ++xray; else ++uv;
        if(particle->temperature!=AmbientTemperature || particle->countdown!=599-emissions) return 5;
        s.erasePhotonAt(int(std::floor(p.x)),int(std::floor(p.y)));
        last=tick; ++emissions;
    }
    if(emissions!=600 || particle->countdown!=0 || std::abs(sum/emissions-.5)>.04) return 6;
    const auto revision=s.visualRevision();
    for(int i=0;i<240;++i) s.advanceRadiation();
    if(!s.photons().empty() || particle->countdown!=0 || s.visualRevision()!=revision) return 12;
    if(std::abs(gamma/double(emissions)-.0617)>.04 || std::abs(xray/double(emissions)-.6147)>.07 || std::abs(uv/double(emissions)-.3237)>.07) return 10;
    s.setTemperature(128,128,MaxTemperature); s.updatePhases();
    if(s.particles().get(handle)->material!=Material::Bremsstrahlite) return 7;
    s.eraseAt(128,128);
    if(!s.spawn(Material::Bremsstrahlite,128,128)) return 8;
    const auto* replacement=s.particles().get(s.planetoid().grid.at(128,128));
    if(!replacement || replacement->aux0<40 || replacement->aux0>120 || replacement->countdown<100 || replacement->countdown>300) return 9;
    // A blackbody emission consumes the same countdown; exhausted grains no
    // longer emit even while hot and blackbody radiation is enabled.
    Simulation thermal(256,256); thermal.clearSpace(); thermal.setSeed(29);
    thermal.spawn(Material::Bremsstrahlite,128,128);
    auto* hot=thermal.particles().get(thermal.planetoid().grid.at(128,128));
    hot->countdown=1; hot->aux0=120;
    thermal.setTemperature(128,128,9000); thermal.setRadiationStrength(2000000); thermal.setPacketEnergyMilli(1);
    thermal.advanceRadiation();
    if(hot->countdown!=0 || thermal.photons().size()!=1 || thermal.visualRevision()!=1) return 13;
    const auto photon=thermal.photons()[0];
    thermal.erasePhotonAt(int(std::floor(photon.x)),int(std::floor(photon.y)));
    for(int i=0;i<240;++i) thermal.advanceRadiation();
    if(!thermal.photons().empty() || hot->countdown!=0) return 14;
    // A full radiation grid delays the event without spending a countdown.
    Simulation full(256,256); full.clearSpace(); full.setRadiationEnabled(false);
    full.spawn(Material::Bremsstrahlite,128,128);
    auto* pending=full.particles().get(full.planetoid().grid.at(128,128));
    pending->countdown=1; pending->aux0=1;
    for(std::size_t i=0;i<Simulation::MaxPhotonPixels;++i)
        if(!full.spawnPhoton(10+int(i%80),10+int((i/80)%80),1,0,550)) return 15;
    full.advanceRadiation();
    if(pending->countdown!=1 || pending->aux0!=0) return 16;
    if(!full.erasePhotonAt(11,10)) return 17;
    full.advanceRadiation();
    if(pending->countdown!=0 || full.visualRevision()!=1) return 18;
    std::cout << "radioactive timer and spectrum checks passed\n";
}
