cmake_minimum_required(VERSION 3.20)

project(agi_engine
    VERSION 0.1.0
    DESCRIPTION "AGI (Advanced Graphics & Interaction) - Modern C++20 3D Engine"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(NOT WIN32)
    message(FATAL_ERROR "agi_engine currently targets Windows (Win32 + Direct3D 12).")
endif()

# Compiler warning and conformance configuration (interface target for clean inheritance)
add_library(agi_project_warnings INTERFACE)
if(MSVC)
    target_compile_options(agi_project_warnings INTERFACE
        /W4
        /permissive-
        /Zc:__cplusplus
        /EHsc
        /utf-8
    )
    target_compile_definitions(agi_project_warnings INTERFACE
        WIN32_LEAN_AND_MEAN
        NOMINMAX
        UNICODE
        _UNICODE
    )
else()
    target_compile_options(agi_project_warnings INTERFACE
        -Wall
        -Wextra
        -Wpedantic
    )
endif()

enable_testing()

add_subdirectory(engine)
add_subdirectory(sandbox)
add_subdirectory(tests)
