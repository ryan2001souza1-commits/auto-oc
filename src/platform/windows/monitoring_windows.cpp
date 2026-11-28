// AutoOC — Windows monitoring backend (read-only).
//
// Only the CPU frequency sensor is wired to a real API in this stage:
// CallNtPowerInformation(ProcessorInformation) — a read-only query.
// Temperature, utilization and power have no supported read-only source
// wired yet, so they are exposed as explicitly `unsupported` sensors
// instead of reporting invented numbers (fail-safe).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <powerbase.h>

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include "autooc/monitoring/monitor.hpp"

namespace autooc::monitoring {
namespace {

// Documented by Microsoft ("PROCESSOR_POWER_INFORMATION structure"), but
// not shipped in the public SDK headers: declare the stable layout here.
struct ProcessorPowerInformation {
    ULONG number;
    ULONG max_mhz;
    ULONG current_mhz;
    ULONG mhz_limit;
    ULONG max_idle_state;
    ULONG current_idle_state;
};

std::string to_hex(const long value) {
    constexpr char kHex[] = "0123456789ABCDEF";
    const auto bits = static_cast<std::uint32_t>(value);
    std::string out = "0x";
    for (int shift = 28; shift >= 0; shift -= 4) {
        out.push_back(kHex[(bits >> static_cast<unsigned>(shift)) & 0xFu]);
    }
    return out;
}

/// Mean current frequency across logical processors, in MHz.
class CpuFrequencySensor final : public ISensor {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::frequency; }

    [[nodiscard]] std::string label() const override { return "CPU frequency (mean)"; }

    [[nodiscard]] SensorReading read() const override {
        SYSTEM_INFO system_info{};
        GetNativeSystemInfo(&system_info);
        const DWORD processors = system_info.dwNumberOfProcessors;
        if (processors == 0 || processors > 1024) {
            return SensorReading::make_unavailable(
                kind(), label(), core::Availability::error,
                "logical processor count could not be determined (" + std::to_string(processors) + ")");
        }

        std::vector<ProcessorPowerInformation> info(processors);
        const auto status = CallNtPowerInformation(
            ProcessorInformation, nullptr, 0, info.data(),
            static_cast<ULONG>(info.size() * sizeof(ProcessorPowerInformation)));
        if (status != 0) {
            return SensorReading::make_unavailable(
                kind(), label(), core::Availability::error,
                "CallNtPowerInformation failed with status " + to_hex(static_cast<long>(status)));
        }

        std::uint64_t total_mhz = 0;
        std::uint32_t reported = 0;
        for (const ProcessorPowerInformation& entry : info) {
            if (entry.current_mhz > 0) {
                total_mhz += entry.current_mhz;
                ++reported;
            }
        }
        if (reported == 0) {
            return SensorReading::make_unavailable(
                kind(), label(), core::Availability::unavailable,
                "platform reported 0 MHz for every logical processor; no value published");
        }

        const double mean_mhz = static_cast<double>(total_mhz) / static_cast<double>(reported);
        return SensorReading::make_available(kind(), label(), mean_mhz);
    }
};

std::unique_ptr<ISensor> make_unsupported(const SensorKind kind, const char* label, const char* note) {
    return create_unavailable_sensor(kind, label, note);
}

class WindowsMonitor final : public IMonitor {
public:
    [[nodiscard]] std::string backend_name() const override { return "windows"; }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> sensors() const override {
        std::vector<std::unique_ptr<ISensor>> result;
        result.reserve(4);
        result.push_back(std::make_unique<CpuFrequencySensor>());
        result.push_back(make_unsupported(
            SensorKind::temperature, "CPU temperature",
            "no supported read-only temperature source is wired on Windows in this build; "
            "no value is reported instead of guessing"));
        result.push_back(make_unsupported(
            SensorKind::utilization, "CPU utilization",
            "no supported read-only utilization source is wired on Windows in this build; "
            "no value is reported instead of guessing"));
        result.push_back(make_unsupported(
            SensorKind::power, "CPU power",
            "no supported read-only power source is wired on Windows in this build; "
            "no value is reported instead of guessing"));
        return result;
    }
};

}  // namespace

std::unique_ptr<IMonitor> create_default_monitor() { return std::make_unique<WindowsMonitor>(); }

}  // namespace autooc::monitoring
