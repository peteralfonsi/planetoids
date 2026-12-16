#include "Simulation.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>
using namespace sim;
namespace {
bool check(bool radiation) {
    Simulation s(1024,1024); s.clearSpace(); s.setSeed(456); s.setRadiationEnabled(radiation);
    for(int y=-40;y<40;++y) for(int x=-40;x<40;++x)
        if((x+.5)*(x+.5)+(y+.5)*(y+.5)<=1600) s.spawn(Material::Water,484+x,512+y);
    for(int y=-15;y<15;++y) for(int x=-15;x<15;++x)
        if((x+.5)*(x+.5)+(y+.5)*(y+.5)<=225) s.spawn(Material::Olivine,694+x,512+y);
    s.step();
    auto& grids=s.planetoid().field.grids;
    if(grids.size()!=2) return false;
    auto small=std::min_element(grids.begin(),grids.end(),[](const auto& a,const auto& b){return a.mass()<b.mass();});
    auto large=std::max_element(grids.begin(),grids.end(),[](const auto& a,const auto& b){return a.mass()<b.mass();});
    const auto moon=small->body;
    if(!s.orbit(*small,*large)) return false;
    for(int t=0;t<50;++t) s.step();
    std::vector<ParticleHandle> members;
    double initialMass=0;
    for(auto h:s.particles().activeHandles()) if(auto* p=s.particles().get(h);p && p->body==moon) {
        members.push_back(h); initialMass+=s.particleMass(h);
    }
    if(members.size()!=716 || initialMass<1200 || initialMass>1300) return false;
    for(auto h:members) { const auto* p=s.particles().get(h); s.setTemperature(p->x(),p->y(),9000); }
    for(int t=0;t<240;++t) s.step();
    const auto it=std::find_if(grids.begin(),grids.end(),[&](const auto& g){return g.body==moon;});
    if(it==grids.end() || std::abs(it->mass()-initialMass)>.2) return false;
    int lava=0,minY=9999,maxY=0; double finalMass=0;
    for(auto h:members) if(auto* p=s.particles().get(h)) {
        finalMass+=s.particleMass(h); lava+=p->material==Material::Lava;
        minY=std::min(minY,p->y()); maxY=std::max(maxY,p->y());
    } else return false;
    std::cout << "radiation=" << radiation << " mass=" << initialMass << " -> " << finalMass
              << " lava=" << lava << " span=" << maxY-minY << " photons=" << s.photons().size() << '\n';
    return lava==int(members.size()) && std::abs(finalMass-initialMass)<.01 && maxY-minY<50;
}
}
int main() {
    if(!check(false) || !check(true)) return 1;
    // A grain leaving an orbiting grid inherits its motion once, even if the
    // remaining body and its gravicenter are still present.
    Simulation s(1024,1024); s.setSeed(456); s.setRadiationEnabled(false); s.seedOrbit();
    for(int i=0;i<50;++i) s.step();
    auto& grids=s.planetoid().field.grids;
    auto it=std::min_element(grids.begin(),grids.end(),[](const auto& a,const auto& b){return a.mass()<b.mass();});
    if(it==grids.end()) return 2;
    const auto id=it->body; ParticleHandle handle=0;
    for(auto h:s.particles().activeHandles()) if(auto* p=s.particles().get(h);p && p->body==id) { handle=h; break; }
    if(!handle || std::hypot(it->impulse.x,it->impulse.y)<.1) return 3;
    const float vx=it->impulse.x+it->contactDrift.x,vy=it->impulse.y+it->contactDrift.y;
    auto* p=s.particles().get(handle); s.planetoid().grid.transfer(*p,handle,-1);
    if(std::abs(p->vx-vx)>.001 || std::abs(p->vy-vy)>.001 || grids.size()!=2) return 4;
    std::cout << "released motion=" << p->vx << "," << p->vy << "\n";
}
