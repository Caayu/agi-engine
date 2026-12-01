add_library(agi_memory_hooks OBJECT
    src/core/MemoryHooks.cpp
)

target_include_directories(agi_memory_hooks
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/include
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

target_link_libraries(agi_memory_hooks
    PRIVATE
        agi_project_warnings
)

if(AGI_DISTRIBUTION_BUILD OR NOT AGI_ENABLE_PROFILING)
    target_compile_definitions(agi_memory_hooks PRIVATE AGI_PROFILING_DEFAULT=0)
else()
    target_compile_definitions(agi_memory_hooks PRIVATE
        AGI_PROFILING_DEFAULT=$<IF:$<CONFIG:Distribution>,0,1>
    )
endif()

agi_apply_optimization_policy(agi_memory_hooks)

add_library(agi_engine STATIC
    src/arcana/Arcana.cpp
    src/assets/GltfAsset.cpp
    src/assets/GltfSkinnedModel.cpp
    src/assets/SceneManifest.cpp
    src/combat/BladeResolver.cpp
    src/combat/SwordCombat.cpp
    src/core/Application.cpp
    src/core/Log.cpp
    src/core/MemoryStats.cpp
    src/core/Profiler.cpp
    src/core/Time.cpp
    src/elements/Elements.cpp
    src/identity/Identity.cpp
    src/input/InputMap.cpp
    src/inventory/Inventory.cpp
    src/motion/ActionLayer.cpp
    src/motion/ActionManifest.cpp
    src/motion/CharacterAnimator.cpp
    src/motion/CharacterCamera.cpp
    src/motion/CharacterController.cpp
    src/motion/Equipment.cpp
    src/motion/LimbIk.cpp
    src/physics/CollisionShapes.cpp
    src/physics/ContinuousCollision.cpp
    src/physics/ConvexPolytope.cpp
    src/physics/DynamicAabbTree.cpp
    src/physics/Joints.cpp
    src/physics/Narrowphase.cpp
    src/physics/PhysicsMaterial.cpp
    src/physics/PhysicsWorld.cpp
    src/physics/RigidBody.cpp
    src/physics/RodMotionCast.cpp
    src/physics/Sensors.cpp
    src/physics/SpatialQuery.cpp
    src/platform/GamepadXInput.cpp
    src/platform/Input.cpp
    src/platform/WindowWin32.cpp
    src/progression/Progression.cpp
    src/renderer/GraphicsDevice.cpp
    src/renderer/Mesh.cpp
    src/renderer/SkinnedMesh.cpp
    src/renderer/Primitives.cpp
    src/renderer/Renderer.cpp
    src/renderer/Shader.cpp
    src/renderer/ShadowMap.cpp
    src/renderer/Texture2D.cpp
    src/renderer/UiRenderer.cpp
    src/ui/Ui.cpp
    src/rpg/RpgWorld.cpp
    src/social/Social.cpp
    src/scene/Camera.cpp
    src/scene/Scene.cpp
    src/scene/Transform.cpp
)

target_include_directories(agi_engine
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
    PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}/src
)

if(AGI_DISTRIBUTION_BUILD OR NOT AGI_ENABLE_PROFILING)
    target_compile_definitions(agi_engine PUBLIC AGI_PROFILING_DEFAULT=0)
else()
    target_compile_definitions(agi_engine PUBLIC
        AGI_PROFILING_DEFAULT=$<IF:$<CONFIG:Distribution>,0,1>
    )
endif()

target_link_libraries(agi_engine
    PUBLIC
        agi_project_warnings
    INTERFACE
        $<TARGET_OBJECTS:agi_memory_hooks>
    PRIVATE
        d3d12
        dxgi
        d3dcompiler
        user32
        gdi32
        xinput
)

agi_apply_optimization_policy(agi_engine)

# MemoryHooks.obj reaches every executable only through the link interface
# above, which does not order the build: without this, building one target in a
# fresh directory failed with LNK1181 (MemoryHooks.obj not built yet).
add_dependencies(agi_engine agi_memory_hooks)
