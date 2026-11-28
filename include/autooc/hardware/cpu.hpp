// AutoOC — CPU identification (read-only).
#pragma once

#include <cctype>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include "autooc/core/types.hpp"

namespace autooc::hardware {

/// CPU vendors AutoOC knows how to classify.
enum class CpuVendor {
    intel,
    amd,
    arm,
    unknown,
};

[[nodiscard]] const char* to_string(CpuVendor vendor) noexcept;

/// Classify a raw OS vendor string (e.g. "GenuineIntel", "AuthenticAMD").
/// Pure function so it can be unit tested; never guesses: anything that
/// does not match a known vendor returns `unknown`.
[[nodiscard]] inline CpuVendor classify_cpu_vendor(const std::string_view vendor_identifier) noexcept {
    if (vendor_identifier == "GenuineIntel") {
        return CpuVendor::intel;
    }
    if (vendor_identifier == "AuthenticAMD") {
        return CpuVendor::amd;
    }
    // Windows on ARM reports "ARM" (and historically "ARMH").
    if (vendor_identifier.size() >= 3) {
        std::string head;
        head.reserve(3);
        for (std::size_t i = 0; i < 3; ++i) {
            const unsigned char c = static_cast<unsigned char>(vendor_identifier[i]);
            head.push_back(static_cast<char>(std::toupper(c)));
        }
        if (head == "ARM") {
            return CpuVendor::arm;
        }
    }
    return CpuVendor::unknown;
}

/// Instruction set architecture reported by the platform.
enum class CpuArchitecture {
    x86,
    x64,
    arm,
    arm64,
    unknown,
};

[[nodiscard]] const char* to_string(CpuArchitecture architecture) noexcept;

/// CPU identification source.
enum class CpuInfoSource {
    unknown,
    registry,
    cpuid,
    platform_api,
};

[[nodiscard]] const char* to_string(CpuInfoSource source) noexcept;

/// CPUID feature flags (subset commonly used for capability detection).
struct CpuFeatures {
    // Basic features (CPUID leaf 1, ECX/EDX)
    bool sse3 = false;
    bool pclmulqdq = false;
    bool dtes64 = false;
    bool monitor = false;
    bool ds_cpl = false;
    bool vmx = false;
    bool smx = false;
    bool est = false;
    bool tm2 = false;
    bool ssse3 = false;
    bool cnxt_id = false;
    bool sdbg = false;
    bool fma = false;
    bool cx16 = false;
    bool xtpr = false;
    bool pdcm = false;
    bool pcid = false;
    bool dca = false;
    bool sse4_1 = false;
    bool sse4_2 = false;
    bool x2apic = false;
    bool movbe = false;
    bool popcnt = false;
    bool tsc_deadline = false;
    bool aes = false;
    bool xsave = false;
    bool osxsave = false;
    bool avx = false;
    bool f16c = false;
    bool rdrand = false;
    bool hypervisor = false;

    // Extended features (CPUID leaf 7, EBX/ECX/EDX)
    bool fsgsbase = false;
    bool sgx = false;
    bool bmi1 = false;
    bool hle = false;
    bool avx2 = false;
    bool fdp_excptn_only = false;
    bool smep = false;
    bool bmi2 = false;
    bool erms = false;
    bool invpcid = false;
    bool rtm = false;
    bool avx512f = false;
    bool avx512dq = false;
    bool rdseed = false;
    bool adx = false;
    bool smap = false;
    bool avx512ifma = false;
    bool clflushopt = false;
    bool clwb = false;
    bool intel_pt = false;
    bool avx512pf = false;
    bool avx512er = false;
    bool avx512cd = false;
    bool sha = false;
    bool avx512bw = false;
    bool avx512vl = false;
    bool avx512vbmi = false;
    bool umip = false;
    bool pku = false;
    bool ospke = false;
    bool avx512_vbmi2 = false;
    bool gfni = false;
    bool vaes = false;
    bool vpclmulqdq = false;
    bool avx512_vnni = false;
    bool avx512_bitalg = false;
    bool avx512_vpopcntdq = false;
    bool rdpid = false;
    bool kl = false;
    bool avx512_4fmaps = false;
    bool avx512_4vnniw = false;
    bool avx512_vp2intersect = false;
    bool md_clear = false;
    bool ibt = false;
    bool shstk = false;

    // AMD extended features (CPUID leaf 0x80000001)
    bool syscall = false;
    bool nx = false;
    bool mmxext = false;
    bool ffxsr = false;
    bool page1gb = false;
    bool rdtscp = false;
    bool lm = false;
    bool threednowext = false;
    bool threednow = false;
    bool extapic = false;
    bool cr8legacy = false;
    bool abm = false;
    bool sse4a = false;
    bool misalignsse = false;
    bool _3dnowprefetch = false;
    bool osvw = false;
    bool ibs = false;
    bool xop = false;
    bool skinit = false;
    bool wdt = false;
    bool lwp = false;
    bool fma4 = false;
    bool tce = false;
    bool nodeid_msr = false;
    bool tbm = false;
    bool topoext = false;
    bool perfctr_core = false;
    bool perfctr_nb = false;
    bool dbx = false;
    bool perfctr_llc = false;
    bool mwaitx = false;
    bool clzero = false;
};

/// CPUID raw leaf data for advanced parsing.
struct CpuidLeaf {
    std::uint32_t eax = 0;
    std::uint32_t ebx = 0;
    std::uint32_t ecx = 0;
    std::uint32_t edx = 0;
};

/// Everything AutoOC is able to *observe* about the CPU.
/// Fields that the platform could not deliver stay at their default
/// (empty / zero / unknown) and are described as such by `describe()`.
struct CpuInfo {
    CpuVendor vendor = CpuVendor::unknown;
    /// Raw vendor string exactly as delivered by the OS (may be empty).
    std::string vendor_identifier{};
    /// Marketing name, e.g. "Intel(R) Core(TM) i5 CPU 650 @ 3.20GHz".
    std::string brand{};
    /// Raw family/model/stepping identifier when available.
    std::string identifier{};
    CpuArchitecture architecture = CpuArchitecture::unknown;
    /// Number of logical processors (0 when unknown).
    std::uint32_t logical_core_count = 0;

    // --- CPUID / detailed identification ---
    /// CPUID family (0 when unknown).
    std::uint32_t family = 0;
    /// CPUID model (0 when unknown).
    std::uint32_t model = 0;
    /// CPUID stepping (0 when unknown).
    std::uint32_t stepping = 0;
    /// Extended family (for family >= 0xF).
    std::uint32_t extended_family = 0;
    /// Extended model (for family >= 0x6).
    std::uint32_t extended_model = 0;
    /// Display family (family + extended_family).
    std::uint32_t display_family = 0;
    /// Display model (model + (extended_model << 4)).
    std::uint32_t display_model = 0;
    /// Microcode revision (when available).
    std::uint32_t microcode_revision = 0;
    /// Number of physical cores (0 when unknown).
    std::uint32_t physical_core_count = 0;
    /// CPUID feature flags.
    CpuFeatures features{};
    /// Source of the detailed identification.
    CpuInfoSource info_source = CpuInfoSource::unknown;
    /// Raw CPUID vendor string (12 chars: EBX, EDX, ECX from leaf 0).
    std::string cpuid_vendor_string{};
    /// Raw CPUID brand string (48 chars from leaves 0x80000002-0x80000004).
    std::string cpuid_brand_string{};
};

/// Multi-line human readable description.
[[nodiscard]] std::string describe(const CpuInfo& cpu);

}  // namespace autooc::hardware
