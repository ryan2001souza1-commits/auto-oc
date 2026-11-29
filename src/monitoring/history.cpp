// AutoOC — sensor history ring buffer (read-only).
#include "autooc/monitoring/history.hpp"

#include <algorithm>

namespace autooc::monitoring {

SensorHistory::SensorHistory(const std::size_t max_size)
    : max_size_(max_size == 0 ? SIZE_MAX : max_size) {
    buffer_.reserve(std::min(max_size_, static_cast<std::size_t>(1024)));
}

void SensorHistory::push(const SensorReading& reading) {
    std::unique_lock lock(mutex_);
    if (buffer_.size() < max_size_) {
        buffer_.push_back(reading);
        if (buffer_.size() == max_size_) {
            full_ = true;
        }
        return;
    }
    buffer_[head_] = reading;
    head_ = (head_ + 1) % max_size_;
}

std::vector<SensorReading> SensorHistory::get_all() const {
    std::shared_lock lock(mutex_);
    std::vector<SensorReading> result;
    result.reserve(buffer_.size());

    if (!full_) {
        // Buffer not wrapped yet, return in reverse order (newest first)
        for (auto it = buffer_.rbegin(); it != buffer_.rend(); ++it) {
            result.push_back(*it);
        }
    } else {
        // Buffer wrapped, start from head_ (oldest) and go backwards
        std::size_t idx = head_;
        for (std::size_t i = 0; i < buffer_.size(); ++i) {
            if (idx == 0) idx = buffer_.size();
            --idx;
            result.push_back(buffer_[idx]);
        }
    }
    return result;
}

std::optional<SensorReading> SensorHistory::latest() const {
    std::shared_lock lock(mutex_);
    if (buffer_.empty()) return std::nullopt;

    if (!full_) {
        return buffer_.back();
    }
    const std::size_t idx = (head_ == 0) ? buffer_.size() - 1 : head_ - 1;
    return buffer_[idx];
}

std::vector<SensorReading> SensorHistory::get_range(
    const std::chrono::system_clock::time_point from,
    const std::chrono::system_clock::time_point to) const {
    std::shared_lock lock(mutex_);
    std::vector<SensorReading> result;
    if (buffer_.empty()) return result;

    const auto add_if_in_range = [&](const SensorReading& r) {
        if (r.timestamp >= from && r.timestamp <= to) {
            result.push_back(r);
        }
    };

    if (!full_) {
        for (auto it = buffer_.rbegin(); it != buffer_.rend(); ++it) {
            add_if_in_range(*it);
        }
    } else {
        std::size_t idx = head_;
        for (std::size_t i = 0; i < buffer_.size(); ++i) {
            if (idx == 0) idx = buffer_.size();
            --idx;
            add_if_in_range(buffer_[idx]);
        }
    }
    return result;
}

void SensorHistory::clear() {
    std::unique_lock lock(mutex_);
    buffer_.clear();
    head_ = 0;
    full_ = false;
}

std::size_t SensorHistory::size() const noexcept {
    std::shared_lock lock(mutex_);
    return buffer_.size();
}

std::size_t SensorHistory::capacity() const noexcept {
    return max_size_;
}

}  // namespace autooc::monitoring
