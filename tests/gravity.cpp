#include "Simulation.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <stdexcept>
#include <vector>

using namespace sim;
#define CHECK(...) do { if (!(__VA_ARGS__)) { std::cerr << "line " << __LINE__ << ": " #__VA_ARGS__ << '\n'; std::exit(1); } } while (false)

static void consistent(const Simulation& s) {
    const auto& grid = s.planetoid().grid;
    int total = 0, attached = 0, indexed = 0;
    for (auto h : s.particles().activeHandles()) {
        const auto* p = s.particles().get(h);
        if (!p) continue;
        CHECK(grid.at(p->x(), p->y()) == h);
        ++total;
        if (p->owner < 0) {
            CHECK(grid.free.at(p->x(),p->y()) == h && !p->frame);
            continue;
        }
        CHECK(!grid.free.at(p->x(),p->y()));
        CHECK(p->material != Material::Adamantite);
        const auto& g = s.field().grids.at(p->owner);
        CHECK(g.at(p->x() - g.center.x, p->y() - g.center.y) == h);
        ++attached;
    }
    int cells = 0;
    for (int y = 0; y < grid.height(); ++y)
        for (int x = 0; x < grid.width(); ++x) cells += grid.at(x,y) != 0;
    for (const auto& g : s.field().grids) {
        const int r = g.rail.range;
        for (int y = -r; y < r; ++y)
            for (int x = -r; x < r; ++x) indexed += g.at(x,y) != 0;
    }
    CHECK(total == cells && std::size_t(total) == s.particleCount() && attached == indexed);
}

static void rigidTravel() {
    Simulation s(128,128);
    for (auto delta : {Cell{20,0}, Cell{-20,0}, Cell{0,-20}, Cell{20,20}, Cell{-20,10}}) {
        s.clear();
        const Rail rail{{64,64}, {64+delta.x,64+delta.y}, 120, 18, 0.001f};
        s.setRails({rail});
        std::vector<ParticleHandle> packed;
        for (int y = -2; y <= 2; ++y)
            for (int x = -2; x <= 2; ++x) {
                CHECK(s.spawn(Material::Sand, 64+x, 64+y));
                packed.push_back(s.planetoid().grid.at(64+x,64+y));
            }
        for (int t = 1; t <= 130; ++t) {
            s.step();
            const auto& g = s.field().grids[0];
            CHECK(g.center == rail.position(t));
            if (t == 60) CHECK(g.center == Cell{64+delta.x/2, 64+delta.y/2});
            if (t >= 120) CHECK(g.center == rail.finish);
            int i = 0;
            for (int y = -2; y <= 2; ++y)
                for (int x = -2; x <= 2; ++x) CHECK(g.at(x,y) == packed[i++]);
            consistent(s);
        }
    }
    bool rejected = false;
    try { s.setRails({{{10,10},{13,10},2,10}}); }
    catch (const std::invalid_argument&) { rejected = true; }
    CHECK(rejected && s.field().grids.size() == 1);
}

static void sweepAndBlock() {
    Simulation s(128,128);
    s.clear();
    s.setRails({{{10,64},{90,64},160,10,0.001f}});
    s.spawn(Material::Sand, 45,64, 123);
    s.spawn(Material::Adamantite, 60,64);
    s.spawn(Material::Oil, 22,100);
    const auto& grid = s.planetoid().grid;
    const auto dust = grid.at(45,64), rock = grid.at(60,64);
    auto* p = s.particles().get(dust);
    p->temperature = 517;
    CHECK(p->owner == -1);
    bool caught = false;
    for (int i = 0; i < 160; ++i) {
        s.step();
        consistent(s);
        caught |= p->owner == 0;
        CHECK(grid.at(60,64) == rock && grid.at(22,100) && p->x() <= 59);
    }
    CHECK(caught && p->owner == -1 && p->x() == 59 && p->temperature == 517 && p->visualSeed == 123);
    s.setRails({{{125,60},{127,60},2,9,0.001f}});
    s.spawn(Material::Iron,127,60);
    s.step();
    s.step();
    CHECK(grid.at(127,60));
    consistent(s);
}

static void transfer(bool returnPass) {
    Simulation s(128,128);
    s.clear();
    const int end = returnPass ? 64 : 70;
    s.setRails({{{44,64},{44,64},0,36,0.001f}, {{110,64},{end,64},110-end,36,0.001f}});
    s.spawn(Material::Iron,58,64,421);
    auto h = s.planetoid().grid.at(58,64);
    auto* p = s.particles().get(h);
    CHECK(p->owner == 0);
    int changes = 0;
    for (int i = 0; i < 50; ++i) {
        const int before = p->owner, x = p->x();
        s.step();
        if (p->owner != before) {
            CHECK(p->owner == 1 - before);
            // Only the previous frame may translate the grain on the handoff tick.
            CHECK(p->x() == x - before);
            ++changes;
        }
        CHECK(std::abs(p->x() - x) <= 1 && p->visualSeed == 421);
        consistent(s);
    }
    CHECK(changes == (returnPass ? 2 : 1));
    CHECK(p->owner == (returnPass ? 0 : 1) && p->x() < 58);
    CHECK(s.eraseAt(p->x(),p->y()));
    CHECK(s.spawn(Material::Adamantite,60,60));
    s.step();
    CHECK(!s.particles().get(h));
    consistent(s);
}

static void forces() {
    Simulation s(128,128);
    s.clear();
    s.setRails({{{44,64},{44,64},0,36}, {{84,64},{84,64},0,36}});
    CHECK(s.gravityAt(64,64).strength == 0 && s.gravityAt(10,10).strength == 0);
    CHECK(s.gravityAt(63,64).x < 0 && s.gravityAt(65,64).x > 0);
    CHECK(s.field().owner(63,64,1) == 1 && s.field().owner(60,64,1) == 0);
    s.spawn(Material::Sand,12,12);
    for (int i = 0; i < 100; ++i) s.step();
    CHECK(s.planetoid().grid.sleeping(12,12));
    const auto* p = s.particles().get(s.planetoid().grid.at(12,12));
    s.setGravityTool(22,12,1,1);
    const auto weak = s.gravityAt(12.5f,12.5f);
    s.setGravityTool(22,12,10,1);
    CHECK(weak.x > 0 && s.gravityAt(12.5f,12.5f).strength > weak.strength);
    for (int i = 0; i < 4; ++i) s.step();
    const int pulled = p->x();
    CHECK(pulled > 12 && p->owner == -1);
    s.setGravityTool(22,12,10,-1);
    CHECK(s.gravityAt(12.5f,12.5f).x < 0);
    for (int i = 0; i < 8; ++i) s.step();
    CHECK(p->x() < pulled);
    s.setGravityTool(0,0,0,0);
    const int released = p->x();
    for (int i = 0; i < 10; ++i) s.step();
    CHECK(p->x() == released && !s.field().tool.sign);
}

static void collision() {
    Simulation s(128,128);
    s.clear();
    s.setRails({{{28,62},{100,62},160,35}, {{100,66},{28,66},160,35}});
    for (int y=48; y<80; ++y)
        for (int x=20; x<36; ++x) {
            s.spawn(Material::Water,x,y);
            s.spawn(Material::Sand,127-x,y);
        }
    const auto count = s.particleCount();
    for (int i = 0; i < 240; ++i) {
        s.step();
        CHECK(s.particleCount() == count);
        consistent(s);
    }
    s.clear();
    CHECK(s.field().grids.empty() && !s.particleCount());
}

static void anchorEdits() {
    Simulation s;
    const auto& grid = s.planetoid().grid;
    CHECK(s.field().grids.size() == 1 && s.field().grids[0].anchor == grid.at(256,256));
    s.clear();
    CHECK(s.spawn(Material::Grail, 100, 100));
    const auto a = grid.at(100, 100);
    CHECK(s.particleMass(a) == 2500);
    CHECK(s.spawn(Material::Water, 300, 300));
    CHECK(s.particleMass(grid.at(300,300)) == 1);
    const auto mass1 = s.gravityAt(130, 100).strength;
    CHECK(s.source(a)->rail.range == 160 && s.particles().get(a)->owner == 0);
    CHECK(s.configureSource(a, 10000, {500,-250}));
    CHECK(s.particleMass(a) == 10000);
    CHECK(s.source(a)->rail.range == 320 && s.gravityAt(130,100).strength > mass1);
    CHECK(s.spawn(Material::Sand, 101, 100));
    CHECK(!s.mixPair(100,100,101,100));
    s.setGravityTool(100,100,20,-1);
    for (int i = 1; i <= 12; ++i) {
        s.step();
        CHECK(grid.at(100+i/2,100-i/4) == a);
        CHECK(s.source(a)->at(0,0) == a);
    }
    s.setGravityTool(0,0,0,0);
    CHECK(s.spawn(Material::Adamantite,107,97));
    s.step();
    s.step();
    CHECK(grid.at(106,97) == a && s.source(a)->center == Cell{106,97});
    CHECK(s.spawn(Material::Grail, 150, 100));
    const auto b = grid.at(150,100);
    CHECK(s.source(b)->at(0,0) == b);
    CHECK(s.eraseAt(106,97));
    CHECK(!s.source(a) && s.source(b)->at(0,0) == b && s.particles().get(b)->owner == 0);
    CHECK(!s.configureSource(a, 2500, {}));
    CHECK(s.eraseAt(150,100));
    CHECK(s.gravityAt(150,110).strength == 0);
    CHECK(s.spawn(Material::Grail, 150,100));
    CHECK(s.configureSource(grid.at(150,100), 250, {0,0}));
    s.step();
    consistent(s);
}

static void softCapture() {
    Simulation s(320,320);
    s.clear();
    s.setRails({{{100,150},{120,150},20,100,0.001f}});
    for (int y : {190,232,249}) s.spawn(Material::Sand,100,y);
    const auto& grid = s.planetoid().grid;
    const auto* inner = s.particles().get(grid.at(100,190));
    const auto* middle = s.particles().get(grid.at(100,232));
    const auto* rim = s.particles().get(grid.at(100,249));
    for (int i = 1; i <= 20; ++i) {
        s.step();
        CHECK(inner->x() == 100+i && rim->x() == 100);
    }
    CHECK(middle->x() > 106 && middle->x() < 114);
    consistent(s);
}

// A slow moving source crosses just above a stationary source in a packed
// layer. A previously full 5x5 neighborhood marks a genuinely buried cell.
static void slowPass(Material material) {
    Simulation s(160,160);
    s.clear();
    const auto& grid = s.planetoid().grid;
    CHECK(s.spawn(Material::Grail,80,72));
    CHECK(s.spawn(Material::Grail,96,88));
    const auto moving = grid.at(96,88);
    CHECK(s.configureSource(moving, 2500, {-40,0}));
    for (int y = 56; y <= 104; ++y)
        for (int x = 56; x < 120; ++x)
            if (std::hypot(x-88,y-80) < 23) s.spawn(material,x,y);
    const auto count = s.particleCount();
    int holes = 0;
    std::vector<Cell> buried;
    for (int tick = 1; tick <= 900; ++tick) {
        const bool sample = tick >= 250 && tick % 25 == 0;
        if (sample) {
            buried.clear();
            for (int y = 61; y <= 99; ++y) {
                for (int x = 60; x <= 110; ++x) {
                    bool full = true;
                    for (int dy = -2; full && dy <= 2; ++dy)
                        for (int dx = -2; dx <= 2; ++dx)
                            if (!grid.at(x+dx, y+dy)) { full = false; break; }
                    if (full) buried.push_back({x,y});
                }
            }
            CHECK(buried.size() > 500);
        }
        s.step();
        CHECK(s.particleCount() == count && grid.at(96 - tick/25,88) == moving);
        if (sample) {
            for (auto cell : buried) holes += !grid.at(cell.x,cell.y);
            consistent(s);
        }
    }
    std::cout << "Slow pass, material " << int(material) << ", new interior holes " << holes << '\n';
    CHECK(holes == 0);
}

static void flyby() {
    Simulation s(10240, 10240);
    s.seedFlyby();
    const auto handles = s.particles().activeHandles();
    std::vector<int> origin;
    int rings[2]{}, dust = 0;
    for (auto h : handles) {
        const auto& p = *s.particles().get(h);
        origin.push_back(p.owner);
        if (p.material == Material::Grail) {
            CHECK(s.source(h) && s.source(h)->at(0,0) == h);
            continue;
        }
        if (p.owner < 0) {
            CHECK(s.gravityAt(p.x() + 0.5f, p.y() + 0.5f).strength == 0);
            ++dust;
        } else {
            const auto c = s.field().grids[p.owner].center;
            const auto r = std::hypot(p.x() + 0.5f - c.x, p.y() + 0.5f - c.y);
            CHECK(r > 61 && r < 106);
            ++rings[p.owner];
        }
    }
    CHECK(rings[0] > 2500 && rings[1] > 2500 && dust > 200);
    int exchanged = 0, captured = 0, innerDust = 0;
    for (int tick = 1; tick <= 1000; ++tick) {
        s.step();
        CHECK(s.particleCount() == handles.size());
        if (tick == 480) {
            const auto& a = s.field().grids[0];
            const auto& b = s.field().grids[1];
            CHECK(a.center.x == b.center.x && b.center.y - a.center.y == 64);
        }
        if (tick % 20) continue;
        exchanged = captured = innerDust = 0;
        for (std::size_t i = 0; i < handles.size(); ++i) {
            const auto* p = s.particles().get(handles[i]);
            CHECK(p && s.planetoid().grid.at(p->x(), p->y()) == handles[i]);
            if (p->owner < 0) continue;
            const auto& g = s.field().grids.at(p->owner);
            CHECK(g.at(p->x() - g.center.x, p->y() - g.center.y) == handles[i]);
            if (p->material == Material::Grail) {
                CHECK(g.anchor == handles[i] && g.at(0,0) == handles[i]);
                continue;
            }
            if (origin[i] < 0) {
                ++captured;
                if (std::hypot(p->x() - g.center.x, p->y() - g.center.y) < 80) ++innerDust;
            }
            else if (origin[i] != p->owner) ++exchanged;
        }
    }
    CHECK(2 * innerDust > captured);
    CHECK(exchanged > 50 && captured > 50 && captured < dust);
    std::cout << "After flyby: " << exchanged << " ring transfers, " << captured
              << " of " << dust << " dust grains captured.\n";
    s.seedDemo();
    CHECK(s.field().grids.size() == 1 && s.field().grids[0].anchor && !s.field().tool.sign);
}

int main() {
    anchorEdits();
    softCapture();
    rigidTravel();
    sweepAndBlock();
    transfer(false);
    transfer(true);
    forces();
    collision();
    slowPass(Material::Water);
    slowPass(Material::Sand);
    flyby();
    std::cout << "Rail alignment, capture, blocking, transfer, forces and collision passed.\n";
}
