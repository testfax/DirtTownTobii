#include "hotkeys.hpp"

#include <algorithm>
#include <charconv>
#include <cctype>
#include <cstdio>
#include <limits>
#include <utility>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#define DIRECTINPUT_VERSION 0x0800
#include <windows.h>
#include <dinput.h>
#endif

namespace dirt_town_tobii {
namespace {

constexpr unsigned kEscape = 0x1B;

bool is_modifier(unsigned key) noexcept {
    return key == 0x10 || key == 0x11 || key == 0x12 || key == 0x5B || key == 0x5C ||
        (key >= 0xA0 && key <= 0xA5);
}

bool is_bindable_key(unsigned key) noexcept {
    return key > 0 && key < 256 && key != 0x07 && key != 0xFF && !is_modifier(key);
}

std::string_view trim(std::string_view value) noexcept {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.remove_prefix(1);
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
    return value;
}

bool parse_unsigned(std::string_view value, unsigned& output, unsigned maximum) noexcept {
    if (value.empty()) return false;
    unsigned parsed = 0;
    const auto result = std::from_chars(value.data(), value.data() + value.size(), parsed);
    if (result.ec != std::errc{} || result.ptr != value.data() + value.size() || parsed > maximum) return false;
    output = parsed;
    return true;
}

std::vector<std::string_view> split(std::string_view value) {
    std::vector<std::string_view> parts;
    while (true) {
        const auto next = value.find(':');
        parts.push_back(value.substr(0, next));
        if (next == std::string_view::npos) break;
        value.remove_prefix(next + 1);
    }
    return parts;
}

std::optional<std::string> normalized_guid(std::string_view value) {
    if (value.size() != 38 || value.front() != '{' || value.back() != '}') return std::nullopt;
    for (std::size_t i = 1; i + 1 < value.size(); ++i) {
        const bool hyphen = i == 9 || i == 14 || i == 19 || i == 24;
        if (hyphen ? value[i] != '-' : !std::isxdigit(static_cast<unsigned char>(value[i]))) return std::nullopt;
    }
    std::string output(value);
    std::transform(output.begin(), output.end(), output.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return output;
}

const ControllerState* find_controller(const InputSnapshot& snapshot, std::string_view id) noexcept {
    for (const auto& controller : snapshot.controllers) if (controller.device_id == id) return &controller;
    return nullptr;
}

std::string id_suffix(std::string_view id) {
    // Many HID devices share the GUID tail; include the instance-specific prefix.
    return id.size() == 38 ? std::string(id.substr(1, 8)) : std::string(id);
}

#ifdef _WIN32
std::string utf8(const wchar_t* value) {
    if (!value || !*value) return {};
    const int count = WideCharToMultiByte(CP_UTF8, 0, value, -1, nullptr, 0, nullptr, nullptr);
    if (count <= 1) return {};
    std::string output(static_cast<std::size_t>(count), '\0');
    WideCharToMultiByte(CP_UTF8, 0, value, -1, output.data(), count, nullptr, nullptr);
    output.pop_back();
    return output;
}
#endif

std::string key_name(unsigned key) {
    switch (key) {
    case 0x01: return "Mouse left";
    case 0x02: return "Mouse right";
    case 0x04: return "Mouse middle";
    case 0x05: return "Mouse 4";
    case 0x06: return "Mouse 5";
    case 0x08: return "Backspace";
    case 0x09: return "Tab";
    case 0x0D: return "Enter";
    case 0x1B: return "Escape";
    case 0x20: return "Space";
    case 0x21: return "Page Up";
    case 0x22: return "Page Down";
    case 0x23: return "End";
    case 0x24: return "Home";
    case 0x25: return "Left";
    case 0x26: return "Up";
    case 0x27: return "Right";
    case 0x28: return "Down";
    case 0x2D: return "Insert";
    case 0x2E: return "Delete";
    default: break;
    }
    if (key >= 0x70 && key <= 0x87) return "F" + std::to_string(key - 0x6F);
    if ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9')) return std::string(1, static_cast<char>(key));
    if (key >= 0x60 && key <= 0x69) return "Numpad " + std::to_string(key - 0x60);
#ifdef _WIN32
    const UINT scan = MapVirtualKeyW(key, MAPVK_VK_TO_VSC);
    wchar_t name[96]{};
    if (scan && GetKeyNameTextW(static_cast<LONG>(scan << 16), name, static_cast<int>(std::size(name)))) return utf8(name);
#endif
    return "Key " + std::to_string(key);
}

} // namespace

std::optional<InputBinding> parse_binding(std::string_view text) {
    text = trim(text);
    if (text.empty() || text == "none" || text == "0") return InputBinding{};
    unsigned legacy = 0;
    if (parse_unsigned(text, legacy, 255)) {
        if (!is_bindable_key(legacy)) return std::nullopt;
        return InputBinding{BindingKind::Key, legacy, 0, {}, 0, 0};
    }
    const auto parts = split(text);
    if (parts.size() == 3 && parts[0] == "key") {
        InputBinding binding;
        binding.kind = BindingKind::Key;
        if (!parse_unsigned(parts[1], binding.key, 255) || !is_bindable_key(binding.key) ||
            !parse_unsigned(parts[2], binding.modifiers, 15)) return std::nullopt;
        return binding;
    }
    if (parts.size() >= 4 && parts[0] == "joy") {
        const auto guid = normalized_guid(parts[1]);
        if (!guid) return std::nullopt;
        InputBinding binding;
        binding.device_id = *guid;
        if (parts.size() == 4 && parts[2] == "button" && parse_unsigned(parts[3], binding.index, 127)) {
            binding.kind = BindingKind::JoystickButton;
            return binding;
        }
        if (parts.size() == 5 && parts[2] == "pov" && parse_unsigned(parts[3], binding.index, 3) &&
            parse_unsigned(parts[4], binding.direction, 7)) {
            binding.kind = BindingKind::JoystickPov;
            return binding;
        }
    }
    return std::nullopt;
}

std::string serialize_binding(const InputBinding& binding) {
    switch (binding.kind) {
    case BindingKind::None: return "none";
    case BindingKind::Key:
        return "key:" + std::to_string(binding.key) + ":" + std::to_string(binding.modifiers);
    case BindingKind::JoystickButton:
        return "joy:" + binding.device_id + ":button:" + std::to_string(binding.index);
    case BindingKind::JoystickPov:
        return "joy:" + binding.device_id + ":pov:" + std::to_string(binding.index) + ":" + std::to_string(binding.direction);
    }
    return "none";
}

unsigned pressed_modifiers(const InputSnapshot& snapshot) noexcept {
    unsigned flags = 0;
    if (snapshot.keys[0x10] || snapshot.keys[0xA0] || snapshot.keys[0xA1]) flags |= ModifierShift;
    if (snapshot.keys[0x11] || snapshot.keys[0xA2] || snapshot.keys[0xA3]) flags |= ModifierCtrl;
    if (snapshot.keys[0x12] || snapshot.keys[0xA4] || snapshot.keys[0xA5]) flags |= ModifierAlt;
    if (snapshot.keys[0x5B] || snapshot.keys[0x5C]) flags |= ModifierWin;
    return flags;
}

bool binding_down(const InputBinding& binding, const InputSnapshot& snapshot) noexcept {
    if (binding.kind == BindingKind::Key) {
        return binding.key < snapshot.keys.size() && snapshot.keys[binding.key] &&
            pressed_modifiers(snapshot) == binding.modifiers;
    }
    if (binding.kind == BindingKind::JoystickButton || binding.kind == BindingKind::JoystickPov) {
        const auto* device = find_controller(snapshot, binding.device_id);
        if (!device || !device->connected) return false;
        if (binding.kind == BindingKind::JoystickButton)
            return binding.index < device->button_count && binding.index < device->buttons.size() && device->buttons[binding.index];
        return binding.index < device->pov_count && binding.index < device->pov_directions.size() &&
            device->pov_directions[binding.index] == static_cast<int>(binding.direction);
    }
    return false;
}

std::string binding_display(const InputBinding& binding, const InputSnapshot* snapshot) {
    if (binding.kind == BindingKind::None) return "Not bound";
    if (binding.kind == BindingKind::Key) {
        std::string name;
        if (binding.modifiers & ModifierCtrl) name += "Ctrl + ";
        if (binding.modifiers & ModifierAlt) name += "Alt + ";
        if (binding.modifiers & ModifierShift) name += "Shift + ";
        if (binding.modifiers & ModifierWin) name += "Win + ";
        return name + key_name(binding.key);
    }
    const auto* device = snapshot ? find_controller(*snapshot, binding.device_id) : nullptr;
    std::string name = device && !device->name.empty() ? device->name : "Joystick";
    name += " [" + id_suffix(binding.device_id) + "] / ";
    if (binding.kind == BindingKind::JoystickButton) return name + "Button " + std::to_string(binding.index + 1);
    static constexpr const char* directions[] = {"Up", "Up-right", "Right", "Down-right", "Down", "Down-left", "Left", "Up-left"};
    return name + "Hat " + std::to_string(binding.index + 1) + " " +
        (binding.direction < std::size(directions) ? directions[binding.direction] : "?");
}

bool BindingEdge::update(bool down, bool permitted) noexcept {
    if (!permitted) {
        was_down_ = down;
        blocked_until_release_ = true;
        return false;
    }
    if (blocked_until_release_) {
        was_down_ = down;
        if (!down) blocked_until_release_ = false;
        return false;
    }
    const bool pressed = down && !was_down_;
    was_down_ = down;
    return pressed;
}

void BindingCapture::begin(const InputSnapshot& snapshot) { previous_ = snapshot; }

CaptureResult BindingCapture::advance(const InputSnapshot& snapshot) {
    CaptureResult result;
    if (snapshot.keys[kEscape] && !previous_.keys[kEscape]) {
        result.status = CaptureStatus::Cancelled;
    } else {
        for (unsigned key = 1; key < snapshot.keys.size(); ++key) {
            // Left click belongs to the Bind/Clear/Cancel controls. Capturing it
            // here would assign a binding before those buttons receive release.
            // Existing/manual VK_LBUTTON settings remain supported at runtime.
            if (key == 0x01) continue;
            if (!is_bindable_key(key) || !snapshot.keys[key] || previous_.keys[key]) continue;
            result.status = CaptureStatus::Captured;
            result.binding = InputBinding{BindingKind::Key, key, pressed_modifiers(snapshot), {}, 0, 0};
            break;
        }
        if (result.status == CaptureStatus::Waiting) {
            for (const auto& device : snapshot.controllers) {
                if (!device.connected) continue;
                const auto* previous = find_controller(previous_, device.device_id);
                // A newly connected device must be seen at rest before capture.
                if (!previous || !previous->connected) continue;
                for (unsigned button = 0; button < std::min<unsigned>(device.button_count, device.buttons.size()); ++button) {
                    if (!device.buttons[button] || previous->buttons[button]) continue;
                    result.status = CaptureStatus::Captured;
                    result.binding.kind = BindingKind::JoystickButton;
                    result.binding.device_id = device.device_id;
                    result.binding.index = button;
                    break;
                }
                if (result.status != CaptureStatus::Waiting) break;
                for (unsigned pov = 0; pov < std::min<unsigned>(device.pov_count, device.pov_directions.size()); ++pov) {
                    const int direction = device.pov_directions[pov];
                    if (direction < 0 || direction == previous->pov_directions[pov]) continue;
                    result.status = CaptureStatus::Captured;
                    result.binding.kind = BindingKind::JoystickPov;
                    result.binding.device_id = device.device_id;
                    result.binding.index = pov;
                    result.binding.direction = static_cast<unsigned>(direction);
                    break;
                }
                if (result.status != CaptureStatus::Waiting) break;
            }
        }
    }
    previous_ = snapshot;
    return result;
}

#ifdef _WIN32

struct InputManager::Impl {
    struct Device {
        IDirectInputDevice8W* handle = nullptr;
        ControllerState info;
        std::array<bool, 128> armed_buttons{};
        std::array<bool, 4> armed_povs{};
        bool seen = false;
        bool read_failed = false;
        ~Device() {
            if (handle) { handle->Unacquire(); handle->Release(); }
        }
    };

    IDirectInput8W* input = nullptr;
    HWND window = nullptr;
    std::vector<std::unique_ptr<Device>> devices;
    double next_enumeration = -1;
    std::string error;

    ~Impl() {
        devices.clear();
        if (input) input->Release();
    }

    static BOOL CALLBACK find_window(HWND candidate, LPARAM data) {
        DWORD pid = 0;
        GetWindowThreadProcessId(candidate, &pid);
        if (pid == GetCurrentProcessId() && IsWindowVisible(candidate) && !GetWindow(candidate, GW_OWNER)) {
            *reinterpret_cast<HWND*>(data) = candidate;
            return FALSE;
        }
        return TRUE;
    }

    bool initialize(void* owner) {
        if (owner) {
            HWND requested = static_cast<HWND>(owner);
            DWORD pid = 0;
            GetWindowThreadProcessId(requested, &pid);
            if (!IsWindow(requested) || pid != GetCurrentProcessId() || GetAncestor(requested, GA_ROOT) != requested) {
                error = "Joystick input needs a top-level window owned by Dirt Town.";
                return false;
            }
            if (requested != window) { devices.clear(); next_enumeration = -1; }
            window = requested;
        }
        if (!window || !IsWindow(window)) {
            devices.clear();
            window = nullptr;
            EnumWindows(find_window, reinterpret_cast<LPARAM>(&window));
        }
        if (!window) { error = "Waiting for the game window before reading joystick buttons."; return false; }
        if (!input) {
            const HRESULT hr = DirectInput8Create(GetModuleHandleW(nullptr), DIRECTINPUT_VERSION,
                IID_IDirectInput8W, reinterpret_cast<void**>(&input), nullptr);
            if (FAILED(hr)) {
                char buffer[96]{};
                std::snprintf(buffer, sizeof(buffer), "DirectInput initialization failed (0x%08lX).", static_cast<unsigned long>(hr));
                error = buffer;
                return false;
            }
        }
        error.clear();
        return true;
    }

    static std::string guid_text(const GUID& guid) {
        char buffer[40]{};
        std::snprintf(buffer, sizeof(buffer), "{%08lx-%04x-%04x-%02x%02x-%02x%02x%02x%02x%02x%02x}",
            static_cast<unsigned long>(guid.Data1), guid.Data2, guid.Data3,
            guid.Data4[0], guid.Data4[1], guid.Data4[2], guid.Data4[3],
            guid.Data4[4], guid.Data4[5], guid.Data4[6], guid.Data4[7]);
        return buffer;
    }

    static BOOL CALLBACK enumerate(const DIDEVICEINSTANCEW* instance, void* context) {
        auto& self = *static_cast<Impl*>(context);
        const std::string id = guid_text(instance->guidInstance);
        for (auto& existing : self.devices) {
            if (existing->info.device_id == id) { existing->seen = true; return DIENUM_CONTINUE; }
        }
        if (self.devices.size() >= 64) return DIENUM_STOP;
        auto device = std::make_unique<Device>();
        if (FAILED(self.input->CreateDevice(instance->guidInstance, &device->handle, nullptr))) return DIENUM_CONTINUE;
        if (FAILED(device->handle->SetDataFormat(&c_dfDIJoystick2)) ||
            FAILED(device->handle->SetCooperativeLevel(self.window, DISCL_NONEXCLUSIVE | DISCL_BACKGROUND))) return DIENUM_CONTINUE;
        DIDEVCAPS caps{};
        caps.dwSize = sizeof(caps);
        if (FAILED(device->handle->GetCapabilities(&caps))) return DIENUM_CONTINUE;
        device->info.device_id = id;
        device->info.name = utf8(instance->tszInstanceName);
        if (device->info.name.empty()) device->info.name = utf8(instance->tszProductName);
        device->info.button_count = std::min<unsigned>(caps.dwButtons, device->info.buttons.size());
        device->info.pov_count = std::min<unsigned>(caps.dwPOVs, device->info.pov_directions.size());
        device->seen = true;
        // Acquisition is explicitly nonexclusive. No property writes or effects.
        device->handle->Acquire();
        self.devices.push_back(std::move(device));
        return DIENUM_CONTINUE;
    }

    void refresh(double now) {
        if (now < next_enumeration) return;
        next_enumeration = now + 3.0;
        // Some USB drivers leave an old DirectInput interface unusable after
        // reconnect even when the same instance GUID returns. Reopen only
        // interfaces whose last read failed; leave healthy devices untouched.
        devices.erase(std::remove_if(devices.begin(), devices.end(), [](const auto& device) {
            return device->read_failed;
        }), devices.end());
        for (auto& device : devices) device->seen = false;
        const HRESULT hr = input->EnumDevices(DI8DEVCLASS_GAMECTRL, enumerate, this, DIEDFL_ATTACHEDONLY);
        if (FAILED(hr)) return;
        devices.erase(std::remove_if(devices.begin(), devices.end(), [](const auto& device) { return !device->seen; }), devices.end());
        std::sort(devices.begin(), devices.end(), [](const auto& left, const auto& right) {
            return left->info.device_id < right->info.device_id;
        });
    }

    void read_controllers(InputSnapshot& snapshot, double now) {
        if (!initialize(nullptr)) return;
        refresh(now);
        snapshot.controllers.reserve(devices.size());
        for (auto& device : devices) {
            ControllerState current = device->info;
            current.connected = false;
            DIJOYSTATE2 state{};
            device->handle->Poll();
            HRESULT hr = device->handle->GetDeviceState(sizeof(state), &state);
            if (hr == DIERR_INPUTLOST || hr == DIERR_NOTACQUIRED) {
                device->armed_buttons.fill(false);
                device->armed_povs.fill(false);
                device->handle->Acquire();
                device->handle->Poll();
                hr = device->handle->GetDeviceState(sizeof(state), &state);
            }
            if (SUCCEEDED(hr)) {
                device->read_failed = false;
                current.connected = true;
                for (unsigned button = 0; button < current.button_count; ++button) {
                    const bool pressed = (state.rgbButtons[button] & 0x80) != 0;
                    if (!pressed) device->armed_buttons[button] = true;
                    current.buttons[button] = pressed && device->armed_buttons[button];
                }
                for (unsigned pov = 0; pov < current.pov_count; ++pov) {
                    const DWORD position = state.rgdwPOV[pov];
                    const int direction = LOWORD(position) == 0xFFFF || position >= 36000 ? -1 :
                        static_cast<int>(((position + 2250) / 4500) % 8);
                    if (direction < 0) device->armed_povs[pov] = true;
                    current.pov_directions[pov] = device->armed_povs[pov] ? direction : -1;
                }
            } else {
                device->read_failed = true;
                // A disconnected/reacquired held control must be released before
                // it can activate a binding, preventing reconnect toggles.
                device->armed_buttons.fill(false);
                device->armed_povs.fill(false);
            }
            snapshot.controllers.push_back(std::move(current));
        }
    }
};

#else
struct InputManager::Impl {};
#endif

InputManager::InputManager() : impl_(std::make_unique<Impl>()) {}
InputManager::~InputManager() = default;

bool InputManager::initialize(void* owner_window) {
#ifdef _WIN32
    const bool ok = impl_->initialize(owner_window);
    last_error_ = impl_->error;
    return ok;
#else
    (void)owner_window;
    last_error_ = "Live input is only available on Windows.";
    return false;
#endif
}

const InputSnapshot& InputManager::poll(double now_seconds, bool include_joysticks) {
    snapshot_ = InputSnapshot{};
#ifdef _WIN32
    for (unsigned key = 1; key < snapshot_.keys.size(); ++key)
        snapshot_.keys[key] = (GetAsyncKeyState(static_cast<int>(key)) & 0x8000) != 0;
    if (include_joysticks || capturing_) {
        impl_->read_controllers(snapshot_, now_seconds);
        last_error_ = impl_->error;
    }
#else
    (void)now_seconds;
    (void)include_joysticks;
#endif
    if (capturing_) {
        const auto result = capture_.advance(snapshot_);
        if (result.status == CaptureStatus::Captured) {
            captured_ = result.binding;
            capturing_ = false;
        } else if (result.status == CaptureStatus::Cancelled) {
            capturing_ = false;
        }
    }
    return snapshot_;
}

void InputManager::begin_capture() {
    captured_.reset();
    capture_.begin(snapshot_);
    capturing_ = true;
}

void InputManager::cancel_capture() noexcept {
    captured_.reset();
    capturing_ = false;
}

std::optional<InputBinding> InputManager::take_captured_binding() {
    auto result = std::move(captured_);
    captured_.reset();
    return result;
}

} // namespace dirt_town_tobii
