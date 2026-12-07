#pragma once
#include <cstdint>
#include "camera_hook.hpp"

namespace dirt_town_tobii {

enum class MenuTextTone { Normal, Muted, Good, Warning, Error };

// These methods are valid only inside the draw callback on the native UI thread.
// Widgets use Dirt Town's existing fonts, theme and button implementation.
class NativeMenuUi {
public:
    void header(const char* text) const;
    void text(const char* text, MenuTextTone tone = MenuTextTone::Normal) const;
    void spacer(float height = 6.0f) const;
    void separator() const;
    void same_line(float spacing = 8.0f) const;
    bool button(const char* id, const char* label, bool active = false) const;
    bool checkbox(const char* id, const char* label, bool& value) const;
    // Fine +/- controls change by step; coarse controls change by step*10.
    // The value is displayed precisely, rather than claiming an undocumented
    // game slider ABI. Format must be a trusted printf format for one double.
    bool slider(const char* id, const char* label, double& value,
                double minimum, double maximum, double step,
                const char* format = "%.2f") const;
};

using MenuDrawCallback = void (*)(void* context, NativeMenuUi& ui);
using MenuFrameCallback = void (*)(void* context, double now_seconds,
                                  double dt_seconds, bool foreground, bool panel_open);

// Call only after install_camera_hook succeeds. This fixed-RVA adapter selects
// one complete verified profile from native_ui_build(), then validates its
// individual UI signatures. Unknown UI builds leave camera tracking active.
// Installs a native themed panel and a "tobii" button beside main-menu Settings,
// with Quit as a fallback. On build 27184849 the Escape entry uses only the
// verified dumps-folder row; the older build retains its Settings anchor.
// Per-frame and native-context deduplication keeps a single entry.
// It does not replace or mutate Dirt Town's native CAMERA control definitions.
// Failure leaves working camera tracking intact. The context lives until exit.
bool install_native_menu(MenuDrawCallback draw, MenuFrameCallback frame,
                         void* context, CameraLogger logger);
void native_menu_set_open(bool open) noexcept;
bool native_menu_is_open() noexcept;
bool native_menu_ready() noexcept;
// When true, the verified gameplay cursor gate automatically releases the mouse
// while this panel is open and restores normal game handling when it closes.
bool native_menu_cursor_ready() noexcept;

} // namespace dirt_town_tobii
