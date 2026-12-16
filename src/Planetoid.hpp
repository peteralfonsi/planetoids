#pragma once

#include "WorldGrid.hpp"
#include "Gravity.hpp"
#include "Types.hpp"

namespace sim {

// Universal occupancy is shared by free particles and all moving grids.
struct Planetoid {
    GravityField field;
    Vec2 gravityCenter{256.0f, 256.0f};
    WorldGrid grid;
    // All probes for one material update must use the same reference frame.
    int materialFrame = -1;

    Planetoid(int width, int height) : grid(width, height, field) {
        gravityCenter = {width * 0.5f, height * 0.5f};
    }
};

} // namespace sim
