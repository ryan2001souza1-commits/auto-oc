// AutoOC — GPU / iGPU identification (read-only).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>

#include "autooc/core/types.hpp"

namespace autooc::hardware {

/// GPU vendors AutoOC knows how to classify (PCI vendor ids).
enum class GpuVendor {
    nvidia,
    amd,
    intel,
    microsoft,
    other,
    unknown,
};

[[nodiscard]] const char* to_string(GpuVendor vendor) noexcept;

/// Classify a PCI vendor id. Pure function: id 0 -> unknown, unlisted
/// ids -> `other`. This prepares (without implementing) support for
/// NVIDIA, AMD and Intel specific backends.
[[nodiscard]] constexpr GpuVendor classify_gpu_vendor(const std::uint32_t vendor_id) noexcept {
    switch (vendor_id) {
        case 0x10DEu:
            return GpuVendor::nvidia;
        case 0x1002u:
        case 0x1022u:
            return GpuVendor::amd;
        case 0x8086u:
            return GpuVendor::intel;
        case 0x1414u:
            return GpuVendor::microsoft;
        case 0x0000u:
            return GpuVendor::unknown;
        default:
            return GpuVendor::other;
    }
}

/// Whether the adapter is a dedicated GPU or an integrated one.
/// This is a documented heuristic over the memory figures reported by
/// the platform — it is a *classification*, not a fabricated measurement.
enum class GpuKind {
    discrete,
    integrated,
    unknown,
};

[[nodiscard]] const char* to_string(GpuKind kind) noexcept;

/// Heuristic used to classify adapters:
///   * software (WARP/reference) adapters -> unknown (flagged separately);
///   * dedicated memory >= 1 GiB         -> discrete;
///   * no dedicated memory, shared > 0   -> integrated;
///   * anything else                     -> unknown (never guessed).
[[nodiscard]] inline GpuKind classify_gpu_kind(const std::uint64_t dedicated_bytes,
                                               const std::uint64_t shared_bytes,
                                               const bool software_adapter) noexcept {
    if (software_adapter) {
        return GpuKind::unknown;
    }
    constexpr std::uint64_t kDiscreteThresholdBytes = 1ull << 30;  // 1 GiB
    if (dedicated_bytes >= kDiscreteThresholdBytes) {
        return GpuKind::discrete;
    }
    if (dedicated_bytes == 0 && shared_bytes > 0) {
        return GpuKind::integrated;
    }
    return GpuKind::unknown;
}

struct GpuInfo {
    GpuVendor vendor = GpuVendor::unknown;
    /// Raw PCI ids as reported by the platform.
    std::uint32_t vendor_id = 0;
    std::uint32_t device_id = 0;
    /// Adapter name (e.g. "NVIDIA GeForce GT 610").
    std::string name{};
    GpuKind kind = GpuKind::unknown;
    std::uint64_t dedicated_video_memory_bytes = 0;
    std::uint64_t shared_memory_bytes = 0;
    /// True for reference/software adapters (e.g. Microsoft Basic Render Driver).
    bool software_adapter = false;
};

/// Single line human readable description.
[[nodiscard]] std::string describe(const GpuInfo& gpu);

}  // namespace autooc::hardware
