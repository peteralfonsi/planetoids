#include "Simulation.hpp"
#include <cmath>
#include <numbers>

namespace sim {
int Simulation::spawnMeteorShower(Vec2 start,Vec2 direction,int count) {
    const float length=std::hypot(direction.x,direction.y);
    const int w=planetoid_.grid.width(),h=planetoid_.grid.height();
    if(!std::isfinite(start.x) || !std::isfinite(start.y) || start.x<0 || start.y<0 || start.x>=w || start.y>=h ||
       !std::isfinite(length) || length<.001f || count<=0) return 0;
    direction={direction.x/length,direction.y/length};
    const Vec2 tangent{-direction.y,direction.x};
    auto& world=planetoid_.grid;
    auto& grids=planetoid_.field.grids;
    // The source discovery algorithm caps the number of natural bodies at 32.
    count=std::min({count,30,std::max(0,32-int(grids.size()))});
    constexpr Material bases[]={Material::Iridium,Material::Osmium,Material::Lead};
    constexpr Material flecks[]={Material::Iridium,Material::Osmium,Material::Lead,Material::Gold,
        Material::Iron,Material::Olivine,Material::Basalt,Material::Granite,Material::Sulfur,Material::Cryolite};
    std::vector<Cell> locations;
    int created=0;
    for(int n=0;n<count;++n) {
        // About 80% of default meteors have radius 3 (roughly 1–1.5k mass);
        // occasional radius-4 bodies are larger. Higher formation thresholds
        // need correspondingly larger bodies to remain self-gravitating.
        const int radius=std::max(3,int(std::ceil(std::sqrt(settings_.formationMass/(40.f*std::numbers::pi_v<float>)))))
                         +(rng_()%5==0 ? 1 : 0);
        const int extent=radius+1;
        if(w<=2*extent+2 || h<=2*extent+2) continue;
        struct ShapeCell { Cell cell; float rank; };
        std::vector<ShapeCell> candidates;
        int area=0;
        const float phase=std::uniform_real_distribution<float>(0,2*std::numbers::pi_v<float>)(rng_);
        const float bend=std::uniform_real_distribution<float>(0,2*std::numbers::pi_v<float>)(rng_);
        for(int y=-extent;y<=extent;++y) for(int x=-extent;x<=extent;++x) {
            if(x*x+y*y<=radius*radius) ++area;
            const float angle=std::atan2(float(y),float(x));
            // Low-frequency lobes and elongation give rough, connected rocks.
            // Rank rather than threshold keeps the old particle count/mass.
            const float contour=1.f+.24f*std::cos(2*angle+phase)+
                                .18f*std::cos(3*angle+bend)+.09f*std::sin(5*angle+phase);
            candidates.push_back({{x,y},std::hypot(float(x),float(y))/contour});
        }
        std::sort(candidates.begin(),candidates.end(),[](const auto& a,const auto& b){return a.rank<b.rank;});
        candidates.resize(area);
        Cell center{};
        bool found=false;
        // Alternate along the cross-track line, widening when terrain or the
        // world edge is in the way. Wide spacing keeps meteors from
        // immediately capturing each other into tight orbits en route.
        for(int trial=0;trial<40 && !found;++trial) {
            const int rank=(n+trial+1)/2;
            const int sign=(n+trial)%2 ? 1 : -1;
            const float shift=float(sign*rank*150);
            center={std::clamp(int(std::lround(start.x+tangent.x*shift)),extent+1,w-extent-2),
                    std::clamp(int(std::lround(start.y+tangent.y*shift)),extent+1,h-extent-2)};
            found=true;
            for(auto c:locations) {
                const float cross=(c.x-center.x)*tangent.x+(c.y-center.y)*tangent.y;
                if(std::abs(cross)<110) found=false;
            }
            for(const auto& c:candidates) if(world.at(center.x+c.cell.x,center.y+c.cell.y)) { found=false; break; }
        }
        if(!found) continue;
        locations.push_back(center);
        const Material base=bases[rng_()%std::size(bases)];
        struct Grain { int x,y; Material material; };
        std::vector<Grain> recipe;
        float plannedMass=0;
        for(const auto& point:candidates) {
            const int x=point.cell.x,y=point.cell.y;
            const Material material=rng_()%100<85 ? base : flecks[rng_()%std::size(flecks)];
            recipe.push_back({x,y,material});
            plannedMass+=properties(material).density;
        }
        // Replace light flecks when necessary so even a small meteor can
        // meet the active formation threshold without creating extra matter.
        for(auto& grain:recipe) {
            if(plannedMass>=settings_.formationMass*1.02f) break;
            const float gain=properties(base).density-properties(grain.material).density;
            if(gain>0) { plannedMass+=gain; grain.material=base; }
        }
        std::vector<ParticleHandle> grains;
        float mass=0;
        for(const auto& grain:recipe) {
            if(!spawn(grain.material,center.x+grain.x,center.y+grain.y)) continue;
            const auto handle=world.at(center.x+grain.x,center.y+grain.y);
            grains.push_back(handle);
            mass+=particles_.get(handle)->mass;
        }
        if(grains.empty()) continue;
        const float strength=std::min(4.f,mass/MassPerStrength);
        const int range=std::clamp(int(std::lround(160*std::sqrt(strength))),32,settings_.gravityRadius);
        grids.emplace_back(Rail{center,center,0,range,strength});
        auto& g=grids.back();
        g.body=nextBody_++;
        g.naturalMass=mass;
        g.customVelocity=true;
        g.speedLimit=3.f;
        g.hue=(35+137*(g.body-1))%360;
        std::vector<char> unusedLetters;
        unusedLetters.reserve(26);
        for(char ch='A';ch<='Z';++ch) {
            const std::string candidate=std::string("Meteor ")+ch;
            const bool taken=std::any_of(grids.begin(),grids.end()-1,[&](const auto& existing){
                return existing.name==candidate || existing.alternateName==candidate;
            });
            if(!taken) unusedLetters.push_back(ch);
        }
        const char letter=unusedLetters.empty() ? char('A'+rng_()%26)
                                                : unusedLetters[rng_()%unusedLetters.size()];
        g.name=std::string("Meteor ")+letter;
        g.alternateName=g.name;
        // Squaring a uniform sample favors gentle speeds while keeping the
        // full 0.5–3 cell/tick range available. Outer meteors fan slightly
        // outward so mutual gravity pulls them back toward parallel flight.
        const float u=std::uniform_real_distribution<float>(0.f,1.f)(rng_);
        const float speed=.5f+2.5f*u*u;
        const float cross=(center.x-start.x)*tangent.x+(center.y-start.y)*tangent.y;
        const float fan=std::clamp(cross/150.f,-3.f,3.f)*.06f;
        const Vec2 launch{direction.x*std::cos(fan)+tangent.x*std::sin(fan),
                          direction.y*std::cos(fan)+tangent.y*std::sin(fan)};
        g.impulse={launch.x*speed,launch.y*speed};
        g.velocity={int(std::lround(g.impulse.x*1000)),int(std::lround(g.impulse.y*1000))};
        world.reindex();
        const int owner=int(grids.size())-1;
        for(auto handle:grains) {
            auto* p=particles_.get(handle);
            p->body=g.body;
            world.transfer(*p,handle,owner);
        }
        ++created;
    }
    if(created) { natural_=true; discoveryPending_=true; fieldChanged_=true; }
    return created;
}
}
