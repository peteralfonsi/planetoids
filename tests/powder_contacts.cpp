#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>

using sim::Material;

bool spikes(Material material) {
    sim::Simulation world;
    world.clear();
    for (int x = 195; x < 317; ++x) world.spawn(Material::Adamantite, x, 105);
    for (int x = 218; x < 294; ++x)
        for (int y = 95; y < 105; ++y) world.spawn(material, x, y);
    for (int x = 226; x <= 286; x += 10)
        for (int y = 85; y < 95; ++y) world.spawn(material, x, y);
    const auto count = world.particleCount();
    for (int i = 0; i < 200; ++i) world.step();
    int height = 0;
    for (auto h : world.particles().activeHandles()) {
        const auto* p = world.particles().get(h);
        height = std::max(height, 95 - p->y());
    }
    std::cout << "Material " << int(material) << " remaining spike height " << height << '\n';
    return height <= 5 && count == world.particleCount();
}

void bed(sim::Simulation& world, bool wet) {
    world.clear();
    for (int x = -52; x < 52; ++x) {
        for (int y = -52; y < 52; ++y) {
            const double r = std::hypot(x + 0.5, y + 0.5);
            if (r < 40) world.spawn(Material::Sand, 256 + x, 256 + y);
            else if (wet && r < 52) world.spawn(Material::Water, 256 + x, 256 + y);
        }
    }
}

bool clayColumn() {
    sim::Simulation world;
    bed(world, false);
    for (int x = -6; x < 6; ++x)
        for (int y = -75; y < -40; ++y) world.spawn(Material::Clay, 256 + x, 256 + y);
    for (int t = 0; t < 60; ++t) world.step();
    // A slurry pour beside the pillar must reach it without replacing the clay.
    for (int x = -22; x < -6; ++x)
        for (int y = -68; y < -40; ++y) world.spawn(Material::Slurry, 256 + x, 256 + y);
    int contacts = 0;
    const auto& grid = world.planetoid().grid;
    for (int t = 0; t < 300; ++t) {
        world.step();
        for (int y = 181; y < 216; ++y) {
            const auto* a = world.particles().get(grid.at(249, y));
            const auto* b = world.particles().get(grid.at(250, y));
            if (a && b && a->material == Material::Slurry && b->material == Material::Clay) ++contacts;
        }
    }
    double inner = 100, spread = 0;
    int clay = 0;
    for (auto h : world.particles().activeHandles()) {
        const auto* p = world.particles().get(h);
        if (p->material != Material::Clay) continue;
        ++clay;
        inner = std::min(inner, std::hypot(p->x() - 255.5, p->y() - 255.5));
        spread = std::max(spread, std::abs(p->x() - 255.5));
    }
    std::cout << "Clay contacts " << contacts << ", inner radius " << inner << ", half width " << spread << '\n';
    return contacts && clay == 420 && inner >= 38 && spread < 10;
}

bool pour(bool wet) {
    sim::Simulation world;
    bed(world, wet);
    for (int x = 55; x < 80; ++x)
        for (int y = -7; y < 7; ++y) world.spawn(Material::Iron, 256 + x, 256 + y);
    const auto count = world.particleCount();
    int high = 0, grains = 0;
    double iron = 0;
    for (int t = 1; t <= 300; ++t) {
        world.step();
        if (t != 50 && t != 300) continue;
        high = grains = 0;
        iron = 0;
        for (auto h : world.particles().activeHandles()) {
            const auto* p = world.particles().get(h);
            if (!p || world.planetoid().grid.at(p->x(), p->y()) != h) return false;
            const double r = std::hypot(p->x() - 255.5, p->y() - 255.5);
            if (p->material == Material::Sand && r > 47) ++high;
            if (p->material == Material::Iron) {
                ++grains;
                iron += r;
            }
        }
        std::cout << (wet ? "Wet" : "Dry") << " tick " << t << ", raised sand " << high
                  << ", mean iron radius " << iron / 350 << '\n';
        if (grains != 350 || high > 40 || world.particleCount() != count) return false;
    }
    return iron / grains < 13;
}

int main() {
    bool ok = spikes(Material::Sand);
    ok &= spikes(Material::Clay);
    ok &= clayColumn();
    ok &= pour(false);
    ok &= pour(true);
    return ok ? 0 : 1;
}
