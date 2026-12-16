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
    return passed ? 0 : 1;
}
