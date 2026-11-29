// AutoOC — provider registry (read-only).
#include "autooc/monitoring/provider.hpp"

#include <exception>
#include <utility>

#include "autooc/monitoring/gpu_provider.hpp"

namespace autooc::monitoring {

ProviderRegistry& ProviderRegistry::instance() {
    static ProviderRegistry registry;
    return registry;
}

void ProviderRegistry::register_provider(std::unique_ptr<IMonitoringProvider> provider) {
    if (!provider || !provider->is_available()) {
        return;  // a provider that cannot work is never registered
    }
    std::lock_guard lock(mutex_);
    providers_.push_back(std::move(provider));
}

std::vector<std::string> ProviderRegistry::provider_names() const {
    std::lock_guard lock(mutex_);
    std::vector<std::string> names;
    names.reserve(providers_.size());
    for (const auto& provider : providers_) {
        if (provider) {
            names.push_back(provider->name());
        }
    }
    return names;
}

std::size_t ProviderRegistry::provider_count() const {
    std::lock_guard lock(mutex_);
    return providers_.size();
}

std::vector<std::unique_ptr<ISensor>> ProviderRegistry::create_all_sensors(
    const hardware::HardwareInventory& inventory) const {
    std::vector<std::unique_ptr<ISensor>> all_sensors;

    // Copy the provider pointers under the lock, then release it: creating
    // sensors may take a while (vendor library initialisation) and must not
    // block concurrent registrations.
    std::vector<IMonitoringProvider*> providers;
    {
        std::lock_guard lock(mutex_);
        providers.reserve(providers_.size());
        for (const auto& provider : providers_) {
            if (provider) {
                providers.push_back(provider.get());
            }
        }
    }

    for (IMonitoringProvider* provider : providers) {
        if (!provider->is_available()) {
            continue;
        }
        try {
            std::vector<std::unique_ptr<ISensor>> sensors = provider->create_sensors(inventory);
            for (auto& sensor : sensors) {
                if (sensor) {
                    all_sensors.push_back(std::move(sensor));
                }
            }
        } catch (const std::exception&) {
            // Failure isolation: a broken vendor library must never remove
            // the sensors of the other providers.
            continue;
        } catch (...) {
            continue;
        }
    }

    return all_sensors;
}

std::vector<std::unique_ptr<ISensor>> IGpuMonitoringProvider::create_sensors(
    const hardware::HardwareInventory& inventory) {
    std::vector<std::unique_ptr<ISensor>> sensors;
    for (std::size_t index = 0; index < inventory.gpus.size(); ++index) {
        const hardware::GpuInfo& gpu = inventory.gpus[index];
        // Software (Microsoft Basic Render Driver) and remote adapters are
        // not physical GPUs: they never get sensors.
        if (gpu.software_adapter || gpu.remote_adapter) {
            continue;
        }
        if (!matches_vendor(gpu.vendor)) {
            continue;
        }
        std::vector<std::unique_ptr<ISensor>> gpu_sensors = create_sensors(gpu, index);
        for (auto& sensor : gpu_sensors) {
            if (sensor) {
                sensors.push_back(std::move(sensor));
            }
        }
    }
    return sensors;
}

}  // namespace autooc::monitoring
