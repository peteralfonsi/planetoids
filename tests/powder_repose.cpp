#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <vector>

using sim::Material;

struct Pile {
    double height = 0;
    double width = 0;
    int count = 0;
    int moves = 0;
};

Pile settle(Material powder, double angle) {
    sim::Simulation world;
    world.clear();
    const auto center = world.planetoid().gravityCenter;
    const double c = std::cos(angle), s = std::sin(angle);
    // Rotate the shelf and column around gravity to catch grid-aligned bias.
    auto height = [&](double x, double y) { return (x + 0.5 - center.x) * c + (y + 0.5 - center.y) * s - 166; };
    auto across = [&](double x, double y) { return (x + 0.5 - center.x) * s - (y + 0.5 - center.y) * c; };
    for (int y = 0; y < world.WorldHeight; ++y) {
        for (int x = 0; x < world.WorldWidth; ++x) {
            const double z = height(x, y), side = std::abs(across(x, y));
            if (z >= -2 && z < 0 && side < 148) world.spawn(Material::Adamantite, x, y);
            if (z >= 0 && z < 50 && side < 5) world.spawn(powder, x, y);
        }
    }
    const auto count = world.particleCount();
    Pile pile;
    for (int tick = 0; tick < 500; ++tick) {
        std::vector<std::pair<int, int>> before;
        if (tick >= 480) {
            for (auto h : world.particles().activeHandles()) {
                const auto* p = world.particles().get(h);
                if (p->material == powder) before.emplace_back(p->x(), p->y());
            }
        }
        world.step();
        for (auto [x, y] : before) if (!world.planetoid().grid.at(x, y)) ++pile.moves;
    }
    if (count != world.particleCount()) return {};
    double left = 512, right = -512;
    for (auto h : world.particles().activeHandles()) {
        const auto* p = world.particles().get(h);
        if (p->material != powder) continue;
        if (height(p->x(), p->y()) < 0 || world.planetoid().grid.at(p->x(), p->y()) != h) return {};
        pile.height = std::max(pile.height, height(p->x(), p->y()));
        left = std::min(left, across(p->x(), p->y()));
        right = std::max(right, across(p->x(), p->y()));
        ++pile.count;
    }
    pile.width = right - left + 1;
    std::cout << "Material " << int(powder) << ", height " << pile.height
              << ", width " << pile.width << ", late moves " << pile.moves << '\n';
    return pile;
}

int main() {
    for (double degrees : {0., 22.5, 45.}) {
        std::cout << "Shelf rotation " << degrees << " degrees\n";
        const double angle = degrees * std::numbers::pi / 180;
        const auto clay = settle(Material::Clay, angle);
        const auto iron = settle(Material::Iron, angle);
        const auto sand = settle(Material::Sand, angle);
        const auto slurry = settle(Material::Slurry, angle);
        for (auto pile : {clay, iron, sand, slurry})
            if (pile.count < 450 || pile.moves > 10) return 1;
        if (clay.height < 40 || clay.width > 26 || slurry.height > 14) return 1;
        if (iron.width >= sand.width || sand.width * 1.2 >= slurry.width) return 1;
    }
}
