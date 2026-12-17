#include "Simulation.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
int main() {
    Simulation s(256,256);
    s.clearSpace();
    s.spawn(Material::Adamantite,100,100);
    s.spawn(Material::Gold,101,100);
    auto a=s.planetoid().grid.at(100,100),b=s.planetoid().grid.at(101,100);
    s.setTemperature(100,100,200);
    s.setTemperature(101,100,-100);
    auto energy=[&](ParticleHandle h) { auto* p=s.particles().get(h); return double(p->temperature)*properties(p->material).density*thermalProperties(p->material).specificHeat; };
    const double before=energy(a)+energy(b);
    s.setHeatConductivityScale(.005);
    for(int i=0;i<3000;++i) s.conductHeat();
    auto* pa=s.particles().get(a); auto* pb=s.particles().get(b);
    if(std::abs(energy(a)+energy(b)-before)>.01 || std::abs(pa->temperature-pb->temperature)>.01) return 1;
    s.setTemperature(100,100,100000);
    s.setTemperature(101,100,-100000);
    if(pa->temperature!=MaxTemperature || pb->temperature!=MinTemperature) return 1;
    s.setHeatConductivityScale(0);
    s.conductHeat();
    if(pa->temperature!=MaxTemperature || pb->temperature!=MinTemperature) return 1;
    s.setHeatConductivityScale(.005);
    for(int i=0;i<100;++i) s.conductHeat();
    if(pa->temperature<MinTemperature || pa->temperature>MaxTemperature || pb->temperature<MinTemperature || pb->temperature>MaxTemperature) return 1;
    s.eraseAt(101,100);
    s.spawn(Material::Water,102,100);
    auto c=s.planetoid().grid.at(102,100);
    s.setTemperature(102,100,20);
    for(int i=0;i<10;++i) s.conductHeat();
    if(s.particles().get(c)->temperature!=20) return 1;
    s.spawn(Material::Water,101,100);
    s.setTemperature(100,100,100);
    for(int i=0;i<300;++i) s.conductHeat();
    if(s.particles().get(c)->temperature<=20) return 1;
    Simulation cryo(256,256);
    cryo.clearSpace(); cryo.setRadiationEnabled(false);
    cryo.spawn(Material::Cryolite,100,100);
    cryo.spawn(Material::Water,101,100);
    cryo.spawn(Material::Sand,99,100);
    const auto cold=cryo.planetoid().grid.at(100,100);
    const auto water=cryo.planetoid().grid.at(101,100);
    const auto sand=cryo.planetoid().grid.at(99,100);
    if(cryo.particles().get(cold)->temperature!=MinTemperature) return 1;
    cryo.setTemperature(100,100,9000);
    cryo.addHeat(100,100,1000);
    if(cryo.particles().get(cold)->temperature!=MinTemperature) return 1;
    for(int i=0;i<100;++i) cryo.conductHeat();
    if(cryo.particles().get(cold)->temperature!=MinTemperature ||
       cryo.particles().get(water)->temperature>=0 || cryo.particles().get(sand)->temperature>=0) return 1;
    cryo.updatePhases();
    if(cryo.particles().get(water)->material!=Material::Ice) return 1;
    // Even after extended cooling, new heat keeps flowing into the sink.
    cryo.setTemperature(99,100,1000);
    cryo.conductHeat();
    if(cryo.particles().get(sand)->temperature>=1000 || cryo.particles().get(cold)->temperature!=MinTemperature) return 1;
    Simulation photonSink(256,256);
    photonSink.clearSpace(); photonSink.setRadiationEnabled(false);
    photonSink.spawn(Material::Cryolite,100,100);
    const auto sink=photonSink.planetoid().grid.at(100,100);
    if(!photonSink.spawnPhoton(99,100,2,0,.01,1000)) return 1;
    photonSink.advanceRadiation();
    if(!photonSink.photons().empty() || photonSink.particles().get(sink)->temperature!=MinTemperature) return 1;
    // Multiple fixed sinks cool a larger body gradually through conduction.
    Simulation pool(256,256);
    pool.clearSpace(); pool.setRadiationEnabled(false);
    for(int y=90;y<=110;++y) for(int x=90;x<=110;++x)
        pool.spawn(y==100 && (x==98 || x==100 || x==102) ? Material::Cryolite : Material::Water,x,y);
    for(int i=0;i<2000;++i) pool.conductHeat();
    pool.updatePhases();
    int frozen=0;
    for(auto h:pool.particles().activeHandles()) {
        const auto* p=pool.particles().get(h);
        if(p->material==Material::Ice) ++frozen;
        if(p->material==Material::Cryolite && p->temperature!=MinTemperature) return 1;
    }
    if(frozen<10 || frozen>=438) return 1;
    Simulation scheduled(256,256);
    scheduled.clearSpace(); scheduled.setRadiationEnabled(false);
    scheduled.spawn(Material::Cryolite,128,128);
    for(int y=127;y<=129;++y) for(int x=127;x<=129;++x)
        if(x!=128 || y!=128) scheduled.spawn(Material::Adamantite,x,y);
    const auto scheduledSink=scheduled.planetoid().grid.at(128,128);
    const auto neighbor=scheduled.planetoid().grid.at(129,128);
    for(int i=0;i<10;++i) scheduled.step();
    if(scheduled.particles().get(scheduledSink)->temperature!=MinTemperature ||
       scheduled.particles().get(neighbor)->temperature>=AmbientTemperature) return 1;

    // Calorite: radiogenic heat-source counterpart to Cryolite. Cooled Calorite
    // gently self-heats back toward 1600 C and melts adjacent Ice without melting itself.
    Simulation cal(256,256);
    cal.clearSpace(); cal.setRadiationEnabled(false);
    cal.spawn(Material::Calorite,128,128);
    cal.spawn(Material::Ice,129,128);
    const auto calH=cal.planetoid().grid.at(128,128);
    const auto iceH=cal.planetoid().grid.at(129,128);
    cal.setTemperature(128,128,20.f);
    for(int i=0;i<40;++i) cal.step();
    const auto iceMat=cal.particles().get(iceH)->material;
    if(cal.particles().get(calH)->material!=Material::Calorite ||
       cal.particles().get(calH)->temperature<=100.f ||
       (iceMat!=Material::Water && iceMat!=Material::Steam)) return 1;

    std::cout << "Thermal conservation, limits, isolation and conduction passed.\n";
}
