// AutoOC — shared primitive data structures used by every module.
//
// Design rule (safety): a value produced by a hardware source is only
// reported when the source really produced it. Sources that fail or are
// not supported must report `unavailable`/`unsupported`/`error` and an
// explanatory note — never a synthesised number.
#pragma once

#include <chrono>
#include <optional>
#include <string>
#include <utility>

namespace autooc::core {

/// Result quality of a value obtained from a hardware source.
///
/// The five non-valid states are the ones required by the monitoring
/// contract: a value is reported **only** when the state is `available`
/// (a.k.a. VALID). Every other state carries an explanatory note and no
/// value at all.
enum class Availability {
    available,          ///< VALID — the source produced a real value.
    unavailable,        ///< UNAVAILABLE — the source exists but has no data right now.
    unsupported,        ///< UNSUPPORTED — no supported API exists (or the platform is unknown).
    permission_denied,  ///< PERMISSION_DENIED — the query was rejected by the OS/driver.
    stale,              ///< STALE — the last known value is too old to be trusted.
    error,              ///< ERROR — the source exists but the query failed.
};

/// Human readable name of an `Availability` value.
[[nodiscard]] const char* to_string(Availability availability) noexcept;

/// A timestamped value coming from a detector or a sensor.
///
/// Invariant: `value` is engaged **if and only if** `availability` is
/// `available`. Use the factory functions to keep the invariant intact.
template <typename T>
struct Sample {
    using clock = std::chrono::system_clock;

    Availability availability = Availability::unavailable;
    std::optional<T> value{};
    /// Reason of unavailability / extra context (empty when available).
    std::string note{};
    clock::time_point timestamp = clock::now();

    /// True only when a real value was delivered by the source.
    [[nodiscard]] bool has_value() const noexcept {
        return availability == Availability::available && value.has_value();
    }

    [[nodiscard]] static Sample make_available(T value, clock::time_point now = clock::now()) {
        Sample sample;
        sample.availability = Availability::available;
        sample.value = std::move(value);
        sample.timestamp = now;
        return sample;
    }

    [[nodiscard]] static Sample make_unavailable(Availability availability, std::string note,
                                                 clock::time_point now = clock::now()) {
        // Guard the invariant: "available" is never accepted without a value.
        if (availability == Availability::available) {
            availability = Availability::unavailable;
        }
        Sample sample;
        sample.availability = availability;
        sample.note = std::move(note);
        sample.timestamp = now;
        return sample;
    }
};

}  // namespace autooc::core
