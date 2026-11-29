// AutoOC — Windows monitoring backend (read-only).
//
// The backend assembles the sensor set from the monitoring providers:
//   * windows-cpu              -> utilization, per-processor utilization, frequency
//   * windows-memory           -> RAM and virtual memory figures
//   * nvidia                   -> NVML (dynamically loaded)
//   * amd                      -> ADLX (optional dependency)
//   * intel                    -> Level Zero Sysman (optional dependency)
//   * windows-gpu-performance  -> Windows performance counters (any vendor)
//   * unsupported              -> explicit gaps with a reason
//
// Provider priority: a real sensor always wins over a placeholder that
// only says "unsupported", and the first provider that offers a real
// sensor for an identifier keeps it (vendor libraries before the generic
// Windows counters).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

#include "autooc/hardware/detector.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/monitor.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "windows_providers.hpp"

namespace autooc::monitoring {
namespace {

/// Removes duplicated sensor identifiers.
///
/// A placeholder (a sensor that only reports "unsupported") is replaced by
/// a real sensor with the same identifier; a real sensor is never replaced.
std::vector<std::unique_ptr<ISensor>> deduplicate_sensors(
    std::vector<std::unique_ptr<ISensor>> sensors) {
    std::unordered_map<std::string, std::size_t> index_by_id;
    std::vector<std::unique_ptr<ISensor>> result;
    result.reserve(sensors.size());

    for (auto& sensor : sensors) {
        if (!sensor) {
            continue;
        }
        const std::string id = sensor->sensor_id();
        const auto it = index_by_id.find(id);
        if (it == index_by_id.end()) {
            index_by_id[id] = result.size();
            result.push_back(std::move(sensor));
            continue;
        }
        if (result[it->second]->is_placeholder() && !sensor->is_placeholder()) {
            result[it->second] = std::move(sensor);
        }
    }
    return result;
}

class WindowsMonitor final : public IMonitor {
public:
    WindowsMonitor() {
        // One detection pass gives the providers the adapter list (PCI ids,
        // LUID, dedicated/shared memory) they need to attribute sensors.
        const std::unique_ptr<hardware::IHardwareDetector> detector =
            hardware::create_hardware_detector();
        if (detector) {
            inventory_ = detector->detect();
        }

        // Registration order = priority order.
        registry_.register_provider(create_nvidia_provider());
        registry_.register_provider(create_amd_provider());
        registry_.register_provider(create_intel_provider());
        registry_.register_provider(create_windows_cpu_provider());
        registry_.register_provider(create_windows_memory_provider());
        registry_.register_provider(create_windows_gpu_performance_provider());
        registry_.register_provider(create_unsupported_provider());
    }

    [[nodiscard]] std::string backend_name() const override { return "windows"; }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> sensors() const override {
        return deduplicate_sensors(registry_.create_all_sensors(inventory_));
    }

    [[nodiscard]] const hardware::HardwareInventory& inventory() const noexcept { return inventory_; }
    [[nodiscard]] const ProviderRegistry& registry() const noexcept { return registry_; }

private:
    hardware::HardwareInventory inventory_{};
    ProviderRegistry registry_{};
};

}  // namespace

std::unique_ptr<IMonitor> create_default_monitor() { return std::make_unique<WindowsMonitor>(); }

}  // namespace autooc::monitoring
