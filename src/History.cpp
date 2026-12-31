#include "Simulation.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <string>

namespace sim {
namespace {

const char* tempBucketName(int bucket) {
    switch (bucket) {
        case 0:  return "Cryogenic";
        case 1:  return "Deep Freeze";
        case 2:  return "Glacial";
        case 3:  return "Temperate";
        case 4:  return "Torrid";
        case 5:  return "Scalding";
        case 6:  return "Boiling";
        case 7:  return "Scorching";
        case 8:  return "Incandescent";
        case 9:  return "Molten";
        case 10: return "Vaporized";
        default: return "Unknown";
    }
}

int tempBucketFor(float tempC) {
    if (tempC < -78.0f)  return 0;
    if (tempC < -33.0f)  return 1;
    if (tempC < 0.0f)    return 2;
    if (tempC < 35.0f)   return 3;
    if (tempC < 60.0f)   return 4;
    if (tempC < 100.0f)  return 5;
    if (tempC < 250.0f)  return 6;
    if (tempC < 525.0f)  return 7;
    if (tempC < 1200.0f) return 8;
    if (tempC < 2800.0f) return 9;
    return 10;
}

float bucketLowerBound(int b) {
    static constexpr float Bounds[11] = {
        -1000.0f, -78.0f, -33.0f, 0.0f, 35.0f, 60.0f, 100.0f, 250.0f, 525.0f, 1200.0f, 2800.0f
    };
    return Bounds[std::clamp(b, 0, 10)];
}

float bucketUpperBound(int b) {
    static constexpr float Bounds[11] = {
        -78.0f, -33.0f, 0.0f, 35.0f, 60.0f, 100.0f, 250.0f, 525.0f, 1200.0f, 2800.0f, 100000.0f
    };
    return Bounds[std::clamp(b, 0, 10)];
}

const char* atmoGasLabel(Material m) {
    switch (m) {
        case Material::Nitrogen:      return "Nitrogen";
        case Material::Oxygen:        return "Oxygen";
        case Material::CO2:           return "CO2";
        case Material::Hydrogen:      return "Hydrogen";
        case Material::Helium:        return "Helium";
        case Material::Methane:       return "Methane";
        case Material::Ammonia:       return "Ammonia";
        case Material::Chlorine:      return "Chlorine";
        case Material::Steam:         return "Steam";
        case Material::GaseousSulfur: return "Sulfur Vapor";
        default:                      return "Gas";
    }
}

int atmoGasSlot(Material m) {
    switch (m) {
        case Material::Nitrogen:      return 0;
        case Material::Oxygen:        return 1;
        case Material::CO2:           return 2;
        case Material::Hydrogen:      return 3;
        case Material::Helium:        return 4;
        case Material::Methane:       return 5;
        case Material::Ammonia:       return 6;
        case Material::Chlorine:      return 7;
        case Material::Steam:         return 8;
        case Material::GaseousSulfur: return 9;
        default:                      return -1;
    }
}

Material atmoSlotMaterial(int slot) {
    static constexpr Material Mats[10] = {
        Material::Nitrogen, Material::Oxygen, Material::CO2, Material::Hydrogen,
        Material::Helium, Material::Methane, Material::Ammonia, Material::Chlorine,
        Material::Steam, Material::GaseousSulfur
    };
    return (slot >= 0 && slot < 10) ? Mats[slot] : Material{};
}

} // namespace

std::string Simulation::bodyNameForId(std::uint64_t bodyId) const {
    if (bodyId == 0ULL) return "Deep Space";
    for (const auto& g : planetoid_.field.grids) {
        if (g.body == bodyId) {
            return g.name.empty() ? ("Body #" + std::to_string(bodyId)) : g.name;
        }
    }
    if (auto it = bodyNameCache_.find(bodyId); it != bodyNameCache_.end() && !it->second.empty()) {
        return it->second;
    }
    return "Body #" + std::to_string(bodyId);
}

void Simulation::recordBodyDeath(std::uint64_t bodyId, SpeciesId species, const std::string& cause) {
    if (bodyId == 0ULL || species == SpeciesId::None) return;
    const std::uint64_t key = (bodyId << 8) | static_cast<std::uint64_t>(species);
    lastDeaths_[key] = {tickCount_, cause};
}

void Simulation::recordHistory(std::uint64_t bodyId, HistoryCategory category, const std::string& tag,
                               const std::string& headline, float wx, float wy,
                               int bundleWindow, const std::string& bundlePrefix,
                               const std::string& subLabel) {
    std::string bName = "Deep Space";
    if (bodyId != 0ULL) {
        bName = bodyNameForId(bodyId);
        bodyNameCache_[bodyId] = bName;
    }
    if (bundleWindow > 0 && !tag.empty()) {
        const std::size_t limit = std::min<std::size_t>(history_.size(), 48);
        for (std::size_t k = 0; k < limit; ++k) {
            auto& ev = history_[history_.size() - 1 - k];
            if (ev.bodyId == bodyId && ev.category == category && ev.tag == tag &&
                tickCount_ >= ev.lastTick &&
                (tickCount_ - ev.lastTick) <= static_cast<std::uint64_t>(bundleWindow)) {
                ++ev.count;
                ev.lastTick = tickCount_;
                ev.worldX = wx;
                ev.worldY = wy;
                if (!subLabel.empty()) ++ev.subCounts[subLabel];
                if (!bundlePrefix.empty()) {
                    if (!ev.subCounts.empty()) {
                        const std::string* maj = nullptr;
                        int majCnt = 0;
                        for (const auto& [kName, kCnt] : ev.subCounts) {
                            if (kCnt > majCnt) { majCnt = kCnt; maj = &kName; }
                        }
                        if (maj) {
                            if (ev.subCounts.size() == 1) {
                                ev.headline = *maj + " detonations (" + std::to_string(ev.count) + "x)";
                            } else {
                                ev.headline = bundlePrefix + " (" + std::to_string(ev.count) + "x, mostly " + *maj + ")";
                            }
                        } else {
                            ev.headline = bundlePrefix + " (" + std::to_string(ev.count) + "x)";
                        }
                    } else {
                        ev.headline = bundlePrefix + " (" + std::to_string(ev.count) + "x)";
                    }
                }
                return;
            }
        }
    }
    if (history_.size() >= 2500) {
        history_.erase(history_.begin(), history_.begin() + 250);
    }
    HistoryEvent ev{tickCount_, tickCount_, bodyId, std::move(bName), category, tag, headline, 1, wx, wy, {}};
    if (!subLabel.empty()) ev.subCounts[subLabel] = 1;
    history_.push_back(std::move(ev));
}

void Simulation::updatePlanetaryHistory() {
    const auto& grids = planetoid_.field.grids;
    if (grids.empty()) return;

    struct GridSample {
        double tempSum = 0.0;
        int tempCount = 0;
        int liquidWater = 0;
        int iceCount = 0;
        int lavaCount = 0;
        int brimstoneCount = 0;
        int strangeletCount = 0;
        int atmoTotal = 0;
        std::array<int, 10> atmoBySlot{};
        std::array<int, static_cast<std::size_t>(SpeciesId::Count)> liveSpecies{};
        std::array<int, static_cast<std::size_t>(SpeciesId::Count)> seedSpecies{};
    };
    std::vector<GridSample> samples(grids.size());

    // 0.37.4 On multi-planetoid worlds (> 2 bodies), sample ONE planetoid per call (cycling
    // historyGridCursor_) instead of scanning all 250k+ particles in one tick!
    const bool singleBodyPass = (grids.size() > 2);
    const std::size_t giStart = singleBodyPass ? (historyGridCursor_ % grids.size()) : 0;
    const std::size_t giEnd   = singleBodyPass ? (giStart + 1) : grids.size();
    if (singleBodyPass) historyGridCursor_ = (giStart + 1) % grids.size();

    // Cache names & sample particles owned by each selected planetoid's local grid.
    for (std::size_t gi = giStart; gi < giEnd; ++gi) {
        const auto& g = grids[gi];
        if (g.body == 0ULL) continue;
        if (!g.name.empty()) bodyNameCache_[g.body] = g.name;
        auto& gs = samples[gi];
        if (g.local) {
            const bool stride2 = (g.local->occupiedCount() > 12000);
            g.local->regions([&](const ChunkGrid::Region& r) {
                if (!r.count) return;
                for (int j = 0; j < ChunkGrid::ChunkSize; ++j) {
                    if (stride2 && (j & 1)) continue;
                    for (auto bits = r.rows[j]; bits; bits &= bits - 1) {
                        const int i = std::countr_zero(bits);
                        if (stride2 && (i & 1)) continue;
                        const int cellIdx = j * ChunkGrid::ChunkSize + i;
                        const Material mat = r.materials[cellIdx];
                        const ParticleHandle h = r.cells[cellIdx];
                        const auto* p = particles_.get(h);
                        if (!p || !p->alive) continue;
                        const int wgt = stride2 ? 4 : 1;
                        if (isFreeGas(*p)) {
                            const int slot = atmoGasSlot(mat);
                            if (slot >= 0) {
                                gs.atmoTotal += wgt;
                                gs.atmoBySlot[std::size_t(slot)] += wgt;
                            }
                        } else {
                            gs.tempSum += double(p->temperature) * double(wgt);
                            gs.tempCount += wgt;
                            if (mat == Material::Water || mat == Material::Brine) gs.liquidWater += wgt;
                            else if (mat == Material::Ice) gs.iceCount += wgt;
                            else if (mat == Material::Lava) gs.lavaCount += wgt;
                            else if (mat == Material::Brimstone) gs.brimstoneCount += wgt;
                            else if (mat == Material::Strangelet) gs.strangeletCount += wgt;
                            else if (p->lifeId == 0 && isSeedMaterial(mat)) {
                                const SpeciesId sp = seedTargetSpecies(mat);
                                if (sp != SpeciesId::None) gs.seedSpecies[static_cast<std::size_t>(sp)] += wgt;
                            }
                        }
                    }
                }
            });
        }
    }

    // Count living organisms & animals for the sampled body(ies).
    const std::uint64_t targetBody = singleBodyPass ? grids[giStart].body : 0ULL;
    for (const auto& org : organisms_) {
        if (!org.alive || org.body.empty()) continue;
        const auto* rp = particles_.get(org.body[0]);
        if (!rp || !rp->alive) continue;
        const std::uint64_t bid = exclusiveBodyAt(rp->x(), rp->y());
        if (bid == 0ULL || (singleBodyPass && bid != targetBody)) continue;
        for (std::size_t gi = giStart; gi < giEnd; ++gi) {
            if (grids[gi].body == bid) {
                ++samples[gi].liveSpecies[static_cast<std::size_t>(org.species)];
                break;
            }
        }
    }
    for (const auto& a : animals_) {
        if (!a.alive) continue;
        float ax = 0.0f, ay = 0.0f;
        animalWorldPos(a, ax, ay);
        const std::uint64_t bid = exclusiveBodyAt(int(std::lround(ax)), int(std::lround(ay)));
        if (bid == 0ULL || (singleBodyPass && bid != targetBody)) continue;
        for (std::size_t gi = giStart; gi < giEnd; ++gi) {
            if (grids[gi].body == bid) {
                ++samples[gi].liveSpecies[static_cast<std::size_t>(a.species)];
                break;
            }
        }
    }

    // Compare each sampled body against its tracked BodyHistoryState.
    for (std::size_t gi = giStart; gi < giEnd; ++gi) {
        const auto& g = grids[gi];
        if (g.body == 0ULL || g.isBlackHole || g.isWhiteHole) continue;
        const auto& gs = samples[gi];
        if (gs.tempCount < 15) continue;
        auto& st = bodyHistoryState_[g.body];
        const float cx = float(g.center.x), cy = float(g.center.y);
        const float meanT = float(gs.tempSum / double(gs.tempCount));

        // Compute current ocean state & dominant atmosphere gas.
        int curOcean = 0;
        if (gs.liquidWater >= 60) curOcean = 1;
        else if (gs.iceCount >= 60 && gs.liquidWater < 15) curOcean = 2;

        int domSlot = -1, domCnt = 0;
        for (int s = 0; s < 10; ++s) {
            if (gs.atmoBySlot[std::size_t(s)] > domCnt) {
                domCnt = gs.atmoBySlot[std::size_t(s)];
                domSlot = s;
            }
        }
        const Material curDomAtmo = (gs.atmoTotal >= 25 && domSlot >= 0) ? atmoSlotMaterial(domSlot) : Material{};

        if (!st.initialized) {
            st.initialized = true;
            st.tempBucket = tempBucketFor(meanT);
            st.pendingTempBucket = st.tempBucket;
            st.pendingTempCount = 0;
            st.oceanState = curOcean;
            st.dominantAtmo = curDomAtmo;
            st.atmoCount = gs.atmoTotal;
            st.lastOrbitPrimary = g.orbitPrimary;
            for (std::size_t sp = 1; sp < st.speciesPresent.size(); ++sp) {
                st.speciesPresent[sp] = (gs.liveSpecies[sp] > 0);
            }
            continue;
        }

        // 1. Temperature regime transitions (with +/- 4 C hysteresis & 2-sample dwell).
        int rawBucket = tempBucketFor(meanT);
        if (rawBucket != st.tempBucket && st.tempBucket >= 0) {
            const float lo = bucketLowerBound(st.tempBucket);
            const float hi = bucketUpperBound(st.tempBucket);
            if (meanT >= lo - 4.0f && meanT <= hi + 4.0f) rawBucket = st.tempBucket;
        }
        if (rawBucket != st.tempBucket) {
            if (rawBucket == st.pendingTempBucket) {
                ++st.pendingTempCount;
            } else {
                st.pendingTempBucket = rawBucket;
                st.pendingTempCount = 1;
            }
            if (st.pendingTempCount >= 2) {
                const bool warmed = rawBucket > st.tempBucket;
                char buf[96];
                std::snprintf(buf, sizeof(buf), "%s to %s (%.0f C)",
                              warmed ? "Warmed" : "Cooled", tempBucketName(rawBucket), meanT);
                recordHistory(g.body, HistoryCategory::Climate, "temp", buf, cx, cy);
                st.tempBucket = rawBucket;
                st.pendingTempCount = 0;
            }
        } else {
            st.pendingTempBucket = st.tempBucket;
            st.pendingTempCount = 0;
        }

        // 2. Ocean / Ice-Age transitions.
        if (curOcean != st.oceanState) {
            if (curOcean == 1 && st.oceanState == 0) {
                recordHistory(g.body, HistoryCategory::Climate, "ocean", "Liquid oceans formed", cx, cy);
            } else if (curOcean == 1 && st.oceanState == 2) {
                recordHistory(g.body, HistoryCategory::Climate, "ocean", "Oceans thawed from ice", cx, cy);
            } else if (curOcean == 2 && st.oceanState == 1) {
                recordHistory(g.body, HistoryCategory::Climate, "ocean", "Oceans froze over (Snowball)", cx, cy);
            } else if (curOcean == 0 && st.oceanState == 1 && gs.liquidWater < 15) {
                recordHistory(g.body, HistoryCategory::Climate, "ocean",
                              meanT > 80.0f ? "Oceans boiled away" : "Oceans lost", cx, cy);
            }
            st.oceanState = curOcean;
        }

        // 3. Atmosphere composition shifts.
        if (st.atmoCount >= 40 && gs.atmoTotal < 12) {
            recordHistory(g.body, HistoryCategory::Climate, "atmo", "Atmosphere lost (Vacuum)", cx, cy);
            st.dominantAtmo = Material{};
            st.atmoCount = gs.atmoTotal;
        } else if (st.atmoCount < 12 && gs.atmoTotal >= 40 && curDomAtmo != Material{}) {
            recordHistory(g.body, HistoryCategory::Climate, "atmo",
                          std::string("Atmosphere formed (") + atmoGasLabel(curDomAtmo) + "-rich)", cx, cy);
            st.dominantAtmo = curDomAtmo;
            st.atmoCount = gs.atmoTotal;
        } else if (gs.atmoTotal >= 35 && curDomAtmo != Material{} && curDomAtmo != st.dominantAtmo &&
                   domCnt * 100 >= gs.atmoTotal * 48) {
            const int pct = (domCnt * 100) / std::max(1, gs.atmoTotal);
            recordHistory(g.body, HistoryCategory::Climate, "atmo",
                          std::string("Atmosphere shifted to ") + atmoGasLabel(curDomAtmo) +
                              " (" + std::to_string(pct) + "%)", cx, cy);
            st.dominantAtmo = curDomAtmo;
            st.atmoCount = gs.atmoTotal;
        } else {
            st.atmoCount = gs.atmoTotal;
        }

        // 4. Volcanic eruption detection (Brimstone world putting fresh Lava onto the crust).
        if (gs.brimstoneCount > 0 && gs.lavaCount >= 6 &&
            (st.lastEruptionTick == 0ULL || tickCount_ - st.lastEruptionTick >= 400ULL)) {
            st.lastEruptionTick = tickCount_;
            recordHistory(g.body, HistoryCategory::Climate, "volcano", "Volcanic eruption", cx, cy, 400, "Volcanic eruptions");
        }

        // 5. Orbital capture / escape.
        if (g.orbitPrimary != st.lastOrbitPrimary) {
            if (g.orbitPrimary != 0ULL) {
                recordHistory(g.body, HistoryCategory::Cosmic, "orbit",
                              "Captured into orbit around " + bodyNameForId(g.orbitPrimary), cx, cy);
            } else if (st.lastOrbitPrimary != 0ULL) {
                recordHistory(g.body, HistoryCategory::Cosmic, "orbit",
                              "Escaped orbit of " + bodyNameForId(st.lastOrbitPrimary), cx, cy);
            }
            st.lastOrbitPrimary = g.orbitPrimary;
        }

        // 6. Species presence, extinctions (with cause), & Mass Extinctions!
        for (std::size_t spIdx = 1; spIdx < st.speciesPresent.size(); ++spIdx) {
            const auto sp = static_cast<SpeciesId>(spIdx);
            const bool aliveNow = gs.liveSpecies[spIdx] > 0;
            if (aliveNow) {
                st.speciesZeroTicks[spIdx] = 0;
                if (!st.speciesPresent[spIdx]) {
                    st.speciesPresent[spIdx] = true;
                }
            } else if (st.speciesPresent[spIdx]) {
                const int stepTicks = singleBodyPass ? int(30U * grids.size()) : 180;
                st.speciesZeroTicks[spIdx] += stepTicks;
                const bool noSeeds = (gs.seedSpecies[spIdx] == 0);
                if (noSeeds || st.speciesZeroTicks[spIdx] >= 360) {
                    st.speciesPresent[spIdx] = false;
                    st.speciesZeroTicks[spIdx] = 0;
                    const std::uint64_t dkey = (g.body << 8) | static_cast<std::uint64_t>(sp);
                    std::string cause = "Unknown";
                    if (auto dit = lastDeaths_.find(dkey); dit != lastDeaths_.end()) {
                        cause = dit->second.cause;
                    }
                    recordHistory(g.body, HistoryCategory::Life,
                                  "extinct:" + std::to_string(spIdx),
                                  std::string(speciesSpec(sp).name) + " went extinct (" + cause + ")",
                                  cx, cy);
                    st.recentExtinctionTicks.push_back(tickCount_);
                    std::erase_if(st.recentExtinctionTicks, [&](std::uint64_t tk) {
                        return tickCount_ > tk + 400ULL;
                    });
                    if (st.recentExtinctionTicks.size() >= 3 &&
                        (st.lastMassExtinctionTick == 0ULL || tickCount_ - st.lastMassExtinctionTick >= 400ULL)) {
                        st.lastMassExtinctionTick = tickCount_;
                        recordHistory(g.body, HistoryCategory::Life, "mass_extinct",
                                      "Mass extinction (" + std::to_string(st.recentExtinctionTicks.size()) + " species lost)",
                                      cx, cy);
                    }
                }
            }
        }

        // 7. Strangelet full-consumption check: once >= 90% Strangelet, log one final milestone
        // and suppress further per-conversion Strangelet outbreak alerts for this body.
        if (!st.strangeletConsumed && gs.tempCount >= 20 && gs.strangeletCount * 10 >= gs.tempCount * 9) {
            st.strangeletConsumed = true;
            recordHistory(g.body, HistoryCategory::Hazard, "strangelet_done",
                          "World fully consumed by Strangelets", cx, cy);
        }

        // 8. False vacuum interaction: check if an active vacuum decay bubble overlaps this world.
        if (!vacuumFields_.empty()) {
            for (const auto& vf : vacuumFields_) {
                const float d = std::hypot(float(vf.x) - cx, float(vf.y) - cy);
                if (d <= vf.radius + 24.0f) {
                    recordHistory(g.body, HistoryCategory::Hazard, "vacuum",
                                  "False vacuum bubble engulfed world", cx, cy, 600, "False vacuum interaction");
                    break;
                }
            }
        }
    }
}

} // namespace sim
