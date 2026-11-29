// AutoOC — monitoring stub for platforms without a backend yet.
//
// Every metric family is exposed as an explicitly unsupported sensor so
// consumers can handle the full pipeline without receiving fabricated
// values.
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "autooc/monitoring/monitor.hpp"

namespace autooc::monitoring {
namespace {

constexpr const char* kBackendNote =
    "no monitoring backend for this platform yet; no values are reported (fail-closed)";

class StubMonitor final : public IMonitor {
public:
    [[nodiscard]] std::string backend_name() const override { return "stub"; }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> sensors() const override {
        std::vector<std::unique_ptr<ISensor>> result;
        result.reserve(6);
        result.push_back(create_unavailable_sensor(SensorKind::temperature, "cpu:0",
                                                   "cpu:0:temperature", "CPU temperature",
                                                   kBackendNote));
        result.push_back(create_unavailable_sensor(SensorKind::frequency, "cpu:0", "cpu:0:frequency",
                                                   "CPU frequency", kBackendNote));
        result.push_back(create_unavailable_sensor(SensorKind::utilization, "cpu:0",
                                                   "cpu:0:utilization", "CPU utilization",
                                                   kBackendNote));
        result.push_back(create_unavailable_sensor(SensorKind::power, "cpu:0", "cpu:0:power",
                                                   "CPU power", kBackendNote));
        result.push_back(create_unavailable_sensor(SensorKind::memory_usage, "ram", "ram:utilization",
                                                   "RAM utilization", kBackendNote));
        result.push_back(create_unavailable_sensor(SensorKind::memory_size, "ram", "ram:total",
                                                   "RAM total", kBackendNote));
        return result;
    }
};

}  // namespace

std::unique_ptr<IMonitor> create_default_monitor() { return std::make_unique<StubMonitor>(); }

}  // namespace autooc::monitoring
