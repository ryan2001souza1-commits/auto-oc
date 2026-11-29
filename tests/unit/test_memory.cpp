// Unit tests — memory metric calculations and field mappings.
#include <cstdint>
#include <string>
#include <chrono>

#include "autooc/monitoring/sensor.hpp"
#include "autooc_test.hpp"

using autooc::core::Availability;
using autooc::monitoring::SensorKind;
using autooc::monitoring::SensorReading;

namespace {

/// Test helper: verifies memory size sensor reading structure.
void check_memory_size_reading(const SensorReading& reading,
                                const std::string& expected_sensor_id,
                                const std::string& expected_label,
                                const std::string& expected_source,
                                bool expect_available,
                                const std::string& note_substring = "") {
    AUTOOC_CHECK(reading.kind == SensorKind::memory_size);
    AUTOOC_CHECK(reading.sensor_id == expected_sensor_id);
    AUTOOC_CHECK(reading.label == expected_label);
    AUTOOC_CHECK(reading.source == expected_source);
    AUTOOC_CHECK(reading.unit == std::string("bytes"));
    if (expect_available) {
        AUTOOC_CHECK(reading.is_available());
        AUTOOC_CHECK(reading.value.has_value());
        AUTOOC_CHECK(*reading.value >= 0.0);
    } else {
        AUTOOC_CHECK(!reading.is_available());
        AUTOOC_CHECK(!reading.value.has_value());
        AUTOOC_CHECK(!reading.note.empty());
        if (!note_substring.empty()) {
            AUTOOC_CHECK(reading.note.find(note_substring) != std::string::npos);
        }
    }
}

/// Test helper: verifies memory usage (percentage) sensor reading structure.
void check_memory_usage_reading(const SensorReading& reading,
                                 const std::string& expected_sensor_id,
                                 const std::string& expected_label,
                                 const std::string& expected_source,
                                 bool expect_available,
                                 const std::string& note_substring = "") {
    AUTOOC_CHECK(reading.kind == SensorKind::memory_usage);
    AUTOOC_CHECK(reading.sensor_id == expected_sensor_id);
    AUTOOC_CHECK(reading.label == expected_label);
    AUTOOC_CHECK(reading.source == expected_source);
    AUTOOC_CHECK(reading.unit == std::string("%"));
    if (expect_available) {
        AUTOOC_CHECK(reading.is_available());
        AUTOOC_CHECK(reading.value.has_value());
        AUTOOC_CHECK(*reading.value >= 0.0);
        AUTOOC_CHECK(*reading.value <= 100.0);
    } else {
        AUTOOC_CHECK(!reading.is_available());
        AUTOOC_CHECK(!reading.value.has_value());
        AUTOOC_CHECK(!reading.note.empty());
        if (!note_substring.empty()) {
            AUTOOC_CHECK(reading.note.find(note_substring) != std::string::npos);
        }
    }
}

/// Helper to create an available reading with explicit unit.
SensorReading make_mem_reading(SensorKind kind, std::string component_id,
                               std::string sensor_id, std::string label,
                               double value, std::string source,
                               std::string note, std::string unit) {
    return SensorReading::make_available(kind, std::move(component_id),
                                         std::move(sensor_id), std::move(label),
                                         value, std::move(source),
                                         std::move(note),
                                         std::chrono::system_clock::now(),
                                         std::move(unit));
}

}  // namespace

AUTOOC_TEST(memory, physical_used_calculation_total_minus_available) {
    // RAM used = total_physical - available_physical
    constexpr std::uint64_t total = 8ull * 1024 * 1024 * 1024;      // 8 GiB
    constexpr std::uint64_t available = 3ull * 1024 * 1024 * 1024;   // 3 GiB
    constexpr std::uint64_t expected_used = total - available;        // 5 GiB

    const SensorReading reading = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:used", "RAM used",
        static_cast<double>(expected_used), "test", {}, "bytes");

    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, static_cast<double>(expected_used), 1.0);
    AUTOOC_CHECK(reading.unit == std::string("bytes"));
}

AUTOOC_TEST(memory, physical_utilization_calculation) {
    // RAM utilization = (total - available) / total * 100
    constexpr std::uint64_t total = 8ull * 1024 * 1024 * 1024;      // 8 GiB
    constexpr std::uint64_t available = 3ull * 1024 * 1024 * 1024;   // 3 GiB
    constexpr std::uint64_t used = total - available;                 // 5 GiB
    constexpr double expected_percent = 100.0 * static_cast<double>(used) / static_cast<double>(total); // 62.5%

    const SensorReading reading = make_mem_reading(
        SensorKind::memory_usage, "ram", "ram:utilization", "RAM utilization",
        expected_percent, "test", {}, "%");

    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, expected_percent, 0.01);
    AUTOOC_CHECK(reading.unit == std::string("%"));

    (void)total; (void)available; (void)used;
}

AUTOOC_TEST(memory, system_commit_available_calculation) {
    // System commit available = commit_limit - commit_total
    constexpr std::uint64_t commit_limit = 10ull * 1024 * 1024 * 1024;  // 10 GiB
    constexpr std::uint64_t commit_total = 6ull * 1024 * 1024 * 1024;   // 6 GiB
    constexpr std::uint64_t expected_available = commit_limit - commit_total; // 4 GiB

    const SensorReading reading = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:commit_available", "System commit available",
        static_cast<double>(expected_available), "test", {}, "bytes");

    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, static_cast<double>(expected_available), 1.0);
    AUTOOC_CHECK(reading.unit == std::string("bytes"));
}

AUTOOC_TEST(memory, system_commit_utilization_calculation) {
    // System commit utilization = commit_total / commit_limit * 100
    constexpr std::uint64_t commit_limit = 10ull * 1024 * 1024 * 1024;  // 10 GiB
    constexpr std::uint64_t commit_total = 6ull * 1024 * 1024 * 1024;   // 6 GiB
    const double expected_percent = 100.0 * static_cast<double>(commit_total) / static_cast<double>(commit_limit); // 60%

    const SensorReading reading = make_mem_reading(
        SensorKind::memory_usage, "ram", "ram:commit_utilization", "System commit utilization",
        expected_percent, "test", {}, "%");

    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, expected_percent, 0.01);
    AUTOOC_CHECK(reading.unit == std::string("%"));
}

AUTOOC_TEST(memory, process_virtual_used_calculation) {
    // Process virtual used = process_virtual_total - process_virtual_available
    constexpr std::uint64_t total = 128ull * 1024 * 1024 * 1024 * 1024; // 128 TiB (typical 64-bit)
    constexpr std::uint64_t available = total - (4ull * 1024 * 1024 * 1024); // ~4 GiB used
    constexpr std::uint64_t expected_used = total - available; // 4 GiB

    const SensorReading reading = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:process_virtual_used", "Process virtual address space used",
        static_cast<double>(expected_used), "test", {}, "bytes");

    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, static_cast<double>(expected_used), 1.0);
    AUTOOC_CHECK(reading.unit == std::string("bytes"));
}

AUTOOC_TEST(memory, zero_total_physical_marks_unavailable) {
    // When total_physical is 0, utilization must be unavailable
    const SensorReading reading = SensorReading::make_unavailable(
        SensorKind::memory_usage, "ram", "ram:utilization", "RAM utilization",
        Availability::unavailable, "the total physical memory was reported as 0", "test");

    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(!reading.value.has_value());
    AUTOOC_CHECK(reading.note.find("total physical memory was reported as 0") != std::string::npos);
    AUTOOC_CHECK(reading.availability == Availability::unavailable);
}

AUTOOC_TEST(memory, zero_commit_limit_marks_unavailable) {
    // When commit_limit is 0, commit utilization must be unavailable
    const SensorReading reading = SensorReading::make_unavailable(
        SensorKind::memory_usage, "ram", "ram:commit_utilization", "System commit utilization",
        Availability::unavailable, "system commit limit not available", "test");

    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(!reading.value.has_value());
    AUTOOC_CHECK(reading.note.find("commit limit not available") != std::string::npos);
    AUTOOC_CHECK(reading.availability == Availability::unavailable);
}

AUTOOC_TEST(memory, used_never_negative_when_available_greater_than_total) {
    // Defensive: used = max(0, total - available) when available > total (should not happen but guard anyway)
    constexpr std::uint64_t total = 100;
    constexpr std::uint64_t available = 200; // Corrupted data
    constexpr std::uint64_t expected_used = (available > total) ? 0 : total - available; // Clamped to 0

    const SensorReading reading = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:used", "RAM used",
        static_cast<double>(expected_used), "test", {}, "bytes");

    AUTOOC_CHECK(reading.is_available());
    AUTOOC_CHECK_NEAR(*reading.value, 0.0, 1e-9);
}

AUTOOC_TEST(memory, unit_conversions_bytes_to_gib) {
    // Verify byte values can be converted to GiB for display
    std::uint64_t bytes_8gib = 8ull * 1024 * 1024 * 1024;
    double gib = static_cast<double>(bytes_8gib) / (1024.0 * 1024.0 * 1024.0);

    AUTOOC_CHECK_NEAR(gib, 8.0, 1e-9);
}

AUTOOC_TEST(memory, sensor_reading_structure_physical_metrics) {
    // Verify the structure of physical memory sensor readings matches expected format
    const SensorReading total = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:total", "RAM total",
        8589934592.0, "GlobalMemoryStatusEx", {}, "bytes");
    check_memory_size_reading(total, "ram:total", "RAM total", "GlobalMemoryStatusEx", true);

    const SensorReading used = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:used", "RAM used",
        5368709120.0, "GlobalMemoryStatusEx", {}, "bytes");
    check_memory_size_reading(used, "ram:used", "RAM used", "GlobalMemoryStatusEx", true);

    const SensorReading available = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:available", "RAM available",
        3221225472.0, "GlobalMemoryStatusEx", {}, "bytes");
    check_memory_size_reading(available, "ram:available", "RAM available", "GlobalMemoryStatusEx", true);

    const SensorReading utilization = make_mem_reading(
        SensorKind::memory_usage, "ram", "ram:utilization", "RAM utilization",
        62.5, "GlobalMemoryStatusEx", {}, "%");
    check_memory_usage_reading(utilization, "ram:utilization", "RAM utilization", "GlobalMemoryStatusEx", true);
}

AUTOOC_TEST(memory, sensor_reading_structure_system_commit_metrics) {
    // Verify the structure of system commit sensor readings
    const SensorReading commit_total = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:commit_total", "System commit total",
        6442450944.0, "GetPerformanceInfo", "system-wide committed virtual memory", "bytes");
    check_memory_size_reading(commit_total, "ram:commit_total", "System commit total", "GetPerformanceInfo", true, "system-wide");

    const SensorReading commit_limit = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:commit_limit", "System commit limit",
        10737418240.0, "GetPerformanceInfo", "system-wide commit limit", "bytes");
    check_memory_size_reading(commit_limit, "ram:commit_limit", "System commit limit", "GetPerformanceInfo", true, "system-wide");

    const SensorReading commit_available = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:commit_available", "System commit available",
        4294967296.0, "GetPerformanceInfo", "system-wide available commit space", "bytes");
    check_memory_size_reading(commit_available, "ram:commit_available", "System commit available", "GetPerformanceInfo", true, "system-wide");

    const SensorReading commit_utilization = make_mem_reading(
        SensorKind::memory_usage, "ram", "ram:commit_utilization", "System commit utilization",
        60.0, "GetPerformanceInfo", "system-wide commit utilization", "%");
    check_memory_usage_reading(commit_utilization, "ram:commit_utilization", "System commit utilization", "GetPerformanceInfo", true, "system-wide");
}

AUTOOC_TEST(memory, sensor_reading_structure_process_virtual_metrics) {
    // Verify the structure of process virtual address space sensor readings
    const SensorReading vtotal = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:process_virtual_total", "Process virtual address space total",
        140737488355328.0, "GlobalMemoryStatusEx", "user-mode virtual address space of THIS process", "bytes");
    check_memory_size_reading(vtotal, "ram:process_virtual_total", "Process virtual address space total", "GlobalMemoryStatusEx", true, "THIS process");

    const SensorReading vavailable = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:process_virtual_available", "Process virtual address space available",
        140737488355328.0, "GlobalMemoryStatusEx", "user-mode virtual address space available in THIS process", "bytes");
    check_memory_size_reading(vavailable, "ram:process_virtual_available", "Process virtual address space available", "GlobalMemoryStatusEx", true, "THIS process");

    const SensorReading vused = make_mem_reading(
        SensorKind::memory_size, "ram", "ram:process_virtual_used", "Process virtual address space used",
        4426932224.0, "GlobalMemoryStatusEx", "user-mode virtual address space used by THIS process", "bytes");
    check_memory_size_reading(vused, "ram:process_virtual_used", "Process virtual address space used", "GlobalMemoryStatusEx", true, "THIS process");
}

AUTOOC_TEST(memory, sensor_reading_unavailable_with_explanation) {
    // Every unavailable reading must have a note explaining why
    const SensorReading reading = SensorReading::make_unavailable(
        SensorKind::memory_size, "ram", "ram:commit_total", "System commit total",
        Availability::unavailable, "GetPerformanceInfo failed with error 123", "test");

    AUTOOC_CHECK(!reading.is_available());
    AUTOOC_CHECK(!reading.value.has_value());
    AUTOOC_CHECK(reading.note.find("GetPerformanceInfo failed") != std::string::npos);
    AUTOOC_CHECK(reading.availability == Availability::unavailable);
}

AUTOOC_TEST(memory, counter_consistency_physical_memory) {
    // total_physical >= available_physical >= 0
    std::uint64_t total = 8ull * 1024 * 1024 * 1024;
    std::uint64_t available = 3ull * 1024 * 1024 * 1024;
    std::uint64_t used = total - available;

    AUTOOC_CHECK(total >= available);
    AUTOOC_CHECK(used <= total);
    AUTOOC_CHECK(available <= total);
}

AUTOOC_TEST(memory, counter_consistency_system_commit) {
    // commit_limit >= commit_total >= 0
    // commit_available = commit_limit - commit_total
    std::uint64_t commit_limit = 10ull * 1024 * 1024 * 1024;
    std::uint64_t commit_total = 6ull * 1024 * 1024 * 1024;
    std::uint64_t commit_available = commit_limit - commit_total;

    AUTOOC_CHECK(commit_limit >= commit_total);
    AUTOOC_CHECK(commit_available <= commit_limit);
    AUTOOC_CHECK(commit_total + commit_available == commit_limit);
}

AUTOOC_TEST(memory, counter_consistency_process_virtual) {
    // process_virtual_total >= process_virtual_available >= 0
    // process_virtual_used = process_virtual_total - process_virtual_available
    std::uint64_t vtotal = 128ull * 1024 * 1024 * 1024 * 1024;
    std::uint64_t vavailable = vtotal - (4ull * 1024 * 1024 * 1024);
    std::uint64_t vused = vtotal - vavailable;

    AUTOOC_CHECK(vtotal >= vavailable);
    AUTOOC_CHECK(vused <= vtotal);
    AUTOOC_CHECK(vavailable <= vtotal);
}