#include "autooc/safety/validator.hpp"

#include <utility>

namespace autooc::safety {

const char* to_string(const SafetyLevel level) noexcept {
    switch (level) {
        case SafetyLevel::safe:
            return "SAFE";
        case SafetyLevel::caution:
            return "CAUTION";
        case SafetyLevel::limited:
            return "LIMITED";
        case SafetyLevel::unsupported:
            return "UNSUPPORTED";
    }
    return "UNSUPPORTED";
}

const char* to_string(const Capability capability) noexcept {
    switch (capability) {
        case Capability::detect_hardware:
            return "detect_hardware";
        case Capability::read_sensors:
            return "read_sensors";
        case Capability::run_benchmark:
            return "run_benchmark";
        case Capability::report_capabilities:
            return "report_capabilities";
        case Capability::set_core_clock:
            return "set_core_clock";
        case Capability::set_memory_clock:
            return "set_memory_clock";
        case Capability::set_core_voltage:
            return "set_core_voltage";
        case Capability::set_fan_curve:
            return "set_fan_curve";
        case Capability::modify_firmware:
            return "modify_firmware";
    }
    return "unknown";
}

CapabilityValidator::CapabilityValidator(const SupportEvidence& evidence) {
    if (evidence.hardware_detection) {
        static_cast<void>(grant(Capability::detect_hardware, SafetyLevel::safe,
                                "platform backend delivered hardware identification"));
        static_cast<void>(grant(Capability::report_capabilities, SafetyLevel::safe,
                                "capability report is produced from local data only"));
    }
    if (evidence.sensor_monitoring) {
        static_cast<void>(grant(Capability::read_sensors, SafetyLevel::safe,
                                "platform backend exposed at least one read-only sensor"));
    }
    if (evidence.benchmark_execution) {
        static_cast<void>(grant(Capability::run_benchmark, SafetyLevel::caution,
                                "benchmark runner available (stress/heat side effect)"));
    }
}

bool CapabilityValidator::grant(const Capability capability, const SafetyLevel level,
                                std::string evidence) {
    // Fail-closed hard rule: hardware modifying operations cannot be
    // granted in stage 0, no matter what evidence is presented.
    if (modifies_hardware(capability)) {
        return false;
    }
    if (level == SafetyLevel::unsupported) {
        return false;
    }
    if (evidence.empty()) {
        return false;
    }
    granted_[capability] = Entry{level, std::move(evidence)};
    return true;
}

CapabilityStatus CapabilityValidator::evaluate(const Capability capability) const {
    const auto it = granted_.find(capability);
    if (it != granted_.end()) {
        return CapabilityStatus{capability, it->second.level, true, it->second.evidence};
    }

    CapabilityStatus status;
    status.capability = capability;
    // Fail-closed: without proven support the capability is classified
    // as UNSUPPORTED, whatever its inherent level would be.
    status.level = SafetyLevel::unsupported;
    status.permitted = false;
    if (modifies_hardware(capability)) {
        status.reason =
            "hardware modification is not supported by this build; denied by fail-closed policy";
    } else {
        status.reason = "no verified platform support yet; denied by fail-closed policy";
    }
    return status;
}

bool CapabilityValidator::is_permitted(const Capability capability) const {
    return evaluate(capability).permitted;
}

std::vector<CapabilityStatus> CapabilityValidator::report() const {
    std::vector<CapabilityStatus> statuses;
    statuses.reserve(all_capabilities().size());
    for (const Capability capability : all_capabilities()) {
        statuses.push_back(evaluate(capability));
    }
    return statuses;
}

}  // namespace autooc::safety
