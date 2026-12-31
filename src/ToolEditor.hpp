#pragma once
#include "Palette.hpp"
#include <array>
#include <bit>
#include <cctype>
#include <cerrno>
#include <cstdlib>
#include <string>

namespace ui {
// A small reusable editor for configurable palette tools. Values are applied
// only after all fields validate, so an unfinished edit never changes the brush.
struct ToolEditor {
    int kind=0, focus=0;
    bool selectAll=true, invalid=false;
    bool draggingSlider=false;
    bool bubbleModeDraft=false;
    bool photonBeamDraft=false;
    bool photosynthDraft=false;
    bool chroniteGcmDraft=false;
    bool chroniteRadOnlyDraft=false;
    bool animalAdultDraft=false;
    bool spaghettifyDraft=true;
    bool vacuumUnlimitedDraft=false;
    bool neutronFixedDraft=false;
    bool emitterNeutronDraft=false;
    bool emitterTrackSolarDraft=false;
    sim::ParticleHandle emitterTargetSolarDraft=0;
    bool tempSensorBelowDraft=false;
    bool toggleModeDraft=false; // Beacon (repel) / Peltier (cool)
    std::uint32_t vacuumLawsDraft=0;
    bool singularityIsWhite=false;

    struct VacuumLawOption { std::uint32_t bit; const char* label; };
    static constexpr VacuumLawOption VacuumLawOptions[] = {
        {sim::Simulation::VacuumInvertedGravity,   "Anti-Grav"},
        {sim::Simulation::VacuumVortexGravity,     "Vortex"},
        {sim::Simulation::VacuumSquareGravity,     "Square-Grav"},
        {sim::Simulation::VacuumQuadrupoleGravity, "Quadrupole"},
        {sim::Simulation::VacuumSpringGravity,     "Spring-Grav"},
        {sim::Simulation::VacuumCheckerGravity,    "Checker-Grav"},
        {sim::Simulation::VacuumZeroGravity,       "Zero-G"},
        {sim::Simulation::VacuumLiquefyTerrain,    "Liquefy"},
        {sim::Simulation::VacuumSolidifyFluids,    "Solidify"},
        {sim::Simulation::VacuumAxisConstrain,     "Axis-Lock"},
        {sim::Simulation::VacuumAntiBuoyancy,      "Anti-Buoy"},
        {sim::Simulation::VacuumSelfRepel,         "Self-Repel"},
        {sim::Simulation::VacuumPopcorn,           "Popcorn"},
        {sim::Simulation::VacuumGameOfLife,        "Game-Of-Life"},
        {sim::Simulation::VacuumScrambledPhases,   "Phase-Scram"},
        {sim::Simulation::VacuumInvertedHeat,      "Maxwell-Heat"},
        {sim::Simulation::VacuumHeatDiode,         "Heat-Diode"},
        {sim::Simulation::VacuumElementRemap,      "Elem-Remap"},
        {sim::Simulation::VacuumElementDrift,      "Elem-Drift"},
        {sim::Simulation::VacuumSlowMo,            "Slow-Mo"},
        {sim::Simulation::VacuumFastMo,            "Fast-Mo"},
        {sim::Simulation::VacuumPhotonShift,       "Light-Shift"},
        {sim::Simulation::VacuumLiquidLight,       "Liquid-Light"},
        {sim::Simulation::VacuumSnowglobe,         "Snowglobe"},
        {sim::Simulation::VacuumInvertColors,      "Invert-Cols"},
        {sim::Simulation::VacuumCirclePixels,      "Circle-Px"},
        {sim::Simulation::VacuumRainbow,           "Rainbow"},
        {sim::Simulation::VacuumTurbulence,        "Turbulence"},
        {sim::Simulation::VacuumSpontaneousLife,   "Auto-Garden"},
        {sim::Simulation::VacuumColorSort,         "Color-Sort"},
    };
    Rectangle vacuumLawBox(int idx) const {
        const int col = idx % 3;
        const int row = idx / 3;
        return rect(18.f + float(col) * 130.f, 148.f + float(row) * 24.f, 124.f, 20.f);
    }
    std::uint64_t singularityBodyId=0;
    int sizeDraft=3;
    int worldCellX=0, worldCellY=0;
    Vector2 origin{};
    std::array<std::string,2> draft;

    Rectangle rect(float x,float y,float w,float h) const { return {origin.x+x,origin.y+y,w,h}; }
    bool isShapeTool() const { return kind==5 || kind==6; }
    bool isSoapTool() const { return kind==7; }
    bool isSpongeTool() const { return kind==8; }
    bool isPlantTool() const { return kind>=10 && kind<=12; }
    bool isAnimalTool() const { return kind==15; }
    bool isToggleOnlyTool() const { return kind==27 || kind==28 || kind==29 || kind==30; }
    sim::SpeciesId plantSpecies() const {
        return kind==10 ? sim::SpeciesId::Grass : (kind==11 ? sim::SpeciesId::Tree : sim::SpeciesId::Moss);
    }
    int fields() const { return (kind==2 || kind==9 || kind==20 || kind==21 || kind==23 || kind==24) ? 2 : 1; }
    int minSize() const { return kind==5 ? 2 : (kind==7 ? 4 : (kind==8 ? 1 : 6)); }
    int maxSize() const { return kind==5 ? 8 : (kind==7 ? 16 : (kind==8 ? 40 : 22)); }

    static std::string normalizeName(const std::string& raw) {
        std::size_t a=0, b=raw.size();
        while(a<b && std::isspace(static_cast<unsigned char>(raw[a]))) ++a;
        while(b>a && std::isspace(static_cast<unsigned char>(raw[b-1]))) --b;
        std::string out;
        out.reserve(b-a);
        for(std::size_t i=a;i<b;++i) out.push_back(static_cast<char>(std::toupper(static_cast<unsigned char>(raw[i]))));
        return out;
    }

    static bool resolveFuseableMaterial(const std::string& raw, sim::Material& out) {
        const std::string norm = normalizeName(raw);
        if(norm.empty() || norm=="RANDOM" || norm=="NONE") { out = sim::Material{}; return true; }
        for(const auto& e : Elements) {
            if(sim::isFuseable(e.material) && norm == normalizeName(e.name)) { out = e.material; return true; }
        }
        for(int id = sim::MinMaterialId; id < sim::MaterialCount; ++id) {
            const auto m = static_cast<sim::Material>(id);
            if(!sim::isFuseable(m)) continue;
            const char* mn = materialName(m);
            if(mn && std::string(mn) != "UNKNOWN" && norm == normalizeName(mn)) { out = m; return true; }
        }
        return false;
    }

    void open(int which,const Palette& palette,const sim::Simulation& world,Vector2 mouse) {
        kind=which; focus=0; selectAll=true; invalid=false; draggingSlider=false;
        const float w = which==19 ? 426.f : 368.f;
        const float h = which==19 ? 444.f : (which==2 || which==13 || which==14 || which==20 || which==21 || which==23 || which==24) ? 236.f : (which==5 || which==6 || which==7 || which==9 || which==16 || which==25 || which==26) ? 192.f : 142.f;
        origin={std::clamp(mouse.x,Sidebar+8.f,GetScreenWidth()-w),
                std::clamp(mouse.y-h,8.f,GetScreenHeight()-Strip-(h-2.f))};
        if(kind==1) draft[0]=TextFormat("%.2f",palette.targetTemperature());
        else if(kind==3) draft[0]=TextFormat("%.6g",world.bremsstrahliteWeight());
        else if(kind==4) draft[0]=TextFormat("%d",palette.meteorCount());
        else if(kind==5) {
            draft[0]=palette.boulderMaterial()==sim::Material{} ? "" : materialName(palette.boulderMaterial());
            sizeDraft=palette.boulderSize();
        } else if(kind==6) {
            draft[0]=palette.crystalMaterial()==sim::Material{} ? "" : materialName(palette.crystalMaterial());
            sizeDraft=palette.crystalSize();
        } else if(kind==7) {
            bubbleModeDraft=palette.soapBubbleMode();
            sizeDraft=palette.soapBubbleSize();
        } else if(kind==8) {
            sizeDraft=world.spongeCapacity();
        } else if(kind==9) {
            draft[0]=TextFormat("%.6g",world.phosphorWavelength());
            draft[1]=TextFormat("%.6g",world.phosphorWeight());
        } else if(isPlantTool()) {
            photosynthDraft=world.photosynthesisEnabled(plantSpecies());
        } else if(isAnimalTool()) {
            animalAdultDraft=palette.animalAdultMode();
        } else if(kind==13) {
            draft[0]=TextFormat("%.6g",world.chroniteDefaultScale());
            chroniteGcmDraft=world.chroniteDefaultUseGcm();
            chroniteRadOnlyDraft=world.chroniteDefaultRadiationOnly();
        } else if(kind==16) {
            draft[0]=TextFormat("%.6g",world.defaultBlackHoleMass());
            spaghettifyDraft=world.defaultBlackHoleSpaghettify();
        } else if(kind==17) {
            draft[0]=TextFormat("-%.6g",world.defaultWhiteHoleMass());
        } else if(kind==19) {
            draft[0]=TextFormat("%.0f",world.defaultVacuumRange());
            vacuumUnlimitedDraft=world.defaultVacuumUnlimited();
            vacuumLawsDraft=world.defaultVacuumLaws();
        } else if(kind==20) {
            draft[0]=TextFormat("%d",world.neutronDispenserCharges());
            draft[1]=TextFormat("%d",world.neutronDispenserValue());
            neutronFixedDraft=world.neutronDispenserFixed();
        } else if(kind==21) {
            draft[0]=TextFormat("%d",world.neutroniumCharges());
            draft[1]=TextFormat("%d",world.neutroniumValue());
            neutronFixedDraft=world.neutroniumFixed();
        } else if(kind==22) {
            draft[0]=TextFormat("%.0f",world.sparkDefaultStrength());
        } else if(kind==23) {
            const auto& ec = world.defaultEmitterConfig();
            draft[0]=TextFormat("%.0f",ec.angleDeg);
            draft[1]=TextFormat("%.6g",ec.wavelength);
            emitterNeutronDraft=ec.neutronMode;
            emitterTrackSolarDraft=ec.trackSolar;
            emitterTargetSolarDraft=0;
        } else if(kind==25) {
            const auto& tc = world.defaultTempSensorConfig();
            draft[0]=TextFormat("%.1f",tc.threshold);
            tempSensorBelowDraft=tc.triggerBelow;
        } else if(kind==27) {
            toggleModeDraft=world.defaultBeaconRepel();
        } else if(kind==29) {
            toggleModeDraft=world.defaultPeltierCool();
        } else if(kind==31) {
            draft[0]=TextFormat("%d",world.defaultThrusterAngle());
        } else {
            draft[0]=TextFormat("%.12g",world.settings().photonWavelength);
            draft[1]=TextFormat("%.6g",palette.photonWeight());
            photonBeamDraft=palette.photonBeam();
        }
    }
    void openSingularityWorld(std::uint64_t bodyId,bool isWhite,const sim::Simulation& world,Vector2 mouse) {
        kind=18; focus=0; selectAll=true; invalid=false; draggingSlider=false;
        singularityBodyId=bodyId; singularityIsWhite=isWhite;
        const float h = isWhite ? 142.f : 192.f;
        origin={std::clamp(mouse.x,Sidebar+8.f,GetScreenWidth()-368.f),
                std::clamp(mouse.y-h,8.f,GetScreenHeight()-Strip-(h-2.f))};
        draft[0].clear();
        spaghettifyDraft=true;
        std::uint64_t partnerId=0;
        for(const auto& g : world.field().grids) {
            if(g.body==bodyId) {
                partnerId=g.linkedBody;
                spaghettifyDraft=g.spaghettify;
                break;
            }
        }
        if(partnerId!=0) {
            for(const auto& g : world.field().grids) {
                if(g.body==partnerId) { draft[0]=g.name; break; }
            }
        }
    }
    void openChroniteWorld(int wx,int wy,const sim::Simulation& world,Vector2 mouse) {
        kind=14; focus=0; selectAll=true; invalid=false; draggingSlider=false;
        worldCellX=wx; worldCellY=wy;
        const float h = 192.f;
        origin={std::clamp(mouse.x,Sidebar+8.f,GetScreenWidth()-368.f),
                std::clamp(mouse.y-h,8.f,GetScreenHeight()-Strip-(h-2.f))};
        const auto hCell = world.planetoid().grid.at(wx, wy);
        const auto* p = world.particles().get(hCell);
        const float cur = (p && p->material == sim::Material::Chronite)
            ? world.chroniteScaleOf(hCell) : world.chroniteDefaultScale();
        chroniteGcmDraft = (p && p->material == sim::Material::Chronite)
            ? world.chroniteUseGcmOf(hCell) : world.chroniteDefaultUseGcm();
        chroniteRadOnlyDraft = (p && p->material == sim::Material::Chronite)
            ? world.chroniteRadiationOnlyOf(hCell) : world.chroniteDefaultRadiationOnly();
        draft[0]=TextFormat("%.6g",cur);
    }
    void openElectronicsWorld(int which,int wx,int wy,const sim::Simulation& world,Vector2 mouse) {
        kind=which; focus=0; selectAll=true; invalid=false; draggingSlider=false;
        worldCellX=wx; worldCellY=wy;
        const float h = (which==24) ? 236.f : (which==26) ? 192.f : 142.f;
        origin={std::clamp(mouse.x,Sidebar+8.f,GetScreenWidth()-368.f),
                std::clamp(mouse.y-h,8.f,GetScreenHeight()-Strip-(h-2.f))};
        const auto* p = world.particles().get(world.planetoid().grid.at(wx,wy));
        if(which==24) {
            const auto ec = world.emitterConfigAt(wx,wy);
            draft[0]=TextFormat("%.0f",ec.angleDeg);
            draft[1]=TextFormat("%.6g",ec.wavelength);
            emitterNeutronDraft=ec.neutronMode;
            emitterTrackSolarDraft=ec.trackSolar;
            emitterTargetSolarDraft=ec.targetSolar;
        } else if(which==26) {
            const auto tc = world.tempSensorConfigAt(wx,wy);
            draft[0]=TextFormat("%.1f",tc.threshold);
            tempSensorBelowDraft=tc.triggerBelow;
        } else if(which==28) {
            toggleModeDraft = p ? (p->aux0 != 0) : world.defaultBeaconRepel();
        } else if(which==30) {
            toggleModeDraft = p ? (p->aux0 != 0) : world.defaultPeltierCool();
        } else if(which==32) {
            draft[0]=TextFormat("%d", p ? p->aux0 : world.defaultThrusterAngle());
        }
    }
    bool parse(int i,double& value) const {
        if(draft[i].empty()) return false;
        char* end=nullptr; errno=0;
        value=std::strtod(draft[i].c_str(),&end);
        return errno!=ERANGE && end!=draft[i].c_str() && *end=='\0' && std::isfinite(value);
    }
    bool apply(Palette& palette,sim::Simulation& world) {
        if(isSoapTool()) {
            palette.setSoapBubbleMode(bubbleModeDraft);
            palette.setSoapBubbleSize(sizeDraft);
            kind=0; return true;
        }
        if(isSpongeTool()) {
            world.setSpongeCapacity(sizeDraft);
            kind=0; return true;
        }
        if(isPlantTool()) {
            world.setPhotosynthesisEnabled(plantSpecies(), photosynthDraft);
            kind=0; return true;
        }
        if(isAnimalTool()) {
            palette.setAnimalAdultMode(animalAdultDraft);
            kind=0; return true;
        }
        if(isToggleOnlyTool()) {
            if(kind==27) world.setDefaultBeaconRepel(toggleModeDraft);
            else if(kind==28) world.setBeaconRepelAt(worldCellX, worldCellY, toggleModeDraft);
            else if(kind==29) world.setDefaultPeltierCool(toggleModeDraft);
            else if(kind==30) world.setPeltierCoolAt(worldCellX, worldCellY, toggleModeDraft);
            kind=0; return true;
        }
        if(isShapeTool()) {
            sim::Material mat{};
            if(!resolveFuseableMaterial(draft[0], mat)) { invalid=true; return false; }
            if(kind==5) { palette.setBoulderMaterial(mat); palette.setBoulderSize(sizeDraft); }
            else { palette.setCrystalMaterial(mat); palette.setCrystalSize(sizeDraft); }
            kind=0; return true;
        }
        if(kind==18) {
            if(!world.linkWormholeByName(singularityBodyId, draft[0])) { invalid=true; return false; }
            if(!singularityIsWhite) world.setBlackHoleSpaghettify(singularityBodyId, spaghettifyDraft);
            kind=0; return true;
        }
        double a=0,b=0;
        if(!parse(0,a) || (kind==1 && (a< -273.15 || a>9726.85)) ||
           (kind==2 && (a<.001 || a>100000 || !parse(1,b) || b<.000001 || b>1e9)) ||
           (kind==3 && (a<.000001 || a>1e9)) ||
           (kind==4 && (a<1 || a>30 || std::floor(a)!=a)) ||
           (kind==9 && (a<100 || a>5000 || !parse(1,b) || b<1 || b>1e6)) ||
           ((kind==13 || kind==14) && (a<0.01 || a>10000.0)) ||
           (kind==16 && (a<100.0 || a>1e7)) ||
           (kind==17 && (std::abs(a)<100.0 || std::abs(a)>1e7)) ||
           (kind==19 && !vacuumUnlimitedDraft && (a<20.0 || a>4000.0)) ||
           (kind==20 && (a<1 || a>100 || std::floor(a)!=a || !parse(1,b) || std::floor(b)!=b ||
                         (neutronFixedDraft ? (b==0 || b<-50 || b>50) : (b<1 || b>50)))) ||
           (kind==21 && (a<0 || a>100 || std::floor(a)!=a || !parse(1,b) || std::floor(b)!=b ||
                         (neutronFixedDraft ? (b==0 || b<-50 || b>50) : (b<1 || b>50)))) ||
           (kind==22 && (a<10 || a>500)) ||
           ((kind==23 || kind==24) && (!parse(1,b) || b<0.1 || b>50000.0)) ||
           ((kind==25 || kind==26) && (a<-273.0 || a>9000.0)) ||
           ((kind==31 || kind==32) && (a<-1.0 || a>359.0 || std::floor(a)!=a))) {
            invalid=true; return false;
        }
        if(kind==1) palette.setTargetTemperature(float(a));
        else if(kind==3) world.setBremsstrahliteWeight(a);
        else if(kind==4) palette.setMeteorCount(int(a));
        else if(kind==9) { world.setPhosphorWavelength(a); world.setPhosphorWeight(b); }
        else if(kind==13) { world.setChroniteDefaultScale(float(a)); world.setChroniteDefaultUseGcm(chroniteGcmDraft); world.setChroniteDefaultRadiationOnly(chroniteRadOnlyDraft); }
        else if(kind==14) { world.setChroniteScaleAt(worldCellX, worldCellY, float(a)); world.setChroniteUseGcmAt(worldCellX, worldCellY, chroniteGcmDraft); world.setChroniteRadiationOnlyAt(worldCellX, worldCellY, chroniteRadOnlyDraft); }
        else if(kind==16) { world.setDefaultBlackHoleMass(float(a)); world.setDefaultBlackHoleSpaghettify(spaghettifyDraft); }
        else if(kind==17) { world.setDefaultWhiteHoleMass(float(std::abs(a))); }
        else if(kind==19) { world.setDefaultVacuumRange(float(a)); world.setDefaultVacuumUnlimited(vacuumUnlimitedDraft); world.setDefaultVacuumLaws(vacuumLawsDraft); }
        else if(kind==20) { world.setNeutronDispenserConfig(int(a), neutronFixedDraft, int(b)); }
        else if(kind==21) { world.setNeutroniumConfig(int(a), neutronFixedDraft, int(b)); }
        else if(kind==22) { world.setSparkDefaultStrength(float(a)); }
        else if(kind==23 || kind==24) {
            sim::Simulation::EmitterConfig ec = (kind==24) ? world.emitterConfigAt(worldCellX, worldCellY) : world.defaultEmitterConfig();
            ec.angleDeg = float(a);
            ec.wavelength = float(b);
            ec.neutronMode = emitterNeutronDraft;
            ec.trackSolar = emitterTrackSolarDraft;
            if(!ec.trackSolar) ec.targetSolar = 0;
            else if(kind==24) ec.targetSolar = emitterTargetSolarDraft;
            if(kind==23) world.setDefaultEmitterConfig(ec);
            else world.setEmitterConfigAt(worldCellX, worldCellY, ec);
        }
        else if(kind==25 || kind==26) {
            sim::Simulation::TempSensorConfig tc{float(a), tempSensorBelowDraft};
            if(kind==25) world.setDefaultTempSensorConfig(tc);
            else world.setTempSensorConfigAt(worldCellX, worldCellY, tc);
        }
        else if(kind==31) { world.setDefaultThrusterAngle(int(a)); }
        else if(kind==32) { world.setThrusterAngleAt(worldCellX, worldCellY, int(a)); }
        else { world.setPhotonWavelength(a); palette.setPhotonWeight(b); palette.setPhotonBeam(photonBeamDraft); }
        kind=0; return true;
    }
    void input(Palette& palette,sim::Simulation& world,Vector2 mouse,bool click) {
        const float closeX = kind==19 ? 380.f : 322.f;
        if(IsKeyPressed(KEY_ESCAPE) || (click && CheckCollisionPointRec(mouse,rect(closeX,8,28,26)))) { kind=0; draggingSlider=false; return; }
        if(isShapeTool() || isSoapTool() || isSpongeTool()) {
            const auto track = rect(18, isSpongeTool() ? 64.f : 108.f, 316, 20);
            if(click && CheckCollisionPointRec(mouse, track)) draggingSlider=true;
            if(!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) draggingSlider=false;
            if(draggingSlider) {
                const float t = std::clamp((mouse.x - track.x) / track.width, 0.f, 1.f);
                sizeDraft = minSize() + int(std::lround(t * float(maxSize() - minSize())));
            }
        }
        if(isSpongeTool()) {
            if(IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
               (click && CheckCollisionPointRec(mouse, rect(244, 103, 90, 27)))) apply(palette,world);
            return;
        }
        if(isPlantTool()) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 52, 316, 28))) photosynthDraft = !photosynthDraft;
            if(IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
               (click && CheckCollisionPointRec(mouse, rect(244, 103, 90, 27)))) apply(palette,world);
            return;
        }
        if(isSoapTool()) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 48, 152, 28))) bubbleModeDraft = false;
            if(click && CheckCollisionPointRec(mouse, rect(182, 48, 152, 28))) bubbleModeDraft = true;
            if(IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
               (click && CheckCollisionPointRec(mouse, rect(244, 151, 90, 27)))) apply(palette,world);
            return;
        }
        if(isAnimalTool() || isToggleOnlyTool()) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 52, 152, 28))) { animalAdultDraft = false; toggleModeDraft = false; }
            if(click && CheckCollisionPointRec(mouse, rect(182, 52, 152, 28))) { animalAdultDraft = true; toggleModeDraft = true; }
            if(IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
               (click && CheckCollisionPointRec(mouse, rect(244, 103, 90, 27)))) apply(palette,world);
            return;
        }
        if(kind==23 || kind==24) {
            // Quick U / D / L / R direction buttons next to angle box!
            if(click && CheckCollisionPointRec(mouse, rect(18, 48, 28, 28)))  { draft[0] = "-90"; emitterTrackSolarDraft = false; }
            if(click && CheckCollisionPointRec(mouse, rect(50, 48, 28, 28)))  { draft[0] = "90";  emitterTrackSolarDraft = false; }
            if(click && CheckCollisionPointRec(mouse, rect(82, 48, 28, 28)))  { draft[0] = "180"; emitterTrackSolarDraft = false; }
            if(click && CheckCollisionPointRec(mouse, rect(114, 48, 28, 28))) { draft[0] = "0";   emitterTrackSolarDraft = false; }
            if(click && CheckCollisionPointRec(mouse, rect(18, 144, 100, 28))) emitterNeutronDraft = false;
            if(click && CheckCollisionPointRec(mouse, rect(122, 144, 100, 28))) emitterNeutronDraft = true;
            if(click && CheckCollisionPointRec(mouse, rect(228, 144, 106, 28))) emitterTrackSolarDraft = !emitterTrackSolarDraft;
        }
        if(kind==25 || kind==26) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 96, 152, 28))) tempSensorBelowDraft = false;
            if(click && CheckCollisionPointRec(mouse, rect(182, 96, 152, 28))) tempSensorBelowDraft = true;
        }
        if(kind==2) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 144, 152, 28))) photonBeamDraft = false;
            if(click && CheckCollisionPointRec(mouse, rect(182, 144, 152, 28))) photonBeamDraft = true;
        }
        if(kind==20 || kind==21) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 144, 152, 28))) neutronFixedDraft = false;
            if(click && CheckCollisionPointRec(mouse, rect(182, 144, 152, 28))) neutronFixedDraft = true;
        }
        if(kind==13 || kind==14) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 92, 316, 28))) chroniteGcmDraft = !chroniteGcmDraft;
            if(click && CheckCollisionPointRec(mouse, rect(18, 126, 316, 28))) chroniteRadOnlyDraft = !chroniteRadOnlyDraft;
        }
        if(kind==16 || (kind==18 && !singularityIsWhite)) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 92, 316, 28))) spaghettifyDraft = !spaghettifyDraft;
        }
        if(kind==19) {
            if(click && CheckCollisionPointRec(mouse, rect(18, 92, 382, 28))) vacuumUnlimitedDraft = !vacuumUnlimitedDraft;
            if(click && CheckCollisionPointRec(mouse, rect(288, 124, 112, 20))) vacuumLawsDraft = 0;
            if(click) {
                for(int i=0;i<int(std::size(VacuumLawOptions));++i) {
                    if(CheckCollisionPointRec(mouse, vacuumLawBox(i))) {
                        vacuumLawsDraft ^= VacuumLawOptions[i].bit;
                        break;
                    }
                }
            }
        }
        const auto fieldRect = [&](int i) {
            if ((kind==23 || kind==24) && i == 0) return rect(150, 48, 184, 28);
            return rect(18, float(48 + i * 48), 316, 28);
        };
        if(click && CheckCollisionPointRec(mouse, fieldRect(focus))) { selectAll=true; }
        else if(click) for(int i=0;i<fields();++i)
            if(CheckCollisionPointRec(mouse, fieldRect(i))) { focus=i; selectAll=true; invalid=false; }
        if(IsKeyPressed(KEY_TAB) && fields()>1) { focus=(focus+1)%fields(); selectAll=true; invalid=false; }
        if((IsKeyDown(KEY_LEFT_CONTROL)||IsKeyDown(KEY_RIGHT_CONTROL)||IsKeyDown(KEY_LEFT_SUPER)||IsKeyDown(KEY_RIGHT_SUPER)) && IsKeyPressed(KEY_A)) selectAll=true;
        for(int c=GetCharPressed();c;c=GetCharPressed()) {
            const bool ok = (isShapeTool() || kind==18)
                ? ((c>='a'&&c<='z') || (c>='A'&&c<='Z') || (c>='0'&&c<='9') || c==' ' || c=='-')
                : ((c>='0'&&c<='9') || c=='-' || c=='+' || c=='.' || c=='e' || c=='E');
            if(ok) {
                if(selectAll) draft[focus].clear();
                selectAll=false; invalid=false;
                if(draft[focus].size()<20) draft[focus]+=char(c);
            }
        }
        if(IsKeyPressed(KEY_BACKSPACE) || IsKeyPressedRepeat(KEY_BACKSPACE)) {
            if(selectAll) draft[focus].clear();
            else if(!draft[focus].empty()) draft[focus].pop_back();
            selectAll=false; invalid=false;
        }
        const int buttonY = kind==19 ? 398 : (kind==2 || kind==13 || kind==14 || kind==20 || kind==21 || kind==23 || kind==24) ? 195 : (fields()==2 || isShapeTool() || kind==16 || (kind==18 && !singularityIsWhite) || kind==25 || kind==26) ? 151 : 103;
        const float applyX = kind==19 ? 310.f : 244.f;
        if(IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_KP_ENTER) ||
           (click && CheckCollisionPointRec(mouse,rect(applyX,float(buttonY),90,27)))) apply(palette,world);
    }
    void draw() const {
        const float widthPx = kind==19 ? 418.f : 360.f;
        const int height = kind==19 ? 436 : (kind==2 || kind==13 || kind==14 || kind==20 || kind==21 || kind==23 || kind==24) ? 232 : (fields()==2 || isShapeTool() || isSoapTool() || kind==16 || (kind==18 && !singularityIsWhite) || kind==25 || kind==26) ? 188 : 140;
        DrawRectangleRec(rect(0,0,widthPx,float(height)),Panel);
        DrawRectangleLinesEx(rect(0,0,widthPx,float(height)),1,Accent);
        const char* title = kind==1?"SET TEMPERATURE":kind==3?"BREMSSTRAHLITE":kind==4?"METEOR SHOWER":kind==5?"BOULDER TOOL":kind==6?"CRYSTAL TOOL":kind==7?"SOAP DISPENSER":kind==8?"SPONGE CAPACITY":kind==9?"PHOSPHOR":kind==10?"GRASS OPTIONS":kind==11?"TREE OPTIONS":kind==12?"MOSS OPTIONS":kind==13?"CHRONITE":kind==14?"CHRONITE FIELD":kind==15?"ANIMAL STAGE":kind==16?"BLACK HOLE":kind==17?"WHITE HOLE":kind==18?(singularityIsWhite?"WHITE HOLE LINK":"BLACK HOLE LINK"):kind==19?"VACUUM DECAY":kind==20?"NEUTRON":kind==21?"NEUTRONIUM":kind==22?"SPARK":(kind==23||kind==24)?"RADIATION EMITTER":(kind==25||kind==26)?"TEMP SENSOR":(kind==27||kind==28)?"ANIMAL BEACON":(kind==29||kind==30)?"PELTIER COIL":(kind==31||kind==32)?"THRUSTER":"PHOTON";
        label(title,int(origin.x)+18,int(origin.y)+10,Accent,21);
        const float closeX = kind==19 ? 380.f : 322.f;
        DrawRectangleRec(rect(closeX,8,28,26),PanelEdge);
        label("X",int(origin.x)+int(closeX)+9,int(origin.y)+10,TextMuted,20);
        if(isAnimalTool() || isToggleOnlyTool()) {
            const char* sub = isAnimalTool() ? "Dispense life stage" : (kind==27||kind==28) ? "Animal steering mode" : "Thermal coil mode";
            const char* optA = isAnimalTool() ? "BABY" : (kind==27||kind==28) ? "ATTRACT" : "HEAT";
            const char* optB = isAnimalTool() ? "ADULT" : (kind==27||kind==28) ? "REPEL" : "COOL";
            const bool selB = isAnimalTool() ? animalAdultDraft : toggleModeDraft;
            label(sub, int(origin.x)+18, int(origin.y)+32, TextMuted, 15);
            const auto babyBtn = rect(18, 52, 152, 28);
            const auto adultBtn = rect(182, 52, 152, 28);
            DrawRectangleRec(babyBtn, PanelEdge);
            DrawRectangleRec(adultBtn, PanelEdge);
            if(!selB) DrawRectangleLinesEx(babyBtn, 1.5f, Accent);
            else DrawRectangleLinesEx(adultBtn, 1.5f, Accent);
            label(optA, int(babyBtn.x)+(152-width(optA,18))/2, int(babyBtn.y)+5, !selB ? Accent : TextMuted, 18);
            label(optB, int(adultBtn.x)+(152-width(optB,18))/2, int(adultBtn.y)+5, selB ? Accent : TextMuted, 18);
        } else if(isPlantTool()) {
            const auto cb = rect(18, 52, 316, 28);
            DrawRectangleRec(cb, PanelEdge);
            if(photosynthDraft) DrawRectangleLinesEx(cb, 1.5f, Accent);
            const auto box = rect(26, 58, 16, 16);
            DrawRectangleLinesEx(box, 1.5f, photosynthDraft ? Accent : TextMuted);
            if(photosynthDraft) DrawRectangle(int(box.x)+3, int(box.y)+3, 10, 10, Accent);
            label("Photosynthesis (CO2 -> O2)", int(cb.x)+32, int(cb.y)+5, photosynthDraft ? TextMain : TextMuted, 17);
        } else if(isSpongeTool()) {
            label(TextFormat("Liquid capacity: %d px", sizeDraft), int(origin.x)+18, int(origin.y)+42, TextMuted, 16);
            const auto track = rect(18, 70, 316, 8);
            DrawRectangleRec(track, PanelEdge);
            const float frac = float(sizeDraft - minSize()) / float(std::max(1, maxSize() - minSize()));
            DrawRectangleRec({track.x, track.y, track.width * frac, track.height}, Accent);
            DrawCircle(int(track.x + track.width * frac), int(track.y + track.height * 0.5f), 7.f, TextMain);
        } else if(isSoapTool()) {
            label("Dispense mode", int(origin.x)+18, int(origin.y)+31, TextMuted, 15);
            const auto liqBtn = rect(18, 48, 152, 28);
            const auto bubBtn = rect(182, 48, 152, 28);
            DrawRectangleRec(liqBtn, PanelEdge);
            DrawRectangleRec(bubBtn, PanelEdge);
            if(!bubbleModeDraft) DrawRectangleLinesEx(liqBtn, 1.5f, Accent);
            else DrawRectangleLinesEx(bubBtn, 1.5f, Accent);
            label("LIQUID", int(liqBtn.x)+44, int(liqBtn.y)+4, !bubbleModeDraft ? Accent : TextMuted, 19);
            label("BUBBLE", int(bubBtn.x)+42, int(bubBtn.y)+4, bubbleModeDraft ? Accent : TextMuted, 19);

            label(TextFormat("Bubble radius: %d px", sizeDraft), int(origin.x)+18, int(origin.y)+88, TextMuted, 15);
            const auto track = rect(18, 114, 316, 8);
            DrawRectangleRec(track, PanelEdge);
            const float frac = float(sizeDraft - minSize()) / float(std::max(1, maxSize() - minSize()));
            DrawRectangleRec({track.x, track.y, track.width * frac, track.height}, Accent);
            DrawCircle(int(track.x + track.width * frac), int(track.y + track.height * 0.5f), 7.f, TextMain);
        } else if(isShapeTool()) {
            sim::Material preview{};
            const bool validMat = resolveFuseableMaterial(draft[0], preview);
            const char* resolved = !validMat ? "? Unknown powder"
                : (preview == sim::Material{} ? "-> Random" : TextFormat("-> %s", materialName(preview)));
            label("Element (blank = Random)", int(origin.x)+18, int(origin.y)+31, TextMuted, 15);
            label(resolved, int(origin.x)+196, int(origin.y)+31, validMat ? Accent : Color{255,140,140,255}, 15);
            const auto box = rect(18, 48, 316, 28);
            DrawRectangleRec(box, PanelEdge);
            DrawRectangleLinesEx(box, 1, Accent);
            label(draft[0].empty() ? "(Random)" : draft[0].c_str(), int(box.x)+6, int(box.y)+3,
                  draft[0].empty() ? TextMuted : TextMain, 19);

            const char* sizeCaption = kind==5
                ? TextFormat("Size radius: %d px (+/- noise)", sizeDraft)
                : TextFormat("Size height: %d px (+/- noise)", sizeDraft);
            label(sizeCaption, int(origin.x)+18, int(origin.y)+88, TextMuted, 15);
            const auto track = rect(18, 114, 316, 8);
            DrawRectangleRec(track, PanelEdge);
            const float frac = float(sizeDraft - minSize()) / float(std::max(1, maxSize() - minSize()));
            DrawRectangleRec({track.x, track.y, track.width * frac, track.height}, Accent);
            DrawCircle(int(track.x + track.width * frac), int(track.y + track.height * 0.5f), 7.f, TextMain);
        } else {
            for(int i=0;i<fields();++i) {
                const char* caption=kind==1?"Temperature C":kind==3?"Base packets (UV x8)":kind==4?"Number of meteors (1-30)":kind==9?(i==0?"Emit wavelength (nm, 530=green)":"Packets per emission"):(kind==13||kind==14)?"Time multiplier (0.01x - 10000x)":kind==16?"Initial mass (default 1000)":kind==17?"Initial mass (negative, e.g. -1000)":kind==18?(singularityIsWhite?"Linked Black Hole name (blank=unlink)":"Linked White Hole name (blank=unlink)"):kind==19?"Max bubble radius (20-4000 px)":(kind==20||kind==21)?(i==0?(kind==21?"Charges (0=20-50, or 1-100)":"Neutron charges (1-100)"):(neutronFixedDraft?"Fixed ID offset (-50..50, !=0)":"Random range +-R (1-50)")):kind==22?"Spark strength (10-500, default 100)":(kind==23||kind==24)?(i==0?"Direction (U/D/L/R or angle deg)":"Photon wavelength (nm, 530=green)"):(kind==25||kind==26)?"Trigger threshold temperature (C)":(kind==31||kind==32)?"Jet angle deg (-1=Auto Out, 0..359)":i==0?"Wavelength (nm)":"Packets per photon";
                label(caption,int(origin.x)+18,int(origin.y)+31+i*48,TextMuted,15);
                if((kind==23 || kind==24) && i==0) {
                    const char* dLbls[4] = {"U", "D", "L", "R"};
                    const char* dVals[4] = {"-90", "90", "180", "0"};
                    for(int di=0; di<4; ++di) {
                        const auto db = rect(float(18 + di * 32), 48, 28, 28);
                        const bool active = !emitterTrackSolarDraft && draft[0] == dVals[di];
                        DrawRectangleRec(db, PanelEdge);
                        if(active) DrawRectangleLinesEx(db, 1.5f, Accent);
                        label(dLbls[di], int(db.x) + (28 - width(dLbls[di], 17)) / 2, int(db.y) + 5, active ? Accent : TextMain, 17);
                    }
                    const auto box=rect(150,48,184,28);
                    DrawRectangleRec(box,PanelEdge);
                    if(focus==0) DrawRectangleLinesEx(box,1,Accent);
                    label(draft[0].c_str(),int(box.x)+6,int(box.y)+3,TextMain,19);
                } else {
                    const auto box=rect(18,48+i*48,316,28);
                    DrawRectangleRec(box,PanelEdge);
                    if(focus==i) DrawRectangleLinesEx(box,1,Accent);
                    label(draft[i].c_str(),int(box.x)+6,int(box.y)+3,TextMain,19);
                }
            }
            if(kind==2) {
                label("Emission mode", int(origin.x)+18, int(origin.y)+127, TextMuted, 15);
                const auto isoBtn = rect(18, 144, 152, 28);
                const auto beamBtn = rect(182, 144, 152, 28);
                DrawRectangleRec(isoBtn, PanelEdge);
                DrawRectangleRec(beamBtn, PanelEdge);
                if(!photonBeamDraft) DrawRectangleLinesEx(isoBtn, 1.5f, Accent);
                else DrawRectangleLinesEx(beamBtn, 1.5f, Accent);
                label("ISOTROPIC", int(isoBtn.x)+28, int(isoBtn.y)+4, !photonBeamDraft ? Accent : TextMuted, 18);
                label("BEAM 10 deg", int(beamBtn.x)+22, int(beamBtn.y)+4, photonBeamDraft ? Accent : TextMuted, 18);
            }
            if(kind==20 || kind==21) {
                label("Offset mode", int(origin.x)+18, int(origin.y)+127, TextMuted, 15);
                const auto randBtn = rect(18, 144, 152, 28);
                const auto fixBtn = rect(182, 144, 152, 28);
                DrawRectangleRec(randBtn, PanelEdge);
                DrawRectangleRec(fixBtn, PanelEdge);
                if(!neutronFixedDraft) DrawRectangleLinesEx(randBtn, 1.5f, Accent);
                else DrawRectangleLinesEx(fixBtn, 1.5f, Accent);
                label("RANDOM +-R", int(randBtn.x)+20, int(randBtn.y)+4, !neutronFixedDraft ? Accent : TextMuted, 17);
                label("FIXED OFFSET", int(fixBtn.x)+14, int(fixBtn.y)+4, neutronFixedDraft ? Accent : TextMuted, 17);
            }
            if(kind==23 || kind==24) {
                label("Particle & Tracking", int(origin.x)+18, int(origin.y)+127, TextMuted, 15);
                const auto phBtn = rect(18, 144, 100, 28);
                const auto ntBtn = rect(122, 144, 100, 28);
                const auto trBtn = rect(228, 144, 106, 28);
                DrawRectangleRec(phBtn, PanelEdge);
                DrawRectangleRec(ntBtn, PanelEdge);
                DrawRectangleRec(trBtn, PanelEdge);
                if(!emitterNeutronDraft) DrawRectangleLinesEx(phBtn, 1.5f, Accent);
                else DrawRectangleLinesEx(ntBtn, 1.5f, Accent);
                if(emitterTrackSolarDraft) DrawRectangleLinesEx(trBtn, 1.5f, Color{120,255,180,255});
                label("PHOTON", int(phBtn.x)+18, int(phBtn.y)+5, !emitterNeutronDraft ? Accent : TextMuted, 16);
                label("NEUTRON", int(ntBtn.x)+13, int(ntBtn.y)+5, emitterNeutronDraft ? Accent : TextMuted, 16);
                label("TRK SOLAR", int(trBtn.x)+9, int(trBtn.y)+5, emitterTrackSolarDraft ? Color{120,255,180,255} : TextMuted, 15);
            }
            if(kind==25 || kind==26) {
                const auto abBtn = rect(18, 96, 152, 28);
                const auto blBtn = rect(182, 96, 152, 28);
                DrawRectangleRec(abBtn, PanelEdge);
                DrawRectangleRec(blBtn, PanelEdge);
                if(!tempSensorBelowDraft) DrawRectangleLinesEx(abBtn, 1.5f, Accent);
                else DrawRectangleLinesEx(blBtn, 1.5f, Accent);
                label("ABOVE > T", int(abBtn.x)+32, int(abBtn.y)+5, !tempSensorBelowDraft ? Accent : TextMuted, 17);
                label("BELOW < T", int(blBtn.x)+32, int(blBtn.y)+5, tempSensorBelowDraft ? Accent : TextMuted, 17);
            }
            if(kind==13 || kind==14) {
                const auto cb = rect(18, 92, 316, 28);
                DrawRectangleRec(cb, PanelEdge);
                if(chroniteGcmDraft) DrawRectangleLinesEx(cb, 1.5f, Accent);
                const auto box = rect(26, 98, 16, 16);
                DrawRectangleLinesEx(box, 1.5f, chroniteGcmDraft ? Accent : TextMuted);
                if(chroniteGcmDraft) DrawRectangle(int(box.x)+3, int(box.y)+3, 10, 10, Accent);
                label("Multiply by GCM (global cycle)", int(cb.x)+32, int(cb.y)+5, chroniteGcmDraft ? TextMain : TextMuted, 16);

                const auto cb2 = rect(18, 126, 316, 28);
                DrawRectangleRec(cb2, PanelEdge);
                if(chroniteRadOnlyDraft) DrawRectangleLinesEx(cb2, 1.5f, Accent);
                const auto box2 = rect(26, 132, 16, 16);
                DrawRectangleLinesEx(box2, 1.5f, chroniteRadOnlyDraft ? Accent : TextMuted);
                if(chroniteRadOnlyDraft) DrawRectangle(int(box2.x)+3, int(box2.y)+3, 10, 10, Accent);
                label("Radiation only (normal cond/rx)", int(cb2.x)+32, int(cb2.y)+5, chroniteRadOnlyDraft ? TextMain : TextMuted, 16);
            }
            if(kind==16 || (kind==18 && !singularityIsWhite)) {
                const auto cb = rect(18, 92, 316, 28);
                DrawRectangleRec(cb, PanelEdge);
                if(spaghettifyDraft) DrawRectangleLinesEx(cb, 1.5f, Accent);
                const auto box = rect(26, 98, 16, 16);
                DrawRectangleLinesEx(box, 1.5f, spaghettifyDraft ? Accent : TextMuted);
                if(spaghettifyDraft) DrawRectangle(int(box.x)+3, int(box.y)+3, 10, 10, Accent);
                label("Spaghettification (inner radius)", int(cb.x)+32, int(cb.y)+5, spaghettifyDraft ? TextMain : TextMuted, 16);
            }
            if(kind==19) {
                const auto cb = rect(18, 92, 382, 28);
                DrawRectangleRec(cb, PanelEdge);
                if(vacuumUnlimitedDraft) DrawRectangleLinesEx(cb, 1.5f, Accent);
                const auto box = rect(26, 98, 16, 16);
                DrawRectangleLinesEx(box, 1.5f, vacuumUnlimitedDraft ? Accent : TextMuted);
                if(vacuumUnlimitedDraft) DrawRectangle(int(box.x)+3, int(box.y)+3, 10, 10, Accent);
                label("Unlimited expansion range", int(cb.x)+32, int(cb.y)+5, vacuumUnlimitedDraft ? TextMain : TextMuted, 16);

                const int chosenCount = std::popcount(vacuumLawsDraft);
                const char* lawHdr = chosenCount == 0 ? "Laws: Random (none checked)" : TextFormat("Laws: %d selected", chosenCount);
                label(lawHdr, int(origin.x)+18, int(origin.y)+126, chosenCount ? Accent : TextMuted, 15);
                const auto clrBtn = rect(288, 124, 112, 20);
                DrawRectangleRec(clrBtn, PanelEdge);
                label("CLEAR (RAND)", int(clrBtn.x)+8, int(clrBtn.y)+3, TextMuted, 13);

                for(int i=0;i<int(std::size(VacuumLawOptions));++i) {
                    const auto r = vacuumLawBox(i);
                    const bool on = (vacuumLawsDraft & VacuumLawOptions[i].bit) != 0U;
                    DrawRectangleRec(r, PanelEdge);
                    if(on) DrawRectangleLinesEx(r, 1.f, Accent);
                    const Rectangle b{r.x+4.f, r.y+4.f, 12.f, 12.f};
                    DrawRectangleLinesEx(b, 1.f, on ? Accent : TextMuted);
                    if(on) DrawRectangle(int(b.x)+2, int(b.y)+2, 8, 8, Accent);
                    label(VacuumLawOptions[i].label, int(r.x)+20, int(r.y)+3, on ? TextMain : TextMuted, 13);
                }
            }
        }
        const int buttonY = kind==19 ? 398 : (kind==2 || kind==20 || kind==21 || kind==23 || kind==24) ? 195 : (fields()==2 || isShapeTool() || isSoapTool() || kind==13 || kind==14 || kind==16 || (kind==18 && !singularityIsWhite) || kind==25 || kind==26) ? 151 : 103;
        const float applyX = kind==19 ? 310.f : 244.f;
        DrawRectangleRec(rect(applyX,float(buttonY),90,27),PanelEdge);
        label("APPLY",int(origin.x)+int(applyX)+11,int(origin.y)+buttonY+4,Accent,18);
        label(invalid?"Invalid value":"Enter to apply",int(origin.x)+18,int(origin.y)+buttonY+5,invalid?Color{255,140,140,255}:TextMuted,16);
    }
};
}
