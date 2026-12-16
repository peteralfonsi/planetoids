#include "grid_checks.hpp"
#include <cmath>
#include <iostream>
using namespace sim;
int main() {
    Simulation s(1024,1024);
    s.setRandomNames(false);
    // Reverse at low speed. The primary is outside the moon's own range
    // when the moon first crosses the primary's capture circle.
    s.seedOrbit();
    auto& pair=s.planetoid().field.grids;
    pair[1].impulse.y=-.09f;
    const auto momentum=[&] {
        return pair[0].mass()*pair[0].impulse.x+pair[1].mass()*pair[1].impulse.x;
    };
    int inside=0;
    for(int tick=0;tick<1100 && pair.size()==2;++tick) {
        const auto a=pair[0].position(), b=pair[1].position();
        const float distance=std::hypot(a.x-b.x,a.y-b.y);
        const float vx=pair[1].impulse.x;
        s.step();
        if (distance<pair[0].inner()-1 && distance>140) {
            CHECK(pair.size()==2);
            CHECK(pair[1].impulse.x<vx);
            CHECK(std::abs(momentum())<.05);
            CHECK(std::abs(pair[1].velocity.x*.001f-vx)<.003f);
            ++inside;
        }
    }
    CHECK(inside>30 && pair.size()==1);
    s.seedOrbit();
    auto& grids=s.planetoid().field.grids;
    CHECK(grids.size()==2);
    grids[0].impulse={.3f,.2f};
    grids[1].impulse={-.2f,-.1f};
    CHECK(s.orbit(grids[1],grids[0]));
    CHECK(std::abs(grids[0].mass()*grids[0].impulse.x+grids[1].mass()*grids[1].impulse.x)<.01f);
    CHECK(std::abs(grids[0].mass()*grids[0].impulse.y+grids[1].mass()*grids[1].impulse.y)<.01f);
    const auto count=s.particleCount();
    CHECK(grids[0].name=="Planetoid A" && grids[1].name=="Planetoid B");
    CHECK(!s.orbit(grids[0],grids[1]));
    const double mu=.00288*(grids[0].mass()+grids[1].mass());
    const double circularEnergy=-mu/420, circularMomentum=std::sqrt(mu*210);
    float worst=0;
    int turns=0;
    float previous=0;
    for(int i=0;i<15000;++i) {
        s.step();
        CHECK(grids.size()==2);
        auto a=grids[0].position(), b=grids[1].position();
        const float x=b.x-a.x,y=b.y-a.y;
        const auto u=grids[0].impulse,v=grids[1].impulse;
        const double vx=v.x-u.x,vy=v.y-u.y;
        const double energy=.5*(vx*vx+vy*vy)-mu/std::hypot(x,y);
        CHECK(std::abs(energy/circularEnergy-1)<.001);
        CHECK(std::abs((x*vy-y*vx)/circularMomentum-1)<.001);
        worst=std::max(worst,std::abs(std::hypot(x,y)-210));
        if (previous<0 && y>=0) ++turns;
        previous=y;
    }
    std::cout<<"turns "<<turns<<" radial error "<<worst<<std::endl;
    CHECK(turns>=3 && worst<1);
    CHECK(grids[1].trail.size()==900);
    CHECK(std::abs(grids[1].trail.front().x-grids[1].trail.back().x)>1);
    CHECK(s.particleCount()==count);
    verifyLayers(s);
    s.stopTool(grids[1].position(),3);
    CHECK(grids[1].impulse.y==0 && grids[1].impulse.x==0);

    // Launch a single grain in empty space, release the brush, then capture it.
    s.clearSpace();
    CHECK(s.spawn(Material::Sand,100,100));
    auto h=s.planetoid().grid.at(100,100);
    s.setGravityTool(90,100,10,-1);
    for (int i=0;i<4;++i) s.step();
    s.setGravityTool(0,0,0,0);
    for (int i=0;i<120;++i) s.step();
    const auto* grain=s.particles().get(h);
    CHECK(grain->x()>120 && grain->owner<0 && grain->vx>0);
    CHECK(s.spawn(Material::Grail,grain->x()+20,100));
    s.step();
    CHECK(s.particles().get(h)->owner==0 && s.particles().get(h)->vx==0);
    // Loss of the source itself also releases its remaining grains.
    s.clearSpace();
    for(int x=100;x<132;++x) for(int y=100;y<132;++y)
        CHECK(s.spawn(Material::Clay,x,y));
    s.step();
    grids.front().impulse={.25f,0};
    for(int i=0;i<8;++i) s.step();
    h=s.planetoid().grid.at(118,116);
    CHECK(h);
    s.setFormationMass(3000);
    for(int i=0;i<40;++i) s.step();
    CHECK(grids.empty() && s.particles().get(h)->owner==-1);
    s.restoreDefaults();
    s.clearSpace();
    CHECK(s.spawn(Material::Grail,512,512));
    // A stationary GRAIL has I=160. Probe the newly added band and rim.
    CHECK(grids.front().outer()==640);
    CHECK(s.debrisAcceleration(992.5f,512.5f).x<0);
    CHECK(s.debrisAcceleration(896.5f,0.5f).x==0);
    for(int x=600;x<632;++x) for(int y=496;y<528;++y)
        CHECK(s.spawn(Material::Water,x,y));
    s.step();
    CHECK(grids.size()==1 && grids.front().anchor);
    verifyLayers(s);

    // Unbound dust wanders smoothly but stays within a small bounded patch.
    Simulation dust(512,512);
    dust.clearSpace();
    CHECK(dust.spawn(Material::Sand,250,250));
    const auto dustHandle=dust.planetoid().grid.at(250,250);
    int maxDistance=0; bool moved=false;
    for(int i=0;i<1000;++i) {
        dust.step();
        const auto* p=dust.particles().get(dustHandle);
        const int distance=std::max(std::abs(p->x()-250),std::abs(p->y()-250));
        maxDistance=std::max(maxDistance,distance);
        moved|=distance>0;
    }
    const auto* drifting=dust.particles().get(dustHandle);
    CHECK(moved && maxDistance<=3 && std::abs(drifting->vx)<0.01f && std::abs(drifting->vy)<0.01f);
}
