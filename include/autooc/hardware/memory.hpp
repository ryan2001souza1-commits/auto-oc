// AutoOC — RAM identification (read-only).
#pragma once

#include <cstdint>
#include <string>

#include "autooc/core/types.hpp"

namespace autooc::hardware {

struct MemoryInfo {
    /// Total physical RAM in bytes (0 when unknown).
    std::uint64_t total_physical_bytes = 0;
    /// Physical RAM currently available in bytes (0 when unknown).
    std::uint64_t available_physical_bytes = 0;
};

/// Single line human readable description.
[[nodiscard]] std::string describe(const MemoryInfo& memory);

}  // namespace autooc::hardware
