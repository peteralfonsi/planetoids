#include "ChunkRenderer.hpp"
#include "AnimalSprites.hpp"
#include "Brush.hpp"
#include "ElementEditor.hpp"
#include "BodyEditor.hpp"
#include "ToolEditor.hpp"
#include "Views.hpp"
#include "ChroniclePanel.hpp"

#include "raylib.h"
#include "rlgl.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <unordered_map>
#include <vector>

namespace {

constexpr int WindowWidth = 1280;
constexpr int WindowHeight = 800;
using namespace ui;
constexpr bool DefaultBlobs = true;
constexpr float FixedStep = 1.0f / 60.0f;

constexpr Color Background{11, 21, 48, 255};

struct Timings {
    static constexpr std::size_t count=static_cast<std::size_t>(sim::TimingCategory::Count);
    std::array<double,count> categories{};
    int tickCount=0;
    double simulation=0, pixels=0, upload=0, draw=0, present=0;
    void add(double start,double stepped,double prepared,double uploaded,double drawn,double end,
             int steps,const std::array<double,count>& frameCategories,double frameTickTotal) {
        auto smooth=[](double& value,double sample){ value+=(sample-value)*.08; };
        tickCount=steps;
        const double simulationMs=steps ? (stepped-start)*1000 : 0;
        smooth(simulation,simulationMs);
        auto sample=frameCategories;
        // Heat brush work and loop overhead happen outside Simulation::step.
        sample[static_cast<std::size_t>(sim::TimingCategory::Other)]+=std::max(0.,simulationMs-frameTickTotal);
        for(std::size_t i=0;i<count;++i) smooth(categories[i],sample[i]);
        smooth(pixels,(prepared-stepped)*1000);
        smooth(upload,(uploaded-prepared)*1000);
        smooth(draw,(drawn-uploaded)*1000);
        smooth(present,(end-drawn)*1000);
    }
    void display(int x) const {
        DrawRectangle(x,12,254,510,Color{15,20,31,239});
        label("FRAME TIME / ms",x+12,18,Accent,19);
        const char* names[]={"Simulation total","Powder","Liquid","Gas","Solids","Life","Pressure","Free debris", "Conduction", "Phase changes", "Radiation",
            "N-body gravity","Sources / merging","Grid transport","Ownership","Sleep / schedule","Other",
            "World pixels","Upload","Draw + input","Present + wait"};
        const double values[]={simulation,categories[0],categories[1],categories[2],categories[3],categories[4],
            categories[5],categories[6],categories[7],categories[8],categories[9],categories[10],categories[11],categories[12],categories[13],categories[14],categories[15],pixels,upload,draw,present};
        for(int i=0;i<21;++i) {
            const int y=45+i*22+(i>=17?8:0);
            label(names[i],x+12,y,i==0?Accent:TextMain,18);
            label(TextFormat("%.2f",values[i]),x+189,y,TextMuted,18);
        }
    }
};

// Approximate sRGB rendering of visible wavelengths; outside the visible
// spectrum we use display conventions rather than claiming human vision.
Color photonColor(double nm) {
    if(nm>=780) return {110,25,40,255};
    if(nm<.01) return WHITE;
    if(nm<10) return {75,255,95,255};
    if(nm<380) return {255,0,240,255};
    double r=0,g=0,b=0;
    if(nm<440) { r=(440-nm)/60; b=1; }
    else if(nm<490) { g=(nm-440)/50; b=1; }
    else if(nm<510) { g=1; b=(510-nm)/20; }
    else if(nm<580) { r=(nm-510)/70; g=1; }
    else if(nm<645) { r=1; g=(645-nm)/65; }
    else r=1;
    const double fade=nm<420 ? .35+.65*(nm-380)/40 : nm>700 ? .35+.65*(780-nm)/80 : 1.;
    return {static_cast<unsigned char>(255*r*fade),static_cast<unsigned char>(255*g*fade),
            static_cast<unsigned char>(255*b*fade),255};
}

// Combine nearby hot grains into a bounded number of glow sources. This
// preserves a continuous aura without a radial draw call for every particle.
Texture2D makeBlackbodyAuraTexture() {
    constexpr int side=64;
    std::array<Color,side*side> pixels{};
    for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
        const float dx=(x+.5f-side*.5f)/(side*.5f),dy=(y+.5f-side*.5f)/(side*.5f);
        const float opacity=std::clamp(1.f-std::sqrt(dx*dx+dy*dy),0.f,1.f);
        pixels[y*side+x]=Color{255,255,255,static_cast<unsigned char>(std::lround(opacity*255))};
    }
    Texture2D texture=LoadTextureFromImage({pixels.data(),side,side,1,PIXELFORMAT_UNCOMPRESSED_R8G8B8A8});
    SetTextureFilter(texture,TEXTURE_FILTER_BILINEAR);
    return texture;
}

void drawBlackbodyAuras(const sim::Simulation& world,PixelWindow window,float zoom,bool interpolate,Texture2D aura) {
    struct HotRegion { float x,y,temperature; };
    const float left=window.left,top=window.top;
    const float right=left+window.width*window.stride,bottom=top+window.height*window.stride;
    const float margin=std::max(8.f,8.f/zoom);
    int spacing=std::max(3,int(std::ceil(8.f/zoom)));
    const float viewW=(right-left)+2.f*margin;
    const float viewH=(bottom-top)+2.f*margin;
    while((viewW/float(spacing))*(viewH/float(spacing))>1200.f) spacing*=2;
    const int minGx=int(std::floor((left-margin)/spacing));
    const int minGy=int(std::floor((top-margin)/spacing));
    const int maxGx=int(std::floor((right+margin)/spacing));
    const int maxGy=int(std::floor((bottom+margin)/spacing));
    const int gw=std::max(1,maxGx-minGx+1);
    const int gh=std::max(1,maxGy-minGy+1);
    const std::size_t gridCells=std::size_t(gw)*std::size_t(gh);
    // Flat reusable viewport grid (zero unordered_map heap allocations per frame).
    static std::vector<HotRegion> grid;
    static std::vector<int> used;
    if(grid.size()<gridCells) grid.assign(gridCells,HotRegion{0.f,0.f,0.f});
    used.clear();
    const auto& pool=world.particles();
    const auto& grids=world.field().grids;
    // 0.37.6 Chunk-culled hotThermal scan: only visits visible chunks that actually contain hot (>150 C)
    // particles instead of scanning all 250k+ particle slots every frame!
    auto scanLayer=[&](const sim::ChunkGrid& layer,sim::Vec2 dispOff) {
        if(!layer.occupiedCount()) return;
        layer.regions([&](const sim::ChunkGrid::Region& r) {
            if(!r.count || !r.hotThermal) return;
            const float wx0=float(r.x+layer.offset.x)+dispOff.x;
            const float wy0=float(r.y+layer.offset.y)+dispOff.y;
            if(wx0+sim::ChunkGrid::ChunkSize<left-margin || wx0>right+margin ||
               wy0+sim::ChunkGrid::ChunkSize<top-margin  || wy0>bottom+margin) return;
            // Always visit every set bit in r.rows (bitmask scan is O(occupied), so sparse gas
            // is already super cheap and never flickers between even/odd coordinates!).
            for(int row=0; row<sim::ChunkGrid::ChunkSize; ++row) {
                for(auto bits=r.rows[row]; bits; bits&=bits-1) {
                    const int col=std::countr_zero(bits);
                    const auto* p=pool.get(r.cells[row*sim::ChunkGrid::ChunkSize+col]);
                    if(!p || p->temperature<=525.f) continue;
                    const float x=wx0+float(col)+.5f, y=wy0+float(row)+.5f;
                    if(x<left-margin || x>right+margin || y<top-margin || y>bottom+margin) continue;
                    const int gx=int(std::floor((x-.5f)/spacing))-minGx;
                    const int gy=int(std::floor((y-.5f)/spacing))-minGy;
                    if(gx<0 || gx>=gw || gy<0 || gy>=gh) continue;
                    const int idx=gy*gw+gx;
                    auto& cell=grid[idx];
                    if(cell.temperature==0.f) {
                        used.push_back(idx);
                        cell={x,y,p->temperature};
                    } else if(p->temperature>cell.temperature) {
                        cell={x,y,p->temperature};
                    }
                }
            }
        });
    };
    scanLayer(world.planetoid().grid.free,{});
    for(const auto& g:grids) scanLayer(*g.local,interpolate ? g.displayOffset() : sim::Vec2{});
    if(used.empty()) return;
    static std::vector<HotRegion> visible;
    visible.clear();
    visible.reserve(used.size());
    for(int idx:used) {
        visible.push_back(grid[idx]);
        grid[idx].temperature=0.f;
    }
    const std::size_t budget = (zoom < 0.5f) ? 750U : 1100U;
    if(visible.size()>budget) {
        std::nth_element(visible.begin(),visible.begin()+budget,visible.end(),[](const auto& a,const auto& b) {
            return a.temperature>b.temperature;
        });
        visible.resize(budget);
    }
    const bool drawExtraPass = (visible.size() <= 250U);
    for(const auto& region:visible) {
        const auto glow=blackbodyGlow(region.temperature);
        const float radius=std::max(glow.radius,6.f/zoom);
        auto drawAura=[&](float r,float opacity) {
            DrawTexturePro(aura,{0,0,float(aura.width),float(aura.height)},
                           {region.x-r,region.y-r,2*r,2*r},{0,0},0,Fade(glow.color,opacity));
        };
        drawAura(radius,blackbodyAuraOpacity(glow.intensity));
        if (drawExtraPass) {
            const float extra=blackbodyAuraExtraOpacity(glow.intensity);
            if(extra>0) drawAura(radius*.6f,extra);
        }
    }
}

void drawGasAuras(const sim::Simulation& world,PixelWindow window,float zoom,bool interpolate,unsigned frame,Texture2D aura) {
    (void)frame;
    if(world.planetoid().grid.gasCount()==0) return;
    struct GasRegion { float x,y; float r,g,b; int count; bool fire; };
    const float left=window.left,top=window.top;
    const float right=left+window.width*window.stride,bottom=top+window.height*window.stride;
    const float margin=std::max(8.f,8.f/zoom);
    int spacing=std::max(4,int(std::ceil(8.f/zoom)));
    // Keep the flat viewport grid compact (~<= 2000 cells) upfront to avoid coarsening passes.
    const float viewW=(right-left)+2.f*margin;
    const float viewH=(bottom-top)+2.f*margin;
    while((viewW/float(spacing))*(viewH/float(spacing))>1600.f) spacing*=2;
    const int minGx=int(std::floor((left-margin)/spacing));
    const int minGy=int(std::floor((top-margin)/spacing));
    const int maxGx=int(std::floor((right+margin)/spacing));
    const int maxGy=int(std::floor((bottom+margin)/spacing));
    const int gw=std::max(1,maxGx-minGx+1);
    const int gh=std::max(1,maxGy-minGy+1);
    const std::size_t gridCells=std::size_t(gw)*std::size_t(gh);
    static constexpr int Offset=-sim::MinMaterialId;
    static const auto baseColors=[] {
        std::array<Color,sim::MaterialCount+Offset> table{};
        for(int i=0;i<sim::MaterialCount+Offset;++i)
            table[i]=grain(static_cast<sim::Material>(i-Offset),1,0);
        return table;
    }();
    static std::vector<GasRegion> grid;
    static std::vector<int> used;
    if(grid.size()<gridCells) grid.assign(gridCells,GasRegion{0.f,0.f,0.f,0.f,0.f,0,false});
    used.clear();

    const auto& pool=world.particles();
    const auto& grids=world.field().grids;
    // Chunk-culled traversal: skip all solid/powder chunks with gasCount==0 and all off-screen chunks!
    auto scanLayer=[&](const sim::ChunkGrid& layer,sim::Vec2 dispOff) {
        layer.regions([&](const sim::ChunkGrid::Region& r) {
            if(r.gasCount==0) return;
            const float wx0=float(r.x+layer.offset.x)+dispOff.x;
            const float wy0=float(r.y+layer.offset.y)+dispOff.y;
            if(wx0+float(sim::ChunkGrid::ChunkSize)<left-margin || wx0>right+margin ||
               wy0+float(sim::ChunkGrid::ChunkSize)<top-margin || wy0>bottom+margin) return;
            const int baseX = r.x + layer.offset.x;
            const int baseY = r.y + layer.offset.y;
            for(int row=0; row<sim::ChunkGrid::ChunkSize; ++row) {
                for(auto bits=r.rows[row]; bits; bits &= bits - 1) {
                    const int col = std::countr_zero(bits);
                    const int cellIdx = row * sim::ChunkGrid::ChunkSize + col;
                    const sim::Material mat = r.materials[cellIdx];
                    if(!sim::isGas(mat)) continue;
                    const int px = baseX + col, py = baseY + row;
                    const float x=float(px)+.5f+dispOff.x, y=float(py)+.5f+dispOff.y;
                    if(x<left-margin || x>right+margin || y<top-margin || y>bottom+margin) continue;
                    const int gx=int(std::floor(float(px)/spacing))-minGx;
                    const int gy=int(std::floor(float(py)/spacing))-minGy;
                    if(gx<0 || gx>=gw || gy<0 || gy>=gh) continue;
                    const bool isFire = (mat == sim::Material::Fire);
                    Color c=baseColors[static_cast<std::size_t>(sim::materialId(mat)+Offset)];
                    if(isFire || sim::isGasGiantGas(mat)) {
                        const auto* p=pool.get(r.cells[cellIdx]);
                        if(!p || p->compressed) continue;
                        if(isFire && p->aux0>0) {
                            const float t=std::clamp(float(p->countdown)/float(p->aux0),0.f,1.f);
                            c=t>0.5f ? Color{255,static_cast<unsigned char>(135.f+105.f*(t-0.5f)*2.f),static_cast<unsigned char>(24.f+72.f*(t-0.5f)*2.f),200}
                                     : Color{static_cast<unsigned char>(202.f+53.f*t*2.f),static_cast<unsigned char>(34.f+101.f*t*2.f),20,175};
                        }
                    }
                    const int idx=gy*gw+gx;
                    auto& reg=grid[idx];
                    if(reg.count==0) {
                        used.push_back(idx);
                        reg={x,y,float(c.r),float(c.g),float(c.b),1,isFire};
                    } else {
                        reg.x+=x; reg.y+=y; reg.r+=c.r; reg.g+=c.g; reg.b+=c.b; ++reg.count;
                        reg.fire |= isFire;
                    }
                }
            }
        });
    };
    scanLayer(world.planetoid().grid.free,{});
    for(const auto& g:grids) {
        scanLayer(*g.local,interpolate ? g.displayOffset() : sim::Vec2{});
    }
    if(used.empty()) return;
    const float maxCellGas=float(spacing*spacing);
    for(int idx:used) {
        const auto region=grid[idx];
        grid[idx].count=0;
        const float inv=1.f/float(region.count);
        const float cx=region.x*inv, cy=region.y*inv;
        const Color avg{static_cast<unsigned char>(region.r*inv),
                        static_cast<unsigned char>(region.g*inv),
                        static_cast<unsigned char>(region.b*inv),255};
        const float density=std::clamp(float(region.count)/std::max(1.f,maxCellGas*0.45f),0.f,1.f);
        // 0.37.4 Constrain stray deep-space gas blobs at extreme zoom-out: scale radius & opacity
        // smoothly with local gas density instead of painting giant 16% blobs for 1-2 stray pixels!
        const float densScale = std::clamp(std::sqrt(density) * 1.35f, 0.22f, 1.0f);
        const float radius = std::max(region.fire ? 6.8f : 5.5f,
                                      float(spacing) * (region.fire ? 1.45f : (0.55f + 1.05f * densScale)));
        const float opacity = region.fire
            ? (0.32f + 0.26f * density)
            : (0.42f * std::pow(density, 0.65f));
        if (opacity < 0.018f) continue;
        DrawTexturePro(aura,{0,0,float(aura.width),float(aura.height)},
                       {cx-radius,cy-radius,2*radius,2*radius},{0,0},0,Fade(avg,opacity));
    }
}

bool pointInRect(Vector2 point, Rectangle rectangle) {
    return CheckCollisionPointRec(point, rectangle);
}

bool shiftDown() {
    return IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT);
}

std::string separatedNumber(long long n) {
    auto value=std::to_string(n);
    const std::size_t start=!value.empty() && value[0]=='-' ? 1 : 0;
    if(value.size()-start<=4) return value;
    for(std::size_t pos=value.size()-3;pos>start;pos-=3) {
        value.insert(pos,",");
        if(pos<start+4) break;
    }
    return value;
}

struct DebugSetting {
    const char* title;
    const char* unit;
    int maximum;
    int sim::SimulationSettings::*value;
    void (sim::Simulation::*set)(int);
    int minimum = 0;
    bool wavelength = false;
};
constexpr DebugSetting Controls[] = {
    {"Heat conductivity", "scale", 5000,
     nullptr, nullptr},
    {"Radiation sigma", "unit", 2000000,
     &sim::SimulationSettings::radiationStrength, &sim::Simulation::setRadiationStrength},
    {"Packet @ 1500C", "milliunit", 1000000,
     &sim::SimulationSettings::packetEnergyMilli, &sim::Simulation::setPacketEnergyMilli, 1},
    {"Photon speed", "cell", 16,
     &sim::SimulationSettings::photonSpeed, &sim::Simulation::setPhotonSpeed, 1},
    // Slider uses picometers for an integer range; typed input keeps the
    // full fractional nanometer value in the simulation setting.
    {"Paint wavelength", "nm", 100000000, nullptr, nullptr, 1, true},
    {"Heat interval", "tick", 60,
     &sim::SimulationSettings::heatInterval, &sim::Simulation::setHeatInterval, 1},
    {"Heat min diff", "mC", 1000,
     &sim::SimulationSettings::heatDeadbandMilli, &sim::Simulation::setHeatDeadbandMilli, 10},
    {"Impact heating", "scale", 50000,
     &sim::SimulationSettings::impactHeating, &sim::Simulation::setImpactHeating},
    {"Pressure coupling", "%", 500,
     &sim::SimulationSettings::pressureCoupling, &sim::Simulation::setPressureCoupling},
    {"Surface cool radius", "cell", 8,
     &sim::SimulationSettings::surfaceCoolingRadius, &sim::Simulation::setSurfaceCoolingRadius, 1},
    {"Trapped sub-pressure", "bool", 1,
     &sim::SimulationSettings::trappedSubsurfacePressure, &sim::Simulation::setTrappedSubsurfacePressure, 1},
    {"Mass response", "tick", 240,
     &sim::SimulationSettings::massResponse, &sim::Simulation::setMassResponse, 1},
    {"Merger delay", "tick", 240,
     &sim::SimulationSettings::mergerDelay, &sim::Simulation::setMergerDelay, 12},
    {"Merge radius", "%", 200,
     &sim::SimulationSettings::mergeRadiusPercent, &sim::Simulation::setMergeRadiusPercent, 1},
    {"Min contact", "edges", 48,
     &sim::SimulationSettings::contactWidth, &sim::Simulation::setContactWidth, 1},
    {"Center step interval", "tick", 24,
     &sim::SimulationSettings::centerResponse, &sim::Simulation::setCenterResponse, 1},
    {"Formation mass", "mass", 5000,
     &sim::SimulationSettings::formationMass, &sim::Simulation::setFormationMass, 100},
    {"Max gravity radius", "cell", 1024,
     &sim::SimulationSettings::gravityRadius, &sim::Simulation::setGravityRadius, 32},
    {"Gravity drift", "%", 100,
     &sim::SimulationSettings::driftPercent, &sim::Simulation::setDriftPercent},
    {"Liquid search", "cell", sim::MaxLiquidSearchDistance,
     &sim::SimulationSettings::liquidSearchDistance, &sim::Simulation::setLiquidSearchDistance},
    {"Liquid delay", "tick", sim::MaxDelay,
     &sim::SimulationSettings::liquidDelay, &sim::Simulation::setLiquidDelay},
    {"Powder swap interval", "tick", sim::MaxDelay,
     &sim::SimulationSettings::powderSwapInterval, &sim::Simulation::setPowderSwapInterval},
    {"Powder friction", "%", 100,
     &sim::SimulationSettings::powderFriction, &sim::Simulation::setPowderFriction},
    {"Powder search", "cell", 12,
     &sim::SimulationSettings::powderSearchDistance, &sim::Simulation::setPowderSearchDistance},
    {"Powder exit weight", "%", 100,
     &sim::SimulationSettings::powderExitWeight, &sim::Simulation::setPowderExitWeight}
};
constexpr int ControlCount = int(std::size(Controls));

struct DebugPanel {
    int selected = 0;
    static constexpr int pitch = 78, visible = 324;
    static constexpr int maxScroll = ControlCount * pitch - visible;
    float scroll = 0;
    bool dragging = false;
    float scrollGrab = -1;
    static constexpr float ratio = float(visible) / (ControlCount * pitch);
    Rectangle scrollbar() const { return {panel().x + 405, list().y, 16, visible}; }
    Rectangle thumb() const { return {scrollbar().x + 5, list().y + scroll * ratio, 6, visible * ratio}; }

    Rectangle panel() const {
        return {Sidebar + (GetScreenWidth() - Sidebar - 424) * 0.5f,
                (GetScreenHeight() - 526) * 0.5f, 424, 526};
    }
    Rectangle restore() const { return {panel().x + 22, panel().y + 470, 380, 36}; }
    bool trails = true;
    bool stars = true, names = true, infrared = false, border = true, liquidShimmer = true;
    Rectangle toggle(int i) const { return {panel().x + 22 + (i%4)*96, panel().y + 38+(i/4)*30, 92, 28}; }
    Rectangle list() const { return {panel().x + 12, panel().y + 132, 398, visible}; }
    Rectangle row(int i) const { return {panel().x + 22, list().y + i * pitch - scroll, 380, 64}; }
    Rectangle button(int i, int sign) const {
        return {row(i).x + (sign > 0 ? 346 : 0), row(i).y + 28, 34, 30};
    }
    Rectangle track(int i) const { return {row(i).x + 46, row(i).y + 39, 286, 8}; }

    void adjust(sim::Simulation& world, int delta) {
        const auto& c = Controls[selected];
        if(c.wavelength) world.setPhotonWavelength(world.settings().photonWavelength+delta);
        else if(!c.value) world.setHeatConductivityScale(world.settings().heatConductivityScale+delta*.0001);
        else (world.*c.set)(world.settings().*c.value + delta);
    }

    void input(sim::Simulation& world, bool& blobs, Vector2 mouse, bool click) {
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            dragging = false;
            scrollGrab = -1;
        }
        if (click && pointInRect(mouse, scrollbar())) {
            const float offset = mouse.y - thumb().y;
            scrollGrab = offset >= 0 && offset < thumb().height ? offset : thumb().height / 2;
        }
        if (scrollGrab >= 0) {
            scroll = std::clamp((mouse.y - list().y - scrollGrab) / ratio, 0.0f, float(maxScroll));
            return;
        }
        if (!dragging) {
            scroll = std::clamp(scroll - GetMouseWheelMove() * 42, 0.0f, float(maxScroll));
            if (IsKeyPressed(KEY_UP)) selected = (selected + ControlCount - 1) % ControlCount;
            if (IsKeyPressed(KEY_DOWN)) selected = (selected + 1) % ControlCount;
            if (IsKeyPressed(KEY_UP) || IsKeyPressed(KEY_DOWN)) {
                scroll = std::clamp(scroll, float((selected + 1) * pitch - visible), float(selected * pitch));
            }
            if (IsKeyPressed(KEY_LEFT) || IsKeyPressed(KEY_MINUS) || IsKeyPressed(KEY_KP_SUBTRACT)) adjust(world, -1);
            if (IsKeyPressed(KEY_RIGHT) || IsKeyPressed(KEY_EQUAL) || IsKeyPressed(KEY_KP_ADD)) adjust(world, 1);
        }
        if (click) {
            if (pointInRect(mouse, restore())) {
                world.restoreDefaults();
                blobs = DefaultBlobs;
                trails = true;
                stars = true;
                names = true;
                world.setRandomNames(true);
                infrared=false;
                border = true;
                liquidShimmer = true;
                return;
            }
            if (pointInRect(mouse, toggle(0))) blobs = !blobs;
            if (pointInRect(mouse, toggle(1))) trails = !trails;
            if (pointInRect(mouse, toggle(2))) stars = !stars;
            if (pointInRect(mouse, toggle(3))) names = !names;
            if (pointInRect(mouse,toggle(4))) world.setRandomNames(!world.randomNames());
            if (pointInRect(mouse, toggle(7))) border = !border;
            if (pointInRect(mouse, toggle(8))) liquidShimmer = !liquidShimmer;
            if (!pointInRect(mouse, list())) return;
            for (int i = 0; i < ControlCount; ++i) {
                if (!pointInRect(mouse, row(i))) continue;
                selected = i;
                const auto bar = track(i);
                dragging = pointInRect(mouse, {bar.x - 8, bar.y - 12, bar.width + 16, 32});
                for (int sign : {-1, 1}) if (pointInRect(mouse, button(i, sign))) adjust(world, sign);
            }
        }
        if (dragging) {
            const auto bar = track(selected);
            const auto& c = Controls[selected];
            const float fraction = std::clamp((mouse.x - bar.x) / bar.width, 0.0f, 1.0f);
            const int value=int(std::lround(c.minimum + fraction * (c.maximum-c.minimum)));
            if(c.wavelength) world.setPhotonWavelength(value*.001);
            else if(!c.value) world.setHeatConductivityScale(value*.0001);
            else (world.*c.set)(value);
        }
    }

    void draw(const sim::Simulation& world, bool blobs) const {
        const int x = int(panel().x), y = int(panel().y);
        DrawRectangle(0, 0, GetScreenWidth(), GetScreenHeight(), Color{0, 0, 0, 125});
        DrawRectangleRounded(panel(), 0.04f, 8, Panel);
        DrawRectangleRoundedLines(panel(), 0.04f, 8, Accent);
        label("SETTINGS", x + 22, y + 16, Accent);
        label("PAUSED", x + 327, y + 16, TextMuted);
        BeginScissorMode(int(list().x), int(list().y), int(list().width), visible);
        for (int i = 0; i < ControlCount; ++i) {
            const auto& c = Controls[i];
            const int value = c.wavelength ? int(std::lround(world.settings().photonWavelength*1000)) :
                c.value ? world.settings().*c.value : int(std::lround(world.settings().heatConductivityScale*10000));
            const auto bar = track(i);
            const auto color = i == selected ? Accent : TextMuted;
            const int top = int(row(i).y);
            label("[DEBUG]", x + 22, top, color);
            label(c.title, x + 99, top);
            std::string text;
            if(c.wavelength) text=std::string(TextFormat("%.9g",world.settings().photonWavelength))+" nm";
            else if(!c.value) text=TextFormat("%.4f",world.settings().heatConductivityScale);
            else if(c.value==&sim::SimulationSettings::packetEnergyMilli) {
                text=TextFormat("%.3f",value/1000.0);
                while(text.find('.')!=std::string::npos && text.back()=='0') text.pop_back();
                if(!text.empty() && text.back()=='.') text.pop_back();
                const auto dot=text.find('.');
                const auto integer=text.substr(0,dot);
                text=separatedNumber(std::stoll(integer))+(dot==std::string::npos?"":text.substr(dot));
            } else {
                text=separatedNumber(value);
                if(c.unit[0]=='%') text+="%";
                else { text+=" "; text+=c.unit; if(value!=1 && std::string(c.unit)!="nm") text+="s"; }
            }
            label(text.c_str(), x + 402 - width(text.c_str()), top, color);
            for (int sign : {-1, 1}) {
                const auto b = button(i, sign);
                DrawRectangleRec(b, PanelEdge);
                label(sign < 0 ? "-" : "+", int(b.x) + 12, int(b.y) + 5);
            }
            DrawRectangleRec(bar, PanelEdge);
            const float fill = bar.width * (value-c.minimum) / (c.maximum-c.minimum);
            DrawRectangleRec({bar.x, bar.y, fill, bar.height}, color);
            // Leave both ends visible even when the handle is at its default.
            const int notch = int(std::lround(bar.x + bar.width * ((c.wavelength ? int(sim::SimulationSettings{}.photonWavelength*1000) : c.value ? sim::SimulationSettings{}.*c.value : 500)-c.minimum) / (c.maximum-c.minimum)));
            DrawRectangle(notch - 1, int(bar.y) - 8, 3, 24, Color{255, 208, 110, 255});
            DrawCircleV({bar.x + fill, bar.y + 4}, 8, TextMain);
        }
        EndScissorMode();
        DrawRectangle(x + 411, int(list().y), 4, visible, PanelEdge);
        DrawRectangleRec(thumb(), scrollGrab >= 0 || pointInRect(GetMousePosition(), scrollbar()) ? WHITE : Accent);
        for (int i=0;i<9;++i) {
            const auto box=toggle(i);
            const bool on=i==0 ? blobs : i==1 ? trails : i==2 ? stars : i==3 ? names : i==4 ? world.randomNames() : i==5 ? world.settings().radiationEnabled : i==6 ? infrared : i==7 ? border : liquidShimmer;
            DrawRectangleRec(box, PanelEdge);
            if (pointInRect(GetMousePosition(), box)) DrawRectangleLinesEx(box, 1, Accent);
            const char* title=i==0?"Blobs":i==1?"Trails":i==2?"Stars":i==3?"Names":i==4?"Rand names":i==5?"Radiate":i==6?"Show IR":i==7?"Border":"Liq flow";
            label(title, int(box.x)+3, int(box.y)+6,TextMain,13);
            label(on ? "ON" : "OFF",int(box.x)+68,int(box.y)+6,on ? Accent : TextMuted,13);
        }
        const bool hover = pointInRect(GetMousePosition(), restore());
        DrawRectangleRec(restore(), hover ? Color{37, 67, 94, 255} : PanelEdge);
        if (hover) DrawRectangleLinesEx(restore(), 1, Accent);
        const char* caption = "Restore to defaults";
        label(caption, x + (424 - width(caption)) / 2, int(restore().y) + 7, Accent);
    }
};

void sidebar(const sim::Simulation& world, int radius, int h, bool paused, int brushShape, int tps) {
    label(TextFormat("Brush size  %d", radius), 16, 307);
    const char* shape=brushShape==0?"CIRCLE":brushShape==1?"SQUARE":"SPARSE";
    DrawRectangle(14,327,200,20,PanelEdge);
    label(TextFormat("%s  [B]",shape),24,327,Accent,17);
    DrawLine(16, 350, Sidebar - 16, 350, PanelEdge);
    label(TextFormat("%d FPS", GetFPS()), 16, 364, Accent);
    const char* tpsText = TextFormat("%d TPS", tps);
    label(tpsText, Sidebar - 16 - width(tpsText, 21), 364, paused ? TextMuted : Accent);
    label(TextFormat("%zu particles", world.particleCount()), 16, 388);
    label(TextFormat("%zu chunks", world.allocatedChunkCount()), 16, 412);
    const char* asleep = TextFormat("%zu asleep", world.planetoid().grid.sleepingCount());
    label(asleep, Sidebar - 16 - width(asleep, 18), 414, TextMuted, 18);
    label(TextFormat("Tick %llu", static_cast<unsigned long long>(world.tickCount())), 16, 436);
    DrawLine(16, 464, Sidebar - 16, 464, PanelEdge);
    const Rectangle controls{14, 474, Sidebar - 28, 30};
    DrawRectangleRec(controls, PanelEdge);
    label("CONTROLS  ?", 24, 479, TextMuted, 18);
    if (pointInRect(GetMousePosition(), controls)) {
        const char* lines[] = {"Left / right: paint / erase", "Shift-click: inspect pixel, life, or gravicenter",
            "Shift + drag / Arrows: pan   Wheel: zoom", "[ ] / Shift + wheel: size   B: shape",
            "Space: pause    .: single step", "0/1/2/3/6/7/9: chunks/grav/press/solids/temp/norm/life",
            "S: settings   P: timings   C: clear   N: names", "In S: Up/Down select, Left/Right adjust",
            "Shift + right: erase connected   L: rad   E: border",
            "Shift-click tunable tools & elements"};
        const int boxW=440, boxH=231;
        const int x=std::clamp(int(GetMousePosition().x+12),Sidebar,GetScreenWidth()-boxW-6);
        const int y=std::clamp(int(GetMousePosition().y+12),8,h-boxH-Strip-6);
        DrawRectangle(x,y,boxW,boxH,Color{12,17,29,245});
        DrawRectangleLines(x,y,boxW,boxH,Accent);
        for(int i=0;i<10;++i) label(lines[i],x+12,y+8+i*21,TextMain,17);
    }
    DrawRectangle(14, h - 52, Sidebar - 28, 38, PanelEdge);
    label(paused ? "PAUSED" : "RUNNING", 24, h - 42, paused ? Color{255,204,120,255} : Color{133,220,166,255});
}

struct ScenarioMenu {
    bool open = false;
    int scroll=0;
    static constexpr const char* names[] = {"PLANETOIDS", "LIVING PLANETOIDS", "EDEN", "ECOSYSTEMS", "VOLCANIC WORLD", "DAISYWORLD", "SUN + CHRONITE", "GAS GIANT", "MECHANISMS", "ACCRETION", "ORBIT", "FLYBY", "SAND + WATER", "FOUR MATERIALS"};
    Rectangle button(int h) const { return {14,float(h-128),Sidebar-28,30}; }
    void load(int index, sim::Simulation& world, Camera2D& camera, int w, int h) {
        auto makeSeed = []() {
            std::random_device rd;
            return (std::uint32_t(rd())<<16U)^std::uint32_t(rd())^std::uint32_t(GetTime()*1000000);
        };
        switch(index) {
            case 0: world.seedPlanetoids(makeSeed()); break;
            case 1: world.seedLivingPlanetoids(makeSeed()); break;
            case 2: world.seedEden(makeSeed()); break;
            case 3: world.seedEcosystems(makeSeed()); break;
            case 4: world.seedVolcanicWorld(makeSeed()); break;
            case 5: world.seedDaisyworld(makeSeed()); break;
            case 6: world.seedSunChronite(makeSeed()); break;
            case 7: world.seedGasGiant(makeSeed()); break;
            case 8: world.seedMechanisms(makeSeed()); break;
            case 9: world.seedAccretion(); break;
            case 10: world.seedOrbit(); break;
            case 11: world.seedFlyby(); break;
            case 12: world.seedDemo(false); break;
            case 13: world.seedDemo(true); break;
        }
        camera.target={world.planetoid().grid.width()*.5f,world.planetoid().grid.height()*.5f};
        const float vw=float(w-Sidebar), vh=float(h-Strip);
        float fitW=(index==0 || index==1 || index==2 || index==3)?5960.f:index==4?960.f:index==5?3300.f:index==6?920.f:index==7?1600.f:index==8?900.f:index==11?900.f:520.f;
        float fitH=(index==0 || index==1 || index==2 || index==3)?3820.f:index==4?720.f:index==5?760.f:index==6?1200.f:index==8?720.f:index==10?560.f:520.f;
        if(index==0 || index==1 || index==2 || index==3 || index==6) for(const auto& g:world.field().grids) {
            fitW=std::max(fitW,2*(std::abs(g.center.x-camera.target.x)+240));
            fitH=std::max(fitH,2*(std::abs(g.center.y-camera.target.y)+240));
        }
        camera.zoom=std::min(vw/fitW,vh/fitH);

        open=false;
    }
    bool input(Vector2 mouse, bool click, sim::Simulation& world, Camera2D& camera, int w, int h) {
        if(IsKeyPressed(KEY_ESCAPE)) { open=false; return false; }
        if(click && CheckCollisionPointRec(mouse,button(h))) { open=!open; return false; }
        if(open && click && Palette::categoryHit(mouse)) { open=false; return false; }
        if(!open || mouse.y<h-Strip || mouse.x<Sidebar) return false;
        const auto wheel=GetMouseWheelMoveV();
        scroll=std::clamp(scroll-int((wheel.x+wheel.y)*52),0,std::max(0,Sidebar+int(std::size(names))*158+32-w));
        if(!click) return false;
        const float tileY=float(h-Strip+(Strip-24)/2);
        for(int i=0;i<int(std::size(names));++i) {
            Rectangle tile{float(Sidebar+16+i*158-scroll),tileY,150,24};
            if(CheckCollisionPointRec(mouse,tile)) { load(i,world,camera,w,h); return true; }
        }
        return false;
    }
    void draw(int w,int h) const {
        auto b=button(h); const bool hover=CheckCollisionPointRec(GetMousePosition(),b);
        DrawRectangleRec(b,open||hover?Color{37,67,94,255}:PanelEdge);
        label("SCENARIOS",24,h-123,open||hover?Accent:TextMuted,18);
        if(!open) return;
        DrawRectangle(Sidebar,h-Strip,w-Sidebar,Strip,Panel);
        BeginScissorMode(Sidebar,h-Strip,w-Sidebar,Strip);
        const float tileY=float(h-Strip+(Strip-24)/2);
        for(int i=0;i<int(std::size(names));++i) {
            Rectangle tile{float(Sidebar+16+i*158-scroll),tileY,150,24};
            const bool hot=CheckCollisionPointRec(GetMousePosition(),tile);
            DrawRectangleRec(tile,hot?Color{37,67,94,255}:PanelEdge);
            label(names[i],int(tile.x)+6,int(tile.y)+3,hot?Accent:TextMain,17);
        }
        EndScissorMode();
    }
};

std::uint32_t hash32(std::uint32_t x) {
    x^=x>>16;x*=0x7feb352dU;x^=x>>15;x*=0x846ca68bU;x^=x>>16;return x;
}
void drawStarfield(Texture2D clouds,const Camera2D& camera,int width,int height) {
    BeginScissorMode(Sidebar,0,width-Sidebar,height-Strip);
    constexpr int tile=216;
    const float drift=float(GetTime())*.32f;
    const float panX=(camera.target.x-5120)*.006f, panY=(camera.target.y-5120)*.006f;
    for(int i=0;i<2;++i) {
        const float scale=i?1.f/6:1.f/9;
        Rectangle source{panX+drift*(i?-.5f:1.f),panY+137*i+drift*.15f,
                         width*scale,height*scale};
        DrawTexturePro(clouds,source,{0,0,float(width),float(height)},{},0,
                       i?Color{70,170,216,39}:Color{144,99,233,58});
    }
    const float cx=5120.f,cy=5120.f;
    for(int layer=0;layer<3;++layer) {
        const float factor=.018f+.032f*layer;
        const float ox=(camera.target.x-cx)*camera.zoom*factor;
        const float oy=(camera.target.y-cy)*camera.zoom*factor;
        const int firstX=int(std::floor((Sidebar+ox)/tile))-1;
        const int lastX=int(std::floor((width+ox)/tile))+1;
        const int firstY=int(std::floor(oy/tile))-1;
        const int lastY=int(std::floor((height-Strip+oy)/tile))+1;
        for(int gy=firstY;gy<=lastY;++gy) for(int gx=firstX;gx<=lastX;++gx) {
            const auto base=hash32(std::uint32_t(gx)*0x9e3779b9U^std::uint32_t(gy)*0x85ebca6bU^std::uint32_t(layer*131));
            const float px=gx*tile+float(hash32(base+1)%tile)-ox;
            const float py=gy*tile+float(hash32(base+2)%tile)-oy;
            if(px<Sidebar||px>=width||py<0||py>=height-Strip) continue;
            const bool glint=hash32(base+3)%4==0;
            constexpr Color palette[]={{190,220,255,205},{255,221,189,190},{210,192,255,190},{152,226,255,200}};
            const auto color=palette[hash32(base+4)%4];
            const float pulse=glint?.35f+.65f*(.5f+.5f*std::sin(float(GetTime())*2.4f+float(base%1000))):1.f;
            const auto tint=Fade(color,pulse);
            DrawCircleV({px,py},glint?1.5f:1.f,tint);
            if(glint) {
                const float arm=(2.f+float(hash32(base+5)%4))*pulse;
                DrawLineEx({px-arm,py},{px+arm,py},1,tint);
                DrawLineEx({px,py-arm},{px,py+arm},1,tint);
            }
        }
    }
    EndScissorMode();
}

} // namespace

int main() {
    SetTraceLogLevel(LOG_WARNING);
    SetConfigFlags(FLAG_WINDOW_RESIZABLE);
    InitWindow(WindowWidth, WindowHeight, "Planetoids 0.37.6");
    SetExitKey(KEY_NULL);
    SetWindowMinSize(670, 604);
    SetTargetFPS(60);
    AnimalSpriteBank animalSprites;
    animalSprites.init();
    const Texture2D blackbodyAura=makeBlackbodyAuraTexture();
    std::array<int,96> fontCodepoints{};
    for(int i=0;i<95;++i) fontCodepoints[i]=32+i;
    fontCodepoints[95]=0x00b0; // Celsius degree symbol in the photon readout.
    font = LoadFontEx(TextFormat("%sassets/Jersey10-Regular.ttf", GetApplicationDirectory()), 21, fontCodepoints.data(), int(fontCodepoints.size()));
    SetTextureFilter(font.texture, TEXTURE_FILTER_POINT);
    Palette palette;
    palette.load();
    // Crossfade the extra noise margin into the opposite edges so a
    // repeating tile has continuous contours without reflected shapes.
    constexpr int side=512, margin=96, span=side+margin;
    Image noise=GenImagePerlinNoise(span,span,73,91,6);
    auto* samples=LoadImageColors(noise);
    UnloadImage(noise);
    Image mist=GenImageColor(side,side,WHITE);
    auto* texels=static_cast<Color*>(mist.data);
    auto fade=[](int i) {
        float t=std::min(1.f,float(i)/margin);
        return t*t*(3-2*t);
    };
    for(int y=0;y<side;++y) for(int x=0;x<side;++x) {
        auto row=[&](int j) {
            const auto* line=samples+j*span;
            return x>=margin ? float(line[x].r) : std::lerp(float(line[x+side].r),float(line[x].r),fade(x));
        };
        const float value=y>=margin ? row(y) : std::lerp(row(y+side),row(y),fade(y));
        const float fog=std::clamp((value-88.f)/120.f,0.f,1.f);
        texels[y*side+x].a=static_cast<unsigned char>(51*std::round(5*fog*fog));
    }
    UnloadImageColors(samples);
    Texture2D clouds=LoadTextureFromImage(mist);
    UnloadImage(mist);
    SetTextureFilter(clouds,TEXTURE_FILTER_POINT);
    SetTextureWrap(clouds,TEXTURE_WRAP_REPEAT);
    Timings timings;
    bool showTimings = false, blobs = DefaultBlobs;
    Brush brush;
    bool painting = false, erasing = false;
    bool meteorDragging=false, meteorLaunched=false;
    Vector2 meteorStart{};
    bool windDragging=false;
    Vector2 windPrevCursor{}, windDir{};
    float wheelRemainder = 0;

    sim::Simulation simulation(WorldSide, WorldSide);
    ViewSelector views;
    SearchFilter searchFilter;
    ChroniclePanel chronicle;
    const auto& grid = simulation.planetoid().grid;
    bool paused = false;
    bool debugMenuOpen = false;
    DebugPanel debugPanel;
    ElementEditor editor;
    BodyEditor bodyEditor;
    ToolEditor toolEditor;
    ScenarioMenu scenarios;
    int brushRadius = 3;
    double accumulator = 0.0;
    double pausedHeatTime=0.0;
    int tpsTicks = 0;
    int currentTps = 0;
    double tpsWindowStart = GetTime();

    std::vector<Color> pixels;
    Texture2D worldTexture{};
    ChunkRenderer renderer;
    PixelWindow previousWindow{};

    Camera2D camera{};
    camera.target = {grid.width() * 0.5f, grid.height() * 0.5f};
    camera.offset = {Sidebar + (GetScreenWidth() - Sidebar) * 0.5f, (GetScreenHeight() - Strip) * 0.5f};
    camera.rotation = 0.0f;
    camera.zoom = 1.35f;
    scenarios.load(0,simulation,camera,GetScreenWidth(),GetScreenHeight());

    Vector2 previousMouse = GetMousePosition();
    bool draggingCamera = false;

    std::uint64_t lastRevision = 0;
    unsigned lastSparkle = 0;
    unsigned lastLiquidFrame = 0;
    std::uint64_t lastThermalRevision=0, lastVisualRevision=0;
    bool lastTemperatureView=false, lastIncandescentView=false, lastLifeView=false;
    std::uint32_t pinnedOrganismId = 0;
    Vector2 pinnedOrganismPos{};
    bool wasSeedsCategory = false;
    Brush::Shape savedNonSeedShape = Brush::Circle;
    TemperatureScale temperatureScale;
    bool lastBlobs = false;
    bool showIsotherms = false;
    bool showMigrations = false;
    while (!WindowShouldClose()) {
        float frameTime = std::min(GetFrameTime(), 0.1f);
        // Snap near-60Hz / 30Hz frame durations to exact FixedStep multiples to prevent 0/2-tick judder.
        if (std::abs(frameTime - FixedStep) < 0.0015f) frameTime = FixedStep;
        else if (std::abs(frameTime - FixedStep * 2.0f) < 0.0015f) frameTime = FixedStep * 2.0f;
        const int screenWidth = GetScreenWidth();
        const int screenHeight = GetScreenHeight();
        camera.offset = {Sidebar + (screenWidth - Sidebar) * 0.5f,
                         (screenHeight - Strip) * 0.5f};

        const Vector2 mouse = GetMousePosition();
        const bool shift = shiftDown();
        const bool overTimings=showTimings && pointInRect(mouse,{float(screenWidth-266),12,254,510});
        const bool overWorld = !overTimings && mouse.x >= Sidebar && mouse.x < screenWidth &&
                               mouse.y >= 0 && mouse.y < screenHeight - Strip;
        const bool leftPress = IsMouseButtonPressed(MOUSE_BUTTON_LEFT);

        // Shift-click edits a configurable pixel. Give tiny anchors a
        // small screen-space hit target, without enlarging the actual grain.
        const bool wasEditing = editor.target || bodyEditor.target || toolEditor.kind;
        if (pinnedOrganismId && (IsKeyPressed(KEY_ESCAPE) || !simulation.inspectOrganism(pinnedOrganismId).has_value())) {
            pinnedOrganismId = 0;
        }
        if (toolEditor.kind) toolEditor.input(palette,simulation,mouse,leftPress);
        else if (bodyEditor.target) bodyEditor.input(simulation,mouse,leftPress);
        else if (wasEditing) editor.input(simulation, mouse, leftPress);
        else if (!debugMenuOpen && overWorld && shift && leftPress) {
            const auto at = GetScreenToWorld2D(mouse, camera);
            const int wx = int(std::floor(at.x)), wy = int(std::floor(at.y));
            auto h = grid.at(wx, wy);
            if (const auto* lp = simulation.particles().get(h); lp && lp->lifeId != 0) {
                pinnedOrganismId = lp->lifeId;
                pinnedOrganismPos = mouse;
            } else if (const auto* cp = simulation.particles().get(h); cp && cp->material == sim::Material::Chronite) {
                pinnedOrganismId = 0;
                toolEditor.openChroniteWorld(wx, wy, simulation, mouse);
            } else if (const auto* ep = simulation.particles().get(h); ep && ep->material == sim::Material::Switch) {
                pinnedOrganismId = 0;
                simulation.toggleSwitchAt(wx, wy);
            } else if (const auto* ep = simulation.particles().get(h); ep &&
                       (ep->material == sim::Material::Emitter || ep->material == sim::Material::TempSensor ||
                        ep->material == sim::Material::Beacon || ep->material == sim::Material::Peltier ||
                        ep->material == sim::Material::Thruster)) {
                pinnedOrganismId = 0;
                const int ekind = ep->material == sim::Material::Emitter ? 24
                                : ep->material == sim::Material::TempSensor ? 26
                                : ep->material == sim::Material::Beacon ? 28
                                : ep->material == sim::Material::Peltier ? 30 : 32;
                toolEditor.openElectronicsWorld(ekind, wx, wy, simulation, mouse);
            } else {
                pinnedOrganismId = 0;
                // Also allow Shift-clicking near a Chronite pixel when zoomed out, while keeping
                // a much larger hitbox around planetoid centers so BodyEditor is easy to open even
                // when Chronite sits in the core.
                const sim::Simulation::ChroniteField* nearChron = nullptr;
                float bestChronD = 5.0f;
                for (const auto& f : simulation.chroniteFields()) {
                    const float d = camera.zoom * std::hypot(at.x - (f.x + 0.5f), at.y - (f.y + 0.5f));
                    if (d < bestChronD) { bestChronD = d; nearChron = &f; }
                }
                if (nearChron) {
                    toolEditor.openChroniteWorld(nearChron->x, nearChron->y, simulation, mouse);
                } else {
                    bool singWhite = false;
                    const std::uint64_t singBody = simulation.singularityBodyAt(at.x, at.y, &singWhite);
                    if (singBody != 0) {
                        toolEditor.openSingularityWorld(singBody, singWhite, simulation, mouse);
                    } else if (!editor.open(simulation, h, mouse)) {
                        float nearest = 26.0f;
                        sim::GravityGrid* selected=nullptr;
                        for (auto& g : simulation.planetoid().field.grids) {
                            const auto p=g.origin();
                            const float d = camera.zoom * std::hypot(at.x-p.x,at.y-p.y);
                            if (d<nearest) { nearest=d; selected=&g; }
                        }
                        if (selected && selected->natural()) bodyEditor.open(simulation,*selected,mouse);
                        else if (selected) editor.open(simulation,selected->anchor,mouse);
                    }
                }
            }
        }
        const bool editing = wasEditing || editor.target || bodyEditor.target || toolEditor.kind;
        const float wheel = GetMouseWheelMove();
        bool searchConsumed = false;
        if (!editing && !debugMenuOpen && views.current == View::Search) {
            searchConsumed = searchFilter.input(mouse, leftPress, screenWidth);
        } else if (views.current != View::Search) {
            searchFilter.focused = false;
        }
        bool chronicleConsumed = false;
        if (!editing && !debugMenuOpen && chronicle.open) {
            chronicleConsumed = chronicle.input(simulation, camera, mouse, leftPress, wheel, screenWidth, screenHeight);
        }
        const bool typingSearch = searchFilter.focused || chronicle.searchFocused;
        if (editing || typingSearch) {
            painting = erasing = draggingCamera = false;
        } else {
            // The debug panel is modal and always pauses simulation. Closing it
            // leaves the simulation paused so changed parameters can be inspected.
            if (IsKeyPressed(KEY_S) && !debugMenuOpen) {
                debugMenuOpen = true;
                painting = erasing = false;
                paused = true;
                draggingCamera = false;
                debugPanel.dragging = false;
                debugPanel.scrollGrab = -1;
            } else if (debugMenuOpen && (IsKeyPressed(KEY_S) || IsKeyPressed(KEY_ESCAPE))) {
                debugMenuOpen = false;
                debugPanel.dragging = false;
                debugPanel.scrollGrab = -1;
            }

            if (!debugMenuOpen) {
                views.input();
                if(IsKeyPressed(KEY_H)) chronicle.open = !chronicle.open;
                if(IsKeyPressed(KEY_N)) debugPanel.names=!debugPanel.names;
                if(IsKeyPressed(KEY_E)) debugPanel.border=!debugPanel.border;
                const Rectangle isoRect{14.f, float(screenHeight - 158), float(Sidebar - 28), 24.f};
                const Rectangle migRect{14.f, float(screenHeight - 186), float(Sidebar - 28), 24.f};
                const Rectangle chronRect{14.f, float(screenHeight - (views.current == View::Life ? 214 : 186)), float(Sidebar - 28), 24.f};
                if(leftPress && pointInRect(mouse, isoRect)) {
                    showIsotherms = !showIsotherms;
                } else if(views.current == View::Life && leftPress && pointInRect(mouse, migRect)) {
                    showMigrations = !showMigrations;
                } else if(leftPress && pointInRect(mouse, chronRect)) {
                    chronicle.open = !chronicle.open;
                } else if(scenarios.input(mouse,leftPress,simulation,camera,screenWidth,screenHeight)) {
                    painting=erasing=draggingCamera=false;
                    brush.reset();
                }
                else if(!scenarios.open) {
                    const int config=shift && leftPress ? palette.configurationHit(mouse,screenWidth,screenHeight) : 0;
                    palette.input(mouse, screenWidth, screenHeight, leftPress);
                    const bool nowSeeds = palette.isSeedsCategory();
                    if (nowSeeds && !wasSeedsCategory) {
                        savedNonSeedShape = brush.shape;
                        brush.shape = Brush::Sparse;
                    } else if (!nowSeeds && wasSeedsCategory) {
                        brush.shape = savedNonSeedShape;
                    }
                    wasSeedsCategory = nowSeeds;
                    if(config) { toolEditor.open(config,palette,simulation,mouse); painting=erasing=false; brush.reset(); }
                }
                if(IsKeyPressed(KEY_B) || (leftPress && pointInRect(mouse,{14,327,200,20}))) {
                    brush.shape=static_cast<Brush::Shape>((brush.shape+1)%3);
                    brush.reset();
                }
                if (IsKeyPressed(KEY_L)) simulation.setRadiationEnabled(!simulation.settings().radiationEnabled);
                if (IsKeyPressed(KEY_P)) { showTimings = !showTimings; simulation.setProfiling(showTimings); }
                if (IsKeyPressed(KEY_SPACE)) paused = !paused;
                if (IsKeyPressed(KEY_C)) simulation.clearSpace();
                if (IsKeyPressed(KEY_LEFT_BRACKET)) brushRadius = std::max(1, brushRadius - 1);
                if (IsKeyPressed(KEY_RIGHT_BRACKET)) brushRadius = std::min(100, brushRadius + 1);
            } else {
                debugPanel.input(simulation, blobs, mouse, leftPress);
            }

        }
        const bool modal = debugMenuOpen || editing || typingSearch;
        const bool overSearchBar = (views.current == View::Search) &&
            CheckCollisionPointRec(mouse, searchFilter.barRect(screenWidth));
        const bool overChronicle = chronicle.open &&
            CheckCollisionPointRec(mouse, chronicle.panelRect(screenWidth, screenHeight));
        // Shift + left-button drag pans; an ordinary left drag paints.
        if (!modal && overWorld && !searchConsumed && !overSearchBar && !chronicleConsumed && !overChronicle) {
            if (leftPress) {
                draggingCamera = shift;
                painting = !shift;
            }
            if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) {
                if(shift) {
                    const auto point=GetScreenToWorld2D(mouse,camera);
                    simulation.eraseConnected(int(std::floor(point.x)),int(std::floor(point.y)));
                    erasing=false;
                } else erasing=true;
            }
        }
        if (IsMouseButtonReleased(MOUSE_BUTTON_LEFT)) draggingCamera = false;
        if (draggingCamera && shift && IsMouseButtonDown(MOUSE_BUTTON_LEFT)) {
            const Vector2 delta{mouse.x - previousMouse.x, mouse.y - previousMouse.y};
            camera.target.x -= delta.x / camera.zoom;
            camera.target.y -= delta.y / camera.zoom;
        }
        if (!modal) {
            const float pan = 520.f * frameTime / camera.zoom;
            if (IsKeyDown(KEY_LEFT)) camera.target.x -= pan;
            if (IsKeyDown(KEY_RIGHT)) camera.target.x += pan;
            if (IsKeyDown(KEY_UP)) camera.target.y -= pan;
            if (IsKeyDown(KEY_DOWN)) camera.target.y += pan;
        }

        if (!modal && overWorld && !overChronicle && shift && wheel != 0) {
            wheelRemainder -= wheel;
            const int delta = int(wheelRemainder);
            wheelRemainder -= delta;
            brushRadius = std::clamp(brushRadius + delta, 1, 100);
        } else if (!modal && overWorld && !overChronicle && wheel != 0) {
            const Vector2 worldBeforeZoom = GetScreenToWorld2D(mouse, camera);
            camera.zoom = std::clamp(camera.zoom * std::pow(1.12f, wheel), 0.035f, 12.0f);
            const Vector2 worldAfterZoom = GetScreenToWorld2D(mouse, camera);
            camera.target.x += worldBeforeZoom.x - worldAfterZoom.x;
            camera.target.y += worldBeforeZoom.y - worldAfterZoom.y;
        }

        camera.target.x = std::clamp(camera.target.x, 0.0f, float(grid.width()));
        camera.target.y = std::clamp(camera.target.y, 0.0f, float(grid.height()));
        const int sign = palette.gravitySign();
        const auto cursor = GetScreenToWorld2D(mouse, camera);
        const bool held = painting && !erasing && !shift && !modal && overWorld &&
                          !draggingCamera && IsMouseButtonDown(MOUSE_BUTTON_LEFT);
        simulation.setGravityTool(int(std::floor(cursor.x)), int(std::floor(cursor.y)), brushRadius,
                                  held ? sign : 0);
        simulation.pushTool({cursor.x,cursor.y}, held && palette.pushing() ? brushRadius : 0);
        if(leftPress && held && (palette.meteorTool() || palette.cometTool())) {
            meteorStart=cursor;
            meteorDragging=true;
            meteorLaunched=false;
        }
        if(meteorDragging && (palette.meteorTool() || palette.cometTool()) && !modal && !shift && !erasing) {
            const bool down=IsMouseButtonDown(MOUSE_BUTTON_LEFT);
            const Vector2 delta{cursor.x-meteorStart.x,cursor.y-meteorStart.y};
            const float screenDist=std::hypot(delta.x,delta.y)*camera.zoom;
            const Vector2 origin{
                std::clamp(meteorStart.x,0.f,float(grid.width()-1)),
                std::clamp(meteorStart.y,0.f,float(grid.height()-1))
            };
            if(palette.meteorTool()) {
                if(!meteorLaunched && ((down && screenDist>=8.f) || (!down && screenDist>=3.f))) {
                    simulation.spawnMeteorShower({origin.x,origin.y},{delta.x,delta.y},palette.meteorCount());
                    meteorLaunched=true;
                }
            } else {
                // COMET tool: swipe to launch on a trajectory, or simple click to place stationary.
                if(!meteorLaunched && ((down && screenDist>=8.f) || !down)) {
                    const sim::Vec2 dir = (screenDist>=3.f) ? sim::Vec2{delta.x,delta.y} : sim::Vec2{0.f,0.f};
                    simulation.spawnComet({origin.x,origin.y}, dir);
                    meteorLaunched=true;
                }
            }
            if(!down) meteorDragging=false;
        } else {
            meteorDragging=false;
        }
        if (held && palette.stopping()) simulation.stopTool({cursor.x,cursor.y},brushRadius);
        if(leftPress && held && palette.planetTool()) simulation.placePlanetoid(int(cursor.x),int(cursor.y));
        if(leftPress && held && palette.boulderTool()) simulation.spawnBoulder(int(cursor.x),int(cursor.y),palette.boulderMaterial(),palette.boulderSize());
        static std::uint64_t linkSourceBody = 0;
        static sim::Cell linkEmitterCell{-1, -1};
        if (!palette.linkTool()) { linkSourceBody = 0; linkEmitterCell = {-1, -1}; }
        if (palette.linkTool() && overWorld && !modal && !draggingCamera) {
            if (IsMouseButtonPressed(MOUSE_BUTTON_RIGHT)) { linkSourceBody = 0; linkEmitterCell = {-1, -1}; }
            if (leftPress && held) {
                // First check for Emitter -> SolarCell relay linking (within 6 px of click)!
                const int lx0 = int(std::floor(cursor.x)), ly0 = int(std::floor(cursor.y));
                auto findNearMat = [&](sim::Material want, int& outX, int& outY) -> bool {
                    for (int r = 0; r <= 6; ++r)
                        for (int dy = -r; dy <= r; ++dy)
                            for (int dx = -r; dx <= r; ++dx)
                                if (grid.inBounds(lx0 + dx, ly0 + dy))
                                    if (const auto* q = simulation.particles().get(grid.at(lx0 + dx, ly0 + dy)); q && q->material == want) {
                                        outX = lx0 + dx; outY = ly0 + dy; return true;
                                    }
                    return false;
                };
                int hitX = -1, hitY = -1;
                if (linkEmitterCell.x >= 0 && findNearMat(sim::Material::SolarCell, hitX, hitY)) {
                    simulation.linkEmitterToSolar(linkEmitterCell.x, linkEmitterCell.y, hitX, hitY);
                    linkEmitterCell = {-1, -1};
                } else if (findNearMat(sim::Material::Emitter, hitX, hitY)) {
                    linkEmitterCell = {hitX, hitY};
                    linkSourceBody = 0;
                } else {
                    bool isWh = false;
                    const std::uint64_t hitBody = simulation.singularityBodyAt(cursor.x, cursor.y, &isWh);
                    if (hitBody != 0) {
                        if (!isWh) {
                            linkSourceBody = hitBody;
                            linkEmitterCell = {-1, -1};
                        } else if (linkSourceBody != 0) {
                            simulation.linkWormhole(linkSourceBody, hitBody);
                            linkSourceBody = 0;
                        }
                    } else {
                        linkSourceBody = 0;
                        linkEmitterCell = {-1, -1};
                    }
                }
            }
        }
        if(leftPress && held && palette.crystalTool()) simulation.spawnCrystal(int(cursor.x),int(cursor.y),palette.crystalMaterial(),palette.crystalSize());
        if(leftPress && held && palette.mechanismTool()) simulation.spawnMechanism(int(cursor.x),int(cursor.y));
        if(leftPress && held && palette.soapBubbleActive()) simulation.spawnBubble(int(cursor.x),int(cursor.y),palette.soapBubbleSize(),sim::Material::Soap);
        if(leftPress && held && palette.isLifeCategory()) {
            const auto sp = palette.selectedSpecies();
            const bool matureFlag = sim::isAnimalSpecies(sp) ? palette.animalAdultMode() : true;
            if (simulation.spawnOrganism(sp, int(cursor.x), int(cursor.y), matureFlag)) {
                simulation.recordPlayerDispense(int(cursor.x), int(cursor.y), sim::Material{}, sp);
            }
        }
        const auto applyThermal=[&] {
            if(!held || !palette.thermalSign()) return;
            const int cx=int(std::floor(cursor.x)),cy=int(std::floor(cursor.y));
            const int low=-(brushRadius-1)/2, high=brushRadius/2;
            for(int y=low;y<=high;++y) for(int x=low;x<=high;++x)
                if(Brush::contains(x,y,brushRadius,brush.shape))
                    simulation.addHeat(cx+x,cy+y,palette.thermalSign()*brushRadius*.25f);
        };
        float windSpeed=0.f;
        if(held && palette.windTool()) {
            if(!windDragging) {
                windDragging=true;
                windPrevCursor=cursor;
                windDir={0.f,0.f};
            } else {
                const float dx=cursor.x-windPrevCursor.x, dy=cursor.y-windPrevCursor.y;
                const float mag=std::hypot(dx,dy);
                if(mag>0.25f) {
                    windDir={dx/mag,dy/mag};
                    windSpeed=std::clamp(mag*0.45f,1.5f,7.0f);
                } else if(std::hypot(windDir.x,windDir.y)>0.5f) {
                    windSpeed=1.5f;
                }
                windPrevCursor=cursor;
            }
        } else {
            windDragging=false;
            windDir={0.f,0.f};
        }
        const auto applyPressureTools=[&] {
            if(!held) return;
            const int pSign=palette.pressureSign();
            const bool isWind=palette.windTool() && windSpeed>0.f;
            if(!pSign && !isWind) return;
            const int cx=int(std::floor(cursor.x)), cy=int(std::floor(cursor.y));
            auto stamp=[&](int wx,int wy) {
                if(pSign) simulation.addPressure(wx,wy,pSign*22.0f);
                if(isWind) simulation.addVelocity(wx,wy,windDir.x*windSpeed,windDir.y*windSpeed);
            };
            if(brushRadius<=sim::PressureGrid::CellSize) {
                stamp(cx,cy);
                return;
            }
            const int low=-(brushRadius-1)/2, high=brushRadius/2;
            const int gx0=(cx+low)>>3, gx1=(cx+high)>>3;
            const int gy0=(cy+low)>>3, gy1=(cy+high)>>3;
            for(int gy=gy0;gy<=gy1;++gy) for(int gx=gx0;gx<=gx1;++gx) {
                const int wx=gx*sim::PressureGrid::CellSize+sim::PressureGrid::CellSize/2;
                const int wy=gy*sim::PressureGrid::CellSize+sim::PressureGrid::CellSize/2;
                if(Brush::contains(wx-cx,wy-cy,brushRadius,brush.shape)) stamp(wx,wy);
            }
        };
        if(paused && !modal && held && (palette.thermalSign() || palette.pressureSign() || palette.windTool())) {
            pausedHeatTime+=frameTime;
            while(pausedHeatTime>=FixedStep) {
                applyThermal();
                applyPressureTools();
                if(palette.thermalSign()) simulation.updatePhases();
                pausedHeatTime-=FixedStep;
            }
        } else pausedHeatTime=0;
        const double start = GetTime();
        int steps = 0;
        std::array<double,Timings::count> frameCategories{};
        double frameTickTotal=0;
        auto recordTick=[&] {
            if(!showTimings) return;
            const auto& sample=simulation.timings();
            frameTickTotal+=sample.total;
            for(std::size_t i=0;i<frameCategories.size();++i) frameCategories[i]+=sample.ms[i];
        };
        if (!modal && IsKeyPressed(KEY_PERIOD) && paused) {
            applyThermal();
            applyPressureTools();
            simulation.step();
            recordTick();
            ++steps;
        }
        if (!paused && !modal) {
            accumulator = std::min(accumulator + frameTime, double(FixedStep) * 2.5);
            while (accumulator + 1e-6 >= FixedStep) {
                applyThermal();
                applyPressureTools();
                simulation.step();
                recordTick();
                accumulator = std::max(0.0, accumulator - FixedStep);
                ++steps;
                // Avoid catch-up death spiral: allow a 2nd catch-up step when the first step
                // finished within 75% of the frame budget, otherwise cap remaining debt smoothly.
                if (steps >= 2) {
                    accumulator = std::fmod(accumulator, FixedStep);
                    break;
                }
                if (GetTime() - start >= FixedStep * 0.75) {
                    accumulator = std::min(accumulator, double(FixedStep) * 0.5);
                    break;
                }
            }
        } else {
            accumulator = 0.0;
        }
        tpsTicks += steps;
        const double tpsNow = GetTime();
        if (tpsNow - tpsWindowStart >= 0.5) {
            currentTps = int(std::lround(double(tpsTicks) / (tpsNow - tpsWindowStart)));
            tpsTicks = 0;
            tpsWindowStart = tpsNow;
        }

        const double stepped = GetTime();
        const unsigned sparkle = static_cast<unsigned>(stepped * 24);
        const unsigned liquidFrame = debugPanel.liquidShimmer ? (1U + static_cast<unsigned>(stepped * 3)) : 0U;
        const auto revision = simulation.planetoid().grid.revision();
        const auto origin = GetScreenToWorld2D({Sidebar, 0}, camera);
        const auto window = pixelWindow(origin.x, origin.y, screenWidth - Sidebar, screenHeight - Strip, camera.zoom);
        const bool temperatureView=views.current==View::Temperature;
        const bool incandescentView=views.current==View::Normal;
        const bool lifeView=views.current==View::Life;
        const bool redraw = temperatureView!=lastTemperatureView || incandescentView!=lastIncandescentView || lifeView!=lastLifeView ||
                            ((temperatureView || incandescentView) && simulation.thermalRevision()!=lastThermalRevision) ||
                            simulation.visualRevision()!=lastVisualRevision || window != previousWindow || revision != lastRevision ||
                            sparkle != lastSparkle || liquidFrame != lastLiquidFrame || blobs != lastBlobs;
        const bool interpolate = window.stride==1 && !paused && !modal && !painting && views.current!=View::Chunks;
        if (window.stride == 1) renderer.prepare(simulation, window, blobs, sparkle, liquidFrame, interpolate,temperatureView,temperatureScale,incandescentView,lifeView);
        else if (redraw) rasterize(pixels, simulation, blobs, sparkle, window, liquidFrame,temperatureView,temperatureScale,incandescentView,lifeView);
        previousWindow = window;
        lastRevision = revision;
        lastTemperatureView=temperatureView;
        lastIncandescentView=incandescentView;
        lastLifeView=lifeView;
        lastThermalRevision=simulation.thermalRevision();
        lastVisualRevision=simulation.visualRevision();
        lastSparkle = sparkle;
        lastLiquidFrame = liquidFrame;
        lastBlobs = blobs;
        const double prepared = GetTime();
        if (window.stride == 1) renderer.upload();
        else if (window.width != worldTexture.width || window.height != worldTexture.height) {
            if (worldTexture.id) UnloadTexture(worldTexture);
            // The vector owns the image data. Loading the texture copies it to the GPU.
            worldTexture = LoadTextureFromImage({pixels.data(), window.width, window.height, 1,
                                                PIXELFORMAT_UNCOMPRESSED_R8G8B8A8});
            SetTextureFilter(worldTexture, TEXTURE_FILTER_POINT);
        } else if (redraw) UpdateTexture(worldTexture, pixels.data());
        const double uploaded = GetTime();

        BeginDrawing();
        ClearBackground(Background);
        if(debugPanel.stars && views.current==View::Normal) drawStarfield(clouds,camera,screenWidth,screenHeight);

        BeginMode2D(camera);
        const Color tint = (views.current == View::Search) ? Color{72,78,88,200}
                         : (views.current == View::Gravity) ? Color{155,165,180,195} : WHITE;
        if(incandescentView) drawBlackbodyAuras(simulation,window,camera.zoom,interpolate,blackbodyAura);
        if(views.current==View::Normal) drawGasAuras(simulation,window,camera.zoom,interpolate,sparkle,blackbodyAura);
        if (window.stride == 1) renderer.draw(tint);
        else DrawTextureEx(worldTexture, {float(window.left), float(window.top)}, 0, float(window.stride), tint);
        // Energy-prioritized photon renderer:
        // - Always draws every on-screen non-IR photon in Normal view and every on-screen
        //   photon in Temperature view (at close/medium zoom, zero dropping/flickering).
        // - When zoomed out with huge on-screen counts, biases towards highest-energy (UV+) first.
        // - Trails in Temperature view always prioritize highest-energy (shortest wavelength) photons.
        // - Uses textured aura quads (2 tris) instead of DrawCircleGradient (36 tris) for glows.
        const auto& photons=simulation.photons();
        if(!photons.empty()) {
            const bool showTrails = (views.current==View::Temperature);
            const bool showingIR = debugPanel.infrared || showTrails;
            const bool zoomedFarOut = (camera.zoom < 0.5f);
            // 0.37.6 Cull sub-pixel non-UV photons when zoomed out enough that they only flicker on some frames!
            const bool skipNonUV = showTrails ? (camera.zoom < 0.25f) : (camera.zoom < 0.55f);
            const bool ultraFarOut = (camera.zoom < 0.125f);
            const float left=float(window.left), top=float(window.top);
            const float right=left+float(window.width*window.stride);
            const float bottom=top+float(window.height*window.stride);
            const float trailMargin = std::max(260.f, float(simulation.settings().photonSpeed) * 125.f);

            static std::vector<std::uint32_t> uvOnScreen, visOnScreen, irOnScreen;
            static std::array<std::vector<std::uint32_t>, 4> trailBuckets;
            uvOnScreen.clear();
            visOnScreen.clear();
            irOnScreen.clear();
            if (showTrails && !ultraFarOut) {
                for (auto& b : trailBuckets) b.clear();
            }

            // Single linear viewport-culling pass over photons_:
            // NEVER stride away UV+/X-ray/gamma photons or Neutrons so distant radiation wavefronts
            // are always 100% visible; only stride dense non-UV storms using STABLE p.id with
            // hysteresis on nonUvStride so fluctuating photon counts never chatter across thresholds!
            const std::size_t nPh = photons.size();
            static std::uint32_t nonUvStride = 1U;
            if (nonUvStride == 1U) {
                if (nPh > 85000U) nonUvStride = 4U;
                else if (nPh > 28000U) nonUvStride = 2U;
            } else if (nonUvStride == 2U) {
                if (nPh > 85000U) nonUvStride = 4U;
                else if (nPh < 20000U) nonUvStride = 1U;
            } else {
                if (nPh < 20000U) nonUvStride = 1U;
                else if (nPh < 65000U) nonUvStride = 2U;
            }
            const std::uint32_t nonUvMask = nonUvStride - 1U;
            for (std::size_t i = 0; i < nPh; ++i) {
                const auto& p = photons[i];
                const float wl = p.wavelength;
                const bool isHighEnergy = p.isNeutron || wl < 380.f;
                if (!isHighEnergy) {
                    if (skipNonUV) continue;
                    if (nonUvMask != 0U && (((p.id * 2654435761U) >> 16) & nonUvMask) != 0U) continue;
                }
                const bool isIR = (!p.isNeutron && wl >= 780.f);
                if (isIR && !showingIR) continue;
                const bool inView = (p.x >= left - 4.f && p.y >= top - 4.f && p.x <= right + 4.f && p.y <= bottom + 4.f);
                if (inView) {
                    if (p.isNeutron || wl < 380.f) uvOnScreen.push_back(static_cast<std::uint32_t>(i));
                    else if (!isIR) visOnScreen.push_back(static_cast<std::uint32_t>(i));
                    else irOnScreen.push_back(static_cast<std::uint32_t>(i));
                }
                if (showTrails && !ultraFarOut &&
                    p.x >= left - trailMargin && p.y >= top - trailMargin &&
                    p.x <= right + trailMargin && p.y <= bottom + trailMargin) {
                    const int b = (p.isNeutron || wl < 10.f) ? 0 : (wl < 380.f ? 1 : (wl < 780.f ? 2 : 3));
                    trailBuckets[b].push_back(static_cast<std::uint32_t>(i));
                }
            }

            // 1. Trails in Temperature view: always draw highest-energy buckets first.
            if (showTrails && !ultraFarOut) {
                constexpr std::size_t MaxDrawnTrails = 1000;
                std::size_t remaining = MaxDrawnTrails;
                const double now = double(simulation.radiationTick());
                const double cutoff = std::max(0., now - 120.);
                const float lineThick = std::max(.35f, 1.f / camera.zoom);
                for (int b = 0; b < 4 && remaining > 0; ++b) {
                    auto& bucket = trailBuckets[b];
                    if (bucket.empty()) continue;
                    if (bucket.size() > remaining) {
                        std::nth_element(bucket.begin(), bucket.begin() + remaining, bucket.end(),
                            [&](std::uint32_t a, std::uint32_t c) {
                                if (photons[a].wavelength != photons[c].wavelength)
                                    return photons[a].wavelength < photons[c].wavelength;
                                return photons[a].id < photons[c].id;
                            });
                        bucket.resize(remaining);
                    }
                    for (std::uint32_t idx : bucket) {
                        const auto& photon = photons[idx];
                        const auto trailColor = Fade(photonColor(photon.wavelength), .34f);
                        auto previous = photon.trailStart;
                        auto segment = [&](sim::PhotonTrailPoint end) {
                            const double a = double(previous.tick), bTick = double(end.tick);
                            if (bTick >= cutoff && bTick > a) {
                                const float t = float(std::clamp((cutoff - a) / (bTick - a), 0., 1.));
                                const Vector2 from{previous.x + (end.x - previous.x) * t,
                                                   previous.y + (end.y - previous.y) * t};
                                const Vector2 to{end.x, end.y};
                                if (std::max(from.x, to.x) >= left && std::min(from.x, to.x) <= right &&
                                    std::max(from.y, to.y) >= top && std::min(from.y, to.y) <= bottom)
                                    DrawLineEx(from, to, lineThick, trailColor);
                            }
                            previous = end;
                        };
                        if (photon.hasTrail) {
                            if (const auto* tr = simulation.photonTrail(photon.id))
                                for (const auto& point : *tr) segment(point);
                        }
                        segment({photon.x, photon.y, static_cast<std::uint32_t>(simulation.radiationTick() + 1)});
                    }
                    remaining -= bucket.size();
                }
            }

            // 2. Photon pixels + fast textured aura glows, split into two texture-batched passes
            // so GPU never flushes/rebinds textures per photon (turns up to 8,000 draw calls into 2!).
            auto photonHash16 = [](std::uint32_t id) -> std::uint32_t {
                return (id * 2654435761U) >> 16;
            };
            const Rectangle auraSrc{0.f, 0.f, float(blackbodyAura.width), float(blackbodyAura.height)};
            const std::size_t totalOnScreen = uvOnScreen.size() + visOnScreen.size() + irOnScreen.size();
            static float smoothOnScreen = 0.0f;
            smoothOnScreen = (smoothOnScreen <= 0.0f) ? float(totalOnScreen)
                : (smoothOnScreen * 0.90f + float(totalOnScreen) * 0.10f);
            const bool showRadGlow = (views.current == View::Normal || views.current == View::Temperature);
            static bool softGlowActive = true;
            if (softGlowActive && smoothOnScreen > 2800.f) softGlowActive = false;
            else if (!softGlowActive && smoothOnScreen < 2200.f) softGlowActive = true;
            const bool softGlow = showRadGlow && (camera.zoom >= 1.f) && softGlowActive;
            static int maxUvGlows = 512;
            if (maxUvGlows == 512) {
                if (smoothOnScreen > 28000.f) maxUvGlows = 128;
                else if (smoothOnScreen > 6000.f) maxUvGlows = 256;
            } else if (maxUvGlows == 256) {
                if (smoothOnScreen > 28000.f) maxUvGlows = 128;
                else if (smoothOnScreen < 4000.f) maxUvGlows = 512;
            } else {
                if (smoothOnScreen < 4000.f) maxUvGlows = 512;
                else if (smoothOnScreen < 20000.f) maxUvGlows = 256;
            }
            const float pixSize = ultraFarOut ? std::max(1.f, 1.f / camera.zoom) : 1.f;

            // Pass A: Draw ALL photon aura glows consecutively (single blackbodyAura texture batch!).
            if (showRadGlow && !ultraFarOut) {
                if (!uvOnScreen.empty()) {
                    const std::uint32_t uvGlowThresh = (int(uvOnScreen.size()) > maxUvGlows)
                        ? static_cast<std::uint32_t>(std::max<std::size_t>(1U, (std::size_t(maxUvGlows) * 65536U) / uvOnScreen.size()))
                        : 65536U;
                    int uvGlows = 0;
                    for (std::uint32_t idx : uvOnScreen) {
                        if (uvGlows >= maxUvGlows) break;
                        const auto& photon = photons[idx];
                        if (uvGlowThresh < 65536U && photonHash16(photon.id ^ 0x9e3779b9U) >= uvGlowThresh) continue;
                        const auto color = photon.isNeutron ? Color{36, 244, 255, 255} : photonColor(photon.wavelength);
                        DrawTexturePro(blackbodyAura, auraSrc,
                                       {photon.x - 8.f, photon.y - 8.f, 16.f, 16.f}, {0, 0}, 0, Fade(color, .80f));
                        ++uvGlows;
                    }
                }
                if (softGlow) {
                    auto drawSoftTier = [&](const std::vector<std::uint32_t>& tier) {
                        for (std::uint32_t idx : tier) {
                            const auto& photon = photons[idx];
                            const auto color = photon.isNeutron ? Color{36, 244, 255, 255} : photonColor(photon.wavelength);
                            DrawTexturePro(blackbodyAura, auraSrc,
                                           {photon.x - 3.f, photon.y - 3.f, 6.f, 6.f}, {0, 0}, 0, Fade(color, .42f));
                        }
                    };
                    if (!skipNonUV) {
                        drawSoftTier(visOnScreen);
                        if (showingIR) drawSoftTier(irOnScreen);
                    }
                }
            }

            // Pass B: Draw ALL photon core pixels consecutively (single white-texture batch, capped for high FPS!).
            std::size_t budget = zoomedFarOut ? 3500U : 9000U;
            auto drawCoreTier = [&](const std::vector<std::uint32_t>& tier) {
                if (tier.empty() || budget == 0) return;
                const std::uint32_t thresh = (tier.size() <= budget)
                    ? 65536U
                    : static_cast<std::uint32_t>(std::max<std::size_t>(1U, (budget * 65536U) / tier.size()));
                std::size_t drawn = 0;
                for (std::uint32_t idx : tier) {
                    const auto& photon = photons[idx];
                    if (thresh < 65536U && photonHash16(photon.id) >= thresh) continue;
                    const auto color = photon.isNeutron ? Color{36, 244, 255, 255} : photonColor(photon.wavelength);
                    if (ultraFarOut) {
                        DrawRectangleV({photon.x, photon.y}, {pixSize, pixSize}, Fade(color, .88f));
                    } else {
                        DrawRectangle(int(photon.x), int(photon.y), 1, 1, Fade(color, .88f));
                    }
                    ++drawn;
                }
                budget = (drawn >= budget) ? 0U : (budget - drawn);
            };
            drawCoreTier(uvOnScreen);
            if (!skipNonUV) {
                drawCoreTier(visOnScreen);
                if (showingIR) drawCoreTier(irOnScreen);
            }
        }
        // Mild yellow electric glow around active Spark pixels (weakens smoothly as strength drains)
        if (!simulation.activeSparkHandles().empty() && views.current == View::Normal) {
            const Rectangle auraSrc{0, 0, float(blackbodyAura.width), float(blackbodyAura.height)};
            const float sLeft = float(window.left), sTop = float(window.top);
            const float sRight = sLeft + float(window.width * window.stride);
            const float sBottom = sTop + float(window.height * window.stride);
            const auto& sh = simulation.activeSparkHandles();
            const std::size_t stride = (sh.size() > 800U) ? (sh.size() / 800U) : 1U;
            BeginBlendMode(BLEND_ADDITIVE);
            for (std::size_t i = 0; i < sh.size(); i += stride) {
                const auto* sp = simulation.particles().get(sh[i]);
                if (!sp || sp->sparkStrength <= 0.0f) continue;
                const float sx = float(sp->x()) + 0.5f;
                const float sy = float(sp->y()) + 0.5f;
                if (sx < sLeft - 10.f || sx > sRight + 10.f || sy < sTop - 10.f || sy > sBottom + 10.f) continue;
                const float frac = std::clamp(sp->sparkStrength / 100.0f, 0.12f, 1.0f);
                const float rad = 1.6f + 1.8f * frac;
                const float alpha = 0.04f + 0.11f * frac;
                DrawTexturePro(blackbodyAura, auraSrc,
                               {sx - rad, sy - rad, rad * 2.f, rad * 2.f}, {0, 0}, 0,
                               Fade(Color{255, 236, 96, 255}, alpha));
            }
            EndBlendMode();
        }
        // 0.36.3 Sanctuary life-support green boundary ring (steady when power > 900, flickering when 1..900)
        if (!simulation.sanctuaryFields().empty()) {
            const float tNow = float(GetTime());
            for (const auto& sf : simulation.sanctuaryFields()) {
                if (sf.power <= 0) continue;
                float alpha = 0.72f;
                if (sf.power <= sim::Simulation::SanctuaryFlickerPower) {
                    const float frac = float(sf.power) / float(sim::Simulation::SanctuaryFlickerPower);
                    const float flick = 0.5f + 0.5f * std::sin(tNow * (14.0f + (1.0f - frac) * 24.0f) + sf.x * 0.1f);
                    if (flick < (0.55f - 0.35f * frac)) continue; // intermittent flicker-out!
                    alpha = 0.25f + 0.45f * frac * flick;
                }
                const float thick = std::max(1.2f, 1.8f / camera.zoom);
                DrawRing({sf.x, sf.y}, std::max(0.0f, sf.radius - thick * 0.5f),
                         sf.radius + thick * 0.5f, 0.0f, 360.0f, 64,
                         Fade(Color{76, 242, 138, 255}, alpha));
                DrawRing({sf.x, sf.y}, std::max(0.0f, sf.radius - thick * 1.8f),
                         sf.radius + thick * 1.8f, 0.0f, 360.0f, 64,
                         Fade(Color{76, 242, 138, 255}, alpha * 0.22f));
            }
        }
        // Emitter -> SolarCell relay links & live LINK-tool preview (visible even without Black Holes!)
        if (palette.linkTool()) {
            for (const auto& [eh, ec] : simulation.emitterConfigs()) {
                if (!ec.trackSolar || !ec.targetSolar) continue;
                const auto* ep = simulation.particles().get(eh);
                const auto* sp = simulation.particles().get(ec.targetSolar);
                if (!ep || !sp || ep->material != sim::Material::Emitter || sp->material != sim::Material::SolarCell) continue;
                const float ax = float(ep->x()) + 0.5f, ay = float(ep->y()) + 0.5f;
                const float bx = float(sp->x()) + 0.5f, by = float(sp->y()) + 0.5f;
                const float dx = bx - ax, dy = by - ay;
                const float dist = std::hypot(dx, dy);
                if (dist > 1.f) {
                    const int segs = std::clamp(int(dist / 10.f), 2, 40);
                    for (int si = 0; si < segs; si += 2) {
                        const float t0 = float(si) / float(segs);
                        const float t1 = std::min(1.f, float(si + 1) / float(segs));
                        DrawLineEx({ax + dx * t0, ay + dy * t0}, {ax + dx * t1, ay + dy * t1},
                                   std::max(1.f, 1.4f / camera.zoom), Color{120, 255, 160, 195});
                    }
                }
            }
            if (linkEmitterCell.x >= 0 && overWorld) {
                DrawCircleLines(linkEmitterCell.x, linkEmitterCell.y, std::max(2.5f, 3.5f / camera.zoom), Color{120, 255, 160, 255});
                DrawLineEx({float(linkEmitterCell.x) + 0.5f, float(linkEmitterCell.y) + 0.5f},
                           {cursor.x, cursor.y},
                           std::max(1.f, 1.5f / camera.zoom), Color{120, 255, 160, 220});
            }
        }
        // Permanent soft neon-green glowing aura around Strangelet pixels
        if (!simulation.strangeletHandles().empty() && views.current != View::Temperature) {
            const Rectangle auraSrc{0, 0, float(blackbodyAura.width), float(blackbodyAura.height)};
            const float sLeft = float(window.left), sTop = float(window.top);
            const float sRight = sLeft + float(window.width * window.stride);
            const float sBottom = sTop + float(window.height * window.stride);
            const auto& sh = simulation.strangeletHandles();
            const std::size_t stride = (sh.size() > 600U) ? (sh.size() / 600U) : 1U;
            for (std::size_t i = 0; i < sh.size(); i += stride) {
                const auto* sp = simulation.particles().get(sh[i]);
                if (!sp || sp->material != sim::Material::Strangelet) continue;
                const float sx = float(sp->x()) + 0.5f;
                const float sy = float(sp->y()) + 0.5f;
                if (sx < sLeft - 10.f || sx > sRight + 10.f || sy < sTop - 10.f || sy > sBottom + 10.f) continue;
                const float densFrac = std::clamp(sp->mass / 1000.0f, 0.0f, 1.0f);
                const float rad = 3.5f + 3.0f * densFrac;
                const float alpha = 0.08f + 0.10f * densFrac;
                DrawTexturePro(blackbodyAura, auraSrc,
                               {sx - rad, sy - rad, rad * 2.f, rad * 2.f}, {0, 0}, 0,
                               Fade(Color{48, 255, 86, 255}, alpha));
            }
        }
        // Blocky Event Horizons for Black Holes & White Holes, plus Wormhole link lines
        if (!simulation.blackHoleHandles().empty() || !simulation.whiteHoleHandles().empty()) {
            const auto& grids = simulation.field().grids;
            for (const auto& g : grids) {
                if (!g.isBlackHole && !g.isWhiteHole) continue;
                const sim::Vec2 disp = interpolate ? g.displayOffset() : sim::Vec2{};
                const int cx = int(std::lround(float(g.center.x) + disp.x));
                const int cy = int(std::lround(float(g.center.y) + disp.y));
                const int r = std::max(3, int(std::lround(g.eventHorizonRadius())));
                const Color fillCol = g.isWhiteHole ? Color{244, 253, 255, 255} : Color{5, 3, 12, 255};
                const Color rimCol  = g.isWhiteHole ? Color{135, 238, 255, 250} : Color{132, 74, 214, 250};
                const float pulse = 0.5f + 0.5f * std::sin(float(GetTime()) * 3.2f + float(g.body) * 1.3f);
                const float reach = 2.6f + 1.8f * pulse; // breathes 2.6..4.4 px inward & outward!
                const int pad = int(std::ceil(reach));
                const int r2 = r * r;
                auto inDisk = [&](int dx, int dy) { return dx * dx + dy * dy <= r2; };
                // Solid blocky interior + clean 1-px-everywhere rim + strong inward & outward breathing aura
                for (int dy = -r - pad; dy <= r + pad; ++dy) {
                    for (int dx = -r - pad; dx <= r + pad; ++dx) {
                        const bool inside = inDisk(dx, dy);
                        const float dist = std::hypot(float(dx), float(dy));
                        const float fromRim = std::abs(dist - float(r));
                        if (inside) {
                            const bool isRim = !inDisk(dx - 1, dy) || !inDisk(dx + 1, dy) ||
                                               !inDisk(dx, dy - 1) || !inDisk(dx, dy + 1);
                            if (isRim) {
                                DrawRectangle(cx + dx, cy + dy, 1, 1, rimCol);
                            } else {
                                DrawRectangle(cx + dx, cy + dy, 1, 1, fillCol);
                                if (fromRim <= reach) {
                                    const float falloff = 1.0f - (fromRim / (reach + 0.5f));
                                    const float a = (0.28f + 0.44f * pulse) * falloff * falloff;
                                    DrawRectangle(cx + dx, cy + dy, 1, 1, Fade(rimCol, a));
                                }
                            }
                        } else if (fromRim <= reach) {
                            const float falloff = 1.0f - (fromRim / (reach + 0.5f));
                            const float a = (0.26f + 0.44f * pulse) * falloff * falloff;
                            DrawRectangle(cx + dx, cy + dy, 1, 1, Fade(rimCol, a));
                        }
                    }
                }
                if (linkSourceBody != 0 && g.body == linkSourceBody) {
                    DrawCircleLines(cx, cy, float(r) + 2.5f, Color{120, 255, 220, 255});
                }
            }
            if (views.current == View::Gravity || palette.linkTool()) {
                for (const auto& g : grids) {
                    if (!g.isBlackHole || g.linkedBody == 0) continue;
                    for (const auto& wh : grids) {
                        if (wh.body != g.linkedBody || !wh.isWhiteHole) continue;
                        const auto a = g.origin(), b = wh.origin();
                        const float dx = b.x - a.x, dy = b.y - a.y;
                        const float dist = std::hypot(dx, dy);
                        if (dist > 1.f) {
                            const int segs = std::clamp(int(dist / 6.f), 4, 80);
                            for (int si = 0; si < segs; si += 2) {
                                const float t0 = float(si) / float(segs);
                                const float t1 = float(std::min(si + 1, segs)) / float(segs);
                                DrawLineEx({a.x + dx * t0, a.y + dy * t0},
                                           {a.x + dx * t1, a.y + dy * t1},
                                           std::max(1.f, 1.5f / camera.zoom),
                                           Color{160, 220, 255, 195});
                            }
                        }
                        break;
                    }
                }
                if (palette.linkTool() && linkSourceBody != 0 && overWorld) {
                    for (const auto& g : grids) {
                        if (g.body == linkSourceBody) {
                            DrawLineEx({g.origin().x, g.origin().y}, {cursor.x, cursor.y},
                                       std::max(1.f, 1.5f / camera.zoom), Color{120, 255, 220, 200});
                            break;
                        }
                    }
                }
            }
        }
        // False Vacuum Decay shimmery red bubble overlay (fading smoothly over the outer ~20 px),
        // plus visual-only laws: Circle-Pixels, Rainbow-Tint, and hardware Invert-Colors!
        if (!simulation.vacuumFields().empty()) {
            const float tNow = float(GetTime());
            for (const auto& vf : simulation.vacuumFields()) {
                const Vector2 center{float(vf.x) + 0.5f, float(vf.y) + 0.5f};
                const float r = vf.radius;
                // Circle-Pixels visual-only law: re-render occupied cells inside the bubble as crisp circles!
                if ((vf.laws & sim::Simulation::VacuumCirclePixels) && camera.zoom >= 1.5f) {
                    const int lim = std::min(72, int(std::ceil(r)));
                    const int x0 = std::max(window.left, vf.x - lim);
                    const int x1 = std::min(window.left + window.width * window.stride, vf.x + lim);
                    const int y0 = std::max(window.top, vf.y - lim);
                    const int y1 = std::min(window.top + window.height * window.stride, vf.y + lim);
                    const float r2 = r * r;
                    int drawn = 0;
                    for (int py = y0; py <= y1 && drawn < 4500; ++py) {
                        for (int px = x0; px <= x1 && drawn < 4500; ++px) {
                            const float ddx = float(px - vf.x), ddy = float(py - vf.y);
                            if (ddx * ddx + ddy * ddy > r2) continue;
                            const sim::ParticleHandle ch = grid.at(px, py);
                            if (!ch) continue;
                            const auto* qp = simulation.particles().get(ch);
                            if (!qp || sim::isFreeGas(*qp)) continue;
                            DrawRectangle(px, py, 1, 1, Color{15, 21, 35, 255});
                            const Color pc = grain(qp->material, qp->visualSeed, static_cast<unsigned>(simulation.tickCount()));
                            DrawCircleV({float(px) + 0.5f, float(py) + 0.5f}, 0.47f, pc);
                            ++drawn;
                        }
                    }
                }
                // Invert-Colors visual-only law: hardware-invert every pixel (including background!)
                if (vf.laws & sim::Simulation::VacuumInvertColors) {
                    rlSetBlendFactors(RL_ONE_MINUS_DST_COLOR, RL_ZERO, RL_FUNC_ADD);
                    BeginBlendMode(BLEND_CUSTOM);
                    DrawCircleV(center, r, WHITE);
                    EndBlendMode();
                }
                // Rainbow-Tint visual-only law: cycling psychedelic HSV wash inside the bubble
                if (vf.laws & sim::Simulation::VacuumRainbow) {
                    const float hue = std::fmod(tNow * 95.0f + float(vf.seed & 359U), 360.0f);
                    DrawCircleV(center, r, Fade(ColorFromHSV(hue, 0.85f, 1.0f), 0.20f));
                }
                const float fadeW = std::min(22.0f, r * 0.65f);
                const float coreR = std::max(0.0f, r - fadeW);
                const float shimmer = 0.5f + 0.5f * std::sin(tNow * 4.2f + float(vf.seed & 255U) * 0.1f);
                const float baseAlpha = 0.16f + 0.05f * shimmer;
                if (coreR > 0.5f) {
                    DrawCircleV(center, coreR, Fade(Color{235, 32, 58, 255}, baseAlpha));
                }
                // Smooth multi-ring fade from coreR -> r (~20 px feathered edge)
                constexpr int FadeSteps = 10;
                for (int s = 0; s < FadeSteps; ++s) {
                    const float f0 = float(s) / float(FadeSteps);
                    const float f1 = float(s + 1) / float(FadeSteps);
                    const float r0 = coreR + fadeW * f0;
                    const float r1 = coreR + fadeW * f1;
                    const float a = baseAlpha * (1.0f - f0) * (1.0f - f0);
                    DrawRing(center, r0, r1, 0.f, 360.f, 48, Fade(Color{245, 38, 66, 255}, a));
                }
                // Subtle animated shimmer ripples inside the bubble + crisp expanding wavefront
                for (int w = 0; w < 2; ++w) {
                    const float phase = std::fmod(tNow * 0.55f + float(w) * 0.5f, 1.0f);
                    const float rr = std::max(1.0f, r * phase);
                    const float wa = (1.0f - phase) * 0.22f;
                    DrawRing(center, std::max(0.0f, rr - 1.5f), rr, 0.f, 360.f, 48,
                             Fade(Color{255, 110, 130, 255}, wa));
                }
                const float wallAlpha = (vf.radius < vf.maxRadius) ? (0.48f + 0.22f * shimmer) : (0.24f + 0.12f * shimmer);
                DrawRing(center, std::max(0.0f, r - 1.2f), r, 0.f, 360.f, 64,
                         Fade(Color{255, 86, 108, 255}, wallAlpha));
            }
        }
        if (!simulation.explosiveFlashes().empty() && views.current != View::Temperature) {
            BeginBlendMode(BLEND_ADDITIVE);
            for (const auto& ef : simulation.explosiveFlashes()) {
                const float frac = std::clamp(float(ef.age) / float(std::max(1, ef.maxAge)), 0.0f, 1.0f);
                const float alpha = (1.0f - frac) * (1.0f - 0.35f * frac);
                const Vector2 c{ef.x, ef.y};
                if (ef.kind == 0) {
                    // Signature DEST 4-pointed red-orange-yellow cross beams!
                    const float len = ef.radius * (0.75f + 0.65f * frac);
                    const float wOuter = std::max(1.4f, 3.8f * (1.0f - 0.45f * frac));
                    const float wMid   = std::max(0.9f, 2.2f * (1.0f - 0.45f * frac));
                    const float wCore  = std::max(0.6f, 1.1f * (1.0f - 0.35f * frac));
                    const Color cRed   = Fade(Color{255, 36, 18, 255}, alpha * 0.88f);
                    const Color cOrg   = Fade(Color{255, 148, 26, 255}, alpha * 0.94f);
                    const Color cYel   = Fade(Color{255, 248, 155, 255}, alpha);
                    // Horizontal & vertical outer red beams
                    DrawLineEx({c.x - len, c.y}, {c.x + len, c.y}, wOuter, cRed);
                    DrawLineEx({c.x, c.y - len}, {c.x, c.y + len}, wOuter, cRed);
                    // Mid orange beams
                    DrawLineEx({c.x - len * 0.74f, c.y}, {c.x + len * 0.74f, c.y}, wMid, cOrg);
                    DrawLineEx({c.x, c.y - len * 0.74f}, {c.x, c.y + len * 0.74f}, wMid, cOrg);
                    // Inner bright yellow-white beams & star core
                    DrawLineEx({c.x - len * 0.45f, c.y}, {c.x + len * 0.45f, c.y}, wCore, cYel);
                    DrawLineEx({c.x, c.y - len * 0.45f}, {c.x, c.y + len * 0.45f}, wCore, cYel);
                    DrawCircleV(c, std::max(1.5f, 3.2f * (1.0f - 0.4f * frac)), cYel);
                } else if (ef.kind == 1) {
                    // Flashbang blinding white-cyan photon burst!
                    const float r = ef.radius * (0.20f + 0.85f * frac);
                    DrawCircleV(c, std::max(2.0f, ef.radius * 0.45f * (1.0f - frac)),
                                Fade(Color{235, 252, 255, 255}, alpha * 0.95f));
                    DrawRing(c, std::max(0.0f, r - 2.2f), r, 0.0f, 360.0f, 48,
                             Fade(Color{165, 245, 255, 255}, alpha * 0.85f));
                } else {
                    // Subtle firework burst pop halo in the firework's rainbow hue!
                    const Color popCol = ColorFromHSV(float(ef.hue % 360U), 0.78f, 1.0f);
                    const float r = ef.radius * (0.25f + 0.75f * frac);
                    const float coreR = ef.radius * 0.30f * (1.0f - frac);
                    DrawTexturePro(blackbodyAura, {0, 0, float(blackbodyAura.width), float(blackbodyAura.height)},
                                   {c.x - coreR, c.y - coreR, coreR * 2.0f, coreR * 2.0f}, {0, 0}, 0.0f,
                                   Fade(popCol, alpha * 0.45f));
                    DrawRing(c, std::max(0.0f, r - 1.0f), r, 0.0f, 360.0f, 36,
                             Fade(popCol, alpha * 0.35f));
                }
            }
            EndBlendMode();
        }
        // Electric Lightning bolts: 3-layer additive glow (wide blue-violet halo, cyan inner bloom,
        // dazzling pure-white stepped-leader core + return-stroke surge + impact flare)!
        if (!simulation.lightningBolts().empty() && views.current != View::Temperature) {
            BeginBlendMode(BLEND_ADDITIVE);
            for (const auto& bolt : simulation.lightningBolts()) {
                const bool mini = (bolt.leaderSteps <= 2);
                const float afterLeader = float(std::max(0, bolt.age - bolt.leaderSteps));
                const float fadeSpan = float(std::max(1, bolt.maxAge - bolt.leaderSteps));
                const float fade = std::clamp(1.0f - afterLeader / fadeSpan, 0.0f, 1.0f);
                // Return-stroke flash peak right when the leader completes, then crackling fade!
                const float returnSurge = (bolt.age == bolt.leaderSteps || bolt.age == bolt.leaderSteps + 1) ? 1.25f : 1.0f;
                const float flicker = ((bolt.age & 1) == 0) ? 1.0f : 0.84f;
                const float baseAlpha = std::min(1.0f, fade * fade * returnSurge * flicker);
                if (baseAlpha <= 0.01f) continue;

                const float invZ = 1.0f / std::max(0.5f, camera.zoom);
                for (const auto& seg : bolt.segments) {
                    if (!seg.active || int(seg.step) > bolt.age) continue;
                    // Forks/twigs fade slightly faster than the hot main return-stroke channel
                    const float dMul = (seg.depth == 0) ? 1.0f : (seg.depth == 1 ? 0.68f : 0.42f);
                    const float a = baseAlpha * dMul;
                    const float sScale = mini ? 0.55f : 1.0f;
                    const float wHalo = std::max(invZ * 2.0f, ((seg.depth == 0) ? 5.6f : (seg.depth == 1 ? 3.2f : 1.8f)) * sScale);
                    const float wMid  = std::max(invZ * 1.2f, ((seg.depth == 0) ? 2.5f : (seg.depth == 1 ? 1.5f : 0.9f)) * sScale);
                    const float wCore = std::max(invZ * 0.7f, ((seg.depth == 0) ? 1.15f : (seg.depth == 1 ? 0.8f : 0.55f)) * sScale);
                    const Vector2 p0{seg.x0, seg.y0}, p1{seg.x1, seg.y1};
                    DrawLineEx(p0, p1, wHalo, Fade(Color{65, 145, 255, 255}, a * 0.28f));
                    DrawLineEx(p0, p1, wMid,  Fade(Color{155, 232, 255, 255}, a * 0.62f));
                    DrawLineEx(p0, p1, wCore, Fade(Color{255, 255, 255, 255}, a * 0.96f));
                }
                if (bolt.hasImpact) {
                    const float impR = (mini ? 4.5f : 11.0f) * (0.45f + 0.55f * fade);
                    const Vector2 ic{bolt.impactX, bolt.impactY};
                    DrawCircleV(ic, impR, Fade(Color{95, 185, 255, 255}, baseAlpha * 0.35f));
                    DrawCircleV(ic, impR * 0.48f, Fade(Color{215, 248, 255, 255}, baseAlpha * 0.78f));
                    DrawCircleV(ic, std::max(1.0f, impR * 0.22f), Fade(WHITE, baseAlpha));
                }
            }
            EndBlendMode();
        }
        if (simulation.hasActiveFireworks() && views.current != View::Temperature) {
            const float vLeft = float(window.left) - 10.0f;
            const float vTop = float(window.top) - 10.0f;
            const float vRight = float(window.left + window.width * window.stride) + 10.0f;
            const float vBottom = float(window.top + window.height * window.stride) + 10.0f;
            const auto& fGrids = simulation.field().grids;
            const Rectangle auraSrc{0, 0, float(blackbodyAura.width), float(blackbodyAura.height)};
            BeginBlendMode(BLEND_ADDITIVE);
            for (const auto& fp : simulation.particles().slots()) {
                if (!fp.alive || fp.material != sim::Material::Fireworks || fp.aux1 == 0) continue;
                float fx = float(fp.x()) + 0.5f, fy = float(fp.y()) + 0.5f;
                if (interpolate && fp.owner >= 0 && fp.owner < int(fGrids.size())) {
                    const auto off = fGrids[fp.owner].displayOffset();
                    fx += off.x; fy += off.y;
                }
                if (fx < vLeft || fx > vRight || fy < vTop || fy > vBottom) continue;
                Color glow;
                float rad;
                if (fp.aux1 == 2) {
                    const float life = std::clamp(float(fp.countdown) / 30.0f, 0.25f, 1.0f);
                    glow = Fade(ColorFromHSV(float((fp.aux0 % 360 + 360) % 360), 0.88f, 1.0f), 0.34f * life);
                    rad = 2.6f + 1.0f * life;
                } else if (fp.aux1 == 3) {
                    glow = Color{255, 245, 190, 110};
                    rad = 3.5f;
                } else {
                    glow = Color{255, 200, 95, 85};
                    rad = 2.4f;
                }
                DrawTexturePro(blackbodyAura, auraSrc,
                               {fx - rad, fy - rad, rad * 2.0f, rad * 2.0f}, {0, 0}, 0.0f, glow);
            }
            EndBlendMode();
        }
        animalSprites.drawAll(simulation, views.current == View::Life, views.current == View::Temperature, interpolate);
        if (views.current == View::Chunks) drawChunks(simulation, window, camera.zoom);
        if (views.current == View::Gravity) drawGravity(simulation, window, camera.zoom, interpolate, debugPanel.trails);
        if (views.current == View::Pressure) drawPressure(simulation, window, camera.zoom);
        if (views.current == View::Search) drawSearch(simulation, window, interpolate, camera.zoom, searchFilter);
        EndMode2D();
        if (debugPanel.border) {
            BeginScissorMode(Sidebar, 0, screenWidth - Sidebar, screenHeight - Strip);
            const auto tl = GetWorldToScreen2D({0.f, 0.f}, camera);
            const auto br = GetWorldToScreen2D({float(grid.width()), float(grid.height())}, camera);
            DrawRectangleLinesEx({tl.x, tl.y, br.x - tl.x, br.y - tl.y}, 1.f, Fade(WHITE, 0.85f));
            EndScissorMode();
        }
        if(debugPanel.names) {
            BeginScissorMode(Sidebar,0,screenWidth-Sidebar,screenHeight-Strip);
            for(const auto& g:simulation.field().grids) {
                if(!g.natural()) continue;
                // For rocky/ocean worlds (<=75% gas), sample the non-gas
                // silhouette so wiggling atmospheres don't jitter the label.
                // For gas-dominated worlds (>75% gas), place the label outside
                // the bulk of the atmosphere (ignoring isolated outer wisps).
                int edge=std::min(sim::GravityGrid::Mid-1,g.rail.range);
                if (!g.gasDominated) {
                    while(edge>0) {
                        const auto* p=simulation.particles().get(g.at(edge,0));
                        if(p && !sim::isGas(p->material)) break;
                        --edge;
                    }
                }
                if (g.gasDominated || edge==0) {
                    edge=std::min(sim::GravityGrid::Mid-1,g.rail.range);
                    while(edge>0) {
                        int hits=0;
                        for (int dy=-2; dy<=2; ++dy)
                            if (g.at(edge,dy)) ++hits;
                        if (hits>=2) break;
                        --edge;
                    }
                    if (edge==0) {
                        edge=std::min(sim::GravityGrid::Mid-1,g.rail.range);
                        while(edge>0 && !g.at(edge,0)) --edge;
                    }
                }
                const auto off=interpolate?g.displayOffset():sim::Vec2{};
                const auto pos=GetWorldToScreen2D({g.center.x+off.x+edge+1,g.center.y+off.y},camera);
                const int x=int(pos.x)+8, y=int(pos.y)-9;
                DrawRectangle(x-4,y-2,width(g.name.c_str(),24)+8,28,Color{7,13,29,180});
                label(g.name.c_str(),x,y,ColorFromHSV(g.hue,.42f,1),24);
            }
            EndScissorMode();
        }

        // Life View migration arrows + evolution/abiogenesis/player-dispense stars (with hover tooltips).
        if (views.current == View::Life && showMigrations &&
            (!simulation.migrations().empty() || !simulation.evolutionEvents().empty())) {
            BeginScissorMode(Sidebar, 0, screenWidth - Sidebar, screenHeight - Strip);
            std::unordered_map<std::uint64_t, const sim::GravityGrid*> bodyLookup;
            for (const auto& g : simulation.planetoid().field.grids) {
                if (g.body != 0) bodyLookup[g.body] = &g;
            }
            std::vector<sim::MigrationEvent> liveEvents;
            liveEvents.reserve(simulation.migrations().size());
            for (const auto& ev : simulation.migrations()) {
                if (bodyLookup.find(ev.fromBody) != bodyLookup.end() &&
                    bodyLookup.find(ev.toBody) != bodyLookup.end()) {
                    liveEvents.push_back(ev);
                }
            }
            // Group by unordered body pair so parallel & bidirectional arrows fan out cleanly!
            std::unordered_map<std::uint64_t, std::vector<std::size_t>> pairGroups;
            for (std::size_t i = 0; i < liveEvents.size(); ++i) {
                const std::uint64_t lo = std::min(liveEvents[i].fromBody, liveEvents[i].toBody);
                const std::uint64_t hi = std::max(liveEvents[i].fromBody, liveEvents[i].toBody);
                const std::uint64_t key = (lo << 32U) ^ (hi * 2654435761ULL);
                pairGroups[key].push_back(i);
            }
            auto distPtSeg = [](Vector2 p, Vector2 a, Vector2 b) -> float {
                const float abx = b.x - a.x, aby = b.y - a.y;
                const float len2 = abx * abx + aby * aby;
                if (len2 < 1e-4f) return std::hypot(p.x - a.x, p.y - a.y);
                const float t = std::clamp(((p.x - a.x) * abx + (p.y - a.y) * aby) / len2, 0.f, 1.f);
                return std::hypot(p.x - (a.x + abx * t), p.y - (a.y + aby * t));
            };
            int hoveredEventIdx = -1;
            float bestHoverD = 10.0f;
            struct ArrowGeom {
                std::size_t evIdx = 0;
                Vector2 start{}, ctrl{}, end{};
                Vector2 tipDir{1.f, 0.f};
            };
            std::vector<ArrowGeom> geoms;
            geoms.reserve(liveEvents.size());
            for (const auto& [key, indices] : pairGroups) {
                const int total = int(indices.size());
                for (int slot = 0; slot < total; ++slot) {
                    const std::size_t ei = indices[slot];
                    const auto& ev = liveEvents[ei];
                    const auto* gFrom = bodyLookup[ev.fromBody];
                    const auto* gTo   = bodyLookup[ev.toBody];
                    const auto offA = interpolate ? gFrom->displayOffset() : sim::Vec2{};
                    const auto offB = interpolate ? gTo->displayOffset()   : sim::Vec2{};
                    const Vector2 pA = GetWorldToScreen2D({gFrom->center.x + offA.x, gFrom->center.y + offA.y}, camera);
                    const Vector2 pB = GetWorldToScreen2D({gTo->center.x + offB.x,   gTo->center.y + offB.y},   camera);
                    const float dx = pB.x - pA.x, dy = pB.y - pA.y;
                    const float dist = std::hypot(dx, dy);
                    if (dist < 24.f) continue;
                    const float ux = dx / dist, uy = dy / dist;
                    const float signFlip = (ev.fromBody < ev.toBody) ? 1.f : -1.f;
                    const float nx = -uy * signFlip, ny = ux * signFlip;
                    const float padA = std::min(dist * 0.28f, std::max(14.f, std::sqrt(std::max(1.f, gFrom->mass())) * 0.16f * camera.zoom + 10.f));
                    const float padB = std::min(dist * 0.28f, std::max(14.f, std::sqrt(std::max(1.f, gTo->mass())) * 0.16f * camera.zoom + 12.f));
                    const Vector2 start{pA.x + ux * padA, pA.y + uy * padA};
                    const Vector2 end  {pB.x - ux * padB, pB.y - uy * padB};
                    const float stepBow = std::clamp(220.f / float(std::max(4, total)), 14.f, 28.f);
                    const float spread = (total == 1) ? 26.f : ((float(slot) - 0.5f * float(total - 1)) * stepBow + (signFlip * 10.f));
                    const float bow = std::clamp(spread, -180.f, 180.f);
                    const Vector2 ctrl{(start.x + end.x) * 0.5f + nx * bow,
                                       (start.y + end.y) * 0.5f + ny * bow};

                    constexpr int Segs = 18;
                    Vector2 prev = start;
                    Vector2 tipDir{ux, uy};
                    for (int s = 1; s <= Segs; ++s) {
                        const float t = float(s) / float(Segs);
                        const float it = 1.f - t;
                        const Vector2 cur{
                            it * it * start.x + 2.f * it * t * ctrl.x + t * t * end.x,
                            it * it * start.y + 2.f * it * t * ctrl.y + t * t * end.y
                        };
                        if (overWorld) {
                            const float d = distPtSeg(mouse, prev, cur);
                            if (d < bestHoverD) { bestHoverD = d; hoveredEventIdx = int(ei); }
                        }
                        if (s == Segs) {
                            const float tdx = cur.x - prev.x, tdy = cur.y - prev.y;
                            const float tm = std::max(1e-3f, std::hypot(tdx, tdy));
                            tipDir = {tdx / tm, tdy / tm};
                        }
                        prev = cur;
                    }
                    geoms.push_back({ei, start, ctrl, end, tipDir});
                }
            }
            // Draw non-hovered arrows first, then hovered arrow on top!
            // Solid = bloomed & extant; Dashed = arrived but never bloomed; Dotted = bloomed but now extinct (no spores left).
            auto drawArrow = [&](const ArrowGeom& ag, bool isHov) {
                const auto& ev = liveEvents[ag.evIdx];
                const bool bloomed = ev.germinated();
                const bool extinct = ev.extinct();
                const auto lc = sim::speciesSpec(ev.species).lifeViewColor;
                const unsigned char alpha = isHov ? 255 : (extinct ? 185 : (bloomed ? 230 : 185));
                const Color col{lc.r, lc.g, lc.b, alpha};
                const Color halo{8, 12, 22, isHov ? (unsigned char)235 : (extinct ? (unsigned char)145 : (bloomed ? (unsigned char)185 : (unsigned char)145))};
                const float lineW = isHov ? 3.6f : (bloomed ? 2.2f : 1.8f);
                const float haloW = isHov ? 6.2f : (bloomed ? 4.0f : 3.4f);
                if (extinct) {
                    constexpr int Dots = 22;
                    for (int s = 1; s < Dots; ++s) {
                        const float t = float(s) / float(Dots);
                        const float it = 1.f - t;
                        const Vector2 cur{
                            it * it * ag.start.x + 2.f * it * t * ag.ctrl.x + t * t * ag.end.x,
                            it * it * ag.start.y + 2.f * it * t * ag.ctrl.y + t * t * ag.end.y
                        };
                        DrawCircleV(cur, isHov ? 3.2f : 2.2f, halo);
                        DrawCircleV(cur, isHov ? 2.1f : 1.4f, col);
                    }
                } else {
                    constexpr int Segs = 18;
                    Vector2 prev = ag.start;
                    for (int s = 1; s <= Segs; ++s) {
                        const float t = float(s) / float(Segs);
                        const float it = 1.f - t;
                        const Vector2 cur{
                            it * it * ag.start.x + 2.f * it * t * ag.ctrl.x + t * t * ag.end.x,
                            it * it * ag.start.y + 2.f * it * t * ag.ctrl.y + t * t * ag.end.y
                        };
                        if (bloomed || (s & 1) == 1) {
                            DrawLineEx(prev, cur, haloW, halo);
                            DrawLineEx(prev, cur, lineW, col);
                        }
                        prev = cur;
                    }
                }
                const float headLen = isHov ? 12.f : 9.5f;
                const float headW   = isHov ? 6.8f : 5.2f;
                const Vector2 back{ag.end.x - ag.tipDir.x * headLen, ag.end.y - ag.tipDir.y * headLen};
                const Vector2 wing1{back.x - ag.tipDir.y * headW, back.y + ag.tipDir.x * headW};
                const Vector2 wing2{back.x + ag.tipDir.y * headW, back.y - ag.tipDir.x * headW};
                const Color headCol{lc.r, lc.g, lc.b, alpha};
                DrawTriangle(ag.end, wing2, wing1, headCol);
                DrawTriangle(ag.end, wing1, wing2, headCol);
            };
            for (const auto& ag : geoms) {
                if (int(ag.evIdx) != hoveredEventIdx) drawArrow(ag, false);
            }
            if (hoveredEventIdx >= 0) {
                for (const auto& ag : geoms) {
                    if (int(ag.evIdx) == hoveredEventIdx) { drawArrow(ag, true); break; }
                }
                const auto& ev = liveEvents[hoveredEventIdx];
                const auto lc = sim::speciesSpec(ev.species).lifeViewColor;
                const char* spTitle = ev.extinct()
                    ? TextFormat("%s (extinct)", sim::speciesSpec(ev.species).name)
                    : (ev.germinated()
                        ? sim::speciesSpec(ev.species).name
                        : TextFormat("%s (dormant)", sim::speciesSpec(ev.species).name));
                const auto* gFrom = bodyLookup[ev.fromBody];
                const auto* gTo   = bodyLookup[ev.toBody];
                const std::string routeStr = gFrom->name + " -> " + gTo->name;
                const std::string relStr   = "Released:   t=" + std::to_string(ev.releaseTick);
                const std::string arrStr   = "Arrived:    t=" + std::to_string(ev.arriveTick);
                const std::string germStr  = ev.germinated()
                    ? ("Germinated: t=" + std::to_string(ev.germinateTick))
                    : "Germinated: -- (not bloomed)";
                const std::string deathStr = ev.extinct()
                    ? ("Last death: t=" + std::to_string(ev.lastDeathTick))
                    : "";
                const std::string causeStr = ev.extinct()
                    ? ("Cause:      " + ev.lastDeathCause)
                    : "";
                int cardW = std::max({width(spTitle, 16), width(routeStr.c_str(), 14),
                                      width(relStr.c_str(), 13), width(arrStr.c_str(), 13),
                                      width(germStr.c_str(), 13)}) + 18;
                if (ev.extinct()) {
                    cardW = std::max({cardW, width(deathStr.c_str(), 13) + 18, width(causeStr.c_str(), 13) + 18});
                }
                const int cardH = ev.extinct() ? 118 : 88;
                const int cx = std::clamp(int(mouse.x) + 14, Sidebar + 6, screenWidth - cardW - 8);
                const int cy = std::clamp(int(mouse.y) - cardH - 10, 8, screenHeight - Strip - cardH - 8);
                DrawRectangle(cx, cy, cardW, cardH, Color{10, 16, 30, 240});
                DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, Color{lc.r, lc.g, lc.b, 240});
                label(spTitle, cx + 9, cy + 5, Color{lc.r, lc.g, lc.b, 255}, 16);
                label(routeStr.c_str(), cx + 9, cy + 23, TextMain, 14);
                label(relStr.c_str(), cx + 9, cy + 40, TextMuted, 13);
                label(arrStr.c_str(), cx + 9, cy + 55, TextMuted, 13);
                label(germStr.c_str(), cx + 9, cy + 70, ev.germinated() ? Color{130, 232, 152, 255} : Color{232, 188, 112, 255}, 13);
                if (ev.extinct()) {
                    label(deathStr.c_str(), cx + 9, cy + 85, Color{245, 138, 126, 255}, 13);
                    label(causeStr.c_str(), cx + 9, cy + 100, Color{245, 178, 138, 255}, 13);
                }
            }
            // Draw Mutation, Abiogenesis & Player-Dispensed star icons (tracked relative to local planetoids!)
            const auto& evoEvents = simulation.evolutionEvents();
            int hoveredStarIdx = -1;
            float bestStarDist = 14.f;
            auto starScreenPos = [&](const sim::EvolutionEvent& ev) -> Vector2 {
                float wx = ev.relX, wy = ev.relY;
                if (ev.body != 0) {
                    auto it = bodyLookup.find(ev.body);
                    if (it != bodyLookup.end()) {
                        wx = float(it->second->center.x) + ev.relX;
                        wy = float(it->second->center.y) + ev.relY;
                    }
                }
                return GetWorldToScreen2D({wx, wy}, camera);
            };
            auto drawStarIcon = [&](Vector2 pos, float outerR, Color fillCol, Color rimCol, bool solid) {
                constexpr int Points = 5;
                const float innerR = outerR * 0.44f;
                Vector2 verts[Points * 2];
                for (int k = 0; k < Points * 2; ++k) {
                    const float a = -1.5707963f + float(k) * (3.14159265f / float(Points));
                    const float r = (k & 1) ? innerR : outerR;
                    verts[k] = {pos.x + std::cos(a) * r, pos.y + std::sin(a) * r};
                }
                DrawCircleV(pos, outerR + 1.8f, Color{8, 12, 22, 175});
                if (solid) {
                    for (int k = 0; k < Points * 2; ++k) {
                        const Vector2 v1 = verts[k];
                        const Vector2 v2 = verts[(k + 1) % (Points * 2)];
                        DrawTriangle(pos, v2, v1, fillCol);
                        DrawTriangle(pos, v1, v2, fillCol);
                    }
                }
                for (int k = 0; k < Points * 2; ++k) {
                    DrawLineEx(verts[k], verts[(k + 1) % (Points * 2)], solid ? 1.5f : 1.9f, rimCol);
                }
            };
            if (overWorld) {
                for (std::size_t ei = 0; ei < evoEvents.size(); ++ei) {
                    const Vector2 sp = starScreenPos(evoEvents[ei]);
                    const float d = std::hypot(mouse.x - sp.x, mouse.y - sp.y);
                    if (d < bestStarDist) { bestStarDist = d; hoveredStarIdx = int(ei); }
                }
            }
            for (std::size_t ei = 0; ei < evoEvents.size(); ++ei) {
                const auto& ev = evoEvents[ei];
                const Vector2 sp = starScreenPos(ev);
                const bool isHov = (int(ei) == hoveredStarIdx);
                const auto toC = sim::speciesSpec(ev.toSpecies).lifeViewColor;
                const Color fillCol{toC.r, toC.g, toC.b, isHov ? (unsigned char)255 : (unsigned char)235};
                Color rimCol{245, 245, 255, 255};
                if (ev.kind == sim::EvolutionEventKind::Mutation) {
                    const auto frC = sim::speciesSpec(ev.fromSpecies).lifeViewColor;
                    rimCol = {frC.r, frC.g, frC.b, 255};
                } else if (ev.kind == sim::EvolutionEventKind::Abiogenesis) {
                    rimCol = {120, 248, 255, 255};
                } else if (ev.kind == sim::EvolutionEventKind::Parasite) {
                    rimCol = {252, 112, 168, 255}; // Balloon-pink rim for Plastivore parasite drops!
                } else {
                    rimCol = {255, 226, 118, 255}; // Golden rim for player-dispensed!
                }
                drawStarIcon(sp, isHov ? 10.5f : 7.2f, fillCol, rimCol, ev.germinated());
            }
            if (hoveredStarIdx >= 0) {
                const auto& ev = evoEvents[hoveredStarIdx];
                const auto toC = sim::speciesSpec(ev.toSpecies).lifeViewColor;
                const char* header = (ev.kind == sim::EvolutionEventKind::Mutation)
                    ? TextFormat("MUTATION: %s -> %s", sim::speciesSpec(ev.fromSpecies).name, sim::speciesSpec(ev.toSpecies).name)
                    : (ev.kind == sim::EvolutionEventKind::Abiogenesis)
                    ? TextFormat("ABIOGENESIS: Plastic -> %s", sim::speciesSpec(ev.toSpecies).name)
                    : (ev.kind == sim::EvolutionEventKind::Parasite)
                    ? TextFormat("PARASITE: %s -> %s", sim::speciesSpec(ev.fromSpecies).name, sim::speciesSpec(ev.toSpecies).name)
                    : TextFormat("DISPENSED: %s", sim::speciesSpec(ev.toSpecies).name);
                const std::string bodyStr = (ev.body != 0 && bodyLookup.count(ev.body))
                    ? ("World: " + bodyLookup[ev.body]->name)
                    : "World: Open Space";
                const std::string createdStr = (ev.kind == sim::EvolutionEventKind::PlayerDispensed)
                    ? ("Placed:     t=" + std::to_string(ev.createdTick))
                    : ("Created:    t=" + std::to_string(ev.createdTick));
                const std::string germStr = ev.germinated()
                    ? ("Germinated: t=" + std::to_string(ev.germinateTick))
                    : "Germinated: -- (dormant)";
                const int cardW = std::max({width(header, 15), width(bodyStr.c_str(), 13),
                                            width(createdStr.c_str(), 13), width(germStr.c_str(), 13)}) + 18;
                const int cardH = 74;
                const int cx = std::clamp(int(mouse.x) + 14, Sidebar + 6, screenWidth - cardW - 8);
                const int cy = std::clamp(int(mouse.y) - cardH - 10, 8, screenHeight - Strip - cardH - 8);
                DrawRectangle(cx, cy, cardW, cardH, Color{10, 16, 30, 242});
                DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, Color{toC.r, toC.g, toC.b, 240});
                label(header, cx + 9, cy + 6, Color{toC.r, toC.g, toC.b, 255}, 15);
                label(bodyStr.c_str(), cx + 9, cy + 24, TextMain, 13);
                label(createdStr.c_str(), cx + 9, cy + 39, TextMuted, 13);
                label(germStr.c_str(), cx + 9, cy + 54, ev.germinated() ? Color{130, 232, 152, 255} : Color{232, 188, 112, 255}, 13);
            }
            EndScissorMode();
        }

        // Isotherm contour lines + labels (visible in both Normal and Thermal views when enabled).
        if (showIsotherms) {
            auto isothermBand = [](float t) -> int {
                if (t < -100.f) return int(std::floor((t + 100.f) / 50.f));
                if (t < 100.f)  return int(std::floor((t + 100.f) / 10.f));
                if (t < 1000.f) return 20 + int(std::floor((t - 100.f) / 50.f));
                return 38 + int(std::floor((t - 1000.f) / 250.f));
            };
            auto isothermBoundaryTemp = [](int b) -> int {
                if (b <= 0)  return -100 + b * 50;
                if (b <= 20) return -100 + b * 10;
                if (b <= 38) return 100 + (b - 20) * 50;
                return 1000 + (b - 38) * 250;
            };

            const Vector2 tl = GetScreenToWorld2D({float(Sidebar), 0.f}, camera);
            const Vector2 br = GetScreenToWorld2D({float(screenWidth), float(screenHeight - Strip)}, camera);
            const int stepW = std::clamp(int(std::ceil(5.0f / std::max(0.12f, camera.zoom))), 2, 24);
            const int wx0 = std::max(0, (int(std::floor(tl.x)) / stepW) * stepW);
            const int wy0 = std::max(0, (int(std::floor(tl.y)) / stepW) * stepW);
            const int wx1 = std::min(grid.width() - 1, int(std::ceil(br.x)));
            const int wy1 = std::min(grid.height() - 1, int(std::ceil(br.y)));
            const int gw = std::max(0, (wx1 - wx0) / stepW + 1);
            const int gh = std::max(0, (wy1 - wy0) / stepW + 1);
            if (gw >= 2 && gh >= 2 && gw * gh <= 160000) {
                static std::vector<float> sumT;
                static std::vector<int> cntT;
                static std::vector<float> smoothT;
                static std::vector<int> bandG;
                const std::size_t nCells = static_cast<std::size_t>(gw) * static_cast<std::size_t>(gh);
                sumT.assign(nCells, 0.f);
                cntT.assign(nCells, 0);

                const auto& pool = simulation.particles();
                auto accumLayer = [&](const sim::ChunkGrid& layer, sim::Vec2 disp) {
                    if (!layer.occupiedCount()) return;
                    layer.regions([&](const sim::ChunkGrid::Region& r) {
                        if (!r.count || r.gasCount == r.count) return;
                        const float rx0 = float(r.x + layer.offset.x) + disp.x;
                        const float ry0 = float(r.y + layer.offset.y) + disp.y;
                        if (rx0 + 64.f < float(wx0) || rx0 > float(wx1) ||
                            ry0 + 64.f < float(wy0) || ry0 > float(wy1)) return;
                        for (int row = 0; row < sim::ChunkGrid::ChunkSize; ++row) {
                            const float py = ry0 + float(row);
                            const int gy = int(std::floor((py - float(wy0)) / float(stepW)));
                            if (gy < 0 || gy >= gh) continue;
                            for (auto bits = r.rows[row]; bits; bits &= bits - 1) {
                                const int col = std::countr_zero(bits);
                                const sim::Material m = r.materials[row * sim::ChunkGrid::ChunkSize + col];
                                if (sim::isGas(m)) continue;
                                const float px = rx0 + float(col);
                                const int gx = int(std::floor((px - float(wx0)) / float(stepW)));
                                if (gx < 0 || gx >= gw) continue;
                                if (const auto* p = pool.get(r.cells[row * sim::ChunkGrid::ChunkSize + col])) {
                                    const std::size_t idx = static_cast<std::size_t>(gy) * gw + gx;
                                    sumT[idx] += p->temperature;
                                    ++cntT[idx];
                                }
                            }
                        }
                    });
                };
                accumLayer(grid.free, {});
                for (const auto& g : simulation.field().grids) {
                    accumLayer(*g.local, interpolate ? g.displayOffset() : sim::Vec2{});
                }

                // 1-pass 3x3 smoothing over occupied matter cells for clean contour curves
                smoothT.assign(nCells, 0.f);
                bandG.assign(nCells, std::numeric_limits<int>::min());
                for (int gy = 0; gy < gh; ++gy) {
                    for (int gx = 0; gx < gw; ++gx) {
                        const std::size_t idx = static_cast<std::size_t>(gy) * gw + gx;
                        if (cntT[idx] == 0) continue;
                        float sVal = (sumT[idx] / float(cntT[idx])) * 4.f;
                        float wVal = 4.f;
                        for (int dy = -1; dy <= 1; ++dy) {
                            const int ny = gy + dy;
                            if (ny < 0 || ny >= gh) continue;
                            for (int dx = -1; dx <= 1; ++dx) {
                                if (dx == 0 && dy == 0) continue;
                                const int nx = gx + dx;
                                if (nx < 0 || nx >= gw) continue;
                                const std::size_t nIdx = static_cast<std::size_t>(ny) * gw + nx;
                                if (cntT[nIdx] == 0) continue;
                                const float wt = (dx == 0 || dy == 0) ? 2.f : 1.f;
                                sVal += (sumT[nIdx] / float(cntT[nIdx])) * wt;
                                wVal += wt;
                            }
                        }
                        const float tVal = sVal / wVal;
                        smoothT[idx] = tVal;
                        bandG[idx] = isothermBand(tVal);
                    }
                }

                BeginScissorMode(Sidebar, 0, screenWidth - Sidebar, screenHeight - Strip);
                struct IsoLabel { float sx, sy; int tempC; };
                std::vector<IsoLabel> labels;
                const float thick = std::clamp(camera.zoom * 0.45f, 1.5f, 2.5f);
                auto emitEdge = [&](float wxA, float wyA, float wxB, float wyB, int b1, int b2, int parity) {
                    const Vector2 p1 = GetWorldToScreen2D({wxA, wyA}, camera);
                    const Vector2 p2 = GetWorldToScreen2D({wxB, wyB}, camera);
                    const Color col = (parity & 1) ? Color{255, 255, 255, 235} : Color{12, 16, 26, 235};
                    const Color bg  = (parity & 1) ? Color{12, 16, 26, 150}    : Color{255, 255, 255, 130};
                    DrawLineEx(p1, p2, thick + 1.2f, bg);
                    DrawLineEx(p1, p2, thick, col);
                    if (labels.size() < 26) {
                        const float mx = (p1.x + p2.x) * 0.5f;
                        const float my = (p1.y + p2.y) * 0.5f;
                        bool clear = true;
                        for (const auto& l : labels) {
                            const float dx = mx - l.sx, dy = my - l.sy;
                            if (dx * dx + dy * dy < 68.f * 68.f) { clear = false; break; }
                        }
                        if (clear) {
                            labels.push_back({mx, my, isothermBoundaryTemp(std::max(b1, b2))});
                        }
                    }
                };
                for (int gy = 0; gy < gh; ++gy) {
                    for (int gx = 0; gx < gw; ++gx) {
                        const std::size_t idx = static_cast<std::size_t>(gy) * gw + gx;
                        const int b0 = bandG[idx];
                        if (b0 == std::numeric_limits<int>::min()) continue;
                        const float cxW = float(wx0 + gx * stepW);
                        const float cyW = float(wy0 + gy * stepW);
                        if (gx + 1 < gw) {
                            const int bR = bandG[idx + 1];
                            if (bR != std::numeric_limits<int>::min() && bR != b0) {
                                emitEdge(cxW + float(stepW), cyW, cxW + float(stepW), cyW + float(stepW), b0, bR, gx + gy);
                            }
                        }
                        if (gy + 1 < gh) {
                            const int bD = bandG[idx + gw];
                            if (bD != std::numeric_limits<int>::min() && bD != b0) {
                                emitEdge(cxW, cyW + float(stepW), cxW + float(stepW), cyW + float(stepW), b0, bD, gx + gy + 1);
                            }
                        }
                    }
                }
                for (const auto& l : labels) {
                    const char* txt = TextFormat("%dC", l.tempC);
                    const int tw = width(txt, 13);
                    const int lx = int(l.sx) - tw / 2;
                    const int ly = int(l.sy) - 7;
                    DrawRectangle(lx - 3, ly - 1, tw + 6, 15, Color{10, 14, 24, 210});
                    DrawRectangleLinesEx({float(lx - 3), float(ly - 1), float(tw + 6), 15.f}, 1.f, Color{230, 236, 248, 170});
                    label(txt, lx, ly, Color{250, 252, 255, 255}, 13);
                }
                EndScissorMode();
            }
        }

        // Chronite field circles and multiplier labels in Temperature view.
        if (temperatureView && simulation.hasChronite()) {
            BeginScissorMode(Sidebar, 0, screenWidth - Sidebar, screenHeight - Strip);
            const Color pulse = chronitePulseColor(sparkle);
            struct DrawnChron { int x, y; float scale; };
            std::vector<DrawnChron> drawn;
            for (const auto& f : simulation.chroniteFields()) {
                bool dup = false;
                for (const auto& d : drawn) {
                    const int dx = f.x - d.x, dy = f.y - d.y;
                    if (dx * dx + dy * dy <= 64 && std::abs(f.scale - d.scale) < 0.05f) {
                        dup = true;
                        break;
                    }
                }
                if (dup) continue;
                drawn.push_back({f.x, f.y, f.scale});
                const Vector2 pos = GetWorldToScreen2D({f.x + 0.5f, f.y + 0.5f}, camera);
                const float rPx = float(f.radius) * camera.zoom;
                DrawCircleLinesV(pos, rPx, Fade(pulse, 0.85f));
                if (rPx > 3.f) DrawCircleLinesV(pos, rPx - 1.f, Fade(pulse, 0.35f));
                DrawCircleV(pos, std::max(2.5f, camera.zoom * 0.65f), pulse);
                const float gcmNow = simulation.globalChroniteMultiplier();
                const char* tag = f.useGcm
                    ? TextFormat("%.4gx (GCM=%.2gx)", f.scale, gcmNow)
                    : TextFormat("%.6gx", f.scale);
                const int tw = width(tag, 16);
                const int lx = int(pos.x) + 8, ly = int(pos.y) - 9;
                DrawRectangle(lx - 4, ly - 2, tw + 8, 20, Color{10, 14, 28, 205});
                DrawRectangleLinesEx({float(lx - 4), float(ly - 2), float(tw + 8), 20.f}, 1.f, Fade(pulse, 0.75f));
                label(tag, lx, ly, pulse, 16);
            }
            EndScissorMode();
        }

        // A screen-space glow keeps single-pixel anchors visible when zoomed out.
        if (views.current != View::Gravity && views.current != View::Temperature) {
            for (const auto& g : simulation.field().grids) {
                if (!g.anchor) continue;
                const auto pos = GetWorldToScreen2D({g.origin().x, g.origin().y}, camera);
                DrawCircleGradient(pos, 5 + camera.zoom,
                                   Color{25, 155, 255, 126}, Color{0, 70, 255, 0});
                DrawRectangleV({pos.x - camera.zoom / 2, pos.y - camera.zoom / 2},
                               {camera.zoom, camera.zoom}, grain(sim::Material::Grail, 0, 0));
            }
        }

        // Include the release position, then end the stroke. Leaving the
        // canvas also breaks interpolation so re-entry cannot draw a chord.
        bool stroked = false;
        if (!modal && !draggingCamera && overWorld) {
            const Vector2 world = GetScreenToWorld2D(mouse, camera);
            const int cellX = static_cast<int>(std::floor(world.x));
            const int cellY = static_cast<int>(std::floor(world.y));
            if (cellX >= 0 && cellY >= 0 && cellX < grid.width() && cellY < grid.height()) {
                const Vector2 screen = GetWorldToScreen2D({cellX + 0.5f, cellY + 0.5f}, camera);
                BeginMode2D(camera);
                const int low=-(brushRadius-1)/2, high=brushRadius/2;
                for(int by=low;by<=high;++by) for(int bx=low;bx<=high;++bx) {
                    if(!Brush::contains(bx,by,brushRadius,brush.shape)) continue;
                    const float x=float(cellX+bx), y=float(cellY+by);
                    const Color outline{220,230,245,200};
                    const float thickness=1.f/camera.zoom;
                    if(!Brush::contains(bx-1,by,brushRadius,brush.shape)) DrawLineEx({x,y},{x,y+1},thickness,outline);
                    if(!Brush::contains(bx+1,by,brushRadius,brush.shape)) DrawLineEx({x+1,y},{x+1,y+1},thickness,outline);
                    if(!Brush::contains(bx,by-1,brushRadius,brush.shape)) DrawLineEx({x,y},{x+1,y},thickness,outline);
                    if(!Brush::contains(bx,by+1,brushRadius,brush.shape)) DrawLineEx({x,y+1},{x+1,y+1},thickness,outline);
                }

                EndMode2D();
                if (sign && !erasing) {
                    const Color tint = sign > 0 ? Color{113,255,170,255} : Color{255,129,171,255};
                    DrawLineEx({screen.x-4,screen.y}, {screen.x+4,screen.y}, 2, tint);
                    if (sign > 0) DrawLineEx({screen.x,screen.y-4}, {screen.x,screen.y+4}, 2, tint);
                    if (held && views.current != View::Gravity)
                        DrawCircleLinesV(screen, simulation.field().tool.range() * camera.zoom, Fade(tint, 0.45f));
                }
                if (palette.pressureSign() && !erasing) {
                    const Color tint = palette.pressureSign() > 0 ? Color{255,165,95,255} : Color{110,210,255,255};
                    DrawLineEx({screen.x-4,screen.y}, {screen.x+4,screen.y}, 2, tint);
                    if (palette.pressureSign() > 0) DrawLineEx({screen.x,screen.y-4}, {screen.x,screen.y+4}, 2, tint);
                }
                if (palette.windTool() && !erasing && windSpeed > 0.f) {
                    const Vector2 tip{screen.x + windDir.x * 12.f, screen.y + windDir.y * 12.f};
                    DrawLineEx(screen, tip, 2.f, Color{185,235,255,240});
                }
                const bool allowed=Brush::allowedAtZoom(float(screenWidth-Sidebar),camera.zoom,palette.isToolCategory(),erasing);
                if(!allowed && !palette.isToolCategory()) {
                    const char* hint="ZOOM IN TO PLACE";
                    const int hx=std::clamp(int(mouse.x)+12,Sidebar,screenWidth-width(hint,17)-8);
                    const int hy=std::clamp(int(mouse.y)+12,0,screenHeight-Strip-22);
                    DrawRectangle(hx-4,hy-2,width(hint,17)+8,21,Color{12,17,29,220});
                    label(hint,hx,hy,TextMuted,17);
                }
                if (allowed && (erasing || (!sign && !palette.pushing() && !palette.stopping() && !palette.planetTool() && !palette.meteorTool() && !palette.cometTool() && !palette.boulderTool() && !palette.crystalTool() && !palette.linkTool() && !palette.soapBubbleActive() && !palette.isLifeCategory() && !palette.thermalSign() && !palette.pressureSign() && !palette.windTool() && !shift && painting))) {
                    const bool isLightningBrush = !erasing && !palette.mixing() && !palette.photonTool() &&
                                                  !palette.neutronTool() && !palette.sparkTool() && !palette.setTemperatureTool() &&
                                                  palette.paintMaterial() == sim::Material::Lightning;
                    if (isLightningBrush) {
                        static int lightningHoldCd = 0;
                        if (leftPress || --lightningHoldCd <= 0) {
                            simulation.spawnLightningBolt(cellX, cellY, brushRadius);
                            lightningHoldCd = 7;
                        }
                    } else {
                        brush.stroke(simulation, palette.paintMaterial(), erasing, cellX, cellY, brushRadius, palette.mixing(),palette.paintOrigin(),palette.photonTool(),
                                     palette.setTemperatureTool(),palette.targetTemperature(),palette.photonWeight(),palette.fusedSelected(),palette.photonBeam(),palette.neutronTool(),palette.sparkTool());
                        if (!erasing && !palette.mixing() && !palette.photonTool() && !palette.neutronTool() && !palette.sparkTool() && !palette.setTemperatureTool() &&
                            sim::isSeedMaterial(palette.paintMaterial())) {
                            simulation.recordPlayerDispense(cellX, cellY, palette.paintMaterial());
                        }
                        if(!erasing && paused && palette.setTemperatureTool()) simulation.updatePhases();
                    }
                    stroked = true;
                }
            }
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) painting = false;
        if (!IsMouseButtonDown(MOUSE_BUTTON_RIGHT)) erasing = false;
        if (!stroked || (!painting && !erasing)) brush.reset();

        if(overWorld) {
            const int wx=int(std::floor(cursor.x)),wy=int(std::floor(cursor.y));
            const auto* hovered=simulation.particles().get(grid.at(wx,wy));
            const auto* light=simulation.photonAt(wx,wy);
            const char* name="Empty";
            if(hovered) name=materialName(hovered->material);
            if(hovered && hovered->sparkStrength > 0.0f) {
                name = TextFormat("Spark (%s)", materialName(hovered->material));
            } else if(hovered && hovered->lifeId != 0) {
                const auto sp = sim::speciesSpec(static_cast<sim::SpeciesId>(hovered->lifeSpecies));
                name = TextFormat("%s (%s)", sp.name, materialName(hovered->material));
            } else if(hovered && hovered->material == sim::Material::Chronite) {
                name = TextFormat("CHRONITE (%.6gx)", simulation.chroniteScaleOf(grid.at(wx, wy)));
            } else if(hovered && hovered->material == sim::Material::Strangelet) {
                name = TextFormat("STRANGELET (%.1f/px)", hovered->mass);
            } else if(hovered && hovered->material == sim::Material::BlackHole) {
                name = TextFormat("BLACK HOLE (%.0f)", hovered->mass);
            } else if(hovered && hovered->material == sim::Material::WhiteHole) {
                name = TextFormat("WHITE HOLE (-%.0f)", hovered->mass);
            } else if(hovered && hovered->material == sim::Material::VacuumSeed) {
                const sim::Simulation::VacuumField* vf = nullptr;
                for (const auto& f : simulation.vacuumFields()) {
                    if (f.handle == grid.at(wx, wy)) { vf = &f; break; }
                }
                if (vf) {
                    const auto lawsStr = sim::Simulation::vacuumLawsLabel(vf->laws);
                    name = vf->unlimited
                        ? TextFormat("VACUUM SEED (r=%.0f/INF: %s)", vf->radius, lawsStr.c_str())
                        : TextFormat("VACUUM SEED (r=%.0f/%.0f: %s)", vf->radius, vf->maxRadius, lawsStr.c_str());
                } else {
                    name = "VACUUM SEED";
                }
            } else if(hovered && hovered->material == sim::Material::Emitter) {
                const auto ec = simulation.emitterConfigAt(wx, wy);
                name = ec.trackSolar
                    ? TextFormat("EMITTER (%s, TRACK SOLAR)", ec.neutronMode ? "NEUTRON" : "PHOTON")
                    : TextFormat("EMITTER (%s %.0f deg)", ec.neutronMode ? "NEUTRON" : "PHOTON", ec.angleDeg);
            } else if(hovered && hovered->material == sim::Material::TempSensor) {
                const auto tc = simulation.tempSensorConfigAt(wx, wy);
                name = TextFormat("TEMP SENS (%s %.0f C)", tc.triggerBelow ? "<" : ">", tc.threshold);
            } else if(hovered && hovered->material == sim::Material::Beacon) {
                name = hovered->aux0 ? "BEACON (REPEL)" : "BEACON (ATTRACT)";
            } else if(hovered && hovered->material == sim::Material::Peltier) {
                name = hovered->aux0 ? "PELTIER (COOL)" : "PELTIER (HEAT)";
            } else if(hovered && hovered->material == sim::Material::Thruster) {
                name = hovered->aux0 < 0 ? "THRUSTER (AUTO)" : TextFormat("THRUSTER (%d deg)", hovered->aux0);
            } else if(hovered && hovered->material == sim::Material::Switch) {
                name = hovered->aux0 ? "SWITCH (ON)" : "SWITCH (OFF)";
            } else if(hovered && hovered->material == sim::Material::Sanctuary) {
                const int pwr = hovered->aux1;
                name = pwr <= 0 ? "SANCTUARY (OFF)"
                     : (pwr <= sim::Simulation::SanctuaryFlickerPower ? TextFormat("SANCTUARY (FLICKERING %d%%)", (pwr * 100) / sim::Simulation::SanctuaryMaxPower)
                                                                      : TextFormat("SANCTUARY (ON %d%%)", (pwr * 100) / sim::Simulation::SanctuaryMaxPower));
            } else if(hovered && hovered->compressed && sim::isGasGiantGas(hovered->material)) name=TextFormat("%s (compressed)",name);
            else if(hovered && hovered->solidGroup != 0) name=TextFormat("%s (fused)",name);
            if(hovered && (hovered->material==sim::Material::Lava || hovered->material==sim::Material::GaseousRock) && hovered->phaseOrigin!=sim::Material{}) {
                const char* prefixName = hovered->material==sim::Material::Lava ? "LAVA" : "GASEOUS ROCK";
                for(const auto& e:Elements) if(e.material==hovered->phaseOrigin) { name=TextFormat("%s (%s)",prefixName,e.name); break; }
            }
            std::string prefix, wave, suffix;
            bool wavelengthWarning=false;
            if(light) {
                if(hovered) prefix=TextFormat("%s %.1f C  +  ",name,hovered->temperature);
                const auto count=simulation.photonCountAt(wx,wy);
                if (light->isNeutron) {
                    prefix += TextFormat("NEUTRON (%+d, %u chg)", int(light->neutronDelta), unsigned(light->neutronCharges));
                    if (count > 1) suffix += TextFormat("  (%zu particles)", count);
                    if (!hovered) suffix += TextFormat("  (%d, %d)", wx, wy);
                } else {
                    prefix+=TextFormat("PHOTON x%.0f  ",light->weight);
                    const auto shown=photonWavelengthLabel(light->wavelength);
                    wave=shown.text; wavelengthWarning=shown.warning;
                    // Equivalent temperature rise if this complete photon pixel
                    // is absorbed by one ordinary water pixel; no temperature cap.
                    suffix=TextFormat("  (+%.3g\xc2\xb0" "C)",light->waterTemperatureRise());
                    if(count>1) suffix+=TextFormat("  (%zu packets)",count);
                    if(!hovered) suffix+=TextFormat("  (%d, %d)",wx,wy);
                }
            } else if(hovered) prefix=TextFormat("%s  %.1f C  (%d, %d)",name,hovered->temperature,wx,wy);
            else prefix=TextFormat("%s  (%d, %d)",name,wx,wy);
            if(views.current==View::Pressure) {
                const auto press=simulation.pressure().sample(wx,wy);
                const float speed=std::hypot(press.vx,press.vy);
                suffix+=TextFormat("  |  P %+.2f  |v| %.2f",press.p,speed);
            }
            const int prefixWidth=width(prefix.c_str(),18),waveWidth=width(wave.c_str(),18);
            const int totalWidth=prefixWidth+waveWidth+width(suffix.c_str(),18);
            const int left=screenWidth-totalWidth-18;
            const int top=showTimings ? 526 : 8;
            DrawRectangle(left-6,top,totalWidth+12,24,Color{12,17,29,220});
            label(prefix.c_str(),left,top+3,TextMain,18);
            if(!wave.empty()) label(wave.c_str(),left+prefixWidth,top+3,
                                    wavelengthWarning ? Color{255,65,75,255} : TextMain,18);
            if(!suffix.empty()) label(suffix.c_str(),left+prefixWidth+waveWidth,top+3,TextMain,18);
        }
        if(temperatureView) {
            const int left=Sidebar+14, top=14, barWidth=std::min(350,screenWidth-Sidebar-35);
            DrawRectangle(left-7,top-4,barWidth+14,44,Color{12,17,29,220});
            for(int x=0;x<barWidth;++x) {
                const float t=float(x)/std::max(1,barWidth-1);
                DrawRectangle(left+x,top,1,10,temperatureScale.color(temperatureScale.valueAt(t)));
            }
            for(float temp : {sim::MinTemperature,-100.f,0.f,50.f,100.f,200.f,1000.f,sim::MaxTemperature}) {
                const int x=left+int(temperatureScale.position(temp)*(barWidth-1));
                DrawLine(x,top+10,x,top+14,TextMain);
                const char* caption=TextFormat("%.0f",temp);
                const int labelX=std::clamp(x-width(caption,14)/2,left,left+barWidth-width(caption,14));
                label(caption,labelX,top+15,TextMain,14);
            }
            label("C",left+barWidth-7,top+28,TextMuted,13);
        }
        palette.draw(screenWidth, screenHeight, sparkle);
        sidebar(simulation, brushRadius, screenHeight, paused || editing, brush.shape, currentTps);
        // Global Chronite Multiplier (GCM) readout above sidebar checkboxes when Chronite exists in the world
        if (simulation.hasChronite()) {
            const float gcmNow = simulation.globalChroniteMultiplier();
            const float gcmY = (views.current == View::Life) ? float(screenHeight - 252) : float(screenHeight - 224);
            const Rectangle gcmRect{14.f, gcmY, float(Sidebar - 28), 32.f};
            DrawRectangleRec(gcmRect, Color{16, 22, 38, 240});
            DrawRectangleLinesEx(gcmRect, 1.f, Color{96, 86, 168, 200});
            label(TextFormat("GCM: %.2fx", gcmNow), int(gcmRect.x) + 8, int(gcmRect.y) + 4, Color{168, 154, 255, 255}, 15);
            // Log-scale indicator bar from 0.2x (left) -> 1.0x (center) -> 5.0x (right)
            const float barX = gcmRect.x + 8.f, barY = gcmRect.y + 22.f, barW = gcmRect.width - 16.f;
            DrawRectangle(int(barX), int(barY), int(barW), 4, PanelEdge);
            const float midX = barX + barW * 0.5f;
            DrawRectangle(int(midX), int(barY) - 1, 1, 6, TextMuted);
            const float norm = std::clamp(float(std::log(gcmNow) / std::log(5.0)), -1.f, 1.f);
            const float dotX = barX + barW * (0.5f + 0.5f * norm);
            DrawCircle(int(dotX), int(barY) + 2, 3.5f, Color{182, 166, 255, 255});
        }
        // Show Migrations checkbox (visible in Life View) right above Show Isotherms
        if (views.current == View::Search) searchFilter.drawBar(screenWidth);
        if (chronicle.open) chronicle.draw(simulation, screenWidth, screenHeight);
        {
            const Rectangle chronRect{14.f, float(screenHeight - (views.current == View::Life ? 214 : 186)), float(Sidebar - 28), 24.f};
            const bool chHover = pointInRect(mouse, chronRect);
            DrawRectangleRec(chronRect, (chronicle.open || chHover) ? Color{32, 54, 78, 255} : PanelEdge);
            label(TextFormat("H   CHRONICLE (%d)", int(simulation.history().size())),
                  int(chronRect.x) + 8, int(chronRect.y) + 4, (chronicle.open || chHover) ? Accent : TextMuted, 14);
        }
        if (views.current == View::Life) {
            const Rectangle migRect{14.f, float(screenHeight - 186), float(Sidebar - 28), 24.f};
            const bool migHover = pointInRect(mouse, migRect);
            DrawRectangleRec(migRect, (showMigrations || migHover) ? Color{32, 54, 78, 255} : PanelEdge);
            const Rectangle box{migRect.x + 6.f, migRect.y + 5.f, 14.f, 14.f};
            DrawRectangleLinesEx(box, 1.5f, showMigrations ? Accent : TextMuted);
            if (showMigrations) DrawRectangleRec({box.x + 3.f, box.y + 3.f, 8.f, 8.f}, Accent);
            label("SHOW MIGRATIONS", int(migRect.x) + 26, int(migRect.y) + 4, (showMigrations || migHover) ? Accent : TextMuted, 15);
        }
        // Show Isotherms checkbox above Scenarios on the left sidebar
        {
            const Rectangle isoRect{14.f, float(screenHeight - 158), float(Sidebar - 28), 24.f};
            const bool isoHover = pointInRect(mouse, isoRect);
            DrawRectangleRec(isoRect, (showIsotherms || isoHover) ? Color{32, 54, 78, 255} : PanelEdge);
            const Rectangle box{isoRect.x + 6.f, isoRect.y + 5.f, 14.f, 14.f};
            DrawRectangleLinesEx(box, 1.5f, showIsotherms ? Accent : TextMuted);
            if (showIsotherms) DrawRectangleRec({box.x + 3.f, box.y + 3.f, 8.f, 8.f}, Accent);
            label("SHOW ISOTHERMS", int(isoRect.x) + 26, int(isoRect.y) + 4, (showIsotherms || isoHover) ? Accent : TextMuted, 15);
        }
        scenarios.draw(screenWidth,screenHeight);
        views.draw(screenHeight);
        if (showTimings) timings.display(screenWidth - 266);
        if (toolEditor.kind) toolEditor.draw();
        if (bodyEditor.target) bodyEditor.draw();
        if (editor.target) editor.draw();
        // Organism inspector overlay: shown on Shift-click in any view, OR on hover in Life view (9).
        {
            std::uint32_t showOrgId = pinnedOrganismId;
            std::uint32_t showAnimalId = 0;
            Vector2 cardAnchor = pinnedOrganismPos;
            bool isHoverCard = false;
            if (views.current == View::Life && overWorld) {
                if (const std::uint32_t aid = simulation.animalAt(cursor.x, cursor.y)) {
                    showAnimalId = aid;
                    showOrgId = 0;
                    cardAnchor = {mouse.x + 14.f, mouse.y + 14.f};
                    isHoverCard = true;
                } else {
                    const int wx = int(std::floor(cursor.x)), wy = int(std::floor(cursor.y));
                    if (const auto* hp = simulation.particles().get(grid.at(wx, wy)); hp && hp->lifeId != 0) {
                        showOrgId = hp->lifeId;
                        cardAnchor = {mouse.x + 14.f, mouse.y + 14.f};
                        isHoverCard = true;
                    }
                }
            }
            if (showAnimalId != 0) {
                if (const auto ainfo = simulation.inspectAnimal(showAnimalId)) {
                    const auto spec = sim::speciesSpec(ainfo->species);
                    const int cardW = 316;
                    const int cardH = 148 + int(spec.requirementCount) * 26;
                    const int cx = std::clamp(int(cardAnchor.x), Sidebar + 8, screenWidth - cardW - 8);
                    const int cy = std::clamp(int(cardAnchor.y), 8, screenHeight - Strip - cardH - 8);
                    DrawRectangle(cx, cy, cardW, cardH, Color{14, 19, 31, 242});
                    const Color spCol{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                    DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, spCol);
                    const char* stStr = ainfo->state == sim::AnimalState::Grazing ? "Grazing"
                                      : ainfo->state == sim::AnimalState::SeekingFood ? "Seeking food"
                                      : ainfo->state == sim::AnimalState::Swimming ? "Swimming"
                                      : ainfo->state == sim::AnimalState::Hunting ? "Hunting"
                                      : ainfo->state == sim::AnimalState::Fleeing ? "Fleeing!"
                                      : ainfo->state == sim::AnimalState::Fighting ? "Fighting!"
                                      : ainfo->state == sim::AnimalState::Pollinating ? "Pollinating"
                                      : ainfo->state == sim::AnimalState::Roosting ? "Roosting"
                                      : ainfo->state == sim::AnimalState::Flying ? "Flying"
                                      : ainfo->state == sim::AnimalState::Frozen ? "Frozen (Space)"
                                      : ainfo->state == sim::AnimalState::Tangled ? "Tangled (Balloon)"
                                      : ainfo->state == sim::AnimalState::Airborne ? "Jumping/Air" : "Roaming";
                    label(TextFormat("%s #%u (%s)", spec.name, ainfo->id, ainfo->adult ? "Adult" : "Baby"), cx + 10, cy + 7, spCol, 19);
                    label(TextFormat("State: %s   %.1f C   Age %d/%dt", stStr, ainfo->temperature, ainfo->age, ainfo->maxAge), cx + 10, cy + 29, TextMuted, 13);
                    int ry = cy + 49;
                    for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                        const auto& req = spec.requirements[ri];
                        const bool met = ainfo->reqMet[ri];
                        const float frac = req.maxTicks > 0 ? std::clamp(float(ainfo->reqTimers[ri]) / float(req.maxTicks), 0.f, 1.f) : 1.f;
                        label(req.label, cx + 10, ry, TextMain, 14);
                        const char* reqTxt = met ? TextFormat("OK (%d/%d)", ainfo->reqTimers[ri], req.maxTicks)
                                                 : TextFormat("LOW (%d/%d)", ainfo->reqTimers[ri], req.maxTicks);
                        label(reqTxt, cx + cardW - width(reqTxt, 13) - 10, ry, met ? Color{115, 235, 135, 255} : Color{255, 130, 110, 255}, 13);
                        DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                        DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * frac), 5, met ? spCol : Color{255, 120, 95, 255});
                        ry += 26;
                    }
                    // Metabolism section with visual Hunger bar
                    DrawRectangle(cx + 10, ry + 2, cardW - 20, 1, PanelEdge);
                    ry += 8;
                    label(TextFormat("Diet: %s (+%dt)", spec.metabolism.dietLabel, spec.metabolism.feedBonusTicks),
                          cx + 10, ry, TextMuted, 13);
                    ry += 18;
                    const float hFrac = ainfo->maxHungerTicks > 0
                        ? std::clamp(float(ainfo->hungerTimer) / float(ainfo->maxHungerTicks), 0.f, 1.f) : 1.f;
                    const Color hCol = (hFrac > 0.35f) ? Color{115, 235, 135, 255}
                                     : (hFrac > 0.15f) ? Color{250, 200, 90, 255}
                                                       : Color{255, 110, 95, 255};
                    label("Hunger", cx + 10, ry, TextMain, 14);
                    const char* hTxt = TextFormat("%d/%dt", ainfo->hungerTimer, ainfo->maxHungerTicks);
                    label(hTxt, cx + cardW - width(hTxt, 13) - 10, ry, hCol, 13);
                    DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                    DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * hFrac), 5, hCol);
                    ry += 26;
                    label(ainfo->adult ? TextFormat("Next birth: %dt", ainfo->reproTimer)
                                       : TextFormat("Adulthood in: %dt", ainfo->growTimer),
                          cx + 10, ry + 2, TextMuted, 13);
                }
            } else if (showOrgId != 0) {
                if (const auto info = simulation.inspectOrganism(showOrgId)) {
                    const auto spec = sim::speciesSpec(info->species);
                    const bool hasMetabBar = (info->photosynth || spec.metabolism.enabled) && info->maxHungerTicks > 0;
                    const bool hasLightBar = info->usesLight;
                    const int metabRowsH = 8 + (hasMetabBar ? 44 : 18) + (hasLightBar ? 26 : 0);
                    const int cardW = 316;
                    const int cardH = 82 + int(spec.requirementCount) * 26 + metabRowsH;
                    const int cx = std::clamp(int(cardAnchor.x), Sidebar + 8, screenWidth - cardW - 8);
                    const int cy = std::clamp(int(cardAnchor.y), 8, screenHeight - Strip - cardH - 8);
                    DrawRectangle(cx, cy, cardW, cardH, Color{14, 19, 31, 242});
                    const Color spCol{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                    DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, spCol);
                    label(TextFormat("%s #%u", spec.name, info->id), cx + 10, cy + 7, spCol, 19);
                    if (!isHoverCard) {
                        const Rectangle closeBtn{float(cx + cardW - 24), float(cy + 6), 18, 18};
                        DrawRectangleRec(closeBtn, PanelEdge);
                        label("x", int(closeBtn.x) + 5, int(closeBtn.y), TextMuted, 16);
                        if (leftPress && pointInRect(mouse, closeBtn)) pinnedOrganismId = 0;
                    }
                    label(info->mutationChance > 0
                              ? (info->maxAge > 0
                                  ? TextFormat("Size %d px  Age %d/%dt  Mut %u%%", info->bodyCount, info->age, info->maxAge, unsigned(info->mutationChance))
                                  : TextFormat("Size %d px  Age %dt  Mut %u%%", info->bodyCount, info->age, unsigned(info->mutationChance)))
                              : (info->maxAge > 0
                                  ? TextFormat("Size %d px   Age %d/%dt", info->bodyCount, info->age, info->maxAge)
                                  : TextFormat("Size %d px   Age %dt", info->bodyCount, info->age)),
                          cx + 10, cy + 29, info->mutationChance > 0 ? Color{242, 178, 255, 255} : TextMuted, 14);
                    int ry = cy + 49;
                    for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                        const auto& req = spec.requirements[ri];
                        const bool met = info->reqMet[ri];
                        const float frac = req.maxTicks > 0 ? std::clamp(float(info->reqTimers[ri]) / float(req.maxTicks), 0.f, 1.f) : 1.f;
                        label(req.label, cx + 10, ry, TextMain, 14);
                        const char* stText = met ? TextFormat("OK (%d/%d)", info->reqTimers[ri], req.maxTicks)
                                                 : TextFormat("LOW (%d/%d)", info->reqTimers[ri], req.maxTicks);
                        label(stText, cx + cardW - width(stText, 13) - 10, ry, met ? Color{115, 235, 135, 255} : Color{255, 130, 110, 255}, 13);
                        DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                        DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * frac), 5, met ? spCol : Color{255, 120, 95, 255});
                        ry += 26;
                    }
                    // 0.37.3 Dedicated Metabolism section (Diet + Hunger bar + Light/IR bar)
                    DrawRectangle(cx + 10, ry + 2, cardW - 20, 1, PanelEdge);
                    ry += 8;
                    const char* dietTxt = info->photosynth
                        ? TextFormat("Diet: CO2 (+IR) -> O2 (+%dt / +480t dark)", info->feedBonusTicks)
                        : (spec.metabolism.enabled && info->feedBonusTicks > 0)
                        ? TextFormat("Diet: %s (+%dt)", spec.metabolism.dietLabel, info->feedBonusTicks)
                        : TextFormat("Metab: %s", spec.metabolism.dietLabel);
                    label(dietTxt, cx + 10, ry, TextMuted, 13);
                    ry += 18;
                    if (hasMetabBar) {
                        const float hFrac = std::clamp(float(info->hungerTimer) / float(info->maxHungerTicks), 0.f, 1.f);
                        const Color hCol = (hFrac > 0.35f) ? Color{115, 235, 135, 255}
                                         : (hFrac > 0.15f) ? Color{250, 200, 90, 255}
                                                           : Color{255, 110, 95, 255};
                        label("Hunger", cx + 10, ry, TextMain, 14);
                        const char* hTxt = TextFormat("%d/%dt", info->hungerTimer, info->maxHungerTicks);
                        label(hTxt, cx + cardW - width(hTxt, 13) - 10, ry, hCol, 13);
                        DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                        DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * hFrac), 5, hCol);
                        ry += 26;
                    }
                    if (hasLightBar) {
                        const float lFrac = std::clamp(info->photonEnergyBank / 0.50f, 0.f, 1.f);
                        const bool lit = info->photonEnergyBank >= 0.02f;
                        const Color lCol = lit ? Color{252, 224, 96, 255} : Color{130, 145, 175, 255};
                        label("Light / IR bank", cx + 10, ry, TextMain, 14);
                        const char* lTxt = lit ? TextFormat("LIT (%.2f)", info->photonEnergyBank)
                                               : TextFormat("DARK (%.2f)", info->photonEnergyBank);
                        label(lTxt, cx + cardW - width(lTxt, 13) - 10, ry, lCol, 13);
                        DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                        DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * lFrac), 5, lCol);
                        ry += 26;
                    }
                    const char* statusLine = !info->mature
                        ? TextFormat("Growing: next px in %dt", info->growTimer)
                        : spec.reproduces
                        ? TextFormat("Mature | Next seed in %dt", info->reproTimer)
                        : "Mature";
                    label(statusLine, cx + 10, ry + 2, TextMuted, 13);
                }
            } else if (lifeView && overWorld && !debugMenuOpen && !wasEditing) {
                // In Life View, hovering over a seed/spore shows its live germination criteria!
                const Vector2 cursor = GetScreenToWorld2D(mouse, camera);
                const int wx = int(std::floor(cursor.x)), wy = int(std::floor(cursor.y));
                if (const auto sinfo = simulation.inspectSeed(wx, wy)) {
                    const auto spec = sim::speciesSpec(sinfo->targetSpecies);
                    const int cardW = 296;
                    const int cardH = 82 + int(sinfo->criterionCount) * 20;
                    const int cx = std::clamp(int(mouse.x + 14.f), Sidebar + 8, screenWidth - cardW - 8);
                    const int cy = std::clamp(int(mouse.y + 14.f), 8, screenHeight - Strip - cardH - 8);
                    DrawRectangle(cx, cy, cardW, cardH, Color{14, 19, 31, 242});
                    const Color spCol{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                    DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, spCol);
                    label(TextFormat("%s -> %s", materialName(sinfo->seedMaterial), spec.name), cx + 10, cy + 7, spCol, 17);
                    label(TextFormat("Germination criteria   (%.1f C)", sinfo->temperature), cx + 10, cy + 28, TextMuted, 13);
                    int ry = cy + 47;
                    for (std::uint8_t ci = 0; ci < sinfo->criterionCount; ++ci) {
                        const auto& cr = sinfo->criteria[ci];
                        label(cr.label, cx + 10, ry, TextMain, 14);
                        const char* st = cr.met ? "OK" : "NO";
                        label(st, cx + cardW - width(st, 14) - 10, ry,
                              cr.met ? Color{115, 235, 135, 255} : Color{255, 130, 110, 255}, 14);
                        ry += 20;
                    }
                    label(sinfo->allMet ? "Status: Germinating..." : "Status: Dormant (waiting for criteria)",
                          cx + 10, ry + 4, sinfo->allMet ? Color{115, 235, 135, 255} : TextMuted, 13);
                }
            }
        }
        if (debugMenuOpen) debugPanel.draw(simulation, blobs);

        const double drawn = GetTime();
        EndDrawing();
        timings.add(start, stepped, prepared, uploaded, drawn, GetTime(),steps,frameCategories,frameTickTotal);
        previousMouse = mouse;
    }

    animalSprites.unload();
    UnloadTexture(blackbodyAura);
    UnloadTexture(clouds);
    palette.unload();
    UnloadFont(font);
    renderer.clear();
    if (worldTexture.id) UnloadTexture(worldTexture);
    CloseWindow();
    return 0;
}
