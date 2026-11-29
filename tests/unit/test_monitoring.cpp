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
    FixedSensor(const SensorKind kind, std::string component_id, std::string sensor_id,
                std::string label, const double value, std::string source = "test")
        : kind_(kind),
          component_id_(std::move(component_id)),
          sensor_id_(std::move(sensor_id)),
          label_(std::move(label)),
          value_(value),
          source_(std::move(source)) {}

    [[nodiscard]] SensorKind kind() const noexcept override { return kind_; }
    [[nodiscard]] std::string label() const override { return label_; }
    [[nodiscard]] std::string component_id() const override { return component_id_; }
    [[nodiscard]] std::string sensor_id() const override { return sensor_id_; }
    [[nodiscard]] std::string source() const override { return source_; }

    [[nodiscard]] SensorReading read() const override {
        return SensorReading::make_available(kind_, component_id_, sensor_id_, label_, value_, source_);
    }

private:
    SensorKind kind_{};
    std::string component_id_{};
    std::string sensor_id_{};
    std::string label_{};
    double value_{};
    std::string source_{};
};

/// Test double: monitor exposing a fixed set of sensors.
class FixedMonitor final : public IMonitor {
public:
    [[nodiscard]] std::string backend_name() const override { return "fixed"; }
    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> sensors() const override {
        std::vector<std::unique_ptr<ISensor>> out;
        out.push_back(std::make_unique<FixedSensor>(
            SensorKind::frequency, "cpu:0", "cpu:0:frequency", "CPU frequency", 3200.0));
        out.push_back(autooc::monitoring::create_unavailable_sensor(
            SensorKind::temperature, "cpu:0", "cpu:0:temperature", "CPU temperature",
            "no thermal source in this test backend", "none"));
        return out;
    }
};



AUTOOC_TEST(monitoring, every_metric_family_has_a_unit) {
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::temperature).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::frequency).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::utilization).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::power).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::memory_usage).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::fan_speed).empty());
    AUTOOC_CHECK(!autooc::monitoring::unit_for(SensorKind::voltage).empty());
}

AUTOOC_TEST(monitoring, metric_names_are_distinct) {
    const char* names[] = {autooc::monitoring::to_string(SensorKind::temperature),
                           autooc::monitoring::to_string(SensorKind::frequency),
                           autooc::monitoring::to_string(SensorKind::utilization),
                           autooc::monitoring::to_string(SensorKind::power),
                           autooc::monitoring::to_string(SensorKind::memory_usage),
                           autooc::monitoring::to_string(SensorKind::fan_speed),
                           autooc::monitoring::to_string(SensorKind::voltage)};
    for (std::size_t i = 0; i < 7; ++i) {
        for (std::size_t j = i + 1; j < 7; ++j) {
            AUTOOC_CHECK(std::string{names[i]} != std::string{names[j]});
        }
    }
}

AUTOOC_TEST(monitoring, available_reading_has_value_and_unit) {
    const SensorReading reading = SensorReading::make_available(
        SensorKind::frequency, "cpu:0", "cpu:0:frequency", "CPU frequency",
        3192.0, "test", "test note");
    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, 3192.0, 1e-9);
    AUTOOC_CHECK_EQ(reading.unit, std::string(autooc::monitoring::unit_for(SensorKind::frequency)));
    AUTOOC_CHECK(reading.note == "test note");
    AUTOOC_CHECK(reading.component_id == "cpu:0");
    AUTOOC_CHECK(reading.sensor_id == "cpu:0:frequency");
    AUTOOC_CHECK(reading.source == "test");
}

AUTOOC_TEST(monitoring, unavailable_reading_has_reason_and_no_value) {
    const SensorReading reading = SensorReading::make_unavailable(
        SensorKind::power, "gpu:0", "gpu:0:power", "GPU power",
        Availability::unsupported, "no supported API", "none");
    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(!reading.value.has_value());
    AUTOOC_CHECK_EQ(reading.note, std::string("no supported API"));
    AUTOOC_CHECK(reading.availability == Availability::unsupported);
    AUTOOC_CHECK(reading.component_id == "gpu:0");
    AUTOOC_CHECK(reading.sensor_id == "gpu:0:power");
    AUTOOC_CHECK(reading.source == "none");
}

AUTOOC_TEST(monitoring, unavailable_reading_rejects_available_status) {
    const SensorReading reading =
        SensorReading::make_unavailable(SensorKind::temperature, "cpu:0", "cpu:0:temperature",
                                        "CPU temperature", Availability::available, "x", "none");
    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(reading.availability == Availability::unavailable);
}

AUTOOC_TEST(monitoring, unavailable_sensor_never_reports_a_value) {
    const std::unique_ptr<ISensor> sensor = autooc::monitoring::create_unavailable_sensor(
        SensorKind::utilization, "cpu:0", "cpu:0:utilization", "CPU utilization",
        "not supported on this platform", "none");
    AUTOOC_CHECK(sensor != nullptr);
    const SensorReading reading = sensor->read();
    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(!reading.value.has_value());
    AUTOOC_CHECK(!reading.note.empty());
    AUTOOC_CHECK(reading.kind == SensorKind::utilization);
    AUTOOC_CHECK(reading.component_id == "cpu:0");
    AUTOOC_CHECK(reading.sensor_id == "cpu:0:utilization");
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
}  // anonymous namespace

