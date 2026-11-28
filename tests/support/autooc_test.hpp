// AutoOC — minimal in-tree test harness (no external dependencies).
//
// Usage:
//   AUTOOC_TEST(suite, name) { AUTOOC_CHECK(1 + 1 == 2); }
//
// The binary returns 0 when every test passes and 1 otherwise, so CTest
// can consume it directly. Optional argument: a substring filter.
#pragma once

#include <exception>
#include <functional>
#include <sstream>
#include <string>
#include <utility>
#include <vector>

namespace autooc::test {

struct TestCase {
    std::string name{};
    std::function<void()> body{};
};

/// Process wide registry of all tests defined in this binary.
std::vector<TestCase>& registry();

/// Thrown by the assertion macros; carries file/line context.
class AssertionFailure : public std::exception {
public:
    explicit AssertionFailure(std::string message) : message_(std::move(message)) {}
    [[nodiscard]] const char* what() const noexcept override { return message_.c_str(); }

private:
    std::string message_{};
};

class Registrar {
public:
    Registrar(std::string name, std::function<void()> body) {
        registry().push_back(TestCase{std::move(name), std::move(body)});
    }
};

/// Runs every registered test (optionally filtered) and returns the
/// process exit code (0 = success).
int run(int argc, char** argv);

}  // namespace autooc::test

#define AUTOOC_TEST_CAT_IMPL(a, b) a##b
#define AUTOOC_TEST_CAT(a, b) AUTOOC_TEST_CAT_IMPL(a, b)

/// Defines and registers a test case.
#define AUTOOC_TEST(suite, name)                                                               \
    static void AUTOOC_TEST_CAT(autooc_test_fn_, __LINE__)();                                  \
    static const ::autooc::test::Registrar AUTOOC_TEST_CAT(autooc_test_reg_, __LINE__)(       \
        #suite "." #name, &AUTOOC_TEST_CAT(autooc_test_fn_, __LINE__));                        \
    static void AUTOOC_TEST_CAT(autooc_test_fn_, __LINE__)()

/// Fails the test when the expression is false.
#define AUTOOC_CHECK(expression)                                                               \
    do {                                                                                       \
        if (!(expression)) {                                                                   \
            throw ::autooc::test::AssertionFailure(std::string(__FILE__) + ":" +               \
                                                   std::to_string(__LINE__) +                  \
                                                   ": CHECK failed: " #expression);            \
        }                                                                                      \
    } while (false)

/// Fails the test when the values differ (both sides are printed).
#define AUTOOC_CHECK_EQ(actual, expected)                                                       \
    do {                                                                                       \
        const auto autooc_actual = (actual);                                                    \
        const auto autooc_expected = (expected);                                                \
        if (!(autooc_actual == autooc_expected)) {                                             \
            std::ostringstream autooc_oss;                                                     \
            autooc_oss << __FILE__ << ":" << __LINE__ << ": CHECK_EQ failed: " #actual         \
                       << " == " #expected << " (actual: " << autooc_actual                    \
                       << ", expected: " << autooc_expected << ")";                             \
            throw ::autooc::test::AssertionFailure(autooc_oss.str());                          \
        }                                                                                      \
    } while (false)

/// Fails the test when the value is not a specific enum member.
#define AUTOOC_CHECK_TRUE(expression) AUTOOC_CHECK(expression)
#define AUTOOC_CHECK_FALSE(expression) AUTOOC_CHECK(!(expression))

/// Fails the test when |actual - expected| exceeds tolerance.
#define AUTOOC_CHECK_NEAR(actual, expected, tolerance)                                          \
    do {                                                                                       \
        const double autooc_actual_d = static_cast<double>(actual);                            \
        const double autooc_expected_d = static_cast<double>(expected);                        \
        const double autooc_tolerance_d = static_cast<double>(tolerance);                       \
        const double autooc_diff_d = autooc_actual_d > autooc_expected_d                        \
                                        ? autooc_actual_d - autooc_expected_d                   \
                                        : autooc_expected_d - autooc_actual_d;                 \
        if (!(autooc_diff_d <= autooc_tolerance_d)) {                                          \
            std::ostringstream autooc_oss;                                                     \
            autooc_oss << __FILE__ << ":" << __LINE__ << ": CHECK_NEAR failed: " #actual       \
                       << " ~= " #expected << " (actual: " << autooc_actual_d                  \
                       << ", expected: " << autooc_expected_d << ", tolerance: "               \
                       << autooc_tolerance_d << ")";                                           \
            throw ::autooc::test::AssertionFailure(autooc_oss.str());                          \
        }                                                                                      \
    } while (false)
