#include "ChunkRenderer.hpp"
#include "Brush.hpp"
#include "WorldPixels.hpp"
#include <iostream>

int main() {
    using sim::Material;
    const ui::TemperatureScale scale;
    const auto cold=scale.color(sim::MinTemperature), hot=scale.color(sim::MaxTemperature);
    if(cold.r!=148 || cold.b!=211 || hot.r!=255 || hot.g!=0 || hot.b!=255) return 1;
    if(scale.color(20).a!=255 || scale.color(-1e6).r!=cold.r || scale.color(1e6).b!=hot.b) return 1;
    // Incandescence starts at the Draper point, grows monotonically, and
    // follows integrated blackbody color from red through white.
    const auto below=ui::blackbodyGlow(525), dim=ui::blackbodyGlow(600);
    const auto warm=ui::blackbodyGlow(1800), reference=ui::blackbodyGlow(5000), bright=ui::blackbodyGlow(sim::MaxTemperature);
    if(below.intensity!=0 || dim.intensity<=0 || dim.color.r<=dim.color.g ||
       !(dim.intensity<warm.intensity && warm.intensity<bright.intensity) ||
       !(dim.radius<warm.radius && warm.radius<reference.radius && reference.radius<bright.radius) ||
       bright.color.r!=255 || bright.color.g!=255 || bright.color.b!=255 ||
       std::abs(reference.intensity-1)>.001 || std::abs(reference.radius-8)>.001 ||
       std::abs(ui::blackbodyAuraOpacity(reference.intensity)-.85f)>.001 ||
       ui::blackbodyAuraExtraOpacity(reference.intensity)!=0 ||
       ui::blackbodyAuraOpacity(bright.intensity)<=ui::blackbodyAuraOpacity(reference.intensity) ||
       ui::blackbodyAuraExtraOpacity(bright.intensity)<=0) return 1;
    sim::Simulation hotVisual(256,256); hotVisual.clearSpace(); hotVisual.setRadiationEnabled(false);
    hotVisual.spawn(Material::Adamantite,100,100,1);
    ui::ChunkImage hotImage;
    auto prepareHot=[&](bool incandescent) {
        bool changed=false;
        hotVisual.planetoid().grid.free.regions([&](const sim::ChunkGrid::Region& r) {
            changed=hotImage.prepare(r,hotVisual.particles(),false,0,0,false,hotVisual.thermalRevision(),{},incandescent);
        });
        return changed;
    };
    if(!prepareHot(true) || prepareHot(true)) return 1;
    hotVisual.setTemperature(100,100,300);
    if(prepareHot(true)) return 1; // cold temperature changes need no upload
    hotVisual.setTemperature(100,100,600);
    if(!prepareHot(true)) return 1;
    std::vector<Color> hotPixels;
    ui::rasterize(hotPixels,hotVisual,false,0,{100,100,1,1,1},0,false,{},true);
    const auto glowTint=hotPixels[0];
    ui::rasterize(hotPixels,hotVisual,false,0,{100,100,1,1,1},0,false,{},false);
    if(glowTint.r==hotPixels[0].r && glowTint.g==hotPixels[0].g && glowTint.b==hotPixels[0].b) return 1;
    hotVisual.setTemperature(100,100,601);
    if(prepareHot(true)) return 1; // same quantized glow bucket
    hotVisual.setTemperature(100,100,9000);
    if(!prepareHot(true)) return 1;
    hotVisual.setTemperature(100,100,20);
    if(!prepareHot(true)) return 1; // cooling removes a cached glow
    if(!prepareHot(false)) return 1; // non-normal views remove the tint
    sim::Simulation world;
    world.clear();
    constexpr int w = sim::Simulation::WorldWidth, h = sim::Simulation::WorldHeight;
    std::vector<Color> pixels(w * h);
    world.spawn(Material::Water, 0, 0, 1);
    world.spawn(Material::Oil, w - 1, h - 1, 2);
    world.spawn(Material::Adamantite, 1, 0, 3);
    ui::rasterize(pixels, world, true, 0, {0, 0, w, h, 1});
    if (pixels[0].a != 255 || pixels.back().a != 255 || pixels[1].a != 255) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    if (!pixels[w].a || !pixels[w * (h - 1) - 1].a || pixels[w - 1].a || pixels[w * (h - 1)].a) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    if (pixels[w].a < 35 || pixels[w].a > 90) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    const auto silver = pixels[1];
    bool sparkled = false, blue = false;
    for (unsigned frame = 1; frame <= 101; ++frame) {
        const auto c = ui::grain(Material::Adamantite, 3, frame);
        if (c.r == 255 && c.g > c.b) sparkled = true;
        if (c.b > c.r + 60) blue = true;
    }
    if (!sparkled || !blue) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    for(float t : {-273.15f,-100.f,0.f,100.f,200.f,1000.f,9726.85f}) {
        if(std::abs(scale.valueAt(scale.position(t))-t)>.02f) return 1;
        const auto a=scale.color(t-.001f), b=scale.color(t+.001f);
        if(std::abs(int(a.r)-b.r)>2 || std::abs(int(a.g)-b.g)>2 || std::abs(int(a.b)-b.b)>2) return 1;
    }
    const auto waterDark=ui::grain(Material::Water,5,0,1);
    const auto waterLight=ui::grain(Material::Water,5,0,12);
    if(waterDark.a!=255 || waterLight.a!=255 || waterDark.r==waterLight.r) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    ui::rasterize(pixels, world, false, 0, {0, 0, w, h, 1});
    if (pixels[w].a || pixels[1].r != silver.r || world.particleCount() != 3) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    world.setTemperature(0,0,1000);
    const auto heatVersion=world.thermalRevision();
    ui::rasterize(pixels,world,false,0,{0,0,w,h,1},0,true);
    const auto expected=scale.color(1000);
    if(pixels[0].r!=expected.r || pixels[0].g!=expected.g || pixels[0].b!=expected.b || pixels[w].a) return 1;
    world.setTemperature(0,0,2000);
    if(world.thermalRevision()==heatVersion) return 1;
    // Depletion changes the same particle's color and invalidates both the
    // zoomed-out raster and the cached chunk image without moving the grain.
    sim::Simulation decayed(256,256); decayed.clearSpace(); decayed.setRadiationEnabled(false);
    decayed.spawn(Material::Bremsstrahlite,100,100,123);
    auto* source=decayed.particles().get(decayed.planetoid().grid.at(100,100));
    source->countdown=1; source->aux0=1;
    std::vector<Color> sample;
    ui::rasterize(sample,decayed,false,0,{100,100,1,1,1});
    const Color active=sample[0];
    ui::ChunkImage decayImage;
    auto prepareDecay=[&] {
        bool changed=false;
        decayed.planetoid().grid.free.regions([&](const sim::ChunkGrid::Region& r) {
            changed=decayImage.prepare(r,decayed.particles(),false,0,0);
        });
        return changed;
    };
    if(!prepareDecay() || prepareDecay()) return 1;
    const auto visualBefore=decayed.visualRevision();
    decayed.advanceRadiation();
    if(source->countdown!=0 || decayed.visualRevision()==visualBefore || !prepareDecay()) return 1;
    ui::rasterize(sample,decayed,false,0,{100,100,1,1,1});
    if(sample[0].a!=255 || sample[0].r==active.r || sample[0].g>=active.g) return 1;
    world.clear();
    ui::Brush brush;
    const auto& grid = world.planetoid().grid;
    // Two samples nearly a world apart should leave a continuous line.
    brush.stroke(world, Material::Adamantite, false, 0, 0, 1);
    brush.stroke(world, Material::Adamantite, false, 510, 255, 1);
    for (int x = 0; x <= 510; ++x) {
        if (!grid.at(x, x / 2)) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    }
    if (grid.at(128, 70)) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    brush.stroke(world, Material::Adamantite, true, 510, 255, 1);
    brush.stroke(world, Material::Adamantite, true, 0, 0, 1);
    if (world.particleCount()) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    brush.stroke(world, Material::Sand, false, 10, 10, 5);
    brush.reset();
    brush.stroke(world, Material::Sand, false, 100, 10, 5);
    if (grid.at(55, 10) || world.particleCount() != 42) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    world.clear();
    brush.reset();
    world.spawn(Material::Adamantite, 10, 10);
    const auto pinned = grid.at(10, 10);
    for (int y = 6; y <= 14; ++y)
        for (int x = 6; x <= 14; ++x)
            world.spawn(x < 10 ? Material::Sand : Material::Water, x, y);
    for (int i = 0; i < 20; ++i)
        brush.stroke(world, Material::Oil, false, 10, 10, 9, true);
    int crossed = 0;
    for (auto handle : world.particles().activeHandles()) {
        const auto* p = world.particles().get(handle);
        if (!p || grid.at(p->x(), p->y()) != handle) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
        if (p->material == Material::Sand && p->x() >= 10) ++crossed;
    }
    if (!crossed || grid.at(10, 10) != pinned || world.particleCount() != 81) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    world.clear();
    brush.reset();
    brush.stroke(world, Material::Grail, false, 60, 70, 20);
    brush.stroke(world, Material::Grail, false, 80, 70, 20);
    if (world.particleCount() != 1 || !world.source(grid.at(60,70))) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    ui::rasterize(pixels, world, false, 0, {60,70,1,1,1});
    if (pixels[0].b != 255 || pixels[0].r > 50) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    // Zooming out must not allocate a full world texture or lose edge cells.
    constexpr int side = ui::WorldSide;
    sim::Simulation large(side, side);
    large.clear();
    large.spawn(Material::Sand, 0, 0);
    large.spawn(Material::Water, side - 1, side - 1);
    const auto overview = ui::pixelWindow(0, 0, 640, 640, 640.0f / side);
    ui::rasterize(pixels, large, true, 0, overview);
    const int end = (side - 1) / overview.stride;
    if (pixels.size() > 1024 * 1024 || !pixels[0].a || !pixels[end * overview.width + end].a) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    ui::rasterize(pixels, large, true, 0, {side - 2, side - 2, 3, 3, 1});
    if (pixels[4].a != 255 || !pixels[3].a || pixels[5].a || pixels[7].a) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    // A drop just outside a crop still contributes its fringe.
    ui::rasterize(pixels, large, true, 0, {side - 2, side - 1, 1, 1, 1});
    if (pixels[0].a != 58) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    sim::Simulation moving;
    moving.clear();
    moving.setRails({{{200,200},{250,200},50,100,1}});
    moving.spawn(Material::Grail,400,400);
    const auto& layer = *moving.field().grids[0].local;
    moving.spawn(Material::Sand,200,200);
    ui::ChunkImage image;
    bool changed = false;
    auto prepare = [&](bool blobs,unsigned accents=0) {
        layer.regions([&](const sim::ChunkGrid::Region& r) {
            changed = image.prepare(r,moving.particles(),blobs,1,accents);
        });
        return changed;
    };
    if (!prepare(true)) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    moving.step();
    if (prepare(true) || layer.offset.x+sim::GravityGrid::Mid != 201) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    moving.spawn(Material::Water,202,200);
    if (!prepare(true) || !image.liquid || image.pixels[ui::ChunkImage::Width+3].a != 58) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    if (!prepare(false) || image.pixels[ui::ChunkImage::Width+3].a) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    moving.spawn(Material::Water,203,200,55);
    const auto revision=moving.planetoid().grid.revision();
    if(!prepare(true,1) || !prepare(true,2) || moving.planetoid().grid.revision()!=revision) { std::cerr << "failed at " << __LINE__ << "\n"; return 1; }
    std::cout << "Liquid edges, solid coverage, sparkle and brush strokes passed.\n";
}
