add_executable(agi_tests
    EngineTests.cpp
)

target_link_libraries(agi_tests
    PRIVATE
        agi_engine
        agi_project_warnings
)

agi_apply_optimization_policy(agi_tests)

add_test(NAME agi_engine_tests COMMAND agi_tests)
