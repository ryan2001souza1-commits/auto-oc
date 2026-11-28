// AutoOC — hardware detection stub for platforms without a backend yet.
//
// Future Linux support plugs in here. Until then the backend reports an
// empty inventory plus an explicit note: fail-closed, nothing is guessed.
#include <memory>
#include <string>
#include <utility>

#include "autooc/hardware/detector.hpp"

namespace autooc::hardware {
namespace {

class StubHardwareDetector final : public IHardwareDetector {
public:
    [[nodiscard]] std::string backend_name() const override { return "stub"; }

    [[nodiscard]] HardwareInventory detect() const override {
        HardwareInventory inventory;
        inventory.notes.emplace_back(
            "no hardware detection backend for this platform yet; nothing reported (fail-closed)");
        return inventory;
    }
};

}  // namespace

std::unique_ptr<IHardwareDetector> create_hardware_detector() {
    return std::make_unique<StubHardwareDetector>();
}

}  // namespace autooc::hardware
