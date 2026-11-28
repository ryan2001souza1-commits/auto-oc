# AutoOC Architecture

## Overview

AutoOC is a desktop application for hardware detection, monitoring, benchmarking, and (in future stages) safe performance tuning. The architecture follows a **modular, platform-abstracted design** with a **fail-closed safety model**.

```
┌─────────────────────────────────────────────────────────────┐
│                      autooc_app                             │
│  (CLI entry point — later: GUI, system tray, service)       │
└─────────────────────────┬───────────────────────────────────┘
                          │
        ┌─────────────────┼─────────────────┐
        ▼                 ▼                 ▼
┌───────────────┐ ┌───────────────┐ ┌───────────────┐
│   hardware    │ │  monitoring   │ │  benchmark    │
│  (detection)  │ │   (sensors)   │ │   (runners)   │
└───────┬───────┘ └───────┬───────┘ └───────┬───────┘
        │                 │                 │
        └─────────────────┼─────────────────┘
                          ▼
                 ┌───────────────┐
                 │    safety     │
                 │  (validator)  │
                 └───────┬───────┘
                         │
              ┌──────────┴──────────┐
              ▼                     ▼
    ┌─────────────────┐   ┌─────────────────┐
    │ platform/win32  │   │ platform/stub   │
    │ (DXGI, WMI,     │   │ (unsupported    │
    │  NtPowerInfo)   │   │  placeholders)  │
    └─────────────────┘   └─────────────────┘
```

---

## Module Responsibilities

### `core`
- **Versioning**: Single source of truth (`project(VERSION ...)` in CMake → `version.hpp`).
- **Shared primitives**: `Availability`, `Sample<T>`, `ModuleId`, `ModuleInfo`.
- **Module registry**: Compile-time list of modules for introspection/logging.

### `hardware`
- **Read-only identification** of CPU, GPU/iGPU, RAM, motherboard/BIOS, graphics drivers.
- **Pure classification helpers** (vendor strings → enums, PCI IDs → vendors, memory heuristics → discrete/integrated/software/virtual).
- **Identification states**: `identified`, `partially_identified`, `not_available`, `unsupported`, `error` for all components.
- **Data sources tracked**: Every field reports its origin (`cpuid`, `registry`, `dxgi`, `smbios`, `setupapi`, `globalmemorystatusex`).
- **Interface**: `IHardwareDetector` → `HardwareInventory`.
- **Platform backend**: Windows (registry + CPUID + DXGI + `GlobalMemoryStatusEx` + SMBIOS via `GetSystemFirmwareTable` + SetupAPI), stub (reports `unsupported`).

### `monitoring`
- **Sensor model**: `SensorKind` (temperature, frequency, utilization, power).
- **Fail-safe contract**: A reading carries `Availability`; `available` ⇔ `value` engaged; otherwise `note` explains the gap.
- **Interface**: `IMonitor` → vector of `ISensor` → `read_all()`.
- **Platform backend**: Windows (CPU frequency via `CallNtPowerInformation`), stub.

### `safety`
- **Capability taxonomy**: 9 capabilities (4 read-only, 5 hardware-modifying).
- **Safety levels**: `SAFE`, `CAUTION`, `LIMITED`, `UNSUPPORTED`.
- **Fail-closed validator**: Starts with **no** granted capability. Only read-only capabilities can be granted when the platform provides `SupportEvidence`. Hardware-modifying capabilities are **structurally denied** (`modifies_hardware()` returns `true` → `grant()` returns `false`).

### `benchmark`
- **Result structure**: `BenchmarkResult` (name, method, unit, score, duration, timestamp).
- **Comparison**: `compare(baseline, current)` → `BenchmarkComparison` or `nullopt` when not comparable.
- **Interface**: `IBenchmark` → `run()` → `BenchmarkResult`.

### `platform`
- **Backend selection at configure time**: `WIN32` → Windows sources; else → stub.
- **No dynamic loading in Stage 0**; the backend is compiled in.

---

## Data Flow (Stage 0)

1. **App** creates `IHardwareDetector` → `detect()` → `HardwareInventory`.
2. **App** creates `IMonitor` → `sensors()` → `read_all()` → vector of `SensorReading`.
3. **App** builds `SupportEvidence` from detection + monitoring results.
4. **App** constructs `CapabilityValidator(evidence)` → `report()` → capability status list.
5. **App** prints formatted report.

---

## Extensibility Points

| Extension | Mechanism |
|-----------|-----------|
| New sensor kind | Add to `SensorKind`, implement `ISensor`, wire in platform backend |
| New hardware component | Add struct to `hardware/`, extend `HardwareInventory`, update detector |
| New capability | Add to `Capability`, update `modifies_hardware()`, `inherent_level()`, `all_capabilities()` |
| New platform | Add `src/platform/<os>/`, update `CMakeLists.txt` backend selection |
| Linux support | Implement `hardware_linux.cpp`, `monitoring_linux.cpp` (sysfs, hwmon, libdrm, etc.) |

---

## Build Configuration

- **CMake ≥ 3.21**, C++20, `/W4` on MSVC, `-Wall -Wextra -Wpedantic` elsewhere.
- **Presets**: `msvc-x64-debug`, `msvc-x64-release` (see `CMakePresets.json`).
- **Tests**: `autooc_add_test_executable` → `autooc_unit_tests`, `autooc_integration_tests`; registered with CTest.

---

## Safety Guarantees (Stage 0)

1. **No hardware modification code exists** in the repository.
2. **Validator refuses** any `modifies_hardware()` capability at grant time.
3. **Sensors never fabricate values**: unavailable sensors explicitly report `unsupported` + reason.
4. **Detection never guesses**: missing components → `notes`, not zero/empty structs.
5. **Stub backend** on unknown platforms reports everything as `unsupported` rather than inventing data.