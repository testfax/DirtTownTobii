#pragma once
#include "hotkeys.hpp"
#include <functional>

namespace dirt_town_tobii {

struct ControllerReadResult {
    std::vector<ControllerState> controllers;
    std::string error;
};

// DirectInput is owned entirely by a worker. The UI only loads a completed
// immutable snapshot and reads keyboard state; it never waits for a driver call.
// As with the camera hook, the containing DLL must remain loaded until exit.
class AsyncInputManager {
public:
    // Optional callbacks provide a portable slow-driver test seam. Production
    // uses DirectInput, GetAsyncKeyState and QueryPerformanceCounter by default.
    using ControllerReader = std::function<ControllerReadResult(double)>;
    using KeyboardReader = std::function<void(std::array<bool, 256>&)>;
    using Clock = std::function<double()>;
    explicit AsyncInputManager(ControllerReader reader = {}, KeyboardReader keyboard = {}, Clock clock = {});
    ~AsyncInputManager();
    AsyncInputManager(const AsyncInputManager&) = delete;
    AsyncInputManager& operator=(const AsyncInputManager&) = delete;

    // Starts the worker only. Window discovery, initialization and enumeration
    // happen there on first demand, not during this UI-thread call.
    bool initialize(void* owner_window = nullptr);
    const InputSnapshot& poll(double now_seconds, bool include_joysticks = true);
    const InputSnapshot& snapshot() const noexcept { return snapshot_; }
    const std::string& last_error() const noexcept { return last_error_; }
    bool down(const InputBinding& binding) const noexcept { return binding_down(binding, snapshot_); }
    void begin_capture();
    void cancel_capture() noexcept;
    bool capturing() const noexcept { return capturing_; }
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
