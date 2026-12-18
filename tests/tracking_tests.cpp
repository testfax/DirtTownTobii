#include "../src/tracking.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace dirt_town_tobii;

namespace {
unsigned checks = 0;
void require(bool condition, const char* message) {
    ++checks;
    if (!condition) {
        std::fprintf(stderr, "FAIL: %s\n", message);
        std::exit(1);
    }
}
void check_near(double actual, double expected, const char* message, double epsilon = 1e-9) {
    if (std::abs(actual - expected) > epsilon || !std::isfinite(actual))
        std::fprintf(stderr, "%s: actual %.17g expected %.17g\n", message, actual, expected);
    require(std::isfinite(actual) && std::abs(actual - expected) <= epsilon, message);
}

std::array<unsigned char, 48> encode(const std::array<double, 6>& values) {
    std::array<unsigned char, 48> packet{};
    for (unsigned i = 0; i < 6; ++i) {
        std::uint64_t bits = 0;
        std::memcpy(&bits, &values[i], sizeof(bits));
        for (unsigned j = 0; j < 8; ++j)
            packet[i * 8 + j] = static_cast<unsigned char>((bits >> (j * 8)) & 0xff);
    }
    return packet;
}

TrackingSettings instant_settings() {
    TrackingSettings settings;
    settings.gains = {{1, 1, 1, 1, 1, 1}};
    settings.smoothing_seconds = 0;
    settings.rotation_deadzone_deg = 0;
    settings.jitter_reduction_degrees = 0;
    settings.translation_deadzone_cm = 0;
    settings.translation_enabled = false;
    return settings;
}

void test_decoder() {
    const auto packet = encode({{12.25, -2.5, 60.0, -135.5, 42.125, -5.0}});
    Pose p;
    require(decode_packet(packet.data(), packet.size(), p), "valid 48-byte pose accepted");
    check_near(p.x_cm, 12.25, "x cm");
    check_near(p.y_cm, -2.5, "negative y cm");
    check_near(p.z_cm, 60.0, "z cm");
    check_near(p.yaw_deg, -135.5, "negative yaw degrees");
    check_near(p.pitch_deg, 42.125, "pitch degrees");
    check_near(p.roll_deg, -5.0, "negative roll degrees");
    require(!decode_packet(nullptr, 48, p), "null rejected");
    for (auto size : {0u, 1u, 47u, 49u, 512u})
        require(!decode_packet(packet.data(), size, p), "wrong packet length rejected");
    check_near(p.yaw_deg, -135.5, "rejection does not change output");
    for (unsigned axis = 0; axis < 6; ++axis) {
        for (double bad : {std::numeric_limits<double>::quiet_NaN(),
                           std::numeric_limits<double>::infinity(),
                           -std::numeric_limits<double>::infinity(),
                           axis < 3 ? 1000.001 : 360.001}) {
            std::array<double, 6> values{};
            values[axis] = bad;
            const auto invalid = encode(values);
            require(!decode_packet(invalid.data(), invalid.size(), p), "invalid/range data rejected");
        }
    }
    const auto limits = encode({{-1000, 1000, 0, -360, 360, 0}});
    require(decode_packet(limits.data(), limits.size(), p), "inclusive source limits");
}

void test_center_and_gain() {
    auto settings = instant_settings();
    settings.gains[3] = -2;
    PoseFilter filter(settings);
    auto output = filter.step(10, 1.0 / 60);
    require(!output.receiving, "no data remains inactive");
    check_near(output.offset.yaw_deg, 0, "no data neutral");
    require(filter.accept({4, 5, 60, 20, -5, 2}, 10), "initial pose");
    output = filter.step(10, 1.0 / 60);
    check_near(output.offset.yaw_deg, 0, "first sample centered");
    require(output.receiving, "receiving after valid input");
    filter.accept({8, 9, 62, 30, 5, 7}, 10.1);
    output = filter.step(10.1, 0.1);
    check_near(output.offset.yaw_deg, -20, "negative gain inverts");
    check_near(output.offset.pitch_deg, 10, "pitch offset");
    check_near(output.offset.roll_deg, 5, "roll offset");
    check_near(output.offset.x_cm, 0, "translation disabled");
    filter.recenter();
    output = filter.step(10.11, 0.01);
    check_near(output.offset.yaw_deg, 0, "manual recenter immediate on live sample");
    check_near(output.offset.pitch_deg, 0, "manual recenter all angles");
    settings.translation_enabled = true;
    settings.gains[0] = 2;
    filter.set_settings(settings);
    filter.accept({40, -40, 70, 120, 100, 100}, 10.2);
    output = filter.step(10.2, 0.1);
    check_near(output.offset.x_cm, 20, "translation clamped");
    check_near(output.offset.y_cm, -20, "negative translation clamped");
    check_near(output.offset.z_cm, 8, "translation relative to recenter");
    check_near(output.offset.yaw_deg, -140, "yaw clamped");
    check_near(output.offset.pitch_deg, 80, "pitch clamped");
    check_near(output.offset.roll_deg, 30, "roll clamped");
}

void test_deadzone_and_wrap() {
    auto settings = instant_settings();
    settings.rotation_deadzone_deg = 1;
    settings.translation_deadzone_cm = .5;
    settings.translation_enabled = true;
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, 0.01);
    filter.accept({.4, 1, -1, .5, 2, -2}, .01);
    const auto out = filter.step(.01, .01);
    check_near(out.offset.x_cm, 0, "translation within deadzone");
    check_near(out.offset.y_cm, .5, "positive continuous translation deadzone");
    check_near(out.offset.z_cm, -.5, "negative continuous translation deadzone");
    check_near(out.offset.yaw_deg, 0, "rotation within deadzone");
    check_near(out.offset.pitch_deg, 1, "positive continuous rotation deadzone");
    check_near(out.offset.roll_deg, -1, "negative continuous rotation deadzone");
    PoseFilter wrap(instant_settings());
    wrap.accept({0, 0, 0, 179, 0, 0}, 0);
    wrap.step(0, 0.01);
    wrap.accept({0, 0, 0, -179, 0, 0}, .01);
    check_near(wrap.step(.01, .01).offset.yaw_deg, 2, "angle wrap uses shortest difference");
}

void test_loss_and_reacquisition() {
    auto settings = instant_settings();
    settings.timeout_seconds = .1;
    settings.loss_return_seconds = .1;
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, .01);
    filter.accept({0, 0, 0, 40, 0, 0}, .05);
    check_near(filter.step(.05, .05).offset.yaw_deg, 40, "tracking motion");
    filter.accept({0, 0, 0, std::numeric_limits<double>::quiet_NaN(), 0, 0}, .20);
    auto output = filter.step(.20, .1);
    require(!output.receiving, "bad packet does not refresh watchdog");
    require(output.offset.yaw_deg > 0 && output.offset.yaw_deg < 40, "loss returns smoothly");
    check_near(output.offset.yaw_deg, 40 * std::exp(-1.0), "loss return uses exponential decay");
    filter.recenter(); // Request while stale must await a fresh sample.
    output = filter.step(.30, .1);
    require(!output.receiving, "recenter alone does not make feed live");
    filter.accept({0, 0, 0, -30, 10, 0}, .31);
    output = filter.step(.31, .01);
    check_near(output.offset.yaw_deg, 0, "pending recenter uses reacquired pose");
    check_near(output.offset.pitch_deg, 0, "reacquired pitch center");
    filter.accept({0, 0, 0, -10, 10, 0}, .32);
    check_near(filter.step(.32, .01).offset.yaw_deg, 20, "motion after reacquire");
    filter.set_enabled(false);
    output = filter.step(.33, .01);
    require(!output.enabled && output.receiving, "toggle separate from data health");
    require(output.offset.yaw_deg < 20 && output.offset.yaw_deg > 0, "disable returns smoothly");
    filter.set_enabled(true);
    check_near(filter.step(.34, .01).offset.yaw_deg, 20, "reenable preserves neutral reference");
    require(output.rejected_packets == 1, "invalid packet counted");
}

double smooth_after(unsigned count) {
    auto settings = instant_settings();
    settings.smoothing_seconds = .08;
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, .01);
    TrackingOutput output;
    for (unsigned i = 1; i <= count; ++i) {
        const double now = static_cast<double>(i) * .2 / count;
        filter.accept({0, 0, 0, 50, 0, 0}, now);
        output = filter.step(now, .2 / count);
    }
    return output.offset.yaw_deg;
}

void test_timing_and_settings() {
    check_near(smooth_after(10), smooth_after(60), "smoothing independent of frame rate", 1e-10);
    auto settings = instant_settings();
    settings.gains[3] = std::numeric_limits<double>::quiet_NaN();
    settings.max_pitch_deg = std::numeric_limits<double>::infinity();
    settings.timeout_seconds = -5;
    settings.smoothing_seconds = -1;
    PoseFilter filter(settings);
    check_near(filter.settings().gains[3], 2.0, "invalid gain uses requested default");
    check_near(filter.settings().max_pitch_deg, 80, "invalid limit sanitized");
    check_near(filter.settings().timeout_seconds, .05, "negative timeout clamped");
    check_near(filter.settings().smoothing_seconds, 0, "negative smoothing clamped");
    require(!filter.accept({}, -1), "negative timestamp rejected");
    require(!filter.accept({}, std::numeric_limits<double>::quiet_NaN()), "invalid timestamp rejected");
    filter.accept({}, 1);
    filter.step(1, .01);
    filter.accept({0, 0, 0, 10, 0, 0}, 1.01);
    const auto out = filter.step(1.01, std::numeric_limits<double>::quiet_NaN());
    require(std::isfinite(out.offset.yaw_deg), "invalid dt cannot poison camera");
}

void test_position_controls() {
    auto settings = instant_settings();
    settings.translation_enabled = true;
    settings.max_translation_cm = 50;
    settings.translation_deadzone_cm = 4; // Per-axis values override the legacy setting.
    settings.translation_deadzones_cm = {{1, 2, 3}};
    settings.position_input_scale = 2;
    settings.gains = {{2, 3, 4, 2.5, 3, 1}};
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, .01);
    filter.accept({2, 4, 6, 4, 5, 1}, .01);
    auto out = filter.step(.01, .01);
    check_near(out.offset.x_cm, 4, "left/right dead zone and position scale");
    check_near(out.offset.y_cm, 12, "up/down dead zone and position scale");
    check_near(out.offset.z_cm, 24, "forward/back dead zone and position scale");
    check_near(out.offset.yaw_deg, 10, "position scale leaves yaw unchanged");
    check_near(out.offset.pitch_deg, 15, "position scale leaves pitch unchanged");

    // Changing a single dead zone must not affect the other axes.
    settings.translation_deadzones_cm[0] = 2;
    filter.set_settings(settings);
    out = filter.step(.02, .01);
    check_near(out.offset.x_cm, 0, "left/right dead zone independent");
    check_near(out.offset.y_cm, 12, "left/right change preserves up/down");
    check_near(out.offset.z_cm, 24, "left/right change preserves forward/back");
    settings.translation_deadzones_cm[1] = 4;
    filter.set_settings(settings);
    out = filter.step(.03, .01);
    check_near(out.offset.y_cm, 0, "up/down dead zone independent");
    check_near(out.offset.z_cm, 24, "up/down change preserves forward/back");
    settings.translation_deadzones_cm[2] = 6;
    filter.set_settings(settings);
    check_near(filter.step(.04, .01).offset.z_cm, 0, "forward/back dead zone independent");

    settings.translation_deadzones_cm = {{-1, -1, -1}};
    settings.translation_deadzone_cm = 1;
    settings.position_input_scale = 1;
    settings.gains = {{1, 1, 1, 1, 1, 1}};
    filter.set_settings(settings);
    out = filter.step(.05, .01);
    check_near(out.offset.x_cm, 1, "legacy common dead zone x retained");
    check_near(out.offset.y_cm, 3, "legacy common dead zone y retained");
    check_near(out.offset.z_cm, 5, "legacy common dead zone z retained");
    settings.position_input_scale = 0;
    filter.set_settings(settings);
    out = filter.step(.06, .01);
    check_near(out.offset.x_cm, 0, "zero position scale disables position response");
    check_near(out.offset.yaw_deg, 4, "zero position scale keeps rotation");

    settings.position_input_scale = std::numeric_limits<double>::quiet_NaN();
    settings.translation_deadzones_cm = {{std::numeric_limits<double>::quiet_NaN(), 12, -10}};
    filter.set_settings(settings);
    check_near(filter.settings().position_input_scale, 1, "invalid position scale sanitized");
    check_near(filter.settings().translation_deadzones_cm[0], -1, "invalid axis dead zone falls back to legacy");
    check_near(filter.settings().translation_deadzones_cm[1], 10, "axis dead zone bounded");
    check_near(filter.settings().translation_deadzones_cm[2], -1, "negative axis dead zone means legacy fallback");
}

void test_floating_jitter_reduction() {
    auto settings = instant_settings();
    settings.jitter_reduction_degrees = .35;
    settings.loss_return_seconds = 0;
    settings.max_yaw_deg = 170;
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, 0);
    filter.accept({0, 0, 0, 30, -20, 5}, .01);
    auto output = filter.step(.01, .01);
    check_near(output.offset.yaw_deg, 29.65, "intentional turn follows in same frame with bounded jitter offset");
    check_near(output.offset.pitch_deg, -20, "large pitch motion follows without a fixed angular offset");
    check_near(output.offset.roll_deg, 4.65, "floating deadband is per rotational axis");
    filter.accept({0, 0, 0, 30.1, -20.1, 5.1}, .02);
    const auto retained = filter.step(.02, .01).offset;
    std::array<double, 3> maximum_jitter{};
    for (unsigned i = 0; i < 600; ++i) {
        const double now = .03 + i / 60.0;
        const double noise = i % 2 ? -.1 : .1;
        filter.accept({0, 0, 0, 30 + noise, -20 + noise, 5 + noise}, now);
        output = filter.step(now, 1.0 / 60);
        maximum_jitter[0] = std::max(maximum_jitter[0], std::abs(output.offset.yaw_deg - retained.yaw_deg));
        maximum_jitter[1] = std::max(maximum_jitter[1], std::abs(output.offset.pitch_deg - retained.pitch_deg));
        maximum_jitter[2] = std::max(maximum_jitter[2], std::abs(output.offset.roll_deg - retained.roll_deg));
    }
    check_near(maximum_jitter[0], 0, "off-center bounded yaw noise cannot move retained view");
    require(maximum_jitter[1] < .01, "pitch damping keeps 0.1 degree alternating noise under 0.01 degrees");
    check_near(maximum_jitter[2], 0, "off-center bounded roll noise cannot move retained view");

    // Small successive intentional movements must accumulate against a fixed
    // retained point, rather than disappear in a per-frame delta threshold.
    PoseFilter slow(settings);
    slow.accept({}, 0); slow.step(0, 0);
    bool slow_turn_bounded = true;
    for (unsigned i = 1; i <= 1000; ++i) {
        const double angle = i * .001;
        slow.accept({0, 0, 0, angle, 0, 0}, i / 60.0);
        output = slow.step(i / 60.0, 1.0 / 60);
        slow_turn_bounded = slow_turn_bounded && angle - output.offset.yaw_deg <= .350000001 && output.offset.yaw_deg <= angle;
    }
    require(slow_turn_bounded, "slow continuous turn retains bounded angular lag");
    check_near(output.offset.yaw_deg, .65, "sub-threshold increments accumulate into real slow movement");
    bool fast_turn_bounded = true;
    for (unsigned i = 1; i <= 10; ++i) {
        const double now = 17 + i / 33.0;
        slow.accept({0, 0, 0, i * 12.0, 0, 0}, now);
        output = slow.step(now, 1.0 / 33);
        // The initial long gap resets retention; later fast motion follows
        // immediately, without any confirmation timer or input freeze.
        fast_turn_bounded = fast_turn_bounded && std::abs(i * 12.0 - output.offset.yaw_deg) <= .350000001;
    }
    require(fast_turn_bounded, "fast turn is never held for confirmation");

    settings.rotation_deadzone_deg = .25;
    filter.set_settings(settings);
    filter.accept({0, 0, 0, 0, 0, 0}, 11);
    output = filter.step(11, .01);
    check_near(output.offset.yaw_deg, 0, "returning inside neutral zone clears retained yaw offset");
    check_near(output.offset.pitch_deg, 0, "returning inside neutral zone clears retained pitch offset");
    filter.accept({0, 0, 0, 30, 20, 0}, 11.01); filter.step(11.01, .01);
    filter.recenter();
    output = filter.step(11.02, .01);
    check_near(output.offset.yaw_deg, 0, "manual recenter resets floating deadband");
    filter.accept({0, 0, 0, 30.1, 20.1, 0}, 11.03);
    output = filter.step(11.03, .01);
    check_near(output.offset.yaw_deg, 0, "small motion after recenter does not restore previous anchor");

    filter.accept({0, 0, 0, 40, 20, 0}, 11.04); filter.step(11.04, .01);
    filter.set_enabled(false); output = filter.step(11.05, .01);
    check_near(output.offset.yaw_deg, 0, "disabled tracking returns to stock view with jitter filter");
    filter.accept({0, 0, 0, 50, 20, 0}, 11.06);
    filter.set_enabled(true); output = filter.step(11.06, .01);
    check_near(output.offset.yaw_deg, 19.75, "re-enable starts from fresh pose, not stale floating anchor");
    output = filter.step(12, .94);
    require(!output.receiving, "jitter reduction cannot hide missing packets");
    filter.accept({0, 0, 0, 45, 20, 0}, 12.01);
    output = filter.step(12.01, .01);
    check_near(output.offset.yaw_deg, 14.75, "reacquisition starts from fresh pose");

    PoseFilter wrap(settings);
    wrap.accept({0, 0, 0, 179, 0, 0}, 0); wrap.step(0, 0);
    wrap.accept({0, 0, 0, -179, 0, 0}, .01);
    check_near(wrap.step(.01, .01).offset.yaw_deg, 1.4, "floating deadband keeps angle seam relative to recenter");
    settings.jitter_reduction_degrees = 0;
    wrap.set_settings(settings);
    check_near(wrap.step(.02, .01).offset.yaw_deg, 1.75, "zero jitter width restores legacy response immediately");
    settings.jitter_reduction_degrees = std::numeric_limits<double>::quiet_NaN();
    wrap.set_settings(settings);
    check_near(wrap.settings().jitter_reduction_degrees, .35, "invalid jitter width uses default");
    settings.jitter_reduction_degrees = 100;
    wrap.set_settings(settings);
    check_near(wrap.settings().jitter_reduction_degrees, 3, "jitter width bounded");
}

void test_default_compatibility() {
    TrackingSettings settings;
    check_near(settings.jitter_reduction_degrees, .35, "floating jitter reduction enabled by default");
    settings.jitter_reduction_degrees = 0;
    require(!settings.auto_center_enabled, "auto center opt-in preserves existing behavior");
    check_near(settings.position_input_scale, 1, "position scale defaults to identity");
    require(settings.translation_enabled, "position offsets enabled by default");
    settings.smoothing_seconds = 0;
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, .01);
    filter.accept({1, 2, 3, 10, -10, 0}, .01);
    auto out = filter.step(.01, .01);
    check_near(out.offset.x_cm, .70, "requested default left/right dead zone");
    check_near(out.offset.y_cm, 1.70, "requested default up/down dead zone");
    check_near(out.offset.z_cm, 2.70, "requested default forward/back dead zone");
    check_near(out.offset.yaw_deg, 18.0, "requested default yaw sensitivity and stabilization");
    check_near(out.offset.pitch_deg, -18.0, "requested default pitch sensitivity and stabilization");
    filter.accept({1, 1, 1, 1, 1, 0}, .02);
    for (unsigned i = 0; i < 1000; ++i) {
        const double now = .02 + i * .01;
        filter.accept({1, 1, 1, 1, 1, 0}, now);
        out = filter.step(now, .01);
    }
    check_near(out.offset.yaw_deg, 0.0, "requested center stabilization includes its boundary");
    check_near(out.offset.x_cm, .70, "default stable position does not drift");
}

double auto_center_after(unsigned frames, double duration, Pose resting_pose) {
    auto settings = instant_settings();
    settings.translation_enabled = true;
    settings.auto_center_enabled = true;
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, 0);
    filter.accept(resting_pose, .01);
    filter.step(.01, 0); // Establish the stationary anchor without advancing time.
    TrackingOutput output;
    for (unsigned i = 1; i <= frames; ++i) {
        const double dt = duration / frames;
        const double now = .01 + i * dt;
        filter.accept(resting_pose, now);
        output = filter.step(now, dt);
    }
    return output.offset.yaw_deg;
}

void test_auto_center() {
    const Pose small_shift{1, 1, 1, 2, 1, 0};
    check_near(auto_center_after(150, 1.5, small_shift), 2, "stable hold required before automatic centering");
    check_near(auto_center_after(650, 6.5, small_shift), 2 * std::exp(-1.0), "small stable posture adapts slowly");
    check_near(auto_center_after(195, 6.5, small_shift), auto_center_after(975, 6.5, small_shift),
        "auto centering independent of rendering rate", 1e-10);
    check_near(auto_center_after(600, 10, {0, 0, 0, 20, 0, 0}), 20,
        "intentional sustained yaw is not automatically canceled");
    check_near(auto_center_after(600, 10, {10, 0, 0, 2, 0, 0}), 2,
        "intentional sustained lean prevents automatic neutral drift");
    check_near(auto_center_after(600, 10, {0, 0, 0, 2, 20, 0}), 2,
        "intentional sustained pitch prevents automatic neutral drift");

    auto settings = instant_settings();
    settings.translation_enabled = true;
    settings.auto_center_enabled = true;
    settings.timeout_seconds = .1;
    settings.loss_return_seconds = 0;
    PoseFilter filter(settings);
    filter.accept({}, 0);
    filter.step(0, 0);
    filter.accept({1, 2, -1, 2, 1, 0}, .01);
    filter.step(.01, 0);
    for (unsigned i = 1; i <= 130; ++i) {
        const double now = .01 + i * .05;
        filter.accept({1, 2, -1, 2, 1, 0}, now);
        filter.step(now, .05);
    }
    auto out = filter.step(6.51, 0);
    check_near(out.offset.x_cm, std::exp(-1.0), "auto center adapts position x");
    check_near(out.offset.y_cm, 2 * std::exp(-1.0), "auto center adapts position y");
    check_near(out.offset.z_cm, -std::exp(-1.0), "auto center adapts position z");
    const double before_loss = out.offset.yaw_deg;
    out = filter.step(7, .49);
    require(!out.receiving, "auto center does not hide timeout");
    check_near(out.offset.yaw_deg, 0, "timeout returns view to center");
    filter.accept({1, 2, -1, 2, 1, 0}, 8);
    out = filter.step(8, 1);
    check_near(out.offset.yaw_deg, before_loss, "data gap cannot count toward auto center hold");
    filter.set_enabled(false);
    filter.step(8.01, .01);
    filter.set_enabled(true);
    filter.accept({1, 2, -1, 2, 1, 0}, 8.02);
    out = filter.step(8.02, .01);
    check_near(out.offset.yaw_deg, before_loss, "reenable requires new stable hold");
    filter.recenter();
    out = filter.step(8.03, .01);
    check_near(out.offset.yaw_deg, 0, "manual recenter remains immediate with auto center enabled");
    check_near(out.offset.x_cm, 0, "manual recenter resets automatic position reference");

    // Repeated sub-threshold turns that continue moving must never be treated
    // as a stationary posture for the entire hold period.
    filter.reset();
    filter.accept({}, 10);
    filter.step(10, 0);
    for (unsigned i = 1; i <= 200; ++i) {
        const double now = 10 + i * .05;
        const double yaw = (i % 10) * .1;
        filter.accept({0, 0, 0, yaw, 0, 0}, now);
        out = filter.step(now, .05);
        check_near(out.offset.yaw_deg, yaw, "moving posture resets auto center hold");
    }
}

void test_real_udp() {
    UdpTracker tracker(instant_settings());
    require(tracker.start(0), "UDP starts on ephemeral loopback port");
    require(tracker.running() && tracker.bound_port() != 0, "socket exposes actual port");
    UdpTracker duplicate;
    require(!duplicate.start(tracker.bound_port()), "socket cannot be shared accidentally");
    require(!duplicate.last_error().empty(), "port failure reports reason");
#ifdef _WIN32
    const auto sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    require(sender != INVALID_SOCKET, "create UDP sender");
#else
    const auto sender = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
    require(sender >= 0, "create UDP sender");
#endif
    sockaddr_in to{};
    to.sin_family = AF_INET;
    to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    to.sin_port = htons(tracker.bound_port());
    auto send = [&](const void* bytes, std::size_t size) {
        const auto n = sendto(sender, static_cast<const char*>(bytes), static_cast<int>(size), 0,
            reinterpret_cast<const sockaddr*>(&to), sizeof(to));
        require(n >= 0 && static_cast<std::size_t>(n) == size, "send loopback packet");
    };
    auto zero = encode({{0, 0, 0, 0, 0, 0}});
    send(zero.data(), zero.size());
    auto output = tracker.tick(1, .01);
    require(output.receiving && output.accepted_packets == 1, "actual UDP pose received");
    auto a = encode({{0, 0, 0, 10, 0, 0}});
    auto b = encode({{0, 0, 0, 20, 0, 0}});
    std::vector<unsigned char> oversized(128, 0);
    std::copy(b.begin(), b.end(), oversized.begin());
    send(a.data(), a.size());
    send(oversized.data(), oversized.size());
    send(b.data(), 47);
    send(b.data(), b.size());
    output = tracker.tick(1.01, .01);
    check_near(output.offset.yaw_deg, 20, "newest queued pose wins without intermediate smoothing");
    require(output.accepted_packets == 3, "valid UDP count");
    require(output.rejected_packets == 2, "short and oversized UDP rejected");
    require(!tracker.tick(2, .99).receiving, "actual socket receive timeout");
#ifdef _WIN32
    closesocket(sender);
#else
    close(sender);
#endif
    tracker.stop();
    require(!tracker.running(), "stop closes socket");
    require(tracker.start(0), "can restart after stop");
    require(!tracker.tick(3, .01).receiving, "restart clears stale pose");
}
} // namespace

int main() {
    test_decoder();
    test_center_and_gain();
    test_deadzone_and_wrap();
    test_loss_and_reacquisition();
    test_timing_and_settings();
    test_position_controls();
    test_floating_jitter_reduction();
    test_default_compatibility();
    test_auto_center();
    test_real_udp();
    std::printf("PASS: %u checks (wire protocol, filtering, recovery, actual UDP)\n", checks);
    return 0;
}
