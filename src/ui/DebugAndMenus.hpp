#pragma once

#include "Palette.hpp"
#include "Simulation.hpp"

#include <raylib.h>

#include <algorithm>
#include <cmath>
#include <string>
#include <vector>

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
    int scroll = 0;
    static constexpr const char* names[] = {
        "ECOSYSTEMS", "EDEN", "PLANETOIDS",
        "VOLCANIC WORLD", "DAISYWORLD", "SUN + CHRONITE",
        "MECHANISMS"
    };
    static constexpr int Rows = 3;
    static constexpr int BtnW = 158;
    static constexpr int BtnH = 26;
    static constexpr int RowGap = 6;
    static constexpr int ColGap = 10;
    Rectangle button(int h) const { return {14, float(h - 128), Sidebar - 28, 30}; }
    Rectangle tile(int i, int h) const {
        const int col = i / Rows;
        const int row = i % Rows;
        constexpr int pad = (Strip - Rows * BtnH - (Rows - 1) * RowGap) / 2;
        return {float(Sidebar + 16 + col * (BtnW + ColGap) - scroll),
                float(h - Strip + pad + row * (BtnH + RowGap)),
                float(BtnW), float(BtnH)};
    }
    void load(int index, sim::Simulation& world, Camera2D& camera, int w, int h) {
        auto makeSeed = []() {
            std::random_device rd;
            return (std::uint32_t(rd()) << 16U) ^ std::uint32_t(rd()) ^ std::uint32_t(GetTime() * 1000000);
        };
        switch (index) {
            case 0: world.seedEcosystems(makeSeed()); break;
            case 1: world.seedEden(makeSeed()); break;
            case 2: world.seedPlanetoids(makeSeed()); break;
            case 3: world.seedVolcanicWorld(makeSeed()); break;
            case 4: world.seedDaisyworld(makeSeed()); break;
            case 5: world.seedSunChronite(makeSeed()); break;
            case 6: world.seedMechanisms(makeSeed()); break;
            default: world.seedEcosystems(makeSeed()); break;
        }
        world.resetTickCount();
        camera.target = {world.planetoid().grid.width() * .5f, world.planetoid().grid.height() * .5f};
        const float vw = float(w - Sidebar), vh = float(h - Strip);
        const bool isWideSystem = (index == 0 || index == 1 || index == 2);
        float fitW = isWideSystem ? 5960.f : index == 3 ? 960.f : index == 4 ? 3300.f : index == 5 ? 920.f : 900.f;
        float fitH = isWideSystem ? 3820.f : index == 3 ? 720.f : index == 4 ? 760.f : index == 5 ? 1200.f : 720.f;
        if (isWideSystem || index == 5) {
            for (const auto& g : world.field().grids) {
                fitW = std::max(fitW, 2 * (std::abs(g.center.x - camera.target.x) + 240));
                fitH = std::max(fitH, 2 * (std::abs(g.center.y - camera.target.y) + 240));
            }
        }
        camera.zoom = std::min(vw / fitW, vh / fitH);
        open = false;
    }
    bool input(Vector2 mouse, bool click, sim::Simulation& world, Camera2D& camera, int w, int h) {
        if (IsKeyPressed(KEY_ESCAPE)) { open = false; return false; }
        if (click && CheckCollisionPointRec(mouse, button(h))) { open = !open; return false; }
        if (open && click && Palette::categoryHit(mouse)) { open = false; return false; }
        if (!open || mouse.y < h - Strip || mouse.x < Sidebar) return false;
        const int cols = (int(std::size(names)) + Rows - 1) / Rows;
        const auto wheel = GetMouseWheelMoveV();
        scroll = std::clamp(scroll - int((wheel.x + wheel.y) * 52), 0, std::max(0, Sidebar + 32 + cols * (BtnW + ColGap) - w));
        if (!click) return false;
        for (int i = 0; i < int(std::size(names)); ++i) {
            if (CheckCollisionPointRec(mouse, tile(i, h))) { load(i, world, camera, w, h); return true; }
        }
        return false;
    }
    void draw(int w, int h) const {
        auto b = button(h); const bool hover = CheckCollisionPointRec(GetMousePosition(), b);
        DrawRectangleRec(b, open || hover ? Color{37, 67, 94, 255} : PanelEdge);
        label("SCENARIOS", 24, h - 123, open || hover ? Accent : TextMuted, 18);
        if (!open) return;
        DrawRectangle(Sidebar, h - Strip, w - Sidebar, Strip, Panel);
        BeginScissorMode(Sidebar, h - Strip, w - Sidebar, Strip);
        for (int i = 0; i < int(std::size(names)); ++i) {
            const Rectangle r = tile(i, h);
            const bool hot = CheckCollisionPointRec(GetMousePosition(), r);
            DrawRectangleRec(r, hot ? Color{37, 67, 94, 255} : PanelEdge);
            label(names[i], int(r.x) + 8, int(r.y) + 4, hot ? Accent : TextMain, 17);
        }
        EndScissorMode();
    }
};

std::uint32_t hash32(std::uint32_t x) {
    x^=x>>16;x*=0x7feb352dU;x^=x>>15;x*=0x846ca68bU;x^=x>>16;return x;
}
