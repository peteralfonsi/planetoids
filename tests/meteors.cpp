#include "Simulation.hpp"
#include <cmath>
#include <map>
#include <set>
#include <stdexcept>
#include <iostream>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

int main() {
    Simulation s(1024,1024);
    s.clearSpace(); s.setSeed(42); s.setRadiationEnabled(false); s.setDriftPercent(0);
    CHECK(s.spawnMeteorShower({-1,500},{1,0},3)==0);
    CHECK(s.spawnMeteorShower({512,512},{0,0},3)==0);
    const Vec2 showerStart{512,512};
    const Vec2 rawDir{1,.3f};
    const float dirLen=std::hypot(rawDir.x,rawDir.y);
    const Vec2 dir{rawDir.x/dirLen,rawDir.y/dirLen};
    const Vec2 tan{-dir.y,dir.x};
    CHECK(s.spawnMeteorShower(showerStart,rawDir,3)==3);
    CHECK(s.field().grids.size()==3);
    std::set<std::string> meteorNames;
    for(const auto& g:s.field().grids) {
        CHECK(g.natural() && g.naturalMass>=1000 && g.speedLimit==3);
        CHECK(g.name.size()==8 && g.name.rfind("Meteor ",0)==0 && g.name[7]>='A' && g.name[7]<='Z');
        CHECK(g.alternateName==g.name);
        CHECK(meteorNames.insert(g.name).second);
        const float speed=std::hypot(g.impulse.x,g.impulse.y);
        CHECK(speed>=.499f && speed<=3.001f);
        const float forward=(g.impulse.x*dir.x+g.impulse.y*dir.y)/speed;
        const float lateral=(g.impulse.x*tan.x+g.impulse.y*tan.y)/speed;
        const float cross=(g.center.x-showerStart.x)*tan.x+(g.center.y-showerStart.y)*tan.y;
        CHECK(forward>.98f);
        if(std::abs(cross)<10) CHECK(std::abs(lateral)<.01f);
        else CHECK(cross*lateral>0 && std::abs(lateral)>.03f && std::abs(lateral)<.2f);
        std::map<Material,int> materials;
        for(auto h:s.particles().activeHandles()) {
            const auto* p=s.particles().get(h);
            if(p && p->body==g.body) ++materials[p->material];
        }
        int count=0,largest=0;
        for(auto [m,n]:materials) { (void)m; count+=n; largest=std::max(largest,n); }
        CHECK(largest>count/2);
        for(const auto& other:s.field().grids) if(&g!=&other)
            CHECK(std::hypot(g.center.x-other.center.x,g.center.y-other.center.y)>=110);
    }
    // Random letter names are not assigned strictly in A, B, C order.
    CHECK(!(s.field().grids[0].name=="Meteor A" && s.field().grids[1].name=="Meteor B" && s.field().grids[2].name=="Meteor C"));
    const auto body=s.field().grids.front().body;
    auto& fast=s.planetoid().field.grids.front();
    fast.impulse={2.4f,.6f};
    const auto start=fast.center;
    s.step();
    const auto* moved=static_cast<const GravityGrid*>(nullptr);
    for(const auto& g:s.field().grids) if(g.body==body) moved=&g;
    CHECK(moved && moved->center.x-start.x>=2 && moved->center.x-start.x<=3);
    CHECK(moved->velocity.x>2000); // no one-cell-per-tick truncation
    for(int tick=0;tick<25;++tick) s.step();
    CHECK(s.field().grids.size()==3); // discovery keeps established meteors distinct

    // A fast source whose entire intact body was left behind by a collision
    // must reattach to its material even when its mass has not decreased.
    Simulation detached(1024,1024);
    detached.clearSpace(); detached.setSeed(123); detached.setDriftPercent(0);
    detached.setRadiationEnabled(false);
    CHECK(detached.spawnMeteorShower({50,500},{1,0},1)==1);
    detached.planetoid().field.grids[0].impulse={3,0};
    auto& detachedWorld=detached.planetoid().grid;
    for(auto h:detached.particles().activeHandles()) {
        auto* p=detached.particles().get(h);
        CHECK(detachedWorld.move(*p,h,p->x()+100,p->y()));
    }
    for(int tick=0;tick<25;++tick) detached.step();
    CHECK(detached.field().grids.size()==1);
    const auto& attached=detached.field().grids.front();
    double mass=0,mx=0,my=0;
    for(auto h:detached.particles().activeHandles()) {
        const auto* p=detached.particles().get(h);
        if(p->body!=attached.body) continue;
        mass+=p->mass; mx+=p->mass*p->x(); my+=p->mass*p->y();
    }
    CHECK(mass>=1000 && std::hypot(attached.center.x-mx/mass,attached.center.y-my/mass)<15);

    // Dense grains spread widely apart are dust, not an invisible planet
    // connected by the coarse discovery bins. Their mass is not destroyed.
    Simulation dust(1024,1024);
    dust.clearSpace(); dust.setSeed(18); dust.setDriftPercent(0); dust.setRadiationEnabled(false);
    CHECK(dust.spawnMeteorShower({50,500},{1,0},1)==1);
    const auto particles=dust.particleCount();
    int i=0;
    for(auto h:dust.particles().activeHandles()) {
        auto* p=dust.particles().get(h);
        CHECK(dust.planetoid().grid.move(*p,h,300+(i%8)*48,300+(i/8)*48));
        ++i;
    }
    for(int tick=0;tick<15;++tick) dust.step();
    CHECK(dust.field().grids.empty() && dust.particleCount()==particles);

    // Over a range of seeds, ordinary meteors are substantially smaller than
    // the former 4–5k bodies while still crossing the formation threshold.
    Simulation sizes(1024,1024);
    int modest=0,irregular=0,cryolite=0;
    for(unsigned seed=1;seed<=40;++seed) {
        sizes.clearSpace(); sizes.setSeed(seed);
        CHECK(sizes.spawnMeteorShower({50,500},{1,0},1)==1);
        const float m=sizes.field().grids.front().mass();
        CHECK(m>=1000 && m<2700);
        if(m<=2000) ++modest;
        const auto center=sizes.field().grids.front().center;
        bool asymmetric=false;
        std::set<std::pair<int,int>> remaining;
        for(auto h:sizes.particles().activeHandles()) {
            const auto* p=sizes.particles().get(h);
            remaining.emplace(p->x(),p->y());
            if(p->material==Material::Cryolite) ++cryolite;
            if(!sizes.planetoid().grid.at(2*center.x-p->x(),2*center.y-p->y())) asymmetric=true;
        }
        std::vector<std::pair<int,int>> pending{*remaining.begin()};
        remaining.erase(pending.front());
        for(std::size_t at=0;at<pending.size();++at)
            for(int dy=-1;dy<=1;++dy) for(int dx=-1;dx<=1;++dx) {
                const auto q=std::pair{pending[at].first+dx,pending[at].second+dy};
                if(remaining.erase(q)) pending.push_back(q);
            }
        CHECK(remaining.empty()); // irregular rocks still form one body
        if(asymmetric) ++irregular;
    }
    CHECK(modest>=30);
    CHECK(irregular>=30 && cryolite>0);

    // A 3-cell step cannot tunnel through a one-cell pinned obstacle.
    Simulation wall(1024,1024);
    wall.clearSpace(); wall.setSeed(9); wall.setDriftPercent(0); wall.setRadiationEnabled(false);
    CHECK(wall.spawnMeteorShower({50,500},{1,0},1)==1);
    int edge=0,edgeY=500;
    for(auto h:wall.particles().activeHandles()) {
        const auto* p=wall.particles().get(h);
        if(p->x()>edge) { edge=p->x(); edgeY=p->y(); }
    }
    CHECK(wall.spawn(Material::Adamantite,edge+1,edgeY));
    auto& incoming=wall.planetoid().field.grids.front();
    incoming.impulse={3,0};
    wall.step();
    CHECK(incoming.center.x==50 && incoming.blocked);
    CHECK(wall.planetoid().grid.at(edge+1,edgeY)!=0);

    // A fast meteor actually heats another natural grid, not just a wall.
    Simulation collision(1024,1024);
    collision.clearSpace(); collision.setSeed(11); collision.setDriftPercent(0);
    collision.setRadiationEnabled(false); collision.setHeatConductivityScale(0);
    CHECK(collision.spawnMeteorShower({50,500},{1,0},1)==1);
    CHECK(collision.spawnMeteorShower({90,500},{1,0},1)==1);
    collision.planetoid().field.grids[0].impulse={3,0};
    collision.planetoid().field.grids[1].impulse={0,0};
    bool heated=false;
    for(int t=0;t<20 && !heated;++t) {
        collision.step();
        for(auto h:collision.particles().activeHandles()) {
            const auto* p=collision.particles().get(h);
            if(p && p->temperature>AmbientTemperature+1) { heated=true; break; }
        }
    }
    CHECK(heated);
    const auto impactCount=collision.particleCount();
    for(int tick=0;tick<150;++tick) collision.step();
    CHECK(collision.particleCount()==impactCount);
    CHECK(collision.field().grids.size()==1); // captured meteor no longer has a ghost center

    // Reproduce a roughly 5k impact: a center must not keep flying away
    // from the bulk even if its old body mass initially remains unchanged.
    Simulation heavy(1024,1024);
    heavy.clearSpace(); heavy.setSeed(11); heavy.setDriftPercent(0);
    heavy.setRadiationEnabled(false); heavy.setHeatConductivityScale(0);
    CHECK(heavy.spawnMeteorShower({50,500},{1,0},1)==1);
    CHECK(heavy.spawnMeteorShower({95,500},{1,0},1)==1);
    const auto meteorId=heavy.field().grids[0].body;
    for(auto h:heavy.particles().activeHandles()) {
        auto* p=heavy.particles().get(h);
        if(p->body==meteorId) p->mass*=3.5f;
    }
    heavy.planetoid().field.grids[0].impulse={3,0};
    heavy.planetoid().field.grids[1].impulse={0,0};
    for(int tick=0;tick<48;++tick) heavy.step();
    for(const auto& g:heavy.field().grids) if(g.body==meteorId) {
        double nearby=0;
        for(auto h:heavy.particles().activeHandles()) {
            const auto* p=heavy.particles().get(h);
            if(p->body==meteorId && std::hypot(p->x()-g.center.x,p->y()-g.center.y)<16) nearby+=p->mass;
        }
        CHECK(nearby>g.mass()*.25);
    }

    // Sparkly powders and their generic liquids retain distinct identities.
    for(auto m:{Material::Iridium,Material::Osmium,Material::Lead,Material::Sulfur}) {
        const auto t=thermalProperties(m);
        CHECK(isLiquid(t.heatInto) && thermalProperties(t.heatInto).coolInto==m);
    }
    Simulation push(1024,1024); push.seedOrbit();
    auto& target=push.planetoid().field.grids.front();
    target.impulse={};
    const Vec2 p{float(target.center.x),float(target.center.y)};
    push.pushTool(p,20);
    push.pushTool({p.x+100,p.y+30},20);
    CHECK(std::abs(target.impulse.y/target.impulse.x-.3f)<.001f);
    CHECK(std::abs(std::hypot(target.impulse.x,target.impulse.y)-.8f)<.001f);
    std::cout << "Meteor shower checks passed\n";
}
