// Unit tests — core module (version, shared types, module registry).
#include <string>

#include "autooc/core/module.hpp"
#include "autooc/core/types.hpp"
#include "autooc/core/version.hpp"
#include "autooc_test.hpp"

using autooc::core::Availability;
using autooc::core::ModuleId;
using autooc::core::Sample;

AUTOOC_TEST(core, version_header_matches_project_version) {
    const std::string expected = std::to_string(autooc::core::version_major) + "." +
                                 std::to_string(autooc::core::version_minor) + "." +
                                 std::to_string(autooc::core::version_patch);
    const std::string version{autooc::core::version_string};
    AUTOOC_CHECK_EQ(version, expected);
    AUTOOC_CHECK(!autooc::core::product_name.empty());
}

AUTOOC_TEST(core, availability_names_are_unique) {
    const char* names[] = {to_string(Availability::available), to_string(Availability::unavailable),
                           to_string(Availability::unsupported), to_string(Availability::error)};
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = i + 1; j < 4; ++j) {
            AUTOOC_CHECK(std::string{names[i]} != std::string{names[j]});
        }
    }
}

AUTOOC_TEST(core, sample_carries_value_only_when_available) {
    const Sample<int> available = Sample<int>::make_available(42);
    AUTOOC_CHECK(available.has_value());
    AUTOOC_CHECK_EQ(*available.value, 42);
    AUTOOC_CHECK(available.note.empty());

    const Sample<int> unavailable =
        Sample<int>::make_unavailable(Availability::unavailable, "sensor not present");
    AUTOOC_CHECK(!unavailable.has_value());
    AUTOOC_CHECK(!unavailable.value.has_value());
    AUTOOC_CHECK_EQ(unavailable.note, (std::string("sensor not present")));
}

AUTOOC_TEST(core, sample_rejects_available_without_value) {
    // A caller that tries to publish "available" with no value is downgraded
    // to "unavailable": fabricated data never reaches consumers.
    const Sample<double> guarded = Sample<double>::make_unavailable(Availability::available, "oops");
    AUTOOC_CHECK(!guarded.has_value());
    AUTOOC_CHECK(guarded.availability == Availability::unavailable);
}

AUTOOC_TEST(core, module_registry_describes_every_module) {
    const ModuleId ids[] = {ModuleId::core,      ModuleId::hardware, ModuleId::monitoring,
                            ModuleId::benchmark, ModuleId::safety,   ModuleId::platform,
                            ModuleId::app};
    for (const ModuleId id : ids) {
        const auto info = autooc::core::module_info(id);
        AUTOOC_CHECK(!info.name.empty());
        AUTOOC_CHECK(!info.description.empty());
        AUTOOC_CHECK(std::string{autooc::core::to_string(id)} == info.name);
    }
}
