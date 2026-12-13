#pragma once

#include "tracking.hpp"

#include <cstddef>
#include <cstdint>
#include <string>

namespace dirt_town_tobii {

// FreeTrack 2.0 shared-memory ABI, as emitted by OpenTrack's proto-freetrack.
// It contains no native pointers and has the same layout in x86 and x64 apps.
// Only the processed pose is consumed: it is the equivalent of UDP output.
struct FreeTrackFrame {
    std::uint32_t data_id = 0;
    std::int32_t camera_width = 0;
    std::int32_t camera_height = 0;
    float yaw_rad = 0;
    float pitch_rad = 0;
    float roll_rad = 0;
    float x_mm = 0;
    float y_mm = 0;
    float z_mm = 0;
    float raw_yaw_rad = 0;
    float raw_pitch_rad = 0;
    float raw_roll_rad = 0;
    float raw_x_mm = 0;
    float raw_y_mm = 0;
    float raw_z_mm = 0;
    float points[8]{};
    std::int32_t game_id = 0;
    unsigned char table[8]{};
    std::int32_t game_id_ack = 0;
};

static_assert(sizeof(FreeTrackFrame) == 108);
static_assert(offsetof(FreeTrackFrame, yaw_rad) == 12);
static_assert(offsetof(FreeTrackFrame, x_mm) == 24);
static_assert(offsetof(FreeTrackFrame, raw_yaw_rad) == 36);
static_assert(offsetof(FreeTrackFrame, game_id) == 92);
static_assert(offsetof(FreeTrackFrame, table) == 96);
static_assert(offsetof(FreeTrackFrame, game_id_ack) == 104);

// Inverts the OpenTrack writer's cm->mm and degrees->radians conversions,
// including its negative yaw/pitch signs. A rejected frame leaves result intact.
bool decode_freetrack_frame(const FreeTrackFrame& frame, Pose& result) noexcept;

// A newly attached heap is only a baseline, never proof of a live sender.
// The sender must change DataID before any pose is accepted. Comparisons use
// inequality so wrap, reset to zero and producer restarts are all supported.
class FreeTrackFrameGate {
public:
    bool observe(const FreeTrackFrame& frame, double now_seconds, Pose& result) noexcept;
    void reset() noexcept;
    void reset_baseline() noexcept;
    std::uint64_t accepted_samples() const noexcept { return accepted_; }
    std::uint64_t rejected_samples() const noexcept { return rejected_; }
    std::uint64_t observed_publications() const noexcept { return publications_; }

private:
    std::uint32_t previous_id_ = 0;
    double last_observed_seconds_ = 0;
    double last_changed_seconds_ = 0;
    bool have_baseline_ = false;
    std::uint64_t accepted_ = 0;
    std::uint64_t rejected_ = 0;
    std::uint64_t publications_ = 0;
};

// Read-only consumer of the existing FT_SharedMem heap. It never creates a
// mapping, writes registry settings, changes GameID, loads NPClient, or emits
// input. start() arms retrying even if OpenTrack has not started yet.
//
// Serialized with its owning tracker: no concurrent start/stop/poll. Polling
// uses a zero-time mutex attempt and bounded duplicate snapshots; no sleeps or
// waits are introduced into the game. OpenTrack writes individual fields using
// interlocked stores without locking FT_Mutext, so this protocol cannot provide
// a fully atomic six-axis snapshot. Duplicate reads and DataID checks reject
// observed concurrent changes; the mutex also supports writers that honor it.
//
// DataID confirms OpenTrack is publishing. It cannot reveal a face-tracking
// loss if Game Hub/OpenTrack continues publishing a held pose.
class FreeTrackReader {
public:
    FreeTrackReader() = default;
    ~FreeTrackReader();
    FreeTrackReader(const FreeTrackReader&) = delete;
    FreeTrackReader& operator=(const FreeTrackReader&) = delete;

    bool start();
    void stop() noexcept;
    bool running() const noexcept { return armed_; }
    bool connected() const noexcept { return view_ != nullptr; }
    const std::string& last_error() const noexcept { return last_error_; }
    std::uint64_t generation() const noexcept { return generation_; }
    std::uint64_t accepted_samples() const noexcept { return gate_.accepted_samples(); }
    std::uint64_t rejected_samples() const noexcept { return gate_.rejected_samples(); }
    bool poll(Pose& result, double now_seconds) noexcept;

private:
    void* mapping_ = nullptr;
    void* mutex_ = nullptr;
    const void* view_ = nullptr;
    FreeTrackFrameGate gate_;
    std::string last_error_;
    double next_open_attempt_seconds_ = 0;
    double last_poll_seconds_ = 0;
    double last_progress_seconds_ = 0;
    bool have_poll_time_ = false;
    bool have_connection_time_ = false;
    bool armed_ = false;
    std::uint64_t generation_ = 0;

    bool try_open() noexcept;
    void close_mapping() noexcept;
};

} // namespace dirt_town_tobii
