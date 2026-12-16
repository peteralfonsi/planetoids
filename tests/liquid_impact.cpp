#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

bool impact(sim::Material incoming) {
    using sim::Material;
    sim::Simulation world;
    world.clear();
    const auto center = world.planetoid().gravityCenter;
    auto place = [&](int x, int y, Material m) {
        return world.spawn(m, static_cast<int>(center.x) + x, static_cast<int>(center.y) + y);
    };
    for (int y = -48; y < 48; ++y) {
        for (int x = -48; x < 48; ++x) {
            const double r = std::hypot(x + 0.5, y + 0.5);
            if (r < 48 && !place(x, y, r < 32 ? Material::Sand : r < 45 ? Material::Water : Material::Oil)) return false;
        }
    }
    // Aim a dense block at the right edge of a three-cell oil shell.
    const auto& grid = world.planetoid().grid;
    std::vector<sim::ParticleHandle> dropped;
    for (int x = 60; x < 84; ++x) {
        for (int y = -6; y < 6; ++y) {
            if (!place(x, y, incoming)) return false;
            dropped.push_back(grid.at(static_cast<int>(center.x) + x, static_cast<int>(center.y) + y));
        }
    }
    const auto count = world.particleCount();
    double peak = 0;
    int far = 0;
    for (int tick = 1; tick <= 120; ++tick) {
        world.step();
        if (world.particleCount() != count) return false;
        int raised = 0;
        double rise = 0;
        for (auto h : world.particles().activeHandles()) {
            const auto* p = world.particles().get(h);
            if (!p || grid.at(p->x(), p->y()) != h) return false;
            if (p->material != Material::Oil) continue;
            const double r = std::hypot(p->x() + 0.5 - center.x, p->y() + 0.5 - center.y);
            rise = std::max(rise, r - 48);
            if (r > 52) ++raised;
        }
        peak = std::max(peak, rise);
        far = std::max(far, raised);
    }

    // A blocked impact would also give a low peak. Verify penetration too.
    int inside = 0;
    for (auto h : dropped) {
        const auto* p = world.particles().get(h);
        if (!p || p->material != incoming) return false;
        if (std::hypot(p->x() + 0.5 - center.x, p->y() + 0.5 - center.y) < 48) ++inside;
    }
    std::cout << (incoming == Material::Sand ? "Sand" : "Water")
              << " impact: peak oil rise " << peak << " cells, max oil cells above +4 "
              << far << ", incoming particles inside original surface " << inside << '\n';
    return peak < 10 && far < 30 && inside >= 200;
}

static bool sandDrop() {
    using namespace sim;
    Simulation s;
    s.clearSpace();
    for (int x=-36;x<36;++x) for (int y=-36;y<36;++y)
        if (std::hypot(x+.5,y+.5)<36) s.spawn(Material::Water,256+x,256+y);
    s.step();
    s.spawn(Material::Sand,310,256);
    const auto h=s.planetoid().grid.at(310,256);
    int fastest=0, submerged=0;
    for (int i=0;i<160;++i) {
        auto x=s.particles().get(h)->x();
        s.step();
        int next=s.particles().get(h)->x();
        if (x<290 && x>266) {
            fastest=std::max(fastest,x-next);
            ++submerged;
        }
    }
    std::cout<<"Sand peak step "<<fastest<<", submerged ticks "<<submerged<<std::endl;
    return fastest<=1 && submerged>=40 && s.particles().get(h)->x()<260;
}

int main() {
    if (!sandDrop()) return 1;
    const bool sand = impact(sim::Material::Sand);
    const bool water = impact(sim::Material::Water);
    return sand && water ? 0 : 1;
}
