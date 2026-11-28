#include "autooc/monitoring/monitor.hpp"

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
    }
    return "";
}

SensorReading SensorReading::make_available(const SensorKind kind, std::string label, const double value,
                                            clock::time_point now) {
    SensorReading reading;
    reading.kind = kind;
    reading.label = std::move(label);
    reading.availability = core::Availability::available;
    reading.value = value;
    reading.unit = std::string{unit_for(kind)};
    reading.timestamp = now;
    return reading;
}

SensorReading SensorReading::make_unavailable(const SensorKind kind, std::string label,
                                              const core::Availability availability, std::string note,
                                              clock::time_point now) {
    // Guard the invariant: "available" is never accepted without a value.
    const core::Availability safe_availability =
        availability == core::Availability::available ? core::Availability::unavailable : availability;
    SensorReading reading;
    reading.kind = kind;
    reading.label = std::move(label);
    reading.availability = safe_availability;
    reading.note = std::move(note);
    reading.unit = std::string{unit_for(kind)};
    reading.timestamp = now;
    return reading;
}

namespace {

/// Sensor that never produces a value; it exists so the metric family is
/// represented in the pipeline while remaining explicitly unsupported.
class UnavailableSensor final : public ISensor {
public:
    UnavailableSensor(const SensorKind kind, std::string label, std::string note)
        : kind_(kind), label_(std::move(label)), note_(std::move(note)) {}

    [[nodiscard]] SensorKind kind() const noexcept override { return kind_; }
    [[nodiscard]] std::string label() const override { return label_; }

    [[nodiscard]] SensorReading read() const override {
        return SensorReading::make_unavailable(kind_, label_, core::Availability::unsupported, note_);
    }

private:
    SensorKind kind_{};
    std::string label_{};
    std::string note_{};
};

}  // namespace

std::unique_ptr<ISensor> create_unavailable_sensor(const SensorKind kind, std::string label, std::string note) {
    return std::make_unique<UnavailableSensor>(kind, std::move(label), std::move(note));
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
