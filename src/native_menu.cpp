// Native UI ABI, signatures and styling adapted from the MIT-licensed
// DirtTown-ModLoader, commit 49344c4e64e2dc19a3f05d0e90328f35616d67ed.
// See licenses/DirtTown-ModLoader-MIT.txt. No ModLoader runtime is required.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>
#include "native_menu.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>
#ifdef _MSC_VER
#include <intrin.h>
#define DTT_UI_CALLER _ReturnAddress()
#else
#define DTT_UI_CALLER __builtin_return_address(0)
#endif

namespace dirt_town_tobii {
namespace {
struct Vec2 { float x, y; };
static_assert(sizeof(Vec2) == 8);
std::uint64_t packed(Vec2 v) {
    std::uint64_t out = 0;
    std::memcpy(&out, &v, sizeof(out));
    return out;
}
Vec2 unpacked(std::uint64_t v) {
    Vec2 out{};
    std::memcpy(&out, &v, sizeof(out));
    return out;
}
constexpr std::uint32_t color(unsigned r, unsigned g, unsigned b, unsigned a = 255) {
    return r | (g << 8) | (b << 16) | (a << 24);
}

using MenuButton = bool (*)(const char*, int, bool, float, const char*);
using SameLine = void (*)(float, float);
using GetIO = void* (*)();
using SetNextPosition = void (*)(const Vec2*, int, const Vec2*);
using SetNextSize = void (*)(const Vec2*, int);
using Begin = bool (*)(const char*, bool*, int);
using End = void (*)();
using BeginChild = bool (*)(const char*, const Vec2*, int, int);
using FrameBegin = void (*)(void*, int, float, bool, bool);
using FrameEnd = void (*)(void*);
using Theme = int (*)();
using Header = void (*)(const char*, float, const char*, int, float, int);
using CloseButton = bool (*)(const char*);
using MeasureText = std::uint64_t (*)(int, const char*, float);
using DrawText = void (*)(int, std::uint64_t, const char*, float, std::uint32_t);
using GetPointer = void* (*)();
using GetFloat = float (*)();
using GetVec2 = std::uint64_t (*)();
using SetVec2 = void (*)(const Vec2*);
using AddRect = void (*)(void*, const Vec2*, const Vec2*, std::uint32_t, float, int);
using Render = void (*)();
using WindowFlags = std::uint64_t (*)(void*);

struct UiApi {
    MenuButton button{};
    SameLine same_line{};
    GetIO get_io{};
    SetNextPosition next_pos{};
    SetNextSize next_size{};
    Begin begin{};
    End end{};
    BeginChild begin_child{};
    End end_child{};
    FrameBegin frame_begin{};
    FrameEnd frame_end{};
    Theme theme{};
    Header header{};
    CloseButton close{};
    MeasureText measure{};
    DrawText text{};
    GetPointer draw_list{};
    GetFloat font_size{};
    GetVec2 cursor{};
    SetVec2 set_cursor{};
    GetVec2 avail{};
    SetVec2 dummy{};
    AddRect rect{};
};
UiApi api;
Render original_render{};
MenuButton original_button{};
void* render_target{};
void* button_target{};
void* cursor_target{};
WindowFlags original_window_flags{};
const void* quit_return{};
const void* mouse_focus_return{};
const void* primary_io{};
std::uintptr_t game_text_begin = 0;
std::uintptr_t game_text_end = 0;
MenuDrawCallback draw_callback{};
MenuFrameCallback frame_callback{};
void* callback_context{};
CameraLogger log_callback{};
std::atomic<bool> is_ready{false};
std::atomic<bool> is_open{false};
std::atomic<bool> cursor_ready{false};
thread_local bool drawing = false;
thread_local float content_width = 640.0f;
thread_local float current_font_size = 16.0f;
thread_local int current_theme = 0;
std::int32_t last_frame = -1;
double previous_time = 0;
double timer_frequency = 1;
bool callback_error_reported = false;

void log(const char* message) noexcept {
    try { if (log_callback) log_callback(message); } catch (...) {}
}
bool readable(const void* source, void* destination, std::size_t size) {
    SIZE_T read = 0;
    return source && ReadProcessMemory(GetCurrentProcess(), source, destination,
                                      size, &read) && read == size;
}
bool foreground() noexcept {
    DWORD pid = 0;
    GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

// These fixed RVAs/prologues belong to the known native UI profile only.
// install_native_menu must check known_native_ui_profile() before resolving
// them. ReadProcessMemory guards verification; targets must be inside .text.
template<class T, std::size_t N>
bool resolve(T& result, std::uintptr_t base, std::uint32_t text_start,
             std::uint32_t text_size, std::uint32_t rva,
             const std::array<unsigned char, N>& signature) {
    if (rva < text_start || N > text_size || rva - text_start > text_size - N) return false;
    std::array<unsigned char, N> actual{};
    if (!readable(reinterpret_cast<void*>(base + rva), actual.data(), N) ||
        actual != signature) return false;
    result = reinterpret_cast<T>(base + rva);
    return true;
}

bool resolve_api() {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    IMAGE_DOS_HEADER dos{};
    IMAGE_NT_HEADERS64 nt{};
    if (!readable(reinterpret_cast<void*>(base), &dos, sizeof(dos)) ||
        dos.e_magic != IMAGE_DOS_SIGNATURE || dos.e_lfanew < 64 ||
        dos.e_lfanew > 1024 * 1024 ||
        !readable(reinterpret_cast<void*>(base + dos.e_lfanew), &nt, sizeof(nt)) ||
        nt.Signature != IMAGE_NT_SIGNATURE || nt.FileHeader.Machine != IMAGE_FILE_MACHINE_AMD64 ||
        nt.OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
        nt.FileHeader.NumberOfSections == 0 || nt.FileHeader.NumberOfSections > 96 ||
        nt.OptionalHeader.SizeOfImage > 512u * 1024 * 1024) return false;
    const auto table = base + dos.e_lfanew + 24 + nt.FileHeader.SizeOfOptionalHeader;
    std::uint32_t text_start = 0, text_size = 0;
    for (unsigned index = 0; index != nt.FileHeader.NumberOfSections; ++index) {
        IMAGE_SECTION_HEADER section{};
        if (!readable(reinterpret_cast<void*>(table + index * sizeof(section)),
                      &section, sizeof(section))) return false;
        if (std::memcmp(section.Name, ".text\0\0\0", 8) != 0) continue;
        if (!(section.Characteristics & IMAGE_SCN_MEM_EXECUTE) ||
            section.VirtualAddress >= nt.OptionalHeader.SizeOfImage ||
            section.Misc.VirtualSize > nt.OptionalHeader.SizeOfImage - section.VirtualAddress)
            return false;
        text_start = section.VirtualAddress;
        text_size = section.Misc.VirtualSize;
    }
    if (text_size < 64) return false;
    game_text_begin = base + text_start;
    game_text_end = game_text_begin + text_size;

#define UI_RESOLVE(member, rva, ...) \
    if (!resolve(api.member, base, text_start, text_size, rva, \
                 std::to_array<unsigned char>({__VA_ARGS__}))) return false
    UI_RESOLVE(button, 0x01296150, 0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54);
    UI_RESOLVE(same_line, 0x0176E9C0, 0x48,0x8B,0x15,0x21,0x53,0xFB,0x00,0x48);
    UI_RESOLVE(get_io, 0x017659E0, 0x48,0x8B,0x05,0x01,0xE3,0xFB,0x00,0x48,0x83,0xC0,0x30,0xC3);
    UI_RESOLVE(next_pos, 0x01769450, 0x48,0x8B,0x05,0x91,0xA8,0xFB,0x00,0x48,0x8B,0x09);
    UI_RESOLVE(next_size, 0x01769490, 0x48,0x8B,0x05,0x51,0xA8,0xFB,0x00,0x48,0x8B,0x09);
    UI_RESOLVE(begin, 0x01790410, 0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54);
    UI_RESOLVE(end, 0x0179CD30, 0x57,0x56,0x53,0x48,0x83,0xEC,0x30,0x48);
    UI_RESOLVE(begin_child, 0x0179FF50, 0x41,0x54,0x55,0x57,0x56,0x53,0x48,0x83);
    UI_RESOLVE(end_child, 0x0179D1C0, 0x57,0x56,0x53,0x48,0x81,0xEC,0xA0,0x00);
    UI_RESOLVE(frame_begin, 0x012941B0, 0x53,0x48,0x83,0xEC,0x20,0x83,0x05,0x04);
    UI_RESOLVE(frame_end, 0x01295080, 0x48,0x83,0xEC,0x28,0x80,0x39,0x00,0xC6);
    UI_RESOLVE(theme, 0x01292660, 0x8B,0x05,0x5A,0xE2,0x26,0x01,0x85,0xC0);
    UI_RESOLVE(header, 0x0126B890, 0x41,0x56,0x41,0x55,0x41,0x54,0x55,0x57);
    UI_RESOLVE(close, 0x01296BA0, 0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54);
    UI_RESOLVE(measure, 0x0126B5F0, 0x53,0x48,0x83,0xEC,0x50,0x48,0x89,0xD3);
    UI_RESOLVE(text, 0x0126B6E0, 0x41,0x54,0x55,0x57,0x56,0x53,0x48,0x83);
    UI_RESOLVE(draw_list, 0x01769650, 0x48,0x8B,0x05,0x91,0xA6,0xFB,0x00,0x48);
    UI_RESOLVE(font_size, 0x017696B0, 0x48,0x8B,0x05,0x31,0xA6,0xFB,0x00,0xF3);
    UI_RESOLVE(cursor, 0x0176EA90, 0x48,0x8B,0x05,0x51,0x52,0xFB,0x00,0x48);
    UI_RESOLVE(set_cursor, 0x0176EAB0, 0x48,0x8B,0x05,0x31,0x52,0xFB,0x00,0x48);
    UI_RESOLVE(avail, 0x0176F5F0, 0x48,0x8B,0x15,0xF1,0x46,0xFB,0x00,0x48);
    UI_RESOLVE(dummy, 0x017FED90, 0x48,0x83,0xEC,0x38,0x48,0x8B,0x05,0x95);
    UI_RESOLVE(rect, 0x017C8AE0, 0x53,0x48,0x83,0xEC,0x30,0x48,0x89,0xCB);
#undef UI_RESOLVE
    void* quit_call{};
    if (!resolve(quit_call, base, text_start, text_size, 0x0121D94C,
        std::to_array<unsigned char>({0xE8,0xFF,0x87,0x07,0x00,0x84,0xC0,0x74,0x06})))
        return false;
    quit_return = reinterpret_cast<void*>(base + 0x0121D94C + 5);
    button_target = reinterpret_cast<void*>(api.button);

    // Unique ImGui::Render() AOB from ModLoader scanner.cpp. RIP/call relative
    // displacements are wildcards; all fixed opcodes must match exactly once.
    constexpr int render_signature[] = {
        0x41,0x57,0x41,0x56,0x41,0x55,0x41,0x54,0x55,0x57,0x56,0x53,
        0x48,0x81,0xEC,0xB8,0x00,0x00,0x00,
        0x0F,0x11,0xB4,0x24,0xA0,0x00,0x00,0x00,
        0x48,0x8B,0x1D,-1,-1,-1,-1,
        0x8B,0x43,0x04,0x39,0x43,0x08,0x74,0x08,
        0xE8,-1,-1,-1,-1};
    std::vector<unsigned char> text(text_size);
    if (!readable(reinterpret_cast<void*>(base + text_start), text.data(), text.size())) return false;
    unsigned matches = 0;
    for (std::size_t i = 0; i + std::size(render_signature) <= text.size(); ++i) {
        if (text[i] != render_signature[0]) continue;
        bool match = true;
        for (std::size_t j = 1; j != std::size(render_signature); ++j) {
            if (render_signature[j] >= 0 && text[i + j] != render_signature[j]) {
                match = false; break;
            }
        }
        if (match) { render_target = reinterpret_cast<void*>(base + text_start + i); ++matches; }
    }
    if (matches != 1) return false;

    // Optional cursor mode uses exactly the SDK's full-build gameplay gate.
    // Other SDL_GetWindowFlags callers and all controller input remain untouched.
    constexpr int focus_signature[] = {
        0x48,0x8B,0x8C,0x24,0xF8,0xF5,0x04,0x00,0xE8,-1,-1,-1,-1,
        0x48,0xC1,0xE8,0x09,0x48,0x89,0xC3,0x83,0xE3,0x01,0xE9,-1,-1,-1,-1};
    constexpr int grab_signature[] = {
        0x3A,0x9C,0x24,0xA0,0x00,0x00,0x00,0x74,-1,
        0x48,0x8B,0x8C,0x24,0xF8,0xF5,0x04,0x00,0x0F,0xB6,0xD3,
        0xE8,-1,-1,-1,-1,0x88,0x9C,0x24,0xA0,0x00,0x00,0x00};
    const auto unique_offset = [&text](const auto& signature) -> std::size_t {
        std::size_t found = std::numeric_limits<std::size_t>::max();
        for (std::size_t i = 0; i + std::size(signature) <= text.size(); ++i) {
            if (text[i] != signature[0]) continue;
            bool match = true;
            for (std::size_t j = 1; j != std::size(signature); ++j)
                if (signature[j] >= 0 && text[i + j] != signature[j]) { match = false; break; }
            if (match) {
                if (found != std::numeric_limits<std::size_t>::max())
                    return std::numeric_limits<std::size_t>::max();
                found = i;
            }
        }
        return found;
    };
    const auto focus = unique_offset(focus_signature);
    const auto grab = unique_offset(grab_signature);
    if (focus != std::numeric_limits<std::size_t>::max() &&
        grab != std::numeric_limits<std::size_t>::max()) {
        std::int32_t flags_displacement = 0, branch_displacement = 0;
        std::memcpy(&flags_displacement, text.data() + focus + 9, 4);
        std::memcpy(&branch_displacement, text.data() + focus + 24, 4);
        const auto flags_rva = static_cast<std::int64_t>(text_start + focus + 13) + flags_displacement;
        const auto branch_rva = static_cast<std::int64_t>(text_start + focus + 28) + branch_displacement;
        if (flags_rva == 0x0135DDA0 &&
            branch_rva == static_cast<std::int64_t>(text_start + grab) &&
            flags_rva >= text_start && flags_rva < static_cast<std::int64_t>(text_start) + text_size) {
            cursor_target = reinterpret_cast<void*>(base + flags_rva);
            mouse_focus_return = reinterpret_cast<void*>(base + text_start + focus + 13);
        }
    }
    return true;
}

std::uint32_t tone_color(MenuTextTone tone) {
    switch (tone) {
    case MenuTextTone::Muted: return color(96,84,72);
    case MenuTextTone::Good: return color(22,118,60);
    case MenuTextTone::Warning: return color(166,94,10);
    case MenuTextTone::Error: return color(182,34,42);
    default: return color(34,28,22);
    }
}
void text_line(int style, const char* value, std::uint32_t ink) {
    if (!drawing || !value) return;
    const Vec2 pos = unpacked(api.cursor());
    const Vec2 size = unpacked(api.measure(style, value, content_width));
    api.text(style, packed(pos), value, content_width, ink);
    const Vec2 advance{content_width, std::max(12.0f, size.y) + current_font_size * .18f};
    api.dummy(&advance);
}

void draw_panel(float width, float height) {
    const float panel_width = std::min(std::max(440.0f, width * .62f), width - 40.0f);
    const float panel_height = std::max(240.0f, height - 60.0f);
    const Vec2 position{width * .5f, height * .5f}, pivot{.5f,.5f};
    const Vec2 size{panel_width, panel_height};
    api.next_pos(&position, 1, &pivot);
    api.next_size(&size, 1);
    // NoTitleBar | NoResize | NoMove | NoCollapse | NoBackground.
    const bool visible = api.begin("##DirtTownTobii.settings", nullptr, 0xC7);
    struct WindowScope { ~WindowScope() { api.end(); } } window_scope;
    if (!visible) return;
    alignas(16) unsigned char frame_state[256]{};
    current_theme = api.theme();
    api.frame_begin(frame_state, current_theme, 1.0f, false, false);
    struct FrameScope {
        void* state;
        ~FrameScope() { api.frame_end(state); drawing = false; }
    } frame_scope{frame_state};
    drawing = true;
    current_font_size = std::clamp(api.font_size(), 12.0f, 64.0f);
    content_width = std::max(240.0f, unpacked(api.avail()).x - 4.0f);
    const Vec2 start = unpacked(api.cursor());
    api.header("TOBII HEAD TRACKING", content_width, "CAMERA CONTROLS", 0,
               current_font_size * 1.25f, 4);
    const Vec2 after_header = unpacked(api.cursor());
    const Vec2 close_pos{start.x + content_width - current_font_size * 1.35f, start.y};
    api.set_cursor(&close_pos);
    if (api.close("close##DirtTownTobii.close")) is_open.store(false);
    api.set_cursor(&after_header);
    const Vec2 zero{};
    api.dummy(&zero);
    NativeMenuUi ui;
    ui.text(cursor_ready.load() ? "Changes apply immediately. Close this panel to return mouse control to the game."
                               : "Pause with Esc to use the mouse. Changes apply immediately.", MenuTextTone::Muted);
    const Vec2 remaining = unpacked(api.avail());
    const Vec2 child_size{content_width, std::max(80.0f, remaining.y - current_font_size * 1.2f)};
    const bool child_visible = api.begin_child("##DirtTownTobii.settings.scroll", &child_size, 0, 0);
    struct ChildScope { ~ChildScope() { api.end_child(); } } child_scope;
    if (child_visible) {
        content_width = std::max(200.0f, unpacked(api.avail()).x - 4.0f);
        if (draw_callback) draw_callback(callback_context, ui);
    }
}

bool menu_button_detour(const char* label, int style, bool active,
                        float scale, const char* extra) {
    const auto caller = reinterpret_cast<std::uintptr_t>(DTT_UI_CALLER);
    const bool quit = caller == reinterpret_cast<std::uintptr_t>(quit_return);
    // The pinned native UI adapter also identifies the game's Settings button
    // by the exact label "settings". Anchor to that shared native button so the
    // in-session Escape menu has the same entry as the main menu. Restrict this
    // match to callers in the verified UI profile's .text, not other mods or our
    // own controls. No unverified pause-menu RVA is needed.
    const bool settings = caller >= game_text_begin && caller < game_text_end &&
        label && std::strcmp(label, "settings") == 0;
    const bool pressed = original_button(label, style, active, scale, extra);
    if (!is_ready.load(std::memory_order_acquire) || drawing) return pressed;
    if (settings && pressed) is_open.store(false);
    if ((settings || quit) && !pressed) {
        try {
            const auto* io = static_cast<const unsigned char*>(api.get_io());
            std::array<std::int32_t, 4> frame_state{};
            if (!io || (primary_io && primary_io != io) ||
                !readable(io - 0x30 + 4, frame_state.data(), sizeof(frame_state)) ||
                frame_state[0] < 0 || frame_state[1] == frame_state[0] ||
                frame_state[3] == frame_state[0]) return pressed;
            // Settings and Quit can both be drawn in one main-menu frame.
            // Keep Quit as a fallback, while emitting at most one entry in the
            // active native UI context. The frame number advances even paused.
            static thread_local const void* entry_io = nullptr;
            static thread_local std::int32_t entry_frame = -1;
            if (entry_io == io && entry_frame == frame_state[0]) return pressed;
            entry_io = io;
            entry_frame = frame_state[0];
            primary_io = io;
            api.same_line(0.0f, -1.0f);
            if (original_button("tobii##DirtTownTobii.open", style, is_open.load(), scale, nullptr))
                is_open.store(!is_open.load());
        } catch (...) {
            log("Tobii menu entry failed; keyboard access remains available.");
        }
    }
    return pressed;
}

std::uint64_t window_flags_detour(void* window) {
    const bool mouse_gate = DTT_UI_CALLER == mouse_focus_return;
    std::uint64_t flags = original_window_flags(window);
    if (mouse_gate && is_ready.load(std::memory_order_acquire) &&
        is_open.load() && foreground()) {
        // Clear SDL_WINDOW_INPUT_FOCUS only for the game's relative-mouse gate.
        // Dirt Town performs its own SDL mode switch and ImGui NoMouse update.
        flags &= ~(std::uint64_t{1} << 9);
    }
    return flags;
}

void native_render_detour() {
    static thread_local bool in_detour = false;
    if (in_detour || !is_ready.load(std::memory_order_acquire)) {
        original_render();
        return;
    }
    in_detour = true;
    try {
        const auto* io = static_cast<const unsigned char*>(api.get_io());
        Vec2 display{};
        std::array<std::int32_t, 4> frame_state{};
        const bool valid = io && readable(io + 8, &display, sizeof(display)) &&
            readable(io - 0x30 + 4, frame_state.data(), sizeof(frame_state)) &&
            std::isfinite(display.x) && std::isfinite(display.y) &&
            display.x >= 640 && display.y >= 360 && display.x <= 32768 && display.y <= 32768;
        if (valid && (!primary_io || primary_io == io)) {
            if (!primary_io) primary_io = io;
            const auto frame = frame_state[0];
            const auto ended = frame_state[1];
            const auto rendered = frame_state[3];
            if (frame != last_frame && ended != frame && rendered != frame) {
                last_frame = frame;
                LARGE_INTEGER tick{};
                QueryPerformanceCounter(&tick);
                const double now = static_cast<double>(tick.QuadPart) / timer_frequency;
                const double dt = previous_time > 0 ? std::clamp(now - previous_time, .0001, .25) : 1.0 / 60.0;
                previous_time = now;
                if (frame_callback) frame_callback(callback_context, now, dt, foreground(), is_open.load());
                if (is_open.load()) draw_panel(display.x, display.y);
            }
        }
    } catch (const std::exception& error) {
        is_open.store(false);
        // The owner may drive tracking from frame_callback. Mark the adapter
        // unavailable so its render-provider fallback resumes immediately;
        // retaining "ready" here could leave a cached camera pose frozen.
        is_ready.store(false, std::memory_order_release);
        if (!callback_error_reported) {
            log(error.what());
            log("Native controls disabled after a callback error; render-provider tracking fallback is active.");
            callback_error_reported = true;
        }
    } catch (...) {
        is_open.store(false);
        is_ready.store(false, std::memory_order_release);
        if (!callback_error_reported) {
            log("Native controls disabled after a callback error; render-provider tracking fallback is active.");
            callback_error_reported = true;
        }
    }
    in_detour = false;
    // The game's original render always runs exactly once. We deliberately do
    // not catch access violations or pretend an ABI mismatch can be recovered.
    original_render();
}
} // namespace

void NativeMenuUi::header(const char* value) const {
    text_line(2, value, tone_color(MenuTextTone::Normal));
}
void NativeMenuUi::text(const char* value, MenuTextTone tone) const {
    text_line(4, value, tone_color(tone));
}
void NativeMenuUi::spacer(float height) const {
    if (!drawing) return;
    const Vec2 size{content_width, std::max(0.0f, height)};
    api.dummy(&size);
}
void NativeMenuUi::same_line(float spacing) const {
    if (drawing) api.same_line(0, std::max(0.0f, spacing));
}
void NativeMenuUi::separator() const {
    if (!drawing) return;
    const Vec2 cursor = unpacked(api.cursor());
    const Vec2 minimum{cursor.x, cursor.y + 3}, maximum{cursor.x + content_width, cursor.y + 4};
    api.rect(api.draw_list(), &minimum, &maximum, color(142,128,101,150), 0, 0);
    spacer(9);
}
bool NativeMenuUi::button(const char* id, const char* label, bool active) const {
    if (!drawing || !id || !label) return false;
    const auto display = std::string(label) + "##DirtTownTobii." + id;
    const auto call = original_button ? original_button : api.button;
    return call(display.c_str(), current_theme, active, .86f, nullptr);
}
bool NativeMenuUi::checkbox(const char* id, const char* label, bool& value) const {
    if (!label) return false;
    const auto display = std::string(value ? "[x] " : "[ ] ") + label;
    if (button(id, display.c_str(), value)) { value = !value; return true; }
    return false;
}
bool NativeMenuUi::slider(const char* id, const char* label, double& value,
                          double minimum, double maximum, double step, const char* format) const {
    if (!drawing || !id || !label || !format || !std::isfinite(minimum) ||
        !std::isfinite(maximum) || maximum <= minimum || !std::isfinite(step) || step <= 0) return false;
    const double previous = value;
    value = std::isfinite(value) ? std::clamp(value, minimum, maximum) : minimum;
    char value_text[96]{};
    std::snprintf(value_text, sizeof(value_text), format, value);
    const auto heading = std::string(label) + ": " + value_text;
    text(heading.c_str());

    const Vec2 cursor = unpacked(api.cursor());
    const float bar_height = std::max(4.0f, current_font_size * .28f);
    const Vec2 lower{cursor.x + content_width, cursor.y + bar_height};
    api.rect(api.draw_list(), &cursor, &lower, color(207,194,155,210), 2, 0);
    const double fraction = (value - minimum) / (maximum - minimum);
    if (fraction > 0) {
        const Vec2 fill{cursor.x + content_width * static_cast<float>(fraction), lower.y};
        api.rect(api.draw_list(), &cursor, &fill, color(170,75,45,230), 2, 0);
    }
    spacer(bar_height + 4);
    const std::array<double,4> increments{{-step * 10, -step, step, step * 10}};
    for (std::size_t index = 0; index != increments.size(); ++index) {
        if (index) same_line(5);
        char increment_text[64]{};
        std::snprintf(increment_text, sizeof(increment_text), "%+.4g", increments[index]);
        const auto widget_id = std::string(id) + ".step." + std::to_string(index);
        if (button(widget_id.c_str(), increment_text)) {
            value = std::clamp(value + increments[index], minimum, maximum);
            // Avoid accumulating binary roundoff while repeatedly clicking .01.
            const double ticks = std::round((value - minimum) / step);
            if (std::isfinite(ticks)) value = std::clamp(minimum + ticks * step, minimum, maximum);
        }
    }
    spacer(5);
    return value != previous;
}

bool install_native_menu(MenuDrawCallback draw, MenuFrameCallback frame,
                         void* context, CameraLogger logger) {
    if (is_ready.load()) return true;
    log_callback = logger;
    if (!camera_hook_ready()) {
        log("Tobii settings skipped: the native camera functions have not passed verification.");
        return false;
    }
    if (!known_native_ui_profile()) {
        log("Tobii controls panel unavailable: this executable has no verified native UI profile. Camera tracking remains active; edit DirtTownTobii.ini with the game closed.");
        return false;
    }
    bool render_created = false, button_created = false;
    bool render_enabled = false, button_enabled = false;
    try {
        if (!resolve_api()) {
            log("Tobii settings unavailable: native UI signatures did not match; camera tracking is still active.");
            return false;
        }
        LARGE_INTEGER frequency{};
        if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return false;
        timer_frequency = static_cast<double>(frequency.QuadPart);
        draw_callback = draw;
        frame_callback = frame;
        callback_context = context;
        if (MH_CreateHook(render_target, reinterpret_cast<void*>(&native_render_detour),
                          reinterpret_cast<void**>(&original_render)) != MH_OK)
            throw std::runtime_error("Could not create Tobii settings render hook.");
        render_created = true;
        if (MH_CreateHook(button_target, reinterpret_cast<void*>(&menu_button_detour),
                          reinterpret_cast<void**>(&original_button)) != MH_OK)
            throw std::runtime_error("Could not create Tobii main-menu entry hook.");
        button_created = true;
        if (MH_EnableHook(render_target) != MH_OK)
            throw std::runtime_error("Could not enable Tobii settings render hook.");
        render_enabled = true;
        if (MH_EnableHook(button_target) != MH_OK)
            throw std::runtime_error("Could not enable Tobii main-menu entry hook.");
        button_enabled = true;
        if (cursor_target &&
            MH_CreateHook(cursor_target, reinterpret_cast<void*>(&window_flags_detour),
                          reinterpret_cast<void**>(&original_window_flags)) == MH_OK) {
            if (MH_EnableHook(cursor_target) == MH_OK) {
                cursor_ready.store(true);
                log("Tobii panel cursor mode ready; mouse look pauses only while the panel is open.");
            } else {
                MH_RemoveHook(cursor_target);
            }
        }
        if (!cursor_ready.load())
            log("Tobii automatic cursor release unavailable; open Esc/settings before adjusting the panel.");
        is_ready.store(true, std::memory_order_release);
        log("Native Tobii settings ready; Tobii opens beside Settings in the main/Escape menus, with main-menu Quit fallback and configured hotkey.");
        return true;
    } catch (const std::exception& error) {
        log(error.what());
    } catch (...) {
        log("Native Tobii settings initialization failed; camera tracking remains active.");
    }
    is_open.store(false);
    is_ready.store(false, std::memory_order_release);
    // Once a target has been enabled, another thread may still be executing
    // its detour/original trampoline. Disable interception, but retain that
    // trampoline until process exit, just like the camera hook lifecycle.
    if (button_created) {
        if (button_enabled) MH_DisableHook(button_target);
        else MH_RemoveHook(button_target);
    }
    if (render_created) {
        if (render_enabled) MH_DisableHook(render_target);
        else MH_RemoveHook(render_target);
    }
    return false;
}
void native_menu_set_open(bool open) noexcept { is_open.store(open); }
bool native_menu_is_open() noexcept { return is_open.load(); }
bool native_menu_ready() noexcept { return is_ready.load(); }
bool native_menu_cursor_ready() noexcept { return cursor_ready.load(); }
} // namespace dirt_town_tobii
