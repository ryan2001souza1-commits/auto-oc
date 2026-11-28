#include "autooc/benchmark/benchmark.hpp"

namespace autooc::benchmark {

std::optional<BenchmarkComparison> compare(const BenchmarkResult& baseline,
                                            const BenchmarkResult& current) {
    if (!baseline.valid() || !current.valid()) {
        return std::nullopt;
    }
    if (baseline.name != current.name || baseline.unit != current.unit) {
        return std::nullopt;
    }
    if (baseline.score <= 0.0) {
        return std::nullopt;  // division would be meaningless
    }

    BenchmarkComparison comparison;
    comparison.name = baseline.name;
    comparison.baseline_score = baseline.score;
    comparison.current_score = current.score;
    comparison.percent_change = ((current.score - baseline.score) / baseline.score) * 100.0;
    comparison.improved = current.score > baseline.score;
    return comparison;
}

}  // namespace autooc::benchmark
