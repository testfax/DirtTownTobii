#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>

namespace dirt_town_tobii {

// Canonical OpenTrack pose: x/y/z in centimetres; yaw/pitch/roll in degrees.
// No Tobii SDK, vJoy, mouse, keyboard or controller output is involved here.
struct Pose {
    double x_cm = 0.0;
    double y_cm = 0.0;
    double z_cm = 0.0;
    double yaw_deg = 0.0;
    double pitch_deg = 0.0;
    double roll_deg = 0.0;
};

// Exactly 48 bytes, six little-endian IEEE-754 doubles. A rejected packet
// leaves result unchanged. Source values are bounded independently of the
// more restrictive configurable camera limits below.
bool decode_packet(const void* bytes, std::size_t size, Pose& result) noexcept;
bool is_valid_pose(const Pose& pose) noexcept;

struct TrackingSettings {
    // Negative gains invert that axis. Cockpit position offsets default to on.
    std::array<double, 6> gains{{1.0, 1.0, 1.0, 2.0, 2.0, 1.0}};
    double max_translation_cm = 20.0;
    double max_yaw_deg = 140.0;
    double max_pitch_deg = 80.0;
    double max_roll_deg = 30.0;
    double rotation_deadzone_deg = 1.0;
    // Physical degrees before gain. Yaw and roll use a floating deadband.
    // Pitch uses this as the range for extra damping, without backlash.
    double jitter_reduction_degrees = 0.35;
    double translation_deadzone_cm = 0.30;
    // Per-axis x/y/z dead zones. A negative value uses the legacy common
    // translation_deadzone_cm, so existing profiles and callers keep working.
    std::array<double, 3> translation_deadzones_cm{{-1.0, -1.0, -1.0}};
    double position_input_scale = 1.0;
    double smoothing_seconds = 0.06;
    double loss_return_seconds = 0.20;
    double timeout_seconds = 0.40;
    bool translation_enabled = true;
    // Conservative posture adaptation; independent implementation, not the
    // proprietary Tobii/Star Citizen Extended View algorithm. See tracking.cpp.
    bool auto_center_enabled = false;
};

struct TrackingOutput {
    Pose offset{};
    bool receiving = false;
    bool enabled = true;
    std::uint64_t accepted_packets = 0;
    std::uint64_t rejected_packets = 0;
    // One pulse for a new neutral reference. Continuous drift correction
    // must never hold the game camera at center against mouse input.
    bool reset_view = false;
};

// Pure time-driven processing: caller supplies monotonic seconds.
// First valid sample is automatically centered. Recenter applies to the newest
// valid sample at the next step, waiting for data if the feed is currently stale.
class PoseFilter {
public:
    explicit PoseFilter(const TrackingSettings& settings = {});
    void set_settings(const TrackingSettings& settings) noexcept;
    const TrackingSettings& settings() const noexcept { return settings_; }
    bool accept(const Pose& pose, double now_seconds) noexcept;
    void reject() noexcept { ++rejected_; }
    void recenter() noexcept { recenter_pending_ = true; preserve_offset_on_center_ = false; }
    // A newly selected transport has its own neutral reference. Preserve the
    // visible offset while the existing smoothing eases into that reference.
    void change_source() noexcept;
    void set_enabled(bool enabled) noexcept { enabled_ = enabled; }
    void reset() noexcept;
    TrackingOutput step(double now_seconds, double dt_seconds) noexcept;

private:
    TrackingSettings settings_{};
    Pose latest_{};
    Pose center_{};
    Pose filtered_{};
    std::array<double, 3> retained_rotation_{};
    // Intermediate values of two cascaded one-pole filters, in output units.
    double pitch_stage_ = 0.0;
    double height_stage_ = 0.0;
    double fast_updates_seconds_ = 0.0;
    void reset_vertical() noexcept {
        fast_updates_seconds_ = 0.0;
        pitch_stage_ = filtered_.pitch_deg;
        height_stage_ = filtered_.y_cm;
    }
    Pose auto_center_anchor_{};
    double last_received_seconds_ = 0.0;
    double auto_center_steady_seconds_ = 0.0;
    bool have_auto_center_anchor_ = false;
    bool have_sample_ = false;
    bool have_center_ = false;
    bool have_retained_rotation_ = false;
    bool recenter_pending_ = false;
    bool preserve_offset_on_center_ = false;
    bool enabled_ = true;
    std::uint64_t accepted_ = 0;
    std::uint64_t rejected_ = 0;
    void update_auto_center(bool live, double dt_seconds) noexcept;
};

struct PoseBatch {
    Pose latest{};
    unsigned accepted = 0;
    unsigned rejected = 0;
};

// Serialized receiver. Complete start before publishing to the frame thread;
// never overlap start/stop/tick/recenter. No worker thread, blocking receive,
// persistent files or input hooks.
// Bind is exclusively loopback; another application cannot share this port.
class UdpTracker {
public:
    explicit UdpTracker(const TrackingSettings& settings = {});
    ~UdpTracker();
    UdpTracker(const UdpTracker&) = delete;
    UdpTracker& operator=(const UdpTracker&) = delete;

    bool start(std::uint16_t port = 4243);
    void stop() noexcept;
    bool running() const noexcept { return socket_ != invalid_socket; }
    std::uint16_t bound_port() const noexcept { return bound_port_; }
    const std::string& last_error() const noexcept { return last_error_; }
    void set_settings(const TrackingSettings& settings) noexcept { filter_.set_settings(settings); }
    void recenter() noexcept { filter_.recenter(); }
    void set_enabled(bool enabled) noexcept { filter_.set_enabled(enabled); }
    // Unfiltered transport polling for the automatic input selector. A drain
    // keeps only the newest valid pose and has the same bounded work as tick.
    PoseBatch poll() noexcept;
    TrackingOutput tick(double now_seconds, double dt_seconds) noexcept;

private:
    static constexpr std::uintptr_t invalid_socket = ~std::uintptr_t{0};
    std::uintptr_t socket_ = invalid_socket;
    std::uint16_t bound_port_ = 0;
    bool sockets_initialized_ = false;
    PoseFilter filter_;
    std::string last_error_;
};

} // namespace dirt_town_tobii
