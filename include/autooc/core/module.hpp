// AutoOC — module registry.
//
// Every logical module of the application exposes a `ModuleInfo` so the
// entry point (and future UI) can enumerate what is compiled in.
#pragma once

#include <string_view>

namespace autooc::core {

enum class ModuleId {
    core,
    hardware,
    monitoring,
    benchmark,
    safety,
    platform,
    app,
};

/// Short stable identifier of a module (useful for logs).
[[nodiscard]] const char* to_string(ModuleId id) noexcept;

struct ModuleInfo {
    ModuleId id{};
    std::string_view name{};
    std::string_view description{};
};

/// Metadata of a compiled-in module. Never throws.
[[nodiscard]] ModuleInfo module_info(ModuleId id) noexcept;

}  // namespace autooc::core
