// Integration tests — real hardware detection through the platform backend.
//
// These tests talk to the operating system. They assert that delivered
// data is coherent and that nothing is fabricated; components that are
// legitimately absent (headless machines, VMs) are tolerated.
#include <string>

#include "autooc/hardware/detector.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc_test.hpp"

using namespace autooc::hardware;

AUTOOC_TEST(integration, detector_backend_is_available) {
    const auto detector = create_hardware_detector();
    AUTOOC_CHECK(detector != nullptr);
    AUTOOC_CHECK(!detector->backend_name().empty());
}

AUTOOC_TEST(integration, detection_delivers_coherent_cpu_data) {
#if defined(_WIN32)
    const auto detector = create_hardware_detector();
    const HardwareInventory inventory = detector->detect();

    AUTOOC_CHECK(inventory.cpu.has_value());
    const CpuInfo& cpu = *inventory.cpu;
    AUTOOC_CHECK(cpu.vendor != CpuVendor::unknown);
    AUTOOC_CHECK(!cpu.vendor_identifier.empty());
    AUTOOC_CHECK(!cpu.brand.empty());
    AUTOOC_CHECK(cpu.architecture != CpuArchitecture::unknown);
    AUTOOC_CHECK(cpu.logical_core_count > 0);
    AUTOOC_CHECK(cpu.logical_core_count < 65536u);
#else
    // No backend yet on this platform: fail-closed, nothing is reported.
    const auto detector = create_hardware_detector();
    const HardwareInventory inventory = detector->detect();
    AUTOOC_CHECK(inventory.cpu == std::nullopt);
    AUTOOC_CHECK(!inventory.notes.empty());
#endif
}

AUTOOC_TEST(integration, detection_delivers_coherent_memory_data) {
#if defined(_WIN32)
    const auto detector = create_hardware_detector();
    const HardwareInventory inventory = detector->detect();

    AUTOOC_CHECK(inventory.memory.has_value());
    const MemoryInfo& memory = *inventory.memory;
    AUTOOC_CHECK(memory.total_physical_bytes > 0);
    AUTOOC_CHECK(memory.available_physical_bytes <= memory.total_physical_bytes);
#else
    const auto detector = create_hardware_detector();
    const HardwareInventory inventory = detector->detect();
    AUTOOC_CHECK(inventory.memory == std::nullopt);
#endif
}

AUTOOC_TEST(integration, gpu_entries_are_well_formed_when_present) {
    const auto detector = create_hardware_detector();
    const HardwareInventory inventory = detector->detect();

    for (const GpuInfo& gpu : inventory.gpus) {
        AUTOOC_CHECK(!gpu.name.empty());
        if (!gpu.software_adapter) {
            // Real adapters always report some memory; a software adapter
            // is expected to classify as `unknown`.
            AUTOOC_CHECK(gpu.dedicated_video_memory_bytes + gpu.shared_memory_bytes > 0);
        } else {
            AUTOOC_CHECK(gpu.kind == GpuKind::unknown);
        }
    }
}

AUTOOC_TEST(integration, repeated_detection_is_stable) {
    const auto detector = create_hardware_detector();
    const HardwareInventory first = detector->detect();
    const HardwareInventory second = detector->detect();

    AUTOOC_CHECK(first.cpu.has_value() == second.cpu.has_value());
    if (first.cpu.has_value() && second.cpu.has_value()) {
        AUTOOC_CHECK_EQ(first.cpu->brand, second.cpu->brand);
        AUTOOC_CHECK_EQ(first.cpu->logical_core_count, second.cpu->logical_core_count);
    }
    AUTOOC_CHECK(first.memory.has_value() == second.memory.has_value());
    AUTOOC_CHECK_EQ(first.gpus.size(), second.gpus.size());
}

AUTOOC_TEST(integration, inventory_description_is_renderable) {
    const auto detector = create_hardware_detector();
    const std::string text = describe(detector->detect());
    AUTOOC_CHECK(!text.empty());
    AUTOOC_CHECK(text.find("CPU") != std::string::npos);
}
