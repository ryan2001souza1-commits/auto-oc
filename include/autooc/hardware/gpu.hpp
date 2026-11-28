// AutoOC — GPU / iGPU identification (read-only).
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "autooc/core/types.hpp"
#include "autooc/hardware/driver.hpp"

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

/// Detailed GPU classification.
enum class GpuClass {
    discrete_gpu,
    integrated_gpu,
    software_adapter,
    virtual_adapter,
    unknown_gpu,
};

[[nodiscard]] const char* to_string(GpuClass gpu_class) noexcept;

/// GPU identification confidence/state.
enum class GpuIdentificationState {
    identified,
    partially_identified,
    not_available,
    unsupported,
    error,
};

[[nodiscard]] const char* to_string(GpuIdentificationState state) noexcept;

/// Heuristic used to classify adapters into GpuClass:
///   * DXGI_ADAPTER_FLAG_SOFTWARE -> software_adapter
///   * DXGI_ADAPTER_FLAG_REMOTE -> virtual_adapter
///   * Dedicated memory >= 1 GiB -> discrete_gpu
///   * No dedicated memory, shared > 0 -> integrated_gpu
///   * Anything else -> unknown_gpu (never guessed).
[[nodiscard]] inline GpuClass classify_gpu_class(const std::uint64_t dedicated_bytes,
                                                 const std::uint64_t shared_bytes,
                                                 const bool software_adapter,
                                                 const bool remote_adapter) noexcept {
    if (software_adapter) {
        return GpuClass::software_adapter;
    }
    if (remote_adapter) {
        return GpuClass::virtual_adapter;
    }
    constexpr std::uint64_t kDiscreteThresholdBytes = 1ull << 30;  // 1 GiB
    if (dedicated_bytes >= kDiscreteThresholdBytes) {
        return GpuClass::discrete_gpu;
    }
    if (dedicated_bytes == 0 && shared_bytes > 0) {
        return GpuClass::integrated_gpu;
    }
    return GpuClass::unknown_gpu;
}

/// Legacy enum kept for backward compatibility.
enum class GpuKind {
    discrete,
    integrated,
    unknown,
};

[[nodiscard]] const char* to_string(GpuKind kind) noexcept;

/// Legacy heuristic (uses only memory figures).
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

/// GPU driver information.
struct GpuDriverInfo {
    /// Device instance ID.
    std::string device_instance_id{};
    /// Driver version string (e.g. "31.0.15.2849").
    std::string version{};
    /// Driver date (YYYY-MM-DD when available).
    std::string date{};
    /// Driver provider/manufacturer.
    std::string provider{};
    /// INF file name.
    std::string inf_name{};
    /// INF section name.
    std::string inf_section{};
    /// Driver store path.
    std::string driver_store_path{};
    /// Device description.
    std::string device_description{};
    /// Hardware IDs.
    std::vector<std::string> hardware_ids{};
    /// Compatible IDs.
    std::vector<std::string> compatible_ids{};
    /// Device class (e.g. "Display").
    std::string device_class{};
    /// Class GUID.
    std::string class_guid{};
    /// Manufacturer name.
    std::string manufacturer{};
    /// Location information.
    std::string location_info{};
    /// Whether driver info was successfully retrieved.
    bool available = false;
    /// Identification state.
    DriverIdentificationState id_state = DriverIdentificationState::not_available;
    /// Reason if not available.
    std::string note{};
};

struct GpuInfo {
    GpuVendor vendor = GpuVendor::unknown;
    /// Detailed classification.
    GpuClass gpu_class = GpuClass::unknown_gpu;
    /// Identification state.
    GpuIdentificationState id_state = GpuIdentificationState::not_available;
    /// Raw PCI ids as reported by the platform.
    std::uint32_t vendor_id = 0;
    std::uint32_t device_id = 0;
    std::uint32_t subsystem_id = 0;
    std::uint32_t revision = 0;
    /// Adapter LUID (for cross-referencing with other APIs).
    std::uint64_t adapter_luid = 0;
    /// Adapter name (e.g. "NVIDIA GeForce GT 610").
    std::string name{};
    /// Legacy kind (deprecated, use gpu_class).
    GpuKind kind = GpuKind::unknown;
    std::uint64_t dedicated_video_memory_bytes = 0;
    std::uint64_t shared_memory_bytes = 0;
    /// True for reference/software adapters (e.g. Microsoft Basic Render Driver).
    bool software_adapter = false;
    /// True for remote/VPU adapters.
    bool remote_adapter = false;
    /// Driver information.
    GpuDriverInfo driver{};
    /// Source of identification (e.g. "dxgi", "setupapi").
    std::string id_source{};
};

/// Single line human readable description.
[[nodiscard]] std::string describe(const GpuInfo& gpu);
[[nodiscard]] std::string describe(const GpuDriverInfo& driver);

}  // namespace autooc::hardware
