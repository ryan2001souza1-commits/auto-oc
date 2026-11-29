// AutoOC — internal declarations of the Windows monitoring providers.
#pragma once

#include <memory>

#include "autooc/monitoring/provider.hpp"

namespace autooc::monitoring {

/// CPU sensors (utilization, per-processor utilization, frequency).
[[nodiscard]] std::unique_ptr<IMonitoringProvider> create_windows_cpu_provider();

/// System memory sensors (total, used, available, utilization, virtual).
[[nodiscard]] std::unique_ptr<IMonitoringProvider> create_windows_memory_provider();

/// Vendor independent GPU sensors based on the Windows performance counters
/// (GPU engine utilization and adapter memory usage).
[[nodiscard]] std::unique_ptr<IMonitoringProvider> create_windows_gpu_performance_provider();

/// NVIDIA sensors through NVML (dynamically loaded).
[[nodiscard]] std::unique_ptr<IMonitoringProvider> create_nvidia_provider();

/// AMD sensors through ADLX (optional dependency).
[[nodiscard]] std::unique_ptr<IMonitoringProvider> create_amd_provider();

/// Intel sensors through Level Zero Sysman (optional dependency).
[[nodiscard]] std::unique_ptr<IMonitoringProvider> create_intel_provider();

/// Explicitly unsupported sensors for metric families without a source.
[[nodiscard]] std::unique_ptr<IMonitoringProvider> create_unsupported_provider();

}  // namespace autooc::monitoring
