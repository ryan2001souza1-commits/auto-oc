// AutoOC — provider for metric families without a read-only source.
//
// The provider never publishes a value: it fills the pipeline with explicit
// "unsupported" sensors so the report can explain every gap. Because those
// sensors are placeholders, they are automatically replaced when another
// provider offers a real measurement with the same identifier.
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "windows_providers.hpp"

namespace autooc::monitoring {
namespace {

constexpr const char* kNoSource =
    "no supported read-only source for this metric family on this platform";

class UnsupportedProvider final : public IMonitoringProvider {
public:
    [[nodiscard]] std::string name() const noexcept override { return "unsupported"; }
    [[nodiscard]] bool is_available() const noexcept override { return true; }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::HardwareInventory& inventory) override {
        std::vector<std::unique_ptr<ISensor>> sensors;

        // Memory temperature: not exposed by any documented Windows API.
        sensors.push_back(create_unavailable_sensor(
            SensorKind::temperature, "ram", "ram:memory_temperature", "Memory temperature",
            core::Availability::unsupported,
            "no supported read-only memory temperature source on Windows (SMBIOS does not expose "
            "the live DIMM temperature)",
            "none"));

        for (std::size_t index = 0; index < inventory.gpus.size(); ++index) {
            const hardware::GpuInfo& gpu = inventory.gpus[index];
            if (gpu.software_adapter || gpu.remote_adapter) {
                continue;  // the Microsoft Basic Render Driver is not a physical GPU
            }
            const std::string component = "gpu:" + std::to_string(index);

            sensors.push_back(create_unavailable_sensor(
                SensorKind::temperature, component, component + ":temperature", "GPU temperature",
                core::Availability::unsupported, kNoSource, "none"));
            sensors.push_back(create_unavailable_sensor(
                SensorKind::power, component, component + ":power", "GPU power",
                core::Availability::unsupported, kNoSource, "none"));
            sensors.push_back(create_unavailable_sensor(
                SensorKind::fan_speed, component, component + ":fan_speed", "GPU fan speed",
                core::Availability::unsupported,
                "no read-only source reports the fan speed in RPM on this platform", "none"));
            sensors.push_back(create_unavailable_sensor(
                SensorKind::frequency, component, component + ":core_clock", "GPU core clock",
                core::Availability::unsupported, kNoSource, "none"));
            sensors.push_back(create_unavailable_sensor(
                SensorKind::frequency, component, component + ":memory_clock", "GPU memory clock",
                core::Availability::unsupported, kNoSource, "none"));
        }

        return sensors;
    }
};

}  // namespace

std::unique_ptr<IMonitoringProvider> create_unsupported_provider() {
    return std::make_unique<UnsupportedProvider>();
}

}  // namespace autooc::monitoring
