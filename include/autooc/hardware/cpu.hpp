// AutoOC — CPU identification (read-only).
#pragma once

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>

#include "autooc/core/types.hpp"

namespace autooc::hardware {

/// CPU vendors AutoOC knows how to classify.
enum class CpuVendor {
    intel,
    amd,
    arm,
    unknown,
};

[[nodiscard]] const char* to_string(CpuVendor vendor) noexcept;

/// Classify a raw OS vendor string (e.g. "GenuineIntel", "AuthenticAMD").
/// Pure function so it can be unit tested; never guesses: anything that
/// does not match a known vendor returns `unknown`.
[[nodiscard]] inline CpuVendor classify_cpu_vendor(const std::string_view vendor_identifier) noexcept {
    if (vendor_identifier == "GenuineIntel") {
        return CpuVendor::intel;
    }
    if (vendor_identifier == "AuthenticAMD") {
        return CpuVendor::amd;
    }
    // Windows on ARM reports "ARM" (and historically "ARMH").
    if (vendor_identifier.size() >= 3) {
        std::string head;
        head.reserve(3);
        for (std::size_t i = 0; i < 3; ++i) {
            const unsigned char c = static_cast<unsigned char>(vendor_identifier[i]);
            head.push_back(static_cast<char>(std::toupper(c)));
        }
        if (head == "ARM") {
            return CpuVendor::arm;
        }
    }
    return CpuVendor::unknown;
}

/// Instruction set architecture reported by the platform.
enum class CpuArchitecture {
    x86,
    x64,
    arm,
    arm64,
    unknown,
};

[[nodiscard]] const char* to_string(CpuArchitecture architecture) noexcept;

/// Everything AutoOC is able to *observe* about the CPU.
/// Fields that the platform could not deliver stay at their default
/// (empty / zero / unknown) and are described as such by `describe()`.
struct CpuInfo {
    CpuVendor vendor = CpuVendor::unknown;
    /// Raw vendor string exactly as delivered by the OS (may be empty).
    std::string vendor_identifier{};
    /// Marketing name, e.g. "Intel(R) Core(TM) i5 CPU 650 @ 3.20GHz".
    std::string brand{};
    /// Raw family/model/stepping identifier when available.
    std::string identifier{};
    CpuArchitecture architecture = CpuArchitecture::unknown;
    /// Number of logical processors (0 when unknown).
    std::uint32_t logical_core_count = 0;
};

/// Multi-line human readable description.
[[nodiscard]] std::string describe(const CpuInfo& cpu);

}  // namespace autooc::hardware
