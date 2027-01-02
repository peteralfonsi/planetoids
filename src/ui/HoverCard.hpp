#pragma once

#include "Life.hpp"
#include "Palette.hpp"
#include "Simulation.hpp"
#include "Views.hpp"

#include <raylib.h>

#include <algorithm>
#include <cmath>
#include <cstdint>

inline void drawLifeInspectorCard(const sim::Simulation& simulation, View currentView, bool overWorld,
                                  Vector2 cursor, Vector2 mouse, int screenWidth, int screenHeight,
                                  bool leftPress, bool debugMenuOpen, bool wasEditing,
                                  std::uint32_t& pinnedOrganismId, Vector2 pinnedOrganismPos) {
    // Organism inspector overlay: shown on Shift-click in any view, OR on hover in Life view (9).
    {
        std::uint32_t showOrgId = pinnedOrganismId;
        std::uint32_t showAnimalId = 0;
        Vector2 cardAnchor = pinnedOrganismPos;
        bool isHoverCard = false;
        if (currentView == View::Life && overWorld) {
            if (const std::uint32_t aid = simulation.animalAt(cursor.x, cursor.y)) {
                showAnimalId = aid;
                showOrgId = 0;
                cardAnchor = {mouse.x + 14.f, mouse.y + 14.f};
                isHoverCard = true;
            } else {
                const int wx = int(std::floor(cursor.x)), wy = int(std::floor(cursor.y));
                if (const auto* hp = simulation.particles().get(simulation.planetoid().grid.at(wx, wy)); hp && hp->lifeId != 0) {
                    showOrgId = hp->lifeId;
                    cardAnchor = {mouse.x + 14.f, mouse.y + 14.f};
                    isHoverCard = true;
                }
            }
        }
        if (showAnimalId != 0) {
            if (const auto ainfo = simulation.inspectAnimal(showAnimalId)) {
                const auto spec = sim::speciesSpec(ainfo->species);
                const int cardW = 316;
                const int extraH = (ainfo->species == sim::SpeciesId::Scarab || ainfo->species == sim::SpeciesId::Astrophage) ? 26 : 0;
                const int cardH = 148 + int(spec.requirementCount) * 26 + extraH;
                const int cx = std::clamp(int(cardAnchor.x), Sidebar + 8, screenWidth - cardW - 8);
                const int cy = std::clamp(int(cardAnchor.y), 8, screenHeight - Strip - cardH - 8);
                DrawRectangle(cx, cy, cardW, cardH, Color{14, 19, 31, 242});
                const Color spCol{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, spCol);
                const char* stStr = (ainfo->species == sim::SpeciesId::SolarMoth)
                                  ? (ainfo->mothPhase == 0 ? "Seeking Sun"
                                   : ainfo->mothPhase == 1 ? "Charging at Sun"
                                   : ainfo->mothPhase == 2 ? "Returning to Planet"
                                   : "Planet Roosting")
                                  : (ainfo->species == sim::SpeciesId::Scarab)
                                  ? (ainfo->state == sim::AnimalState::Flying ? "Pushing Star!"
                                   : ainfo->state == sim::AnimalState::Airborne ? "Jumping Ship"
                                   : ainfo->state == sim::AnimalState::Grazing ? "Eating Starstuff"
                                   : ainfo->state == sim::AnimalState::Roosting ? "Resting"
                                   : "Scuttling")
                                  : (ainfo->species == sim::SpeciesId::Astrophage)
                                  ? (ainfo->mothPhase == 0 ? "Seeking Star"
                                   : ainfo->mothPhase == 1 ? "Feeding at Star"
                                   : ainfo->mothPhase == 2 ? "Migrating to CO2"
                                   : "Breeding in CO2")
                                  : ainfo->state == sim::AnimalState::Grazing ? "Grazing"
                                  : ainfo->state == sim::AnimalState::SeekingFood ? "Seeking food"
                                  : ainfo->state == sim::AnimalState::Swimming ? "Swimming"
                                  : ainfo->state == sim::AnimalState::Hunting ? "Hunting"
                                  : ainfo->state == sim::AnimalState::Fleeing ? "Fleeing!"
                                  : ainfo->state == sim::AnimalState::Fighting ? "Fighting!"
                                  : ainfo->state == sim::AnimalState::Pollinating ? "Pollinating"
                                  : ainfo->state == sim::AnimalState::Roosting ? "Roosting"
                                  : ainfo->state == sim::AnimalState::Flying ? "Flying"
                                  : ainfo->state == sim::AnimalState::Frozen ? "Frozen (Space)"
                                  : ainfo->state == sim::AnimalState::Tangled ? "Tangled (Balloon)"
                                  : ainfo->state == sim::AnimalState::Airborne ? "Jumping/Air" : "Roaming";
                label(ainfo->species == sim::SpeciesId::Astrophage
                          ? TextFormat("%s #%u", spec.name, ainfo->id)
                          : TextFormat("%s #%u (%s)", spec.name, ainfo->id, ainfo->adult ? "Adult" : "Baby"),
                      cx + 10, cy + 7, spCol, 19);
                label(TextFormat("State: %s   %.1f C   Age %d/%dt", stStr, ainfo->temperature, ainfo->age, ainfo->maxAge), cx + 10, cy + 29, TextMuted, 13);
                int ry = cy + 49;
                for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                    const auto& req = spec.requirements[ri];
                    const bool met = ainfo->reqMet[ri];
                    const float frac = req.maxTicks > 0 ? std::clamp(float(ainfo->reqTimers[ri]) / float(req.maxTicks), 0.f, 1.f) : 1.f;
                    label(req.label, cx + 10, ry, TextMain, 14);
                    const char* reqTxt = met ? TextFormat("OK (%d/%d)", ainfo->reqTimers[ri], req.maxTicks)
                                             : TextFormat("LOW (%d/%d)", ainfo->reqTimers[ri], req.maxTicks);
                    label(reqTxt, cx + cardW - width(reqTxt, 13) - 10, ry, met ? Color{115, 235, 135, 255} : Color{255, 130, 110, 255}, 13);
                    DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                    DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * frac), 5, met ? spCol : Color{255, 120, 95, 255});
                    ry += 26;
                }
                // Metabolism section with visual Hunger bar
                DrawRectangle(cx + 10, ry + 2, cardW - 20, 1, PanelEdge);
                ry += 8;
                label(TextFormat("Diet: %s (+%dt)", spec.metabolism.dietLabel, spec.metabolism.feedBonusTicks),
                      cx + 10, ry, TextMuted, 13);
                ry += 18;
                const float hFrac = ainfo->maxHungerTicks > 0
                    ? std::clamp(float(ainfo->hungerTimer) / float(ainfo->maxHungerTicks), 0.f, 1.f) : 1.f;
                const Color hCol = (hFrac > 0.35f) ? Color{115, 235, 135, 255}
                                 : (hFrac > 0.15f) ? Color{250, 200, 90, 255}
                                                   : Color{255, 110, 95, 255};
                label("Hunger", cx + 10, ry, TextMain, 14);
                const char* hTxt = TextFormat("%d/%dt", ainfo->hungerTimer, ainfo->maxHungerTicks);
                label(hTxt, cx + cardW - width(hTxt, 13) - 10, ry, hCol, 13);
                DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * hFrac), 5, hCol);
                ry += 26;
                if (ainfo->species == sim::SpeciesId::Scarab) {
                    const float fFrac = std::clamp(float(ainfo->scarabFuelCharge) / 100.0f, 0.f, 1.f);
                    const Color fCol = (ainfo->scarabFuelCharge >= 100) ? Color{255, 224, 72, 255} : Color{236, 178, 56, 255};
                    label("Stoked Fuel (Breed)", cx + 10, ry, TextMain, 14);
                    const char* fTxt = (ainfo->scarabFuelCharge >= 100)
                        ? "READY (100%)" : TextFormat("%d / 100", ainfo->scarabFuelCharge);
                    label(fTxt, cx + cardW - width(fTxt, 13) - 10, ry, fCol, 13);
                    DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                    DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * fFrac), 5, fCol);
                    ry += 26;
                } else if (ainfo->species == sim::SpeciesId::Astrophage) {
                    const float eFrac = std::clamp(ainfo->astrophageEnergy / 100.0f, 0.f, 1.f);
                    const Color eCol = (ainfo->astrophageEnergy >= 72.0f) ? Color{255, 92, 92, 255}
                                     : (ainfo->astrophageEnergy >= 25.0f) ? Color{240, 146, 78, 255}
                                                                          : Color{150, 96, 112, 255};
                    label("Light Energy Bank", cx + 10, ry, TextMain, 14);
                    const char* eTxt = (ainfo->astrophageEnergy >= 72.0f)
                        ? TextFormat("CHARGED (%.0f%%)", ainfo->astrophageEnergy)
                        : TextFormat("%.0f / 100", ainfo->astrophageEnergy);
                    label(eTxt, cx + cardW - width(eTxt, 13) - 10, ry, eCol, 13);
                    DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                    DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * eFrac), 5, eCol);
                    ry += 26;
                }
                label(ainfo->adult ? TextFormat("Next birth: %dt", ainfo->reproTimer)
                                   : TextFormat("Adulthood in: %dt", ainfo->growTimer),
                      cx + 10, ry + 2, TextMuted, 13);
            }
        } else if (showOrgId != 0) {
            if (const auto info = simulation.inspectOrganism(showOrgId)) {
                const auto spec = sim::speciesSpec(info->species);
                const bool hasMetabBar = (info->photosynth || spec.metabolism.enabled) && info->maxHungerTicks > 0;
                const bool hasLightBar = info->usesLight;
                const int metabRowsH = 8 + (hasMetabBar ? 44 : 18) + (hasLightBar ? 26 : 0);
                const int cardW = 316;
                const int cardH = 82 + int(spec.requirementCount) * 26 + metabRowsH;
                const int cx = std::clamp(int(cardAnchor.x), Sidebar + 8, screenWidth - cardW - 8);
                const int cy = std::clamp(int(cardAnchor.y), 8, screenHeight - Strip - cardH - 8);
                DrawRectangle(cx, cy, cardW, cardH, Color{14, 19, 31, 242});
                const Color spCol{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, spCol);
                label(TextFormat("%s #%u", spec.name, info->id), cx + 10, cy + 7, spCol, 19);
                if (!isHoverCard) {
                    const Rectangle closeBtn{float(cx + cardW - 24), float(cy + 6), 18, 18};
                    DrawRectangleRec(closeBtn, PanelEdge);
                    label("x", int(closeBtn.x) + 5, int(closeBtn.y), TextMuted, 16);
                    if (leftPress && pointInRect(mouse, closeBtn)) pinnedOrganismId = 0;
                }
                label(info->mutationChance > 0
                          ? (info->maxAge > 0
                              ? TextFormat("Size %d px  Age %d/%dt  Mut %u%%", info->bodyCount, info->age, info->maxAge, unsigned(info->mutationChance))
                              : TextFormat("Size %d px  Age %dt  Mut %u%%", info->bodyCount, info->age, unsigned(info->mutationChance)))
                          : (info->maxAge > 0
                              ? TextFormat("Size %d px   Age %d/%dt", info->bodyCount, info->age, info->maxAge)
                              : TextFormat("Size %d px   Age %dt", info->bodyCount, info->age)),
                      cx + 10, cy + 29, info->mutationChance > 0 ? Color{242, 178, 255, 255} : TextMuted, 14);
                int ry = cy + 49;
                for (std::uint8_t ri = 0; ri < spec.requirementCount; ++ri) {
                    const auto& req = spec.requirements[ri];
                    const bool met = info->reqMet[ri];
                    const float frac = req.maxTicks > 0 ? std::clamp(float(info->reqTimers[ri]) / float(req.maxTicks), 0.f, 1.f) : 1.f;
                    label(req.label, cx + 10, ry, TextMain, 14);
                    const char* stText = met ? TextFormat("OK (%d/%d)", info->reqTimers[ri], req.maxTicks)
                                             : TextFormat("LOW (%d/%d)", info->reqTimers[ri], req.maxTicks);
                    label(stText, cx + cardW - width(stText, 13) - 10, ry, met ? Color{115, 235, 135, 255} : Color{255, 130, 110, 255}, 13);
                    DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                    DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * frac), 5, met ? spCol : Color{255, 120, 95, 255});
                    ry += 26;
                }
                // 0.37.3 Dedicated Metabolism section (Diet + Hunger bar + Light/IR bar)
                DrawRectangle(cx + 10, ry + 2, cardW - 20, 1, PanelEdge);
                ry += 8;
                const char* dietTxt = info->photosynth
                    ? TextFormat("Diet: CO2 (+IR) -> O2 (+%dt / +480t dark)", info->feedBonusTicks)
                    : (spec.metabolism.enabled && info->feedBonusTicks > 0)
                    ? TextFormat("Diet: %s (+%dt)", spec.metabolism.dietLabel, info->feedBonusTicks)
                    : TextFormat("Metab: %s", spec.metabolism.dietLabel);
                label(dietTxt, cx + 10, ry, TextMuted, 13);
                ry += 18;
                if (hasMetabBar) {
                    const float hFrac = std::clamp(float(info->hungerTimer) / float(info->maxHungerTicks), 0.f, 1.f);
                    const Color hCol = (hFrac > 0.35f) ? Color{115, 235, 135, 255}
                                     : (hFrac > 0.15f) ? Color{250, 200, 90, 255}
                                                       : Color{255, 110, 95, 255};
                    label("Hunger", cx + 10, ry, TextMain, 14);
                    const char* hTxt = TextFormat("%d/%dt", info->hungerTimer, info->maxHungerTicks);
                    label(hTxt, cx + cardW - width(hTxt, 13) - 10, ry, hCol, 13);
                    DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                    DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * hFrac), 5, hCol);
                    ry += 26;
                }
                if (hasLightBar) {
                    const float lFrac = std::clamp(info->photonEnergyBank / 0.50f, 0.f, 1.f);
                    const bool lit = info->photonEnergyBank >= 0.02f;
                    const Color lCol = lit ? Color{252, 224, 96, 255} : Color{130, 145, 175, 255};
                    label("Light / IR bank", cx + 10, ry, TextMain, 14);
                    const char* lTxt = lit ? TextFormat("LIT (%.2f)", info->photonEnergyBank)
                                           : TextFormat("DARK (%.2f)", info->photonEnergyBank);
                    label(lTxt, cx + cardW - width(lTxt, 13) - 10, ry, lCol, 13);
                    DrawRectangle(cx + 10, ry + 16, cardW - 20, 5, PanelEdge);
                    DrawRectangle(cx + 10, ry + 16, int((cardW - 20) * lFrac), 5, lCol);
                    ry += 26;
                }
                const char* statusLine = !info->mature
                    ? TextFormat("Growing: next px in %dt", info->growTimer)
                    : spec.reproduces
                    ? TextFormat("Mature | Next seed in %dt", info->reproTimer)
                    : "Mature";
                label(statusLine, cx + 10, ry + 2, TextMuted, 13);
            }
        } else if (currentView == View::Life && overWorld && !debugMenuOpen && !wasEditing) {
            // In Life View, hovering over a seed/spore shows its live germination criteria!
            const int wx = int(std::floor(cursor.x)), wy = int(std::floor(cursor.y));
            if (const auto sinfo = simulation.inspectSeed(wx, wy)) {
                const auto spec = sim::speciesSpec(sinfo->targetSpecies);
                const int cardW = 296;
                const int cardH = 82 + int(sinfo->criterionCount) * 20;
                const int cx = std::clamp(int(mouse.x + 14.f), Sidebar + 8, screenWidth - cardW - 8);
                const int cy = std::clamp(int(mouse.y + 14.f), 8, screenHeight - Strip - cardH - 8);
                DrawRectangle(cx, cy, cardW, cardH, Color{14, 19, 31, 242});
                const Color spCol{spec.lifeViewColor.r, spec.lifeViewColor.g, spec.lifeViewColor.b, 255};
                DrawRectangleLinesEx({float(cx), float(cy), float(cardW), float(cardH)}, 1.5f, spCol);
                label(TextFormat("%s -> %s", materialName(sinfo->seedMaterial), spec.name), cx + 10, cy + 7, spCol, 17);
                label(TextFormat("Germination criteria   (%.1f C)", sinfo->temperature), cx + 10, cy + 28, TextMuted, 13);
                int ry = cy + 47;
                for (std::uint8_t ci = 0; ci < sinfo->criterionCount; ++ci) {
                    const auto& cr = sinfo->criteria[ci];
                    label(cr.label, cx + 10, ry, TextMain, 14);
                    const char* st = cr.met ? "OK" : "NO";
                    label(st, cx + cardW - width(st, 14) - 10, ry,
                          cr.met ? Color{115, 235, 135, 255} : Color{255, 130, 110, 255}, 14);
                    ry += 20;
                }
                label(sinfo->allMet ? "Status: Germinating..." : "Status: Dormant (waiting for criteria)",
                      cx + 10, ry + 4, sinfo->allMet ? Color{115, 235, 135, 255} : TextMuted, 13);
            }
        }
    }
}
