#pragma once
#include "camera_math.hpp"
#include <algorithm>
#include <cmath>
#include <cstdint>

namespace dirt_town_tobii {

// The cab controller stores these radians after applying player look and
// vehicle heading, before rotating the view into the chassis tilt.
struct CabAim {
    float yaw = 0, pitch = 0;
    bool valid() const noexcept {
        return std::isfinite(yaw) && std::abs(yaw) < 10000.f &&
               std::isfinite(pitch) && std::abs(pitch) <= 1.501f;
    }
};
static_assert(sizeof(CabAim) == 8);

struct CabReference {
    CabAim aim{};
    double height = 0;
    bool valid = false;
};

struct ViewSample {
    CameraOffset head{};
    CabReference base{};
};

// This state follows the game's eye height only. The actual tracked lean is
// added later. Never integrate the output back into the native game camera.
class CabHeight {
    const void* world_ = nullptr;
    int seat_ = -1;
    uint64_t entry_ = 0;
    double time_ = 0, height_ = 0;
public:
    static constexpr double max_offset_m = .06;
    void reset() noexcept { world_ = nullptr; }
    CabReference sample(const void* world, int seat, uint64_t entry, double now,
                        double eye_y, CabAim aim) noexcept {
        if (!world || seat < 0 || !aim.valid() || !std::isfinite(now) ||
            !std::isfinite(eye_y) || std::abs(eye_y)>1e9) {
            reset();
            return {};
        }
        const double dt = now - time_;
        if (world != world_ || seat != seat_ || entry != entry_ ||
            dt < 0 || dt > .25 || std::abs(eye_y - height_) > .5) {
            height_ = eye_y;
        } else {
            // Attenuate short bumps. A slope or elevator still carries the
            // player along, with at most 6 cm of separation from the seat.
            height_ += -std::expm1(-dt / .35) * (eye_y - height_);
            height_ = std::clamp(height_,eye_y-max_offset_m,eye_y+max_offset_m);
        }
        world_ = world;
        seat_ = seat;
        entry_ = entry;
        time_ = now;
        return {aim,height_,true};
    }
};

inline bool compose_cab_view(const NativeCamera& source, const ViewSample& sample,
                             NativeCamera& result) noexcept {
    const auto& base = sample.base;
    if (!sample.head.gyro || !base.valid || !base.aim.valid() ||
        !std::isfinite(base.height) || !valid_native_camera(source) ||
        std::abs(base.height-source.position[1]) > CabHeight::max_offset_m + 1e-6)
        return apply_camera_offset(source,sample.head,result);
    NativeCamera stable = source;
    stable.yaw = base.aim.yaw;
    stable.pitch = base.aim.pitch;
    stable.preserved = 0.f; // Remove chassis roll. Head roll is applied separately.
    stable.position[1] = base.height;
    return apply_camera_offset(stable,sample.head,result);
}
}
