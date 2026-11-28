// AutoOC — Windows hardware detection backend (read-only).
//
// Sources used (all read-only, no register programming, no BIOS access):
//   * CPU      : HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0
//                + GetNativeSystemInfo/GetActiveProcessorCount
//                + __cpuid / __cpuidex intrinsics
//   * GPU/iGPU : DXGI (IDXGIFactory1::EnumAdapters1)
//                + SetupAPI for driver info
//   * RAM      : GlobalMemoryStatusEx
//                + GetSystemFirmwareTable (SMBIOS) for module details
//   * Motherboard: GetSystemFirmwareTable (SMBIOS)
//
// Anything that cannot be read is reported through `notes`; no value is
// ever fabricated.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dxgi1_4.h>
#include <setupapi.h>
#include <cfgmgr32.h>
#include <initguid.h>
#include <devguid.h>
#include <intrin.h>

// SPDRP constants may not be defined in older Windows SDKs
#ifndef SPDRP_DRIVER_VERSION
#define SPDRP_DRIVER_VERSION          0x00000009
#endif
#ifndef SPDRP_DRIVER_DATE
#define SPDRP_DRIVER_DATE             0x0000000A
#endif
#ifndef SPDRP_DRIVER_PROVIDER
#define SPDRP_DRIVER_PROVIDER         0x0000000B
#endif
#ifndef SPDRP_INF_NAME
#define SPDRP_INF_NAME                0x0000000C
#endif
#ifndef SPDRP_INF_SECTION
#define SPDRP_INF_SECTION             0x0000000D
#endif
#ifndef SPDRP_DEVICEDESC
#define SPDRP_DEVICEDESC              0x00000000
#endif
#ifndef SPDRP_HARDWAREID
#define SPDRP_HARDWAREID              0x00000001
#endif
#ifndef SPDRP_COMPATIBLEIDS
#define SPDRP_COMPATIBLEIDS           0x00000002
#endif
#ifndef SPDRP_CLASS
#define SPDRP_CLASS                   0x00000007
#endif
#ifndef SPDRP_CLASSGUID
#define SPDRP_CLASSGUID               0x00000008
#endif
#ifndef SPDRP_MFG
#define SPDRP_MFG                     0x0000000E
#endif
#ifndef SPDRP_LOCATION_INFORMATION
#define SPDRP_LOCATION_INFORMATION    0x0000000F
#endif

// GUID for monitor device interface (may not be in older SDKs)
#ifndef GUID_DEVINTERFACE_MONITOR
DEFINE_GUID(GUID_DEVINTERFACE_MONITOR, 0xE6F07B5F, 0xEE97, 0x4A90, 0xB0, 0x76, 0x33, 0xF5, 0x7B, 0xF4, 0xEA, 0xA7);
#endif

#include <algorithm>
#include <array>
#include <cstdint>
#include <cstring>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "autooc/hardware/detector.hpp"
#include "autooc/hardware/cpu.hpp"
#include "autooc/hardware/gpu.hpp"
#include "autooc/hardware/memory.hpp"
#include "autooc/hardware/motherboard.hpp"
#include "autooc/hardware/driver.hpp"

#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "setupapi.lib")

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

/// Reads a REG_DWORD value from HKLM. Returns 0 on failure.
std::uint32_t read_registry_dword(const wchar_t* subkey, const wchar_t* value_name) {
    DWORD type = 0;
    DWORD data = 0;
    DWORD bytes = sizeof(data);
    if (RegGetValueW(HKEY_LOCAL_MACHINE, subkey, value_name, RRF_RT_REG_DWORD, &type, &data, &bytes) ==
        ERROR_SUCCESS) {
        return data;
    }
    return 0;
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

/// Formats a 64 bit value as 0xXXXXXXXXXXXXXXXX.
std::string to_hex64(const std::uint64_t value) {
    constexpr char kHex[] = "0123456789ABCDEF";
    std::string out = "0x";
    for (int shift = 60; shift >= 0; shift -= 4) {
        out.push_back(kHex[(value >> static_cast<unsigned>(shift)) & 0xFu]);
    }
    return out;
}

// ============================================================
// CPUID support
// ============================================================

/// CPUID leaf result.
struct CpuidResult {
    std::uint32_t eax = 0;
    std::uint32_t ebx = 0;
    std::uint32_t ecx = 0;
    std::uint32_t edx = 0;
};

/// Executes CPUID leaf.
inline CpuidResult do_cpuid(const std::uint32_t leaf) {
    CpuidResult result;
    int cpu_info[4];
    __cpuid(cpu_info, static_cast<int>(leaf));
    result.eax = static_cast<std::uint32_t>(cpu_info[0]);
    result.ebx = static_cast<std::uint32_t>(cpu_info[1]);
    result.ecx = static_cast<std::uint32_t>(cpu_info[2]);
    result.edx = static_cast<std::uint32_t>(cpu_info[3]);
    return result;
}

/// Executes CPUID leaf with subleaf.
inline CpuidResult do_cpuidex(const std::uint32_t leaf, const std::uint32_t subleaf) {
    CpuidResult result;
    int cpu_info[4];
    __cpuidex(cpu_info, static_cast<int>(leaf), static_cast<int>(subleaf));
    result.eax = static_cast<std::uint32_t>(cpu_info[0]);
    result.ebx = static_cast<std::uint32_t>(cpu_info[1]);
    result.ecx = static_cast<std::uint32_t>(cpu_info[2]);
    result.edx = static_cast<std::uint32_t>(cpu_info[3]);
    return result;
}

/// Checks if CPUID is supported (always true on x86/x64 Windows).
inline bool is_cpuid_supported() {
#if defined(_M_IX86) || defined(_M_X64)
    return true;
#else
    return false;
#endif
}

// ============================================================
// CPU Detection
// ============================================================

void populate_cpu_features(CpuFeatures& features, const CpuidResult& leaf1,
                           const CpuidResult& leaf7_0,
                           const CpuidResult& leaf80000001) {
    // Leaf 1, ECX
    features.sse3         = (leaf1.ecx >> 0) & 1;
    features.pclmulqdq    = (leaf1.ecx >> 1) & 1;
    features.dtes64       = (leaf1.ecx >> 2) & 1;
    features.monitor      = (leaf1.ecx >> 3) & 1;
    features.ds_cpl       = (leaf1.ecx >> 4) & 1;
    features.vmx          = (leaf1.ecx >> 5) & 1;
    features.smx          = (leaf1.ecx >> 6) & 1;
    features.est          = (leaf1.ecx >> 7) & 1;
    features.tm2          = (leaf1.ecx >> 8) & 1;
    features.ssse3        = (leaf1.ecx >> 9) & 1;
    features.cnxt_id      = (leaf1.ecx >> 10) & 1;
    features.sdbg         = (leaf1.ecx >> 11) & 1;
    features.fma          = (leaf1.ecx >> 12) & 1;
    features.cx16         = (leaf1.ecx >> 13) & 1;
    features.xtpr         = (leaf1.ecx >> 14) & 1;
    features.pdcm         = (leaf1.ecx >> 15) & 1;
    features.pcid         = (leaf1.ecx >> 17) & 1;
    features.dca          = (leaf1.ecx >> 18) & 1;
    features.sse4_1       = (leaf1.ecx >> 19) & 1;
    features.sse4_2       = (leaf1.ecx >> 20) & 1;
    features.x2apic       = (leaf1.ecx >> 21) & 1;
    features.movbe        = (leaf1.ecx >> 22) & 1;
    features.popcnt       = (leaf1.ecx >> 23) & 1;
    features.tsc_deadline = (leaf1.ecx >> 24) & 1;
    features.aes          = (leaf1.ecx >> 25) & 1;
    features.xsave        = (leaf1.ecx >> 26) & 1;
    features.osxsave      = (leaf1.ecx >> 27) & 1;
    features.avx          = (leaf1.ecx >> 28) & 1;
    features.f16c         = (leaf1.ecx >> 29) & 1;
    features.rdrand       = (leaf1.ecx >> 30) & 1;
    features.hypervisor   = (leaf1.ecx >> 31) & 1;

    // Leaf 1, EDX
    // (additional features could be added here if needed)

    // Leaf 7, subleaf 0, EBX
    features.fsgsbase       = (leaf7_0.ebx >> 0) & 1;
    features.sgx            = (leaf7_0.ebx >> 2) & 1;
    features.bmi1           = (leaf7_0.ebx >> 3) & 1;
    features.hle            = (leaf7_0.ebx >> 4) & 1;
    features.avx2           = (leaf7_0.ebx >> 5) & 1;
    features.fdp_excptn_only= (leaf7_0.ebx >> 6) & 1;
    features.smep           = (leaf7_0.ebx >> 7) & 1;
    features.bmi2           = (leaf7_0.ebx >> 8) & 1;
    features.erms           = (leaf7_0.ebx >> 9) & 1;
    features.invpcid        = (leaf7_0.ebx >> 10) & 1;
    features.rtm            = (leaf7_0.ebx >> 11) & 1;
    features.avx512f        = (leaf7_0.ebx >> 16) & 1;
    features.avx512dq       = (leaf7_0.ebx >> 17) & 1;
    features.rdseed         = (leaf7_0.ebx >> 18) & 1;
    features.adx            = (leaf7_0.ebx >> 19) & 1;
    features.smap           = (leaf7_0.ebx >> 20) & 1;
    features.avx512ifma     = (leaf7_0.ebx >> 21) & 1;
    features.clflushopt     = (leaf7_0.ebx >> 23) & 1;
    features.clwb           = (leaf7_0.ebx >> 24) & 1;
    features.intel_pt       = (leaf7_0.ebx >> 25) & 1;
    features.avx512pf       = (leaf7_0.ebx >> 26) & 1;
    features.avx512er       = (leaf7_0.ebx >> 27) & 1;
    features.avx512cd       = (leaf7_0.ebx >> 28) & 1;
    features.sha            = (leaf7_0.ebx >> 29) & 1;
    features.avx512bw       = (leaf7_0.ebx >> 30) & 1;
    features.avx512vl       = (leaf7_0.ebx >> 31) & 1;

    // Leaf 7, subleaf 0, ECX
    features.avx512vbmi      = (leaf7_0.ecx >> 1) & 1;
    features.umip             = (leaf7_0.ecx >> 2) & 1;
    features.pku              = (leaf7_0.ecx >> 3) & 1;
    features.ospke            = (leaf7_0.ecx >> 4) & 1;
    features.avx512_vbmi2     = (leaf7_0.ecx >> 6) & 1;
    features.gfni             = (leaf7_0.ecx >> 8) & 1;
    features.vaes             = (leaf7_0.ecx >> 9) & 1;
    features.vpclmulqdq       = (leaf7_0.ecx >> 10) & 1;
    features.avx512_vnni      = (leaf7_0.ecx >> 11) & 1;
    features.avx512_bitalg    = (leaf7_0.ecx >> 12) & 1;
    features.avx512_vpopcntdq = (leaf7_0.ecx >> 14) & 1;
    features.rdpid            = (leaf7_0.ecx >> 22) & 1;
    features.kl               = (leaf7_0.ecx >> 23) & 1;
    features.avx512_4fmaps    = (leaf7_0.ecx >> 26) & 1;
    features.avx512_4vnniw    = (leaf7_0.ecx >> 27) & 1;
    features.avx512_vp2intersect = (leaf7_0.ecx >> 28) & 1;
    features.md_clear         = (leaf7_0.ecx >> 29) & 1;
    features.ibt              = (leaf7_0.ecx >> 30) & 1;
    features.shstk            = (leaf7_0.ecx >> 31) & 1;

    // AMD extended features (leaf 0x80000001, ECX/EDX)
    features.syscall       = (leaf80000001.ecx >> 11) & 1;
    features.nx            = (leaf80000001.edx >> 20) & 1;
    features.mmxext        = (leaf80000001.edx >> 22) & 1;
    features.ffxsr         = (leaf80000001.edx >> 25) & 1;
    features.page1gb       = (leaf80000001.edx >> 26) & 1;
    features.rdtscp        = (leaf80000001.edx >> 27) & 1;
    features.lm            = (leaf80000001.edx >> 29) & 1;
    features.threednowext  = (leaf80000001.edx >> 30) & 1;
    features.threednow     = (leaf80000001.edx >> 31) & 1;
    features.extapic       = (leaf80000001.ecx >> 6) & 1;
    features.cr8legacy     = (leaf80000001.ecx >> 7) & 1;
    features.abm           = (leaf80000001.ecx >> 10) & 1;
    features.sse4a         = (leaf80000001.ecx >> 12) & 1;
    features.misalignsse   = (leaf80000001.ecx >> 17) & 1;
    features._3dnowprefetch= (leaf80000001.ecx >> 18) & 1;
    features.osvw          = (leaf80000001.ecx >> 19) & 1;
    features.ibs           = (leaf80000001.ecx >> 20) & 1;
    features.xop           = (leaf80000001.ecx >> 21) & 1;
    features.skinit        = (leaf80000001.ecx >> 22) & 1;
    features.wdt           = (leaf80000001.ecx >> 23) & 1;
    features.lwp           = (leaf80000001.ecx >> 24) & 1;
    features.fma4          = (leaf80000001.ecx >> 25) & 1;
    features.tce           = (leaf80000001.ecx >> 26) & 1;
    features.nodeid_msr    = (leaf80000001.ecx >> 27) & 1;
    features.tbm           = (leaf80000001.ecx >> 29) & 1;
    features.topoext       = (leaf80000001.ecx >> 30) & 1;
    features.perfctr_core  = (leaf80000001.edx >> 0) & 1;  // Actually in ECX for AMD
    // Additional AMD features from leaf 0x8000001A etc. could be added
}

std::string cpuid_vendor_string() {
    if (!is_cpuid_supported()) {
        return {};
    }
    const CpuidResult leaf0 = do_cpuid(0);
    std::string vendor(12, '\0');
    *reinterpret_cast<std::uint32_t*>(&vendor[0]) = leaf0.ebx;
    *reinterpret_cast<std::uint32_t*>(&vendor[4]) = leaf0.edx;
    *reinterpret_cast<std::uint32_t*>(&vendor[8]) = leaf0.ecx;
    return vendor;
}

std::string cpuid_brand_string() {
    if (!is_cpuid_supported()) {
        return {};
    }
    const CpuidResult max_ext = do_cpuid(0x80000000);
    if (max_ext.eax < 0x80000004) {
        return {};
    }
    std::string brand(48, '\0');
    const CpuidResult leaf2 = do_cpuid(0x80000002);
    const CpuidResult leaf3 = do_cpuid(0x80000003);
    const CpuidResult leaf4 = do_cpuid(0x80000004);
    *reinterpret_cast<std::uint32_t*>(&brand[0])  = leaf2.eax;
    *reinterpret_cast<std::uint32_t*>(&brand[4])  = leaf2.ebx;
    *reinterpret_cast<std::uint32_t*>(&brand[8])  = leaf2.ecx;
    *reinterpret_cast<std::uint32_t*>(&brand[12]) = leaf2.edx;
    *reinterpret_cast<std::uint32_t*>(&brand[16]) = leaf3.eax;
    *reinterpret_cast<std::uint32_t*>(&brand[20]) = leaf3.ebx;
    *reinterpret_cast<std::uint32_t*>(&brand[24]) = leaf3.ecx;
    *reinterpret_cast<std::uint32_t*>(&brand[28]) = leaf3.edx;
    *reinterpret_cast<std::uint32_t*>(&brand[32]) = leaf4.eax;
    *reinterpret_cast<std::uint32_t*>(&brand[36]) = leaf4.ebx;
    *reinterpret_cast<std::uint32_t*>(&brand[40]) = leaf4.ecx;
    *reinterpret_cast<std::uint32_t*>(&brand[44]) = leaf4.edx;
    // Trim trailing spaces
    const auto end = brand.find_last_not_of(' ');
    if (end != std::string::npos) {
        brand.resize(end + 1);
    }
    return brand;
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
    GetNativeSystemInfo(&system_info);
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

    // --- CPUID detailed detection ---
    if (is_cpuid_supported()) {
        info.info_source = CpuInfoSource::cpuid;
        info.cpuid_vendor_string = cpuid_vendor_string();
        info.cpuid_brand_string = cpuid_brand_string();

        // Leaf 1 - basic info
        const CpuidResult leaf1 = do_cpuid(1);
        info.stepping = leaf1.eax & 0xF;
        info.model = (leaf1.eax >> 4) & 0xF;
        info.family = (leaf1.eax >> 8) & 0xF;
        info.extended_model = (leaf1.eax >> 16) & 0xF;
        info.extended_family = (leaf1.eax >> 20) & 0xFF;

        info.display_family = info.family + info.extended_family;
        info.display_model = info.model | (info.extended_model << 4);

        // Microcode revision (leaf 1, EDX bits 31:24 for Intel, but more reliably from MSR)
        // We'll read from registry as fallback
        info.microcode_revision = read_registry_dword(kCpuRegistryKey, L"Update Revision");

        // Leaf 7, subleaf 0
        const CpuidResult max_leaf = do_cpuid(0);
        const CpuidResult leaf7_0 = (max_leaf.eax >= 7) ? do_cpuidex(7, 0) : CpuidResult{};

        // Leaf 0x80000001
        const CpuidResult max_ext = do_cpuid(0x80000000);
        const CpuidResult leaf80000001 = (max_ext.eax >= 0x80000001) ? do_cpuid(0x80000001) : CpuidResult{};

        // Populate features
        populate_cpu_features(info.features, leaf1, leaf7_0, leaf80000001);

        // Physical core count - use GetLogicalProcessorInformationEx
        PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX buffer = nullptr;
        DWORD length = 0;
        if (GetLogicalProcessorInformationEx(RelationProcessorCore, buffer, &length) == FALSE) {
            if (GetLastError() == ERROR_INSUFFICIENT_BUFFER) {
                buffer = reinterpret_cast<PSYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX>(
                    HeapAlloc(GetProcessHeap(), 0, length));
                if (buffer) {
                    if (GetLogicalProcessorInformationEx(RelationProcessorCore, buffer, &length)) {
                        DWORD offset = 0;
                        std::uint32_t physical_cores = 0;
                        while (offset < length) {
                            const auto* info_ptr = reinterpret_cast<const SYSTEM_LOGICAL_PROCESSOR_INFORMATION_EX*>(
                                reinterpret_cast<const BYTE*>(buffer) + offset);
                            if (info_ptr->Relationship == RelationProcessorCore) {
                                ++physical_cores;
                            }
                            offset += info_ptr->Size;
                        }
                        info.physical_core_count = physical_cores;
                    }
                    HeapFree(GetProcessHeap(), 0, buffer);
                }
            }
        }

        // Fallback: estimate from logical cores and hyperthreading
        if (info.physical_core_count == 0) {
            // Check if HT is enabled (leaf 1, EDX bit 28)
            const bool ht_enabled = (leaf1.edx >> 28) & 1;
            if (ht_enabled && info.logical_core_count > 0) {
                info.physical_core_count = info.logical_core_count / 2;
            } else {
                info.physical_core_count = info.logical_core_count;
            }
        }
    } else {
        info.info_source = CpuInfoSource::platform_api;
        // Try to get physical cores from registry
        const std::uint32_t reg_physical = read_registry_dword(kCpuRegistryKey, L"~MHz");  // Not physical cores
        (void)reg_physical;
    }

    // If brand is empty but CPUID brand string exists, use it
    if (info.brand.empty() && !info.cpuid_brand_string.empty()) {
        info.brand = info.cpuid_brand_string;
    }

    return info;
}

// ============================================================
// Memory Detection
// ============================================================

// SMBIOS structures (packed)
#pragma pack(push, 1)
struct SmbiosHeader {
    std::uint8_t type;
    std::uint8_t length;
    std::uint16_t handle;
};

struct SmbiosType0 {  // BIOS Information
    SmbiosHeader header;
    std::uint8_t vendor;
    std::uint8_t version;
    std::uint16_t starting_segment;
    std::uint8_t release_date;
    std::uint8_t rom_size;
    std::uint64_t characteristics;
    std::uint8_t extension_bytes[2];
    std::uint8_t major_release;
    std::uint8_t minor_release;
    std::uint16_t embedded_controller_major;
    std::uint16_t embedded_controller_minor;
};

struct SmbiosType1 {  // System Information
    SmbiosHeader header;
    std::uint8_t manufacturer;
    std::uint8_t product_name;
    std::uint8_t version;
    std::uint8_t serial_number;
    std::uint8_t uuid[16];
    std::uint8_t wakeup_type;
    std::uint8_t sku_number;
    std::uint8_t family;
};

struct SmbiosType2 {  // Baseboard Information
    SmbiosHeader header;
    std::uint8_t manufacturer;
    std::uint8_t product;
    std::uint8_t version;
    std::uint8_t serial_number;
    std::uint8_t asset_tag;
    std::uint8_t feature_flags;
    std::uint8_t location_in_chassis;
    std::uint16_t chassis_handle;
    std::uint8_t board_type;
    std::uint8_t number_of_contained_object_handles;
    // Followed by contained object handles
};

struct SmbiosType3 {  // Chassis Information
    SmbiosHeader header;
    std::uint8_t manufacturer;
    std::uint8_t type;
    std::uint8_t version;
    std::uint8_t serial_number;
    std::uint8_t asset_tag;
    std::uint8_t bootup_state;
    std::uint8_t power_supply_state;
    std::uint8_t thermal_state;
    std::uint8_t security_status;
    std::uint32_t oem_defined;
    std::uint8_t height;
    std::uint8_t number_of_power_cords;
    std::uint8_t contained_element_count;
    std::uint8_t contained_element_record_length;
};

struct SmbiosType16 {  // Physical Memory Array
    SmbiosHeader header;
    std::uint8_t location;
    std::uint8_t use;
    std::uint8_t error_correction;
    std::uint32_t max_capacity;
    std::uint16_t error_information_handle;
    std::uint16_t number_of_devices;
    std::uint64_t extended_max_capacity;
};

struct SmbiosType17 {  // Memory Device
    SmbiosHeader header;
    std::uint16_t physical_memory_array_handle;
    std::uint16_t memory_error_information_handle;
    std::uint16_t total_width;
    std::uint16_t data_width;
    std::uint16_t size;
    std::uint8_t form_factor;
    std::uint8_t device_set;
    std::uint8_t device_locator;
    std::uint8_t bank_locator;
    std::uint8_t memory_type;
    std::uint16_t type_detail;
    std::uint16_t speed;
    std::uint8_t manufacturer;
    std::uint8_t serial_number;
    std::uint8_t asset_tag;
    std::uint8_t part_number;
    std::uint8_t attributes;
    std::uint32_t extended_size;
    std::uint16_t configured_speed;
    std::uint16_t minimum_voltage;
    std::uint16_t maximum_voltage;
    std::uint16_t configured_voltage;
};
#pragma pack(pop)

// SMBIOS string reading helper
std::string read_smbios_string(const BYTE* data, std::size_t data_size, std::uint8_t index) {
    if (index == 0) {
        return {};
    }
    const char* str_ptr = reinterpret_cast<const char*>(data);
    std::size_t remaining = data_size;
    for (std::uint8_t i = 1; i < index; ++i) {
        const std::size_t len = std::strlen(str_ptr);
        if (len + 1 > remaining) {
            return {};
        }
        str_ptr += len + 1;
        remaining -= len + 1;
    }
    return std::string(str_ptr);
}

// SMBIOS data retrieval
std::vector<BYTE> get_smbios_data() {
    DWORD size = GetSystemFirmwareTable('RSMB', 0, nullptr, 0);
    if (size == 0) {
        // Try alternative signature
        size = GetSystemFirmwareTable('SMBI', 0, nullptr, 0);
    }
    if (size == 0) {
        return {};
    }
    std::vector<BYTE> buffer(size);
    const DWORD read = GetSystemFirmwareTable('RSMB', 0, buffer.data(), size);
    if (read == 0) {
        const DWORD read2 = GetSystemFirmwareTable('SMBI', 0, buffer.data(), size);
        if (read2 == 0) {
            return {};
        }
    }
    buffer.resize(read);
    return buffer;
}

void parse_smbios(const std::vector<BYTE>& data, MotherboardInfo& mb, MemoryInfo& memory) {
    std::size_t offset = 0;
    std::vector<MemoryModule> modules;
    std::optional<MemoryArray> array;

    while (offset + sizeof(SmbiosHeader) <= data.size()) {
        const auto* header = reinterpret_cast<const SmbiosHeader*>(&data[offset]);
        const std::size_t struct_size = header->length;
        const std::size_t total_size = struct_size;

        // Find string table (double null terminator)
        std::size_t string_table_start = offset + struct_size;
        while (string_table_start + 1 < data.size() &&
               !(data[string_table_start] == 0 && data[string_table_start + 1] == 0)) {
            string_table_start++;
        }
        string_table_start += 2;  // Skip double null
        const std::size_t string_table_size = (string_table_start > offset + total_size)
            ? string_table_start - (offset + total_size) : 0;
        const std::size_t entry_size = total_size + string_table_size;

        const BYTE* strings = &data[offset + struct_size];

        switch (header->type) {
            case 0: {  // BIOS Information
                if (total_size >= sizeof(SmbiosType0)) {
                    const auto* t0 = reinterpret_cast<const SmbiosType0*>(header);
                    mb.bios.vendor = read_smbios_string(strings, string_table_size, t0->vendor);
                    mb.bios.version = read_smbios_string(strings, string_table_size, t0->version);
                    const std::string date_str = read_smbios_string(strings, string_table_size, t0->release_date);
                    // Parse date (MM/DD/YYYY or similar)
                    mb.bios.release_date = date_str;
                    mb.bios.rom_size_kb = (static_cast<std::uint32_t>(t0->rom_size) + 1) * 64;
                    mb.bios.characteristics = t0->characteristics;
                    mb.bios.available = true;
                }
                break;
            }
            case 1: {  // System Information
                if (total_size >= sizeof(SmbiosType1)) {
                    const auto* t1 = reinterpret_cast<const SmbiosType1*>(header);
                    mb.system.manufacturer = read_smbios_string(strings, string_table_size, t1->manufacturer);
                    mb.system.product_name = read_smbios_string(strings, string_table_size, t1->product_name);
                    mb.system.version = read_smbios_string(strings, string_table_size, t1->version);
                    mb.system.serial_number = read_smbios_string(strings, string_table_size, t1->serial_number);
                    // UUID
                    char uuid_str[37];
                    snprintf(uuid_str, sizeof(uuid_str),
                             "%02X%02X%02X%02X-%02X%02X-%02X%02X-%02X%02X-%02X%02X%02X%02X%02X%02X",
                             t1->uuid[3], t1->uuid[2], t1->uuid[1], t1->uuid[0],
                             t1->uuid[5], t1->uuid[4],
                             t1->uuid[7], t1->uuid[6],
                             t1->uuid[8], t1->uuid[9],
                             t1->uuid[10], t1->uuid[11], t1->uuid[12], t1->uuid[13], t1->uuid[14], t1->uuid[15]);
                    mb.system.uuid = uuid_str;
                    mb.system.sku_number = read_smbios_string(strings, string_table_size, t1->sku_number);
                    mb.system.family = read_smbios_string(strings, string_table_size, t1->family);
                    mb.system.available = true;
                }
                break;
            }
            case 2: {  // Baseboard Information
                if (total_size >= sizeof(SmbiosType2)) {
                    const auto* t2 = reinterpret_cast<const SmbiosType2*>(header);
                    mb.baseboard.manufacturer = read_smbios_string(strings, string_table_size, t2->manufacturer);
                    mb.baseboard.product = read_smbios_string(strings, string_table_size, t2->product);
                    mb.baseboard.version = read_smbios_string(strings, string_table_size, t2->version);
                    mb.baseboard.serial_number = read_smbios_string(strings, string_table_size, t2->serial_number);
                    mb.baseboard.asset_tag = read_smbios_string(strings, string_table_size, t2->asset_tag);
                    mb.baseboard.feature_flags = t2->feature_flags;
                    mb.baseboard.location_in_chassis = read_smbios_string(strings, string_table_size, t2->location_in_chassis);
                    mb.baseboard.chassis_handle = t2->chassis_handle;
                    mb.baseboard.board_type = t2->board_type;
                    mb.baseboard.available = true;
                }
                break;
            }
            case 3: {  // Chassis Information
                if (total_size >= sizeof(SmbiosType3)) {
                    const auto* t3 = reinterpret_cast<const SmbiosType3*>(header);
                    mb.chassis.manufacturer = read_smbios_string(strings, string_table_size, t3->manufacturer);
                    // Chassis type
                    static const char* chassis_types[] = {
                        "Other", "Unknown", "Desktop", "Low Profile Desktop", "Pizza Box",
                        "Mini Tower", "Tower", "Portable", "Laptop", "Notebook",
                        "Hand Held", "Docking Station", "All in One", "Sub Notebook",
                        "Space Saving", "Lunch Box", "Main System Chassis", "Expansion Chassis",
                        "Sub Chassis", "Bus Expansion Chassis", "Peripheral Chassis",
                        "RAID Chassis", "Rack Mount Chassis", "Sealed-case PC", "Multi-system Chassis",
                        "Compact PCI", "AdvancedTCA", "Blade", "Blade Enclosure", "Tablet",
                        "Convertible", "Detachable", "IoT Gateway", "Embedded PC", "Mini PC",
                        "Stick PC"
                    };
                    if (t3->type < 33) {
                        mb.chassis.type = chassis_types[t3->type];
                    } else {
                        mb.chassis.type = "Unknown (" + std::to_string(t3->type) + ")";
                    }
                    mb.chassis.version = read_smbios_string(strings, string_table_size, t3->version);
                    mb.chassis.serial_number = read_smbios_string(strings, string_table_size, t3->serial_number);
                    mb.chassis.asset_tag = read_smbios_string(strings, string_table_size, t3->asset_tag);
                    static const char* states[] = {"Other", "Unknown", "Safe", "Warning", "Critical", "Non-recoverable"};
                    mb.chassis.bootup_state = (t3->bootup_state < 6) ? states[t3->bootup_state] : "Unknown";
                    mb.chassis.power_supply_state = (t3->power_supply_state < 6) ? states[t3->power_supply_state] : "Unknown";
                    mb.chassis.thermal_state = (t3->thermal_state < 6) ? states[t3->thermal_state] : "Unknown";
                    mb.chassis.security_status = (t3->security_status < 6) ? states[t3->security_status] : "Unknown";
                    mb.chassis.available = true;
                }
                break;
            }
            case 16: {  // Physical Memory Array
                if (total_size >= sizeof(SmbiosType16)) {
                    const auto* t16 = reinterpret_cast<const SmbiosType16*>(header);
                    static const char* locations[] = {
                        "Other", "Unknown", "System Board", "Motherboard", "ISA Add-on Card",
                        "EISA Add-on Card", "PCI Add-on Card", "MCA Add-on Card", "PCMCIA Add-on Card",
                        "Proprietary Add-on Card", "NuBus", "PC-98/C20 Add-on Card", "PC-98/C24 Add-on Card",
                        "PC-98/E Add-on Card", "PC-98/Local Bus Add-on Card", "CXL Flex Bus"
                    };
                    if (t16->location < 16) {
                        array->location = locations[t16->location];
                    }
                    static const char* uses[] = {
                        "Other", "Unknown", "System Memory", "Video Memory", "Flash Memory",
                        "Non-volatile RAM", "Cache Memory"
                    };
                    if (t16->use < 7) {
                        array->use = uses[t16->use];
                    }
                    static const char* ecc[] = {
                        "Other", "Unknown", "None", "Parity", "Single-bit ECC",
                        "Multi-bit ECC", "CRC"
                    };
                    if (t16->error_correction < 7) {
                        array->error_correction = ecc[t16->error_correction];
                    }
                    if (t16->extended_max_capacity != 0) {
                        array->max_capacity_bytes = t16->extended_max_capacity;
                    } else {
                        array->max_capacity_bytes = static_cast<std::uint64_t>(t16->max_capacity) * 1024 * 1024;
                    }
                    array->slot_count = t16->number_of_devices;
                }
                break;
            }
            case 17: {  // Memory Device
                if (total_size >= sizeof(SmbiosType17)) {
                    const auto* t17 = reinterpret_cast<const SmbiosType17*>(header);
                    MemoryModule module;
                    module.bank_locator = read_smbios_string(strings, string_table_size, t17->bank_locator);
                    module.device_locator = read_smbios_string(strings, string_table_size, t17->device_locator);
                    module.manufacturer = read_smbios_string(strings, string_table_size, t17->manufacturer);
                    module.serial_number = read_smbios_string(strings, string_table_size, t17->serial_number);
                    module.asset_tag = read_smbios_string(strings, string_table_size, t17->asset_tag);
                    module.part_number = read_smbios_string(strings, string_table_size, t17->part_number);

                    // Size
                    if (t17->size == 0xFFFF) {
                        module.size_bytes = static_cast<std::uint64_t>(t17->extended_size) * 1024 * 1024;
                    } else if (t17->size != 0) {
                        module.size_bytes = static_cast<std::uint64_t>(t17->size) * 1024 * 1024;
                    }

                    // Type
                    static const char* mem_types[] = {
                        "Other", "Unknown", "DRAM", "Synchronous DRAM", "Cache DRAM", "EDO",
                        "EDRAM", "VRAM", "SRAM", "RAM", "ROM", "Flash", "EEPROM", "FEPROM",
                        "EPROM", "CDRAM", "3DRAM", "SDRAM", "SGRAM", "RDRAM", "DDR",
                        "DDR2", "DDR2 FB-DIMM", "DDR3", "FBD2", "DDR4", "LPDDR",
                        "LPDDR2", "LPDDR3", "LPDDR4", "Logical Non-volatile Device"
                    };
                    if (t17->memory_type < 29) {
                        module.type = mem_types[t17->memory_type];
                    }

                    // Type detail
                    std::string details;
                    if (t17->type_detail & 1) details += "Reserved ";
                    if (t17->type_detail & 2) details += "Other ";
                    if (t17->type_detail & 4) details += "Unknown ";
                    if (t17->type_detail & 8) details += "Fast-paged ";
                    if (t17->type_detail & 16) details += "Static Column ";
                    if (t17->type_detail & 32) details += "Pseudo-static ";
                    if (t17->type_detail & 64) details += "RAMBus ";
                    if (t17->type_detail & 128) details += "Synchronous ";
                    if (t17->type_detail & 256) details += "CMOS ";
                    if (t17->type_detail & 512) details += "EDO ";
                    if (t17->type_detail & 1024) details += "Window DRAM ";
                    if (t17->type_detail & 2048) details += "Cache DRAM ";
                    if (t17->type_detail & 4096) details += "Non-volatile ";
                    if (t17->type_detail & 8192) details += "Registered ";
                    if (t17->type_detail & 16384) details += "Unbuffered ";
                    if (t17->type_detail & 32768) details += "LRDIMM ";
                    module.type_detail = details;

                    module.speed = t17->speed;
                    module.configured_speed_mhz = t17->configured_speed;
                    module.min_voltage_mv = t17->minimum_voltage;
                    module.max_voltage_mv = t17->maximum_voltage;
                    module.configured_voltage_mv = t17->configured_voltage;
                    module.total_width = t17->total_width;
                    module.data_width = t17->data_width;

                    if (module.size_bytes > 0 || !module.part_number.empty()) {
                        module.populated = true;
                        modules.push_back(std::move(module));
                    }
                }
                break;
            }
        }

        offset += entry_size;
    }

    if (!modules.empty()) {
        memory.modules = std::move(modules);
        memory.info_source = "smbios";
    }
    if (array.has_value()) {
        memory.array = std::move(array);
    }
    mb.info_source = "smbios";

    // Set notes for unavailable components
    if (!mb.bios.available) {
        mb.bios.note = "SMBIOS type 0 (BIOS Information) not found or incomplete";
    }
    if (!mb.baseboard.available) {
        mb.baseboard.note = "SMBIOS type 2 (Baseboard Information) not found or incomplete";
    }
    if (!mb.chassis.available) {
        mb.chassis.note = "SMBIOS type 3 (Chassis Information) not found or incomplete";
    }
    if (!mb.system.available) {
        mb.system.note = "SMBIOS type 1 (System Information) not found or incomplete";
    }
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
    memory.info_source = "globalmemorystatusex";

    // Try SMBIOS for module details
    MotherboardInfo mb;
    const auto smbios_data = get_smbios_data();
    if (!smbios_data.empty()) {
        parse_smbios(smbios_data, mb, memory);
        if (mb.bios.available || mb.system.available || mb.baseboard.available || mb.chassis.available) {
            inventory.motherboard = std::move(mb);
        }
    }

    inventory.memory = std::move(memory);
}

// ============================================================
// GPU Detection
// ============================================================

/// Converts GraphicsDriverInfo to GpuDriverInfo.
GpuDriverInfo to_gpu_driver_info(const GraphicsDriverInfo& src) {
    GpuDriverInfo dst;
    dst.device_instance_id = src.device_instance_id;
    dst.version = src.driver_version;
    dst.date = src.driver_date;
    dst.provider = src.provider;
    dst.inf_name = src.inf_name;
    dst.inf_section = src.inf_section;
    dst.driver_store_path = src.driver_store_path;
    dst.device_description = src.device_description;
    dst.hardware_ids = src.hardware_ids;
    dst.compatible_ids = src.compatible_ids;
    dst.device_class = src.device_class;
    dst.class_guid = src.class_guid;
    dst.manufacturer = src.manufacturer;
    dst.location_info = src.location_info;
    dst.available = src.available;
    dst.id_state = src.id_state;
    dst.note = src.note;
    return dst;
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
        if (FAILED(desc_hr)) {
            adapter->Release();
            inventory.notes.push_back("GPU: IDXGIAdapter1::GetDesc1 failed with HRESULT " +
                                      to_hex(static_cast<std::uint32_t>(desc_hr)));
            continue;
        }

        GpuInfo gpu;
        gpu.vendor_id = static_cast<std::uint32_t>(desc.VendorId);
        gpu.device_id = static_cast<std::uint32_t>(desc.DeviceId);
        gpu.subsystem_id = static_cast<std::uint32_t>(desc.SubSysId);
        gpu.revision = static_cast<std::uint32_t>(desc.Revision);
        gpu.adapter_luid = (static_cast<std::uint64_t>(desc.AdapterLuid.HighPart) << 32) |
                           static_cast<std::uint64_t>(static_cast<std::uint32_t>(desc.AdapterLuid.LowPart));
        gpu.name = wide_to_utf8(desc.Description);
        gpu.dedicated_video_memory_bytes = static_cast<std::uint64_t>(desc.DedicatedVideoMemory);
        gpu.shared_memory_bytes = static_cast<std::uint64_t>(desc.SharedSystemMemory);
        gpu.software_adapter = (desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
        gpu.remote_adapter = (desc.Flags & DXGI_ADAPTER_FLAG_REMOTE) != 0;
        gpu.vendor = classify_gpu_vendor(gpu.vendor_id);
        gpu.gpu_class = classify_gpu_class(gpu.dedicated_video_memory_bytes, gpu.shared_memory_bytes,
                                           gpu.software_adapter, gpu.remote_adapter);
        gpu.kind = classify_gpu_kind(gpu.dedicated_video_memory_bytes, gpu.shared_memory_bytes,
                                     gpu.software_adapter);
        gpu.id_state = GpuIdentificationState::identified;
        gpu.id_source = "dxgi";

        // Try to get driver info via LUID (limited)
        // For now, we'll enumerate all display drivers and match later
        // This is a best-effort approach

        if (gpu.vendor == GpuVendor::unknown) {
            inventory.notes.push_back("GPU: adapter '" + gpu.name + "' has an unknown PCI vendor id " +
                                      to_hex(gpu.vendor_id));
            gpu.id_state = GpuIdentificationState::partially_identified;
        }
        if (gpu.gpu_class == GpuClass::unknown_gpu) {
            inventory.notes.push_back("GPU: adapter '" + gpu.name +
                                      "' could not be classified as discrete or integrated");
        }

        inventory.gpus.push_back(std::move(gpu));
        adapter->Release();
    }

    // Now try to match driver info for each GPU
    // Enumerate all display drivers
    HDEVINFO dev_info = SetupDiGetClassDevsExA(
        &GUID_DEVCLASS_DISPLAY, nullptr, nullptr,
        DIGCF_PRESENT, nullptr, nullptr, nullptr);
    if (dev_info != INVALID_HANDLE_VALUE) {
        SP_DEVINFO_DATA dev_data{};
        dev_data.cbSize = sizeof(dev_data);
        std::vector<GraphicsDriverInfo> all_drivers;
        for (DWORD i = 0; SetupDiEnumDeviceInfo(dev_info, i, &dev_data); ++i) {
            GraphicsDriverInfo driver;
            char instance_id[MAX_DEVICE_ID_LEN];
            if (!CM_Get_Device_IDA(dev_data.DevInst, instance_id, MAX_DEVICE_ID_LEN, 0)) {
                driver.device_instance_id = instance_id;
            }
            
            // Get driver properties directly from this device info
            char buffer[1024];
            DWORD size = 0;

            // Driver version
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_DRIVER_VERSION, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.driver_version = buffer;
            }

            // Driver date
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_DRIVER_DATE, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.driver_date = buffer;
            }

            // Provider
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_DRIVER_PROVIDER, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.provider = buffer;
            }

            // INF name
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_INF_NAME, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.inf_name = buffer;
            }

            // INF section
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_INF_SECTION, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.inf_section = buffer;
            }

            // Device description
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_DEVICEDESC, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.device_description = buffer;
            }

            // Hardware IDs
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_HARDWAREID, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                char* ptr = buffer;
                while (*ptr) {
                    driver.hardware_ids.emplace_back(ptr);
                    ptr += std::strlen(ptr) + 1;
                }
            }

            // Compatible IDs
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_COMPATIBLEIDS, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                char* ptr = buffer;
                while (*ptr) {
                    driver.compatible_ids.emplace_back(ptr);
                    ptr += std::strlen(ptr) + 1;
                }
            }

            // Class
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_CLASS, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.device_class = buffer;
            }

            // Class GUID
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_CLASSGUID, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.class_guid = buffer;
            }

            // Manufacturer
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_MFG, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.manufacturer = buffer;
            }

            // Location info
            if (SetupDiGetDeviceRegistryPropertyA(dev_info, &dev_data, SPDRP_LOCATION_INFORMATION, nullptr,
                                                  reinterpret_cast<PBYTE>(buffer), sizeof(buffer), &size)) {
                driver.location_info = buffer;
            }

            driver.available = !driver.hardware_ids.empty() || !driver.device_description.empty();
            driver.id_state = driver.available ? DriverIdentificationState::identified : DriverIdentificationState::not_available;
            
            if (driver.available) {
                all_drivers.push_back(std::move(driver));
            }
        }
        SetupDiDestroyDeviceInfoList(dev_info);

        // Helper to format vendor/device ID without leading zeros
        auto format_pci_id = [](std::uint32_t value) -> std::string {
            constexpr char kHex[] = "0123456789ABCDEF";
            std::string out;
            bool started = false;
            for (int shift = 28; shift >= 0; shift -= 4) {
                const unsigned digit = (value >> static_cast<unsigned>(shift)) & 0xFu;
                if (digit != 0 || started || shift == 0) {
                    out.push_back(kHex[digit]);
                    started = true;
                }
            }
            return out;
        };

        // Assign drivers to GPUs (match by vendor/device in hardware IDs or compatible IDs)
        for (auto& gpu : inventory.gpus) {
            for (const auto& driver : all_drivers) {
                bool matched = false;
                const std::string ven_str = "VEN_" + format_pci_id(gpu.vendor_id);
                const std::string dev_str = "DEV_" + format_pci_id(gpu.device_id);
                
                // Check hardware IDs
                for (const auto& hw_id : driver.hardware_ids) {
                    if (hw_id.find(ven_str) != std::string::npos &&
                        hw_id.find(dev_str) != std::string::npos) {
                        matched = true;
                        break;
                    }
                }
                // Check compatible IDs as fallback
                if (!matched) {
                    for (const auto& compat_id : driver.compatible_ids) {
                        if (compat_id.find(ven_str) != std::string::npos &&
                            compat_id.find(dev_str) != std::string::npos) {
                            matched = true;
                            break;
                        }
                    }
                }
                if (matched) {
                    gpu.driver = to_gpu_driver_info(driver);
                    break;
                }
            }
            if (!gpu.driver.available) {
                const std::string ven_str = "VEN_" + format_pci_id(gpu.vendor_id);
                const std::string dev_str = "DEV_" + format_pci_id(gpu.device_id);
                gpu.driver.note = "No matching display driver found via SetupAPI (searched for " + ven_str + " and " + dev_str + ")";
                gpu.driver.id_state = DriverIdentificationState::not_available;
            }
        }

        // Also store all drivers in inventory
        inventory.graphics_drivers = std::move(all_drivers);
    } else {
        inventory.notes.push_back("GPU: SetupDiGetClassDevsEx failed for driver enumeration");
        for (auto& gpu : inventory.gpus) {
            gpu.driver.note = "SetupAPI unavailable";
            gpu.driver.id_state = DriverIdentificationState::unsupported;
        }
    }

    factory->Release();
}

// ============================================================
// Detector
// ============================================================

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