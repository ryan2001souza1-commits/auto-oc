// AutoOC — benchmark interfaces and results (stage 0: structure only).
#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

namespace autooc::benchmark {

/// Result of one benchmark run.
struct BenchmarkResult {
    using clock = std::chrono::system_clock;

    /// Stable identifier of the metric, e.g. "cpu.integer".
    std::string name{};
    /// How the score was produced (free text, for reproducibility).
    std::string method{};
    /// Unit of `score`, e.g. "score" or "MB/s".
    std::string unit{};
    double score = 0.0;
    std::uint64_t duration_ms = 0;
    clock::time_point timestamp = clock::now();

    /// A result is usable only when name and unit are defined.
    [[nodiscard]] bool valid() const noexcept { return !name.empty() && !unit.empty(); }
};

/// Relative difference between two comparable results.
struct BenchmarkComparison {
    std::string name{};
    double baseline_score = 0.0;
    double current_score = 0.0;
    /// (current - baseline) / baseline * 100.
    double percent_change = 0.0;
    bool improved = false;
};

/// Compares two results of the same benchmark.
///
/// Returns `std::nullopt` (instead of a misleading number) when the
/// results are not comparable: invalid, different metric, different
/// unit or a non-positive baseline.
[[nodiscard]] std::optional<BenchmarkComparison> compare(const BenchmarkResult& baseline,
                                                          const BenchmarkResult& current);

/// A benchmark runner. Stage 0 defines the contract; concrete runners
/// arrive in later stages.
class IBenchmark {
public:
    virtual ~IBenchmark() = default;

    /// Stable identifier, matching `BenchmarkResult::name`.
    [[nodiscard]] virtual std::string name() const = 0;
    [[nodiscard]] virtual std::string description() const = 0;
    /// Runs the benchmark once. Implementations must not throw for
    /// unsupported hardware: they must return an invalid result.
    [[nodiscard]] virtual BenchmarkResult run() = 0;
};

}  // namespace autooc::benchmark
