#pragma once
#include "Palette.hpp"
#include "Simulation.hpp"
#include <algorithm>
#include <cctype>
#include <string>
#include <vector>

namespace ui {

struct ChroniclePanel {
    bool open = false;
    int categoryFilter = -1; // -1 = ALL, 0 = Life, 1 = Climate, 2 = Cosmic, 3 = Hazard
    std::uint64_t bodyFilter = 0; // 0 = ALL WORLDS
    std::string bodyFilterName;
    std::string query;
    bool searchFocused = false;
    int scroll = 0;

    static std::string toLower(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (unsigned char c : s) out.push_back(char(std::tolower(c)));
        return out;
    }

    static Color categoryColor(sim::Simulation::HistoryCategory c) {
        using C = sim::Simulation::HistoryCategory;
        switch (c) {
            case C::Life:    return Color{96, 232, 138, 255};
            case C::Climate: return Color{252, 186, 78, 255};
            case C::Cosmic:  return Color{102, 208, 255, 255};
            case C::Hazard:  return Color{255, 102, 138, 255};
        }
        return WHITE;
    }

    static const char* categoryTag(sim::Simulation::HistoryCategory c) {
        using C = sim::Simulation::HistoryCategory;
        switch (c) {
            case C::Life:    return "LIFE";
            case C::Climate: return "CLIM";
            case C::Cosmic:  return "COSM";
            case C::Hazard:  return "HAZD";
        }
        return "INFO";
    }

    Rectangle panelRect(int screenWidth, int screenHeight) const {
        const float w = std::min(510.0f, std::max(340.0f, float(screenWidth - Sidebar - 36)));
        const float h = std::max(260.0f, float(screenHeight - 28));
        return {float(screenWidth) - w - 14.0f, 14.0f, w, h};
    }

    bool matches(const sim::Simulation::HistoryEvent& ev, const std::string& qLower) const {
        if (categoryFilter >= 0 && static_cast<int>(ev.category) != categoryFilter) return false;
        if (bodyFilter != 0ULL && ev.bodyId != bodyFilter) return false;
        if (!qLower.empty()) {
            if (toLower(ev.headline).find(qLower) == std::string::npos &&
                toLower(ev.bodyName).find(qLower) == std::string::npos) {
                return false;
            }
        }
        return true;
    }

    // Returns true if the panel consumed the mouse/wheel event.
    bool input(const sim::Simulation& world, Camera2D& camera, Vector2 mouse, bool leftPress, float wheel,
               int screenWidth, int screenHeight) {
        if (!open) { searchFocused = false; return false; }
        const Rectangle r = panelRect(screenWidth, screenHeight);
        const bool over = CheckCollisionPointRec(mouse, r);

        const Rectangle closeBtn{r.x + r.width - 30.0f, r.y + 8.0f, 22.0f, 22.0f};
        const float pillY = r.y + 40.0f;
        const Rectangle catBtns[5] = {
            {r.x + 10.0f,  pillY, 48.0f, 24.0f},
            {r.x + 62.0f,  pillY, 56.0f, 24.0f},
            {r.x + 122.0f, pillY, 76.0f, 24.0f},
            {r.x + 202.0f, pillY, 74.0f, 24.0f},
            {r.x + 280.0f, pillY, 76.0f, 24.0f},
        };
        const float searchY = r.y + 70.0f;
        const float clearBodyW = (bodyFilter != 0ULL) ? 112.0f : 0.0f;
        const Rectangle searchBox{r.x + 10.0f, searchY, r.width - 46.0f - clearBodyW, 24.0f};
        const Rectangle clearQueryBtn{searchBox.x + searchBox.width + 4.0f, searchY, 22.0f, 24.0f};
        const Rectangle clearBodyBtn{clearQueryBtn.x + 26.0f, searchY, clearBodyW - 4.0f, 24.0f};

        if (over && wheel != 0.0f) {
            scroll = std::max(0, scroll - int(std::lround(wheel * 3.0f)));
        }

        if (leftPress) {
            if (CheckCollisionPointRec(mouse, closeBtn)) {
                open = false; searchFocused = false; return true;
            }
            for (int i = 0; i < 5; ++i) {
                if (CheckCollisionPointRec(mouse, catBtns[i])) {
                    categoryFilter = i - 1;
                    scroll = 0;
                    searchFocused = false;
                    return true;
                }
            }
            if (CheckCollisionPointRec(mouse, clearQueryBtn)) {
                query.clear(); scroll = 0; searchFocused = false; return true;
            }
            if (bodyFilter != 0ULL && CheckCollisionPointRec(mouse, clearBodyBtn)) {
                bodyFilter = 0; bodyFilterName.clear(); scroll = 0; searchFocused = false; return true;
            }
            if (CheckCollisionPointRec(mouse, searchBox)) {
                searchFocused = true;
                return true;
            }
            searchFocused = false;

            // Clicking an event row: click body badge to filter by world, or row body to pan camera!
            const float listY = r.y + 102.0f;
            const float listH = r.height - 112.0f;
            if (over && mouse.y >= listY && mouse.y <= listY + listH) {
                const std::string qLower = toLower(query);
                const auto& hist = world.history();
                std::vector<const sim::Simulation::HistoryEvent*> filtered;
                filtered.reserve(hist.size());
                for (int i = int(hist.size()) - 1; i >= 0; --i) {
                    if (matches(hist[std::size_t(i)], qLower)) filtered.push_back(&hist[std::size_t(i)]);
                }
                const float rowH = 46.0f;
                const int idx = scroll + int((mouse.y - listY) / rowH);
                if (idx >= 0 && idx < int(filtered.size())) {
                    const auto* ev = filtered[std::size_t(idx)];
                    // Clicking near the world-name badge filters by that world; elsewhere pans camera!
                    if (ev->bodyId != 0ULL && mouse.x >= r.x + 64.0f && mouse.x <= r.x + 220.0f &&
                        mouse.y - (listY + float(idx - scroll) * rowH) < 22.0f) {
                        if (bodyFilter == ev->bodyId) { bodyFilter = 0; bodyFilterName.clear(); }
                        else { bodyFilter = ev->bodyId; bodyFilterName = ev->bodyName; }
                        scroll = 0;
                    } else {
                        float tx = ev->worldX, ty = ev->worldY;
                        if (ev->bodyId != 0ULL) {
                            for (const auto& g : world.field().grids) {
                                if (g.body == ev->bodyId) {
                                    tx = float(g.center.x);
                                    ty = float(g.center.y);
                                    break;
                                }
                            }
                        }
                        if (tx > 0.0f || ty > 0.0f) {
                            camera.target = {tx, ty};
                        }
                    }
                    return true;
                }
            }
        }

        if (searchFocused) {
            for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed()) {
                if (ch >= 32 && ch <= 126 && query.size() < 28) {
                    query.push_back(char(ch));
                    scroll = 0;
                }
            }
            if (IsKeyPressed(KEY_BACKSPACE) && !query.empty()) {
                query.pop_back();
                scroll = 0;
            }
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER)) {
                searchFocused = false;
            }
        }
        return over && (leftPress || wheel != 0.0f);
    }

    void draw(const sim::Simulation& world, int screenWidth, int screenHeight) {
        if (!open) return;
        const Rectangle r = panelRect(screenWidth, screenHeight);
        DrawRectangleRounded(r, 0.03f, 6, Color{10, 15, 24, 236});
        DrawRectangleRoundedLinesEx(r, 0.03f, 6, 1.3f, Color{66, 86, 112, 230});

        const std::string qLower = toLower(query);
        const auto& hist = world.history();
        std::vector<const sim::Simulation::HistoryEvent*> filtered;
        filtered.reserve(hist.size());
        for (int i = int(hist.size()) - 1; i >= 0; --i) {
            if (matches(hist[std::size_t(i)], qLower)) filtered.push_back(&hist[std::size_t(i)]);
        }

        label(TextFormat("CHRONICLE  (%d)", int(filtered.size())), int(r.x + 12), int(r.y + 10), Accent, 19);
        const Rectangle closeBtn{r.x + r.width - 30.0f, r.y + 8.0f, 22.0f, 22.0f};
        DrawRectangleRounded(closeBtn, 0.25f, 4, Color{42, 32, 44, 220});
        label("x", int(closeBtn.x + 7), int(closeBtn.y + 2), Color{225, 165, 175, 240}, 15);

        const float pillY = r.y + 40.0f;
        const char* catNames[5] = {"ALL", "LIFE", "CLIMATE", "COSMIC", "HAZARD"};
        const Color catCols[5] = {
            Accent, Color{96, 232, 138, 255}, Color{252, 186, 78, 255},
            Color{102, 208, 255, 255}, Color{255, 102, 138, 255}
        };
        const Rectangle catBtns[5] = {
            {r.x + 10.0f,  pillY, 48.0f, 24.0f},
            {r.x + 62.0f,  pillY, 56.0f, 24.0f},
            {r.x + 122.0f, pillY, 76.0f, 24.0f},
            {r.x + 202.0f, pillY, 74.0f, 24.0f},
            {r.x + 280.0f, pillY, 76.0f, 24.0f},
        };
        for (int i = 0; i < 5; ++i) {
            const bool active = (categoryFilter == i - 1);
            DrawRectangleRounded(catBtns[i], 0.25f, 4, active ? Fade(catCols[i], 0.28f) : Color{22, 30, 44, 220});
            DrawRectangleRoundedLinesEx(catBtns[i], 0.25f, 4, 1.0f, active ? catCols[i] : Color{60, 74, 96, 200});
            label(catNames[i], int(catBtns[i].x + 8), int(catBtns[i].y + 4), active ? WHITE : catCols[i], 15);
        }

        const float searchY = r.y + 70.0f;
        const float clearBodyW = (bodyFilter != 0ULL) ? 118.0f : 0.0f;
        const Rectangle searchBox{r.x + 10.0f, searchY, r.width - 46.0f - clearBodyW, 24.0f};
        DrawRectangleRounded(searchBox, 0.2f, 4, Color{7, 11, 18, 245});
        DrawRectangleRoundedLinesEx(searchBox, 0.2f, 4, 1.1f, searchFocused ? Accent : Color{62, 78, 100, 210});
        const bool blink = searchFocused && (int(GetTime() * 2.2) & 1) == 0;
        if (query.empty() && !searchFocused) {
            label("Filter events or worlds...", int(searchBox.x + 8), int(searchBox.y + 4), Color{112, 128, 150, 210}, 15);
        } else {
            const std::string disp = blink ? (query + "_") : query;
            label(disp.c_str(), int(searchBox.x + 8), int(searchBox.y + 4), WHITE, 15);
        }
        const Rectangle clearQueryBtn{searchBox.x + searchBox.width + 4.0f, searchY, 22.0f, 24.0f};
        DrawRectangleRounded(clearQueryBtn, 0.25f, 4, Color{42, 32, 42, 210});
        label("x", int(clearQueryBtn.x + 7), int(clearQueryBtn.y + 3), Color{220, 160, 170, 235}, 15);

        if (bodyFilter != 0ULL) {
            const Rectangle clearBodyBtn{clearQueryBtn.x + 26.0f, searchY, clearBodyW - 4.0f, 24.0f};
            DrawRectangleRounded(clearBodyBtn, 0.25f, 4, Color{36, 74, 106, 235});
            DrawRectangleRoundedLinesEx(clearBodyBtn, 0.25f, 4, 1.0f, Accent);
            std::string bn = bodyFilterName.empty() ? world.bodyNameForId(bodyFilter) : bodyFilterName;
            if (bn.size() > 11) bn = bn.substr(0, 10) + ".";
            label((bn + " x").c_str(), int(clearBodyBtn.x + 6), int(clearBodyBtn.y + 4), WHITE, 14);
        }

        const float listY = r.y + 102.0f;
        const float listH = r.height - 112.0f;
        const float rowH = 46.0f;
        const int maxVisible = std::max(1, int(listH / rowH));
        const int maxScroll = std::max(0, int(filtered.size()) - maxVisible);
        scroll = std::clamp(scroll, 0, maxScroll);

        BeginScissorMode(int(r.x + 6), int(listY), int(r.width - 12), int(listH));
        if (filtered.empty()) {
            label("No recorded events yet.", int(r.x + 18), int(listY + 14), Color{135, 150, 170, 220}, 16);
            label("Click any event to jump camera; click a world name to filter.",
                  int(r.x + 18), int(listY + 38), Color{98, 114, 134, 210}, 14);
        } else {
            for (int vi = 0; vi <= maxVisible && (scroll + vi) < int(filtered.size()); ++vi) {
                const auto* ev = filtered[std::size_t(scroll + vi)];
                const float ry = listY + float(vi) * rowH;
                const Rectangle rowRect{r.x + 8.0f, ry, r.width - 16.0f, rowH - 3.0f};
                DrawRectangleRounded(rowRect, 0.14f, 4, (vi & 1) ? Color{18, 25, 38, 215} : Color{14, 20, 32, 215});
                const Color cc = categoryColor(ev->category);
                DrawRectangle(int(rowRect.x + 2), int(rowRect.y + 3), 3, int(rowRect.height - 6), cc);

                // Top line: category badge, prominent planet name, tick timestamp
                label(categoryTag(ev->category), int(rowRect.x + 10), int(rowRect.y + 5), cc, 14);
                label(ev->bodyName.c_str(), int(rowRect.x + 64), int(rowRect.y + 3), Color{234, 242, 255, 255}, 17);
                const char* tickStr = TextFormat("t=%llu", static_cast<unsigned long long>(ev->tick));
                const float tw = width(tickStr, 14);
                label(tickStr, int(rowRect.x + rowRect.width - tw - 8), int(rowRect.y + 5), Color{138, 156, 178, 230}, 14);

                // Bottom line: event headline
                label(ev->headline.c_str(), int(rowRect.x + 10), int(rowRect.y + 23), Color{198, 212, 230, 248}, 15);
            }
        }
        EndScissorMode();
    }
};

} // namespace ui
