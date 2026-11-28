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
    AUTOOC_CHECK(text.find("logical cores") != std::string::npos);
    AUTOOC_CHECK(text.find("8") != std::string::npos);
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

AUTOOC_TEST(hardware, classify_gpu_class_uses_flags_and_memory) {
    constexpr std::uint64_t gib = 1ull << 30;
    // Software adapter takes precedence
    AUTOOC_CHECK(classify_gpu_class(2 * gib, 4 * gib, true, false) == GpuClass::software_adapter);
    // Remote adapter takes precedence over memory
    AUTOOC_CHECK(classify_gpu_class(2 * gib, 4 * gib, false, true) == GpuClass::virtual_adapter);
    // Discrete GPU: dedicated >= 1 GiB
    AUTOOC_CHECK(classify_gpu_class(2 * gib, 4 * gib, false, false) == GpuClass::discrete_gpu);
    // Integrated GPU: no dedicated, shared > 0
    AUTOOC_CHECK(classify_gpu_class(0, 4 * gib, false, false) == GpuClass::integrated_gpu);
    // Unknown: dedicated < 1 GiB but > 0, no shared
    AUTOOC_CHECK(classify_gpu_class(256ull << 20, 0, false, false) == GpuClass::unknown_gpu);
    // Unknown: no memory at all
    AUTOOC_CHECK(classify_gpu_class(0, 0, false, false) == GpuClass::unknown_gpu);
}

AUTOOC_TEST(hardware, cpu_features_can_be_populated) {
    CpuFeatures features{};
    features.sse3 = true;
    features.sse4_1 = true;
    features.sse4_2 = true;
    features.avx = true;
    features.avx2 = true;
    features.fma = true;
    features.aes = true;
    features.rdrand = true;
    
    AUTOOC_CHECK(features.sse3);
    AUTOOC_CHECK(features.sse4_1);
    AUTOOC_CHECK(features.sse4_2);
    AUTOOC_CHECK(features.avx);
    AUTOOC_CHECK(features.avx2);
    AUTOOC_CHECK(features.fma);
    AUTOOC_CHECK(features.aes);
    AUTOOC_CHECK(features.rdrand);
    AUTOOC_CHECK(!features.avx512f);  // default false
}

AUTOOC_TEST(hardware, gpu_identification_states_have_names) {
    AUTOOC_CHECK(std::string(to_string(GpuIdentificationState::identified)) == "identified");
    AUTOOC_CHECK(std::string(to_string(GpuIdentificationState::partially_identified)) == "partially_identified");
    AUTOOC_CHECK(std::string(to_string(GpuIdentificationState::not_available)) == "not_available");
    AUTOOC_CHECK(std::string(to_string(GpuIdentificationState::unsupported)) == "unsupported");
    AUTOOC_CHECK(std::string(to_string(GpuIdentificationState::error)) == "error");
}

AUTOOC_TEST(hardware, driver_identification_states_have_names) {
    AUTOOC_CHECK(std::string(to_string(DriverIdentificationState::identified)) == "identified");
    AUTOOC_CHECK(std::string(to_string(DriverIdentificationState::partially_identified)) == "partially_identified");
    AUTOOC_CHECK(std::string(to_string(DriverIdentificationState::not_available)) == "not_available");
    AUTOOC_CHECK(std::string(to_string(DriverIdentificationState::unsupported)) == "unsupported");
    AUTOOC_CHECK(std::string(to_string(DriverIdentificationState::error)) == "error");
}

AUTOOC_TEST(hardware, motherboard_description_includes_components) {
    MotherboardInfo mb;
    mb.bios.available = true;
    mb.bios.vendor = "Test BIOS Vendor";
    mb.bios.version = "1.00";
    mb.bios.release_date = "2024-01-15";
    
    mb.baseboard.available = true;
    mb.baseboard.manufacturer = "Test Board Mfg";
    mb.baseboard.product = "Test Board";
    mb.baseboard.version = "Rev 1.0";
    
    mb.system.available = true;
    mb.system.manufacturer = "Test System Mfg";
    mb.system.product_name = "Test System";
    
    const std::string text = describe(mb);
    AUTOOC_CHECK(text.find("Test BIOS Vendor") != std::string::npos);
    AUTOOC_CHECK(text.find("1.00") != std::string::npos);
    AUTOOC_CHECK(text.find("2024-01-15") != std::string::npos);
    AUTOOC_CHECK(text.find("Test Board Mfg") != std::string::npos);
    AUTOOC_CHECK(text.find("Test Board") != std::string::npos);
    AUTOOC_CHECK(text.find("Test System Mfg") != std::string::npos);
    AUTOOC_CHECK(text.find("Test System") != std::string::npos);
}

AUTOOC_TEST(hardware, memory_module_description_includes_details) {
    MemoryModule module;
    module.populated = true;
    module.size_bytes = 8ull * 1024 * 1024 * 1024;
    module.type = "DDR4";
    module.configured_speed_mhz = 3200;
    module.manufacturer = "Test RAM Co";
    module.part_number = "TRC-8GB-3200";
    module.device_locator = "DIMM 0";
    module.bank_locator = "BANK 0";
    
    const std::string text = describe(module);
    AUTOOC_CHECK(text.find("DIMM 0") != std::string::npos);
    AUTOOC_CHECK(text.find("BANK 0") != std::string::npos);
    AUTOOC_CHECK(text.find("8589934592") != std::string::npos);  // 8 GiB in bytes
    AUTOOC_CHECK(text.find("DDR4") != std::string::npos);
    AUTOOC_CHECK(text.find("3200") != std::string::npos);
    AUTOOC_CHECK(text.find("Test RAM Co") != std::string::npos);
    AUTOOC_CHECK(text.find("TRC-8GB-3200") != std::string::npos);
}

AUTOOC_TEST(hardware, memory_array_description_includes_details) {
    MemoryArray array;
    array.location = "Motherboard";
    array.use = "System Memory";
    array.error_correction = "None";
    array.max_capacity_bytes = 64ull * 1024 * 1024 * 1024;
    array.slot_count = 4;
    
    const std::string text = describe(array);
    AUTOOC_CHECK(text.find("Motherboard") != std::string::npos);
    AUTOOC_CHECK(text.find("System Memory") != std::string::npos);
    AUTOOC_CHECK(text.find("None") != std::string::npos);
    AUTOOC_CHECK(text.find("68719476736") != std::string::npos);  // 64 GiB in bytes
    AUTOOC_CHECK(text.find("4") != std::string::npos);
}

AUTOOC_TEST(hardware, bios_description_shows_note_when_unavailable) {
    BiosInfo bios;
    bios.available = false;
    bios.note = "SMBIOS type 0 not found";
    
    const std::string text = describe(bios);
    AUTOOC_CHECK(text.find("SMBIOS type 0 not found") != std::string::npos);
}

AUTOOC_TEST(hardware, gpu_driver_info_description_shows_state) {
    GpuDriverInfo driver;
    driver.available = false;
    driver.id_state = DriverIdentificationState::not_available;
    driver.note = "No driver found";
    
    const std::string text = describe(driver);
    AUTOOC_CHECK(text.find("not_available") != std::string::npos);
    AUTOOC_CHECK(text.find("No driver found") != std::string::npos);
}

AUTOOC_TEST(hardware, graphics_driver_info_description_shows_details) {
    GraphicsDriverInfo driver;
    driver.available = true;
    driver.id_state = DriverIdentificationState::identified;
    driver.device_instance_id = "PCI\\VEN_10DE&DEV_1234";
    driver.driver_version = "31.0.15.2849";
    driver.driver_date = "2024-01-15";
    driver.provider = "NVIDIA";
    driver.device_description = "NVIDIA GeForce RTX 3080";
    driver.manufacturer = "NVIDIA";
    driver.device_class = "Display";
    driver.class_guid = "{4d36e968-e325-11ce-bfc1-08002be10318}";
    driver.inf_name = "nv_disp.inf";
    driver.inf_section = "Section001";
    driver.hardware_ids = {"PCI\\VEN_10DE&DEV_1234"};
    
    const std::string text = describe(driver);
    AUTOOC_CHECK(text.find("Graphics Driver:") != std::string::npos);
    AUTOOC_CHECK(text.find("PCI\\VEN_10DE&DEV_1234") != std::string::npos);
    AUTOOC_CHECK(text.find("31.0.15.2849") != std::string::npos);
    AUTOOC_CHECK(text.find("2024-01-15") != std::string::npos);
    AUTOOC_CHECK(text.find("NVIDIA") != std::string::npos);
    AUTOOC_CHECK(text.find("RTX 3080") != std::string::npos);
}
