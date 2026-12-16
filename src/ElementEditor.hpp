#pragma once
#include "Palette.hpp"
#include <vector>

namespace ui {
struct ElementProperty {
    const char* name;
    int minimum, maximum, value;
    float scale;
    const char* format;
    void (*write)(sim::Simulation&, sim::ParticleHandle, int);
};

// Keep the controls independent of material-specific state. Store a handle,
// never a pointer into the particle pool or the resizable grid list.
struct ElementEditor {
    sim::ParticleHandle target = 0;
    const char* title = "";
    std::vector<ElementProperty> rows;
    Vector2 origin{};
    int drag = -1;

    bool open(const sim::Simulation& world, sim::ParticleHandle h, Vector2 mouse) {
        const auto* g = world.source(h);
        if (!g) return false;
        target = h;
        title = "GRAIL";
        rows = {
            {"Mass", sim::MinGrailMass, sim::MaxGrailMass, int(std::lround(g->mass())), 1.f, "%.0f",
             [](auto& w, auto id, int n) { w.configureSource(id, float(n), w.source(id)->velocity); }},
            {"Velocity X", -1000, 1000, g->velocity.x, .001f, "%+.3f cells/tick",
             [](auto& w, auto id, int n) {
                 const auto* source = w.source(id);
                 w.configureSource(id, source->mass(), {n, source->velocity.y});
             }},
            {"Velocity Y", -1000, 1000, g->velocity.y, .001f, "%+.3f cells/tick",
             [](auto& w, auto id, int n) {
                 const auto* source = w.source(id);
                 w.configureSource(id, source->mass(), {source->velocity.x, n});
             }}
        };
        origin = {mouse.x + 16, mouse.y + 12};
        drag = -1;
        return true;
    }
    Rectangle panel() const {
        const float height = 58 + 62 * rows.size();
        return {std::clamp(origin.x, float(Sidebar + 8), GetScreenWidth() - 356.f),
                std::clamp(origin.y, 8.f, GetScreenHeight() - Strip - height - 8),
                348, height};
    }
    Rectangle closeButton() const { return {panel().x + 308, panel().y + 8, 30, 28}; }
    Rectangle track(int i) const { return {panel().x + 20, panel().y + 79 + i * 62, 308, 7}; }
    void input(sim::Simulation& world, Vector2 mouse, bool click) {
        if (IsKeyPressed(KEY_ESCAPE) || (click && CheckCollisionPointRec(mouse, closeButton())) ||
            !world.particles().get(target)) {
            target = 0;
            return;
        }
        if (!IsMouseButtonDown(MOUSE_BUTTON_LEFT)) drag = -1;
        for (int i = 0; i < int(rows.size()); ++i) {
            const auto bar = track(i);
            if (click && CheckCollisionPointRec(mouse, {bar.x-8, bar.y-10, bar.width+16, 27})) drag = i;
            if (drag != i) continue;
            auto& row = rows[i];
            const float t = std::clamp((mouse.x - bar.x) / bar.width, 0.f, 1.f);
            int value = int(std::lround(std::lerp(float(row.minimum), float(row.maximum), t)));
            if (row.minimum < 0 && std::abs(value) < 12) value = 0;
            if (row.value == value) continue;
            row.value = value;
            row.write(world, target, value);
        }
    }
    void draw() const {
        const auto box = panel();
        DrawRectangleRounded(box, 0.05f, 6, Panel);
        DrawRectangleRoundedLines(box, 0.05f, 6, Accent);
        label(title, int(box.x)+18, int(box.y)+12, Accent, 24);
        const auto close = closeButton();
        DrawRectangleRec(close, PanelEdge);
        label("X", int(close.x)+10, int(close.y)+4,
              CheckCollisionPointRec(GetMousePosition(), close) ? WHITE : TextMuted);
        for (int i = 0; i < int(rows.size()); ++i) {
            const auto& row = rows[i];
            const auto bar = track(i);
            const char* text = TextFormat(row.format, row.value * row.scale);
            label(row.name, int(bar.x), int(bar.y)-30);
            label(text, int(bar.x + bar.width) - width(text), int(bar.y)-30, Accent);
            const float step = bar.width / (row.maximum - row.minimum);
            const float x = bar.x + (row.value - row.minimum) * step;
            const float zero = bar.x + (std::max(0, row.minimum) - row.minimum) * step;
            DrawRectangleRec(bar, PanelEdge);
            DrawRectangleRec({std::min(x, zero), bar.y, std::abs(x - zero), bar.height}, Accent);
            if (row.minimum < 0) DrawRectangle(int(zero)-1, int(bar.y)-4, 2, 15, TextMuted);
            DrawCircleV({x, bar.y+3.5f}, 7, WHITE);
        }
    }
};
}
