// AutoOC — application entry point.
//
// Stage 0: prints a read-only report of the detected hardware, sensor
// availability and the safety classification. Nothing here touches,
// clocks, voltages or fan curves.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#endif

#include <iostream>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

#include "autooc/core/module.hpp"
#include "autooc/core/types.hpp"
#include "autooc/core/version.hpp"
#include "autooc/hardware/detector.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/monitor.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "autooc/safety/validator.hpp"

namespace {

void print_usage(std::ostream& out) {
    out << "Usage: autooc [option]\n"
           "  (no option)   full read-only report\n"
           "  -h, --help    show this help\n"
           "  -V, --version show version information\n";
}

void print_version(std::ostream& out) {
    out << autooc::core::product_name << ' ' << autooc::core::version_string
        << " (version " << autooc::core::version_major << '.' << autooc::core::version_minor << '.'
        << autooc::core::version_patch << ")\n";
}

void print_modules(std::ostream& out) {
    using autooc::core::ModuleId;
    out << "\nModules\n-------\n";
    const ModuleId ids[] = {ModuleId::core,      ModuleId::hardware, ModuleId::monitoring,
                            ModuleId::benchmark, ModuleId::safety,   ModuleId::platform,
                            ModuleId::app};
    for (const ModuleId id : ids) {
        const autooc::core::ModuleInfo info = autooc::core::module_info(id);
        out << "  [" << autooc::core::to_string(id) << "] " << info.name << " - " << info.description
            << '\n';
    }
}

void print_readings(std::ostream& out, const autooc::monitoring::IMonitor& monitor) {
    out << "\nMonitoring (backend: " << monitor.backend_name() << ")\n--------------------------\n";
    const std::vector<autooc::monitoring::SensorReading> readings = monitor.read_all();
    if (readings.empty()) {
        out << "  no sensors exposed by this backend\n";
        return;
    }
    for (const autooc::monitoring::SensorReading& reading : readings) {
        out << "  [" << autooc::monitoring::to_string(reading.kind) << "] " << reading.label << " = ";
        if (reading.is_available()) {
            out << *reading.value << ' ' << reading.unit;
        } else {
            out << "<" << autooc::core::to_string(reading.availability) << "> - " << reading.note;
        }
        out << '\n';
    }
}

void print_safety(std::ostream& out, const autooc::safety::CapabilityValidator& validator) {
    out << "\nSafety report (fail-closed)\n---------------------------\n";
    for (const autooc::safety::CapabilityStatus& status : validator.report()) {
        out << "  [" << (status.permitted ? "permitted" : "denied   ") << "] "
            << autooc::safety::to_string(status.capability) << " : "
            << autooc::safety::to_string(status.level) << " - " << status.reason << '\n';
    }
}

int run_report(std::ostream& out) {
    out << autooc::core::product_name << ' ' << autooc::core::version_string
        << " - hardware report (read-only)\n";

    // --- hardware ---------------------------------------------------
    std::unique_ptr<autooc::hardware::IHardwareDetector> detector =
        autooc::hardware::create_hardware_detector();
    autooc::hardware::HardwareInventory inventory;
    if (detector) {
        inventory = detector->detect();
        out << "\nHardware (backend: " << detector->backend_name() << ")\n---------------------\n";
        out << autooc::hardware::describe(inventory) << '\n';
    } else {
        out << "\nHardware\n--------\n  <detector factory returned no backend>\n";
    }

    // --- monitoring --------------------------------------------------
    const std::unique_ptr<autooc::monitoring::IMonitor> monitor = autooc::monitoring::create_default_monitor();
    if (monitor) {
        print_readings(out, *monitor);
    } else {
        out << "\nMonitoring\n----------\n  <monitor factory returned no backend>\n";
    }

    // --- safety ------------------------------------------------------
    autooc::safety::SupportEvidence evidence;
    evidence.hardware_detection = inventory.cpu.has_value() && inventory.memory.has_value();
    evidence.sensor_monitoring = monitor != nullptr && !monitor->sensors().empty();
    evidence.benchmark_execution = false;  // stage 0 ships no benchmark runner

    const autooc::safety::CapabilityValidator validator(evidence);
    print_safety(out, validator);

    print_modules(out);

    out << "\nStage 0 scope: detection, monitoring and safety classification only.\n"
           "No overclock, voltage, clock or fan control is implemented.\n";
    return 0;
}

}  // namespace

int main(const int argc, char* argv[]) {
#ifdef _WIN32
    // Report UTF-8 text (e.g. "°C") correctly in modern Windows terminals.
    SetConsoleOutputCP(CP_UTF8);
#endif

    const std::string_view argument = argc > 1 ? std::string_view{argv[1]} : std::string_view{};
    if (argument == "-h" || argument == "--help") {
        print_usage(std::cout);
        return 0;
    }
    if (argument == "-V" || argument == "--version") {
        print_version(std::cout);
        return 0;
    }
    if (!argument.empty()) {
        std::cerr << "Unknown option: " << argument << '\n';
        print_usage(std::cerr);
        return 2;
    }
    return run_report(std::cout);
}
