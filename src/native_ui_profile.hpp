#pragma once
#include "game_build.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>

namespace dirt_town_tobii::native_ui {

enum class Function : std::size_t {
    Button, SameLine, GetIO, NextPosition, NextSize, Begin, End, BeginChild,
    EndChild, FrameBegin, FrameEnd, Theme, Header, Close, Measure, Text,
    DrawList, FontSize, Cursor, SetCursor, Available, Dummy, Rectangle, Count
};

struct Target {
    std::uint32_t rva = 0;
    std::array<unsigned char, 12> signature{};
    std::size_t signature_size = 0;
};

struct Profile {
    GameBuild build = GameBuild::Unknown;
    std::array<Target, static_cast<std::size_t>(Function::Count)> functions;
    Target quit_call;
    Target escape_call;
    std::uint32_t window_flags_rva = 0;
    std::span<const int> mouse_focus_pattern;
    std::span<const int> mouse_grab_pattern;

    const Target& function(Function which) const noexcept {
        return functions[static_cast<std::size_t>(which)];
    }
};

// A complete snapshot of the loaded executable's executable .text section.
// The Windows adapter validates the PE and reads this with ReadProcessMemory.
struct TextSection {
    std::uint32_t rva = 0;
    std::span<const unsigned char> bytes;
};

struct Resolved {
    const Profile* profile = nullptr;
    std::uint32_t render_rva = 0;
    std::uint32_t quit_return_rva = 0;
    std::uint32_t escape_return_rva = 0;
    std::uint32_t window_flags_rva = 0;
    std::uint32_t mouse_focus_return_rva = 0;
};

// Unknown identities never select a fixed-address profile. All required target
// bytes and the unique Render pattern must validate before any pointers are used.
const Profile* profile_for(GameBuild build) noexcept;
std::span<const int> render_pattern() noexcept;
std::optional<Resolved> resolve(GameBuild build, TextSection text) noexcept;

// The verified new ESC callsite is a loop shared by several buttons. Upstream
// places its extra entry at the dumps-folder button, after the ordinary rows.
bool is_escape_entry_label(std::string_view label) noexcept;

enum class EntryAnchor { None, Settings, Quit, Escape };

// All rows of the verified ESC loop share a caller. That slot must exclusively
// use the dumps row. If an expected ESC anchor did not verify, generic Settings
// insertion is disabled because it could belong to that same loop.
EntryAnchor select_entry_anchor(std::string_view label, bool game_caller,
    bool quit_slot, bool escape_slot, bool escape_expected, bool escape_verified) noexcept;

// Settings, Quit and the ESC fallback can all be seen in a frame. Once a native
// context is selected, never emit another entry in that frame or another context.
class EntryDeduplicator {
public:
    bool claim(const void* context, std::int32_t frame) noexcept {
        if (!context || frame < 0 || (context_ && context_ != context) ||
            (context_ == context && frame_ == frame)) return false;
        context_ = context;
        frame_ = frame;
        return true;
    }
private:
    const void* context_ = nullptr;
    std::int32_t frame_ = -1;
};

} // namespace dirt_town_tobii::native_ui
