#include "Simulation.hpp"
#include "ThreadPool.hpp"
#include <array>
#include <cmath>
#include <limits>
#include <numbers>
#include <unordered_set>

namespace sim {
namespace {
constexpr double hcOverK = 1.438776877e7; // nm K
constexpr double meanX = 2.701178; // pi^4 / (30 zeta(3)): mean photon energy / kT
double capacity(const Particle& p) { return heatCapacity(p); }

struct SlowPhotonItem {
    std::uint32_t idx;
    int forcedX; // >= 0 when runVacuumSlice already rolled past transmission at (forcedX, forcedY)
    int forcedY;
};

// Read-only parallel slice used when >=2k photons are in flight to advance
// pure-vacuum and transparent-gas-cloud photons on the shared ThreadPool.
void runVacuumSlice(Photon* photons, const std::int16_t* ownerData,
                    const ChunkGrid* freeLayer, const std::vector<GravityGrid>* gridsPtr,
                    int cols, float fWorldW, float fWorldH, std::size_t begin, std::size_t end,
                    std::uint64_t rngSeed, std::vector<SlowPhotonItem>& outSlow) {
    outSlow.clear();
    const auto& grids = *gridsPtr;
    std::uint64_t rngState = rngSeed;
    auto laneUnit = [&]() -> float {
        rngState += 0x9E3779B97F4A7C15ULL;
        std::uint64_t z = rngState;
        z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
        z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
        return float((z ^ (z >> 31)) >> 40) * (1.0f / 16777216.0f);
    };
    for (std::size_t i = begin; i < end; ++i) {
        auto& p = photons[i];
        const float ox = p.x, oy = p.y;
        const float nx = ox + p.vx, ny = oy + p.vy;
        int forcedX = -1, forcedY = -1;
        if (nx >= 0.0f && nx < fWorldW && ny >= 0.0f && ny < fWorldH &&
            ox >= 0.0f && ox < fWorldW && oy >= 0.0f && oy < fWorldH && !p.hasTrail) {
            const int x0 = int(ox), y0 = int(oy);
            const int ix1 = int(nx), iy1 = int(ny);
            const int bx0 = x0 >> 6, by0 = y0 >> 6;
            const int bx1 = ix1 >> 6, by1 = iy1 >> 6;
            const std::int16_t o0 = ownerData[by0 * cols + bx0];
            const std::int16_t o1 = (bx0 == bx1 && by0 == by1) ? o0 : ownerData[by1 * cols + bx1];
            if (o0 == 0 && o1 == 0) {
                p.x = nx;
                p.y = ny;
                continue;
            }
            // Read-only single-chunk ray check: advance photons flying through empty cells AND
            // transparent gas clouds (GaseousRock, GaseousIron, O2, N2, etc.) in parallel across all cores!
            if (o0 == o1 && o0 != -2) {
                const ChunkGrid* lay = (o0 == -1) ? freeLayer : grids[o0 - 1].local.get();
                const int lx0 = x0 - lay->offset.x, ly0 = y0 - lay->offset.y;
                const int lx1 = ix1 - lay->offset.x, ly1 = iy1 - lay->offset.y;
                if ((lx0 >> 6) == (lx1 >> 6) && (ly0 >> 6) == (ly1 >> 6)) {
                    const std::uint64_t* rows = lay->chunkRows(lx0, ly0);
                    if (!rows) {
                        p.x = nx;
                        p.y = ny;
                        continue;
                    }
                    const Material* mats = (!p.isNeutron) ? lay->chunkMaterials(lx0, ly0) : nullptr;
                    const int chunkOriginX = (lx0 & ~63) + lay->offset.x;
                    const int chunkOriginY = (ly0 & ~63) + lay->offset.y;
                    const int sx = (p.vx > 0.0f) - (p.vx < 0.0f);
                    const int sy = (p.vy > 0.0f) - (p.vy < 0.0f);
                    const float inf = std::numeric_limits<float>::infinity();
                    const float dx = sx ? (1.0f / std::abs(p.vx)) : inf;
                    const float dy = sy ? (1.0f / std::abs(p.vy)) : inf;
                    float tx = sx ? ((sx > 0 ? float(x0 + 1) - ox : ox - float(x0)) * dx) : inf;
                    float ty = sy ? ((sy > 0 ? float(y0 + 1) - oy : oy - float(y0)) * dy) : inf;
                    int cx = lx0 & 63, cy = ly0 & 63;
                    bool hit = false, scattered = false;
                    while (std::min(tx, ty) <= 1.0f) {
                        const float t = std::min(tx, ty);
                        if (tx <= t) { cx += sx; tx += dx; }
                        if (ty <= t) { cy += sy; ty += dy; }
                        if (static_cast<unsigned>(cx) >= 64U || static_cast<unsigned>(cy) >= 64U) {
                            hit = true;
                            break;
                        }
                        if (rows[cy] & (1ULL << cx)) {
                            if (mats) {
                                const Material mat = mats[(cy << 6) | cx];
                                if (isGas(mat) && mat != Material::Fire && mat != Material::Plasma &&
                                    mat != Material::Antihydrogen && !isGasGiantGas(mat) &&
                                    !(p.wavelength >= 2000.0f &&
                                      (mat == Material::CO2 || mat == Material::Methane || mat == Material::Steam))) {
                                    const auto optics = opticalProperties(mat);
                                    const float trans = optics.transmission;
                                    const float scat = optics.scattering;
                                    if (trans > 0.0f || scat > 0.0f) {
                                        const float draw = laneUnit();
                                        if (draw < trans) {
                                            continue; // Transparent gas transmission handled in parallel!
                                        }
                                        if (draw < trans + scat) {
                                            // Gas scattering only mutates thread-private photon p -> 100% parallel!
                                            const double speed = std::hypot(double(p.vx), double(p.vy));
                                            const double ang = double(laneUnit()) * 6.283185307179586;
                                            p.x = float(chunkOriginX + cx) + 0.5f;
                                            p.y = float(chunkOriginY + cy) + 0.5f;
                                            p.vx = float(speed * std::cos(ang));
                                            p.vy = float(speed * std::sin(ang));
                                            scattered = true;
                                            break;
                                        }
                                        // Absorption: hand off exact cell so stepSinglePhoton absorbs without double-rolling!
                                        forcedX = chunkOriginX + cx;
                                        forcedY = chunkOriginY + cy;
                                    }
                                }
                            }
                            hit = true;
                            break;
                        }
                    }
                    if (!hit) {
                        if (!scattered) { p.x = nx; p.y = ny; }
                        continue;
                    }
                }
            }
        }
        outSlow.push_back({static_cast<std::uint32_t>(i), forcedX, forcedY});
    }
}
}

bool Simulation::spawnPhoton(int x,int y,double vx,double vy,double wavelength,double weight) {
    if(!planetoid_.grid.inBounds(x,y) || photons_.size()>=MaxPhotonPixels ||
       !std::isfinite(vx) || !std::isfinite(vy) || !std::isfinite(wavelength) || !std::isfinite(weight) ||
       wavelength<=0 || weight<=0 || (vx==0 && vy==0)) return false;
    photons_.push_back({weight, float(x+.5), float(y+.5), float(vx), float(vy), float(wavelength),
                        {float(x+.5), float(y+.5), static_cast<std::uint32_t>(radiationTick_)},
                        ++nextPhotonId_, 0, 0, 0, 0});
    return true;
}

bool Simulation::spawnNeutron(int x,int y,double vx,double vy,int delta,int charges) {
    if(!planetoid_.grid.inBounds(x,y) || photons_.size()>=MaxPhotonPixels ||
       !std::isfinite(vx) || !std::isfinite(vy) || (vx==0 && vy==0)) return false;
    if (delta == 0) {
        std::uniform_real_distribution<double> unit(0.0, 1.0);
        const double magRoll = unit(radiationRng_);
        const int mag = (magRoll < 0.55) ? 1
                      : (magRoll < 0.78) ? 2
                      : (magRoll < 0.90) ? 3
                      : (magRoll < 0.96) ? 4 : 5;
        const int sign = (unit(radiationRng_) < 0.5) ? -1 : 1;
        delta = sign * mag;
    }
    if (charges <= 0) {
        charges = std::uniform_int_distribution<int>(5, 20)(radiationRng_);
    }
    photons_.push_back({1.0, float(x+.5), float(y+.5), float(vx), float(vy), 180.0f,
                        {float(x+.5), float(y+.5), static_cast<std::uint32_t>(radiationTick_)},
                        ++nextPhotonId_, 0, 1,
                        static_cast<std::int8_t>(std::clamp(delta, -50, 50)),
                        static_cast<std::uint8_t>(std::clamp(charges, 1, 255))});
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
        if(photons_[i].hasTrail) photonTrails_.erase(photons_[i].id);
        if(i+1<photons_.size()) photons_[i]=photons_.back();
        photons_.pop_back();
        return true;
    }
    return false;
}

std::size_t Simulation::erasePhotonsInRadius(int cx, int cy, int radius) {
    if (photons_.empty()) return 0;
    const float r = float(std::max(1, radius)) + 0.5f;
    const float r2 = r * r;
    const float fx = float(cx) + 0.5f, fy = float(cy) + 0.5f;
    std::size_t removed = 0;
    for (std::size_t i = photons_.size(); i-- > 0; ) {
        const float dx = photons_[i].x - fx, dy = photons_[i].y - fy;
        if (dx * dx + dy * dy > r2) continue;
        if (photons_[i].hasTrail) photonTrails_.erase(photons_[i].id);
        if (i + 1 < photons_.size()) photons_[i] = photons_.back();
        photons_.pop_back();
        ++removed;
    }
    return removed;
}

void Simulation::emitRadiation() {
    if(!settings_.radiationEnabled || !settings_.radiationStrength || photons_.size()>=MaxPhotonPixels) return;
    const bool allowEmitBatch = particleCount() > 10000 && planetoid_.grid.width() >= 1024 && planetoid_.grid.height() >= 1024;
    const bool anyChronite = hasChronite();
    const int emitInterval = !allowEmitBatch ? 1
        : (anyChronite
            ? (photons_.size() > 200000 ? 4 : (photons_.size() > 100000 ? 2 : 1))
            : (photons_.size() > 160000 ? 4 : (photons_.size() > 80000  ? 2 : 1)));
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
    const int gasEmitStride = (gasCountCache_ > 60000) ? 6
        : ((gasCountCache_ > 40000) ? 5
        : ((gasCountCache_ > 26000) ? 4
        : ((gasCountCache_ > 14000) ? 2 : 1)));
    const std::size_t coldPeriod = (particleCount() > 120000) ? 32U : 16U;
    const std::size_t startChunk = radiationRng_() % entries.size();

    struct EmitTask {
        ChunkGrid* layer;
        ChunkGrid::Region region;
        double chunkScale;
        bool chunkInChronite;
        bool gasFree;
        bool allGas;
        bool clearHot;
    };
    thread_local std::vector<EmitTask> dueTasks;
    dueTasks.clear();
    dueTasks.reserve(entries.size());
    for (std::size_t ci = 0; ci < entries.size(); ++ci) {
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
        const bool hotStride = allowEmitBatch && r.hotThermal && !allGas && !chunkInChronite && particleCount() > 60000;
        if (coldStride) {
            if (((ci + tickCount_) & (coldPeriod - 1U)) != 0) continue;
        } else if (allGas && gasEmitStride > 1 && !chunkInChronite) {
            if (((ci + tickCount_) % static_cast<std::size_t>(gasEmitStride)) != 0) continue;
        } else if (hotStride) {
            if (((ci + tickCount_) & 1U) != 0) continue;
        }
        const double chunkScale = emitScale * (coldStride ? double(coldPeriod)
            : ((allGas && gasEmitStride > 1 && !chunkInChronite) ? double(gasEmitStride)
            : (hotStride ? 2.0 : 1.0)));
        dueTasks.push_back({&layer, r, chunkScale, chunkInChronite, gasFree, allGas, false});
    }
    if (dueTasks.empty()) return;

    const bool fastAllGasOpen = (planetoid_.grid.free.occupiedCount() == 0 && field().grids.size() <= 1);
    const std::size_t remainingBudget = MaxPhotonPixels - photons_.size();
    // 0.37.6 Wavelength-tiered energy-conserving packet consolidation:
    // - IR (<2500 K): smoothly consolidates above 45k photons
    // - Visible (2500-5500 K): gently consolidates above 90k photons
    // - UV+ / Brems (>=5500 K): ZERO consolidation (always full-resolution high-energy wavefronts!)
    const double loadIR  = std::max(0.0, (double(photons_.size()) - 45000.0) / 40000.0);
    const double loadVis = std::max(0.0, (double(photons_.size()) - 90000.0) / 70000.0);
    const double capChanceInvIR  = (loadIR  > 0.0) ? (1.0 / std::pow(1.0 + 3.5 * loadIR,  2.4)) : 1.0;
    const double capChanceInvVis = (loadVis > 0.0) ? (1.0 / std::pow(1.0 + 2.5 * loadVis, 1.6)) : 1.0;
    const double capChanceInvUV  = 1.0;

    if (dueTasks.size() < 6) {
        for (const auto& task : dueTasks) {
            if (photons_.size() >= MaxPhotonPixels) break;
            ChunkGrid& layer = *task.layer;
            const ChunkGrid::Region& r = task.region;
            const bool gasFree = task.gasFree;
            const bool allGas = task.allGas;
            const bool chunkInChronite = task.chunkInChronite;
            const double chunkScale = task.chunkScale;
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
                    if (p->material == Material::Strangelet || p->material == Material::BlackHole ||
                        p->material == Material::WhiteHole || p->material == Material::VacuumSeed) continue;
                    if (p->material == Material::Bremsstrahlite && p->countdown == 0) continue;
                    if (p->temperature > 150.0f || p->material == Material::Bremsstrahlite) sawHot = true;
                    const double ts = chunkInChronite ? double(timeScaleAt(p->x(), p->y())) : 1.0;
                    const double petalRadBoost = (p->material == Material::WhitePetal) ? 6.0 : 1.0;
                    const double localScale = chunkScale * ts * petalRadBoost;
                    // Keep cool-to-warm objects at full photon frequency up to 500x so cooling/freezing
                    // is smooth; above 500x (multipliers in the thousands), gently consolidate into
                    // slightly higher-weight packets to avoid photon floods on large atmospheres.
                    const double chanceMult = (ts <= 500.0) ? ts : 500.0 * std::sqrt(ts / 500.0);
                    const double chanceLocalScale = chunkScale * chanceMult;
                    double chance = 0.0;
                    double kelvin = 0.0;
                    if (p->temperature == AmbientTemperature) {
                        chance = std::min(1.0, chance20 * chanceLocalScale) * capChanceInvIR;
                        kelvin = kelvin20;
                    } else {
                        kelvin = std::max(0., double(p->temperature) - MinTemperature);
                        if (kelvin <= 0.) continue;
                        const double tierInv = (p->material == Material::Bremsstrahlite || kelvin >= 5500.0)
                            ? capChanceInvUV : (kelvin >= 2500.0 ? capChanceInvVis : capChanceInvIR);
                        chance = ((kelvin >= kelvinFull && chanceLocalScale >= 1.0) ? 1.0
                            : std::min(1., chanceScale * chanceLocalScale * kelvin * kelvin * std::sqrt(kelvin))) * tierInv;
                    }
                    const double cap = capacity(*p);
                    const double t2 = kelvin * kelvin;
                    const double available = cap * kelvin;
                    double expected = sigma * t2 * t2 * localScale;
                    // For large time multipliers on hot pixels, integrate the exact
                    // Stefan-Boltzmann ODE C*dT/dt = -sigma*T^4 so energy never overshoots,
                    // and cap single-tick packet energy at 5% of available thermal energy
                    // so high-Chronite eruptions cannot dump monster packets that spike
                    // low-heat-capacity gas pixels into a runaway UV supernova.
                    if (localScale > 1.0 && expected > 0.02 * available) {
                        const double tNext = std::cbrt(1.0 / (1.0 / (t2 * kelvin) + 3.0 * sigma * localScale / cap));
                        expected = cap * std::max(0.0, kelvin - tNext);
                    }
                    if (ts > 10.0 && expected > 0.05 * available) {
                        expected = 0.05 * available;
                    }
                    // Ensure chance is high enough that emitted packet energy (expected/chance)
                    // never gets truncated by the pixel's available thermal energy.
                    if (ts > 1.0 && available > 0.0) {
                        chance = std::max(chance, std::min(1.0, expected / (0.25 * available)));
                    }
                    if (chance <= 0. || (chance < 1.0 && nextUnit() >= chance)) continue;
                    Cell open[4]; int count = 0;
                    const int px = p->x(), py = p->y();
                    if (allGas && fastAllGasOpen) {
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
                    const double maxPacketE = (ts > 10.0) ? (0.08 * available) : available;
                    weight = std::min(weight, maxPacketE / individual);
                    const double energy = weight * individual;
                    // Account for the representable float temperature change, so rounding
                    // cannot create photon energy when a very small change rounds away.
                    const float cooled = float(double(p->temperature) - energy / cap);
                    weight = (double(p->temperature) - cooled) * cap / individual;
                    if (weight > 0 && spawnPhoton(px + d.x, py + d.y, dirCos * settings_.photonSpeed,
                                                  dirSin * settings_.photonSpeed, wavelength, weight)) {
                        const int coolR = settings_.surfaceCoolingRadius;
                        if (coolR > 0 && !allGas && !isFreeGas(*p)) {
                            const float baseT = p->temperature;
                            const double totalE = weight * individual;
                            const int r2Max = coolR * coolR;
                            struct CoolCand { Particle* q; double cap; };
                            thread_local std::vector<CoolCand> cands;
                            cands.clear();
                            double sumCap = cap;
                            for (int ndy = -coolR; ndy <= coolR; ++ndy) {
                                for (int ndx = -coolR; ndx <= coolR; ++ndx) {
                                    if ((ndx == 0 && ndy == 0) || ndx * ndx + ndy * ndy > r2Max) continue;
                                    const int qx = px + ndx, qy = py + ndy;
                                    if (!planetoid_.grid.inBounds(qx, qy)) continue;
                                    auto* q = particles_.get(planetoid_.grid.at(qx, qy));
                                    if (!q || isFreeGas(*q) || q->temperature < baseT ||
                                        q->material == Material::Cryolite || q->material == Material::Brimstone ||
                                        q->material == Material::Calorite) continue;
                                    const double qc = capacity(*q);
                                    cands.push_back({q, qc});
                                    sumCap += qc;
                                }
                            }
                            double remE = totalE;
                            const double shareDT = totalE / sumCap;
                            for (const auto& c : cands) {
                                // Never cool a neighbor below the emitter's pre-emission temperature!
                                const double maxDT = std::max(0.0, double(c.q->temperature) - double(baseT));
                                const double dT = std::min(shareDT, maxDT);
                                if (dT > 0.0) {
                                    const float nextT = std::max(MinTemperature, float(double(c.q->temperature) - dT));
                                    const double taken = (double(c.q->temperature) - double(nextT)) * c.cap;
                                    c.q->temperature = nextT;
                                    remE -= taken;
                                    planetoid_.grid.markThermalDirty(c.q->x(), c.q->y(), c.q->owner);
                                }
                            }
                            if (remE > 0.0) {
                                p->temperature = std::max(MinTemperature, float(double(baseT) - remE / cap));
                            }
                        } else {
                            p->temperature = cooled;
                        }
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
        return;
    }

    // Parallel read-only chunk scan across the shared ThreadPool; emissions are
    // buffered per lane and committed sequentially on the main thread.
    struct PendingEmit {
        ParticleHandle handle;
        int sx, sy;
        int px, py;
        double vx, vy, wavelength, weight;
        float cooled;
        bool isBrems;
    };
    thread_local std::array<std::vector<PendingEmit>, ThreadPool::TotalThreads> laneEmits;
    std::array<std::uint64_t, ThreadPool::TotalThreads> laneSeeds{};
    for (std::size_t lane = 0; lane < ThreadPool::TotalThreads; ++lane) {
        laneEmits[lane].clear();
        const std::uint64_t hi = radiationRng_();
        const std::uint64_t lo = radiationRng_();
        laneSeeds[lane] = ((hi << 32) | lo) ^ (0x9E3779B97F4A7C15ULL * (lane + 1));
    }

    auto* tasksPtr = dueTasks.data();
    auto* laneEmitsPtr = laneEmits.data();
    threadPool().parallelFor(dueTasks.size(), [&](std::size_t lane, std::size_t begin, std::size_t end) {
        auto& out = laneEmitsPtr[lane];
        std::uint64_t rngState = laneSeeds[lane];
        auto nextU32 = [&]() -> std::uint32_t {
            rngState += 0x9E3779B97F4A7C15ULL;
            std::uint64_t z = rngState;
            z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ULL;
            z = (z ^ (z >> 27)) * 0x94D049BB133111EBULL;
            return static_cast<std::uint32_t>((z ^ (z >> 31)) >> 32);
        };
        auto laneUnit = [&]() -> double {
            return (double(nextU32()) + 0.5) * (1.0 / 4294967296.0);
        };

        for (std::size_t ti = begin; ti < end && out.size() < remainingBudget; ++ti) {
            auto& task = tasksPtr[ti];
            const ChunkGrid& layer = *task.layer;
            const ChunkGrid::Region& r = task.region;
            const bool gasFree = task.gasFree;
            const bool allGas = task.allGas;
            const bool chunkInChronite = task.chunkInChronite;
            const double chunkScale = task.chunkScale;
            bool sawHot = false;
            for (int row = 0; row < ChunkGrid::ChunkSize && out.size() < remainingBudget; ++row) {
                const std::uint64_t m = r.rows[row];
                if (!m) continue;
                std::uint64_t candidates = m;
                const bool interiorRow = (row > 0 && row < ChunkGrid::ChunkSize - 1);
                if (gasFree && interiorRow) {
                    const std::uint64_t enclosed = m & r.rows[row - 1] & r.rows[row + 1]
                        & (m << 1) & (m >> 1) & 0x7FFFFFFFFFFFFFFEULL;
                    candidates = m & ~enclosed;
                }
                for (auto bits = candidates; bits && out.size() < remainingBudget; bits &= bits - 1) {
                    const int col = std::countr_zero(bits);
                    const bool border = !interiorRow || col == 0 || col == ChunkGrid::ChunkSize - 1;
                    if (!allGas && (!gasFree || border) && layer.cardinallyEnclosed(r.x + col, r.y + row)) continue;
                    const ParticleHandle handle = r.cells[row * ChunkGrid::ChunkSize + col];
                    const auto* p = particles_.get(handle);
                    if (!p) continue;
                    if (p->material == Material::Strangelet || p->material == Material::BlackHole ||
                        p->material == Material::WhiteHole || p->material == Material::VacuumSeed) continue;
                    if (p->material == Material::Bremsstrahlite && p->countdown == 0) continue;
                    if (p->temperature > 150.0f || p->material == Material::Bremsstrahlite) sawHot = true;
                    const double ts = chunkInChronite ? double(timeScaleAt(p->x(), p->y())) : 1.0;
                    const double petalRadBoost = (p->material == Material::WhitePetal) ? 6.0 : 1.0;
                    const double localScale = chunkScale * ts * petalRadBoost;
                    const double chanceMult = (ts <= 500.0) ? ts : 500.0 * std::sqrt(ts / 500.0);
                    const double chanceLocalScale = chunkScale * chanceMult;
                    double chance = 0.0;
                    double kelvin = 0.0;
                    if (p->temperature == AmbientTemperature) {
                        chance = std::min(1.0, chance20 * chanceLocalScale) * capChanceInvIR;
                        kelvin = kelvin20;
                    } else {
                        kelvin = std::max(0., double(p->temperature) - MinTemperature);
                        if (kelvin <= 0.) continue;
                        const double tierInv = (p->material == Material::Bremsstrahlite || kelvin >= 5500.0)
                            ? capChanceInvUV : (kelvin >= 2500.0 ? capChanceInvVis : capChanceInvIR);
                        chance = ((kelvin >= kelvinFull && chanceLocalScale >= 1.0) ? 1.0
                            : std::min(1., chanceScale * chanceLocalScale * kelvin * kelvin * std::sqrt(kelvin))) * tierInv;
                    }
                    const double cap = capacity(*p);
                    const double t2 = kelvin * kelvin;
                    const double available = cap * kelvin;
                    double expected = sigma * t2 * t2 * localScale;
                    if (localScale > 1.0 && expected > 0.02 * available) {
                        const double tNext = std::cbrt(1.0 / (1.0 / (t2 * kelvin) + 3.0 * sigma * localScale / cap));
                        expected = cap * std::max(0.0, kelvin - tNext);
                    }
                    if (ts > 10.0 && expected > 0.05 * available) {
                        expected = 0.05 * available;
                    }
                    if (ts > 1.0 && available > 0.0) {
                        chance = std::max(chance, std::min(1.0, expected / (0.25 * available)));
                    }
                    if (chance <= 0. || (chance < 1.0 && laneUnit() >= chance)) continue;
                    Cell open[4]; int count = 0;
                    const int px = p->x(), py = p->y();
                    if (allGas && fastAllGasOpen) {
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
                    const Cell d = open[nextU32() % count];
                    const int baseQuarter = (d.x > 0) ? 0 : (d.y > 0 ? 256 : (d.x < 0 ? 512 : 768));
                    const std::uint32_t rBits = nextU32();
                    const int angleIdx = (baseQuarter + int(rBits & 511U) - 256) & 1023;
                    const auto [dirCos, dirSin] = kUnitRad[angleIdx];
                    const double x = kPlanckX[(rBits >> 9) & 4095U];
                    const double wavelength = hcOverK / (kelvin * x);
                    const double individual = PhotonEnergyWavelength / wavelength;
                    const double meanEnergy = PhotonEnergyWavelength * meanX * kelvin / hcOverK;
                    double weight = (expected / chance) / meanEnergy;
                    const double maxPacketE = (ts > 10.0) ? (0.08 * available) : available;
                    weight = std::min(weight, maxPacketE / individual);
                    const double energy = weight * individual;
                    const float cooled = float(double(p->temperature) - energy / cap);
                    weight = (double(p->temperature) - cooled) * cap / individual;
                    if (weight > 0.0) {
                        out.push_back({handle, px + d.x, py + d.y, px, py,
                                       dirCos * settings_.photonSpeed, dirSin * settings_.photonSpeed,
                                       wavelength, weight, cooled,
                                       p->material == Material::Bremsstrahlite});
                    }
                }
            }
            if (allowEmitBatch && r.hotThermal && !sawHot) task.clearHot = true;
        }
    });

    for (std::size_t lane = 0; lane < ThreadPool::TotalThreads && photons_.size() < MaxPhotonPixels; ++lane) {
        for (const auto& e : laneEmits[lane]) {
            if (photons_.size() >= MaxPhotonPixels) break;
            if (spawnPhoton(e.sx, e.sy, e.vx, e.vy, e.wavelength, e.weight)) {
                if (auto* p = particles_.get(e.handle)) {
                    const int coolR = settings_.surfaceCoolingRadius;
                    if (coolR > 0 && !isFreeGas(*p)) {
                        const float baseT = p->temperature;
                        const double capP = capacity(*p);
                        const double totalE = e.weight * (PhotonEnergyWavelength / e.wavelength);
                        const int r2Max = coolR * coolR;
                        struct CoolCand { Particle* q; double cap; };
                        thread_local std::vector<CoolCand> cands;
                        cands.clear();
                        double sumCap = capP;
                        for (int ndy = -coolR; ndy <= coolR; ++ndy) {
                            for (int ndx = -coolR; ndx <= coolR; ++ndx) {
                                if ((ndx == 0 && ndy == 0) || ndx * ndx + ndy * ndy > r2Max) continue;
                                const int qx = e.px + ndx, qy = e.py + ndy;
                                if (!planetoid_.grid.inBounds(qx, qy)) continue;
                                auto* q = particles_.get(planetoid_.grid.at(qx, qy));
                                if (!q || isFreeGas(*q) || q->temperature < baseT ||
                                    q->material == Material::Cryolite || q->material == Material::Brimstone ||
                                    q->material == Material::Calorite) continue;
                                const double qc = capacity(*q);
                                cands.push_back({q, qc});
                                sumCap += qc;
                            }
                        }
                        double remE = totalE;
                        const double shareDT = totalE / sumCap;
                        for (const auto& c : cands) {
                            const double maxDT = std::max(0.0, double(c.q->temperature) - double(baseT));
                            const double dT = std::min(shareDT, maxDT);
                            if (dT > 0.0) {
                                const float nextT = std::max(MinTemperature, float(double(c.q->temperature) - dT));
                                const double taken = (double(c.q->temperature) - double(nextT)) * c.cap;
                                c.q->temperature = nextT;
                                remE -= taken;
                                planetoid_.grid.markThermalDirty(c.q->x(), c.q->y(), c.q->owner);
                            }
                        }
                        if (remE > 0.0) {
                            p->temperature = std::max(MinTemperature, float(double(baseT) - remE / capP));
                        }
                    } else {
                        p->temperature = e.cooled;
                    }
                    ++thermalRevision_;
                    thermalActive_ = true;
                    planetoid_.grid.markThermalDirty(e.px, e.py, p->owner);
                    if (e.isBrems) consumeEmission(e.handle);
                }
            }
        }
    }
    if (photons_.size() < MaxPhotonPixels) {
        for (const auto& task : dueTasks) {
            if (task.clearHot) task.layer->setHotThermal(task.region.x, task.region.y, false);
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
        if(!p) { prune=true; continue; }
        if (p->material == Material::CosmicDust) {
            if (!settings_.radiationEnabled) continue;
            if (p->aux0 > 0 && --p->aux0 > 0) continue;
            const double angle = unit(radiationRng_) * 2.0 * std::numbers::pi;
            bool emitted = false;
            if (unit(radiationRng_) < 0.10) {
                // 10% chance: emit a cyan Neutron moving slower than a photon.
                const double nSpeed = settings_.photonSpeed * 0.62;
                emitted = spawnNeutron(p->x(), p->y(), std::cos(angle) * nSpeed, std::sin(angle) * nSpeed);
            } else {
                // 90% chance: emit a gentle visible rainbow photon (410..680 nm).
                const double wl = 410.0 + unit(radiationRng_) * 270.0;
                emitted = spawnPhoton(p->x(), p->y(),
                                      std::cos(angle) * settings_.photonSpeed,
                                      std::sin(angle) * settings_.photonSpeed, wl, 0.15);
            }
            if (emitted) {
                p->aux0 = std::uniform_int_distribution<int>(5400, 13200)(radiationRng_);
            }
            continue;
        }
        if(p->material!=Material::Bremsstrahlite || p->countdown<=0) { prune=true; continue; }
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
            if (!p) return true;
            if (p->material == Material::CosmicDust) return false;
            return p->material!=Material::Bremsstrahlite || p->countdown<=0;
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
    const int cols = (worldW + 63) >> 6, rows = (worldH + 63) >> 6;
    const auto& grids = planetoid_.field.grids;
    const bool hasFree = planetoid_.grid.free.occupiedCount() != 0;
    const bool oneGrid = grids.size() == 1;
    const bool noGrids = grids.empty();
    const ChunkGrid* g0Local = oneGrid ? grids[0].local.get() : nullptr;
    const Cell g0Off = oneGrid ? g0Local->offset : Cell{};

    // Compact L1-resident per-64x64-chunk occupancy/owner table:
    //   0  = completely empty vacuum chunk (O(1) 2-byte fast skip!)
    //  -1  = only free layer occupies this chunk
    //  k>0 = only grids[k-1] occupies this chunk
    //  -2  = multiple layers overlap this chunk
    thread_local std::vector<std::int16_t> chunkOwner;
    thread_local std::vector<std::uint32_t> touchedChunks;
    const std::size_t totalChunks = static_cast<std::size_t>(cols) * static_cast<std::size_t>(rows);
    if (chunkOwner.size() != totalChunks) {
        chunkOwner.assign(totalChunks, 0);
    } else {
        for (std::uint32_t idx : touchedChunks) chunkOwner[idx] = 0;
    }
    touchedChunks.clear();
    auto markLayerChunks = [&](const ChunkGrid& layer, std::int16_t tag) {
        if (!layer.occupiedCount()) return;
        const int ox = layer.offset.x, oy = layer.offset.y;
        layer.regions([&](const ChunkGrid::Region& r) {
            if (!r.count) return;
            const int x0 = std::max(0, r.x + ox) >> 6;
            const int y0 = std::max(0, r.y + oy) >> 6;
            const int x1 = std::min(worldW - 1, r.x + ox + ChunkGrid::ChunkSize - 1) >> 6;
            const int y1 = std::min(worldH - 1, r.y + oy + ChunkGrid::ChunkSize - 1) >> 6;
            for (int cy = y0; cy <= y1; ++cy) {
                const int rowBase = cy * cols;
                for (int cx = x0; cx <= x1; ++cx) {
                    const std::uint32_t idx = static_cast<std::uint32_t>(rowBase + cx);
                    std::int16_t& cur = chunkOwner[idx];
                    if (cur == 0) {
                        cur = tag;
                        touchedChunks.push_back(idx);
                    } else if (cur != tag) {
                        cur = -2;
                    }
                }
            }
        });
    };
    if (hasFree) markLayerChunks(planetoid_.grid.free, -1);
    for (int gi = 0; gi < int(grids.size()); ++gi) {
        markLayerChunks(*grids[gi].local, static_cast<std::int16_t>(gi + 1));
    }
    const std::int16_t* ownerData = chunkOwner.data();

    ChunkGrid::Cursor freeCur{}, g0Cur{};
    auto fastAt = [&](int qx, int qy) -> ParticleHandle {
        if (hasFree) {
            if (auto h = freeCur.at(planetoid_.grid.free, qx, qy)) return h;
        }
        if (noGrids) return 0;
        if (oneGrid) return g0Cur.at(*g0Local, qx - g0Off.x, qy - g0Off.y);
        return planetoid_.grid.at(qx, qy);
    };
    auto trimTrail = [&](Photon& p) {
        auto it = photonTrails_.find(p.id);
        if (it == photonTrails_.end()) { p.hasTrail = 0; return; }
        auto& tr = it->second;
        const std::uint32_t now32 = static_cast<std::uint32_t>(radiationTick_);
        while (!tr.empty() && tr.front().tick + 120U < now32) {
            p.trailStart = tr.front();
            tr.erase(tr.begin());
        }
        if (tr.empty()) {
            photonTrails_.erase(it);
            p.hasTrail = 0;
        }
    };
    auto pushTrail = [&](Photon& p, float tx, float ty) {
        photonTrails_[p.id].push_back({tx, ty, static_cast<std::uint32_t>(radiationTick_)});
        p.hasTrail = 1;
    };

    // Advance every live photon smoothly every tick (no batchDiv stutter/bursts).
    // For huge photon clouds (>=65k), advance pure-vacuum photons across 4 threads
    // in parallel (zero contention, 100% deterministic), then run DDA/absorption
    // backwards over only the non-vacuum indices so swap-pop stays O(removed).
    std::size_t initialSize = photons_.size();
    std::size_t liveEnd = initialSize;
    const float fWorldW = float(worldW), fWorldH = float(worldH);
    auto removeAt = [&](std::size_t idx) {
        if (photons_[idx].hasTrail) {
            photonTrails_.erase(photons_[idx].id);
            photons_[idx].hasTrail = 0;
        }
        --liveEnd;
        if (idx < liveEnd) photons_[idx] = photons_[liveEnd];
    };

    // Gravitational lensing & event-horizon capture/wormhole transit for Black Holes and White Holes.
    // Zero cost when no singularities exist in the world.
    struct SingularityLens {
        float ox, oy, outer, outer2, eh, strength;
        bool isWhiteHole;
        int linkedIdx;
    };
    std::vector<SingularityLens> lenses;
    for (const auto& g : grids) {
        if (!g.isBlackHole && !g.isWhiteHole) continue;
        const auto o = g.origin();
        const float outR = g.outer();
        lenses.push_back({o.x, o.y, outR, outR * outR, g.eventHorizonRadius(), g.rail.strength, g.isWhiteHole, -1});
    }
    if (!lenses.empty()) {
        // Resolve wormhole partner indices within `lenses`.
        std::vector<std::uint64_t> lensBodies;
        lensBodies.reserve(lenses.size());
        for (const auto& g : grids) {
            if (g.isBlackHole || g.isWhiteHole) lensBodies.push_back(g.body);
        }
        std::size_t li = 0;
        for (const auto& g : grids) {
            if (!g.isBlackHole && !g.isWhiteHole) continue;
            if (g.isBlackHole && g.linkedBody != 0) {
                for (std::size_t j = 0; j < lensBodies.size(); ++j) {
                    if (lensBodies[j] == g.linkedBody && lenses[j].isWhiteHole) {
                        lenses[li].linkedIdx = int(j);
                        break;
                    }
                }
            }
            ++li;
        }
        for (std::size_t i = liveEnd; i-- > 0;) {
            auto& p = photons_[i];
            const float speed = std::hypot(p.vx, p.vy);
            if (speed <= 1e-4f) continue;
            bool absorbed = false;
            for (const auto& s : lenses) {
                const float dx = s.ox - p.x, dy = s.oy - p.y;
                const float d2 = dx * dx + dy * dy;
                if (d2 >= s.outer2) continue;
                const float d = std::sqrt(d2);
                if (!s.isWhiteHole && d <= s.eh + 0.75f) {
                    if (s.linkedIdx >= 0) {
                        const auto& wh = lenses[s.linkedIdx];
                        const float ang = (d > 0.05f) ? std::atan2(-dy, -dx) : float(nextUnit() * 2.0 * std::numbers::pi);
                        const float ca = std::cos(ang), sa = std::sin(ang);
                        p.x = std::clamp(wh.ox + ca * (wh.eh + 1.5f), 0.5f, fWorldW - 0.5f);
                        p.y = std::clamp(wh.oy + sa * (wh.eh + 1.5f), 0.5f, fWorldH - 0.5f);
                        p.vx = ca * speed;
                        p.vy = sa * speed;
                        if (p.hasTrail) {
                            photonTrails_.erase(p.id);
                            p.hasTrail = 0;
                        }
                        p.trailStart = {p.x, p.y, static_cast<std::uint32_t>(radiationTick_)};
                        break;
                    } else {
                        absorbed = true;
                        break;
                    }
                }
                if (d > 0.1f) {
                    const float falloff = 1.0f - d / s.outer;
                    const float sign = s.isWhiteHole ? -1.0f : 1.0f;
                    const float deflect = sign * (0.28f + 0.55f * s.strength) * falloff / std::max(d * 0.35f, 2.0f);
                    float nvx = p.vx + (dx / d) * deflect * speed;
                    float nvy = p.vy + (dy / d) * deflect * speed;
                    const float nspd = std::hypot(nvx, nvy);
                    if (nspd > 1e-4f) {
                        const float sc = speed / nspd;
                        p.vx = nvx * sc;
                        p.vy = nvy * sc;
                    }
                }
            }
            if (absorbed) removeAt(i);
        }
        if (liveEnd < photons_.size()) photons_.resize(liveEnd);
        initialSize = liveEnd;
    }
    // False Vacuum Decay photon wavelength shifting (capped at 1.5 nm low X-ray), Snowglobe
    // reflection, and Liquid-Light pooling! Zero cost when no VacuumSeed exists.
    std::vector<std::uint8_t> liquidLightSkip;
    bool chroniteDirty = false;
    if (!vacuumFields_.empty()) {
        bool anyLiquidLight = false;
        for (const auto& vf : vacuumFields_) {
            const bool doShift = (vf.laws & VacuumPhotonShift) != 0;
            const bool doReflect = (vf.laws & VacuumSnowglobe) != 0;
            if (vf.laws & VacuumLiquidLight) anyLiquidLight = true;
            if (!doShift && !doReflect) continue;
            const float ox = float(vf.x) + 0.5f, oy = float(vf.y) + 0.5f;
            const float r2 = vf.radius * vf.radius;
            const float mult = vf.photonRedshift ? 1.14f : 0.86f;
            for (std::size_t i = 0; i < initialSize; ++i) {
                auto& p = photons_[i];
                if (p.isNeutron) continue;
                const float dx = p.x - ox, dy = p.y - oy;
                const float d2 = dx * dx + dy * dy;
                if (d2 <= r2) {
                    if (doShift) {
                        p.wavelength = std::clamp(p.wavelength * mult, 1.5f, 50000.0f);
                    }
                    if (doReflect) {
                        const float nx = (p.x + p.vx) - ox, ny = (p.y + p.vy) - oy;
                        if (nx * nx + ny * ny > r2) {
                            const float d = std::sqrt(d2);
                            if (d > 0.1f) {
                                const float rx = dx / d, ry = dy / d;
                                const float dot = p.vx * rx + p.vy * ry;
                                if (dot > 0.0f) {
                                    p.vx -= 2.0f * dot * rx;
                                    p.vy -= 2.0f * dot * ry;
                                }
                            }
                        }
                    }
                }
            }
        }
        if (anyLiquidLight && initialSize > 0) {
            liquidLightSkip.assign(initialSize, 0);
            std::unordered_set<std::uint64_t> poolOcc;
            poolOcc.reserve(std::min<std::size_t>(initialSize, 4096U));
            auto pack = [](int x, int y) -> std::uint64_t {
                return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) |
                        static_cast<std::uint32_t>(y);
            };
            auto cellSolid = [&](int cx, int cy) {
                if (cx < 0 || cx >= worldW || cy < 0 || cy >= worldH) return true;
                const ParticleHandle mh = fastAt(cx, cy);
                if (!mh) return false;
                const auto* q = particles_.get(mh);
                return q && !isFreeGas(*q);
            };
            auto cellFree = [&](int cx, int cy) {
                return !cellSolid(cx, cy) && !poolOcc.count(pack(cx, cy));
            };
            for (std::size_t i = 0; i < initialSize; ++i) {
                auto& p = photons_[i];
                if (p.isNeutron) continue;
                bool inLL = false;
                for (const auto& vf : vacuumFields_) {
                    if (!(vf.laws & VacuumLiquidLight)) continue;
                    const float dx = p.x - (float(vf.x) + 0.5f), dy = p.y - (float(vf.y) + 0.5f);
                    if (dx * dx + dy * dy <= vf.radius * vf.radius) { inLL = true; break; }
                }
                if (!inLL) continue;
                liquidLightSkip[i] = 1;
                if (p.wavelength < 630.0f) p.wavelength = 630.0f; // minimum red (630 nm)
                int ix = std::clamp(int(std::floor(p.x)), 0, worldW - 1);
                int iy = std::clamp(int(std::floor(p.y)), 0, worldH - 1);
                const auto g = gravityAt(float(ix) + 0.5f, float(iy) + 0.5f);
                const int gx = (g.strength > 0.0f) ? std::clamp(int(std::lround(g.x)), -1, 1) : 0;
                const int gy = (g.strength > 0.0f) ? std::clamp(int(std::lround(g.y)), -1, 1) : 0;
                if (gx != 0 || gy != 0) {
                    if (!cellFree(ix, iy)) {
                        // Teleport gently upward to the top surface of the matter/photon pool!
                        for (int up = 1; up <= 8; ++up) {
                            const int ux = ix - gx * up, uy = iy - gy * up;
                            if (cellFree(ux, uy)) { ix = ux; iy = uy; break; }
                        }
                    } else if (cellFree(ix + gx, iy + gy)) {
                        ix += gx; iy += gy;
                    } else {
                        const int side = ((p.id ^ static_cast<std::uint32_t>(radiationTick_)) & 1U) ? 1 : -1;
                        const int tx = -gy * side, ty = gx * side;
                        if (cellFree(ix + gx + tx, iy + gy + ty)) { ix += gx + tx; iy += gy + ty; }
                        else if (cellFree(ix + gx - tx, iy + gy - ty)) { ix += gx - tx; iy += gy - ty; }
                        else if (cellFree(ix + tx, iy + ty)) { ix += tx; iy += ty; }
                        else if (cellFree(ix - tx, iy - ty)) { ix -= tx; iy -= ty; }
                    }
                }
                p.x = float(ix) + 0.5f;
                p.y = float(iy) + 0.5f;
                poolOcc.insert(pack(ix, iy));
            }
        }
    }
    auto stepSinglePhoton = [&](std::size_t i, int forcedX = -1, int forcedY = -1) {
        if (!liquidLightSkip.empty() && liquidLightSkip[i]) return;
        auto& p=photons_[i];
        const float ox = p.x, oy = p.y;
        const float nx = ox + p.vx, ny = oy + p.vy;
        if (nx < 0.0f || nx >= fWorldW || ny < 0.0f || ny >= fWorldH ||
            ox < 0.0f || ox >= fWorldW || oy < 0.0f || oy >= fWorldH) {
            removeAt(i);
            return;
        }
        const int x0 = int(ox), y0 = int(oy);
        const int ix1 = int(nx), iy1 = int(ny);
        const int bx0 = x0 >> 6, by0 = y0 >> 6;
        const int bx1 = ix1 >> 6, by1 = iy1 >> 6;
        const std::int16_t o0 = ownerData[by0 * cols + bx0];
        const std::int16_t o1 = (bx0 == bx1 && by0 == by1) ? o0 : ownerData[by1 * cols + bx1];
        if (o0 == 0 && o1 == 0) {
            p.x = nx; p.y = ny;
            if (p.hasTrail) trimTrail(p);
            return;
        }
        const ChunkGrid* singleLay = (o0 == o1 && o0 != -2)
            ? ((o0 == -1) ? &planetoid_.grid.free : grids[o0 - 1].local.get())
            : nullptr;
        const Cell sOff = singleLay ? singleLay->offset : Cell{};
        const bool sameSingleChunk = singleLay &&
            ((x0 - sOff.x) >> 6) == ((ix1 - sOff.x) >> 6) &&
            ((y0 - sOff.y) >> 6) == ((iy1 - sOff.y) >> 6);
        const std::uint64_t* fastRows = sameSingleChunk ? singleLay->chunkRows(x0 - sOff.x, y0 - sOff.y) : nullptr;
        const ParticleHandle* fastCells = fastRows ? singleLay->chunkCells(x0 - sOff.x, y0 - sOff.y) : nullptr;
        if (sameSingleChunk && !fastRows) {
            p.x = nx; p.y = ny;
            if (p.hasTrail) trimTrail(p);
            return;
        }
        int x = x0, y = y0;
        const float stepVx = p.vx, stepVy = p.vy;
        const int sx = (stepVx > 0.0f) - (stepVx < 0.0f);
        const int sy = (stepVy > 0.0f) - (stepVy < 0.0f);
        const float inf = std::numeric_limits<float>::infinity();
        const float invVx = sx ? (1.0f / std::abs(stepVx)) : inf;
        const float invVy = sy ? (1.0f / std::abs(stepVy)) : inf;
        float tx = sx ? ((sx > 0 ? float(x + 1) - ox : ox - float(x)) * invVx) : inf;
        float ty = sy ? ((sy > 0 ? float(y + 1) - oy : oy - float(y)) * invVy) : inf;
        const float dx = invVx, dy = invVy;
        bool removed=false,stopped=false;
        while(std::min(tx,ty)<=1.0f) {
            const float t=std::min(tx,ty);
            if(tx<=t) { x+=sx; tx+=dx; }
            if(ty<=t) { y+=sy; ty+=dy; }
            if (forcedX >= 0) {
                // Earlier cells on this ray already passed parallel gas transmission in runVacuumSlice.
                if (x != forcedX || y != forcedY) continue;
            }
            ParticleHandle mh = 0;
            if (fastRows) {
                const int lx = (x - sOff.x) & 63, ly = (y - sOff.y) & 63;
                if (!(fastRows[ly] & (1ULL << lx))) continue;
                mh = fastCells[(ly << 6) | lx];
            } else if (singleLay) {
                mh = singleLay->at(x - sOff.x, y - sOff.y);
            } else {
                mh = fastAt(x, y);
            }
            if(!mh) continue;
            auto* matter=particles_.get(mh);
            if(!matter) continue;
            // Neutrons interact with matter (94% solids/liquids/powders, 28% gases) and apply
            // their fixed +-delta (determined at creation) to each hit pixel, consuming 1 of their
            // 5..20 charges each time before finally being absorbed. Temperature is preserved.
            if (p.isNeutron) {
                // Lead (solid or molten) is a true neutron shield: 100% absorbs neutrons without transmuting!
                if (matter->material == Material::Lead || matter->material == Material::MoltenLead) {
                    removed = true;
                    break;
                }
                // Carbon (graphite) acts as a neutron reflector & moderator: reflects 85% of neutrons
                // back off the local surface normal while slowing fast neutrons, without transmuting!
                if (matter->material == Material::Carbon) {
                    if (nextUnit() < 0.85) {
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
                            normX = (tx - dx >= ty - dy) ? double(-sx) : 0.0;
                            normY = (tx - dx <  ty - dy) ? double(-sy) : 0.0;
                            if (normX == 0.0 && normY == 0.0) { normX = -p.vx; normY = -p.vy; }
                            const double fl = std::max(1e-6, std::hypot(normX, normY));
                            normX /= fl; normY /= fl;
                        }
                        if (p.vx * normX + p.vy * normY > 0.0) { normX = -normX; normY = -normY; }
                        const double dot = p.vx * normX + p.vy * normY;
                        double rvx = double(p.vx) - 2.0 * dot * normX;
                        double rvy = double(p.vy) - 2.0 * dot * normY;
                        // Moderate (slow) fast neutrons toward ~0.45 * photonSpeed with slight scatter.
                        const double curSpd = std::max(0.5, std::hypot(rvx, rvy));
                        const double modSpd = std::max(double(settings_.photonSpeed) * 0.45, curSpd * 0.85);
                        const double ang = std::atan2(rvy, rvx) + (nextUnit() - 0.5) * 0.5;
                        p.vx = float(std::cos(ang) * modSpd);
                        p.vy = float(std::sin(ang) * modSpd);
                        p.x = float((x + 0.5) + normX * 1.15);
                        p.y = float((y + 0.5) + normY * 1.15);
                        pushTrail(p, p.x, p.y);
                        stopped = true;
                        break;
                    }
                    continue;
                }
                // Fissile Plutonium absorbs the neutron (100%) and undergoes nuclear fission instead of transmuting!
                if (isPlutonium(matter->material)) {
                    fissionPlutonium(mh);
                    removed = true;
                    break;
                }
                // Neutrons pass straight through Neutronium without transmuting or being screened,
                // while still counting toward its >= 5 short-window trigger!
                if (matter->material == Material::Neutronium) {
                    matter->aux1 = std::min(matter->aux1 + 1, 32);
                    continue;
                }
                const double absorbChance = isFreeGas(*matter) ? 0.28 : 0.94;
                if (nextUnit() >= absorbChance) continue;
                const bool exhausted = (p.neutronCharges <= 1);
                if (p.neutronCharges > 0) --p.neutronCharges;
                const int curId = materialId(matter->material);
                const bool transmutable =
                    curId >= 1 && curId < MaterialCount &&
                    matter->material != Material::Adamantite &&
                    matter->material != Material::Grail &&
                    matter->material != Material::Chronite &&
                    matter->material != Material::Strangelet &&
                    matter->material != Material::BlackHole &&
                    matter->material != Material::WhiteHole &&
                    matter->material != Material::VacuumSeed;
                if (transmutable && p.neutronDelta != 0) {
                    const int delta = int(p.neutronDelta);
                    int nextId = std::clamp(curId + delta, 1, MaterialCount - 1);
                    if (nextId == PhotonElementId || nextId == NeutronElementId || nextId == SparkElementId) {
                        nextId = std::clamp(nextId + (delta > 0 ? 1 : -1), 1, MaterialCount - 1);
                    }
                    if (nextId != curId) {
                        const Material targetMat = static_cast<Material>(nextId);
                        double allowProb = 1.0;
                        switch (targetMat) {
                            case Material::Grail:
                            case Material::Adamantite:
                            case Material::BlackHole:
                            case Material::WhiteHole:
                            case Material::VacuumSeed:
                            case Material::Lightning:       allowProb = 0.0;    break;
                            case Material::Strangelet:      allowProb = 0.0005; break;
                            case Material::Neutronium:      allowProb = 0.001;  break;
                            case Material::Bremsstrahlite:  allowProb = 0.004;  break;
                            case Material::Antisand:
                            case Material::Antiwater:
                            case Material::Antihydrogen:
                            case Material::Chronite:        allowProb = 0.01;   break;
                            case Material::Cryolite:
                            case Material::Calorite:        allowProb = 0.0167; break;
                            case Material::Brimstone:       allowProb = 0.02;   break;
                            case Material::Plutonium:       allowProb = 0.02;   break;
                            case Material::Dest:            allowProb = 0.005; break;
                            case Material::Bomb:
                            case Material::Nova:
                            case Material::Frost:
                            case Material::Flashbang:       allowProb = 0.50;  break;
                            case Material::Fireworks:
                            case Material::Cluster:         allowProb = 0.015; break;
                            case Material::ChaffBomb:       allowProb = (matter->material == Material::Chaff) ? 0.0 : 0.015; break;
                            default:                        allowProb = 1.0;   break;
                        }
                        if (allowProb >= 1.0 || (allowProb > 0.0 && nextUnit() < allowProb)) {
                            if (matter->lifeId != 0) detachFromOrganism(mh, *matter);
                            if (matter->membraneId != 0) detachFromMembrane(mh, *matter);
                            if (matter->solidGroup != 0 && (!isFuseable(targetMat) || isGas(targetMat))) {
                                detachFromSolidGroup(mh, *matter);
                            }
                            if (matter->material == Material::Phosphor) phosphorEnergy_.erase(mh);
                            // Preserve matter->temperature untouched (e.g. 20 C Steam condenses on phase update).
                            // For Strangelet, also preserve original mass so no mass is created!
                            matter->material = targetMat;
                            if (targetMat != Material::Strangelet) {
                                matter->mass = defaultParticleMass(targetMat);
                            }
                            if (isGas(targetMat)) {
                                initGasState(*matter);
                            } else if (targetMat == Material::Strangelet) {
                                strangeletHandles_.push_back(mh);
                            } else if (targetMat == Material::CosmicDust) {
                                matter->aux0 = std::uniform_int_distribution<int>(1, 12600)(radiationRng_);
                                radioactiveHandles_.push_back(mh);
                            } else if (targetMat == Material::Brimstone) {
                                matter->aux0 = std::uniform_int_distribution<int>(60, brimstonePressureInterval_)(radiationRng_);
                                brimstoneHandles_.push_back(mh);
                            } else if (targetMat == Material::Plutonium) {
                                plutoniumHandles_.push_back(mh);
                            } else if (targetMat == Material::Neutronium) {
                                const int ch = std::clamp(neutroniumCharges_, 0, 100);
                                const int val = neutroniumFixed_
                                    ? (neutroniumValue_ == 0 ? 1 : std::clamp(neutroniumValue_, -50, 50))
                                    : std::clamp(std::abs(neutroniumValue_), 1, 50);
                                matter->aux0 = (ch & 0xFF) | (neutroniumFixed_ ? 0x100 : 0) | (((val + 64) & 0x7F) << 9) | 0x10000;
                                matter->aux1 = 0;
                                neutroniumHandles_.push_back(mh);
                            }
                            if (targetMat == Material::Bremsstrahlite || targetMat == Material::Cryolite ||
                                targetMat == Material::Calorite || targetMat == Material::Brimstone ||
                                targetMat == Material::Plutonium || targetMat == Material::Neutronium ||
                                targetMat == Material::Chronite || targetMat == Material::Strangelet ||
                                isAntimatter(targetMat)) {
                                const char* tname =
                                    targetMat == Material::Bremsstrahlite ? "Bremsstrahlite" :
                                    targetMat == Material::Cryolite       ? "Cryolite" :
                                    targetMat == Material::Calorite       ? "Calorite" :
                                    targetMat == Material::Brimstone      ? "Brimstone" :
                                    targetMat == Material::Plutonium      ? "Plutonium" :
                                    targetMat == Material::Neutronium     ? "Neutronium" :
                                    targetMat == Material::Chronite       ? "Chronite" :
                                    targetMat == Material::Strangelet     ? "Strangelet" : "Antimatter";
                                recordHistory(exclusiveBodyAt(x, y), HistoryCategory::Hazard,
                                              "ntrans:" + std::to_string(static_cast<int>(targetMat)),
                                              std::string(tname) + " formed by neutron transmutation",
                                              float(x), float(y), 300,
                                              std::string(tname) + " via neutron transmutation");
                            } else if (targetMat == Material::Bremsstrahlite) {
                                matter->countdown = std::uniform_int_distribution<int>(100, 300)(radiationRng_);
                                matter->aux0 = std::uniform_int_distribution<int>(40, 120)(radiationRng_);
                                radioactiveHandles_.push_back(mh);
                            } else if (targetMat == Material::Sponge) {
                                matter->aux0 = 0;
                                matter->aux1 = spongeCapacity_;
                            } else if (targetMat == Material::Phosphor) {
                                matter->aux0 = int(std::lround(phosphorWavelength_));
                                matter->aux1 = int(std::lround(phosphorWeight_));
                            } else if (targetMat == Material::Chronite) {
                                matter->aux0 = std::clamp(int(std::lround(chroniteDefaultScale_ * 100.0f)), 1, 1000000);
                                matter->aux1 = chroniteDefaultUseGcm_ ? 1 : 0;
                                chroniteHandles_.push_back(mh);
                                chroniteDirty = true;
                            } else if (targetMat == Material::Bomb || targetMat == Material::Nova ||
                                       targetMat == Material::Quake || targetMat == Material::Frost) {
                                matter->countdown = 0;
                                matter->aux0 = 0;
                            }
                            if (surfaceTensionProperties(targetMat).enabled) {
                                hasMembraneLiquid_ = true;
                                membraneLiquidPool_.push_back(mh);
                            }
                            planetoid_.grid.layer(matter->owner).replace(matter->local.x, matter->local.y, mh, targetMat);
                            if (targetMat == Material::Neutronium) fuseExisting(x, y);
                            planetoid_.grid.disturb(x, y, matter->owner);
                            thermalActive_ = true;
                            ++thermalRevision_;
                            planetoid_.grid.markThermalDirty(x, y, matter->owner);
                            ++visualRevision_;
                        }
                    }
                }
                if (exhausted) {
                    removed = true;
                    break;
                }
                continue;
            }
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
                p.vx = float(p.vx - 2.0 * dot * normX);
                p.vy = float(p.vy - 2.0 * dot * normY);
                p.x = float((x + 0.5) + normX * 1.15);
                p.y = float((y + 0.5) + normY * 1.15);
                pushTrail(p, p.x, p.y);
                stopped = true;
                break;
            }
            // Reflective metallic Chaff foil: scatters incoming photons in random directions!
            if (matter->material == Material::Chaff && nextUnit() < 0.85) {
                const double speed = std::max(0.5, std::hypot(double(p.vx), double(p.vy)));
                const double ang = nextUnit() * 6.283185307179586;
                const double dxOut = std::cos(ang), dyOut = std::sin(ang);
                p.vx = float(dxOut * speed);
                p.vy = float(dyOut * speed);
                p.x = float((x + 0.5) + dxOut * 1.15);
                p.y = float((y + 0.5) + dyOut * 1.15);
                pushTrail(p, p.x, p.y);
                stopped = true;
                break;
            }
            // 0.36.2 Photovoltaic Solar Cell: absorbs visible/UV/higher-energy photons (< 780 nm)
            // and converts them into a 100-strength electrical Spark pulse!
            if (matter->material == Material::SolarCell && p.wavelength < 780.0f) {
                if (matter->aux1 <= 0) {
                    injectSpark(x, y, 100.0f);
                    for (int sdy = -2; sdy <= 2; ++sdy) {
                        for (int sdx = -2; sdx <= 2; ++sdx) {
                            if (sdx * sdx + sdy * sdy > 4) continue;
                            const int sx = x + sdx, sy = y + sdy;
                            if (sx < 0 || sx >= worldW || sy < 0 || sy >= worldH) continue;
                            const ParticleHandle sh = fastAt(sx, sy);
                            if (auto* sq = particles_.get(sh); sq && sq->material == Material::SolarCell) {
                                const bool wasT = (sq->sparkStrength > 0.0f || sq->sparkCooldown > 0 || sq->aux1 > 0);
                                sq->aux1 = std::max(sq->aux1, 18);
                                if (!wasT) activeSparkHandles_.push_back(sh);
                            }
                        }
                    }
                }
                removed = true;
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
            auto optics=opticalProperties(matter->material);
            // Greenhouse gases (CO2, Methane, Steam) selectively absorb outgoing thermal infrared
            // (>= 2000 nm) while staying transparent to incoming visible/near-IR starlight!
            if (p.wavelength >= 2000.0f) {
                if (matter->material == Material::CO2)          { optics.transmission = 0.72f; optics.scattering = 0.04f; }
                else if (matter->material == Material::Methane) { optics.transmission = 0.58f; optics.scattering = 0.04f; }
                else if (matter->material == Material::Steam)   { optics.transmission = 0.70f; optics.scattering = 0.06f; }
            }
            if (optics.transmission > 0.0f || optics.scattering > 0.0f) {
                const bool forcedAbsorb = (forcedX >= 0 && x == forcedX && y == forcedY);
                if (forcedAbsorb) {
                    forcedX = -1; // runVacuumSlice already rolled past both transmission and scattering!
                } else {
                    const double draw=nextUnit();
                    if(draw<optics.transmission) continue;
                    if(draw<optics.transmission+optics.scattering) {
                    if (!organisms_.empty()) {
                        creditOrganismPhoton(x, y, float(p.energy()), true);
                    }
                    const double speed=std::hypot(double(p.vx),double(p.vy)),angle=nextUnit()*2*std::numbers::pi;
                    p.x=float(x+.5); p.y=float(y+.5);
                    pushTrail(p, p.x, p.y);
                    p.vx=float(speed*std::cos(angle)); p.vy=float(speed*std::sin(angle));
                    stopped=true; break;
                    }
                }
            }
            // Cryolite absorbs photons without warming, just as it discards
            // conductive and impact heat.
            if(matter->material==Material::Cryolite) { removed=true; break; }
            // Lead (solid or molten) is a heavy X-ray / gamma-ray shield (wavelength <= 10 nm):
            // absorbs ionizing photons 100% cleanly with attenuated thermal load so bunkers hold up!
            if ((matter->material == Material::Lead || matter->material == Material::MoltenLead) && p.wavelength <= 10.0f) {
                const double hc = capacity(*matter);
                const float nextT = std::min(MaxTemperature, float(double(matter->temperature) + (p.energy() * 0.25) / std::max(1e-6, hc)));
                if (nextT > matter->temperature) {
                    matter->temperature = nextT;
                    ++thermalRevision_;
                    thermalActive_ = true;
                    planetoid_.grid.markThermalDirty(x, y, matter->owner);
                }
                removed = true;
                break;
            }
            // High-energy photon (above IR: wavelength < 700 nm) striking free Plastic has a 33%
            // chance to photolyze it into a BalloonSpore instead of heating up!
            if (matter->material == Material::Plastic && matter->lifeId == 0 && p.wavelength < 700.0f &&
                (radiationRng_() % 3U) == 0U) {
                matter->material = Material::BalloonSpore;
                matter->mass = defaultParticleMass(Material::BalloonSpore);
                planetoid_.grid.layer(matter->owner).replace(matter->local.x, matter->local.y, mh, Material::BalloonSpore);
                planetoid_.grid.disturb(x, y, matter->owner);
                const std::uint64_t bodyId = exclusiveBodyAt(x, y);
                const int evIdx = recordEvolutionEvent(EvolutionEventKind::Abiogenesis, x, y,
                                                       SpeciesId::None, SpeciesId::Balloon, false);
                seedOrigins_[mh] = {bodyId, tickCount_, 0, 0, evIdx};
                ++visualRevision_;
                removed = true;
                break;
            }
            const double heatCapacity=capacity(*matter);
            const double initialEnergy=p.energy();
            // Black Daisy petals act as selective solar collectors: amplify short-wavelength
            // starlight/visible/UV (< 2500 nm) while absorbing ambient planetary thermal IR
            // (>= 2500 nm) at exact 1.0x so they never self-heat in darkness!
            const double effectiveEnergy=(matter->material==Material::BlackPetal && p.wavelength < 2500.0f)
                ? (initialEnergy * 3.5) : initialEnergy;
            const float before=matter->temperature;
            const double room=heatCapacity*(MaxTemperature-before);
            const double requested=std::min(effectiveEnergy,std::max(0.,room));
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
                if (!organisms_.empty()) {
                    creditOrganismPhoton(x, y, float(absorbed), false);
                }
                // High-energy X-ray / gamma ray absorption (wavelength <= 1.0 nm)
                if (p.wavelength <= 1.0f) {
                    const std::uint64_t bid = exclusiveBodyAt(x, y);
                    if (bid != 0ULL) {
                        recordHistory(bid, HistoryCategory::Hazard, "gamma",
                                      "High-energy X-ray/gamma photon absorbed",
                                      float(x), float(y), 180, "High-energy X-ray/gamma burst");
                    }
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
            removeAt(i);
        } else {
            if(!stopped) { p.x=nx; p.y=ny; }
            if (p.hasTrail) trimTrail(p);
        }
    };
    if (initialSize >= 2048 && liquidLightSkip.empty()) {
        thread_local std::array<std::vector<SlowPhotonItem>, ThreadPool::TotalThreads> slowLists;
        std::array<std::uint64_t, ThreadPool::TotalThreads> vacSeeds{};
        for (std::size_t lane = 0; lane < ThreadPool::TotalThreads; ++lane) {
            slowLists[lane].clear();
            vacSeeds[lane] = (static_cast<std::uint64_t>(radiationRng_()) << 32) ^
                             static_cast<std::uint64_t>(radiationRng_()) ^
                             (0x9E3779B97F4A7C15ULL * (lane + 1));
        }
        auto* slowPtr = slowLists.data();
        const auto* seedPtr = vacSeeds.data();
        threadPool().parallelFor(initialSize, [&](std::size_t lane, std::size_t begin, std::size_t end) {
            runVacuumSlice(photons_.data(), ownerData, &planetoid_.grid.free, &grids, cols, fWorldW, fWorldH,
                           begin, end, seedPtr[lane], slowPtr[lane]);
        });
        // Process slow (in-matter / out-of-bounds / trail) indices strictly in
        // descending order so removeAt(idx) swap-pop never disturbs unprocessed indices!
        for (std::size_t lane = ThreadPool::TotalThreads; lane-- > 0; ) {
            const auto& vec = slowLists[lane];
            for (std::size_t k = vec.size(); k-- > 0; ) {
                stepSinglePhoton(vec[k].idx, vec[k].forcedX, vec[k].forcedY);
            }
        }
    } else {
        for (std::size_t i = initialSize; i-- > 0; ) {
            stepSinglePhoton(i);
        }
    }
    if (chroniteDirty) refreshChroniteFields();
    if (liveEnd < initialSize) {
        const std::size_t spawned = photons_.size() - initialSize;
        for (std::size_t k = 0; k < spawned; ++k) {
            photons_[liveEnd + k] = photons_[initialSize + k];
        }
        photons_.resize(liveEnd + spawned);
    }
}
}
