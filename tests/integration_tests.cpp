#include "tracking.hpp"
#include "camera_math.hpp"
#include "tracking_camera.hpp"
#include "roll_math.hpp"
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <thread>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <winsock2.h>
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <sys/socket.h>
#include <unistd.h>
#endif

using namespace dirt_town_tobii;
namespace {
constexpr double pi = 3.14159265358979323846;
unsigned checks = 0;
void require(bool value, const char* reason) {
    ++checks;
    if (!value) throw std::runtime_error(reason);
}
void check_near(double value, double expected, double epsilon, const char* reason) {
    require(std::isfinite(value) && std::abs(value - expected) <= epsilon, reason);
}

std::array<unsigned char, 48> encode(const std::array<double, 6>& values) {
    std::array<unsigned char, 48> bytes{};
    for (std::size_t i = 0; i != values.size(); ++i) {
        std::uint64_t bits;
        std::memcpy(&bits, &values[i], sizeof(bits));
        for (std::size_t j = 0; j != 8; ++j) bytes[i * 8 + j] = static_cast<unsigned char>(bits >> (j * 8));
    }
    return bytes;
}

struct Sender {
#ifdef _WIN32
    SOCKET socket_ = INVALID_SOCKET;
    ~Sender() { if (socket_ != INVALID_SOCKET) closesocket(socket_); }
#else
    int socket_ = -1;
    ~Sender() { if (socket_ >= 0) close(socket_); }
#endif
    sockaddr_in to{};
    explicit Sender(std::uint16_t port) {
        socket_ = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
#ifdef _WIN32
        require(socket_ != INVALID_SOCKET, "UDP sender creation failed");
#else
        require(socket_ >= 0, "UDP sender creation failed");
#endif
        to.sin_family = AF_INET;
        to.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        to.sin_port = htons(port);
    }
    void send(const std::array<double, 6>& values, int size = 48) {
        const auto bytes = encode(values);
        const auto sent = sendto(socket_, reinterpret_cast<const char*>(bytes.data()), size, 0,
                                reinterpret_cast<const sockaddr*>(&to), sizeof(to));
        require(sent == size, "UDP packet send failed");
    }
};

TrackingOutput receive(UdpTracker& tracker, double now, std::uint64_t expected) {
    TrackingOutput output;
    for (int i = 0; i != 100; ++i) {
        output = tracker.tick(now, .001);
        if (output.accepted_packets >= expected) return output;
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
    }
    throw std::runtime_error("Loopback packet did not reach the tracker within 100ms");
}

void run() {
    TrackingSettings settings;
    settings.gains = {{1, 1, 1, 2, 3, 1.5}};
    settings.translation_enabled = true;
    settings.max_translation_cm = 50;
    settings.rotation_deadzone_deg = 0;
    settings.jitter_reduction_degrees = 0; // This suite isolates wire units/gain/camera composition.
    settings.translation_deadzone_cm = 0;
    settings.smoothing_seconds = 0;
    settings.loss_return_seconds = .2;
    settings.timeout_seconds = .4;
    UdpTracker tracker(settings);
    require(tracker.start(0), "Unable to bind localhost UDP receiver");
    UdpTracker other;
    require(!other.start(tracker.bound_port()), "Two receivers unexpectedly shared the tracking port");
    Sender sender(tracker.bound_port());
    const NativeCamera source{{1000, 2000, 3000, 333}, 0, 0, 73, 42, .01f, std::numeric_limits<float>::infinity()};
    const NativeCamera original = source;
    NativeCamera output{};
    auto pose = tracker.tick(9, .01);
    require(!apply_camera_offset(source, camera_offset_from_tracking(pose), output), "Empty tracker changed the native camera");
    require(std::memcmp(&source, &output, sizeof(source)) == 0, "Empty tracker did not preserve the camera");

    sender.send({{10, -5, 70, -15, 10, 5}});
    pose = receive(tracker, 10, 1);
    require(pose.receiving, "Valid initial UDP tracking was not marked active");
    require(apply_camera_offset(source, camera_offset_from_tracking(pose), output), "Centered tracker did not produce a camera");
    require(std::memcmp(&source, &output, sizeof(source)) == 0, "Initial head pose was not centered");

    sender.send({{12, -2, 74, 5, -2, 20}});
    pose = receive(tracker, 10.01, 2);
    require(apply_camera_offset(source, camera_offset_from_tracking(pose), output), "Real UDP pose did not produce a camera");
    check_near(output.position[0], 1000.02, 1e-9, "UDP X centimetres were not converted to world metres");
    check_near(output.position[1], 2000.03, 1e-9, "UDP Y centimetres/sign were incorrect");
    check_near(output.position[2], 3000.04, 1e-9, "UDP Z centimetres/sign were incorrect");
    check_near(output.yaw, 40 * pi / 180, 1e-6, "UDP yaw gain or degree/radian conversion was incorrect");
    check_near(output.pitch, -36 * pi / 180, 1e-6, "UDP pitch gain or degree/radian conversion was incorrect");
    check_near(camera_offset_from_tracking(pose).roll_deg, 22.5, 1e-9,
               "UDP roll gain was lost before the renderer provider");
    // Exercise the production render hand-off through the matrices uploaded to
    // the GPU. Merely checking a decoded roll value missed the original defect.
    const CameraMatrix native_projection{2, 0, 0, 0, 0, 3, 0, 0,
                                          .17f, -.09f, .001f, -1, 0, 0, .1f, 0};
    const auto native_vp = matrix_product(native_projection, native_view_matrix(output));
    RollMatrices rolled{};
    require(prepare_roll_matrices(output, camera_offset_from_tracking(pose).roll_deg, native_vp, rolled),
            "Actual UDP roll did not reach desktop projection");
    const double cy = std::cos(output.yaw), sy = std::sin(output.yaw);
    const double cp = std::cos(output.pitch), sp = std::sin(output.pitch);
    const double right_and_forward[]{cy + sy * cp, sp, sy - cy * cp, 1};
    double clip[4]{};
    for (unsigned row = 0; row != 4; ++row)
        for (unsigned column = 0; column != 4; ++column)
            clip[row] += rolled.view_projection[column * 4 + row] * right_and_forward[column];
    check_near(clip[0] / clip[3], 2 * std::cos(22.5 * pi / 180) - .17, 1e-5,
               "UDP roll did not rotate the projected horizontal coordinate");
    check_near(clip[1] / clip[3], -3 * std::sin(22.5 * pi / 180) + .09, 1e-5,
               "UDP roll did not tilt the projected horizon");
    const auto identity = matrix_product(rolled.view_projection, rolled.inverse_view_projection);
    for (unsigned i = 0; i != 16; ++i)
        check_near(identity[i], i % 5 == 0 ? 1 : 0, 1e-5, "Rolled UDP camera inverse is inconsistent");
    NativeViewBytes primary{}, patched{};
    primary.fill(0x6f);
    std::memcpy(primary.data(), rolled.view_projection.data(), sizeof(CameraMatrix));
    require(patch_primary_roll_view(rolled, 0, primary.data(), primary.size(), patched) == patched.data(),
            "Actual UDP roll did not reach the primary view uniforms");
    require(std::memcmp(patched.data() + kNativeInverseVpOffset, rolled.inverse_view_projection.data(),
                        sizeof(CameraMatrix)) == 0 &&
            std::memcmp(patched.data() + kNativeViewOffset, rolled.view.data(), sizeof(CameraMatrix)) == 0,
            "Roll view uniforms were not updated consistently");
    require(output.position[3] == source.position[3] && output.fov == source.fov &&
            output.preserved == source.preserved && output.near_z == source.near_z && output.far_z == source.far_z,
            "Tracking changed native optics or preserved fields");
    const NativeCamera first = output;
    for (unsigned i = 0; i != 120; ++i) {
        require(apply_camera_offset(source, camera_offset_from_tracking(pose), output), "Repeated tracking composition failed");
        require(std::memcmp(&output, &first, sizeof(output)) == 0, "UDP camera offsets accumulated frame to frame");
    }
    require(std::memcmp(&source, &original, sizeof(source)) == 0, "Tracking wrote to the native source camera");

    sender.send({{50, 50, 50, -100, 90, 0}}, 47);
    pose = tracker.tick(10.02, .01);
    require(pose.accepted_packets == 2 && pose.rejected_packets == 1, "Malformed UDP packet replaced the valid tracking pose");
    require(apply_camera_offset(source, camera_offset_from_tracking(pose), output), "Malformed packet erased an existing valid pose");
    require(std::memcmp(&output, &first, sizeof(output)) == 0, "Malformed packet changed rendered camera");

    pose = tracker.tick(10.5, .01);
    require(!pose.receiving && pose.offset.yaw_deg > 0 && pose.offset.yaw_deg < 40,
            "Dropped feed did not begin a gradual return to the native view");
    require(pose.offset.roll_deg > 0 && pose.offset.roll_deg < 22.5,
            "Dropped feed did not begin returning roll to the native view");
    for (unsigned i = 1; i <= 150; ++i) pose = tracker.tick(10.5 + i * .02, .02);
    require(apply_camera_offset(source, camera_offset_from_tracking(pose), output), "Returning tracker failed camera composition");
    check_near(output.yaw, source.yaw, 1e-6, "Yaw did not decay to the native camera after feed loss");
    check_near(output.pitch, source.pitch, 1e-6, "Pitch did not decay to the native camera after feed loss");
    check_near(camera_offset_from_tracking(pose).roll_deg * pi / 180, 0, 1e-6,
               "Roll did not decay after feed loss");
    for (int i = 0; i != 3; ++i) check_near(output.position[i], source.position[i], 1e-6, "Translation did not decay after feed loss");
    require(std::memcmp(&source, &original, sizeof(source)) == 0, "Loss recovery altered the native camera");
}
} // namespace

int main() {
    try {
        run();
        std::printf("PASS: %u integration checks (real UDP -> filter -> six-axis camera -> roll projection/uniforms, units/gains, optics preserved, no drift, packet loss, exclusive bind)\n", checks);
        return 0;
    } catch (const std::exception& error) {
        std::fprintf(stderr, "FAIL: %s\n", error.what());
        return 1;
    }
}
