#include "ToolEditor.hpp"
#include <cmath>
int main() {
    if(sim::PhotonElementId<=sim::materialId(sim::Material::Bremsstrahlite)) return 15;
    const auto pm=ui::photonWavelengthLabel(.0275);
    const auto nm=ui::photonWavelengthLabel(1.0);
    if(!pm.warning || pm.text!="27.5 pm" || nm.warning || nm.text!="1 nm") return 8;
    sim::Simulation world(256,256); world.clearSpace();
    ui::Palette palette;
    // Radioactive (tab 4: y = 70 + 4*23 = 162..183) has BREMS (23, slot 0, row 0), PHOTON (24, slot 1, row 1).
    palette.input({30,172},1280,800,true);
    if(palette.photonTool() || palette.paintMaterial()!=sim::Material::Bremsstrahlite ||
       palette.configurationHit({260,738},1280,800)!=3 ||
       palette.configurationHit({260,762},1280,800)!=2) return 9;
    palette.input({260,762},1280,800,true);
    if(!palette.photonTool()) return 10;
    palette.input({260,738},1280,800,true);
    if(palette.photonTool() || palette.paintMaterial()!=sim::Material::Bremsstrahlite) return 11;
    // Tools (tab 9: y = 70 + 9*23 = 277..298) uses 3-row column-major layout (SET TEMP = index 8 -> col 2 row 2; METEORS = index 9 -> col 3 row 0).
    palette.input({30,286},1280,800,true);
    if(palette.configurationHit({240+2*96+20,786},1280,800)!=1 ||
       palette.configurationHit({240+3*96+20,738},1280,800)!=4) return 20;
    ui::ToolEditor editor;
    editor.kind=1; editor.draft[0]="-273.15";
    if(!editor.apply(palette,world) || std::abs(palette.targetTemperature()-sim::MinTemperature)>.001f) return 1;
    editor.kind=1; editor.draft[0]="-274";
    if(editor.apply(palette,world) || !editor.invalid || !editor.kind) return 2;
    editor.kind=2; editor.draft[0]="3000"; editor.draft[1]="30";
    if(!editor.apply(palette,world) || world.settings().photonWavelength!=3000 || palette.photonWeight()!=30) return 3;
    editor.kind=2; editor.draft[0]="900"; editor.draft[1]="0";
    if(editor.apply(palette,world) || world.settings().photonWavelength!=3000 || palette.photonWeight()!=30) return 4;
    editor.draft[0]="500oops"; editor.draft[1]="1";
    if(editor.apply(palette,world)) return 5;
    // Fractional nanometers survive editor application and invalid input
    // leaves the previous photon configuration unchanged.
    editor.kind=2; editor.draft[0]="0.001234567"; editor.draft[1]="2";
    if(!editor.apply(palette,world) || std::abs(world.settings().photonWavelength-.001234567)>1e-12) return 12;
    editor.kind=2; editor.draft[0]="0.001"; editor.draft[1]="2";
    if(!editor.apply(palette,world) || std::abs(world.settings().photonWavelength-.001)>1e-12) return 13;
    editor.kind=2; editor.draft[0]="0.000999"; editor.draft[1]="2";
    if(editor.apply(palette,world) || std::abs(world.settings().photonWavelength-.001)>1e-12) return 14;
    editor.kind=3; editor.draft[0]="42";
    if(!editor.apply(palette,world) || world.bremsstrahliteWeight()!=42) return 6;
    editor.kind=3; editor.draft[0]="0";
    if(editor.apply(palette,world) || world.bremsstrahliteWeight()!=42) return 7;
    if(palette.meteorCount()!=3) return 16;
    editor.kind=4; editor.draft[0]="7";
    if(!editor.apply(palette,world) || palette.meteorCount()!=7) return 17;
    editor.kind=4; editor.draft[0]="2.5";
    if(editor.apply(palette,world) || palette.meteorCount()!=7) return 18;
    editor.kind=4; editor.draft[0]="31";
    if(editor.apply(palette,world) || palette.meteorCount()!=7) return 19;

    // Verify FROZEN / MOLTEN / GASEOUS checkboxes are mutually exclusive and apply to gases too.
    // Phase boxes at w=1280, h=800 (Strip=94, DescBarHeight=18): x=1176..1272, y = 736/754/772/790.
    palette.input({30,126},1280,800,true); // Gases (tab 2: y = 70 + 2*23 = 116..137)
    palette.input({260,762},1280,800,true); // Oxygen (slot 1, row 1 of col 0)
    if (palette.paintBase() != sim::Material::Oxygen) return 21;
    palette.input({1200,754},1280,800,true); // MOLTEN checkbox
    if (palette.paintMaterial() != sim::Material::LiquidOxygen) return 22;
    palette.input({1200,736},1280,800,true); // FROZEN checkbox (replaces MOLTEN)
    if (palette.paintMaterial() != sim::Material::SolidOxygen) return 23;
    palette.input({1200,772},1280,800,true); // GASEOUS checkbox (replaces FROZEN)
    if (palette.paintMaterial() != sim::Material::Oxygen) return 24;
    palette.input({30,80},1280,800,true); // Powders (tab 0: y = 70..91)
    palette.input({260,762},1280,800,true); // Iron (slot 1, row 1)
    if (palette.paintMaterial() != sim::Material::GaseousIron) return 25;
    palette.input({1200,772},1280,800,true); // Uncheck GASEOUS -> back to base Iron
    if (palette.paintMaterial() != sim::Material::Iron) return 26;

    // Verify centralized element & tool mouseover descriptions cover every element and tool.
    for (const auto& e : ui::Elements) {
        const std::string desc = ui::elementDescription(e.material);
        if (desc.empty() || desc.find("Phase-shifted") != std::string::npos) return 27;
    }
    for (int t = 0; t < 16; ++t) {
        if (std::string(ui::toolDescription(t)).empty()) return 28;
    }
    if (std::string(ui::photonDescription()).empty()) return 29;
}
