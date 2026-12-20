#include "Simulation.hpp"
#include <cmath>
#include <limits>
#include <numbers>

namespace sim {
namespace {
constexpr double hcOverK = 1.438776877e7; // nm K
constexpr double meanX = 2.701178; // pi^4 / (30 zeta(3)): mean photon energy / kT
double capacity(const Particle& p) { return heatCapacity(p); }
}

bool Simulation::spawnPhoton(int x,int y,double vx,double vy,double wavelength,double weight) {
    if(!planetoid_.grid.inBounds(x,y) || photons_.size()>=MaxPhotonPixels ||
       !std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(wavelength) || !std::isfinite(weight) ||
       wavelength<=0 || weight<=0 || (vx==0 && vy==0)) return false;
    photons_.push_back({x+.5,y+.5,vx,vy,wavelength,weight,{float(x+.5),float(y+.5),radiationTick_},{}});
    return true;
}

const Photon* Simulation::photonAt(int x,int y) const {
    for(const auto& p:photons_)
        if(int(std::floor(p.x))==x && int(std::floor(p.y))==y) return &p;
    return nullptr;
}
std::size_t Simulation::photonCountAt(int x,int y) const {
    std::size_t n=0;
    for(const auto& p:photons_)
        if(int(std::floor(p.x))==x && int(std::floor(p.y))==y) ++n;
    return n;
}
bool Simulation::erasePhotonAt(int x,int y) {
    for(std::size_t i=0;i<photons_.size();++i) {
        if(int(std::floor(photons_[i].x))!=x || int(std::floor(photons_[i].y))!=y) continue;
        if(i+1<photons_.size()) photons_[i]=std::move(photons_.back());
        photons_.pop_back();
        return true;
    }
    return false;
}

void Simulation::emitRadiation() {
    if(!settings_.radiationEnabled || !settings_.radiationStrength || photons_.size()>=MaxPhotonPixels) return;
    const bool allowEmitBatch = particleCount() > 10000 && planetoid_.grid.width() >= 1024 && planetoid_.grid.height() >= 1024;
    const int emitInterval = !allowEmitBatch ? 1 : (photons_.size() > 200000 ? 4 : (photons_.size() > 100000 ? 2 : 1));
    if (emitInterval > 1 && (radiationTick_ % static_cast<std::uint64_t>(emitInterval)) != 0) return;
    const double emitScale = double(emitInterval);
    auto nextUnit = [&]() -> double {
        return (double(radiationRng_()) + 0.5) * (1.0 / 4294967296.0);
    };
    const double sigma=settings_.radiationStrength*1e-19;
    const double referencePacketEnergy=settings_.packetEnergyMilli*.001;
    const double chanceScale=sigma/(referencePacketEnergy*std::pow(1.0/RadiationReferenceKelvin,1.5));
    const double kelvin20=double(AmbientTemperature)-MinTemperature;
    const double chance20=std::min(1.,chanceScale*kelvin20*kelvin20*std::sqrt(kelvin20));
    const double kelvinFull = chanceScale > 0. ? std::pow(1.0 / chanceScale, 0.4) : 1e30;
    // Precomputed 4096-entry exact inverse-CDF quantile table for Planck's
    // photon-number spectrum p(x) ~ x^2 / (exp(x) - 1), x = hc / (lambda*k*T).
    // Sampling x is a single O(1) table lookup instead of binary search + 3 logs.
    static const auto kPlanckX = [] {
        constexpr int TableN = 4096;
        constexpr int Steps = 65536;
        constexpr double xMin = 0.005, xMax = 32.0;
        const double dx = (xMax - xMin) / Steps;
        std::vector<double> cum(Steps + 1, 0.0);
        for (int i = 0; i < Steps; ++i) {
            const double x = xMin + (i + 0.5) * dx;
            const double pdf = (x * x) / std::expm1(x);
            cum[i + 1] = cum[i] + pdf * dx;
        }
        const double total = cum.back();
        std::array<double, TableN> table{};
        int pos = 0;
        for (int k = 0; k < TableN; ++k) {
            const double target = ((k + 0.5) / TableN) * total;
            while (pos + 1 < Steps && cum[pos + 1] < target) ++pos;
            const double seg = cum[pos + 1] - cum[pos];
            const double frac = seg > 0.0 ? (target - cum[pos]) / seg : 0.0;
            table[k] = xMin + (pos + frac) * dx;
        }
        return table;
    }();
    static const auto kUnitRad = [] {
        constexpr int N = 1024;
        std::array<std::pair<double, double>, N> t{};
        for (int i = 0; i < N; ++i) {
            const double a = (2.0 * std::numbers::pi * i) / N;
            t[i] = {std::cos(a), std::sin(a)};
        }
        return t;
    }();

    struct ChunkEntry {
        ChunkGrid* layer;
        ChunkGrid::Region region;
    };
    thread_local std::vector<ChunkEntry> entries;
    entries.clear();
    auto collect = [&](ChunkGrid& layer) {
        if (!layer.occupiedCount()) return;
        layer.regions([&](const ChunkGrid::Region& r) {
            if (r.count) entries.push_back({&layer, r});
        });
    };
    collect(planetoid_.grid.free);
    for (auto& g : field().grids) collect(*g.local);
    if (entries.empty()) return;

    // When the packet budget is tight, rotate the first chunk. A fixed
    // order would repeatedly give one side the remaining slots.
    const int gasEmitStride = (gasCountCache_ > 28000) ? 3 : ((gasCountCache_ > 12000) ? 2 : 1);
    const bool anyChronite = hasChronite();
    const std::size_t startChunk = radiationRng_() % entries.size();
    for (std::size_t ci = 0; ci < entries.size() && photons_.size() < MaxPhotonPixels; ++ci) {
        const auto& entry = entries[(startChunk + ci) % entries.size()];
        ChunkGrid& layer = *entry.layer;
        const ChunkGrid::Region& r = entry.region;
        bool chunkInChronite = false;
        if (anyChronite) {
            const int wx0 = r.x + layer.offset.x, wy0 = r.y + layer.offset.y;
            const int wx1 = wx0 + ChunkGrid::ChunkSize - 1, wy1 = wy0 + ChunkGrid::ChunkSize - 1;
            for (const auto& f : chroniteFields_) {
                const int cx = std::clamp(f.x, wx0, wx1);
                const int cy = std::clamp(f.y, wy0, wy1);
                const int dx = f.x - cx, dy = f.y - cy;
                if (dx * dx + dy * dy <= f.radius * f.radius) {
                    chunkInChronite = true;
                    break;
                }
            }
        }
        const bool gasFree = (r.gasCount == 0);
        const bool allGas = (r.gasCount == r.count);
        const bool coldStride = allowEmitBatch && !r.hotThermal && !chunkInChronite;
        const std::size_t coldPeriod = (particleCount() > 120000) ? 32U : 16U;
        if (coldStride) {
            if (((ci + tickCount_) & (coldPeriod - 1U)) != 0) continue;
        } else if (allGas && gasEmitStride > 1 && !chunkInChronite) {
            if (((ci + tickCount_) % static_cast<std::size_t>(gasEmitStride)) != 0) continue;
        }
        const double chunkScale = emitScale * (coldStride ? double(coldPeriod) : ((allGas && gasEmitStride > 1 && !chunkInChronite) ? double(gasEmitStride) : 1.0));
        bool sawHot = false;
        for (int row = 0; row < ChunkGrid::ChunkSize && photons_.size() < MaxPhotonPixels; ++row) {
            const std::uint64_t m = r.rows[row];
            if (!m) continue;
            std::uint64_t candidates = m;
            const bool interiorRow = (row > 0 && row < ChunkGrid::ChunkSize - 1);
            if (gasFree && interiorRow) {
                const std::uint64_t enclosed = m & r.rows[row - 1] & r.rows[row + 1]
                    & (m << 1) & (m >> 1) & 0x7FFFFFFFFFFFFFFEULL;
                candidates = m & ~enclosed;
            }
            for (auto bits = candidates; bits && photons_.size() < MaxPhotonPixels; bits &= bits - 1) {
                const int col = std::countr_zero(bits);
                const bool border = !interiorRow || col == 0 || col == ChunkGrid::ChunkSize - 1;
                if (!allGas && (!gasFree || border) && layer.cardinallyEnclosed(r.x + col, r.y + row)) continue;
                const ParticleHandle handle = r.cells[row * ChunkGrid::ChunkSize + col];
                auto* p = particles_.get(handle);
                if (!p) continue;
                if (p->material == Material::Bremsstrahlite && p->countdown == 0) continue;
                if (p->temperature > 150.0f || p->material == Material::Bremsstrahlite) sawHot = true;
                const double ts = chunkInChronite ? double(timeScaleAt(p->x(), p->y())) : 1.0;
                const double localScale = chunkScale * ts;
                // Keep cool-to-warm objects at full photon frequency up to 500x so cooling/freezing
                // is smooth; above 500x (multipliers in the thousands), gently consolidate into
                // slightly higher-weight packets to avoid photon floods on large atmospheres.
                const double chanceMult = (ts <= 500.0) ? ts : 500.0 * std::sqrt(ts / 500.0);
                const double chanceLocalScale = chunkScale * chanceMult;
                double chance = 0.0;
                double kelvin = 0.0;
                if (p->temperature == AmbientTemperature) {
                    chance = std::min(1.0, chance20 * chanceLocalScale);
                    kelvin = kelvin20;
                } else {
                    kelvin = std::max(0., double(p->temperature) - MinTemperature);
                    if (kelvin <= 0.) continue;
                    chance = (kelvin >= kelvinFull && chanceLocalScale >= 1.0) ? 1.0
                        : std::min(1., chanceScale * chanceLocalScale * kelvin * kelvin * std::sqrt(kelvin));
                }
                const double cap = capacity(*p);
                const double t2 = kelvin * kelvin;
                const double available = cap * kelvin;
                double expected = sigma * t2 * t2 * localScale;
                // For large time multipliers on hot pixels, integrate the exact
                // Stefan-Boltzmann ODE C*dT/dt = -sigma*T^4 so energy never overshoots.
                if (localScale > 1.0 && expected > 0.02 * available) {
                    const double tNext = std::cbrt(1.0 / (1.0 / (t2 * kelvin) + 3.0 * sigma * localScale / cap));
                    expected = cap * std::max(0.0, kelvin - tNext);
                }
                // Ensure chance is high enough that emitted packet energy (expected/chance)
                // never gets truncated by the pixel's available thermal energy.
                if (ts > 1.0 && available > 0.0) {
                    chance = std::max(chance, std::min(1.0, expected / (0.25 * available)));
                }
                if (chance <= 0. || (chance < 1.0 && nextUnit() >= chance)) continue;
                Cell open[4]; int count = 0;
                const int px = p->x(), py = p->y();
                if (allGas && planetoid_.grid.free.occupiedCount() == 0 && field().grids.size() <= 1) {
                    for (Cell d : {Cell{1,0},Cell{-1,0},Cell{0,1},Cell{0,-1}}) {
                        if (planetoid_.grid.inBounds(px + d.x, py + d.y)) open[count++] = d;
                    }
                } else {
                    for (Cell d : {Cell{1,0},Cell{-1,0},Cell{0,1},Cell{0,-1}}) {
                        const int x = px + d.x, y = py + d.y;
                        if (!planetoid_.grid.inBounds(x, y)) continue;
                        const auto nh = planetoid_.grid.at(x, y);
                        if (!nh || isFreeGas(*particles_.get(nh))) open[count++] = d;
                    }
                }
                if (!count) continue;
                const Cell d = open[radiationRng_() % count];
                const int baseQuarter = (d.x > 0) ? 0 : (d.y > 0 ? 256 : (d.x < 0 ? 512 : 768));
                const std::uint32_t rBits = radiationRng_();
                const int angleIdx = (baseQuarter + int(rBits & 511U) - 256) & 1023;
                const auto [dirCos, dirSin] = kUnitRad[angleIdx];
                const double x = kPlanckX[(rBits >> 9) & 4095U];
                const double wavelength = hcOverK / (kelvin * x);
                const double individual = PhotonEnergyWavelength / wavelength;
                // Choose packet weight from the mean photon energy, not the sampled
                // wavelength. This preserves both the number spectrum and E = k/lambda.
                const double meanEnergy = PhotonEnergyWavelength * meanX * kelvin / hcOverK;
                double weight = (expected / chance) / meanEnergy;
                weight = std::min(weight, available / individual);
                const double energy = weight * individual;
                // Account for the representable float temperature change, so rounding
                // cannot create photon energy when a very small change rounds away.
                const float cooled = float(double(p->temperature) - energy / cap);
                weight = (double(p->temperature) - cooled) * cap / individual;
                if (weight > 0 && spawnPhoton(px + d.x, py + d.y, dirCos * settings_.photonSpeed,
                                              dirSin * settings_.photonSpeed, wavelength, weight)) {
                    p->temperature = cooled;
                    ++thermalRevision_;
                    thermalActive_ = true;
                    planetoid_.grid.markThermalDirty(px, py, p->owner);
                    if (p->material == Material::Bremsstrahlite) consumeEmission(handle);
                }
            }
        }
        if (allowEmitBatch && r.hotThermal && !sawHot && photons_.size() < MaxPhotonPixels)
            layer.setHotThermal(r.x, r.y, false);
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
    auto nextUnit = [&]() -> double {
        return double(radiationRng_()) * (1.0 / 4294967296.0);
    };
    const int worldW = planetoid_.grid.width(), worldH = planetoid_.grid.height();
    const bool hasFree = planetoid_.grid.free.occupiedCount() != 0;
    const auto& grids = planetoid_.field.grids;
    const bool oneGrid = grids.size() == 1;
    const bool noGrids = grids.empty();
    const ChunkGrid* g0Local = oneGrid ? grids[0].local.get() : nullptr;
    const Cell g0Off = oneGrid ? g0Local->offset : Cell{};
    ChunkGrid::Cursor freeCur{}, g0Cur{};
    auto fastAt = [&](int qx, int qy) -> ParticleHandle {
        if (hasFree) {
            if (auto h = freeCur.at(planetoid_.grid.free, qx, qy)) return h;
        }
        if (noGrids) return 0;
        if (oneGrid) return g0Cur.at(*g0Local, qx - g0Off.x, qy - g0Off.y);
        return planetoid_.grid.at(qx, qy);
    };
    // For huge photon populations in large worlds (>30k live photons & >10k
    // particles), advance photons in alternating batches at scaled step size
    // (exact same speed, DDA traversal, and energy conservation).
    const bool allowBatch = particleCount() > 10000 && worldW >= 1024 && worldH >= 1024;
    const std::size_t batchDiv = !allowBatch ? 1U
        : (photons_.size() > 70000 ? 5U
        : (photons_.size() > 55000 ? 4U
        : (photons_.size() > 40000 ? 3U : (photons_.size() > 25000 ? 2U : 1U))));
    const double stepMult = double(batchDiv);
    const std::size_t batchParity = static_cast<std::size_t>(radiationTick_ % batchDiv);
    for(std::size_t i = batchParity; i < photons_.size(); ) {
        auto& p=photons_[i];
        const double ox=p.x,oy=p.y;
        const double stepVx=p.vx*stepMult, stepVy=p.vy*stepMult;
        const double nx=ox+stepVx,ny=oy+stepVy;
        int x=int(std::floor(ox)),y=int(std::floor(oy));
        const int ix1=int(std::floor(nx)),iy1=int(std::floor(ny));
        // Vacuum fast-path: if the photon's entire segment stays inside
        // empty 64x64 chunks, skip the per-cell DDA raymarch completely.
        const bool inBoundsEnd = (ix1 >= 0 && ix1 < worldW && iy1 >= 0 && iy1 < worldH);
        const bool sameBucketX = (x >> 6) == (ix1 >> 6);
        const bool sameBucketY = (y >> 6) == (iy1 >> 6);
        const bool freeEmptyHere = inBoundsEnd && (!hasFree ||
            ((sameBucketX || sameBucketY) &&
             !planetoid_.grid.free.chunkOccupied(x, y) &&
             ((sameBucketX && sameBucketY) || !planetoid_.grid.free.chunkOccupied(ix1, iy1))));
        bool vacuumFast = false;
        if (inBoundsEnd) {
            if ((sameBucketX || sameBucketY) &&
                planetoid_.grid.bucketEmpty(x, y) &&
                ((sameBucketX && sameBucketY) || planetoid_.grid.bucketEmpty(ix1, iy1))) {
                vacuumFast = true;
            } else if (oneGrid && freeEmptyHere) {
                const int lx0 = x - g0Off.x, ly0 = y - g0Off.y;
                const int lx1 = ix1 - g0Off.x, ly1 = iy1 - g0Off.y;
                if (((lx0 >> 6) == (lx1 >> 6) || (ly0 >> 6) == (ly1 >> 6)) &&
                    !g0Local->chunkOccupied(lx0, ly0) && !g0Local->chunkOccupied(lx1, ly1)) {
                    vacuumFast = true;
                }
            }
        }
        if (vacuumFast) {
            p.x = nx; p.y = ny;
            while(!p.trail.empty() && p.trail.front().tick+120<radiationTick_) {
                p.trailStart=p.trail.front(); p.trail.erase(p.trail.begin());
            }
            i += batchDiv;
            continue;
        }
        const int sx=(stepVx>0)-(stepVx<0),sy=(stepVy>0)-(stepVy<0);
        const double inf=std::numeric_limits<double>::infinity();
        double tx=sx ? ((sx>0 ? x+1-ox : ox-x)/std::abs(stepVx)) : inf;
        double ty=sy ? ((sy>0 ? y+1-oy : oy-y)/std::abs(stepVy)) : inf;
        const double dx=sx ? 1/std::abs(stepVx) : inf,dy=sy ? 1/std::abs(stepVy) : inf;
        bool removed=false,stopped=false;
        const bool sameG0Chunk = oneGrid && freeEmptyHere &&
            ((x - g0Off.x) >> 6) == ((ix1 - g0Off.x) >> 6) &&
            ((y - g0Off.y) >> 6) == ((iy1 - g0Off.y) >> 6);
        const std::uint64_t* fastRows = sameG0Chunk ? g0Local->chunkRows(x - g0Off.x, y - g0Off.y) : nullptr;
        const ParticleHandle* fastCells = fastRows ? g0Local->chunkCells(x - g0Off.x, y - g0Off.y) : nullptr;
        while(std::min(tx,ty)<=1.) {
            const double t=std::min(tx,ty);
            if(tx<=t) { x+=sx; tx+=dx; }
            if(ty<=t) { y+=sy; ty+=dy; }
            ParticleHandle mh = 0;
            if (fastRows) {
                const int lx = (x - g0Off.x) & 63, ly = (y - g0Off.y) & 63;
                if (!(fastRows[ly] & (1ULL << lx))) continue;
                mh = fastCells[(ly << 6) | lx];
            } else {
                if(x < 0 || x >= worldW || y < 0 || y >= worldH) { removed=true; break; }
                mh = fastAt(x, y);
            }
            if(!mh) continue;
            auto* matter=particles_.get(mh);
            if(!matter) continue;
            // Directional specular reflection for Mirror pixels using local 5x5 surface normal.
            if (matter->material == Material::Mirror && nextUnit() < 0.98) {
                double nxSum = 0.0, nySum = 0.0;
                for (int ndy = -2; ndy <= 2; ++ndy) {
                    for (int ndx = -2; ndx <= 2; ++ndx) {
                        if (ndx == 0 && ndy == 0) continue;
                        const int qx = x + ndx, qy = y + ndy;
                        if (qx < 0 || qx >= worldW || qy < 0 || qy >= worldH) continue;
                        const ParticleHandle nh = fastAt(qx, qy);
                        if (!nh) continue;
                        const auto* nq = particles_.get(nh);
                        if (nq && !isFreeGas(*nq)) {
                            nxSum -= double(ndx);
                            nySum -= double(ndy);
                        }
                    }
                }
                double nLen = std::hypot(nxSum, nySum);
                double normX = 0.0, normY = 0.0;
                if (nLen > 0.25) {
                    normX = nxSum / nLen;
                    normY = nySum / nLen;
                } else {
                    // Fallback to incoming DDA face normal if isolated 1-px mirror
                    normX = (tx - dx >= ty - dy) ? double(-sx) : 0.0;
                    normY = (tx - dx <  ty - dy) ? double(-sy) : 0.0;
                    if (normX == 0.0 && normY == 0.0) { normX = -p.vx; normY = -p.vy; }
                    const double fl = std::max(1e-6, std::hypot(normX, normY));
                    normX /= fl; normY /= fl;
                }
                const double vDotN = p.vx * normX + p.vy * normY;
                if (vDotN > 0.0) { normX = -normX; normY = -normY; }
                const double dot = p.vx * normX + p.vy * normY;
                p.vx = p.vx - 2.0 * dot * normX;
                p.vy = p.vy - 2.0 * dot * normY;
                p.x = (x + 0.5) + normX * 1.15;
                p.y = (y + 0.5) + normY * 1.15;
                p.trail.push_back({float(p.x), float(p.y), radiationTick_});
                stopped = true;
                break;
            }
            // Tunable Phosphor: absorbs photons lower-energy than its configured wavelength
            // (p.wavelength > emitWl) and immediately emits a photon at emitWl with emitWeight
            // once enough energy has accumulated!
            if (matter->material == Material::Phosphor) {
                const double emitWl = matter->aux0 > 0 ? double(matter->aux0) : phosphorWavelength_;
                const double emitWeight = matter->aux1 > 0 ? double(matter->aux1) : phosphorWeight_;
                if (p.wavelength > emitWl) {
                    double& stored = phosphorEnergy_[mh];
                    stored += p.weight * (PhotonEnergyWavelength / p.wavelength);
                    const double needed = emitWeight * (PhotonEnergyWavelength / emitWl);
                    int emitted = 0;
                    while (stored >= needed && emitted < 4 && photons_.size() < MaxPhotonPixels) {
                        Cell open[4]; int oc = 0;
                        for (Cell d : {Cell{1,0}, Cell{-1,0}, Cell{0,1}, Cell{0,-1}}) {
                            const int ex = x + d.x, ey = y + d.y;
                            if (ex < 0 || ex >= worldW || ey < 0 || ey >= worldH) continue;
                            const ParticleHandle eh = fastAt(ex, ey);
                            if (!eh || (particles_.get(eh) && isFreeGas(*particles_.get(eh)))) open[oc++] = d;
                        }
                        const Cell d = oc > 0 ? open[radiationRng_() % oc] : Cell{0, -1};
                        const double baseA = std::atan2(double(d.y), double(d.x));
                        const double ang = baseA + (nextUnit() - 0.5) * std::numbers::pi;
                        if (spawnPhoton(x + d.x, y + d.y,
                                        std::cos(ang) * settings_.photonSpeed,
                                        std::sin(ang) * settings_.photonSpeed,
                                        emitWl, emitWeight)) {
                            stored -= needed;
                            ++emitted;
                        } else {
                            break;
                        }
                    }
                    if (stored < 1e-12) phosphorEnergy_.erase(mh);
                    removed = true;
                    break;
                }
            }
            const auto optics=opticalProperties(matter->material);
            if (optics.transmission > 0.0f || optics.scattering > 0.0f) {
                const double draw=nextUnit();
                if(draw<optics.transmission) continue;
                if(draw<optics.transmission+optics.scattering) {
                    const double speed=std::hypot(p.vx,p.vy),angle=nextUnit()*2*std::numbers::pi;
                    p.x=x+.5; p.y=y+.5;
                    p.trail.push_back({float(p.x),float(p.y),radiationTick_});
                    p.vx=speed*std::cos(angle); p.vy=speed*std::sin(angle);
                    stopped=true; break;
                }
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
            if(absorbed>0) {
                matter->temperature = after;
                ++thermalRevision_;
                thermalActive_ = true;
                planetoid_.grid.markThermalDirty(x, y, matter->owner);
                if (after > 150.0f) {
                    auto& l = planetoid_.grid.layer(matter->owner);
                    l.setHotThermal(matter->local.x, matter->local.y, true);
                }
            }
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
            if(!stopped) { p.x=nx; p.y=ny; }
            while(!p.trail.empty() && p.trail.front().tick+120<radiationTick_) {
                p.trailStart=p.trail.front(); p.trail.erase(p.trail.begin());
            }
            i += batchDiv;
        }
    }
}
}
