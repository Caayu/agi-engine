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

# Copy external HLSL shaders next to the executable after build
add_custom_command(TARGET agi_sandbox POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:agi_sandbox>/shaders"
    COMMENT "Copying HLSL shaders to agi_sandbox output directory"
)

# v0.4 interactive physics demonstration (broadphase trees, spatial queries,
# stress mode, metrics overlay). See docs/V0_4_SCALABLE_PHYSICS.md.
add_executable(agi_physics_demo
    src/physics_demo/main.cpp
    src/physics_demo/PhysicsDemoApp.hpp
    src/physics_demo/PhysicsDemoApp.cpp
    src/physics_demo/DemoOverlay.hpp
    src/physics_demo/DemoOverlay.cpp
)
target_link_libraries(agi_physics_demo PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_physics_demo)
# v0.5 AGI Playground: the playable test ground (character controller,
# first/third-person camera, action input, moving platforms, physics yard).
# Reuses the metrics overlay of the physics demo.
add_executable(agi_playground
    src/playground/main.cpp
    src/playground/PlaygroundApp.hpp
    src/playground/PlaygroundApp.cpp
    src/playground/PlaygroundLevel.hpp
    src/playground/PlaygroundLevel.cpp
    src/physics_demo/DemoOverlay.hpp
    src/physics_demo/DemoOverlay.cpp
)
target_link_libraries(agi_playground PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_playground)
add_custom_command(TARGET agi_playground POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:agi_playground>/shaders"
    COMMENT "Copying HLSL shaders to agi_playground output directory"
)

add_custom_command(TARGET agi_physics_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:agi_physics_demo>/shaders"
    COMMENT "Copying HLSL shaders to agi_physics_demo output directory"
)

# v0.5.2 Nordic Living Village: glTF/GLB 3D asset foundation, data-driven
# .scene loader, compound building colliders, and first-person village exploration.
# v0.5.3: src/common/CollisionDebugView draws the physics colliders (F3).
# v0.6: src/arcana is the playable side of Arcana and sword combat (logic in
# ArcanaGame, shared with the tests; temporary feedback in ArcanaVisuals).
add_executable(agi_village
    src/village/main.cpp
    src/village/VillageApp.hpp
    src/village/VillageApp.cpp
    src/ui/PlayerUi.cpp
    src/village/VillageAssetBuilder.hpp
    src/village/VillageAssetBuilder.cpp
    src/common/CollisionDebugView.hpp
    src/common/CollisionDebugView.cpp
    src/common/ShapeBatch.hpp
    src/common/ShapeBatch.cpp
    src/arcana/ArcanaGame.hpp
    src/arcana/ArcanaGame.cpp
    src/arcana/ProgressionContent.hpp
    src/arcana/InventoryContent.hpp
    src/arcana/ProgressionContent.cpp
    src/arcana/InventoryContent.cpp
    src/arcana/ArcanaVisuals.hpp
    src/arcana/ArcanaVisuals.cpp
    src/physics_demo/DemoOverlay.hpp
    src/physics_demo/DemoOverlay.cpp
)
target_link_libraries(agi_village PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_village)
add_custom_command(TARGET agi_village POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:agi_village>/shaders"
    COMMENT "Copying HLSL shaders to agi_village output directory"
)
