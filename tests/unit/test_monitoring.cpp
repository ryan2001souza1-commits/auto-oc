// Unit tests — sensor readings and monitor contract.
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "autooc/monitoring/monitor.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "autooc_test.hpp"

using autooc::core::Availability;
using autooc::monitoring::IMonitor;
using autooc::monitoring::ISensor;
using autooc::monitoring::SensorKind;
using autooc::monitoring::SensorReading;

namespace {

/// Test double: reports a fixed value.
class FixedSensor final : public ISensor {
public:
    FixedSensor(const SensorKind kind, std::string label, const double value)
        : kind_(kind), label_(std::move(label)), value_(value) {}

    [[nodiscard]] SensorKind kind() const noexcept override { return kind_; }
    [[nodiscard]] std::string label() const override { return label_; }
    [[nodiscard]] SensorReading read() const override {
        return SensorReading::make_available(kind_, label_, value_);
    }

private:
    SensorKind kind_{};
    std::string label_{};
    double value_{};
};

/// Test double: monitor exposing a fixed set of sensors.
class FixedMonitor final : public IMonitor {
public:
    [[nodiscard]] std::string backend_name() const override { return "fixed"; }
    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> sensors() const override {
        std::vector<std::unique_ptr<ISensor>> out;
        out.push_back(std::make_unique<FixedSensor>(SensorKind::frequency, "CPU frequency", 3200.0));
        out.push_back(autooc::monitoring::create_unavailable_sensor(
            SensorKind::temperature, "CPU temperature", "no thermal source in this test backend"));
        return out;
    }
};

}  // namespace

AUTOOC_TEST(monitoring, every_metric_family_has_a_unit) {
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::temperature).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::frequency).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::utilization).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::power).empty());
}

AUTOOC_TEST(monitoring, metric_names_are_distinct) {
    const char* names[] = {autooc::monitoring::to_string(SensorKind::temperature),
                           autooc::monitoring::to_string(SensorKind::frequency),
                           autooc::monitoring::to_string(SensorKind::utilization),
                           autooc::monitoring::to_string(SensorKind::power)};
    for (std::size_t i = 0; i < 4; ++i) {
        for (std::size_t j = i + 1; j < 4; ++j) {
            AUTOOC_CHECK(std::string{names[i]} != std::string{names[j]});
        }
    }
}

AUTOOC_TEST(monitoring, available_reading_has_value_and_unit) {
    const SensorReading reading = SensorReading::make_available(SensorKind::frequency, "CPU", 3192.0);
    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, 3192.0, 1e-9);
    AUTOOC_CHECK_EQ(reading.unit, std::string(autooc::monitoring::unit_for(SensorKind::frequency)));
    AUTOOC_CHECK(reading.note.empty());
}

AUTOOC_TEST(monitoring, unavailable_reading_has_reason_and_no_value) {
    const SensorReading reading = SensorReading::make_unavailable(
        SensorKind::power, "CPU power", Availability::unsupported, "no supported API");
    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(!reading.value.has_value());
    AUTOOC_CHECK_EQ(reading.note, std::string("no supported API"));
    AUTOOC_CHECK(reading.availability == Availability::unsupported);
}

AUTOOC_TEST(monitoring, unavailable_reading_rejects_available_status) {
    const SensorReading reading =
        SensorReading::make_unavailable(SensorKind::temperature, "CPU", Availability::available, "x");
    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(reading.availability == Availability::unavailable);
}

AUTOOC_TEST(monitoring, unavailable_sensor_never_reports_a_value) {
    const std::unique_ptr<ISensor> sensor = autooc::monitoring::create_unavailable_sensor(
        SensorKind::utilization, "CPU utilization", "not supported on this platform");
    AUTOOC_CHECK(sensor != nullptr);
    const SensorReading reading = sensor->read();
    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(!reading.value.has_value());
    AUTOOC_CHECK(!reading.note.empty());
    AUTOOC_CHECK(reading.kind == SensorKind::utilization);
}

AUTOOC_TEST(monitoring, monitor_reads_every_sensor_it_exposes) {
    const FixedMonitor monitor;
    const std::vector<std::unique_ptr<ISensor>> sensors = monitor.sensors();
    const std::vector<SensorReading> readings = monitor.read_all();
    AUTOOC_CHECK_EQ(readings.size(), sensors.size());
    AUTOOC_CHECK_EQ(readings.size(), std::size_t{2});

    AUTOOC_CHECK(readings[0].is_available());
    AUTOOC_CHECK_NEAR(*readings[0].value, 3200.0, 1e-9);
    AUTOOC_CHECK(!readings[1].is_available());
    AUTOOC_CHECK(!readings[1].note.empty());
    AUTOOC_CHECK_EQ(monitor.backend_name(), std::string("fixed"));
}
