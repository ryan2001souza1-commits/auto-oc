// AutoOC — monitoring engine (read-only).
#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <vector>

#include "autooc/monitoring/history.hpp"
#include "autooc/monitoring/monitor.hpp"
#include "autooc/monitoring/sensor.hpp"

namespace autooc::monitoring {

/// Configuration for the monitoring engine.
struct EngineConfig {
    /// Minimum interval between samples (clamped to [100ms, 60s]).
    std::chrono::milliseconds interval_ms = std::chrono::milliseconds(1000);
    /// Maximum number of samples to keep in history per sensor (0 = unlimited).
    std::size_t max_history_size = 600;
    /// Whether to collect GPU sensors (requires vendor libraries).
    bool enable_gpu = true;
    /// Whether to collect per-core CPU utilization.
    bool enable_per_core_cpu = false;
    /// Readings older than this are reported as `stale` instead of being
    /// presented as current values. 0 = derive from the interval
    /// (3 intervals, at least 3 seconds).
    std::chrono::milliseconds stale_after{0};
};

/// Monitoring engine — manages periodic sensor collection in a background thread.
class MonitoringEngine {
public:
    explicit MonitoringEngine(const EngineConfig& config = {});

    /// Builds an engine on top of an explicit monitor (used by tests and
    /// by embedders that provide their own sensor set).
    MonitoringEngine(const EngineConfig& config, std::unique_ptr<IMonitor> monitor);

    ~MonitoringEngine();

    MonitoringEngine(const MonitoringEngine&) = delete;
    MonitoringEngine& operator=(const MonitoringEngine&) = delete;
    MonitoringEngine(MonitoringEngine&&) = delete;
    MonitoringEngine& operator=(MonitoringEngine&&) = delete;

    /// Start the background collection thread.
    /// Returns false if already running.
    bool start();

    /// Stop the background collection thread.
    /// Blocks until the thread exits.
    void stop();

    /// Check if the engine is currently running.
    [[nodiscard]] bool is_running() const noexcept;

    /// Reads every sensor once (live read, bypassing the collector thread).
    [[nodiscard]] std::vector<SensorReading> read_all() const;

    /// Last collected snapshot. Readings that are older than the stale
    /// threshold are returned with the `stale` state and without value.
    [[nodiscard]] std::vector<SensorReading> latest_snapshot() const;

    /// Performs one collection synchronously and returns the readings.
    [[nodiscard]] std::vector<SensorReading> collect_now();

    /// Get history for a specific sensor.
    [[nodiscard]] std::optional<std::reference_wrapper<const SensorHistory>>
    get_history(const std::string& sensor_id) const;

    /// Get all sensor IDs currently being monitored.
    [[nodiscard]] std::vector<std::string> sensor_ids() const;

    /// Get the configuration.
    [[nodiscard]] const EngineConfig& config() const noexcept { return config_; }

    /// Number of completed collections (used by tests and diagnostics).
    [[nodiscard]] std::size_t collection_count() const noexcept;

    /// Register a callback for new readings (called from collector thread).
    /// The callback must be thread-safe and non-blocking.
    using ReadingCallback = std::function<void(const std::vector<SensorReading>&)>;
    void set_callback(ReadingCallback callback);

private:
    void collector_loop(std::stop_token token);
    void ensure_sensors();
    [[nodiscard]] std::vector<SensorReading> collect_once();
    [[nodiscard]] std::chrono::milliseconds effective_stale_after() const noexcept;

    EngineConfig config_;
    std::unique_ptr<IMonitor> monitor_;
    std::vector<std::unique_ptr<ISensor>> cached_sensors_;
    mutable std::mutex sensors_mutex_;
    mutable std::shared_mutex histories_mutex_;
    std::unordered_map<std::string, std::unique_ptr<SensorHistory>> histories_;
    mutable std::shared_mutex snapshot_mutex_;
    std::vector<SensorReading> last_snapshot_;
    std::jthread collector_thread_;
    std::atomic<bool> running_{false};
    std::atomic<std::size_t> collection_count_{0};
    ReadingCallback callback_;
};

/// Factory function to create the default monitoring engine.
[[nodiscard]] std::unique_ptr<MonitoringEngine> create_monitoring_engine(
    const EngineConfig& config = {});

}  // namespace autooc::monitoring
