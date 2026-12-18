#pragma once
#include "Palette.hpp"
#include <array>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <string>

namespace ui {
// A small reusable editor for configurable palette tools. Values are applied
// only after all fields validate, so an unfinished edit never changes the brush.
struct ToolEditor {
    int kind=0, focus=0;
    bool selectAll=true, invalid=false;
    bool draggingSlider=false;
    int sizeDraft=3;
    Vector2 origin{};
    std::array<std::string,2> draft;

    Rectangle rect(float x,float y,float w,float h) const { return {origin.x+x,origin.y+y,w,h}; }
    bool isShapeTool() const { return kind==5 || kind==6; }
    int fields() const { return kind==2 ? 2 : 1; }
    int minSize() const { return kind==5 ? 2 : 6; }
    int maxSize() const { return kind==5 ? 8 : 22; }

    static std::string normalizeName(const std::string& raw) {
        std::size_t a=0, b=raw.size();
        while(a<b && std::isspace(static_cast<unsigned char>(raw[a]))) ++a;
        while(b>a && std::isspace(static_cast<unsigned char>(raw[b-1]))) --b;
        std::string out;
        out.reserve(b-a);
        for(std::size_t i=a;i<b;++i) out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(raw[i]))));
        return out;
    }

    static bool resolveFuseableMaterial(const std::string& raw, sim::Material& out) {
        const std::string norm = normalizeName(raw);
        if(norm.empty() || norm=="RANDOM" || norm=="NONE") { out = sim::Material{}; return true; }
        for(const auto& e : Elements) {
            if(sim::isFuseable(e.material) && norm == normalizeName(e.name)) { out = e.material; return true; }
        }
        for(int id = -45; id <= 55; ++id) {
            const auto m = static_cast<sim::Material>(id);
            if(!sim::isFuseable(m)) continue;
            const char* mn = materialName(m);
            if(mn && std::string(mn) != "UNKNOWN" && norm == normalizeName(mn)) { out = m; return true; }
        }
        return false;
    }

    void open(int which,const Palette& palette,const sim::Simulation& world,Vector2 mouse) {
        kind=which; focus=0; selectAll=true; invalid=false; draggingSlider=false;
        const float h = (which==2 || which==5 || which==6) ? 192.f : 142.f;
        origin={std::clamp(mouse.x,Sidebar+8.f,GetScreenWidth()-368.f),
                std::clamp(mouse.y-h,8.f,GetScreenHeight()-Strip-(h-2.f))};
        if(kind==1) draft[0]=TextFormat("%.2f",palette.targetTemperature());
        else if(kind==3) draft[0]=TextFormat("%.6g",world.bremsstrahliteWeight());
        else if(kind==4) draft[0]=TextFormat("%d",palette.meteorCount());
        else if(kind==5) {
            draft[0]=palette.boulderMaterial()==sim::Material{} ? "" : materialName(palette.boulderMaterial());
            sizeDraft=palette.boulderSize();
        } else if(kind==6) {
            draft[0]=palette.crystalMaterial()==sim::Material{} ? "" : materialName(palette.crystalMaterial());
            sizeDraft=palette.crystalSize();
        } else {
            draft[0]=TextFormat("%.12g",world.settings().photonWavelength);
            draft[1]=TextFormat("%.6g",palette.photonWeight());
        }
    }
    bool parse(int i,double& value) const {
        if(draft[i].empty()) return false;
        char* end=nullptr; errno=0;
        value=std::strtod(draft[i].c_str(),&end);
        return errno!=ERANGE && end!=draft[i].c_str() && *end=='\0' && std::isfinite(value);
    }
    bool apply(Palette& palette,sim::Simulation& world) {
        if(isShapeTool()) {
            sim::Material mat{};
            if(!resolveFuseableMaterial(draft[0], mat)) { invalid=true; return false; }
            if(kind==5) { palette.setBoulderMaterial(mat); palette.setBoulderSize(sizeDraft); }
            else { palette.setCrystalMaterial(mat); palette.setCrystalSize(sizeDraft); }
            kind=0; return true;
        }
        double a=0,b=0;
        if(!parse(0,a) || (kind==1 && (a< -273.15 || a>9726.85)) ||
           (kind==2 && (a<.001 || a>100000 || !parse(1,b) || b<.000001 || b>1e9)) ||
           (kind==3 && (a<.000001 || a>1e9)) ||
           (kind==4 && (a<1 || a>30 || std::floor(a)!=a))) {
            invalid=true; return false;
        }
        if(kind==1) palette.setTargetTemperature(float(a));
        else if(kind==3) world.setBremsstrahliteWeight(a);
        else if(kind==4) palette.setMeteorCount(int(a));
        else { world.setPhotonWavelength(a); palette.setPhotonWeight(b); }
        kind=0; return true;
    }
    void input(Palette& palette,sim::Simulation& world,Vector2 mouse,bool click) {
        if(IsKeyPressed(KEY_ESCAPE) || (click && CheckCollisionPointRec(mouse,rect(322,8,28,26)))) { kind=0; draggingSlider=false; return; }
        if(isShapeTool()) {
            const auto track = rect(18, 108, 316, 20);
            if(click && CheckCollisionPointRec(mouse, track)) draggingSlider=true;
            if(!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) draggingSlider=false;
            if(draggingSlider) {
                const float t = std::clamp((mouse.x - track.x) / track.width, 0.f, 1.f);
                sizeDraft = minSize() + int(std::lround(t * float(maxSize() - minSize())));
            }
        }
        if(click && CheckCollisionPointRec(mouse,rect(18,48+focus*48,316,28))) { selectAll=true; }
        else if(click) for(int i=0;i<fields();++i)
            if(CheckCollisionPointRec(mouse,rect(18,48+i*48,316,28))) { focus=i; selectAll=true; invalid=false; }
        if(IsKeyPressed(KEY_TAB) && fields()>1) { focus=(focus+1)%fields(); selectAll=true; invalid=false; }
        if((IsKeyDown(KEY_LEFT_CONTROL)||IsKeyDown(KEY_RIGHT_CONTROL)||IsKeyDown(KEY_LEFT_SUPER)||IsKeyDown(KEY_RIGHT_SUPER)) && IsKeyPressed(KEY_A)) selectAll=true;
        for(int c=GetCharPressed();c;c=GetCharPressed()) {
            const bool ok = isShapeTool()
                ? ((c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c==' ')
                : ((c>='0'&&c<='9') || c=='-' || c=='+' || c=='.' || c=='e' || c=='E');
            if(ok) {
                if(selectAll) draft[focus].clear();
                selectAll=false; invalid=false;
                if(draft[focus].size()<20) draft[focus]+=char(c);
            }
        }
        if(IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) {
            if(selectAll) draft[focus].clear();
            else if(!draft[focus].empty()) draft[focus].pop_back();
            selectAll=false; invalid=false;
        }
        const int buttonY = (fields()==2 || isShapeTool()) ? 151 : 103;
        if(IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
           (click && CheckCollisionPointRec(mouse,rect(244,float(buttonY),90,27)))) apply(palette,world);
    }
    void draw() const {
        const int height=(fields()==2 || isShapeTool())?188:140;
        DrawRectangleRec(rect(0,0,360,float(height)),Panel);
        DrawRectangleLinesEx(rect(0,0,360,float(height)),1,Accent);
        const char* title = kind==1?"SET TEMPERATURE":kind==3?"BREMSSTRAHLITE":kind==4?"METEOR SHOWER":kind==5?"BOULDER TOOL":kind==6?"CRYSTAL TOOL":"PHOTON";
        label(title,int(origin.x)+18,int(origin.y)+10,Accent,21);
        DrawRectangleRec(rect(322,8,28,26),PanelEdge);
        label("X",int(origin.x)+331,int(origin.y)+10,TextMuted,20);
        if(isShapeTool()) {
            sim::Material preview{};
            const bool validMat = resolveFuseableMaterial(draft[0], preview);
            const char* resolved = !validMat ? "? Unknown powder"
                : (preview == sim::Material{} ? "-> Random" : TextFormat("-> %s", materialName(preview)));
            label("Element (blank = Random)", int(origin.x)+18, int(origin.y)+31, TextMuted, 15);
            label(resolved, int(origin.x)+196, int(origin.y)+31, validMat ? Accent : Color{255,140,140,255}, 15);
            const auto box = rect(18, 48, 316, 28);
            DrawRectangleRec(box, PanelEdge);
            DrawRectangleLinesEx(box, 1, Accent);
            label(draft[0].empty() ? "(Random)" : draft[0].c_str(), int(box.x)+6, int(box.y)+3,
                  draft[0].empty() ? TextMuted : TextMain, 19);

            const char* sizeCaption = kind==5
                ? TextFormat("Size radius: %d px (+/- noise)", sizeDraft)
                : TextFormat("Size height: %d px (+/- noise)", sizeDraft);
            label(sizeCaption, int(origin.x)+18, int(origin.y)+88, TextMuted, 15);
            const auto track = rect(18, 114, 316, 8);
            DrawRectangleRec(track, PanelEdge);
            const float frac = float(sizeDraft - minSize()) / float(std::max(1, maxSize() - minSize()));
            DrawRectangleRec({track.x, track.y, track.width * frac, track.height}, Accent);
            DrawCircle(int(track.x + track.width * frac), int(track.y + track.height * 0.5f), 7.f, TextMain);
        } else {
            for(int i=0;i<fields();++i) {
                const char* caption=kind==1?"Temperature C":kind==3?"Base packets (UV x8)":kind==4?"Number of meteors (1-30)":i==0?"Wavelength (nm)":"Packets per photon";
                label(caption,int(origin.x)+18,int(origin.y)+31+i*48,TextMuted,15);
                const auto box=rect(18,48+i*48,316,28);
                DrawRectangleRec(box,PanelEdge);
                if(focus==i) DrawRectangleLinesEx(box,1,Accent);
                label(draft[i].c_str(),int(box.x)+6,int(box.y)+3,TextMain,19);
            }
        }
        const int buttonY=(fields()==2 || isShapeTool())?151:103;
        DrawRectangleRec(rect(244,float(buttonY),90,27),PanelEdge);
        label("APPLY",int(origin.x)+255,int(origin.y)+buttonY+4,Accent,18);
        label(invalid?"Invalid value":"Enter to apply",int(origin.x)+18,int(origin.y)+buttonY+5,invalid?Color{255,140,140,255}:TextMuted,16);
    }
};
}
