# AutoOC Stage 2: Hardware Monitoring Engine - Implementation Plan

## Overview
Implement a real-time, read-only hardware monitoring engine with support for CPU, GPU (NVIDIA/AMD/Intel), and RAM sensors. Uses dynamic loading for vendor libraries, thread-safe background collection, and fail-safe contracts.

---

## Phase A: Monitoring Core Engine

### New Files
- `include/autooc/monitoring/engine.hpp` - Monitoring engine interface
- `src/monitoring/engine.cpp` - Engine implementation
- `include/autooc/monitoring/history.hpp` - Sensor reading history
- `src/monitoring/history.cpp` - History implementation

### Key Components
1. **MonitoringEngine** class:
   - Configurable interval (min 100ms, max 60s)
   - Background thread with `std::jthread` (C++20)
   - `std::stop_token` for safe cancellation
   - Ring buffer for recent history (configurable size, default 600 samples = 10 min at 1s)
   - Thread-safe access via `std::shared_mutex`
   - Observer pattern for real-time updates

2. **SensorRegistry** - manages sensor providers and their sensors

---

## Phase B: Enhanced Sensor Data Model

### Modified Files
- `include/autooc/monitoring/sensor.hpp` - Extended SensorReading

### Changes
1. **New Availability states** (extends existing `core::Availability`):
   - `VALID` → `available`
   - `UNSUPPORTED` → `unsupported`
   - `UNAVAILABLE` → `unavailable`
   - `PERMISSION_DENIED` → `error` with note
   - `STALE` → `unavailable` with note "stale data"
   - `ERROR` → `error`

2. **Extended SensorReading**:
   - `component_id` (e.g., "cpu:0", "gpu:0", "ram")
   - `sensor_id` (e.g., "cpu:0:utilization", "gpu:0:temperature")
   - `source` field (e.g., "GetSystemTimes", "NVML", "ADLX", "SMBIOS")
   - Keep existing: kind, label, value, unit, note, timestamp

---

## Phase C: CPU Monitoring

### Modified Files
- `src/platform/windows/monitoring_windows.cpp` - Enhanced sensors

### New Sensors
1. **CpuTotalUtilizationSensor** - `GetSystemTimes` delta-based
   - Tracks idle/kernel/user time per sample
   - Handles first sample (no delta), counter wrap, invalid intervals
   - Reports per-core if available via `GetSystemTimes` + `GetLogicalProcessorInformationEx`

2. **CpuPerCoreUtilizationSensor** - One per logical processor
   - Uses `GetSystemTimes` + processor group/affinity

3. **CpuFrequencySensor** - Already exists (CallNtPowerInformation)

4. **CpuTemperatureSensor** - WMI/MSR fallback → `unavailable` with note

5. **CpuPowerSensor** - RAPL via MSR if available → `unavailable` with note

---

## Phase D: GPU Monitoring (Dynamic Loading)

### New Files
- `include/autooc/monitoring/gpu_provider.hpp` - GPU provider interface
- `src/platform/windows/nvidia_provider.cpp` - NVML dynamic loading
- `src/platform/windows/amd_provider.cpp` - ADLX dynamic loading
- `src/platform/windows/intel_provider.cpp` - Level Zero Sysman dynamic loading

### Provider Interface
```cpp
class IGpuMonitoringProvider {
    virtual std::string name() const = 0;
    virtual bool is_available() const = 0;
    virtual std::vector<std::unique_ptr<ISensor>> create_sensors(const GpuInfo& gpu) = 0;
};
```

### NVML (NVIDIA)
- Load `nvml.dll` dynamically
- Functions: `nvmlInit`, `nvmlDeviceGetCount`, `nvmlDeviceGetHandleByIndex`
- Sensors: temperature, utilization, core/mem clock, memory usage, power, fan speed
- Match GPU by PCI bus ID / UUID to hardware detection

### ADLX (AMD)
- Load `amdgpu.dll` / ADLX dynamically
- Sensors: temperature, utilization, clocks, memory, power, fan
- Match by adapter index

### Intel Level Zero Sysman
- Load `ze_loader.dll` + `sysman` dynamically
- Sensors: temperature, frequency, utilization, power
- Match by device UUID

---

## Phase E: Integrated GPU Handling

### Special Handling
- Detect iGPU via `DXGI_ADAPTER_FLAG_SOFTWARE` = false + `dedicated_video_memory == 0`
- Shared memory tracking via `GlobalMemoryStatusEx` + DXGI shared memory
- Don't report Microsoft Basic Render Driver as physical GPU
- Separate CPU utilization from GPU utilization clearly

---

## Phase F: RAM Monitoring

### New Sensor
- **MemorySensor** - `GlobalMemoryStatusEx`
- Reports: total, used, available, % used, virtual memory (commit)
- Updates every interval

---

## Phase G: Sensor Provider Architecture

### New Files
- `include/autooc/monitoring/provider.hpp` - Provider base interface
- `src/monitoring/provider_registry.cpp` - Registry implementation

### Providers
| Provider | Sensors |
|----------|---------|
| WindowsCpuProvider | CPU utilization (total/per-core), frequency, temp, power |
| WindowsMemoryProvider | RAM total/used/available/%, virtual |
| NvidiaProvider | GPU temp, util, clocks, mem, power, fan |
| AmdProvider | GPU temp, util, clocks, mem, power, fan |
| IntelProvider | GPU temp, util, clocks, power |
| SoftwareAdapterProvider | No sensors (explicitly unsupported) |

### Provider Registry
- Auto-discovers available providers at startup
- Matches GPU sensors to detected GPUs via PCI IDs
- Fail-isolation: one provider failure doesn't affect others

---

## Phase H: Safety Enforcement

### Rules (Compile-time + Runtime)
- No `nvmlDeviceSet*` / `ADLX_*_Set` / `zes*Set*` functions exposed
- Engine only calls read functions
- CLI `--monitor` is read-only
- No admin privilege requests

---

## Phase I: CLI Integration

### Modified Files
- `src/app/main.cpp` - New command line options

### New Options
```
autooc --monitor                    # Continuous, default 1s interval
autooc --monitor --once             # Single snapshot
autooc --monitor --interval-ms 1000 # Custom interval
autooc --monitor --duration-sec 10  # Auto-stop after N seconds
autooc --monitor --no-gpu           # CPU/RAM only
autooc --monitor --json             # JSON output for scripting
```

### Output Format
```
[2024-01-15 10:30:00] CPU:  23.5% @ 3201 MHz | GPU:  45.2% @ 65°C @ 1800 MHz | RAM:  6.2/8.0 GB (77%)
[2024-01-15 10:30:01] CPU:  18.2% @ 3198 MHz | GPU:  42.1% @ 64°C @ 1750 MHz | RAM:  6.1/8.0 GB (76%)
...
```
- Shows source for each reading (e.g., `[GetSystemTimes]`, `[NVML]`, `[unsupported]`)
- Unavailable sensors shown with reason

---

## Phase J: Tests

### New Test Files
- `tests/unit/test_monitoring_engine.cpp` - Engine, history, cancellation
- `tests/unit/test_cpu_utilization.cpp` - GetSystemTimes delta math
- `tests/unit/test_gpu_providers.cpp` - Mock provider tests
- `tests/integration/test_monitoring_live_extended.cpp` - Live sensor validation

### Test Cases
1. CPU utilization calculation (first sample, normal, counter wrap, zero interval)
2. Sensor unavailable/unsupported/error states
3. History ring buffer (overflow, iteration, thread-safety)
4. Engine start/stop/cancel
5. Multiple GPUs
6. Provider failure isolation
7. Missing NVML/ADLX/Sysman DLLs
8. Concurrent read_all() during collection
9. Stale data detection
10. JSON output format

---

## Phase K: Documentation Updates

### Files to Update
- `docs/architecture.md` - Engine architecture, provider model
- `docs/hardware-support.md` - Sensor matrix with APIs, confidence
- `docs/development.md` - Adding providers, testing patterns
- `docs/safety-model.md` - Monitoring safety guarantees

---

## Phase L: Validation

### Build & Test
1. `cmake --preset msvc-x64-debug && cmake --build --preset build-debug`
2. `ctest --preset test-debug --output-on-failure`
3. `cmake --preset msvc-x64-release && cmake --build --preset build-release`
4. `ctest --preset test-release --output-on-failure`

### Manual Validation
1. Run `autooc --monitor --once` on reference machine (i5-650, GT 610, 8GB)
2. Run `autooc --monitor --interval-ms 1000 --duration-sec 10`
3. Verify CPU utilization, frequency, RAM match Task Manager
4. Verify GPU sensors show `unsupported` with reason (GT 610 may not support all NVML sensors)
5. Verify software adapter has no sensors
6. Test Ctrl+C handling

---

## Implementation Order

1. **Core types & sensor model** (sensor.hpp extensions)
2. **Monitoring engine** (engine.hpp/cpp, history.hpp/cpp)
3. **CPU sensors** (Windows monitoring enhancements)
4. **RAM sensor** (Windows monitoring)
5. **Provider architecture** (provider.hpp, registry)
6. **GPU providers** (NVML, ADLX, Intel - dynamic loading)
7. **CLI integration** (main.cpp)
8. **Tests** (unit + integration)
9. **Documentation** (4 files)
10. **Validation** (build, test, manual)

---

## Dependencies

### Required (Windows SDK)
- `kernel32.lib` (GetSystemTimes, GlobalMemoryStatusEx)
- `powrprof.lib` (CallNtPowerInformation)
- `dxgi.lib` (already used)
- `setupapi.lib` (already used)

### Optional (Dynamic Loading)
- `nvml.dll` (NVIDIA driver) - sensors: temp, util, clocks, mem, power, fan
- `amdgpu.dll` / ADLX (AMD driver) - sensors: temp, util, clocks, mem, power, fan
- `ze_loader.dll` + `sysman` (Intel driver) - sensors: temp, freq, util, power

### Build System
- No new CMake dependencies
- Optional: `find_package` for NVML/ADLX/Level Zero headers (for compilation only)
- Runtime: DLLs loaded via `LoadLibrary` if present

---

## File List Summary

### New Headers (5)
```
include/autooc/monitoring/engine.hpp
include/autooc/monitoring/history.hpp
include/autooc/monitoring/provider.hpp
include/autooc/monitoring/gpu_provider.hpp
include/autooc/monitoring/sensor.hpp (extended)
```

### New Sources (6)
```
src/monitoring/engine.cpp
src/monitoring/history.cpp
src/monitoring/provider_registry.cpp
src/platform/windows/nvidia_provider.cpp
src/platform/windows/amd_provider.cpp
src/platform/windows/intel_provider.cpp
```

### Modified Sources (4)
```
src/platform/windows/monitoring_windows.cpp (major enhancement)
src/app/main.cpp (CLI options)
src/monitoring/monitor.cpp (if needed)
src/hardware/describe.cpp (if sensor descriptions needed)
```

### New Tests (4)
```
tests/unit/test_monitoring_engine.cpp
tests/unit/test_cpu_utilization.cpp
tests/unit/test_gpu_providers.cpp
tests/integration/test_monitoring_live_extended.cpp
```

### Updated Docs (4)
```
docs/architecture.md
docs/hardware-support.md
docs/development.md
docs/safety-model.md
```