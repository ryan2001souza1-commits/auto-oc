#include "autooc/hardware/cpu.hpp"
#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/hardware/memory.hpp"
#include "autooc/hardware/motherboard.hpp"
#include "autooc/hardware/driver.hpp"

namespace autooc::hardware {

/// Formats a 32 bit value as 0xXXXXXXXX.
static std::string to_hex(const std::uint32_t value) noexcept {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string out = "0x";
    for (int shift = 28; shift >= 0; shift -= 4) {
        out.push_back(kHex[(value >> static_cast<unsigned>(shift)) & 0xFu]);
    }
    return out;
}

/// Formats a 64 bit value as 0xXXXXXXXXXXXXXXXX.
static std::string to_hex64(const std::uint64_t value) noexcept {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string out = "0x";
    for (int shift = 60; shift >= 0; shift -= 4) {
        out.push_back(kHex[(value >> static_cast<unsigned>(shift)) & 0xFu]);
    }
    return out;
}

const char* to_string(const CpuVendor vendor) noexcept {
    switch (vendor) {
        case CpuVendor::intel:
            return "intel";
        case CpuVendor::amd:
            return "amd";
        case CpuVendor::arm:
            return "arm";
        case CpuVendor::unknown:
            break;
    }
    return "unknown";
}

const char* to_string(const CpuArchitecture architecture) noexcept {
    switch (architecture) {
        case CpuArchitecture::x86:
            return "x86";
        case CpuArchitecture::x64:
            return "x64";
        case CpuArchitecture::arm:
            return "arm";
        case CpuArchitecture::arm64:
            return "arm64";
        case CpuArchitecture::unknown:
            break;
    }
    return "unknown";
}

const char* to_string(const CpuInfoSource source) noexcept {
    switch (source) {
        case CpuInfoSource::unknown:
            return "unknown";
        case CpuInfoSource::registry:
            return "registry";
        case CpuInfoSource::cpuid:
            return "cpuid";
        case CpuInfoSource::platform_api:
            return "platform_api";
    }
    return "unknown";
}

const char* to_string(const GpuVendor vendor) noexcept {
    switch (vendor) {
        case GpuVendor::nvidia:
            return "nvidia";
        case GpuVendor::amd:
            return "amd";
        case GpuVendor::intel:
            return "intel";
        case GpuVendor::microsoft:
            return "microsoft";
        case GpuVendor::other:
            return "other";
        case GpuVendor::unknown:
            break;
    }
    return "unknown";
}

const char* to_string(const GpuKind kind) noexcept {
    switch (kind) {
        case GpuKind::discrete:
            return "discrete";
        case GpuKind::integrated:
            return "integrated";
        case GpuKind::unknown:
            break;
    }
    return "unknown";
}

const char* to_string(const GpuClass gpu_class) noexcept {
    switch (gpu_class) {
        case GpuClass::discrete_gpu:
            return "discrete_gpu";
        case GpuClass::integrated_gpu:
            return "integrated_gpu";
        case GpuClass::software_adapter:
            return "software_adapter";
        case GpuClass::virtual_adapter:
            return "virtual_adapter";
        case GpuClass::unknown_gpu:
            break;
    }
    return "unknown_gpu";
}

const char* to_string(const GpuIdentificationState state) noexcept {
    switch (state) {
        case GpuIdentificationState::identified:
            return "identified";
        case GpuIdentificationState::partially_identified:
            return "partially_identified";
        case GpuIdentificationState::not_available:
            return "not_available";
        case GpuIdentificationState::unsupported:
            return "unsupported";
        case GpuIdentificationState::error:
            return "error";
    }
    return "unknown";
}

const char* to_string(const DriverIdentificationState state) noexcept {
    switch (state) {
        case DriverIdentificationState::identified:
            return "identified";
        case DriverIdentificationState::partially_identified:
            return "partially_identified";
        case DriverIdentificationState::not_available:
            return "not_available";
        case DriverIdentificationState::unsupported:
            return "unsupported";
        case DriverIdentificationState::error:
            return "error";
    }
    return "unknown";
}

std::string describe(const CpuInfo& cpu) {
    std::string out = "CPU: ";
    out += cpu.brand.empty() ? std::string("<not reported by platform>") : cpu.brand;
    out += "\n  vendor           : ";
    out += to_string(cpu.vendor);
    if (!cpu.vendor_identifier.empty()) {
        out += " (" + cpu.vendor_identifier + ")";
    }
    out += "\n  architecture     : ";
    out += to_string(cpu.architecture);
    out += "\n  logical cores    : " + std::to_string(cpu.logical_core_count);
    out += "\n  physical cores   : " + std::to_string(cpu.physical_core_count);
    if (!cpu.identifier.empty()) {
        out += "\n  identifier       : " + cpu.identifier;
    }
    if (cpu.family != 0 || cpu.model != 0 || cpu.stepping != 0) {
        out += "\n  family/model/step: " + std::to_string(cpu.display_family) + "/"
            + std::to_string(cpu.display_model) + "/" + std::to_string(cpu.stepping);
        if (cpu.extended_family != 0 || cpu.extended_model != 0) {
            out += " (ext family=" + std::to_string(cpu.extended_family)
                + ", ext model=" + std::to_string(cpu.extended_model) + ")";
        }
    }
    if (cpu.microcode_revision != 0) {
        out += "\n  microcode rev    : 0x";
        out += to_hex(cpu.microcode_revision);
    }
    out += "\n  info source      : ";
    out += to_string(cpu.info_source);
    if (!cpu.cpuid_vendor_string.empty()) {
        out += "\n  CPUID vendor     : ";
        out += cpu.cpuid_vendor_string;
    }
    if (!cpu.cpuid_brand_string.empty()) {
        out += "\n  CPUID brand      : ";
        out += cpu.cpuid_brand_string;
    }
    // Feature flags summary
    std::string features;
    auto add_feature = [&features](const char* name, bool enabled) {
        if (enabled) {
            if (!features.empty()) features += ", ";
            features += name;
        }
    };
    add_feature("SSE3", cpu.features.sse3);
    add_feature("SSSE3", cpu.features.ssse3);
    add_feature("SSE4.1", cpu.features.sse4_1);
    add_feature("SSE4.2", cpu.features.sse4_2);
    add_feature("AVX", cpu.features.avx);
    add_feature("AVX2", cpu.features.avx2);
    add_feature("AVX-512F", cpu.features.avx512f);
    add_feature("FMA", cpu.features.fma);
    add_feature("AES", cpu.features.aes);
    add_feature("RDRAND", cpu.features.rdrand);
    add_feature("BMI1", cpu.features.bmi1);
    add_feature("BMI2", cpu.features.bmi2);
    add_feature("AVX512VL", cpu.features.avx512vl);
    add_feature("AVX512BW", cpu.features.avx512bw);
    add_feature("AVX512DQ", cpu.features.avx512dq);
    add_feature("AVX512VBMI", cpu.features.avx512vbmi);
    add_feature("AVX512VBMI2", cpu.features.avx512_vbmi2);
    add_feature("AVX512VNNI", cpu.features.avx512_vnni);
    add_feature("AVX512BITALG", cpu.features.avx512_bitalg);
    add_feature("AVX512VPOPCNTDQ", cpu.features.avx512_vpopcntdq);
    add_feature("GFNI", cpu.features.gfni);
    add_feature("VAES", cpu.features.vaes);
    add_feature("VPCLMULQDQ", cpu.features.vpclmulqdq);
    add_feature("SHA", cpu.features.sha);
    add_feature("RDSEED", cpu.features.rdseed);
    add_feature("ADX", cpu.features.adx);
    add_feature("CLFLUSHOPT", cpu.features.clflushopt);
    add_feature("CLWB", cpu.features.clwb);
    add_feature("RDPID", cpu.features.rdpid);
    add_feature("SGX", cpu.features.sgx);
    add_feature("PKU", cpu.features.pku);
    add_feature("OSPKE", cpu.features.ospke);
    add_feature("UMIP", cpu.features.umip);
    add_feature("SMEP", cpu.features.smep);
    add_feature("SMAP", cpu.features.smap);
    add_feature("MD_CLEAR", cpu.features.md_clear);
    add_feature("IBT", cpu.features.ibt);
    add_feature("SHSTK", cpu.features.shstk);
    add_feature("SYSCALL", cpu.features.syscall);
    add_feature("NX", cpu.features.nx);
    add_feature("LM", cpu.features.lm);
    add_feature("RDTSCP", cpu.features.rdtscp);
    add_feature("PAGE1GB", cpu.features.page1gb);
    add_feature("ABM", cpu.features.abm);
    add_feature("SSE4A", cpu.features.sse4a);
    add_feature("XOP", cpu.features.xop);
    add_feature("FMA4", cpu.features.fma4);
    add_feature("TBM", cpu.features.tbm);
    add_feature("MWAITX", cpu.features.mwaitx);
    add_feature("CLZERO", cpu.features.clzero);
    if (!features.empty()) {
        out += "\n  features         : " + features;
    }
    return out;
}

std::string describe(const GpuDriverInfo& driver) {
    if (!driver.available) {
        std::string out = "  driver           : <";
        out += to_string(driver.id_state);
        out += "> - ";
        out += driver.note;
        return out;
    }
    std::string out = "  driver           : ";
    out += to_string(driver.id_state);
    if (!driver.version.empty()) {
        out += "\n    version        : ";
        out += driver.version;
    }
    if (!driver.date.empty()) {
        out += "\n    date           : ";
        out += driver.date;
    }
    if (!driver.provider.empty()) {
        out += "\n    provider       : ";
        out += driver.provider;
    }
    if (!driver.inf_name.empty()) {
        out += "\n    inf            : ";
        out += driver.inf_name;
    }
    if (!driver.inf_section.empty()) {
        out += "\n    inf section    : ";
        out += driver.inf_section;
    }
    if (!driver.device_description.empty()) {
        out += "\n    description    : ";
        out += driver.device_description;
    }
    if (!driver.manufacturer.empty()) {
        out += "\n    manufacturer   : ";
        out += driver.manufacturer;
    }
    if (!driver.hardware_ids.empty()) {
        out += "\n    hardware IDs   :";
        for (const auto& id : driver.hardware_ids) {
            out += "\n      ";
            out += id;
        }
    }
    return out;
}

std::string describe(const GpuInfo& gpu) {
    std::string out = "GPU: ";
    out += gpu.name.empty() ? std::string("<not reported by platform>") : gpu.name;
    out += "\n  vendor           : ";
    out += to_string(gpu.vendor);
    out += " (0x";
    constexpr char kHex[] = "0123456789ABCDEF";
    out += kHex[(gpu.vendor_id >> 12) & 0xF];
    out += kHex[(gpu.vendor_id >> 8) & 0xF];
    out += kHex[(gpu.vendor_id >> 4) & 0xF];
    out += kHex[gpu.vendor_id & 0xF];
    out += ")";
    out += "\n  device ID        : 0x";
    out += kHex[(gpu.device_id >> 12) & 0xF];
    out += kHex[(gpu.device_id >> 8) & 0xF];
    out += kHex[(gpu.device_id >> 4) & 0xF];
    out += kHex[gpu.device_id & 0xF];
    if (gpu.subsystem_id != 0) {
        out += "\n  subsystem ID     : 0x";
        out += kHex[(gpu.subsystem_id >> 12) & 0xF];
        out += kHex[(gpu.subsystem_id >> 8) & 0xF];
        out += kHex[(gpu.subsystem_id >> 4) & 0xF];
        out += kHex[gpu.subsystem_id & 0xF];
    }
    if (gpu.revision != 0) {
        out += "\n  revision         : 0x";
        out += kHex[(gpu.revision >> 4) & 0xF];
        out += kHex[gpu.revision & 0xF];
    }
    if (gpu.adapter_luid != 0) {
        out += "\n  adapter LUID     : 0x";
        out += to_hex64(gpu.adapter_luid).substr(2);
    }
    out += "\n  class            : ";
    out += to_string(gpu.gpu_class);
    out += " (legacy kind: ";
    out += to_string(gpu.kind);
    out += ")";
    out += "\n  id state         : ";
    out += to_string(gpu.id_state);
    out += "\n  id source        : ";
    out += gpu.id_source;
    if (gpu.software_adapter) {
        out += " (software adapter)";
    }
    if (gpu.remote_adapter) {
        out += " (remote adapter)";
    }
    out += "\n  video memory     : " + std::to_string(gpu.dedicated_video_memory_bytes);
    out += " bytes dedicated / " + std::to_string(gpu.shared_memory_bytes);
    out += " bytes shared";
    out += "\n" + describe(gpu.driver);
    return out;
}

std::string describe(const MemoryModule& module) {
    if (!module.populated) {
        return "  <empty slot>";
    }
    std::string out = "  Module:";
    if (!module.device_locator.empty()) {
        out += " " + module.device_locator;
    }
    if (!module.bank_locator.empty()) {
        out += " (" + module.bank_locator + ")";
    }
    if (module.size_bytes > 0) {
        const double gib = static_cast<double>(module.size_bytes) / (1024.0 * 1024.0 * 1024.0);
        out += "\n    size           : " + std::to_string(module.size_bytes) + " bytes (" + std::to_string(gib) + " GiB)";
    }
    if (!module.type.empty()) {
        out += "\n    type           : " + module.type;
    }
    if (!module.type_detail.empty()) {
        out += "\n    type detail    : " + module.type_detail;
    }
    if (module.configured_speed_mhz > 0) {
        out += "\n    speed          : " + std::to_string(module.configured_speed_mhz) + " MHz";
    } else if (module.speed > 0) {
        out += "\n    speed          : " + std::to_string(module.speed) + " MHz";
    }
    if (!module.manufacturer.empty()) {
        out += "\n    manufacturer   : " + module.manufacturer;
    }
    if (!module.part_number.empty()) {
        out += "\n    part number    : " + module.part_number;
    }
    if (module.min_voltage_mv > 0 || module.max_voltage_mv > 0 || module.configured_voltage_mv > 0) {
        out += "\n    voltage        : ";
        if (module.min_voltage_mv > 0) out += "min=" + std::to_string(module.min_voltage_mv) + "mV ";
        if (module.max_voltage_mv > 0) out += "max=" + std::to_string(module.max_voltage_mv) + "mV ";
        if (module.configured_voltage_mv > 0) out += "configured=" + std::to_string(module.configured_voltage_mv) + "mV";
    }
    if (module.total_width > 0 || module.data_width > 0) {
        out += "\n    width          : total=" + std::to_string(module.total_width)
            + " data=" + std::to_string(module.data_width);
    }
    if (module.rank > 0) {
        out += "\n    rank           : " + std::to_string(module.rank);
    }
    return out;
}

std::string describe(const MemoryArray& array) {
    std::string out = "  Memory Array:";
    if (!array.location.empty()) {
        out += "\n    location       : " + array.location;
    }
    if (!array.use.empty()) {
        out += "\n    use            : " + array.use;
    }
    if (!array.error_correction.empty()) {
        out += "\n    ECC            : " + array.error_correction;
    }
    if (array.max_capacity_bytes > 0) {
        const double gib = static_cast<double>(array.max_capacity_bytes) / (1024.0 * 1024.0 * 1024.0);
        out += "\n    max capacity   : " + std::to_string(array.max_capacity_bytes) + " bytes (" + std::to_string(gib) + " GiB)";
    }
    if (array.slot_count > 0) {
        out += "\n    slots          : " + std::to_string(array.slot_count);
    }
    return out;
}

std::string describe(const MemoryInfo& memory) {
    std::string out = "RAM: total=" + std::to_string(memory.total_physical_bytes);
    out += " bytes, available=" + std::to_string(memory.available_physical_bytes);
    out += " bytes";
    if (!memory.info_source.empty()) {
        out += " (source: " + memory.info_source + ")";
    }
    if (memory.array.has_value()) {
        out += "\n" + describe(*memory.array);
    }
    if (!memory.modules.empty()) {
        out += "\n  Modules (" + std::to_string(memory.modules.size()) + "):";
        for (const auto& module : memory.modules) {
            out += "\n" + describe(module);
        }
    }
    return out;
}

std::string describe(const BiosInfo& bios) {
    if (!bios.available) {
        return "  BIOS: <" + bios.note + ">";
    }
    std::string out = "  BIOS:";
    if (!bios.vendor.empty()) {
        out += "\n    vendor         : " + bios.vendor;
    }
    if (!bios.version.empty()) {
        out += "\n    version        : " + bios.version;
    }
    if (!bios.release_date.empty()) {
        out += "\n    date           : " + bios.release_date;
    }
    if (bios.rom_size_kb > 0) {
        out += "\n    ROM size       : " + std::to_string(bios.rom_size_kb) + " KB";
    }
    if (bios.characteristics != 0) {
        out += "\n    characteristics: 0x" + to_hex64(bios.characteristics);
    }
    return out;
}

std::string describe(const BaseboardInfo& bb) {
    if (!bb.available) {
        return "  Baseboard: <" + bb.note + ">";
    }
    std::string out = "  Baseboard:";
    if (!bb.manufacturer.empty()) {
        out += "\n    manufacturer   : " + bb.manufacturer;
    }
    if (!bb.product.empty()) {
        out += "\n    product        : " + bb.product;
    }
    if (!bb.version.empty()) {
        out += "\n    version        : " + bb.version;
    }
    if (!bb.serial_number.empty()) {
        out += "\n    serial         : <redacted>";
    }
    if (!bb.asset_tag.empty()) {
        out += "\n    asset tag      : " + bb.asset_tag;
    }
    if (!bb.location_in_chassis.empty()) {
        out += "\n    location       : " + bb.location_in_chassis;
    }
    if (bb.chassis_handle != 0) {
        out += "\n    chassis handle : " + std::to_string(bb.chassis_handle);
    }
    return out;
}

std::string describe(const ChassisInfo& ch) {
    if (!ch.available) {
        return "  Chassis: <" + ch.note + ">";
    }
    std::string out = "  Chassis:";
    if (!ch.manufacturer.empty()) {
        out += "\n    manufacturer   : " + ch.manufacturer;
    }
    if (!ch.type.empty()) {
        out += "\n    type           : " + ch.type;
    }
    if (!ch.version.empty()) {
        out += "\n    version        : " + ch.version;
    }
    if (!ch.serial_number.empty()) {
        out += "\n    serial         : <redacted>";
    }
    if (!ch.asset_tag.empty()) {
        out += "\n    asset tag      : " + ch.asset_tag;
    }
    if (!ch.bootup_state.empty()) {
        out += "\n    boot state     : " + ch.bootup_state;
    }
    if (!ch.power_supply_state.empty()) {
        out += "\n    power state    : " + ch.power_supply_state;
    }
    if (!ch.thermal_state.empty()) {
        out += "\n    thermal state  : " + ch.thermal_state;
    }
    if (!ch.security_status.empty()) {
        out += "\n    security       : " + ch.security_status;
    }
    return out;
}

std::string describe(const SystemInfo& sys) {
    if (!sys.available) {
        return "  System: <" + sys.note + ">";
    }
    std::string out = "  System:";
    if (!sys.manufacturer.empty()) {
        out += "\n    manufacturer   : " + sys.manufacturer;
    }
    if (!sys.product_name.empty()) {
        out += "\n    product        : " + sys.product_name;
    }
    if (!sys.version.empty()) {
        out += "\n    version        : " + sys.version;
    }
    if (!sys.serial_number.empty()) {
        out += "\n    serial         : <redacted>";
    }
    if (!sys.uuid.empty()) {
        out += "\n    UUID           : <redacted>";
    }
    if (!sys.sku_number.empty()) {
        out += "\n    SKU            : " + sys.sku_number;
    }
    if (!sys.family.empty()) {
        out += "\n    family         : " + sys.family;
    }
    return out;
}

std::string describe(const MotherboardInfo& mb) {
    std::string out = "Motherboard:";
    out += "\n" + describe(mb.bios);
    out += "\n" + describe(mb.baseboard);
    out += "\n" + describe(mb.chassis);
    out += "\n" + describe(mb.system);
    if (!mb.info_source.empty()) {
        out += "\n  source: " + mb.info_source;
    }
    return out;
}

std::string describe(const GraphicsDriverInfo& driver) {
    if (!driver.available) {
        std::string out = "  Graphics Driver: <";
        out += to_string(driver.id_state);
        out += "> - ";
        out += driver.note;
        return out;
    }
    std::string out = "  Graphics Driver:";
    out += "\n    device instance: ";
    out += driver.device_instance_id;
    out += "\n    version        : ";
    out += driver.driver_version;
    out += "\n    date           : ";
    out += driver.driver_date;
    out += "\n    provider       : ";
    out += driver.provider;
    out += "\n    description    : ";
    out += driver.device_description;
    out += "\n    manufacturer   : ";
    out += driver.manufacturer;
    out += "\n    class          : ";
    out += driver.device_class;
    out += "\n    class GUID     : ";
    out += driver.class_guid;
    out += "\n    INF            : ";
    out += driver.inf_name;
    out += "\n    INF section    : ";
    out += driver.inf_section;
    if (!driver.hardware_ids.empty()) {
        out += "\n    hardware IDs   :";
        for (const auto& id : driver.hardware_ids) {
            out += "\n      ";
            out += id;
        }
    }
    return out;
}

std::string describe(const HardwareInventory& inventory) {
    std::string out;
    if (inventory.cpu.has_value()) {
        out += describe(*inventory.cpu);
    } else {
        out += "CPU: <not detected>";
    }
    out += "\n";
    if (inventory.motherboard.has_value()) {
        out += describe(*inventory.motherboard);
    } else {
        out += "Motherboard: <not detected>";
    }
    out += "\n";
    if (inventory.memory.has_value()) {
        out += describe(*inventory.memory);
    } else {
        out += "RAM: <not detected>";
    }
    out += "\n";
    if (inventory.gpus.empty()) {
        out += "GPU: <none reported>";
    } else {
        for (std::size_t i = 0; i < inventory.gpus.size(); ++i) {
            if (i > 0) {
                out += "\n";
            }
            out += describe(inventory.gpus[i]);
        }
    }
    if (!inventory.graphics_drivers.empty()) {
        out += "\n";
        out += "Graphics Drivers (" + std::to_string(inventory.graphics_drivers.size()) + "):";
        for (const auto& driver : inventory.graphics_drivers) {
            out += "\n" + describe(driver);
        }
    }
    if (!inventory.notes.empty()) {
        out += "\nNotes:";
        for (const std::string& note : inventory.notes) {
            out += "\n  - " + note;
        }
    }
    return out;
}

}  // namespace autooc::hardware