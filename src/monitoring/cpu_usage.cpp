// AutoOC — portable CPU utilization math implementation.
#include "autooc/monitoring/cpu_usage.hpp"

#include <algorithm>

namespace autooc::monitoring {

const char* to_string(const CpuUsageStatus status) noexcept {
    switch (status) {
        case CpuUsageStatus::ok:
            return "ok";
        case CpuUsageStatus::first_sample:
            return "first_sample";
        case CpuUsageStatus::invalid_interval:
            return "invalid_interval";
        case CpuUsageStatus::inconsistent:
            return "inconsistent";
    }
    return "unknown";
}

CpuUsageResult compute_cpu_utilization(const CpuTimes& previous, const CpuTimes& current) {
    CpuUsageResult result;

    // A counter that moved backwards means the counter was reset (or the
    // samples come from different boots). Never guess a value in that case.
    if (current.idle < previous.idle || current.kernel < previous.kernel || current.user < previous.user) {
        result.status = CpuUsageStatus::inconsistent;
        result.note = "CPU time counters moved backwards (counter reset or sample mismatch)";
        return result;
    }

    const std::uint64_t idle_delta = current.idle - previous.idle;
    const std::uint64_t kernel_delta = current.kernel - previous.kernel;
    const std::uint64_t user_delta = current.user - previous.user;

    // `kernel` already contains the idle time.
    const std::uint64_t total_delta = kernel_delta + user_delta;

    if (total_delta == 0) {
        result.status = CpuUsageStatus::invalid_interval;
        result.note = "no CPU time elapsed between the two samples";
        return result;
    }

    if (idle_delta > total_delta) {
        result.status = CpuUsageStatus::inconsistent;
        result.note = "idle CPU time is larger than the total CPU time";
        return result;
    }

    const double busy = static_cast<double>(total_delta - idle_delta);
    const double total = static_cast<double>(total_delta);
    result.utilization = std::clamp(100.0 * busy / total, 0.0, 100.0);
    result.status = CpuUsageStatus::ok;
    return result;
}

}  // namespace autooc::monitoring
