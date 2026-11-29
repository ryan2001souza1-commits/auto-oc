# ============================================================
# AutoOC — top level build script
#
# Stage 0 (Etapa 0): architecture skeleton.
# Detection/monitoring only. No overclock, no voltage, fan or
# clock manipulation of any kind is implemented at this stage.
# ============================================================

cmake_minimum_required(VERSION 3.21)

project(autooc
        VERSION 0.1.0
        DESCRIPTION "AutoOC - hardware detection, monitoring, benchmark and safe performance tuning"
        LANGUAGES CXX)

# ------------------------------------------------------------
# Language / global settings
# ------------------------------------------------------------
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

# Make IDEs and clangd aware of the compilation database when the
# generator supports it (ignored by generators that do not).
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

option(AUTOOC_BUILD_TESTS "Build the automated test suite" ON)
option(AUTOOC_WARNINGS_AS_ERRORS "Treat compiler warnings as errors" OFF)

# ------------------------------------------------------------
# Version header (single source of truth: project(... VERSION))
# ------------------------------------------------------------
set(AUTOOC_VERSION_MAJOR ${PROJECT_VERSION_MAJOR})
set(AUTOOC_VERSION_MINOR ${PROJECT_VERSION_MINOR})
set(AUTOOC_VERSION_PATCH ${PROJECT_VERSION_PATCH})
set(AUTOOC_VERSION       ${PROJECT_VERSION})

configure_file(
    "${CMAKE_CURRENT_SOURCE_DIR}/include/autooc/core/version.hpp.in"
    "${CMAKE_CURRENT_BINARY_DIR}/generated/autooc/core/version.hpp"
    @ONLY)

# ------------------------------------------------------------
# Compiler warnings shared by every AutoOC target
# ------------------------------------------------------------
function(autooc_set_warnings target)
    if(MSVC)
        target_compile_options(${target} PRIVATE
            /W4            # high signal level for our own code
            /permissive-   # standard conforming MSVC mode
            /utf-8         # sources and strings are UTF-8
            /Zc:__cplusplus
            /Zc:preprocessor
            /MP           # parallel compilation
            # The Windows SDK triggers C5105 (macro expansion with `defined`)
            # inside its own headers; it is a system-header false positive.
            /wd5105
        )
        if(AUTOOC_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE /WX)
        endif()
    else()
        # Future non-MSVC toolchains (Linux port).
        target_compile_options(${target} PRIVATE -Wall -Wextra -Wpedantic)
        if(AUTOOC_WARNINGS_AS_ERRORS)
            target_compile_options(${target} PRIVATE -Werror)
        endif()
    endif()
endfunction()

# ------------------------------------------------------------
# autooc_core — platform independent modules + platform backend
# ------------------------------------------------------------
add_library(autooc_core STATIC
    # core
    include/autooc/core/types.hpp
    include/autooc/core/module.hpp
    include/autooc/core/version.hpp.in
    src/core/types.cpp
    src/core/module.cpp

    # hardware (interfaces + pure classification helpers)
    include/autooc/hardware/cpu.hpp
    include/autooc/hardware/gpu.hpp
    include/autooc/hardware/memory.hpp
    include/autooc/hardware/motherboard.hpp
    include/autooc/hardware/driver.hpp
    include/autooc/hardware/inventory.hpp
    include/autooc/hardware/detector.hpp
    src/hardware/describe.cpp

    # monitoring
    include/autooc/monitoring/sensor.hpp
    include/autooc/monitoring/monitor.hpp
    include/autooc/monitoring/engine.hpp
    include/autooc/monitoring/history.hpp
    include/autooc/monitoring/cpu_usage.hpp
    include/autooc/monitoring/provider.hpp
    include/autooc/monitoring/gpu_provider.hpp
    src/monitoring/monitor.cpp
    src/monitoring/engine.cpp
    src/monitoring/history.cpp
    src/monitoring/cpu_usage.cpp
    src/monitoring/provider_registry.cpp

    # safety
    include/autooc/safety/capability.hpp
    include/autooc/safety/validator.hpp
    src/safety/validator.cpp

    # benchmark
    include/autooc/benchmark/benchmark.hpp
    src/benchmark/benchmark.cpp
)

target_include_directories(autooc_core
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "${CMAKE_CURRENT_BINARY_DIR}/generated"
)

autooc_set_warnings(autooc_core)

# ------------------------------------------------------------
# Platform backend selection (fail-closed: unknown platforms get
# a stub backend that reports "unsupported" instead of guessing).
# ------------------------------------------------------------
if(WIN32)
    target_sources(autooc_core PRIVATE
        src/platform/windows/hardware_windows.cpp
        src/platform/windows/monitoring_windows.cpp
        src/platform/windows/cpu_provider.cpp
        src/platform/windows/memory_provider.cpp
        src/platform/windows/gpu_performance_provider.cpp
        src/platform/windows/nvidia_provider.cpp
        src/platform/windows/amd_provider.cpp
        src/platform/windows/intel_provider.cpp
        src/platform/windows/unsupported_provider.cpp
    )
    # System libraries only (shipped with the Windows SDK).
    #   dxgi      -> adapter enumeration (hardware detection)
    #   advapi32  -> registry / security
    #   powrprof  -> CallNtPowerInformation (CPU frequency)
    #   pdh       -> Windows performance counters (GPU engine / memory)
    #   setupapi  -> driver enumeration
    target_link_libraries(autooc_core PUBLIC dxgi advapi32 powrprof setupapi pdh)
else()
    target_sources(autooc_core PRIVATE
        src/platform/stub/hardware_stub.cpp
        src/platform/stub/monitoring_stub.cpp
    )
endif()

# ------------------------------------------------------------
# autooc executable (application entry point)
# ------------------------------------------------------------
add_executable(autooc_app
    src/app/main.cpp
)
set_target_properties(autooc_app PROPERTIES OUTPUT_NAME autooc)
target_link_libraries(autooc_app PRIVATE autooc_core)
autooc_set_warnings(autooc_app)

# ------------------------------------------------------------
# Tests
# ------------------------------------------------------------
if(AUTOOC_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

# ------------------------------------------------------------
# Summary
# ------------------------------------------------------------
message(STATUS "AutoOC ${PROJECT_VERSION}")
message(STATUS "  C++ standard     : ${CMAKE_CXX_STANDARD}")
message(STATUS "  Compiler         : ${CMAKE_CXX_COMPILER_ID} ${CMAKE_CXX_COMPILER_VERSION}")
message(STATUS "  Tests            : ${AUTOOC_BUILD_TESTS}")
message(STATUS "  Warnings as error: ${AUTOOC_WARNINGS_AS_ERRORS}")
