# Hardware Support Matrix

## Scope

This document tracks which hardware components and metrics AutoOC can **observe** (read-only) on each platform. Stage 1 is **detection + monitoring only** — no control, no overclock.

---

## Platform: Windows 10 / 11 (MSVC x64)

| Component | Detection | Temperature | Frequency | Utilization | Power |
|-----------|-----------|-------------|-----------|-------------|-------|
| **CPU**   | ✅ Registry + `GetNativeSystemInfo` + CPUID | ❌ `unsupported` | ✅ `CallNtPowerInformation` (mean across logical CPUs) | ❌ `unsupported` | ❌ `unsupported` |
| **dGPU**  | ✅ DXGI `EnumAdapters1` + SetupAPI | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` |
| **iGPU**  | ✅ DXGI (classified via flags + memory heuristic) | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` |
| **RAM**   | ✅ `GlobalMemoryStatusEx` + SMBIOS | — | — | — | — |
| **Motherboard/BIOS** | ✅ SMBIOS (`GetSystemFirmwareTable`) | — | — | — | — |
| **Graphics Drivers** | ✅ SetupAPI | — | — | — | — |

**Legend**: ✅ = implemented and tested; ❌ = explicitly `unsupported` with explanatory note (fail-safe).

### CPU Detection Details
- **Sources**: 
  - Registry: `HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0` (`VendorIdentifier`, `ProcessorNameString`, `Identifier`, `Update Revision`)
  - CPUID intrinsics (`__cpuid`, `__cpuidex`): vendor string, brand string, family/model/stepping, feature flags (leaves 1, 7, 0x80000001)
  - `GetNativeSystemInfo` / `GetActiveProcessorCount`: architecture, logical core count
  - `GetLogicalProcessorInformationEx`: physical core count
- **Fields**: Vendor (Intel/AMD/ARM/unknown), brand string, architecture (x86/x64/arm/arm64), logical/physical cores, family/model/stepping, display family/model, microcode revision, CPUID feature flags (SSE3, AVX, AVX2, AVX-512, AES, RDRAND, etc.), AMD extended features (3DNow, XOP, FMA4, etc.)
- **Confidence**: High for vendor/brand/architecture/cores; medium for family/model/stepping (CPUID); feature flags directly from CPUID.

### GPU/iGPU Detection Details
- **Source**: DXGI 1.4 (`IDXGIFactory1::EnumAdapters1` → `IDXGIAdapter1::GetDesc1`).
- **Fields**: `VendorId`, `DeviceId`, `SubSysId`, `Revision`, `Description`, `DedicatedVideoMemory`, `SharedSystemMemory`, `AdapterLuid`, `Flags` (software/remote adapter).
- **Vendor classification** (PCI IDs):
  - `0x10DE` → NVIDIA
  - `0x1002`, `0x1022` → AMD
  - `0x8086` → Intel
  - `0x1414` → Microsoft (software)
  - `0x0000` → unknown
  - other → `other`
- **Classification** (`GpuClass`):
  - `DXGI_ADAPTER_FLAG_SOFTWARE` → `software_adapter` (e.g., Microsoft Basic Render Driver)
  - `DXGI_ADAPTER_FLAG_REMOTE` → `virtual_adapter`
  - Dedicated ≥ 1 GiB → `discrete_gpu`
  - Dedicated = 0, Shared > 0 → `integrated_gpu`
  - Else → `unknown_gpu` (never guessed)
- **Driver matching**: SetupAPI (`GUID_DEVCLASS_DISPLAY`) → hardware/compatible IDs matching `VEN_XXXX&DEV_XXXX`.
- **Confidence**: High for vendor/device IDs and memory; classification uses flags first, then memory heuristic; driver version/date/provider from SetupAPI when matched.

### RAM Detection Details
- **Sources**:
  - `GlobalMemoryStatusEx`: total/available physical memory
  - SMBIOS Type 16/17 (`GetSystemFirmwareTable`): per-module details (size, speed, type, manufacturer, part number, voltage, rank, width)
- **Fields**: Total/available bytes, module list (size, configured speed, type DDR3/DDR4/DDR5/LPDDR, type detail, manufacturer, part number, serial, asset tag, bank/device locator, voltage, rank, width), memory array (location, use, ECC, max capacity, slot count).
- **Confidence**: High for total/available; medium for module details (depends on SMBIOS completeness); frequency only from SMBIOS (not runtime).

### Motherboard/BIOS Detection Details
- **Source**: SMBIOS via `GetSystemFirmwareTable` (`RSMB`/`SMBI` signatures).
- **Parsed structures**: Type 0 (BIOS), Type 1 (System), Type 2 (Baseboard), Type 3 (Chassis).
- **Fields**: BIOS vendor/version/date/ROM size/characteristics; Baseboard manufacturer/product/version/serial/asset tag/location/chassis handle/board type; Chassis manufacturer/type/version/serial/asset tag/boot/power/thermal/security state; System manufacturer/product/version/serial/UUID/SKU/family.
- **Privacy**: Serial numbers and UUIDs are redacted in output.
- **Confidence**: Medium (depends on SMBIOS table completeness; many OEMs leave fields as "To Be Filled By O.E.M.").

### Graphics Driver Detection Details
- **Source**: SetupAPI (`SetupDiGetClassDevsEx`, `SetupDiEnumDeviceInfo`, `SetupDiGetDeviceRegistryProperty`).
- **Fields**: Device instance ID, driver version/date/provider, INF name/section, device description, manufacturer, device class/GUID, hardware IDs, compatible IDs, location info.
- **Matching**: GPU ↔ driver via PCI `VEN_XXXX&DEV_XXXX` in hardware/compatible IDs.
- **Confidence**: High when matched; `not_available` when no match (e.g., software adapters).

---

## Platform: Linux (Planned)

| Component | Detection | Temperature | Frequency | Utilization | Power |
|-----------|-----------|-------------|-----------|-------------|-------|
| **CPU**   | 🟡 `/proc/cpuinfo`, `lscpu` | 🟡 `hwmon` (coretemp, k10temp) | 🟡 `cpufreq` | 🟡 `/proc/stat` | 🟡 `RAPL` (Intel), `AMD Energy` |
| **dGPU**  | 🟡 `libdrm`/`amdgpu`/`nvidia-ml` | 🟡 same | 🟡 same | 🟡 same | 🟡 same |
| **iGPU**  | 🟡 same as dGPU | 🟡 same | 🟡 same | 🟡 same | 🟡 same |
| **RAM**   | 🟡 `/proc/meminfo` | — | — | — | — |

**Legend**: 🟡 = planned / not implemented.

### Linux Data Sources (Read-Only)
- **CPU**: `/proc/cpuinfo`, `sysfs` (`/sys/devices/system/cpu/cpu*/cpufreq/`), `hwmon` (`/sys/class/hwmon/`).
- **GPU**: `libdrm` (kernel modesetting), `amdgpu`/`i915` sysfs, NVIDIA Management Library (NVML) — all read-only ioctls.
- **Sensors**: `libsensors` (lm-sensors) or direct `hwmon` sysfs parsing.
- **Power**: Intel RAPL (`/sys/class/powercap/`), AMD `amdgpu` PMFW.

---

## Vendor-Specific Backends (Future)

| Vendor | API | Capabilities (Read-Only) |
|--------|-----|--------------------------|
| **NVIDIA** | NVML (`nvml.dll` / `libnvidia-ml.so`) | Temp, clocks, utilization, power, fan speed, ECC, compute mode |
| **AMD** | ADLX / `amdgpu` sysfs / ROCm SMI | Temp, clocks, utilization, power, fan, voltage, memory info |
| **Intel** | `i915` sysfs / `intel_gpu_top` metrics / Sysman (Level Zero) | Temp, frequency, utilization, power, engine stats |

> **Policy**: Vendor backends are **opt-in** and only expose read-only metrics in Stage 0. They plug into the existing `IMonitor`/`ISensor` abstraction — no changes to core or app required.

---

## Unsupported / Out of Scope (Stage 0)

- Fan speed control (PWM curves)
- Voltage/frequency offsets
- BIOS/UEFI variable access
- Firmware flashing
- Kernel-mode driver installation
- Ring-0 register access (MSR, PCI config space writes)