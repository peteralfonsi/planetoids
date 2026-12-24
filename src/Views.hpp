#pragma once
#include "WorldPixels.hpp"

namespace ui {
enum class View { Normal = 7, Chunks = 0, Gravity = 1, Pressure = 2, Temperature = 6, Life = 9 };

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

struct ViewSelector {
    View current = View::Normal;
    double changed = -1;
    void input() {
        View next = current;
        if (IsKeyPressed(KEY_ZERO)) next = current == View::Chunks ? View::Normal : View::Chunks;
        if (IsKeyPressed(KEY_ONE) || IsKeyPressed(KEY_G))
            next = current == View::Gravity ? View::Normal : View::Gravity;
        if (IsKeyPressed(KEY_TWO)) next = current == View::Pressure ? View::Normal : View::Pressure;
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
              current == View::Temperature ? "6   Temperature view" :
              current == View::Life ? "9   Life view" : "7   Normal view",
              24, height - 86, flash > 0 ? WHITE : Accent);
    }
};
}
