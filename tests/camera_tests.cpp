#include "camera_math.hpp"
#include "camera_profile.hpp"
#include "roll_math.hpp"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <vector>

using namespace dirt_town_tobii;
namespace {
constexpr double pi = 3.14159265358979323846;
void require(bool ok, const char* why) { if (!ok) throw std::runtime_error(why); }
void close(double a, double b, double tolerance = 2e-5) { require(std::abs(a - b) < tolerance, "Camera numerical expectation failed"); }
NativeCamera origin() { return {{1000000., 10., -50., 42.}, 0, 0, 70, 123, .1f, 2000}; }
void math_tests() {
    NativeCamera source = origin(), output{};
    CameraOffset head{}; head.active = true;
    require(apply_camera_offset(source, head, output), "Neutral tracking failed");
    require(std::memcmp(&source, &output, sizeof(source)) == 0, "Neutral tracking changed camera bytes");
    head.yaw_deg = 90;
    require(apply_camera_offset(source, head, output), "Yaw tracking failed");
    close(output.yaw, pi / 2); close(output.pitch, 0);
    head.yaw_deg = 0; head.pitch_deg = 30;
    apply_camera_offset(source, head, output); close(output.pitch, pi / 6);
    source.yaw = static_cast<float>(pi / 2); head = {}; head.active = true;
    head.x_cm = 100; head.y_cm = 50; head.z_cm = 20;
    apply_camera_offset(source, head, output);
    close(output.position[0], source.position[0] - .2);
    close(output.position[1], source.position[1] + .5);
    close(output.position[2], source.position[2] + 1.);
    source = origin(); source.pitch = static_cast<float>(pi / 3);
    head = {}; head.active = true; head.yaw_deg = 90;
    apply_camera_offset(source, head, output);
    close(output.yaw, pi / 2); close(output.pitch, 0);
    const auto original = source;
    NativeCamera first = output;
    for (unsigned i = 0; i != 10000; ++i) {
        require(apply_camera_offset(source, head, output), "Repeated camera composition failed");
        require(std::memcmp(&output, &first, sizeof(output)) == 0, "Camera offsets accumulated between frames");
    }
    require(std::memcmp(&source, &original, sizeof(source)) == 0, "Native camera was modified");
    require(output.position[3] == source.position[3] && output.fov == source.fov &&
            output.preserved == source.preserved && output.near_z == source.near_z && output.far_z == source.far_z,
            "Untouched optics or camera padding changed");
    source.far_z = std::numeric_limits<float>::infinity();
    require(apply_camera_offset(source, head, output) && std::isinf(output.far_z), "Native infinite far sentinel rejected/changed");
    source.far_z = 0;
    require(apply_camera_offset(source, head, output) && output.far_z == 0, "Native far sentinel rejected/changed");
    head.yaw_deg = std::numeric_limits<double>::quiet_NaN();
    require(!apply_camera_offset(source, head, output), "NaN tracking accepted");
    require(std::memcmp(&source, &output, sizeof(source)) == 0, "Rejected pose changed camera");
    head.yaw_deg = 0; head.x_cm = 10000;
    require(!apply_camera_offset(source, head, output), "Unbounded translation accepted");
    head.x_cm = 0; head.active = false;
    require(!apply_camera_offset(source, head, output), "Disabled camera applied tracking");
    source.position[0] = std::numeric_limits<double>::quiet_NaN(); head.active = true;
    require(!apply_camera_offset(source, head, output), "NaN native position accepted");
    source = origin(); head = {}; head.active = true; head.roll_deg = 25;
    require(apply_camera_offset(source, head, output), "Roll-only tracking was rejected");
    require(std::memcmp(&source, &output, sizeof(source)) == 0,
            "Matrix roll changed native yaw/pitch, padding or optics");
    head.roll_deg = std::numeric_limits<double>::infinity();
    require(!apply_camera_offset(source, head, output), "Infinite roll accepted");
    head.roll_deg = std::numeric_limits<double>::quiet_NaN();
    require(!apply_camera_offset(source, head, output), "NaN roll accepted");
    head.roll_deg = 361;
    require(!apply_camera_offset(source, head, output), "Unbounded roll accepted");
}

CameraMatrix projection(double aspect, bool reversed_depth, bool off_axis = false) {
    constexpr double near_z = .1, far_z = 2500;
    const double scale = 1 / std::tan(80 * pi / 360);
    CameraMatrix p{};
    p[0] = static_cast<float>(scale / aspect); p[5] = static_cast<float>(scale);
    p[10] = static_cast<float>(reversed_depth ? near_z / (far_z - near_z) : far_z / (near_z - far_z));
    p[11] = -1;
    p[14] = static_cast<float>(reversed_depth ? far_z * near_z / (far_z - near_z) : far_z * near_z / (near_z - far_z));
    if (off_axis) { p[8] = .13f; p[9] = -.08f; }
    return p;
}

double transformed(const CameraMatrix& matrix, unsigned row, const std::array<double, 4>& point) {
    double value = 0;
    for (unsigned c = 0; c < 4; ++c) value += matrix[c * 4 + row] * point[c];
    return value;
}

void roll_tests() {
    NativeCamera camera = origin();
    camera.yaw = -.3332442939f; camera.pitch = -.0797905922f;
    const auto captured_view = native_view_matrix(camera);
    // Independent stock renderer reference captured in the pinned research.
    close(captured_view[0], .944986); close(captured_view[2], .326056);
    close(captured_view[5], .996818); close(captured_view[8], -.327111);

    for (double aspect : {.4, 1.0, 16.0 / 9.0, 32.0 / 9.0}) {
        for (bool reversed : {false, true}) {
            const auto p = projection(aspect, reversed, true);
            const auto native_vp = matrix_product(p, native_view_matrix(camera));
            for (double roll : {-60., -30., -.001, 0., .001, 30., 60., 90.}) {
                RollMatrices matrices{};
                require(prepare_roll_matrices(camera, roll, native_vp, matrices), "Valid desktop roll rejected");
                const auto unit = matrix_product(matrices.view_projection, matrices.inverse_view_projection);
                for (unsigned i = 0; i < 16; ++i) close(unit[i], i % 5 == 0 ? 1 : 0, 2e-4);
                CameraMatrix inverse_view{};
                require(inverse_matrix(matrices.view, inverse_view), "Rolled View is singular");
                const auto preserved_projection = matrix_product(matrices.view_projection, inverse_view);
                for (unsigned i = 0; i < 16; ++i) close(preserved_projection[i], p[i]);
                // Roll cannot change view depth or W, including reversed Z and
                // asymmetric/jittered projection terms.
                for (unsigned c = 0; c < 4; ++c) {
                    close(matrices.view_projection[c * 4 + 2], native_vp[c * 4 + 2]);
                    close(matrices.view_projection[c * 4 + 3], native_vp[c * 4 + 3]);
                }
                if (roll == 0) require(std::memcmp(matrices.view_projection.data(), native_vp.data(),
                                                   sizeof(native_vp)) == 0, "Zero roll changed VP bytes");
            }
        }
    }
    camera = origin();
    const auto p = projection(2, true);
    RollMatrices positive{}, negative{};
    require(prepare_roll_matrices(camera, 90, p, positive) &&
            prepare_roll_matrices(camera, -90, p, negative), "Signed roll rejected");
    const std::array<double, 4> right_point{1, 0, -3, 1}, forward{0, 0, -3, 1};
    close(transformed(positive.view, 0, right_point), 0);
    close(transformed(positive.view, 1, right_point), -1);
    close(transformed(negative.view, 1, right_point), 1);
    close(transformed(positive.view_projection, 0, forward), 0);
    close(transformed(positive.view_projection, 1, forward), 0);
    // Verify real angular roll, rather than rotating an aspect-distorted NDC
    // image: right-point vertical displacement uses the native vertical scale.
    close(transformed(positive.view_projection, 1, right_point), -p[5]);
    RollMatrices invalid{};
    require(!prepare_roll_matrices(camera, std::numeric_limits<double>::quiet_NaN(), p, invalid), "NaN matrix roll accepted");
    require(!prepare_roll_matrices(camera, 361, p, invalid), "Unbounded matrix roll accepted");
    require(!prepare_roll_matrices(camera, 30, CameraMatrix{}, invalid), "Singular VP accepted");
    auto nonfinite = p; nonfinite[0] = std::numeric_limits<float>::infinity();
    require(!prepare_roll_matrices(camera, 30, nonfinite, invalid), "Infinite native VP accepted");

    NativeViewBytes primary{}, mirror{}, copy{};
    primary.fill(0x5a); mirror.fill(0xa5);
    std::memcpy(primary.data(), positive.view_projection.data(), sizeof(CameraMatrix));
    const auto original_primary = primary;
    require(patch_primary_roll_view(positive, 0, primary.data(), primary.size(), copy) == copy.data(),
            "Primary rolled View buffer was not routed");
    require(std::memcmp(copy.data() + kNativeInverseVpOffset, positive.inverse_view_projection.data(), 64) == 0 &&
            std::memcmp(copy.data() + kNativeViewOffset, positive.view.data(), 64) == 0,
            "Primary inverse/view matrices not patched together");
    for (std::size_t i = 0; i < copy.size(); ++i) {
        if ((i >= 64 && i < 128) || (i >= 192 && i < 256)) continue;
        require(copy[i] == primary[i], "Roll changed unrelated View uniform bytes");
    }
    require(primary == original_primary, "Roll mutated source uniform buffer");
    require(patch_primary_roll_view(positive, 0, mirror.data(), mirror.size(), copy) == mirror.data(), "Mirror View patched");
    require(patch_primary_roll_view(positive, 1, primary.data(), primary.size(), copy) == primary.data(), "Wrong uniform slot patched");
    require(patch_primary_roll_view(positive, 0, primary.data(), primary.size() - 1, copy) == primary.data(), "Wrong View size patched");
    require(patch_primary_roll_view(positive, 0, nullptr, primary.size(), copy) == nullptr, "Null View accepted");
    RollMatrices repeat{};
    for (unsigned i = 0; i < 10000; ++i) {
        require(prepare_roll_matrices(camera, 90, p, repeat), "Repeated roll failed");
        require(std::memcmp(&repeat, &positive, sizeof(repeat)) == 0, "Roll accumulated between frames");
    }

    for (double aspect : {.25, .5, 1., 16. / 9., 32. / 9., 5.}) {
        for (double roll : {-90., -60., -30., -.01, 0., .01, 30., 60., 90.}) {
            const auto expanded_fov = roll_culling_fov(80, roll, aspect);
            require(std::isfinite(expanded_fov) && expanded_fov >= 80 && expanded_fov < 180, "Invalid culling FOV");
            const double bound = std::tan(expanded_fov * pi / 360), native = std::tan(80 * pi / 360);
            const double c = std::cos(roll * pi / 180), s = std::sin(roll * pi / 180);
            for (double sx : {-1., 1.}) for (double sy : {-1., 1.}) {
                const double x = native * aspect * sx, y = native * sy;
                require(std::abs(c * x - s * y) <= bound * aspect + 1e-5 &&
                        std::abs(s * x + c * y) <= bound + 1e-5,
                        "Rotated corner escapes CPU culling frustum");
            }
        }
    }
    close(roll_culling_fov(80, 0, 32. / 9.), 80, 1e-8);
    close(roll_culling_fov(80, 30, 0), 80, 1e-8);
}
}
int main() {
    try { math_tests(); roll_tests(); std::puts("PASS camera, roll, culling and no-drift tests"); }
    catch (const std::exception& error) { std::puts(error.what()); return 1; }
}
