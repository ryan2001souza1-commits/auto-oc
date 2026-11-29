// AutoOC — sensor interfaces (read-only).
#pragma once

#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include <chrono>

#include "autooc/core/types.hpp"

namespace autooc::monitoring {

/// Metric families AutoOC plans to expose.
enum class SensorKind {
    temperature,   // °C
    frequency,     // MHz
    utilization,   // %
    power,         // W
    memory_usage,  // %
    memory_size,   // bytes
    fan_speed,     // RPM
    fan_percentage,// % of maximum fan duty
    voltage,       // V
};

[[nodiscard]] const char* to_string(SensorKind kind) noexcept;

/// Unit symbol of a metric family ("" only for unknown kinds).
[[nodiscard]] std::string_view unit_for(SensorKind kind) noexcept;

/// Canonical state name of a reading, as used by the CLI/report layer.
///
/// `available` is reported as `VALID`; the remaining states map 1:1 to
/// `UNSUPPORTED`, `UNAVAILABLE`, `PERMISSION_DENIED`, `STALE` and `ERROR`.
[[nodiscard]] std::string_view state_label(core::Availability availability) noexcept;

/// True when a timestamp is older than `max_age` (a reading that old must
/// never be presented as a current measurement).
[[nodiscard]] bool is_stale(std::chrono::system_clock::time_point timestamp,
                            std::chrono::system_clock::time_point now,
                            std::chrono::milliseconds max_age) noexcept;

/// One reading of one sensor.
///
/// Availability rules (fail-safe):
///   * `availability == available`  -> `value` is engaged and `unit` is set;
///   * otherwise                    -> `value` is disengaged and `note`
///                                      explains why nothing is reported.
struct SensorReading {
    using clock = std::chrono::system_clock;

    SensorKind kind = SensorKind::temperature;
    /// Component identifier (e.g., "cpu:0", "gpu:0", "ram").
    std::string component_id{};
    /// Sensor identifier (e.g., "cpu:0:utilization", "gpu:0:temperature").
    std::string sensor_id{};
    std::string label{};
    core::Availability availability = core::Availability::unsupported;
    std::optional<double> value{};
    std::string unit{};
    /// Human-readable source of this reading (e.g., "GetSystemTimes", "NVML", "ADLX", "SMBIOS").
    std::string source{};
    std::string note{};
    clock::time_point timestamp = clock::now();

    [[nodiscard]] bool is_available() const noexcept {
        return availability == core::Availability::available && value.has_value();
    }

    /// True when the reading carries a value that is too old to be trusted.
    [[nodiscard]] bool is_stale_reading(std::chrono::milliseconds max_age,
                                        clock::time_point now = clock::now()) const noexcept {
        return is_stale(timestamp, now, max_age);
    }

    /// Builds a valid reading. `unit` defaults to the unit of the metric
    /// family; pass an explicit unit when the source uses another scale
    /// (e.g. bytes for memory sizes, "%" for fan duty).
    [[nodiscard]] static SensorReading make_available(SensorKind kind, std::string component_id,
                                                      std::string sensor_id, std::string label,
                                                      double value, std::string source,
                                                      std::string note = {},
                                                      clock::time_point now = clock::now(),
                                                      std::string unit = {});

    /// Builds a reading without a value. `availability` is never allowed to
    /// be `available` here (the invariant is enforced, not assumed).
    [[nodiscard]] static SensorReading make_unavailable(SensorKind kind, std::string component_id,
                                                         std::string sensor_id, std::string label,
                                                         core::Availability availability, std::string note,
                                                         std::string source,
                                                         clock::time_point now = clock::now(),
                                                         std::string unit = {});

    /// Converts a previously valid reading into a `stale` reading: the value
    /// is dropped (an old value must never be shown as a current one) and
    /// the note explains how old the data is.
    [[nodiscard]] static SensorReading make_stale(const SensorReading& reading,
                                                  std::string note,
                                                  clock::time_point now = clock::now());
};

/// A single measurable source (e.g. "CPU package frequency").
class ISensor {
public:
    virtual ~ISensor() = default;

    [[nodiscard]] virtual SensorKind kind() const noexcept = 0;
    [[nodiscard]] virtual std::string label() const = 0;
    [[nodiscard]] virtual std::string component_id() const = 0;
    [[nodiscard]] virtual std::string sensor_id() const = 0;
    [[nodiscard]] virtual std::string source() const = 0;
    [[nodiscard]] virtual SensorReading read() const = 0;

    /// True when this sensor is only a placeholder for a metric family that
    /// has no source on this machine.
    ///
    /// Placeholders are replaced as soon as another provider offers a real
    /// sensor with the same identifier, so an explicit "unsupported"
    /// placeholder never hides a working measurement.
    [[nodiscard]] virtual bool is_placeholder() const noexcept { return false; }
};

/// Creates a sensor that always reports `unsupported` with a reason.
/// Used for metric families without a supported read-only API so the
/// pipeline stays complete without inventing numbers.
[[nodiscard]] std::unique_ptr<ISensor> create_unavailable_sensor(SensorKind kind,
                                                                  std::string component_id,
                                                                  std::string sensor_id,
                                                                  std::string label,
                                                                  std::string note,
                                                                  std::string source = "none");

/// Creates a sensor that always reports the given state with a reason
/// (e.g. `permission_denied` for a source the OS refused to open).
[[nodiscard]] std::unique_ptr<ISensor> create_unavailable_sensor(SensorKind kind,
                                                                  std::string component_id,
                                                                  std::string sensor_id,
                                                                  std::string label,
                                                                  core::Availability availability,
                                                                  std::string note,
                                                                  std::string source = "none");

}  // namespace autooc::monitoring
