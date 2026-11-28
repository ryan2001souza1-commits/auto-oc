// AutoOC — Windows hardware detection backend (read-only).
//
// Sources used (all read-only, no register programming, no BIOS access):
//   * CPU      : HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0
//                + GetNativeSystemInfo/GetActiveProcessorCount
//   * GPU/iGPU : DXGI (IDXGIFactory1::EnumAdapters1)
//   * RAM      : GlobalMemoryStatusEx
//
// Anything that cannot be read is reported through `notes`; no value is
// ever fabricated.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi1_4.h>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "autooc/hardware/detector.hpp"

namespace autooc::hardware {
namespace {

constexpr wchar_t kCpuRegistryKey[] = L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0";

/// Converts a NUL terminated wide string to UTF-8. Returns "" on failure.
std::string wide_to_utf8(const wchar_t* text) {
    if (text == nullptr || text[0] == L'\0') {
        return {};
    }
    const int required = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
    if (required <= 0) {
        return {};
    }
    std::vector<char> buffer(static_cast<std::size_t>(required), '\0');
    const int written = WideCharToMultiByte(CP_UTF8, 0, text, -1, buffer.data(), required, nullptr, nullptr);
    if (written <= 0) {
        return {};
    }
    return std::string(buffer.data());
}

/// Reads a REG_SZ value from HKLM. Returns "" when absent or unreadable.
std::string read_registry_string(const wchar_t* subkey, const wchar_t* value_name) {
    DWORD type = 0;
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, subkey, value_name, RRF_RT_REG_SZ, &type, nullptr, &bytes) !=
            ERROR_SUCCESS ||
        bytes == 0) {
        return {};
    }
    std::vector<wchar_t> buffer((bytes / sizeof(wchar_t)) + 1, L'\0');
    if (RegGetValueW(HKEY_LOCAL_MACHINE, subkey, value_name, RRF_RT_REG_SZ, &type, buffer.data(),
                     &bytes) != ERROR_SUCCESS) {
        return {};
    }
    return wide_to_utf8(buffer.data());
}

/// Formats a 32 bit value as 0xXXXXXXXX (used in notes only).
std::string to_hex(const std::uint32_t value) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string out = "0x";
    for (int shift = 28; shift >= 0; shift -= 4) {
        out.push_back(kHex[(value >> static_cast<unsigned>(shift)) & 0xFu]);
    }
    return out;
}

std::optional<CpuInfo> detect_cpu(std::vector<std::string>& notes) {
    CpuInfo info;
    info.vendor_identifier = read_registry_string(kCpuRegistryKey, L"VendorIdentifier");
    info.brand = read_registry_string(kCpuRegistryKey, L"ProcessorNameString");
    info.identifier = read_registry_string(kCpuRegistryKey, L"Identifier");

    if (info.vendor_identifier.empty() && info.brand.empty()) {
        notes.emplace_back(
            "CPU: registry key HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0 could not be read");
        return std::nullopt;
    }

    info.vendor = classify_cpu_vendor(info.vendor_identifier);
    if (info.vendor == CpuVendor::unknown && !info.vendor_identifier.empty()) {
        notes.push_back("CPU: vendor string '" + info.vendor_identifier +
                        "' is not recognised and is reported as unknown");
    }

    SYSTEM_INFO system_info{};
    GetNativeSystemInfo(&system_info);  // documented as infallible
    switch (system_info.wProcessorArchitecture) {
        case PROCESSOR_ARCHITECTURE_INTEL:
            info.architecture = CpuArchitecture::x86;
            break;
        case PROCESSOR_ARCHITECTURE_AMD64:
            info.architecture = CpuArchitecture::x64;
            break;
        case PROCESSOR_ARCHITECTURE_ARM:
            info.architecture = CpuArchitecture::arm;
            break;
        case PROCESSOR_ARCHITECTURE_ARM64:
            info.architecture = CpuArchitecture::arm64;
            break;
        default:
            info.architecture = CpuArchitecture::unknown;
            break;
    }

    DWORD logical = GetActiveProcessorCount(ALL_PROCESSOR_GROUPS);
    if (logical == 0) {
        logical = system_info.dwNumberOfProcessors;
    }
    info.logical_core_count = static_cast<std::uint32_t>(logical);
    if (info.logical_core_count == 0) {
        notes.emplace_back("CPU: logical core count could not be determined");
    }
    return info;
}

void detect_memory(HardwareInventory& inventory) {
    MEMORYSTATUSEX status{};
    status.dwLength = sizeof(status);
    if (GlobalMemoryStatusEx(&status) == FALSE) {
        inventory.notes.emplace_back("RAM: GlobalMemoryStatusEx failed; no memory data reported");
        return;
    }
    MemoryInfo memory;
    memory.total_physical_bytes = static_cast<std::uint64_t>(status.ullTotalPhys);
    memory.available_physical_bytes = static_cast<std::uint64_t>(status.ullAvailPhys);
    inventory.memory = memory;
}

void detect_gpus(HardwareInventory& inventory) {
    IDXGIFactory1* factory = nullptr;
    const HRESULT hr = CreateDXGIFactory1(IID_PPV_ARGS(&factory));
    if (FAILED(hr) || factory == nullptr) {
        inventory.notes.push_back("GPU: CreateDXGIFactory1 failed with HRESULT " + to_hex(static_cast<std::uint32_t>(hr)));
        return;
    }

    for (UINT index = 0;; ++index) {
        IDXGIAdapter1* adapter = nullptr;
        const HRESULT enum_hr = factory->EnumAdapters1(index, &adapter);
        if (enum_hr == DXGI_ERROR_NOT_FOUND) {
            break;
        }
        if (FAILED(enum_hr) || adapter == nullptr) {
            inventory.notes.push_back("GPU: EnumAdapters1 failed with HRESULT " +
                                      to_hex(static_cast<std::uint32_t>(enum_hr)));
            break;
        }

        DXGI_ADAPTER_DESC1 desc{};
        const HRESULT desc_hr = adapter->GetDesc1(&desc);
        adapter->Release();
        if (FAILED(desc_hr)) {
            inventory.notes.push_back("GPU: IDXGIAdapter1::GetDesc1 failed with HRESULT " +
                                      to_hex(static_cast<std::uint32_t>(desc_hr)));
            continue;
        }

        GpuInfo gpu;
        gpu.vendor_id = static_cast<std::uint32_t>(desc.VendorId);
        gpu.device_id = static_cast<std::uint32_t>(desc.DeviceId);
        gpu.name = wide_to_utf8(desc.Description);
        gpu.dedicated_video_memory_bytes = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
        gpu.shared_memory_bytes = static_cast<std::uint64_t>(desc.SharedSystemMemory);
        gpu.software_adapter = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        gpu.vendor = classify_gpu_vendor(gpu.vendor_id);
        gpu.kind = classify_gpu_kind(gpu.dedicated_video_memory_bytes, gpu.shared_memory_bytes,
                                     gpu.software_adapter);
        if (gpu.vendor == GpuVendor::unknown) {
            inventory.notes.push_back("GPU: adapter '" + gpu.name + "' has an unknown PCI vendor id " +
                                      to_hex(gpu.vendor_id));
        }
        if (gpu.kind == GpuKind::unknown) {
            inventory.notes.push_back("GPU: adapter '" + gpu.name +
                                      "' could not be classified as discrete or integrated");
        }
        inventory.gpus.push_back(std::move(gpu));
    }
    factory->Release();
}

class WindowsHardwareDetector final : public IHardwareDetector {
public:
    [[nodiscard]] std::string backend_name() const override { return "windows"; }

    [[nodiscard]] HardwareInventory detect() const override {
        HardwareInventory inventory;
        std::optional<CpuInfo> cpu = detect_cpu(inventory.notes);
        if (cpu.has_value()) {
            inventory.cpu = std::move(cpu);
        }
        detect_memory(inventory);
        detect_gpus(inventory);
        if (inventory.empty()) {
            inventory.notes.emplace_back("hardware detection returned no component");
        }
        return inventory;
    }
};

}  // namespace

std::unique_ptr<IHardwareDetector> create_hardware_detector() {
    return std::make_unique<WindowsHardwareDetector>();
}

}  // namespace autooc::hardware
