#include "Simulation.hpp"
#include <cmath>
#include <iostream>

namespace sim {
namespace {
// Use a common interaction range for both halves of each pair.
// Game-unit analogue of Newton's G. Orbital acceleration is a=GM/r².
// See https://phys.libretexts.org/Bookshelves/Astronomy__Cosmology/Celestial_Mechanics_(Tatum)/02%3A_The_Equation_of_Orbit/2.02%3A_The_Equation_of_Motion
constexpr float G = .00288f;
float coupling(float inner,float distance,int drift) {
    const float outer=GravityGrid::outerRadius(inner);
    if (distance<inner || distance>=outer) return 0;
    // Smoothstep s=t²(3-2t) fades the force to zero over the outer 10%.
    const float t = std::min(1.f,(outer-distance)/(.1f*outer));
    return G*(drift/20.f)*t*t*(3-2*t);
}
}

void Simulation::orbitalKick() {
    auto& grids = planetoid_.field.grids;
    for (auto& a : grids) {
        if (!a.natural()) continue;
        for (const auto& b : grids) {
            if (&a==&b || (a.contactGroup && a.contactGroup==b.contactGroup)) continue;
            const auto p = a.position(), q = b.position();
            const float x=q.x-p.x, y=q.y-p.y, r=std::hypot(x,y);
            const float inner=std::max(a.inner(),b.inner());
            if (r==0 || r>=GravityGrid::outerRadius(inner)) continue;
            // Continue 1/r² along its tangent at the shared boundary.
            // Both directions use the same coefficient, even for unequal radii.
            float force = r<inner
                ? G*(settings_.driftPercent/20.f)*(3-2*r/inner)/(inner*inner)
                : coupling(inner,r,settings_.driftPercent)/(r*r);
            float fx = x, fy = y;
            if (!vacuumFields_.empty()) {
                const std::uint32_t vl = vacuumLawsAt(p.x, p.y);
                if (vl & VacuumSpringGravity) {
                    const float spring = std::clamp(std::pow(r / std::max(16.0f, inner), 1.2f), 0.25f, 3.0f);
                    force *= spring;
                } else if (vl & VacuumSquareGravity) {
                    if (std::abs(fx) >= std::abs(fy)) { fx = (fx >= 0.0f) ? r : -r; fy = 0.0f; }
                    else                              { fy = (fy >= 0.0f) ? r : -r; fx = 0.0f; }
                } else if (vl & (VacuumZeroGravity | VacuumGameOfLife)) {
                    force = 0.0f;
                }
            }
            // Kick-drift-kick integration uses half of Δv=a Δt here.
            // Multiplying the unit direction by GM/r² gives the vector kick.
            // White holes and normal matter mutually repel; same-sign bodies attract.
            const float sign = (a.isWhiteHole != b.isWhiteHole) ? -1.0f : 1.0f;
            const float dv = .5f*force*sign*b.mass()/r;
            a.impulse.x += dv*fx;
            a.impulse.y += dv*fy;
        }
    }
}

Vec2 Simulation::debrisAcceleration(float x,float y,int* dominant) const {
    Vec2 result{};
    float strongest=0;
    for (int i=0;i<int(field().grids.size());++i) {
        const auto& source=field().grids[i];
        const auto c=source.position();
        const float dx=c.x-x, dy=c.y-y, r=std::hypot(dx,dy);
        if (source.isWhiteHole) {
            const float outR = source.outer();
            if (r > 0.1f && r < outR) {
                // Continuous outward repulsion across [0, outer) so moving white holes
                // smoothly disperse matter instead of snowplowing a rim at inner().
                const float t = 1.0f - r / outR;
                const float repulse = -(0.075f * t * t * std::max(0.5f, source.rail.strength)) / r;
                result.x += repulse * dx;
                result.y += repulse * dy;
                if (dominant && std::abs(repulse) * r > strongest) {
                    *dominant = i;
                    strongest = std::abs(repulse) * r;
                }
            }
            continue;
        }
        const float k=coupling(source.inner(),r,settings_.driftPercent);
        if (!k) continue;
        float acceleration=k*source.signedMass()/(r*r*r);
        float adx = dx, ady = dy;
        if (!vacuumFields_.empty()) {
            const std::uint32_t vl = vacuumLawsAt(x, y);
            if (vl & VacuumSpringGravity) {
                const float spring = std::clamp(std::pow(r / std::max(16.0f, source.inner()), 1.2f), 0.25f, 3.5f);
                acceleration *= spring;
            } else if (vl & VacuumSquareGravity) {
                if (std::abs(adx) >= std::abs(ady)) { adx = (adx >= 0.0f) ? r : -r; ady = 0.0f; }
                else                                { ady = (ady >= 0.0f) ? r : -r; adx = 0.0f; }
            } else if (vl & (VacuumZeroGravity | VacuumGameOfLife)) {
                acceleration = 0.0f;
            }
        }
        result.x+=acceleration*adx;
        result.y+=acceleration*ady;
        if (dominant && std::abs(acceleration)*r>strongest) {
            *dominant=i;
            strongest=std::abs(acceleration)*r;
        }
    }
    const auto& tool=field().tool;
    if (tool.sign) {
        const float dx=tool.cell.x+.5f-x, dy=tool.cell.y+.5f-y, r=std::hypot(dx,dy);
        if (r>0 && r<tool.range()) {
            const float kick=.02f*tool.sign*(1-r/tool.range())*(1.5f+.32f*tool.radius)/r;
            result.x+=dx*kick;
            result.y+=dy*kick;
        }
    }
    return result;
}

void Simulation::advanceDebris(ParticleHandle h,Particle& p) {
    if (p.lifeId != 0 || p.membraneId != 0) return;
    if (!vacuumFields_.empty() && (vacuumLawsAt(p.x() + 0.5f, p.y() + 0.5f) & VacuumGameOfLife)) return;
    if (isAntimatter(p.material) && tryAnnihilate(h, p)) return;
    auto a=debrisAcceleration(p.x()+.5f,p.y()+.5f);
    if (repelledByGravity(p.material)) { a.x=-a.x; a.y=-a.y; }
    p.vx+=a.x;
    p.vy+=a.y;
    auto wander=[&](std::uint32_t seed) {
        const auto hash=[](std::uint32_t n) { n^=n>>16;n*=0x7feb352dU;n^=n>>15;n*=0x846ca68bU;n^=n>>16;return n; };
        constexpr std::uint64_t period=60;
        const auto phase=tickCount_%period;
        const auto base=std::uint32_t(tickCount_/period);
        auto value=[&](std::uint32_t n) { return float(int(hash(seed^n)%2001)-1000)/1000.f; };
        const float t=float(phase)/period, smooth=t*t*(3-2*t);
        return .55f*std::lerp(value(base),value(base+1),smooth);
    };
    const float wx=wander(p.visualSeed),wy=wander(p.visualSeed^0xA511E9B3u);
    const int nextWanderX=wx>.5f?1:wx<-.5f?-1:0;
    const int nextWanderY=wy>.5f?1:wy<-.5f?-1:0;
    const int dxWander=nextWanderX-p.wanderCellX,dyWander=nextWanderY-p.wanderCellY;
    p.wanderCellX=static_cast<std::int8_t>(nextWanderX);
    p.wanderCellY=static_cast<std::int8_t>(nextWanderY);
    auto step=[](float& v,float& carry) {
        v=std::clamp(v,-1.f,1.f);
        carry+=v;
        const int delta=int(carry);
        carry-=delta;
        return delta;
    };
    const int dx=std::clamp(step(p.vx,p.carryX)+dxWander,-1,1);
    const int dy=std::clamp(step(p.vy,p.carryY)+dyWander,-1,1);
    if (!dx && !dy) planetoid_.grid.free.disturb(p.x(),p.y());
    else debrisSteps_.push_back({h,dx,dy,dx*p.x()+dy*p.y()});
}

void Simulation::moveDebris() {
    // Move the leading edge first so adjacent grains launched together
    // can travel as a fragment without colliding with their own front row.
    std::sort(debrisSteps_.begin(),debrisSteps_.end(),[](const auto& a,const auto& b){
        return a.projection>b.projection;
    });
    for (auto step : debrisSteps_) {
        auto* p = particles_.get(step.handle);
        if (!p) continue;
        if (p->owner<0 && !tryMove(step.handle,*p,step.dx,step.dy)) {
            p->vx=p->vy=p->carryX=p->carryY=0;
            p->wanderCellX=p->wanderCellY=0;
        }
    }
    debrisSteps_.clear();
}

bool Simulation::orbit(GravityGrid& moon,GravityGrid& primary) {
    if (!moon.natural() || primary.mass()<=moon.mass()) return false;
    const auto p=moon.position(), q=primary.position();
    const float x=p.x-q.x, y=p.y-q.y, r=std::hypot(x,y);
    const float k=coupling(std::max(moon.inner(),primary.inner()),r,settings_.driftPercent);
    if (!k || r<primary.inner() || r>=primary.outer()) return false;
    const float mass=primary.mass()+(primary.natural()?moon.mass():0.f);
    // Circular orbit: v²/r=G(M+m)/r² and angular speed ω=v/r.
    const float omega=std::sqrt(k*mass/r)/r;
    const Vec2 tangent{-y*omega,x*omega};
    if (std::hypot(tangent.x,tangent.y)>1) return false;
    if(primary.natural()) {
        const float fraction=moon.mass()/mass;
        primary.impulse={-fraction*tangent.x,-fraction*tangent.y};
        moon.impulse={(1-fraction)*tangent.x,(1-fraction)*tangent.y};
    } else {
        moon.impulse={primary.velocity.x*.001f+tangent.x,primary.velocity.y*.001f+tangent.y};
    }
    moon.orbitPrimary=primary.body;
    return true;
}

void Simulation::stopTool(Vec2 cursor,int radius) {
    for (auto& g : planetoid_.field.grids) {
        if (std::hypot(cursor.x-g.center.x,cursor.y-g.center.y)>radius) continue;
        g.stop();
        g.customVelocity=true;
    }
}

void Simulation::seedOrbit() {
    clearSpace();
    const int x=planetoid_.grid.width()/2, y=planetoid_.grid.height()/2;
    auto disk = [&](int cx,int radius,Material m) {
        for (int i=-radius;i<radius;++i) for (int j=-radius;j<radius;++j)
            if ((i+.5)*(i+.5)+(j+.5)*(j+.5)<=radius*radius) spawn(m,cx+i,y+j);
    };
    disk(x-28,40,Material::Water);
    disk(x+182,13,Material::Clay);
    updateSources();
    auto& grids=planetoid_.field.grids;
    if (grids.size()!=2 || !orbit(grids[1],grids[0])) return;
}

}
