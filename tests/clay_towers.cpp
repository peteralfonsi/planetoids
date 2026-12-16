#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <queue>
#include <vector>

using sim::Material;
using sim::Simulation;

// Flood the air outside the dry tower. Count any empty cells cut off
// from it, including cavities between the tower and its base.
int trappedAir(const Simulation& world) {
    const auto& grid = world.planetoid().grid;
    std::vector<bool> outside(grid.width() * grid.height());
    std::queue<std::pair<int, int>> pending;
    int empty = grid.width() * grid.height() - int(world.particleCount());
    auto visit = [&](int x, int y) {
        if (!grid.inBounds(x, y) || grid.at(x, y)) return;
        const int index = x + y * grid.width();
        if (outside[index]) return;
        outside[index] = true;
        pending.emplace(x, y);
        --empty;
    };
    visit(0, 0);
    while (!pending.empty()) {
        auto [x, y] = pending.front();
        pending.pop();
        visit(x + 1, y);
        visit(x - 1, y);
        visit(x, y + 1);
        visit(x, y - 1);
    }
    return empty;
}

bool drop(double angle, int width, int offset, Material liquid) {
    Simulation world;
    world.clear();
    const double c = std::cos(angle), s = std::sin(angle);
    const auto center = world.planetoid().gravityCenter;
    auto height = [&](int x, int y) {
        return (x + 0.5 - center.x) * s + (center.y - y - 0.5) * c - 78;
    };
    auto lateral = [&](int x, int y) {
        return (x + 0.5 - center.x) * c + (y + 0.5 - center.y) * s - offset;
    };
    for (int y = 0; y < world.WorldHeight; ++y) {
        for (int x = 0; x < world.WorldWidth; ++x) {
            const double z = height(x, y), side = std::abs(lateral(x, y));
            if (z >= -2 && z < 0 && side < 88) world.spawn(Material::Adamantite, x, y);
            if (z >= 18 && z < 50 && side < width * 0.5) world.spawn(Material::Clay, x, y);
        }
    }

    const auto count = world.particleCount();
    for (int i = 0; i < 240; ++i) world.step();
    const int holes = trappedAir(world);
    auto peak = [&] {
        double top = 0;
        for (auto h : world.particles().activeHandles()) {
            const auto* p = world.particles().get(h);
            if (p->material == Material::Clay) top = std::max(top, height(p->x(), p->y()));
        }
        return top;
    };
    const double dry = peak();
    if (count != world.particleCount()) return false;

    for (int y = 0; y < world.WorldHeight; ++y)
        for (int x = 0; x < world.WorldWidth; ++x)
            if (height(x, y) > 0 && height(x, y) < 40 && std::abs(lateral(x, y)) < 30)
                world.spawn(liquid, x, y);

    const auto flooded = world.particleCount();
    double lowest = dry;
    for (int i = 0; i < 240; ++i) {
        world.step();
        if (i % 20 == 19) lowest = std::min(lowest, peak());
    }
    std::cout << "Angle " << angle << ", width " << width << ", holes " << holes
              << ", dry height " << dry << ", minimum wet height " << lowest << '\n';
    return holes <= 2 && dry >= 20 && dry < 45 && lowest >= dry - 2 &&
           flooded > count && world.particleCount() == flooded;
}

bool sandGrooves() {
    Simulation world;
    world.clear();
    for (int x = 160; x < 352; ++x) world.spawn(Material::Adamantite, x, 105);
    for (int x = 200; x < 312; ++x)
        for (int y = 90; y < 105; ++y)
            if (x % 6 || y > 92) world.spawn(Material::Sand, x, y);
    for (int t = 0; t < 180; ++t) world.step();
    for (int x = 218; x < 294; ++x)
        for (int y = 91; y < 105; ++y)
            if (!world.planetoid().grid.at(x, y)) return false;
    return true;
}

bool sink() {
    Simulation world;
    world.clear();
    for (int x = 235; x < 277; ++x)
        for (int y = 229; y < 283; ++y) world.spawn(Material::Water, x, y);
    world.spawn(Material::Clay, 256, 228);
    const auto h = world.planetoid().grid.at(256, 228);
    for (int t = 0; t < 100; ++t) world.step();
    const auto* clay = world.particles().get(h);
    return clay && clay->y() > 245;
}

int main() {
    bool ok = true;
    for (double angle : {0., 0.22, 0.39, 0.785398})
        for (int width : {5, 10}) ok &= drop(angle, width, 0, Material::Water);
    ok &= drop(0, 6, 13, Material::Oil);
    if (!sink()) { std::cerr << "Unsupported clay failed to sink\n"; ok = false; }
    if (!sandGrooves()) { std::cerr << "Sand grooves did not fill\n"; ok = false; }
    return ok ? 0 : 1;
}
