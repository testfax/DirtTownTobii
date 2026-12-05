#pragma once

#include <cmath>

namespace dirt_town_tobii {

struct TrackingStep {
    bool should_step = false;
    double now_seconds = 0.0;
    double dt_seconds = 0.0;
    bool resumed_after_stall = false;
};

// One clock belongs to the tracking runtime, not to either render/UI callback.
// Serialize calls with the same mutex as the receiver/filter. A callback which
// arrives late must not rewind time or consume the same interval a second time.
class TrackingClock {
public:
    static constexpr double initial_step_seconds = 1.0 / 60.0;
    static constexpr double stall_threshold_seconds = 0.100;

    TrackingStep advance(double now_seconds) noexcept {
        if (!std::isfinite(now_seconds) || now_seconds < 0.0)
            return {};
        if (!initialized_) {
            initialized_ = true;
            last_step_seconds_ = now_seconds;
            return {true, now_seconds, initial_step_seconds, false};
        }
        if (now_seconds <= last_step_seconds_)
            return {};

        const double elapsed = now_seconds - last_step_seconds_;
        last_step_seconds_ = now_seconds;
        const bool stalled = elapsed > stall_threshold_seconds;
        // Preserve real time for packet-age/timeout decisions, but do not turn
        // a stalled frame into a large smoothing jump. Subsequent normal frames
        // resume their real, independently measured intervals with no backlog.
        return {true, now_seconds,
            stalled ? initial_step_seconds : elapsed, stalled};
    }

    void reset() noexcept {
        initialized_ = false;
        last_step_seconds_ = 0.0;
    }

    bool initialized() const noexcept { return initialized_; }
    double last_step_seconds() const noexcept { return last_step_seconds_; }

private:
    bool initialized_ = false;
    double last_step_seconds_ = 0.0;
};

} // namespace dirt_town_tobii
