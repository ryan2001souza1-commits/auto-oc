// AutoOC — Intel GPU monitoring provider (read-only).
//
// The Intel monitoring interface (oneAPI Level Zero Sysman) is an
// *optional* dependency: AutoOC never downloads an SDK and never installs
// a driver. The provider detects the Level Zero loader that ships with the
// Intel graphics driver and reports, for every metric family, whether a
// read-only source is available:
//   * loader missing  -> `unsupported` with an actionable reason;
//   * loader present but AutoOC was not built against the Level Zero Sysman
//     headers -> `unsupported` with an actionable reason.
//
// The sensors are placeholders: they are automatically replaced as soon as
// another provider offers a real measurement with the same identifier (for
// example the Windows GPU performance counters, which also cover the
// integrated GPUs of Intel).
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

/// True when the Level Zero loader of the Intel driver is installed.
bool detect_level_zero_runtime(std::string& note) {
    HMODULE module = LoadLibraryExW(L"ze_loader.dll", nullptr,
                                     LOAD_LIBRARY_SEARCH_DEFAULT_DIRS | LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (module == nullptr) {
        module = LoadLibraryExW(L"ze_loader.dll", nullptr, LOAD_LIBRARY_SEARCH_USER_DIRS);
    }
    if (module == nullptr) {
        note = "the Level Zero loader (ze_loader.dll) was not found: install the Intel graphics driver "
               "to enable the Level Zero Sysman monitoring interface";
        return false;
    }
    FreeLibrary(module);
    note = "the Level Zero loader is installed, but this AutoOC build was not compiled against the "
           "oneAPI Level Zero Sysman headers: rebuild with -DAUTOOC_WITH_LEVEL_ZERO=ON (and the "
           "oneAPI SDK installed) to enable the read-only Sysman interface";
    return false;  // the loader alone is not enough to query the sensors
}

class IntelProvider final : public IGpuMonitoringProvider {
public:
    IntelProvider() { detect_level_zero_runtime(note_); }

    [[nodiscard]] std::string name() const noexcept override { return "intel"; }

    /// The provider is always registered: it explains *why* the Intel
    /// sensors are not available instead of silently disappearing.
    [[nodiscard]] bool is_available() const noexcept override { return true; }

    [[nodiscard]] const std::string& note() const noexcept { return note_; }

    [[nodiscard]] bool matches_vendor(const hardware::GpuVendor vendor) const noexcept override {
        return vendor == hardware::GpuVendor::intel;
    }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::GpuInfo&, std::size_t adapter_index) override {
        std::vector<std::unique_ptr<ISensor>> sensors;
        const std::string component = "gpu:" + std::to_string(adapter_index);

        sensors.push_back(create_unavailable_sensor(
            SensorKind::temperature, component, component + ":temperature", "GPU temperature",
            core::Availability::unsupported, note_, "Level Zero Sysman"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::utilization, component, component + ":utilization", "GPU utilization",
            core::Availability::unsupported, note_, "Level Zero Sysman"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::frequency, component, component + ":core_clock", "GPU core clock",
            core::Availability::unsupported, note_, "Level Zero Sysman"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::memory_size, component, component + ":memory_used", "GPU video memory used",
            core::Availability::unsupported, note_, "Level Zero Sysman"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::power, component, component + ":power", "GPU power",
            core::Availability::unsupported, note_, "Level Zero Sysman"));
        return sensors;
    }

private:
    std::string note_{};
};

}  // namespace

std::unique_ptr<IMonitoringProvider> create_intel_provider() {
    return std::make_unique<IntelProvider>();
}

}  // namespace autooc::monitoring
