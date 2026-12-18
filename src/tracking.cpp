#include "tracking.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <cerrno>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

namespace dirt_town_tobii {
namespace {

std::array<double, 6> values(const Pose& p) noexcept {
    return {{p.x_cm, p.y_cm, p.z_cm, p.yaw_deg, p.pitch_deg, p.roll_deg}};
}

Pose make_pose(const std::array<double, 6>& v) noexcept {
    return {v[0], v[1], v[2], v[3], v[4], v[5]};
}

bool pose_is_valid(const Pose& p) noexcept {
    const auto v = values(p);
    for (std::size_t i = 0; i < v.size(); ++i) {
        if (!std::isfinite(v[i]) || std::abs(v[i]) > (i < 3 ? 1000.0 : 360.0))
            return false;
    }
    return true;
}

double bounded(double v, double lo, double hi, double fallback) noexcept {
    return std::isfinite(v) ? std::clamp(v, lo, hi) : fallback;
}

double deadzone(double value, double width) noexcept {
    return std::copysign(std::max(0.0, std::abs(value) - width), value);
}

// Exact step response of two equal cascaded low-pass filters. Splitting the
// configured response time in half keeps the mean delay of a steady sweep.
// The second stage gives the camera continuous velocity on held input.
double vertical_response(double value, double& stage, double target,
                         double dt, double response) noexcept {
    if (response <= 0) return stage = target;
    if (dt <= 0) return value;
    const double x = 2.0 * dt / response;
    if (x >= 50.0) return stage = target;
    const double decay = std::exp(-x);
    const double next = target + decay * ((value - target) + x * (stage - target));
    stage = target + decay * (stage - target);
    return next;
}

// Reduce small, rapid pitch fluctuations around any viewing angle. As the
// error grows, ease out the added damping. There is no fixed angle to cross
// to reverse direction and no extra delay if jitter reduction is off.
double pitch_damping(double error, double jitter, double gain) noexcept {
    const double radius = jitter * std::abs(gain);
    if (radius <= 0) return 0;
    const double fraction = error / radius;
    return std::min(.120, .18 * jitter) / (1.0 + fraction * fraction);
}

int socket_error() noexcept {
#ifdef _WIN32
    return WSAGetLastError();
#else
    return errno;
#endif
}

void close_socket(std::uintptr_t s) noexcept {
#ifdef _WIN32
    closesocket(static_cast<SOCKET>(s));
#else
    close(static_cast<int>(s));
#endif
}

} // namespace

bool is_valid_pose(const Pose& pose) noexcept { return pose_is_valid(pose); }

bool decode_packet(const void* bytes, std::size_t size, Pose& result) noexcept {
    static_assert(sizeof(double) == 8 && std::numeric_limits<double>::is_iec559,
                  "OpenTrack UDP requires IEEE-754 binary64 doubles");
    if (!bytes || size != 48)
        return false;
    const auto* b = static_cast<const unsigned char*>(bytes);
    std::array<double, 6> v{};
    for (std::size_t i = 0; i < v.size(); ++i) {
        std::uint64_t bits = 0;
        for (std::size_t j = 0; j < 8; ++j)
            bits |= static_cast<std::uint64_t>(b[i * 8 + j]) << (j * 8);
        std::memcpy(&v[i], &bits, sizeof(double));
    }
    const Pose candidate = make_pose(v);
    if (!is_valid_pose(candidate))
        return false;
    result = candidate;
    return true;
}

PoseFilter::PoseFilter(const TrackingSettings& settings) {
    set_settings(settings);
}

void PoseFilter::set_settings(const TrackingSettings& settings) noexcept {
    const double previous_jitter = settings_.jitter_reduction_degrees;
    if (settings.auto_center_enabled != settings_.auto_center_enabled) {
        have_auto_center_anchor_ = false;
        auto_center_steady_seconds_ = 0;
    }
    settings_ = settings;
    const TrackingSettings defaults;
    for (std::size_t i = 0; i < settings_.gains.size(); ++i)
        settings_.gains[i] = bounded(settings_.gains[i], -10.0, 10.0, defaults.gains[i]);
    settings_.max_translation_cm = bounded(settings_.max_translation_cm, 0, 50, defaults.max_translation_cm);
    settings_.max_yaw_deg = bounded(settings_.max_yaw_deg, 0, 170, defaults.max_yaw_deg);
    settings_.max_pitch_deg = bounded(settings_.max_pitch_deg, 0, 89, defaults.max_pitch_deg);
    settings_.max_roll_deg = bounded(settings_.max_roll_deg, 0, 60, defaults.max_roll_deg);
    settings_.rotation_deadzone_deg = bounded(settings_.rotation_deadzone_deg, 0, 10, defaults.rotation_deadzone_deg);
    settings_.jitter_reduction_degrees = bounded(settings_.jitter_reduction_degrees, 0, 3, defaults.jitter_reduction_degrees);
    if (settings_.jitter_reduction_degrees != previous_jitter)
        have_retained_rotation_ = false;
    settings_.translation_deadzone_cm = bounded(settings_.translation_deadzone_cm, 0, 10, defaults.translation_deadzone_cm);
    for (double& width : settings_.translation_deadzones_cm)
        width = !std::isfinite(width) || width < 0 ? -1.0 : std::min(width, 10.0);
    settings_.position_input_scale = bounded(settings_.position_input_scale, 0, 10, defaults.position_input_scale);
    settings_.smoothing_seconds = bounded(settings_.smoothing_seconds, 0, 2, defaults.smoothing_seconds);
    settings_.loss_return_seconds = bounded(settings_.loss_return_seconds, 0, 2, defaults.loss_return_seconds);
    settings_.timeout_seconds = bounded(settings_.timeout_seconds, 0.05, 5, defaults.timeout_seconds);
    pitch_stage_ = std::clamp(pitch_stage_, -settings_.max_pitch_deg, settings_.max_pitch_deg);
    height_stage_ = std::clamp(height_stage_, -settings_.max_translation_cm, settings_.max_translation_cm);
}

bool PoseFilter::accept(const Pose& pose, double now_seconds) noexcept {
    if (!is_valid_pose(pose) || !std::isfinite(now_seconds) || now_seconds < 0) {
        ++rejected_;
        return false;
    }
    // Do not count a gap in the input stream as a stationary posture.
    if (have_sample_ && (now_seconds < last_received_seconds_ ||
            now_seconds - last_received_seconds_ > settings_.timeout_seconds)) {
        have_auto_center_anchor_ = false;
        auto_center_steady_seconds_ = 0;
        have_retained_rotation_ = false;
        reset_vertical();
    }
    latest_ = pose;
    last_received_seconds_ = now_seconds;
    have_sample_ = true;
    ++accepted_;
    return true;
}

void PoseFilter::reset() noexcept {
    latest_ = {};
    center_ = {};
    filtered_ = {};
    reset_vertical();
    retained_rotation_.fill(0);
    have_retained_rotation_ = false;
    auto_center_anchor_ = {};
    auto_center_steady_seconds_ = 0;
    have_auto_center_anchor_ = false;
    have_sample_ = false;
    have_center_ = false;
    recenter_pending_ = false;
    preserve_offset_on_center_ = false;
    last_received_seconds_ = 0;
    accepted_ = 0;
    rejected_ = 0;
}

void PoseFilter::change_source() noexcept {
    have_sample_ = false;
    have_center_ = false;
    recenter_pending_ = true;
    preserve_offset_on_center_ = true;
    have_retained_rotation_ = false;
    have_auto_center_anchor_ = false;
    auto_center_steady_seconds_ = 0;
}

void PoseFilter::update_auto_center(bool live, double dt_seconds) noexcept {
    if (!settings_.auto_center_enabled || !live || !enabled_ || !have_center_) {
        have_auto_center_anchor_ = false;
        auto_center_steady_seconds_ = 0;
        return;
    }
    const auto current = values(latest_);
    auto center = values(center_);
    const auto anchor = values(auto_center_anchor_);
    bool near_neutral = true;
    bool steady = have_auto_center_anchor_;
    for (std::size_t i = 0; i < current.size(); ++i) {
        double from_center = current[i] - center[i];
        double from_anchor = current[i] - anchor[i];
        if (i >= 3) {
            from_center = std::remainder(from_center, 360.0);
            from_anchor = std::remainder(from_anchor, 360.0);
        }
        // Never absorb a clear deliberate turn or lean. Within this small
        // neutral region, require a stable posture for 1.5 seconds first.
        near_neutral = near_neutral && std::abs(from_center) <= 3.0;
        steady = steady && std::abs(from_anchor) <= (i < 3 ? 0.2 : 0.3);
    }
    if (!near_neutral || !steady) {
        auto_center_anchor_ = latest_;
        have_auto_center_anchor_ = true;
        auto_center_steady_seconds_ = 0;
        return;
    }
    const double previous = auto_center_steady_seconds_;
    auto_center_steady_seconds_ = std::min(previous + dt_seconds, 1.5);
    const double active_dt = std::max(0.0, dt_seconds - std::max(0.0, 1.5 - previous));
    // A five-second time constant adapts a small resting-posture shift slowly.
    // Only the part of a frame after the hold threshold contributes, so this
    // behavior is stable across rendering rates. A manual recenter is immediate.
    const double alpha = -std::expm1(-active_dt / 5.0);
    for (std::size_t i = 0; i < center.size(); ++i) {
        double delta = current[i] - center[i];
        if (i >= 3) delta = std::remainder(delta, 360.0);
        center[i] += alpha * delta;
    }
    center_ = make_pose(center);
}

TrackingOutput PoseFilter::step(double now_seconds, double dt_seconds) noexcept {
    const double dt = bounded(dt_seconds, 0.0, 1.0, 0.0);
    const double age = now_seconds - last_received_seconds_;
    const bool live = have_sample_ && std::isfinite(age) && age >= 0 && age <= settings_.timeout_seconds;
    if (!live && recenter_pending_ && !preserve_offset_on_center_) filtered_ = {};
    if (live && (!have_center_ || recenter_pending_)) {
        center_ = latest_;
        if (!preserve_offset_on_center_) filtered_ = {};
        reset_vertical();
        preserve_offset_on_center_ = false;
        retained_rotation_.fill(0);
        have_retained_rotation_ = true;
        have_center_ = true;
        recenter_pending_ = false;
        have_auto_center_anchor_ = false;
        auto_center_steady_seconds_ = 0;
    }
    update_auto_center(live, dt);
    if (!live || !enabled_)
        have_retained_rotation_ = false;
    std::array<double, 6> target{};
    const auto current = values(latest_);
    const auto center = values(center_);
    const std::array<double, 6> limits{{settings_.max_translation_cm,
        settings_.max_translation_cm, settings_.max_translation_cm,
        settings_.max_yaw_deg, settings_.max_pitch_deg, settings_.max_roll_deg}};
    if (live && enabled_ && have_center_) {
        for (std::size_t i = 0; i < target.size(); ++i) {
            if (i < 3 && !settings_.translation_enabled)
                continue;
            double delta = current[i] - center[i];
            if (i >= 3) delta = std::remainder(delta, 360.0);
            if (i == 3 || i == 5) {
                auto& retained = retained_rotation_[i - 3];
                const double jitter = settings_.jitter_reduction_degrees;
                // A bounded play operator suppresses micro-movement around
                // the current look direction, not just around neutral. It
                // never waits for a timer or drops a sample: slow or fast
                // intentional motion follows once it exceeds this width.
                if (std::abs(delta) <= settings_.rotation_deadzone_deg) {
                    retained = 0; // Returning to neutral cannot stick off-center.
                } else if (jitter <= 0 || !have_retained_rotation_) {
                    retained = delta;
                } else {
                    const double change = std::remainder(delta - retained, 360.0);
                    if (std::abs(change) > jitter)
                        retained = std::remainder(retained + std::copysign(std::abs(change) - jitter, change), 360.0);
                }
                delta = retained;
            }
            double width = settings_.rotation_deadzone_deg;
            double scale = settings_.gains[i];
            if (i < 3) {
                width = settings_.translation_deadzones_cm[i] < 0 ?
                    settings_.translation_deadzone_cm : settings_.translation_deadzones_cm[i];
                scale *= settings_.position_input_scale;
            }
            delta = deadzone(delta, width);
            target[i] = std::clamp(delta * scale, -limits[i], limits[i]);
        }
        have_retained_rotation_ = true;
    }
    // Time-based exponential response is independent of the game's frame rate.
    const double tau = live && enabled_ ? settings_.smoothing_seconds : settings_.loss_return_seconds;
    const double alpha = tau <= 0 ? 1.0 : -std::expm1(-dt / tau);
    // A single delayed render after fast callbacks must not apply the newest
    // pose as if it had been held for the whole pause. Keep real time for
    // packet age, loss, and sustained low frame rates.
    const double vertical_dt = dt > .025 && fast_updates_seconds_ >= .08 ? 1.0 / 60.0 : dt;
    fast_updates_seconds_ = dt > .020 ? 0.0 : std::min(.080, fast_updates_seconds_ + dt);
    auto filtered = values(filtered_);
    for (std::size_t i = 0; i < filtered.size(); ++i) {
        if (live && enabled_ && i == 4) {
            const double extra = pitch_damping(target[i] - filtered[i],
                settings_.jitter_reduction_degrees, settings_.gains[i]);
            filtered[i] = vertical_response(filtered[i], pitch_stage_, target[i], vertical_dt, tau + extra);
        } else if (live && enabled_ && i == 1 && settings_.translation_enabled) {
            filtered[i] = vertical_response(filtered[i], height_stage_, target[i], vertical_dt, tau);
        } else {
            filtered[i] += alpha * (target[i] - filtered[i]);
        }
        filtered[i] = std::clamp(filtered[i], -limits[i], limits[i]);
        if (std::abs(filtered[i]) < 1e-6)
            filtered[i] = 0;
        if (i < 3 && !settings_.translation_enabled)
            filtered[i] = 0;
    }
    filtered_ = make_pose(filtered);
    if (!live || !enabled_) reset_vertical();
    if (!settings_.translation_enabled) height_stage_ = 0;
    return {filtered_, live, enabled_, accepted_, rejected_};
}

UdpTracker::UdpTracker(const TrackingSettings& settings) : filter_(settings) {}
UdpTracker::~UdpTracker() { stop(); }

bool UdpTracker::start(std::uint16_t port) {
    stop();
    last_error_.clear();
    filter_.reset();
#ifdef _WIN32
    WSADATA data{};
    const int startup_result = WSAStartup(MAKEWORD(2, 2), &data);
    if (startup_result != 0) {
        last_error_ = "WSAStartup failed: " + std::to_string(startup_result);
        return false;
    }
    sockets_initialized_ = true;
    const SOCKET s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s == INVALID_SOCKET) {
#else
    const int s = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    if (s < 0) {
#endif
        last_error_ = "Cannot create tracking UDP socket: " + std::to_string(socket_error());
        stop();
        return false;
    }
    socket_ = static_cast<std::uintptr_t>(s);
#ifdef _WIN32
    BOOL exclusive = TRUE;
    if (setsockopt(s, SOL_SOCKET, SO_EXCLUSIVEADDRUSE,
                   reinterpret_cast<const char*>(&exclusive), sizeof(exclusive)) != 0) {
        last_error_ = "Cannot exclusively bind tracking UDP port: " + std::to_string(socket_error());
        stop();
        return false;
    }
    u_long nonblocking = 1;
    const bool nonblocking_ok = ioctlsocket(s, FIONBIO, &nonblocking) == 0;
#else
    const int flags = fcntl(s, F_GETFL, 0);
    const bool nonblocking_ok = flags >= 0 && fcntl(s, F_SETFL, flags | O_NONBLOCK) == 0;
#endif
    if (!nonblocking_ok) {
        last_error_ = "Cannot set tracking UDP socket nonblocking: " + std::to_string(socket_error());
        stop();
        return false;
    }
    sockaddr_in endpoint{};
    endpoint.sin_family = AF_INET;
    endpoint.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    endpoint.sin_port = htons(port);
    if (bind(s, reinterpret_cast<const sockaddr*>(&endpoint), sizeof(endpoint)) != 0) {
        last_error_ = "Cannot bind 127.0.0.1:" + std::to_string(port) +
            " (already in use or unavailable), socket error " + std::to_string(socket_error());
        stop();
        return false;
    }
#ifdef _WIN32
    int endpoint_size = sizeof(endpoint);
#else
    socklen_t endpoint_size = sizeof(endpoint);
#endif
    if (getsockname(s, reinterpret_cast<sockaddr*>(&endpoint), &endpoint_size) != 0) {
        last_error_ = "Cannot query tracking UDP port: " + std::to_string(socket_error());
        stop();
        return false;
    }
    bound_port_ = ntohs(endpoint.sin_port);
    return true;
}

void UdpTracker::stop() noexcept {
    if (running()) {
        close_socket(socket_);
        socket_ = invalid_socket;
    }
    bound_port_ = 0;
#ifdef _WIN32
    if (sockets_initialized_) {
        WSACleanup();
        sockets_initialized_ = false;
    }
#endif
}

PoseBatch UdpTracker::poll() noexcept {
    PoseBatch batch;
    if (running()) {
        // Read one byte beyond the valid packet size to distinguish oversized
        // UDP datagrams. A bounded drain avoids blocking the game on a flood;
        // intermediate packets update only the sample, not the camera/filter.
        for (unsigned count = 0; count < 256; ++count) {
            unsigned char packet[49]{};
            sockaddr_in sender{};
#ifdef _WIN32
            int sender_size = sizeof(sender);
            const int bytes = recvfrom(static_cast<SOCKET>(socket_),
                reinterpret_cast<char*>(packet), sizeof(packet), 0,
                reinterpret_cast<sockaddr*>(&sender), &sender_size);
#else
            socklen_t sender_size = sizeof(sender);
            const auto bytes = recvfrom(static_cast<int>(socket_), packet, sizeof(packet), 0,
                reinterpret_cast<sockaddr*>(&sender), &sender_size);
#endif
            if (bytes < 0) {
                const int error = socket_error();
#ifdef _WIN32
                if (error == WSAEMSGSIZE) { ++batch.rejected; continue; }
                if (error == WSAEINTR) continue;
#else
                if (error == EINTR) continue;
#endif
                break; // Would-block and errors both retain timeout behavior.
            }
            Pose pose;
            if (sender.sin_family != AF_INET ||
                sender.sin_addr.s_addr != htonl(INADDR_LOOPBACK) ||
                !decode_packet(packet, static_cast<std::size_t>(bytes), pose)) {
                ++batch.rejected;
                continue;
            }
            batch.latest = pose;
            ++batch.accepted;
        }
    }
    return batch;
}

TrackingOutput UdpTracker::tick(double now_seconds, double dt_seconds) noexcept {
    const auto batch = poll();
    for (unsigned i = 0; i < batch.rejected; ++i) filter_.reject();
    for (unsigned i = 0; i < batch.accepted; ++i) filter_.accept(batch.latest, now_seconds);
    return filter_.step(now_seconds, dt_seconds);
}

} // namespace dirt_town_tobii
