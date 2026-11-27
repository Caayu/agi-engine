add_library(agi_engine STATIC
    src/core/Application.cpp
    src/core/Log.cpp
    src/core/Time.cpp
    src/physics/Narrowphase.cpp
    src/physics/PhysicsMaterial.cpp
    src/physics/PhysicsWorld.cpp
    src/physics/RigidBody.cpp
    src/platform/Input.cpp
    src/platform/WindowWin32.cpp
    src/renderer/GraphicsDevice.cpp
    src/renderer/Mesh.cpp
    src/renderer/Primitives.cpp
    src/renderer/Renderer.cpp
    src/renderer/Shader.cpp
    src/renderer/ShadowMap.cpp
    src/renderer/Texture2D.cpp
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
    PRIVATE
        d3d12
        dxgi
        d3dcompiler
        user32
        gdi32
)

agi_apply_optimization_policy(agi_engine)
