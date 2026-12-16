#include "grid_checks.hpp"
#include <cmath>
#include <numbers>

using namespace sim;

static void disk(Simulation& s, int x, int y, int r, int inner=0) {
    for (int j=-r;j<=r;++j) for (int i=-r;i<=r;++i) {
        const int d2 = i*i+j*j;
        if (d2<=r*r && d2>=inner*inner) CHECK(s.spawn(Material::Clay,512+x+i,512+y+j));
    }
}

static void settleHost(Simulation& s) {
    s.clearSpace();
    disk(s,0,0,62);
    for (int tick=0; tick<120; ++tick) s.step();
    CHECK(s.field().grids.size()==1);
    CHECK(s.field().grids.front().mass()>25000);
}

int main() {
    Simulation s(1024,1024);
    for (bool ring : {false,true}) {
        settleHost(s);
        const auto id = s.field().grids.front().body;
        if (ring) disk(s,0,0,88,82);
        else for (int i=0;i<6;++i) {
            const auto angle=i*std::numbers::pi/3;
            disk(s,int(90*std::cos(angle)),int(90*std::sin(angle)),14);
        }
        const auto grains = s.particleCount();
        for (int t=0;t<300;++t) {
            s.step();
            CHECK(s.field().grids.size()==1 && s.field().grids.front().body==id);
            CHECK(s.particleCount()==grains);
        }
        verifyLayers(s);
        CHECK(std::abs(s.field().grids.front().mass()-grains*2.1)<1);
    }

    // A distant candidate and an equally massive neighbor still qualify.
    for (int scenario=0; scenario<3; ++scenario) {
        settleHost(s);
        if (scenario==0) disk(s,250,0,14);
        if (scenario==1) disk(s,150,0,62);
        if (scenario==2) {
            disk(s,90,0,14);
        }
        for (int t=0;t<12;++t) s.step();
        CHECK(s.field().grids.size()==(scenario==2 ? 1u : 2u));
        verifyLayers(s);
    }
    // Smaller deposits inside the host's solid gravity circle.
    for (int r : {18,24}) {
        s.clearSpace();
        disk(s,0,0,39);
        for (int i=0;i<120;++i) s.step();
        const auto host = s.field().grids.front().body;
        const int range = s.field().grids.front().rail.range;
        disk(s,range/2,0,r);
        for (int i=0;i<12;++i) s.step();
        CHECK(s.field().grids.size()==1u);
        CHECK(s.field().grids.front().body==host);
        verifyLayers(s);
    }

    // A small fresh deposit well inside a massive host.
    s.clearSpace();
    disk(s,0,0,103);
    for (int i=0;i<120;++i) s.step();
    CHECK(s.field().grids.size()==1);
    const auto hostRange = s.field().grids.front().rail.range;
    disk(s,hostRange/2,0,10);
    for (int i=0;i<20;++i) s.step();
    CHECK(s.field().grids.size()==1);

    // The deposit's center is inside the inner field even if its edge crosses it.
    s.clearSpace();
    disk(s,0,0,80);
    for (int i=0;i<120;++i) s.step();
    const auto innerHostRange = s.field().grids.front().rail.range;
    disk(s,int(innerHostRange*.70),0,18);
    for (int i=0;i<20;++i) s.step();
    CHECK(s.field().grids.size()==1);

    // Six initially separate centers become embedded in one clay body.
    // Contact must persist, then the whole group must finish converging.
    s.clearSpace();
    disk(s,0,0,39);
    for (int i=0;i<5;++i) {
        const auto angle = i*2*std::numbers::pi/5;
        disk(s,std::lround(68*std::cos(angle)),std::lround(68*std::sin(angle)),17);
    }
    s.step();
    CHECK(s.field().grids.size()==6);
    for (int y=-85;y<=85;++y) for (int x=-85;x<=85;++x)
        if (x*x+y*y<=85*85 && !s.planetoid().grid.at(512+x,512+y))
            CHECK(s.spawn(Material::Clay,512+x,512+y));
    const auto count = s.particleCount();
    for (int i=0;i<300;++i) {
        s.step();
        if (i< s.settings().mergerDelay/2) CHECK(s.field().grids.size()==6);
        if (i>=210) CHECK(s.field().grids.size()==1);
        if (i%30==0) verifyLayers(s);
    }
    CHECK(s.particleCount()==count);
    CHECK(std::abs(s.field().grids.front().mass()-count*2.1)<1);

    // A formation-only edit must leave a quiet planet asleep.
    settleHost(s);
    CHECK(s.scheduledCount()==0);
    const auto rev = s.planetoid().grid.revision();
    s.step();
    CHECK(s.scheduledCount()==0 && s.planetoid().grid.revision()==rev);
    s.restoreDefaults();
}
