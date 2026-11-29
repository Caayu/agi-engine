cmake_minimum_required(VERSION 3.20)

# Register custom configurations before project() for multi-config generators.
# On a first (clean) configure CMAKE_CONFIGURATION_TYPES is not defined yet, so
# also ask the generator; otherwise Profiling/Distribution only appear after a
# second configure pass.
get_property(_agi_multi_config GLOBAL PROPERTY GENERATOR_IS_MULTI_CONFIG)
if(_agi_multi_config OR DEFINED CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_CONFIGURATION_TYPES "Debug;Release;Profiling;Distribution;RelWithDebInfo;MinSizeRel"
        CACHE STRING "Available AGI Engine build configurations" FORCE)
endif()

project(agi_engine
    VERSION 0.6.5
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

# Single-config generator build type validation and default
if(NOT CMAKE_CONFIGURATION_TYPES)
    if(NOT CMAKE_BUILD_TYPE)
        set(CMAKE_BUILD_TYPE "Release" CACHE STRING "Choose the build type" FORCE)
    endif()
    set_property(CACHE CMAKE_BUILD_TYPE PROPERTY STRINGS
        "Debug" "Release" "Profiling" "Distribution" "RelWithDebInfo" "MinSizeRel")
endif()

# ----------------------------------------------------------------------------
# Build & Optimization Options
# ----------------------------------------------------------------------------
option(AGI_ENABLE_PROFILING   "Enable CPU, GPU, and memory profiling instrumentation" ON)
option(AGI_DISTRIBUTION_BUILD "Force distribution build with profiling stripped" OFF)
option(AGI_ENABLE_LTO         "Enable Link-Time Optimization (IPO/LTCG) in optimized configs" OFF)
option(AGI_BUILD_BENCHMARKS   "Build the agi_benchmarks performance suite" ON)

set(AGI_PGO_MODE "OFF" CACHE STRING "Profile-Guided Optimization mode: OFF, INSTRUMENT, OPTIMIZE")
set_property(CACHE AGI_PGO_MODE PROPERTY STRINGS "OFF" "INSTRUMENT" "OPTIMIZE")
set(AGI_PGO_DIR "${CMAKE_BINARY_DIR}/pgo" CACHE PATH "Directory storing PGO profile artifacts")

# ----------------------------------------------------------------------------
# Reproducible Configuration Flags (Debug, Release, Profiling, Distribution)
# ----------------------------------------------------------------------------
if(MSVC)
    set(CMAKE_CXX_FLAGS_PROFILING          "/Zi /O2 /Ob2 /Oy- /DNDEBUG" CACHE STRING "Flags for Profiling C++ builds" FORCE)
    set(CMAKE_EXE_LINKER_FLAGS_PROFILING   "/DEBUG /INCREMENTAL:NO /OPT:REF /OPT:ICF" CACHE STRING "Linker flags for Profiling executables" FORCE)
    set(CMAKE_SHARED_LINKER_FLAGS_PROFILING "/DEBUG /INCREMENTAL:NO /OPT:REF /OPT:ICF" CACHE STRING "Linker flags for Profiling shared libs" FORCE)
    set(CMAKE_MODULE_LINKER_FLAGS_PROFILING "/DEBUG /INCREMENTAL:NO /OPT:REF /OPT:ICF" CACHE STRING "Linker flags for Profiling modules" FORCE)
    set(CMAKE_STATIC_LINKER_FLAGS_PROFILING "" CACHE STRING "Archiver flags for Profiling static libs" FORCE)

    set(CMAKE_CXX_FLAGS_DISTRIBUTION          "/O2 /Ob2 /DNDEBUG" CACHE STRING "Flags for Distribution C++ builds" FORCE)
    set(CMAKE_EXE_LINKER_FLAGS_DISTRIBUTION   "/INCREMENTAL:NO /OPT:REF /OPT:ICF" CACHE STRING "Linker flags for Distribution executables" FORCE)
    set(CMAKE_SHARED_LINKER_FLAGS_DISTRIBUTION "/INCREMENTAL:NO /OPT:REF /OPT:ICF" CACHE STRING "Linker flags for Distribution shared libs" FORCE)
    set(CMAKE_MODULE_LINKER_FLAGS_DISTRIBUTION "/INCREMENTAL:NO /OPT:REF /OPT:ICF" CACHE STRING "Linker flags for Distribution modules" FORCE)
    set(CMAKE_STATIC_LINKER_FLAGS_DISTRIBUTION "" CACHE STRING "Archiver flags for Distribution static libs" FORCE)
else()
    set(CMAKE_CXX_FLAGS_PROFILING          "-O3 -g -fno-omit-frame-pointer -DNDEBUG" CACHE STRING "Flags for Profiling C++ builds" FORCE)
    set(CMAKE_EXE_LINKER_FLAGS_PROFILING   "" CACHE STRING "Linker flags for Profiling executables" FORCE)
    set(CMAKE_SHARED_LINKER_FLAGS_PROFILING "" CACHE STRING "Linker flags for Profiling shared libs" FORCE)
    set(CMAKE_MODULE_LINKER_FLAGS_PROFILING "" CACHE STRING "Linker flags for Profiling modules" FORCE)
    set(CMAKE_STATIC_LINKER_FLAGS_PROFILING "" CACHE STRING "Archiver flags for Profiling static libs" FORCE)

    set(CMAKE_CXX_FLAGS_DISTRIBUTION          "-O3 -DNDEBUG" CACHE STRING "Flags for Distribution C++ builds" FORCE)
    set(CMAKE_EXE_LINKER_FLAGS_DISTRIBUTION   "" CACHE STRING "Linker flags for Distribution executables" FORCE)
    set(CMAKE_SHARED_LINKER_FLAGS_DISTRIBUTION "" CACHE STRING "Linker flags for Distribution shared libs" FORCE)
    set(CMAKE_MODULE_LINKER_FLAGS_DISTRIBUTION "" CACHE STRING "Linker flags for Distribution modules" FORCE)
    set(CMAKE_STATIC_LINKER_FLAGS_DISTRIBUTION "" CACHE STRING "Archiver flags for Distribution static libs" FORCE)
endif()

# Compiler warning, conformance, and portable optimization configuration
add_library(agi_project_warnings INTERFACE)
if(MSVC)
    target_compile_options(agi_project_warnings INTERFACE
        /W4
        /permissive-
        /Zc:__cplusplus
        /Zc:inline
        /EHsc
        /utf-8
        $<$<NOT:$<CONFIG:Debug>>:/Gy>
        $<$<NOT:$<CONFIG:Debug>>:/Gw>
    )
    # Visual Studio generator: compile the files of one project in parallel
    # (MSBuild itself builds projects one at a time with --parallel 1). Ninja
    # schedules every file on its own and must not get /MP on top.
    if(CMAKE_GENERATOR MATCHES "Visual Studio")
        target_compile_options(agi_project_warnings INTERFACE /MP)
    endif()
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

target_compile_definitions(agi_project_warnings INTERFACE
    AGI_BUILD_CONFIG_STR="$<CONFIG>"
    AGI_LTO_ENABLED=$<BOOL:${AGI_ENABLE_LTO}>
    AGI_PGO_MODE_STR="${AGI_PGO_MODE}"
)

# ----------------------------------------------------------------------------
# Portable LTO (IPO) and PGO Helper Function
# ----------------------------------------------------------------------------
set(_agi_ipo_supported FALSE)
if(AGI_ENABLE_LTO AND AGI_PGO_MODE STREQUAL "OFF")
    include(CheckIPOSupported)
    check_ipo_supported(RESULT _agi_ipo_supported OUTPUT _agi_ipo_error)
    if(NOT _agi_ipo_supported)
        message(WARNING "AGI_ENABLE_LTO requested, but IPO is not supported by toolchain: ${_agi_ipo_error}")
    endif()
endif()

if(NOT AGI_PGO_MODE STREQUAL "OFF")
    if(NOT AGI_PGO_MODE STREQUAL "INSTRUMENT" AND NOT AGI_PGO_MODE STREQUAL "OPTIMIZE")
        message(FATAL_ERROR "Invalid AGI_PGO_MODE='${AGI_PGO_MODE}'. Expected OFF, INSTRUMENT, or OPTIMIZE.")
    endif()
    file(MAKE_DIRECTORY "${AGI_PGO_DIR}")
endif()

function(agi_apply_optimization_policy target_name)
    if(_agi_ipo_supported)
        set_target_properties(${target_name} PROPERTIES
            INTERPROCEDURAL_OPTIMIZATION_RELEASE ON
            INTERPROCEDURAL_OPTIMIZATION_PROFILING ON
            INTERPROCEDURAL_OPTIMIZATION_DISTRIBUTION ON
            INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO ON
        )
    endif()

    if(AGI_PGO_MODE STREQUAL "OFF")
        return()
    endif()

    get_target_property(_target_type ${target_name} TYPE)
    if(MSVC)
        target_compile_options(${target_name} PRIVATE $<$<NOT:$<CONFIG:Debug>>:/GL>)
        if(_target_type STREQUAL "STATIC_LIBRARY")
            set_property(TARGET ${target_name} APPEND_STRING PROPERTY STATIC_LIBRARY_FLAGS " /LTCG")
        elseif(_target_type STREQUAL "EXECUTABLE" OR _target_type STREQUAL "SHARED_LIBRARY")
            if(AGI_PGO_MODE STREQUAL "INSTRUMENT")
                target_link_options(${target_name} PRIVATE
                    $<$<NOT:$<CONFIG:Debug>>:/LTCG:PGINSTRUMENT>
                    "$<$<NOT:$<CONFIG:Debug>>:/PGD:${AGI_PGO_DIR}/${target_name}.pgd>"
                )
            elseif(AGI_PGO_MODE STREQUAL "OPTIMIZE")
                target_link_options(${target_name} PRIVATE
                    $<$<NOT:$<CONFIG:Debug>>:/LTCG:PGOPTIMIZE>
                    "$<$<NOT:$<CONFIG:Debug>>:/PGD:${AGI_PGO_DIR}/${target_name}.pgd>"
                )
            endif()
        endif()
    elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang")
        if(AGI_PGO_MODE STREQUAL "INSTRUMENT")
            target_compile_options(${target_name} PRIVATE "-fprofile-instr-generate=${AGI_PGO_DIR}/${target_name}-%p.profraw")
            if(NOT _target_type STREQUAL "STATIC_LIBRARY")
                target_link_options(${target_name} PRIVATE "-fprofile-instr-generate=${AGI_PGO_DIR}/${target_name}-%p.profraw")
            endif()
        elseif(AGI_PGO_MODE STREQUAL "OPTIMIZE")
            target_compile_options(${target_name} PRIVATE "-fprofile-instr-use=${AGI_PGO_DIR}/agi.profdata")
            if(NOT _target_type STREQUAL "STATIC_LIBRARY")
                target_link_options(${target_name} PRIVATE "-fprofile-instr-use=${AGI_PGO_DIR}/agi.profdata")
            endif()
        endif()
    elseif(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        if(AGI_PGO_MODE STREQUAL "INSTRUMENT")
            target_compile_options(${target_name} PRIVATE "-fprofile-generate=${AGI_PGO_DIR}")
            if(NOT _target_type STREQUAL "STATIC_LIBRARY")
                target_link_options(${target_name} PRIVATE "-fprofile-generate=${AGI_PGO_DIR}")
            endif()
        elseif(AGI_PGO_MODE STREQUAL "OPTIMIZE")
            target_compile_options(${target_name} PRIVATE "-fprofile-use=${AGI_PGO_DIR}" "-fprofile-correction")
            if(NOT _target_type STREQUAL "STATIC_LIBRARY")
                target_link_options(${target_name} PRIVATE "-fprofile-use=${AGI_PGO_DIR}" "-fprofile-correction")
            endif()
        endif()
    endif()
endfunction()

enable_testing()

add_subdirectory(engine)
add_subdirectory(sandbox)
add_subdirectory(tests)
if(AGI_BUILD_BENCHMARKS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/benchmarks/CMakeLists.txt")
    add_subdirectory(benchmarks)
endif()
