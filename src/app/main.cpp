// AutoOC — application entry point.
//
// The application is read-only: it detects hardware, collects sensors and
// reports them. No capability that changes hardware state exists in this
// stage.
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <signal.h>
#endif

#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "autooc/core/module.hpp"
#include "autooc/core/types.hpp"
#include "autooc/core/version.hpp"
#include "autooc/hardware/detector.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/engine.hpp"
#include "autooc/monitoring/monitor.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "autooc/safety/validator.hpp"

namespace {

std::atomic<bool> g_stop_monitoring{false};

#ifdef _WIN32
BOOL WINAPI console_ctrl_handler(DWORD ctrl_type) {
    if (ctrl_type == CTRL_C_EVENT || ctrl_type == CTRL_BREAK_EVENT) {
        g_stop_monitoring.store(true);
        return TRUE;
    }
    return FALSE;
}
#endif

// ------------------------------------------------------------
// Formatting helpers
// ------------------------------------------------------------

/// Human readable byte count (the raw value stays in bytes).
std::string format_bytes(const double bytes) {
    if (!std::isfinite(bytes) || bytes < 0.0) {
        return "n/a";
    }
    static const char* kUnits[] = {"B", "KiB", "MiB", "GiB", "TiB"};
    double value = bytes;
    std::size_t unit = 0;
    while (value >= 1024.0 && unit + 1 < (sizeof(kUnits) / sizeof(kUnits[0]))) {
        value /= 1024.0;
        ++unit;
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << value << ' ' << kUnits[unit];
    return oss.str();
}

std::string format_value(const autooc::monitoring::SensorReading& reading) {
    if (!reading.value.has_value()) {
        return "-";
    }
    const double value = *reading.value;
    if (reading.unit == "bytes") {
        return format_bytes(value);
    }
    std::ostringstream oss;
    oss << std::fixed << std::setprecision(2) << value;
    if (!reading.unit.empty()) {
        oss << ' ' << reading.unit;
    }
    return oss.str();
}

std::string format_timestamp(const std::chrono::system_clock::time_point& tp) {
    const auto time_t = std::chrono::system_clock::to_time_t(tp);
    const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(tp.time_since_epoch()) % 1000;
    std::tm tm{};
#ifdef _WIN32
    localtime_s(&tm, &time_t);
#else
    localtime_r(&time_t, &tm);
#endif
    std::ostringstream oss;
    oss << std::put_time(&tm, "%H:%M:%S") << '.' << std::setfill('0') << std::setw(3) << ms.count();
    return oss.str();
}

std::string component_group(const std::string& component_id) {
    if (component_id.rfind("cpu:", 0) == 0) {
        return "CPU";
    }
    if (component_id.rfind("gpu:", 0) == 0) {
        return "GPU";
    }
    if (component_id.rfind("ram", 0) == 0) {
        return "RAM";
    }
    return "Other";
}

std::string json_escape(const std::string& text) {
    std::string out;
    out.reserve(text.size() + 8);
    for (const char c : text) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (static_cast<unsigned char>(c) < 0x20) {
                    std::ostringstream oss;
                    oss << "\\u" << std::hex << std::setw(4) << std::setfill('0')
                        << static_cast<int>(static_cast<unsigned char>(c));
                    out += oss.str();
                } else {
                    out.push_back(c);
                }
        }
    }
    return out;
}

void print_json_snapshot(std::ostream& out, const std::vector<autooc::monitoring::SensorReading>& readings) {
    out << "{\n  \"readings\": [\n";
    for (std::size_t i = 0; i < readings.size(); ++i) {
        const autooc::monitoring::SensorReading& reading = readings[i];
        out << "    {";
        out << "\"component\": \"" << json_escape(reading.component_id) << "\", ";
        out << "\"sensor\": \"" << json_escape(reading.sensor_id) << "\", ";
        out << "\"label\": \"" << json_escape(reading.label) << "\", ";
        out << "\"kind\": \"" << autooc::monitoring::to_string(reading.kind) << "\", ";
        out << "\"state\": \"" << autooc::monitoring::state_label(reading.availability) << "\", ";
        out << "\"value\": ";
        if (reading.value.has_value()) {
            out << *reading.value;
        } else {
            out << "null";
        }
        out << ", ";
        out << "\"unit\": \"" << json_escape(reading.unit) << "\", ";
        out << "\"source\": \"" << json_escape(reading.source) << "\", ";
        out << "\"note\": \"" << json_escape(reading.note) << "\", ";
        out << "\"timestamp\": \"" << format_timestamp(reading.timestamp) << "\"";
        out << "}";
        if (i + 1 < readings.size()) {
            out << ",";
        }
        out << "\n";
    }
    out << "  ]\n}\n";
}

// ------------------------------------------------------------
// Reports
// ------------------------------------------------------------

void print_usage(std::ostream& out) {
    out << "Usage: autooc [option]\n"
           "  (no option)          full read-only hardware report\n"
           "  --monitor            continuous monitoring (Ctrl+C to stop)\n"
           "  --monitor --once     single monitoring snapshot\n"
           "  --interval-ms N      monitoring interval in milliseconds (100..60000, default: 1000)\n"
           "  --duration-sec N     stop after N seconds (default: run until Ctrl+C)\n"
           "  --no-gpu             do not collect GPU sensors\n"
           "  --per-core-cpu       also collect the utilization of every logical processor\n"
           "  --json               print the readings as JSON (monitoring mode)\n"
           "  -h, --help           show this help\n"
           "  -V, --version        show version information\n";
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

/// Full listing of every reading, grouped by component.
void print_readings(std::ostream& out, const std::vector<autooc::monitoring::SensorReading>& readings) {
    if (readings.empty()) {
        out << "  no sensors exposed by this backend\n";
        return;
    }

    std::string current_group;
    for (const autooc::monitoring::SensorReading& reading : readings) {
        const std::string group = component_group(reading.component_id);
        if (group != current_group) {
            current_group = group;
            out << "\n  " << group << "\n";
        }
        out << "    [" << std::setw(17) << std::left
            << autooc::monitoring::state_label(reading.availability) << std::right << "] "
            << reading.label;
        if (reading.is_available()) {
            out << ": " << format_value(reading);
        } else {
            out << ": <" << autooc::core::to_string(reading.availability) << '>';
            if (!reading.note.empty()) {
                out << " - " << reading.note;
            }
        }
        out << "  [" << reading.source << "]\n";
    }
}

/// Compact one-line summary used by the continuous mode.
void print_compact_summary(std::ostream& out, const std::vector<autooc::monitoring::SensorReading>& readings) {
    std::ostringstream cpu;
    std::ostringstream gpu;
    std::ostringstream ram;
    std::vector<const autooc::monitoring::SensorReading*> unavailable;

    for (const autooc::monitoring::SensorReading& reading : readings) {
        const std::string group = component_group(reading.component_id);
        std::ostringstream* target = &cpu;
        if (group == "GPU") {
            target = &gpu;
        } else if (group == "RAM") {
            target = &ram;
        } else if (group != "CPU") {
            continue;
        }

        if (reading.is_available()) {
            if (target->tellp() > 0) {
                *target << " | ";
            }
            *target << reading.label << " " << format_value(reading);
        } else {
            unavailable.push_back(&reading);
        }
    }

    if (cpu.tellp() > 0) {
        out << "CPU: " << cpu.str() << '\n';
    }
    if (gpu.tellp() > 0) {
        out << "GPU: " << gpu.str() << '\n';
    }
    if (ram.tellp() > 0) {
        out << "RAM: " << ram.str() << '\n';
    }
    if (!unavailable.empty()) {
        out << "Unavailable: ";
        std::size_t shown = 0;
        for (const auto* reading : unavailable) {
            if (shown == 4) {
                out << "(+" << (unavailable.size() - shown) << " more)";
                break;
            }
            if (shown > 0) {
                out << "; ";
            }
            out << reading->sensor_id << '='
                << autooc::monitoring::state_label(reading->availability);
            ++shown;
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

// ------------------------------------------------------------
// Commands
// ------------------------------------------------------------

int run_monitor(std::ostream& out, const bool once, const int interval_ms, const int duration_sec,
                const bool enable_gpu, const bool per_core_cpu, const bool json) {
    using namespace autooc::monitoring;

    EngineConfig config;
    config.interval_ms = std::chrono::milliseconds(interval_ms);
    config.enable_gpu = enable_gpu;
    config.enable_per_core_cpu = per_core_cpu;

    std::unique_ptr<MonitoringEngine> engine = create_monitoring_engine(config);
    if (!engine) {
        out << "Failed to create the monitoring engine\n";
        return 1;
    }

    if (once) {
        // The CPU utilization and the Windows GPU counters are derived from
        // two samples: a warm-up collection is discarded and the second one
        // is reported.
        (void)engine->collect_now();
        std::this_thread::sleep_for(std::chrono::milliseconds(350));
        const std::vector<SensorReading> readings = engine->collect_now();

        out << "AutoOC " << autooc::core::version_string << " - monitoring snapshot\n\n";
        if (json) {
            print_json_snapshot(out, readings);
        } else {
            print_readings(out, readings);
        }
        return 0;
    }

    if (!engine->start()) {
        out << "Failed to start the monitoring engine\n";
        return 1;
    }

    out << "AutoOC " << autooc::core::version_string << " - monitoring started\n";
    out << "Interval: " << interval_ms << " ms";
    if (duration_sec > 0) {
        out << " | Duration: " << duration_sec << " s";
    }
    out << " | Press Ctrl+C to stop\n\n";

#ifdef _WIN32
    SetConsoleCtrlHandler(console_ctrl_handler, TRUE);
#endif

    std::mutex print_mutex;
    engine->set_callback([&print_mutex, &json](const std::vector<SensorReading>& readings) {
        std::lock_guard lock(print_mutex);
        if (json) {
            print_json_snapshot(std::cout, readings);
            return;
        }
        std::cout << "[" << format_timestamp(std::chrono::system_clock::now()) << "]\n";
        print_compact_summary(std::cout, readings);
    });

    const auto start_time = std::chrono::steady_clock::now();
    while (!g_stop_monitoring.load()) {
        if (duration_sec > 0) {
            const auto elapsed = std::chrono::steady_clock::now() - start_time;
            if (elapsed >= std::chrono::seconds(duration_sec)) {
                break;
            }
        }
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    engine->stop();

#ifdef _WIN32
    SetConsoleCtrlHandler(console_ctrl_handler, FALSE);
#endif

    out << "\nMonitoring stopped.\n";
    return 0;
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
        out << "\nMonitoring (backend: " << monitor->backend_name() << ")\n";
        out << "-----------------------------------\n";
        print_readings(out, monitor->read_all());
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

    out << "\nStage 2 scope: read-only detection and monitoring only.\n"
           "No overclock, voltage, clock or fan control is implemented.\n";
    return 0;
}

}  // namespace

int main(const int argc, char* argv[]) {
#ifdef _WIN32
    // Report UTF-8 text (e.g. "°C") correctly in modern Windows terminals.
    SetConsoleOutputCP(CP_UTF8);
#endif

    bool monitor_mode = false;
    bool once = false;
    bool enable_gpu = true;
    bool per_core_cpu = false;
    bool json = false;
    int interval_ms = 1000;
    int duration_sec = 0;

    for (int i = 1; i < argc; ++i) {
        const std::string_view arg = argv[i];
        if (arg == "-h" || arg == "--help") {
            print_usage(std::cout);
            return 0;
        }
        if (arg == "-V" || arg == "--version") {
            print_version(std::cout);
            return 0;
        }
        if (arg == "--monitor") {
            monitor_mode = true;
        } else if (arg == "--once") {
            once = true;
        } else if (arg == "--no-gpu") {
            enable_gpu = false;
        } else if (arg == "--per-core-cpu") {
            per_core_cpu = true;
        } else if (arg == "--json") {
            json = true;
        } else if (arg == "--interval-ms" && i + 1 < argc) {
            interval_ms = std::stoi(argv[++i]);
            if (interval_ms < 100) interval_ms = 100;
            if (interval_ms > 60000) interval_ms = 60000;
        } else if (arg == "--duration-sec" && i + 1 < argc) {
            duration_sec = std::stoi(argv[++i]);
            if (duration_sec < 0) duration_sec = 0;
        } else {
            std::cerr << "Unknown option: " << arg << '\n';
            print_usage(std::cerr);
            return 2;
        }
    }

    if (monitor_mode) {
        return run_monitor(std::cout, once, interval_ms, duration_sec, enable_gpu, per_core_cpu, json);
    }

    return run_report(std::cout);
}
