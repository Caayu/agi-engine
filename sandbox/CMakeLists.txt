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
add_custom_command(TARGET agi_physics_demo POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:agi_physics_demo>/shaders"
    COMMENT "Copying HLSL shaders to agi_physics_demo output directory"
)
