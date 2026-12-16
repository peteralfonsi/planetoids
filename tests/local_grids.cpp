#include "Simulation.hpp"
#include <chrono>
#include <iostream>
#include <stdexcept>
#include <string_view>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

static void travel(int radius) {
    Simulation s(4096,4096);
    s.clear();
    s.setRails({{{1024,2048},{3072,2048},2048,1024,1}});
    for (int y = -radius; y < radius; ++y)
        for (int x = -radius; x < radius; ++x)
            if (std::hypot(x+.5,y+.5) <= radius)
                CHECK(s.spawn(Material::Sand,1024+x,2048+y));
    const auto& world = s.planetoid().grid;
    const auto& g = s.field().grids.front();
    const auto& layer = *g.local;
    const auto h = world.at(1024,2048);
    const auto local = s.particles().get(h)->local;
    for (int tick = 0; tick < 180 && s.scheduledCount(); ++tick) s.step();
    CHECK(layer.sleepingCount() == layer.allocatedChunkCount());
    const auto revision = layer.revision();
    const auto origin = g.center;
    const auto start = std::chrono::steady_clock::now();
    for (int tick = 0; tick < 400; ++tick) {
        s.step();
        CHECK(!s.scheduledCount());
        CHECK(layer.revision() == revision);
        CHECK(world.at(g.center.x,g.center.y) == h);
    }
    const auto elapsed = std::chrono::steady_clock::now()-start;
    CHECK(g.center.x == origin.x+400);
    CHECK(s.particles().get(h)->local == local);
    CHECK(!world.free.allocatedChunkCount());
    CHECK(!s.spawn(Material::Oil,g.center.x,g.center.y));
    std::cout << s.particleCount() << " grains, " << layer.sleepingCount()
              << " sleeping chunks, " << std::chrono::duration<double,std::micro>(elapsed).count()/400
              << " us/tick" << std::endl;
    CHECK(s.spawn(Material::Sand,g.center.x+990,g.center.y));
    s.step();
    CHECK(world.sleeping(g.center.x,g.center.y));
    CHECK(s.eraseAt(g.center.x,g.center.y));
    s.step();
    CHECK(s.scheduledCount());
}

int main(int argc, char** argv) {
    ChunkGrid bits(128,128);
    CHECK(bits.insert(63,2,1) && bits.insert(64,2,2));
    CHECK(bits.rowBits(62,2)==6 && bits.rowBits(-1,2)==0);
    CHECK(bits.move(63,2,0,2,1) && bits.rowBits(-1,2)==2);
    CHECK(bits.erase(64,2,2) && bits.rowBits(62,2)==0);
    // Two blocked runs separated by one pinned cell. Moving the left
    // run first in local space must not cause it to be processed twice.
    Simulation rows(256,256);
    rows.clear();
    rows.setRails({{{128,128},{127,128},1,100,.001f}});
    for (int x : {120,123}) CHECK(rows.spawn(Material::Adamantite,x,128));
    for (int x : {121,122,124,125}) CHECK(rows.spawn(Material::Sand,x,128));
    const auto& rowGrid = rows.planetoid().grid;
    const auto first = rowGrid.at(121,128), last = rowGrid.at(125,128);
    rows.step();
    CHECK(rowGrid.at(121,128)==first && rowGrid.at(125,128)==last);
    CHECK(rows.field().grids.front().center.x==127);
    travel(35);
    if (argc == 2 && std::string_view(argv[1])=="--bench") {
        travel(180);
        travel(564);
    }
    Simulation s(1024,1024);
    s.clear();
    CHECK(s.spawn(Material::Grail,200,200));
    CHECK(s.spawn(Material::Adamantite,900,900));
    const auto& world = s.planetoid().grid;
    const auto anchor = world.at(200,200);
    for (int i=0; i<110; ++i) s.step();
    CHECK(world.sleeping(200,200));
    CHECK(s.configureSource(anchor,s.particleMass(anchor),{1000,0}));
    s.step();
    CHECK(world.at(201,200)==anchor && world.sleeping(201,200));
    CHECK(world.free.sleeping(900,900));
    s.setGravityTool(201,200,3,1);
    s.step();
    CHECK(!world.sleeping(202,200) && world.free.sleeping(900,900));
}
