// AutoOC — portable CPU utilization math (read-only).
//
// The arithmetic lives in the portable layer on purpose: the Windows
// backend only has to *collect* the counters, while the rules (first
// sample, invalid interval, counter reset, inconsistent values) are
// unit-tested without touching the operating system.
#pragma once

#include <cstdint>
#include <string>

namespace autooc::monitoring {

/// Snapshot of the CPU time counters exposed by `GetSystemTimes`
/// (and by `NtQuerySystemInformation(SystemProcessorPerformanceInformation)`
/// for the per-processor variant).
///
/// All counters are expressed in the same unit (100 ns ticks) and
/// `kernel` **includes** the idle time, exactly like the Win32 API.
struct CpuTimes {
    std::uint64_t idle = 0;
    std::uint64_t kernel = 0;
    std::uint64_t user = 0;

    [[nodiscard]] friend bool operator==(const CpuTimes& lhs, const CpuTimes& rhs) noexcept {
        return lhs.idle == rhs.idle && lhs.kernel == rhs.kernel && lhs.user == rhs.user;
    }
};

/// Outcome of a utilization computation.
enum class CpuUsageStatus {
    ok,               ///< A utilization percentage was computed.
    first_sample,     ///< No previous sample exists yet (nothing to compare against).
    invalid_interval, ///< The counters did not advance between the two samples.
    inconsistent,     ///< The counters moved backwards or are self-contradictory.
};

[[nodiscard]] const char* to_string(CpuUsageStatus status) noexcept;

/// Result of a utilization computation.
///
/// Invariant: `utilization` is meaningful **only** when `status == ok`;
/// for every other status it stays 0 and `note` explains the reason.
struct CpuUsageResult {
    CpuUsageStatus status = CpuUsageStatus::first_sample;
    double utilization = 0.0;
    std::string note{};

    [[nodiscard]] bool ok() const noexcept { return status == CpuUsageStatus::ok; }
};

/// Computes CPU utilization (%) from two counter samples.
///
/// Rules:
///   * the first sample has no predecessor -> `first_sample`;
///   * a counter that moved backwards means the counter was reset ->
///     `inconsistent`;
///   * a zero total delta means no time elapsed -> `invalid_interval`;
///   * an idle delta larger than the total delta is impossible ->
///     `inconsistent`;
///   * the result is clamped to [0, 100].
[[nodiscard]] CpuUsageResult compute_cpu_utilization(const CpuTimes& previous, const CpuTimes& current);

}  // namespace autooc::monitoring
