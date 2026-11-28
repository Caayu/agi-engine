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

add_executable(agi_tests_dist_strip
    DistStripTests.cpp
)

target_link_libraries(agi_tests_dist_strip
    PRIVATE
        agi_project_warnings
)
# This is a header-only compile contract, not a test of an instrumented library.
# Linking agi_engine here would mix incompatible ProfileScope definitions.
target_include_directories(agi_tests_dist_strip PRIVATE ${PROJECT_SOURCE_DIR}/engine/include)

agi_apply_optimization_policy(agi_tests_dist_strip)

add_test(NAME agi_dist_strip_tests COMMAND agi_tests_dist_strip)

add_executable(agi_audit_tests AuditTests.cpp)
target_link_libraries(agi_audit_tests PRIVATE agi_engine agi_project_warnings)
agi_apply_optimization_policy(agi_audit_tests)
add_test(NAME agi_audit_tests COMMAND agi_audit_tests)
