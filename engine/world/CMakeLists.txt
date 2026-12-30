add_library(
  vice_world
  STATIC
    src/material.cpp
    src/event.cpp
    src/schedule.cpp
    src/quantity.cpp
    src/rule.cpp
    src/clock.cpp
    src/causal.cpp
    src/character.cpp
    src/vehicle.cpp
    src/character_attachment.cpp
    src/relation.cpp
    src/component.cpp
    src/presentation.cpp
    src/physical_rig.cpp
    src/dependency.cpp
    src/persistent_id.cpp
    src/planetary_body.cpp
    src/planetary_orbit.cpp
    src/planetary_system.cpp
    src/planetary_terrain.cpp
    src/planetary_collision.cpp
    src/primitives.cpp
    src/snapshot_file.cpp
    src/world.cpp
)

add_library(VICE::World ALIAS vice_world)

target_include_directories(
  vice_world
  PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
)

target_link_libraries(vice_world PUBLIC VICE::Core VICE::Math)
target_compile_features(vice_world PUBLIC cxx_std_23)
vice_enable_warnings(vice_world)
