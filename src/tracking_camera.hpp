#pragma once
#include "camera_hook.hpp"
#include "cab_center.hpp"
#include "tracking.hpp"

namespace dirt_town_tobii {
// Called under the tracking mutex. On entry the game has already restored
// its forward view, so use the F6 pose reset without issuing a second write.
template<class Tracker>
TrackingOutput tick_cab_tracking(Tracker& tracker, CabCenter& cab, bool enabled,
                                 bool foreground, double now, double dt) noexcept {
    cab.set_tracking(enabled);
    const bool entered=cab.take_entry();
    if (entered) tracker.recenter();
    tracker.set_enabled(enabled && foreground);
    auto output=tracker.tick(now,dt);
    if (output.reset_view && !entered) cab.request();
    return output;
}

// Shared by the renderer provider and both transport integration tests. Keep all six
// axes here so an accepted tracking channel cannot disappear at the hand-off.
inline CameraOffset camera_offset_from_tracking(const TrackingOutput& output, bool gyro = false) noexcept {
    return {output.offset.x_cm, output.offset.y_cm, output.offset.z_cm,
            output.offset.yaw_deg, output.offset.pitch_deg, output.offset.roll_deg,
            output.accepted_packets > 0, gyro && output.enabled && output.receiving};
}
}
