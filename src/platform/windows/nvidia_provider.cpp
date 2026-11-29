// AutoOC — NVIDIA GPU monitoring provider through NVML (read-only).
//
// NVML is loaded dynamically (`nvml.dll` ships with the NVIDIA driver), so
// AutoOC builds and runs without the NVIDIA SDK. Only query functions
// (`nvmlDeviceGet*`) are used: the provider cannot change clocks, power
// limits or fan state.
//
// Failure handling:
//   * missing DLL / missing entry point -> provider is not available;
//   * unsupported device or sensor      -> `unsupported` + reason;
//   * permission error                  -> `permission_denied` + reason;
//   * any other NVML error              -> `error` + reason.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>
#include <utility>
#include <vector>

#include "autooc/hardware/gpu.hpp"
#include "autooc/monitoring/gpu_provider.hpp"
#include "autooc/monitoring/provider.hpp"
#include "autooc/monitoring/sensor.hpp"
#include "windows_debug.hpp"
#include "windows_providers.hpp"

namespace autooc::monitoring {
namespace {

// ------------------------------------------------------------
// NVML ABI (stable, documented by NVIDIA)
// ------------------------------------------------------------

using NvmlDeviceHandle = void*;

using nvmlInit_t = int (*)();
using nvmlShutdown_t = int (*)();
using nvmlDeviceGetCount_t = int (*)(unsigned int*);
using nvmlDeviceGetHandleByIndex_t = int (*)(unsigned int, NvmlDeviceHandle*);
using nvmlDeviceGetHandleByPciBusId_t = int (*)(const char*, NvmlDeviceHandle*);
using nvmlDeviceGetPciInfo_t = int (*)(NvmlDeviceHandle, void*);
using nvmlDeviceGetName_t = int (*)(NvmlDeviceHandle, char*, unsigned int);
using nvmlDeviceGetTemperature_t = int (*)(NvmlDeviceHandle, int, unsigned int*);
using nvmlDeviceGetUtilizationRates_t = int (*)(NvmlDeviceHandle, void*);
using nvmlDeviceGetClockInfo_t = int (*)(NvmlDeviceHandle, int, unsigned int*);
using nvmlDeviceGetMemoryInfo_t = int (*)(NvmlDeviceHandle, void*);
using nvmlDeviceGetPowerUsage_t = int (*)(NvmlDeviceHandle, unsigned int*);
using nvmlDeviceGetFanSpeed_t = int (*)(NvmlDeviceHandle, unsigned int*);

// NVML return codes (nvml.h).
enum : int {
    kNvmlSuccess = 0,
    kNvmlErrorUninitialized = 1,
    kNvmlErrorInvalidArgument = 2,
    kNvmlErrorNotSupported = 3,
    kNvmlErrorNoPermission = 4,
    kNvmlErrorAlreadyInitialized = 5,
    kNvmlErrorNotFound = 6,
    kNvmlErrorInsufficientSize = 7,
    kNvmlErrorDriverNotLoaded = 9,
    kNvmlErrorTimeout = 10,
    kNvmlErrorLibraryNotFound = 12,
    kNvmlErrorFunctionNotFound = 13,
    kNvmlErrorGpuIsLost = 15,
    kNvmlErrorOperatingSystem = 17,
    kNvmlErrorNoData = 21,
};

enum : int {
    kNvmlTemperatureGpu = 0,
    kNvmlClockGraphics = 0,
    kNvmlClockMem = 1,
    kNvmlClockSm = 2,
};

/// PCI vendor id of NVIDIA.
constexpr std::uint32_t kNvidiaVendorId = 0x10DEu;

/// `nvmlMemory_t`
struct NvmlMemory {
    unsigned long long total = 0;
    unsigned long long free = 0;
    unsigned long long used = 0;
};
static_assert(sizeof(NvmlMemory) == 24, "unexpected nvmlMemory_t layout");

/// `nvmlUtilization_t`
struct NvmlUtilization {
    unsigned int gpu = 0;
    unsigned int memory = 0;
};
static_assert(sizeof(NvmlUtilization) == 8, "unexpected nvmlUtilization_t layout");

/// `nvmlPciInfo_t`
struct NvmlPciInfo {
    char busIdLegacy[16];
    unsigned int domain = 0;
    unsigned int bus = 0;
    unsigned int device = 0;
    unsigned int pciDeviceId = 0;
    unsigned int pciSubSystemId = 0;
    char busId[32];
};
static_assert(sizeof(NvmlPciInfo) == 68, "unexpected nvmlPciInfo_t layout");

/// Maps an NVML return code to the AutoOC availability state.
core::Availability availability_for_nvml(const int code) {
    switch (code) {
        case kNvmlErrorNotSupported:
            return core::Availability::unsupported;
        case kNvmlErrorNoPermission:
            return core::Availability::permission_denied;
        case kNvmlErrorNotFound:
        case kNvmlErrorNoData:
            return core::Availability::unavailable;
        case kNvmlErrorUninitialized:
        case kNvmlErrorDriverNotLoaded:
        case kNvmlErrorLibraryNotFound:
        case kNvmlErrorFunctionNotFound:
            return core::Availability::unavailable;
        default:
            return core::Availability::error;
    }
}

std::string nvml_error_text(const int code) {
    switch (code) {
        case kNvmlSuccess:
            return "success";
        case kNvmlErrorUninitialized:
            return "NVML is not initialized";
        case kNvmlErrorInvalidArgument:
            return "invalid argument";
        case kNvmlErrorNotSupported:
            return "not supported by this device";
        case kNvmlErrorNoPermission:
            return "permission denied";
        case kNvmlErrorAlreadyInitialized:
            return "NVML is already initialized";
        case kNvmlErrorNotFound:
            return "not found";
        case kNvmlErrorInsufficientSize:
            return "insufficient buffer size";
        case kNvmlErrorDriverNotLoaded:
            return "the NVIDIA driver is not loaded";
        case kNvmlErrorTimeout:
            return "timeout";
        case kNvmlErrorLibraryNotFound:
            return "the NVML library was not found";
        case kNvmlErrorFunctionNotFound:
            return "the NVML function was not found";
        case kNvmlErrorGpuIsLost:
            return "the GPU is lost";
        case kNvmlErrorOperatingSystem:
            return "operating system error";
        case kNvmlErrorNoData:
            return "no data available";
        default:
            return "NVML error " + std::to_string(code);
    }
}

std::string normalize_name(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (const char c : text) {
        if (std::isalnum(static_cast<unsigned char>(c)) != 0) {
            result.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
        }
    }
    return result;
}

/// True when the two adapter names refer to the same device.
bool names_match(const std::string& dxgi_name, const std::string& nvml_name) {
    const std::string wanted = normalize_name(dxgi_name);
    const std::string candidate = normalize_name(nvml_name);
    if (wanted.empty() || candidate.empty()) {
        return false;
    }
    return wanted.find(candidate) != std::string::npos || candidate.find(wanted) != std::string::npos;
}

/// Extracts the PCI device id from the value reported by NVML.
///
/// Modern NVML reports the plain device id (0x104A for a GeForce GT 610).
/// Older NVML versions report the combined "VEN_DEV" value (0x104A10DE),
/// which is recognised by its vendor part.
std::uint32_t derive_device_id(const std::uint32_t value, const std::uint32_t vendor_id) {
    if (value == 0) {
        return 0;
    }
    if ((value & 0xFFFFu) == vendor_id) {
        return value >> 16;
    }
    return value;
}

// ------------------------------------------------------------
// NVML library holder
// ------------------------------------------------------------

/// Owns the dynamically loaded NVML library. Sensors keep a shared_ptr to
/// this object, so the DLL is unloaded only after the last sensor is gone
/// (no dangling function pointers).
class NvmlLibrary {
public:
    NvmlLibrary() { load(); }
    ~NvmlLibrary() { unload(); }

    NvmlLibrary(const NvmlLibrary&) = delete;
    NvmlLibrary& operator=(const NvmlLibrary&) = delete;

    [[nodiscard]] bool is_loaded() const noexcept { return module_ != nullptr; }
    [[nodiscard]] bool is_initialized() const noexcept { return initialized_; }
    [[nodiscard]] const std::string& load_note() const noexcept { return load_note_; }

    [[nodiscard]] int init() {
        if (initialized_) {
            return kNvmlSuccess;
        }
        if (init_ == nullptr) {
            return kNvmlErrorFunctionNotFound;
        }
        const int result = init_();
        if (result == kNvmlSuccess || result == kNvmlErrorAlreadyInitialized) {
            initialized_ = true;
            return kNvmlSuccess;
        }
        return result;
    }

    // Function pointers (public so the sensors can call them).
    nvmlDeviceGetCount_t device_get_count = nullptr;
    nvmlDeviceGetHandleByIndex_t device_get_handle_by_index = nullptr;
    nvmlDeviceGetPciInfo_t device_get_pci_info = nullptr;
    nvmlDeviceGetName_t device_get_name = nullptr;
    nvmlDeviceGetTemperature_t device_get_temperature = nullptr;
    nvmlDeviceGetUtilizationRates_t device_get_utilization = nullptr;
    nvmlDeviceGetClockInfo_t device_get_clock_info = nullptr;
    nvmlDeviceGetMemoryInfo_t device_get_memory_info = nullptr;
    nvmlDeviceGetPowerUsage_t device_get_power_usage = nullptr;
    nvmlDeviceGetFanSpeed_t device_get_fan_speed = nullptr;

private:
    void load() {
        // nvml.dll is installed by the NVIDIA driver. Depending on the
        // driver version it lives in the system directory or in the
        // "NVSMI" folder of the driver installation.
        static constexpr const wchar_t* kCandidates[] = {
            L"nvml.dll",
            L"C:\\Program Files\\NVIDIA Corporation\\NVSMI\\nvml.dll",
            L"C:\\Program Files (x86)\\NVIDIA Corporation\\NVSMI\\nvml.dll",
        };

        for (const wchar_t* candidate : kCandidates) {
            module_ = LoadLibraryW(candidate);
            if (module_ != nullptr) {
                break;
            }
        }
        if (module_ == nullptr) {
            load_note_ = "nvml.dll was not found (the NVIDIA driver or NVML is not installed)";
            return;
        }

        // nvmlInit_v2 is the current entry point; nvmlInit is the legacy one.
        auto init_v2 = reinterpret_cast<nvmlInit_t>(GetProcAddress(module_, "nvmlInit_v2"));
        init_ = init_v2 != nullptr
                    ? init_v2
                    : reinterpret_cast<nvmlInit_t>(GetProcAddress(module_, "nvmlInit"));
        shutdown_ = reinterpret_cast<nvmlShutdown_t>(GetProcAddress(module_, "nvmlShutdown"));
        device_get_count =
            reinterpret_cast<nvmlDeviceGetCount_t>(GetProcAddress(module_, "nvmlDeviceGetCount"));
        auto handle_v2 = reinterpret_cast<nvmlDeviceGetHandleByIndex_t>(
            GetProcAddress(module_, "nvmlDeviceGetHandleByIndex_v2"));
        if (handle_v2 == nullptr) {
            handle_v2 = reinterpret_cast<nvmlDeviceGetHandleByIndex_t>(
                GetProcAddress(module_, "nvmlDeviceGetHandleByIndex"));
        }
        device_get_handle_by_index = handle_v2;
        device_get_pci_info =
            reinterpret_cast<nvmlDeviceGetPciInfo_t>(GetProcAddress(module_, "nvmlDeviceGetPciInfo"));
        device_get_name =
            reinterpret_cast<nvmlDeviceGetName_t>(GetProcAddress(module_, "nvmlDeviceGetName"));
        device_get_temperature = reinterpret_cast<nvmlDeviceGetTemperature_t>(
            GetProcAddress(module_, "nvmlDeviceGetTemperature"));
        device_get_utilization = reinterpret_cast<nvmlDeviceGetUtilizationRates_t>(
            GetProcAddress(module_, "nvmlDeviceGetUtilizationRates"));
        device_get_clock_info =
            reinterpret_cast<nvmlDeviceGetClockInfo_t>(GetProcAddress(module_, "nvmlDeviceGetClockInfo"));
        device_get_memory_info = reinterpret_cast<nvmlDeviceGetMemoryInfo_t>(
            GetProcAddress(module_, "nvmlDeviceGetMemoryInfo"));
        device_get_power_usage =
            reinterpret_cast<nvmlDeviceGetPowerUsage_t>(GetProcAddress(module_, "nvmlDeviceGetPowerUsage"));
        device_get_fan_speed =
            reinterpret_cast<nvmlDeviceGetFanSpeed_t>(GetProcAddress(module_, "nvmlDeviceGetFanSpeed"));

        if (init_ == nullptr || device_get_count == nullptr || device_get_handle_by_index == nullptr) {
            load_note_ = "nvml.dll does not export the required query functions (incompatible NVML version)";
            FreeLibrary(module_);
            module_ = nullptr;
        }
    }

    void unload() {
        if (initialized_ && shutdown_ != nullptr) {
            shutdown_();
            initialized_ = false;
        }
        if (module_ != nullptr) {
            FreeLibrary(module_);
            module_ = nullptr;
        }
    }

    HMODULE module_ = nullptr;
    bool initialized_ = false;
    std::string load_note_{};
    nvmlInit_t init_ = nullptr;
    nvmlShutdown_t shutdown_ = nullptr;
};

// ------------------------------------------------------------
// Sensors
// ------------------------------------------------------------

class NvidiaSensorBase : public ISensor {
public:
    NvidiaSensorBase(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                     const std::string& component_id, SensorKind kind, std::string label)
        : library_(std::move(library)),
          device_(device),
          component_id_(component_id),
          kind_(kind),
          label_(std::move(label)) {}

    [[nodiscard]] SensorKind kind() const noexcept override { return kind_; }
    [[nodiscard]] std::string label() const override { return label_; }
    [[nodiscard]] std::string component_id() const override { return component_id_; }
    [[nodiscard]] std::string sensor_id() const override { return component_id_ + ":" + sensor_suffix_; }
    [[nodiscard]] std::string source() const override { return "NVML"; }

protected:
    void set_sensor_id(std::string suffix) { sensor_suffix_ = std::move(suffix); }

    std::shared_ptr<NvmlLibrary> library_;
    NvmlDeviceHandle device_ = nullptr;
    std::string component_id_{};
    SensorKind kind_{};
    std::string label_{};
    std::string sensor_suffix_{};
};

class NvidiaTemperatureSensor final : public NvidiaSensorBase {
public:
    NvidiaTemperatureSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                            const std::string& component_id)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::temperature,
                           "GPU temperature") {
        set_sensor_id("temperature");
    }

    [[nodiscard]] SensorReading read() const override {
        if (library_->device_get_temperature == nullptr) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unsupported,
                                                   "nvmlDeviceGetTemperature is not available in this NVML version",
                                                   source());
        }
        unsigned int temperature = 0;
        const int result = library_->device_get_temperature(device_, kNvmlTemperatureGpu, &temperature);
        if (result == kNvmlSuccess) {
            return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                                 static_cast<double>(temperature), source());
        }
        return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                               availability_for_nvml(result),
                                               "nvmlDeviceGetTemperature failed: " + nvml_error_text(result),
                                               source());
    }
};

class NvidiaUtilizationSensor final : public NvidiaSensorBase {
public:
    NvidiaUtilizationSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                            const std::string& component_id)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::utilization,
                           "GPU utilization") {
        set_sensor_id("utilization");
    }

    [[nodiscard]] SensorReading read() const override {
        if (library_->device_get_utilization == nullptr) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unsupported,
                                                   "nvmlDeviceGetUtilizationRates is not available in this NVML version",
                                                   source());
        }
        NvmlUtilization utilization{};
        const int result = library_->device_get_utilization(device_, &utilization);
        if (result == kNvmlSuccess) {
            if (utilization.gpu > 100) {
                return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                       core::Availability::error,
                                                       "NVML reported an utilization above 100%",
                                                       source());
            }
            return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                                 static_cast<double>(utilization.gpu), source());
        }
        return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                               availability_for_nvml(result),
                                               "nvmlDeviceGetUtilizationRates failed: " + nvml_error_text(result),
                                               source());
    }
};

class NvidiaClockSensor final : public NvidiaSensorBase {
public:
    NvidiaClockSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                      const std::string& component_id, int clock_type, std::string label,
                      std::string sensor_suffix)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::frequency,
                           std::move(label)),
          clock_type_(clock_type) {
        set_sensor_id(std::move(sensor_suffix));
    }

    [[nodiscard]] SensorReading read() const override {
        if (library_->device_get_clock_info == nullptr) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unsupported,
                                                   "nvmlDeviceGetClockInfo is not available in this NVML version",
                                                   source());
        }
        unsigned int clock = 0;
        const int result = library_->device_get_clock_info(device_, clock_type_, &clock);
        if (result == kNvmlSuccess) {
            if (clock == 0) {
                return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                       core::Availability::unavailable,
                                                       "NVML reported 0 MHz for this clock", source());
            }
            return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                                 static_cast<double>(clock), source());
        }
        return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                               availability_for_nvml(result),
                                               "nvmlDeviceGetClockInfo failed: " + nvml_error_text(result),
                                               source());
    }

private:
    int clock_type_ = kNvmlClockGraphics;
};

class NvidiaMemoryUsedSensor final : public NvidiaSensorBase {
public:
    NvidiaMemoryUsedSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                           const std::string& component_id)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::memory_size,
                           "GPU video memory used") {
        set_sensor_id("memory_used");
    }

    [[nodiscard]] SensorReading read() const override {
        const auto snapshot = read_memory();
        if (!snapshot.valid) {
            return snapshot.reading;
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(snapshot.memory.used), source(), {},
                                             std::chrono::system_clock::now(), "bytes");
    }

private:
    struct MemoryResult {
        bool valid = false;
        NvmlMemory memory{};
        SensorReading reading{};
    };

    MemoryResult read_memory() const {
        MemoryResult result;
        if (library_->device_get_memory_info == nullptr) {
            result.reading = SensorReading::make_unavailable(kind(), component_id(), sensor_id(),
                                                            label(), core::Availability::unsupported,
                                                            "nvmlDeviceGetMemoryInfo is not available in this NVML version",
                                                            source());
            return result;
        }
        NvmlMemory memory{};
        const int code = library_->device_get_memory_info(device_, &memory);
        if (code != kNvmlSuccess) {
            result.reading = SensorReading::make_unavailable(kind(), component_id(), sensor_id(),
                                                            label(), availability_for_nvml(code),
                                                            "nvmlDeviceGetMemoryInfo failed: " + nvml_error_text(code),
                                                            source());
            return result;
        }
        if (memory.total == 0) {
            result.reading = SensorReading::make_unavailable(kind(), component_id(), sensor_id(),
                                                            label(), core::Availability::unavailable,
                                                            "NVML reported a total video memory of 0 bytes",
                                                            source());
            return result;
        }
        result.valid = true;
        result.memory = memory;
        return result;
    }
};

class NvidiaMemoryTotalSensor final : public NvidiaSensorBase {
public:
    NvidiaMemoryTotalSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                            const std::string& component_id)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::memory_size,
                           "GPU video memory total") {
        set_sensor_id("memory_total");
    }

    [[nodiscard]] SensorReading read() const override {
        if (library_->device_get_memory_info == nullptr) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unsupported,
                                                   "nvmlDeviceGetMemoryInfo is not available in this NVML version",
                                                   source());
        }
        NvmlMemory memory{};
        const int code = library_->device_get_memory_info(device_, &memory);
        if (code != kNvmlSuccess) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   availability_for_nvml(code),
                                                   "nvmlDeviceGetMemoryInfo failed: " + nvml_error_text(code),
                                                   source());
        }
        if (memory.total == 0) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unavailable,
                                                   "NVML reported a total video memory of 0 bytes", source());
        }
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                             static_cast<double>(memory.total), source(), {},
                                             std::chrono::system_clock::now(), "bytes");
    }
};

class NvidiaMemoryUsageSensor final : public NvidiaSensorBase {
public:
    NvidiaMemoryUsageSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                            const std::string& component_id)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::memory_usage,
                           "GPU video memory utilization") {
        set_sensor_id("memory_usage");
    }

    [[nodiscard]] SensorReading read() const override {
        if (library_->device_get_memory_info == nullptr) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unsupported,
                                                   "nvmlDeviceGetMemoryInfo is not available in this NVML version",
                                                   source());
        }
        NvmlMemory memory{};
        const int code = library_->device_get_memory_info(device_, &memory);
        if (code != kNvmlSuccess) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   availability_for_nvml(code),
                                                   "nvmlDeviceGetMemoryInfo failed: " + nvml_error_text(code),
                                                   source());
        }
        if (memory.total == 0) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unavailable,
                                                   "NVML reported a total video memory of 0 bytes", source());
        }
        const double percent =
            100.0 * static_cast<double>(memory.used) / static_cast<double>(memory.total);
        return SensorReading::make_available(kind(), component_id(), sensor_id(), label(), percent,
                                             source());
    }
};

class NvidiaPowerSensor final : public NvidiaSensorBase {
public:
    NvidiaPowerSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                      const std::string& component_id)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::power, "GPU power") {
        set_sensor_id("power");
    }

    [[nodiscard]] SensorReading read() const override {
        if (library_->device_get_power_usage == nullptr) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unsupported,
                                                   "nvmlDeviceGetPowerUsage is not available in this NVML version",
                                                   source());
        }
        unsigned int milliwatts = 0;
        const int result = library_->device_get_power_usage(device_, &milliwatts);
        if (result == kNvmlSuccess) {
            return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                                 static_cast<double>(milliwatts) / 1000.0, source());
        }
        return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                               availability_for_nvml(result),
                                               "nvmlDeviceGetPowerUsage failed: " + nvml_error_text(result),
                                               source());
    }
};

class NvidiaFanSensor final : public NvidiaSensorBase {
public:
    NvidiaFanSensor(std::shared_ptr<NvmlLibrary> library, NvmlDeviceHandle device,
                    const std::string& component_id)
        : NvidiaSensorBase(std::move(library), device, component_id, SensorKind::fan_percentage,
                           "GPU fan duty cycle") {
        set_sensor_id("fan_percentage");
    }

    [[nodiscard]] SensorReading read() const override {
        if (library_->device_get_fan_speed == nullptr) {
            return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                   core::Availability::unsupported,
                                                   "nvmlDeviceGetFanSpeed is not available in this NVML version",
                                                   source());
        }
        unsigned int percent = 0;
        const int result = library_->device_get_fan_speed(device_, &percent);
        if (result == kNvmlSuccess) {
            if (percent > 100) {
                return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                                       core::Availability::error,
                                                       "NVML reported a fan duty cycle above 100%",
                                                       source());
            }
            // NVML exposes the fan duty cycle in percent, not in RPM.
            return SensorReading::make_available(kind(), component_id(), sensor_id(), label(),
                                                 static_cast<double>(percent), source(),
                                                 "NVML reports the fan duty cycle in percent; RPM is not exposed",
                                                 std::chrono::system_clock::now(), "%");
        }
        return SensorReading::make_unavailable(kind(), component_id(), sensor_id(), label(),
                                               availability_for_nvml(result),
                                               "nvmlDeviceGetFanSpeed failed: " + nvml_error_text(result),
                                               source());
    }
};

// ------------------------------------------------------------
// Provider
// ------------------------------------------------------------

class NvidiaProvider final : public IGpuMonitoringProvider {
public:
    NvidiaProvider() {
        library_ = std::make_shared<NvmlLibrary>();
        if (!library_->is_loaded()) {
            platform::debug_trace("nvidia", library_->load_note());
            return;
        }
        const int init_result = library_->init();
        if (init_result != kNvmlSuccess) {
            note_ = "NVML could not be initialized: " + nvml_error_text(init_result);
            platform::debug_trace("nvidia", note_);
            return;
        }
        enumerate_devices();
        platform::debug_trace("nvidia", "NVML initialized, devices: " + std::to_string(devices_.size()));
    }

    ~NvidiaProvider() override { shutdown(); }

    [[nodiscard]] std::string name() const noexcept override { return "nvidia"; }
    [[nodiscard]] bool is_available() const noexcept override {
        return library_ != nullptr && library_->is_loaded() && library_->is_initialized();
    }
    [[nodiscard]] const std::string& note() const noexcept { return note_; }

    [[nodiscard]] bool matches_vendor(const hardware::GpuVendor vendor) const noexcept override {
        return vendor == hardware::GpuVendor::nvidia;
    }

    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::GpuInfo& gpu, std::size_t adapter_index) override {
        std::vector<std::unique_ptr<ISensor>> sensors;
        if (!is_available()) {
            return sensors;
        }

        const NvmlDeviceHandle device = find_device(gpu);
        if (device == nullptr) {
            return sensors;
        }

        const std::string component = "gpu:" + std::to_string(adapter_index);

        // Every metric is probed once: NVML reports explicitly when a GPU
        // does not support a sensor. Sensors that the device does not
        // support become placeholders with that reason, so another provider
        // (for example the Windows performance counters) can still supply
        // the measurement.
        if (const int probe = probe_temperature(device); probe == kNvmlSuccess) {
            sensors.push_back(std::make_unique<NvidiaTemperatureSensor>(library_, device, component));
        } else {
            sensors.push_back(unsupported_sensor(SensorKind::temperature, component, "temperature",
                                                 "GPU temperature", probe, "temperature"));
        }

        if (const int probe = probe_utilization(device); probe == kNvmlSuccess) {
            sensors.push_back(std::make_unique<NvidiaUtilizationSensor>(library_, device, component));
        } else {
            sensors.push_back(unsupported_sensor(SensorKind::utilization, component, "utilization",
                                                 "GPU utilization", probe, "utilization"));
        }

        if (const int probe = probe_clock(device, kNvmlClockGraphics); probe == kNvmlSuccess) {
            sensors.push_back(std::make_unique<NvidiaClockSensor>(library_, device, component,
                                                                 kNvmlClockGraphics, "GPU core clock",
                                                                 "core_clock"));
        } else {
            sensors.push_back(unsupported_sensor(SensorKind::frequency, component, "core_clock",
                                                 "GPU core clock", probe, "core clock"));
        }

        if (const int probe = probe_clock(device, kNvmlClockMem); probe == kNvmlSuccess) {
            sensors.push_back(std::make_unique<NvidiaClockSensor>(library_, device, component,
                                                                 kNvmlClockMem, "GPU memory clock",
                                                                 "memory_clock"));
        } else {
            sensors.push_back(unsupported_sensor(SensorKind::frequency, component, "memory_clock",
                                                 "GPU memory clock", probe, "memory clock"));
        }

        if (const int probe = probe_memory(device); probe == kNvmlSuccess) {
            sensors.push_back(std::make_unique<NvidiaMemoryUsedSensor>(library_, device, component));
            sensors.push_back(std::make_unique<NvidiaMemoryTotalSensor>(library_, device, component));
            sensors.push_back(std::make_unique<NvidiaMemoryUsageSensor>(library_, device, component));
        } else {
            sensors.push_back(unsupported_sensor(SensorKind::memory_size, component, "memory_used",
                                                 "GPU video memory used", probe, "video memory"));
        }

        if (const int probe = probe_power(device); probe == kNvmlSuccess) {
            sensors.push_back(std::make_unique<NvidiaPowerSensor>(library_, device, component));
        } else {
            sensors.push_back(unsupported_sensor(SensorKind::power, component, "power", "GPU power",
                                                 probe, "power consumption"));
        }

        if (const int probe = probe_fan(device); probe == kNvmlSuccess) {
            sensors.push_back(std::make_unique<NvidiaFanSensor>(library_, device, component));
        } else {
            sensors.push_back(unsupported_sensor(SensorKind::fan_percentage, component,
                                                 "fan_percentage", "GPU fan duty cycle", probe,
                                                 "fan"));
        }

        return sensors;
    }

    void shutdown() override {
        if (library_) {
            library_.reset();
        }
        devices_.clear();
    }

private:
    struct DeviceEntry {
        NvmlDeviceHandle handle = nullptr;
        unsigned int pci_device_id = 0;
        std::string name{};
        bool used = false;
    };

    // --- capability probes -------------------------------------------
    // The probe result is discarded: it only tells whether the device
    // supports the sensor at all.

    int probe_temperature(const NvmlDeviceHandle device) const {
        if (library_->device_get_temperature == nullptr) {
            return kNvmlErrorFunctionNotFound;
        }
        unsigned int value = 0;
        return library_->device_get_temperature(device, kNvmlTemperatureGpu, &value);
    }

    int probe_utilization(const NvmlDeviceHandle device) const {
        if (library_->device_get_utilization == nullptr) {
            return kNvmlErrorFunctionNotFound;
        }
        NvmlUtilization utilization{};
        return library_->device_get_utilization(device, &utilization);
    }

    int probe_clock(const NvmlDeviceHandle device, const int clock_type) const {
        if (library_->device_get_clock_info == nullptr) {
            return kNvmlErrorFunctionNotFound;
        }
        unsigned int clock = 0;
        return library_->device_get_clock_info(device, clock_type, &clock);
    }

    int probe_memory(const NvmlDeviceHandle device) const {
        if (library_->device_get_memory_info == nullptr) {
            return kNvmlErrorFunctionNotFound;
        }
        NvmlMemory memory{};
        return library_->device_get_memory_info(device, &memory);
    }

    int probe_power(const NvmlDeviceHandle device) const {
        if (library_->device_get_power_usage == nullptr) {
            return kNvmlErrorFunctionNotFound;
        }
        unsigned int milliwatts = 0;
        return library_->device_get_power_usage(device, &milliwatts);
    }

    int probe_fan(const NvmlDeviceHandle device) const {
        if (library_->device_get_fan_speed == nullptr) {
            return kNvmlErrorFunctionNotFound;
        }
        unsigned int percent = 0;
        return library_->device_get_fan_speed(device, &percent);
    }

    /// Builds the placeholder used when the device does not support the
    /// sensor (or when the NVML entry point is missing).
    std::unique_ptr<ISensor> unsupported_sensor(const SensorKind kind, const std::string& component,
                                                 const std::string& sensor_suffix, std::string label,
                                                 const int probe_result,
                                                 const std::string& metric) const {
        std::string note;
        if (probe_result == kNvmlErrorNotSupported) {
            note = "NVML reports that this GPU does not support the " + metric + " sensor";
        } else if (probe_result == kNvmlErrorFunctionNotFound) {
            note = "the NVML function for " + metric + " is not available in this NVML version";
        } else {
            note = "the NVML query for " + metric + " failed: " + nvml_error_text(probe_result);
        }
        platform::debug_trace("nvidia", component + ":" + sensor_suffix + " -> " + note);
        return create_unavailable_sensor(kind, component, component + ":" + sensor_suffix,
                                          std::move(label), core::Availability::unsupported, note,
                                          "NVML");
    }

    void enumerate_devices() {
        devices_.clear();
        unsigned int count = 0;
        if (library_->device_get_count == nullptr ||
            library_->device_get_count(&count) != kNvmlSuccess) {
            note_ = "nvmlDeviceGetCount failed";
            return;
        }
        for (unsigned int index = 0; index < count; ++index) {
            NvmlDeviceHandle handle = nullptr;
            if (library_->device_get_handle_by_index == nullptr ||
                library_->device_get_handle_by_index(index, &handle) != kNvmlSuccess ||
                handle == nullptr) {
                continue;
            }
            DeviceEntry entry;
            entry.handle = handle;
            if (library_->device_get_pci_info != nullptr) {
                NvmlPciInfo pci{};
                const int pci_result = library_->device_get_pci_info(handle, &pci);
                if (pci_result == kNvmlSuccess) {
                    entry.pci_device_id = derive_device_id(pci.pciDeviceId, kNvidiaVendorId);
                } else {
                    platform::debug_trace("nvidia", "nvmlDeviceGetPciInfo failed: " +
                                                        nvml_error_text(pci_result));
                }
                std::string raw;
                char hex[4];
                const auto* bytes = reinterpret_cast<const unsigned char*>(&pci);
                for (std::size_t i = 0; i < sizeof(NvmlPciInfo); ++i) {
                    std::snprintf(hex, sizeof(hex), "%02X", bytes[i]);
                    raw += hex;
                    raw.push_back(' ');
                }
                platform::debug_trace("nvidia", "nvmlPciInfo raw: " + raw);
                platform::debug_trace("nvidia", "nvmlPciInfo domain=" + std::to_string(pci.domain) +
                                                    " bus=" + std::to_string(pci.bus) + " device=" +
                                                    std::to_string(pci.device) + " pciDeviceId=" +
                                                    std::to_string(pci.pciDeviceId));
            }
            if (library_->device_get_name != nullptr) {
                char name[256]{};
                if (library_->device_get_name(handle, name, sizeof(name)) == kNvmlSuccess) {
                    entry.name = name;
                }
            }
            platform::debug_trace("nvidia", "NVML device: name=" + entry.name + " pciDeviceId=0x" +
                                                std::to_string(entry.pci_device_id));
            devices_.push_back(entry);
        }
    }

    /// Matches a DXGI adapter with an NVML device.
    ///
    /// The PCI device id is the primary key. When several adapters share
    /// the same device id the name is compared; the remaining ambiguity is
    /// resolved by keeping the assignment stable (a NVML device is never
    /// used by two DXGI adapters).
    NvmlDeviceHandle find_device(const hardware::GpuInfo& gpu) {
        std::vector<DeviceEntry*> candidates;
        for (DeviceEntry& entry : devices_) {
            if (entry.used) {
                continue;
            }
            if (entry.pci_device_id != 0 && entry.pci_device_id == gpu.device_id) {
                candidates.push_back(&entry);
            }
        }
        if (candidates.empty()) {
            // Fallback for NVML versions that do not report the PCI device
            // id in the expected field: compare the adapter names.
            for (DeviceEntry& entry : devices_) {
                if (entry.used) {
                    continue;
                }
                if (names_match(gpu.name, entry.name)) {
                    candidates.push_back(&entry);
                }
            }
        }
        platform::debug_trace("nvidia", "matching DXGI device " + std::to_string(gpu.device_id) +
                                            " against " + std::to_string(candidates.size()) +
                                            " NVML candidate(s)");
        if (candidates.empty()) {
            return nullptr;
        }
        if (candidates.size() == 1) {
            candidates.front()->used = true;
            return candidates.front()->handle;
        }

        const std::string wanted = normalize_name(gpu.name);
        for (DeviceEntry* entry : candidates) {
            const std::string candidate = normalize_name(entry->name);
            if (!wanted.empty() && !candidate.empty() &&
                (wanted.find(candidate) != std::string::npos ||
                 candidate.find(wanted) != std::string::npos)) {
                entry->used = true;
                return entry->handle;
            }
        }

        candidates.front()->used = true;
        return candidates.front()->handle;
    }

    std::shared_ptr<NvmlLibrary> library_{};
    std::vector<DeviceEntry> devices_{};
    std::string note_{};
};

}  // namespace

std::unique_ptr<IMonitoringProvider> create_nvidia_provider() {
    return std::make_unique<NvidiaProvider>();
}

}  // namespace autooc::monitoring
