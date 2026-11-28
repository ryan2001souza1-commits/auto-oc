# Hardware Support Matrix

## Scope

This document tracks which hardware components and metrics AutoOC can **observe** (read-only) on each platform. Stage 0 is **detection + monitoring only** — no control, no overclock.

---

## Platform: Windows 10 / 11 (MSVC x64)

| Component | Detection | Temperature | Frequency | Utilization | Power |
|-----------|-----------|-------------|-----------|-------------|-------|
| **CPU**   | ✅ Registry + `GetNativeSystemInfo` | ❌ `unsupported` | ✅ `CallNtPowerInformation` (mean across logical CPUs) | ❌ `unsupported` | ❌ `unsupported` |
| **dGPU**  | ✅ DXGI `EnumAdapters1` | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` |
| **iGPU**  | ✅ DXGI (classified via memory heuristic) | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` | ❌ `unsupported` |
| **RAM**   | ✅ `GlobalMemoryStatusEx` | — | — | — | — |

**Legend**: ✅ = implemented and tested; ❌ = explicitly `unsupported` with explanatory note (fail-safe).

### CPU Detection Details
- **Source**: `HKLM\HARDWARE\DESCRIPTION\System\CentralProcessor\0`
- **Fields**: `VendorIdentifier` (e.g. `GenuineIntel`), `ProcessorNameString` (brand), `Identifier` (family/model/stepping).
- **Architecture**: `GetNativeSystemInfo` → `PROCESSOR_ARCHITECTURE_*`.
- **Logical cores**: `GetActiveProcessorCount(ALL_PROCESSOR_GROUPS)` fallback to `dwNumberOfProcessors`.

### GPU/iGPU Detection Details
- **Source**: DXGI 1.4 (`IDXGIFactory1::EnumAdapters1` → `IDXGIAdapter1::GetDesc1`).
- **Fields**: `VendorId`, `DeviceId`, `Description`, `DedicatedVideoMemory`, `SharedSystemMemory`, `Flags` (software adapter).
- **Vendor classification** (PCI IDs):
  - `0x10DE` → NVIDIA
  - `0x1002`, `0x1022` → AMD
  - `0x8086` → Intel
  - `0x1414` → Microsoft (software)
  - `0x0000` → unknown
  - other → `other`
- **Kind heuristic**:
  - Software adapter → `unknown`
  - Dedicated ≥ 1 GiB → `discrete`
  - Dedicated = 0, Shared > 0 → `integrated`
  - Else → `unknown`

### RAM Detection Details
- **Source**: `GlobalMemoryStatusEx`.
- **Fields**: `ullTotalPhys`, `ullAvailPhys`.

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