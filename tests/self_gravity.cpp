#include "grid_checks.hpp"
#include <iostream>
using namespace sim;
static void box(Simulation& s,Material m,int x,int y,int w,int h) {
    for (int i=0;i<w;++i) for (int j=0;j<h;++j) CHECK(s.spawn(m,x+i,y+j));
}
static void run(Simulation& s, int n=12) {
    while (n--) s.step();
    verifyLayers(s);
}

static void clayImpact() {
    Simulation s;
    s.setRandomNames(false);
    // A narrow clay tip makes contact before the rest of the moving body.
    s.clearSpace();
    s.setDriftPercent(0);
    box(s,Material::Clay,80,108,40,40);
    box(s,Material::Clay,120,125,24,6);
    box(s,Material::Clay,151,104,48,48);
    run(s,1);
    CHECK(s.field().grids.size()==2);
    const auto left = s.field().grids[1].center;
    CHECK(left.x<120);
    s.pushTool({float(left.x),float(left.y)},20);
    s.pushTool({float(left.x+12),float(left.y)},20);
    s.pushTool({},0);
    run(s,22);
    CHECK(s.field().grids.size()==2);
    CHECK(s.field().grids[1].center.x>left.x+9);
    CHECK(s.particleCount()==4048);
}

int main() {
    clayImpact();
    Simulation s;
    s.setRandomNames(false);
    for (int sign : {-1,0,1}) {
        s.clearSpace();
        box(s,Material::Clay,112,112,32,32);
        run(s,1);
        if (sign) s.setGravityTool(160,128,12,sign);
        else {
            s.pushTool({128,128},10);
            s.pushTool({140,128},10);
            s.pushTool({},0);
        }
        run(s,10);
        s.setGravityTool(0,0,0,0);
        const auto x = s.field().grids.front().center.x;
        run(s,24);
        CHECK((s.field().grids.front().center.x-x)*(sign<0 ? -1 : 1)>=2);
        CHECK(s.particleCount()==1024);
    }
    s.clearSpace();
    CHECK(!s.gravityAt(10,10).strength);
    box(s,Material::Adamantite,10,10,50,50);
    box(s,Material::Water,96,96,40,25);
    CHECK(s.eraseAt(96,96));
    run(s);
    CHECK(s.field().grids.empty());
    CHECK(s.spawn(Material::Water,96,96) || s.spawn(Material::Water,95,96));
    run(s);
    CHECK(s.field().grids.size()==1);
    const auto& g = s.field().grids.front();
    CHECK(g.natural() && g.mass()==1000 && g.center==Cell{116,109});
    CHECK(g.rail.range==101 && s.gravityAt(75,109).x>0);
    CHECK(!s.gravityAt(0,109).strength);
    s.setGravityRadius(48);
    run(s,1);
    CHECK(s.field().grids.front().rail.range==48);
    s.setFormationMass(2000);
    run(s,1);
    CHECK(s.field().grids.empty());
    s.restoreDefaults();
    run(s,1);
    CHECK(s.field().grids.size()==1);
    s.clearSpace();
    box(s,Material::Iron,96,96,16,24);
    box(s,Material::Water,112,96,16,24);
    run(s);
    CHECK(s.field().grids.size()==1);
    CHECK(s.field().grids.front().mass()==1728);
    CHECK(s.field().grids.front().center.x==108);
    CHECK(s.spawn(Material::Grail,380,380));
    const auto anchor = s.planetoid().grid.at(380,380);
    s.setFormationMass(3000);
    run(s);
    CHECK(s.field().grids.size()==1 && s.source(anchor));
    CHECK(s.eraseAt(380,380));
    run(s);
    CHECK(s.field().grids.empty() && !s.gravityAt(20,20).strength);
    s.restoreDefaults();
    // Isolated dust cannot bridge a pair of otherwise independent bodies.
    s.clearSpace();
    s.setDriftPercent(0);
    box(s,Material::Water,64,224,32,32);
    box(s,Material::Water,384,224,32,32);
    for (int x=97;x<384;x+=16) CHECK(s.spawn(Material::Oil,x,240));
    run(s);
    CHECK(s.field().grids.size()==2);
    // Add a dense bridge, then cut it. Handle identity must survive both changes.
    const auto saved = s.planetoid().grid.at(80,240);
    for (int y=232;y<236;++y) for (int x=96;x<384;++x)
        if (!s.planetoid().grid.at(x,y)) CHECK(s.spawn(Material::Water,x,y));
    run(s);
    CHECK(s.field().grids.size()==2 && s.particles().get(saved));
    for (int y=192;y<288;++y) for (int x=160;x<352;++x) s.eraseAt(x,y);
    run(s);
    CHECK(s.field().grids.size()==2 && s.particles().get(saved));

    // A packed square against a wall cannot carry its center through the wall.
    s.clearSpace();
    s.setDriftPercent(100);
    box(s,Material::Water,128,128,32,32);
    box(s,Material::Adamantite,160,80,1,128);
    run(s);
    s.setGravityTool(190,144,20,1);
    const auto before = s.field().grids.front().center;
    run(s,1);
    CHECK(s.field().grids.front().center==before);
    run(s,23);
    for (int y=80;y<208;++y) CHECK(s.planetoid().grid.free.at(160,y));
    // Liquid can compress against the wall. Its center must remain
    // supported by the actual mass, and no water may cross the wall.
    double mean = 0;
    for (auto h : s.particles().activeHandles()) {
        auto* p = s.particles().get(h);
        if (!p || p->material!=Material::Water) continue;
        CHECK(p->x()<160);
        mean += (p->x()+.5)/1024;
    }
    CHECK(std::abs(s.field().grids.front().center.x-mean)<3);
    s.restoreDefaults();
    // Dense independent patches exercise the body cap and deterministic
    // selection. Unselected matter still occupies the universal grid.
    s.clearSpace();
    s.setFormationMass(100);
    s.setGravityRadius(32);
    for (int j=0;j<6;++j) for (int i=0;i<6;++i)
        box(s,Material::Water,32+i*80,32+j*80,10,10);
    run(s);
    CHECK(s.field().grids.size()==32 && s.particleCount()==3600);
    CHECK(s.field().grids[26].name=="Planetoid AA");
    CHECK(s.planetoid().grid.free.at(432,432));
    s.restoreDefaults();
    s.seedAccretion();
    s.setImpactHeating(0);
    s.planetoid().field.grids[0].name="Dune";
    s.planetoid().field.grids[0].hue=270;
    CHECK(s.field().grids.size()==2);
    const auto count = s.particleCount();
    const float mass = s.field().grids[0].mass()+s.field().grids[1].mass();
    const auto separation = [&] {
        return std::abs(s.field().grids[0].center.x-s.field().grids[1].center.x);
    };
    const int initial = separation();
    double lastWaterX = 0, impactX = 0, impactWidth = 0;
    int contactSamples = 0;
    for (int i=0;i<12;++i) {
        for (int t=0;t<100;++t) {
            if (i>=4) {
                s.step();
                if (i==5 && t==99) CHECK(s.field().grids.size()==1);
                // Track the actual water, independent of which grid owns it.
                // Ten-tick windows smooth out integer steps during impact.
                if (i<6 && t%10==9 && s.field().grids.size()==2) {
                    const auto& water = s.field().grids[1];
                    if (water.blocked || water.contactGroup) {
                        double sum = 0, sumY = 0, sumYY = 0;
                        int drops = 0;
                        for (auto h : s.particles().activeHandles()) {
                            const auto* p = s.particles().get(h);
                            if (!p || (p->material!=Material::Water && p->material!=Material::Steam)) continue;
                            sum += p->x();
                            sumY += p->y();
                            sumYY += double(p->y())*p->y();
                            ++drops;
                        }
                        CHECK(drops>0);
                        const double waterX = sum/drops;
                        const double width = std::sqrt(sumYY/drops-std::pow(sumY/drops,2));
                        if (contactSamples==2) {
                            CHECK(impactX-waterX>5.5);
                            CHECK(width-impactWidth>.25);
                        }
                        if (!contactSamples) {
                            impactX = waterX;
                            impactWidth = width;
                        }
                        // A barely moving blob passed the monotonicity check.
                        // Require compression and lateral spread during contact.
                        if (contactSamples==5) {
                            CHECK(impactX-waterX>7);
                            CHECK(width>impactWidth+1);
                        }
                        if (contactSamples) CHECK(lastWaterX-waterX>.15);
                        ++contactSamples;
                        lastWaterX = waterX;
                    }
                }
                continue;
            }
            CHECK(s.field().grids.size()==2);
            const auto& before = s.field().grids[1];
            const float pos = before.center.x+before.displayOffset().x;
            s.step();
            CHECK(s.field().grids.size()==2);
            const auto& water = s.field().grids[1];
            const float travel = pos-water.center.x-water.displayOffset().x;
            // The rings accelerate from rest. Fractional travel should
            // follow the integrated velocity through the whole approach.
            CHECK(travel>=-.001f && travel<.45f);
            CHECK(std::abs(travel+water.impulse.x)<.003f);
            if (i==0 && t<79) {
                if (t%10==9) {
                    // Radius-weighted eighth harmonic of the water cloud.
                    double star = 0, weight = 0;
                    for (auto h : s.particles().activeHandles()) {
                        const auto* p = s.particles().get(h);
                        if (!p || p->material!=Material::Water) continue;
                        const double x=p->x()+.5-water.center.x, y=p->y()+.5-water.center.y;
                        star += (x*x+y*y)*std::cos(8*std::atan2(y,x));
                        weight += x*x+y*y;
                    }
                    CHECK(std::abs(star)<.06*weight);
                }
                continue;
            }
            if (t%20!=19) continue;
            double xx=0, yy=0;
            for (auto h : s.particles().activeHandles()) {
                const auto* p = s.particles().get(h);
                if (!p || p->material!=Material::Water) continue;
                CHECK(p->owner==1);
                const double x=p->x()+.5-water.center.x, y=p->y()+.5-water.center.y;
                xx+=x*x;
                yy+=y*y;
            }
            const double stretch = std::sqrt(xx/yy);
            if (i<2) CHECK(stretch>.9 && stretch<1.2);
            if (i==3 && t==99) CHECK(stretch>1.15 && stretch<1.45);
            for (int y=-21;y<=21;++y) for (int x=-21;x<=21;++x)
                if (x*x+y*y<21*21) CHECK(water.at(x,y));
        }
        verifyLayers(s);
        CHECK(s.particleCount()==count);
        if (!i) CHECK(s.field().grids.size()==2 && separation()<initial);
        float total = 0;
        for (const auto& body : s.field().grids) total += body.mass();
        CHECK(total==mass);
        std::cout << (i+1)*100 << " ticks";
        for (const auto& body : s.field().grids)
            std::cout << " center " << body.center.x << "," << body.center.y << " mass " << body.mass();
        std::cout << std::endl;
    }
    CHECK(s.field().grids.size()==1);
    CHECK(contactSamples>=6); // Covers the 50-tick compression and spread checks.
    CHECK(s.field().grids.front().name=="Dune" && s.field().grids.front().hue==270);
    s.seedFlyby();
    CHECK(!s.selfGravity() && s.field().grids.size()==2);
    run(s);
}
