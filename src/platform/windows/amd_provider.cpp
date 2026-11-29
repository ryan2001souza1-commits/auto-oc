// AutoOC — AMD GPU monitoring provider (read-only).
//
// The AMD monitoring interface (ADLX) is an *optional* dependency: AutoOC
// never downloads an SDK and never installs a driver. The provider detects
// the ADLX runtime that ships with the AMD graphics driver and reports, for
// every metric family, whether a read-only source is available:
//   * ADLX runtime missing  -> `unsupported` with an actionable reason;
//   * ADLX runtime present but AutoOC was not built against the ADLX SDK
//     headers -> `unsupported` with an actionable reason.
//
// The sensors are placeholders: they are automatically replaced as soon as
// another provider offers a real measurement with the same identifier (for
// example the Windows GPU performance counters).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "autooc/hardware/gpu.hpp"
#include "autooc/monitoring/gpu_provider.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "windows_providers.hpp"

namespace autooc::monitoring {
namespace {

/// True when the ADLX runtime of the AMD driver is installed.
bool detect_adlx_runtime(std::string& note) {
    HMODULE module = LoadLibraryExW(L"ADLX.dll", nullptr,
                                     LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module == nullptr) {
        module = LoadLibraryExW(L"ADLX.dll", nullptr, LOAD_LIBRARY_SEARCH_USER_DIRS);
    }
    if (module == nullptr) {
        note = "the ADLX runtime (ADLX.dll) was not found: install the AMD graphics driver to enable "
               "the ADLX monitoring interface";
        return false;
    }
    FreeLibrary(module);
    note = "the ADLX runtime is installed, but this AutoOC build was not compiled against the ADLX SDK "
           "headers: rebuild with -DAUTOOC_WITH_ADLX=ON (and the ADLX SDK installed) to enable the "
           "read-only ADLX query interface";
    return false;  // the runtime alone is not enough to query the sensors
}

class AmdProvider final : public IGpuMonitoringProvider {
public:
    AmdProvider() { detect_adlx_runtime(note_); }

    [[nodiscard]] std::string name() const noexcept override { return "amd"; }

    /// The provider is always registered: it explains *why* the AMD sensors
    /// are not available instead of silently disappearing.
    [[nodiscard]] bool is_available() const noexcept override { return true; }

    [[nodiscard]] const std::string& note() const noexcept { return note_; }

    [[nodiscard]] bool matches_vendor(const hardware::GpuVendor vendor) const noexcept override {
        return vendor == hardware::GpuVendor::amd;
    }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::GpuInfo&, std::size_t adapter_index) override {
        std::vector<std::unique_ptr<ISensor>> sensors;
        const std::string component = "gpu:" + std::to_string(adapter_index);
        sensors.push_back(create_unavailable_sensor(
            SensorKind::temperature, component, component + ":temperature", "GPU temperature",
            core::Availability::unsupported, note_, "ADLX"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::utilization, component, component + ":utilization", "GPU utilization",
            core::Availability::unsupported, note_, "ADLX"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::frequency, component, component + ":core_clock", "GPU core clock",
            core::Availability::unsupported, note_, "ADLX"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::frequency, component, component + ":memory_clock", "GPU memory clock",
            core::Availability::unsupported, note_, "ADLX"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::memory_size, component, component + ":memory_used", "GPU video memory used",
            core::Availability::unsupported, note_, "ADLX"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::power, component, component + ":power", "GPU power",
            core::Availability::unsupported, note_, "ADLX"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::fan_speed, component, component + ":fan_speed", "GPU fan speed",
            core::Availability::unsupported, note_, "ADLX"));
        return sensors;
    }

private:
    std::string note_{};
};

}  // namespace

std::unique_ptr<IMonitoringProvider> create_amd_provider() {
    return std::make_unique<AmdProvider>();
}

}  // namespace autooc::monitoring
