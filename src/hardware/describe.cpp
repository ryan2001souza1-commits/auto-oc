#include "autooc/hardware/cpu.hpp"
#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/inventory.hpp"
#include "autooc/hardware/memory.hpp"

namespace autooc::hardware {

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

std::string describe(const CpuInfo& cpu) {
    std::string out = "CPU: ";
    out += cpu.brand.empty() ? std::string("<not reported by platform>") : cpu.brand;
    out += "\n  vendor        : ";
    out += to_string(cpu.vendor);
    if (!cpu.vendor_identifier.empty()) {
        out += " (" + cpu.vendor_identifier + ")";
    }
    out += "\n  architecture  : ";
    out += to_string(cpu.architecture);
    out += "\n  logical cores : " + std::to_string(cpu.logical_core_count);
    if (!cpu.identifier.empty()) {
        out += "\n  identifier    : " + cpu.identifier;
    }
    return out;
}

std::string describe(const GpuInfo& gpu) {
    std::string out = "GPU: ";
    out += gpu.name.empty() ? std::string("<not reported by platform>") : gpu.name;
    out += "\n  vendor        : ";
    out += to_string(gpu.vendor);
    out += " (0x";
    constexpr char kHex[] = "0123456789ABCDEF";
    out += kHex[(gpu.vendor_id >> 12) & 0xF];
    out += kHex[(gpu.vendor_id >> 8) & 0xF];
    out += kHex[(gpu.vendor_id >> 4) & 0xF];
    out += kHex[gpu.vendor_id & 0xF];
    out += ")";
    out += "\n  kind          : ";
    out += to_string(gpu.kind);
    if (gpu.software_adapter) {
        out += " (software adapter)";
    }
    out += "\n  video memory  : " + std::to_string(gpu.dedicated_video_memory_bytes);
    out += " bytes dedicated / " + std::to_string(gpu.shared_memory_bytes);
    out += " bytes shared";
    return out;
}

std::string describe(const MemoryInfo& memory) {
    std::string out = "RAM: total=" + std::to_string(memory.total_physical_bytes);
    out += " bytes, available=" + std::to_string(memory.available_physical_bytes);
    out += " bytes";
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
    if (!inventory.notes.empty()) {
        out += "\nNotes:";
        for (const std::string& note : inventory.notes) {
            out += "\n  - " + note;
        }
    }
    return out;
}

}  // namespace autooc::hardware
