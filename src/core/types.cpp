#include "autooc/core/types.hpp"

namespace autooc::core {

const char* to_string(const Availability availability) noexcept {
    switch (availability) {
        case Availability::available:
            return "available";
        case Availability::unavailable:
            return "unavailable";
        case Availability::unsupported:
            return "unsupported";
        case Availability::error:
            return "error";
    }
    return "unknown";
}

}  // namespace autooc::core
