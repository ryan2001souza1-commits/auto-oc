# AutoOC tests — zero external dependencies.
#
# A tiny in-tree test harness (tests/support) provides registration,
# assertions and a runner, so no third-party framework is pulled in.

add_library(autooc_test_support STATIC
    support/test_main.cpp
)
target_include_directories(autooc_test_support PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}/support")
target_link_libraries(autooc_test_support PUBLIC autooc_core)
autooc_set_warnings(autooc_test_support)

function(autooc_add_test_executable target)
    add_executable(${target} ${ARGN})
    target_link_libraries(${target} PRIVATE autooc_test_support)
    autooc_set_warnings(${target})
endfunction()

# ---- unit tests --------------------------------------------------
autooc_add_test_executable(autooc_unit_tests
    unit/test_core.cpp
    unit/test_hardware.cpp
    unit/test_monitoring.cpp
    unit/test_memory.cpp
    unit/test_safety.cpp
    unit/test_benchmark.cpp
)

# ---- integration tests (talk to the real platform) ---------------
autooc_add_test_executable(autooc_integration_tests
    integration/test_hardware_detection.cpp
    integration/test_monitoring_live.cpp
)

# ---- CTest registration ------------------------------------------
add_test(NAME autooc.unit COMMAND autooc_unit_tests)
add_test(NAME autooc.integration COMMAND autooc_integration_tests)
add_test(NAME autooc.app_smoke COMMAND autooc_app)

set_tests_properties(autooc.unit autooc.integration autooc.app_smoke
    PROPERTIES TIMEOUT 300)
