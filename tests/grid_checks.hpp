#pragma once
#include "Simulation.hpp"
#include <stdexcept>
#define CHECK(...) do { if (!(__VA_ARGS__)) throw std::runtime_error(#__VA_ARGS__); } while (false)

inline void verifyLayers(const sim::Simulation& s) {
    const auto& world = s.planetoid().grid;
    std::size_t count = 0;
    auto verify = [&](const sim::ChunkGrid& layer,int owner) {
        layer.regions([&](const sim::ChunkGrid::Region& r){
            int n = 0;
            r.each([&](int x,int y,sim::ParticleHandle h){
                const auto* p = s.particles().get(h);
                CHECK(p && p->owner == owner && p->local == sim::Cell{x,y});
                CHECK(p->frame == (owner < 0 ? nullptr : &layer.offset));
                CHECK(world.at(x+layer.offset.x,y+layer.offset.y)==h);
                ++n;
            });
            CHECK(n==r.count);
            count += n;
        });
    };
    verify(world.free,-1);
    int id = 0;
    for (const auto& g : s.field().grids) {
        verify(*g.local,id++);
        if (g.anchor) CHECK(g.at(0,0)==g.anchor);
    }
    CHECK(count==s.particleCount());
}
