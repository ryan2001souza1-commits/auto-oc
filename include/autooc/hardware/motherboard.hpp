// AutoOC — Motherboard and BIOS identification (read-only).
#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "autooc/core/types.hpp"

namespace autooc::hardware {

/// BIOS information from SMBIOS.
struct BiosInfo {
    /// Vendor name (e.g. "American Megatrends Inc.").
    std::string vendor{};
    /// Version string (e.g. "1.2.3").
    std::string version{};
    /// Release date (YYYY-MM-DD when parseable).
    std::string release_date{};
    /// ROM size in KB (0 when unknown).
    std::uint32_t rom_size_kb = 0;
    /// Characteristics flags (raw).
    std::uint64_t characteristics = 0;
    /// Whether BIOS info was successfully retrieved.
    bool available = false;
    /// Reason if not available.
    std::string note{};
};

/// Baseboard (motherboard) information from SMBIOS.
struct BaseboardInfo {
    /// Manufacturer (e.g. "ASUSTeK COMPUTER INC.").
    std::string manufacturer{};
    /// Product name (e.g. "PRIME Z690-A").
    std::string product{};
    /// Version (e.g. "Rev 1.xx").
    std::string version{};
    /// Serial number (redacted in output).
    std::string serial_number{};
    /// Asset tag.
    std::string asset_tag{};
    /// Feature flags (raw).
    std::uint8_t feature_flags = 0;
    /// Location in chassis.
    std::string location_in_chassis{};
    /// Chassis handle (for cross-reference).
    std::uint16_t chassis_handle = 0;
    /// Board type (raw).
    std::uint8_t board_type = 0;
    /// Whether baseboard info was successfully retrieved.
    bool available = false;
    /// Reason if not available.
    std::string note{};
};

/// Chassis information from SMBIOS.
struct ChassisInfo {
    /// Manufacturer.
    std::string manufacturer{};
    /// Type (e.g. "Desktop", "Laptop", "Rack Mount").
    std::string type{};
    /// Version.
    std::string version{};
    /// Serial number (redacted in output).
    std::string serial_number{};
    /// Asset tag.
    std::string asset_tag{};
    /// Boot-up state.
    std::string bootup_state{};
    /// Power supply state.
    std::string power_supply_state{};
    /// Thermal state.
    std::string thermal_state{};
    /// Security status.
    std::string security_status{};
    /// Whether chassis info was successfully retrieved.
    bool available = false;
    /// Reason if not available.
    std::string note{};
};

/// System enclosure / manufacturer information.
struct SystemInfo {
    /// System manufacturer (e.g. "System manufacturer", "Dell Inc.").
    std::string manufacturer{};
    /// Product name (e.g. "System Product Name", "XPS 8940").
    std::string product_name{};
    /// Version.
    std::string version{};
    /// Serial number (redacted in output).
    std::string serial_number{};
    /// UUID (redacted in output).
    std::string uuid{};
    /// SKU number.
    std::string sku_number{};
    /// Family.
    std::string family{};
    /// Whether system info was successfully retrieved.
    bool available = false;
    /// Reason if not available.
    std::string note{};
};

/// Aggregated motherboard/BIOS/chassis information.
struct MotherboardInfo {
    BiosInfo bios{};
    BaseboardInfo baseboard{};
    ChassisInfo chassis{};
    SystemInfo system{};
    /// Source of information (e.g. "smbios", "registry").
    std::string info_source{};
};

/// Multi-line human readable description.
[[nodiscard]] std::string describe(const MotherboardInfo& mb);
[[nodiscard]] std::string describe(const BiosInfo& bios);
[[nodiscard]] std::string describe(const BaseboardInfo& bb);
[[nodiscard]] std::string describe(const ChassisInfo& ch);
[[nodiscard]] std::string describe(const SystemInfo& sys);

}  // namespace autooc::hardware