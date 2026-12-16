#include "Simulation.hpp"
#include <cmath>
#include <iostream>

namespace sim {
bool Simulation::placePlanetoid(int x,int y) {
    // Generate through the same recipes as the scenario, then copy one body.
    Simulation sample(10240,10240);
    sample.seedPlanetoids(rng_());
    if(sample.field().grids.empty()) return false;
    auto& available=sample.planetoid().field.grids;
    std::vector<std::size_t> primaries;
    for(std::size_t i=0;i<available.size();++i) if(!available[i].orbitPrimary) primaries.push_back(i);
    if(primaries.empty()) return false;
    const auto& source=available[primaries[rng_()%primaries.size()]];
    const Cell center=source.center;
    std::vector<ParticleHandle> grains;
    for(auto h:sample.particles().activeHandles()) {
        const auto* p=sample.particles().get(h);
        if(p && p->body==source.body) grains.push_back(h);
    }
    for(auto h:grains) {
        const auto* p=sample.particles().get(h);
        const int px=x+p->x()-center.x,py=y+p->y()-center.y;
        if(!planetoid_.grid.inBounds(px,py) || planetoid_.grid.at(px,py)) return false;
    }
    std::vector<ParticleHandle> moon;
    if(rng_()%5==0) {
        for(const auto& g:available) if(g.orbitPrimary==source.body) {
            for(auto h:sample.particles().activeHandles()) {
                const auto* p=sample.particles().get(h);
                if(p && p->body==g.body) moon.push_back(h);
            }
            break;
        }
        for(auto h:moon) {
            const auto* p=sample.particles().get(h);
            const int px=x+p->x()-center.x,py=y+p->y()-center.y;
            if(!planetoid_.grid.inBounds(px,py) || planetoid_.grid.at(px,py)) { moon.clear(); break; }
        }
    }
    for(auto h:grains) {
        const auto* p=sample.particles().get(h);
        spawn(p->material,x+p->x()-center.x,y+p->y()-center.y,p->visualSeed);
    }
    for(auto h:moon) {
        const auto* p=sample.particles().get(h);
        spawn(p->material,x+p->x()-center.x,y+p->y()-center.y,p->visualSeed);
    }
    if(natural_) {
        updateSources();
        if(!moon.empty()) {
            GravityGrid *host=nullptr,*sat=nullptr;
            const auto* m=sample.particles().get(moon.front());
            const int mx=x+m->x()-center.x,my=y+m->y()-center.y;
            for(auto& g:planetoid_.field.grids) {
                if(std::hypot(g.center.x-x,g.center.y-y)<30) host=&g;
                if(std::hypot(g.center.x-mx,g.center.y-my)<40) sat=&g;
            }
            if(host && sat && host!=sat) orbit(*sat,*host);
        }
    }
    return !grains.empty();
}

void Simulation::seedPlanetoids(std::uint32_t seed) {
    clearSpace();
    if (!seed) seed=rng_();
    std::cout << "Planetoids scenario seed: " << seed << '\n';
    rng_.seed(seed);
    std::mt19937 layout(seed), oceans(seed ^ 0x735abU);
    nameRng_.seed(seed ^ 0xa1672U);
    const int w=planetoid_.grid.width(), h=planetoid_.grid.height();
    const bool wide=std::min(w,h)>=6000;
    std::mt19937 extras(seed ^ 0x7bd271U);
    bool moons[10]{};
    for(auto& flag:moons) flag=wide && extras()%5==0;
    constexpr Material rocks[]={Material::Basalt,Material::Granite,Material::Olivine,
                                Material::Sandstone,Material::Quartz};
    auto build=[&](Cell c,int radius,bool satellite) {
        const int dominant=layout()%4;
        const bool metal=!satellite && layout()%3==0;
        const auto roll=satellite ? 99U : oceans()%100;
        const bool deep=roll<10;
        const bool islands=!deep && roll<25;
        // Even the smallest ocean needs enough water to form a natural source.
        const float sea=deep ? float(std::max(radius,18)) : radius*(islands?1.08f:.93f);
        const float rockRadius=radius*(deep?.32f:1.f);
        auto phase=[&]{return (layout()%6283)*.001f;};
        const float a=phase(), b=phase(), d=phase(), e=phase();
        const int extent=radius*1.4f+2;
        for(int y=-extent;y<extent;++y) for(int x=-extent;x<extent;++x) {
            const float u=x+.5f,v=y+.5f,r=std::hypot(u,v);
            const float t=std::atan2(v,u);
            const float grit=(int(layout()%101)-50)*.009f;
            const float relief=.105f*std::sin(3*t+a)+.078f*std::sin(5*t+b)
                              +.046f*std::sin(9*t+d)+.023f*std::sin(17*t+e);
            const float land=rockRadius*(1+relief)+grit;
            if(r>std::max(land,sea)) continue;
            Material m=rocks[dominant];
            // Lenticular seams fade out around the circumference. Their folds
            // follow the surface more closely near the crust.
            for(int k=1;k<=4;++k) {
                const float depth=.18f*k;
                const float seam=rockRadius*(depth*(1+.48f*relief)+.055f*std::sin(2*t+b*k)
                                          +.025f*std::sin(7*t+d*k))+grit;
                const float thickness=radius*(.024f+.037f*std::sin(3*t+e*k)+.015f*std::cos(t+a*k));
                if(std::abs(r-seam)<thickness) m=rocks[(dominant+k)%5];
            }
            if(metal && r<radius*.16f+grit) m=r<radius*.065f?Material::Gold:Material::Iron;
            if(!satellite && land-r<radius*(.064f+.045f*std::sin(4*t+b))+grit)
                m=land<sea+1?Material::Sandstone:Material::Soil;
            if(r>land) m=Material::Water;
            spawn(m,c.x+x,c.y+y);
        }
        // One brush pass gives every occupied cell one random neighbor.
        const int passes=extras()%5;
        for(int pass=0;pass<passes;++pass)
            for(int y=c.y-extent;y<c.y+extent;++y)
                for(int x=c.x-extent;x<c.x+extent;++x) {
                    if(!planetoid_.grid.at(x,y)) continue;
                    int n=extras()%8;
                    if(n>=4) ++n;
                    const int nx=x+n%3-1, ny=y+n/3-1;
                    if(deep) {
                        // Confine mixing to the core and its immediate shoreline.
                        const float limit=sea*.5f;
                        if(std::hypot(x-c.x+.5f,y-c.y+.5f)>limit ||
                           std::hypot(nx-c.x+.5f,ny-c.y+.5f)>limit) continue;
                    }
                    mixPair(x,y,nx,ny);
                }
    };
    // Sample the camera footprint independently of terrain generation.
    // Reserve the moon's full orbit around each host.
    std::mt19937 positions(seed ^ 0x9275acU);
    std::vector<Cell> sites;
    const int count=std::min(w,h)>=1000?10:3;
    // Crowded moon systems may need more space than the initial camera fit.
    // Expand the sampling area on retries and retain the best random layout.
    std::vector<Cell> candidate;
    for(int attempt=0;attempt<64 && int(sites.size())<count;++attempt) {
        candidate.clear();
        const int extra=std::min(1800,attempt*100);
        for(int trial=0;trial<1000 && int(candidate.size())<count;++trial) {
            const bool host=moons[candidate.size()];
            const int margin=wide?(host?500:150):32;
            const int dx=std::min(w/2-margin,(host?2350:2760)+extra);
            const int dy=std::min(h/2-margin,(host?1300:1710)+extra);
            if(dx<0 || dy<0) break;
            Cell c{w/2+std::uniform_int_distribution<int>(-dx,dx)(positions),
                   h/2+std::uniform_int_distribution<int>(-dy,dy)(positions)};
            bool clear=true;
            for(std::size_t j=0;j<candidate.size();++j) {
                const int gap=wide ? (host && moons[j] ? 1600 : host || moons[j] ? 1480 : 1110)
                                   : std::clamp(std::min(w,h)/4,64,240);
                if(std::hypot(c.x-candidate[j].x,c.y-candidate[j].y)<gap) {
                    clear=false;
                    break;
                }
            }
            if(clear) candidate.push_back(c);
        }
        if(candidate.size()>sites.size()) sites=candidate;
    }
    std::vector<std::pair<Cell,Cell>> pairs;
    for(std::size_t i=0;i<sites.size();++i) {
        const Cell c=sites[i];
        // Keep most worlds modest and allow occasional giants near 50k mass.
        const float size=std::uniform_real_distribution<float>(0,1)(layout);
        const int radius=wide?std::max(moons[i]?26:17,17+int(75*size*size*size)):18;
        build(c,radius,false);
        if(moons[i]) {
            Cell companion{c.x-380,c.y};
            build(companion,15,true);
            pairs.emplace_back(c,companion);
        }
    }
    updateSources();
    for(auto [primary,companion]:pairs) {
        GravityGrid *host=nullptr,*sat=nullptr;
        for(auto& g:planetoid_.field.grids) {
            auto near=[&](Cell c){return std::hypot(g.center.x-c.x,g.center.y-c.y)<30;};
            if(near(primary)) host=&g;
            if(near(companion)) sat=&g;
        }
        if(!host || !sat || !orbit(*sat,*host)) continue;

    }
}
}
