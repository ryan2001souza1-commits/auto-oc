# AutoOC Safety Model

## Principles

1. **Fail-closed by default**: No capability is permitted unless the platform **proves** support with concrete evidence.
2. **No silent fabrication**: Every unavailable sensor/capability explains **why** in a human-readable `note`.
3. **Structural denial of hardware modification**: The validator **cannot** grant `modifies_hardware()` capabilities — the check is in `grant()`, not just in policy.
4. **Explicit classification**: Every capability has an inherent `SafetyLevel`; hardware-modifying ones are `UNSUPPORTED` by construction.
5. **Auditability**: `CapabilityValidator::report()` enumerates all 9 capabilities with status, level, and reason.

---

## Capability Taxonomy

| Capability | Modifies Hardware? | Inherent Level | Stage 0 Grantable? |
|------------|-------------------|----------------|-------------------|
| `detect_hardware` | ❌ | `SAFE` | ✅ (with evidence) |
| `read_sensors` | ❌ | `SAFE` | ✅ (with evidence) |
| `run_benchmark` | ❌ | `CAUTION` | ✅ (with evidence) |
| `report_capabilities` | ❌ | `SAFE` | ✅ (with evidence) |
| `set_core_clock` | ✅ | `UNSUPPORTED` | ❌ (structural) |
| `set_memory_clock` | ✅ | `UNSUPPORTED` | ❌ (structural) |
| `set_core_voltage` | ✅ | `UNSUPPORTED` | ❌ (structural) |
| `set_fan_curve` | ✅ | `UNSUPPORTED` | ❌ (structural) |
| `modify_firmware` | ✅ | `UNSUPPORTED` | ❌ (structural) |

---

## Safety Levels

| Level | Meaning | Typical Use |
|-------|---------|-------------|
| `SAFE` | Read-only, proven, no side effects | Hardware detection, sensor reading |
| `CAUTION` | Allowed, but has side effects (stress, heat) | Benchmark execution |
| `LIMITED` | Partially supported; degraded behaviour expected | Future: sensor on unsupported hardware |
| `UNSUPPORTED` | Not supported: **must never be executed** | All hardware-modifying ops in Stage 0 |

---

## Validator Behaviour

### Construction
```cpp
SupportEvidence evidence;
evidence.hardware_detection = true;   // detector returned CPU + RAM
evidence.sensor_monitoring = true;    // monitor exposed ≥1 sensor
evidence.benchmark_execution = false; // no runner in Stage 0

CapabilityValidator validator(evidence);
```

### Grant Rules (in `grant()`)
1. **Hardware-modifying?** → **deny** (returns `false`).
2. **Level == UNSUPPORTED?** → **deny**.
3. **Evidence string empty?** → **deny**.
4. Otherwise → record grant with level + evidence.

### Evaluation (fail-closed)
```cpp
CapabilityStatus status = validator.evaluate(Capability::set_core_clock);
// status.permitted == false
// status.level == SafetyLevel::unsupported
// status.reason == "hardware modification is not supported by this build; denied by fail-closed policy"
```

### Evidence Requirements
| Capability | Required Evidence |
|------------|-------------------|
| `detect_hardware` | Platform backend delivered `HardwareInventory` with CPU + RAM |
| `read_sensors` | Platform backend exposed ≥1 `ISensor` |
| `run_benchmark` | A concrete `IBenchmark` implementation exists |
| `report_capabilities` | Always granted with `detect_hardware` (local computation) |

---

## Sensor Fail-Safe Contract

Every `SensorReading` obeys:

```cpp
// Invariant (enforced by factory functions):
reading.availability == Availability::available  ⇔  reading.value.has_value()

// When unavailable:
reading.value == nullopt
reading.note  == "explanation of why no value is reported"
reading.unit  == unit_for(kind)  // still present for UI consistency
```

**Stage 1 Extended Fields**:
- `component_id`: Identifies the hardware component (e.g., "cpu:0", "gpu:0", "ram").
- `sensor_id`: Unique sensor identifier (e.g., "cpu:0:utilization", "gpu:0:temperature").
- `source`: Human-readable data source (e.g., "GetSystemTimes", "NVML", "ADLX", "SMBIOS").
- `timestamp`: `std::chrono::system_clock::time_point` of the reading.

**Examples from Windows backend**:
- CPU frequency → `available`, value in MHz, unit "MHz", source "CallNtPowerInformation".
- CPU utilization (first sample) → `unavailable`, note: *"first sample collected; need two samples for delta calculation"*.
- CPU temperature → `unsupported`, note: *"no supported read-only temperature source is wired on Windows in this build; no value is reported instead of guessing"*.
- NVIDIA GPU temperature (NVML) → `available` if NVML DLL present, else `unsupported` with reason.

**Monitoring Engine Safety**:
- Background collection via `std::jthread` with `std::stop_token` for cooperative cancellation.
- Ring-buffer history per sensor (configurable size) — no unbounded memory growth.
- Thread-safe access via `std::shared_mutex` — concurrent reads during collection.
- Observer callback executed from collector thread — must be non-blocking.
- Graceful shutdown: `stop()` requests cancellation, joins thread.

---

## Detection Fail-Safe Contract

`HardwareInventory` components are `std::optional` / empty vector. Missing data → `notes` vector explains the gap.

```cpp
// Example notes from Windows backend:
"CPU: registry key HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0 could not be read"
"GPU: CreateDXGIFactory1 failed with HRESULT 0x887A0002"
"RAM: GlobalMemoryStatusEx failed; no memory data reported"
"GPU: adapter 'Microsoft Basic Render Driver' has an unknown PCI vendor id 0x1414"
```

---

## Testing the Safety Model

Unit tests (`tests/unit/test_safety.cpp`) verify:
- Hardware-modifying capabilities are flagged by `modifies_hardware()`.
- Inherent level of modifying capabilities is `UNSUPPORTED`.
- Empty validator permits **nothing**.
- `grant()` refuses empty evidence, `UNSUPPORTED` level, and **any** modifying capability.
- Evidence constructor grants only proven read-only capabilities.
- `report()` covers all 9 capabilities in declaration order.

Integration tests verify the **real platform backend** produces coherent data and the validator reflects actual support.

---

## Future Stages: Graduating Capabilities

When a capability moves from `UNSUPPORTED` → grantable:

1. **Add read-only evidence source** (e.g., NVML for NVIDIA clock reading).
2. **Implement `IBenchmark` runner** for `run_benchmark`.
3. **Update `SupportEvidence`** in app when evidence exists.
4. **Validator grants** the capability with appropriate level (`CAUTION` for benchmarks).
5. **Document** in `hardware-support.md` and changelog.

> **Hardware-modifying capabilities** (`set_core_clock`, etc.) require a **separate safety review**, signed-off design doc, and user consent UI before any grant logic is added. The structural block in `grant()` remains until that review is complete.