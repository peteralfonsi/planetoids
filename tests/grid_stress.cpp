#include "grid_checks.hpp"
using namespace sim;
int main() {
    Simulation s(768,512);
    s.clear();
    // A pair with identical motion should sleep even where fields overlap.
    s.setRails({{{100,128},{350,128},250,160,.001f},
                {{220,128},{470,128},250,160,.001f}});
    CHECK(s.spawn(Material::Sand,100,128));
    CHECK(s.spawn(Material::Sand,220,128));
    for (int i=0;i<130;++i) s.step();
    CHECK(s.scheduledCount()==0 && s.planetoid().grid.sleepingCount()==2);
    verifyLayers(s);
    s.clear();
    std::vector<ParticleHandle> anchors;
    const auto& world = s.planetoid().grid;
    for (int y : {128,384}) for (int x : {128,384,640}) {
        CHECK(s.spawn(Material::Grail,x,y));
        auto h = world.at(x,y);
        anchors.push_back(h);
        CHECK(s.configureSource(h,2500,{x<384 ? 1000 : -600,y<256 ? 500 : -500}));
        for (int i=-8;i<=8;++i) for (int j=-8;j<=8;++j)
            if (i || j) CHECK(s.spawn(i<0 ? Material::Oil : Material::Sand,x+i,y+j));
    }
    for (int y=0;y<512;++y) CHECK(s.spawn(Material::Adamantite,300,y));
    const auto count = s.particleCount();
    for (int i=0;i<300;++i) {
        if (i%37==0) for (auto h : anchors) {
            const auto* g = s.source(h);
            CHECK(g && s.configureSource(h,i%2 ? 250 : 10000,g->velocity));
        }
        s.step();
        CHECK(s.particleCount()==count);
        if (i%5==0) verifyLayers(s);
    }
    for (int y=0;y<512;++y) CHECK(world.free.at(300,y));
    for (auto h : anchors) {
        const auto c = s.source(h)->center;
        CHECK(s.eraseAt(c.x,c.y));
        CHECK(!s.source(h));
        s.step();
        verifyLayers(s);
    }
    CHECK(s.field().grids.empty());
    s.clear();
    for (int i=0;i<12;++i) {
        s.setRails({{{128,128},{164,164},36,100}});
        if (!i) CHECK(s.spawn(Material::Sand,128,128));
        for (int t=0;t<36;++t) s.step();
        s.setRails({});
        verifyLayers(s);
        CHECK(s.particleCount()==1);
    }
}
