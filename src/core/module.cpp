#include "autooc/core/module.hpp"

namespace autooc::core {

const char* to_string(const ModuleId id) noexcept {
    switch (id) {
        case ModuleId::core:
            return "core";
        case ModuleId::hardware:
            return "hardware";
        case ModuleId::monitoring:
            return "monitoring";
        case ModuleId::benchmark:
            return "benchmark";
        case ModuleId::safety:
            return "safety";
        case ModuleId::platform:
            return "platform";
        case ModuleId::app:
            return "app";
    }
    return "unknown";
}

ModuleInfo module_info(const ModuleId id) noexcept {
    switch (id) {
        case ModuleId::core:
            return {ModuleId::core, "core", "Versioning, shared data structures and module registry."};
        case ModuleId::hardware:
            return {ModuleId::hardware, "hardware", "Read-only identification of CPU, GPU, iGPU and RAM."};
        case ModuleId::monitoring:
            return {ModuleId::monitoring, "monitoring", "Sensors: temperature, frequency, utilization, power."};
        case ModuleId::benchmark:
            return {ModuleId::benchmark, "benchmark", "Benchmark runners, results and comparisons."};
        case ModuleId::safety:
            return {ModuleId::safety, "safety", "Capability classification with fail-closed default policy."};
        case ModuleId::platform:
            return {ModuleId::platform, "platform", "Platform backends (Windows now, Linux later)."};
        case ModuleId::app:
            return {ModuleId::app, "app", "Application entry point and report formatting."};
    }
    return {id, "unknown", "Unknown module."};
}

}  // namespace autooc::core
