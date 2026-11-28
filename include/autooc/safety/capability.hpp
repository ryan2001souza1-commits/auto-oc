// AutoOC — capabilities and safety classification.
//
// Stage 0 rule (fail-closed): no capability that can modify hardware is
// ever granted. The validator refuses to grant them structurally, so a
// bug in a caller cannot accidentally authorise a hardware operation.
#pragma once

#include <array>
#include <cstddef>

namespace autooc::safety {

/// How safe a capability is considered to be on this machine.
enum class SafetyLevel {
    safe,          ///< Read-only, proven, no side effects.
    caution,       ///< Allowed, but has side effects (e.g. stress/heat).
    limited,       ///< Partially supported; degraded behaviour expected.
    unsupported,   ///< Not supported: must never be executed.
};

[[nodiscard]] const char* to_string(SafetyLevel level) noexcept;

/// Every operation AutoOC may want to perform in the future.
/// The first group is read-only; the rest modifies hardware.
enum class Capability {
    // --- read-only ---
    detect_hardware,
    read_sensors,
    run_benchmark,
    report_capabilities,
    // --- hardware modifying (never granted in stage 0) ---
    set_core_clock,
    set_memory_clock,
    set_core_voltage,
    set_fan_curve,
    modify_firmware,
};

[[nodiscard]] const char* to_string(Capability capability) noexcept;

/// True for anything that changes hardware state.
[[nodiscard]] constexpr bool modifies_hardware(const Capability capability) noexcept {
    switch (capability) {
        case Capability::detect_hardware:
        case Capability::read_sensors:
        case Capability::run_benchmark:
        case Capability::report_capabilities:
            return false;
        case Capability::set_core_clock:
        case Capability::set_memory_clock:
        case Capability::set_core_voltage:
        case Capability::set_fan_curve:
        case Capability::modify_firmware:
            return true;
    }
    return true;  // unknown values are treated as the most dangerous case
}

/// Inherent risk classification of a capability: the level it would get
/// *if* the platform proved support for it. Hardware modifying
/// capabilities are `unsupported` by construction in stage 0, so they can
/// never reach a granted state.
[[nodiscard]] constexpr SafetyLevel inherent_level(const Capability capability) noexcept {
    switch (capability) {
        case Capability::detect_hardware:
        case Capability::read_sensors:
        case Capability::report_capabilities:
            return SafetyLevel::safe;
        case Capability::run_benchmark:
            return SafetyLevel::caution;
        case Capability::set_core_clock:
        case Capability::set_memory_clock:
        case Capability::set_core_voltage:
        case Capability::set_fan_curve:
        case Capability::modify_firmware:
            return SafetyLevel::unsupported;
    }
    return SafetyLevel::unsupported;
}

/// Ordered list of all capabilities (used by reports and tests).
[[nodiscard]] constexpr std::array<Capability, 9> all_capabilities() noexcept {
    return {
        Capability::detect_hardware,
        Capability::read_sensors,
        Capability::run_benchmark,
        Capability::report_capabilities,
        Capability::set_core_clock,
        Capability::set_memory_clock,
        Capability::set_core_voltage,
        Capability::set_fan_curve,
        Capability::modify_firmware,
    };
}

}  // namespace autooc::safety
