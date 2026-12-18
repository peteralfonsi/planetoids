#include "Simulation.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <tuple>
#include <vector>

using namespace sim;

static std::vector<std::tuple<int, int, int, std::uint32_t>> snapshot(const Simulation& s) {
    std::vector<std::tuple<int, int, int, std::uint32_t>> out;
    for (auto h : s.particles().activeHandles()) {
        const auto* p = s.particles().get(h);
        if (!p) continue;
        out.emplace_back(p->x(), p->y(), int(p->material), p->visualSeed);
    }
    std::sort(out.begin(), out.end());
    return out;
}

int main() {
    Simulation a(10240, 10240), b(10240, 10240);
    a.seedPlanetoids(0x11A57A);
    b.seedPlanetoids(0x11A57A);
    if (a.particleCount() != b.particleCount() || snapshot(a) != snapshot(b)) {
        std::cerr << "repro\n";
        return 1;
    }
    if (a.field().grids.size() < 10 || a.field().grids.size() > 30 ||
        b.field().grids.size() != a.field().grids.size()) {
        std::cerr << "count " << a.field().grids.size() << "\n";
        return 1;
    }

    double bodyMass = 0, sourceMass = 0;
    for (auto h : a.particles().activeHandles()) {
        const auto* p = a.particles().get(h);
        if (!p || p->material == Material::Grail || p->material == Material::Adamantite) {
            std::cerr << "unexpected material\n";
            return 1;
        }
        if (p->body != 0) bodyMass += p->mass;
    }
    for (const auto& g : a.field().grids) {
        if (!g.natural() || g.name.empty()) {
            std::cerr << "not natural/name\n";
            return 1;
        }
        sourceMass += g.mass();
        if (g.center.x < 0 || g.center.y < 0 ||
            g.center.x >= a.planetoid().grid.width() ||
            g.center.y >= a.planetoid().grid.height()) {
            std::cerr << "bounds\n";
            return 1;
        }
    }
    if (std::abs(bodyMass - sourceMass) > 2.0) {
        std::cerr << "mass " << bodyMass << " source " << sourceMass << "\n";
        return 1;
    }

    // No overlapping inner gravity radii on spawn.
    for (std::size_t i = 0; i < a.field().grids.size(); ++i) {
        for (std::size_t j = i + 1; j < a.field().grids.size(); ++j) {
            const auto& x = a.field().grids[i];
            const auto& y = a.field().grids[j];
            const float distance = std::hypot(float(x.center.x - y.center.x), float(x.center.y - y.center.y));
            if (distance <= x.inner() + y.inner() + 10) {
                std::cerr << "overlap " << distance << " vs " << x.inner() + y.inner() << "\n";
                return 1;
            }
        }
    }

    // Deterministic reload + naming toggle checks.
    a.seedPlanetoids(0x11A57A);
    if (a.particleCount() != b.particleCount() || a.field().grids.size() != b.field().grids.size() ||
        snapshot(a) != snapshot(b)) {
        std::cerr << "reload: count=" << a.particleCount() << "/" << b.particleCount()
                  << " grids=" << a.field().grids.size() << "/" << b.field().grids.size() << "\n";
        return 1;
    }
    auto& first = a.planetoid().field.grids.front();
    a.setRandomNames(false);
    const auto original = first.name;
    a.setRandomNames(true);
    const auto generated = first.name;
    if (generated.empty() || generated == original) return 1;
    first.name = "Home";
    first.renamed = true;
    a.setRandomNames(false);
    if (first.name != "Home") return 1;
    a.setRandomNames(true);
    a.seedPlanetoids(0x11A57A);
    if (a.field().grids.front().name != generated || snapshot(a) != snapshot(b)) return 1;
    a.setRandomNames(false);
    if (a.field().grids.front().name != original) return 1;

    // Sample across 6 seeds to verify the 0.19.10 planetary diversity table:
    // atmospheres, temperature regimes, liquids, moons (strictly lighter than hosts),
    // giants, and additional features.
    bool sawAtmo = false, sawIceball = false, sawHot = false, sawMolten = false;
    bool sawWater = false, sawOil = false, sawAmmonia = false;
    bool sawGiant = false, sawMoons = false, sawRing = false;
    bool sawFusedSolid = false, sawFusedQuartz = false;
    for (unsigned seed = 1; seed <= 6; ++seed) {
        a.seedPlanetoids(seed);
        const auto& grids = a.field().grids;
        int freeDebris = 0;
        for (auto h : a.particles().activeHandles()) {
            const auto* p = a.particles().get(h);
            if (!p) continue;
            if (isGas(p->material)) sawAtmo = true;
            if (p->temperature < -3.f && p->material != Material::Cryolite) sawIceball = true;
            if (p->temperature > 40.f && p->temperature < 100.f) sawHot = true;
            if (p->temperature > 1000.f && p->material != Material::Calorite) sawMolten = true;
            if (p->material == Material::Water) sawWater = true;
            if (p->material == Material::Oil || p->material == Material::FrozenOil) sawOil = true;
            if (p->material == Material::LiquidAmmonia) sawAmmonia = true;
            if (p->owner < 0 && !isGas(p->material) && (p->vx != 0.f || p->vy != 0.f)) ++freeDebris;
            if (p->solidGroup != 0) {
                sawFusedSolid = true;
                if (p->material == Material::Quartz) sawFusedQuartz = true;
            }
        }
        if (freeDebris >= 50) sawRing = true;

        int pairs = 0;
        for (const auto& host : grids) {
            if (host.mass() > 35000.f) sawGiant = true;
            int hostMoons = 0;
            for (const auto& sat : grids)
                if (sat.orbitPrimary == host.body) ++hostMoons;
            for (const auto& sat : grids) {
                if (sat.orbitPrimary != host.body) continue;
                if (host.mass() <= sat.mass()) {
                    std::cerr << "moon outweighs host on seed " << seed << "\n";
                    return 1;
                }
                const float x = float(sat.center.x - host.center.x);
                const float y = float(sat.center.y - host.center.y);
                const float r = std::hypot(x, y);
                if (r > std::max(host.outer(), sat.outer())) continue;
                ++pairs;
                const float vx = sat.impulse.x - host.impulse.x;
                const float vy = sat.impulse.y - host.impulse.y;
                const float v2r = (vx * vx + vy * vy) * r;
                const float gm = 0.00288f * (host.mass() + sat.mass());
                const bool badSingle = hostMoons == 1 &&
                    (std::abs(x * vx + y * vy) > 0.01f || std::abs(v2r - gm) > 0.02f);
                const bool badMulti = hostMoons > 1 &&
                    (std::abs(v2r - gm) > gm * 0.75f);
                if (r <= host.inner() || x * vy - y * vx <= 0 || badSingle || badMulti) {
                    std::cerr << "bad moon orbit on seed " << seed
                              << " hostMoons=" << hostMoons << " r=" << r << " inner=" << host.inner()
                              << " cross=" << (x * vy - y * vx) << " v2r=" << v2r << " gm=" << gm << "\n";
                    return 1;
                }
            }
        }
        if (pairs >= 2) sawMoons = true;
    }
    if (!sawAtmo || !sawIceball || !sawHot || !sawMolten ||
        !sawWater || !sawOil || !sawAmmonia || !sawGiant || !sawMoons || !sawRing ||
        !sawFusedSolid || !sawFusedQuartz) {
        std::cerr << "diversity missing: atmo=" << sawAtmo << " ice=" << sawIceball
                  << " hot=" << sawHot << " molten=" << sawMolten
                  << " water=" << sawWater << " oil=" << sawOil << " nh3=" << sawAmmonia
                  << " giant=" << sawGiant << " moons=" << sawMoons << " ring=" << sawRing
                  << " fused=" << sawFusedSolid << " quartz=" << sawFusedQuartz << "\n";
        return 1;
    }

    // Small-world fallback.
    Simulation small(512, 512);
    small.seedPlanetoids(42);
    if (small.field().grids.size() != 3) {
        std::cerr << "small fallback centers " << small.field().grids.size() << "\n";
        return 1;
    }

    // Powder coexistence: flecks of differing density embedded in rock stay put.
    Simulation coexist(256, 256);
    coexist.clearSpace();
    coexist.setSeed(197);
    coexist.setRadiationEnabled(false);
    coexist.setHeatConductivityScale(0);
    for (int y = -28; y <= 28; ++y)
        for (int x = -28; x <= 28; ++x)
            if (x * x + y * y <= 28 * 28) coexist.spawn(Material::Basalt, 128 + x, 128 + y);
    struct FleckCheck { int x, y; Material m; };
    const FleckCheck checks[] = {
        {128 + 14, 128, Material::Soil},
        {128 - 14, 128, Material::Sulfur},
        {128, 128 + 14, Material::Carbon},
        {128, 128 - 14, Material::Iron},
    };
    for (const auto& fc : checks) {
        coexist.eraseAt(fc.x, fc.y);
        coexist.spawn(fc.m, fc.x, fc.y);
    }
    for (int t = 0; t < 120; ++t) coexist.step();
    for (const auto& fc : checks) {
        const auto* p = coexist.particles().get(coexist.planetoid().grid.at(fc.x, fc.y));
        if (!p || p->material != fc.m) {
            std::cerr << "Fleck drifted from (" << fc.x << "," << fc.y << ")\n";
            return 1;
        }
    }
    std::cout << "planetoids_scenario checks passed\n";
}
