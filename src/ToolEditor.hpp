#pragma once
#include "Palette.hpp"
#include <array>
#include <cerrno>
#include <cstdlib>
#include <string>

namespace ui {
// A small reusable numeric editor for palette tools. Values are applied only
// after all fields validate, so an unfinished edit never changes the brush.
struct ToolEditor {
    int kind=0, focus=0;
    bool selectAll=true, invalid=false;
    Vector2 origin{};
    std::array<std::string,2> draft;

    Rectangle rect(float x,float y,float w,float h) const { return {origin.x+x,origin.y+y,w,h}; }
    int fields() const { return kind==2 ? 2 : 1; }
    void open(int which,const Palette& palette,const sim::Simulation& world,Vector2 mouse) {
        kind=which; focus=0; selectAll=true; invalid=false;
        origin={std::clamp(mouse.x,Sidebar+8.f,GetScreenWidth()-368.f),
                std::clamp(mouse.y-(which==2?192.f:142.f),8.f,GetScreenHeight()-Strip-(which==2?190.f:140.f))};
        if(kind==1) draft[0]=TextFormat("%.2f",palette.targetTemperature());
        else if(kind==3) draft[0]=TextFormat("%.6g",world.bremsstrahliteWeight());
        else if(kind==4) draft[0]=TextFormat("%d",palette.meteorCount());
        else { draft[0]=TextFormat("%.12g",world.settings().photonWavelength); draft[1]=TextFormat("%.6g",palette.photonWeight()); }
    }
    bool parse(int i,double& value) const {
        if(draft[i].empty()) return false;
        char* end=nullptr; errno=0;
        value=std::strtod(draft[i].c_str(),&end);
        return errno!=ERANGE && end!=draft[i].c_str() && *end=='\0' && std::isfinite(value);
    }
    bool apply(Palette& palette,sim::Simulation& world) {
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
        if(IsKeyPressed(KEY_ESCAPE) || (click && CheckCollisionPointRec(mouse,rect(322,8,28,26)))) { kind=0; return; }
        if(click && CheckCollisionPointRec(mouse,rect(18,48+focus*48,316,28))) { selectAll=true; }
        else if(click) for(int i=0;i<fields();++i)
            if(CheckCollisionPointRec(mouse,rect(18,48+i*48,316,28))) { focus=i; selectAll=true; invalid=false; }
        if(IsKeyPressed(KEY_TAB) && fields()>1) { focus=(focus+1)%fields(); selectAll=true; invalid=false; }
        if((IsKeyDown(KEY_LEFT_CONTROL)||IsKeyDown(KEY_RIGHT_CONTROL)||IsKeyDown(KEY_LEFT_SUPER)||IsKeyDown(KEY_RIGHT_SUPER)) && IsKeyPressed(KEY_A)) selectAll=true;
        for(int c=GetCharPressed();c;c=GetCharPressed()) {
            if((c>='0'&&c<='9') || c=='-' || c=='+' || c=='.' || c=='e' || c=='E') {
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
        if(IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
           (click && CheckCollisionPointRec(mouse,rect(244,fields()==2?151:103,90,27)))) apply(palette,world);
    }
    void draw() const {
        const int height=fields()==2?188:140;
        DrawRectangleRec(rect(0,0,360,height),Panel);
        DrawRectangleLinesEx(rect(0,0,360,height),1,Accent);
        label(kind==1?"SET TEMPERATURE":kind==3?"BREMSSTRAHLITE":kind==4?"METEOR SHOWER":"PHOTON",int(origin.x)+18,int(origin.y)+10,Accent,21);
        DrawRectangleRec(rect(322,8,28,26),PanelEdge);
        label("X",int(origin.x)+331,int(origin.y)+10,TextMuted,20);
        for(int i=0;i<fields();++i) {
            const char* caption=kind==1?"Temperature C":kind==3?"Base packets (UV x8)":kind==4?"Number of meteors (1-30)":i==0?"Wavelength (nm)":"Packets per photon";
            label(caption,int(origin.x)+18,int(origin.y)+31+i*48,TextMuted,15);
            const auto box=rect(18,48+i*48,316,28);
            DrawRectangleRec(box,PanelEdge);
            if(focus==i) DrawRectangleLinesEx(box,1,Accent);
            label(draft[i].c_str(),int(box.x)+6,int(box.y)+3,TextMain,19);
        }
        const int buttonY=fields()==2?151:103;
        DrawRectangleRec(rect(244,buttonY,90,27),PanelEdge);
        label("APPLY",int(origin.x)+255,int(origin.y)+buttonY+4,Accent,18);
        label(invalid?"Invalid value":"Enter to apply",int(origin.x)+18,int(origin.y)+buttonY+5,invalid?Color{255,140,140,255}:TextMuted,16);
    }
};
}
