// AutoOC — capability validator with fail-closed default policy.
//
// The validator starts with **no** granted capability. A capability is
// only marked as permitted when the platform provides concrete evidence
// that it is supported. Anything else — including every hardware
// modifying capability in stage 0 — is denied with `unsupported`.
#pragma once

#include <map>
#include <string>
#include <vector>

#include "autooc/safety/capability.hpp"

namespace autooc::safety {

/// Outcome of evaluating one capability.
struct CapabilityStatus {
    Capability capability = Capability::detect_hardware;
    SafetyLevel level = SafetyLevel::unsupported;
    bool permitted = false;
    /// Why this decision was taken (evidence or denial reason).
    std::string reason{};
};

/// What the platform has actually proven it can do, read-only.
struct SupportEvidence {
    bool hardware_detection = false;
    bool sensor_monitoring = false;
    bool benchmark_execution = false;
};

class CapabilityValidator {
public:
    CapabilityValidator() = default;

    /// Builds a validator from evidence reported by the platform.
    /// Only read-only capabilities can be granted this way.
    explicit CapabilityValidator(const SupportEvidence& evidence);

    /// Attempts to grant a capability.
    /// Returns false (and grants nothing) when:
    ///   * the capability modifies hardware (always, in stage 0);
    ///   * the level is `unsupported`;
    ///   * the evidence string is empty.
    [[nodiscard]] bool grant(Capability capability, SafetyLevel level, std::string evidence);

    /// Evaluates a capability. Unknown/never granted -> fail-closed denial.
    [[nodiscard]] CapabilityStatus evaluate(Capability capability) const;

    [[nodiscard]] bool is_permitted(Capability capability) const;

    /// Status of every known capability, in declaration order.
    [[nodiscard]] std::vector<CapabilityStatus> report() const;

private:
    struct Entry {
        SafetyLevel level = SafetyLevel::unsupported;
        std::string evidence{};
    };

    std::map<Capability, Entry> granted_{};
};

}  // namespace autooc::safety
