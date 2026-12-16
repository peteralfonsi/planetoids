#include "Simulation.hpp"
#include <cmath>
#include <iostream>

using sim::Material;

// Fixed walls isolate the two-cell cycle from motion in the rest of the bed.
bool pit() {
    sim::Simulation world;
    world.clear();
    const char* rows[] = {"#########", "###.##.##", "#########", "#####.###",
                          "#.#....##", "##...##.#", "#.......#", "#.#..#.##"};
    for (int y = 0; y < 8; ++y)
        for (int x = 0; x < 9; ++x)
            if (rows[y][x] == '#') world.spawn(Material::Adamantite, 267 + x, 292 + y);
    world.spawn(Material::Sand, 271, 296);
    const auto& grid = world.planetoid().grid;
    const auto grain = grid.at(271, 296);
    int moves = 0;
    for (int i = 0; i < 120; ++i) {
        world.step();
        if (i >= 40 && grid.at(272, 295) != grain) ++moves;
    }
    std::cout << "Ticks outside filled pit: " << moves << '\n';
    return grain && moves == 0;
}

bool notch() {
    sim::Simulation world;
    world.clear();
    // Three walls around a shallow diagonal opening southwest of the center.
    for (int x = 219; x <= 223; ++x)
        for (int y = 276; y <= 284; ++y)
            if (x != 219 || y != 281) world.spawn(Material::Adamantite, x, y);
    world.spawn(Material::Sand, 218, 280);
    const auto& grid = world.planetoid().grid;
    const auto grain = grid.at(218, 280);
    for (int t = 0; t < 80; ++t) world.step();
    return grain && grid.at(219, 281) == grain;
}

// Drop isolated particles from the same cell with different visual seeds.
// Compare lateral spread after equal fall distances, independent of drift rate.
double spread(Material material) {
    sim::Simulation world;
    double squared = 0, sum = 0;
    constexpr int trials = 256;
    for (int i = 1; i <= trials; ++i) {
        world.clear();
        world.spawn(material, 256, 64, i);
        const auto h = world.planetoid().grid.at(256, 64);
        const auto* p = world.particles().get(h);
        for (int tick = 0; tick < 200 && p->y() < 124; ++tick) {
            const double r = std::hypot(p->x() - 255.5, p->y() - 255.5);
            world.step();
            if (std::hypot(p->x() - 255.5, p->y() - 255.5) > r) return -1;
        }
        if (p->y() != 124) return -1;
        const int offset = p->x() - 256;
        squared += offset * offset;
        sum += offset;
    }
    if (std::abs(sum / trials) > 0.5) return -1;
    return std::sqrt(squared / trials);
}

int main() {
    const auto sand = spread(Material::Sand), water = spread(Material::Water), oil = spread(Material::Oil);
    std::cout << "RMS spread after 60 cells: sand " << sand << ", water " << water << ", oil " << oil << '\n';
    bool ok = pit();
    if (!notch()) { std::cerr << "Diagonal notch failed\n"; ok = false; }
    return ok && sand == 0 && oil > 0.5 && oil < water && water < 4 ? 0 : 1;
}
