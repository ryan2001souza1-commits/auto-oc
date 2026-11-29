// AutoOC — Windows system memory monitoring provider (read-only).
//
// Physical memory: GlobalMemoryStatusEx (documented Win32 API, no privileges needed).
// System commit:   GetPerformanceInfo (PSAPI) — system-wide commit total/limit/available.
// Process virtual: GlobalMemoryStatusEx ullTotalVirtual/ullAvailVirtual —
//                  user-mode virtual address space of THIS process (not system-wide).
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <psapi.h>

#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"

#pragma comment(lib, "psapi.lib")

namespace autooc::monitoring {
namespace {

struct MemorySnapshot {
    bool valid = false;
    std::string note{};
    // Physical memory (GlobalMemoryStatusEx)
    std::uint64_t total_physical = 0;
    std::uint64_t available_physical = 0;
    // System commit (GetPerformanceInfo)
    std::uint64_t commit_total = 0;
    std::uint64_t commit_limit = 0;
    std::uint64_t commit_available = 0;
    // Process virtual address space (GlobalMemoryStatusEx) — labeled as process-level
    std::uint64_t process_virtual_total = 0;
    std::uint64_t process_virtual_available = 0;
};

MemorySnapshot query_memory() {
    MemorySnapshot snapshot;

    // --- Physical memory via GlobalMemoryStatusEx ---
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (!GlobalMemoryStatusEx(&status)) {
        snapshot.note = "GlobalMemoryStatusEx failed with error " + std::to_string(GetLastError());
        return snapshot;
    }
    snapshot.total_physical = status.ullTotalPhys;
    snapshot.available_physical = status.ullAvailPhys;
    snapshot.process_virtual_total = status.ullTotalVirtual;
    snapshot.process_virtual_available = status.ullAvailVirtual;

    // --- System commit via GetPerformanceInfo ---
    PERFORMANCE_INFORMATION perf_info{};
    perf_info.cb = sizeof(perf_info);
    if (!GetPerformanceInfo(&perf_info, sizeof(perf_info))) {
        snapshot.note = "GetPerformanceInfo failed with error " + std::to_string(GetLastError());
        // GlobalMemoryStatusEx worked, so we still have physical memory data.
        // Commit fields will remain 0 and sensors will report unavailable with note.
    } else {
        // GetPerformanceInfo returns page counts; multiply by page size.
        const std::uint64_t page_size = static_cast<std::uint64_t>(perf_info.PageSize);
        snapshot.commit_total = static_cast<std::uint64_t>(perf_info.CommitTotal) * page_size;
        snapshot.commit_limit = static_cast<std::uint64_t>(perf_info.CommitLimit) * page_size;
        // CommitAvailable = CommitLimit - CommitTotal
        if (snapshot.commit_limit >= snapshot.commit_total) {
            snapshot.commit_available = snapshot.commit_limit - snapshot.commit_total;
        }
    }

    snapshot.valid = true;
    return snapshot;
}

/// Base class for the memory sensors: one API call per snapshot, shared by
/// every memory sensor of the provider.
class MemorySensorBase : public ISensor {
public:
    [[nodiscard]] std::string component_id() const override { return "ram"; }

protected:
    [[nodiscard]] MemorySnapshot snapshot() const {
        std::lock_guard lock(mutex_);
        return query_memory();
    }

    [[nodiscard]] SensorReading unavailable(const SensorKind kind, const std::string& sensor_id,
                                            const std::string& label, const MemorySnapshot& snapshot,
                                            const std::string& source) const {
        return SensorReading::make_unavailable(kind, component_id(), sensor_id, label,
                                               core::Availability::error, snapshot.note, source);
    }

    mutable std::mutex mutex_;
};

class MemoryTotalSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "RAM total"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:total"; }
    [[nodiscard]] std::string source() const override { return "GlobalMemoryStatusEx"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.total_physical), source(),
                                             {}, std::chrono::system_clock::now(), "bytes");
    }
};

class MemoryUsedSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "RAM used"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:used"; }
    [[nodiscard]] std::string source() const override { return "GlobalMemoryStatusEx"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        const std::uint64_t used =
            snapshot.total_physical > snapshot.available_physical
                ? snapshot.total_physical - snapshot.available_physical
                : 0;
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(used), source(), {},
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class MemoryAvailableSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "RAM available"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:available"; }
    [[nodiscard]] std::string source() const override { return "GlobalMemoryStatusEx"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.available_physical), source(),
                                             {}, std::chrono::system_clock::now(), "bytes");
    }
};

class MemoryUtilizationSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_usage; }
    [[nodiscard]] std::string label() const override { return "RAM utilization"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:utilization"; }
    [[nodiscard]] std::string source() const override { return "GlobalMemoryStatusEx"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        if (snapshot.total_physical == 0) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unavailable,
                                                   "the total physical memory was reported as 0", source());
        }
        const std::uint64_t used = snapshot.total_physical - snapshot.available_physical;
        const double percent =
            100.0 * static_cast<double>(used) / static_cast<double>(snapshot.total_physical);
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(), percent,
                                             source());
    }
};

class SystemCommitTotalSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "System commit total"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:commit_total"; }
    [[nodiscard]] std::string source() const override { return "GetPerformanceInfo"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        if (snapshot.commit_total == 0) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unavailable,
                                                   "system commit total not available (GetPerformanceInfo failed or returned 0)",
                                                   source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.commit_total), source(),
                                             "system-wide committed virtual memory (GetPerformanceInfo)",
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class SystemCommitLimitSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "System commit limit"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:commit_limit"; }
    [[nodiscard]] std::string source() const override { return "GetPerformanceInfo"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        if (snapshot.commit_limit == 0) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unavailable,
                                                   "system commit limit not available (GetPerformanceInfo failed or returned 0)",
                                                   source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.commit_limit), source(),
                                             "system-wide commit limit = physical RAM + page file (GetPerformanceInfo)",
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class SystemCommitAvailableSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "System commit available"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:commit_available"; }
    [[nodiscard]] std::string source() const override { return "GetPerformanceInfo"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        if (snapshot.commit_limit == 0) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unavailable,
                                                   "system commit limit not available (GetPerformanceInfo failed or returned 0)",
                                                   source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.commit_available), source(),
                                             "system-wide available commit space = commit limit - commit total (GetPerformanceInfo)",
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class SystemCommitUtilizationSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_usage; }
    [[nodiscard]] std::string label() const override { return "System commit utilization"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:commit_utilization"; }
    [[nodiscard]] std::string source() const override { return "GetPerformanceInfo"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        if (snapshot.commit_limit == 0) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unavailable,
                                                   "system commit limit not available (GetPerformanceInfo failed or returned 0)",
                                                   source());
        }
        const double percent =
            100.0 * static_cast<double>(snapshot.commit_total) / static_cast<double>(snapshot.commit_limit);
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(), percent,
                                             source(),
                                             "system-wide commit utilization = commit total / commit limit");
    }
};

class ProcessVirtualTotalSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "Process virtual address space total"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:process_virtual_total"; }
    [[nodiscard]] std::string source() const override { return "GlobalMemoryStatusEx"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.process_virtual_total), source(),
                                             "user-mode virtual address space of THIS process (GlobalMemoryStatusEx ullTotalVirtual)",
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class ProcessVirtualAvailableSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "Process virtual address space available"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:process_virtual_available"; }
    [[nodiscard]] std::string source() const override { return "GlobalMemoryStatusEx"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.process_virtual_available), source(),
                                             "user-mode virtual address space available in THIS process (GlobalMemoryStatusEx ullAvailVirtual)",
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class ProcessVirtualUsedSensor final : public MemorySensorBase {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return "Process virtual address space used"; }
    [[nodiscard]] std::string sensor_id() const override { return "ram:process_virtual_used"; }
    [[nodiscard]] std::string source() const override { return "GlobalMemoryStatusEx"; }

    [[nodiscard]] SensorReading read() const override {
        const MemorySnapshot snapshot = this->snapshot();
        if (!snapshot.valid) {
            return unavailable(kind(), sensor_id(), label(), snapshot, source());
        }
        const std::uint64_t used = snapshot.process_virtual_total > snapshot.process_virtual_available
                                       ? snapshot.process_virtual_total - snapshot.process_virtual_available
                                       : 0;
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(used), source(),
                                             "user-mode virtual address space used by THIS process = total - available",
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class WindowsMemoryProvider final : public IMonitoringProvider {
public:
    [[nodiscard]] std::string name() const noexcept override { return "windows-memory"; }
    [[nodiscard]] bool is_available() const noexcept override { return true; }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::HardwareInventory&) override {
        std::vector<std::unique_ptr<ISensor>> sensors;
        sensors.reserve(11);
        // Physical memory
        sensors.push_back(std::make_unique<MemoryTotalSensor>());
        sensors.push_back(std::make_unique<MemoryUsedSensor>());
        sensors.push_back(std::make_unique<MemoryAvailableSensor>());
        sensors.push_back(std::make_unique<MemoryUtilizationSensor>());
        // System commit (GetPerformanceInfo)
        sensors.push_back(std::make_unique<SystemCommitTotalSensor>());
        sensors.push_back(std::make_unique<SystemCommitLimitSensor>());
        sensors.push_back(std::make_unique<SystemCommitAvailableSensor>());
        sensors.push_back(std::make_unique<SystemCommitUtilizationSensor>());
        // Process virtual address space (GlobalMemoryStatusEx) — clearly labeled
        sensors.push_back(std::make_unique<ProcessVirtualTotalSensor>());
        sensors.push_back(std::make_unique<ProcessVirtualAvailableSensor>());
        sensors.push_back(std::make_unique<ProcessVirtualUsedSensor>());
        return sensors;
    }
};

}  // namespace

std::unique_ptr<IMonitoringProvider> create_windows_memory_provider() {
    return std::make_unique<WindowsMemoryProvider>();
}

}  // namespace autooc::monitoring