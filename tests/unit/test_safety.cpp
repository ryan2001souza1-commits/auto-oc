// Unit tests — safety classification and fail-closed behaviour.
#include <string>

#include "autooc/safety/capability.hpp"
#include "autooc/safety/validator.hpp"
#include "autooc_test.hpp"

using namespace autooc::safety;

AUTOOC_TEST(safety, all_four_levels_have_names) {
    const char* names[] = {to_string(SafetyLevel::safe), to_string(SafetyLevel::caution),
                           to_string(SafetyLevel::limited), to_string(SafetyLevel::unsupported)};
    for (std::size_t i = 0; i < 4; ++i) {
        AUTOOC_CHECK(std::string{names[i]}.size() > 0);
    }
    AUTOOC_CHECK(std::string{names[0]} == "SAFE");
    AUTOOC_CHECK(std::string{names[1]} == "CAUTION");
    AUTOOC_CHECK(std::string{names[2]} == "LIMITED");
    AUTOOC_CHECK(std::string{names[3]} == "UNSUPPORTED");
}

AUTOOC_TEST(safety, hardware_modifying_capabilities_are_flagged) {
    AUTOOC_CHECK(!modifies_hardware(Capability::detect_hardware));
    AUTOOC_CHECK(!modifies_hardware(Capability::read_sensors));
    AUTOOC_CHECK(!modifies_hardware(Capability::run_benchmark));
    AUTOOC_CHECK(!modifies_hardware(Capability::report_capabilities));
    AUTOOC_CHECK(modifies_hardware(Capability::set_core_clock));
    AUTOOC_CHECK(modifies_hardware(Capability::set_memory_clock));
    AUTOOC_CHECK(modifies_hardware(Capability::set_core_voltage));
    AUTOOC_CHECK(modifies_hardware(Capability::set_fan_curve));
    AUTOOC_CHECK(modifies_hardware(Capability::modify_firmware));
}

AUTOOC_TEST(safety, hardware_modifying_capabilities_are_inherently_unsupported) {
    for (const Capability capability : all_capabilities()) {
        if (modifies_hardware(capability)) {
            AUTOOC_CHECK(inherent_level(capability) == SafetyLevel::unsupported);
        }
    }
}

AUTOOC_TEST(safety, nothing_is_permitted_without_evidence) {
    const CapabilityValidator validator;
    for (const Capability capability : all_capabilities()) {
        const CapabilityStatus status = validator.evaluate(capability);
        AUTOOC_CHECK(!status.permitted);
        AUTOOC_CHECK(status.level == SafetyLevel::unsupported);
        AUTOOC_CHECK(!status.reason.empty());
    }
    AUTOOC_CHECK(!validator.is_permitted(Capability::detect_hardware));
}

AUTOOC_TEST(safety, read_only_capabilities_can_be_granted_with_evidence) {
    CapabilityValidator validator;
    AUTOOC_CHECK(validator.grant(Capability::detect_hardware, SafetyLevel::safe, "backend proved it"));
    AUTOOC_CHECK(validator.is_permitted(Capability::detect_hardware));

    const CapabilityStatus status = validator.evaluate(Capability::detect_hardware);
    AUTOOC_CHECK(status.level == SafetyLevel::safe);
    AUTOOC_CHECK_EQ(status.reason, std::string("backend proved it"));
}

AUTOOC_TEST(safety, grant_refuses_empty_evidence) {
    CapabilityValidator validator;
    AUTOOC_CHECK(!validator.grant(Capability::detect_hardware, SafetyLevel::safe, ""));
    AUTOOC_CHECK(!validator.is_permitted(Capability::detect_hardware));
}

AUTOOC_TEST(safety, grant_refuses_unsupported_level) {
    CapabilityValidator validator;
    AUTOOC_CHECK(!validator.grant(Capability::run_benchmark, SafetyLevel::unsupported, "evidence"));
    AUTOOC_CHECK(!validator.is_permitted(Capability::run_benchmark));
}

AUTOOC_TEST(safety, hardware_modifying_capabilities_can_never_be_granted) {
    CapabilityValidator validator;
    for (const Capability capability : all_capabilities()) {
        if (!modifies_hardware(capability)) {
            continue;
        }
        AUTOOC_CHECK(!validator.grant(capability, SafetyLevel::safe, "root access proved"));
        const CapabilityStatus status = validator.evaluate(capability);
        AUTOOC_CHECK(!status.permitted);
        AUTOOC_CHECK(status.level == SafetyLevel::unsupported);
    }
}

AUTOOC_TEST(safety, evidence_constructor_grants_only_proven_read_only_capabilities) {
    SupportEvidence evidence;
    evidence.hardware_detection = true;
    evidence.sensor_monitoring = true;
    evidence.benchmark_execution = false;  // stage 0 ships no runner

    const CapabilityValidator validator(evidence);
    AUTOOC_CHECK(validator.is_permitted(Capability::detect_hardware));
    AUTOOC_CHECK(validator.is_permitted(Capability::report_capabilities));
    AUTOOC_CHECK(validator.is_permitted(Capability::read_sensors));
    AUTOOC_CHECK(!validator.is_permitted(Capability::run_benchmark));

    for (const Capability capability : all_capabilities()) {
        if (modifies_hardware(capability)) {
            AUTOOC_CHECK(!validator.is_permitted(capability));
        }
    }
}

AUTOOC_TEST(safety, empty_evidence_constructor_permits_nothing) {
    const CapabilityValidator validator{SupportEvidence{}};
    for (const Capability capability : all_capabilities()) {
        AUTOOC_CHECK(!validator.is_permitted(capability));
    }
}

AUTOOC_TEST(safety, report_covers_every_capability_in_order) {
    const CapabilityValidator validator;
    const auto statuses = validator.report();
    const auto capabilities = all_capabilities();
    AUTOOC_CHECK_EQ(statuses.size(), capabilities.size());
    for (std::size_t i = 0; i < capabilities.size(); ++i) {
        AUTOOC_CHECK(statuses[i].capability == capabilities[i]);
    }
}

AUTOOC_TEST(safety, capability_names_are_distinct) {
    const auto capabilities = all_capabilities();
    for (std::size_t i = 0; i < capabilities.size(); ++i) {
        for (std::size_t j = i + 1; j < capabilities.size(); ++j) {
            AUTOOC_CHECK(std::string{to_string(capabilities[i])} !=
                         std::string{to_string(capabilities[j])});
        }
    }
}
