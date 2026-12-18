#pragma once
#include "camera_hook.hpp"
#include <mutex>

namespace dirt_town_tobii {
// UI and world draws can be on different threads. Never wait on the other
// draw. A miss costs one ordinary tracking sample. Consume even on mismatch.
template<class Sample = CameraOffset>
class PoseCache {
    std::mutex mutex;
    const void *world = nullptr, *camera = nullptr;
    uint32_t tick = 0;
    uint64_t entry = 0;
    double stamp = 0;
    Sample pose{};
public:
    void save(const void* sim, const void* view, uint32_t step, double now, Sample value, uint64_t visit) {
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock) return;
        world=sim; camera=view; tick=step; stamp=now; pose=value; entry=visit;
    }
    bool take(const void* sim, const void* view, uint32_t step, double now, Sample& value, uint64_t visit) {
        std::unique_lock lock(mutex, std::try_to_lock);
        if (!lock) return false;
        const bool match = world && world==sim && camera==view && tick==step && entry==visit &&
                           now>=stamp && now-stamp<0.1;
        world=nullptr;
        if (match) value=pose;
        return match;
    }
};
}
