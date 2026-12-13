#pragma once

#include "tracking.hpp"
#include "freetrack_input.hpp"

namespace dirt_town_tobii {

enum class TrackingSource { None, Udp, FreeTrack };
const char* tracking_source_name(TrackingSource source) noexcept;

// Both transports use the same pose units and the same filter. Keep the
// selected live source until it stops; never add two poses or alternate them.
class TrackingSourceSelector {
public:
    explicit TrackingSourceSelector(const TrackingSettings& settings = {});
    void set_settings(const TrackingSettings& settings) noexcept { filter_.set_settings(settings); }
    void set_enabled(bool enabled) noexcept { filter_.set_enabled(enabled); }
    void recenter() noexcept;
    void reset() noexcept;
    bool submit(TrackingSource source, const Pose& pose, double now_seconds,
                unsigned sample_count = 1) noexcept;
    void reject(std::uint64_t count = 1) noexcept { rejected_ += count; }
    TrackingOutput tick(double now_seconds, double dt_seconds) noexcept;
    TrackingSource active_source() const noexcept { return live_ ? selected_ : TrackingSource::None; }

private:
    struct Sample {
        Pose pose{};
        double received_at = 0;
        std::uint64_t sequence = 0;
        bool present = false;
    };
    Sample udp_, freetrack_;
    PoseFilter filter_;
    TrackingSource selected_ = TrackingSource::None;
    std::uint64_t consumed_sequence_ = 0;
    std::uint64_t accepted_ = 0, rejected_ = 0;
    bool live_ = false;
    bool manual_recenter_pending_ = false;
    bool view_reset_pending_ = false;
    bool fresh(const Sample& sample, double now_seconds) const noexcept;
};

// The frame thread performs bounded nonblocking reads. FreeTrack is discovered
// lazily, so either application may start first. An occupied UDP port does not
// disable the independent FreeTrack path.
class TrackingReceiver {
public:
    explicit TrackingReceiver(const TrackingSettings& settings = {});
    ~TrackingReceiver();
    TrackingReceiver(const TrackingReceiver&) = delete;
    TrackingReceiver& operator=(const TrackingReceiver&) = delete;
    bool start(std::uint16_t port = 4243);
    void stop() noexcept;
    void set_settings(const TrackingSettings& settings) noexcept { selector_.set_settings(settings); }
    void set_enabled(bool enabled) noexcept { selector_.set_enabled(enabled); }
    void recenter() noexcept { selector_.recenter(); }
    TrackingOutput tick(double now_seconds, double dt_seconds) noexcept;
    TrackingSource active_source() const noexcept { return selector_.active_source(); }
    bool udp_running() const noexcept { return udp_.running(); }
    std::uint16_t bound_port() const noexcept { return udp_.bound_port(); }
    const std::string& udp_error() const noexcept { return udp_.last_error(); }
    const std::string& freetrack_error() const noexcept { return freetrack_.last_error(); }
    const std::string& last_error() const noexcept { return last_error_; }

private:
    UdpTracker udp_;
    FreeTrackReader freetrack_;
    TrackingSourceSelector selector_;
    std::string last_error_;
    std::uint16_t port_ = 4243;
    std::uint64_t freetrack_rejected_ = 0;
    double retry_udp_at_ = 0;
    bool started_ = false;
};

} // namespace dirt_town_tobii
