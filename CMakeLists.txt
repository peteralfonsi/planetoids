cmake_minimum_required(VERSION 3.22)
project(planetoid_prototype VERSION 0.24.2 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(PLANETOID_BUILD_VIEWER "Build the raylib interactive viewer" ON)
option(PLANETOID_BUILD_TESTS "Build headless simulation tests" ON)

set(SIM_SOURCES
    src/ParticlePool.cpp
    src/ChunkGrid.cpp
    src/WorldGrid.cpp
    src/Simulation.cpp
    src/sim/Electronics.cpp
    src/sim/Explosives.cpp
    src/sim/Exotics.cpp
    src/Thermal.cpp
    src/Radiation.cpp
    src/Gravity.cpp
    src/Orbits.cpp
    src/Planetoids.cpp
    src/Meteor.cpp
    src/SelfGravity.cpp
    src/Translation.cpp
    src/Powder.cpp
    src/Density.cpp
    src/Flow.cpp
    src/Gas.cpp
    src/PressureGrid.cpp
    src/Solids.cpp
    src/Reactions.cpp
    src/Membrane.cpp
    src/Life.cpp
    src/life/PlantGrowth.cpp
    src/life/Microbes.cpp
    src/life/Metabolism.cpp
    src/life/Reproduction.cpp
    src/life/Balloons.cpp
    src/Animals.cpp
    src/History.cpp
    src/Mechanisms.cpp
)
add_library(planetoid-sim STATIC ${SIM_SOURCES})
target_include_directories(planetoid-sim PUBLIC src)

if(MSVC)
    target_compile_options(planetoid-sim PRIVATE /W4 /permissive-)
else()
    target_compile_options(planetoid-sim PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(PLANETOID_BUILD_VIEWER)
    include(FetchContent)
    set(BUILD_EXAMPLES OFF CACHE BOOL "Disable raylib examples" FORCE)
    set(BUILD_GAMES OFF CACHE BOOL "Disable raylib games" FORCE)
    set(BUILD_SHARED_LIBS OFF CACHE BOOL "Build raylib statically" FORCE)
    set(PLATFORM "Desktop" CACHE STRING "raylib target platform" FORCE)

    FetchContent_Declare(
        raylib
        GIT_REPOSITORY https://github.com/raysan5/raylib.git
        GIT_TAG 6.2
        GIT_SHALLOW TRUE
    )
    FetchContent_MakeAvailable(raylib)

    add_executable(planetoid-prototype src/main.cpp)
    add_custom_command(TARGET planetoid-prototype POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${CMAKE_CURRENT_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:planetoid-prototype>/assets")
    target_link_libraries(planetoid-prototype PRIVATE planetoid-sim raylib)
    if(MSVC)
        target_compile_options(planetoid-prototype PRIVATE /W4 /permissive-)
    else()
        target_compile_options(planetoid-prototype PRIVATE -Wall -Wextra -Wpedantic)
    endif()
endif()

if(PLANETOID_BUILD_TESTS)
    include(CTest)
    foreach(scene IN ITEMS self_gravity grid_stress persistence accretion orbits)
        add_executable(${scene} tests/${scene}.cpp)
        target_link_libraries(${scene} PRIVATE planetoid-sim)
        add_test(NAME ${scene} COMMAND ${scene})
    endforeach()
    add_executable(local-grids tests/local_grids.cpp)
    target_link_libraries(local-grids PRIVATE planetoid-sim)
    add_test(NAME local-grids COMMAND local-grids)
    if(PLANETOID_BUILD_VIEWER)
        add_executable(tool-editor tests/tool_editor.cpp)
        target_link_libraries(tool-editor PRIVATE planetoid-sim raylib)
        add_test(NAME tool-editor COMMAND tool-editor)
        add_executable(viewer-pixels tests/viewer_pixels.cpp)
        target_link_libraries(viewer-pixels PRIVATE planetoid-sim raylib)
        add_test(NAME viewer-pixels COMMAND viewer-pixels)
    endif()
    add_executable(planetoid-bench tests/benchmark.cpp)
    target_link_libraries(planetoid-bench PRIVATE planetoid-sim)
    add_executable(planetoid-profile tests/benchmark.cpp ${SIM_SOURCES})
    target_include_directories(planetoid-profile PRIVATE src tests)
    target_compile_definitions(planetoid-profile PRIVATE SIM_PROFILE)

    add_executable(planetoid-sim-tests tests/simulation_tests.cpp)
    target_link_libraries(planetoid-sim-tests PRIVATE planetoid-sim)
    if(MSVC)
        target_compile_options(planetoid-sim-tests PRIVATE /W4 /permissive-)
    else()
        target_compile_options(planetoid-sim-tests PRIVATE -Wall -Wextra -Wpedantic)
    endif()
    add_test(NAME planetoid-sim-tests COMMAND planetoid-sim-tests)
    add_executable(liquid-shape tests/liquid_shape.cpp)
    target_link_libraries(liquid-shape PRIVATE planetoid-sim)
    add_test(NAME liquid-shape COMMAND liquid-shape)
    add_executable(liquid-layers tests/liquid_layers.cpp)
    target_link_libraries(liquid-layers PRIVATE planetoid-sim)
    add_test(NAME liquid-layers COMMAND liquid-layers)
    add_executable(liquid-impact tests/liquid_impact.cpp)
    target_link_libraries(liquid-impact PRIVATE planetoid-sim)
    add_test(NAME liquid-impact COMMAND liquid-impact)
    add_executable(impact-heat tests/impact_heat.cpp)
    target_link_libraries(impact-heat PRIVATE planetoid-sim)
    add_test(NAME impact-heat COMMAND impact-heat)
    add_executable(meteors tests/meteors.cpp)
    target_link_libraries(meteors PRIVATE planetoid-sim)
    add_test(NAME meteors COMMAND meteors)

    add_executable(collision-bonanza tests/collision_bonanza.cpp)
    target_link_libraries(collision-bonanza PRIVATE planetoid-sim)
    add_test(NAME collision-bonanza COMMAND collision-bonanza)

    add_executable(gases tests/gases.cpp)
    target_link_libraries(gases PRIVATE planetoid-sim)
    add_test(NAME gases COMMAND gases)

    add_executable(pressure tests/pressure.cpp)
    target_link_libraries(pressure PRIVATE planetoid-sim)
    add_test(NAME pressure COMMAND pressure)
    add_executable(motion tests/motion.cpp)
    target_link_libraries(motion PRIVATE planetoid-sim)
    add_test(NAME motion COMMAND motion)
    add_executable(powder-repose tests/powder_repose.cpp)
    target_link_libraries(powder-repose PRIVATE planetoid-sim)
    add_test(NAME powder-repose COMMAND powder-repose)
    add_executable(powder-contacts tests/powder_contacts.cpp)
    target_link_libraries(powder-contacts PRIVATE planetoid-sim)
    add_test(NAME powder-contacts COMMAND powder-contacts)
    add_executable(clay-towers tests/clay_towers.cpp)
    target_link_libraries(clay-towers PRIVATE planetoid-sim)
    add_test(NAME clay-towers COMMAND clay-towers)
    add_executable(gravity tests/gravity.cpp)
    target_link_libraries(gravity PRIVATE planetoid-sim)
    add_test(NAME gravity COMMAND gravity)
    add_executable(chunk-sleep tests/chunk_sleep.cpp)
    target_link_libraries(chunk-sleep PRIVATE planetoid-sim)
    add_test(NAME chunk-sleep COMMAND chunk-sleep)
    add_executable(settling tests/settling.cpp)
    target_link_libraries(settling PRIVATE planetoid-sim)
    add_test(NAME settling COMMAND settling)
    add_executable(surface-motion tests/surface_motion.cpp)
    target_link_libraries(surface-motion PRIVATE planetoid-sim)
    add_test(NAME surface-motion COMMAND surface-motion)
    add_executable(planetoids-scenario tests/planetoids_scenario.cpp)
    target_link_libraries(planetoids-scenario PRIVATE planetoid-sim)
    add_test(NAME planetoids-scenario COMMAND planetoids-scenario)
    add_executable(phase-changes tests/phase_changes.cpp)
    target_link_libraries(phase-changes PRIVATE planetoid-sim)
    add_test(NAME phase-changes COMMAND phase-changes)
    add_executable(thermal-planet tests/thermal_planet.cpp)
    target_link_libraries(thermal-planet PRIVATE planetoid-sim)
    add_test(NAME thermal-planet COMMAND thermal-planet)
    add_executable(tool-brush tests/tool_brush.cpp)
    target_link_libraries(tool-brush PRIVATE planetoid-sim)
    add_test(NAME tool-brush COMMAND tool-brush)
    add_executable(phase-mass tests/phase_mass.cpp)
    target_link_libraries(phase-mass PRIVATE planetoid-sim)
    add_test(NAME phase-mass COMMAND phase-mass)
    add_executable(generated-hot-moon tests/generated_hot_moon.cpp)
    target_link_libraries(generated-hot-moon PRIVATE planetoid-sim)
    add_test(NAME generated-hot-moon COMMAND generated-hot-moon)
    add_executable(hot-moon tests/hot_moon.cpp)
    target_link_libraries(hot-moon PRIVATE planetoid-sim)
    add_test(NAME hot-moon COMMAND hot-moon)
    add_executable(radiation-absorption tests/radiation_absorption.cpp)
    target_link_libraries(radiation-absorption PRIVATE planetoid-sim)
    add_test(NAME radiation-absorption COMMAND radiation-absorption)
    add_executable(bremsstrahlite tests/bremsstrahlite.cpp)
    target_link_libraries(bremsstrahlite PRIVATE planetoid-sim)
    add_test(NAME bremsstrahlite COMMAND bremsstrahlite)
    add_executable(radiation-statistics tests/radiation_statistics.cpp)
    target_link_libraries(radiation-statistics PRIVATE planetoid-sim)
    add_test(NAME radiation-statistics COMMAND radiation-statistics)
    add_executable(radiation tests/radiation.cpp)
    target_link_libraries(radiation PRIVATE planetoid-sim)
    add_test(NAME radiation COMMAND radiation)
    add_executable(thermal tests/thermal.cpp)
    target_link_libraries(thermal PRIVATE planetoid-sim)
    add_test(NAME thermal COMMAND thermal)
    add_executable(materials tests/materials.cpp)
    target_link_libraries(materials PRIVATE planetoid-sim)
    add_test(NAME materials COMMAND materials)
    add_executable(solids tests/solids.cpp)
    target_link_libraries(solids PRIVATE planetoid-sim)
    add_test(NAME solids COMMAND solids)

    add_executable(reactions tests/reactions.cpp)
    target_link_libraries(reactions PRIVATE planetoid-sim)
    add_test(NAME reactions COMMAND reactions)

    add_executable(membranes tests/membranes.cpp)
    target_link_libraries(membranes PRIVATE planetoid-sim)
    add_test(NAME membranes COMMAND membranes)

    add_executable(life tests/life.cpp)
    target_link_libraries(life PRIVATE planetoid-sim)
    add_test(NAME life COMMAND life)
endif()
