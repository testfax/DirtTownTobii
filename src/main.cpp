#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include "app_settings.hpp"
#include "async_input.hpp"
#include "async_log.hpp"
#include "camera_hook.hpp"
#include "native_menu.hpp"
#include "steam_build.hpp"
#include "tracking_clock.hpp"
#include "tracking_camera.hpp"
#include "tracking_input.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <mutex>
#include <string>

namespace {
using namespace dirt_town_tobii;
HMODULE g_module = nullptr;
std::wstring g_directory;

std::wstring module_directory() {
    std::wstring buffer(32768, L'\0');
    const DWORD length = GetModuleFileNameW(g_module, buffer.data(), static_cast<DWORD>(buffer.size()));
    if (!length || length >= buffer.size()) return {};
    buffer.resize(length);
    const auto slash = buffer.find_last_of(L"\\/");
    return slash == std::wstring::npos ? std::wstring{} : buffer.substr(0, slash + 1);
}

void log_message(const char* message) {
    async_log(message);
}

void log_game_build() noexcept {
    try {
        std::wstring executable(32768, L'\0');
        const DWORD length = GetModuleFileNameW(nullptr, executable.data(),
                                               static_cast<DWORD>(executable.size()));
        if (!length || length >= executable.size()) {
            log_message("Game build: unknown");
            return;
        }
        executable.resize(length);
        const auto build = steam_build_number(std::filesystem::path(executable));
        log_message(("Game build: " + build).c_str());
    } catch (...) {
        log_message("Game build: unknown");
    }
}

AppSettings load_settings(bool& defaults_updated) {
    defaults_updated = false;
    std::ifstream file(std::filesystem::path(g_directory + L"DirtTownTobii.ini"), std::ios::binary);
    if (!file) return {};
    file.seekg(0, std::ios::end);
    const auto size = file.tellg();
    if (size < 0 || size > 1024 * 1024) { log_message("Settings file too large; using defaults."); return {}; }
    file.seekg(0, std::ios::beg);
    const std::string text{std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>()};
    std::vector<std::string> warnings;
    auto result = parse_settings(text, &warnings);
    for (const auto& warning : warnings) log_message(warning.c_str());
    defaults_updated = migrate_requested_defaults(result);
    return result;
}

bool save_settings(const AppSettings& settings, DWORD& error, bool backup_defaults) {
    const auto path = g_directory + L"DirtTownTobii.ini";
    const auto temporary = path + L".tmp." + std::to_wstring(GetCurrentProcessId());
    const auto text = serialize_settings(settings);
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
                              FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) { error = GetLastError(); return false; }
    DWORD written = 0;
    bool success = WriteFile(file, text.data(), static_cast<DWORD>(text.size()), &written, nullptr) != 0;
    error = success ? ERROR_SUCCESS : GetLastError();
    if (success && written != text.size()) { success = false; error = ERROR_WRITE_FAULT; }
    if (success && !FlushFileBuffers(file)) { success = false; error = GetLastError(); }
    CloseHandle(file);
    if (success && backup_defaults &&
        !CopyFileW(path.c_str(), (path + L".pre-0.2.2.bak").c_str(), TRUE)) {
        const DWORD backup_error = GetLastError();
        if (backup_error != ERROR_FILE_EXISTS && backup_error != ERROR_ALREADY_EXISTS) {
            success = false; error = backup_error;
        }
    }
    if (success) {
        // Preserve the user's pre-panel settings once; never replace the backup.
        CopyFileW(path.c_str(), (path + L".pre-ui.bak").c_str(), TRUE);
        success = MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
        if (!success) error = GetLastError();
    }
    if (!success) DeleteFileW(temporary.c_str());
    return success;
}

struct Runtime {
    AppSettings settings;
    TrackingReceiver tracker;
    CabCenter cab;
    TrackingClock clock;
    std::mutex mutex;
    AsyncInputManager input;
    std::array<BindingEdge, kActionCount> edges;
    std::array<BindingEdge, kActionCount> fallback_edges;
    bool ui_driver_active = false;
    bool hold_active = false;
    bool receiving_last = false;
    TrackingSource source_last = TrackingSource::None;
    bool applied_reported = false;
    bool roll_applied_reported = false;
    bool foreground_last = true;
    bool advanced_open = false;
    double previous_status_time = 0;
    double frame_time = 0;
    TrackingOutput output;
    int capture_action = -1;
    double capture_started = 0;
    std::string binding_message;
    HANDLE save_event = nullptr;
    HANDLE controls_ready_event = nullptr;
    std::uint64_t revision = 0;
    std::uint64_t saved_revision = 0;
    std::string save_message = "Settings loaded. Changes apply immediately and save automatically.";
    bool save_failed = false;
    bool defaults_backup_pending = false;
};

void changed(Runtime& runtime) {
    runtime.cab.set_tracking(runtime.settings.enabled || runtime.hold_active);
    runtime.tracker.set_settings(runtime.settings.tracking);
    ++runtime.revision;
    runtime.save_message = "Saving settings...";
    runtime.save_failed = false;
    if (runtime.save_event) SetEvent(runtime.save_event);
    else { runtime.save_message = "Changes are active, but the settings writer is unavailable."; runtime.save_failed = true; }
}

DWORD WINAPI settings_writer(void* argument) {
    auto& runtime = *static_cast<Runtime*>(argument);
    for (;;) {
        if (WaitForSingleObject(runtime.save_event, INFINITE) != WAIT_OBJECT_0) return 1;
        // Debounce repeated button clicks. Disk I/O never runs in a render hook.
        while (WaitForSingleObject(runtime.save_event, 350) == WAIT_OBJECT_0) {}
        try {
            AppSettings snapshot;
            std::uint64_t revision = 0;
            bool backup_defaults = false;
            {
                std::lock_guard<std::mutex> guard(runtime.mutex);
                snapshot = runtime.settings; revision = runtime.revision;
                backup_defaults = runtime.defaults_backup_pending;
            }
            DWORD error = 0;
            const bool saved = save_settings(snapshot, error, backup_defaults);
            {
                std::lock_guard<std::mutex> guard(runtime.mutex);
                if (saved) {
                    runtime.saved_revision = revision;
                    runtime.defaults_backup_pending = false;
                }
                if (revision == runtime.revision) {
                    runtime.save_failed = !saved;
                    runtime.save_message = saved ? "Saved. All changes are active." :
                        "Changes are active, but saving failed (Windows error " + std::to_string(error) + ").";
                }
            }
            if (!saved) log_message(("Settings save failed: Windows error " + std::to_string(error)).c_str());
        } catch (...) {
            std::lock_guard<std::mutex> guard(runtime.mutex);
            runtime.save_failed = true;
            runtime.save_message = "Changes are active, but saving failed. Use Retry save.";
        }
    }
}

bool foreground_is_game() {
    DWORD pid = 0; GetWindowThreadProcessId(GetForegroundWindow(), &pid);
    return pid == GetCurrentProcessId();
}

void update_tracking(Runtime& runtime, double now, double /*callback_dt*/, bool foreground) {
    const auto step = runtime.clock.advance(now);
    if (!step.should_step) return;
    if (foreground && !runtime.foreground_last && runtime.settings.recenter_on_focus) runtime.tracker.recenter();
    runtime.foreground_last = foreground;
    runtime.output = tick_cab_tracking(runtime.tracker, runtime.cab,
        runtime.settings.enabled || runtime.hold_active, foreground, step.now_seconds, step.dt_seconds);
    const auto source = runtime.tracker.active_source();
    if ((runtime.output.receiving != runtime.receiving_last || source != runtime.source_last) &&
        now - runtime.previous_status_time >= 1.0) {
        if (runtime.output.receiving)
            log_message(source == TrackingSource::FreeTrack ?
                "Receiving tracking poses from FreeTrack shared memory." :
                "Receiving tracking poses over localhost UDP.");
        else log_message("Tracking data stopped; easing back to the game camera.");
        runtime.receiving_last = runtime.output.receiving;
        runtime.source_last = source;
        runtime.previous_status_time = now;
    }
    if (!runtime.applied_reported && camera_frames_applied() > 0) {
        log_message("Camera override has been applied to a first-person vehicle render.");
        runtime.applied_reported = true;
    }
    if (!runtime.roll_applied_reported && camera_roll_projections_applied() > 0 &&
        camera_roll_views_applied() > 0) {
        log_message("Head roll has reached both the desktop camera projection and its primary view uniforms.");
        runtime.roll_applied_reported = true;
    }
}

void toggle_tracking(Runtime& runtime) {
    runtime.settings.enabled = !runtime.settings.enabled;
    changed(runtime);
    log_message(runtime.settings.enabled ? "Tracking enabled." : "Tracking disabled; returning to the game camera.");
}

bool joystick_bindings_needed(const Runtime& runtime) {
    return std::any_of(runtime.settings.bindings.begin(), runtime.settings.bindings.end(),
        [](const InputBinding& binding) {
            return binding.kind == BindingKind::JoystickButton || binding.kind == BindingKind::JoystickPov;
        });
}

CameraOffset provide_camera(void* context, double now, double dt) noexcept {
    try {
        auto& runtime = *static_cast<Runtime*>(context);
        std::lock_guard<std::mutex> guard(runtime.mutex);
        const bool foreground = foreground_is_game();
        if (!native_menu_ready() || now - runtime.frame_time > .25) {
            // The optional UI may be unavailable on a newer game build. Poll
            // keyboard state and the latest completed controller-worker packet;
            // this never calls a controller driver or waits for its result.
            if (runtime.ui_driver_active) {
                runtime.ui_driver_active = false;
                runtime.hold_active = false;
                for (auto& edge : runtime.edges) edge.reset();
                for (auto& edge : runtime.fallback_edges) edge.reset();
                runtime.input.cancel_capture();
                if (runtime.capture_action >= 0) {
                    runtime.capture_action = -1;
                    runtime.binding_message = "Binding cancelled; controls panel unavailable.";
                }
            }
            const auto& snapshot = runtime.input.poll(now, joystick_bindings_needed(runtime));
            if (runtime.fallback_edges[0].update(binding_down(runtime.settings.bindings[0], snapshot), foreground))
                toggle_tracking(runtime);
            if (runtime.fallback_edges[1].update(binding_down(runtime.settings.bindings[1], snapshot), foreground))
                runtime.tracker.recenter();
            const bool hold_down = binding_down(runtime.settings.bindings[2], snapshot);
            const bool hold_pressed = runtime.fallback_edges[2].update(hold_down, foreground);
            runtime.hold_active = foreground && hold_down && (runtime.hold_active || hold_pressed);
        }
        // Never hold a camera pose waiting for an ImGui frame. The shared clock
        // accounts each real interval once if UI and renderer both update it.
        update_tracking(runtime, now, dt, foreground);
        return camera_offset_from_tracking(runtime.output, runtime.settings.cab_gyro);
    } catch (...) { return {}; }
}

void menu_frame(void* context, double now, double dt, bool foreground, bool panel_open) {
    auto& runtime = *static_cast<Runtime*>(context);
    std::lock_guard<std::mutex> guard(runtime.mutex);
    runtime.frame_time = now;
    if (!runtime.ui_driver_active) {
        runtime.ui_driver_active = true;
        runtime.hold_active = false;
        for (auto& edge : runtime.edges) edge.reset();
    }
    const bool joysticks_needed = panel_open || runtime.input.capturing() || joystick_bindings_needed(runtime);
    const bool was_capturing = runtime.input.capturing();
    runtime.input.poll(now, joysticks_needed);
    const bool capture_consumed = was_capturing;
    if ((!foreground || !panel_open) && runtime.capture_action >= 0) {
        runtime.input.cancel_capture(); runtime.capture_action = -1;
        runtime.binding_message = "Binding cancelled.";
    }
    if (runtime.capture_action >= 0) {
        if (const auto captured = runtime.input.take_captured_binding()) {
            bool duplicate = false;
            for (unsigned i = 0; i < kActionCount; ++i)
                if (static_cast<int>(i) != runtime.capture_action && runtime.settings.bindings[i] == *captured) {
                    runtime.binding_message = std::string("Already assigned to ") + action_name(i) + ". Choose a different control.";
                    duplicate = true; break;
                }
            if (!duplicate) {
                runtime.settings.bindings[static_cast<unsigned>(runtime.capture_action)] = *captured;
                runtime.binding_message = "Bound to " + binding_display(*captured, &runtime.input.snapshot()) + ".";
                changed(runtime);
            }
            runtime.capture_action = -1;
            for (auto& edge : runtime.edges) edge.reset();
        } else if (!runtime.input.capturing()) {
            runtime.capture_action = -1; runtime.binding_message = "Binding cancelled.";
        } else if (now - runtime.capture_started > 15) {
            runtime.input.cancel_capture(); runtime.capture_action = -1;
            runtime.binding_message = "Binding timed out. Click Bind to try again.";
        }
    }
    const bool permitted = foreground && !runtime.input.capturing() && !capture_consumed;
    std::array<bool, kActionCount> pressed{};
    for (unsigned i = 0; i < kActionCount; ++i)
        pressed[i] = runtime.edges[i].update(runtime.input.down(runtime.settings.bindings[i]), permitted);
    if (pressed[0]) toggle_tracking(runtime);
    if (pressed[1]) { runtime.tracker.recenter(); log_message("Recenter requested."); }
    runtime.hold_active = permitted && runtime.input.down(runtime.settings.bindings[2]) &&
        (runtime.hold_active || pressed[2]);
    if (pressed[3]) native_menu_set_open(!native_menu_is_open());
    update_tracking(runtime, now, dt, foreground);
}

void menu_draw(void* context, NativeMenuUi& ui) {
    auto& runtime = *static_cast<Runtime*>(context);
    std::lock_guard<std::mutex> guard(runtime.mutex);
    auto& settings = runtime.settings;
    auto& tracking = settings.tracking;
    bool modified = false;
    ui.text("Head tracking controls", MenuTextTone::Muted);
    if (!camera_hook_ready())
        ui.text("Camera tracking unavailable. You can still edit your settings.", MenuTextTone::Warning);
    else if (!cab_center_ready())
        ui.text("Forward cab reset unavailable. Check mod.toml and the Tobii log.", MenuTextTone::Warning);
    const auto source = runtime.tracker.active_source();
    ui.text(runtime.output.receiving ?
        (source == TrackingSource::FreeTrack ? "Tracking source: FreeTrack" : "Tracking source: UDP") :
        "Waiting for OpenTrack: UDP or FreeTrack", runtime.output.receiving ? MenuTextTone::Good : MenuTextTone::Warning);
    if (!runtime.output.receiving) {
        if (!runtime.tracker.udp_running() && !runtime.tracker.udp_error().empty())
            ui.text(runtime.tracker.udp_error().c_str(), MenuTextTone::Warning);
        if (!runtime.tracker.freetrack_error().empty())
            ui.text(runtime.tracker.freetrack_error().c_str(), MenuTextTone::Warning);
    }
    char pose[160];
    std::snprintf(pose, sizeof(pose), "Camera offset   yaw %.1f deg   pitch %.1f deg   roll %.1f deg",
                  runtime.output.offset.yaw_deg, runtime.output.offset.pitch_deg, runtime.output.offset.roll_deg);
    ui.text(pose, MenuTextTone::Muted);
    modified |= ui.checkbox("tracking_enabled", "Head Tracking - Enabled", settings.enabled);
    if (cab_gyro_ready())
        modified |= ui.checkbox("cab_gyro", "Lock camera to horizon", settings.cab_gyro);
    else if (camera_hook_ready())
        ui.text("Lock camera to horizon is unavailable for this build.", MenuTextTone::Warning);
    if (ui.button("recenter_now", "Re-center now")) runtime.tracker.recenter();
    ui.same_line();
    if (ui.button("steady_view", "Steady view preset")) {
        apply_steady_view_preset(settings);
        runtime.tracker.recenter();
        modified = true;
    }
    if (cab_center_ready())
        ui.text("Entering first person centers your head and restores the vehicle's forward view.", MenuTextTone::Muted);
    ui.text("Steady view reduces sensitivity and jitter; leaning and auto-centering turn off.", MenuTextTone::Muted);
    ui.spacer();
    ui.header("Tobii sensitivity");
    ui.text("Use the smaller increments for fine changes.", MenuTextTone::Muted);
    double yaw = std::abs(tracking.gains[3]);
    double pitch = std::abs(tracking.gains[4]);
    double roll = std::abs(tracking.gains[5]);
    if (ui.slider("head_yaw", "Head Sensitivity Yaw", yaw, 0, 10, .05, "%.2f x")) {
        tracking.gains[3] = std::copysign(yaw, tracking.gains[3]); modified = true;
    }
    if (ui.slider("head_pitch", "Head Sensitivity Pitch", pitch, 0, 10, .05, "%.2f x")) {
        tracking.gains[4] = std::copysign(pitch, tracking.gains[4]); modified = true;
    }
    if (ui.slider("head_roll", "Head Sensitivity Roll", roll, 0, 10, .05, "%.2f x")) {
        tracking.gains[5] = std::copysign(roll, tracking.gains[5]); modified = true;
    }
    modified |= ui.slider("center_stabilization", "Center Stabilization", tracking.rotation_deadzone_deg, 0, 10, .05, "%.2f deg");
    modified |= ui.slider("jitter_reduction", "Jitter reduction at all viewing angles", tracking.jitter_reduction_degrees, 0, 3, .05, "%.2f deg");
    modified |= ui.checkbox("auto_center", "Auto Center Enabled", tracking.auto_center_enabled);
    if (tracking.auto_center_enabled) {
        ui.text("Slowly adapts small resting shifts near center after 1.5 seconds.", MenuTextTone::Muted);
        ui.text("Cab entry and manual resets work even with Auto Center off.", MenuTextTone::Muted);
    }
    ui.spacer();
    ui.header("Position");
    modified |= ui.checkbox("lean", "Use Position Offsets in Cockpits", tracking.translation_enabled);
    if (!tracking.translation_enabled) ui.text("Enable position offsets to apply the position controls below.", MenuTextTone::Muted);
    modified |= ui.slider("position_scale", "Position - Input Scale", tracking.position_input_scale, 0, 10, .05, "%.2f x");
    modified |= ui.slider("zone_lr", "Dead Zone Left / Right", tracking.translation_deadzones_cm[0], 0, 10, .05, "%.2f cm");
    modified |= ui.slider("zone_fb", "Dead Zone Forward / Back", tracking.translation_deadzones_cm[2], 0, 10, .05, "%.2f cm");
    modified |= ui.slider("zone_ud", "Dead Zone Up / Down", tracking.translation_deadzones_cm[1], 0, 10, .05, "%.2f cm");
    ui.spacer();
    ui.header("Key bindings");
    ui.text("Click Bind, release held controls, then press a key or stick button/hat.", MenuTextTone::Muted);
    ui.text("Ctrl / Alt / Shift combinations are supported. Esc cancels capture.", MenuTextTone::Muted);
    for (unsigned i = 0; i < kActionCount; ++i) {
        ui.text(action_name(i));
        const auto label = binding_display(settings.bindings[i], &runtime.input.snapshot());
        ui.text(label.c_str(), MenuTextTone::Muted);
        const auto bind_id = "bind_" + std::to_string(i);
        const auto clear_id = "clear_" + std::to_string(i);
        const bool capturing_this = runtime.capture_action == static_cast<int>(i);
        if (ui.button(bind_id.c_str(), capturing_this ? "Waiting for input..." : "Bind", capturing_this)) {
            runtime.input.begin_capture(); runtime.capture_action = static_cast<int>(i);
            runtime.capture_started = runtime.frame_time;
            runtime.binding_message = "Waiting for a new key or controller press...";
        }
        ui.same_line();
        if (ui.button(clear_id.c_str(), "Clear")) {
            settings.bindings[i] = {}; runtime.edges[i].reset(); modified = true;
            if (capturing_this) { runtime.input.cancel_capture(); runtime.capture_action = -1; }
        }
        ui.spacer(3);
    }
    if (runtime.capture_action >= 0 && ui.button("cancel_capture", "Cancel binding")) {
        runtime.input.cancel_capture(); runtime.capture_action = -1;
        runtime.binding_message = "Binding cancelled.";
    }
    if (!runtime.binding_message.empty()) ui.text(runtime.binding_message.c_str(), MenuTextTone::Muted);
    if (!runtime.input.last_error().empty()) ui.text(runtime.input.last_error().c_str(), MenuTextTone::Warning);
    ui.text("Hold enables tracking temporarily when its toggle is off.", MenuTextTone::Muted);
    ui.text("Existing game bindings stay assigned; use the pause menu when binding.", MenuTextTone::Muted);
    ui.spacer();
    if (ui.button("advanced", runtime.advanced_open ? "Hide advanced controls" : "Show advanced controls", runtime.advanced_open))
        runtime.advanced_open = !runtime.advanced_open;
    if (runtime.advanced_open) {
        bool invert_yaw = std::signbit(tracking.gains[3]);
        bool invert_pitch = std::signbit(tracking.gains[4]);
        bool invert_roll = std::signbit(tracking.gains[5]);
        if (ui.checkbox("invert_yaw", "Invert yaw", invert_yaw)) { tracking.gains[3] = std::copysign(std::abs(tracking.gains[3]), invert_yaw ? -1.0 : 1.0); modified = true; }
        if (ui.checkbox("invert_pitch", "Invert pitch", invert_pitch)) { tracking.gains[4] = std::copysign(std::abs(tracking.gains[4]), invert_pitch ? -1.0 : 1.0); modified = true; }
        if (ui.checkbox("invert_roll", "Invert roll", invert_roll)) { tracking.gains[5] = std::copysign(std::abs(tracking.gains[5]), invert_roll ? -1.0 : 1.0); modified = true; }
        modified |= ui.slider("yaw_limit", "Yaw limit", tracking.max_yaw_deg, 0, 170, 1, "%.0f deg");
        modified |= ui.slider("pitch_limit", "Pitch limit", tracking.max_pitch_deg, 0, 89, 1, "%.0f deg");
        modified |= ui.slider("roll_limit", "Roll limit", tracking.max_roll_deg, 0, 60, 1, "%.0f deg");
        modified |= ui.slider("lean_limit", "Position limit", tracking.max_translation_cm, 0, 50, .5, "%.1f cm");
        double smoothing_ms = tracking.smoothing_seconds * 1000;
        if (ui.slider("smoothing", "Smoothing", smoothing_ms, 0, 2000, 5, "%.0f ms")) { tracking.smoothing_seconds = smoothing_ms / 1000; modified = true; }
        double return_ms = tracking.loss_return_seconds * 1000;
        if (ui.slider("return_speed", "Return to center when disabled", return_ms, 0, 2000, 10, "%.0f ms")) { tracking.loss_return_seconds = return_ms / 1000; modified = true; }
        modified |= ui.checkbox("focus_center", "Re-center when returning to the game", settings.recenter_on_focus);
    }
    if (ui.button("reset_tracking", "Reset tracking settings")) {
        const AppSettings defaults;
        settings.tracking = defaults.tracking;
        settings.recenter_on_focus = defaults.recenter_on_focus;
        runtime.tracker.recenter(); modified = true;
    }
    ui.text("Reset tracking settings keeps your key bindings.", MenuTextTone::Muted);
    if (modified) changed(runtime);
    ui.text(runtime.save_message.c_str(), runtime.save_failed ? MenuTextTone::Warning : MenuTextTone::Muted);
    if (runtime.save_failed && ui.button("retry_save", "Retry save") && runtime.save_event) SetEvent(runtime.save_event);
    ui.separator();
    ui.text("Game Hub may already apply sensitivity or eye/head mixing to its output.", MenuTextTone::Muted);
    ui.text("These controls adjust the received pose; separate gaze data is unavailable.", MenuTextTone::Muted);
}

void signal_result(bool success) {
    const std::wstring name = std::wstring(L"Local\\DirtTownTobii") +
        (success ? L"Ready-" : L"Failed-") + std::to_wstring(GetCurrentProcessId());
    HANDLE event = OpenEventW(EVENT_MODIFY_STATE, FALSE, name.c_str());
    if (event) { SetEvent(event); CloseHandle(event); }
}

DWORD WINAPI initialize(void*) {
    try {
        g_directory = module_directory();
        if (g_directory.empty()) { signal_result(false); return 1; }
        initialize_async_log(g_directory);
        log_message("DirtTownTobii 2.0.3 starting. Horizon lock build. Automatic UDP and FreeTrack tracking input.");
        log_game_build();
        auto runtime = std::make_unique<Runtime>();
        bool defaults_updated = false;
        runtime->settings = load_settings(defaults_updated);
        runtime->cab.set_tracking(runtime->settings.enabled);
        runtime->defaults_backup_pending = defaults_updated;
        runtime->tracker.set_settings(runtime->settings.tracking);
        if (!runtime->tracker.start(runtime->settings.port)) {
            log_message(runtime->tracker.last_error().c_str()); signal_result(false); return 1;
        }
        // Start only the worker here, before camera callbacks can run. Device
        // discovery and DirectInput calls stay on that worker, including when
        // the native settings panel cannot be enabled for this game build.
        if (!runtime->input.initialize()) log_message(runtime->input.last_error().c_str());
        runtime->save_event = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (runtime->tracker.udp_running())
            log_message(("Listening exclusively on 127.0.0.1:" + std::to_string(runtime->settings.port) + ".").c_str());
        else log_message(runtime->tracker.udp_error().c_str());
        log_message("FreeTrack input enabled. The first live source is selected automatically.");
        const bool camera = install_camera_hook(provide_camera, runtime.get(), log_message, runtime->cab);
        if (!camera) log_message("Camera hook was not enabled. See the preceding error.");
        const bool menu = install_native_menu(menu_draw, menu_frame, runtime.get(), log_message);
        if (!camera && !menu) {
            if (runtime->save_event) CloseHandle(runtime->save_event);
            signal_result(false);
            return 1;
        }
        // Either the camera or the controls panel can own this context.
        Runtime* live = runtime.release();
        if (live->save_event) {
            HANDLE writer = CreateThread(nullptr, 0, settings_writer, live, 0, nullptr);
            if (writer) CloseHandle(writer);
            else {
                std::lock_guard<std::mutex> guard(live->mutex);
                CloseHandle(live->save_event); live->save_event = nullptr;
            }
        }
        if (defaults_updated) {
            std::lock_guard<std::mutex> guard(live->mutex);
            changed(*live);
            log_message("Applied requested tracking defaults once; preserving bindings, inversions and unrelated settings.");
        }
        if (!menu)
            log_message("Optional controls panel unavailable. Camera tracking and saved keyboard/mouse/joystick bindings remain active.");
        else {
            const auto name = L"Local\\DirtTownTobiiControlsReady-" + std::to_wstring(GetCurrentProcessId());
            live->controls_ready_event = CreateEventW(nullptr, TRUE, TRUE, name.c_str());
            if (live->controls_ready_event) SetEvent(live->controls_ready_event);
        }
        if (!camera) {
            log_message("Settings available. The game will use its normal camera.");
            signal_result(false);
            return 1;
        }
        log_message(native_menu_ready() ?
            "Camera hook ready. Default keys: F6 recenter, Shift+F6 toggle. Open Settings to edit." :
            "Camera hook ready. Saved recenter/toggle/hold bindings remain active; edit DirtTownTobii.ini with the game closed to change settings.");
        signal_result(true);
        return 0;
    } catch (const std::exception& error) { log_message(error.what()); }
    catch (...) { log_message("Initialization failed unexpectedly; no ready signal was sent."); }
    signal_result(false); return 1;
}
} // namespace

BOOL WINAPI DllMain(HINSTANCE module, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module; DisableThreadLibraryCalls(module);
        HANDLE thread = CreateThread(nullptr, 0, initialize, nullptr, 0, nullptr);
        if (!thread) return FALSE;
        CloseHandle(thread);
    }
    // No waits, file access, Winsock cleanup, or hook removal under loader lock.
    return TRUE;
}
