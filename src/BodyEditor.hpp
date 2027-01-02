#pragma once
#include "Palette.hpp"
#include <map>

namespace ui {
// The modal pauses simulation and blocks world edits while these references live.
struct BodyEditor {
    sim::GravityGrid* target = nullptr;
    std::vector<sim::GravityGrid*> primaries;
    std::vector<std::pair<double,const char*>> composition;
    size_t primary = 0;
    Vector2 origin{};
    std::string draft;
    bool naming = false;
    int drag = -1;
    bool unavailable = false;
    bool historyOpen = false;
    int historyScroll = 0;
    bool lifeChartOpen = false;
    std::vector<sim::BodyLifeSample> lifeSamples;
    std::vector<sim::SpeciesId> activeSpecies;
    std::uint32_t hiddenSpeciesMask = 0;
    float chartStart = 0.0f;
    float chartEnd = 1.0f;
    bool chartPanning = false;
    float chartPanAnchorX = 0.0f;
    float chartPanOrigStart = 0.0f;
    float chartPanOrigEnd = 1.0f;

    Rectangle rect(float x,float y,float w,float h=26) const {
        return {origin.x+x,origin.y+y,w,h};
    }
    void open(sim::Simulation& world,sim::GravityGrid& body,Vector2 mouse) {
        *this = {};
        target = &body;
        origin = {std::clamp(mouse.x+12,Sidebar+8.f,GetScreenWidth()-408.f),
                  std::clamp(mouse.y+8,8.f,GetScreenHeight()-Strip-438.f)};
        std::map<sim::Material,double> masses;
        for (auto h : world.particles().activeHandles()) {
            const auto* p = world.particles().get(h);
            if (p && p->body==body.body)
                masses[p->material] += world.particleMass(h);
        }
        for(const auto& [material,mass] : masses)
            if(mass>0) composition.emplace_back(mass,materialName(material));
        std::stable_sort(composition.begin(),composition.end(),[](auto a,auto b){return a.first>b.first;});
        for (auto& g : world.planetoid().field.grids) {
            if (g.mass()<=body.mass()) continue;
            const auto p=body.position(), q=g.position();
            const float d=std::hypot(p.x-q.x,p.y-q.y);
            if (d>=g.inner() && d<g.outer()) primaries.push_back(&g);
        }
        if (const auto* hist = world.bodyLifeHistory(body.body)) {
            lifeSamples = *hist;
            std::array<bool, static_cast<std::size_t>(sim::SpeciesId::Count)> seen{};
            for (const auto& s : lifeSamples) {
                for (std::size_t sp = 1; sp < s.counts.size(); ++sp) {
                    if (s.counts[sp] > 0) seen[sp] = true;
                }
            }
            for (std::size_t sp = 1; sp < seen.size(); ++sp) {
                if (seen[sp]) activeSpecies.push_back(static_cast<sim::SpeciesId>(sp));
            }
        }
    }
    void input(sim::Simulation& world,Vector2 mouse,bool click,std::uint64_t& lockedBodyId) {
        auto hit=[&](Rectangle r){return click && CheckCollisionPointRec(mouse,r);};
        if (IsKeyPressed(KEY_ESCAPE) || hit(rect(360,10,28))) {
            target=nullptr;
            return;
        }
        if (hit(rect(276,10,78,26))) {
            if (lockedBodyId == target->body) {
                lockedBodyId = 0;
            } else {
                lockedBodyId = target->body;
                target = nullptr; // close modal so user immediately follows the body live
            }
            return;
        }
        if(hit(rect(222,103,78,23))) { lifeChartOpen=!lifeChartOpen; if(lifeChartOpen) historyOpen=false; chartPanning=false; }
        if(hit(rect(306,103,78,23))) { historyOpen=!historyOpen; if(historyOpen) lifeChartOpen=false; }
        if(historyOpen) {
            historyScroll=std::clamp(historyScroll-int(GetMouseWheelMove()),0,std::max(0,int(target->kills.size())-5));
            return;
        }
        if(lifeChartOpen) {
            const Rectangle plot = rect(40, 158, 340, 154);
            if (hit(rect(326, 134, 54, 19))) { chartStart = 0.0f; chartEnd = 1.0f; hiddenSpeciesMask = 0; }
            // Mouse wheel zoom centered on cursor X
            const float wheel = GetMouseWheelMove();
            if (wheel != 0.0f && CheckCollisionPointRec(mouse, plot) && lifeSamples.size() >= 2) {
                const float frac = std::clamp((mouse.x - plot.x) / std::max(1.f, plot.width), 0.f, 1.f);
                const float focusT = chartStart + (chartEnd - chartStart) * frac;
                const float span = chartEnd - chartStart;
                const float factor = (wheel > 0.f) ? 0.78f : 1.28f;
                const float minSpan = std::min(1.0f, 3.0f / float(lifeSamples.size()));
                const float newSpan = std::clamp(span * factor, minSpan, 1.0f);
                chartStart = std::clamp(focusT - newSpan * frac, 0.0f, 1.0f - newSpan);
                chartEnd = chartStart + newSpan;
            }
            // Left-drag horizontal pan inside plot
            if (click && CheckCollisionPointRec(mouse, plot)) {
                chartPanning = true;
                chartPanAnchorX = mouse.x;
                chartPanOrigStart = chartStart;
                chartPanOrigEnd = chartEnd;
            }
            if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) chartPanning = false;
            if (chartPanning && lifeSamples.size() >= 2) {
                const float span = chartPanOrigEnd - chartPanOrigStart;
                const float deltaFrac = ((mouse.x - chartPanAnchorX) / std::max(1.f, plot.width)) * span;
                chartStart = std::clamp(chartPanOrigStart - deltaFrac, 0.0f, 1.0f - span);
                chartEnd = chartStart + span;
            }
            // Clickable legend pills (up to 12 shown in 3 columns x 4 rows) to toggle species visibility
            for (std::size_t i = 0; i < activeSpecies.size() && i < 12; ++i) {
                const int col = int(i % 3);
                const int row = int(i / 3);
                const Rectangle pill = rect(16.f + col * 124.f, 336.f + row * 19.f, 120.f, 16.f);
                if (hit(pill)) {
                    hiddenSpeciesMask ^= (1U << static_cast<unsigned>(activeSpecies[i]));
                }
            }
            return;
        }
        if (naming) {
            for (int c=GetCharPressed();c;c=GetCharPressed())
                if (c>=32 && c<127 && width((draft+char(c)).c_str(),20)<244) draft+=char(c);
            if (!draft.empty() && (IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)))
                draft.pop_back();
            if (click || IsKeyPressed(KEY_ENTER)) {
                if (draft!=target->name && draft.find_first_not_of(' ')!=std::string::npos) {
                    target->name=draft;
                    target->renamed=true;
                }
                naming=false;
            }
        }
        if (hit(rect(14,10,256))) {
            draft=target->name;
            naming=true;
        }
        for (int i=0;i<12;++i)
            if (hit(rect(16+i*31,47,27,18))) target->hue=i*30;
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) drag=-1;
        for (int i=0;i<2;++i) {
            if (hit(rect(16,266+i*48,368))) drag=i;
            if (drag!=i) continue;
            float v=std::clamp((mouse.x-origin.x-200)/184,-1.f,1.f);
            if (std::abs(v)<.01f) v=0;
            (i ? target->impulse.y : target->impulse.x)=v;
            unavailable=false;
        }
        if (hit(rect(16,356,368)) && primaries.size()>1) {
            primary=(primary+1)%primaries.size();
            unavailable=false;
        }
        if (hit(rect(16,390,260)) && !primaries.empty())
            unavailable=!world.orbit(*target,*primaries[primary]);
        if (hit(rect(286,390,98))) target->stop();
    }
    void draw(std::uint64_t lockedBodyId = 0) const {
        const auto tint=ColorFromHSV(target->hue,.64f,1);
        DrawRectangleRec(rect(0,0,400,430),Panel);
        DrawRectangleLinesEx(rect(0,0,400,430),1,tint);
        auto text=[&](const char* s,int x,int y,Color c=TextMain,int size=17) {
            label(s,int(origin.x)+x,int(origin.y)+y,c,size);
        };
        DrawRectangleRec(rect(14,10,256),PanelEdge);
        text(naming ? (draft+"_").c_str() : target->name.c_str(),19,12,tint,20);
        const bool isLocked = (lockedBodyId != 0 && lockedBodyId == target->body);
        DrawRectangleRec(rect(276,10,78,26), isLocked ? Color{37,67,94,255} : PanelEdge);
        if (isLocked) DrawRectangleLinesEx(rect(276,10,78,26), 1.f, Accent);
        text(isLocked ? "LOCKED" : "FOLLOW", isLocked ? 284 : 283, 14, isLocked ? Accent : tint, 15);
        text("X",369,13);
        for (int i=0;i<12;++i) DrawRectangleRec(rect(16+i*31,47,27,18),ColorFromHSV(i*30,.64f,1));
        text(TextFormat("Mass %.1f    Inner %.1f    Outer %.1f",target->mass(),target->inner(),target->outer()),16,76);
        text("Top contributors",16,103,TextMuted);
        DrawRectangleRec(rect(222,103,78,23), lifeChartOpen ? Color{37,67,94,255} : PanelEdge);
        text("LIFE",243,106, lifeChartOpen ? Accent : tint);
        DrawRectangleRec(rect(306,103,78,23), historyOpen ? Color{37,67,94,255} : PanelEdge);
        text("KILLS",315,106, historyOpen ? Accent : tint);
        if(lifeChartOpen) {
            DrawRectangleRec(rect(8,130,384,286),Panel);
            text("SPECIES HISTORY",16,136,tint,16);
            DrawRectangleRec(rect(326,134,54,19),PanelEdge);
            text("RESET",333,137,TextMuted,13);
            const Rectangle plot = rect(40, 158, 340, 154);
            DrawRectangleRec(plot, Color{10, 14, 24, 255});
            DrawRectangleLinesEx(plot, 1.f, PanelEdge);
            if (lifeSamples.size() < 2 || activeSpecies.empty()) {
                text(lifeSamples.empty() ? "No life recorded on this body yet" : "Collecting samples (every 120t)...",
                     52, 224, TextMuted, 15);
                return;
            }
            const std::size_t n = lifeSamples.size();
            const std::size_t i0 = std::min<std::size_t>(n - 2, static_cast<std::size_t>(std::floor(chartStart * float(n - 1))));
            const std::size_t i1 = std::max<std::size_t>(i0 + 1, std::min<std::size_t>(n - 1, static_cast<std::size_t>(std::ceil(chartEnd * float(n - 1)))));
            int maxY = 1;
            for (std::size_t i = i0; i <= i1; ++i) {
                for (sim::SpeciesId sp : activeSpecies) {
                    if (hiddenSpeciesMask & (1U << static_cast<unsigned>(sp))) continue;
                    maxY = std::max(maxY, int(lifeSamples[i].counts[static_cast<std::size_t>(sp)]));
                }
            }
            // Horizontal gridlines + Y labels
            for (int g = 0; g <= 4; ++g) {
                const float y = plot.y + plot.height * (1.f - float(g) * 0.25f);
                DrawLine(int(plot.x), int(y), int(plot.x + plot.width), int(y), Color{34, 44, 62, 160});
                const int val = int(std::lround(float(maxY) * float(g) * 0.25f));
                label(TextFormat("%d", val), int(origin.x) + 10, int(y) - 6, TextMuted, 12);
            }
            // X-axis tick labels
            label(TextFormat("%llut", static_cast<unsigned long long>(lifeSamples[i0].tick)), int(plot.x), int(plot.y + plot.height) + 4, TextMuted, 12);
            const char* endTickTxt = TextFormat("%llut", static_cast<unsigned long long>(lifeSamples[i1].tick));
            label(endTickTxt, int(plot.x + plot.width) - width(endTickTxt, 12), int(plot.y + plot.height) + 4, TextMuted, 12);
            label("wheel: zoom  drag: pan", int(plot.x) + 92, int(plot.y + plot.height) + 4, Color{110, 126, 150, 220}, 12);

            // Plot species lines
            const float xSpan = float(std::max<std::size_t>(1, i1 - i0));
            for (sim::SpeciesId sp : activeSpecies) {
                if (hiddenSpeciesMask & (1U << static_cast<unsigned>(sp))) continue;
                const auto c = sim::speciesSpec(sp).lifeViewColor;
                const Color col{c.r, c.g, c.b, 255};
                const auto spIdx = static_cast<std::size_t>(sp);
                for (std::size_t i = i0; i < i1; ++i) {
                    const float xA = plot.x + (float(i - i0) / xSpan) * plot.width;
                    const float xB = plot.x + (float(i + 1 - i0) / xSpan) * plot.width;
                    const float yA = plot.y + plot.height * (1.f - float(lifeSamples[i].counts[spIdx]) / float(maxY));
                    const float yB = plot.y + plot.height * (1.f - float(lifeSamples[i + 1].counts[spIdx]) / float(maxY));
                    DrawLineEx({xA, yA}, {xB, yB}, 1.75f, col);
                }
            }
            // Hover crosshair + tooltip
            const Vector2 mPos = GetMousePosition();
            if (CheckCollisionPointRec(mPos, plot)) {
                const float f = std::clamp((mPos.x - plot.x) / std::max(1.f, plot.width), 0.f, 1.f);
                const std::size_t hi = i0 + static_cast<std::size_t>(std::lround(f * xSpan));
                const float hx = plot.x + (float(hi - i0) / xSpan) * plot.width;
                DrawLine(int(hx), int(plot.y), int(hx), int(plot.y + plot.height), Color{220, 230, 250, 160});
                std::vector<std::pair<int, sim::SpeciesId>> top;
                for (sim::SpeciesId sp : activeSpecies) {
                    if (hiddenSpeciesMask & (1U << static_cast<unsigned>(sp))) continue;
                    const int v = int(lifeSamples[hi].counts[static_cast<std::size_t>(sp)]);
                    if (v > 0) top.push_back({v, sp});
                }
                std::stable_sort(top.begin(), top.end(), [](auto a, auto b){ return a.first > b.first; });
                const int rows = std::min<int>(5, int(top.size()));
                const int boxW = 148, boxH = 20 + rows * 14;
                const int bx = (hx + 8 + boxW < plot.x + plot.width) ? int(hx) + 8 : int(hx) - boxW - 8;
                const int by = int(plot.y) + 6;
                DrawRectangle(bx, by, boxW, boxH, Color{12, 16, 28, 235});
                DrawRectangleLinesEx({float(bx), float(by), float(boxW), float(boxH)}, 1.f, PanelEdge);
                label(TextFormat("Tick %llu", static_cast<unsigned long long>(lifeSamples[hi].tick)), bx + 6, by + 3, TextMain, 12);
                for (int r = 0; r < rows; ++r) {
                    const auto spec = sim::speciesSpec(top[r].second);
                    const Color col{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                    label(TextFormat("%s: %d", spec.name, top[r].first), bx + 6, by + 18 + r * 14, col, 12);
                }
            }
            // Clickable legend pills (toggle species on/off)
            for (std::size_t i = 0; i < activeSpecies.size() && i < 12; ++i) {
                const sim::SpeciesId sp = activeSpecies[i];
                const bool hidden = (hiddenSpeciesMask & (1U << static_cast<unsigned>(sp))) != 0U;
                const auto spec = sim::speciesSpec(sp);
                const Color col = hidden ? TextMuted : Color{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                const int colIdx = int(i % 3);
                const int rowIdx = int(i / 3);
                const Rectangle pill = rect(16.f + colIdx * 124.f, 336.f + rowIdx * 19.f, 120.f, 16.f);
                DrawRectangleRec(pill, hidden ? Color{16, 20, 30, 220} : Color{24, 34, 52, 230});
                DrawRectangle(int(pill.x) + 3, int(pill.y) + 4, 8, 8, col);
                label(spec.name, int(pill.x) + 15, int(pill.y) + 2, col, 12);
            }
            return;
        }
        if(historyOpen) {
            DrawRectangleRec(rect(8,130,384,286),Panel);
            text("KILL LIST",16,137,tint);
            if(target->kills.empty()) text("No planets consumed",16,165,TextMuted);
            for(int i=0;i<5 && i+historyScroll<int(target->kills.size());++i) {
                const auto& k=target->kills[i+historyScroll];
                text(k.name.c_str(),16,165+i*28);
                if(k.wasOrbiting) text("Orbiting",260,165+i*28,TextMuted);
            }
            return;
        }
        for (int i=0;i<std::min(5,int(composition.size()));++i) {
            text(composition[i].second,16,124+i*19);
            text(TextFormat("%.1f",composition[i].first),218,124+i*19);
        }
        text(TextFormat("Motion  %+.3f   %+.3f  cells/tick",target->velocity.x*.001,target->velocity.y*.001),16,222,tint);
        for (int i=0;i<2;++i) {
            const float v=i ? target->impulse.y : target->impulse.x;
            text(TextFormat("Velocity %c   %+.4f",'X'+i,v),16,248+i*48);
            DrawRectangleRec(rect(16,277+i*48,368,5),PanelEdge);
            DrawCircleV({origin.x+200+184*v,origin.y+279+48*i},6,tint);
        }
        DrawRectangleRec(rect(16,356,368),PanelEdge);
        if (primaries.empty()) text("No larger body in orbital range",23,360,TextMuted);
        else {
            auto* g=primaries[primary];
            text(g->natural()?g->name.c_str():"GRAIL",23,360,ColorFromHSV(g->hue,.64f,1));
            if (primaries.size()>1) text(">",362,360);
        }
        DrawRectangleRec(rect(16,390,260),PanelEdge);
        text(unavailable?"Orbit unavailable":"Orbit clockwise",25,394,primaries.empty()?TextMuted:tint);
        DrawRectangleRec(rect(286,390,98),PanelEdge);
        text("Stop",311,394);
    }
};
}
