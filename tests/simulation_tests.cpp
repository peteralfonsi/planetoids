#include "ChunkGrid.hpp"
#include "ParticlePool.hpp"
#include "Simulation.hpp"

#include <cstdlib>
#include <cmath>
#include <cstdint>
#include <iostream>

namespace {

void check(bool condition, const char* expression, int line) {
    if (!condition) {
        std::cerr << "CHECK failed at line " << line << ": " << expression << "\n";
        std::exit(1);
    }
}

#define CHECK(expression) check(static_cast<bool>(expression), #expression, __LINE__)

float radius(const sim::Particle& particle, const sim::Planetoid& planetoid) {
    const float dx = static_cast<float>(particle.x()) + 0.5f - planetoid.gravityCenter.x;
    const float dy = static_cast<float>(particle.y()) + 0.5f - planetoid.gravityCenter.y;
    return std::sqrt(dx * dx + dy * dy);
}

void assertGridMatchesPool(const sim::Simulation& simulation) {
    std::size_t checked = 0;
    for (const auto handle : simulation.particles().activeHandles()) {
        const auto* particle = simulation.particles().get(handle);
        if (!particle) continue;
        CHECK(simulation.planetoid().grid.at(particle->x(), particle->y()) == handle);
        ++checked;
    }
    CHECK(checked == simulation.particleCount());
}

} // namespace

int main() {
    {
        sim::ParticlePool pool;
        const auto first = pool.create(sim::Material::Sand, 4, 5, 12345);
        const auto* particle = pool.get(first);
        CHECK(particle != nullptr);
        CHECK(particle->visualSeed == 12345);
        CHECK(pool.destroy(first));
        CHECK(pool.get(first) == nullptr);

        const auto second = pool.create(sim::Material::Water, 8, 9, 54321);
        CHECK(second != first); // Reused slot, new generation.
        CHECK(pool.get(first) == nullptr);
        CHECK(pool.get(second) != nullptr);
    }

    {
        sim::ChunkGrid grid(128, 128);
        constexpr sim::ParticleHandle a = 0x0000000100000001ULL;
        constexpr sim::ParticleHandle b = 0x0000000100000002ULL;
        CHECK(grid.insert(63, 63, a));
        CHECK(grid.insert(64, 63, b));
        CHECK(grid.swapCells(63, 63, a, 64, 63, b)); // across chunk boundary
        CHECK(grid.at(63, 63) == b);
        CHECK(grid.at(64, 63) == a);
        CHECK(grid.move(64, 63, 65, 63, a));
        CHECK(grid.at(64, 63) == 0);
        CHECK(grid.at(65, 63) == a);
        CHECK(grid.allocatedChunkCount() == 2);
    }

    {
        // Denser powder should exchange inward with lighter liquid when the
        // pair is radially misordered. The handles/identities remain stable.
        sim::Simulation simulation;
        simulation.clear();
        CHECK(simulation.spawn(sim::Material::Water, 256, 256, 111));
        CHECK(simulation.spawn(sim::Material::Sand, 257, 256, 222));

        sim::ParticleHandle liquidHandle = 0;
        sim::ParticleHandle powderHandle = 0;
        for (const auto handle : simulation.particles().activeHandles()) {
            const auto* p = simulation.particles().get(handle);
            if (p && p->material == sim::Material::Water) liquidHandle = handle;
            if (p && p->material == sim::Material::Sand) powderHandle = handle;
        }
        CHECK(liquidHandle != 0 && powderHandle != 0);

        simulation.step();
        const auto* liquid = simulation.particles().get(liquidHandle);
        const auto* powder = simulation.particles().get(powderHandle);
        CHECK(liquid && powder);
        CHECK(radius(*powder, simulation.planetoid()) < radius(*liquid, simulation.planetoid()));
        CHECK(simulation.planetoid().grid.at(powder->x(), powder->y()) == powderHandle);
        CHECK(simulation.planetoid().grid.at(liquid->x(), liquid->y()) == liquidHandle);
        assertGridMatchesPool(simulation);
    }

    {
        // Equal-density particles should not spontaneously stratify. Placing
        // both within the low-gravity central dead zone keeps this a pure test
        // of deterministic density ordering rather than ordinary movement.
        sim::Simulation simulation;
        simulation.clear();
        CHECK(simulation.spawn(sim::Material::Sand, 255, 255, 31));
        CHECK(simulation.spawn(sim::Material::Sand, 256, 256, 32));
        const auto handles = simulation.particles().activeHandles();
        CHECK(handles.size() == 2);
        const auto* firstBefore = simulation.particles().get(handles[0]);
        const auto* secondBefore = simulation.particles().get(handles[1]);
        const int firstX = firstBefore->x();
        const int firstY = firstBefore->y();
        const int secondX = secondBefore->x();
        const int secondY = secondBefore->y();
        for (int i = 0; i < 20; ++i) simulation.step();
        const auto* firstAfter = simulation.particles().get(handles[0]);
        const auto* secondAfter = simulation.particles().get(handles[1]);
        CHECK(firstAfter && secondAfter);
        CHECK(firstAfter->x() == firstX && firstAfter->y() == firstY);
        CHECK(secondAfter->x() == secondX && secondAfter->y() == secondY);
    }

    {
        // A free particle should drift inward. From a 45-degree start, the
        // accumulated continuous vector should preserve symmetry rather than
        // repeatedly snapping to a preferred cardinal/diagonal direction.
        sim::Simulation simulation;
        simulation.clear();
        CHECK(simulation.spawn(sim::Material::Sand, 390, 390, 9876));
        const auto handle = simulation.particles().activeHandles().front();
        for (int i = 0; i < 45; ++i) simulation.step();
        const auto* particle = simulation.particles().get(handle);
        CHECK(particle != nullptr);
        CHECK(particle->x() < 390 && particle->y() < 390);
        CHECK(particle->x() == particle->y());
        assertGridMatchesPool(simulation);
    }

    {
        // Pinned debug solids are obstacles: they neither move nor participate
        // in density sorting, even when a lighter particle is radially inside.
        sim::Simulation simulation;
        simulation.clear();
        CHECK(simulation.spawn(sim::Material::Sand, 257, 256, 7001));
        CHECK(simulation.spawn(sim::Material::Adamantite, 258, 256, 7002));

        sim::ParticleHandle solidHandle = 0;
        for (const auto handle : simulation.particles().activeHandles()) {
            const auto* particle = simulation.particles().get(handle);
            if (particle && particle->material == sim::Material::Adamantite) solidHandle = handle;
        }
        CHECK(solidHandle != 0);
        for (int i = 0; i < 20; ++i) simulation.step();

        const auto* solid = simulation.particles().get(solidHandle);
        CHECK(solid != nullptr);
        CHECK(solid->x() == 258 && solid->y() == 256);
        CHECK(simulation.planetoid().grid.at(258, 256) == solidHandle);
        assertGridMatchesPool(simulation);
    }

    {
        // A blocked liquid particle can search along the local tangent for an
        // open inward route. It advances only one tangential cell this tick.
        sim::Simulation simulation;
        simulation.clear();
        simulation.setLiquidSearchDistance(1);
        CHECK(simulation.spawn(sim::Material::Adamantite, 299, 256, 7101));
        CHECK(simulation.spawn(sim::Material::Water, 300, 256, 7102));

        sim::ParticleHandle liquidHandle = 0;
        for (const auto handle : simulation.particles().activeHandles()) {
            const auto* particle = simulation.particles().get(handle);
            if (particle && particle->material == sim::Material::Water) liquidHandle = handle;
        }
        CHECK(liquidHandle != 0);
        auto* liquid = simulation.particles().get(liquidHandle);
        CHECK(liquid != nullptr);
        liquid->motionX = -1.25f; // Force an attempted inward step on the next tick.
        simulation.step();

        liquid = simulation.particles().get(liquidHandle);
        CHECK(liquid != nullptr);
        CHECK(liquid->x() == 300);
        CHECK(std::abs(static_cast<int>(liquid->y()) - 256) == 1);
        CHECK(simulation.planetoid().grid.at(liquid->x(), liquid->y()) == liquidHandle);
        assertGridMatchesPool(simulation);
    }

    {
        // The tangent search can follow a connected run of liquid and shift
        // that run one cell toward an inward vacancy, rather than teleporting
        // the original particle across the pool.
        sim::Simulation simulation;
        simulation.clear();
        simulation.setLiquidSearchDistance(8);
        CHECK(simulation.spawn(sim::Material::Adamantite, 299, 256, 7151));
        CHECK(simulation.spawn(sim::Material::Adamantite, 300, 257, 7152));
        CHECK(simulation.spawn(sim::Material::Water, 300, 256, 7153));
        CHECK(simulation.spawn(sim::Material::Water, 300, 255, 7154));

        sim::ParticleHandle firstLiquidHandle = 0;
        sim::ParticleHandle secondLiquidHandle = 0;
        for (const auto handle : simulation.particles().activeHandles()) {
            const auto* particle = simulation.particles().get(handle);
            if (!particle || particle->material != sim::Material::Water) continue;
            if (particle->visualSeed == 7153) firstLiquidHandle = handle;
            if (particle->visualSeed == 7154) secondLiquidHandle = handle;
        }
        CHECK(firstLiquidHandle != 0 && secondLiquidHandle != 0);
        auto* firstLiquid = simulation.particles().get(firstLiquidHandle);
        CHECK(firstLiquid != nullptr);
        firstLiquid->motionX = -1.25f;
        simulation.step();

        firstLiquid = simulation.particles().get(firstLiquidHandle);
        const auto* secondLiquid = simulation.particles().get(secondLiquidHandle);
        CHECK(firstLiquid && secondLiquid);
        CHECK(firstLiquid->x() == 300 && firstLiquid->y() == 255);
        CHECK(secondLiquid->x() == 299 && secondLiquid->y() == 255);
        CHECK(simulation.planetoid().grid.at(300, 255) == firstLiquidHandle);
        CHECK(simulation.planetoid().grid.at(299, 255) == secondLiquidHandle);
        assertGridMatchesPool(simulation);
    }

    {
        // Search distance zero disables the extended liquid search; settings
        // are clamped so the debug slider cannot create unreasonable values.
        sim::Simulation simulation;
        simulation.clear();
        simulation.setLiquidSearchDistance(-10);
        CHECK(simulation.settings().liquidSearchDistance == 0);
        simulation.setLiquidSearchDistance(sim::MaxLiquidSearchDistance + 100);
        CHECK(simulation.settings().liquidSearchDistance == sim::MaxLiquidSearchDistance);

        simulation.clear();
        simulation.setLiquidSearchDistance(0);
        CHECK(simulation.spawn(sim::Material::Adamantite, 299, 256, 7201));
        CHECK(simulation.spawn(sim::Material::Water, 300, 256, 7202));
        sim::ParticleHandle liquidHandle = 0;
        for (const auto handle : simulation.particles().activeHandles()) {
            const auto* particle = simulation.particles().get(handle);
            if (particle && particle->material == sim::Material::Water) liquidHandle = handle;
        }
        auto* liquid = simulation.particles().get(liquidHandle);
        CHECK(liquid != nullptr);
        liquid->motionX = -1.25f;
        simulation.step();
        liquid = simulation.particles().get(liquidHandle);
        CHECK(liquid != nullptr);
        CHECK(liquid->x() == 300 && liquid->y() == 256);
    }

    {
        sim::Simulation simulation;
        CHECK(simulation.particleCount() > 0);
        for (int i = 0; i < 240; ++i) simulation.step();
        assertGridMatchesPool(simulation);

        simulation.clear();
        CHECK(simulation.particleCount() == 0);
        CHECK(simulation.spawn(sim::Material::Sand, 256, 256, 9876));
        CHECK(simulation.particleCount() == 1);
    }

    {
        // In the four-material demo, each successive layer should sit farther
        // out on average. Allow irregular interfaces and some trapped grains.
        sim::Simulation simulation;
        simulation.seedDemo(true);
        const auto count = simulation.particleCount();
        for (int i = 0; i < 600; ++i) simulation.step();
        CHECK(simulation.particleCount() == count);
        assertGridMatchesPool(simulation);
        double previous = 0;
        for (auto material : {sim::Material::Iron, sim::Material::Sand,
                              sim::Material::Water, sim::Material::Oil}) {
            double total = 0;
            int n = 0;
            for (auto handle : simulation.particles().activeHandles()) {
                const auto* p = simulation.particles().get(handle);
                if (!p || p->material != material) continue;
                total += radius(*p, simulation.planetoid());
                ++n;
            }
            CHECK(n > 0);
            CHECK(total / n > previous + 2);
            previous = total / n;
        }
    }

    std::cout << "Simulation tests passed.\n";
    return 0;
}
