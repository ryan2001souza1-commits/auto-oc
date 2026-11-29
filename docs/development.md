# AutoOC Development Guide

## Prerequisites

- **Windows 10/11** (x64)
- **Visual Studio 2022** (17.x) with **Desktop development with C++** workload
- **CMake ≥ 3.21** (bundled with VS 2022)
- **Git** (for version control)

---

## Quick Start

```powershell
# Clone
git clone https://github.com/<your-org>/auto-oc.git
cd auto-oc

# Configure (Debug)
cmake --preset msvc-x64-debug

# Build
cmake --build --preset build-debug

# Run tests
ctest --preset test-debug

# Run app
./build/msvc-x64-debug/Debug/autooc.exe
```

### Release Build
```powershell
cmake --preset msvc-x64-release
cmake --build --preset build-release
ctest --preset test-release
./build/msvc-x64-release/Release/autooc.exe
```

---

## Project Structure

```
auto-oc/
├── .github/workflows/     # CI/CD
├── .vscode/               # VS Code settings
├── docs/                  # Architecture, hardware, safety, development
├── include/autooc/        # Public headers (module APIs)
│   ├── core/
│   ├── hardware/
│   ├── monitoring/
│   ├── benchmark/
│   ├── safety/
│   └── platform/
├── src/
│   ├── app/               # main.cpp
│   ├── core/              # version, types, module registry
│   ├── hardware/          # describe() implementations
│   ├── monitoring/        # sensor base classes, monitor::read_all()
│   ├── benchmark/         # compare()
│   ├── safety/            # validator implementation
│   └── platform/
│       ├── windows/       # Windows backends (detector, monitor)
│       └── stub/          # Fallback for unsupported platforms
├── tests/
│   ├── support/           # Minimal test harness
│   ├── unit/              # Pure logic tests (no OS calls)
│   └── integration/       # Live hardware/monitoring tests
├── tools/                 # (empty, for future scripts)
├── CMakeLists.txt
├── CMakePresets.json
├── README.md
├── LICENSE
└── .gitignore
```

---

## Adding a New Sensor (Windows Example)

1. **Define the sensor class** in `src/platform/windows/monitoring_windows.cpp`:
```cpp
class GpuTemperatureSensor final : public ISensor {
public:
    [[nodiscard]] SensorKind kind() const noexcept override { return SensorKind::temperature; }
    [[nodiscard]] std::string label() const override { return "GPU temperature"; }
    [[nodiscard]] SensorReading read() const override {
        // Query NVML / ADLX / DXGI query — read-only!
        // On success: return SensorReading::make_available(...);
        // On failure: return SensorReading::make_unavailable(kind(), label(), Availability::error, "reason");
    }
};
```

2. **Wire it in `WindowsMonitor::sensors()`**:
```cpp
result.push_back(std::make_unique<GpuTemperatureSensor>());
```

3. **Add unit test** in `tests/unit/test_monitoring.cpp` (use `FixedSensor` test double).

4. **Add integration test** in `tests/integration/test_monitoring_live.cpp` (asserts fail-safe contract).

---

## Adding a New Hardware Component

1. **Add struct** in `include/autooc/hardware/<component>.hpp` with `describe()` declaration.
2. **Add classification helpers** (pure functions, unit-testable).
3. **Extend `HardwareInventory`** in `include/autooc/hardware/inventory.hpp`.
4. **Implement detection** in `src/platform/windows/hardware_windows.cpp` (add to `detect()`).
5. **Update `describe()`** in `src/hardware/describe.cpp`.
6. **Add unit tests** for classification + description.
7. **Add integration test** for live detection.

### Stage 1 Detection Patterns (Windows)

| Component | Primary API | Fallback / Enrichment |
|-----------|-------------|----------------------|
| CPU | Registry + CPUID intrinsics | `GetNativeSystemInfo`, `GetLogicalProcessorInformationEx` |
| GPU | DXGI `IDXGIFactory1::EnumAdapters1` | SetupAPI for driver info |
| RAM | `GlobalMemoryStatusEx` | SMBIOS Type 16/17 via `GetSystemFirmwareTable` |
| Motherboard/BIOS | SMBIOS via `GetSystemFirmwareTable` | — |
| Graphics Drivers | SetupAPI (`GUID_DEVCLASS_DISPLAY`) | Matched to GPU via PCI VEN/DEV |

**Key principles**:
- Never fabricate values — use `std::optional` / empty vectors + `notes`.
- Track data source in `info_source` / `id_source` fields.
- Use identification states (`identified`, `partially_identified`, `not_available`, `unsupported`, `error`).
- Classification helpers are pure functions for unit testing.
- Software adapters (Microsoft Basic Render Driver) detected via `DXGI_ADAPTER_FLAG_SOFTWARE`.
- Remote/virtual adapters detected via `DXGI_ADAPTER_FLAG_REMOTE`.

---

## Adding a New Monitoring Sensor

1. **Add `SensorKind`** in `include/autooc/monitoring/sensor.hpp` with unit in `unit_for()`.
2. **Implement `ISensor`** in platform backend (e.g., `monitoring_windows.cpp`).
3. **Add to `WindowsMonitor::sensors()`** or create a new provider.
4. **Update `unit_for()`** and `to_string()` for the new kind.
5. **Add unit test** in `tests/unit/test_monitoring.cpp` (use `FixedSensor` test double).
6. **Add integration test** in `tests/integration/test_monitoring_live.cpp` (assert fail-safe contract).

## Adding a New GPU Monitoring Provider

1. **Implement `IGpuMonitoringProvider`** in `src/platform/windows/<vendor>_provider.cpp`.
3. **Dynamic loading**: Use `LoadLibrary`/`GetProcAddress` for vendor DLLs; handle missing DLL gracefully.
4. **Create `NvmlContext`**-like struct to pass function pointers to sensors.
5. **Implement sensors** as classes taking the context struct.
6. **Match GPU to device** via PCI device ID from DXGI detection.
7. **Register provider** via `GpuProviderRegistry::instance().register_provider()` in a `register_<vendor>_provider()` function.
8. **Call registration** from `create_default_monitor()` or engine startup.
9. **Handle missing DLL**: `is_available()` returns `false`, sensors return `unsupported` with reason.

### Stage 1 Monitoring Patterns (Windows)

| Component | Primary API | Fallback / Enrichment |
|-----------|-------------|----------------------|
| CPU Frequency | `CallNtPowerInformation` | — |
| CPU Utilization | `GetSystemTimes` (delta) | — |
| RAM Usage (physical) | `GlobalMemoryStatusEx` | — |
| System Commit (total/limit/available) | `GetPerformanceInfo` (PSAPI) | — |
| Process Virtual Address Space | `GlobalMemoryStatusEx` (ullTotalVirtual/ullAvailVirtual) | — |
| NVIDIA GPU | NVML (`nvml.dll` dynamic) | — |
| AMD GPU | ADLX (dynamic) | — |
| Intel GPU | Level Zero Sysman (dynamic) | — |

**Note on memory metrics:**
- `GlobalMemoryStatusEx::ullTotalPhys` / `ullAvailPhys` → physical RAM total/available (system-wide)
- `GlobalMemoryStatusEx::ullTotalPageFile` / `ullAvailPageFile` → **not used directly**; these are the system commit limit/available but `GetPerformanceInfo` provides more accurate page-based values
- `GlobalMemoryStatusEx::ullTotalVirtual` / `ullAvailVirtual` → user-mode virtual address space of **this process** (not system-wide!); exposed as "Process virtual address space total/available/used"
- `GetPerformanceInfo::CommitTotal` / `CommitLimit` → system-wide committed virtual memory and commit limit (physical RAM + page file); exposed as "System commit total/limit/available/utilization"

**Key principles**:
- Never fabricate values — use `Availability` states + explanatory `note`.
- Track data source in `source` field of `SensorReading`.
- Use identification states (`available`, `unavailable`, `unsupported`, `error`).
- Sensor classes are pure functions for unit testing (test with `FixedSensor`).
- Dynamic loading: `LoadLibrary`/`GetProcAddress`; check function pointers before use.
- Software adapters (Microsoft Basic Render Driver) have no monitoring sensors.

---

## Adding a New Capability

1. **Add enum value** to `Capability` in `include/autooc/safety/capability.hpp`.
2. **Update `modifies_hardware()`** — return `true` if it changes hardware state.
3. **Update `inherent_level()`** — `SAFE`/`CAUTION`/`LIMITED`/`UNSUPPORTED`.
4. **Add to `all_capabilities()`** array.
5. **Update `SupportEvidence`** if new evidence type needed.
6. **Update `CapabilityValidator` constructor** to grant when evidence present.
7. **Add unit tests** in `tests/unit/test_safety.cpp`.

---

## Code Style

- **C++20** (modules not used; header units not required).
- **`#pragma once`** for headers.
- **`[[nodiscard]]`** on all factories and queries.
- **`constexpr`** for pure functions.
- **No exceptions** in library code (use `Availability` / `optional` / `nullopt`).
- **UTF-8 source** (`/utf-8` on MSVC).
- **Documentation**: Doxygen-style for public API; inline comments for invariants.

### Naming Conventions
| Kind | Convention |
|------|------------|
| Types, enums | `PascalCase` |
| Functions, methods | `snake_case` |
| Variables, members | `snake_case` |
| Constants | `kPascalCase` (local) or `SCREAMING_SNAKE` (namespace) |
| Namespaces | `snake_case` (`autooc::hardware`) |

---

## Testing

### Unit Tests (`tests/unit/`)
- **No external dependencies** (no OS calls, no hardware).
- Test pure logic: classification, descriptions, validators, comparisons.
- Run in < 1 second.

### Integration Tests (`tests/integration/`)
- **Talk to the real OS** (Windows APIs).
- Tolerate missing hardware (VMs, headless) — assert *coherence*, not presence.
- Timeout: 300 seconds (CTest).

### Running Tests
```powershell
# All tests
ctest --preset test-debug --output-on-failure

# Specific test
./build/msvc-x64-debug/Debug/autooc_unit_tests.exe --filter=hardware.classify
./build/msvc-x64-debug/Debug/autooc_integration_tests.exe --list
```

---

## Debugging

### VS Code (`.vscode/launch.json`)
```json
{
  "version": "0.2.0",
  "configurations": [
    {
      "name": "Debug autooc (Debug)",
      "type": "cppvsdbg",
      "request": "launch",
      "program": "${workspaceFolder}/build/msvc-x64-debug/Debug/autooc.exe",
      "args": [],
      "cwd": "${workspaceFolder}",
      "preLaunchTask": "cmake: build-debug"
    }
  ]
}
```

### Tasks (`.vscode/tasks.json`)
```json
{
  "version": "2.0.0",
  "tasks": [
    {
      "label": "cmake: build-debug",
      "type": "shell",
      "command": "cmake --build --preset build-debug",
      "group": { "kind": "build", "isDefault": true },
      "problemMatcher": ["$msCompile"]
    }
  ]
}
```

---

## CI/CD (GitHub Actions)

Workflow: `.github/workflows/ci.yml`

Triggers:
- Push to `main` / `develop`
- Pull requests to `main`

Jobs:
1. **Configure** (Debug + Release presets)
2. **Build** (parallel)
3. **Test** (unit + integration + app smoke)
4. **Static analysis** (MSVC `/analyze` in Release)

---

## Contributing

1. Fork → feature branch → PR.
2. All tests must pass (CI enforces this).
3. `AUTOOC_WARNINGS_AS_ERRORS=ON` in CI — fix warnings locally.
4. No new external dependencies without discussion (keep Stage 0 zero-dep).
5. Update relevant `docs/*.md` when changing architecture/safety/hardware support.

---

## Common Tasks

### Regenerate Version Header
```powershell
# Edit VERSION in CMakeLists.txt project() call, then reconfigure
cmake --preset msvc-x64-debug
```

### Add a New Test File
1. Create `tests/unit/test_new.cpp` or `tests/integration/test_new.cpp`.
2. Add to `autooc_add_test_executable()` in `tests/CMakeLists.txt`.
3. Reconfigure CMake.

### Enable Clang-Tidy (Optional)
```cmake
# In CMakeLists.txt, inside autooc_set_warnings():
if(CMAKE_CXX_COMPILER_ID STREQUAL "Clang")
    target_compile_options(${target} PRIVATE -Werror=clang-tidy)
endif()
```

---

## Troubleshooting

| Issue | Fix |
|-------|-----|
| `version.hpp` not found | Re-run CMake configure (generates `generated/autooc/core/version.hpp`) |
| DXGI link errors | Ensure `dxgi.lib` in `target_link_libraries(autooc_core ...)` |
| Integration tests fail on VM | Expected — they tolerate missing GPU/RAM; check `notes` |
| CTest "no tests found" | Reconfigure with `AUTOOC_BUILD_TESTS=ON` |
| UTF-8 output garbled | Run in Windows Terminal / VS Code terminal (not legacy `cmd.exe`) |