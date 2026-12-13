// Native UI ABI, signatures and styling adapted from the MIT-licensed
// DirtTown-ModLoader, commit 2b103dc8e26f9a209c84fc4f4c4b103bef62deaf.
// See licenses/DirtTown-ModLoader-MIT.txt. The loader SDK is under third_party/modloader.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <MinHook.h>
#include "native_menu.hpp"
#include <modloader.h>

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
using General = void (*)(const void*);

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
General original_general{};
void* render_target{};
void* general_target{};
const void* general_return{};
const MLApi* loader{};
const void* primary_io{};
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

void bind_api(const UiAddresses& addresses) {
    const auto base = reinterpret_cast<std::uintptr_t>(GetModuleHandleW(nullptr));
    UiApi resolved_api;
#define UI_BIND(member, name) \
    resolved_api.member = reinterpret_cast<decltype(resolved_api.member)>( \
        base + addresses[Ui::name])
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
    render_target = reinterpret_cast<void*>(base+addresses[Ui::Render]);
    general_target = reinterpret_cast<void*>(base+addresses[Ui::General]);
    general_return = reinterpret_cast<void*>(base+addresses.general_call+5);
}

void sync_cursor() {
    static bool released=false;
    bool want=is_ready.load(std::memory_order_acquire) && is_open.load() && foreground();
    if (cursor_ready.load() && released!=want) {
        loader->FreeMouse("DirtTownTobii",want ? 1 : 0);
        released=want;
    }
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

// The only insertion point is the verified GENERAL heading in Settings.
// Work in native font units. Leave the game's other menu rows untouched.
void general_detour(const void* title) {
    const auto caller = DTT_UI_CALLER;
    original_general(title);
    // HookCall already identifies the Settings site, even through another
    // mod. Only the general function hook needs the return-address filter.
    if (!is_ready.load(std::memory_order_acquire) || (general_return && caller!=general_return) || drawing) return;
    const auto* io=static_cast<const unsigned char*>(api.get_io());
    std::array<std::int32_t,4> state{};
    if (!io || !readable(io-0x30+4,state.data(),sizeof(state)) || state[0]<0 ||
        state[1]==state[0] || state[3]==state[0]) return;
    static thread_local int32_t previous=-1;
    if (primary_io!=io) {
        primary_io=io;
        previous=last_frame=-1;
    }
    if (previous==state[0]) return;
    previous=state[0];
    const float font=api.font_size();
    const float width=unpacked(api.avail()).x;
    auto start=unpacked(api.cursor());
    if (!(font>=6 && font<=140 && width>font*4 && width<32768 &&
          std::abs(start.x)<65536 && std::abs(start.y)<65536)) return;
    start.y+=font*.72f;
    api.set_cursor(&start);
    constexpr char label[]="Tobii Eye Tracker 5 and 6";
    api.text(2,packed(start),label,width,color(34,28,22));
    const float left=start.x+unpacked(api.measure(2,label,width)).x+font*.30f;
    const float right=start.x+width-font*3.12f;
    if (auto* draw=api.draw_list(); draw && left>=start.x) {
        for (float x=left; x<right; x+=font*.255f) {
            const Vec2 low{x,start.y+font*.49f}, high{x+font*.06f,low.y+font*.06f};
            api.rect(draw,&low,&high,color(115,105,85,150),0,0);
        }
    }
    const Vec2 edit{start.x+width-font*2.70f,start.y};
    api.set_cursor(&edit);
    if (api.button("edit##DirtTownTobii.settings",api.theme(),is_open.load(),.86f,nullptr))
        is_open.store(!is_open.load());
    const Vec2 after{start.x,std::max(unpacked(api.cursor()).y,start.y+font*1.88f)};
    api.set_cursor(&after);
    static bool reported = false;
    if (!reported) { reported = true; log("Tobii Settings row drawn under General."); }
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
    sync_cursor();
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
    return api.button(display.c_str(), current_theme, active, .86f, nullptr);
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
    const auto& verified = native_ui_addresses();
    if (!verified.general_call) return false;
    const auto init = MH_Initialize();
    if (init != MH_OK && init != MH_ERROR_ALREADY_INITIALIZED) {
        log("Tobii Settings unavailable. MinHook initialization failed.");
        return false;
    }
    bind_api(verified);
    loader=MLBind();
    LARGE_INTEGER frequency{};
    if (!QueryPerformanceFrequency(&frequency) || frequency.QuadPart <= 0) return false;
    timer_frequency = static_cast<double>(frequency.QuadPart);
    draw_callback = draw;
    frame_callback = frame;
    callback_context = context;
    if (MH_CreateHook(render_target,reinterpret_cast<void*>(&native_render_detour),
                      reinterpret_cast<void**>(&original_render)) != MH_OK) return false;
    if (MH_EnableHook(render_target)!=MH_OK) {
        MH_RemoveHook(render_target);
        return false;
    }
    bool attached=false;
    if (loader && loader->version>=2 && loader->HookCall) {
        attached=loader->HookCall("DirtTownTobii",verified.general_call,verified[Ui::General],
            reinterpret_cast<void*>(&general_detour),reinterpret_cast<void**>(&original_general))!=0;
        if (attached) general_return=nullptr;
    } else if (MH_CreateHook(general_target,reinterpret_cast<void*>(&general_detour),
                             reinterpret_cast<void**>(&original_general))==MH_OK) {
        attached=MH_EnableHook(general_target)==MH_OK;
        if (!attached) MH_RemoveHook(general_target);
    }
    if (!attached) {
        MH_DisableHook(render_target);
        log("Settings header unavailable.");
        return false;
    }
    cursor_ready.store(loader && loader->FreeMouse);
    is_ready.store(true, std::memory_order_release);
    log("Native Tobii Settings row and controls panel ready.");
    return true;
}
void native_menu_set_open(bool open) noexcept { is_open.store(open && is_ready.load()); }
bool native_menu_is_open() noexcept { return is_open.load(); }
bool native_menu_ready() noexcept { return is_ready.load(); }
bool native_menu_cursor_ready() noexcept { return cursor_ready.load(); }
} // namespace dirt_town_tobii
