#pragma once

#include "Types.hpp"

#include <cstdint>
#include <vector>

namespace sim {

class Simulation;

enum class MechanismKind : std::uint8_t {
    OpticalPlasmaRelay = 0,   // Battery->Emitter => SolarCell->Electrode =(plasma)=> Electrode->Effector
    BlackbodyDelayBridge,     // Battery->Heater/Brimstone warms Sand bead -> glows/heats SolarCell & TempSensor
    ThermalFlipFlop,          // Battery->Switch->Heater + hot TempSensor->Rust(OFF)+Cooler + cold TempSensor->Iron(ON)
    OpticalPinballTriangle,   // 3 floating nodes bouncing colored photons around a compact triangle
    ArcPressureTrigger,       // Dual Electrode plasma arc creates shockwave -> trips perpendicular PressurePlate
    PhosphorCapacitor,        // UV Emitter charges Phosphor; phased Battery dumps flash -> SolarCell->Effector
    BrimstoneVolcanoClock,    // Battery triggers Brimstone eruption -> heats TempSensor + glows into SolarCell
    SwitchAlternator,         // Self-toggling Switch: fires Emitter->SolarCell->Rust(OFF); phased Battery->Iron(ON)
    ChaffShockRelay,          // Battery puffs Chaff -> pressure wave trips PressurePlate->Effector
    SpongeCryoCondenser,      // Battery squeezes Water Sponge beside Peltier chiller + PressurePlate->Beacon
    PlatinumSanctuaryCrown,   // Compact Ouster-style Sanctuary hub + pulsing Platinum prongs + Beacon/Emitter
    NeutronTransmuter,        // Battery->Neutron Emitter aimed at a small Iron/Gold/Granite specimen pad
    TeslaTrident,             // Compact spindly 3px forked lightning spire with Repeater
    PyroSignalPod,            // Battery->Emitter => SolarCell->Fireworks/Chaff optical-triggered pod
    Count
};

struct MechanismPixel {
    int x = 0;
    int y = 0;
    Material material = Material::Conduit;
    bool fused = true;
    int aux0 = 0;       // Optional initial aux0 (e.g., Battery phase, Switch state, Sponge fill)
    Material origin{};  // Optional phaseOrigin (e.g., Sponge stored liquid)
};

enum class MechanismConfigKind : std::uint8_t {
    Emitter,
    LinkSolar,
    TempSensor,
    Beacon,
    Peltier,
    Thruster,
    SwitchState,
    ChargePhosphor,
    BatteryPhase,
};

struct MechanismConfig {
    MechanismConfigKind kind = MechanismConfigKind::Emitter;
    int x = 0;
    int y = 0;
    int x2 = 0;
    int y2 = 0;
    float f0 = 0.0f;
    float f1 = 0.0f;
    float f2 = 0.0f;
    int i0 = 0;
    bool b0 = false;
    bool b1 = false;
};

// Reusable blueprint of a procedural contraption. Can be stamped atomically via
// stampMechanismPlan() or built incrementally pixel-by-pixel by future reefbuilder lifeforms.
struct MechanismPlan {
    MechanismKind kind = MechanismKind::OpticalPlasmaRelay;
    int centerX = 0;
    int centerY = 0;
    std::vector<MechanismPixel> pixels;
    std::vector<MechanismConfig> configs;
};

// Generates a compact, spindly (3px-wide wire) procedural Rube Goldberg contraption near (cx, cy).
// Pass kind < 0 to choose randomly from all MechanismKind archetypes.
MechanismPlan generateMechanismPlan(int cx, int cy, std::uint32_t seed, int kind = -1);

// Stamps a MechanismPlan into the simulation. When overwriteSolid is true, existing pixels
// at target coordinates are erased first so mechanisms can be embedded into planetoids.
bool stampMechanismPlan(Simulation& sim, const MechanismPlan& plan, bool overwriteSolid = true);

} // namespace sim
