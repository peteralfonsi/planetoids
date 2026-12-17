#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>

int main() {
    sim::Simulation simulation;
    simulation.clear();
    constexpr int side = 96;
    const auto center = simulation.planetoid().gravityCenter;
    for (int y = -side / 2; y < side / 2; ++y) {
        for (int x = -side / 2; x < side / 2; ++x) {
            if (!simulation.spawn(sim::Material::Water, static_cast<int>(center.x) + x,
                                  static_cast<int>(center.y) + y)) return 1;
        }
    }

    // Compare the occupied disk to a circle of equal area. Check both empty
    // interior cells and distant protrusions, including any detached drops.
    const double target = side / std::sqrt(std::numbers::pi);
    bool passed = true;
    for (int tick = 1; tick <= 240; ++tick) {
        simulation.step();
        if (tick % 60 != 0) continue;
        double error = 0;
        for (int y = 0; y < simulation.WorldHeight; ++y) {
            for (int x = 0; x < simulation.WorldWidth; ++x) {
                const double r = std::hypot(x + 0.5 - center.x, y + 0.5 - center.y);
                const bool filled = simulation.planetoid().grid.at(x, y) != 0;
                error = std::max(error, filled ? r - target : target - r);
            }
        }
        std::cout << "Tick " << tick << ", max radial error (cells): " << error << std::endl;
        if (tick >= 180 && (error > 1.0 || simulation.particleCount() != side * side)) passed = false;
    }

    // Hollow Anar + Basalt shellworld with an uneven Water ocean on top:
    // mutual Anar/Basalt support must propagate blockedTicks into the ocean so
    // tangential liquid flow circularizes the surface instead of faceting octagonally.
    sim::Simulation shell(512, 512);
    shell.clearSpace(); shell.setSeed(191); shell.setRadiationEnabled(false); shell.setHeatConductivityScale(0);
    constexpr int cx = 256, cy = 256;
    for (int y = -56; y <= 56; ++y) {
        for (int x = -56; x <= 56; ++x) {
            const double r = std::hypot(double(x), double(y));
            if (r >= 26.0 && r < 33.0) shell.spawn(sim::Material::Anar, cx + x, cy + y);
            else if (r >= 33.0 && r < 40.0) shell.spawn(sim::Material::Basalt, cx + x, cy + y);
            else if (r >= 40.0 && r < 48.0) shell.spawn(sim::Material::Water, cx + x, cy + y);
            else if (y < -45 && std::abs(x) <= 14 && r < 56.0) shell.spawn(sim::Material::Water, cx + x, cy + y);
        }
    }
    for (int t = 0; t < 240; ++t) shell.step();
    const auto sc = shell.field().grids.front().center;
    double maxWaterR = 0.0, minSurfaceR = 1e9;
    int supportedWater = 0, totalWater = 0;
    for (auto h : shell.particles().activeHandles()) {
        const auto* p = shell.particles().get(h);
        if (!p || p->material != sim::Material::Water) continue;
        ++totalWater;
        if (p->blockedTicks > 0) ++supportedWater;
        const double r = std::hypot(p->x() + 0.5 - sc.x, p->y() + 0.5 - sc.y);
        maxWaterR = std::max(maxWaterR, r);
        bool exposed = false;
        for (int dy = -1; dy <= 1 && !exposed; ++dy)
            for (int dx = -1; dx <= 1 && !exposed; ++dx)
                if ((dx || dy) && !shell.planetoid().grid.at(p->x() + dx, p->y() + dy)) exposed = true;
        if (exposed) minSurfaceR = std::min(minSurfaceR, r);
    }
    const double shellSpread = maxWaterR - minSurfaceR;
    std::cout << "Shellworld water: supported=" << supportedWater << "/" << totalWater
              << " maxR=" << maxWaterR << " minSurfaceR=" << minSurfaceR
              << " spread=" << shellSpread << std::endl;
    if (supportedWater * 2 < totalWater || shellSpread > 3.5) passed = false;

    return passed ? 0 : 1;
}
