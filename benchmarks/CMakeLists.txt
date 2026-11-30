add_executable(agi_benchmarks
    src/main.cpp
    src/MathWorkloads.cpp
)

if(MSVC)
    # Keep the timed kernels opaque even in an LTO build; retain optimized assembly.
    set_source_files_properties(src/MathWorkloads.cpp PROPERTIES COMPILE_OPTIONS "/GL-;/FAs")
endif()

target_link_libraries(agi_benchmarks
    PRIVATE
        agi_engine
        agi_project_warnings
)

agi_apply_optimization_policy(agi_benchmarks)

add_custom_command(TARGET agi_benchmarks POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/shaders"
        "$<TARGET_FILE_DIR:agi_benchmarks>/shaders"
    COMMENT "Copying HLSL shaders to agi_benchmarks output directory"
)

add_test(
    NAME agi_benchmarks_smoke
    COMMAND agi_benchmarks --warmup 2 --samples 5 --filter math.mat4_multiply_1k
)

# Standalone Release baseline for the portable AGI Motion scalar path.
add_executable(agi_motion_baseline src/MotionBaseline.cpp)
target_link_libraries(agi_motion_baseline PRIVATE agi_project_warnings)
target_include_directories(agi_motion_baseline PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_baseline)

add_executable(agi_motion_transition_bench src/MotionTransitionBench.cpp)
target_link_libraries(agi_motion_transition_bench PRIVATE agi_project_warnings)
target_include_directories(agi_motion_transition_bench PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_transition_bench)

add_executable(agi_motion_mask_bench src/MotionMaskBench.cpp)
target_link_libraries(agi_motion_mask_bench PRIVATE agi_project_warnings)
target_include_directories(agi_motion_mask_bench PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_mask_bench)

add_executable(agi_motion_additive_bench src/MotionAdditiveBench.cpp)
target_link_libraries(agi_motion_additive_bench PRIVATE agi_project_warnings)
target_include_directories(agi_motion_additive_bench PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_additive_bench)

add_executable(agi_motion_compression_bench src/MotionCompressionBench.cpp)
target_link_libraries(agi_motion_compression_bench PRIVATE agi_project_warnings)
target_include_directories(agi_motion_compression_bench PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_compression_bench)

add_executable(agi_motion_quantized_bench src/MotionQuantizedBench.cpp)
target_link_libraries(agi_motion_quantized_bench PRIVATE agi_project_warnings)
target_include_directories(agi_motion_quantized_bench PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_quantized_bench)

add_executable(agi_motion_decoder_probe src/MotionDecoderProbe.cpp)
target_link_libraries(agi_motion_decoder_probe PRIVATE agi_project_warnings)
target_include_directories(agi_motion_decoder_probe PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_decoder_probe)
add_executable(agi_motion_decoder_bench src/MotionDecoderBench.cpp)
target_link_libraries(agi_motion_decoder_bench PRIVATE agi_project_warnings)
target_include_directories(agi_motion_decoder_bench PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)
agi_apply_optimization_policy(agi_motion_decoder_bench)
