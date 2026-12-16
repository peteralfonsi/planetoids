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
    }
    void input(sim::Simulation& world,Vector2 mouse,bool click) {
        auto hit=[&](Rectangle r){return click && CheckCollisionPointRec(mouse,r);};
        if (IsKeyPressed(KEY_ESCAPE) || hit(rect(360,10,28))) {
            target=nullptr;
            return;
        }
        if(hit(rect(306,103,78,23))) historyOpen=!historyOpen;
        if(historyOpen) {
            historyScroll=std::clamp(historyScroll-int(GetMouseWheelMove()),0,std::max(0,int(target->kills.size())-5));
            return;
        }
        if (naming) {
            for (int c=GetCharPressed();c;c=GetCharPressed())
                if (c>=32 && c<127 && width((draft+char(c)).c_str(),20)<300) draft+=char(c);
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
        if (hit(rect(14,10,330))) {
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
    void draw() const {
        const auto tint=ColorFromHSV(target->hue,.64f,1);
        DrawRectangleRec(rect(0,0,400,430),Panel);
        DrawRectangleLinesEx(rect(0,0,400,430),1,tint);
        auto text=[&](const char* s,int x,int y,Color c=TextMain,int size=17) {
            label(s,int(origin.x)+x,int(origin.y)+y,c,size);
        };
        DrawRectangleRec(rect(14,10,330),PanelEdge);
        text(naming ? (draft+"_").c_str() : target->name.c_str(),19,12,tint,20);
        text("X",369,13);
        for (int i=0;i<12;++i) DrawRectangleRec(rect(16+i*31,47,27,18),ColorFromHSV(i*30,.64f,1));
        text(TextFormat("Mass %.1f    Inner %.1f    Outer %.1f",target->mass(),target->inner(),target->outer()),16,76);
        text("Top contributors",16,103,TextMuted);
        DrawRectangleRec(rect(306,103,78,23),PanelEdge);
        text("KILLS",315,106,tint);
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
