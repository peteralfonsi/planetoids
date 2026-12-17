#include "Simulation.hpp"
#include <cmath>

namespace sim {
// Heat only actual interfaces between different moving grids. Unlike the
// merger system this runs every tick, including the very first contact.
bool Simulation::heatGridContacts() {
    if(!settings_.impactHeating || field().grids.size()<2) return false;
    auto& grids=planetoid_.field.grids;
    auto velocity=[&](const GravityGrid& g) -> Vec2 {
        if(g.customVelocity) return {g.velocity.x*.001f,g.velocity.y*.001f};
        if(g.rail.duration>0 && field().tick<=g.rail.duration)
            return {float(g.rail.finish.x-g.rail.start.x)/g.rail.duration,
                    float(g.rail.finish.y-g.rail.start.y)/g.rail.duration};
        return {};
    };
    bool changed=false;
    for(std::size_t i=0;i<grids.size();++i) for(std::size_t j=i+1;j<grids.size();++j) {
        auto& a=grids[i]; auto& b=grids[j];
        const auto va=velocity(a),vb=velocity(b);
        const Vec2 relative{va.x-vb.x,va.y-vb.y};
        if(relative.x==0 && relative.y==0) continue;
        a.local->regions([&](const ChunkGrid::Region& r) {
            if(!r.count) return;
            const int bx=r.x+a.local->offset.x-b.local->offset.x;
            const int by=r.y+a.local->offset.y-b.local->offset.y;
            bool nearby=false;
            for(int dy : {-1,31,64}) for(int dx : {-1,31,64})
                nearby |= b.local->allocated(bx+dx,by+dy);
            if(!nearby) return;
            for(int row=0;row<ChunkGrid::ChunkSize;++row) {
                auto bits=r.rows[row];
                if(!bits) continue;
                const int y=by+row;
                const auto neighbors=b.local->rowBits(bx-1,y)|b.local->rowBits(bx+1,y)|
                                     b.local->rowBits(bx,y-1)|b.local->rowBits(bx,y+1);
                for(auto hits=bits&neighbors;hits;hits&=hits-1) {
                    const int col=std::countr_zero(hits);
                    auto* p=particles_.get(r.cells[row*ChunkGrid::ChunkSize+col]);
                    // Natural-grid ownership alone can include unbound dust;
                    // require actual membership of the source body, and never
                    // apply solid-body impact heating to gases.
                    if(!p || isGas(p->material) || (a.natural() && p->body!=a.body)) continue;
                    for(Cell d : {Cell{1,0},Cell{-1,0},Cell{0,1},Cell{0,-1}}) {
                        const float closing=relative.x*d.x+relative.y*d.y;
                        if(closing<=0) continue;
                        auto* q=particles_.get(b.local->at(bx+col+d.x,y+d.y));
                        if(!q || isGas(q->material) || (b.natural() && q->body!=b.body)) continue;
                        // Available relative kinetic energy is 1/2 μv²,
                        // where μ=ma*mb/(ma+mb). The adjustable factor
                        // converts game velocities to intentionally modest heat.
                        // https://en.wikipedia.org/wiki/Reduced_mass
                        const double reduced=double(p->mass)*q->mass/(p->mass+q->mass);
                        const double energy=.5*settings_.impactHeating*reduced*closing*closing;
                        // Deposit half in each contacting pixel: ΔT=Q/C.
                        for(auto* grain : {p,q}) {
                            if(grain->material==Material::Cryolite) continue;
                            const float before=grain->temperature;
                            grain->temperature=float(std::min(double(MaxTemperature),
                                double(before)+.5*energy/heatCapacity(*grain)));
                            changed |= grain->temperature!=before;
                        }
                    }
                }
            }
        });
    }
    if(changed) { ++thermalRevision_; thermalActive_=true; }
    return changed;
}

bool Simulation::setTemperature(int x,int y,float celsius) {
    auto* p=particles_.get(planetoid_.grid.at(x,y));
    if(!p || !std::isfinite(celsius)) return false;
    if(p->material==Material::Cryolite) return true;
    const float next=std::clamp(celsius,MinTemperature,MaxTemperature);
    if(p->temperature!=next) ++thermalRevision_;
    p->temperature=next;
    thermalActive_=true;
    return true;
}
void Simulation::addHeat(int x,int y,float celsius) {
    const auto* p=particles_.get(planetoid_.grid.at(x,y));
    if(p) setTemperature(x,y,p->temperature+celsius);
}
void Simulation::prepareThermalCoefficients(int interval) {
    const double scale=settings_.heatConductivityScale;
    if(cachedConductivity_==scale && cachedHeatInterval_==interval) return;
    cachedConductivity_=scale;
    cachedHeatInterval_=interval;
    mixedThermalCoefficient_.clear();
    for(int i=0;i<ThermalTypes;++i) {
        const auto m=static_cast<Material>(i-ThermalOffset);
        thermalCapacity_[i]=properties(m).density*thermalProperties(m).specificHeat;
    }
    for(int i=0;i<ThermalTypes;++i) for(int j=0;j<ThermalTypes;++j) {
        const auto a=thermalProperties(static_cast<Material>(i-ThermalOffset));
        const auto b=thermalProperties(static_cast<Material>(j-ThermalOffset));
        // Two equal half-cell resistances in series yield the harmonic mean.
        // https://link.springer.com/article/10.1007/s10765-022-03037-6
        const double k=2.0*a.conductivity*b.conductivity/(a.conductivity+b.conductivity);
        const double inverseCapacity=1/thermalCapacity_[i]+1/thermalCapacity_[j];
        // ΔT(t)=ΔT(0)exp(-k * scale * t * (1/Ca+1/Cb)).
        // Each scheduled interface represents interval ticks of game time.
        const double fraction=-std::expm1(-scale*interval*k*inverseCapacity);
        thermalCoefficient_[i*ThermalTypes+j]=fraction/inverseCapacity;
    }
}

// Most particles have their material's default mass and use the precomputed
// table. Phase changes can retain a different mass, so cache their material
// and mass combinations separately while preserving the same heat equation.
double Simulation::thermalPairCoefficient(const Particle& a,const Particle& b,int ia,int ib,int interval) {
    if(a.mass==properties(a.material).density && b.mass==properties(b.material).density)
        return thermalCoefficient_[ia*ThermalTypes+ib];
    // Initial masses are material densities, specified to hundredths.
    const auto ma=std::uint64_t(std::lround(a.mass*100));
    const auto mb=std::uint64_t(std::lround(b.mass*100));
    const auto key=(std::uint64_t(ia)<<40)|(std::uint64_t(ib)<<32)|(ma<<16)|mb;
    if(const auto it=mixedThermalCoefficient_.find(key);it!=mixedThermalCoefficient_.end()) return it->second;
    const auto pa=thermalProperties(a.material),pb=thermalProperties(b.material);
    const double k=2.0*pa.conductivity*pb.conductivity/(pa.conductivity+pb.conductivity);
    const double inv=1./heatCapacity(a)+1./heatCapacity(b);
    const double coefficient=-std::expm1(-settings_.heatConductivityScale*interval*k*inv)/inv;
    mixedThermalCoefficient_[key]=coefficient;
    return coefficient;
}

bool Simulation::exchangeHeat(Particle& a,Particle& b,int interval) {
    if(a.temperature==b.temperature) return false;
    const bool fixedA=a.material==Material::Cryolite, fixedB=b.material==Material::Cryolite;
    if(fixedA || fixedB) {
        if(fixedA && fixedB) return false;
        auto& other=fixedA ? b : a;
        const auto pa=thermalProperties(a.material),pb=thermalProperties(b.material);
        const double k=2.0*pa.conductivity*pb.conductivity/(pa.conductivity+pb.conductivity);
        // A fixed-temperature reservoir has 1/C=0. Its neighbor follows
        // T(t)=Tfixed+(T(0)-Tfixed)*exp(-k*scale*t/C).
        // The removed energy is intentionally discarded by cryolite.
        const double fraction=-std::expm1(-settings_.heatConductivityScale*interval*k/heatCapacity(other));
        const float before=other.temperature;
        other.temperature=float(std::clamp(double(before)+(MinTemperature-double(before))*fraction,
                                            double(MinTemperature),double(MaxTemperature)));
        return other.temperature!=before;
    }
    const int ia=materialId(a.material)+ThermalOffset,ib=materialId(b.material)+ThermalOffset;
    const float ta=a.temperature,tb=b.temperature;
    const double energy=(tb-ta)*thermalPairCoefficient(a,b,ia,ib,interval);
    // Equal and opposite Q transfers preserve Ca*Ta+Cb*Tb.
    a.temperature=float(std::clamp(double(ta)+energy/heatCapacity(a),double(MinTemperature),double(MaxTemperature)));
    b.temperature=float(std::clamp(double(tb)-energy/heatCapacity(b),double(MinTemperature),double(MaxTemperature)));
    return ta!=a.temperature || tb!=b.temperature;
}

void Simulation::conductHeat() {
    // Explicit one-tick pass remains useful for direct simulation callers.
    if(!settings_.heatConductivityScale) return;
    prepareThermalCoefficients(1);
    bool changed=false;
    for(auto h:particles_.activeHandles()) {
        auto* a=particles_.get(h);
        if(!a) continue;
        for(Cell d : {Cell{1,0},Cell{0,1}}) {
            auto* b=particles_.get(planetoid_.grid.at(a->x()+d.x,a->y()+d.y));
            if(!b || b==a || b->temperature==a->temperature) continue;
            changed |= exchangeHeat(*a,*b,1);
        }
    }
    if(changed) ++thermalRevision_;
}

void Simulation::conductHeatScheduled() {
    if(!settings_.heatConductivityScale) return;
    const int interval=settings_.heatInterval;
    prepareThermalCoefficients(interval);
    bool changed=false;
    auto visit=[&](const ChunkGrid& layer,std::uint64_t identity) {
        layer.regions([&](const ChunkGrid::Region& r) {
            // Assign each directed right/down interface to its source chunk.
            // The same pair is processed once, including across grid seams.
            std::uint64_t hash=std::uint64_t(unsigned(r.x/ChunkGrid::ChunkSize))*0x9e3779b1U;
            hash^=std::uint64_t(unsigned(r.y/ChunkGrid::ChunkSize))*0x85ebca77U;
            hash^=identity*0xc2b2ae3dU;
            hash^=hash>>16; hash*=0x7feb352dU; hash^=hash>>15;
            if(hash%interval != tickCount_%interval) return;
            for (int row = 0; row < ChunkGrid::ChunkSize; ++row) {
                for (auto bits = r.rows[row]; bits; bits &= bits - 1) {
                    const int col = std::countr_zero(bits);
                    const ParticleHandle h = r.cells[row * ChunkGrid::ChunkSize + col];
                    auto* a = particles_.get(h);
                    if (!a) continue;
                    // Calorite gently self-heats toward 1600 C (radiogenic core heating).
                    if (a->material == Material::Calorite && a->temperature < 1600.0f) {
                        a->temperature = std::min(1600.0f, a->temperature + 4.0f * float(interval));
                        changed = true;
                    }
                    // Check right and down neighbors inside this chunk first,
                    // falling back to WorldGrid::at only at chunk edges or gaps.
                    ParticleHandle rightH = (col + 1 < ChunkGrid::ChunkSize)
                        ? r.cells[row * ChunkGrid::ChunkSize + col + 1] : 0;
                    if (!rightH) rightH = planetoid_.grid.at(a->x() + 1, a->y());
                    if (auto* b = particles_.get(rightH); b && b != a && b->temperature != a->temperature)
                        changed |= exchangeHeat(*a, *b, interval);

                    ParticleHandle downH = (row + 1 < ChunkGrid::ChunkSize)
                        ? r.cells[(row + 1) * ChunkGrid::ChunkSize + col] : 0;
                    if (!downH) downH = planetoid_.grid.at(a->x(), a->y() + 1);
                    if (auto* b = particles_.get(downH); b && b != a && b->temperature != a->temperature)
                        changed |= exchangeHeat(*a, *b, interval);
                }
            }
        });
    };
    visit(planetoid_.grid.free,0);
    for(const auto& g:field().grids) visit(*g.local,g.body?g.body:1);
    if(changed) ++thermalRevision_;
}
// Material-specific logic runs once per tick, independently of movement sleep.
void Simulation::updatePhases() {
    if (thermalRevision_ == lastPhaseRevision_ && !hasLava_) return;
    static constexpr auto table = [] {
        std::array<ThermalProperties, ThermalTypes> t{};
        for (int i = 0; i < ThermalTypes; ++i)
            t[i] = thermalProperties(static_cast<Material>(i - ThermalOffset));
        return t;
    }();
    bool foundLava = false;
    auto& slots = particles_.slots();
    const std::size_t n = slots.size();
    for (std::size_t idx = 0; idx < n; ++idx) {
        auto& p = slots[idx];
        if (!p.alive) continue;
        const auto original = p.material;
        if (original == Material::Lava) foundLava = true;
        const auto& spec = table[static_cast<std::size_t>(materialId(original) + ThermalOffset)];
        if (original != Material::Lava && p.temperature <= spec.heatPoint && p.temperature >= spec.coolPoint)
            continue;
        auto result = original;
        if (original == Material::Lava) {
            if (spec.heatInto != Material{} && p.temperature > spec.heatPoint) {
                result = spec.heatInto;
            } else {
                const auto origin = p.phaseOrigin == Material{} ? Material::Basalt : p.phaseOrigin;
                const float freeze = table[static_cast<std::size_t>(materialId(origin) + ThermalOffset)].heatPoint;
                if (p.temperature < freeze + 50) ++p.coolingTicks;
                else p.coolingTicks = 0;
                if (p.temperature < freeze) result = p.coolingTicks < 90 ? Material::Obsidian : origin;
            }
        } else if (spec.heatInto != Material{} && p.temperature > spec.heatPoint) result = spec.heatInto;
        else if (spec.coolInto != Material{} && p.temperature < spec.coolPoint) result = spec.coolInto;
        if (result == original) continue;
        if (result == Material::Lava) {
            if (original != Material::GaseousRock) p.phaseOrigin = original;
            p.coolingTicks = 0; foundLava = true;
        } else if (original == Material::Lava && result != Material::GaseousRock) {
            p.phaseOrigin = {}; p.coolingTicks = 0;
        }
        p.material = result;
        if (isGas(result)) initGasState(p);
        p.motionX = p.motionY = 0;
        p.blockedTicks = 0;
        p.failedSurface = p.failedSort = 0;
        const ParticleHandle h = makeHandle(static_cast<std::uint32_t>(idx), p.generation);
        auto& layer = planetoid_.grid.layer(p.owner);
        layer.replace(p.local.x, p.local.y, h, result);
        planetoid_.grid.disturb(p.x(), p.y(), p.owner);
        planetoid_.grid.invalidateSearches();
        if (isSolid(original) && !isSolid(result)) { scheduled_.push_back(h); scheduleDirty_ = true; }
        if (!isGas(original) && isGas(result) && pressure_.sample(p.x(), p.y()).p < 8.0f)
            pressure_.addPressure(p.x(), p.y(), 0.35f);
        ++thermalRevision_;
    }
    hasLava_ = foundLava;
    lastPhaseRevision_ = thermalRevision_;
}

}
