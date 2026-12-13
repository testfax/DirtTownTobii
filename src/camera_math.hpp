#pragma once
#include "camera_hook.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstring>

namespace dirt_town_tobii {
// Native renderer camera layout confirmed by public source and SDK offsets.
// Preserve the fourth position lane and the field after FOV byte-for-byte.
struct NativeCamera {
    double position[4];
    float yaw, pitch, fov, preserved, near_z, far_z;
};
static_assert(sizeof(NativeCamera) == 56);
static_assert(offsetof(NativeCamera, yaw) == 0x20);
static_assert(offsetof(NativeCamera, pitch) == 0x24);
static_assert(offsetof(NativeCamera, near_z) == 0x30);

inline bool valid_native_camera(const NativeCamera& c) {
    for (int i = 0; i != 3; ++i)
        if (!std::isfinite(c.position[i]) || std::abs(c.position[i]) > 1e9) return false;
    // Optics are copied unchanged. In particular, do not reject a native
    // far-plane sentinel used by a reversed-Z/infinite projection.
    return std::isfinite(c.yaw) && std::isfinite(c.pitch) &&
           std::isfinite(c.fov) && c.fov > 0 && c.fov < 180;
}

// Compose head orientation in the current native camera's local coordinate
// system. The stock camera is always the baseline; offsets never feed back into
// the next frame, and ordinary mouse/vehicle camera movement remains additive.
inline bool apply_camera_offset(const NativeCamera& source, const CameraOffset& head,
                                NativeCamera& output) {
    std::memcpy(&output, &source, sizeof(output));
    if (!head.active || !valid_native_camera(source)) return false;
    const double values[]{head.x_cm, head.y_cm, head.z_cm, head.yaw_deg, head.pitch_deg, head.roll_deg};
    for (double v : values) if (!std::isfinite(v)) return false;
    if (std::abs(head.x_cm) > 300 || std::abs(head.y_cm) > 300 || std::abs(head.z_cm) > 300 ||
        std::abs(head.yaw_deg) > 360 || std::abs(head.pitch_deg) > 180 ||
        std::abs(head.roll_deg) > 360) return false;
    // Native yaw/pitch and position still use the established composition.
    // Roll is applied to the desktop view matrices by the render-scoped hooks;
    // The world camera preserves 0x2c. Only the nameplate copy sets it.
    if (head.x_cm == 0 && head.y_cm == 0 && head.z_cm == 0 &&
        head.yaw_deg == 0 && head.pitch_deg == 0) return true;
    constexpr double pi = 3.1415926535897932384626433832795;
    const double cy = std::cos(source.yaw), sy = std::sin(source.yaw);
    const double cp = std::cos(source.pitch), sp = std::sin(source.pitch);
    const double right[]{cy, 0, sy};
    const double up[]{-sy * sp, cp, cy * sp};
    const double forward[]{sy * cp, sp, -cy * cp};
    const double hy = head.yaw_deg * pi / 180.0;
    const double hp = head.pitch_deg * pi / 180.0;
    const double horizontal = std::sin(hy) * std::cos(hp);
    const double vertical = std::sin(hp);
    const double depth = std::cos(hy) * std::cos(hp);
    double direction[3]{};
    for (int i = 0; i != 3; ++i) {
        direction[i] = right[i] * horizontal + up[i] * vertical + forward[i] * depth;
        output.position[i] += (right[i] * head.x_cm + up[i] * head.y_cm - forward[i] * head.z_cm) * 0.01;
    }
    output.yaw = static_cast<float>(std::atan2(direction[0], -direction[2]));
    output.pitch = static_cast<float>(std::asin(std::clamp(direction[1], -1.0, 1.0)));
    return valid_native_camera(output);
}
}
