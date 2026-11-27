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
