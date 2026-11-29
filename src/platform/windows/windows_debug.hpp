// AutoOC — internal diagnostic trace for the Windows providers.
//
// The trace is disabled by default and enabled with the environment
// variable AUTOOC_DEBUG=1. It only writes to stderr and never influences
// the collected values.
#pragma once

#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <cstdio>
#include <string>

namespace autooc::platform {

inline bool debug_enabled() {
    static const bool enabled = []() {
        char value[8]{};
        const DWORD length = GetEnvironmentVariableA("AUTOOC_DEBUG", value, sizeof(value));
        return length > 0 && value[0] == '1';
    }();
    return enabled;
}

inline void debug_trace(const char* tag, const std::string& text) {
    if (debug_enabled()) {
        std::fprintf(stderr, "[%s] %s\n", tag, text.c_str());
    }
}

}  // namespace autooc::platform
