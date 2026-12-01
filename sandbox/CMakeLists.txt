# Game code shared by the executables and the headless tests, compiled once per
# build directory. Until v0.6.4 each test listed these sources itself, so
# ArcanaGame.cpp was compiled seven times and VillageAssetBuilder.cpp eleven.
# The tests still run the same source as the executables (agi-testing).
function(agi_sandbox_library name)
    add_library(${name} STATIC ${ARGN})
    target_link_libraries(${name} PUBLIC agi_engine PRIVATE agi_project_warnings)
    agi_apply_optimization_policy(${name})
endfunction()

agi_sandbox_library(agi_village_assets src/village/VillageAssetBuilder.hpp src/village/VillageAssetBuilder.cpp)
# v0.6.7C-R1: the triangles a scene draws, on the CPU, to measure colliders against (tests and diagnostics only).
agi_sandbox_library(agi_visual_world src/village/VisualWorld.hpp src/village/VisualWorld.cpp)
agi_sandbox_library(agi_playground_level src/playground/PlaygroundLevel.hpp src/playground/PlaygroundLevel.cpp)
agi_sandbox_library(agi_demo_overlay src/physics_demo/DemoOverlay.hpp src/physics_demo/DemoOverlay.cpp)
agi_sandbox_library(agi_arcana_game
    src/arcana/ArcanaGame.hpp
    src/arcana/ArcanaGame.cpp
    src/arcana/ProgressionContent.hpp
    src/arcana/ProgressionContent.cpp
    src/arcana/InventoryContent.hpp
    src/arcana/InventoryContent.cpp
    src/social/SocialContent.hpp
    src/social/SocialContent.cpp
    src/social/VillageSociety.hpp
    src/social/VillageSociety.cpp
    src/social/SocialText.hpp
    src/social/SocialText.cpp
    src/social/SocialBench.hpp
    src/social/SocialBench.cpp
)
# v0.6.6: the Collision Integrity Lab, a bench built from the physics' public
# API only. The village hosts it; agi_collision_lab_tests runs it without a window.
agi_sandbox_library(agi_collision_lab src/lab/CollisionLab.hpp src/lab/CollisionLab.cpp)
# v0.6.7A: the blade bench (a wall, a corridor, doors, loose things, a barrier,
# an open yard). The village hosts it; agi_blade_lab_tests plays it without a window.
agi_sandbox_library(agi_blade_lab src/lab/BladeLab.hpp src/lab/BladeLab.cpp)
# v0.6.7B: the gravity bench (a hall with six surfaces to stand on, a ring to
# walk from floor to ceiling, five zones of other gravities) and the visitor's
# own gravity. The village hosts it; agi_gravity_lab_tests plays it without a window.
agi_sandbox_library(agi_gravity_lab src/lab/GravityLab.hpp src/lab/GravityLab.cpp)
agi_sandbox_library(agi_player_ui src/ui/PlayerUi.hpp src/ui/PlayerUi.cpp)
# AGI Motion: skinned characters in the game (asset, animator, draws) and the
# village's hooks (the player's animated body, the showcase).
agi_sandbox_library(agi_animated_character
    src/motion/AnimatedCharacter.hpp src/motion/AnimatedCharacter.cpp
    src/motion/VillageMotion.hpp src/motion/VillageMotion.cpp)
target_link_libraries(agi_player_ui PUBLIC agi_arcana_game)
# AGI Motion M7: the player's combat and equipment as the body shows them, read
# from the gameplay (read only).
agi_sandbox_library(agi_combat_presentation src/motion/CombatPresentation.hpp src/motion/CombatPresentation.cpp)
target_link_libraries(agi_combat_presentation PUBLIC agi_arcana_game agi_animated_character)

add_executable(agi_sandbox
    src/main.cpp
    src/CubeSandboxApp.hpp
    src/CubeSandboxApp.cpp
)

target_link_libraries(agi_sandbox
    PRIVATE
        agi_engine
        agi_project_warnings
)

agi_apply_optimization_policy(agi_sandbox)


# v0.4 interactive physics demonstration (broadphase trees, spatial queries,
# stress mode, metrics overlay). See docs/V0_4_SCALABLE_PHYSICS.md.
add_executable(agi_physics_demo
    src/physics_demo/main.cpp
    src/physics_demo/PhysicsDemoApp.hpp
    src/physics_demo/PhysicsDemoApp.cpp
)
target_link_libraries(agi_physics_demo PRIVATE agi_demo_overlay agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_physics_demo)
# v0.5 AGI Playground: the playable test ground (character controller,
# first/third-person camera, action input, moving platforms, physics yard).
# Reuses the metrics overlay of the physics demo.
add_executable(agi_playground
    src/playground/main.cpp
    src/playground/PlaygroundApp.hpp
    src/playground/PlaygroundApp.cpp
)
target_link_libraries(agi_playground PRIVATE agi_playground_level agi_demo_overlay agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_playground)


# v0.5.2 Nordic Living Village: glTF/GLB 3D asset foundation, data-driven
# .scene loader, compound building colliders, and first-person village exploration.
# v0.5.3: src/common/CollisionDebugView draws the physics colliders (F3).
# v0.6: src/arcana is the playable side of Arcana and sword combat (logic in
# ArcanaGame, shared with the tests; temporary feedback in ArcanaVisuals).
add_executable(agi_village
    src/village/main.cpp
    src/village/VillageApp.hpp
    src/village/VillageApp.cpp
    src/village/VillagePerf.cpp
    src/village/VillageProbe.hpp
    src/village/VillageProbe.cpp
    src/common/CollisionDebugView.hpp
    src/common/CollisionDebugView.cpp
    src/common/ShapeBatch.hpp
    src/common/ShapeBatch.cpp
    src/arcana/ArcanaVisuals.hpp
    src/arcana/ArcanaVisuals.cpp
)
target_link_libraries(agi_village PRIVATE agi_visual_world agi_player_ui agi_arcana_game agi_collision_lab agi_blade_lab agi_gravity_lab agi_animated_character agi_combat_presentation agi_village_assets agi_demo_overlay agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_village)

# The sandbox executables share one output directory. Copying the external HLSL
# shaders next to them from each POST_BUILD step raced under a parallel build
# (Ninja: "Error copying directory"); one target copies them once, before any
# of them links.
if(CMAKE_VERSION VERSION_GREATER_EQUAL 3.26)
    set(_agi_copy_dir copy_directory_if_different)
else()
    set(_agi_copy_dir copy_directory)
endif()
add_custom_target(agi_sandbox_shaders
    COMMAND ${CMAKE_COMMAND} -E ${_agi_copy_dir}
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:agi_village>/shaders"
    COMMENT "Copying HLSL shaders to the sandbox output directory"
    VERBATIM
)
foreach(_agi_exe agi_sandbox agi_playground agi_physics_demo agi_village)
    add_dependencies(${_agi_exe} agi_sandbox_shaders)
endforeach()
