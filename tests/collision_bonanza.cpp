#include "Simulation.hpp"

#include <iostream>
#include <random>
#include <stdexcept>

using namespace sim;

#define CHECK(expr) do { if (!(expr)) { std::cerr << "Check failed: " #expr " at line " << __LINE__ << "\n"; return 1; } } while (0)

int main() {
    // 12-planet collision bonanza: drop 12 planets via placePlanetoid() in
    // randomized nearby locations while the simulation is actively stepping,
    // colliding, and merging (reproducing heavy planet-tool spamming).
    for (std::uint32_t seed : {11U, 29U, 73U}) {
        Simulation s(2048, 2048);
        s.clearSpace();
        s.setSeed(seed);
        std::mt19937 posRng(seed ^ 0x55AA1234U);
        int placed = 0;
        for (int attempt = 0; attempt < 240 && placed < 12; ++attempt) {
            const int px = 1024 + int(posRng() % 520U) - 260;
            const int py = 1024 + int(posRng() % 520U) - 260;
            if (s.placePlanetoid(px, py)) {
                ++placed;
                for (int t = 0; t < 12; ++t) s.step();
            }
        }
        CHECK(placed >= 8);
        for (int t = 0; t < 160; ++t) s.step();
        CHECK(s.particleCount() > 0);
        CHECK(!s.field().grids.empty());
        // Verify grid occupancy consistency: every alive particle is indexed at its world cell.
        for (auto h : s.particles().activeHandles()) {
            const auto* p = s.particles().get(h);
            if (!p) continue;
            CHECK(s.planetoid().grid.at(p->x(), p->y()) == h);
        }
        std::cout << "Bonanza seed " << seed << " passed (placed=" << placed
                  << ", particles=" << s.particleCount()
                  << ", remaining_bodies=" << s.field().grids.size() << ")\n";
    }
    return 0;
}
