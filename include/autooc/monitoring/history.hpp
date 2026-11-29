// AutoOC — sensor reading history (read-only).
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <shared_mutex>
#include <string>
#include <vector>

#include "autooc/monitoring/sensor.hpp"

namespace autooc::monitoring {

/// A single sensor's reading history (thread-safe ring buffer).
class SensorHistory {
public:
    /// `max_size == 0` means "unlimited" (kept for explicit opt-in only).
    explicit SensorHistory(std::size_t max_size = 600);
    ~SensorHistory() = default;

    SensorHistory(const SensorHistory&) = delete;
    SensorHistory& operator=(const SensorHistory&) = delete;
    SensorHistory(SensorHistory&&) = delete;
    SensorHistory& operator=(SensorHistory&&) = delete;

    /// Add a new reading to the history (oldest sample is overwritten when
    /// the ring buffer is full).
    void push(const SensorReading& reading);

    /// Get all readings (newest first).
    [[nodiscard]] std::vector<SensorReading> get_all() const;

    /// Get the latest reading.
    [[nodiscard]] std::optional<SensorReading> latest() const;

    /// Get readings within a time range (newest first).
    [[nodiscard]] std::vector<SensorReading> get_range(
        std::chrono::system_clock::time_point from,
        std::chrono::system_clock::time_point to) const;

    /// Clear history.
    void clear();

    /// Current number of samples.
    [[nodiscard]] std::size_t size() const noexcept;

    /// Maximum capacity.
    [[nodiscard]] std::size_t capacity() const noexcept;

private:
    mutable std::shared_mutex mutex_;
    std::vector<SensorReading> buffer_;
    std::size_t max_size_;
    std::size_t head_ = 0;
    bool full_ = false;
};

}  // namespace autooc::monitoring
