// AutoOC — aggregated result of a hardware detection pass.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "autooc/hardware/cpu.hpp"
#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/memory.hpp"
#include "autooc/hardware/motherboard.hpp"
#include "autooc/hardware/driver.hpp"

namespace autooc::hardware {

/// Result of one detection pass. Components the platform could not
/// identify stay disengaged/empty; `notes` explains why, so the UI never
/// has to guess.
struct HardwareInventory {
    std::optional<CpuInfo> cpu{};
    std::vector<GpuInfo> gpus{};
    std::optional<MemoryInfo> memory{};
    std::optional<MotherboardInfo> motherboard{};
    std::vector<GraphicsDriverInfo> graphics_drivers{};
    /// Human readable explanations for anything that was not collected.
    std::vector<std::string> notes{};

    [[nodiscard]] bool empty() const noexcept {
        return !cpu.has_value() && gpus.empty() && !memory.has_value();
    }
};

/// Multi-line human readable description of a full inventory.
[[nodiscard]] std::string describe(const HardwareInventory& inventory);

}  // namespace autooc::hardware
