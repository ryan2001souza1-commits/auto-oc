// AutoOC — RAM identification (read-only).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "autooc/core/types.hpp"

namespace autooc::hardware {

/// Memory module information from SMBIOS.
struct MemoryModule {
    /// Module size in bytes (0 when unknown).
    std::uint64_t size_bytes = 0;
    /// Clock speed in MHz from SMBIOS type 17 (0 when unknown).
    std::uint32_t speed = 0;
    /// Configured clock speed in MHz (0 when unknown).
    std::uint32_t configured_speed_mhz = 0;
    /// Minimum voltage in millivolts (0 when unknown).
    std::uint16_t min_voltage_mv = 0;
    /// Maximum voltage in millivolts (0 when unknown).
    std::uint16_t max_voltage_mv = 0;
    /// Configured voltage in millivolts (0 when unknown).
    std::uint16_t configured_voltage_mv = 0;
    /// Memory type (e.g. "DDR4", "DDR5", "LPDDR4").
    std::string type{};
    /// Type detail (synchronous, registered, etc.).
    std::string type_detail{};
    /// Manufacturer name.
    std::string manufacturer{};
    /// Serial number (redacted in output).
    std::string serial_number{};
    /// Part number.
    std::string part_number{};
    /// Asset tag.
    std::string asset_tag{};
    /// Bank locator (e.g. "BANK 0", "DIMM_A0").
    std::string bank_locator{};
    /// Device locator (e.g. "DIMM 0", "J6H1").
    std::string device_locator{};
    /// Rank (0 when unknown).
    std::uint8_t rank = 0;
    /// Data width (0 when unknown).
    std::uint16_t data_width = 0;
    /// Total width (0 when unknown).
    std::uint16_t total_width = 0;
    /// Whether this module info was successfully populated.
    bool populated = false;
};

/// Memory array (physical slot) information from SMBIOS.
struct MemoryArray {
    /// Location (e.g. "System Board", "Motherboard").
    std::string location{};
    /// Use (e.g. "System Memory", "Video Memory").
    std::string use{};
    /// Error correction type.
    std::string error_correction{};
    /// Maximum capacity in bytes (0 when unknown/unlimited).
    std::uint64_t max_capacity_bytes = 0;
    /// Number of slots (0 when unknown).
    std::uint32_t slot_count = 0;
};

struct MemoryInfo {
    /// Total physical RAM in bytes (0 when unknown).
    std::uint64_t total_physical_bytes = 0;
    /// Physical RAM currently available in bytes (0 when unknown).
    std::uint64_t available_physical_bytes = 0;
    /// Individual memory modules from SMBIOS (empty when unavailable).
    std::vector<MemoryModule> modules{};
    /// Physical memory array info from SMBIOS.
    std::optional<MemoryArray> array{};
    /// Source of module information (e.g. "smbios", "globalmemorystatusex").
    std::string info_source{};
};

/// Single line human readable description.
[[nodiscard]] std::string describe(const MemoryInfo& memory);
[[nodiscard]] std::string describe(const MemoryModule& module);
[[nodiscard]] std::string describe(const MemoryArray& array);

}  // namespace autooc::hardware
