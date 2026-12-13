#include "../src/freetrack_input.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>
#include <thread>

#ifdef _WIN32
#include "../src/tracking_input.hpp"
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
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
void check_near(double actual, double expected, const char* message, double epsilon = 2e-5) {
    if (!std::isfinite(actual) || std::abs(actual - expected) > epsilon)
        std::fprintf(stderr, "%s: got %.12g expected %.12g\n", message, actual, expected);
    require(std::isfinite(actual) && std::abs(actual - expected) <= epsilon, message);
}
void same_pose(const Pose& a, const Pose& b, const char* message) {
    require(a.x_cm == b.x_cm && a.y_cm == b.y_cm && a.z_cm == b.z_cm &&
            a.yaw_deg == b.yaw_deg && a.pitch_deg == b.pitch_deg && a.roll_deg == b.roll_deg, message);
}

FreeTrackFrame sample_frame(std::uint32_t id = 17) {
    // These offsets/units come from the external FreeTrack2 ABI, independently
    // of the reader's member assignments. Include deliberately irrelevant raw
    // and game metadata so consuming the wrong fields would fail this test.
    std::array<unsigned char, 108> wire{};
    auto i32 = [&](unsigned offset, std::uint32_t value) { std::memcpy(wire.data() + offset, &value, 4); };
    auto f32 = [&](unsigned offset, float value) { std::memcpy(wire.data() + offset, &value, 4); };
    i32(0, id); i32(4, 100); i32(8, 250);
    f32(12, -0.5235987755982988f); // OpenTrack yaw +30 degrees.
    f32(16, 0.2617993877991494f);  // OpenTrack pitch -15 degrees.
    f32(20, -0.17453292519943295f);// OpenTrack roll -10 degrees.
    f32(24, 125.0f); f32(28, -25.0f); f32(32, 607.5f);
    for (unsigned offset = 36; offset < 92; offset += 4)
        f32(offset, std::numeric_limits<float>::quiet_NaN());
    i32(92, 1234); i32(96, 0xffffffffu); i32(100, 0xffffffffu); i32(104, 5678);
    FreeTrackFrame frame;
    std::memcpy(&frame, wire.data(), wire.size());
    return frame;
}

void test_decode() {
    FreeTrackFrame frame = sample_frame();
    Pose pose;
    require(decode_freetrack_frame(frame, pose), "valid wire frame decodes despite unrelated raw and game data");
    check_near(pose.x_cm, 12.5, "X mm to cm");
    check_near(pose.y_cm, -2.5, "Y mm to cm");
    check_near(pose.z_cm, 60.75, "Z mm to cm");
    check_near(pose.yaw_deg, 30, "negative FreeTrack yaw to positive OpenTrack yaw");
    check_near(pose.pitch_deg, -15, "positive FreeTrack pitch to negative OpenTrack pitch");
    check_near(pose.roll_deg, -10, "FreeTrack roll keeps its sign");
    const Pose preserved = pose;
    const std::array<float FreeTrackFrame::*, 6> members{{&FreeTrackFrame::x_mm,
        &FreeTrackFrame::y_mm, &FreeTrackFrame::z_mm, &FreeTrackFrame::yaw_rad,
        &FreeTrackFrame::pitch_rad, &FreeTrackFrame::roll_rad}};
    for (auto field : members) {
        for (float invalid : {std::numeric_limits<float>::quiet_NaN(),
                              std::numeric_limits<float>::infinity(),
                              -std::numeric_limits<float>::infinity()}) {
            auto bad = frame;
            bad.*field = invalid;
            require(!decode_freetrack_frame(bad, pose), "nonfinite processed field rejected");
            same_pose(pose, preserved, "invalid frame leaves result untouched");
        }
    }
    for (std::size_t i = 0; i < members.size(); ++i) {
        auto bad = frame;
        bad.*members[i] = i < 3 ? 10001.f : 7.f;
        require(!decode_freetrack_frame(bad, pose), "positive out-of-range field rejected");
        bad.*members[i] *= -1.f;
        require(!decode_freetrack_frame(bad, pose), "negative out-of-range field rejected");
    }
    for (std::size_t i = 3; i < members.size(); ++i) {
        for (float sign : {-1.f, 1.f}) {
            auto boundary = frame;
            boundary.*members[i] = sign * 6.2831853071795864769f;
            require(decode_freetrack_frame(boundary, pose), "rounded float full rotation remains valid");
            const std::array<double, 3> angles{{pose.yaw_deg, pose.pitch_deg, pose.roll_deg}};
            check_near(angles[i - 3], sign * (i == 5 ? 360.0 : -360.0), "full rotation clamped to canonical boundary");
            boundary.*members[i] = sign * 6.2833f;
            require(!decode_freetrack_frame(boundary, pose), "angle materially beyond full turn rejected");
        }
    }
    frame = {};
    require(decode_freetrack_frame(frame, pose), "neutral zero pose valid");
    same_pose(pose, {}, "neutral stays neutral");
}

void test_frame_gate() {
    FreeTrackFrameGate gate;
    FreeTrackFrame frame = sample_frame();
    Pose result{1,2,3,4,5,6};
    const Pose original = result;
    require(!gate.observe(frame, 1, result), "first existing heap is baseline only");
    same_pose(result, original, "old heap does not move camera");
    for (unsigned i = 0; i < 10; ++i)
        require(!gate.observe(frame, 1 + i * .01, result), "same frame counter is not fresh");
    frame.yaw_rad = -.7f;
    require(!gate.observe(frame, 1.1, result), "changed pose without changed ID does not refresh");
    ++frame.data_id;
    require(gate.observe(frame, 1.11, result), "changed counter supplies live frame");
    const Pose live = result;
    ++frame.data_id;
    require(gate.observe(frame, 1.12, result), "stationary head still fresh with advancing counter");
    same_pose(result, live, "stationary publication retains exact pose");
    frame.data_id = 0;
    require(gate.observe(frame, 1.13, result), "counter reset to zero is valid within live stream");
    frame.data_id = std::numeric_limits<std::uint32_t>::max();
    require(gate.observe(frame, 1.14, result), "large unsigned ID valid");
    frame.data_id = 0;
    require(gate.observe(frame, 1.15, result), "unsigned counter wrap accepted");
    require(gate.accepted_samples() == 5, "accepted counter counts distinct valid publications");
    ++frame.data_id;
    frame.yaw_rad = std::numeric_limits<float>::quiet_NaN();
    require(!gate.observe(frame, 1.16, result), "invalid changed frame rejected");
    require(!gate.observe(frame, 1.17, result), "same invalid frame is not rejected repeatedly");
    require(gate.rejected_samples() == 1, "invalid publication counted once");
    same_pose(result, live, "invalid live sample leaves last result intact");
    frame.yaw_rad = -.7f;
    require(!gate.observe(frame, 1.18, result), "corrected field without new frame ID still ignored");
    ++frame.data_id;
    require(gate.observe(frame, 1.19, result), "subsequent valid publication recovers");
    require(!gate.observe(frame, 8.0, result), "old output never becomes fresh from elapsed time");
    ++frame.data_id;
    require(!gate.observe(frame, 8.01, result), "restart marker after silence is baseline only");
    ++frame.data_id;
    require(gate.observe(frame, 8.02, result), "second resumed publication accepted");
    ++frame.data_id;
    require(!gate.observe(frame, 2.0, result), "regressing clock requires new baseline");
    ++frame.data_id;
    require(gate.observe(frame, 2.01, result), "clock reset recovers after new publication");
    const auto count = gate.accepted_samples();
    gate.reset_baseline();
    require(!gate.observe(frame, 2.02, result), "reattached mapping is a baseline");
    require(gate.accepted_samples() == count, "reconnect retains diagnostics counters");
    for (double invalid_time : {-1.0, std::numeric_limits<double>::quiet_NaN(),
                                std::numeric_limits<double>::infinity()})
        require(!gate.observe(frame, invalid_time, result), "invalid monotonic time rejected");
    gate.reset();
    require(gate.accepted_samples() == 0 && gate.rejected_samples() == 0, "full reset clears counters");
    require(!gate.observe(frame, 10, result), "full reset requires first baseline again");
}

#ifdef _WIN32
struct MockProducer {
    HANDLE mutex = nullptr;
    HANDLE mapping = nullptr;
    volatile FreeTrackFrame* frame = nullptr;
    bool existing = false;

    bool create() {
        mutex = CreateMutexW(nullptr, FALSE, L"FT_Mutext");
        if (!mutex) return false;
        // Never overwrite an actual tracker or another test's named objects.
        if (GetLastError() == ERROR_ALREADY_EXISTS) { existing = true; close(); return false; }
        mapping = CreateFileMappingW(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE,
            0, sizeof(FreeTrackFrame), L"FT_SharedMem");
        if (!mapping) { close(); return false; }
        if (GetLastError() == ERROR_ALREADY_EXISTS) { existing = true; close(); return false; }
        frame = static_cast<volatile FreeTrackFrame*>(MapViewOfFile(mapping, FILE_MAP_WRITE,
            0, 0, sizeof(FreeTrackFrame)));
        if (!frame) { close(); return false; }
        return true;
    }
    void publish(std::uint32_t id, const FreeTrackFrame& value) {
        // Match OpenTrack's protocol writer: individual interlocked scalar
        // stores followed by the frame ID; it does not take FT_Mutext.
        auto scalar = [](volatile float& destination, float value) {
            LONG bits;
            std::memcpy(&bits, &value, sizeof(bits));
            InterlockedExchange(reinterpret_cast<volatile LONG*>(&destination), bits);
        };
        scalar(frame->yaw_rad, value.yaw_rad);
        scalar(frame->pitch_rad, value.pitch_rad);
        scalar(frame->roll_rad, value.roll_rad);
        scalar(frame->x_mm, value.x_mm);
        scalar(frame->y_mm, value.y_mm);
        scalar(frame->z_mm, value.z_mm);
        InterlockedExchange(reinterpret_cast<volatile LONG*>(&frame->data_id), static_cast<LONG>(id));
    }
    void close() {
        if (frame) UnmapViewOfFile(const_cast<const FreeTrackFrame*>(frame));
        if (mapping) CloseHandle(mapping);
        if (mutex) CloseHandle(mutex);
        frame = nullptr; mapping = nullptr; mutex = nullptr;
    }
    ~MockProducer() { close(); }
};

void test_windows_mapping() {
    // If a real tracker exists, skip the system-object tests rather than ever
    // writing its heap. The pure wire/freshness tests above still execute.
    HANDLE existing = OpenFileMappingW(FILE_MAP_READ, FALSE, L"FT_SharedMem");
    if (existing) {
        CloseHandle(existing);
        std::puts("SKIP Windows IPC tests: a FreeTrack producer is already present.");
        return;
    }
    FreeTrackReader reader;
    Pose pose{1,2,3,4,5,6};
    require(reader.start(), "reader arms before producer startup");
    require(reader.running() && !reader.connected(), "armed reader waits without creating mapping");
    require(!reader.poll(pose, 0), "absent producer gives no pose");
    MockProducer producer;
    if (!producer.create() && producer.existing) {
        std::puts("SKIP Windows IPC tests: another process created a FreeTrack object.");
        return;
    }
    require(producer.frame != nullptr, "mock FreeTrack producer created");
    const auto sample = sample_frame();
    producer.publish(17, sample);
    require(!reader.poll(pose, .1), "missing producer retries are throttled");
    require(!reader.poll(pose, .26), "first mapped frame is only baseline");
    require(reader.connected() && reader.generation() == 1, "reader attaches actual named heap");
    producer.publish(18, sample);
    require(reader.poll(pose, .27), "live native heap decoded");
    check_near(pose.yaw_deg, 30, "native heap yaw conversion");
    check_near(pose.pitch_deg, -15, "native heap pitch conversion");
    check_near(pose.roll_deg, -10, "native heap roll conversion");
    require(!reader.poll(pose, .28), "native unchanged DataID is stale");
    std::atomic<bool> held{false}, release{false};
    std::thread blocker([&] {
        require(WaitForSingleObject(producer.mutex, 1000) == WAIT_OBJECT_0, "test owns producer mutex");
        held.store(true, std::memory_order_release);
        while (!release.load(std::memory_order_acquire)) std::this_thread::yield();
        ReleaseMutex(producer.mutex);
    });
    while (!held.load(std::memory_order_acquire)) std::this_thread::yield();
    producer.publish(19, sample);
    const auto before = std::chrono::steady_clock::now();
    require(!reader.poll(pose, .29), "contended mutex skips without reading");
    const auto elapsed = std::chrono::steady_clock::now() - before;
    release.store(true, std::memory_order_release);
    blocker.join();
    require(elapsed < std::chrono::milliseconds(20), "contended mutex never waits one render frame");
    require(reader.poll(pose, .30), "reader recovers after mutex contention");
    auto invalid = sample; invalid.x_mm = std::numeric_limits<float>::infinity();
    producer.publish(20, invalid);
    require(!reader.poll(pose, .31), "native invalid frame rejected");
    require(reader.rejected_samples() == 1, "native invalid frame diagnostics");
    producer.close();
    require(!reader.poll(pose, 1.40), "exited producer cannot refresh held heap");
    require(!reader.connected(), "stale heap released after producer exit");
    require(!reader.poll(pose, 1.50), "reconnect retry throttled after exit");
    require(producer.create(), "producer restarts with a fresh named heap");
    producer.publish(1, sample);
    require(!reader.poll(pose, 1.66), "restarted producer first heap is baseline");
    producer.publish(0, sample);
    require(reader.poll(pose, 1.67), "OpenTrack reset-to-zero first actual pose accepted");
    require(reader.generation() == 2, "restart increments connection generation");
    producer.publish(1, sample);
    require(reader.poll(pose, 1.68), "resumed publication continues");
    producer.publish(2, sample);
    require(!reader.poll(pose, 5), "first new frame after renderer pause is baseline");
    require(reader.connected() && reader.generation() == 2, "healthy publisher survives long rendering pause without reopen");
    producer.publish(3, sample);
    require(reader.poll(pose, 5.01), "next frame after render pause received without reconnect delay");
    reader.stop();
    require(!reader.running() && !reader.connected(), "stop closes consumer handles");
    require(!reader.poll(pose, 6), "stopped reader does not reconnect");
    require(reader.start(), "reader starts after producer already running");
    require(!reader.poll(pose, 6), "sender-first startup still baselines existing heap");
    producer.publish(4, sample);
    require(reader.poll(pose, 6.01), "sender-first startup receives next publication");
    reader.stop();

    // Exercise the actual FreeTrackReader -> automatic receiver -> common
    // filter wiring, including the case where the UDP port is unavailable.
    UdpTracker port_owner;
    require(port_owner.start(0), "test reserves an exclusive UDP port");
    TrackingSettings settings;
    settings.rotation_deadzone_deg = 0;
    settings.jitter_reduction_degrees = 0;
    settings.translation_deadzone_cm = 0;
    settings.smoothing_seconds = 0;
    TrackingReceiver combined(settings);
    require(combined.start(port_owner.bound_port()), "FreeTrack starts despite occupied UDP port");
    require(!combined.udp_running(), "occupied UDP port remains owned by other receiver");
    require(!combined.tick(10, .01).receiving, "combined reader baselines existing heap");
    FreeTrackFrame neutral;
    producer.publish(777, neutral);
    require(combined.tick(10.01, .01).receiving, "combined receiver acquires live FreeTrack");
    require(combined.active_source() == TrackingSource::FreeTrack, "combined receiver automatically selects FreeTrack");
    producer.publish(778, sample);
    const auto camera = combined.tick(10.02, .01);
    check_near(camera.offset.yaw_deg, 60, "real FreeTrack path uses mod yaw sensitivity once");
    check_near(camera.offset.pitch_deg, -30, "real FreeTrack path uses mod pitch sensitivity once");
    check_near(camera.offset.roll_deg, -10, "real FreeTrack path preserves roll");
    check_near(camera.offset.x_cm, 12.5, "real FreeTrack path preserves leaning");
    combined.recenter();
    check_near(combined.tick(10.03, .01).offset.yaw_deg, 0, "recenter reaches real FreeTrack path");
    producer.close();
    require(!combined.tick(10.5, .1).receiving, "combined reader stops reporting live data after producer exits");
    combined.stop();
    port_owner.stop();
}
#else
void test_non_windows_reader() {
    FreeTrackReader reader;
    Pose pose{1,2,3,4,5,6};
    const Pose original = pose;
    require(!reader.start(), "non-Windows reader reports unsupported transport");
    require(!reader.running() && !reader.connected(), "unsupported transport is not armed");
    require(!reader.last_error().empty(), "unsupported transport diagnostic available");
    require(!reader.poll(pose, 1), "unsupported transport never supplies a fake pose");
    same_pose(pose, original, "unsupported transport leaves result unchanged");
}
#endif
} // namespace

int main() {
    test_decode();
    test_frame_gate();
#ifdef _WIN32
    test_windows_mapping();
#else
    test_non_windows_reader();
#endif
    std::printf("FreeTrack tests passed: %u checks\n", checks);
    return 0;
}
