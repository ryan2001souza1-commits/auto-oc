// AutoOC — Driver identification (read-only).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "autooc/core/types.hpp"

namespace autooc::hardware {

/// Driver identification state.
enum class DriverIdentificationState {
    identified,
    partially_identified,
    not_available,
    unsupported,
    error,
};

[[nodiscard]] const char* to_string(DriverIdentificationState state) noexcept;

/// Graphics driver information.
struct GraphicsDriverInfo {
    /// Device instance ID.
    std::string device_instance_id{};
    /// Driver version (e.g. "31.0.15.2849").
    std::string driver_version{};
    /// Driver date (YYYY-MM-DD).
    std::string driver_date{};
    /// Driver provider (e.g. "NVIDIA", "AMD", "Intel").
    std::string provider{};
    /// INF file name.
    std::string inf_name{};
    /// INF section.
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

/// Enumerates graphics drivers using SetupAPI.
[[nodiscard]] std::vector<GraphicsDriverInfo> enumerate_graphics_drivers();

/// Multi-line human readable description.
[[nodiscard]] std::string describe(const GraphicsDriverInfo& driver);

}  // namespace autooc::hardware