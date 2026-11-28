// AutoOC — hardware detection interface.
//
// The interface lives in the portable `hardware` module; the concrete
// implementation is provided by the active platform backend
// (src/platform/windows or src/platform/stub).
#pragma once

#include <memory>
#include <string>

#include "autooc/hardware/inventory.hpp"

namespace autooc::hardware {

/// Read-only hardware identification.
class IHardwareDetector {
public:
    virtual ~IHardwareDetector() = default;

    /// Name of the backend providing the data (e.g. "windows").
    [[nodiscard]] virtual std::string backend_name() const = 0;

    /// Performs one detection pass. Implementations must never throw for
    /// missing hardware: unsupported parts are reported through `notes`.
    [[nodiscard]] virtual HardwareInventory detect() const = 0;
};

/// Factory implemented by the platform backend.
[[nodiscard]] std::unique_ptr<IHardwareDetector> create_hardware_detector();

}  // namespace autooc::hardware
