#include "autooc_test.hpp"

#include <iostream>
#include <string>

namespace autooc::test {

std::vector<TestCase>& registry() {
    static std::vector<TestCase> tests;
    return tests;
}

int run(const int argc, char** argv) {
    std::string filter;
    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--list") {
            for (const TestCase& test : registry()) {
                std::cout << test.name << '\n';
            }
            return 0;
        }
        if (arg.rfind("--filter=", 0) == 0) {
            filter = arg.substr(std::string("--filter=").size());
        } else {
            std::cerr << "unknown argument: " << arg << "\nusage: <test binary> [--list] "
                      << "[--filter=<substring>]\n";
            return 2;
        }
    }

    std::size_t executed = 0;
    std::size_t failed = 0;
    for (const TestCase& test : registry()) {
        if (!filter.empty() && test.name.find(filter) == std::string::npos) {
            continue;
        }
        ++executed;
        try {
            test.body();
            std::cout << "[  PASS  ] " << test.name << '\n';
        } catch (const std::exception& error) {
            ++failed;
            std::cout << "[  FAIL  ] " << test.name << "\n           " << error.what() << '\n';
        } catch (...) {
            ++failed;
            std::cout << "[  FAIL  ] " << test.name << "\n           unknown exception\n";
        }
    }

    std::cout << "\n" << (executed - failed) << "/" << executed << " tests passed";
    if (failed > 0) {
        std::cout << ", " << failed << " failed";
    }
    std::cout << ".\n";

    if (executed == 0) {
        std::cout << "no test matched the filter\n";
        return 1;
    }
    return failed == 0 ? 0 : 1;
}

}  // namespace autooc::test

int main(const int argc, char** argv) { return autooc::test::run(argc, argv); }
