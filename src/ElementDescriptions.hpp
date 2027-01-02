#pragma once
#include "Types.hpp"

namespace ui {

// Single centralized table of mouseover descriptions shown in the bottom UI bar.
// Edit any string here to customize the in-game tooltip text for elements and tools.

inline const char* elementDescription(sim::Material m) {
    switch (m) {
        // --- Powders ---
        case sim::Material::Sand:
            return "Sand: fine silica grains; melts into glass, mixes with hot water into slurry.";
        case sim::Material::Soil:
            return "Soil: organic earth, great for plants; chars into carbon.";
        case sim::Material::Clay:
            return "Clay: sticky, high-repose earth; forms towers.";
        case sim::Material::Slurry:
            return "Slurry: wet mud mixture.";
        case sim::Material::Sandstone:
            return "Sandstone: sedimentary rock.";
        case sim::Material::Granite:
            return "Granite: sturdy igneous rock.";
        case sim::Material::Basalt:
            return "Basalt: dense volcanic rock; carbonates into sandstone.";
        case sim::Material::Olivine:
            return "Olivine: dense mantle mineral; carbonates into sandstone.";
        case sim::Material::Pumice:
            return "Pumice: porous light volcanic rock that floats on water.";
        case sim::Material::Quartz:
            return "Quartz: translucent crystalline silica.";
        case sim::Material::Obsidian:
            return "Obsidian: volcanic glass formed by fast-cooling lava.";
        case sim::Material::Glass:
            return "Glass: transparent silicate solid.";
        case sim::Material::Ice:
            return "Ice: frozen water.";
        case sim::Material::Iron:
            return "Iron: heavy metal.";
        case sim::Material::Gold:
            return "Gold: very dense, inert metal.";
        case sim::Material::Iridium:
            return "Iridium: ultra-dense meteor metal.";
        case sim::Material::Osmium:
            return "Osmium: densest meteor metal.";
        case sim::Material::Lead:
            return "Lead: dense low-melting metal.";
        case sim::Material::Gallium:
            return "Gallium: melts near room temp; molten gallium embrittles fused solids.";
        case sim::Material::Platinum:
            return "Platinum: dense metal; catalyzes many reactions.";
        case sim::Material::Carbon:
            return "Carbon: slow-burning fuel.";
        case sim::Material::Sulfur:
            return "Sulfur: burns in oxygen into smoke, or with hydrogen into sulfuric acid.";
        case sim::Material::Soot:
            return "Soot: fine carbon fallout from smoke.";
        case sim::Material::Wood:
            return "Wood: flammable solid produced by trees.";
        case sim::Material::Leaf:
            return "Leaf: flammable plant matter; decays into rot when not alive.";
        case sim::Material::Fungus:
            return "Fungus: flammable fungal matter; decays into rot when not alive.";
        case sim::Material::Rot:
            return "Rot: decomposing organic matter.";
        case sim::Material::GrassSeed:
            return "Grass Seed: sprouts into living grass on soil in a temperate atmosphere (Shift-click to tune).";
        case sim::Material::TreeSeed:
            return "Tree Seed: sprouts into a living tree on soil, sand, or rock in an atmosphere (Shift-click to tune).";
        case sim::Material::KelpSeed:
            return "Kelp Seed: sinks in water and sprouts into swaying kelp on underwater soil or rock.";
        case sim::Material::Spore:
            return "Spore: sprouts into a mushroom on soil, sand, or rock in an atmosphere.";
        case sim::Material::MossSeed:
            return "Moss Seed: sprouts into shallow moss that replaces surface soil or rock (Shift-click to tune).";
        case sim::Material::MoldSpore:
            return "Mold Spore: sprouts into hardy, colorful mold colonies inside surface rock or soil.";
        case sim::Material::YeastSpore:
            return "Yeast Spore: hardy dormant powder that survives vacuum and wakes into yeast in warm soil.";
        case sim::Material::MethanSpore:
            return "Methanogen Spore: wakes into a warming methanogen in cold CO2/H2 worlds.";
        case sim::Material::ThermoSpore:
            return "Thermophile Spore: wakes into a heat-loving sulfur-breather on warm volcanic worlds.";
        case sim::Material::SerpSpore:
            return "Serpentinizer Spore: wakes into a rock-weathering microbe near basalt/olivine and water.";
        case sim::Material::CarbSpore:
            return "Carbonate Spore: wakes into a cooling carbonate-sinker in warm CO2 atmospheres.";
        case sim::Material::CryoSpore:
            return "Cryo-Lichen Spore: wakes into a chilling frost-weeping microbe in N2/NH3 atmospheres.";
        case sim::Material::BurrowerEgg:
            return "Burrower Egg: hatches into a tunneling lithoworm that carves caves and produces soil.";
        case sim::Material::VineSeed:
            return "Vine Seed: sprouts into a deep-root vine that tunnels toward heat and warms the surface.";
        case sim::Material::CoreSpore:
            return "Core-Eater Spore: wakes into a downward-drilling extremophile that digests metal cores.";
        case sim::Material::BlackPetal:
            return "Black Petal: dark flower petal that absorbs radiation and conducts heat.";
        case sim::Material::WhitePetal:
            return "White Petal: bright flower petal that reflects most incoming radiation.";
        case sim::Material::BlackDaisySeed:
            return "Black Daisy Seed: sprouts into a heat-absorbing black daisy.";
        case sim::Material::WhiteDaisySeed:
            return "White Daisy Seed: sprouts into a light-reflecting white daisy.";
        case sim::Material::Rust:
            return "Rust: oxidized iron powder formed by corrosion or Core-Eater digestion.";
        case sim::Material::FlowerPetal:
            return "Flower Petal: delicate colorful blossom petal that decays into rot after death.";
        case sim::Material::RedFlowerSeed:
            return "Red Flower Seed: sprouts into a rust-eating flower that releases oxygen and rare thermite.";
        case sim::Material::OrangeFlowerSeed:
            return "Orange Flower Seed: sprouts into a wood/rot decomposer that releases methane and rare glue.";
        case sim::Material::YellowFlowerSeed:
            return "Yellow Flower Seed: sprouts into a sulfur-eating bloom that yields phosphor and rare gold.";
        case sim::Material::GreenFlowerSeed:
            return "Green Flower Seed: sprouts into a chlorine-detoxifying flower that yields salt, oxygen, and rare soap.";
        case sim::Material::BlueFlowerSeed:
            return "Blue Flower Seed: sprouts into an ethanol-drinking flower that exhales oxygen and rare gallium.";
        case sim::Material::PurpleFlowerSeed:
            return "Purple Flower Seed: sprouts into a cryo-frontier bloom consuming ammonia for warmth and rare anar.";
        case sim::Material::PodSeed:
            return "Pod Seed: sprouts into a Pitcher Pod that launches seed-filled soap bubbles (and nearby hitchhikers) into space.";
        case sim::Material::FleshSeed:
            return "Flesh Seed: sprouts into a drooping Fleshflower that breathes O2 -> CO2 and draws nearby metals/rust to drop Meat onto the ground.";
        case sim::Material::CosmicDust:
            return "Cosmic Dust: ethereal light interplanetary powder; forms the basis of the interplanetary ecosystem and emits occasional radiation.";
        case sim::Material::Strangelet:
            return "Strangelet: contagious, incredibly dense neon-green strange matter.";
        case sim::Material::Spaghetti:
            return "Spaghetti: golden organic pasta formed by spaghettification.";
        case sim::Material::BlackHole:
            return "Black Hole: a light-bending, matter-consuming singularity. Can be linked to a white hole (Shift-click to configure).";
        case sim::Material::WhiteHole:
            return "White Hole: negative-mass singularity that repels matter and light. Can be the exit to a black hole (Shift-click to configure).";
        case sim::Material::Antisand:
            return "Antisand: antimatter powder; annihilates with normal matter.";
        case sim::Material::Antiwater:
            return "Antiwater: antimatter liquid; annihilates with normal matter.";
        case sim::Material::Antihydrogen:
            return "Antihydrogen: antimatter gas; annihilates with normal matter.";
        case sim::Material::VacuumSeed:
            return "False Vacuum Seed: causes the false vacuum to decay; creates a bubble of true vacuum that rewrites the laws of physics in its range (Shift-click to tune).";
        case sim::Material::Plastic:
            return "Plastic: glossy bluish-white powder; high-energy photons can convert it into Balloon Spores.";
        case sim::Material::Glitter:
            return "Glitter: sparkling mutagenic multicolored powder released when a red balloon pops.";
        case sim::Material::BalloonSpore:
            return "Balloon Spore: sprouts into a tethered buoyant Balloon that sails between worlds carrying helium and seeds.";
        case sim::Material::PlastSpore:
            return "Plastivore Spore: wakes up near Plastic or Soap into a phototrophic microbe that breaks down plastic or soap.";
        case sim::Material::CoralFragment:
            return "Coral Fragment: heat-proof stellar seed; germinates on Starstuff (>= 800 C) into glowing Flare Coral.";
        case sim::Material::Coral:
            return "Coral: alien pink-to-yellow stellar coral tissue that thrives on Starstuff and vanishes cleanly on death.";
        case sim::Material::Meat:
            return "Meat: organic animal tissue dropped on death; chars into Carbon at high temperature.";
        case sim::Material::Bone:
            return "Bone: dense ivory mineral powder dropped on death; calcines into Limestone at high temperature.";
        case sim::Material::Limestone:
            return "Limestone: pale chalky calcium-carbonate stone formed from calcined Bone.";
        case sim::Material::Sponge:
            return "Sponge: absorbs nearby liquids; squeezes out above 100 C or in blasts. Shift-click to tune.";
        case sim::Material::Mirror:
            return "Mirror: 98% directional specular reflector; bounces photon beams across its local surface normal.";
        case sim::Material::Salt:
            return "Salt: dissolves in water and melts ice into brine.";

        // --- Liquids ---
        case sim::Material::Water:
            return "Water: a timeless favorite for oceans, lakes, etc.";
        case sim::Material::Brine:
            return "Brine: salty, denser water. An acquired taste";
        case sim::Material::Ethanol:
            return "Ethanol: light-blue flammable alcohol liquid.";
        case sim::Material::Oil:
            return "Oil: light flammable hydrocarbon liquid.";
        case sim::Material::Lava:
            return "Lava: molten rock.";
        case sim::Material::SulfuricAcid:
            return "Sulfuric Acid: corrodes many materials.";
        case sim::Material::Soap:
            return "Soap: surface-tension liquid that blows interplanetary cargo bubbles (Shift-click to tune).";
        case sim::Material::Glue:
            return "Glue: fuses loose powders into solid clusters.";
        case sim::Material::Mercury:
            return "Mercury: dense liquid metal with high thermal conductivity.";

        // --- Gases ---
        case sim::Material::Steam:
            return "Steam: hot water vapor.";
        case sim::Material::Oxygen:
            return "Oxygen: useful for breathing and fire.";
        case sim::Material::Nitrogen:
            return "Nitrogen: inert atmospheric gas.";
        case sim::Material::Hydrogen:
            return "Hydrogen: the lightest gas.";
        case sim::Material::CO2:
            return "CO2: heavy gas.";
        case sim::Material::Helium:
            return "Helium: a light, inert gas.";
        case sim::Material::Ammonia:
            return "Ammonia: pungent gas, can burn into nitrogen.";
        case sim::Material::Methane:
            return "Methane: flammable hydrocarbon gas.";
        case sim::Material::Chlorine:
            return "Chlorine: heavy reactive green gas.";
        case sim::Material::Fire:
            return "Fire!!";
        case sim::Material::Smoke:
            return "Smoke: the residue of fire";
        case sim::Material::Plasma:
            return "Plasma: ultra-hot purple gas.";
        case sim::Material::Fog: 
            return "Fog: Cloud-forming phase of water; may cause rain or lightning";

        // --- Explosives ---
        case sim::Material::Bomb:
            return "Bomb: your run-of-the mill explosive.";
        case sim::Material::Nova:
            return "Nova: implosion charge triggered by fire, spark, or pressure; draws surroundings inward before a huge blast.";
        case sim::Material::Quake:
            return "Quake: seismic burrower triggered by fire, spark, or pressure; tunnels into rock before detonating underground.";
        case sim::Material::Thermite:
            return "Thermite: tunnels furiously through rock into molten iron on ignition or spark.";
        case sim::Material::Frost:
            return "Frost: cryo-implosion charge triggered by deep cold (< -50 C), spark, or pressure (ignores fire).";
        case sim::Material::Nitroglycerin:
            return "Nitroglycerin: sensitive liquid explosive.";
        case sim::Material::Fuse:
            return "Fuse: fuseable slow-burning cord.";
        case sim::Material::Dest:
            return "DEST: hyper-destructive crimson explosive attracted to high pressure; tunnels inward with 4-pointed shock beams.";
        case sim::Material::Fireworks:
            return "Fireworks: orange pyrotechnic powder; rockets skyward when lit and bursts into a harmless shower of rainbow embers.";
        case sim::Material::ChaffBomb:
            return "Chaff Bomb: low-heat, high-pressure burst that scatters a mass-conserving cloud of light-reflecting Chaff foil.";
        case sim::Material::Chaff:
            return "Chaff: ultra-light shimmering metallic foil strips that flutter in air and scatter incoming photons.";
        case sim::Material::Cluster:
            return "Cluster: pops open on ignition to fling 7 armed mini-bomblets outward in a radial arc.";
        case sim::Material::Flashbang:
            return "Flashbang: low-blast photobomb that unleashes a blinding radial burst of visible and UV photons.";
        case sim::Material::Lightning:
            return "Lightning: branching electrical discharge; heats, blasts, and ignites flammable matter.";

        // --- Radioactive ---
        case sim::Material::Bremsstrahlite:
            return "Bremsstrahlite: sporadically emits ultra-high-energy photons (Shift-click to tune).";
        case sim::Material::Cryolite:
            return "Cryolite: endothermic crystal that continuously cools nearby matter toward absolute zero.";
        case sim::Material::Calorite:
            return "Calorite: exothermic crystal that continuously heats nearby matter.";
        case sim::Material::Brimstone:
            return "Brimstone: subsurface volcanic ore; normally dormant, sporadically wakes and causes eruptions.";
        case sim::Material::Phosphor:
            return "Phosphor: absorbs lower-energy photons & re-emits as green light (Shift-click to tune).";
        case sim::Material::Plutonium: 
            return "Plutonium: a fissile metal which explodes in the presence of neutrons.";
        case sim::Material::Neutronium: 
            return "Neutronium: dense, unstable nuclar matter which decays back into high-intensity neutrons when unfused.";

        // --- Electronics ---
        case sim::Material::Conduit:
            return "Conduit: low-resistance insulated wire; conducts Spark only to itself and other Electronics (breaks into Iron).";
        case sim::Material::TeslaCoil:
            return "Tesla Coil: robust high-voltage coil; emits branching Lightning bolts when energized by Spark.";
        case sim::Material::Battery:
            return "Battery: periodic power cell; pulses Spark into adjacent conductors every 90 ticks (leaks Acid when broken).";
        case sim::Material::Electrode:
            return "Electrode: plasma arc terminal; when sparked, arcs sizzling Plasma to the nearest Electrode within 64 px.";
        case sim::Material::PressurePlate:
            return "Pressure Plate: sensor pad; emits a Spark pulse when stepped on by animals or hit by falling debris/pressure.";
        case sim::Material::Beacon:
            return "Beacon: animal attractor/repulsor; when sparked, steers nearby animals toward or away from it (Shift-click to tune).";
        case sim::Material::Emitter:
            return "Emitter: triggered Photon/Neutron cannon; set angle or auto-track a Solar Cell for relays (Shift-click or LINK).";
        case sim::Material::SolarCell:
            return "Solar Cell: photovoltaic panel; absorbs visible/UV Photons and converts them into a 100-strength Spark pulse.";
        case sim::Material::TempSensor:
            return "Temp Sensor: thermostat; pulses Spark when its temperature crosses a configurable threshold (Shift-click to tune).";
        case sim::Material::Peltier:
            return "Peltier: electric thermal coil; heats or cools its 3x3 neighborhood when sparked (Shift-click to toggle).";
        case sim::Material::Thruster:
            return "Thruster: electric pressure/wind jet; blows a directional plume and nudges fused craft when sparked (Shift-click to aim).";
        case sim::Material::Repeater:
            return "Repeater: signal amplifier; restores any incoming Spark back to full 100 strength with anti-loop cooldown.";
        case sim::Material::Sanctuary:
            return "Sanctuary: powered life-support dome; lifts temp, atmo, and hunger limits for life inside its green ring (breaks into Platinum).";
        case sim::Material::Switch:
            return "Switch: Conduit-only gate; spark via fused Iron turns ON (green), fused Rust turns OFF (red), or Shift-click to toggle.";

        // --- Special ---
        case sim::Material::Starstuff:
            return "Starstuff: dense self-gravitating stellar plasma; absorbs matter as fuel (H->He->C->O->Si->Fe onion shells), sinks dark Iron ash to its core, goes Supernova at high Iron fraction, and decays to Cosmic Dust if left loose.";
        case sim::Material::Adamantite:
            return "Adamantite: immovable, indestructible pinned solid wall.";
        case sim::Material::Anar:
            return "Anar: anti-gravity material repelled by planetoids; forms floating clouds and hollow shellworlds.";
        case sim::Material::Grail:
            return "Grail: pinned artificial gravity anchor; creates a permanent local gravity well (Shift-click to tune).";
        case sim::Material::Chronite:
            return "Chronite: warps radiation, conduction, and reaction rates in a wide field (Shift-click to tune).";

        default:
            return "Phase-shifted or exotic material variant.";
    }
}

inline const char* photonDescription() {
    return "Photon: light/radiation packet; Shift-click to configure wavelength, packet weight & 10-deg beam mode.";
}

inline const char* neutronDescription() {
    return "Neutron: cyan transmuting particle; shifts hit elements by its offset without changing temp (Shift-click to tune).";
}

inline const char* sparkDescription() {
    return "Spark: directional electric current that travels through conductors, losing strength to resistance (Shift-click to tune).";
}

inline const char* toolDescription(int toolIndex) {
    switch (toolIndex) {
        case 0:  return "HEAT: raises temperature of brushed matter.";
        case 1:  return "COOL: lowers temperature of brushed matter.";
        case 2:  return "MIX: stirs and swaps neighboring pixels within the brush.";
        case 3:  return "PGRV +: temporary attractive gravity pull toward the cursor while held.";
        case 4:  return "NGRV -: temporary repulsive anti-gravity push away from the cursor while held.";
        case 5:  return "PUSH: click and drag a planetoid to impart orbital velocity.";
        case 6:  return "STOP: halts the clicked planetoid's velocity immediately.";
        case 7:  return "PLANET: spawns a procedural planetoid (and optional moons) at the cursor.";
        case 8:  return "SET TEMP: clamps brushed pixels to a target temperature (Shift-click to set C).";
        case 9:  return "METEORS: launches a meteor shower (Shift-click to set meteor count 1-30).";
        case 10: return "PRESS +: injects positive pressure / outward blast waves into the pressure grid.";
        case 11: return "PRESS -: injects negative pressure / inward suction into the pressure grid.";
        case 12: return "WIND: drag to blow directional wind currents across gases, liquids, powders & bubbles.";
        case 13: return "COMET: click and drag to launch an icy comet with a glowing tail.";
        case 14: return "BOULDER: drops a fused solid boulder (Shift-click to choose element & size).";
        case 15: return "CRYSTAL: grows a fused crystal spire (Shift-click to choose element & height).";
        case 16: return "LINK: click Black Hole -> White Hole for wormholes, or Emitter -> Solar Cell for tracking relays.";
        case 17: return "MECHANISM: spawns a procedural ancient electrical contraption (overwrites solid pixels).";
        default: return "";
    }
}

} // namespace ui
