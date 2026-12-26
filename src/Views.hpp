#pragma once
#include "WorldPixels.hpp"
#include <algorithm>
#include <array>
#include <cctype>
#include <string>
#include <vector>

namespace ui {
enum class View { Normal = 7, Chunks = 0, Gravity = 1, Pressure = 2, Search = 3, Temperature = 6, Life = 9 };

inline void drawChunks(const sim::Simulation& world, PixelWindow window, float zoom) {
    const auto& grid = world.planetoid().grid;
    constexpr int size = sim::ChunkGrid::ChunkSize;
    const int x0 = std::max(0, window.left / size * size);
    const int y0 = std::max(0, window.top / size * size);
    const int x1 = std::min(grid.width(), window.left + window.width * window.stride);
    const int y1 = std::min(grid.height(), window.top + window.height * window.stride);
    if (x0 >= x1 || y0 >= y1) return;
    // Batch untracked stretches so a zoomed-out empty world only needs
    // one tinted rectangle per visible row of chunks.
    for (int y = y0; y < y1; y += size) {
        int x = x0;
        while (x < x1) {
            if (!grid.free.allocated(x, y)) {
                const int start = x;
                do { x += size; } while (x < x1 && !grid.free.allocated(x, y));
                DrawRectangle(start, y, x - start, size, Color{142, 80, 220, 65});
                continue;
            }
            if (grid.free.sleeping(x, y)) DrawRectangle(x, y, size, size, Color{158, 164, 174, 48});
            x += size;
        }
    }
    const Color line{255, 255, 255, 155};
    for (int x = x0; x < x1; x += size)
        DrawLineEx({float(x), float(y0)}, {float(x), float(y1)}, 1 / zoom, line);
    for (int y = y0; y < y1; y += size)
        DrawLineEx({float(x0), float(y)}, {float(x1), float(y)}, 1 / zoom, line);
    constexpr Color outlines[] = {{51,225,255,225}, {255,178,67,225}, {110,250,145,225}, {255,115,190,225}};
    int index = 0;
    for (const auto& g : world.field().grids) {
        const Color color = outlines[index++ % 4];
        g.local->regions([&](const sim::ChunkGrid::Region& r) {
            const int x = r.x + g.local->offset.x, y = r.y + g.local->offset.y;
            if (x >= x1 || y >= y1 || x+size <= x0 || y+size <= y0) return;
            if (r.asleep) DrawRectangle(x,y,size,size,Color{180,185,195,75});
            DrawRectangleLinesEx({float(x),float(y),size,size},1.5f/zoom,color);
        });
    }
    DrawRectangleLinesEx({0, 0, float(grid.width()), float(grid.height())}, 4 / zoom, WHITE);
}

// Arrow spacing and marker weights stay fixed in screen pixels. Positions
// are expressed in world cells because this runs inside BeginMode2D.
inline void drawGravity(const sim::Simulation& world, PixelWindow view, float zoom, bool interpolate, bool trails) {
    const auto& field = world.field();
    const auto& grid = world.planetoid().grid;
    const float px = 1 / zoom;
    const int spacing = std::max(2, int(std::round(28 * px)));
    const int right = std::min(grid.width(), view.left + view.width * view.stride);
    const int bottom = std::min(grid.height(), view.top + view.height * view.stride);
    const int x0 = std::max(0, view.left / spacing) * spacing;
    const int y0 = std::max(0, view.top / spacing) * spacing;
    constexpr Color warm{255, 185, 103, 255};
    for (int y = y0; y < bottom; y += spacing) {
        for (int x = x0; x < right; x += spacing) {
            int owner=field.owner(x,y);
            sim::FieldSample g;
            if (world.selfGravity() && owner<0) {
                const auto a=world.debrisAcceleration(x+.5f,y+.5f,&owner);
                const float magnitude=std::hypot(a.x,a.y);
                if (!magnitude) continue;
                g.x=a.x/magnitude;
                g.y=a.y/magnitude;
                g.strength=1000*magnitude;
            } else g=world.gravityAt(x+.5f,y+.5f);
            if (g.strength < 0.01f) continue;
            const float intensity = std::min(1.0f, g.strength);
            const auto color = Fade(owner<0 ? warm : ColorFromHSV(field.grids[owner].hue,.64f,1), 0.26f + 0.62f * intensity);
            const float len = (4 + 13 * intensity) * px;
            const Vector2 a{x + 0.5f - len * g.x / 2, y + 0.5f - len * g.y / 2};
            const Vector2 b{a.x + len * g.x, a.y + len * g.y};
            DrawLineEx(a, b, 1.3f * px, color);
            for (int side : {-1, 1})
                DrawLineEx(b, {b.x - (3.5f*g.x + side*2.5f*g.y)*px,
                               b.y - (3.5f*g.y - side*2.5f*g.x)*px}, 1.3f * px, color);
        }
    }
    auto marker = [&](float x, float y, float range, Color c) {
        if (range > 0) DrawCircleLinesV({x,y}, range, Fade(c, 0.6f));
        DrawCircleV({x,y}, 6*px, Color{9,15,25,230});
        DrawCircleLinesV({x,y}, 6*px, c);
        DrawCircleV({x,y}, 2.5f*px, WHITE);
    };
    if (field.grids.empty() && field.fallbackEnabled) {
        auto center = world.planetoid().gravityCenter;
        marker(center.x, center.y, 0, warm);
    }
    for (std::size_t i = 0; i < field.grids.size(); ++i) {
        const auto& g = field.grids[i];
        const Color color = ColorFromHSV(g.hue,.64f,1);
        if (g.customVelocity) {
            DrawLineEx({float(g.center.x), float(g.center.y)},
                       {g.center.x + .1f*g.velocity.x, g.center.y + .1f*g.velocity.y}, px, Fade(color, .65f));
        } else DrawLineEx({float(g.rail.start.x), float(g.rail.start.y)},
                   {float(g.rail.finish.x), float(g.rail.finish.y)}, px, Fade(color, 0.35f));
        const auto offset = interpolate ? g.displayOffset() : sim::Vec2{};
        const Vector2 center{g.origin().x+offset.x,g.origin().y+offset.y};
        if (trails) {
            Vector2 newer=center;
            for (size_t age=0;age<g.trail.size();++age) {
                auto p=g.trail[g.trail.size()-1-age];
                if (p.x==newer.x && p.y==newer.y) continue;
                DrawLineEx(newer,{p.x,p.y},1.8f*px,Fade(color,.95f-.8f*age/900.f));
                newer={p.x,p.y};
            }
        }
        marker(center.x,center.y,g.inner(),color);
        if (g.natural() || g.anchor) {
            if (world.selfGravity()) for (int angle=0;angle<360;angle+=8)
                DrawRing(center,g.outer(),g.outer()+px,angle,angle+4,3,Fade(color,.55f));
            const char* mass=TextFormat("%.0f mass",g.signedMass());
            const Vector2 pos{center.x-(10+width(mass,20))*px,center.y-10*px};
            DrawTextEx(font,mass,pos,20*px,px,color);
        }
    }
    const auto& tool = field.tool;
    if (tool.sign) marker(tool.cell.x + 0.5f, tool.cell.y + 0.5f, tool.range(),
                          tool.sign > 0 ? Color{113,255,170,255} : Color{255,103,155,255});
}

inline void drawPressure(const sim::Simulation& world, PixelWindow view, float zoom) {
    constexpr int cellSize = sim::PressureGrid::CellSize;
    constexpr int chunkWorld = sim::PressureGrid::ChunkWorldSize;
    const int x0 = view.left, y0 = view.top;
    const int x1 = view.left + view.width * view.stride;
    const int y1 = view.top + view.height * view.stride;
    const float px = 1.0f / zoom;
    world.pressure().eachActiveChunk([&](int cx, int cy, const auto& cells) {
        if (cx >= x1 || cy >= y1 || cx + chunkWorld <= x0 || cy + chunkWorld <= y0) return;
        for (int ly = 0; ly < sim::PressureGrid::ChunkCells; ++ly) {
            const int wy = cy + ly * cellSize;
            for (int lx = 0; lx < sim::PressureGrid::ChunkCells; ++lx) {
                const int wx = cx + lx * cellSize;
                const auto& c = cells[static_cast<std::size_t>((ly << 3) | lx)];
                const float magP = std::abs(c.p);
                const float speed = std::hypot(c.vx, c.vy);
                if (magP > 0.04f) {
                    const float t = std::clamp(std::log1p(magP * 0.45f) / 3.2f, 0.0f, 1.0f);
                    const Color col = c.p > 0
                        ? Color{255, static_cast<unsigned char>(90 + 135 * t), static_cast<unsigned char>(35 + 45 * t),
                                static_cast<unsigned char>(36 + 150 * t)}
                        : Color{static_cast<unsigned char>(40 + 55 * t), static_cast<unsigned char>(135 + 90 * t), 255,
                                static_cast<unsigned char>(36 + 150 * t)};
                    DrawRectangle(wx, wy, cellSize, cellSize, col);
                } else if (c.gas > 0) {
                    DrawRectangle(wx, wy, cellSize, cellSize, Color{120, 140, 175, 18});
                }
                if (speed > 0.12f) {
                    const float len = std::min(float(cellSize) * 0.9f, (2.0f + speed * 1.4f));
                    const float mx = wx + cellSize * 0.5f, my = wy + cellSize * 0.5f;
                    const float dx = (c.vx / speed) * len, dy = (c.vy / speed) * len;
                    const Color arrowCol = Fade(WHITE, std::clamp(0.25f + speed * 0.25f, 0.25f, 0.85f));
                    DrawLineEx({mx - dx * 0.4f, my - dy * 0.4f}, {mx + dx * 0.6f, my + dy * 0.6f}, std::max(0.8f, px), arrowCol);
                }
            }
        }
    });
}

struct SearchFilter {
    enum class Mode { FusedSolids, Living, Radioactive, MaterialQuery };
    Mode mode = Mode::FusedSolids;
    std::string query;
    int pinnedMaterial = -1; // >=0 when a specific material chip is clicked
    bool focused = false;
    int lastMatchCount = 0;
    std::vector<sim::Material> matchedMaterials;
    static constexpr int MatOffset = -sim::MinMaterialId;
    static constexpr int MatSpan = sim::MaterialCount + MatOffset;
    std::array<bool, MatSpan> matMask_{};

    static std::string toLower(std::string_view s) {
        std::string out;
        out.reserve(s.size());
        for (unsigned char c : s) out.push_back(char(std::tolower(c)));
        return out;
    }

    static bool isRadioactiveMaterial(sim::Material m) {
        using M = sim::Material;
        switch (m) {
            case M::Calorite: case M::Cryolite: case M::Bremsstrahlite:
            case M::Chronite: case M::CosmicDust: case M::Strangelet:
            case M::BlackHole: case M::WhiteHole: case M::Antisand:
            case M::Antiwater: case M::Antihydrogen: case M::VacuumSeed:
            case M::Brimstone:
                return true;
            default:
                return false;
        }
    }

    void rebuildMask() {
        matMask_.fill(false);
        matchedMaterials.clear();
        if (mode != Mode::MaterialQuery) return;
        const std::string q = toLower(query);
        if (q.empty()) return;
        for (int id = sim::MinMaterialId; id < sim::MaterialCount; ++id) {
            const auto m = static_cast<sim::Material>(id);
            const char* name = materialName(m);
            if (!name || !name[0]) continue;
            if (toLower(name).find(q) != std::string::npos) {
                matchedMaterials.push_back(m);
            }
        }
        if (pinnedMaterial >= sim::MinMaterialId && pinnedMaterial < sim::MaterialCount) {
            bool stillPresent = false;
            for (auto m : matchedMaterials)
                if (static_cast<int>(m) == pinnedMaterial) { stillPresent = true; break; }
            if (stillPresent) {
                matMask_[std::size_t(pinnedMaterial + MatOffset)] = true;
                return;
            }
            pinnedMaterial = -1;
        }
        for (auto m : matchedMaterials) {
            const int idx = static_cast<int>(m) + MatOffset;
            if (idx >= 0 && idx < MatSpan) matMask_[std::size_t(idx)] = true;
        }
    }

    bool matches(const sim::Particle& p) const {
        switch (mode) {
            case Mode::FusedSolids: return p.solidGroup != 0 || sim::isSolid(p.material);
            case Mode::Living: return p.lifeId != 0;
            case Mode::Radioactive: return isRadioactiveMaterial(p.material);
            case Mode::MaterialQuery: {
                const int idx = static_cast<int>(p.material) + MatOffset;
                return idx >= 0 && idx < MatSpan && matMask_[std::size_t(idx)];
            }
        }
        return false;
    }

    Rectangle barRect(int screenWidth) const {
        const float w = std::min(680.0f, float(screenWidth - Sidebar - 28));
        const float h = (mode == Mode::MaterialQuery && !matchedMaterials.empty()) ? 64.0f : 36.0f;
        return {float(Sidebar + 14), 12.0f, w, h};
    }

    bool input(Vector2 mouse, bool leftPress, int screenWidth) {
        const Rectangle bar = barRect(screenWidth);
        const bool overBar = CheckCollisionPointRec(mouse, bar);
        const Rectangle fusedBtn{bar.x + 8, bar.y + 6, 58, 24};
        const Rectangle livingBtn{bar.x + 70, bar.y + 6, 58, 24};
        const Rectangle radBtn{bar.x + 132, bar.y + 6, 56, 24};
        const float inputX = bar.x + 196;
        const float countW = 78.0f;
        const float inputW = std::max(110.0f, bar.width - 204.0f - countW - 26.0f);
        const Rectangle inputBox{inputX, bar.y + 6, inputW, 24};
        const Rectangle clearBtn{inputX + inputW + 4, bar.y + 6, 22, 24};

        if (leftPress) {
            if (CheckCollisionPointRec(mouse, fusedBtn)) {
                mode = Mode::FusedSolids; focused = false; pinnedMaterial = -1; return true;
            }
            if (CheckCollisionPointRec(mouse, livingBtn)) {
                mode = Mode::Living; focused = false; pinnedMaterial = -1; return true;
            }
            if (CheckCollisionPointRec(mouse, radBtn)) {
                mode = Mode::Radioactive; focused = false; pinnedMaterial = -1; return true;
            }
            if (CheckCollisionPointRec(mouse, clearBtn)) {
                query.clear(); pinnedMaterial = -1; mode = Mode::FusedSolids; focused = false;
                rebuildMask(); return true;
            }
            if (CheckCollisionPointRec(mouse, inputBox)) {
                focused = true;
                if (!query.empty()) { mode = Mode::MaterialQuery; rebuildMask(); }
                return true;
            }
            if (mode == Mode::MaterialQuery && !matchedMaterials.empty() && mouse.y >= bar.y + 34 && mouse.y <= bar.y + 60) {
                float cx = bar.x + 8;
                const int maxChips = std::min(int(matchedMaterials.size()), 9);
                for (int i = 0; i < maxChips; ++i) {
                    const char* nm = materialName(matchedMaterials[i]);
                    const float cw = std::min(120.0f, width(nm, 15) + 14.0f);
                    const Rectangle chip{cx, bar.y + 36, cw, 22};
                    if (cx + cw > bar.x + bar.width - 8) break;
                    if (CheckCollisionPointRec(mouse, chip)) {
                        const int mid = static_cast<int>(matchedMaterials[i]);
                        pinnedMaterial = (pinnedMaterial == mid) ? -1 : mid;
                        focused = false;
                        rebuildMask();
                        return true;
                    }
                    cx += cw + 6;
                }
            }
            if (!overBar) focused = false;
        }

        if (focused) {
            bool changed = false;
            for (int ch = GetCharPressed(); ch > 0; ch = GetCharPressed()) {
                if (ch >= 32 && ch <= 126 && query.size() < 28) {
                    query.push_back(char(ch));
                    changed = true;
                }
            }
            if (IsKeyPressed(KEY_BACKSPACE) && !query.empty()) {
                query.pop_back();
                changed = true;
            }
            if (IsKeyPressed(KEY_ESCAPE) || IsKeyPressed(KEY_ENTER)) {
                focused = false;
            }
            if (changed) {
                pinnedMaterial = -1;
                mode = query.empty() ? Mode::FusedSolids : Mode::MaterialQuery;
                rebuildMask();
            }
        }
        return overBar && leftPress;
    }

    void drawBar(int screenWidth) const {
        const Rectangle bar = barRect(screenWidth);
        DrawRectangleRounded(bar, 0.16f, 6, Color{12, 18, 28, 232});
        DrawRectangleRoundedLinesEx(bar, 0.16f, 6, 1.2f, focused ? Accent : Color{72, 92, 118, 220});

        auto drawPill = [&](Rectangle r, const char* text, bool active) {
            DrawRectangleRounded(r, 0.25f, 4, active ? Color{48, 128, 168, 240} : Color{26, 36, 52, 220});
            DrawRectangleRoundedLinesEx(r, 0.25f, 4, 1.0f, active ? Accent : Color{68, 84, 108, 200});
            label(text, int(r.x + 7), int(r.y + 4), active ? WHITE : Color{180, 194, 212, 235}, 15);
        };
        drawPill({bar.x + 8, bar.y + 6, 58, 24}, "Fused", mode == Mode::FusedSolids);
        drawPill({bar.x + 70, bar.y + 6, 58, 24}, "Living", mode == Mode::Living);
        drawPill({bar.x + 132, bar.y + 6, 56, 24}, "Rad", mode == Mode::Radioactive);

        const float inputX = bar.x + 196;
        const float countW = 78.0f;
        const float inputW = std::max(110.0f, bar.width - 204.0f - countW - 26.0f);
        const Rectangle inputBox{inputX, bar.y + 6, inputW, 24};
        DrawRectangleRounded(inputBox, 0.2f, 4, Color{8, 12, 20, 245});
        DrawRectangleRoundedLinesEx(inputBox, 0.2f, 4, 1.2f, focused ? Accent : Color{65, 82, 105, 210});
        const bool blink = focused && (int(GetTime() * 2.2) & 1) == 0;
        if (query.empty() && !focused) {
            label("Search element...", int(inputBox.x + 8), int(inputBox.y + 4), Color{118, 134, 156, 210}, 15);
        } else {
            const std::string disp = blink ? (query + "_") : query;
            label(disp.c_str(), int(inputBox.x + 8), int(inputBox.y + 4), WHITE, 15);
        }

        const Rectangle clearBtn{inputX + inputW + 4, bar.y + 6, 22, 24};
        DrawRectangleRounded(clearBtn, 0.25f, 4, Color{42, 32, 42, 210});
        label("x", int(clearBtn.x + 7), int(clearBtn.y + 3), Color{220, 160, 170, 235}, 15);

        const char* cnt = TextFormat("%d px", lastMatchCount);
        label(cnt, int(bar.x + bar.width - countW + 4), int(bar.y + 9),
              lastMatchCount > 0 ? Color{110, 245, 175, 255} : Color{140, 152, 168, 210}, 16);

        if (mode == Mode::MaterialQuery && !matchedMaterials.empty()) {
            float cx = bar.x + 8;
            const int maxChips = std::min(int(matchedMaterials.size()), 9);
            for (int i = 0; i < maxChips; ++i) {
                const sim::Material m = matchedMaterials[i];
                const char* nm = materialName(m);
                const float cw = std::min(120.0f, width(nm, 15) + 14.0f);
                if (cx + cw > bar.x + bar.width - 8) break;
                const bool pinned = (pinnedMaterial == static_cast<int>(m));
                const Rectangle chip{cx, bar.y + 36, cw, 22};
                DrawRectangleRounded(chip, 0.25f, 4, pinned ? Color{56, 138, 178, 240} : Color{24, 34, 48, 225});
                DrawRectangleRoundedLinesEx(chip, 0.25f, 4, 1.0f, pinned ? WHITE : grain(m, 7U, 0U));
                label(nm, int(cx + 7), int(bar.y + 39), pinned ? WHITE : Color{215, 226, 240, 240}, 15);
                cx += cw + 6;
            }
        }
    }
};

inline void drawSearch(const sim::Simulation& world, PixelWindow view, bool interpolate, float zoom, SearchFilter& sf) {
    const int x0 = view.left - 2, y0 = view.top - 2;
    const int x1 = view.left + view.width * view.stride + 2;
    const int y1 = view.top + view.height * view.stride + 2;
    const auto& grids = world.field().grids;
    int totalMatches = 0;
    std::vector<Vector2> sparsePts;
    sparsePts.reserve(48);
    const unsigned frame = unsigned(GetTime() * 12.0);
    for (const auto h : world.particles().activeHandles()) {
        const auto* p = world.particles().get(h);
        if (!p || !sf.matches(*p)) continue;
        ++totalMatches;
        float wx = float(p->x()), wy = float(p->y());
        if (interpolate && p->owner >= 0 && p->owner < int(grids.size())) {
            const auto off = grids[p->owner].displayOffset();
            wx += off.x; wy += off.y;
        }
        if (wx < float(x0) || wx > float(x1) || wy < float(y0) || wy > float(y1)) continue;
        Color c;
        if (sf.mode == SearchFilter::Mode::FusedSolids) {
            if (p->solidGroup != 0) {
                const float hue = std::fmod(float((p->solidGroup * 67U) % 360U), 360.0f);
                c = ColorFromHSV(hue, 0.80f, 1.0f);
                c.a = 235;
            } else {
                c = Color{255, 110, 235, 240};
            }
        } else {
            c = grain(p->material, p->visualSeed, frame);
            c.a = 255;
        }
        DrawRectangleRec({wx, wy, 1.0f, 1.0f}, c);
        if (sparsePts.size() <= 40) sparsePts.push_back({wx + 0.5f, wy + 0.5f});
    }
    sf.lastMatchCount = totalMatches;
    // Highlight rare/sparse matches with subtle pulsing rings so even 1 pixel of Sulfur pops out!
    if (!sparsePts.empty() && sparsePts.size() <= 40 && sf.mode != SearchFilter::Mode::FusedSolids) {
        const float pulse = 0.55f + 0.45f * std::sin(float(GetTime() * 5.0));
        const float r = (5.0f + 2.0f * pulse) / std::max(0.25f, zoom);
        const Color ring = Color{110, 245, 255, static_cast<unsigned char>(120 + 110 * pulse)};
        for (const Vector2& pt : sparsePts) {
            DrawCircleLinesV(pt, r, ring);
        }
    }
}

struct ViewSelector {
    View current = View::Normal;
    double changed = -1;
    void input() {
        View next = current;
        if (IsKeyPressed(KEY_ZERO)) next = current == View::Chunks ? View::Normal : View::Chunks;
        if (IsKeyPressed(KEY_ONE) || IsKeyPressed(KEY_G))
            next = current == View::Gravity ? View::Normal : View::Gravity;
        if (IsKeyPressed(KEY_TWO)) next = current == View::Pressure ? View::Normal : View::Pressure;
        if (IsKeyPressed(KEY_THREE)) next = current == View::Search ? View::Normal : View::Search;
        if (IsKeyPressed(KEY_SIX)) next = View::Temperature;
        if (IsKeyPressed(KEY_SEVEN)) next = View::Normal;
        if (IsKeyPressed(KEY_NINE)) next = current == View::Life ? View::Normal : View::Life;
        if (next != current) {
            current = next;
            changed = GetTime();
        }
    }
    void draw(int height) const {
        const float flash = std::max(0.0f, 1.0f - float(GetTime() - changed) * 2);
        DrawRectangle(14, height - 90, Sidebar - 28, 30, Fade(Accent, flash * 0.55f));
        label(current == View::Chunks ? "0   Chunk view" :
              current == View::Gravity ? "1   Gravity view" :
              current == View::Pressure ? "2   Pressure view" :
              current == View::Search ? "3   Search view" :
              current == View::Temperature ? "6   Temperature view" :
              current == View::Life ? "9   Life view" : "7   Normal view",
              24, height - 86, flash > 0 ? WHITE : Accent);
    }
};
}
