#include "tracking_input.hpp"

#include <cmath>

namespace dirt_town_tobii {

const char* tracking_source_name(TrackingSource source) noexcept {
    switch (source) {
    case TrackingSource::Udp: return "UDP";
    case TrackingSource::FreeTrack: return "FreeTrack";
    default: return "None";
    }
}

TrackingSourceSelector::TrackingSourceSelector(const TrackingSettings& settings) : filter_(settings) {}

void TrackingSourceSelector::reset() noexcept {
    udp_ = {}; freetrack_ = {};
    filter_.reset();
    selected_ = TrackingSource::None;
    consumed_sequence_ = accepted_ = rejected_ = 0;
    live_ = manual_recenter_pending_ = view_reset_pending_ = false;
}

void TrackingSourceSelector::recenter() noexcept {
    manual_recenter_pending_ = true;
    view_reset_pending_ = true;
    filter_.recenter();
}

bool TrackingSourceSelector::submit(TrackingSource source, const Pose& pose,
                                     double now_seconds, unsigned sample_count) noexcept {
    if (sample_count == 0) return false;
    if ((source != TrackingSource::Udp && source != TrackingSource::FreeTrack) ||
        !is_valid_pose(pose) || !std::isfinite(now_seconds) || now_seconds < 0) {
        rejected_ += sample_count;
        return false;
    }
    auto& sample = source == TrackingSource::Udp ? udp_ : freetrack_;
    sample.pose = pose;
    sample.received_at = now_seconds;
    ++sample.sequence;
    sample.present = true;
    accepted_ += sample_count;
    return true;
}

bool TrackingSourceSelector::fresh(const Sample& sample, double now_seconds) const noexcept {
    const double age = now_seconds - sample.received_at;
    return sample.present && std::isfinite(age) && age >= 0 && age <= filter_.settings().timeout_seconds;
}

TrackingOutput TrackingSourceSelector::tick(double now_seconds, double dt_seconds) noexcept {
    const bool udp_live = fresh(udp_, now_seconds);
    const bool freetrack_live = fresh(freetrack_, now_seconds);
    TrackingSource desired = selected_;
    const bool selected_live = (selected_ == TrackingSource::Udp && udp_live) ||
        (selected_ == TrackingSource::FreeTrack && freetrack_live);
    if (!selected_live) {
        // A simultaneous first sample keeps the established UDP route preferred.
        if (udp_live) desired = TrackingSource::Udp;
        else if (freetrack_live) desired = TrackingSource::FreeTrack;
    }
    const bool switched = desired != selected_;
    if (switched) {
        selected_ = desired;
        filter_.change_source();
    }
    if (selected_ != TrackingSource::None) {
        const auto& sample = selected_ == TrackingSource::Udp ? udp_ : freetrack_;
        if (fresh(sample, now_seconds) && (switched || sample.sequence != consumed_sequence_)) {
            filter_.accept(sample.pose, sample.received_at);
            consumed_sequence_ = sample.sequence;
        }
    }
    if (manual_recenter_pending_) filter_.recenter();
    auto output = filter_.step(now_seconds, dt_seconds);
    live_ = output.receiving;
    // Manual resets also work during an input gap. The pose can wait for
    // fresh data, but the camera must reset only once for that request.
    output.reset_view = view_reset_pending_ ||
        (switched && live_ && output.enabled && !manual_recenter_pending_);
    view_reset_pending_ = false;
    if (live_) manual_recenter_pending_ = false;
    output.accepted_packets = accepted_;
    output.rejected_packets = rejected_;
    return output;
}

TrackingReceiver::TrackingReceiver(const TrackingSettings& settings) : udp_(settings), selector_(settings) {}
TrackingReceiver::~TrackingReceiver() { stop(); }

bool TrackingReceiver::start(std::uint16_t port) {
    stop();
    last_error_.clear();
    selector_.reset();
    port_ = port;
    const bool udp_ready = udp_.start(port);
    const bool freetrack_ready = freetrack_.start();
    started_ = udp_ready || freetrack_ready;
    if (!started_) last_error_ = udp_.last_error() + "; " + freetrack_.last_error();
    return started_;
}

void TrackingReceiver::stop() noexcept {
    udp_.stop();
    freetrack_.stop();
    selector_.reset();
    freetrack_rejected_ = 0;
    retry_udp_at_ = 0;
    started_ = false;
}

TrackingOutput TrackingReceiver::tick(double now_seconds, double dt_seconds) noexcept {
    if (started_ && std::isfinite(now_seconds) && now_seconds >= 0) {
        if (!udp_.running() && now_seconds >= retry_udp_at_) {
            retry_udp_at_ = now_seconds + 1.0;
            try { udp_.start(port_); } catch (...) { /* Keep the independent reader active. */ }
        }
        const auto batch = udp_.poll();
        selector_.reject(batch.rejected);
        if (batch.accepted) selector_.submit(TrackingSource::Udp, batch.latest, now_seconds, batch.accepted);
        Pose pose;
        if (freetrack_.poll(pose, now_seconds))
            selector_.submit(TrackingSource::FreeTrack, pose, now_seconds);
        const auto rejected = freetrack_.rejected_samples();
        if (rejected >= freetrack_rejected_) selector_.reject(rejected - freetrack_rejected_);
        freetrack_rejected_ = rejected;
    }
    return selector_.tick(now_seconds, dt_seconds);
}

} // namespace dirt_town_tobii
