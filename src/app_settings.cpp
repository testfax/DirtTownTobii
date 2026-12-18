#include "app_settings.hpp"
#include <algorithm>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <sstream>

namespace dirt_town_tobii {
namespace {
std::string trim(std::string_view value) {
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string_view::npos) return {};
    return std::string(value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1));
}
std::string identifier(std::string_view value) {
    auto result = trim(value);
    for (char& c : result) if (c >= 'A' && c <= 'Z') c = static_cast<char>(c + ('a' - 'A'));
    return result;
}
InputBinding key(unsigned value, unsigned modifiers = 0) {
    InputBinding binding; binding.kind = BindingKind::Key;
    binding.key = value; binding.modifiers = modifiers; return binding;
}
constexpr const char* binding_keys[] = {"toggle", "recenter", "hold", "menu"};
}

AppSettings::AppSettings() {
    tracking.gains[0] = -1.0; // OpenTrack left-positive to native right-positive.
    tracking.translation_deadzones_cm.fill(tracking.translation_deadzone_cm);
    bindings[0] = key(117, ModifierShift); // Shift+F6
    bindings[1] = key(117); // F6
}

const char* action_name(unsigned index) noexcept {
    constexpr const char* names[] = {"Enable Head Tracking (Toggle)",
        "Re-center Head Tracking Device", "Head Tracking (Hold)", "Open Tobii Controls"};
    return index < kActionCount ? names[index] : "Unknown action";
}

bool migrate_requested_defaults(AppSettings& settings) noexcept {
    if (settings.defaults_revision >= kDefaultsRevision) return false;
    const AppSettings defaults;
    auto& t = settings.tracking;
    t.gains[3] = std::copysign(defaults.tracking.gains[3], t.gains[3]);
    t.gains[4] = std::copysign(defaults.tracking.gains[4], t.gains[4]);
    t.rotation_deadzone_deg = defaults.tracking.rotation_deadzone_deg;
    t.jitter_reduction_degrees = defaults.tracking.jitter_reduction_degrees;
    t.translation_deadzone_cm = defaults.tracking.translation_deadzone_cm;
    t.translation_deadzones_cm = defaults.tracking.translation_deadzones_cm;
    t.translation_enabled = defaults.tracking.translation_enabled;
    t.auto_center_enabled = defaults.tracking.auto_center_enabled;
    settings.recenter_on_focus = defaults.recenter_on_focus;
    settings.defaults_revision = kDefaultsRevision;
    return true;
}

void apply_steady_view_preset(AppSettings& settings) noexcept {
    auto& t = settings.tracking;
    t.gains[3] = std::copysign(1.5, t.gains[3]);
    t.gains[4] = std::copysign(1.5, t.gains[4]);
    t.rotation_deadzone_deg = .5;
    t.jitter_reduction_degrees = .5;
    t.smoothing_seconds = .12;
    t.auto_center_enabled = false;
    t.translation_enabled = false;
    settings.recenter_on_focus = false;
}

AppSettings parse_settings(std::string_view text, std::vector<std::string>* warnings) {
    AppSettings result;
    std::map<std::string, std::string> values;
    if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
    std::istringstream input{std::string(text)};
    std::string section, line;
    while (std::getline(input, line)) {
        line = trim(line);
        if (line.empty() || line[0] == ';' || line[0] == '#') continue;
        if (line.front() == '[' && line.back() == ']') {
            section = identifier(std::string_view(line).substr(1, line.size() - 2)); continue;
        }
        const auto equal = line.find('=');
        if (equal == std::string::npos) continue;
        auto value = trim(std::string_view(line).substr(equal + 1));
        if (value.size() >= 2 && (value.front() == '\'' || value.front() == '"') && value.back() == value.front())
            value = value.substr(1, value.size() - 2);
        values[section + "/" + identifier(std::string_view(line).substr(0, equal))] = std::move(value);
    }
    auto warn = [&](const std::string& name) {
        if (warnings) warnings->push_back("Invalid setting ignored: " + name);
    };
    auto number = [&](const char* name, double fallback, double low, double high) {
        const auto it = values.find(std::string("tracking/") + name);
        if (it == values.end()) return fallback;
        std::istringstream stream(it->second); stream.imbue(std::locale::classic());
        double value = 0; stream >> value;
        if (!stream || !std::isfinite(value)) { warn(name); return fallback; }
        stream >> std::ws;
        if (!stream.eof()) { warn(name); return fallback; }
        return std::clamp(value, low, high);
    };
    auto& t = result.tracking;
    result.port = static_cast<std::uint16_t>(number("port", 4243, 1024, 65535));
    result.enabled = number("enabled", 1, 0, 1) >= .5;
    result.cab_gyro = number("cab_gyro", 1, 0, 1) >= .5;
    result.recenter_on_focus = number("recenter_on_focus", result.recenter_on_focus ? 1 : 0, 0, 1) >= .5;
    result.defaults_revision = static_cast<unsigned>(number("defaults_revision", 0, 0, 1000000));
    constexpr const char* gain_names[] = {"x_gain", "y_gain", "z_gain", "yaw_gain", "pitch_gain", "roll_gain"};
    for (unsigned i = 0; i < t.gains.size(); ++i) t.gains[i] = number(gain_names[i], t.gains[i], -10, 10);
    t.max_translation_cm = number("translation_limit_cm", 20, 0, 50);
    t.max_yaw_deg = number("yaw_limit_degrees", 140, 0, 170);
    t.max_pitch_deg = number("pitch_limit_degrees", 80, 0, 89);
    t.max_roll_deg = number("roll_limit_degrees", t.max_roll_deg, 0, 60);
    t.rotation_deadzone_deg = number("deadzone_degrees", t.rotation_deadzone_deg, 0, 10);
    t.jitter_reduction_degrees = number("jitter_reduction_degrees", t.jitter_reduction_degrees, 0, 3);
    t.translation_deadzone_cm = number("translation_deadzone_cm", t.translation_deadzone_cm, 0, 10);
    constexpr const char* zones[] = {"deadzone_left_right_cm", "deadzone_up_down_cm", "deadzone_forward_back_cm"};
    for (unsigned i = 0; i < 3; ++i)
        t.translation_deadzones_cm[i] = number(zones[i], t.translation_deadzone_cm, 0, 10);
    t.position_input_scale = number("position_input_scale", 1, 0, 10);
    t.auto_center_enabled = number("auto_center_enabled", t.auto_center_enabled ? 1 : 0, 0, 1) >= .5;
    t.smoothing_seconds = number("smoothing_ms", 60, 0, 2000) / 1000;
    t.loss_return_seconds = number("return_ms", 200, 0, 2000) / 1000;
    t.timeout_seconds = number("timeout_ms", 400, 50, 5000) / 1000;
    t.translation_enabled = number("translation_enabled", t.translation_enabled ? 1 : 0, 0, 1) >= .5;
    for (unsigned i = 0; i < kActionCount; ++i) {
        const std::string path = std::string("hotkeys/") + binding_keys[i];
        const auto it = values.find(path);
        if (it == values.end()) continue;
        auto parsed = parse_binding(it->second);
        if (parsed) result.bindings[i] = *parsed;
        else warn(path);
    }
    // An old hand-edited file may contain duplicates. Keep it intact and report
    // them; the menu disallows creating new duplicates and lets the user clear one.
    for (unsigned i = 0; i < kActionCount; ++i)
        for (unsigned j = i + 1; j < kActionCount; ++j)
            if (result.bindings[i].kind != BindingKind::None && result.bindings[i] == result.bindings[j] && warnings)
                warnings->push_back(std::string("Duplicate hotkey: ") + binding_keys[i] + " / " + binding_keys[j]);
    return result;
}

std::string serialize_settings(const AppSettings& settings) {
    const auto& t = settings.tracking;
    std::ostringstream output; output.imbue(std::locale::classic());
    output << std::setprecision(17);
    output << "; DirtTownTobii 2.0.2. Adjust live when the in-game Tobii controls panel is available.\n"
              "; Open Settings and click Edit beside Tobii Eye Tracker 5 and 6.\n"
              "; Values use this mod's documented units, not an undocumented SC curve.\n"
              "[tracking]\n";
    auto write = [&](const char* name, auto value) { output << name << '=' << value << '\n'; };
    write("defaults_revision", settings.defaults_revision);
    write("port", settings.port); write("enabled", settings.enabled ? 1 : 0);
    write("cab_gyro", settings.cab_gyro ? 1 : 0);
    write("yaw_gain", t.gains[3]); write("pitch_gain", t.gains[4]); write("roll_gain", t.gains[5]);
    write("yaw_limit_degrees", t.max_yaw_deg); write("pitch_limit_degrees", t.max_pitch_deg);
    write("roll_limit_degrees", t.max_roll_deg);
    write("deadzone_degrees", t.rotation_deadzone_deg);
    write("jitter_reduction_degrees", t.jitter_reduction_degrees);
    write("auto_center_enabled", t.auto_center_enabled ? 1 : 0);
    write("smoothing_ms", t.smoothing_seconds * 1000); write("timeout_ms", t.timeout_seconds * 1000);
    write("return_ms", t.loss_return_seconds * 1000);
    write("recenter_on_focus", settings.recenter_on_focus ? 1 : 0);
    write("translation_enabled", t.translation_enabled ? 1 : 0);
    write("position_input_scale", t.position_input_scale);
    write("x_gain", t.gains[0]); write("y_gain", t.gains[1]); write("z_gain", t.gains[2]);
    write("translation_limit_cm", t.max_translation_cm);
    write("translation_deadzone_cm", t.translation_deadzone_cm);
    constexpr const char* zones[] = {"deadzone_left_right_cm", "deadzone_up_down_cm", "deadzone_forward_back_cm"};
    for (unsigned i = 0; i < 3; ++i)
        write(zones[i], t.translation_deadzones_cm[i] < 0 ? t.translation_deadzone_cm : t.translation_deadzones_cm[i]);
    output << "\n; Bindings belong to this mod only. Stable device GUIDs identify sticks.\n[hotkeys]\n";
    for (unsigned i = 0; i < kActionCount; ++i) write(binding_keys[i], serialize_binding(settings.bindings[i]));
    return output.str();
}
} // namespace dirt_town_tobii
