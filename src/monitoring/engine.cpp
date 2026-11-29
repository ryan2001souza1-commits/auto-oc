// AutoOC — monitoring engine implementation.
#include "autooc/monitoring/engine.hpp"

#include <algorithm>
#include <condition_variable>
#include <exception>
#include <stop_token>
#include <thread>
#include <utility>

namespace autooc::monitoring {

namespace {

constexpr std::chrono::milliseconds kMinInterval{100};
constexpr std::chrono::milliseconds kMaxInterval{60000};

}  // namespace

// ============================================================
// MonitoringEngine
// ============================================================

MonitoringEngine::MonitoringEngine(const EngineConfig& config)
    : MonitoringEngine(config, create_default_monitor()) {}

MonitoringEngine::MonitoringEngine(const EngineConfig& config, std::unique_ptr<IMonitor> monitor)
    : config_(config), monitor_(std::move(monitor)) {
    // Clamp interval to valid range: never collect excessively frequent.
    if (config_.interval_ms < kMinInterval) {
        config_.interval_ms = kMinInterval;
    }
    if (config_.interval_ms > kMaxInterval) {
        config_.interval_ms = kMaxInterval;
    }
}

MonitoringEngine::~MonitoringEngine() {
    stop();
}

bool MonitoringEngine::start() {
    bool expected = false;
    if (!running_.compare_exchange_strong(expected, true)) {
        return false;  // already running
    }

    ensure_sensors();

    collector_thread_ = std::jthread([this](std::stop_token token) {
        collector_loop(std::move(token));
    });

    return true;
}

void MonitoringEngine::stop() {
    if (!running_.exchange(false)) {
        // The thread may still exist when start() was never called; make
        // sure a previously created thread is joined exactly once.
        if (collector_thread_.joinable()) {
            collector_thread_.request_stop();
            collector_thread_.join();
        }
        return;
    }

    if (collector_thread_.joinable()) {
        collector_thread_.request_stop();
        collector_thread_.join();
    }
}

bool MonitoringEngine::is_running() const noexcept {
    return running_.load();
}

std::vector<SensorReading> MonitoringEngine::read_all() const {
    std::vector<SensorReading> readings;
    std::lock_guard lock(sensors_mutex_);
    readings.reserve(cached_sensors_.size());
    for (const auto& sensor : cached_sensors_) {
        if (!sensor) {
            continue;
        }
        try {
            readings.push_back(sensor->read());
        } catch (...) {
            // A sensor that throws must not break the whole snapshot.
            readings.push_back(SensorReading::make_unavailable(
                sensor->kind(), sensor->component_id(), sensor->sensor_id(), sensor->label(),
                core::Availability::error, "sensor threw an exception while reading", "unknown"));
        }
    }
    return readings;
}

std::vector<SensorReading> MonitoringEngine::latest_snapshot() const {
    std::vector<SensorReading> snapshot;
    {
        std::shared_lock lock(snapshot_mutex_);
        snapshot = last_snapshot_;
    }
    if (snapshot.empty()) {
        return snapshot;
    }

    const std::chrono::milliseconds stale_after = effective_stale_after();
    const auto now = std::chrono::system_clock::now();
    for (SensorReading& reading : snapshot) {
        if (reading.is_available() && is_stale(reading.timestamp, now, stale_after)) {
            const auto age = std::chrono::duration_cast<std::chrono::milliseconds>(now - reading.timestamp);
            reading = SensorReading::make_stale(
                reading, "last successful reading is " + std::to_string(age.count()) + " ms old");
        }
    }
    return snapshot;
}

std::vector<SensorReading> MonitoringEngine::collect_now() {
    ensure_sensors();
    return collect_once();
}

std::optional<std::reference_wrapper<const SensorHistory>>
MonitoringEngine::get_history(const std::string& sensor_id) const {
    std::shared_lock lock(histories_mutex_);
    auto it = histories_.find(sensor_id);
    if (it != histories_.end()) {
        return std::cref(*it->second);
    }
    return std::nullopt;
}

std::vector<std::string> MonitoringEngine::sensor_ids() const {
    std::shared_lock lock(histories_mutex_);
    std::vector<std::string> ids;
    ids.reserve(histories_.size());
    for (const auto& [id, _] : histories_) {
        ids.push_back(id);
    }
    return ids;
}

std::size_t MonitoringEngine::collection_count() const noexcept {
    return collection_count_.load();
}

void MonitoringEngine::set_callback(ReadingCallback callback) {
    std::lock_guard lock(sensors_mutex_);
    callback_ = std::move(callback);
}

void MonitoringEngine::ensure_sensors() {
    std::lock_guard lock(sensors_mutex_);
    if (!cached_sensors_.empty() || !monitor_) {
        return;
    }

    std::vector<std::unique_ptr<ISensor>> sensors = monitor_->sensors();
    cached_sensors_.clear();
    cached_sensors_.reserve(sensors.size());

    for (auto& sensor : sensors) {
        if (!sensor) {
            continue;
        }
        // The configuration decides which optional sensor groups are
        // collected; disabled groups are not even instantiated.
        if (!config_.enable_gpu && sensor->component_id().rfind("gpu:", 0) == 0) {
            continue;
        }
        if (!config_.enable_per_core_cpu && sensor->sensor_id().find(":core:") != std::string::npos) {
            continue;
        }
        cached_sensors_.push_back(std::move(sensor));
    }

    std::unique_lock history_lock(histories_mutex_);
    for (const auto& sensor : cached_sensors_) {
        const std::string sid = sensor->sensor_id();
        if (sid.empty()) {
            continue;
        }
        if (histories_.find(sid) == histories_.end()) {
            histories_[sid] = std::make_unique<SensorHistory>(config_.max_history_size);
        }
    }
}

std::chrono::milliseconds MonitoringEngine::effective_stale_after() const noexcept {
    if (config_.stale_after > std::chrono::milliseconds::zero()) {
        return config_.stale_after;
    }
    const auto derived = config_.interval_ms * 3;
    return std::max(derived, std::chrono::milliseconds(3000));
}

void MonitoringEngine::collector_loop(std::stop_token token) {
    using clock = std::chrono::steady_clock;

    // A condition variable allows an immediate wake-up when the stop is
    // requested instead of waiting for the next tick.
    std::mutex wait_mutex;
    std::condition_variable_any wait_cv;
    std::stop_callback stop_callback(token, [&wait_cv] { wait_cv.notify_all(); });

    auto next_deadline = clock::now();
    while (!token.stop_requested() && running_.load()) {
        (void)collect_once();

        next_deadline += config_.interval_ms;
        const auto now = clock::now();
        if (next_deadline < now) {
            // The collection took longer than the interval: skip the missed
            // slots instead of bursting (never collect excessively fast).
            next_deadline = now + config_.interval_ms;
        }

        std::unique_lock lock(wait_mutex);
        wait_cv.wait_until(lock, next_deadline, [&token] { return token.stop_requested(); });
    }
}

std::vector<SensorReading> MonitoringEngine::collect_once() {
    std::vector<const ISensor*> sensors;
    {
        std::lock_guard lock(sensors_mutex_);
        sensors.reserve(cached_sensors_.size());
        for (const auto& sensor : cached_sensors_) {
            if (sensor) {
                sensors.push_back(sensor.get());
            }
        }
    }
    if (sensors.empty()) {
        return {};
    }

    std::vector<SensorReading> readings;
    readings.reserve(sensors.size());
    for (const ISensor* sensor : sensors) {
        try {
            readings.push_back(sensor->read());
        } catch (...) {
            readings.push_back(SensorReading::make_unavailable(
                sensor->kind(), sensor->component_id(), sensor->sensor_id(), sensor->label(),
                core::Availability::error, "sensor threw an exception while reading", "unknown"));
        }
    }
    if (readings.empty()) {
        return readings;
    }

    // Store in histories.
    {
        std::unique_lock lock(histories_mutex_);
        for (const SensorReading& reading : readings) {
            if (reading.sensor_id.empty()) {
                continue;
            }
            auto it = histories_.find(reading.sensor_id);
            if (it != histories_.end()) {
                it->second->push(reading);
            } else {
                // New sensor discovered (e.g. hot-plugged GPU).
                auto history = std::make_unique<SensorHistory>(config_.max_history_size);
                history->push(reading);
                histories_[reading.sensor_id] = std::move(history);
            }
        }
    }

    {
        std::unique_lock lock(snapshot_mutex_);
        last_snapshot_ = readings;
    }

    collection_count_.fetch_add(1);

    // Invoke callback (outside of every lock: it must not block the
    // collector and must not deadlock with the engine's own locks).
    ReadingCallback callback;
    {
        std::lock_guard lock(sensors_mutex_);
        callback = callback_;
    }
    if (callback) {
        try {
            callback(readings);
        } catch (...) {
            // A faulty observer never stops the collection.
        }
    }

    return readings;
}

std::unique_ptr<MonitoringEngine> create_monitoring_engine(const EngineConfig& config) {
    return std::make_unique<MonitoringEngine>(config);
}

}  // namespace autooc::monitoring
