// AutoOC — monitor interface (read-only).
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "autooc/monitoring/sensor.hpp"

namespace autooc::monitoring {

/// Group of sensors provided by one platform backend.
class IMonitor {
public:
    virtual ~IMonitor() = default;

    /// Name of the backend providing the sensors (e.g. "windows").
    [[nodiscard]] virtual std::string backend_name() const = 0;

    /// Builds the sensor set of this backend. Implementations may return
    /// unavailable sensors for metric families they cannot serve.
    [[nodiscard]] virtual std::vector<std::unique_ptr<ISensor>> sensors() const = 0;

    /// Convenience helper: reads every sensor once.
    [[nodiscard]] std::vector<SensorReading> read_all() const;
};

/// Factory implemented by the platform backend.
[[nodiscard]] std::unique_ptr<IMonitor> create_default_monitor();

}  // namespace autooc::monitoring
