#include "Simulation.hpp"
#include "ThreadPool.hpp"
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
                    const ParticleHandle ph = r.cells[row*ChunkGrid::ChunkSize+col];
                    auto* p=particles_.get(ph);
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
                        const std::pair<ParticleHandle, Particle*> pair[2] = {
                            {ph, p}, {b.local->at(bx+col+d.x, y+d.y), q}
                        };
                        for(const auto& [gh, grain] : pair) {
                            if(grain->material==Material::Cryolite) continue;
                            const float before=grain->temperature;
                            const float dT = float(.5*energy/heatCapacity(*grain));
                            grain->temperature=float(std::min(double(MaxTemperature),
                                double(before)+double(dT)));
                            if (grain->temperature != before) {
                                changed = true;
                                planetoid_.grid.markThermalDirty(grain->x(), grain->y(), grain->owner);
                            }
                            // Violent planetary impact shatters fused solids at the collision seam.
                            if (grain->solidGroup != 0 && dT >= 220.0f) {
                                detachFromSolidGroup(gh, *grain);
                                grain->blockedTicks = 0;
                                planetoid_.grid.layer(grain->owner).disturb(grain->local.x, grain->local.y);
                                scheduleUnfused(gh, *grain);
                            }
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
    if(p->temperature!=next) {
        ++thermalRevision_;
        planetoid_.grid.markThermalDirty(p->x(), p->y(), p->owner);
        if (next > 150.0f)
            planetoid_.grid.layer(p->owner).setHotThermal(p->local.x, p->local.y, true);
    }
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
        thermalCapacity_[i]=defaultParticleMass(m)*thermalProperties(m).specificHeat;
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
    if(a.mass==defaultParticleMass(a.material) && b.mass==defaultParticleMass(b.material))
        return thermalCoefficient_[ia*ThermalTypes+ib];
    const auto pa=thermalProperties(a.material),pb=thermalProperties(b.material);
    const double k=2.0*pa.conductivity*pb.conductivity/(pa.conductivity+pb.conductivity);
    const double inv=1./heatCapacity(a)+1./heatCapacity(b);
    return -std::expm1(-settings_.heatConductivityScale*interval*k*inv)/inv;
}

bool Simulation::exchangeHeat(Particle& a,Particle& b,int interval,double timeScale) {
    if(a.temperature==b.temperature) return false;
    const bool invertHeat = (timeScale < 0.0);
    const double absScale = std::abs(timeScale);
    const double effInterval = double(interval) * absScale;
    const bool fixedA=a.material==Material::Cryolite, fixedB=b.material==Material::Cryolite;
    if(fixedA || fixedB) {
        if(fixedA && fixedB) return false;
        auto& other=fixedA ? b : a;
        const auto pa=thermalProperties(a.material),pb=thermalProperties(b.material);
        const double k=2.0*pa.conductivity*pb.conductivity/(pa.conductivity+pb.conductivity);
        // A fixed-temperature reservoir has 1/C=0. Its neighbor follows
        // T(t)=Tfixed+(T(0)-Tfixed)*exp(-k*scale*t/C).
        // The removed energy is intentionally discarded by cryolite.
        const double fraction=-std::expm1(-settings_.heatConductivityScale*effInterval*k/heatCapacity(other));
        const float before=other.temperature;
        other.temperature=float(std::clamp(double(before)+(MinTemperature-double(before))*fraction,
                                            double(MinTemperature),double(MaxTemperature)));
        return other.temperature!=before;
    }
    const int ia=materialId(a.material)+ThermalOffset,ib=materialId(b.material)+ThermalOffset;
    const float ta=a.temperature,tb=b.temperature;
    double coeff = 0.0;
    if (absScale == 1.0) {
        coeff = thermalPairCoefficient(a,b,ia,ib,interval);
    } else {
        const auto pa=thermalProperties(a.material),pb=thermalProperties(b.material);
        const double k=2.0*pa.conductivity*pb.conductivity/(pa.conductivity+pb.conductivity);
        const double inv=1.0/heatCapacity(a)+1.0/heatCapacity(b);
        coeff=-std::expm1(-settings_.heatConductivityScale*effInterval*k*inv)/inv;
    }
    const double energy = invertHeat ? (-0.18 * (tb - ta) * coeff) : ((tb - ta) * coeff);
    // Equal and opposite Q transfers preserve Ca*Ta+Cb*Tb.
    a.temperature=float(std::clamp(double(ta)+energy/heatCapacity(a),double(MinTemperature),double(MaxTemperature)));
    b.temperature=float(std::clamp(double(tb)-energy/heatCapacity(b),double(MinTemperature),double(MaxTemperature)));
    return ta!=a.temperature || tb!=b.temperature;
}

void Simulation::conductHeat() {
    // Explicit one-tick pass remains useful for direct simulation callers.
    if(!settings_.heatConductivityScale) return;
    prepareThermalCoefficients(1);
    const bool anyChronite = hasChronite();
    bool changed=false;
    for(auto h:particles_.activeHandles()) {
        auto* a=particles_.get(h);
        if(!a) continue;
        const double ts = anyChronite ? double(timeScaleAt(a->x(), a->y(), false)) : 1.0;
        for(Cell d : {Cell{1,0},Cell{0,1}}) {
            auto* b=particles_.get(planetoid_.grid.at(a->x()+d.x,a->y()+d.y));
            if(!b || b==a || b->temperature==a->temperature) continue;
            if (exchangeHeat(*a,*b,1,ts)) {
                changed = true;
                planetoid_.grid.markThermalDirty(a->x(), a->y(), a->owner);
                planetoid_.grid.markThermalDirty(b->x(), b->y(), b->owner);
            }
        }
    }
    if(changed) ++thermalRevision_;
}

void Simulation::conductHeatScheduled() {
    if(!settings_.heatConductivityScale) return;
    const int interval = (particleCount() > 200000) ? std::max(settings_.heatInterval, 12)
                       : (particleCount() > 100000) ? std::max(settings_.heatInterval, 8)
                                                    : settings_.heatInterval;
    const float deadband=settings_.heatDeadbandMilli*0.001f;
    prepareThermalCoefficients(interval);
    const bool anyChronite = hasChronite();

    struct HeatTask {
        ChunkGrid* layer;
        ChunkGrid::Region r;
        int owner;
        int stepInterval;
        bool inChronite;
        bool changed = false;
        std::uint8_t dirtyEdges = 0; // bit0=L, bit1=R, bit2=U, bit3=D, bit4=self
    };
    thread_local std::array<std::vector<HeatTask>, 4> colorBuckets;
    thread_local std::vector<HeatTask> seamTasks;
    for (auto& b : colorBuckets) b.clear();
    seamTasks.clear();

    auto collect = [&](ChunkGrid& layer, std::uint64_t identity, int owner) {
        layer.regions([&](const ChunkGrid::Region& r) {
            if (!r.count || r.thermalQuiet) return;
            std::uint64_t hash=std::uint64_t(unsigned(r.x/ChunkGrid::ChunkSize))*0x9e3779b1U;
            hash^=std::uint64_t(unsigned(r.y/ChunkGrid::ChunkSize))*0x85ebca77U;
            hash^=identity*0xc2b2ae3dU;
            hash^=hash>>16; hash*=0x7feb352dU; hash^=hash>>15;
            bool chunkInChronite = false;
            if (anyChronite) {
                const int wx0 = r.x + layer.offset.x, wy0 = r.y + layer.offset.y;
                const int wx1 = wx0 + ChunkGrid::ChunkSize - 1, wy1 = wy0 + ChunkGrid::ChunkSize - 1;
                for (const auto& f : chroniteFields_) {
                    if (f.radiationOnly) continue;
                    const int cx = std::clamp(f.x, wx0, wx1);
                    const int cy = std::clamp(f.y, wy0, wy1);
                    const int dx = f.x - cx, dy = f.y - cy;
                    if (dx * dx + dy * dy <= f.radius * f.radius) {
                        chunkInChronite = true;
                        break;
                    }
                }
            }
            if (!chunkInChronite && !vacuumFields_.empty()) {
                const int wx0 = r.x + layer.offset.x, wy0 = r.y + layer.offset.y;
                const int wx1 = wx0 + ChunkGrid::ChunkSize - 1, wy1 = wy0 + ChunkGrid::ChunkSize - 1;
                for (const auto& vf : vacuumFields_) {
                    if (!(vf.laws & (VacuumInvertedHeat | VacuumHeatDiode | VacuumSlowMo | VacuumFastMo))) continue;
                    const int cx = std::clamp(vf.x, wx0, wx1);
                    const int cy = std::clamp(vf.y, wy0, wy1);
                    const float dx = float(vf.x - cx), dy = float(vf.y - cy);
                    if (dx * dx + dy * dy <= vf.radius * vf.radius) {
                        chunkInChronite = true;
                        break;
                    }
                }
            }
            if (!chunkInChronite && hash % interval != tickCount_ % interval) return;
            const int stepInterval = chunkInChronite ? 1 : interval;
            const bool single = (planetoid_.grid.singleLayer(
                r.x + layer.offset.x + ChunkGrid::ChunkSize / 2,
                r.y + layer.offset.y + ChunkGrid::ChunkSize / 2,
                ChunkGrid::ChunkSize / 2 + 1, owner) != nullptr);
            if (single) {
                const int color = (((r.x >> 6) & 1) | (((r.y >> 6) & 1) << 1));
                colorBuckets[color].push_back({&layer, r, owner, stepInterval, chunkInChronite});
            } else {
                seamTasks.push_back({&layer, r, owner, stepInterval, chunkInChronite});
            }
        });
    };
    collect(planetoid_.grid.free, 0, -1);
    for (int i = 0; i < int(field().grids.size()); ++i) {
        auto& g = field().grids[i];
        collect(*g.local, g.body ? g.body : 1, i);
    }

    bool changed = false;
    // 1. Run single-layer chunks in 4 disjoint checkerboard colors in parallel:
    //    no two chunks of the same color can ever touch the same (cx+1,cy) or (cx,cy+1) neighbor.
    auto runSingleChunk = [&](HeatTask& t) {
        ChunkGrid& layer = *t.layer;
        const ChunkGrid::Region& r = t.r;
        bool chunkChanged = false;
        std::uint8_t edges = 0;
        for (int row = 0; row < ChunkGrid::ChunkSize; ++row) {
            for (auto bits = r.rows[row]; bits; bits &= bits - 1) {
                const int col = std::countr_zero(bits);
                const ParticleHandle h = r.cells[row * ChunkGrid::ChunkSize + col];
                auto* a = particles_.get(h);
                if (!a) continue;
                double ts = t.inChronite ? double(timeScaleAt(a->x(), a->y(), false)) : 1.0;
                int diodeDir = -1;
                if (t.inChronite && !vacuumFields_.empty()) {
                    const VacuumField* vf = nullptr;
                    const std::uint32_t vl = vacuumLawsAt(float(a->x()) + 0.5f, float(a->y()) + 0.5f, &vf);
                    if (vl & VacuumInvertedHeat) ts = -std::abs(ts);
                    if ((vl & VacuumHeatDiode) && vf) diodeDir = int(vf->heatDir);
                }
                if (a->material == Material::Calorite && a->temperature < 1600.0f) {
                    a->temperature = std::min(1600.0f, a->temperature + 4.0f * float(t.stepInterval) * float(std::abs(ts)));
                    chunkChanged = true;
                    edges |= 16U;
                } else if (a->material == Material::Brimstone) {
                    const int thState = a->aux1 & 3;
                    if (thState == 1 || thState == 2) {
                        const int tPct = (a->aux1 >> 2) & 0xFF;
                        const int rPct = (a->aux1 >> 10) & 0xFF;
                        const float effTarget = brimstoneTargetTemp_ * (tPct > 0 ? float(tPct) * 0.01f : 1.0f);
                        const float effRate = brimstoneHeatRate_ * (rPct > 0 ? float(rPct) * 0.01f : 1.0f);
                        if (a->temperature < effTarget) {
                            a->temperature = std::min(effTarget, a->temperature + effRate * float(t.stepInterval) * float(std::abs(ts)));
                            chunkChanged = true;
                            edges |= 16U;
                        }
                    } else if (thState == 3 && a->temperature > 450.0f) {
                        a->temperature = std::max(450.0f, a->temperature - 26.0f * float(t.stepInterval) * float(std::abs(ts)));
                        chunkChanged = true;
                        edges |= 16U;
                    }
                }
                const bool rightInChunk = (col + 1 < ChunkGrid::ChunkSize);
                ParticleHandle rightH = rightInChunk
                    ? r.cells[row * ChunkGrid::ChunkSize + col + 1]
                    : layer.at(r.x + ChunkGrid::ChunkSize, r.y + row);
                if (auto* b = particles_.get(rightH); b && b != a && std::abs(b->temperature - a->temperature) > deadband) {
                    const bool allowR = (diodeDir < 0) ||
                        (diodeDir == 0 && a->temperature > b->temperature) ||
                        (diodeDir == 1 && b->temperature > a->temperature);
                    if (allowR && exchangeHeat(*a, *b, t.stepInterval, ts)) {
                        chunkChanged = true;
                        if (col == 0) edges |= 1U;
                        if (row == 0) edges |= 4U;
                        if (row == ChunkGrid::ChunkSize - 1) edges |= 8U;
                        if (!rightInChunk || col + 1 == ChunkGrid::ChunkSize - 1) edges |= 2U;
                    }
                }
                const bool downInChunk = (row + 1 < ChunkGrid::ChunkSize);
                ParticleHandle downH = downInChunk
                    ? r.cells[(row + 1) * ChunkGrid::ChunkSize + col]
                    : layer.at(r.x + col, r.y + ChunkGrid::ChunkSize);
                if (auto* b = particles_.get(downH); b && b != a && std::abs(b->temperature - a->temperature) > deadband) {
                    const bool allowD = (diodeDir < 0) ||
                        (diodeDir == 2 && a->temperature > b->temperature) ||
                        (diodeDir == 3 && b->temperature > a->temperature);
                    if (allowD && exchangeHeat(*a, *b, t.stepInterval, ts)) {
                        chunkChanged = true;
                        if (row == 0) edges |= 4U;
                        if (col == 0) edges |= 1U;
                        if (col == ChunkGrid::ChunkSize - 1) edges |= 2U;
                        if (!downInChunk || row + 1 == ChunkGrid::ChunkSize - 1) edges |= 8U;
                    }
                }
            }
        }
        t.changed = chunkChanged;
        t.dirtyEdges = edges;
    };

    for (int c = 0; c < 4; ++c) {
        auto& bucket = colorBuckets[c];
        if (bucket.empty()) continue;
        if (bucket.size() >= 4) {
            threadPool().parallelFor(bucket.size(), [&](std::size_t, std::size_t b, std::size_t e) {
                for (std::size_t i = b; i < e; ++i) runSingleChunk(bucket[i]);
            });
        } else {
            for (auto& t : bucket) runSingleChunk(t);
        }
        for (auto& t : bucket) {
            if (t.changed) {
                changed = true;
                const int wx0 = t.r.x + t.layer->offset.x;
                const int wy0 = t.r.y + t.layer->offset.y;
                if (t.dirtyEdges & 16U) t.layer->markThermalDirty(t.r.x + 1, t.r.y + 1);
                if (t.dirtyEdges & 1U)  planetoid_.grid.markThermalDirty(wx0, wy0 + 1, t.owner);
                if (t.dirtyEdges & 2U)  planetoid_.grid.markThermalDirty(wx0 + ChunkGrid::ChunkSize - 1, wy0 + 1, t.owner);
                if (t.dirtyEdges & 4U)  planetoid_.grid.markThermalDirty(wx0 + 1, wy0, t.owner);
                if (t.dirtyEdges & 8U)  planetoid_.grid.markThermalDirty(wx0 + 1, wy0 + ChunkGrid::ChunkSize - 1, t.owner);
            } else {
                t.layer->setThermalQuiet(t.r.x, t.r.y, true);
            }
        }
    }

    // 2. Process any multi-layer overlap seam chunks single-threaded.
    for (auto& t : seamTasks) {
        ChunkGrid& layer = *t.layer;
        const ChunkGrid::Region& r = t.r;
        bool chunkChanged = false;
        for (int row = 0; row < ChunkGrid::ChunkSize; ++row) {
            for (auto bits = r.rows[row]; bits; bits &= bits - 1) {
                const int col = std::countr_zero(bits);
                const ParticleHandle h = r.cells[row * ChunkGrid::ChunkSize + col];
                auto* a = particles_.get(h);
                if (!a) continue;
                double ts = t.inChronite ? double(timeScaleAt(a->x(), a->y(), false)) : 1.0;
                int diodeDir = -1;
                if (t.inChronite && !vacuumFields_.empty()) {
                    const VacuumField* vf = nullptr;
                    const std::uint32_t vl = vacuumLawsAt(float(a->x()) + 0.5f, float(a->y()) + 0.5f, &vf);
                    if (vl & VacuumInvertedHeat) ts = -std::abs(ts);
                    if ((vl & VacuumHeatDiode) && vf) diodeDir = int(vf->heatDir);
                }
                if (a->material == Material::Calorite && a->temperature < 1600.0f) {
                    a->temperature = std::min(1600.0f, a->temperature + 4.0f * float(t.stepInterval) * float(std::abs(ts)));
                    chunkChanged = true;
                    planetoid_.grid.markThermalDirty(a->x(), a->y(), a->owner);
                } else if (a->material == Material::Brimstone) {
                    const int thState = a->aux1 & 3;
                    if (thState == 1 || thState == 2) {
                        const int tPct = (a->aux1 >> 2) & 0xFF;
                        const int rPct = (a->aux1 >> 10) & 0xFF;
                        const float effTarget = brimstoneTargetTemp_ * (tPct > 0 ? float(tPct) * 0.01f : 1.0f);
                        const float effRate = brimstoneHeatRate_ * (rPct > 0 ? float(rPct) * 0.01f : 1.0f);
                        if (a->temperature < effTarget) {
                            a->temperature = std::min(effTarget, a->temperature + effRate * float(t.stepInterval) * float(std::abs(ts)));
                            chunkChanged = true;
                            planetoid_.grid.markThermalDirty(a->x(), a->y(), a->owner);
                        }
                    } else if (thState == 3 && a->temperature > 450.0f) {
                        a->temperature = std::max(450.0f, a->temperature - 26.0f * float(t.stepInterval) * float(std::abs(ts)));
                        chunkChanged = true;
                        planetoid_.grid.markThermalDirty(a->x(), a->y(), a->owner);
                    }
                }
                const bool rightInChunk = (col + 1 < ChunkGrid::ChunkSize);
                ParticleHandle rightH = rightInChunk ? r.cells[row * ChunkGrid::ChunkSize + col + 1] : 0;
                const bool rightLocal = (rightH != 0);
                if (!rightH) rightH = planetoid_.grid.at(a->x() + 1, a->y());
                if (auto* b = particles_.get(rightH); b && b != a && std::abs(b->temperature - a->temperature) > deadband) {
                    const bool allowR = (diodeDir < 0) ||
                        (diodeDir == 0 && a->temperature > b->temperature) ||
                        (diodeDir == 1 && b->temperature > a->temperature);
                    if (allowR && exchangeHeat(*a, *b, t.stepInterval, ts)) {
                        chunkChanged = true;
                        if (col == 0 || row == 0 || row == ChunkGrid::ChunkSize - 1)
                            planetoid_.grid.markThermalDirty(a->x(), a->y(), a->owner);
                        if (!rightLocal || col + 1 == ChunkGrid::ChunkSize - 1)
                            planetoid_.grid.markThermalDirty(b->x(), b->y(), b->owner);
                    }
                }
                const bool downInChunk = (row + 1 < ChunkGrid::ChunkSize);
                ParticleHandle downH = downInChunk ? r.cells[(row + 1) * ChunkGrid::ChunkSize + col] : 0;
                const bool downLocal = (downH != 0);
                if (!downH) downH = planetoid_.grid.at(a->x(), a->y() + 1);
                if (auto* b = particles_.get(downH); b && b != a && std::abs(b->temperature - a->temperature) > deadband) {
                    if (exchangeHeat(*a, *b, t.stepInterval, ts)) {
                        chunkChanged = true;
                        if (row == 0 || col == 0 || col == ChunkGrid::ChunkSize - 1)
                            planetoid_.grid.markThermalDirty(a->x(), a->y(), a->owner);
                        if (!downLocal || row + 1 == ChunkGrid::ChunkSize - 1)
                            planetoid_.grid.markThermalDirty(b->x(), b->y(), b->owner);
                    }
                }
            }
        }
        if (chunkChanged) changed = true;
        else layer.setThermalQuiet(r.x, r.y, true);
    }
    if(changed) ++thermalRevision_;
}
// Material-specific logic runs once per tick, independently of movement sleep.
void Simulation::updatePhases() {
    const bool thermalDirty = (thermalRevision_ != lastPhaseRevision_);
    if (!thermalDirty && !hasLava_) return;
    const bool largeWorld = particleCount() > 25000;
    const bool hugeWorld = particleCount() > 120000;
    const int coolStep = hugeWorld ? ((!thermalDirty && hasLava_) ? 4 : 3)
        : (largeWorld ? ((!thermalDirty && hasLava_) ? 4 : 2) : 1);
    if (coolStep == 4 && (tickCount_ & 3U) != 0) return;
    if (coolStep == 3 && (tickCount_ % 3U) != 0) return;
    if (coolStep == 2 && (tickCount_ & 1U) != 0) return;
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
        if (p.compressed && (!isGasGiantGas(p.material) || p.temperature > 450.0f) && shouldDecompressGas(p)) {
            p.compressed = false;
            p.blockedTicks = 0;
            planetoid_.grid.layer(p.owner).disturb(p.local.x, p.local.y);
            planetoid_.grid.disturb(p.x(), p.y(), p.owner);
            ++visualRevision_;
        }
        const auto original = p.material;
        if (original == Material::Lava) foundLava = true;
        auto spec = table[static_cast<std::size_t>(materialId(original) + ThermalOffset)];
        if (!vacuumFields_.empty() && original != Material::VacuumSeed &&
            original != Material::Adamantite && original != Material::Grail &&
            original != Material::Chronite && original != Material::BlackHole &&
            original != Material::WhiteHole && original != Material::Strangelet) {
            const VacuumField* vf = nullptr;
            const std::uint32_t vl = vacuumLawsAt(p.x() + 0.5f, p.y() + 0.5f, &vf);
            if ((vl & VacuumScrambledPhases) && vf) {
                const std::uint32_t h = vf->seed ^ (static_cast<std::uint32_t>(materialId(original) + 128) * 2654435761U);
                const std::uint32_t mode = h % 10U;
                static constexpr Material meltPool[] = {
                    Material::Lava, Material::Soap, Material::Mercury, Material::Ethanol,
                    Material::Oil, Material::Water, Material::MoltenGlass, Material::MoltenGold
                };
                static constexpr Material freezePool[] = {
                    Material::Ice, Material::DryIce, Material::Salt, Material::Quartz,
                    Material::Gold, Material::Sand, Material::Glass
                };
                if (mode < 4U && !isGas(original)) {
                    // Wildly lowered melt/liquefaction point (-15..+15 C) into an exotic product!
                    spec.heatPoint = -15.0f + float((h >> 8) % 30U);
                    spec.heatInto = meltPool[(h >> 16) % std::size(meltPool)];
                } else if (mode < 7U && (isLiquid(original) || isGas(original))) {
                    // Wildly raised freeze/solidification point (+45..+140 C)!
                    spec.coolPoint = 45.0f + float((h >> 8) % 95U);
                    spec.coolInto = freezePool[(h >> 16) % std::size(freezePool)];
                }
            }
        }
        if (original != Material::Lava && p.temperature <= spec.heatPoint && p.temperature >= spec.coolPoint)
            continue;
        auto result = original;
        if (original == Material::Lava) {
            if (spec.heatInto != Material{} && p.temperature > spec.heatPoint) {
                result = spec.heatInto;
            } else {
                const auto origin = p.phaseOrigin == Material{} ? Material::Basalt : p.phaseOrigin;
                const float freeze = table[static_cast<std::size_t>(materialId(origin) + ThermalOffset)].heatPoint;
                if (p.temperature < freeze + 50) p.coolingTicks += coolStep;
                else p.coolingTicks = 0;
                if (p.temperature < freeze) result = p.coolingTicks < 25 ? Material::Obsidian : origin;
            }
        } else if (original == Material::Obsidian && p.temperature > spec.heatPoint) {
            result = ((rng_() % 100U) < 95U) ? Material::Lava : Material::MoltenGlass;
        } else if (original == Material::Brine && p.temperature > spec.heatPoint) {
            // Boiling Brine precipitates Salt crystals (~25% direct Salt, ~75% Steam).
            result = ((rng_() % 100U) < 25U) ? Material::Salt : Material::Steam;
        } else if (spec.heatInto != Material{} && p.temperature > spec.heatPoint) result = spec.heatInto;
        else if (spec.coolInto != Material{} && p.temperature < spec.coolPoint) result = spec.coolInto;
        if (result == original) continue;
        if (result == Material::Lava) {
            if (original == Material::Obsidian) p.phaseOrigin = Material::Basalt;
            else if (original != Material::GaseousRock) p.phaseOrigin = original;
            p.coolingTicks = 0; foundLava = true;
        } else if (original == Material::Lava && result != Material::GaseousRock) {
            p.phaseOrigin = {}; p.coolingTicks = 0;
        }
        p.material = result;
        p.compressed = false;
        if (isGas(result)) initGasState(p);
        p.motionX = p.motionY = 0;
        p.blockedTicks = 0;
        p.failedSurface = p.failedSort = 0;
        const ParticleHandle h = makeHandle(static_cast<std::uint32_t>(idx), p.generation);
        if (p.solidGroup != 0 && !isPowderMaterial(result)) detachFromSolidGroup(h, p);
        if (p.membraneId != 0 && p.membraneShell && result != original) detachFromMembrane(h, p);
        if (p.lifeId != 0 && result != original) detachFromOrganism(h, p);
        auto& layer = planetoid_.grid.layer(p.owner);
        layer.replace(p.local.x, p.local.y, h, result);
        planetoid_.grid.disturb(p.x(), p.y(), p.owner);
        if (isSolid(original) && !isSolid(result)) scheduleUnfused(h, p);
        if (!isGas(original) && isGas(result) && pressure_.sample(p.x(), p.y()).p < 8.0f)
            pressure_.addPressure(p.x(), p.y(), 0.35f);
        ++thermalRevision_;
    }
    hasLava_ = foundLava;
    lastPhaseRevision_ = thermalRevision_;
}

}
