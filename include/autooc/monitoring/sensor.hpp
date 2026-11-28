// AutoOC — sensor interfaces (read-only).
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "autooc/core/types.hpp"

namespace autooc::monitoring {

/// Metric families AutoOC plans to expose.
enum class SensorKind {
    temperature,   // °C
    frequency,     // MHz
    utilization,   // %
    power,         // W
};

[[nodiscard]] const char* to_string(SensorKind kind) noexcept;

/// Unit symbol of a metric family ("" only for unknown kinds).
[[nodiscard]] std::string_view unit_for(SensorKind kind) noexcept;

/// One reading of one sensor.
///
/// Availability rules (fail-safe):
///   * `availability == available`  -> `value` is engaged and `unit` is set;
///   * otherwise                    -> `value` is disengaged and `note`
///                                      explains why nothing is reported.
struct SensorReading {
    using clock = std::chrono::system_clock;

    SensorKind kind = SensorKind::temperature;
    std::string label{};
    core::Availability availability = core::Availability::unsupported;
    std::optional<double> value{};
    std::string unit{};
    std::string note{};
    clock::time_point timestamp = clock::now();

    [[nodiscard]] bool is_available() const noexcept {
        return availability == core::Availability::available && value.has_value();
    }

    [[nodiscard]] static SensorReading make_available(SensorKind kind, std::string label,
                                                      double value, clock::time_point now = clock::now());

    [[nodiscard]] static SensorReading make_unavailable(SensorKind kind, std::string label,
                                                         core::Availability availability, std::string note,
                                                         clock::time_point now = clock::now());
};

/// A single measurable source (e.g. "CPU package frequency").
class ISensor {
public:
    virtual ~ISensor() = default;

    [[nodiscard]] virtual SensorKind kind() const noexcept = 0;
    [[nodiscard]] virtual std::string label() const = 0;
    [[nodiscard]] virtual SensorReading read() const = 0;
};

/// Creates a sensor that always reports `unsupported` with a reason.
/// Used for metric families without a supported read-only API so the
/// pipeline stays complete without inventing numbers.
[[nodiscard]] std::unique_ptr<ISensor> create_unavailable_sensor(SensorKind kind, std::string label,
                                                                std::string note);

}  // namespace autooc::monitoring
