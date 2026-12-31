#include "Mechanisms.hpp"
#include "Simulation.hpp"

#include <algorithm>
#include <cmath>
#include <random>
#include <unordered_map>

namespace sim {
namespace {

struct PlanBuilder {
    int cx = 0;
    int cy = 0;
    int rot = 0;   // 0..3 quarter turns
    bool flipX = false;
    std::vector<MechanismPixel> pixels;
    std::vector<MechanismConfig> configs;
    std::unordered_map<std::uint64_t, std::size_t> cellIndex;

    static std::uint64_t cellKey(int x, int y) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32U) |
               static_cast<std::uint32_t>(y);
    }

    Cell toWorld(int lx, int ly) const {
        if (flipX) lx = -lx;
        int rx = lx, ry = ly;
        switch (rot & 3) {
            case 1: rx = -ly; ry = lx; break;
            case 2: rx = -lx; ry = -ly; break;
            case 3: rx = ly;  ry = -lx; break;
            default: break;
        }
        return {cx + rx, cy + ry};
    }

    float toWorldAngle(float localDeg) const {
        const float rad = localDeg * 0.0174532925f;
        float vx = std::cos(rad), vy = std::sin(rad);
        if (flipX) vx = -vx;
        float rx = vx, ry = vy;
        switch (rot & 3) {
            case 1: rx = -vy; ry = vx; break;
            case 2: rx = -vx; ry = -vy; break;
            case 3: rx = vy;  ry = -vx; break;
            default: break;
        }
        float deg = std::atan2(ry, rx) * 57.2957795f;
        if (deg < 0.0f) deg += 360.0f;
        return deg;
    }

    void setPixel(int lx, int ly, Material mat, bool fused = true, int aux0 = 0, Material origin = {}) {
        const Cell w = toWorld(lx, ly);
        const std::uint64_t key = cellKey(w.x, w.y);
        auto it = cellIndex.find(key);
        if (it != cellIndex.end()) {
            auto& existing = pixels[it->second];
            const bool isWireMat = (mat == Material::Conduit || mat == Material::Iron || mat == Material::Rust);
            const bool existingIsComponent = isElectronicsMaterial(existing.material) && existing.material != Material::Conduit;
            if (isWireMat && existingIsComponent) return;
            if (mat == Material::Conduit && existing.material != Material::Conduit) return;
            existing.material = mat;
            existing.fused = fused;
            existing.aux0 = aux0;
            existing.origin = origin;
            return;
        }
        cellIndex[key] = pixels.size();
        pixels.push_back({w.x, w.y, mat, fused, aux0, origin});
    }

    void addPad(int lx, int ly, int w, int h, Material mat, bool fused = true, int aux0 = 0, Material origin = {}) {
        const int x0 = lx - w / 2;
        const int y0 = ly - h / 2;
        for (int dy = 0; dy < h; ++dy)
            for (int dx = 0; dx < w; ++dx)
                setPixel(x0 + dx, y0 + dy, mat, fused, aux0, origin);
    }

    void addWire3(int x0, int y0, int x1, int y1, Material mat = Material::Conduit, bool fused = true) {
        const int dx = x1 - x0;
        const int dy = y1 - y0;
        const int steps = std::max(std::abs(dx), std::abs(dy));
        if (steps == 0) {
            addPad(x0, y0, 3, 3, mat, fused);
            return;
        }
        for (int s = 0; s <= steps; ++s) {
            const float t = float(s) / float(steps);
            const int px = x0 + int(std::lround(float(dx) * t));
            const int py = y0 + int(std::lround(float(dy) * t));
            for (int oy = -1; oy <= 1; ++oy)
                for (int ox = -1; ox <= 1; ++ox)
                    setPixel(px + ox, py + oy, mat, fused);
        }
    }

    void addElbow3(int x0, int y0, int x1, int y1, bool horizFirst, Material mat = Material::Conduit) {
        if (horizFirst) {
            addWire3(x0, y0, x1, y0, mat);
            addWire3(x1, y0, x1, y1, mat);
        } else {
            addWire3(x0, y0, x0, y1, mat);
            addWire3(x0, y1, x1, y1, mat);
        }
    }

    void addBatteryPhase(int lx, int ly, int phase) {
        const Cell w = toWorld(lx, ly);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::BatteryPhase;
        cfg.x = w.x; cfg.y = w.y; cfg.i0 = phase;
        configs.push_back(cfg);
    }

    void addEmitterCfg(int lx, int ly, float localDeg, bool neutron, float wavelength, float packets) {
        const Cell w = toWorld(lx, ly);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::Emitter;
        cfg.x = w.x; cfg.y = w.y;
        cfg.f0 = toWorldAngle(localDeg);
        cfg.f1 = wavelength; cfg.f2 = packets; cfg.b0 = neutron;
        configs.push_back(cfg);
    }

    void addLinkSolar(int ex, int ey, int sx, int sy) {
        const Cell ew = toWorld(ex, ey);
        const Cell sw = toWorld(sx, sy);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::LinkSolar;
        cfg.x = ew.x; cfg.y = ew.y; cfg.x2 = sw.x; cfg.y2 = sw.y;
        configs.push_back(cfg);
    }

    void addTempSensorCfg(int lx, int ly, float threshold, bool triggerAbove) {
        const Cell w = toWorld(lx, ly);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::TempSensor;
        cfg.x = w.x; cfg.y = w.y; cfg.f0 = threshold; cfg.b0 = triggerAbove;
        configs.push_back(cfg);
    }

    void addBeaconCfg(int lx, int ly, bool repel) {
        const Cell w = toWorld(lx, ly);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::Beacon;
        cfg.x = w.x; cfg.y = w.y; cfg.b0 = repel;
        configs.push_back(cfg);
    }

    void addPeltierCfg(int lx, int ly, bool cool) {
        const Cell w = toWorld(lx, ly);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::Peltier;
        cfg.x = w.x; cfg.y = w.y; cfg.b0 = cool;
        configs.push_back(cfg);
    }

    void addSwitchState(int lx, int ly, bool on) {
        const Cell w = toWorld(lx, ly);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::SwitchState;
        cfg.x = w.x; cfg.y = w.y; cfg.b0 = on;
        configs.push_back(cfg);
    }

    void addChargePhosphor(int lx, int ly, float energy) {
        const Cell w = toWorld(lx, ly);
        MechanismConfig cfg;
        cfg.kind = MechanismConfigKind::ChargePhosphor;
        cfg.x = w.x; cfg.y = w.y; cfg.f0 = energy;
        configs.push_back(cfg);
    }

    // Reusable compact effector cap at (lx, ly) aiming outward along outDeg.
    void addRandomEffector(int lx, int ly, float outDeg, std::mt19937& rng, bool allowSanctuary = true) {
        const int pick = int(rng() % (allowSanctuary ? 4U : 3U));
        if (pick == 0) {
            addPad(lx, ly, 3, 3, Material::TeslaCoil);
        } else if (pick == 1) {
            addPad(lx, ly, 3, 3, Material::Emitter);
            static constexpr float Nm[] = {445.0f, 485.0f, 525.0f, 575.0f, 625.0f};
            addEmitterCfg(lx, ly, outDeg, false, Nm[rng() % std::size(Nm)], 10.0f);
        } else if (pick == 2) {
            addPad(lx, ly, 3, 3, Material::Beacon);
            addBeaconCfg(lx, ly, (rng() % 2U) == 0);
        } else {
            addPad(lx, ly, 3, 3, Material::Sanctuary);
        }
    }
};

float pickVividNm(std::mt19937& rng) {
    static constexpr float Nm[] = {435.0f, 475.0f, 515.0f, 560.0f, 600.0f, 645.0f};
    return Nm[rng() % std::size(Nm)];
}

// 1. 3-stage Optical -> Plasma -> Effector chain in ~44x32 px!
void buildOpticalPlasmaRelay(PlanBuilder& b, std::mt19937& rng, int phase) {
    const int optGap = 13 + int(rng() % 5U);
    const int arcGap = 11 + int(rng() % 5U);

    // Stage 1: Battery -> Emitter (left)
    b.addPad(-optGap - 6, -5, 3, 3, Material::Battery);
    b.addBatteryPhase(-optGap - 6, -5, phase);
    b.addElbow3(-optGap - 6, -5, -optGap, -5, true);
    b.addPad(-optGap, -5, 3, 3, Material::Emitter);
    b.addEmitterCfg(-optGap, -5, 0.0f, false, pickVividNm(rng), 12.0f);

    // Stage 2: SolarCell -> Electrode (center-top, separate cluster)
    b.addPad(0, -5, 3, 4, Material::SolarCell);
    b.addWire3(0, -5, 7, -5);
    b.addPad(7, -5, 3, 3, Material::Electrode);
    b.addLinkSolar(-optGap, -5, 0, -5);

    // Stage 3: Receiving Electrode (separate cluster below) -> Effector!
    const int botY = -5 + arcGap;
    b.addPad(7, botY, 3, 3, Material::Electrode);
    b.addWire3(7, botY, 14, botY);
    b.addRandomEffector(14, botY, 0.0f, rng);
}

// 2. Blackbody Thermal-Delay Sand Bridge:
//    Battery -> Brimstone/Peltier heats a Sand thermal bead -> glows blackbody photons into SolarCell
//    AND conducts heat into a TempSensor on the far side!
void buildBlackbodyDelayBridge(PlanBuilder& b, std::mt19937& rng, int phase) {
    // Stage 1: Battery -> Conduit -> Brimstone heater core (triggers eruption -> glows >1000 C!)
    b.addPad(-13, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-13, 0, phase);
    b.addWire3(-13, 0, -6, 0);
    b.addPad(-6, 0, 3, 3, Material::Brimstone);

    // Thermal-delay fused Sand bead touching Brimstone (heats up and emits red-hot blackbody photons!)
    b.addPad(-2, 0, 4, 3, Material::Sand);

    // Fast thermal-conduction tap on bottom of Sand bead: TempSensor -> Peltier cooler + Emitter
    b.addPad(-2, 4, 3, 3, Material::TempSensor);
    b.addTempSensorCfg(-2, 4, 65.0f, true);
    b.addElbow3(-2, 4, -10, 10, false);
    b.addPad(-10, 10, 3, 3, Material::Peltier);
    b.addPeltierCfg(-10, 10, true);

    // Slow blackbody-photon receiver across a tight 6px gap: SolarCell -> TeslaCoil / Sanctuary!
    b.addPad(7, 0, 3, 5, Material::SolarCell);
    b.addWire3(7, 0, 14, 0);
    b.addRandomEffector(14, 0, 0.0f, rng);
}

// 3. Hysteresis Thermal Flip-Flop:
//    Battery -> Switch (ON) -> Heater Peltier + Signal Effector.
//    Hot TempSensor (>36 C) -> fused Rust -> turns Switch OFF + drives Cooler Peltier!
//    Cold TempSensor (<24 C) -> fused Iron -> turns Switch back ON!
void buildThermalFlipFlop(PlanBuilder& b, std::mt19937& rng, int phase) {
    // Main gated power rail
    b.addPad(-14, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-14, 0, phase);
    b.addWire3(-14, 0, -6, 0);
    b.addPad(-6, 0, 3, 3, Material::Switch, true, 1);
    b.addSwitchState(-6, 0, true);
    b.addWire3(-6, 0, 2, 0);
    b.addPad(2, 0, 3, 3, Material::Peltier);
    b.addPeltierCfg(2, 0, false); // Heater!
    // Side effector spur off the switched rail
    b.addElbow3(-1, 0, 10, -8, false);
    b.addRandomEffector(10, -8, 0.0f, rng, false);

    // Hot TempSensor (below Heater, separated by 1px gap so only thermal transfer couples them)
    // -> fused Rust arm into bottom of Switch (disables Switch when hot!) + Cooler Peltier!
    b.addPad(2, 5, 3, 3, Material::TempSensor);
    b.addTempSensorCfg(2, 5, 36.0f, true);
    b.addElbow3(2, 5, -6, 5, true, Material::Rust);
    b.addWire3(-6, 5, -6, 2, Material::Rust);
    b.addWire3(2, 5, 9, 5);
    b.addPad(9, 5, 3, 3, Material::Peltier);
    b.addPeltierCfg(9, 5, true); // Cooler!

    // Cold TempSensor (above Switch) -> fused Iron arm into top of Switch (re-enables when cool!)
    b.addPad(-6, -8, 3, 3, Material::TempSensor);
    b.addTempSensorCfg(-6, -8, 23.0f, false);
    b.addWire3(-6, -8, -6, -2, Material::Iron);
}

// 4. 3-Node Optical Pinball Triangle (tight ~26 px triangle of bouncing colored beams!)
void buildOpticalPinballTriangle(PlanBuilder& b, std::mt19937& rng, int phase) {
    const int r = 13 + int(rng() % 4U);
    // Node A (left): Battery -> Emitter A aimed at Node B (top-right)
    b.addPad(-r - 5, 4, 3, 3, Material::Battery);
    b.addBatteryPhase(-r - 5, 4, phase);
    b.addWire3(-r - 5, 4, -r, 4);
    b.addPad(-r, 4, 3, 3, Material::Emitter);
    b.addEmitterCfg(-r, 4, -35.0f, false, 470.0f, 12.0f);

    // Node B (top-right): SolarCell B -> Emitter B aimed at Node C (bottom-right)
    b.addPad(4, -r + 2, 3, 4, Material::SolarCell);
    b.addWire3(4, -r + 2, 10, -r + 2);
    b.addPad(10, -r + 2, 3, 3, Material::Emitter);
    b.addEmitterCfg(10, -r + 2, 90.0f, false, 530.0f, 12.0f);
    b.addLinkSolar(-r, 4, 4, -r + 2);

    // Node C (bottom-right): SolarCell C -> Effector (TeslaCoil / Sanctuary / 3rd Emitter)
    b.addPad(10, r - 2, 4, 3, Material::SolarCell);
    b.addWire3(10, r - 2, 2, r - 2);
    b.addRandomEffector(2, r - 2, 180.0f, rng);
    b.addLinkSolar(10, -r + 2, 10, r - 2);
}

// 5. Arc-to-PressurePlate Shockwave Relay:
//    Dual Electrode plasma arc (+10 pressure at midpoint) trips a perpendicular PressurePlate!
void buildArcPressureTrigger(PlanBuilder& b, std::mt19937& rng, int phase) {
    const int half = 6 + int(rng() % 3U); // 12..16 px plasma arc gap

    // Left pylon: Battery -> Electrode
    b.addPad(-half - 7, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-half - 7, 0, phase);
    b.addWire3(-half - 7, 0, -half, 0);
    b.addPad(-half, 0, 3, 3, Material::Electrode);

    // Right pylon (separate cluster): Electrode -> small Emitter
    b.addPad(half, 0, 3, 3, Material::Electrode);
    b.addWire3(half, 0, half + 6, 0);
    b.addPad(half + 6, 0, 3, 3, Material::Emitter);
    b.addEmitterCfg(half + 6, 0, 0.0f, false, pickVividNm(rng), 8.0f);

    // Third floating unit: PressurePlate 4px below arc midpoint -> Effector!
    b.addPad(0, 5, 4, 3, Material::PressurePlate);
    b.addWire3(0, 5, 0, 12);
    b.addRandomEffector(0, 12, 90.0f, rng);
}

// 6. Phosphor Optical Capacitor:
//    UV Emitter charges Phosphor; out-of-phase Battery dumps it in a flash -> triggers SolarCell!
void buildPhosphorCapacitor(PlanBuilder& b, std::mt19937& rng, int phase) {
    // Upper arm: Battery 1 -> UV Emitter aimed down at Phosphor
    b.addPad(-9, -11, 3, 3, Material::Battery);
    b.addBatteryPhase(-9, -11, phase);
    b.addWire3(-9, -11, 0, -11);
    b.addPad(0, -11, 3, 3, Material::Emitter);
    b.addEmitterCfg(0, -11, 90.0f, false, 380.0f, 16.0f);

    // Center unit: Phased Battery 2 -> Conduit -> Phosphor crystal (pre-charged!)
    b.addPad(-10, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-10, 0, (phase + 45) % 90);
    b.addWire3(-10, 0, 0, 0);
    b.addPad(0, 0, 3, 3, Material::Phosphor);
    b.addChargePhosphor(0, 0, 80.0f);

    // Right receiver (separate cluster, 6px from Phosphor): SolarCell -> Effector!
    b.addPad(7, 0, 3, 5, Material::SolarCell);
    b.addWire3(7, 0, 14, 0);
    b.addRandomEffector(14, 0, 0.0f, rng);
}

// 7. Brimstone Volcano Clock:
//    Battery triggers Brimstone eruption -> heats TempSensor (Cooler) + glows into SolarCell (TeslaCoil)!
void buildBrimstoneVolcanoClock(PlanBuilder& b, std::mt19937& rng, int phase) {
    b.addPad(-11, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-11, 0, phase);
    b.addWire3(-11, 0, -3, 0);
    b.addPad(-3, 0, 3, 3, Material::Brimstone);

    // Thermal sensor below Brimstone triggers Peltier chiller
    b.addPad(-3, 5, 3, 3, Material::TempSensor);
    b.addTempSensorCfg(-3, 5, 55.0f, true);
    b.addWire3(-3, 5, -3, 11);
    b.addPad(-3, 11, 3, 3, Material::Peltier);
    b.addPeltierCfg(-3, 11, true);

    // Optical receiver across 6px gap catches incandescent eruption glow -> TeslaCoil!
    b.addPad(6, 0, 3, 5, Material::SolarCell);
    b.addWire3(6, 0, 13, 0);
    b.addRandomEffector(13, 0, 0.0f, rng);
}

// 8. Self-Toggling Optical Switch Alternator (visibly flips GREEN <-> RED every cycle!):
//    Battery 1 -> Switch (ON) -> Emitter -> SolarCell -> fused Rust (turns Switch OFF!)
//    Battery 2 (+45 phase) -> fused Iron (turns Switch back ON!)
void buildSwitchAlternator(PlanBuilder& b, std::mt19937& rng, int phase) {
    // Primary rail: Battery 1 -> Switch -> Emitter (right) + side TeslaCoil/Beacon
    b.addPad(-12, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-12, 0, phase);
    b.addWire3(-12, 0, -4, 0);
    b.addPad(-4, 0, 3, 3, Material::Switch, true, 1);
    b.addSwitchState(-4, 0, true);
    b.addWire3(-4, 0, 3, 0);
    b.addPad(3, 0, 3, 3, Material::Emitter);
    b.addEmitterCfg(3, 0, 0.0f, false, pickVividNm(rng), 12.0f);

    // Feedback receiver: SolarCell 10px to the right -> low-resistance Iron bus -> short Rust tip into bottom of Switch!
    b.addPad(13, 0, 3, 4, Material::SolarCell);
    b.addLinkSolar(3, 0, 13, 0);
    b.addElbow3(13, 0, -4, 7, false, Material::Iron);
    b.addWire3(-4, 5, -4, 2, Material::Rust);

    // Re-enabler rail: Battery 2 (+45 phase) -> fused Iron into top of Switch!
    b.addPad(-4, -9, 3, 3, Material::Battery);
    b.addBatteryPhase(-4, -9, (phase + 45) % 90);
    b.addWire3(-4, -9, -4, -2, Material::Iron);
}

// 9. Chaff Shockwave Relay:
//    Battery -> Conduit -> Chaff pocket puffs (+7.5 pressure) -> trips adjacent PressurePlate -> Effector!
void buildChaffShockRelay(PlanBuilder& b, std::mt19937& rng, int phase) {
    b.addPad(-12, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-12, 0, phase);
    b.addWire3(-12, 0, -4, 0);
    // Unfused Chaff pocket tucked between Conduit and PressurePlate
    b.addPad(-1, 0, 3, 3, Material::Chaff, false);

    // Adjacent PressurePlate (4px away) trips on Chaff puff -> Effector!
    b.addPad(5, 0, 3, 4, Material::PressurePlate);
    b.addWire3(5, 0, 12, 0);
    b.addRandomEffector(12, 0, 0.0f, rng);
}

// 10. Sponge Cryo-Condenser:
//     Battery -> water-filled Sponge beside Peltier chiller + PressurePlate -> Beacon/Emitter!
void buildSpongeCryoCondenser(PlanBuilder& b, std::mt19937& rng, int phase) {
    b.addPad(-10, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-10, 0, phase);
    b.addWire3(-10, 0, -2, 0);
    b.addPad(-2, 0, 3, 3, Material::Sponge, true, 5, Material::Water);

    // Upper chiller arm freezes released droplets
    b.addElbow3(-7, 0, -2, -7, false);
    b.addPad(-2, -7, 3, 3, Material::Peltier);
    b.addPeltierCfg(-2, -7, true);

    // Lower PressurePlate catches droplets / splash -> triggers Beacon or Emitter
    b.addPad(-2, 6, 4, 3, Material::PressurePlate);
    b.addWire3(-2, 6, 7, 6);
    b.addRandomEffector(7, 6, 0.0f, rng);
}

// 11. Compact Ouster-style Platinum Sanctuary Crown
void buildPlatinumSanctuaryCrown(PlanBuilder& b, std::mt19937& rng, int phase) {
    b.addPad(0, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(0, 0, phase);
    // Top Sanctuary spire
    b.addWire3(0, 0, 0, -8);
    b.addPad(0, -8, 3, 3, Material::Sanctuary);
    // Left & right Platinum catalysis tendrils
    b.addElbow3(0, 0, -9, -4, true);
    b.addPad(-9, -4, 3, 3, Material::Platinum);
    b.addElbow3(0, 0, 9, -4, true);
    b.addPad(9, -4, 3, 3, Material::Platinum);
    // Bottom Beacon + Emitter tail
    b.addWire3(0, 0, 0, 7);
    b.addPad(0, 7, 3, 3, Material::Beacon);
    b.addBeaconCfg(0, 7, (rng() % 3U) == 0);
}

// 12. Compact Neutron Transmuter Rig
void buildNeutronTransmuter(PlanBuilder& b, std::mt19937& rng, int phase) {
    b.addPad(-12, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-12, 0, phase);
    b.addWire3(-12, 0, -5, 0);
    b.addPad(-5, 0, 3, 3, Material::Emitter);
    b.addEmitterCfg(-5, 0, 0.0f, true, 500.0f, 3.0f); // Neutron mode!

    // Target specimen pad 9px across + SolarCell/TempSensor backing
    static constexpr Material Specimens[] = {Material::Iron, Material::Gold, Material::Granite, Material::Quartz};
    const Material spec = Specimens[rng() % std::size(Specimens)];
    b.addPad(5, 0, 3, 4, spec);
    b.addPad(9, 0, 3, 4, Material::SolarCell);
    b.addWire3(9, 0, 14, 0);
    b.addPad(14, 0, 3, 3, Material::Emitter);
    b.addEmitterCfg(14, 0, 0.0f, false, 470.0f, 9.0f);
}

// 13. Compact Spindly Tesla Trident (25-35 px)
void buildTeslaTrident(PlanBuilder& b, std::mt19937& rng, int phase) {
    const int stem = 6 + int(rng() % 4U);
    const int spread = 7 + int(rng() % 4U);
    b.addPad(0, 4, 3, 3, Material::Battery);
    b.addBatteryPhase(0, 4, phase);
    b.addWire3(0, 4, 0, -stem);
    b.addPad(0, -1, 3, 3, Material::Repeater);
    b.addElbow3(0, -stem, -spread, -stem - 5, true);
    b.addElbow3(0, -stem, spread, -stem - 5, true);
    b.addPad(-spread, -stem - 5, 3, 3, Material::TeslaCoil);
    b.addPad(spread, -stem - 5, 3, 3, Material::TeslaCoil);
    if (rng() % 2U == 0) {
        b.addWire3(0, -stem, 0, -stem - 7);
        b.addPad(0, -stem - 7, 3, 3, Material::TeslaCoil);
    }
}

// 14. Optical-Triggered Pyro Signal Pod:
//     Battery -> Emitter => SolarCell -> Fireworks (or Chaff) pod!
void buildPyroSignalPod(PlanBuilder& b, std::mt19937& rng, int phase) {
    b.addPad(-13, 0, 3, 3, Material::Battery);
    b.addBatteryPhase(-13, 0, phase);
    b.addWire3(-13, 0, -6, 0);
    b.addPad(-6, 0, 3, 3, Material::Emitter);
    b.addEmitterCfg(-6, 0, 0.0f, false, 600.0f, 12.0f);

    // Separate receiver pod 10px away: SolarCell -> Conduit -> Fireworks or Chaff!
    b.addPad(5, 0, 3, 4, Material::SolarCell);
    b.addLinkSolar(-6, 0, 5, 0);
    b.addWire3(5, 0, 11, 0);
    if (rng() % 2U == 0) {
        b.addPad(14, 0, 3, 3, Material::Fireworks, true);
    } else {
        b.addPad(14, 0, 3, 3, Material::Chaff, false);
    }
}

} // namespace

MechanismPlan generateMechanismPlan(int cx, int cy, std::uint32_t seed, int kind) {
    std::mt19937 rng(seed ? seed : 0x5EED1234U);
    const int count = static_cast<int>(MechanismKind::Count);
    const MechanismKind chosen = (kind >= 0 && kind < count)
        ? static_cast<MechanismKind>(kind)
        : static_cast<MechanismKind>(rng() % static_cast<unsigned>(count));

    PlanBuilder b;
    b.cx = cx;
    b.cy = cy;
    b.rot = int(rng() % 4U);
    b.flipX = (rng() % 2U) == 1U;
    const int phase = int(rng() % 90U);

    switch (chosen) {
        case MechanismKind::OpticalPlasmaRelay:     buildOpticalPlasmaRelay(b, rng, phase); break;
        case MechanismKind::BlackbodyDelayBridge:   buildBlackbodyDelayBridge(b, rng, phase); break;
        case MechanismKind::ThermalFlipFlop:        buildThermalFlipFlop(b, rng, phase); break;
        case MechanismKind::OpticalPinballTriangle: buildOpticalPinballTriangle(b, rng, phase); break;
        case MechanismKind::ArcPressureTrigger:     buildArcPressureTrigger(b, rng, phase); break;
        case MechanismKind::PhosphorCapacitor:      buildPhosphorCapacitor(b, rng, phase); break;
        case MechanismKind::BrimstoneVolcanoClock:  buildBrimstoneVolcanoClock(b, rng, phase); break;
        case MechanismKind::SwitchAlternator:       buildSwitchAlternator(b, rng, phase); break;
        case MechanismKind::ChaffShockRelay:        buildChaffShockRelay(b, rng, phase); break;
        case MechanismKind::SpongeCryoCondenser:    buildSpongeCryoCondenser(b, rng, phase); break;
        case MechanismKind::PlatinumSanctuaryCrown: buildPlatinumSanctuaryCrown(b, rng, phase); break;
        case MechanismKind::NeutronTransmuter:      buildNeutronTransmuter(b, rng, phase); break;
        case MechanismKind::TeslaTrident:           buildTeslaTrident(b, rng, phase); break;
        case MechanismKind::PyroSignalPod:          buildPyroSignalPod(b, rng, phase); break;
        default:                                    buildOpticalPlasmaRelay(b, rng, phase); break;
    }

    MechanismPlan plan;
    plan.kind = chosen;
    plan.centerX = cx;
    plan.centerY = cy;
    plan.pixels = std::move(b.pixels);
    plan.configs = std::move(b.configs);
    return plan;
}

bool stampMechanismPlan(Simulation& sim, const MechanismPlan& plan, bool overwriteSolid) {
    if (plan.pixels.empty()) return false;
    const auto& grid = sim.planetoid().grid;
    int placed = 0;

    for (const auto& mp : plan.pixels) {
        if (!grid.inBounds(mp.x, mp.y)) continue;
        if (grid.at(mp.x, mp.y)) {
            if (!overwriteSolid) continue;
            sim.eraseAt(mp.x, mp.y, false);
        }
        const bool ok = mp.fused
            ? sim.spawnFused(mp.material, mp.x, mp.y, 0, mp.origin)
            : sim.spawn(mp.material, mp.x, mp.y, 0, mp.origin);
        if (ok) {
            ++placed;
            if (mp.aux0 != 0 || mp.origin != Material{}) {
                if (auto* p = sim.particles().get(grid.at(mp.x, mp.y))) {
                    if (mp.aux0 != 0) p->aux0 = mp.aux0;
                    if (mp.origin != Material{}) p->phaseOrigin = mp.origin;
                }
            }
        }
    }

    for (const auto& cfg : plan.configs) {
        switch (cfg.kind) {
            case MechanismConfigKind::Emitter: {
                Simulation::EmitterConfig ec = sim.emitterConfigAt(cfg.x, cfg.y);
                ec.angleDeg = cfg.f0;
                ec.wavelength = cfg.f1;
                ec.packets = cfg.f2;
                ec.neutronMode = cfg.b0;
                ec.trackSolar = false;
                ec.targetSolar = 0;
                sim.setEmitterConfigAt(cfg.x, cfg.y, ec);
                break;
            }
            case MechanismConfigKind::LinkSolar:
                sim.linkEmitterToSolar(cfg.x, cfg.y, cfg.x2, cfg.y2);
                break;
            case MechanismConfigKind::TempSensor: {
                Simulation::TempSensorConfig tc = sim.tempSensorConfigAt(cfg.x, cfg.y);
                tc.threshold = cfg.f0;
                tc.triggerBelow = !cfg.b0;
                sim.setTempSensorConfigAt(cfg.x, cfg.y, tc);
                break;
            }
            case MechanismConfigKind::Beacon:
                sim.setBeaconRepelAt(cfg.x, cfg.y, cfg.b0);
                break;
            case MechanismConfigKind::Peltier:
                sim.setPeltierCoolAt(cfg.x, cfg.y, cfg.b0);
                break;
            case MechanismConfigKind::Thruster:
                sim.setThrusterAngleAt(cfg.x, cfg.y, cfg.i0);
                break;
            case MechanismConfigKind::SwitchState:
                if (grid.inBounds(cfg.x, cfg.y)) {
                    if (const auto* sp = sim.particles().get(grid.at(cfg.x, cfg.y));
                        sp && sp->material == Material::Switch && (sp->aux0 != 0) != cfg.b0) {
                        sim.toggleSwitchAt(cfg.x, cfg.y);
                    }
                }
                break;
            case MechanismConfigKind::ChargePhosphor:
                sim.chargePhosphorAt(cfg.x, cfg.y, double(cfg.f0));
                break;
            case MechanismConfigKind::BatteryPhase:
                sim.setBatteryPhaseAt(cfg.x, cfg.y, cfg.i0);
                break;
        }
    }

    return placed > 0;
}

bool Simulation::spawnMechanism(int x, int y, std::uint32_t seed, int kind) {
    const std::uint32_t s = seed ? seed : static_cast<std::uint32_t>(rng_());
    const MechanismPlan plan = generateMechanismPlan(x, y, s, kind);
    return stampMechanismPlan(*this, plan, true);
}

void Simulation::seedMechanisms(std::uint32_t seed) {
    clearSpace();
    if (seed == 0) seed = 0x3700BEEFU;
    setSeed(seed);
    std::mt19937 rng(seed ^ 0xA11CE370U);

    // Arrange 16 compact procedural Rube Goldberg contraptions in a 4x4 deep-space gallery,
    // guaranteeing all 14 MechanismKind archetypes plus 2 randomized extras!
    const int cx = planetoid_.grid.width() / 2;
    const int cy = planetoid_.grid.height() / 2;
    constexpr int Cols = 4;
    constexpr int Rows = 4;
    constexpr int StepX = 165;
    constexpr int StepY = 138;
    const int startX = cx - ((Cols - 1) * StepX) / 2;
    const int startY = cy - ((Rows - 1) * StepY) / 2;

    std::vector<int> kinds;
    const int nKinds = static_cast<int>(MechanismKind::Count);
    for (int k = 0; k < nKinds; ++k) kinds.push_back(k);
    while (int(kinds.size()) < Cols * Rows) kinds.push_back(int(rng() % static_cast<unsigned>(nKinds)));
    std::shuffle(kinds.begin(), kinds.end(), rng);

    int idx = 0;
    for (int r = 0; r < Rows; ++r) {
        for (int c = 0; c < Cols; ++c) {
            const int jx = int(rng() % 25U) - 12;
            const int jy = int(rng() % 21U) - 10;
            const int mx = startX + c * StepX + jx;
            const int my = startY + r * StepY + jy;
            spawnMechanism(mx, my, static_cast<std::uint32_t>(rng()), kinds[idx++]);
        }
    }
}

} // namespace sim
