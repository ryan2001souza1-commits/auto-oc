// AutoOC — aggregated result of a hardware detection pass.
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "autooc/hardware/cpu.hpp"
#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/memory.hpp"

namespace autooc::hardware {

/// Result of one detection pass. Components the platform could not
/// identify stay disengaged/empty; `notes` explains why, so the UI never
/// has to guess.
struct HardwareInventory {
    std::optional<CpuInfo> cpu{};
    std::vector<GpuInfo> gpus{};
    std::optional<MemoryInfo> memory{};
    /// Human readable explanations for anything that was not collected.
    std::vector<std::string> notes{};

    [[nodiscard]] bool empty() const noexcept {
        return !cpu.has_value() && gpus.empty() && !memory.has_value();
    }
};

/// Multi-line human readable description of a full inventory.
[[nodiscard]] std::string describe(const HardwareInventory& inventory);

}  // namespace autooc::hardware
