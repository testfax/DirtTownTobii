#include "camera_math.hpp"
#include "camera_profile.hpp"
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
}
template<class T> void put(std::vector<char>& b, size_t pos, T value) {
    require(pos <= b.size() && sizeof(value) <= b.size() - pos, "Test fixture bounds");
    std::memcpy(b.data() + pos, &value, sizeof(value));
}
// Synthetic module exercises PE bounds, function uniqueness and call-graph
// checks. The test hash maps marker bytes to expected fingerprints; it does
// not claim to execute or validate the proprietary game binary.
std::string fixture_hash(std::string_view bytes) {
    if (bytes.size() == 61012 && bytes[0] == 0x11) return "6d63d03590ecbd879925007adb862cf80c453605b74fa71e987bedea7fed8800";
    if (bytes.size() == 482 && bytes[0] == 0x22) return "0652d2929eeb3e30f0ab69e984722f0b074f46182fed6cb3bd6d24c872b9ab56";
    if (bytes.size() == 837 && bytes[0] == 0x33) return "8f67946d4c0b7715769d45d601dc849b4c3e4df2be2e0a2489b5cb039b35c1f0";
    if (bytes.size() == 859 && bytes[0] == 0x44) return "6961c1686ce0a116ea3a20ab5266074e8fd31ba61fa4b10cece139647b317074";
    return "not a matching fingerprint";
}
void call(std::vector<char>& b, uint32_t operand, uint32_t target) {
    b[operand - 1] = static_cast<char>(0xe8); put<int32_t>(b, operand, static_cast<int32_t>(target) - static_cast<int32_t>(operand) - 4);
}
std::vector<char> module_fixture(bool duplicate = false) {
    std::vector<char> b(0x42000, 0);
    put<uint16_t>(b, 0, 0x5a4d); put<uint32_t>(b, 0x3c, 0x80);
    const size_t pe = 0x80, optional = pe + 24, sections = optional + 0xf0;
    put<uint32_t>(b, pe, 0x4550); put<uint16_t>(b, pe + 4, 0x8664);
    put<uint16_t>(b, pe + 6, 2); put<uint16_t>(b, pe + 20, 0xf0);
    put<uint16_t>(b, optional, 0x20b); put<uint32_t>(b, optional + 56, static_cast<uint32_t>(b.size()));
    put<uint32_t>(b, optional + 108, 16);
    put<uint32_t>(b, optional + 136, 0x40000); put<uint32_t>(b, optional + 140, duplicate ? 60 : 48);
    put<uint32_t>(b, sections + 8, 0x30000); put<uint32_t>(b, sections + 12, 0x1000);
    put<uint32_t>(b, sections + 36, 0x60000000);
    put<uint32_t>(b, sections + 40 + 8, 0x1000); put<uint32_t>(b, sections + 40 + 12, 0x40000);
    put<uint32_t>(b, sections + 40 + 36, 0x40000000);
    const uint32_t begins[]{0x1000, 0x11000, 0x12000, 0x13000, 0x20000};
    const uint32_t sizes[]{61012, 482, 837, 859, 61012};
    const char markers[]{0x11,0x22,0x33,0x44,0x11};
    for (unsigned i = 0; i != (duplicate ? 5u : 4u); ++i) {
        put<uint32_t>(b, 0x40000 + i * 12, begins[i]);
        put<uint32_t>(b, 0x40000 + i * 12 + 4, begins[i] + sizes[i]);
        b[begins[i]] = markers[i];
    }
    call(b, 0x1000 + 0x7b5, 0x11000);
    call(b, 0x12000 + 0x258, 0x1000);
    call(b, 0x13000 + 0x153, 0x1000);
    return b;
}
void expect_rejected(const std::vector<char>& bytes) {
    bool failed = false;
    try { resolve_camera_addresses({bytes.data(), bytes.size()}, 0x140000000, fixture_hash); }
    catch (const std::exception&) { failed = true; }
    require(failed, "Invalid/ambiguous camera module accepted");
}
void profile_tests() {
    auto b = module_fixture();
    const auto result = resolve_camera_addresses({b.data(), b.size()}, 0x140000000, fixture_hash);
    require(result.renderer == 0x1000 && result.projection == 0x11000 &&
            result.gameplay_callers[0] == 0x1225c && result.gameplay_callers[1] == 0x13157,
            "Camera addresses decoded incorrectly");
    call(b, 0x12258, 0x11000); expect_rejected(b);
    b = module_fixture(); b[0x12257] = static_cast<char>(0xe9); expect_rejected(b);
    b = module_fixture(); b[0x1000] = 0x55; expect_rejected(b);
    b = module_fixture(true); expect_rejected(b);
    b = module_fixture(); put<uint16_t>(b, 0x80 + 6, 97); expect_rejected(b);
    b = module_fixture(); put<uint32_t>(b, 0x40000 + 4, 0xffffffff); expect_rejected(b);
    b = module_fixture(); b.resize(32); expect_rejected(b);
    expect_rejected({});
}
}
int main() {
    try { math_tests(); profile_tests(); std::puts("PASS: camera composition, unchanged source/optics, 10,000-frame no-drift test, PE/call graph validation and invalid inputs"); return 0; }
    catch (const std::exception& e) { std::fprintf(stderr, "FAIL: %s\n", e.what()); return 1; }
}
