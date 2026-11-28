// Unit tests — hardware classification helpers and descriptions.
#include <string>

#include "autooc/hardware/cpu.hpp"
#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/hardware/memory.hpp"
#include "autooc_test.hpp"

using namespace autooc::hardware;

AUTOOC_TEST(hardware, classify_cpu_vendor_recognises_known_vendors) {
    AUTOOC_CHECK(classify_cpu_vendor("GenuineIntel") == CpuVendor::intel);
    AUTOOC_CHECK(classify_cpu_vendor("AuthenticAMD") == CpuVendor::amd);
    AUTOOC_CHECK(classify_cpu_vendor("ARM") == CpuVendor::arm);
    AUTOOC_CHECK(classify_cpu_vendor("arm") == CpuVendor::arm);
}

AUTOOC_TEST(hardware, classify_cpu_vendor_never_guesses) {
    AUTOOC_CHECK(classify_cpu_vendor("") == CpuVendor::unknown);
    AUTOOC_CHECK(classify_cpu_vendor("Something Inc.") == CpuVendor::unknown);
    AUTOOC_CHECK(classify_cpu_vendor("GenuineIntelFake") == CpuVendor::unknown);
}

AUTOOC_TEST(hardware, classify_gpu_vendor_uses_pci_ids) {
    AUTOOC_CHECK(classify_gpu_vendor(0x10DEu) == GpuVendor::nvidia);
    AUTOOC_CHECK(classify_gpu_vendor(0x1002u) == GpuVendor::amd);
    AUTOOC_CHECK(classify_gpu_vendor(0x8086u) == GpuVendor::intel);
    AUTOOC_CHECK(classify_gpu_vendor(0x1414u) == GpuVendor::microsoft);
    AUTOOC_CHECK(classify_gpu_vendor(0x0000u) == GpuVendor::unknown);
    AUTOOC_CHECK(classify_gpu_vendor(0xBEEFu) == GpuVendor::other);
}

AUTOOC_TEST(hardware, classify_gpu_kind_uses_memory_figures) {
    constexpr std::uint64_t gib = 1ull << 30;
    AUTOOC_CHECK(classify_gpu_kind(2 * gib, 4 * gib, false) == GpuKind::discrete);
    AUTOOC_CHECK(classify_gpu_kind(0, 4 * gib, false) == GpuKind::integrated);
    // Unknown combinations stay unknown instead of being guessed.
    AUTOOC_CHECK(classify_gpu_kind(256ull << 20, 4 * gib, false) == GpuKind::unknown);
    AUTOOC_CHECK(classify_gpu_kind(2 * gib, 4 * gib, true) == GpuKind::unknown);
    AUTOOC_CHECK(classify_gpu_kind(0, 0, false) == GpuKind::unknown);
}

AUTOOC_TEST(hardware, descriptions_flag_missing_components) {
    HardwareInventory inventory;
    const std::string text = describe(inventory);
    AUTOOC_CHECK(text.find("<not detected>") != std::string::npos);
    AUTOOC_CHECK(text.find("GPU: <none reported>") != std::string::npos);
}

AUTOOC_TEST(hardware, description_reports_observed_cpu_fields) {
    CpuInfo cpu;
    cpu.vendor = CpuVendor::intel;
    cpu.vendor_identifier = "GenuineIntel";
    cpu.brand = "Test CPU";
    cpu.architecture = CpuArchitecture::x64;
    cpu.logical_core_count = 8;
    const std::string text = describe(cpu);
    AUTOOC_CHECK(text.find("Test CPU") != std::string::npos);
    AUTOOC_CHECK(text.find("intel") != std::string::npos);
    AUTOOC_CHECK(text.find("x64") != std::string::npos);
    AUTOOC_CHECK(text.find("logical cores : 8") != std::string::npos);
}

AUTOOC_TEST(hardware, description_reports_observed_gpu_fields) {
    GpuInfo gpu;
    gpu.vendor = GpuVendor::nvidia;
    gpu.vendor_id = 0x10DEu;
    gpu.name = "Test GPU";
    gpu.kind = GpuKind::discrete;
    gpu.dedicated_video_memory_bytes = 2ull << 30;
    gpu.shared_memory_bytes = 4ull << 30;
    const std::string text = describe(gpu);
    AUTOOC_CHECK(text.find("Test GPU") != std::string::npos);
    AUTOOC_CHECK(text.find("nvidia") != std::string::npos);
    AUTOOC_CHECK(text.find("10DE") != std::string::npos);
    AUTOOC_CHECK(text.find("discrete") != std::string::npos);
}

AUTOOC_TEST(hardware, memory_description_contains_byte_counts) {
    MemoryInfo memory;
    memory.total_physical_bytes = 8589934592ull;
    memory.available_physical_bytes = 4294967296ull;
    const std::string text = describe(memory);
    AUTOOC_CHECK(text.find("8589934592") != std::string::npos);
    AUTOOC_CHECK(text.find("4294967296") != std::string::npos);
}

AUTOOC_TEST(hardware, empty_inventory_is_detectable) {
    HardwareInventory inventory;
    AUTOOC_CHECK(inventory.empty());
    inventory.memory = MemoryInfo{1024, 512};
    AUTOOC_CHECK(!inventory.empty());
}
