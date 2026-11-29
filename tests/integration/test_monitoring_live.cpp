// Integration tests — live readings through the monitoring backend.
//
// Every reading must obey the fail-safe contract: a value only exists if
// the sensor is available, and an unavailable sensor always explains why.
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "autooc/monitoring/monitor.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "autooc_test.hpp"

using autooc::monitoring::IMonitor;
using autooc::monitoring::SensorKind;
using autooc::monitoring::SensorReading;

AUTOOC_TEST(integration, monitor_exposes_every_metric_family) {
    const std::unique_ptr<IMonitor> monitor = autooc::monitoring::create_default_monitor();
    AUTOOC_CHECK(monitor != nullptr);
    AUTOOC_CHECK(!monitor->backend_name().empty());

    const std::vector<std::unique_ptr<autooc::monitoring::ISensor>> sensors = monitor->sensors();
    AUTOOC_CHECK(!sensors.empty());

    std::set<SensorKind> kinds;
    for (const auto& sensor : sensors) {
        AUTOOC_CHECK(sensor != nullptr);
        AUTOOC_CHECK(!sensor->label().empty());
        kinds.insert(sensor->kind());
    }
    AUTOOC_CHECK(kinds.count(SensorKind::temperature) == 1);
    AUTOOC_CHECK(kinds.count(SensorKind::frequency) == 1);
    AUTOOC_CHECK(kinds.count(SensorKind::utilization) == 1);
    AUTOOC_CHECK(kinds.count(SensorKind::power) == 1);
}

AUTOOC_TEST(integration, every_reading_respects_the_fail_safe_contract) {
    const std::unique_ptr<IMonitor> monitor = autooc::monitoring::create_default_monitor();
    const std::vector<SensorReading> readings = monitor->read_all();
    AUTOOC_CHECK(!readings.empty());

    for (const SensorReading& reading : readings) {
        AUTOOC_CHECK(!reading.label.empty());
        AUTOOC_CHECK(!autooc::monitoring::unit_for(reading.kind).empty());
        if (reading.is_available()) {
            AUTOOC_CHECK(reading.value.has_value());
            AUTOOC_CHECK(reading.availability == autooc::core::Availability::available);
            // Available readings may have optional notes for extra context (e.g., memory details)
        } else {
            AUTOOC_CHECK(!reading.value.has_value());
            AUTOOC_CHECK(!reading.note.empty());  // always explain the gap
            AUTOOC_CHECK(reading.availability != autooc::core::Availability::available);
        }
    }
}

AUTOOC_TEST(integration, unavailable_sensor_families_never_report_numbers) {
    const std::unique_ptr<IMonitor> monitor = autooc::monitoring::create_default_monitor();
    const std::vector<SensorReading> readings = monitor->read_all();

    for (const SensorReading& reading : readings) {
        if (!reading.is_available()) {
            AUTOOC_CHECK(!reading.note.empty());
            AUTOOC_CHECK(reading.unit == std::string(autooc::monitoring::unit_for(reading.kind)));
        }
    }
}

AUTOOC_TEST(integration, frequency_reading_is_plausible_or_explained) {
    const std::unique_ptr<IMonitor> monitor = autooc::monitoring::create_default_monitor();
    bool frequency_seen = false;

    for (const SensorReading& reading : monitor->read_all()) {
        if (reading.kind != SensorKind::frequency) {
            continue;
        }
        frequency_seen = true;
        if (reading.is_available()) {
            // Plausibility window only — this checks consistency of a real
            // measurement, it does not create or alter the measurement.
            AUTOOC_CHECK(*reading.value > 0.0);
            AUTOOC_CHECK(*reading.value < 100000.0);
        } else {
            AUTOOC_CHECK(!reading.note.empty());
        }
    }
    AUTOOC_CHECK(frequency_seen);
}
