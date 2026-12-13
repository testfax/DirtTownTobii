#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace dirt_town_tobii {

enum class BindingKind { None, Key, JoystickButton, JoystickPov };
enum BindingModifier : unsigned {
    ModifierShift = 1, ModifierCtrl = 2, ModifierAlt = 4, ModifierWin = 8
};

struct InputBinding {
    BindingKind kind = BindingKind::None;
    unsigned key = 0;          // Windows virtual key; mouse buttons are supported.
    unsigned modifiers = 0;    // Exact Ctrl/Alt/Shift/Win chord for keyboard input.
    std::string device_id;    // DirectInput instance GUID, never a device index.
    unsigned index = 0;        // Zero-based button (0..127) or POV (0..3).
    unsigned direction = 0;    // POV: clockwise eighth-turns, 0 = up, 2 = right.
    bool operator==(const InputBinding&) const = default;
};

// Format: none, key:120:0, joy:{instance-guid}:button:0,
// or joy:{instance-guid}:pov:0:2. Old numeric VK settings (120/121) remain valid.
std::optional<InputBinding> parse_binding(std::string_view text);
std::string serialize_binding(const InputBinding& binding);

struct ControllerState {
    std::string device_id;
    std::string name;          // UTF-8, display only; never used to select a device.
    bool connected = false;   // False if state could not be read this frame.
    unsigned button_count = 0;
    unsigned pov_count = 0;
    std::array<bool, 128> buttons{};
    std::array<int, 4> pov_directions{{-1, -1, -1, -1}};
};

struct InputSnapshot {
    std::array<bool, 256> keys{};
    std::vector<ControllerState> controllers;
};

unsigned pressed_modifiers(const InputSnapshot& snapshot) noexcept;
bool binding_down(const InputBinding& binding, const InputSnapshot& snapshot) noexcept;
std::string binding_display(const InputBinding& binding,
                            const InputSnapshot* snapshot = nullptr);

// Disarms on lost permission/focus and on creation until the button is released.
// Call reset after changing a binding. A held key cannot fire on returning to game.
class BindingEdge {
public:
    bool update(bool down, bool permitted) noexcept;
    void reset() noexcept { was_down_ = false; blocked_until_release_ = true; }
private:
    bool was_down_ = false;
    bool blocked_until_release_ = true;
};

enum class CaptureStatus { Waiting, Captured, Cancelled };
struct CaptureResult {
    CaptureStatus status = CaptureStatus::Waiting;
    InputBinding binding{};
};

// Pure capture state machine, also exercised by the portable tests. Left click
// is reserved for the UI's Bind/Clear/Cancel buttons during interactive capture.
class BindingCapture {
public:
    void begin(const InputSnapshot& snapshot);
    CaptureResult advance(const InputSnapshot& snapshot);
private:
    InputSnapshot previous_{};
};

// Call on one thread (the game's UI-render callback). Keyboard state is observed
// with GetAsyncKeyState; joysticks use background, nonexclusive DirectInput8.
// It never sends input, changes mappings, changes axis ranges, or creates effects.
class InputManager {
public:
    InputManager();
    ~InputManager();
    InputManager(const InputManager&) = delete;
    InputManager& operator=(const InputManager&) = delete;

    // owner_window is a top-level HWND from this process, or nullptr to discover
    // one. Keyboard bindings keep working if joystick initialization is unavailable.
    bool initialize(void* owner_window = nullptr);
    const InputSnapshot& poll(double now_seconds, bool include_joysticks = true);
    const InputSnapshot& snapshot() const noexcept { return snapshot_; }
    const std::string& last_error() const noexcept { return last_error_; }
    bool down(const InputBinding& binding) const noexcept {
        return binding_down(binding, snapshot_);
    }

    void begin_capture();
    void cancel_capture() noexcept;
    bool capturing() const noexcept { return capturing_; }
    // poll() advances capture; consume the result once with this method.
    std::optional<InputBinding> take_captured_binding();

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    InputSnapshot snapshot_{};
    BindingCapture capture_{};
    bool capturing_ = false;
    std::optional<InputBinding> captured_;
    std::string last_error_;
};

} // namespace dirt_town_tobii
