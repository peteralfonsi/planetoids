#pragma once
#include "Simulation.hpp"
#include <algorithm>
#include <cmath>

namespace ui {
class Brush {
    int lastX=0,lastY=0;
    bool active=false,wasErasing=false;
    std::mt19937 noise{0x12345};
public:
    enum Shape { Circle, Square, Sparse };
    Shape shape=Circle;
    void reset() { active=false; }
    // Non-dispensing tools and erasing remain available at any zoom.
    static bool allowedAtZoom(float viewportPixels,float zoom,bool tool,bool erase) {
        return tool || erase || (zoom>0 && viewportPixels<=5000.f*zoom);
    }
    static bool contains(int dx,int dy,int diameter,Shape shape) {
        const int low=-(diameter-1)/2, high=diameter/2;
        if(dx<low || dx>high || dy<low || dy>high) return false;
        if(shape==Square) return true;
        const int x=2*dx-(diameter%2==0), y=2*dy-(diameter%2==0);
        return x*x+y*y<=diameter*diameter;
    }
    void stroke(sim::Simulation& world,sim::Material material,bool erase,int x,int y,int size,bool mix=false,sim::Material origin={},bool photon=false,bool setTemperature=false,float temperature=20.f,double photonWeight=1.,bool fused=false) {
        if(!erase && !mix && !photon && !setTemperature && material==sim::Material::Grail) {
            if(!active || wasErasing) { world.displaceFreeGasAt(x,y,material); world.spawn(material,x,y); }
            active=true; wasErasing=false; return;
        }
        if(!active || erase!=wasErasing) {lastX=x;lastY=y;}
        const int dx=x-lastX,dy=y-lastY,steps=std::max(std::abs(dx),std::abs(dy));
        // Visit each swept cell once so sparse strokes keep a consistent density.
        const int low=-(size-1)/2, high=size/2;
        for(int py=std::min(y,lastY)+low;py<=std::max(y,lastY)+high;++py)
          for(int px=std::min(x,lastX)+low;px<=std::max(x,lastX)+high;++px) {
            bool inside=false;
            for(int i=0;i<=steps && !inside;++i) {
                const int cx=steps?int(std::floor(lastX+double(dx)*i/steps+1e-9)):x;
                const int cy=steps?int(std::floor(lastY+double(dy)*i/steps+1e-9)):y;
                inside=contains(px-cx,py-cy,size,shape);
            }
            if(!inside || (shape==Sparse && noise()%100>=5)) continue;
            if(erase) { if(photon) world.erasePhotonAt(px,py); else world.eraseAt(px,py); }
            else if(setTemperature) world.setTemperature(px,py,temperature);
            else if(mix) {
                int n=noise()%8; if(n>=4) ++n;
                world.mixPair(px,py,px+n%3-1,py+n/3-1);
            } else if(photon) {
                const double angle=double(noise()%62832)/10000.;
                const int speed=world.settings().photonSpeed;
                world.spawnPhoton(px,py,std::cos(angle)*speed,std::sin(angle)*speed,world.settings().photonWavelength,photonWeight);
            } else if(fused) world.spawnFused(material,px,py,0,origin);
            else { world.displaceFreeGasAt(px,py,material); world.spawn(material,px,py,0,origin); }
          }
        lastX=x;lastY=y;active=true;wasErasing=erase;
    }
};
}
