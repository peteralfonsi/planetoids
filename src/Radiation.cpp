#include "Simulation.hpp"
#include <cmath>
#include <limits>
#include <numbers>

namespace sim {
namespace {
constexpr double hcOverK = 1.438776877e7; // nm K
constexpr double meanX = 2.701178; // pi^4 / (30 zeta(3)): mean photon energy / kT
std::uint64_t key(int x,int y) { return (std::uint64_t(std::uint32_t(x))<<32) | std::uint32_t(y); }
double capacity(const Particle& p) { return heatCapacity(p); }
}

bool Simulation::spawnPhoton(int x,int y,double vx,double vy,double wavelength,double weight) {
    if(!planetoid_.grid.inBounds(x,y) || photons_.size()>=MaxPhotonPixels ||
       !std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(wavelength) || !std::isfinite(weight) ||
       wavelength<=0 || weight<=0 || (vx==0 && vy==0)) return false;
    photonCells_.emplace(key(x,y),photons_.size());
    photons_.push_back({x+.5,y+.5,vx,vy,wavelength,weight,{float(x+.5),float(y+.5),radiationTick_},{}});
    return true;
}

const Photon* Simulation::photonAt(int x,int y) const {
    const auto it=photonCells_.find(key(x,y));
    return it==photonCells_.end() ? nullptr : &photons_[it->second];
}
std::size_t Simulation::photonCountAt(int x,int y) const { return photonCells_.count(key(x,y)); }
bool Simulation::erasePhotonAt(int x,int y) {
    const auto it=photonCells_.find(key(x,y));
    if(it==photonCells_.end()) return false;
    const std::size_t i=it->second, last=photons_.size()-1;
    photonCells_.erase(it);
    if(i!=last) {
        photons_[i]=std::move(photons_.back());
        const auto& q=photons_[i];
        auto [first,end]=photonCells_.equal_range(key(int(std::floor(q.x)),int(std::floor(q.y))));
        for(;first!=end;++first) if(first->second==last) { first->second=i; break; }
    }
    photons_.pop_back();
    return true;
}

void Simulation::emitRadiation() {
    if(!settings_.radiationEnabled || !settings_.radiationStrength || photons_.size()>=MaxPhotonPixels) return;
    std::uniform_real_distribution<double> uniform(0.,1.);
    const double sigma=settings_.radiationStrength*1e-19;
    const double referencePacketEnergy=settings_.packetEnergyMilli*.001;
    // Planck's photon-number spectrum is x^2/(exp(x)-1), x=hc/(lambda*k*T).
    // Expand 1/(exp(x)-1) as sum(exp(-n*x)); its components are gamma(3,1/n)
    // with weights proportional to 1/n^3. https://www.cv.nrao.edu/~sransom/web/Ch2.html
    static const auto cdf=[] { std::array<double,256> c{}; double sum=0;
        for(int i=1;i<=256;++i) { sum+=1.0/(double(i)*i*i); c[i-1]=sum; }
        for(auto& v:c) v/=sum; return c; }();
    const auto& handles=particles_.activeHandles();
    if(handles.empty()) return;
    // When the packet budget is tight, rotate the first emitter. A fixed
    // particle-pool order would repeatedly give one side the remaining slots.
    const std::size_t start=radiationRng_()%handles.size();
    for(std::size_t offset=0;offset<handles.size() && photons_.size()<MaxPhotonPixels;++offset) {
        const auto handle=handles[(start+offset)%handles.size()];
        auto* p=particles_.get(handle); if(!p) continue;
        if(p->material==Material::Bremsstrahlite && p->countdown==0) continue;
        const double kelvin=std::max(0.,double(p->temperature)-MinTemperature);
        if(kelvin<=0) continue;
        const double t2=kelvin*kelvin;
        // Mean energy per individual photon scales as T. Scaling a pixel's
        // mean energy as T^(3/2) therefore makes photons represented by that
        // pixel proportional to sqrt(T), before the one-pixel/tick limit.
        const double temperatureRatio=kelvin/RadiationReferenceKelvin;
        const double packetEnergy=referencePacketEnergy*temperatureRatio*std::sqrt(temperatureRatio);
        // Stefan-Boltzmann energy per cell per tick; sigma is an adjustable game unit.
        const double expected=sigma*t2*t2;
        const double chance=std::min(1.,expected/packetEnergy);
        if(chance<=0 || uniform(radiationRng_)>=chance) continue;
        Cell open[4]; int count=0;
        for(Cell d : {Cell{1,0},Cell{-1,0},Cell{0,1},Cell{0,-1}}) {
            const int x=p->x()+d.x,y=p->y()+d.y;
            if(planetoid_.grid.inBounds(x,y) && !planetoid_.grid.at(x,y)) open[count++]=d;
        }
        if(!count) continue;
        const Cell d=open[radiationRng_()%count];
        const double angle=std::atan2(double(d.y),double(d.x))+(uniform(radiationRng_)-.5)*std::numbers::pi;
        const double u=uniform(radiationRng_);
        const int n=int(std::lower_bound(cdf.begin(),cdf.end(),u)-cdf.begin())+1;
        double x=0;
        for(int j=0;j<3;++j) x-=std::log(std::max(uniform(radiationRng_),1e-15));
        x/=n;
        const double wavelength=hcOverK/(kelvin*x);
        const double individual=PhotonEnergyWavelength/wavelength;
        // Choose packet weight from the mean photon energy, not the sampled
        // wavelength. This preserves both the number spectrum and E = k/lambda.
        const double meanEnergy=PhotonEnergyWavelength*meanX*kelvin/hcOverK;
        double weight=(expected/chance)/meanEnergy;
        const double available=capacity(*p)*kelvin;
        weight=std::min(weight,available/individual);
        const double energy=weight*individual;
        // Account for the representable float temperature change, so rounding
        // cannot create photon energy when a very small change rounds away.
        const float cooled=float(double(p->temperature)-energy/capacity(*p));
        weight=(double(p->temperature)-cooled)*capacity(*p)/individual;
        if(weight>0 && spawnPhoton(p->x()+d.x,p->y()+d.y,std::cos(angle)*settings_.photonSpeed,
                                   std::sin(angle)*settings_.photonSpeed,wavelength,weight)) {
            setTemperature(p->x(),p->y(),cooled);
            if(p->material==Material::Bremsstrahlite) consumeEmission(handle);
        }
    }
}

void Simulation::consumeEmission(ParticleHandle h) {
    auto* p=particles_.get(h);
    if(!p || p->countdown<=0) return;
    if(--p->countdown==0) {
        // Invalidate the local render cache even if the chunk sleeps.
        planetoid_.grid.layer(p->owner).replace(p->local.x,p->local.y,h,p->material);
        ++visualRevision_;
    }
}

void Simulation::emitRadioactive() {
    if(radioactiveHandles_.empty()) return;
    std::uniform_real_distribution<double> unit(0.,1.);
    bool prune=false;
    for(auto h:radioactiveHandles_) {
        auto* p=particles_.get(h);
        if(!p || p->material!=Material::Bremsstrahlite || p->countdown<=0) { prune=true; continue; }
        if(p->aux0>0 && --p->aux0>0) continue;
        // Uniform in log wavelength: equal wavelength ratios have equal
        // probabilities. The gamma-ray endpoint is the chosen finite cutoff.
        const double wavelength=std::exp(std::log(.005)+unit(radiationRng_)*std::log(380./.005));
        const double angle=unit(radiationRng_)*2*std::numbers::pi;
        // UV carries eight times the configured base packet count.
        const double weight=bremsstrahliteWeight_*(wavelength>=10. && wavelength<380. ? 8. : 1.);
        if(spawnPhoton(p->x(),p->y(),std::cos(angle)*settings_.photonSpeed,
                       std::sin(angle)*settings_.photonSpeed,wavelength,weight)) {
            consumeEmission(h);
            if(p->countdown==0) prune=true;
            else p->aux0=std::uniform_int_distribution<int>(40,120)(radiationRng_);
        }
        // If the photon limit is full, retain the due event and retry.
    }
    // Keep deleted handles from accumulating across repeated painting/erasing.
    if(prune)
        std::erase_if(radioactiveHandles_,[&](auto h) {
            const auto* p=particles_.get(h);
            return !p || p->material!=Material::Bremsstrahlite || p->countdown<=0;
        });
}

void Simulation::advanceRadiation() {
    ++radiationTick_;
    emitRadioactive();
    emitRadiation();
    photonCells_.clear();
    std::uniform_real_distribution<double> uniform(0.,1.);
    for(std::size_t i=0;i<photons_.size();) {
        auto& p=photons_[i];
        const double ox=p.x,oy=p.y;
        int x=int(std::floor(ox)),y=int(std::floor(oy));
        const int sx=(p.vx>0)-(p.vx<0),sy=(p.vy>0)-(p.vy<0);
        const double inf=std::numeric_limits<double>::infinity();
        double tx=sx ? ((sx>0 ? x+1-ox : ox-x)/std::abs(p.vx)) : inf;
        double ty=sy ? ((sy>0 ? y+1-oy : oy-y)/std::abs(p.vy)) : inf;
        const double dx=sx ? 1/std::abs(p.vx) : inf,dy=sy ? 1/std::abs(p.vy) : inf;
        bool removed=false,stopped=false;
        while(std::min(tx,ty)<=1.) {
            const double t=std::min(tx,ty);
            if(tx<=t) { x+=sx; tx+=dx; }
            if(ty<=t) { y+=sy; ty+=dy; }
            if(!planetoid_.grid.inBounds(x,y)) { removed=true; break; }
            auto* matter=particles_.get(planetoid_.grid.at(x,y));
            if(!matter) continue;
            const auto optics=opticalProperties(matter->material);
            const double draw=uniform(radiationRng_);
            if(draw<optics.transmission) continue;
            if(draw<optics.transmission+optics.scattering) {
                const double speed=std::hypot(p.vx,p.vy),angle=uniform(radiationRng_)*2*std::numbers::pi;
                p.x=x+.5; p.y=y+.5;
                p.trail.push_back({float(p.x),float(p.y),radiationTick_});
                p.vx=speed*std::cos(angle); p.vy=speed*std::sin(angle);
                stopped=true; break;
            }
            // Cryolite absorbs photons without warming, just as it discards
            // conductive and impact heat.
            if(matter->material==Material::Cryolite) { removed=true; break; }
            const double heatCapacity=capacity(*matter);
            const double initialEnergy=p.energy();
            const float before=matter->temperature;
            const double room=heatCapacity*(MaxTemperature-before);
            const double requested=std::min(initialEnergy,std::max(0.,room));
            float after=float(double(before)+requested/heatCapacity);
            // Temperature is stored as float: round down if necessary so the
            // actual increase never exceeds the energy carried by the photon.
            if((double(after)-before)*heatCapacity>requested)
                after=std::nextafter(after,before);
            const double absorbed=std::max(0.,(double(after)-before)*heatCapacity);
            if(absorbed>0) setTemperature(x,y,after);
            const double remaining=std::max(0.,initialEnergy-absorbed);
            // A fully absorbed bundle can leave a sub-ULP rounding residue;
            // do not turn that numerical residue into an immortal photon.
            const double temperatureQuantum=(double(std::nextafter(after,MaxTemperature))-after)*heatCapacity;
            if(remaining<=initialEnergy*1e-12 || (requested>=initialEnergy && absorbed>0 && remaining<=temperatureQuantum)) {
                removed=true; break;
            }
            // Absorb only the fraction that fits. The other packets keep
            // travelling in the same direction, including through later cells
            // this tick. Reversing them at each saturated pixel trapped them.
            p.weight*=remaining/initialEnergy;
            continue;
        }
        if(removed) {
            if(i+1<photons_.size()) photons_[i]=std::move(photons_.back());
            photons_.pop_back();
        } else {
            if(!stopped) { p.x=ox+p.vx; p.y=oy+p.vy; }
            while(!p.trail.empty() && p.trail.front().tick+120<radiationTick_) {
                p.trailStart=p.trail.front(); p.trail.erase(p.trail.begin());
            }
            ++i;
        }
    }
    for(std::size_t i=0;i<photons_.size();++i)
        photonCells_.emplace(key(int(std::floor(photons_[i].x)),int(std::floor(photons_[i].y))),i);
}
}
