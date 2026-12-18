#include "Simulation.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>
using namespace sim;
int main() {
    Simulation s(10240,10240);
    std::uint64_t moon=0;
    for (std::uint32_t seed = 1; seed <= 20 && !moon; ++seed) {
        s.setSeed(456); s.seedPlanetoids(seed);
        for(const auto& g:s.planetoid().field.grids) {
            int count=0,rock=0;
            double initM=0, meltedM=0;
            for(auto h:s.particles().activeHandles()) if(auto* p=s.particles().get(h);p && p->body==g.body) {
                ++count;
                const auto thermal=thermalProperties(p->material);
                if (thermal.heatInto == Material::Lava) ++rock;
                initM += s.particleMass(h);
                const auto after=thermal.heatInto!=Material{} && thermal.heatPoint<2600 ? thermal.heatInto : p->material;
                meltedM += properties(after).density;
            }
            if(rock>count/2 && initM<=4800.0 && meltedM>=120.0 && initM>meltedM+40.0) {
                s.setFormationMass(int((initM + meltedM) * 0.5));
                moon=g.body; break;
            }
        }
    }
    auto& grids=s.planetoid().field.grids;
    if(!moon) return 1;
    for(int t=0;t<30;++t) s.step();
    std::vector<ParticleHandle> members;
    double initialMass=0,oldPhaseMass=0;
    for(auto h:s.particles().activeHandles()) if(auto* p=s.particles().get(h);p && p->body==moon) {
        members.push_back(h); initialMass+=s.particleMass(h);
        const auto thermal=thermalProperties(p->material);
        const auto after=thermal.heatInto!=Material{} && thermal.heatPoint<2600 ? thermal.heatInto : p->material;
        oldPhaseMass+=properties(after).density;
    }
    // This generated moon used to fall below formation mass solely by melting.
    if(members.empty() || initialMass<=s.settings().formationMass || oldPhaseMass>=s.settings().formationMass) return 2;
    double waterMass=0;
    for(auto h:members) {
        const auto* p=s.particles().get(h);
        if(p->material==Material::Water) waterMass+=s.particleMass(h);
        s.setTemperature(p->x(),p->y(),2600);
    }
    for(int t=0;t<160;++t) s.step();
    const auto center=std::find_if(grids.begin(),grids.end(),[&](const auto& g){return g.body==moon;});
    if(center==grids.end() || center->mass()<initialMass-waterMass-.2 || center->mass()>initialMass+.2) return 3;
    int miny=99999,maxy=0,molten=0; double mass=0;
    for(auto h:members) {
        const auto* p=s.particles().get(h); if(!p) return 4;
        mass+=s.particleMass(h); molten+=p->material==Material::Lava;
        if(!isGas(p->material)) { miny=std::min(miny,p->y()); maxy=std::max(maxy,p->y()); }
    }
    std::cout << "generated moon mass=" << initialMass << " old melted mass=" << oldPhaseMass
              << " now=" << mass << " span=" << maxy-miny << " lava=" << molten << '\n';
    if(std::abs(mass-initialMass)>.01 || molten<500 || maxy-miny>50) return 5;
}
