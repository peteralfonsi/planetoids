#include "grid_checks.hpp"
#include <cmath>

using namespace sim;
static void box(Simulation& s,int x,int y,int width,int height) {
    for (int j=0;j<height;++j) for (int i=0;i<width;++i)
        CHECK(s.spawn(Material::Water,x+i,y+j));
}
static void ticks(Simulation& s,int n) {
    while (n--) s.step();
    verifyLayers(s);
}
int main() {
    Simulation s;
    s.clearSpace();
    s.setMassResponse(48);
    s.setDriftPercent(0);
    box(s,128,128,40,40);
    ticks(s,1);
    CHECK(s.field().grids.size()==1);
    auto& grids = s.field().grids;
    const auto id = grids.front().body;
    const auto layer = grids.front().local.get();
    const float initial = grids.front().rail.strength;
    box(s,128,88,40,40);
    float last = initial;
    for (int i=0;i<72;++i) {
        s.step();
        CHECK(grids.size()==1 && grids.front().body==id && grids.front().local.get()==layer);
        const float strength = grids.front().rail.strength;
        CHECK(strength>=last-.00001f && strength-last<.014f);
        last = strength;
    }
    CHECK(std::abs(last-2*initial)<.0001f && grids.front().center.y<148);
    // Remove some mass without destroying the planet.
    int removed=0;
    for (int y=64;y<200 && removed<400;++y)
        for (int x=80;x<215 && removed<400;++x) removed+=s.eraseAt(x,y);
    ticks(s,1);
    CHECK(grids.size()==1 && grids.front().rail.strength<last && grids.front().rail.strength>last-.01f);
    ticks(s,50);
    CHECK(std::abs(grids.front().rail.strength-1.12f)<.0001f);
    for (int y=0;y<512;++y) for (int x=0;x<512;++x) s.eraseAt(x,y);
    ticks(s,1);
    CHECK(grids.empty() && !s.gravityAt(148,148).strength);

    // Separated by a narrow physical gap inside one 16-cell discovery bin.
    s.clearSpace();
    s.setMergerDelay(120);
    box(s,91,144,36,36);
    box(s,130,144,36,36);
    ticks(s,1);
    CHECK(grids.size()==2);
    ticks(s,60);
    CHECK(grids.size()==2);
    s.clearSpace();
    box(s,80,180,96,36);
    ticks(s,1);
    CHECK(grids.size()==1);
    const auto originalBody = grids.front().body;
    for (int y=170;y<226;++y) for (int x=120;x<136;++x) s.eraseAt(x,y);
    ticks(s,1);
    CHECK(grids.size()==1 && grids.front().body==originalBody);
    CHECK(s.particleCount()==80*36);

    // Cache invalidation across edits, fields and a chunk boundary.
    s.clearSpace();
    box(s,61,61,8,8);
    auto& w = s.planetoid().grid;
    auto rev = w.revision();
    CHECK(w.free.surrounded(66,66,Material::Water));
    CHECK(s.eraseAt(65,65));
    CHECK(!w.free.surrounded(66,66,Material::Water));
    CHECK(!w.unchanged(62,62,6,rev) && w.unchanged(220,220,6,rev));
    CHECK(s.spawn(Material::Oil,65,65));
    rev = w.revision();
    CHECK(s.mixPair(65,65,66,66));
    CHECK(!w.unchanged(62,62,6,rev));
    CHECK(w.unchanged(62,62,6,rev,true));
    rev = w.revision();
    s.setGravityTool(80,80,5,1);
    ticks(s,1);
    CHECK(!w.unchanged(62,62,6,rev));
}
