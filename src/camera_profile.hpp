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
    uint32_t projection = 0, vertex_uniforms = 0, fragment_uniforms = 0;
    uint32_t name_draw = 0, name_return = 0, camera_offset = 0, tick_offset = 0;
    UiAddresses ui{};
    std::string roll_error, name_error, ui_error;
};

// Accept a raw PE file for offline tests or the Windows loader's mapped image.
// A missing or ambiguous core target rejects the camera before any hook.
// Optional groups publish their addresses together only on complete validation.
CameraAddresses resolve_camera_addresses(std::string_view image, uintptr_t mapped_base);
}
