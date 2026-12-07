#pragma once
#include <cstdint>
#include "game_build.hpp"

namespace dirt_town_tobii {
// Local native camera coordinates: +X right, +Y up, +Z backward; angles degrees.
struct CameraOffset {
    double x_cm = 0, y_cm = 0, z_cm = 0;
    double yaw_deg = 0, pitch_deg = 0, roll_deg = 0;
    bool active = false;
};
using CameraProvider = CameraOffset (*)(void* context, double now_seconds, double dt_seconds);
using CameraLogger = void (*)(const char* message);

// Windows x64. Installs desktop camera/matrix hooks only after the native
// function fingerprints and their call graph have been verified.
// The provider is invoked on the rendering thread once per gameplay render.
// It must be fast and must not throw. Original game rendering always runs once.
bool install_camera_hook(CameraProvider provider, void* context, CameraLogger logger);
// Disable the hook. The DLL and provider context must stay loaded until game exit.
void shutdown_camera_hook();
bool camera_hook_ready();
// A fixed-RVA UI profile is selected only when its executable identity agrees
// with the independently verified camera profile. Unknown identity leaves
// camera verification/setup available without the optional native panel.
GameBuild native_ui_build();
bool known_native_ui_profile();
std::uint64_t camera_frames_applied();
std::uint64_t camera_roll_projections_applied();
std::uint64_t camera_roll_views_applied();
}
