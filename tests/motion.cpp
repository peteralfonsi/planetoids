#include "Simulation.hpp"
#include <algorithm>
#include <cmath>
#include <iostream>
#include <vector>

using sim::Material;

enum Scene { SandWater, Mixed, OilHalo, OilDrop };

bool fall(Scene scene, const char* name) {
    sim::Simulation world;
    if (scene == Mixed) world.seedDemo(true);
    if (scene == OilDrop) {
        world.clear();
        for (int x = 385; x < 409; ++x)
            for (int y = 244; y < 268; ++y) world.spawn(Material::Oil, x, y);
    }
    const Material tracked = scene == SandWater ? Material::Water : Material::Oil;
    if (scene == OilHalo) {
        for (auto h : world.particles().activeHandles()) {
            auto* p = world.particles().get(h);
            if (!sim::isSolid(p->material)) p->material = tracked;
        }
    }
    int outward = 0, sideways = 0, jumps = 0;
    std::vector<sim::ParticleHandle> handles;
    for (auto h : world.particles().activeHandles())
        if (world.particles().get(h)->material == tracked) handles.push_back(h);
    if (handles.empty()) return false;
    const auto center = world.planetoid().gravityCenter;
    double inward = 0;
    std::vector<sim::Vec2> before(handles.size());
    for (int tick = 0; tick < 150; ++tick) {
        for (size_t i = 0; i < handles.size(); ++i) {
            const auto* p = world.particles().get(handles[i]);
            before[i] = {p->x() + 0.5f - center.x, p->y() + 0.5f - center.y};
        }
        world.step();
        for (size_t i = 0; i < handles.size(); ++i) {
            const auto* p = world.particles().get(handles[i]);
            const auto [x, y] = before[i];
            const float dx = p->x() + 0.5f - center.x - x, dy = p->y() + 0.5f - center.y - y;
            if (!dx && !dy) continue;
            const float r = std::hypot(x, y);
            inward += r - std::hypot(x + dx, y + dy);
            // Exclude the crowded core where lateral flow is intentional.
            if (r < 70) continue;
            if (std::hypot(x + dx, y + dy) > r + 0.01f) ++outward;
            // A dispersed diagonal step still advances at least half a cell
            // inward. Count only near-tangential motion as unwanted drift.
            if (std::abs(x * dy - y * dx) > r * 0.999f && -(x * dx + y * dy) < r * 0.5f) ++sideways;
            if (std::max(std::abs(dx), std::abs(dy)) > 1) ++jumps;
        }
    }
    std::cout << name << " outward " << outward << " sideways " << sideways << " jumps " << jumps
              << " mean fall " << inward / handles.size() << std::endl;
    // Allow occasional contacts and transverse grid steps. A stalled cloud
    // must not pass simply because it has no outward motion.
    return outward < 50 && jumps < 20 && sideways < 400 && inward > 30 * handles.size();
}

bool pour(int interval) {
    sim::Simulation world;
    world.setPowderSwapInterval(interval);
    world.clear();
    for (int y = -40; y < 40; ++y)
        for (int x = -40; x < 40; ++x)
            if (std::hypot(x + 0.5, y + 0.5) < 40) world.spawn(Material::Sand, 256+x, 256+y);
    for (int x = 42; x < 62; ++x)
        for (int y = -5; y < 5; ++y) world.spawn(Material::Iron, 256+x, 256+y);
    bool passed = true;
    const auto& grid = world.planetoid().grid;
    int lastMove = 0;
    for (int tick = 1; tick <= 800; ++tick) {
        const auto revision = grid.revision();
        world.step();
        if (grid.revision() != revision) lastMove = tick;
        if (tick != 15 && tick != 30 && tick != 60 && tick != 200 && tick != 800) continue;
        int grains = 0, entrySide = 0;
        double sum = 0, peak = 0, inner = 100;
        for (auto h : world.particles().activeHandles()) {
            const auto* p = world.particles().get(h);
            const double r = std::hypot(p->x() - 255.5, p->y() - 255.5);
            if (p->material == Material::Iron) {
                ++grains;
                if (p->x() >= 256) ++entrySide;
                sum += r;
                inner = std::min(inner, r);
            } else peak = std::max(peak, r);
        }
        if (grains != 200) return false;
        if (tick == 15 && (inner < 30 || peak > 50)) passed = false;
        // Compare the faster default with the previous three-tick setting.
        if (tick == 60 && interval == 2 && (inner < 7 || inner > 17)) passed = false;
        if (tick == 60 && interval == 3 && (inner < 12 || inner > 32)) passed = false;
        if (tick == 200 && sum / grains > 12) passed = false;
        // Check that the settled pour retains its asymmetry after sinking.
        if (tick == 800 && (entrySide < 175 || sum / grains > 12)) passed = false;
        std::cout << tick << " entry side " << entrySide << " iron mean " << sum / grains << " min " << inner << " sand max " << peak << std::endl;
    }
    std::cout << "Last movement at tick " << lastMove << std::endl;
    return passed && lastMove <= (interval == 2 ? 250 : 370);
}

int main() {
    bool passed = fall(SandWater, "Water in original demo");
    passed &= fall(Mixed, "Oil in mixed demo");
    passed &= fall(OilHalo, "Oil halo");
    passed &= fall(OilDrop, "Dense oil drop");
    sim::Simulation world;
    passed &= world.settings().liquidDelay == 1 && world.settings().powderSwapInterval == 2;
    world.setLiquidDelay(-1);
    world.setPowderSwapInterval(100);
    passed &= world.settings().liquidDelay == 0 && world.settings().powderSwapInterval == sim::MaxDelay;
    passed &= pour(2);
    passed &= pour(3);
    return passed ? 0 : 1;
}
