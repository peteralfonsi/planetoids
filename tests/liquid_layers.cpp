#include "Simulation.hpp"

#include <cmath>
#include <numbers>
#include <iostream>

int main() {
    using sim::Material;
    sim::Simulation sim;
    sim.clear();
    const auto center = sim.planetoid().gravityCenter;
    int oil = 0, water = 0, sand = 0;
    auto place = [&](Material m, int x, int y) {
        if (m == Material::Oil) ++oil;
        if (m == Material::Water) ++water;
        if (m == Material::Sand) ++sand;
        return sim.spawn(m, static_cast<int>(center.x) + x, static_cast<int>(center.y) + y);
    };
    for (int y = -48; y < 48; ++y) {
        for (int x = -48; x < 48; ++x) {
            const double r = std::hypot(x + 0.5, y + 0.5);
            if (r >= 48) continue;
            if (!place(r < 27 ? Material::Sand : r < 43 ? Material::Water : Material::Oil, x, y)) return 1;
        }
    }
    // Drop a column of sand through the north side of the oil shell.
    for (int y = -90; y < -55; ++y) {
        for (int x = -13; x < 13; ++x) {
            if (!place(Material::Sand, x, y)) return 1;
        }
    }
    // Allow for pixel rounding at the ideal water/oil interface and a few
    // isolated droplets. A patch of uncovered water should fail both checks.
    const double limit = std::sqrt((sand + water) / std::numbers::pi) + 1.0;
    const auto& grid = sim.planetoid().grid;
    bool passed = true;
    for (int tick = 1; tick <= 600; ++tick) {
        sim.step();
        if (tick % 50 != 0) continue;
        int exposed = 0, high = 0;
        int oils = 0, waters = 0, sands = 0;
        for (auto h : sim.particles().activeHandles()) {
            const auto* p = sim.particles().get(h);
            if (!p || grid.at(p->x(), p->y()) != h) return 1;
            if (p->material == Material::Oil) ++oils;
            if (p->material == Material::Sand) ++sands;
            if (p->material != Material::Water) continue;
            ++waters;
            const int x = p->x(), y = p->y();
            if (std::hypot(x + 0.5 - center.x, y + 0.5 - center.y) > limit) ++high;
            if (!grid.at(x - 1, y) || !grid.at(x + 1, y) ||
                !grid.at(x, y - 1) || !grid.at(x, y + 1)) ++exposed;
        }
        std::cout << "Tick " << tick << ", exposed water: " << exposed
                  << ", water above expected layer: " << high << '\n';
        if (oils != oil || waters != water || sands != sand) return 1;
        if (tick >= 300 && (exposed > 3 || high > 10)) passed = false;
    }
    return passed ? 0 : 1;
}
