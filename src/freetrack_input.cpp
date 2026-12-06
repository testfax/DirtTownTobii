#include "freetrack_input.hpp"

#include <array>
#include <bit>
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
#include <windows.h>
#endif

namespace dirt_town_tobii {
namespace {
constexpr double radians_to_degrees = 57.2957795130823208768;
constexpr double open_retry_seconds = 0.25;
constexpr double publication_gap_seconds = 0.40;
constexpr double disconnected_heap_seconds = 1.0;

#ifdef _WIN32
constexpr wchar_t mapping_name[] = L"FT_SharedMem";
constexpr wchar_t mutex_name[] = L"FT_Mutext"; // Historic protocol spelling.

// Load the aligned 32-bit scalars individually. The producer's per-field
// InterlockedExchange cannot tear these loads on the supported Windows x64
// target. Check DataID before and after and compare two consecutive snapshots.
bool snapshot(const volatile FreeTrackFrame& memory, FreeTrackFrame& out) noexcept {
    const std::uint32_t before = memory.data_id;
    MemoryBarrier();
    out.camera_width = memory.camera_width;
    out.camera_height = memory.camera_height;
    out.yaw_rad = memory.yaw_rad;
    out.pitch_rad = memory.pitch_rad;
    out.roll_rad = memory.roll_rad;
    out.x_mm = memory.x_mm;
    out.y_mm = memory.y_mm;
    out.z_mm = memory.z_mm;
    MemoryBarrier();
    out.data_id = memory.data_id;
    return before == out.data_id;
}

bool matching_snapshots(const FreeTrackFrame& first, const FreeTrackFrame& second) noexcept {
    // All consumed fields, including DataID and camera dimensions. Raw pose,
    // game IDs and encryption metadata are deliberately not consumed.
    return std::memcmp(&first, &second, offsetof(FreeTrackFrame, raw_yaw_rad)) == 0;
}
#endif
} // namespace

bool decode_freetrack_frame(const FreeTrackFrame& frame, Pose& result) noexcept {
    static_assert(sizeof(float) == 4 && std::numeric_limits<float>::is_iec559);
    static_assert(std::endian::native == std::endian::little);
    Pose candidate{double(frame.x_mm) * 0.1,
                         double(frame.y_mm) * 0.1,
                         double(frame.z_mm) * 0.1,
                         -double(frame.yaw_rad) * radians_to_degrees,
                         -double(frame.pitch_rad) * radians_to_degrees,
                         double(frame.roll_rad) * radians_to_degrees};
    // FreeTrack stores float radians. The nearest float to an exact +/-360
    // degree pose converts back slightly beyond360. Preserve the UDP boundary
    // without accepting materially out-of-range angles.
    for (double* angle : {&candidate.yaw_deg, &candidate.pitch_deg, &candidate.roll_deg}) {
        if (std::isfinite(*angle) && std::abs(*angle) > 360.0 && std::abs(*angle) <= 360.0001)
            *angle = std::copysign(360.0, *angle);
    }
    const std::array<double, 6> values{{candidate.x_cm, candidate.y_cm, candidate.z_cm,
                                      candidate.yaw_deg, candidate.pitch_deg, candidate.roll_deg}};
    for (std::size_t i = 0; i < values.size(); ++i) {
        if (!std::isfinite(values[i]) || std::abs(values[i]) > (i < 3 ? 1000.0 : 360.0))
            return false;
    }
    result = candidate;
    return true;
}

bool FreeTrackFrameGate::observe(const FreeTrackFrame& frame, double now_seconds, Pose& result) noexcept {
    if (!std::isfinite(now_seconds) || now_seconds < 0) {
        ++rejected_;
        return false;
    }
    if (!have_baseline_ || now_seconds < last_observed_seconds_) {
        previous_id_ = frame.data_id;
        last_observed_seconds_ = now_seconds;
        last_changed_seconds_ = now_seconds;
        have_baseline_ = true;
        return false;
    }
    last_observed_seconds_ = now_seconds;
    if (frame.data_id == previous_id_)
        return false;
    previous_id_ = frame.data_id;
    ++publications_;
    const bool resumed = now_seconds - last_changed_seconds_ > publication_gap_seconds;
    last_changed_seconds_ = now_seconds;
    // Restarting OpenTrack sets DataID before publishing its first pose. A
    // retained shared heap may still contain the previous run's pose then.
    // Require a second changed frame after a publication gap before accepting.
    if (resumed)
        return false;
    if (!decode_freetrack_frame(frame, result)) {
        ++rejected_;
        return false;
    }
    ++accepted_;
    return true;
}

void FreeTrackFrameGate::reset_baseline() noexcept {
    previous_id_ = 0;
    last_observed_seconds_ = 0;
    last_changed_seconds_ = 0;
    have_baseline_ = false;
}

void FreeTrackFrameGate::reset() noexcept {
    reset_baseline();
    accepted_ = 0;
    rejected_ = 0;
    publications_ = 0;
}

FreeTrackReader::~FreeTrackReader() { stop(); }

bool FreeTrackReader::start() {
    stop();
    gate_.reset();
    last_error_.clear();
    generation_ = 0;
#ifdef _WIN32
    armed_ = true;
    // Absence of the sender is a normal waiting state. Startup order does not
    // need to be coordinated, and no empty global mapping is created by us.
    try_open();
    return true;
#else
    last_error_ = "FreeTrack shared memory is available on Windows only.";
    return false;
#endif
}

void FreeTrackReader::close_mapping() noexcept {
#ifdef _WIN32
    if (view_) UnmapViewOfFile(view_);
    if (mapping_) CloseHandle(static_cast<HANDLE>(mapping_));
    if (mutex_) CloseHandle(static_cast<HANDLE>(mutex_));
#endif
    view_ = nullptr;
    mapping_ = nullptr;
    mutex_ = nullptr;
    gate_.reset_baseline();
    have_connection_time_ = false;
}

void FreeTrackReader::stop() noexcept {
    close_mapping();
    armed_ = false;
    next_open_attempt_seconds_ = 0;
    last_poll_seconds_ = 0;
    last_progress_seconds_ = 0;
    have_poll_time_ = false;
}

bool FreeTrackReader::try_open() noexcept {
#ifdef _WIN32
    // Open, never create: an elevated game must not pre-create a high-integrity
    // heap that prevents an ordinary OpenTrack process from writing its output.
    HANDLE mapping = OpenFileMappingW(FILE_MAP_READ, FALSE, mapping_name);
    if (!mapping) {
        const DWORD error = GetLastError();
        if (error == ERROR_FILE_NOT_FOUND) {
            last_error_.clear();
        } else {
            last_error_ = "Cannot open FreeTrack shared memory (Windows error " +
                std::to_string(error) + "). Run OpenTrack and the game at the same permission level.";
        }
        return false;
    }
    const void* view = MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, sizeof(FreeTrackFrame));
    if (!view) {
        const DWORD error = GetLastError();
        CloseHandle(mapping);
        last_error_ = "Cannot map FreeTrack shared memory (Windows error " + std::to_string(error) + ").";
        return false;
    }
    HANDLE mutex = OpenMutexW(SYNCHRONIZE | MUTEX_MODIFY_STATE, FALSE, mutex_name);
    if (!mutex) {
        const DWORD error = GetLastError();
        UnmapViewOfFile(view);
        CloseHandle(mapping);
        if (error == ERROR_FILE_NOT_FOUND)
            last_error_.clear(); // Producer may still be initializing.
        else
            last_error_ = "Cannot open FreeTrack mutex (Windows error " + std::to_string(error) +
                "). Run OpenTrack and the game at the same permission level.";
        return false;
    }
    mapping_ = mapping;
    mutex_ = mutex;
    view_ = view;
    gate_.reset_baseline();
    ++generation_;
    last_error_.clear();
    return true;
#else
    return false;
#endif
}

bool FreeTrackReader::poll(Pose& result, double now_seconds) noexcept {
    if (!armed_ || !std::isfinite(now_seconds) || now_seconds < 0)
        return false;
    if (have_poll_time_ && now_seconds < last_poll_seconds_) {
        next_open_attempt_seconds_ = 0;
        gate_.reset_baseline();
        have_connection_time_ = false;
    }
    last_poll_seconds_ = now_seconds;
    have_poll_time_ = true;
#ifdef _WIN32
    if (!view_) {
        if (now_seconds < next_open_attempt_seconds_)
            return false;
        next_open_attempt_seconds_ = now_seconds + open_retry_seconds;
        if (!try_open())
            return false;
    }
    if (!have_connection_time_) {
        last_progress_seconds_ = now_seconds;
        have_connection_time_ = true;
    }
    const DWORD wait = WaitForSingleObject(static_cast<HANDLE>(mutex_), 0);
    if (wait == WAIT_TIMEOUT)
        return false;
    if (wait == WAIT_ABANDONED) {
        // We own it after WAIT_ABANDONED, so it must still be released. Reject
        // the snapshot and establish a fresh baseline on the next successful
        // read rather than treating an interrupted writer's data as current.
        ReleaseMutex(static_cast<HANDLE>(mutex_));
        gate_.reset_baseline();
        return false;
    }
    if (wait != WAIT_OBJECT_0) {
        const DWORD error = GetLastError();
        close_mapping();
        next_open_attempt_seconds_ = now_seconds + open_retry_seconds;
        last_error_ = "Cannot read FreeTrack mutex (Windows error " + std::to_string(error) + ").";
        return false;
    }
    const auto& memory = *static_cast<const volatile FreeTrackFrame*>(view_);
    FreeTrackFrame first{}, second{};
    bool stable = false;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        if (snapshot(memory, first) && snapshot(memory, second) && matching_snapshots(first, second)) {
            stable = true;
            break;
        }
    }
    ReleaseMutex(static_cast<HANDLE>(mutex_));
    if (stable) {
        const auto previous_publications = gate_.observed_publications();
        const bool fresh = gate_.observe(second, now_seconds, result);
        if (gate_.observed_publications() != previous_publications)
            last_progress_seconds_ = now_seconds;
        if (fresh)
            return true;
    }
    if (now_seconds - last_progress_seconds_ > disconnected_heap_seconds) {
        // Only expire after inspecting current DataID. After a long rendering
        // pause the producer may have continued publishing, and that must not
        // incur an unnecessary reopen delay. A held unchanged heap, however,
        // can keep an exited producer's named object alive indefinitely.
        close_mapping();
        next_open_attempt_seconds_ = now_seconds + open_retry_seconds;
    }
#else
    (void)result;
#endif
    return false;
}

} // namespace dirt_town_tobii
