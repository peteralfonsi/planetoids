#include "Simulation.hpp"
#include <cmath>
#include <iostream>

using sim::Material;

bool layers() {
    sim::Simulation s;
    s.clear();
    for (int y = -45; y < 45; ++y)
        for (int x = -45; x < 45; ++x) {
            const double r = std::hypot(x + .5, y + .5);
            if (r < 45) s.spawn(r < 30 ? Material::Sand : Material::Iron, x + 256, y + 256);
        }
    const auto count = s.particleCount();
    for (int i = 0; i < 600; ++i) s.step();
    double cosine = 0, sine = 0, peak = 0;
    int iron = 0, outside = 0;
    for (auto h : s.particles().activeHandles()) {
        const auto* p = s.particles().get(h);
        if (p->material != Material::Iron) continue;
        const double x = p->x() - 255.5, y = p->y() - 255.5;
        const double phase = 8 * std::atan2(y, x);
        cosine += std::cos(phase);
        sine += std::sin(phase);
        peak = std::max(peak, std::hypot(x, y));
        if (std::hypot(x, y) >= 37) ++outside;
        ++iron;
    }
    const double bias = std::hypot(cosine, sine) / iron;
    std::cout << "Iron eighth harmonic " << bias << ", outer radius " << peak << ", beyond 37 " << outside << '\n';
    // Allow an uneven boundary without accepting a large eightfold bias
    // or a substantial amount of iron stranded in the original outer shell.
    return count == s.particleCount() && bias < .020 && outside < .05 * iron;
}

// An off-center core has a sloping boundary even though the denser
// powder is underneath. Friction should keep it from slowly recentering.
bool tiltedCore(Material core, Material cover, int offset) {
    sim::Simulation s;
    s.clear();
    for (int y = -40; y < 40; ++y)
        for (int x = -40; x < 40; ++x) {
            if (std::hypot(x + .5, y + .5) >= 40) continue;
            const bool inside = std::hypot(x + .5 - offset, y + .5) < 22;
            s.spawn(inside ? core : cover, x + 256, y + 256);
        }
    const auto count = s.particleCount();
    for (int i = 0; i < 600; ++i) s.step();
    double sum = 0;
    int grains = 0;
    for (auto h : s.particles().activeHandles()) {
        const auto* p = s.particles().get(h);
        if (p->material != core) continue;
        sum += p->x() - 255.5;
        ++grains;
    }
    const double shift = sum / grains;
    std::cout << "Core " << int(core) << " offset " << offset << " -> " << shift << '\n';
    return count == s.particleCount() && shift > offset * .75;
}

bool invertedPair() {
    sim::Simulation s;
    s.clear();
    // A full inward step still outweighs sand/slurry friction.
    s.spawn(Material::Adamantite, 256, 280);
    s.spawn(Material::Slurry, 256, 281);
    s.spawn(Material::Sand, 256, 282);
    const auto& grid = s.planetoid().grid;
    const auto sand = grid.at(256, 282);
    s.step();
    return grid.at(256, 281) == sand;
}

bool column() {
    sim::Simulation s;
    s.clear();
    for (int y = 140; y < 200; ++y)
        for (int x = 237; x <= 275; ++x) s.spawn(Material::Water, x, y);
    for (int i = 0; i < 600; ++i) s.step();
    int outside = 0;
    for (auto h : s.particles().activeHandles()) {
        const auto* p = s.particles().get(h);
        if (std::hypot(p->x() - 255.5, p->y() - 255.5) > 32) ++outside;
    }
    std::cout << "Drops beyond radius 32 after 600 ticks " << outside << '\n';
    return s.particleCount() == 2340 && outside < 400;
}

int main() {
    bool ok = layers();
    ok &= tiltedCore(Material::Sand, Material::Slurry, 10);
    ok &= tiltedCore(Material::Iron, Material::Sand, 4);
    ok &= invertedPair();
    ok &= column();
    return ok ? 0 : 1;
}
