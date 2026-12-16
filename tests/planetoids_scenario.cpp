#include "Simulation.hpp"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <vector>
#include <iostream>

using namespace sim;

static std::vector<std::tuple<int,int,int,std::uint32_t>> snapshot(const Simulation& s) {
    std::vector<std::tuple<int,int,int,std::uint32_t>> out;
    for(auto h:s.particles().activeHandles()) {
        const auto* p=s.particles().get(h);
        out.emplace_back(p->x(),p->y(),int(p->material),p->visualSeed);
    }
    std::sort(out.begin(),out.end());
    return out;
}

int main() {
    Simulation a(10240,10240),b(10240,10240);
    a.seedPlanetoids(0x11A57A);
    b.seedPlanetoids(0x11A57A);
    if(a.particleCount()!=b.particleCount() || snapshot(a)!=snapshot(b)) { std::cerr<<"repro\n"; return 1; }
    if(a.field().grids.size()<10 || a.field().grids.size()>20 || b.field().grids.size()!=a.field().grids.size()) { std::cerr<<"count "<<a.field().grids.size()<<"\n"; return 1; }
    std::array<int,MaterialCount> counts{};
    double mass=0,sourceMass=0;
    for(auto h:a.particles().activeHandles()) {
        const auto* p=a.particles().get(h);
        if(!p || p->material==Material::Grail || p->material==Material::Adamantite) {std::cerr<<"unexpected material\n"; return 1;}
        ++counts[materialId(p->material)];
        mass+=properties(p->material).density;
    }
    for(const auto& g:a.field().grids) {
        if(!g.natural() || g.name.empty()) {std::cerr<<"not natural/name\n"; return 1;}
        sourceMass+=g.mass();
        if(g.center.x<0 || g.center.y<0 || g.center.x>=a.planetoid().grid.width() || g.center.y>=a.planetoid().grid.height()) {std::cerr<<"bounds\n"; return 1;}
    }
    if(std::abs(mass-sourceMass)>1.0) {std::cerr<<"mass "<<mass<<" source "<<sourceMass<<"\n"; return 1;}
    for(Material m:{Material::Gold,Material::Iron,Material::Basalt,Material::Olivine,
                    Material::Granite,Material::Quartz,Material::Soil,
                    Material::Sandstone,Material::Water})
        if(!counts[materialId(m)]) {std::cerr<<"missing "<<materialId(m)<<"\n"; return 1;}
    for(std::size_t i=0;i<a.field().grids.size();++i) for(std::size_t j=i+1;j<a.field().grids.size();++j) {
        const auto& x=a.field().grids[i]; const auto& y=a.field().grids[j];
        const float distance=std::hypot(float(x.center.x-y.center.x),float(x.center.y-y.center.y));
        if(distance<=x.inner()+y.inner()+20) {std::cerr<<"overlap "<<distance<<" vs "<<x.inner()+y.inner()<<"\n"; return 1;}
    }
    a.seedPlanetoids(0x11A57A);
    if(a.particleCount()!=b.particleCount() || a.field().grids.size()!=b.field().grids.size() || snapshot(a)!=snapshot(b)) {std::cerr<<"reload\n"; return 1;}
    if(counts[materialId(Material::Pumice)]) return 1;
    auto& first=a.planetoid().field.grids.front();
    a.setRandomNames(false);
    const auto original=first.name;
    a.setRandomNames(true);
    const auto generated=first.name;
    if(generated.empty() || generated==original) return 1;
    first.name="Home";
    first.renamed=true;
    a.setRandomNames(false);
    if(first.name!="Home") return 1;
    a.setRandomNames(true);
    a.seedPlanetoids(0x11A57A);
    if(a.field().grids.front().name!=generated || snapshot(a)!=snapshot(b)) return 1;
    a.setRandomNames(false);
    if(a.field().grids.front().name!=original) return 1;
    bool multiple=false, giant=false, deep=false, islands=false;
    for(unsigned seed=1;seed<=6;++seed) {
        a.seedPlanetoids(seed);
        const auto& grids=a.field().grids;
        for(const auto& g:grids) {
            int water=0, rock=0, coast=0, dry=0;
            for(auto h:a.particles().activeHandles()) {
                const auto* p=a.particles().get(h);
                if(p->body!=g.body) continue;
                const bool liquid=p->material==Material::Water;
                ++(liquid ? water : rock);
                const auto& grid=a.planetoid().grid;
                if(!grid.at(p->x()+1,p->y()) || !grid.at(p->x()-1,p->y()) ||
                   !grid.at(p->x(),p->y()+1) || !grid.at(p->x(),p->y()-1))
                    ++(liquid ? coast : dry);
            }
            if(water>rock) {
                if(!rock || water<7*rock || dry) return 1;
                deep=true;
            }
            islands|=dry>0 && coast>2*dry;
        }
        int pairs=0;
        for(const auto& host:grids) for(const auto& sat:grids) {
            if(host.mass()<=sat.mass()) continue;
            const float x=sat.center.x-host.center.x,y=sat.center.y-host.center.y;
            const float r=std::hypot(x,y);
            if(r>std::max(host.outer(),sat.outer())) continue;
            ++pairs;
            const float vx=sat.impulse.x-host.impulse.x,vy=sat.impulse.y-host.impulse.y;
            if(r<=host.inner() || x*vy-y*vx<=0 || std::abs(x*vx+y*vy)>.001f ||
               std::abs((vx*vx+vy*vy)*r-.00288f*(host.mass()+sat.mass()))>.01f) return 1;
        }
        if(pairs>10 || grids.size()!=std::size_t(10+pairs)) return 1;
        multiple|=pairs>=2;
        for(const auto& g:grids) giant|=g.mass()>30000;
    }
    if(!multiple || !giant || !deep || !islands) return 1;
    Simulation small(512,512);
    small.seedPlanetoids(42);
    if(small.field().grids.size()!=3) {std::cerr<<"small fallback centers "<<small.field().grids.size()<<"\n";return 1;}
}
