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
template<class T> void put(std::vector<char>& b, size_t pos, T value) {
    require(pos <= b.size() && sizeof(value) <= b.size() - pos, "Test fixture bounds");
    std::memcpy(b.data() + pos, &value, sizeof(value));
}
// Synthetic module exercises PE bounds, function uniqueness and call-graph
// checks. The test hash maps marker bytes to expected fingerprints; it does
// not claim to execute or validate the proprietary game binary.
std::string fixture_hash(std::string_view bytes) {
    // The byte after each marker represents a fixed instruction byte. It is
    // outside every signature mask and must survive unchanged in the hash input.
    if (bytes.size() < 2 || bytes[1] != 0x5a) return "changed synthetic function body";
    if (bytes.size() == 61012 && bytes[0] == 0x11) return "6d63d03590ecbd879925007adb862cf80c453605b74fa71e987bedea7fed8800";
    if (bytes.size() == 62140 && bytes[0] == 0x12) return "76216514648177604ed1c46e9ee73c52697fd5e6babb74a622f7e6efa9bf6c1c";
    if (bytes.size() == 482 && bytes[0] == 0x22) return "0652d2929eeb3e30f0ab69e984722f0b074f46182fed6cb3bd6d24c872b9ab56";
    if (bytes.size() == 837 && bytes[0] == 0x33) return "8f67946d4c0b7715769d45d601dc849b4c3e4df2be2e0a2489b5cb039b35c1f0";
    if (bytes.size() == 837 && bytes[0] == 0x34) return "898a8ea0fe570899c6a28544c8052e98c9de57a28b1bdbcdc75a8d269c2ef3e6";
    if (bytes.size() == 859 && bytes[0] == 0x44) return "6961c1686ce0a116ea3a20ab5266074e8fd31ba61fa4b10cece139647b317074";
    if (bytes.size() == 733 && bytes[0] == 0x45) return "57cbd577bbb2f3c9e43908f76ab5fd9a3b4285721e4f8608687b6c18231bda8c";
    if (bytes.size() == 183 && bytes[0] == 0x55) return "68c54fcc4cdbb526e840ff8ce1f8e4989b8a56a6bd6f84163ce763446a6febb8";
    if (bytes.size() == 183 && bytes[0] == 0x66) return "8a921139f7f878ff1d828b36fe237fb696a86bd79a064386084e64a94737d983";
    if (bytes.size() == 6559 && bytes[0] == 0x77) return "978d4414063f3dd3bd36abecf2b0202390644c28cb79da048fd5de31030ee97a";
    if (bytes.size() == 6559 && bytes[0] == 0x78) return "4d8a7cbca08a87840384108b84f67e4360df17b634f29b5d2bdb7dff66ff67c1";
    return "not a matching fingerprint";
}
void call(std::vector<char>& b, uint32_t operand, uint32_t target) {
    b[operand - 1] = static_cast<char>(0xe8); put<int32_t>(b, operand, static_cast<int32_t>(target) - static_cast<int32_t>(operand) - 4);
}
std::vector<char> module_fixture(bool duplicate = false, bool relocated = false,
                                 GameBuild build = GameBuild::Steam27140130) {
    const bool updated = build == GameBuild::Steam27184849;
    std::vector<char> b(0x42000, 0);
    put<uint16_t>(b, 0, 0x5a4d); put<uint32_t>(b, 0x3c, 0x80);
    const size_t pe = 0x80, optional = pe + 24, sections = optional + 0xf0;
    put<uint32_t>(b, pe, 0x4550); put<uint16_t>(b, pe + 4, 0x8664);
    put<uint16_t>(b, pe + 6, 2); put<uint16_t>(b, pe + 20, 0xf0);
    put<uint16_t>(b, optional, 0x20b); put<uint32_t>(b, optional + 56, static_cast<uint32_t>(b.size()));
    put<uint32_t>(b, optional + 108, 16);
    put<uint32_t>(b, optional + 136, 0x40000); put<uint32_t>(b, optional + 140, duplicate ? 96 : 84);
    put<uint32_t>(b, sections + 8, 0x30000); put<uint32_t>(b, sections + 12, 0x1000);
    put<uint32_t>(b, sections + 36, 0x60000000);
    put<uint32_t>(b, sections + 40 + 8, 0x1000); put<uint32_t>(b, sections + 40 + 12, 0x40000);
    put<uint32_t>(b, sections + 40 + 36, 0x40000000);
    // Move each function by a different amount to exercise relocation rather
    // than an ASLR-only base shift. The function table remains RVA-sorted.
    const std::array<uint32_t, 8> begins = relocated ?
        std::array<uint32_t, 8>{0x3000, 0x13000, 0x14200, 0x15300, 0x16800, 0x17a00, 0x19000, 0x21000} :
        std::array<uint32_t, 8>{0x1000, 0x11000, 0x12000, 0x13000, 0x14000, 0x15000, 0x16000, 0x20000};
    const uint32_t renderer_size = updated ? 62140 : 61012;
    const uint32_t sizes[]{renderer_size, 482, 837, updated ? 733u : 859u, 183, 183, 6559, renderer_size};
    const auto markers = updated ?
        std::array<char, 8>{0x12,0x22,0x34,0x45,0x55,0x66,0x78,0x12} :
        std::array<char, 8>{0x11,0x22,0x33,0x44,0x55,0x66,0x77,0x11};
    for (unsigned i = 0; i != (duplicate ? 8u : 7u); ++i) {
        put<uint32_t>(b, 0x40000 + i * 12, begins[i]);
        put<uint32_t>(b, 0x40000 + i * 12 + 4, begins[i] + sizes[i]);
        b[begins[i]] = markers[i];
        b[begins[i] + 1] = 0x5a;
    }
    call(b, begins[0] + (updated ? 0x7ce : 0x7b5), begins[1]);
    call(b, begins[0] + (updated ? 0x4008 : 0x3faa), begins[6]);
    call(b, begins[2] + 0x258, begins[0]);
    call(b, begins[3] + (updated ? 0x293 : 0x153), begins[0]);
    return b;
}
void expect_rejected(const std::vector<char>& bytes) {
    bool failed = false;
    try { resolve_camera_addresses({bytes.data(), bytes.size()}, 0x140000000, fixture_hash); }
    catch (const std::exception&) { failed = true; }
    require(failed, "Invalid/ambiguous camera module accepted");
}
void profile_tests() {
    for (const auto build : {GameBuild::Steam27140130, GameBuild::Steam27184849}) {
        const bool updated = build == GameBuild::Steam27184849;
        auto b = module_fixture(false, false, build);
        const auto result = resolve_camera_addresses({b.data(), b.size()}, 0x140000000, fixture_hash);
        require(result.renderer == 0x1000 && result.projection == 0x11000 &&
                result.vertex_uniforms == 0x14000 && result.fragment_uniforms == 0x15000 &&
                result.view_builder == 0x16000 && result.gameplay_callers[0] == 0x1225c &&
                result.gameplay_callers[1] == (updated ? 0x13297u : 0x13157u),
                "Camera addresses decoded incorrectly");
        require(result.build == build &&
                result.camera_mode_offset == (updated ? 0x345c0u : 0x33ee0u) &&
                result.player_mode_offset == (updated ? 0x152f0u : 0x15070u) &&
                result.seat_offset == (updated ? 0x152ecu : 0x1506cu),
                "Camera renderer and Sim layout were not selected as one profile");

        // Each required relationship is independently enforced for each build.
        const uint32_t operands[]{0x12258, updated ? 0x13293u : 0x13153u,
                                  updated ? 0x17ceu : 0x17b5u,
                                  updated ? 0x5008u : 0x4faau};
        for (const auto operand : operands) {
            b = module_fixture(false, false, build);
            call(b, operand, 0x14000); expect_rejected(b);
            b = module_fixture(false, false, build);
            b[operand - 1] = static_cast<char>(0xe9); expect_rejected(b);
        }
        for (const auto rva : {0x1000u, 0x11000u, 0x12000u, 0x13000u, 0x14000u, 0x15000u, 0x16000u}) {
            b = module_fixture(false, false, build);
            b[rva + 1] ^= 1; expect_rejected(b);
        }
        b = module_fixture(true, false, build); expect_rejected(b);
    }
    auto b = module_fixture(); put<uint16_t>(b, 0x80 + 6, 97); expect_rejected(b);
    b = module_fixture(); put<uint32_t>(b, 0x40000 + 4, 0xffffffff); expect_rejected(b);
    b = module_fixture(); b.resize(32); expect_rejected(b);
    expect_rejected({});
}

void updated_build_profile_tests() {
    // None of these bytes belong to the required native functions. A game
    // update may change them (and therefore the whole-file digest) without
    // changing the camera resolver's compatibility evidence.
    for (const auto build : {GameBuild::Steam27140130, GameBuild::Steam27184849}) {
        const bool updated = build == GameBuild::Steam27184849;
        auto b = module_fixture(false, false, build);
        put<uint32_t>(b, 0x80 + 8, 0x69234567); // PE TimeDateStamp.
        b[0x40800] = 0x35;                     // Unrelated readable section data.
        b[0x30010] = 0x6a;                     // Unrelated executable section bytes.
        auto result = resolve_camera_addresses({b.data(), b.size()}, 0x140000000, fixture_hash);
        require(result.build == build && result.renderer == 0x1000 && result.projection == 0x11000 &&
                result.vertex_uniforms == 0x14000 && result.fragment_uniforms == 0x15000 &&
                result.view_builder == 0x16000 && result.gameplay_callers[0] == 0x1225c &&
                result.gameplay_callers[1] == (updated ? 0x13297u : 0x13157u),
                "Unrelated executable changes incorrectly rejected compatible camera functions");

        b = module_fixture(false, true, build);
        put<uint32_t>(b, 0x80 + 8, 0x6a345678);
        result = resolve_camera_addresses({b.data(), b.size()}, 0x7ff600000000, fixture_hash);
        require(result.build == build && result.renderer == 0x3000 && result.projection == 0x13000 &&
                result.vertex_uniforms == 0x16800 && result.fragment_uniforms == 0x17a00 &&
                result.view_builder == 0x19000 && result.gameplay_callers[0] == 0x1445c &&
                result.gameplay_callers[1] == (updated ? 0x15597u : 0x15457u) &&
                result.camera_mode_offset == (updated ? 0x345c0u : 0x33ee0u) &&
                result.player_mode_offset == (updated ? 0x152f0u : 0x15070u) &&
                result.seat_offset == (updated ? 0x152ecu : 0x1506cu),
                "Relocated compatible functions lost their call relationships or Sim layout");

        // An unrelated update cannot weaken the function/call checks.
        b = module_fixture(false, true, build); b[0x16801] ^= 1; expect_rejected(b);
        b = module_fixture(false, true, build); call(b, 0x14458, 0x13000); expect_rejected(b);
        b = module_fixture(false, true, build);
        b[updated ? 0x37cd : 0x37b4] = static_cast<char>(0xe9); expect_rejected(b);
        b = module_fixture(true, true, build); expect_rejected(b);
        b = module_fixture(false, true, build);
        put<uint32_t>(b, 0x40000 + 4, 0x3000 + (updated ? 62141u : 61013u)); expect_rejected(b);
    }
}

void mixed_profile_tests() {
    for (const auto build : {GameBuild::Steam27140130, GameBuild::Steam27184849}) {
        const bool updated = build == GameBuild::Steam27184849;
        // Same-size routines from the other build must not satisfy the chosen
        // renderer's profile, even when their call graph remains plausible.
        auto b = module_fixture(false, false, build);
        b[0x16000] = updated ? 0x77 : 0x78; expect_rejected(b);
        b = module_fixture(false, false, build);
        b[0x12000] = updated ? 0x33 : 0x34; expect_rejected(b);
        b = module_fixture(false, false, build);
        b[0x13000] = updated ? 0x44 : 0x45;
        put<uint32_t>(b, 0x40000 + 3 * 12 + 4, 0x13000 + (updated ? 859u : 733u));
        expect_rejected(b);

        // A module carrying both renderer fingerprints is ambiguous, even if
        // only one candidate has a matching set of callers and View builder.
        b = module_fixture(true, false, build);
        b[0x20000] = updated ? 0x11 : 0x12;
        put<uint32_t>(b, 0x40000 + 7 * 12 + 4, 0x20000 + (updated ? 61012u : 62140u));
        expect_rejected(b);
    }
}
}
int main() {
    try { math_tests(); roll_tests(); profile_tests(); updated_build_profile_tests(); mixed_profile_tests(); std::puts("PASS: camera composition, desktop roll/inverse/view matrices, aspect/depth preservation, primary/mirror routing, culling, 10,000-frame no-drift tests, coherent 27140130/27184849 profiles and Sim layouts, unrelated build changes, relocation, all four call edges, mixed/ambiguous profile rejection and invalid inputs"); return 0; }
    catch (const std::exception& e) { std::fprintf(stderr, "FAIL: %s\n", e.what()); return 1; }
}
