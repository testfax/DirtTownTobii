#include "../src/tracking_input.hpp"
#include "../src/tracking_camera.hpp"
#include "../src/roll_math.hpp"

#include <array>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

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
    if (!condition) { std::fprintf(stderr, "FAIL: %s\n", message); std::exit(1); }
}
void check_near(double actual, double expected, const char* message, double epsilon = 1e-5) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > epsilon)
        std::fprintf(stderr, "%s: actual %.12f expected %.12f\n", message, actual, expected);
    require(std::isfinite(actual) && std::abs(actual - expected) <= epsilon, message);
}
TrackingSettings instant() {
    TrackingSettings settings;
    settings.gains = {{1, 1, 1, 2, 2, 1}};
    settings.rotation_deadzone_deg = 0;
    settings.jitter_reduction_degrees = 0;
    settings.translation_deadzone_cm = 0;
    settings.smoothing_seconds = 0;
    settings.loss_return_seconds = .2;
    return settings;
}

void test_freetrack_and_udp_equivalent_camera() {
    TrackingSourceSelector udp(instant()), freetrack(instant());
    FreeTrackFrameGate gate;
    FreeTrackFrame baseline;
    baseline.data_id = 100;
    Pose pose;
    require(!gate.observe(baseline, 0, pose), "existing FreeTrack heap must not count as live");
    baseline.data_id = 101;
    require(gate.observe(baseline, .01, pose), "next FreeTrack frame establishes live pose");
    freetrack.submit(TrackingSource::FreeTrack, pose, .01);
    udp.submit(TrackingSource::Udp, {}, .01);
    freetrack.tick(.01, .01); udp.tick(.01, .01);

    // Golden processed FreeTrack frame: 15,-2,60cm and 30,-10,5degrees.
    // Raw fields deliberately disagree, exercising processed-pose selection.
    FreeTrackFrame frame;
    frame.data_id = 102;
    frame.x_mm = 150; frame.y_mm = -20; frame.z_mm = 600;
    frame.yaw_rad = -0.5235987756f;
    frame.pitch_rad = 0.1745329252f;
    frame.roll_rad = 0.0872664626f;
    frame.raw_x_mm = -1000; frame.raw_yaw_rad = 1.0f;
    require(gate.observe(frame, .02, pose), "golden FreeTrack frame decoded");
    require(freetrack.submit(TrackingSource::FreeTrack, pose, .02), "FreeTrack accepted by selector");
    const std::array<double, 6> udp_wire{{15, -2, 60, 30, -10, 5}};
    require(decode_packet(udp_wire.data(), 48, pose), "same UDP pose decoded");
    udp.submit(TrackingSource::Udp, pose, .02);
    const auto ft_out = freetrack.tick(.02, .01);
    const auto udp_out = udp.tick(.02, .01);
    require(ft_out.receiving && udp_out.receiving, "both transports produce live tracking");
    require(freetrack.active_source() == TrackingSource::FreeTrack, "FreeTrack source status");
    require(udp.active_source() == TrackingSource::Udp, "UDP source status");
    check_near(ft_out.offset.x_cm, 15, "FreeTrack mm -> cm");
    check_near(ft_out.offset.y_cm, -2, "FreeTrack vertical sign");
    check_near(ft_out.offset.z_cm, 20, "FreeTrack lean limit applied once");
    check_near(ft_out.offset.yaw_deg, 60, "FreeTrack yaw sign and mod sensitivity");
    check_near(ft_out.offset.pitch_deg, -20, "FreeTrack pitch sign and mod sensitivity");
    check_near(ft_out.offset.roll_deg, 5, "FreeTrack roll sign");

    const auto ft_camera = camera_offset_from_tracking(ft_out);
    const auto udp_camera = camera_offset_from_tracking(udp_out);
    check_near(ft_camera.yaw_deg, udp_camera.yaw_deg, "camera yaw agrees across transports");
    check_near(ft_camera.pitch_deg, udp_camera.pitch_deg, "camera pitch agrees across transports");
    check_near(ft_camera.roll_deg, udp_camera.roll_deg, "camera roll agrees across transports");
    check_near(ft_camera.x_cm, udp_camera.x_cm, "camera X agrees across transports");
    check_near(ft_camera.y_cm, udp_camera.y_cm, "camera Y agrees across transports");
    check_near(ft_camera.z_cm, udp_camera.z_cm, "camera Z agrees across transports");

    freetrack.set_enabled(false);
    const auto disabled = freetrack.tick(.03, .01);
    require(!disabled.enabled && disabled.receiving, "toggle applies to FreeTrack independently of liveness");
    require(disabled.offset.yaw_deg > 0 && disabled.offset.yaw_deg < ft_out.offset.yaw_deg,
            "FreeTrack toggle eases to neutral");
    freetrack.recenter();
    freetrack.set_enabled(true);
    check_near(freetrack.tick(.04, .01).offset.yaw_deg, 0, "manual recenter works on FreeTrack");
    // An unchanged counter never keeps the stream fresh, even with a nonzero pose.
    require(!gate.observe(frame, .6, pose), "repeated stale FreeTrack frame is ignored");
    require(!freetrack.tick(.6, .1).receiving, "unchanged DataID times out in production selector");
}

void test_automatic_selection() {
    TrackingSourceSelector selector(instant());
    require(!selector.tick(0, .01).receiving, "no sender means waiting");
    require(selector.active_source() == TrackingSource::None, "no source before data");
    selector.submit(TrackingSource::FreeTrack, {0, 0, 0, 80, 0, 0}, 0);
    selector.submit(TrackingSource::Udp, {}, 0);
    selector.tick(0, .01);
    require(selector.active_source() == TrackingSource::Udp, "UDP wins simultaneous initial samples");
    selector.submit(TrackingSource::Udp, {0, 0, 0, 10, 0, 0}, .1);
    selector.submit(TrackingSource::FreeTrack, {0, 0, 0, -80, 0, 0}, .1);
    check_near(selector.tick(.1, .1).offset.yaw_deg, 20, "inactive FreeTrack never adds to UDP");
    selector.submit(TrackingSource::FreeTrack, {0, 0, 0, -70, 0, 0}, .49);
    require(selector.tick(.49, .1).receiving, "UDP stays active through its normal timeout");
    require(selector.active_source() == TrackingSource::Udp, "fresh alternative does not steal live source");
    selector.tick(.51, .02);
    require(selector.active_source() == TrackingSource::FreeTrack, "fallback after selected source stops");
    selector.submit(TrackingSource::Udp, {0, 0, 0, 100, 0, 0}, .52);
    selector.submit(TrackingSource::FreeTrack, {0, 0, 0, -65, 0, 0}, .52);
    check_near(selector.tick(.52, .01).offset.yaw_deg, 10, "fallback uses its own neutral");
    require(selector.active_source() == TrackingSource::FreeTrack, "returning UDP does not make sources oscillate");
    require(!selector.submit(TrackingSource::Udp,
        {0, 0, 0, std::numeric_limits<double>::quiet_NaN(), 0, 0}, .8), "bad inactive feed rejected");
    require(!selector.tick(1.0, .1).receiving, "both stale means loss return");
    selector.submit(TrackingSource::FreeTrack, {0, 0, 0, -60, 0, 0}, 1.01);
    check_near(selector.tick(1.01, .01).offset.yaw_deg, 20, "same-source recovery retains neutral reference");

    // Pending manual recenter must survive no data and a transport change.
    selector.tick(2, .2);
    selector.recenter();
    selector.submit(TrackingSource::Udp, {0, 0, 0, 120, 30, 5}, 2.01);
    const auto centered = selector.tick(2.01, .01);
    check_near(centered.offset.yaw_deg, 0, "queued recenter overrides automatic transition smoothing");
    check_near(centered.offset.pitch_deg, 0, "queued recenter includes pitch");
    check_near(centered.offset.roll_deg, 0, "queued recenter includes roll");
    require(centered.rejected_packets == 1, "malformed inactive pose counted");
}

void test_freetrack_first_and_smooth_switch() {
    auto settings = instant(); settings.smoothing_seconds = .1;
    TrackingSourceSelector selector(settings);
    selector.submit(TrackingSource::FreeTrack, {}, 0);
    selector.tick(0, .01);
    selector.submit(TrackingSource::FreeTrack, {0, 0, 0, 20, 0, 0}, .1);
    const double before = selector.tick(.1, .1).offset.yaw_deg;
    selector.submit(TrackingSource::Udp, {0, 0, 0, -100, 0, 0}, .11);
    selector.tick(.11, .01);
    require(selector.active_source() == TrackingSource::FreeTrack, "FreeTrack can win first and remains selected");
    selector.submit(TrackingSource::Udp, {0, 0, 0, -90, 0, 0}, .51);
    const auto switched = selector.tick(.51, .01);
    require(selector.active_source() == TrackingSource::Udp, "FreeTrack can fall back to UDP");
    require(switched.offset.yaw_deg > 0 && switched.offset.yaw_deg < 40,
            "source change preserves continuous visible offset instead of snapping");
    require(std::abs(switched.offset.yaw_deg - before) < 10, "source origin cannot cause a large camera jump");
    selector.submit(TrackingSource::Udp, {0, 0, 0, -90, 0, 0}, .61);
    const auto eased = selector.tick(.61, .1);
    require(eased.offset.yaw_deg < switched.offset.yaw_deg && eased.offset.yaw_deg > 0,
            "source transition eases to new neutral");
}

void test_settings_and_invalid_values() {
    TrackingSourceSelector selector(instant());
    require(!selector.submit(TrackingSource::None, {}, 0), "invalid source rejected");
    require(!selector.submit(TrackingSource::FreeTrack, {}, -1), "negative time rejected");
    require(!selector.submit(TrackingSource::FreeTrack, {}, std::numeric_limits<double>::infinity()),
            "nonfinite time rejected");
    require(!selector.submit(TrackingSource::FreeTrack, {1001, 0, 0, 0, 0, 0}, 0), "oversized translation rejected");
    require(!selector.submit(TrackingSource::FreeTrack, {0, 0, 0, 361, 0, 0}, 0), "oversized rotation rejected");
    require(!selector.tick(0, .1).receiving, "invalid data never marks a source live");
    selector.submit(TrackingSource::FreeTrack, {}, 0);
    selector.tick(0, .01);
    auto settings = instant(); settings.gains[5] = -2;
    selector.set_settings(settings);
    selector.submit(TrackingSource::FreeTrack, {0, 0, 0, 0, 0, 4}, .01);
    check_near(selector.tick(.01, .01).offset.roll_deg, -8, "existing roll inversion and gain apply to FreeTrack");
    selector.reset();
    require(selector.tick(.02, .01).accepted_packets == 0, "restart clears source counts and freshness");
}

void test_real_udp_through_auto_receiver() {
    TrackingReceiver receiver(instant());
    require(receiver.start(0), "automatic receiver binds an available local port");
    require(receiver.udp_running() && receiver.bound_port() != 0, "UDP route active in combined receiver");
    const auto socket_handle = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
    require(socket_handle != INVALID_SOCKET, "UDP sender creation");
#else
    require(socket_handle >= 0, "UDP sender creation");
#endif
    sockaddr_in address{};
    address.sin_family = AF_INET;
    address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    address.sin_port = htons(receiver.bound_port());
    auto send_pose = [&](std::array<double, 6> pose) {
        const auto bytes = sendto(socket_handle, reinterpret_cast<const char*>(pose.data()), 48, 0,
                                 reinterpret_cast<const sockaddr*>(&address), sizeof(address));
        require(bytes == 48, "real UDP pose sent");
    };
    auto receive = [&](double now, std::uint64_t count) {
        TrackingOutput out;
        for (unsigned attempt = 0; attempt < 100; ++attempt) {
            out = receiver.tick(now, .01);
            if (out.accepted_packets >= count) break;
        }
        require(out.accepted_packets >= count, "automatic receiver consumed real UDP sample");
        return out;
    };
    send_pose({{0, 0, 0, 0, 0, 0}});
    receive(0, 1);
    send_pose({{2, -3, 4, 10, -5, 6}});
    const auto output = receive(.01, 2);
    require(receiver.active_source() == TrackingSource::Udp, "real UDP selected without a mode setting");
    check_near(output.offset.yaw_deg, 20, "existing UDP yaw gain unchanged in combined receiver");
    check_near(output.offset.pitch_deg, -10, "existing UDP pitch unchanged");
    check_near(output.offset.roll_deg, 6, "existing UDP roll unchanged");
    check_near(output.offset.x_cm, 2, "existing UDP lean unchanged");
    receiver.recenter();
    check_near(receiver.tick(.02, .01).offset.yaw_deg, 0, "existing UDP recenter unchanged");
    receiver.stop();
    require(!receiver.tick(.03, .01).receiving, "stop closes and resets both inputs");
#ifdef _WIN32
    closesocket(socket_handle);
#else
    close(socket_handle);
#endif
}
} // namespace

int main() {
    test_freetrack_and_udp_equivalent_camera();
    test_automatic_selection();
    test_freetrack_first_and_smooth_switch();
    test_settings_and_invalid_values();
    test_real_udp_through_auto_receiver();
    std::printf("PASS: %u combined-input checks (FreeTrack/UDP equivalence, axes, camera, source selection, loss, recenter, roll and actual UDP receiver)\n", checks);
}
