#pragma once
#include <array>
#include <cstdint>
#include <string>
#include <string_view>

namespace dirt_town_tobii {
enum class Ui : size_t {
    Button, SameLine, GetIO, NextPosition, NextSize, Begin, End, BeginChild,
    EndChild, FrameBegin, FrameEnd, Theme, Header, Close, Measure, Text,
    DrawList, FontSize, Cursor, SetCursor, Available, Dummy, Rectangle,
    Render, General, Count
};

struct UiAddresses {
    std::array<uint32_t, static_cast<size_t>(Ui::Count)> functions{};
    uint32_t general_call = 0;
    uint32_t operator[](Ui id) const { return functions[static_cast<size_t>(id)]; }
};

struct CameraAddresses {
    uint32_t renderer = 0, occupied = 0, blocked = 0;
    uint32_t camera_mode_offset = 0, player_mode_offset = 0, seat_offset = 0;
    std::array<uint32_t, 2> gameplay_callers{};
    // A redirected call must be confirmed by Mod Loader before tracking starts.
    int redirected_call = -1;
    uint32_t projection = 0, vertex_uniforms = 0, fragment_uniforms = 0;
    uint32_t name_draw = 0, name_return = 0, camera_offset = 0, tick_offset = 0;
    // Relative to world. Zero if we cannot verify both stores and their inputs.
    uint32_t cab_aim_offset = 0, cab_active_offset = 0;
    uint32_t behind_offset = 0; // Verified controller-relative Look Behind flag.
    std::string gyro_error;
    UiAddresses ui{};
    std::string camera_error, roll_error, name_error, ui_error, center_error;
};

// Accept a raw PE file for offline tests or the Windows loader's mapped image.
// Malformed PE data throws. Camera and Settings publish independently.
CameraAddresses resolve_camera_addresses(std::string_view image, uintptr_t mapped_base,
                                          bool loader_chaining = false);

// Each call can have a different previous mod. Keep both continuations alive
// even on partial failure, since HookCall has no unregistration operation.
struct RenderChain {
    std::array<void*, 2> next{};
    template<class HookCall>
    bool attach(const CameraAddresses& a, HookCall hook, std::array<void*, 2> callbacks) {
        if (!a.renderer || !a.camera_error.empty() || next[0] || next[1]) return false;
        // Confirm a pre-existing redirect first. Only the loader knows the
        // original target. Never follow or invoke a stub found by scanning.
        const unsigned first = a.redirected_call == 1 ? 1 : 0;
        for (unsigned i : {first, 1u - first}) {
            if (!hook("DirtTownTobii", a.gameplay_callers[i] - 5, a.renderer,
                      callbacks[i], &next[i]) || !next[i]) return false;
        }
        return true;
    }
};
}
