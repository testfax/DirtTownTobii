// Native UI ABI, signatures and styling adapted from the MIT-licensed
// DirtTown-ModLoader, commit 2b103dc8e26f9a209c84fc4f4c4b103bef62deaf.
// See licenses/DirtTown-ModLoader-MIT.txt. No ModLoader runtime is required.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>
#include "native_menu.hpp"
#include "native_ui_profile.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstring>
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
const void* escape_return{};
bool escape_anchor_expected = false;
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

// The exact executable identity selects one complete UI profile. PE checks and
// a ReadProcessMemory snapshot protect validation before any pointer is used.
bool resolve_api(GameBuild build) {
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
    std::vector<unsigned char> text(text_size);
    if (!readable(reinterpret_cast<void*>(base + text_start), text.data(), text.size())) return false;
    const auto verified = native_ui::resolve(build, {text_start, text});
    if (!verified) return false;

    UiApi resolved_api;
#define UI_BIND(member, name) \
    resolved_api.member = reinterpret_cast<decltype(resolved_api.member)>( \
        base + verified->profile->function(native_ui::Function::name).rva)
    UI_BIND(button, Button);
    UI_BIND(same_line, SameLine);
    UI_BIND(get_io, GetIO);
    UI_BIND(next_pos, NextPosition);
    UI_BIND(next_size, NextSize);
    UI_BIND(begin, Begin);
    UI_BIND(end, End);
    UI_BIND(begin_child, BeginChild);
    UI_BIND(end_child, EndChild);
    UI_BIND(frame_begin, FrameBegin);
    UI_BIND(frame_end, FrameEnd);
    UI_BIND(theme, Theme);
    UI_BIND(header, Header);
    UI_BIND(close, Close);
    UI_BIND(measure, Measure);
    UI_BIND(text, Text);
    UI_BIND(draw_list, DrawList);
    UI_BIND(font_size, FontSize);
    UI_BIND(cursor, Cursor);
    UI_BIND(set_cursor, SetCursor);
    UI_BIND(avail, Available);
    UI_BIND(dummy, Dummy);
    UI_BIND(rect, Rectangle);
#undef UI_BIND
    api = resolved_api;
    button_target = reinterpret_cast<void*>(api.button);
    render_target = reinterpret_cast<void*>(base + verified->render_rva);
    quit_return = reinterpret_cast<void*>(base + verified->quit_return_rva);
    escape_return = verified->escape_return_rva
        ? reinterpret_cast<void*>(base + verified->escape_return_rva) : nullptr;
    escape_anchor_expected = verified->profile->escape_call.rva != 0;
    cursor_target = verified->window_flags_rva
        ? reinterpret_cast<void*>(base + verified->window_flags_rva) : nullptr;
    mouse_focus_return = verified->mouse_focus_return_rva
        ? reinterpret_cast<void*>(base + verified->mouse_focus_return_rva) : nullptr;
    game_text_begin = base + text_start;
    game_text_end = game_text_begin + text_size;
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
    const bool game_caller = caller >= game_text_begin && caller < game_text_end;
    // Settings clicks still close our panel. Insertion is separate: the native
    // ESC loop places later rows explicitly, so only its dumps row may append.
    const bool settings = game_caller &&
        label && (std::strcmp(label, "settings") == 0 || std::strcmp(label, "Settings") == 0);
    const bool escape_slot = escape_return && caller == reinterpret_cast<std::uintptr_t>(escape_return);
    const bool pressed = original_button(label, style, active, scale, extra);
    if (!is_ready.load(std::memory_order_acquire) || drawing) return pressed;
    if (settings && pressed) is_open.store(false);
    const auto anchor = native_ui::select_entry_anchor(label ? label : "", game_caller,
        quit, escape_slot, escape_anchor_expected, escape_return != nullptr);
    if (anchor != native_ui::EntryAnchor::None && !pressed) {
        try {
            const auto* io = static_cast<const unsigned char*>(api.get_io());
            std::array<std::int32_t, 4> frame_state{};
            if (!io || (primary_io && primary_io != io) ||
                !readable(io - 0x30 + 4, frame_state.data(), sizeof(frame_state)) ||
                frame_state[0] < 0 || frame_state[1] == frame_state[0] ||
                frame_state[3] == frame_state[0]) return pressed;
            // Several anchors can be drawn in one frame. Emit one entry in
            // the selected native context, including while the game is paused.
            static thread_local native_ui::EntryDeduplicator entries;
            if (!entries.claim(io, frame_state[0])) return pressed;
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
    const GameBuild build = native_ui_build();
    if (!native_ui::profile_for(build)) {
        log("Tobii controls panel unavailable: this executable has no verified native UI profile. Camera tracking remains active; edit DirtTownTobii.ini with the game closed.");
        return false;
    }
    bool render_created = false, button_created = false;
    bool render_enabled = false, button_enabled = false;
    try {
        if (!resolve_api(build)) {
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
        char ready_message[256]{};
        std::snprintf(ready_message, sizeof(ready_message),
            "Native Tobii settings ready for Steam build %s; Settings/ Quit menu anchors%s and configured hotkey are available.",
            game_build_name(build), escape_return ? ", verified Escape fallback" : "");
        log(ready_message);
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
