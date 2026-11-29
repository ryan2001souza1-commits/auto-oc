// AutoOC — sensor model helpers and the default monitor contract.
#include "autooc/monitoring/monitor.hpp"
#include "autooc/monitoring/sensor.hpp"

#include <utility>

namespace autooc::monitoring {

const char* to_string(const SensorKind kind) noexcept {
    switch (kind) {
        case SensorKind::temperature:
            return "temperature";
        case SensorKind::frequency:
            return "frequency";
        case SensorKind::utilization:
            return "utilization";
        case SensorKind::power:
            return "power";
        case SensorKind::memory_usage:
            return "memory_usage";
        case SensorKind::memory_size:
            return "memory_size";
        case SensorKind::fan_speed:
            return "fan_speed";
        case SensorKind::fan_percentage:
            return "fan_percentage";
        case SensorKind::voltage:
            return "voltage";
    }
    return "unknown";
}

std::string_view unit_for(const SensorKind kind) noexcept {
    switch (kind) {
        case SensorKind::temperature:
            return "\xC2\xB0" "C";  // °C (UTF-8)
        case SensorKind::frequency:
            return "MHz";
        case SensorKind::utilization:
            return "%";
        case SensorKind::power:
            return "W";
        case SensorKind::memory_usage:
            return "%";
        case SensorKind::memory_size:
            return "bytes";
        case SensorKind::fan_speed:
            return "RPM";
        case SensorKind::fan_percentage:
            return "%";
        case SensorKind::voltage:
            return "V";
    }
    return "";
}

std::string_view state_label(const core::Availability availability) noexcept {
    switch (availability) {
        case core::Availability::available:
            return "VALID";
        case core::Availability::unavailable:
            return "UNAVAILABLE";
        case core::Availability::unsupported:
            return "UNSUPPORTED";
        case core::Availability::permission_denied:
            return "PERMISSION_DENIED";
        case core::Availability::stale:
            return "STALE";
        case core::Availability::error:
            return "ERROR";
    }
    return "UNKNOWN";
}

bool is_stale(const std::chrono::system_clock::time_point timestamp,
              const std::chrono::system_clock::time_point now,
              const std::chrono::milliseconds max_age) noexcept {
    if (max_age <= std::chrono::milliseconds::zero()) {
        return false;
    }
    return (now - timestamp) > max_age;
}

SensorReading SensorReading::make_available(const SensorKind kind, std::string component_id,
                                            std::string sensor_id, std::string label,
                                            const double value, std::string source,
                                            std::string note,
                                            const clock::time_point now,
                                            std::string unit) {
    SensorReading reading;
    reading.kind = kind;
    reading.component_id = std::move(component_id);
    reading.sensor_id = std::move(sensor_id);
    reading.label = std::move(label);
    reading.availability = core::Availability::available;
    reading.value = value;
    reading.unit = unit.empty() ? std::string{unit_for(kind)} : std::move(unit);
    reading.source = std::move(source);
    reading.note = std::move(note);
    reading.timestamp = now;
    return reading;
}

SensorReading SensorReading::make_unavailable(const SensorKind kind, std::string component_id,
                                               std::string sensor_id, std::string label,
                                               const core::Availability availability, std::string note,
                                               std::string source,
                                               const clock::time_point now,
                                               std::string unit) {
    // Guard the invariant: "available" is never accepted without a value.
    const core::Availability safe_availability =
        availability == core::Availability::available ? core::Availability::unavailable : availability;
    SensorReading reading;
    reading.kind = kind;
    reading.component_id = std::move(component_id);
    reading.sensor_id = std::move(sensor_id);
    reading.label = std::move(label);
    reading.availability = safe_availability;
    reading.note = std::move(note);
    reading.unit = unit.empty() ? std::string{unit_for(kind)} : std::move(unit);
    reading.source = std::move(source);
    reading.timestamp = now;
    return reading;
}

SensorReading SensorReading::make_stale(const SensorReading& reading, std::string note,
                                        const clock::time_point now) {
    SensorReading stale = reading;
    stale.availability = core::Availability::stale;
    stale.value.reset();  // an old value is never presented as a current one
    stale.note = std::move(note);
    stale.timestamp = now;
    return stale;
}

namespace {

/// Sensor that never produces a value; it exists so the metric family is
/// represented in the pipeline while remaining explicitly unsupported.
class UnavailableSensor final : public ISensor {
public:
    UnavailableSensor(const SensorKind kind, std::string component_id, std::string sensor_id,
                      std::string label, const core::Availability availability, std::string note,
                      std::string source)
        : kind_(kind),
          component_id_(std::move(component_id)),
          sensor_id_(std::move(sensor_id)),
          label_(std::move(label)),
          availability_(availability == core::Availability::available ? core::Availability::unavailable
                                                                       : availability),
          note_(std::move(note)),
          source_(std::move(source)) {}

    [[nodiscard]] SensorKind kind() const noexcept override { return kind_; }
    [[nodiscard]] std::string label() const override { return label_; }
    [[nodiscard]] std::string component_id() const override { return component_id_; }
    [[nodiscard]] std::string sensor_id() const override { return sensor_id_; }
    [[nodiscard]] std::string source() const override { return source_; }

    [[nodiscard]] bool is_placeholder() const noexcept override { return true; }

    [[nodiscard]] SensorReading read() const override {
        return SensorReading::make_unavailable(kind_, component_id_, sensor_id_, label_,
                                               availability_, note_, source_);
    }

private:
    SensorKind kind_{};
    std::string component_id_{};
    std::string sensor_id_{};
    std::string label_{};
    core::Availability availability_{core::Availability::unsupported};
    std::string note_{};
    std::string source_{};
};

}  // namespace

std::unique_ptr<ISensor> create_unavailable_sensor(const SensorKind kind,
                                                   std::string component_id,
                                                   std::string sensor_id,
                                                   std::string label,
                                                   std::string note,
                                                   std::string source) {
    return std::make_unique<UnavailableSensor>(kind, std::move(component_id),
                                               std::move(sensor_id), std::move(label),
                                               core::Availability::unsupported, std::move(note),
                                               std::move(source));
}

std::unique_ptr<ISensor> create_unavailable_sensor(const SensorKind kind,
                                                   std::string component_id,
                                                   std::string sensor_id,
                                                   std::string label,
                                                   const core::Availability availability,
                                                   std::string note,
                                                   std::string source) {
    return std::make_unique<UnavailableSensor>(kind, std::move(component_id),
                                               std::move(sensor_id), std::move(label),
                                               availability, std::move(note), std::move(source));
}

std::vector<SensorReading> IMonitor::read_all() const {
    std::vector<SensorReading> readings;
    const std::vector<std::unique_ptr<ISensor>> sensor_set = sensors();
    readings.reserve(sensor_set.size());
    for (const std::unique_ptr<ISensor>& sensor : sensor_set) {
        if (sensor) {
            readings.push_back(sensor->read());
        }
    }
    return readings;
}

}  // namespace autooc::monitoring
