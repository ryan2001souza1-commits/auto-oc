// AutoOC — vendor independent GPU monitoring through the Windows
// performance counters (read-only).
//
// The Windows performance counters expose, for every WDDM adapter:
//   * "\GPU Engine(*)\Utilization Percentage"        -> engine utilization
//   * "\GPU Adapter Memory(*)\Dedicated Usage"        -> dedicated VRAM in use
//   * "\GPU Adapter Memory(*)\Shared Usage"           -> shared system memory in use
//
// They work for NVIDIA, AMD and Intel adapters (and therefore also for
// integrated GPUs), which makes them the fallback when no vendor library
// is installed. The instance name carries the adapter LUID, so the values
// can be attributed to the DXGI adapter exactly.
//
// The provider only *reads* counters: it never changes driver settings.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <pdh.h>
#include <pdhmsg.h>

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cwctype>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "windows_debug.hpp"
#include "windows_providers.hpp"

namespace autooc::monitoring {
namespace {

constexpr std::uint64_t kMaxPlausibleMemoryBytes = 1024ull * 1024ull * 1024ull * 1024ull;  // 1 TiB

/// Optional diagnostic trace (enabled with AUTOOC_GPU_DEBUG=1).
void gpu_debug(const std::string& text) {
    platform::debug_trace("gpu-debug", text);
}

/// Collects the Windows GPU performance counters.
class PdhGpuCounters {
public:
    struct AdapterData {
        double utilization = 0.0;
        bool has_utilization = false;
        std::uint64_t dedicated_usage = 0;
        bool has_dedicated = false;
        std::uint64_t shared_usage = 0;
        bool has_shared = false;
    };

    /// Opens the counter queries. Returns false (with a reason) when the
    /// counters are not available on this system.
    bool open() {
        std::lock_guard lock(mutex_);
        if (opened_) {
            return query_ != nullptr;
        }
        opened_ = true;

        PDH_STATUS status = PdhOpenQueryW(nullptr, 0, &query_);
        if (status != ERROR_SUCCESS) {
            note_ = "PdhOpenQuery failed with status " + std::to_string(status);
            return false;
        }

        status = PdhAddEnglishCounterW(query_, L"\\GPU Engine(*)\\Utilization Percentage", 0,
                                        &engine_counter_);
        if (status != ERROR_SUCCESS) {
            note_ = "the \"GPU Engine\" performance counter is not available on this system (status " +
                    std::to_string(status) + ")";
            close();
            return false;
        }

        status = PdhAddEnglishCounterW(query_, L"\\GPU Adapter Memory(*)\\Dedicated Usage", 0,
                                        &dedicated_counter_);
        if (status != ERROR_SUCCESS) {
            note_ = "the \"GPU Adapter Memory\" performance counter is not available on this system (status " +
                    std::to_string(status) + ")";
            close();
            return false;
        }

        status = PdhAddEnglishCounterW(query_, L"\\GPU Adapter Memory(*)\\Shared Usage", 0,
                                        &shared_counter_);
        if (status != ERROR_SUCCESS) {
            note_ = "the \"GPU Adapter Memory\" performance counter is not available on this system (status " +
                    std::to_string(status) + ")";
            close();
            return false;
        }

        return true;
    }

    [[nodiscard]] const std::string& note() const noexcept { return note_; }

    /// Collects a new sample and returns the values per adapter LUID.
    ///
    /// The sample is cached for a short period so that all sensors of one
    /// collection round share the same counter snapshot.
    [[nodiscard]] std::map<std::uint64_t, AdapterData> sample() {
        std::lock_guard lock(mutex_);
        if (query_ == nullptr) {
            return {};
        }

        const auto now = std::chrono::steady_clock::now();
        if (has_cached_sample_ && (now - cached_at_) < std::chrono::milliseconds(100)) {
            return cached_sample_;
        }

        std::map<std::uint64_t, AdapterData> result;

        PdhCollectQueryData(query_);
        ++collect_count_;
        gpu_debug("collect #" + std::to_string(collect_count_));
        if (collect_count_ < 2) {
            // The first collection has no predecessor: rate based counters
            // are not valid yet.
            cached_sample_ = result;
            cached_at_ = now;
            has_cached_sample_ = true;
            return result;
        }

        // Utilization: the counters are reported per engine and per process.
        // The adapter utilization is the busiest engine type (the same
        // definition the Windows task manager uses).
        std::map<std::uint64_t, std::map<std::wstring, double>> engines;
        read_counter_array(engine_counter_, [&](const std::wstring& instance, const double value) {
            std::uint64_t luid = 0;
            if (!parse_luid(instance, luid)) {
                gpu_debug("luid parse failed for instance");
                return;
            }
            if (value < 0.0 || value > 10000.0) {
                gpu_debug("implausible utilization value");
                return;  // implausible raw value: never publish it
            }
            engines[luid][parse_engine_type(instance)] += value;
        });

        for (const auto& [luid, by_engine] : engines) {
            double busiest = 0.0;
            for (const auto& [engine, value] : by_engine) {
                busiest = std::max(busiest, value);
            }
            AdapterData data;
            data.utilization = std::clamp(busiest, 0.0, 100.0);
            data.has_utilization = true;
            result[luid] = data;
            gpu_debug("adapter luid 0x" + std::to_string(luid) + " utilization " +
                      std::to_string(data.utilization));
        }

        read_counter_array(dedicated_counter_, [&](const std::wstring& instance, const double value) {
            std::uint64_t luid = 0;
            if (!parse_luid(instance, luid)) {
                return;
            }
            if (value < 0.0 || value > static_cast<double>(kMaxPlausibleMemoryBytes)) {
                return;
            }
            AdapterData& data = result[luid];
            data.dedicated_usage = static_cast<std::uint64_t>(value);
            data.has_dedicated = true;
        });

        read_counter_array(shared_counter_, [&](const std::wstring& instance, const double value) {
            std::uint64_t luid = 0;
            if (!parse_luid(instance, luid)) {
                return;
            }
            if (value < 0.0 || value > static_cast<double>(kMaxPlausibleMemoryBytes)) {
                return;
            }
            AdapterData& data = result[luid];
            data.shared_usage = static_cast<std::uint64_t>(value);
            data.has_shared = true;
        });

        cached_sample_ = result;
        cached_at_ = now;
        has_cached_sample_ = true;
        return result;
    }

private:
    void close() {
        if (query_ != nullptr) {
            PdhCloseQuery(query_);
            query_ = nullptr;
        }
        engine_counter_ = nullptr;
        dedicated_counter_ = nullptr;
        shared_counter_ = nullptr;
    }

    void read_counter_array(PDH_HCOUNTER counter, const std::function<void(const std::wstring&, double)>& fn) {
        if (counter == nullptr) {
            return;
        }
        DWORD buffer_size = 0;
        DWORD item_count = 0;
        PDH_STATUS status =
            PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &buffer_size, &item_count, nullptr);
        if (status != PDH_MORE_DATA || buffer_size == 0) {
            return;
        }

        const std::size_t words = (static_cast<std::size_t>(buffer_size) + sizeof(std::uint64_t) - 1) /
                                  sizeof(std::uint64_t);
        std::vector<std::uint64_t> buffer(words, 0);

        status = PdhGetFormattedCounterArrayW(counter, PDH_FMT_DOUBLE, &buffer_size, &item_count,
                                               reinterpret_cast<PPDH_FMT_COUNTERVALUE_ITEM_W>(buffer.data()));
        if (status != ERROR_SUCCESS) {
            return;
        }

        const auto* items = reinterpret_cast<const PDH_FMT_COUNTERVALUE_ITEM_W*>(buffer.data());
        gpu_debug("counter items: " + std::to_string(item_count));
        for (DWORD i = 0; i < item_count; ++i) {
            if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA &&
                items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) {
                continue;
            }
            if (items[i].szName == nullptr) {
                continue;
            }
            fn(std::wstring(items[i].szName), items[i].FmtValue.doubleValue);
        }
    }

    /// Parses "luid_0x00000000_0x0000ABCD" from a counter instance name.
    ///
    /// The Windows instance name repeats the "0x" prefix on both halves of
    /// the LUID ("luid_0x00000000_0x0000A397").
    static bool parse_luid(const std::wstring& instance, std::uint64_t& luid) {
        static const std::wstring marker = L"luid_0x";
        const std::size_t pos = instance.find(marker);
        if (pos == std::wstring::npos) {
            gpu_debug("marker not found");
            return false;
        }
        std::size_t cursor = pos + marker.size();
        std::uint64_t high = 0;
        std::uint64_t low = 0;
        if (!parse_hex(instance, cursor, high) || cursor >= instance.size() || instance[cursor] != L'_') {
            gpu_debug("high part parse failed");
            return false;
        }
        ++cursor;
        if (cursor + 1 < instance.size() && instance[cursor] == L'0' &&
            (instance[cursor + 1] == L'x' || instance[cursor + 1] == L'X')) {
            cursor += 2;  // skip the "0x" prefix of the second half
        }
        if (!parse_hex(instance, cursor, low)) {
            std::string narrow;
            for (const wchar_t c : instance) {
                narrow.push_back(c < 128 ? static_cast<char>(c) : '?');
            }
            gpu_debug("low part parse failed for '" + narrow + "'");
            return false;
        }
        luid = (high << 32) | (low & 0xFFFFFFFFull);
        return true;
    }

    static bool parse_hex(const std::wstring& text, std::size_t& cursor, std::uint64_t& value) {
        value = 0;
        int digits = 0;
        while (cursor < text.size() && digits < 16) {
            const wchar_t c = text[cursor];
            std::uint64_t digit = 0;
            if (c >= L'0' && c <= L'9') {
                digit = static_cast<std::uint64_t>(c - L'0');
            } else if (c >= L'a' && c <= L'f') {
                digit = static_cast<std::uint64_t>(c - L'a') + 10;
            } else if (c >= L'A' && c <= L'F') {
                digit = static_cast<std::uint64_t>(c - L'A') + 10;
            } else {
                break;
            }
            value = (value << 4) | digit;
            ++cursor;
            ++digits;
        }
        return digits == 8;
    }

    static std::wstring parse_engine_type(const std::wstring& instance) {
        static const std::wstring marker = L"engtype_";
        const std::size_t pos = instance.find(marker);
        if (pos == std::wstring::npos) {
            return L"unknown";
        }
        std::size_t cursor = pos + marker.size();
        std::wstring type;
        while (cursor < instance.size() && instance[cursor] != L'_') {
            type.push_back(instance[cursor]);
            ++cursor;
        }
        return type;
    }

    std::mutex mutex_;
    PDH_HQUERY query_ = nullptr;
    PDH_HCOUNTER engine_counter_ = nullptr;
    PDH_HCOUNTER dedicated_counter_ = nullptr;
    PDH_HCOUNTER shared_counter_ = nullptr;
    bool opened_ = false;
    unsigned int collect_count_ = 0;
    std::string note_{};
    std::map<std::uint64_t, AdapterData> cached_sample_{};
    std::chrono::steady_clock::time_point cached_at_{};
    bool has_cached_sample_ = false;
};

// ============================================================
// Sensors
// ============================================================

class GpuPerformanceSensorBase : public ISensor {
public:
    GpuPerformanceSensorBase(std::shared_ptr<PdhGpuCounters> counters, const std::string& component_id,
                             SensorKind kind, std::string label)
        : counters_(std::move(counters)), component_id_(component_id), kind_(kind),
          label_(std::move(label)) {}

    [[nodiscard]] SensorKind kind() const noexcept override { return kind_; }
    [[nodiscard]] std::string label() const override { return label_; }
    [[nodiscard]] std::string component_id() const override { return component_id_; }
    [[nodiscard]] std::string source() const override { return source_; }

protected:
    [[nodiscard]] std::optional<PdhGpuCounters::AdapterData> adapter_data() const {
        const auto samples = counters_->sample();
        auto it = samples.find(luid_);
        if (it != samples.end()) {
            return it->second;
        }
        // The LUID is published as "luid_0x<high>_<low>"; some counter
        // providers use the opposite order, so the mirrored LUID is tried
        // before giving up.
        const std::uint64_t mirrored = ((luid_ & 0xFFFFFFFFull) << 32) | (luid_ >> 32);
        it = samples.find(mirrored);
        if (it != samples.end()) {
            return it->second;
        }
        return std::nullopt;
    }

    std::shared_ptr<PdhGpuCounters> counters_;
    std::string component_id_{};
    SensorKind kind_{};
    std::string label_{};
    std::string source_{"Windows PDH (GPU performance counters)"};
    std::uint64_t luid_ = 0;
    std::uint64_t dedicated_budget_ = 0;
    std::uint64_t shared_budget_ = 0;
};

class GpuUtilizationSensor final : public GpuPerformanceSensorBase {
public:
    GpuUtilizationSensor(std::shared_ptr<PdhGpuCounters> counters, const std::string& component_id,
                         std::uint64_t luid)
        : GpuPerformanceSensorBase(std::move(counters), component_id, SensorKind::utilization,
                                   "GPU utilization (Windows counters)") {
        luid_ = luid;
    }

    [[nodiscard]] std::string sensor_id() const override { return component_id_ + ":utilization"; }

    [[nodiscard]] SensorReading read() const override {
        const auto data = adapter_data();
        if (!data.has_value()) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                "the Windows GPU performance counters did not report this adapter yet (the counters "
                "need two samples and at least one process using the GPU)",
                source());
        }
        if (!data->has_utilization) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                "the Windows GPU performance counters did not report a utilization value for this adapter",
                source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             data->utilization, source());
    }
};

class GpuDedicatedMemorySensor final : public GpuPerformanceSensorBase {
public:
    GpuDedicatedMemorySensor(std::shared_ptr<PdhGpuCounters> counters, const std::string& component_id,
                              std::uint64_t luid, std::uint64_t dedicated_budget)
        : GpuPerformanceSensorBase(std::move(counters), component_id, SensorKind::memory_size,
                                   "GPU dedicated memory used") {
        luid_ = luid;
        dedicated_budget_ = dedicated_budget;
    }

    [[nodiscard]] std::string sensor_id() const override { return component_id_ + ":memory_used"; }

    [[nodiscard]] SensorReading read() const override {
        const auto data = adapter_data();
        if (!data.has_value() || !data->has_dedicated) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                "the Windows GPU performance counters did not report the dedicated memory usage of "
                "this adapter",
                source());
        }
        if (dedicated_budget_ > 0 && data->dedicated_usage > dedicated_budget_) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::error,
                "the reported dedicated memory usage is larger than the detected video memory budget; "
                "the value is not published",
                source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(data->dedicated_usage), source(), {},
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class GpuSharedMemorySensor final : public GpuPerformanceSensorBase {
public:
    GpuSharedMemorySensor(std::shared_ptr<PdhGpuCounters> counters, const std::string& component_id,
                          std::uint64_t luid, std::uint64_t shared_budget)
        : GpuPerformanceSensorBase(std::move(counters), component_id, SensorKind::memory_size,
                                   "GPU shared memory used") {
        luid_ = luid;
        shared_budget_ = shared_budget;
    }

    [[nodiscard]] std::string sensor_id() const override { return component_id_ + ":shared_memory_used"; }

    [[nodiscard]] SensorReading read() const override {
        const auto data = adapter_data();
        if (!data.has_value() || !data->has_shared) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::unavailable,
                "the Windows GPU performance counters did not report the shared memory usage of this "
                "adapter",
                source());
        }
        if (shared_budget_ > 0 && data->shared_usage > shared_budget_) {
            return SensorReading::make_unavailable(
                kind(), component_id(), sensor_id(), label(), core::Availability::error,
                "the reported shared memory usage is larger than the detected shared memory budget; "
                "the value is not published",
                source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(data->shared_usage), source(), {},
                                             std::chrono::system_clock::now(), "bytes");
    }
};

/// Static adapter memory budget detected through DXGI.
///
/// These are *not* live measurements: they describe the memory the adapter
/// may use (dedicated VRAM vs. shared system memory) and are the reference
/// used to tell dedicated and shared memory apart.
class GpuMemoryBudgetSensor final : public ISensor {
public:
    GpuMemoryBudgetSensor(std::string component_id, std::string label, std::string sensor_suffix,
                          std::uint64_t bytes, bool shared)
        : component_id_(std::move(component_id)), label_(std::move(label)),
          sensor_id_(component_id_ + ":" + sensor_suffix), bytes_(bytes), shared_(shared) {}

    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::memory_size; }
    [[nodiscard]] std::string label() const override { return label_; }
    [[nodiscard]] std::string component_id() const override { return component_id_; }
    [[nodiscard]] std::string sensor_id() const override { return sensor_id_; }
    [[nodiscard]] std::string source() const override { return "DXGI"; }

    [[nodiscard]] SensorReading read() const override {
        return SensorReading::make_available(
            kind(), component_id_, sensor_id_, label_, static_cast<double>(bytes_), source(),
            shared_ ? "shared system memory budget of the adapter (not a live measurement)"
                    : "dedicated video memory budget of the adapter (not a live measurement)",
            std::chrono::system_clock::now(), "bytes");
    }

private:
    std::string component_id_{};
    std::string label_{};
    std::string sensor_id_{};
    std::uint64_t bytes_ = 0;
    bool shared_ = false;
};

// ============================================================
// Provider
// ============================================================

class WindowsGpuPerformanceProvider final : public IMonitoringProvider {
public:
    WindowsGpuPerformanceProvider() : counters_(std::make_shared<PdhGpuCounters>()) {
        available_ = counters_->open();
    }

    [[nodiscard]] std::string name() const noexcept override { return "windows-gpu-performance"; }

    [[nodiscard]] bool is_available() const noexcept override { return available_; }

    [[nodiscard]] const std::string& note() const noexcept { return counters_->note(); }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::HardwareInventory& inventory) override {
        std::vector<std::unique_ptr<ISensor>> sensors;
        if (!is_available()) {
            return sensors;
        }

        for (std::size_t index = 0; index < inventory.gpus.size(); ++index) {
            const hardware::GpuInfo& gpu = inventory.gpus[index];
            if (gpu.software_adapter || gpu.remote_adapter) {
                continue;  // the Microsoft Basic Render Driver is not a physical GPU
            }
            const std::string component = "gpu:" + std::to_string(index);

            sensors.push_back(std::make_unique<GpuUtilizationSensor>(counters_, component,
                                                                     gpu.adapter_luid));
            sensors.push_back(std::make_unique<GpuDedicatedMemorySensor>(
                counters_, component, gpu.adapter_luid, gpu.dedicated_video_memory_bytes));
            sensors.push_back(std::make_unique<GpuSharedMemorySensor>(
                counters_, component, gpu.adapter_luid, gpu.shared_memory_bytes));
            sensors.push_back(std::make_unique<GpuMemoryBudgetSensor>(
                component, "GPU dedicated memory budget", "memory_total",
                gpu.dedicated_video_memory_bytes, false));
            sensors.push_back(std::make_unique<GpuMemoryBudgetSensor>(
                component, "GPU shared memory budget", "shared_memory_total", gpu.shared_memory_bytes,
                true));
        }
        return sensors;
    }

private:
    std::shared_ptr<PdhGpuCounters> counters_{};
    bool available_ = false;
};

}  // namespace

std::unique_ptr<IMonitoringProvider> create_windows_gpu_performance_provider() {
    return std::make_unique<WindowsGpuPerformanceProvider>();
}

}  // namespace autooc::monitoring
