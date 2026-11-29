// AutoOC — GPU monitoring provider interface (read-only).
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"

namespace autooc::monitoring {

/// Abstract interface for GPU monitoring providers.
/// Each vendor (NVIDIA, AMD, Intel) implements this to expose their sensors.
///
/// Only *query* functions of the vendor APIs may be used: the interface
/// deliberately has no way to change clocks, power limits or fan state.
class IGpuMonitoringProvider : public IMonitoringProvider {
public:
    ~IGpuMonitoringProvider() override = default;

    /// Check if this provider handles the given GPU vendor.
    [[nodiscard]] virtual bool matches_vendor(hardware::GpuVendor vendor) const noexcept = 0;

    /// Create sensors for the given GPU.
    /// The GPU info comes from hardware detection (DXGI); `adapter_index`
    /// is the position of the adapter in the detected inventory and is used
    /// to build the stable component id ("gpu:0", "gpu:1", ...).
    [[nodiscard]] virtual std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::GpuInfo& gpu, std::size_t adapter_index) = 0;

    /// Default implementation of the generic provider contract: creates a
    /// sensor set for every physical GPU this provider is responsible for.
    /// Software and remote adapters are never turned into sensors.
    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::HardwareInventory& inventory) override;
};

}  // namespace autooc::monitoring
