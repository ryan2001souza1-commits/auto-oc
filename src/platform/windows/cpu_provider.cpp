// AutoOC — Windows CPU monitoring provider (read-only).
//
// Sensors implemented here:
//   * CPU utilization (total)      -> GetSystemTimes (delta based)
//   * CPU utilization (per core)   -> NtQuerySystemInformation(
//                                     SystemProcessorPerformanceInformation)
//   * CPU frequency (current)      -> CallNtPowerInformation(ProcessorInformation)
//   * CPU temperature / power      -> explicitly unsupported (no read-only API)
//
// Safety: only query functions are used. Nothing in this file can change a
// clock, a voltage or a power limit.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <powerbase.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/cpu_usage.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"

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

std::string last_error_text(const DWORD code) {
    return "error " + std::to_string(code);
}

/// Converts FILETIME to 64-bit integer (100 ns ticks).
ULONGLONG filetime_to_ull(const FILETIME& ft) {
    return (static_cast<ULONGLONG>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
}

// ============================================================
// CPU utilization (total)
// ============================================================

class CpuTotalUtilizationSensor final : public ISensor {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::utilization; }
    [[nodiscard]] std::string label() const override { return "CPU utilization (total)"; }
    [[nodiscard]] std::string component_id() const override { return "cpu:0"; }
    [[nodiscard]] std::string sensor_id() const override { return "cpu:0:utilization"; }
    [[nodiscard]] std::string source() const override { return "GetSystemTimes"; }

    [[nodiscard]] SensorReading read() const override {
        std::lock_guard lock(mutex_);

        FILETIME idle_ft{}, kernel_ft{}, user_ft{};
        if (!GetSystemTimes(&idle_ft, &kernel_ft, &user_ft)) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::error,
                "GetSystemTimes failed with " + last_error_text(GetLastError()), source());
        }

        const CpuTimes current{filetime_to_ull(idle_ft), filetime_to_ull(kernel_ft),
                               filetime_to_ull(user_ft)};

        if (!has_previous_) {
            has_previous_ = true;
            previous_ = current;
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                "first sample collected; two samples are required to compute the utilization",
                source());
        }

        const CpuUsageResult usage = compute_cpu_utilization(previous_, current);
        previous_ = current;  // always move forward, even after an error

        switch (usage.status) {
            case CpuUsageStatus::ok:
                return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                                     usage.utilization, source());
            case CpuUsageStatus::invalid_interval:
                return SensorReading::make_unavailable(
                    kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                    usage.note, source());
            case CpuUsageStatus::inconsistent:
                return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                       core::Availability::error, usage.note, source());
            case CpuUsageStatus::first_sample:
                break;
        }
        return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                               core::Availability::unavailable,
                                               "utilization is not available yet", source());
    }

private:
    mutable std::mutex mutex_;
    mutable CpuTimes previous_{};
    mutable bool has_previous_ = false;
};

// ============================================================
// CPU utilization (per logical processor)
// ============================================================

/// Collects the per-processor time counters in one shot.
///
/// `NtQuerySystemInformation(SystemProcessorPerformanceInformation)` is a
/// stable (but undocumented) ntdll interface. It is used *only* to read
/// the counters; when it is missing or returns an unexpected layout the
/// provider reports "unavailable" with a reason instead of guessing.
class PerCoreCpuSampler {
public:
    struct Snapshot {
        bool valid = false;
        std::string note{};
        std::vector<CpuTimes> times{};
    };

    /// Returns the per-processor counters. Consecutive calls within a few
    /// milliseconds reuse the same snapshot so that one sensor per core
    /// does not trigger one kernel query per core.
    [[nodiscard]] Snapshot sample() {
        std::lock_guard lock(mutex_);
        const auto now = std::chrono::steady_clock::now();
        if (snapshot_.valid && (now - sampled_at_) < std::chrono::milliseconds(50)) {
            return snapshot_;
        }
        snapshot_ = query();
        sampled_at_ = now;
        return snapshot_;
    }

private:
    static Snapshot query() {
        Snapshot snapshot;
        const ULONG processor_count = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
        if (processor_count == 0) {
            snapshot.note = "the number of active logical processors could not be determined";
            return snapshot;
        }

        using NtQuerySystemInformationFn = LONG(WINAPI*)(INT, PVOID, ULONG, PULONG);
        static NtQuerySystemInformationFn query_fn = []() -> NtQuerySystemInformationFn {
            const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
            if (ntdll == nullptr) {
                return nullptr;
            }
            return reinterpret_cast<NtQuerySystemInformationFn>(
                GetProcAddress(ntdll, "NtQuerySystemInformation"));
        }();
        if (query_fn == nullptr) {
            snapshot.note = "NtQuerySystemInformation is not available in ntdll.dll";
            return snapshot;
        }

        constexpr int kSystemProcessorPerformanceInformation = 22;
        ULONG required = 0;
        query_fn(kSystemProcessorPerformanceInformation, nullptr, 0, &required);
        if (required == 0) {
            snapshot.note = "NtQuerySystemInformation did not report a buffer size";
            return snapshot;
        }

        // The buffer is allocated 8-byte aligned so the LARGE_INTEGER
        // entries can be read without undefined behaviour.
        const std::size_t words = (static_cast<std::size_t>(required) + sizeof(std::uint64_t) - 1) /
                                  sizeof(std::uint64_t);
        std::vector<std::uint64_t> buffer(words, 0);

        ULONG returned = 0;
        const LONG status = query_fn(kSystemProcessorPerformanceInformation, buffer.data(),
                                     static_cast<ULONG>(buffer.size() * sizeof(std::uint64_t)),
                                     &returned);
        if (status != 0) {
            snapshot.note = "NtQuerySystemInformation(SystemProcessorPerformanceInformation) failed with status " +
                            to_hex(static_cast<long>(status));
            return snapshot;
        }
        if (buffer.size() < 1) {
            snapshot.note = "NtQuerySystemInformation returned an empty buffer";
            return snapshot;
        }

        const ULONG count = static_cast<ULONG>(buffer[0]);
        if (count == 0) {
            snapshot.note = "NtQuerySystemInformation reported zero processors";
            return snapshot;
        }
        if (count != processor_count) {
            snapshot.note = "the processor counters do not match the number of active logical processors (" +
                            std::to_string(count) + " vs " + std::to_string(processor_count) + ")";
            return snapshot;
        }

        // Each entry: IdleTime, KernelTime, UserTime, DpcTime, InterruptTime, IrqlTime.
        constexpr std::size_t kEntriesPerProcessor = 6;
        const std::size_t needed = 1 + static_cast<std::size_t>(count) * kEntriesPerProcessor;
        if (buffer.size() < needed) {
            snapshot.note = "the processor counter buffer is smaller than announced";
            return snapshot;
        }

        snapshot.times.reserve(count);
        for (ULONG i = 0; i < count; ++i) {
            const std::size_t base = 1 + static_cast<std::size_t>(i) * kEntriesPerProcessor;
            snapshot.times.push_back(CpuTimes{buffer[base + 0], buffer[base + 1], buffer[base + 2]});
        }
        snapshot.valid = true;
        return snapshot;
    }

    mutable std::mutex mutex_;
    Snapshot snapshot_{};
    std::chrono::steady_clock::time_point sampled_at_{};
};

class CpuPerCoreUtilizationSensor final : public ISensor {
public:
    CpuPerCoreUtilizationSensor(std::shared_ptr<PerCoreCpuSampler> sampler, const std::size_t core_index)
        : sampler_(std::move(sampler)), core_index_(core_index) {
        label_ = "CPU logical processor " + std::to_string(core_index_) + " utilization";
        sensor_id_ = "cpu:0:core:" + std::to_string(core_index_) + ":utilization";
    }

    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::utilization; }
    [[nodiscard]] std::string label() const override { return label_; }
    [[nodiscard]] std::string component_id() const override { return "cpu:0"; }
    [[nodiscard]] std::string sensor_id() const override { return sensor_id_; }
    [[nodiscard]] std::string source() const override { return "NtQuerySystemInformation (per-core)"; }

    [[nodiscard]] SensorReading read() const override {
        const PerCoreCpuSampler::Snapshot snapshot = sampler_->sample();
        if (!snapshot.valid) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label_, core::Availability::unavailable,
                "per-processor utilization is not available: " + snapshot.note, source());
        }
        if (core_index_ >= snapshot.times.size()) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label_, core::Availability::unavailable,
                "the processor index is outside the range reported by the operating system", source());
        }

        std::lock_guard lock(mutex_);
        const CpuTimes current = snapshot.times[core_index_];
        if (!has_previous_) {
            has_previous_ = true;
            previous_ = current;
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label_, core::Availability::unavailable,
                "first sample collected; two samples are required to compute the utilization", source());
        }

        const CpuUsageResult usage = compute_cpu_utilization(previous_, current);
        previous_ = current;
        switch (usage.status) {
            case CpuUsageStatus::ok:
                return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                                     usage.utilization, source());
            case CpuUsageStatus::invalid_interval:
                return SensorReading::make_unavailable(
                    kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                    usage.note, source());
            case CpuUsageStatus::inconsistent:
                return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                       core::Availability::error, usage.note, source());
            case CpuUsageStatus::first_sample:
                break;
        }
        return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                               core::Availability::unavailable,
                                               "utilization is not available yet", source());
    }

private:
    std::shared_ptr<PerCoreCpuSampler> sampler_;
    std::size_t core_index_ = 0;
    std::string label_{};
    std::string sensor_id_{};
    mutable std::mutex mutex_;
    mutable CpuTimes previous_{};
    mutable bool has_previous_ = false;
};

// ============================================================
// CPU frequency
// ============================================================

class CpuFrequencySensor final : public ISensor {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::frequency; }
    [[nodiscard]] std::string label() const override { return "CPU frequency (current, mean)"; }
    [[nodiscard]] std::string component_id() const override { return "cpu:0"; }
    [[nodiscard]] std::string sensor_id() const override { return "cpu:0:frequency"; }
    [[nodiscard]] std::string source() const override { return "CallNtPowerInformation"; }

    [[nodiscard]] SensorReading read() const override {
        SYSTEM_INFO system_info{};
        GetNativeSystemInfo(&system_info);
        const DWORD processors = system_info.dwNumberOfProcessors;
        if (processors == 0 || processors > 1024) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::error,
                "the logical processor count could not be determined (" + std::to_string(processors) + ")",
                source());
        }

        std::vector<ProcessorPowerInformation> info(processors);
        const auto status = CallNtPowerInformation(
            ProcessorInformation, nullptr, 0, info.data(),
            static_cast<ULONG>(info.size() * sizeof(ProcessorPowerInformation)));
        if (status != 0) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::error,
                "CallNtPowerInformation failed with status " + to_hex(static_cast<long>(status)),
                source());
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
                kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                "the platform reported 0 MHz for every logical processor; no value is published",
                source());
        }

        const double mean_mhz = static_cast<double>(total_mhz) / static_cast<double>(reported);
        return SensorReading::make_available(
            kind(), component_id(), sensor_id(), label(), mean_mhz, source(),
            "mean of the per-logical-processor current MHz reported by the operating system; some "
            "platforms report the nominal frequency here");
    }
};

// ============================================================
// Provider
// ============================================================

class WindowsCpuProvider final : public IMonitoringProvider {
public:
    [[nodiscard]] std::string name() const noexcept override { return "windows-cpu"; }
    [[nodiscard]] bool is_available() const noexcept override { return true; }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::HardwareInventory& inventory) override {
        std::vector<std::unique_ptr<ISensor>> sensors;
        sensors.reserve(8);

        sensors.push_back(std::make_unique<CpuTotalUtilizationSensor>());
        sensors.push_back(std::make_unique<CpuFrequencySensor>());

        const std::size_t logical_cores = inventory.cpu.has_value()
                                              ? static_cast<std::size_t>(inventory.cpu->logical_core_count)
                                              : 0;
        if (logical_cores > 0) {
            auto sampler = std::make_shared<PerCoreCpuSampler>();
            for (std::size_t i = 0; i < logical_cores; ++i) {
                sensors.push_back(std::make_unique<CpuPerCoreUtilizationSensor>(sampler, i));
            }
        }

        // Temperature and power have no supported read-only Windows API.
        // Generic ACPI thermal zones are *not* the processor temperature and
        // are therefore never reported as such.
        sensors.push_back(create_unavailable_sensor(
            SensorKind::temperature, "cpu:0", "cpu:0:temperature", "CPU temperature",
            "no supported read-only processor temperature source on Windows: ACPI thermal zones are "
            "not the CPU package temperature and MSR/RAPL access is not implemented",
            "none"));
        sensors.push_back(create_unavailable_sensor(
            SensorKind::power, "cpu:0", "cpu:0:power", "CPU power",
            "no supported read-only processor power source on Windows: Intel RAPL / AMD energy "
            "counters require ring-0 access, which is not implemented",
            "none"));

        return sensors;
    }
};

}  // namespace

std::unique_ptr<IMonitoringProvider> create_windows_cpu_provider() {
    return std::make_unique<WindowsCpuProvider>();
}

}  // namespace autooc::monitoring
