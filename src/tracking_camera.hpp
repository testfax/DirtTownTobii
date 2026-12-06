#pragma once
#include "camera_hook.hpp"
#include "tracking.hpp"

namespace dirt_town_tobii {
// Shared by the renderer provider and both transport integration tests. Keep all six
// axes here so an accepted tracking channel cannot disappear at the hand-off.
inline CameraOffset camera_offset_from_tracking(const TrackingOutput& output) noexcept {
    return {output.offset.x_cm, output.offset.y_cm, output.offset.z_cm,
            output.offset.yaw_deg, output.offset.pitch_deg, output.offset.roll_deg,
            output.accepted_packets > 0};
}
}
