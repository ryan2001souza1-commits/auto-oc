// Unit tests — benchmark result structures and comparison rules.
#include <string>

#include "autooc/benchmark/benchmark.hpp"
#include "autooc_test.hpp"

using autooc::benchmark::BenchmarkComparison;
using autooc::benchmark::BenchmarkResult;
using autooc::benchmark::compare;

namespace {

BenchmarkResult make_result(const std::string& name, const std::string& unit, const double score) {
    BenchmarkResult result;
    result.name = name;
    result.unit = unit;
    result.method = "unit test";
    result.score = score;
    result.duration_ms = 10;
    return result;
}

}  // namespace

AUTOOC_TEST(benchmark, result_is_valid_only_with_name_and_unit) {
    BenchmarkResult empty;
    AUTOOC_CHECK(!empty.valid());

    BenchmarkResult no_unit = make_result("cpu.integer", "", 100.0);
    AUTOOC_CHECK(!no_unit.valid());

    BenchmarkResult valid = make_result("cpu.integer", "score", 100.0);
    AUTOOC_CHECK(valid.valid());
}

AUTOOC_TEST(benchmark, compare_computes_percent_change) {
    const auto comparison = compare(make_result("cpu.integer", "score", 100.0),
                                    make_result("cpu.integer", "score", 110.0));
    AUTOOC_CHECK(comparison.has_value());
    AUTOOC_CHECK_NEAR(comparison->percent_change, 10.0, 1e-6);
    AUTOOC_CHECK(comparison->improved);
    AUTOOC_CHECK_EQ(comparison->name, std::string("cpu.integer"));
    AUTOOC_CHECK_NEAR(comparison->baseline_score, 100.0, 1e-9);
    AUTOOC_CHECK_NEAR(comparison->current_score, 110.0, 1e-9);
}

AUTOOC_TEST(benchmark, compare_reports_regression) {
    const auto comparison = compare(make_result("cpu.integer", "score", 100.0),
                                    make_result("cpu.integer", "score", 90.0));
    AUTOOC_CHECK(comparison.has_value());
    AUTOOC_CHECK(!comparison->improved);
    AUTOOC_CHECK_NEAR(comparison->percent_change, -10.0, 1e-6);
}

AUTOOC_TEST(benchmark, compare_rejects_different_metrics) {
    AUTOOC_CHECK(!compare(make_result("cpu.integer", "score", 100.0),
                           make_result("cpu.float", "score", 100.0))
                      .has_value());
    AUTOOC_CHECK(!compare(make_result("cpu.integer", "score", 100.0),
                           make_result("cpu.integer", "ops/s", 100.0))
                      .has_value());
}

AUTOOC_TEST(benchmark, compare_rejects_invalid_results) {
    BenchmarkResult invalid;
    invalid.score = 100.0;
    AUTOOC_CHECK(!compare(invalid, make_result("cpu.integer", "score", 110.0)).has_value());
    AUTOOC_CHECK(!compare(make_result("cpu.integer", "score", 110.0), invalid).has_value());
}

AUTOOC_TEST(benchmark, compare_rejects_non_positive_baseline) {
    AUTOOC_CHECK(!compare(make_result("cpu.integer", "score", 0.0),
                           make_result("cpu.integer", "score", 10.0))
                      .has_value());
    AUTOOC_CHECK(!compare(make_result("cpu.integer", "score", -5.0),
                           make_result("cpu.integer", "score", 10.0))
                      .has_value());
}
