// AutoOC — monitoring provider contract (read-only).
#pragma once

#include <memory>
#include <mutex>
#include <string>
#include <vector>

#include "autooc/hardware/inventory.hpp"
#include "autooc/monitoring/sensor.hpp"

namespace autooc::monitoring {

/// A source of sensors (one platform backend or one vendor library).
///
/// Providers are the unit of failure isolation: the registry calls every
/// provider independently and a provider that throws, crashes or is not
/// installed never prevents the remaining providers from contributing
/// sensors.
class IMonitoringProvider {
public:
    virtual ~IMonitoringProvider() = default;

    /// Provider name (e.g. "windows-cpu", "nvidia", "none").
    [[nodiscard]] virtual std::string name() const noexcept = 0;

    /// True when the provider can actually produce sensors on this machine.
    /// A provider that is not available is never asked for sensors.
    [[nodiscard]] virtual bool is_available() const noexcept = 0;

    /// Builds the sensors of this provider for the detected hardware.
    /// Implementations must report missing data through the sensors
    /// themselves (unsupported/unavailable + reason), never by throwing.
    [[nodiscard]] virtual std::vector<std::unique_ptr<ISensor>> create_sensors(
        const hardware::HardwareInventory& inventory) = 0;

    /// Releases provider resources (called on shutdown).
    virtual void shutdown() {}
};

/// Registry of monitoring providers.
///
/// Registration order defines the priority when two providers expose the
/// same `sensor_id`: the first registered provider wins (vendor libraries
/// are registered before the generic fallbacks).
class ProviderRegistry {
public:
    static ProviderRegistry& instance();

    ProviderRegistry() = default;
    ProviderRegistry(const ProviderRegistry&) = delete;
    ProviderRegistry& operator=(const ProviderRegistry&) = delete;

    /// Registers a provider (takes ownership). Unavailable providers are
    /// ignored so a missing vendor library never shows up as a provider.
    void register_provider(std::unique_ptr<IMonitoringProvider> provider);

    /// Names of the registered providers, in registration order.
    [[nodiscard]] std::vector<std::string> provider_names() const;

    /// Number of registered providers.
    [[nodiscard]] std::size_t provider_count() const;

    /// Creates the sensors of every available provider.
    /// Provider failures are isolated: one broken provider never removes
    /// the sensors of the others.
    [[nodiscard]] std::vector<std::unique_ptr<ISensor>> create_all_sensors(
        const hardware::HardwareInventory& inventory) const;

private:
    mutable std::mutex mutex_;
    std::vector<std::unique_ptr<IMonitoringProvider>> providers_;
};

}  // namespace autooc::monitoring
